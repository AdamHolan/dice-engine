#include "game_internal.h"

#include <string.h>

/* Developer receipts own request matching and randomness. This optional table
   freezes only the player projection, which cannot be rebuilt from later state. */
static bool lookup(sqlite3 *db, const char *id, char **body)
{
    sqlite3_stmt *s = NULL;
    if (!td_prepare(db, &s, "SELECT body FROM dm_receipt WHERE id=?1", NULL)) return false;
    td_bind_text(s, 1, id);
    int status = sqlite3_step(s);
    if (status == SQLITE_ROW && sqlite3_column_text(s, 0))
        *body = sqlite3_mprintf("%s", sqlite3_column_text(s, 0));
    sqlite3_finalize(s);
    return status == SQLITE_DONE || *body;
}

bool td_dm_receipt(const char *save, const char *id, void (*receive)(const char *), TdError *error)
{
    if (error) *error = (TdError){0};
    TdCampaign campaign = {0};
    char *body = NULL;
    bool ok = save && receive && td_valid_id(id) && td_dm_begin(&campaign, save, false)
        && lookup(campaign.db, id, &body) && body;
    sqlite3_close(campaign.db);
    if (ok) receive(body);
    sqlite3_free(body);
    return ok || td_fail(error, "DM receipt unavailable.");
}

bool td_dm_receipts(sqlite3 *db)
{
    return td_execute(db, "CREATE TABLE IF NOT EXISTS dm_receipt("
                      "id TEXT PRIMARY KEY,body TEXT NOT NULL CHECK(json_valid(body)))", NULL);
}

bool td_dm_store(sqlite3 *db, const char *id, const char *body)
{
    sqlite3_stmt *s = NULL;
    if (!td_prepare(db, &s, "INSERT INTO dm_receipt(id,body) VALUES(?1,?2)", NULL)) return false;
    td_bind_text(s, 1, id);
    td_bind_text(s, 2, body);
    bool ok = td_step_done(db, s, NULL) && sqlite3_changes(db) == 1;
    sqlite3_finalize(s);
    return ok;
}

/* Reject collisions across the two independent developer command histories.
   A legacy event without its original public projection cannot be adopted. */
static bool available(sqlite3 *db, const char *id, bool check, bool replay, bool social)
{
    sqlite3_stmt *s = NULL;
    if (!td_prepare(db, &s, "SELECT EXISTS(SELECT 1 FROM game_event WHERE id=?1),"
                    " EXISTS(SELECT 1 FROM check_event WHERE id=?1),"
                    " EXISTS(SELECT 1 FROM dm_receipt WHERE id=?1 AND body->>'$.action'='social')", NULL)) return false;
    td_bind_text(s, 1, id);
    bool ok = sqlite3_step(s) == SQLITE_ROW && sqlite3_column_int(s, check) == replay
        && !sqlite3_column_int(s, !check)
        && sqlite3_column_int(s, 2) == (replay && social);
    sqlite3_finalize(s);
    return ok;
}

/* All variable text goes through SQLite JSON escaping. Field names are constants. */
typedef struct {
    sqlite3_str *out;
    sqlite3_stmt *quote;
    bool failed;
} Receipt;

static void text_field(Receipt *r, const char *key, const char *value)
{
    sqlite3_stmt *s = r->quote;
    if (sqlite3_bind_text(s, 1, value, -1, SQLITE_TRANSIENT) == SQLITE_OK
        && sqlite3_step(s) == SQLITE_ROW && sqlite3_column_text(s, 0))
        sqlite3_str_appendf(r->out, ",\"%s\":%s", key, sqlite3_column_text(s, 0));
    else r->failed = true;
    sqlite3_reset(s);
}

static const char *boolean(bool b) { return b ? "true" : "false"; }

static void check_fields(Receipt *r, const TdCheck *check, const TdCheckResult *result)
{
    text_field(r, "skill", td_skill_name(check->skill));
    if (check->passive) {
        sqlite3_str_appendall(r->out, ",\"passive\":true");
        int shift = result->total - result->modifier - 10;
        if (shift) sqlite3_str_appendf(r->out, ",\"shift\":%d", shift);
    } else {
        sqlite3_str_appendf(r->out, ",\"roll\":%d", result->kept);
        if (result->second) sqlite3_str_appendf(r->out, ",\"dice\":[%d,%d]", result->first, result->second);
    }
    sqlite3_str_appendf(r->out, ",\"modifier\":%d,\"total\":%d,\"dc\":%d,\"success\":%s",
                        result->modifier, result->total, check->dc, boolean(result->success));
}

/* Reuse the read interface's public snapshot for inventory and outstanding work.
   Compare by display name so split/merged stacks do not manufacture transfers. */
static bool changes(sqlite3 *db, Receipt *r, const char *before, const char *after)
{
    static const char sql[] =
        "WITH counts AS (SELECT value->>1 name,-(value->>2) n FROM json_each(?1,'$.inventory.items')"
        " UNION ALL SELECT value->>1,value->>2 FROM json_each(?2,'$.inventory.items')),"
        " delta AS (SELECT name,sum(n) n FROM counts GROUP BY name HAVING sum(n)<>0)"
        " SELECT json_group_array(json_array(name,n)),"
        " CASE WHEN ?1->'$.work' IS NOT ?2->'$.work' THEN ?2->'$.work' END,"
        " CASE WHEN ?1->'$.inventory.equipped' IS NOT ?2->'$.inventory.equipped'"
        " THEN ?2->'$.inventory.equipped' END,"
        " CASE WHEN ?1->'$.illusion' IS NOT ?2->'$.illusion' THEN coalesce(?2->'$.illusion','null') END,"
        " CASE WHEN coalesce(?1->'$.party','[]')<>?2->'$.party' THEN ?2->'$.party' END FROM delta";
    sqlite3_stmt *s = NULL;
    if (!td_prepare(db, &s, sql, NULL)) return false;
    td_bind_text(s, 1, before);
    td_bind_text(s, 2, after);
    bool ok = sqlite3_step(s) == SQLITE_ROW;
    const char *keys[] = {"items", "work", "equipped", "illusion", "party"};
    for (int i = 0; ok && i < 5; ++i) {
        const char *v = td_column_text(s, i);
        if (v && *v && (i || strcmp(v, "[]"))) sqlite3_str_appendf(r->out, ",\"%s\":%s", keys[i], v);
    }
    sqlite3_finalize(s);
    return ok;
}

/* Compare only fighters the player saw. A surviving fighter that disappears
   from view carries no information about damage, direction or destination. */
static bool visible_health(sqlite3 *db, const TdGameView *view, int *hp)
{
    for (size_t i = 0; i < view->combatant_count; ++i) {
        const TdCombatantView *f = &view->combatants[i];
        if (f->player || !f->visible_to_player) continue;
        TdNpc npc;
        bool found;
        if (!td_npc_load(db, f->id, &npc, &found, NULL) || !found) return false;
        hp[i] = npc.hp;
    }
    return true;
}

static bool impacts(sqlite3 *db, Receipt *r, const TdGameView *before, const TdGameView *after,
                    const int *hp)
{
    bool any = false;
    if (strcmp(before->location, after->location)) return true;
    for (size_t i = 0; i < before->combatant_count; ++i) {
        const TdCombatantView *f = &before->combatants[i];
        if (f->player || !f->visible_to_player) continue;
        bool found;
        TdNpc npc;
        if (!td_npc_load(db, f->id, &npc, &found, NULL)) return false;
        if (!found || npc.hp == hp[i]) continue;
        bool seen = false;
        for (size_t j = 0; j < after->combatant_count; ++j)
            if (after->combatants[j].visible_to_player && !strcmp(after->combatants[j].id, f->id))
                seen = true;
        if (!seen && npc.hp) continue;
        sqlite3_str_appendall(r->out, any ? "," : ",\"effects\":[");
        any = true;
        sqlite3_str_appendf(r->out, "{\"hpDelta\":%d", npc.hp - hp[i]);
        text_field(r, "name", f->name);
        if (!npc.hp) sqlite3_str_appendall(r->out, ",\"defeated\":true");
        sqlite3_str_appendall(r->out, "}");
    }
    if (any) sqlite3_str_appendall(r->out, "]");
    return true;
}

static void combat_fields(Receipt *r, const TdGameView *v)
{
    sqlite3_str_appendf(r->out, ",\"combat\":%s", boolean(v->in_combat));
    if (!v->in_combat) return;
    if (v->readied[0]) {
        text_field(r, "readied", v->readied);
        sqlite3_str_appendf(r->out, ",\"reactionPending\":%s", boolean(v->reaction_pending));
    }
    sqlite3_str_appendf(r->out, ",\"round\":%d,\"visible\":[", v->round);
    bool comma = false;
    for (size_t i = 0; i < v->combatant_count; ++i) {
        const TdCombatantView *f = &v->combatants[i];
        if (!f->player && !f->visible_to_player) continue;
        sqlite3_str_appendf(r->out, "%s{\"at\":[%d,%d],\"initiative\":%d", comma ? "," : "",
                            f->x, f->y, f->initiative);
        comma = true;
        text_field(r, "name", f->player ? "self" : f->name);
        if (f->current) sqlite3_str_appendall(r->out, ",\"turn\":true");
        if (f->player) sqlite3_str_appendf(r->out, ",\"feet\":%d,\"spent\":%s,\"reaction\":%s",
            f->movement_feet, boolean(f->action_spent), boolean(f->reaction_available));
        if (f->player && f->current && v->resource_turns)
            sqlite3_str_appendf(r->out, ",\"bonus\":%s,\"disengaged\":%s,\"canSurge\":%s,\"offhand\":%s",
                boolean(f->bonus_available), boolean(f->disengaged), boolean(v->can_surge), boolean(v->offhand_ready));
        if (f->helped_player_attack) sqlite3_str_appendall(r->out, ",\"helpForYou\":true");
        if (f->prone) sqlite3_str_appendall(r->out, ",\"prone\":true");
        if (f->restrained) sqlite3_str_appendall(r->out, ",\"restrained\":true");
        if (f->paralyzed) sqlite3_str_appendall(r->out, ",\"paralyzed\":true");
        if (f->petrified) sqlite3_str_appendall(r->out, ",\"petrified\":true");
        if (f->frightened) sqlite3_str_appendall(r->out, ",\"frightened\":true");
        if (f->form_name) text_field(r, "form", f->form_name);
        sqlite3_str_appendall(r->out, "}");
    }
    sqlite3_str_appendall(r->out, "]");
}

/* Whitelist fields rather than copying nested target references, candidate
   diagnostics, private movements or the complete dice stream. */
static bool outcomes(sqlite3 *db, Receipt *r, const TdGameResult *game, const TdGameView *before)
{
    static const char sql[] =
        "WITH hit AS (SELECT coalesce(?1->'$.weapon_attack',?1->'$.melee',"
        " ?1->'$.spell_attack_result') h)"
        " SELECT CASE WHEN h->>'$.source.kind'='player' OR h->>'$.target.kind'='player'"
        " THEN json_object('total',coalesce(h->>'$.attack_total',h->>'$.total'),"
        " 'hit',json(h->'$.hit'),'critical',json(h->'$.critical'),'damage',h->>'$.damage',"
        " 'againstSelf',json(iif(h->>'$.target.kind'='player','true','false'))) END,"
        " coalesce(?1->'$.tool_check',?1->'$.save',?1->'$.check'),"
        " CASE WHEN ?1->>'$.countered' THEN json_quote('countered') ELSE ?1->'$.cast.status' END,"
        " ?1->'$.shove.won',?1->'$.sneak_attack.damage',"
        " (SELECT json_group_array(json_patch('{}',json_object('event',value->>'$.type',"
        " 'condition',value->>'$.condition','total',value->>'$.total','dc',value->>'$.dc',"
        " 'successes',value->>'$.successes','failures',value->>'$.failures','disease',value->>'$.disease')))"
        " FROM json_each(?1,'$.condition_events') WHERE value->>'$.target'=?1->>'$.actor'),"
        " ?1->>'$.escaped', ?1->>'$.grant_payment', ?1->'$.teleport', ?1->'$.ward', ?1->'$.invisibleSeconds', ?1->'$.wrath',?1->'$.sharedSight', CASE WHEN ?1->>'$.action'='hide' THEN ?1->>'$.stealthTotal' END,"
        " CASE WHEN ?1->>'$.action'='search' THEN ?1->'$.searchResult' END,"
        " CASE WHEN ?1->>'$.action' IN ('attack','shoot') THEN ?1->'$.guess' END,"
        " CASE WHEN ?1->>'$.chain.reactionSpent' THEN json_patch('{\"reactionSpent\":true}',"
        " CASE WHEN ?1->>'$.chain.observed' THEN json_object('hit',json(h->'$.hit'),"
        " 'critical',json(h->'$.critical'),'damage',h->>'$.damage') ELSE '{}' END) END,?1->>'$.interrupted',?1->'$.service',?1->'$.crossing',?1->'$.pressure',?1->'$.lot',"
        " ?1->'$.offhand',?1->'$.protection',?1->'$.weaponRerolls',"
        " CASE WHEN ?1->>'$.healing.ability'='second-wind' THEN json_object("
        " 'amount',?1->>'$.healing.rolled_amount','restored',?1->>'$.healing.restored',"
        " 'status',?1->>'$.healing.status','bonusSpent',json(?1->'$.healing.bonusSpent')) END FROM hit";
    sqlite3_stmt *s = NULL;
    if (!td_prepare(db, &s, sql, NULL)) return false;
    td_bind_text(s, 1, game->details);
    bool ok = sqlite3_step(s) == SQLITE_ROW;
    const char *keys[] = {"attack", "check", "cast", "shoveWon", "sneakDamage"};
    for (int i = 0; ok && i < 5; ++i) {
        const char *v = td_column_text(s, i);
        if (v) sqlite3_str_appendf(r->out, ",\"%s\":%s", keys[i], v);
    }
    if (ok) {
        if (sqlite3_column_type(s, 10) != SQLITE_NULL)
            sqlite3_str_appendf(r->out, ",\"invisibleSeconds\":%d", sqlite3_column_int(s, 10));
        if (sqlite3_column_type(s, 25) != SQLITE_NULL)
            sqlite3_str_appendf(r->out, ",\"healing\":%s", td_column_text(s, 25));
        const char *style_keys[] = {"offhand", "protection", "weaponRerolls"};
        for (int i = 0; i < 3; ++i)
            if (sqlite3_column_type(s, 22+i) != SQLITE_NULL)
                sqlite3_str_appendf(r->out, ",\"%s\":%s", style_keys[i], td_column_text(s, 22+i));
        if (sqlite3_column_type(s, 21) != SQLITE_NULL)
            sqlite3_str_appendf(r->out, ",\"lot\":%s", td_column_text(s, 21));
        if (sqlite3_column_type(s, 20) != SQLITE_NULL)
            sqlite3_str_appendf(r->out, ",\"pressure\":%s", td_column_text(s, 20));
        if (sqlite3_column_type(s, 19) != SQLITE_NULL)
            sqlite3_str_appendf(r->out, ",\"crossing\":%s", td_column_text(s, 19));
        if (sqlite3_column_type(s, 18) != SQLITE_NULL)
            sqlite3_str_appendf(r->out, ",\"service\":%s", td_column_text(s, 18));
        if (sqlite3_column_int(s, 17)) sqlite3_str_appendall(r->out, ",\"interrupted\":true");
        const char *chain = td_column_text(s, 16);
        if (chain) sqlite3_str_appendf(r->out, ",\"chain\":%s", chain);
        const char *guess = td_column_text(s, 15);
        if (guess) sqlite3_str_appendf(r->out, ",\"guess\":%s", guess);
        const char *search = td_column_text(s, 14);
        if (search) sqlite3_str_appendf(r->out, ",\"searchResult\":%s", search);
        if (sqlite3_column_type(s, 13) != SQLITE_NULL)
            sqlite3_str_appendf(r->out, ",\"stealthTotal\":%d", sqlite3_column_int(s, 13));
        const char *shared = td_column_text(s, 12);
        if (shared) sqlite3_str_appendf(r->out, ",\"sharedSight\":%s", shared);
        const char *wrath = td_column_text(s, 11);
        if (wrath) sqlite3_str_appendf(r->out, ",\"wrath\":%s", wrath);
        const char *ward = td_column_text(s, 9);
        if (ward) sqlite3_str_appendf(r->out, ",\"ward\":%s", ward);
        const char *teleport = td_column_text(s, 8);
        if (teleport) sqlite3_str_appendf(r->out, ",\"teleport\":%s", teleport);
        const char *payment = td_column_text(s, 7);
        if (payment) text_field(r, "grantPayment", payment);
        const char *conditions = td_column_text(s, 5);
        if (conditions && strcmp(conditions, "[]"))
            sqlite3_str_appendf(r->out, ",\"conditions\":%s", conditions);
        if (sqlite3_column_int(s, 6) && before->player_turn)
            sqlite3_str_appendall(r->out, ",\"contactBroken\":true");
        if (sqlite3_column_int(s, 6))
            for (size_t i = 0; i < before->combatant_count; ++i) {
                const TdCombatantView *f = &before->combatants[i];
                if (f->current && !f->player && f->visible_to_player)
                    text_field(r, "event", "An opponent disengages and escapes.");
            }
    }
    sqlite3_finalize(s);
    return ok;
}

/* Only describe state differences for props the scene view exposes.
   A destination outside the visible set must not be inferred from a link. */
static void prop_fields(Receipt *r, const TdGameView *a, const TdGameView *b)
{
    if (!a->has_scene || !b->has_scene || strcmp(a->location, b->location)
        || a->in_combat || b->in_combat) return;
    bool any = false;
    for (size_t i = 0; i < b->prop_count; ++i) {
        const TdScenePropView *p = &b->props[i], *old = NULL;
        for (size_t j = 0; j < a->prop_count; ++j)
            if (!strcmp(a->props[j].id, p->id)) old = &a->props[j];
        if (!old || (old->lit == p->lit && old->wet == p->wet && old->water_open == p->water_open
            && old->burning == p->burning && old->hp == p->hp && old->moved == p->moved
            && old->x == p->x && old->y == p->y)) continue;
        sqlite3_str_appendall(r->out, any ? "," : ",\"props\":[");
        any = true;
        sqlite3_str_appendf(r->out, "{\"lit\":%s,\"wet\":%s", boolean(p->lit), boolean(p->wet));
        text_field(r, "name", p->name);
        if (p->water_control) sqlite3_str_appendf(r->out, ",\"open\":%s", boolean(p->water_open));
        if (p->flammable) sqlite3_str_appendf(r->out, ",\"burning\":%s", boolean(p->burning));
        if (p->moved) sqlite3_str_appendf(r->out, ",\"at\":[%d,%d]", p->x, p->y);
        if (p->hp != old->hp) sqlite3_str_appendf(r->out, ",\"hp\":%d", p->hp);
        sqlite3_str_appendall(r->out, "}");
    }
    if (any) sqlite3_str_appendall(r->out, "]");
}

static void game_fields(Receipt *r, const TdGameCommand *cmd, const TdGameResult *result,
                        const TdGameView *before, const TdGameView *after)
{
    const char *action = cmd->action;
    prop_fields(r, before, after);
    if (strcmp(before->familiar, after->familiar)) text_field(r, "familiar", after->familiar);
    if (after->has_pocket && (before->pocket_seconds != after->pocket_seconds
        || before->pocket_spent != after->pocket_spent))
        sqlite3_str_appendf(r->out, ",\"respite\":{\"spent\":%d,\"remaining\":%d}",
                            after->pocket_spent, after->pocket_seconds);
    if (strcmp(before->location, after->location)) text_field(r, "location", after->location);
    if (*after->scene_area && (strcmp(before->scene_area, after->scene_area)
        || strcmp(before->location, after->location))) text_field(r, "area", after->scene_area);
    if (after->has_scene && (before->scene_lit != after->scene_lit || !before->has_scene))
        sqlite3_str_appendf(r->out, ",\"lit\":%s", boolean(after->scene_lit));
    if (strcmp(before->contract, after->contract)) text_field(r, "contract", after->contract);
    if (after->hp != before->hp)
        sqlite3_str_appendf(r->out, ",\"hpDelta\":%d,\"hp\":%d", after->hp - before->hp, after->hp);
    if (after->copper != before->copper)
        sqlite3_str_appendf(r->out, ",\"cpDelta\":%d,\"cp\":%d", after->copper - before->copper, after->copper);
    if (after->armor_class != before->armor_class)
        sqlite3_str_appendf(r->out, ",\"ac\":%d", after->armor_class);
    if (after->action_surge_available != before->action_surge_available)
        sqlite3_str_appendf(r->out, ",\"actionSurge\":%d", after->action_surge_available);
    if (after->second_wind_available != before->second_wind_available)
        sqlite3_str_appendf(r->out, ",\"secondWind\":%d", after->second_wind_available);
    if (after->hit_dice != before->hit_dice)
        sqlite3_str_appendf(r->out, ",\"hitDice\":%d", after->hit_dice);
    if (after->death_successes != before->death_successes || after->death_failures != before->death_failures)
        sqlite3_str_appendf(r->out, ",\"deathSaves\":[%d,%d]", after->death_successes, after->death_failures);
    if (after->concentrating != before->concentrating ||
        (after->concentrating && strcmp(after->concentration_name, before->concentration_name)))
        text_field(r, "concentration", after->concentrating ? after->concentration_name : "ended");
    for (int i = 0; i < TD_SPELL_LEVELS; ++i)
        if (after->spell_slots[i] != before->spell_slots[i])
            sqlite3_str_appendf(r->out, ",\"slots%d\":%d", i+1, after->spell_slots[i]);
    if (before->in_combat || after->in_combat) combat_fields(r, after);

    /* Only reviewed, local narration. A generic enemy escape can describe an
       unseen destination or falsely assume injury. Never forward it here. */
    const char *safe[] = {"inspect", "search", "save", "tool-check", "accept", "report",
                          "take-job", "deliver", "load-cart", "decline-job", "haggle", "ask-witness",
                          "equip", "equip-two", "equip-off", "unequip", "attune", "unattune", "short-rest", "long-rest",
                          "recruit", "stay", "follow", "dismiss", "shift-prop", "haul-prop", "douse-prop", "lift", "push", "drag"};
    for (size_t i = 0; i < sizeof safe / sizeof *safe; ++i)
        if (!strcmp(action, safe[i])) {
            text_field(r, "event", result->message);
            if (*result->dice) text_field(r, "dice", result->dice);
        }
    if (!strcmp(action, "examine-prop")) {
        const char *description = "You see no such object here.";
        for (size_t i = 0; i < before->prop_count; ++i)
            if (!strcmp(before->props[i].id, cmd->target)) description = result->message;
        text_field(r, "event", description);
    }
    if (!strcmp(action, "secure")) text_field(r, "event", "The grate is fitted and the grain is safe.");
}

/* NPC evidence never changes the public projection, even on success. */
static bool investigation_fields(sqlite3 *db, Receipt *r, const char *id)
{
    sqlite3_stmt *s=NULL;
    if (!td_prepare(db,&s,"SELECT g.details->>'$.explorationTotal',f.content FROM game_event g"
        " LEFT JOIN dm_fact f ON f.id=g.id AND f.kind='sighting' AND f.fact->>'$.audience[0]'='player'"
        " WHERE g.id=?1",NULL)) return false;
    td_bind_text(s,1,id);
    bool ok=sqlite3_step(s)==SQLITE_ROW;
    if (ok && sqlite3_column_type(s,0)!=SQLITE_NULL)
        sqlite3_str_appendf(r->out,",\"investigationTotal\":%d",sqlite3_column_int(s,0));
    if (ok && sqlite3_column_text(s,1))
        sqlite3_str_appendf(r->out,",\"finding\":%s",td_column_text(s,1));
    sqlite3_finalize(s);
    return ok;
}

static bool resolve(TdCampaign *campaign, const TdGameCommand *game, const TdCheck *check,
                    const char *id, char **body, TdError *internal)
{
    sqlite3 *db = campaign->db;
    TdGameView before = {0}, after;
    TdGameResult result = {0};
    int hp[TD_FIGHTERS_MAX] = {0};
    TdCheckResult roll = {0};
    bool social = game && game->action && !strcmp(game->action, "social");
    if (!available(db, id, check || social, *body != NULL, social)) return false;
    TdSocialAttempt attempt = {0};
    if (social) {
        if (!td_social_prepare(db, game, *body != NULL, &attempt)) return false;
        check = &attempt.check;
        game = NULL;
    }
    bool start = game && game->action && !strcmp(game->action, "start");
    bool replay = *body != NULL;
    char *old = NULL, *now = NULL;
    if (!replay && !start) {
        if (!td_load_game_view(campaign, &before, internal)) return false;
        if (check && (!check->actor_id || strcmp(before.actor_id, check->actor_id))) return false;
        if (social && (before.in_combat || before.hp <= 0 || before.petrified || before.reaction_pending))
            return false;
        if (game && (!visible_health(db, &before, hp) || !td_dm_project(db, &before, "resume", NULL, &old))) return false;
    }
    TdSocialReply reply = {0};
    bool ok = check ? td_check_submit_in_transaction(campaign, check, NULL, NULL, &roll, internal)
                    : td_game_submit_in_transaction(campaign, game, &result, internal);
    ok = ok && (check ? roll.replayed : result.replayed) == replay;
    if (replay) return ok;
    if (ok && social) ok = td_social_record(db, &before, &attempt, &roll, &reply);
    if (ok && game) ok = td_load_game_view(campaign, &after, internal)
        && td_dm_project(db, &after, "resume", NULL, &now);
    Receipt r = {0};
    if (ok) ok = td_prepare(db, &r.quote, "SELECT json_quote(?1)", internal);
    if (ok) {
        r.out = sqlite3_str_new(db);
        const TdGameView *v = check ? &before : &after;
        sqlite3_str_appendf(r.out, "{\"id\":\"%s\",\"action\":\"%s\",\"elapsed\":%d",
            id, social ? "social" : check ? "check" : game->action, start ? 0 : v->seconds - before.seconds);
        const char *next = td_dm_next(db, v);
        if (next) text_field(&r, "next", next);
        else r.failed = true;
        if (check) {
            check_fields(&r, check, &roll);
            if (social) {
                text_field(&r, "response", reply.response);
                if (*reply.statement) text_field(&r, "statement", reply.statement);
                if (*reply.speaker) text_field(&r, "speaker", reply.speaker);
                if (reply.reported) sqlite3_str_appendall(r.out, ",\"reported\":true");
                if (*reply.reported_speaker) text_field(&r, "reportedSpeaker", reply.reported_speaker);
            }
        }
        else {
            sqlite3_str_appendf(r.out, ",\"day\":%d,\"time\":\"%02d:%02d:%02d\"",
                1 + v->seconds/86400, v->seconds/3600%24, v->seconds/60%60, v->seconds%60);
            game_fields(&r, game, &result, &before, &after);
            if (!strcmp(game->action,"investigate") && !strncmp(game->target,"player ",7))
                ok=investigation_fields(db,&r,id);
            ok = ok && changes(db, &r, old ? old : "{}", now) && outcomes(db, &r, &result, &before)
                && impacts(db, &r, &before, &after, hp);
        }
        sqlite3_str_appendall(r.out, "}");
        *body = sqlite3_str_finish(r.out);
        ok = ok && !r.failed && *body && td_dm_store(db, id, *body);
    }
    sqlite3_finalize(r.quote);
    sqlite3_free(old);
    sqlite3_free(now);
    return ok;
}

bool td_dm_act(const char *save, const char *catalog_path, const TdGameCommand *game,
               const TdCheck *check, void (*receive)(const char *), TdError *error)
{
    if (error) *error = (TdError){0};
    if (!save || !receive || !!game == !!check) return td_fail(error, "Invalid DM request.");
    const char *id = check ? check->id : game->id;
    TdCampaign campaign = {0};
    TdError internal = {0};
    char *body = NULL;
    bool ok = td_valid_id(id) && td_dm_begin(&campaign, save, true);
    if (ok) {
        ok = td_dm_receipts(campaign.db)
            && lookup(campaign.db, id, &body)
            && (body || !catalog_path || !*catalog_path || td_campaign_use_catalog(&campaign, catalog_path, &internal))
            && resolve(&campaign, game, check, id, &body, &internal);
        ok = td_close_transaction(campaign.db, ok, &internal);
    }
    td_catalog_close(campaign.catalog);
    sqlite3_close(campaign.db);
    if (ok) receive(body);
    sqlite3_free(body);
    return ok || td_fail(error, "DM action rejected. Check action, actor, request ID and current state.");
}
