#include "game_internal.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

bool td_encounter_migrate(sqlite3 *db, TdError *error)
{
    const char *sql =
        "CREATE TABLE npc_combatant ("
        " id TEXT PRIMARY KEY, name TEXT NOT NULL, location_id TEXT NOT NULL REFERENCES world_record(id),"
        " hp INTEGER NOT NULL CHECK(hp BETWEEN 0 AND max_hp), max_hp INTEGER NOT NULL CHECK(max_hp>0),"
        " base_ac INTEGER NOT NULL, dexterity INTEGER NOT NULL, attack INTEGER NOT NULL,"
        " damage_sides INTEGER NOT NULL, damage_bonus INTEGER NOT NULL,"
        " slots_one INTEGER NOT NULL CHECK(slots_one>=0), slots_three INTEGER NOT NULL CHECK(slots_three>=0),"
        " armor_until INTEGER NOT NULL DEFAULT 0,"
        " caster INTEGER NOT NULL CHECK(caster IN (0,1)), rat INTEGER NOT NULL CHECK(rat IN (0,1))"
        ");"
        "CREATE TABLE encounter ("
        " id INTEGER PRIMARY KEY CHECK(id=1), npc_id TEXT NOT NULL REFERENCES npc_combatant(id),"
        " turn INTEGER NOT NULL CHECK(turn IN (1,2)), npc_reaction INTEGER NOT NULL CHECK(npc_reaction IN (0,1)),"
        " player_bonus INTEGER NOT NULL CHECK(player_bonus IN (0,1))"
        ");"
        "ALTER TABLE play_state ADD slots_one INTEGER NOT NULL DEFAULT 0 CHECK(slots_one>=0);"
        "ALTER TABLE play_state ADD concentration_until INTEGER NOT NULL DEFAULT 0;"
        "INSERT INTO npc_combatant"
        " SELECT 'granary-rat','Giant Rat',CASE WHEN p.rat=2 THEN COALESCE("
        " (SELECT id FROM world_record WHERE kind='location' AND title='Orchard Ditch' LIMIT 1),g.id)"
        " ELSE g.id END,p.rat_hp,7,12,2,4,4,2,0,0,0,0,1"
        " FROM play_state AS p JOIN world_record AS g ON g.kind='location' AND g.title='Willowbank Granary';"
        "INSERT INTO encounter SELECT 1,n.id,p.fight,1,1 FROM play_state AS p JOIN npc_combatant AS n"
        " ON n.id='granary-rat' WHERE p.fight IN (1,2);"
        "ALTER TABLE play_state DROP COLUMN fight;"
        "ALTER TABLE play_state DROP COLUMN rat_hp;"
        "ALTER TABLE play_state DROP COLUMN rat;"
        "PRAGMA user_version=3;";
    return td_execute(db, sql, error);
}

bool td_tactics_migrate(sqlite3 *db, TdError *error)
{
    const char *sql =
        "ALTER TABLE npc_combatant ADD goal INTEGER NOT NULL DEFAULT 0 CHECK(goal BETWEEN 0 AND 2);"
        "UPDATE npc_combatant SET goal=CASE WHEN caster=1 OR rat=1 THEN 1 ELSE 0 END;"
        "ALTER TABLE encounter RENAME TO legacy_encounter;"
        "CREATE TABLE encounter (id INTEGER PRIMARY KEY CHECK(id=1),"
        " turn INTEGER NOT NULL CHECK(turn BETWEEN 0 AND 7), round INTEGER NOT NULL CHECK(round>=1));"
        "CREATE TABLE encounter_fighter ("
        " encounter_id INTEGER NOT NULL REFERENCES encounter(id) ON DELETE CASCADE,"
        " seat INTEGER NOT NULL CHECK(seat BETWEEN 0 AND 7),"
        " npc_id TEXT REFERENCES npc_combatant(id), initiative INTEGER NOT NULL,"
        " x INTEGER NOT NULL CHECK(x BETWEEN 1 AND 15), y INTEGER NOT NULL CHECK(y BETWEEN 1 AND 9),"
        " remaining INTEGER NOT NULL CHECK(remaining BETWEEN 0 AND 6),"
        " reaction INTEGER NOT NULL CHECK(reaction IN (0,1)), bonus INTEGER NOT NULL CHECK(bonus IN (0,1)),"
        " active INTEGER NOT NULL CHECK(active IN (0,1)),"
        " PRIMARY KEY(encounter_id,seat), UNIQUE(encounter_id,npc_id),"
        " CHECK((seat=0 AND npc_id IS NULL) OR (seat>0 AND npc_id IS NOT NULL)));"
        "INSERT INTO encounter SELECT id,turn-1,1 FROM legacy_encounter;"
        "INSERT INTO encounter_fighter SELECT id,0,NULL,CASE WHEN turn=1 THEN 1 ELSE 0 END,"
        " 3,4,6,1,player_bonus,1 FROM legacy_encounter;"
        "INSERT INTO encounter_fighter SELECT id,1,npc_id,CASE WHEN turn=2 THEN 1 ELSE 0 END,"
        " 4,4,6,npc_reaction,1,1 FROM legacy_encounter;"
        "WITH opening AS (SELECT dice,actor_id,instr(dice,' ') AS split"
        " FROM game_event WHERE action='fight' ORDER BY sequence DESC LIMIT 1)"
        " UPDATE encounter_fighter SET initiative=CASE WHEN seat=0 THEN"
        " CAST(substr(opening.dice,5,opening.split-5) AS INTEGER)+actor.dex/2-5"
        " ELSE CAST(substr(opening.dice,opening.split+5) AS INTEGER)+"
        " (SELECT dexterity FROM npc_combatant WHERE id=npc_id) END"
        " FROM opening JOIN actor ON actor.id=opening.actor_id"
        " WHERE opening.dice LIKE 'd20:% d20:%' AND opening.split>5;"
        "DROP TABLE legacy_encounter;"
        "PRAGMA user_version=4;";
    return td_execute(db, sql, error);
}

bool td_insert_npc(sqlite3 *db, const TdNpc *npc, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "INSERT INTO npc_combatant(id,name,location_id,hp,max_hp,base_ac,dexterity,attack,damage_sides,"
        " damage_bonus,slots_one,slots_three,armor_until,caster,rat,goal,second_slots,higher_slots,side,natural_kind)"
        " VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15,?16,?17,?18,?19,?20)";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, npc->id);
    td_bind_text(statement, 2, npc->name);
    td_bind_text(statement, 3, npc->location_id);
    const int numbers[] = {
        npc->hp, npc->max_hp, npc->base_ac, npc->dexterity, npc->attack, npc->damage_sides,
        npc->damage_bonus, npc->spell_slots[0], npc->spell_slots[2], npc->armor_until, npc->caster, npc->rat, npc->goal,
        npc->spell_slots[1], td_pack_spell_slots(npc->spell_slots, 3), npc->side, npc->natural_kind <= TD_FORM_GIANT_RAT ? npc->natural_kind : 0,
    };
    for (size_t i = 0; i < sizeof numbers / sizeof numbers[0]; ++i) {
        sqlite3_bind_int(statement, (int)i + 4, numbers[i]);
    }
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    /* Legacy saves constrain natural_kind to the original two beasts. */
    if (ok && npc->natural_kind > TD_FORM_GIANT_RAT) {
        if (!td_execute(db,"CREATE TABLE IF NOT EXISTS npc_body(id TEXT PRIMARY KEY REFERENCES"
                           " npc_combatant(id) ON DELETE CASCADE,kind INTEGER NOT NULL CHECK(kind IN (3,4)))",error)
            || !td_prepare(db,&statement,"INSERT INTO npc_body VALUES(?1,?2)",error)) return false;
        td_bind_text(statement,1,npc->id);
        sqlite3_bind_int(statement,2,npc->natural_kind);
        ok=td_step_done(db,statement,error);
        sqlite3_finalize(statement);
    }
    return ok;
}

bool td_seed_rat(sqlite3 *db, TdError *error)
{
    TdNpc rat = {.id = "granary-rat", .name = "Giant Rat", .hp = 7, .max_hp = 7, .base_ac = 12,
                 .dexterity = 2, .attack = 4, .damage_sides = 4, .damage_bonus = 2, .rat = true,
                 .goal = TD_GOAL_SURVIVE};
    return td_find_location(db, "Willowbank Granary", rat.location_id, error) && td_insert_npc(db, &rat, error);
}

bool td_lightning_defense_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db, "ALTER TABLE npc_combatant ADD lightning_defense INTEGER NOT NULL DEFAULT 0"
                      " CHECK(lightning_defense BETWEEN 0 AND 3);", error);
}

bool td_acid_defense_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db, "ALTER TABLE npc_combatant ADD acid_defense INTEGER NOT NULL DEFAULT 0"
                          " CHECK(acid_defense BETWEEN 0 AND 3);", error);
}

bool td_necrotic_defense_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db, "ALTER TABLE npc_combatant ADD necrotic_defense INTEGER NOT NULL DEFAULT 0"
                          " CHECK(necrotic_defense BETWEEN 0 AND 3);", error);
}

bool td_psychic_defense_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db, "ALTER TABLE npc_combatant ADD psychic_defense INTEGER NOT NULL DEFAULT 0"
                          " CHECK(psychic_defense BETWEEN 0 AND 3);", error);
}

bool td_thunder_defense_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db, "ALTER TABLE npc_combatant ADD thunder_defense INTEGER NOT NULL DEFAULT 0"
                          " CHECK(thunder_defense BETWEEN 0 AND 3);", error);
}

bool td_poison_defense_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db, "ALTER TABLE npc_combatant ADD poison_defense INTEGER NOT NULL DEFAULT 0"
                          " CHECK(poison_defense BETWEEN 0 AND 3);", error);
}

bool td_npc_load(sqlite3 *db, const char *id, TdNpc *npc, bool *found, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT id,name,location_id,hp,max_hp,base_ac,dexterity,attack,damage_sides,damage_bonus,"
        " slots_one,slots_three,armor_until,caster,rat,goal,defenses | (radiant_defense << 8) | (lightning_defense << 10) | (cold_defense << 12) | (necrotic_defense << 14) | (acid_defense << 16) | (psychic_defense << 18) | (thunder_defense << 20) | (poison_defense << 22) | (slashing_defense << 24),"
        " EXISTS (SELECT 1 FROM npc_journey WHERE npc_id=?1 AND travelling=1),second_slots,higher_slots,petrified,caltrops_wound,side,(SELECT walk FROM familiar_bond WHERE spirit=?1),"
        " (SELECT invisible FROM familiar_bond WHERE spirit=?1),natural_kind"
        " FROM npc_combatant WHERE id=?1";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, id);
    int status = sqlite3_step(statement);
    *found = status == SQLITE_ROW;
    if (*found) {
        snprintf(npc->id, sizeof npc->id, "%s", td_column_text(statement, 0));
        snprintf(npc->name, sizeof npc->name, "%s", td_column_text(statement, 1));
        snprintf(npc->location_id, sizeof npc->location_id, "%s", td_column_text(statement, 2));
        npc->hp = sqlite3_column_int(statement, 3);
        npc->max_hp = sqlite3_column_int(statement, 4);
        npc->base_ac = sqlite3_column_int(statement, 5);
        npc->dexterity = sqlite3_column_int(statement, 6);
        npc->attack = sqlite3_column_int(statement, 7);
        npc->damage_sides = sqlite3_column_int(statement, 8);
        npc->damage_bonus = sqlite3_column_int(statement, 9);
        npc->spell_slots[0] = sqlite3_column_int(statement, 10);
        npc->spell_slots[2] = sqlite3_column_int(statement, 11);
        npc->armor_until = sqlite3_column_int(statement, 12);
        npc->caster = sqlite3_column_int(statement, 13) != 0;
        npc->rat = sqlite3_column_int(statement, 14) != 0;
        npc->goal = sqlite3_column_int(statement, 15);
        npc->defenses = (unsigned)sqlite3_column_int(statement, 16);
        npc->travelling = sqlite3_column_int(statement, 17) != 0;
        npc->spell_slots[1] = sqlite3_column_int(statement, 18);
        td_unpack_spell_slots(sqlite3_column_int(statement, 19), npc->spell_slots, 3);
        npc->petrified = sqlite3_column_int(statement, 20) != 0;
        npc->caltrops_wound = sqlite3_column_int(statement, 21) != 0;
        npc->side = sqlite3_column_int(statement, 22);
        npc->familiar_walk = sqlite3_column_int(statement, 23);
        npc->invisible = sqlite3_column_int(statement, 24) != 0;
        npc->natural_kind = sqlite3_column_int(statement, 25);
    }
    bool ok = *found || status == SQLITE_DONE || td_fail(error, "Campaign database: %s", sqlite3_errmsg(db));
    sqlite3_finalize(statement);
    if (ok && *found && !npc->natural_kind &&
        sqlite3_table_column_metadata(db,"main","npc_body","kind",NULL,NULL,NULL,NULL,NULL)==SQLITE_OK) {
        if (!td_prepare(db,&statement,"SELECT kind FROM npc_body WHERE id=?1",error)) return false;
        td_bind_text(statement,1,id);
        status=sqlite3_step(statement);
        if (status==SQLITE_ROW) npc->natural_kind=sqlite3_column_int(statement,0);
        ok=status==SQLITE_DONE || (status==SQLITE_ROW && td_form_rule(npc->natural_kind));
        sqlite3_finalize(statement);
    }
    return ok;
}

bool td_npc_update(sqlite3 *db, const TdNpc *npc, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, "UPDATE npc_combatant SET location_id=?2,hp=?3,slots_one=?4,"
                                    " slots_three=?5,second_slots=?6,higher_slots=?7,petrified=?8,caltrops_wound=?9 WHERE id=?1", error)) return false;
    td_bind_text(statement, 1, npc->id);
    td_bind_text(statement, 2, npc->location_id);
    sqlite3_bind_int(statement, 3, npc->hp);
    sqlite3_bind_int(statement, 4, npc->spell_slots[0]);
    sqlite3_bind_int(statement, 5, npc->spell_slots[2]);
    sqlite3_bind_int(statement, 6, npc->spell_slots[1]);
    sqlite3_bind_int(statement, 7, td_pack_spell_slots(npc->spell_slots, 3));
    sqlite3_bind_int(statement, 8, npc->petrified);
    sqlite3_bind_int(statement, 9, npc->caltrops_wound);
    bool ok = td_step_done(db, statement, error) && (sqlite3_changes(db) == 1
        || td_fail(error, "Could not update that NPC."));
    sqlite3_finalize(statement);
    if (!ok || !npc->familiar_walk) return ok;
    if (!td_prepare(db, &statement, "UPDATE familiar_bond SET invisible=?2 WHERE spirit=?1", error)) return false;
    td_bind_text(statement, 1, npc->id);
    sqlite3_bind_int(statement, 2, npc->invisible && npc->hp && !npc->petrified);
    ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    return ok;
}

int td_npc_ac(const TdNpc *npc, int seconds)
{
    return npc->armor_until > seconds ? 13 + npc->dexterity : npc->base_ac;
}

static bool current_seconds(sqlite3 *db, int *seconds, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, "SELECT COALESCE((SELECT seconds FROM play_state WHERE id=1),63600)",
                    error)) return false;
    bool ok = sqlite3_step(statement) == SQLITE_ROW;
    if (ok) *seconds = sqlite3_column_int(statement, 0);
    else td_fail(error, "Campaign database: %s", sqlite3_errmsg(db));
    sqlite3_finalize(statement);
    return ok;
}

bool td_npc_profile(TdNpc *out, const char *id, const char *name, const char *profile,
                    int hp, int first_slots, int third_slots, TdError *error)
{
    if (!td_valid_id(id) || !strcmp(id, "granary-rat") || !name[0] || strlen(name) > TD_MAX_NAME) {
        return td_fail(error, "Invalid or reserved NPC ID or name.");
    }
    TdNpc npc = {0};
    int first_max = 0, third_max = 0;
    if (!strcmp(profile, "archmage")) {
        npc = (TdNpc){.max_hp = 99, .base_ac = 12, .dexterity = 2, .attack = 6, .damage_sides = 4,
                      .damage_bonus = 2, .caster = true, .goal = TD_GOAL_SURVIVE};
        td_full_caster_slots(18, npc.spell_slots);
        first_max = 4;
        third_max = 3;
    } else if (!strcmp(profile, "guard")) {
        npc = (TdNpc){.max_hp = 11, .base_ac = 16, .dexterity = 1, .attack = 3, .damage_sides = 6,
                      .damage_bonus = 1};
    } else {
        TdFormKind kind = td_form_kind(profile);
        for (TdFormKind body=TD_BODY_JELLY; td_form_rule(body); ++body)
            if (!strcmp(profile,td_form_rule(body)->slug)) kind=body;
        const TdFormRule *rule = td_form_rule(kind);
        if (!rule) return td_fail(error, "Unknown NPC profile.");
        npc = (TdNpc){.natural_kind = kind, .max_hp = rule->hp, .base_ac = rule->ac,
                      .dexterity = rule->saves[TD_DEX], .attack = rule->attack,
                      .damage_sides = rule->sides, .damage_bonus = rule->bonus};
    }
    if (hp < -1 || hp > npc.max_hp || first_slots < -1 || first_slots > first_max
        || third_slots < -1 || third_slots > third_max) {
        return td_fail(error, "NPC HP or spell slots exceed the profile's limits.");
    }
    strcpy(npc.id, id);
    strcpy(npc.name, name);
    npc.hp = hp < 0 ? npc.max_hp : hp;
    npc.spell_slots[0] = first_slots < 0 ? (npc.caster ? 3 : 0) : first_slots;
    npc.spell_slots[2] = third_slots < 0 ? (npc.caster ? 2 : 0) : third_slots;

    *out = npc;
    return true;
}

bool td_place_profile(sqlite3 *db, TdNpc *npc, const char *location_id, int seconds, TdError *error)
{
    strcpy(npc->location_id, location_id);
    if (npc->caster) {
        const int duration = 8 * 3600;
        npc->armor_until = seconds > INT_MAX - duration ? INT_MAX : seconds + duration;
    }
    return td_insert_npc(db, npc, error);
}

bool td_game_add_npc(TdCampaign *campaign, const char *id, const char *name, const char *location,
                    const char *profile, int hp, int first_slots, int third_slots, TdError *error)
{
    TdNpc npc;
    if (!td_npc_profile(&npc, id, name, profile, hp, first_slots, third_slots, error)) return false;
    sqlite3 *db = campaign->db;
    if (!td_execute(db, "BEGIN IMMEDIATE", error)) return false;
    int seconds;
    sqlite3_stmt *reserved = NULL;
    bool ok = td_prepare(db, &reserved, "SELECT 1 FROM expedition_member WHERE npc_id=?1", error);
    if (ok) {
        td_bind_text(reserved, 1, id);
        ok = sqlite3_step(reserved) == SQLITE_DONE || td_fail(error, "NPC ID reserved by expedition.");
    }
    sqlite3_finalize(reserved);
    char place[TD_LOCATION_ID_SIZE];
    ok = ok && td_find_location(db, location, place, error) && current_seconds(db, &seconds, error);
    return td_close_transaction(db, ok && td_place_profile(db, &npc, place, seconds, error)
        && td_market_seed(campaign, &npc, location, error), error);
}

static bool load_npc_view(sqlite3 *db, const char *id, TdNpcView *view, TdError *error)
{
    TdNpc npc;
    bool found;
    int seconds;
    if (!td_npc_load(db, id, &npc, &found, error) || !current_seconds(db, &seconds, error)) return false;
    if (!found) return td_fail(error, "No NPC with ID '%s'.", id);

    *view = (TdNpcView){.hp=npc.hp, .max_hp=npc.max_hp, .armor_class=td_npc_ac(&npc, seconds),
                       .first_slots=npc.spell_slots[0], .third_slots=npc.spell_slots[2], .travelling=npc.travelling,
                       .petrified=npc.petrified, .caltrops_wound=npc.caltrops_wound, .side=npc.side};
    memcpy(view->spell_slots, npc.spell_slots, sizeof view->spell_slots);
    view->prepared_spells = td_known_spells(npc.caster, 0);
    strcpy(view->id, npc.id);
    strcpy(view->name, npc.name);
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT title,COALESCE((SELECT f.reaction AND NOT EXISTS"
        " (SELECT 1 FROM encounter_condition c WHERE c.encounter_id=f.encounter_id AND c.target=f.seat AND c.kind IN (1,4,10))"
        " FROM encounter_fighter f WHERE f.npc_id=?2 AND f.active=1),1),"
        " EXISTS(SELECT 1 FROM encounter_fighter f JOIN encounter_condition c"
        " ON c.encounter_id=f.encounter_id AND c.target=f.seat WHERE f.npc_id=?2 AND f.active=1 AND c.kind=10),"
        " (SELECT following FROM travel_party WHERE npc_id=?2) FROM world_record WHERE id=?1";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, npc.location_id);
    td_bind_text(statement, 2, id);
    bool ok = sqlite3_step(statement) == SQLITE_ROW;
    if (ok) {
        snprintf(view->location, sizeof view->location, "%s", td_column_text(statement, 0));
        view->travel_member = sqlite3_column_type(statement, 3) != SQLITE_NULL;
        view->following = sqlite3_column_int(statement, 3) != 0;
        view->petrified |= sqlite3_column_int(statement, 2) != 0;
        view->reaction_available = npc.hp > 0 && !npc.petrified && sqlite3_column_int(statement, 1);
        snprintf(view->goal, sizeof view->goal, "%s", td_goal_name(npc.goal));
    } else td_fail(error, "Could not read the NPC location.");
    sqlite3_finalize(statement);
    return ok;
}

bool td_game_npc(TdCampaign *campaign, const char *id, TdNpcView *view, TdError *error)
{
    sqlite3 *db = campaign->db;
    if (!td_execute(db, "BEGIN", error)) return false;
    return td_close_transaction(db, load_npc_view(db, id, view, error), error);
}

static const char *const goals[] = {"hold", "survive", "hunt"};

const char *td_goal_name(int goal)
{
    return goal >= 0 && goal <= TD_GOAL_HUNT ? goals[goal] : "unknown";
}

bool td_game_npc_goal(TdCampaign *campaign, const char *id, const char *goal, TdError *error)
{
    int index = 0;
    while (index <= TD_GOAL_HUNT && strcmp(goals[index], goal)) ++index;
    if (index > TD_GOAL_HUNT) return td_fail(error, "Use the hold, survive, or hunt goal.");
    sqlite3 *db = campaign->db;
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, "UPDATE npc_combatant SET goal=?2 WHERE id=?1", error)) return false;
    td_bind_text(statement, 1, id);
    sqlite3_bind_int(statement, 2, index);
    bool ok = td_step_done(db, statement, error) && (sqlite3_changes(db) == 1
        || td_fail(error, "No NPC with ID '%s'.", id));
    sqlite3_finalize(statement);
    return ok;
}

bool td_game_npc_side(TdCampaign *campaign, const char *id, TdCombatSide side, TdError *error)
{
    if (!td_valid_id(id) || (side != TD_SIDE_PARTY && side != TD_SIDE_HOSTILE))
        return td_fail(error, "Name an NPC and use the party or hostile combat side.");
    sqlite3 *db = campaign->db;
    sqlite3_stmt *statement = NULL;
    const char *sql = "UPDATE npc_combatant SET side=?2 WHERE id=?1 AND NOT EXISTS(SELECT 1 FROM familiar_bond WHERE spirit=?1)"
                      " AND NOT EXISTS(SELECT 1 FROM travel_party WHERE npc_id=?1)"
                      " AND NOT EXISTS(SELECT 1 FROM encounter_fighter WHERE npc_id=?1)";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, id);
    sqlite3_bind_int(statement, 2, side);
    bool ok = td_step_done(db, statement, error) && (sqlite3_changes(db) == 1
        || td_fail(error, "That NPC is absent, in the travel party or already in an encounter."));
    sqlite3_finalize(statement);
    return ok;
}

const char *td_damage_type_name(TdDamageType type)
{
    static const char *const types[] = {
        [TD_BLUDGEONING] = "bludgeoning", [TD_PIERCING] = "piercing", [TD_FORCE] = "force", [TD_FIRE] = "fire",
        [TD_RADIANT] = "radiant", [TD_LIGHTNING] = "lightning", [TD_COLD] = "cold", [TD_NECROTIC] = "necrotic",
        [TD_ACID] = "acid", [TD_PSYCHIC] = "psychic", [TD_THUNDER] = "thunder", [TD_POISON] = "poison",
        [TD_SLASHING] = "slashing",
    };
    return type < TD_DAMAGE_TYPES ? types[type] : NULL;
}

bool td_game_npc_defense(TdCampaign *campaign, const char *id, const char *type, const char *defense,
                         TdError *error)
{
    static const char *const defenses[] = {
        [TD_NORMAL_DAMAGE] = "normal", [TD_RESISTANCE] = "resistance",
        [TD_IMMUNITY] = "immunity", [TD_VULNERABILITY] = "vulnerability",
    };
    int t = 0, d = 0;
    while (t < TD_DAMAGE_TYPES && strcmp(td_damage_type_name(t), type)) ++t;
    while (d <= TD_VULNERABILITY && strcmp(defenses[d], defense)) ++d;
    if (t == TD_DAMAGE_TYPES || d > TD_VULNERABILITY) return td_fail(error, "Unknown damage type or defense.");
    sqlite3 *db = campaign->db;
    sqlite3_stmt *statement = NULL;
    const char *sql = "UPDATE npc_combatant SET defenses=(defenses & ~?2) | ?3 WHERE id=?1";
    if (t == TD_RADIANT) sql = "UPDATE npc_combatant SET radiant_defense=?3 WHERE id=?1";
    if (t == TD_SLASHING) sql = "UPDATE npc_combatant SET slashing_defense=?3 WHERE id=?1";
    if (t == TD_POISON) sql = "UPDATE npc_combatant SET poison_defense=?3 WHERE id=?1";
    if (t == TD_THUNDER) sql = "UPDATE npc_combatant SET thunder_defense=?3 WHERE id=?1";
    if (t == TD_PSYCHIC) sql = "UPDATE npc_combatant SET psychic_defense=?3 WHERE id=?1";
    if (t == TD_ACID) sql = "UPDATE npc_combatant SET acid_defense=?3 WHERE id=?1";
    if (t == TD_NECROTIC) sql = "UPDATE npc_combatant SET necrotic_defense=?3 WHERE id=?1";
    if (t == TD_COLD) sql = "UPDATE npc_combatant SET cold_defense=?3 WHERE id=?1";
    if (t == TD_LIGHTNING) sql = "UPDATE npc_combatant SET lightning_defense=?3 WHERE id=?1";
    if (!td_prepare(db, &statement, sql,
                    error)) return false;
    td_bind_text(statement, 1, id);
    int shift = t >= TD_RADIANT ? 0 : 2 * t;
    sqlite3_bind_int(statement, 2, 3 << shift);
    sqlite3_bind_int(statement, 3, d << shift);
    bool ok = td_step_done(db, statement, error) && (sqlite3_changes(db) == 1
        || td_fail(error, "No NPC with ID '%s'.", id));
    sqlite3_finalize(statement);
    return ok;
}

bool td_local_npcs(sqlite3 *db, const char *location, char *display, size_t size, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT COALESCE(group_concat(entry,', '),'') FROM (SELECT"
        " name || ' (' || id || ')' || CASE WHEN hp=0 THEN ' [dead]' WHEN petrified THEN ' [Petrified]' ELSE '' END AS entry"
        " FROM npc_combatant n WHERE location_id=?1 AND rat=0 AND NOT" TD_SCOUT_REMOTE
        " AND NOT EXISTS (SELECT 1 FROM npc_journey j WHERE j.npc_id=n.id AND j.travelling=1)"
        " ORDER BY name,id)";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, location);
    bool ok = sqlite3_step(statement) == SQLITE_ROW;
    if (ok) snprintf(display, size, "%s", td_column_text(statement, 0));
    else td_fail(error, "Could not read the NPCs at this location.");
    sqlite3_finalize(statement);
    return ok;
}

/* Presence policy for noncombat actor selection; board geometry belongs to combat queries. */
bool td_npc_presence_check(sqlite3 *db, const TdPlayState *state, TdActorRef target,
                            TdNpcPresenceCheck *check, TdError *error)
{
    if (!db || !state || !check || target.kind != TD_NPC_ACTOR || !td_valid_id(target.id))
        return td_fail(error, "A presence query needs a valid NPC reference, state, database and output.");
    *check = (TdNpcPresenceCheck){0};
    if (!td_npc_load(db, target.id, &check->npc, &check->found, error)) return false;
    if (check->found) {
        check->alive = check->npc.hp > 0;
        check->travelling = check->npc.travelling;
        check->same_location = !strcmp(check->npc.location_id, state->location_id);
        if (check->same_location && !td_scout_together(db, target.id, &check->same_location, error)) return false;
    }
    check->rejection = !check->found ? TD_TARGET_REJECT_NOT_FOUND
        : !check->alive ? TD_TARGET_REJECT_NOT_ACTIVE
        : check->travelling || !check->same_location ? TD_TARGET_REJECT_OUT_OF_REACH
        : TD_TARGET_REJECT_NONE;
    check->eligible = check->rejection == TD_TARGET_REJECT_NONE;
    if (!check->eligible) {
        TdTargetRef ref = {.kind = TD_TARGET_ACTOR, .actor = target};
        td_error_set_target_candidate(error, &ref, check->rejection);
    }
    return true;
}
