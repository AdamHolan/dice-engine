#include "game_internal.h"

#include <stdio.h>
#include <string.h>

/* Only project public fields. Never forward developer descriptions, actor keys,
   target IDs, combatant lists, receipts or diagnostic strings. */
static const char self[] =
    "json_object('name',a.name,'level',a.level,'hp',p.hp,'maxHp',p.max_hp,"
    "'ac',:ac,'cp',p.copper,'hands',:facts->>'$.hands',"
    "'combat',json(iif(:combat,'true','false')))";

static const char inventory[] =
    "json_patch(json_object('cp',p.copper,'items',json((SELECT json_group_array(json_array(id,name,quantity))"
    " FROM (SELECT id,name,quantity FROM inventory ORDER BY id))),"
    "'equipped',json((SELECT json_group_object(worn_slot,item_id) FROM actor_equipment"
    " WHERE actor_id=p.actor_id AND worn_slot IS NOT NULL))),"
    " coalesce((SELECT json_object('lots',json_group_array(json_object('id',id,'unitCp',unit,'heldCp',held,"
    " 'stamped',json(iif(stamped,'true','false')),'taxPaidCp',paid)))"
    " FROM (SELECT * FROM coin_lot WHERE held>0 ORDER BY id) HAVING count(*)>0),'{}'))";

static const char surroundings[] =
    "json_object('location',:place,'exits',:exits,'scene',:scene,'revision',:revision,"
    "'area',:area,'observations',json(:facts->'$.observations'),"
    "'knowledge',json(:facts->'$.knowledge'))";

static const char work[] =
    "json((SELECT json_group_array(json(task)) FROM ("
    " SELECT json_object('id','granary','task','secure feed bins for Mara',"
    " 'due',strftime('%H:%M',:deadline,'unixepoch'),'balanceCp',:balance,"
    " 'status',iif(secured_at<0,'accepted','report back')) AS task FROM play_state"
    " WHERE job=:accepted AND (secured_at BETWEEN 0 AND :deadline"
    " OR (secured_at<0 AND seconds<:deadline))"
    " UNION ALL SELECT json_object('id','festival-cart','task','load cart in Willowbank',"
    " 'shift','Day 2 05:30 to before 05:45','rewardCp',:wage) FROM festival_cart WHERE worker=:booked"
    " UNION ALL SELECT json_object('id',j.id,'task',j.title,'destination',l.title,"
    " 'rewardCp',j.reward) FROM delivery_job j JOIN world_record l ON l.id=j.destination"
    " WHERE j.status='player')))";

static const struct { const char *name, *sql; } sections[] = {
    {"self", self}, {"inventory", inventory}, {"surroundings", surroundings}, {"work", work}
};

/* A reviewed player-safe fixture is valid for one checkpoint only. */
static const char guard[] =
    " FROM play_state p JOIN actor a ON p.actor_id=a.id WHERE :facts IS NULL OR :stored OR ("
    " p.actor_id=:facts->>'$.match.actor' AND a.name=:facts->>'$.match.name'"
    " AND p.seconds=:facts->>'$.match.seconds' AND p.location_id=:facts->>'$.match.location'"
    " AND :scene=:facts->>'$.match.scene' AND :revision=:facts->>'$.match.revision'"
    " AND (SELECT id FROM game_event ORDER BY sequence DESC LIMIT 1)=:facts->>'$.match.event'"
    " AND (SELECT id FROM check_event ORDER BY sequence DESC LIMIT 1)=:facts->>'$.match.check'"
    " AND (SELECT success FROM check_event ORDER BY sequence DESC LIMIT 1)=:facts->>'$.match.success'"
    " AND NOT EXISTS(SELECT 1 FROM inventory WHERE name=:facts->>'$.match.removed'))";

const char *td_dm_next(sqlite3 *db, const TdGameView *view)
{
    sqlite3_stmt *s = NULL;
    if (!td_prepare(db, &s, "SELECT 1 FROM contagion_effect WHERE stage=1 AND expires>?1"
                    " AND (target_actor_id=?2 OR caster_actor_id=?2) LIMIT 1", NULL)) return NULL;
    sqlite3_bind_int(s, 1, view->seconds);
    td_bind_text(s, 2, view->actor_id);
    int status = sqlite3_step(s);
    sqlite3_finalize(s);
    if (status == SQLITE_ROW) return "choose-disease";
    if (status != SQLITE_DONE) return NULL;
    if (view->reaction_pending) return "release or pass-ready";
    if (view->in_combat && !view->player_turn) {
        for (size_t i = 0; i < view->combatant_count; ++i)
            if (*view->familiar && view->combatants[i].current && !strcmp(view->combatants[i].id, TD_SPIRIT_ID))
                return "familiar turn";
        return "enemy turn";
    }
    if (!view->hp || view->petrified) return *view->actions ? view->actions : "dead";
    if (view->can_surge) return "action-surge, remaining options or end-turn";
    if (view->player_turn && view->resource_turns)
        for (size_t i = 0; i < view->combatant_count; ++i)
            if (view->combatants[i].player && view->combatants[i].action_spent)
                return "remaining options or end-turn";
    return "choose an action";
}

bool td_dm_project(sqlite3 *db, const TdGameView *view, const char *request,
                    const char *facts, char **result)
{
    bool resume = !strcmp(request, "resume");
    sqlite3_str *sql = sqlite3_str_new(db);
    sqlite3_str_appendall(sql,
        "SELECT json_object('day',1+p.seconds/86400,'time',strftime('%H:%M:%S',p.seconds,'unixepoch'),"
        "'continuity',iif(:stored,'native',iif(:facts IS NULL,'engine only','reviewed fixture'))");
    bool selected = false;
    for (size_t i = 0; i < sizeof sections / sizeof *sections; ++i) {
        if (!resume && strcmp(request, sections[i].name)) continue;
        sqlite3_str_appendf(sql, ",'%s',%s", sections[i].name, sections[i].sql);
        selected = true;
    }
    if (!strcmp(request, "water")) {
        selected = true;
        sqlite3_str_appendall(sql,
            ",'channels',json((SELECT json_group_array(json_object('to',w.title,'rowSeconds',c.rowing,"
            " 'swimSeconds',c.swimming,'area',e.area)) FROM water_channel c JOIN world_record w ON w.id=c.destination"
            " LEFT JOIN scene_entrance e ON e.location=c.origin AND e.destination=c.destination WHERE c.origin=p.location_id))"
            ",'craft',json((SELECT json_group_array(json_object('id',id,'seats',seats,'cargoLb',cargo))"
            " FROM water_craft WHERE location=p.location_id))"
            ",'progress',json((SELECT json_object('method',b.method,'to',w.title,'remaining',l.remaining)"
            " FROM water_progress b JOIN expedition_leg l ON l.id=b.leg JOIN world_record w ON w.id=l.destination"
            " WHERE l.origin=p.location_id AND b.roster=" TD_WATER_ROSTER "))");
    }
    if (resume || !strcmp(request, "services")) {
        selected = true;
        sqlite3_str_appendall(sql,
            ",'passes',json((SELECT json_group_array(json_object('id',offer,'name',o.name,"
            " 'holder',coalesce(n.name,a.name),'issued',issued,'expires',expires,'paidCp',paid))"
            " FROM service_sale g JOIN service_offer o ON o.id=g.offer LEFT JOIN npc_combatant n ON n.id=g.npc"
            " WHERE g.payer=p.actor_id AND g.issued<=p.seconds AND g.expires>p.seconds))");
    }
    if (!strcmp(request, "services"))
        sqlite3_str_appendall(sql,
            ",'offers',json((SELECT json_group_array(json_object('id',o.id,'name',o.name,'priceCp',price,"
            " 'validSeconds',duration,'untilHour',checkout,'remaining',capacity-(SELECT count(*) FROM service_sale"
            " WHERE offer=o.id AND issued<=p.seconds AND expires>p.seconds))) FROM service_offer o"
            " JOIN scene_map m ON m.location=o.location AND m.current_area=o.area WHERE o.location=p.location_id))");
    if (resume || !strcmp(request, "party")) {
        selected = true;
        /* Show agreed orders only. No remote health, location or internal IDs. */
        sqlite3_str_appendall(sql,
            ",'party',json((SELECT json_group_array(json_object('name',name,'order',"
            " iif(following,'follow','stay'))) FROM (SELECT n.name,t.following"
            " FROM travel_party t JOIN npc_combatant n ON n.id=t.npc_id ORDER BY n.name,n.id)))");
    }
    if (resume || !strcmp(request, "self")) {
        bool any = false;
        for (size_t i = 0; i < view->combatant_count; ++i) {
            const TdCombatantView *f = &view->combatants[i];
            if (!f->helped_player_attack) continue;
            sqlite3_str_appendf(sql, "%sjson_array(%d,%d)", any ? "," : ",'helpForYou',json_array(", f->x, f->y);
            any = true;
        }
        if (any) sqlite3_str_appendall(sql, ")");
    }
    if ((resume || !strcmp(request,"self")) && view->readied[0])
        sqlite3_str_appendf(sql, ",'readied',%Q,'reactionPending',json('%s')", view->readied,
                            view->reaction_pending ? "true" : "false");
    if ((resume || !strcmp(request,"self")) && view->resource_turns) {
        for (size_t i = 0; i < view->combatant_count; ++i) {
            const TdCombatantView *f = &view->combatants[i];
            if (!f->player || !f->current) continue;
            sqlite3_str_appendf(sql, ",'yourTurn',json_object('spent',%d,'bonus',%d,'feet',%d,"
                "'reaction',%d,'disengaged',%d,'canSurge',%d,'offhand',%d)", f->action_spent, f->bonus_available,
                f->movement_feet, f->reaction_available, f->disengaged, view->can_surge, view->offhand_ready);
        }
    }
    if ((resume || !strcmp(request,"self")) &&
        (view->character.character_class == TD_WARLOCK || view->character.character_class == TD_FIGHTER)) {
        const TdActor *a = &view->character;
        if (a->character_class == TD_FIGHTER)
            sqlite3_str_appendf(sql, ",'class','fighter','style',%Q,'secondWind',%d,'hitDie',%d,'hitDice',%d,'darkvisionFeet',%d",
                td_style_name(a->style), view->second_wind_available, view->hit_die, view->hit_dice, td_darkvision_feet(a));
        else
            sqlite3_str_appendf(sql, ",'class','warlock','spellAttack',%d,'spellDC',%d,'darkvisionFeet',%d",
                view->spell_dc - 8, view->spell_dc, td_darkvision_feet(a));
        if (a->champion)
            sqlite3_str_appendf(sql, ",'archetype','champion','weaponCriticalMin',%d", td_weapon_critical_min(a));
        if (td_has_action_surge(a)) {
            sqlite3_str_appendf(sql, ",'actionSurge',%d", view->action_surge_available);
        }
        if (!resume) {
            if (a->character_class == TD_WARLOCK)
                sqlite3_str_appendf(sql, ",'spells',%Q",view->known_spells);
            sqlite3_str_appendall(sql, ",'saves',json_object(");
            static const char *const abilities[] = {"str","dex","con","int","wis","cha"};
            for (int i=0; i<TD_ABILITY_COUNT; ++i)
                sqlite3_str_appendf(sql,"%s%Q,%d",i?",":"",abilities[i],td_actor_save_modifier(a,i));
            sqlite3_str_appendall(sql,"),'trainedSkills',json_object(");
            bool comma=false;
            for (int i=0; i<TD_SKILL_COUNT; ++i) if (a->proficient_skills & (1u<<i)) {
                sqlite3_str_appendf(sql,"%s%Q,%d",comma?",":"",td_skill_name(i),td_skill_modifier(a,i));
                comma=true;
            }
            sqlite3_str_appendall(sql,")");
        }
    }
    const TdActor *equipped=&view->character;
    if ((resume || !strcmp(request,"self")) && (equipped->character_class==TD_FIGHTER
        || equipped->main_hand || equipped->off_hand || equipped->shield
        || (equipped->armor && !equipped->wearing_leather))) {
        sqlite3_str_appendf(sql, ",'gear',json_object('body',%Q,'main',%Q,'off',%Q,'both',json('%s'))",
            equipped->armor ? equipped->armor->name : NULL,
            equipped->main_hand ? equipped->main_hand->name : NULL,
            equipped->shield ? "Shield" : equipped->off_hand ? equipped->off_hand->name : NULL,
            equipped->two_handed ? "true" : "false");
    }
    if (*view->familiar && (resume || !strcmp(request, "self")))
        sqlite3_str_appendf(sql, ",'familiar',%Q", view->familiar);
    if (view->has_pocket && (resume || !strcmp(request, "self") || !strcmp(request, "vessel"))) {
        selected = true;
        sqlite3_str_appendf(sql, ",'respite',json_object('spent',%d,'remaining',%d,'returnTo',%Q)",
            view->pocket_spent, view->pocket_seconds, *view->pocket_origin ? view->pocket_origin : NULL);
        if (!strcmp(request, "vessel"))
            sqlite3_str_appendf(sql,
                ",'interior',json((SELECT json_patch(body->'$.interior',json_object("
                "'locationId',w.id,'location',w.title,'carried',%d,'limitSeconds',%d,"
                "'entry','enter-vessel','exit','exit-vessel','schema_version',1,'prepared',%d,"
                "'sceneId',m.id,'revision',m.revision,'opened',o.location IS NOT NULL))"
                " FROM world_record w LEFT JOIN scene_map m ON m.location=w.id"
                " LEFT JOIN opened_scene o ON o.location=w.id WHERE w.id=%Q))",
                view->vessel_carried, view->pocket_limit, view->pocket_prepared, TD_POCKET_ID);
    }
    if ((resume || !strcmp(request,"self")) && view->has_wrath)
        sqlite3_str_appendf(sql, ",'vesselCarried',%d,'wrathReady',%d", view->vessel_carried, view->wrath_ready);
    if ((resume || !strcmp(request,"self")) && view->illusion.expires) {
        const TdIllusionView *v = &view->illusion;
        sqlite3_str_appendf(sql, ",'illusion',json_object('kind',%Q,'x',%d,'y',%d,'seconds',%d,'description',%Q)",
                            v->sound ? "sound" : "image", v->x, v->y, v->expires - view->seconds, v->description);
    }
    if ((resume || !strcmp(request,"self")) && view->invisible_seconds)
        sqlite3_str_appendf(sql, ",'invisibleSeconds',%d", view->invisible_seconds);
    if ((resume || !strcmp(request,"self")) && view->temporary_hp)
        sqlite3_str_appendf(sql, ",'ward',json_object('temporaryHP',%d,'seconds',%d,'meleeCold',%d)",
                            view->temporary_hp, view->temporary_seconds, view->melee_cold);
    if ((resume || !strcmp(request,"self")) && view->granted_spells[0]) {
        sqlite3_str_appendall(sql, ",'freeCasts',json_object(");
        for (int i=0;i<8 && view->granted_spells[i];++i)
            sqlite3_str_appendf(sql,"%s%Q,%d",i?",":"",view->granted_spells[i],!(view->spent_grants & (1u<<i)));
        sqlite3_str_appendall(sql, "),'slots2',p.slots_two");
        if (view->hex_ability)
            sqlite3_str_appendf(sql, ",'hex',json_object('ability',%Q,'seconds',%d,'transfer',%d,'visibleTarget',%Q)",
                view->hex_ability,view->hex_seconds,view->hex_transfer,
                *view->hex_visible_target?view->hex_visible_target:NULL);
    }
    if (resume && (view->in_combat || *view->scene_id))
        sqlite3_str_appendall(sql, ",'lastSight',json(:facts->'$.lastSight')");
    if (resume) sqlite3_str_appendall(sql,
        ",'lastAction',(SELECT CASE WHEN action IN ('start','action-surge','second-wind','move','cross','investigate','buy','accept','report','take-job',"
        " 'deliver','drop','recover-drop','recruit','stay','follow','dismiss','remove-item','equip','equip-two','equip-off','unequip','wait','service','recover-lot','declare-lot','settle-lot','resupply','share-senses') THEN action END"
        " FROM game_event ORDER BY sequence DESC LIMIT 1)"
        ",'pendingRoll',json(:facts->'$.pendingRoll'),'next',coalesce(:facts->>'$.next',:turn)");
    sqlite3_str_appendall(sql, ")");
    sqlite3_str_appendall(sql, guard);
    char *query = sqlite3_str_finish(sql);
    sqlite3_stmt *s = NULL;
    bool ok = selected && query && sqlite3_prepare_v2(db, query, -1, &s, NULL) == SQLITE_OK;
    sqlite3_free(query);
    if (!ok) return false;

    char *stored = NULL;
    if (!facts && !td_dm_memory(db, view, &stored)) ok = false;
    if (stored) facts = stored;
    const char *turn = resume ? td_dm_next(db, view) : "";
    if (!turn) ok = false;
    const struct { const char *key, *value; } strings[] = {
        {":facts", facts}, {":turn", turn}, {":place", view->location}, {":exits", view->exits},
        {":scene", view->has_scene ? view->scene_id : NULL},
        {":area", *view->scene_area ? view->scene_area : NULL}
    };
    for (size_t i = 0; i < sizeof strings / sizeof *strings; ++i) {
        int n = sqlite3_bind_parameter_index(s, strings[i].key);
        if (n && sqlite3_bind_text(s, n, strings[i].value, -1, SQLITE_STATIC) != SQLITE_OK) ok = false;
    }
    const struct { const char *key; int value; } numbers[] = {
        {":stored", stored != NULL}, {":ac", view->armor_class}, {":combat", view->in_combat}, {":revision", view->scene_revision},
        {":wage", TD_CART_WAGE_CP}, {":booked", CART_BOOKED},
        {":deadline", GRAIN_DEADLINE}, {":balance", BALANCE_CP}, {":accepted", TD_GRAIN_ACCEPTED}
    };
    for (size_t i = 0; i < sizeof numbers / sizeof *numbers; ++i) {
        int n = sqlite3_bind_parameter_index(s, numbers[i].key);
        if (n && sqlite3_bind_int(s, n, numbers[i].value) != SQLITE_OK) ok = false;
    }
    if (ok && sqlite3_step(s) == SQLITE_ROW && sqlite3_column_text(s, 0))
        *result = sqlite3_mprintf("%s", sqlite3_column_text(s, 0));
    sqlite3_finalize(s);
    sqlite3_free(stored);
    return *result != NULL;
}

/* Only current saves. Setup and migration never run as a side effect of a DM request. */
bool td_dm_begin(TdCampaign *campaign, const char *save, bool write)
{
    TdError internal = {0};
    sqlite3_stmt *schema = NULL;
    bool ok = sqlite3_open_v2(save, &campaign->db, write ? SQLITE_OPEN_READWRITE : SQLITE_OPEN_READONLY, NULL) == SQLITE_OK
        && sqlite3_busy_timeout(campaign->db, 5000) == SQLITE_OK
        && td_execute(campaign->db, write ? "PRAGMA foreign_keys=ON; BEGIN IMMEDIATE" : "BEGIN", &internal)
        && td_prepare(campaign->db, &schema, "SELECT user_version FROM pragma_user_version,"
                      "pragma_application_id WHERE application_id=0x5452444c", &internal)
        && sqlite3_step(schema) == SQLITE_ROW && sqlite3_column_int(schema, 0) == TD_SAVE_VERSION;
    sqlite3_finalize(schema);
    return ok;
}

bool td_dm_read(const char *save, const char *request, const char *fixture_path,
                void (*receive)(const char *json), TdError *error)
{
    if (!save || !request || !receive) return td_fail(error, "Invalid DM request.");
    char facts[4097];
    if (fixture_path) {
        FILE *file = fopen(fixture_path, "rb");
        if (!file) return td_fail(error, "Cannot read continuity fixture.");
        size_t n = fread(facts, 1, sizeof facts, file);
        bool valid = n && n < sizeof facts && !ferror(file) && !memchr(facts, 0, n);
        fclose(file);
        if (!valid) return td_fail(error, "Invalid continuity fixture.");
        facts[n] = 0;
    }

    TdCampaign campaign = {0};
    TdGameView view;
    TdError internal = {0};
    char *result = NULL;
    bool ok = td_dm_begin(&campaign, save, false);
    if (ok) ok = td_load_game_view(&campaign, &view, &internal);
    if (ok && fixture_path) ok = td_dm_allows_fixture(campaign.db);
    if (ok) ok = td_dm_project(campaign.db, &view, !strcmp(request, "checkpoint") ? "resume" : request,
                               fixture_path ? facts : NULL, &result);
    sqlite3_close(campaign.db);
    if (!ok) return td_fail(error, "Cannot read DM snapshot. Check request, save version and continuity match.");
    receive(result);
    sqlite3_free(result);
    return true;
}
