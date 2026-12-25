#include "game_internal.h"

#include <stdio.h>
#include <string.h>

bool td_target_ref_json(const TdTargetRef *target, char *json, size_t capacity)
{
    int written;
    if (!target || !json || !capacity) return false;
    switch (target->kind) {
    case TD_TARGET_ACTOR:
        if ((target->actor.kind != TD_PLAYER_ACTOR && target->actor.kind != TD_NPC_ACTOR)
            || !target->actor.id[0]) return false;
        written = snprintf(json, capacity, "{\"kind\":\"%s\",\"id\":\"%s\"}",
                           target->actor.kind == TD_NPC_ACTOR ? "npc" : "player", target->actor.id);
        break;
    case TD_TARGET_PROP:
        if (!target->scene[0] || !target->id[0]) return false;
        written = snprintf(json, capacity,
                           "{\"kind\":\"prop\",\"scene\":\"%s\",\"id\":\"%s\"}",
                           target->scene, target->id);
        break;
    case TD_TARGET_POINT:
        if (!target->scene[0]) return false;
        written = snprintf(json, capacity,
                           "{\"kind\":\"point\",\"scene\":\"%s\",\"x\":%d,\"y\":%d}",
                           target->scene, target->x, target->y);
        break;
    default:
        return false;
    }
    return written >= 0 && (size_t)written < capacity;
}

void td_error_set_target_candidate(TdError *error, const TdTargetRef *target,
                                   TdTargetRejection rejection)
{
    if (!error || !target || rejection == TD_TARGET_REJECT_NONE) return;
    error->has_target_candidate = true;
    error->target_candidate = (TdTargetCandidate){
        .target = *target, .decision = TD_TARGET_CANDIDATE_REJECTED, .result_index = -1,
    };
    error->target_rejection = rejection;
}

TdReceiptOwnerState td_receipt_owner_enter(TdPlayDice *dice, TdReceiptRef ref)
{
    TdReceiptOwnerState previous = dice->receipt_owner;
    dice->receipt_owner = (TdReceiptOwnerState){.active = true, .ref = ref};
    return previous;
}

void td_receipt_owner_leave(TdPlayDice *dice, TdReceiptOwnerState previous)
{
    dice->receipt_owner = previous;
}

bool td_receipt_ownership_add(TdPlayDice *dice, TdReceiptRef parent, TdReceiptRef child, TdError *error)
{
    if (dice->receipt_ownership_count >= TD_RECEIPT_OWNERSHIP_MAX)
        return td_fail(error, "The receipt ownership limit was exceeded.");
    dice->receipt_ownership[dice->receipt_ownership_count++] = (TdReceiptOwnership){parent, child};
    return true;
}

bool td_game_migrate(sqlite3 *db, TdError *error)
{
    const char *sql =
        "CREATE TABLE play_state ("
        " id INTEGER PRIMARY KEY CHECK(id=1),"
        " actor_id TEXT NOT NULL REFERENCES actor(id), location_id TEXT NOT NULL REFERENCES world_record(id),"
        " seconds INTEGER NOT NULL CHECK(seconds>=0), copper INTEGER NOT NULL CHECK(copper>=0),"
        " hp INTEGER NOT NULL CHECK(hp>=0 AND hp<=max_hp), max_hp INTEGER NOT NULL CHECK(max_hp>0),"
        " armor_class INTEGER NOT NULL, job INTEGER NOT NULL CHECK(job BETWEEN 0 AND 2),"
        " secured_at INTEGER NOT NULL CHECK(secured_at>=-1), found_culvert INTEGER NOT NULL CHECK(found_culvert IN (0,1)),"
        " rat INTEGER NOT NULL CHECK(rat BETWEEN 0 AND 2), rat_hp INTEGER NOT NULL CHECK(rat_hp BETWEEN 0 AND 7),"
        " fight INTEGER NOT NULL CHECK(fight BETWEEN 0 AND 2), stew_stock INTEGER NOT NULL CHECK(stew_stock>=0)"
        ");"
        "CREATE TABLE inventory (name TEXT PRIMARY KEY, quantity INTEGER NOT NULL CHECK(quantity>0));"
        "CREATE TABLE game_event ("
        " sequence INTEGER PRIMARY KEY, id TEXT NOT NULL UNIQUE, actor_id TEXT NOT NULL REFERENCES actor(id),"
        " action TEXT NOT NULL, target TEXT NOT NULL, manual_dice TEXT NOT NULL,"
        " message TEXT NOT NULL, dice TEXT NOT NULL"
        ");"
        "PRAGMA user_version=2;";
    return td_execute(db, sql, error);
}

/* Successful commands and their outcomes commit together. Interrupted rests
 * leave the previous resource decision in force, even after a restart. */
static bool load_fighter_uses(sqlite3 *db, TdPlayState *state, TdError *error)
{
    if (state->actor.character_class != TD_FIGHTER) return true;
    sqlite3_stmt *row = NULL;
    if (!td_prepare(db, &row,
        "SELECT action,details->>'$.second_wind',details->>'$.action_surge' FROM game_event"
        " WHERE actor_id=?1 AND (action IN ('second-wind','action-surge','admin-edit') OR"
        " (action IN ('short-rest','long-rest') AND coalesce(details->>'$.interrupted',0)=0))"
        " ORDER BY sequence DESC", error)) return false;
    td_bind_text(row, 1, state->actor.id);
    /* Read back to a completed rest or until every use has been accounted for. */
    state->second_wind_spent = state->action_surge_spent = false;
    int status;
    while ((status = sqlite3_step(row)) == SQLITE_ROW) {
        const char *action = td_column_text(row, 0);
        if (td_rest_action(action)) break;
        /* An edit snapshots both uses. More recent uses still take precedence. */
        if (!strcmp(action,"admin-edit")) {
            state->second_wind_spent |= !sqlite3_column_int(row,1);
            state->action_surge_spent |= !sqlite3_column_int(row,2);
            break;
        }
        if (!strcmp(action, "second-wind")) state->second_wind_spent = true;
        if (!strcmp(action, "action-surge")) state->action_surge_spent = true;
        if (state->second_wind_spent && (!td_has_action_surge(&state->actor) || state->action_surge_spent)) break;
    }
    sqlite3_finalize(row);
    return status == SQLITE_ROW || status == SQLITE_DONE || td_fail(error, "Could not recover Fighter uses.");
}

bool td_load_turn_flags(sqlite3 *db, TdPlayState *state, TdError *error)
{
    sqlite3_stmt *row = NULL;
    if (!td_prepare(db, &row,
        "SELECT details->>'$.turn_flags' FROM game_event ORDER BY sequence DESC LIMIT 1", error)) return false;
    int status = sqlite3_step(row);
    state->turn_flags = status == SQLITE_ROW ? sqlite3_column_int(row, 0) : 0;
    sqlite3_finalize(row);
    return status == SQLITE_ROW || status == SQLITE_DONE || td_fail(error, "Cannot read current turn.");
}

static bool load_play_state(TdCampaign *campaign, TdPlayState *state, bool *present, TdError *error)
{
    /* Optional subsystems (e.g. a vessel) may have no row for this actor. */
    *state = (TdPlayState){0};
    sqlite3 *db = campaign->db;
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT actor_id, location_id, title, seconds, copper, hp, max_hp, armor_class, job,"
        " secured_at, found_culvert, stew_stock, slots_one, concentration_until, death_successes, death_failures,"
        " slots_three, slots_two, hit_dice, last_long_rest, caster_loadout, concentration_kind,higher_slots,petrified,caltrops_wound"
        ",(SELECT target FROM game_event WHERE action='start' AND game_event.actor_id=play_state.actor_id LIMIT 1)"
        ",g.spent,g.marked,g.ability,g.transfer,t.points,t.expires,t.cold"
        ",(SELECT json_type(document,'$.treedaleStart') IS NOT NULL FROM workshop)"
        " FROM play_state LEFT JOIN spell_grants g ON g.actor=play_state.actor_id"
        " LEFT JOIN temporary_hp t ON t.actor=play_state.actor_id JOIN world_record ON world_record.id=location_id WHERE play_state.id=1";
    if (!td_prepare(db, &statement, sql, error)) return false;
    int status = sqlite3_step(statement);
    *present = status == SQLITE_ROW;
    char actor_id[TD_MAX_ACTOR_ID + 1];
    if (*present) {
        snprintf(actor_id, sizeof actor_id, "%s", td_column_text(statement, 0));
        snprintf(state->location_id, sizeof state->location_id, "%s", td_column_text(statement, 1));
        snprintf(state->place, sizeof state->place, "%s", td_column_text(statement, 2));
        state->seconds = sqlite3_column_int(statement, 3);
        state->copper = sqlite3_column_int(statement, 4);
        state->hp = sqlite3_column_int(statement, 5);
        state->max_hp = sqlite3_column_int(statement, 6);
        state->armor_class = sqlite3_column_int(statement, 7);
        state->job = sqlite3_column_int(statement, 8);
        state->secured_at = sqlite3_column_int(statement, 9);
        state->found_culvert = sqlite3_column_int(statement, 10) != 0;
        state->stew_stock = sqlite3_column_int(statement, 11);
        state->spell_slots[0] = sqlite3_column_int(statement, 12);
        state->concentration_until = sqlite3_column_int(statement, 13);
        state->death_successes = sqlite3_column_int(statement, 14);
        state->death_failures = sqlite3_column_int(statement, 15);
        state->spell_slots[2] = sqlite3_column_int(statement, 16);
        state->spell_slots[1] = sqlite3_column_int(statement, 17);
        state->hit_dice = sqlite3_column_int(statement, 18);
        state->last_long_rest = sqlite3_column_int(statement, 19);
        state->caster_loadout = sqlite3_column_int(statement, 20) != 0;
        state->concentration = sqlite3_column_int(statement, 21);
        td_unpack_spell_slots(sqlite3_column_int(statement, 22), state->spell_slots, 3);
        state->petrified = sqlite3_column_int(statement, 23) != 0;
        state->caltrops_wound = sqlite3_column_int(statement, 24) != 0;
        const char *start = td_column_text(statement, 25);
        state->spent_grants = sqlite3_column_int(statement, 26);
        const char *marked = td_column_text(statement, 27);
        if (marked) snprintf(state->mark.target, sizeof state->mark.target, "%s", marked);
        state->mark.ability = sqlite3_column_int(statement, 28);
        state->mark.transfer = sqlite3_column_int(statement, 29);
        state->ward.points = sqlite3_column_int(statement, 30);
        state->ward.expires = sqlite3_column_int(statement, 31);
        state->ward.cold = sqlite3_column_int(statement, 32);
        state->independent = sqlite3_column_int(statement, 33) != 0;
        state->profile = start ? td_caster_profile(start) : NULL;
        if (start && *start && strcmp(start, "caster") && !state->profile && !td_fighter_start(start).skills) {
            sqlite3_finalize(statement);
            return td_fail(error, "Missing pinned starting profile.");
        }
    }
    bool ok = status == SQLITE_ROW || status == SQLITE_DONE
        || td_fail(error, "Campaign database: %s", sqlite3_errmsg(db));
    sqlite3_finalize(statement);
    return ok && (!*present || (td_actor_get(campaign, actor_id, &state->actor, error)
        && load_fighter_uses(db, state, error) && td_zone_load(db, state, error)
        && td_load_held_spell(db, state, error) && td_load_bless(db, state, error)));
}

bool td_game_advance_saved_clock(sqlite3 *db, TdError *error)
{
    TdCampaign campaign = {.db = db};
    TdPlayState state;
    bool present;
    if (!load_play_state(&campaign, &state, &present, error)) return false;
    if (!present) return true;
    TdGameCommand command = {0};
    TdGameResult result = {0};
    TdPlayDice dice = {.command = &command, .result = &result};
    return td_world_tick(db, &state, &dice, error);
}

bool td_save_play_state(sqlite3 *db, const TdPlayState *state, bool first, TdError *error)
{
    const char *insert =
        "INSERT INTO play_state(id,actor_id,location_id,seconds,copper,hp,max_hp,armor_class,"
        " job,secured_at,found_culvert,stew_stock,slots_one,concentration_until,death_successes,death_failures,"
        " slots_three,slots_two,hit_dice,last_long_rest,caster_loadout,concentration_kind,higher_slots,petrified,caltrops_wound)"
        " VALUES (1,?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15,?16,?17,?18,?19,?20,?21,?22,?23,?24)";
    const char *update =
        "UPDATE play_state SET location_id=?2,seconds=?3,copper=?4,hp=?5,max_hp=?6,armor_class=?7,"
        " job=?8,secured_at=?9,found_culvert=?10,stew_stock=?11,slots_one=?12,concentration_until=?13,"
        " death_successes=?14,death_failures=?15,slots_three=?16,slots_two=?17,"
        " hit_dice=?18,last_long_rest=?19,caster_loadout=?20,concentration_kind=?21,higher_slots=?22,petrified=?23,caltrops_wound=?24"
        " WHERE id=1 AND actor_id=?1";
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, first ? insert : update, error)) return false;
    td_bind_text(statement, 1, state->actor.id);
    td_bind_text(statement, 2, state->location_id);
    bool encounter_effect = state->concentration == TD_HELD_SPELL || state->concentration == TD_BLESS;
    const int values[] = {
        state->seconds, state->copper, state->hp, state->max_hp, state->armor_class, state->job,
        state->secured_at, state->found_culvert, state->stew_stock, state->spell_slots[0],
        encounter_effect ? 0 : state->concentration_until, state->death_successes, state->death_failures, state->spell_slots[2], state->spell_slots[1],
        state->hit_dice, state->last_long_rest, state->caster_loadout,
        encounter_effect ? TD_CONCENTRATION_NONE : state->concentration,
        td_pack_spell_slots(state->spell_slots, 3), state->petrified, state->caltrops_wound,
    };
    for (size_t i = 0; i < sizeof values / sizeof values[0]; ++i) {
        sqlite3_bind_int(statement, (int)i + 3, values[i]);
    }
    bool ok = td_step_done(db, statement, error) && (sqlite3_changes(db) == 1
             || td_fail(error, "The active campaign actor could not be updated."));
    sqlite3_finalize(statement);
    if (ok && state->profile && state->profile->grants[0]) {
        if (!td_prepare(db, &statement, "INSERT OR REPLACE INTO spell_grants VALUES(?1,?2,?3,?4,?5)", error))
            return false;
        td_bind_text(statement, 1, state->actor.id);
        sqlite3_bind_int(statement, 2, state->spent_grants);
        td_bind_text(statement, 3, state->mark.target);
        sqlite3_bind_int(statement, 4, state->mark.ability);
        sqlite3_bind_int(statement, 5, state->mark.transfer);
        ok = td_step_done(db, statement, error);
        sqlite3_finalize(statement);
    }
    if (ok && state->ward.expires) {
        int hp = td_temporary_hp(state);
        if (!td_prepare(db, &statement, hp ? "INSERT OR REPLACE INTO temporary_hp VALUES(?1,?2,?3,?4)"
                                          : "DELETE FROM temporary_hp WHERE actor=?1", error)) return false;
        td_bind_text(statement, 1, state->actor.id);
        if (hp) {
            sqlite3_bind_int(statement, 2, hp);
            sqlite3_bind_int(statement, 3, state->ward.expires);
            sqlite3_bind_int(statement, 4, state->ward.cold);
        }
        ok = td_step_done(db, statement, error);
        sqlite3_finalize(statement);
    }
    return ok && td_zone_save(db, state, error) && td_save_bless(db, state, error);
}

bool td_find_location(sqlite3 *db, const char *name, char id[TD_LOCATION_ID_SIZE], TdError *error)
{
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement,
                    "SELECT id FROM world_record WHERE kind='location' AND title=?1 COLLATE NOCASE",
                    error)) return false;
    td_bind_text(statement, 1, name);
    int status = sqlite3_step(statement);
    bool found = status == SQLITE_ROW;
    if (found) {
        int length = snprintf(id, TD_LOCATION_ID_SIZE, "%s", td_column_text(statement, 0));
        found = length >= 0 && length < TD_LOCATION_ID_SIZE && sqlite3_step(statement) == SQLITE_DONE;
    }
    sqlite3_finalize(statement);
    return found || td_fail(error, "Expected one location named '%s' in this workshop.", name);
}

bool td_route(sqlite3 *db, const char *from, const char *destination,
              char to[TD_LOCATION_ID_SIZE], char title[TD_MAX_NAME + 1], TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT dest.id,dest.title FROM world_record AS source"
        " JOIN json_each(source.body,'$.connections') AS route"
        " JOIN world_record AS dest ON dest.title=route.value"
        " WHERE source.id=?1 AND dest.kind='location' AND route.type='text'"
        " AND (?2='' OR dest.title=?2 COLLATE NOCASE OR dest.id=?2)"
        " ORDER BY route.key,dest.id LIMIT 1";
    if (!td_prepare(db, &statement, sql, error)) return false;
    sqlite3_bind_text(statement, 1, from, -1, SQLITE_TRANSIENT);
    td_bind_text(statement, 2, destination);
    int status = sqlite3_step(statement);
    bool ok = status == SQLITE_ROW;
    if (ok) {
        int id_size = snprintf(to, TD_LOCATION_ID_SIZE, "%s", td_column_text(statement, 0));
        int title_size = snprintf(title, TD_MAX_NAME + 1, "%s", td_column_text(statement, 1));
        ok = id_size >= 0 && id_size < TD_LOCATION_ID_SIZE && title_size >= 0 && title_size <= TD_MAX_NAME;
        if (!ok) td_fail(error, "The connected location's name or ID is too long.");
    } else if (status == SQLITE_DONE) {
        td_fail(error, "There is no direct route to %s.", destination[0] ? destination : "an exit");
    } else {
        td_fail(error, "Campaign database: %s", sqlite3_errmsg(db));
    }
    sqlite3_finalize(statement);
    return ok;
}

/* There is one active player per save. Combat sides and temporary summons
   are independent of this persistent agreement to travel together. */
static bool party_order(sqlite3 *db, const TdPlayState *state, const TdGameCommand *cmd,
                        TdGameResult *result, TdError *error)
{
    const char *id = cmd->target;
    TdNpc npc;
    bool found;
    if (!td_valid_id(id)) return td_fail(error, "Name one allied NPC.");
    if (!td_npc_load(db, id, &npc, &found, error)) return false;
    if (!found || npc.travelling || npc.side != TD_SIDE_PARTY || npc.familiar_walk || strcmp(npc.location_id,state->location_id))
        return td_fail(error, "Travel agreements require a local allied NPC.");
    bool together;
    if (!td_scout_together(db, id, &together, error)) return false;
    if (!together) return td_fail(error, "Meet that ally in the same area first.");
    bool join = !strcmp(cmd->action,"recruit"), follow = !strcmp(cmd->action,"follow");
    bool stay = !strcmp(cmd->action,"stay");
    if ((join || follow) && (!npc.hp || npc.petrified))
        return td_fail(error, "That ally cannot travel.");
    const char *sql = join ?
        "INSERT INTO travel_party(npc_id,following) SELECT ?1,1"
        " WHERE NOT EXISTS(SELECT 1 FROM npc_journey WHERE npc_id=?1)"
        " AND NOT EXISTS(SELECT 1 FROM familiar_bond WHERE spirit=?1)"
        " ON CONFLICT(npc_id) DO NOTHING" :
        stay ? "UPDATE travel_party SET following=0 WHERE npc_id=?1 AND following=1" :
        follow ? "UPDATE travel_party SET following=1 WHERE npc_id=?1 AND following=0" :
        "DELETE FROM travel_party WHERE npc_id=?1";
    sqlite3_stmt *stmt = NULL;
    if (!td_prepare(db, &stmt, sql, error)) return false;
    td_bind_text(stmt, 1, id);
    bool ok = td_step_done(db, stmt, error);
    sqlite3_finalize(stmt);
    if (!ok) return false;
    if (!sqlite3_changes(db)) return td_fail(error, "Check travel membership, order or scheduled journey.");
    if (follow && !td_execute(db,"DELETE FROM travel_separation WHERE npc_id IN"
                             " (SELECT npc_id FROM travel_party WHERE following)",error)) return false;
    if (!td_scout_pin(db, id, !join && !follow, error)) return false;
    snprintf(result->message, sizeof result->message, "%s %s.", npc.name,
             join ? "joins you" : stay ? "stays here" : follow ? "resumes following you" : "leaves the group");
    return true;
}

/* Combat movement has its own costs. Never grant a free withdrawal or
   silently pull a separated fighter through a closed route. */
static bool regroup_followers(sqlite3 *db, const char *location, TdError *error)
{
    sqlite3_stmt *stmt = NULL;
    if (!td_prepare(db, &stmt,
        "UPDATE travel_party SET following=0 WHERE following AND npc_id IN"
        " (SELECT n.id FROM travel_party t JOIN npc_combatant n ON t.npc_id=n.id"
        " WHERE n.location_id<>?1 OR n.hp=0 OR n.petrified OR" TD_SCOUT_REMOTE ")", error)) return false;
    td_bind_text(stmt, 1, location);
    bool ok = td_step_done(db, stmt, error);
    sqlite3_finalize(stmt);
    return ok && td_execute(db, "DELETE FROM scout_position WHERE npc IN"
                            " (SELECT npc_id FROM travel_party WHERE following)", error);
}

static bool move_followers(sqlite3 *db, const char *from, const char *to, TdError *error)
{
    sqlite3_stmt *stmt = NULL;
    /* A failed move rolls back the whole command, including every follower. */
    if (!td_prepare(db, &stmt,
        "UPDATE npc_combatant SET location_id=?2 WHERE location_id=?1 AND hp>0 AND NOT petrified"
        " AND id IN (SELECT npc_id FROM travel_party WHERE following)", error)) return false;
    td_bind_text(stmt, 1, from);
    td_bind_text(stmt, 2, to);
    bool ok = td_step_done(db, stmt, error);
    sqlite3_finalize(stmt);
    int moved = sqlite3_changes(db);
    if (!ok || !td_prepare(db, &stmt, "SELECT count(*) FROM travel_party WHERE following", error)) return false;
    ok = sqlite3_step(stmt)==SQLITE_ROW && sqlite3_column_int(stmt,0)==moved;
    sqlite3_finalize(stmt);
    return ok || td_fail(error, "A follower cannot travel. Have them stay or dismiss them first.");
}

static bool move_to(TdCampaign *campaign, TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    sqlite3 *db=campaign->db;
    const char *target=dice->command->target;
    if (!target[0]) return td_fail(error, "Name an exit to move through.");
    char destination[TD_LOCATION_ID_SIZE], place[TD_MAX_NAME + 1];
    int duration;
    if (!td_route(db, state->location_id, target, destination, place, error)
        || !td_walk_seconds(db, state->location_id, destination, &duration, error)
        || !td_pressure_begin(campaign,state,destination,dice,error)) return false;
    if (!td_scene_depart(db, state->location_id, destination, error)) return false;
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db,&q,"SELECT remaining FROM expedition_leg WHERE origin=?1 AND destination=?2",error))
        return false;
    td_bind_text(q,1,state->location_id);
    td_bind_text(q,2,destination);
    int rc = sqlite3_step(q);
    if (rc==SQLITE_ROW) duration = sqlite3_column_int(q,0);
    sqlite3_finalize(q);
    if (rc!=SQLITE_ROW && rc!=SQLITE_DONE) return td_fail(error,"Cannot read travel progress.");
    if (state->seconds > INT32_MAX - duration) return td_fail(error, "Travel exceeds the campaign clock.");
    strcpy(state->location_id, destination);
    strcpy(state->place, place);
    state->seconds += duration;
    return true;
}

static bool start_location(sqlite3 *db, TdPlayState *state, TdError *error)
{
    sqlite3_stmt *row = NULL;
    const char *sql =
        "SELECT w.id,w.title,json_extract(document,'$.treedaleStart.seconds'),"
        " json_extract(document,'$.treedaleStart.copper') FROM workshop LEFT JOIN world_record w"
        " ON w.kind='location' AND w.title=json_extract(document,'$.treedaleStart.location') COLLATE NOCASE"
        " WHERE json_type(document,'$.treedaleStart') IS NOT NULL";
    if (!td_prepare(db, &row, sql, error)) return false;
    int status = sqlite3_step(row);
    if (status == SQLITE_DONE) {
        sqlite3_finalize(row);
        return td_willowbank_start(db, state, error);
    }
    bool ok = status == SQLITE_ROW && sqlite3_column_type(row, 0) == SQLITE_TEXT;
    if (ok) {
        *state = (TdPlayState){.independent = true, .secured_at = -1,
            .seconds = sqlite3_column_int(row, 2), .copper = sqlite3_column_int(row, 3)};
        snprintf(state->location_id, sizeof state->location_id, "%s", td_column_text(row, 0));
        snprintf(state->place, sizeof state->place, "%s", td_column_text(row, 1));
        ok = sqlite3_step(row) == SQLITE_DONE;
    }
    sqlite3_finalize(row);
    return ok || td_fail(error, "Could not resolve the workshop starting location.");
}

bool td_add_inventory_quantity(sqlite3 *db, const char *item, int quantity, TdError *error)
{
    TdInventoryItem row = {.quantity = quantity};
    int length = snprintf(row.name, sizeof row.name, "%s", item);
    if (length < 1 || length >= (int)sizeof row.name) return td_fail(error, "Invalid inventory item name.");
    return td_inventory_add(db, &row, error);
}

bool td_add_inventory(sqlite3 *db, const char *item, TdError *error)
{
    return td_add_inventory_quantity(db, item, 1, error);
}

enum { MANUAL_DICE_TEXT = TD_GAME_DICE_MAX * 3 + 1 };

static bool valid_command(const TdGameCommand *command, char manual[MANUAL_DICE_TEXT], TdError *error)
{
    if (!td_valid_id(command->id) || !td_valid_id(command->actor_id) || !command->action
        || !td_valid_id(command->action) || !command->target
        || command->face_count > TD_GAME_DICE_MAX) {
        return td_fail(error, "Invalid play command.");
    }
    bool has_target_list = !strcmp(command->action, "investigate")
        || !strcmp(command->action, "cast") || !strcmp(command->action, "enemy-cast")
        || !strcmp(command->action, "npc-cast") || !strcmp(command->action, "fight")
        || !strcmp(command->action, "haul-prop") || !strcmp(command->action, "shoot");
    if (strlen(command->target) > (has_target_list ? TD_GAME_TARGET_MAX : TD_MAX_NAME))
        return td_fail(error, "Invalid play command.");
    size_t used = 0;
    for (size_t i = 0; i < command->face_count; ++i) {
        int face = command->faces[i];
        if (face < 1 || face > 20) return td_fail(error, "Manual dice must be between 1 and 20.");
        int written = snprintf(manual + used, MANUAL_DICE_TEXT - used, "%s%d", i ? "," : "", face);
        if (written < 0 || (size_t)written >= MANUAL_DICE_TEXT - used) return td_fail(error, "Too many manual dice.");
        used += (size_t)written;
    }
    return true;
}

static void read_result(sqlite3_stmt *statement, int column, TdGameResult *result)
{
    snprintf(result->message, sizeof result->message, "%s", td_column_text(statement, column));
    snprintf(result->dice, sizeof result->dice, "%s", td_column_text(statement, column + 1));
    snprintf(result->details, sizeof result->details, "%s", td_column_text(statement, column + 2));
}

static bool find_event(sqlite3 *db, const TdGameCommand *command, const char *manual,
                       bool *found, TdGameResult *result, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, "SELECT actor_id,action,target,manual_dice,message,dice,details"
                                    " FROM game_event WHERE id=?1", error)) return false;
    td_bind_text(statement, 1, command->id);
    int status = sqlite3_step(statement);
    *found = status == SQLITE_ROW;
    bool ok;
    if (*found) {
        ok = !strcmp(command->actor_id, td_column_text(statement, 0))
            && !strcmp(command->action, td_column_text(statement, 1))
            && !strcmp(command->target, td_column_text(statement, 2))
            && !strcmp(manual, td_column_text(statement, 3));
        if (ok) {
            read_result(statement, 4, result);
            result->replayed = true;
        } else {
            td_fail(error, "Play command ID '%s' already belongs to a different action.", command->id);
        }
    } else {
        ok = status == SQLITE_DONE || td_fail(error, "Campaign database: %s", sqlite3_errmsg(db));
    }
    sqlite3_finalize(statement);
    return ok;
}

static bool record_event(sqlite3 *db, const TdGameCommand *command, const char *manual,
                         const TdGameResult *result, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, "INSERT INTO game_event(id,actor_id,action,target,manual_dice,message,dice,details)"
                                    " VALUES(?1,?2,?3,?4,?5,?6,?7,?8)", error)) return false;
    const char *fields[] = {
        command->id, command->actor_id, command->action, command->target, manual,
        result->message, result->dice, result->details,
    };
    for (size_t i = 0; i < sizeof fields / sizeof fields[0]; ++i) td_bind_text(statement, (int)i + 1, fields[i]);
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    return ok;
}

static bool load_player_weapons(sqlite3 *db, TdPlayState *state, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT COALESCE(max(w='Quarterstaff' COLLATE NOCASE),0), COALESCE(max(w='Shortbow' COLLATE NOCASE),0),"
        " COALESCE(max(w='Rapier' COLLATE NOCASE),0), COALESCE(max(w='Dagger' COLLATE NOCASE),0)"
        " FROM (SELECT COALESCE(NULLIF(catalog_name,''),name) AS w FROM inventory WHERE unidentified=0)";
    if (!td_prepare(db, &statement, sql, error)) return false;
    int row = sqlite3_step(statement);
    if (row == SQLITE_ROW) {
        state->has_staff = sqlite3_column_int(statement, 0) != 0;
        state->has_bow = sqlite3_column_int(statement, 1) != 0;
        state->has_rapier = sqlite3_column_int(statement, 2) != 0;
        state->has_dagger = sqlite3_column_int(statement, 3) != 0;
    }
    sqlite3_finalize(statement);
    return row == SQLITE_ROW || td_fail(error, "Could not read the player's weapons.");
}

static bool load_combat_pace(TdCampaign *campaign, TdPlayState *state, TdEncounter *encounter, TdError *error)
{
    if (!td_load_read(campaign, state, &state->combat_load, &state->load_size, NULL, NULL, error)) return false;
    state->speed = state->combat_load.speed_feet / 5;
    state->heavy_load = state->combat_load.heavily_encumbered;
    if (encounter->count && !encounter->fighters[0].form.kind && encounter->fighters[0].remaining > state->speed)
        encounter->fighters[0].remaining = state->speed;
    return true;
}

bool td_load_current_state(TdCampaign *campaign, TdPlayState *state, bool *present, TdError *error)
{
    return load_play_state(campaign, state, present, error)
        && (!*present || (td_actor_effect_load(campaign->db, state->actor.id, &state->projected_effect, error)
            && td_pocket_load(campaign->db, state, error)));
}

static void effect_event(char text[320], const char *verb, const char *source, const TdActorEffect *effect)
{
    if (effect->kind) snprintf(text, 320,
        "{\"type\":\"effect-%s\",\"source\":\"%s\",\"target\":{\"kind\":\"%s\",\"id\":\"%s\"},"
        "\"effect\":\"%s\",\"expires\":%d}", verb, source,
        effect->target.kind == TD_NPC_ACTOR ? "npc" : "player", effect->target.id,
        td_concentration_name(effect->kind), effect->expires);
}

static bool append_pool_groups(char *json, size_t capacity, size_t *used,
                               const TdPoolGroupReceipt groups[2], size_t count,
                               const char *first_type, const char *second_type,
                               TdError *error)
{
    int written = snprintf(json + *used, capacity - *used, "\"pool_groups\":[");
    if (written < 0 || (size_t)written >= capacity - *used)
        return td_fail(error, "The damage pool receipt reached its size limit.");
    *used += (size_t)written;
    for (size_t i = 0; i < count; ++i) {
        written = snprintf(json + *used, capacity - *used,
            "%s{\"damage_type\":\"%s\",\"first_die\":%zu,\"dice\":%d,\"sides\":%d,\"bonus\":%d}",
            i ? "," : "", i ? second_type : first_type, groups[i].first_die,
            groups[i].count, groups[i].sides, groups[i].bonus);
        if (written < 0 || (size_t)written >= capacity - *used)
            return td_fail(error, "The damage pool receipt reached its size limit.");
        *used += (size_t)written;
    }
    written = snprintf(json + *used, capacity - *used, "]");
    if (written < 0 || (size_t)written >= capacity - *used)
        return td_fail(error, "The damage pool receipt reached its size limit.");
    *used += (size_t)written;
    return true;
}

static bool describe_area_cast(TdGameResult *result, const TdPlayState *state,
                               const TdAreaCast *cast, TdError *error)
{
    if (!cast->spell) return true;
    char *details = result->details;
    size_t used = strlen(details) - 1;
    size_t capacity = sizeof result->details;
    TdTargetRef origin = {.kind = TD_TARGET_POINT, .x = cast->origin.x, .y = cast->origin.y};
    TdTargetRef aim = {.kind = TD_TARGET_POINT, .x = cast->aim.x, .y = cast->aim.y};
    snprintf(origin.scene, sizeof origin.scene, "%s", state->location_id);
    snprintf(aim.scene, sizeof aim.scene, "%s", state->location_id);
    char origin_json[TD_LOCATION_ID_SIZE + 64], aim_json[TD_LOCATION_ID_SIZE + 64];
    if (!td_target_ref_json(&origin, origin_json, sizeof origin_json)
        || !td_target_ref_json(&aim, aim_json, sizeof aim_json))
        return td_fail(error, "Area cast has an invalid point reference.");
    used += (size_t)snprintf(details + used, capacity - used,
        ",\"area_cast\":{\"spell\":\"%s\",\"caster\":\"%s\",\"slot_level\":%d,"
             "\"origin\":[%d,%d],\"aim\":[%d,%d],"
             "\"origin_ref\":%s,\"aim_ref\":%s,"
             "\"damage_type\":\"%s\",\"damage_pool\":%d,",
             cast->spell, cast->caster, cast->level, cast->origin.x, cast->origin.y,
             cast->aim.x, cast->aim.y, origin_json, aim_json, cast->damage_type, cast->pool);
    if (cast->pool_group_count
        && !append_pool_groups(details, capacity, &used, cast->pool_groups, cast->pool_group_count,
                               cast->damage_type, cast->second_type ? cast->second_type : cast->damage_type,
                               error)) return false;
    if (cast->pool_group_count) {
        if (used >= capacity - 1) return td_fail(error, "The area cast receipt reached its size limit.");
        details[used++] = ',';
    }
    if (cast->countered_by[0]) {
        int written = snprintf(details + used, capacity - used,
                 "\"status\":\"countered\",\"counterspell\":{\"caster\":\"%s\",\"slot_level\":3},\"targets\":[]}}",
                 cast->countered_by);
        return (written >= 0 && (size_t)written < capacity - used)
            || td_fail(error, "The area cast receipt reached its size limit.");
    }
    if (cast->second_type)
        used += (size_t)snprintf(details + used, capacity - used,
            "\"damage_parts\":[{\"damage_type\":\"%s\",\"pool\":%d},{\"damage_type\":\"%s\",\"pool\":%d}],",
            cast->damage_type, cast->pool, cast->second_type, cast->second_pool);
    used += (size_t)snprintf(details + used, capacity - used,
                             "\"status\":\"resolved\",\"dc\":%d,\"save_ability\":\"%s\",\"targets\":[",
                             cast->dc, cast->save_ability);
    for (size_t i = 0; i < cast->hit_count; ++i) {
        const TdSpellSaveTarget *hit = &cast->hits[i];
        char total[24] = "null";
        if (hit->rolled) snprintf(total, sizeof total, "%d", hit->total);
        used += (size_t)snprintf(details + used, capacity - used,
                 "%s{\"id\":\"%s\",\"kind\":\"%s\",\"save_total\":%s,\"saved\":%s,\"cover\":%d,\"damage\":%d",
                 i ? "," : "", hit->target.id, hit->target.kind == TD_NPC_ACTOR ? "npc" : "player", total,
                 hit->saved ? "true" : "false", hit->cover, hit->damage);
        if (hit->pool_group_count) {
            if (used >= capacity - 1) return td_fail(error, "The area cast receipt reached its size limit.");
            details[used++] = ',';
            if (!append_pool_groups(details, capacity, &used, hit->pool_groups, hit->pool_group_count,
                                    cast->damage_type, cast->second_type ? cast->second_type : cast->damage_type,
                                    error)) return false;
        }
        if (cast->second_type)
            used += (size_t)snprintf(details + used, capacity - used,
                ",\"damage_parts\":[{\"damage_type\":\"%s\",\"damage\":%d},{\"damage_type\":\"%s\",\"damage\":%d}]",
                cast->damage_type, hit->damage - hit->second_damage, cast->second_type, hit->second_damage);
        details[used++] = '}';
    }
    int written = snprintf(details + used, capacity - used, "]}}");
    return (written >= 0 && (size_t)written < capacity - used)
        || td_fail(error, "The area cast receipt reached its size limit.");
}

static const char *healing_status(const TdHealingResult *heal)
{
    return heal->countered ? "countered" : heal->blocked ? "blocked" : "resolved";
}

static const char *ability_label(TdAbility ability)
{
    static const char *const labels[] = {"str", "dex", "con", "int", "wis", "cha"};
    return ability >= TD_STR && ability <= TD_CHA ? labels[ability] : "unknown";
}

static bool describe_spell_attacks(TdGameResult *result, const TdSpellAttacks *cast, TdError *error)
{
    if (!cast->spell) return true;
    char *details = result->details;
    size_t used = strlen(details) - 1;
    size_t capacity = sizeof result->details;
    used += (size_t)snprintf(details + used, capacity - used,
        ",\"spell_attacks\":{\"spell\":\"%s\",\"caster\":\"%s\","
        "\"source\":{\"kind\":\"%s\",\"id\":\"%s\"},\"slot_level\":%d,"
        "\"damage_type\":\"%s\",\"attack_count\":%d,",
        cast->spell, cast->caster, cast->source.kind == TD_NPC_ACTOR ? "npc" : "player",
        cast->source.id, cast->level, cast->damage_type, cast->count);
    used += (size_t)snprintf(details + used, capacity - used, "\"candidates\":[");
    for (int i = 0; i < cast->candidate_count; ++i) {
        const TdTargetCandidate *candidate = &cast->candidates[i];
        char target[TD_LOCATION_ID_SIZE + TD_MAX_ACTOR_ID + 64];
        if (!td_target_ref_json(&candidate->target, target, sizeof target))
            return td_fail(error, "Spell attack candidate has an invalid target reference.");
        if (cast->countered_by[0])
            used += (size_t)snprintf(details + used, capacity - used,
                "%s{\"target\":%s,"
                "\"decision\":\"selected\",\"result_index\":null}",
                i ? "," : "", target);
        else
            used += (size_t)snprintf(details + used, capacity - used,
                "%s{\"target\":%s,"
                "\"decision\":\"selected\",\"result_index\":%d}",
                i ? "," : "", target, candidate->result_index);
    }
    used += (size_t)snprintf(details + used, capacity - used, "],");
    if (cast->countered_by[0]) {
        snprintf(details + used, capacity - used,
            "\"status\":\"countered\",\"countered_by\":\"%s\",\"attacks\":[]}}", cast->countered_by);
        return true;
    }
    used += (size_t)snprintf(details + used, capacity - used, "\"status\":\"resolved\",\"attacks\":[");
    for (int i = 0; i < cast->count; ++i) {
        const TdSpellStrike *strike = &cast->strikes[i];
        used += (size_t)snprintf(details + used, capacity - used,
                                 "%s{\"target\":\"%s\",\"target_ref\":{\"kind\":\"%s\",\"id\":\"%s\"},",
                                 i ? "," : "", strike->target.id,
                                 strike->target.kind == TD_NPC_ACTOR ? "npc" : "player", strike->target.id);
        if (strike->skipped) {
            used += (size_t)snprintf(details + used, capacity - used, "\"status\":\"target-defeated\"}");
        } else {
            used += (size_t)snprintf(details + used, capacity - used,
                "\"status\":\"resolved\",\"natural\":%d,\"total\":%d,\"target_ac\":%d,\"cover\":%d,"
                "\"attack_mode\":\"%s\",\"ability\":\"%s\",\"hit\":%s,\"critical\":%s,\"damage\":%d}",
                strike->natural, strike->total, strike->target_ac, strike->cover,
                strike->melee ? "melee" : "ranged", ability_label(strike->ability),
                strike->hit ? "true" : "false",
                strike->critical ? "true" : "false", strike->damage);
        }
    }
    int written = snprintf(details + used, capacity - used, "]}}");
    return (written >= 0 && (size_t)written < capacity - used)
        || td_fail(error, "The spell attack receipt reached its size limit.");
}

static bool describe_modifiers(const TdPlayDice *dice, const TdPlayState *state, const TdPlayState *previous,
                               char *details, size_t capacity, size_t *used, TdError *error)
{
    const TdModifierSource *cast = &dice->bless_cast;
    if (dice->bless_level) {
        char recipients[TD_FIGHTERS_MAX * (TD_MAX_ACTOR_ID + 40)] = "";
        size_t n = 0;
        for (size_t i = 0; i < cast->recipient_count; ++i) {
            TdTargetRef target = {.kind = TD_TARGET_ACTOR, .actor = cast->recipients[i]};
            if (i) recipients[n++] = ',';
            if (!td_target_ref_json(&target, recipients + n, sizeof recipients - n))
                return td_fail(error, "Cannot describe Bless recipient.");
            n += strlen(recipients + n);
        }
        char timing[80] = "";
        if (!dice->countered)
            snprintf(timing, sizeof timing, ",\"applied_at\":%d,\"expires\":%d", cast->applied_at, cast->expires);
        int written = snprintf(details + *used, capacity - *used,
            ",\"bless\":{\"status\":\"%s\",\"origin_cast_id\":\"%s\",\"caster\":\"%s\",\"level\":%d%s,"
            "\"recipients\":[%s]}",
            dice->countered ? "countered" : "applied", cast->origin.id, cast->caster.id, dice->bless_level,
            timing, recipients);
        if (written < 0 || (size_t)written >= capacity - *used) return td_fail(error, "Bless receipt too large.");
        *used += (size_t)written;
    }
    if (previous->concentration == TD_BLESS && (td_active_concentration(state) != TD_BLESS
        || strcmp(previous->bless.origin.id, state->bless.origin.id))) {
        int written = snprintf(details + *used, capacity - *used,
            ",\"bless_ended\":{\"origin_cast_id\":\"%s\"}", previous->bless.origin.id);
        if (written < 0 || (size_t)written >= capacity - *used) return td_fail(error, "Bless cleanup receipt too large.");
        *used += (size_t)written;
    }
    if (dice->modifier_events[0]) {
        int written = snprintf(details + *used, capacity - *used, ",\"roll_modifiers\":[%s]", dice->modifier_events);
        if (written < 0 || (size_t)written >= capacity - *used) return td_fail(error, "Roll receipt too large.");
        *used += (size_t)written;
    }
    return true;
}

static bool describe_outcome(TdPlayDice *dice, const TdPlayState *state,
                             const TdPlayState *previous, TdError *error)
{
    char removed[320] = "", added[320] = "", cast[320] = "", check[120] = "";
    const TdActorEffect *before = &previous->projected_effect;
    const TdActorEffect *after = &state->projected_effect;
    if (before->kind != after->kind || before->expires != after->expires
        || before->target.kind != after->target.kind || strcmp(before->target.id, after->target.id)) {
        effect_event(removed, "removed", state->actor.id, before);
        effect_event(added, "applied", state->actor.id, after);
    }
    if (dice->cast_status) {
        char save[96] = "null";
        if (dice->save_dc) snprintf(save, sizeof save, "{\"ability\":\"con\",\"total\":%d,\"dc\":%d}",
                                    dice->save_total, dice->save_dc);
        snprintf(cast, sizeof cast,
                "\"cast\":{\"status\":\"%s\",\"effect\":\"%s\",\"target\":{\"kind\":\"%s\",\"id\":\"%s\"},\"save\":%s},",
                dice->cast_status, td_concentration_name(dice->cast_effect),
                dice->cast_target.kind == TD_NPC_ACTOR ? "npc" : "player",
                dice->cast_target.id, save);
    }
    if (dice->scene_check_dc)
        snprintf(check, sizeof check, "\"check\":{\"skill\":\"athletics\",\"total\":%d,\"dc\":%d},",
                 dice->scene_check_total, dice->scene_check_dc);
    snprintf(dice->result->details, sizeof dice->result->details,
             "{\"actor\":\"%s\",\"action\":\"%s\",%s%s\"first_level_slot_delta\":%d,"
             "\"second_level_slot_delta\":%d,\"third_level_slot_delta\":%d,"
             "\"hp_delta\":%d,\"copper_delta\":%d,\"seconds\":%d,\"events\":[%s%s%s%s%s]}",
             state->actor.id, dice->command->action, cast, check, state->spell_slots[0] - previous->spell_slots[0],
             state->spell_slots[1] - previous->spell_slots[1], state->spell_slots[2] - previous->spell_slots[2],
             state->hp - previous->hp, state->copper - previous->copper, state->seconds,
             removed, removed[0] && added[0] ? "," : "", added,
             (removed[0] || added[0]) && dice->scene_events[0] ? "," : "", dice->scene_events);
    char *details = dice->result->details;
    size_t capacity = sizeof dice->result->details;
    size_t used = strlen(details) - 1;
    used += (size_t)snprintf(details + used, capacity - used, ",\"spell_slot_deltas\":[");
    for (int i = 0; i < TD_SPELL_LEVELS; ++i) {
        used += (size_t)snprintf(details + used, capacity - used, "%s%d", i ? "," : "",
                                 state->spell_slots[i] - previous->spell_slots[i]);
    }
    used += (size_t)snprintf(details + used, capacity - used, "],\"condition_events\":[%s]", dice->condition_events);
    if (state->actor.character_class == TD_FIGHTER && state->second_wind_spent != previous->second_wind_spent)
        used += (size_t)snprintf(details + used, capacity - used, ",\"second_wind\":%d", !state->second_wind_spent);
    /* Snapshot with every command. Missing flags preserve in-progress legacy fights. */
    if (state->turn_flags)
        used += (size_t)snprintf(details + used, capacity - used, ",\"turn_flags\":%u", state->turn_flags);
    if (state->action_surge_spent != previous->action_surge_spent)
        used += (size_t)snprintf(details + used, capacity - used, ",\"action_surge\":%d", !state->action_surge_spent);
    if (dice->grant_payment || previous->spent_grants != state->spent_grants)
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"grant_payment\":\"%s\",\"spent_grants\":%u",
            dice->grant_payment ? dice->grant_payment : "rest", state->spent_grants);
    if (dice->absorbed || dice->retaliation_hits || td_temporary_hp(previous) != td_temporary_hp(state)
        || state->ward.expires != previous->ward.expires)
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"ward\":{\"temporaryHP\":%d,\"absorbed\":%d,\"hits\":%d,\"cold\":%d}",
            td_temporary_hp(state), dice->absorbed, dice->retaliation_hits, dice->cold_returned);
    if (td_active_concentration(previous) == TD_INVISIBILITY || td_active_concentration(state) == TD_INVISIBILITY)
        used += (size_t)snprintf(details + used, capacity - used, ",\"invisibleSeconds\":%d",
            td_active_concentration(state) == TD_INVISIBILITY ? state->concentration_until - state->seconds : 0);
    if (dice->searching) {
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"searchResult\":{\"total\":%d,\"located\":[", dice->perception_total);
        for (int i = 0; i < dice->found_count; ++i)
            used += (size_t)snprintf(details + used, capacity - used, "%s[%d,%d]",
                i ? "," : "", dice->found[i].x, dice->found[i].y);
        used += (size_t)snprintf(details + used, capacity - used, "]}");
    }
    if (dice->hiding) used += (size_t)snprintf(details + used, capacity - used, ",\"stealthTotal\":%d", dice->stealth_total);
    if (dice->help_given || dice->help_used)
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"helpGiven\":%s,\"helpUsed\":%s", dice->help_given ? "true" : "false",
            dice->help_used ? "true" : "false");
    if (dice->familiar_event)
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"familiarEvent\":\"%s\"", dice->familiar_event);
    if (dice->illusion_event)
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"illusionEvent\":\"%s\"", dice->illusion_event);
    if (!strcmp(dice->command->action, "investigate") && !dice->interrupted)
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"explorationTotal\":%d", dice->exploration_total);
    if (dice->investigation_dc)
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"investigation\":{\"total\":%d,\"dc\":%d}",
            dice->investigation_total, dice->investigation_dc);
    if (dice->teleport_to.x)
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"teleport\":{\"from\":[%d,%d],\"to\":[%d,%d]}",
            dice->teleport_from.x, dice->teleport_from.y, dice->teleport_to.x, dice->teleport_to.y);
    if (dice->wrath_raw)
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"wrath\":{\"type\":\"%s\",\"raw\":%d,\"damage\":%d}",
            td_damage_type_name(state->profile->wrath_type), dice->wrath_raw, dice->wrath_damage);
    if (dice->mark_raw)
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"mark_damage\":{\"raw\":%d,\"necrotic\":%d}", dice->mark_raw, dice->mark_damage);
    if (dice->removed_item[0])
        used += (size_t)snprintf(details + used, capacity - used, ",\"removedItem\":%s", dice->removed_item);
    if (dice->method[0])
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"crossing\":{\"method\":\"%s\",\"travelers\":%d}", dice->method, dice->travelers);
    if (dice->plate_triggered)
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"pressure\":{\"dexTotal\":%d,\"fell\":%s}", dice->plate_save, dice->fell ? "true" : "false");
    if (dice->lot[0])
        used += (size_t)snprintf(details + used, capacity - used, ",\"lot\":%s", dice->lot);
    if (dice->service[0])
        used += (size_t)snprintf(details + used, capacity - used, ",\"service\":%s", dice->service);
    if (dice->interrupted)
        used += (size_t)snprintf(details + used, capacity - used, ",\"interrupted\":true");
    if (dice->escaped)
        used += (size_t)snprintf(details + used, capacity - used, ",\"escaped\":true");
    if (dice->countered)
        used += (size_t)snprintf(details + used, capacity - used, ",\"countered\":true");
    if (dice->character_roll[0])
        used += (size_t)snprintf(details + used, capacity - used, "%s", dice->character_roll);
    if (dice->sneak_damage)
        used += (size_t)snprintf(details + used, capacity - used, ",\"sneak_attack\":{\"damage\":%d}", dice->sneak_damage);
    if (dice->cloud_events[0])
        used += (size_t)snprintf(details + used, capacity - used, ",\"cloud_events\":[%s]", dice->cloud_events);
    if (dice->stood_actor[0])
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"stand\":{\"actor\":\"%s\",\"movement_feet\":%d}", dice->stood_actor, dice->stood_feet);
    if (dice->shove.target[0]) {
        const TdShoveResult *shove = &dice->shove;
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"shove\":{\"target\":\"%s\",\"won\":%s,\"automatic\":%s,\"athletics\":%d,\"defense\":%d}",
            shove->target, shove->won ? "true" : "false", shove->automatic ? "true" : "false",
            shove->athletics, shove->defense);
    }
    if (dice->wind_save.target[0]) {
        const TdWindSave *wind = &dice->wind_save;
        char total[24] = "null";
        if (wind->rolled) snprintf(total, sizeof total, "%d", wind->total);
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"wind_save\":{\"target\":\"%s\",\"ability\":\"str\",\"total\":%s,\"dc\":%d,\"saved\":%s}",
            wind->target, total, wind->dc, wind->saved ? "true" : "false");
    }
    if (dice->forced_count) {
        used += (size_t)snprintf(details + used, capacity - used, ",\"forced_moves\":[");
        for (size_t i = 0; i < dice->forced_count; ++i) {
            const TdForcedMove *move = &dice->forced_moves[i];
            char moonbeam[24] = "null";
            char stop[32] = "null";
            if (move->moonbeam_damage >= 0) snprintf(moonbeam, sizeof moonbeam, "%d", move->moonbeam_damage);
            if (move->stop) snprintf(stop, sizeof stop, "\"%s\"", move->stop);
            used += (size_t)snprintf(details + used, capacity - used,
                "%s{\"effect\":\"%s\",\"target\":\"%s\",\"from\":[%d,%d],\"to\":[%d,%d],"
                "\"requested_feet\":%d,\"moved_feet\":%d,\"stop\":%s,\"moonbeam_damage\":%s}",
                i ? "," : "", move->effect, move->target, move->from.x, move->from.y, move->to.x, move->to.y,
                move->distance, move->moved, stop, moonbeam);
        }
        used += (size_t)snprintf(details + used, capacity - used, "]");
    }
    const TdHealingResult *heal = &dice->healing;
    const TdDirectSave *save = &dice->direct_save;
    if (save->spell) {
        const TdSpellSaveTarget *hit = &save->hits[0];
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"spell_save\":{\"spell\":\"%s\",\"caster\":\"%s\","
            "\"caster_kind\":\"%s\",\"ability\":\"%s\",\"dc\":%d,\"damage_type\":\"%s\"",
            save->spell, save->caster.id, save->caster.kind == TD_NPC_ACTOR ? "npc" : "player",
            save->save_ability, save->dc, save->damage_type);
        used += (size_t)snprintf(details + used, capacity - used, ",\"candidates\":[");
        for (int i = 0; i < save->candidate_count; ++i) {
            const TdTargetCandidate *candidate = &save->candidates[i];
            char target[TD_LOCATION_ID_SIZE + TD_MAX_ACTOR_ID + 64];
            if (!td_target_ref_json(&candidate->target, target, sizeof target))
                return td_fail(error, "Direct-save candidate has an invalid target reference.");
            if (save->countered_by[0])
                used += (size_t)snprintf(details + used, capacity - used,
                    "%s{\"target\":%s,"
                    "\"decision\":\"selected\",\"result_index\":null}",
                    i ? "," : "", target);
            else
                used += (size_t)snprintf(details + used, capacity - used,
                    "%s{\"target\":%s,"
                    "\"decision\":\"selected\",\"result_index\":%d}",
                    i ? "," : "", target, candidate->result_index);
        }
        used += (size_t)snprintf(details + used, capacity - used, "]");
        if (save->hit_count == 1)
            used += (size_t)snprintf(details + used, capacity - used,
                ",\"target\":\"%s\",\"target_kind\":\"%s\"", hit->target.id,
                hit->target.kind == TD_NPC_ACTOR ? "npc" : "player");
        if (save->countered_by[0]) {
            used += (size_t)snprintf(details + used, capacity - used,
                ",\"status\":\"countered\",\"countered_by\":\"%s\",\"targets\":[]}", save->countered_by);
        } else {
            bool multiple = save->hit_count > 1;
            used += (size_t)snprintf(details + used, capacity - used, ",\"status\":\"resolved\",\"targets\":[");
            for (int i = 0; i < save->hit_count; ++i) {
                hit = &save->hits[i];
                used += (size_t)snprintf(details + used, capacity - used,
                    "%s{\"target\":\"%s\",\"target_kind\":\"%s\"", i ? "," : "", hit->target.id,
                    hit->target.kind == TD_NPC_ACTOR ? "npc" : "player");
                char total[24] = "null";
                if (hit->rolled) snprintf(total, sizeof total, "%d", hit->total);
                used += (size_t)snprintf(details + used, capacity - used,
                    ",\"total\":%s,\"saved\":%s,\"cover\":%d,\"damage\":%d}",
                    total, hit->saved ? "true" : "false", hit->cover, hit->damage);
            }
            used += (size_t)snprintf(details + used, capacity - used, "]");
            if (!multiple) {
                hit = &save->hits[0];
                char total[24] = "null";
                if (hit->rolled) snprintf(total, sizeof total, "%d", hit->total);
                used += (size_t)snprintf(details + used, capacity - used,
                    ",\"total\":%s,\"saved\":%s,\"cover\":%d,\"damage\":%d",
                    total, hit->saved ? "true" : "false", hit->cover, hit->damage);
            }
            used += (size_t)snprintf(details + used, capacity - used, "}");
        }
    }
    if (heal->spell || heal->item || heal->ability) {
        if (heal->ability) {
            used += (size_t)snprintf(details + used, capacity - used,
                                     ",\"healing\":{\"ability\":\"%s\",\"bonusSpent\":%s",
                                     heal->ability, heal->bonus_spent ? "true" : "false");
        } else if (heal->item) {
            used += (size_t)snprintf(details + used, capacity - used,
                                     ",\"healing\":{\"item\":\"%s\",\"remaining\":%d",
                                     heal->item, heal->item_remaining);
        } else {
            used += (size_t)snprintf(details + used, capacity - used,
                                     ",\"healing\":{\"spell\":\"%s\",\"slot_level\":%d",
                                     heal->spell, heal->level);
        }
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"caster\":\"%s\",\"target\":\"%s\",\"rolled_amount\":%d,\"restored\":%d,\"status\":\"%s\","
            "\"caster_kind\":\"%s\",\"target_kind\":\"%s\"}",
            heal->caster.id, heal->target.id, heal->amount, heal->restored,
            healing_status(heal),
            heal->caster.kind == TD_NPC_ACTOR ? "npc" : "player", heal->target.kind == TD_NPC_ACTOR ? "npc" : "player");
    }
    if (dice->mass_healing_count) {
        const TdHealingResult *first = &dice->mass_healing[0];
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"mass_healing\":{\"spell\":\"%s\",\"slot_level\":%d,\"caster\":\"%s\",\"caster_kind\":\"%s\","
            "\"status\":\"%s\",\"targets\":[",
            first->spell, first->level, first->caster.id, first->caster.kind == TD_NPC_ACTOR ? "npc" : "player",
            first->countered ? "countered" : "resolved");
        for (size_t i = 0; i < dice->mass_healing_count; ++i) {
            const TdHealingResult *target = &dice->mass_healing[i];
            used += (size_t)snprintf(details + used, capacity - used,
                "%s{\"target\":\"%s\",\"target_kind\":\"%s\",\"rolled_amount\":%d,\"restored\":%d,\"status\":\"%s\"}",
                i ? "," : "", target->target.id, target->target.kind == TD_NPC_ACTOR ? "npc" : "player",
                target->amount, target->restored, healing_status(target));
        }
        used += (size_t)snprintf(details + used, capacity - used, "]}");
    }
    const TdRestorationResult *restoration = &dice->restoration;
    if (restoration->spell) {
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"restoration\":{\"spell\":\"%s\",\"condition\":\"%s\",\"status\":\"%s\",\"slot_level\":%d,"
            "\"caster\":\"%s\",\"target\":\"%s\",\"caster_kind\":\"%s\",\"target_kind\":\"%s\","
            "\"material_units\":%d,\"material_copper\":%d}",
            restoration->spell, restoration->condition, restoration->status, restoration->level,
            restoration->caster.id, restoration->target.id,
            restoration->caster.kind == TD_NPC_ACTOR ? "npc" : "player",
            restoration->target.kind == TD_NPC_ACTOR ? "npc" : "player",
            restoration->material_units, restoration->material_copper);
    }
    if (dice->prop_fire_count) {
        used += (size_t)snprintf(details + used, capacity - used, ",\"prop_fire\":[");
        for (size_t i = 0; i < dice->prop_fire_count; ++i) {
            const TdPropFireReport *fire = &dice->prop_fire[i];
            used += (size_t)snprintf(details + used, capacity - used,
                "%s{\"object\":\"%s\",\"ticks\":%d,\"damage\":%d,\"hp\":%d,\"ignited\":%s,\"broken\":%s",
                i ? "," : "", fire->prop, fire->ticks, fire->damage, fire->hp,
                fire->ignited_by[0] ? "true" : "false", fire->broken ? "true" : "false");
            if (fire->ignited_by[0])
                used += (size_t)snprintf(details + used, capacity - used, ",\"ignited_by\":\"%s\"", fire->ignited_by);
            used += (size_t)snprintf(details + used, capacity - used, "}");
        }
        used += (size_t)snprintf(details + used, capacity - used, "]");
    }
    if (dice->chain_used)
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"chain\":{\"reactionSpent\":true,\"observed\":%s,\"piercing\":%d,\"poison\":%d,\"saved\":%s}",
            dice->chain_observed ? "true" : "false", dice->chain_piercing, dice->chain_poison,
            dice->chain_saved ? "true" : "false");
    if (dice->guess.x)
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"guess\":{\"at\":[%d,%d],\"hit\":%s,\"ammoSpent\":%s}",
            dice->guess.x, dice->guess.y, dice->guess_hit ? "true" : "false",
            dice->guess_ammo_spent ? "true" : "false");
    const TdMeleeReceipt *melee = &dice->melee;
    if (melee->source.id[0]) {
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"melee\":{\"source\":{\"kind\":\"%s\",\"id\":\"%s\"},\"target\":{\"kind\":\"%s\",\"id\":\"%s\"},"
            "\"attack_total\":%d,\"hit\":%s,\"critical\":%s,\"damage\":%d}",
            melee->source.kind == TD_PLAYER_ACTOR ? "player" : "npc", melee->source.id,
            melee->target.kind == TD_PLAYER_ACTOR ? "player" : "npc", melee->target.id,
            melee->total, melee->hit ? "true" : "false", melee->critical ? "true" : "false", melee->damage);
    }
    const TdSpellAttackResult *spell_attack = &dice->spell_attack_result;
    if (spell_attack->spell) {
        char target[TD_LOCATION_ID_SIZE + TD_MAX_ACTOR_ID + 64];
        if (!td_target_ref_json(&spell_attack->target, target, sizeof target))
            return td_fail(error, "Spell attack result has an invalid target reference.");
        int written = snprintf(details + used, capacity - used,
            ",\"spell_attack_result\":{\"spell\":\"%s\",\"source\":{\"kind\":\"%s\",\"id\":\"%s\"},"
            "\"target\":%s,\"attack_mode\":\"%s\",\"ability\":\"%s\",\"natural\":%d,\"total\":%d,"
            "\"target_ac\":%d,\"cover\":%d,\"hit\":%s,\"critical\":%s,\"damage\":%d,\"damage_type\":\"%s\"}",
            spell_attack->spell, spell_attack->source.kind == TD_NPC_ACTOR ? "npc" : "player",
            spell_attack->source.id, target, spell_attack->melee ? "melee" : "ranged",
            ability_label(spell_attack->ability), spell_attack->natural, spell_attack->total,
            spell_attack->target_ac, spell_attack->cover, spell_attack->hit ? "true" : "false",
            spell_attack->critical ? "true" : "false", spell_attack->damage, spell_attack->damage_type);
        if (written < 0 || (size_t)written >= capacity - used)
            return td_fail(error, "The command receipt reached its size limit.");
        used += (size_t)written;
    }
    if (dice->weapon_rerolls || dice->protected_attack || dice->offhand_attack.source.id[0]) {
        const TdWeaponAttackReceipt *off = &dice->offhand_attack;
        sqlite3_str *fields = sqlite3_str_new(NULL);
        if (dice->weapon_rerolls) sqlite3_str_appendf(fields, ",\"weaponRerolls\":%d", dice->weapon_rerolls);
        if (dice->protected_attack) sqlite3_str_appendall(fields, ",\"protection\":true");
        if (off->source.id[0])
            sqlite3_str_appendf(fields, ",\"offhand\":{\"weapon\":\"%s\",\"total\":%d,\"hit\":%s,"
                "\"critical\":%s,\"damage\":%d,\"bonusSpent\":true}", off->weapon, off->attack_total,
                off->hit ? "true" : "false", off->critical ? "true" : "false", off->damage);
        char *extra = sqlite3_str_finish(fields);
        if (!extra || strlen(extra) >= capacity - used) {
            sqlite3_free(extra);
            return td_fail(error, "Cannot record the fighting style outcome.");
        }
        strcpy(details + used, extra);
        used += strlen(extra);
        sqlite3_free(extra);
    }
    const TdWeaponAttackReceipt *weapon = &dice->weapon_attack;
    if (weapon->source.id[0]) {
        used += (size_t)snprintf(details + used, capacity - used,
            ",\"weapon_attack\":{\"source\":{\"kind\":\"%s\",\"id\":\"%s\"},"
            "\"target\":{\"kind\":\"%s\",\"id\":\"%s\"},\"weapon\":\"%s\",\"damage_type\":\"%s\","
            "\"attack_total\":%d,\"target_ac\":%d,\"cover\":%d,\"ranged\":%s,\"hit\":%s,"
            "\"critical\":%s,\"raw_damage\":%d,\"damage\":%d,\"ammo_bonus\":%d,\"ammo_spent\":%s%s%s%s}",
            weapon->source.kind == TD_NPC_ACTOR ? "npc" : "player", weapon->source.id,
            weapon->target.kind == TD_NPC_ACTOR ? "npc" : "player", weapon->target.id,
            weapon->weapon, weapon->damage_type, weapon->attack_total, weapon->target_ac, weapon->cover,
            weapon->ranged ? "true" : "false", weapon->hit ? "true" : "false",
            weapon->critical ? "true" : "false", weapon->raw_damage, weapon->damage, weapon->ammo_bonus,
            weapon->ammo_spent ? "true" : "false", weapon->ammo_kind ? ",\"ammo_kind\":\"" : "",
            weapon->ammo_kind ? weapon->ammo_kind : "", weapon->ammo_kind ? "\"" : "");
    }
    if (dice->form_event_count) {
        used += (size_t)snprintf(details + used, capacity - used, ",\"form_events\":[");
        for (size_t i = 0; i < dice->form_event_count; ++i) {
            const TdFormEvent *event = &dice->form_events[i];
            used += (size_t)snprintf(details + used, capacity - used,
                "%s{\"type\":\"%s\",\"actor\":{\"kind\":\"%s\",\"id\":\"%s\"},"
                "\"source\":{\"kind\":\"%s\",\"id\":\"%s\"},\"form\":\"%s\",\"hp\":%d,\"overflow\":%d}",
                i ? "," : "", event->type, event->actor.kind == TD_NPC_ACTOR ? "npc" : "player",
                event->actor.id, event->source.kind == TD_NPC_ACTOR ? "npc" : "player", event->source.id,
                event->slug, event->hp, event->overflow);
        }
        used += (size_t)snprintf(details + used, capacity - used, "]");
    }
    if (dice->companion_count) {
        used += (size_t)snprintf(details + used, capacity - used, ",\"companion_events\":[");
        for (size_t i = 0; i < dice->companion_count; ++i) {
            const TdCompanionEvent *event = &dice->companions[i];
            used += (size_t)snprintf(details + used, capacity - used,
                "%s{\"event\":\"%s\",\"actor\":{\"kind\":\"npc\",\"id\":\"%s\"},"
                "\"source\":{\"kind\":\"player\",\"id\":\"%s\"},\"initiative\":%d,\"until_round\":%d}",
                i ? "," : "", event->event, event->actor.id, event->source.id, event->initiative, event->until_round);
        }
        used += (size_t)snprintf(details + used, capacity - used, "]");
    }
    int written = snprintf(details + used, capacity - used,
        ",\"recurring_heals\":[%s],\"delayed_damage\":[%s]",
        dice->recurring_heals, dice->delayed_damage);
    if (written < 0 || (size_t)written >= capacity - used)
        return td_fail(error, "The command detail receipt reached its size limit.");
    used += (size_t)written;
    if (*dice->shared_sight) {
        written = snprintf(details + used, capacity - used, ",\"sharedSight\":%s", dice->shared_sight);
        if (written < 0 || (size_t)written >= capacity - used)
            return td_fail(error, "The shared sight receipt reached its size limit.");
        used += (size_t)written;
    }
    if (dice->scene_event_count) {
        written = snprintf(details + used, capacity - used,
            ",\"scene_events\":[%s]", dice->scene_events);
        if (written < 0 || (size_t)written >= capacity - used)
            return td_fail(error, "The scene event receipt reached its size limit.");
        used += (size_t)written;
    }
    if (dice->receipt_ownership_count) {
        static const char *const collections[] = {
            [TD_RECEIPT_AREA_CAST] = "area_cast", [TD_RECEIPT_FORCED_MOVE] = "forced_moves",
            [TD_RECEIPT_CLOUD_EVENT] = "cloud_events", [TD_RECEIPT_HAZARD_EVENT] = "hazard_events",
            [TD_RECEIPT_RULE_EVENT] = "rule_events", [TD_RECEIPT_AREA_TARGET] = "area_targets",
            [TD_RECEIPT_CONDITION_EVENT] = "condition_events", [TD_RECEIPT_FORM_EVENT] = "form_events",
            [TD_RECEIPT_DIRECT_SAVE] = "spell_save", [TD_RECEIPT_DIRECT_SAVE_TARGET] = "spell_save_targets",
            [TD_RECEIPT_SPELL_ATTACK_RESULT] = "spell_attack_result", [TD_RECEIPT_SPELL_ATTACKS] = "spell_attacks",
            [TD_RECEIPT_SPELL_ATTACK_TARGET] = "spell_attack_targets", [TD_RECEIPT_SCENE_EVENT] = "scene_events",
        };
        written = snprintf(details + used, capacity - used, ",\"event_ownership\":[");
        if (written < 0 || (size_t)written >= capacity - used)
            return td_fail(error, "The event ownership receipt reached its size limit.");
        used += (size_t)written;
        for (size_t i = 0; i < dice->receipt_ownership_count; ++i) {
            const TdReceiptOwnership *edge = &dice->receipt_ownership[i];
            if (edge->parent.collection >= sizeof collections / sizeof collections[0]
                || edge->child.collection >= sizeof collections / sizeof collections[0]
                || !collections[edge->parent.collection] || !collections[edge->child.collection])
                return td_fail(error, "The event ownership receipt contains an unsupported collection.");
            written = snprintf(details + used, capacity - used,
                "%s{\"parent\":{\"collection\":\"%s\",\"index\":%zu},"
                "\"child\":{\"collection\":\"%s\",\"index\":%zu}}",
                i ? "," : "", collections[edge->parent.collection], edge->parent.index,
                collections[edge->child.collection], edge->child.index);
            if (written < 0 || (size_t)written >= capacity - used)
                return td_fail(error, "The event ownership receipt reached its size limit.");
            used += (size_t)written;
        }
        written = snprintf(details + used, capacity - used, "]");
        if (written < 0 || (size_t)written >= capacity - used)
            return td_fail(error, "The event ownership receipt reached its size limit.");
        used += (size_t)written;
    }
    if (dice->hazard_events[0]) {
        if (used >= capacity) return td_fail(error, "The hazard receipt reached its size limit.");
        written = snprintf(details + used, capacity - used, ",\"hazard_events\":[%s]", dice->hazard_events);
        if (written < 0 || (size_t)written >= capacity - used)
            return td_fail(error, "The hazard receipt reached its size limit.");
        used += (size_t)written;
    }
    if (!describe_modifiers(dice, state, previous, details, capacity, &used, error)) return false;
    if (used + 2 > capacity) return td_fail(error, "The command detail receipt reached its size limit.");
    memcpy(details + used, "}", 2);
    if (!describe_area_cast(dice->result, state, &dice->area_cast, error)) return false;
    if (!describe_spell_attacks(dice->result, &dice->spell_attacks, error)) return false;
    if (!dice->rule_events[0]) return true;
    used = strlen(details);
    if (!used || details[used - 1] != '}') return td_fail(error, "The command receipt reached its size limit.");
    --used;
    written = snprintf(details + used, capacity - used, ",\"rule_events\":[%s]}", dice->rule_events);
    return (written >= 0 && (size_t)written < capacity - used) || td_fail(error, "The command receipt reached its size limit.");
}

static bool execute_action(TdCampaign *campaign, const TdGameCommand *command, TdGameResult *result,
                           TdError *error)
{
    TdPlayState state = {0};
    bool present;
    if (!td_load_current_state(campaign, &state, &present, error)) return false;
    TdPlayDice dice = {.command = command, .result = result, .action_db = campaign->db};
    TdPlayState previous = state;
    bool start = !strcmp(command->action, "start");
    if (start) {
        if (present) return td_fail(error, "This campaign already has an active player.");
        const TdCasterProfile *profile = td_caster_profile(command->target);
        bool caster = profile || !strcmp(command->target, "caster");
        TdFighterStart choice = td_fighter_start(command->target);
        uint32_t fighter = choice.skills;
        if ((command->target[0] && !caster && !fighter) || command->face_count) {
            return td_fail(error, "Start takes an optional caster loadout or fighter SKILL SKILL [STYLE] [champion] and no dice.");
        }
        if (!start_location(campaign->db, &state, error)
            || !td_actor_get(campaign, command->actor_id, &state.actor, error)) return false;
        if (choice.champion && state.actor.level != 3)
            return td_fail(error, "Champion requires a level 3 Fighter start.");
        if (fighter && (state.actor.level > 3 || state.actor.character_class != TD_CLASS_UNSET
                        || (fighter & state.actor.proficient_skills)))
            return td_fail(error, "Fighter needs an unclassed level 1-3 actor and two new class skills.");
        state.armor_class = 10 + state.actor.ability[TD_DEX] / 2 - 5;
        if (caster && state.actor.character_class == TD_ROGUE)
            return td_fail(error, "A level 1 rogue cannot start with a caster loadout.");
        if (profile && profile->lineage && state.actor.species)
            return td_fail(error, "This profile supplies its own lineage.");
        state.profile = profile;
        td_profile_traits(&state.actor, command->target);
        if (!td_start_equipment(campaign->db, &state, error)) return false;
        if (profile) {
            if (state.actor.level != profile->level)
                return td_fail(error, "This profile requires level %d.", profile->level);
            if (profile->vessel && !td_add_inventory(campaign->db, profile->vessel, error)) return false;
            if (profile->familiar) {
                TdInventoryItem kit = {.name="Familiar incense", .quantity=2, .worth=1000};
                if (!td_inventory_add(campaign->db, &kit, error)
                    || !td_add_inventory(campaign->db, "Brass brazier", error)) return false;
            }
            if (profile->respite && !td_pocket_init(campaign->db, &state, error)) return false;
        }
        int die = profile ? profile->hit_die : td_hit_die(&state.actor);
        int con = state.actor.ability[TD_CON] / 2 - 5;
        int gain = die / 2 + 1 + con;
        /* Legacy generic starts keep their original single-die HP. */
        int levels = profile || fighter ? state.actor.level : 1;
        state.hp = state.max_hp = die + con + (levels - 1) * (gain > 0 ? gain : 1);
        state.caster_loadout = caster;
        state.last_long_rest = -1;
        state.hit_dice = state.actor.level;
        td_refill_spell_slots(&state);
        if (state.independent)
            snprintf(result->message, sizeof result->message, "You arrive at %s.", state.place);
        else snprintf(result->message, sizeof result->message,
                 "You arrive in Willowbank before the festival. Mara Venn is hiring at the notice board.");
    } else {
        if (!present) return td_fail(error, "Start with a campaign actor first.");
        if (strcmp(state.actor.id, command->actor_id)) return td_fail(error, "That actor is not the active player.");
        if (state.death_failures == 3) return td_fail(error, "Your actor is dead.");
        if (state.seconds > INT32_MAX - 600) return td_fail(error, "The playtest clock reached its limit.");
        if (!td_gear_apply_abilities(campaign->db, &state.actor, error)) return false;
        TdEncounter encounter;
        if (!td_load_turn_flags(campaign->db, &state, error) || !td_encounter_load(campaign->db, &state, &encounter, error)) return false;
        int prior_seats = encounter.count;
        if (!td_pocket_allowed(&state, command->action))
            return td_fail(error, "Exit the vessel before doing that.");
        if (state.petrified && !encounter.count && strcmp(command->action, "wait")
            && strcmp(command->action, "death-save"))
            return td_fail(error, "Your actor is petrified.");
        if ((!strcmp(command->action, "cast") && !strcmp(command->target, "find-familiar"))
            || !strcmp(command->action, "ritual") || !strcmp(command->action, "dismiss-familiar")
            || (!encounter.count && !strcmp(command->action, "familiar-vanish"))
            || !strcmp(command->action, "recall-familiar") || !strcmp(command->action, "order-familiar")) {
            if (encounter.count || !state.hp || state.pocket.until)
                return td_fail(error, "Familiar management requires a conscious owner outside combat and the vessel.");
            if (!td_familiar_apply(campaign->db, &state, &dice, error)) return false;
        } else if (td_encounter_action(command->action)
                   && (encounter.count || (strcmp(command->action, "search") && strcmp(command->action, "approach")))) {
            if (!load_combat_pace(campaign, &state, &encounter, error)
                || !load_player_weapons(campaign->db, &state, error)
                || !td_encounter_apply(campaign, &state, &encounter, &dice, error)) return false;
            if (!encounter.count) state.turn_flags = 0;
        } else {
            if (encounter.count) {
                return td_fail(error, "Resolve the active combat before taking another action.");
            }
            if (!state.hp) return td_fail(error, "Your actor is unconscious.");
            bool guarded = td_load_guarded(command->action);
            TdLoadView before;
            if (guarded && !td_load_read(campaign, &state, &before, NULL, NULL, NULL, error)) return false;
            if (!strcmp(command->action, "enter-vessel") || !strcmp(command->action, "exit-vessel")) {
                if (!td_pocket_transition(campaign->db, &state, &dice, !strcmp(command->action, "enter-vessel"), error))
                    return false;
            } else if (!strcmp(command->action, "recover-drop")) {
                if (!td_dm_recover(campaign->db, &state, command, error)) return false;
                snprintf(result->message, sizeof result->message, "You retrieve the item.");
            } else if (!strcmp(command->action, "save") || !strcmp(command->action, "tool-check")) {
                if (!td_character_roll(campaign, &state, &encounter, &dice, error)) return false;
            } else if (!strcmp(command->action, "prepare-spell") || !strcmp(command->action, "unprepare-spell")) {
                if (!td_prepare_spell(campaign->db, &state, &dice, error)) return false;
            } else if (td_rest_action(command->action)) {
                if (!td_take_rest(&state, &dice, error)) return false;
                if (!dice.interrupted && !td_gear_finish_attunement(campaign->db, &state.actor, result, error))
                    return false;
            } else if (td_gear_action(command->action)) {
                if (!td_gear_apply(campaign->db, &state.actor, &dice, error)) return false;
            } else if (!strcmp(command->action, "species")) {
                if (!td_species_apply(campaign->db, &state.actor, &dice, error)) return false;
            } else if (td_load_action(command->action)) {
                if (!td_load_apply(campaign, &state, &dice, error)) return false;
            } else if (!strcmp(command->action, "share-senses")) {
                if (!td_share_senses(campaign->db, &state, &dice, error)) return false;
            } else if (!strcmp(command->action, "investigate")) {
                if (!td_investigate(campaign->db, &state, &dice, error)) return false;
            } else if (!strcmp(command->action, "scout")) {
                if (!td_scout_move(campaign->db, &state, &dice, error)) return false;
            } else if (td_scene_action(command->action)) {
                if (!td_scene_apply(campaign, &state, NULL, &dice, error)) return false;
            } else if (!strcmp(command->action,"recover-lot") || !strcmp(command->action,"declare-lot")
                       || !strcmp(command->action,"settle-lot")) {
                if (!td_lot(campaign->db, &state, &dice, error)) return false;
            } else if (!strcmp(command->action, "service")) {
                if (!td_service(campaign->db, &state, &dice, error)) return false;
            } else if (!strcmp(command->action, "resupply")) {
                if (!td_resupply(campaign->db, &state, &dice, error)) return false;
            } else if (!strcmp(command->action, "wait")) {
                int minutes;
                char trailing;
                if (strlen(command->target) > 2 || sscanf(command->target, "%2d%c", &minutes, &trailing) != 1
                    || minutes < 1 || minutes > 10) return td_fail(error, "Use wait with 1 to 10 minutes.");
                state.seconds += minutes * 60;
                snprintf(result->message, sizeof result->message, "You wait %d %s.",
                         minutes, minutes == 1 ? "minute" : "minutes");
            } else if (!strcmp(command->action, "wait-until")) {
                if (!td_wait_until(&state, &dice, error)) return false;
            } else if (!strcmp(command->action, "recruit") || !strcmp(command->action, "stay")
                       || !strcmp(command->action, "follow") || !strcmp(command->action, "dismiss")) {
                if (!party_order(campaign->db, &state, command, result, error)) return false;
            } else if (!strcmp(command->action, "cross")) {
                if (!td_cross(campaign, &state, &dice, error)) return false;
            } else if (!strcmp(command->action, "finish-ascent")) {
                if (!td_pressure_ascend(campaign->db, &state, &dice, error)) return false;
            } else if (!strcmp(command->action, "move")) {
                if (!move_to(campaign, &state, &dice, error)) return false;
                snprintf(result->message, sizeof result->message, "You walk to %s.", state.place);
            } else if (!state.independent && !strcmp(command->action, "load-cart")) {
                if (command->target[0]) return td_fail(error, "Load-cart takes no argument.");
                if (!td_festival_action(campaign->db, &state, &dice, error)) return false;
            } else if (!strcmp(command->action, "ask-witness")) {
                if (!td_ask_witness(campaign->db, &state, &dice, error)) return false;
            } else if (td_job_action(command->action)) {
                if (!td_job_apply(campaign->db, &state, &dice, error)) return false;
            } else {
                bool handled = false;
                if (!td_economy_action(campaign, &state, &dice, &handled, error)
                    || (!handled && !td_market_trade(campaign, &state, &dice, &handled, error))) return false;
                if (!handled) {
                    if (state.independent) return td_fail(error, "Unknown campaign action '%s'.", command->action);
                    if (!td_willowbank_action(campaign->db, &state, &dice, error)) return false;
                }
            }
            if (guarded) {
                TdLoadView after;
                TdActor actor;
                if (!td_actor_effective(campaign, state.actor.id, &actor, error)) return false;
                state.actor = actor;
                if (!td_load_read(campaign, &state, &after, NULL, NULL, NULL, error)) return false;
                if (after.over_capacity && after.carried_lb > before.carried_lb)
                    return td_fail(error, "You can carry %.2f lb and would be carrying %.2f lb.",
                                   after.capacity_lb, after.carried_lb);
            }
        }
        /* Rest and investigation tick before their completion rolls. */
        if (!td_rest_action(command->action) && strcmp(command->action,"investigate")
            && !td_expedition_tick(campaign->db, &previous, &state, &dice, error)) return false;
        if (dice.method[0] && !td_cross_finish(campaign->db, &previous, &state, &dice, error)) return false;
        if (!dice.plate_triggered && (dice.method[0] || !strcmp(command->action,"move"))
            && !move_followers(campaign->db, previous.location_id, state.location_id, error)) return false;
        if ((dice.plate_triggered || (prior_seats && !encounter.count)) && !regroup_followers(campaign->db, state.location_id, error))
            return false;
        if (!td_familiar_follow(campaign->db, &previous, &state, error)) return false;
        if (!td_pocket_tick(campaign->db, &state, &dice, error)) return false;
        if (!td_active_concentration(&state)) td_end_concentration(&state);
        if (!td_world_tick(campaign->db, &state, &dice, error)) return false;
        int combat_seats = encounter.count > prior_seats ? encounter.count : prior_seats;
        if (state.seconds != previous.seconds
            && (!td_regeneration_clock(campaign->db, &state, &encounter, combat_seats, &dice, error)
                || !td_scene_fire_clock(campaign->db, &state, &dice, error))) return false;
        if (command->face_count && dice.next != command->face_count) {
            return td_fail(error, "This action used %zu of the %zu supplied dice.", dice.next, command->face_count);
        }
    }
    return describe_outcome(&dice, &state, &previous, error)
        && td_save_play_state(campaign->db, &state, start, error)
        && td_actor_effect_save(campaign->db, &state, error)
        && ((!start && !strcmp(previous.location_id, state.location_id))
            || (td_scene_open(campaign->db, state.location_id, error)
                // A pocket exit returns to the preserved exterior area and square.
                && (previous.pocket.until || td_scene_arrive(campaign->db, state.location_id,
                    dice.ascent_from[0] ? dice.ascent_from : previous.location_id, error))));
}

static bool submit_game(TdCampaign *campaign, const TdGameCommand *command, TdGameResult *result,
                        bool own_transaction, TdError *error)
{
    if (error) error->has_target_candidate = false;
    char manual[MANUAL_DICE_TEXT] = "";
    if (!valid_command(command, manual, error)) return false;
    sqlite3 *db = campaign->db;
    if (own_transaction && !td_execute(db, "BEGIN IMMEDIATE", error)) return false;
    TdGameResult resolved = {0};
    bool found;
    bool ok = find_event(db, command, manual, &found, &resolved, error);
    if (ok && !found) {
        ok = execute_action(campaign, command, &resolved, error)
            && record_event(db, command, manual, &resolved, error);
        if (ok && !strcmp(command->action,"investigate"))
            ok = td_discovery_record(db, command->id, error);
    }
    if (own_transaction) ok = td_close_transaction(db, ok, error);
    if (!ok) return false;
    *result = resolved;
    return true;
}

bool td_game_submit(TdCampaign *campaign, const TdGameCommand *command, TdGameResult *result,
                    TdError *error)
{
    return submit_game(campaign, command, result, true, error);
}

bool td_game_submit_in_transaction(TdCampaign *campaign, const TdGameCommand *command,
                                   TdGameResult *result, TdError *error)
{
    if (sqlite3_txn_state(campaign->db, "main") != SQLITE_TXN_WRITE)
        return td_fail(error, "Game submission requires a write transaction.");
    return submit_game(campaign, command, result, false, error);
}

bool td_game_cast(TdCampaign *campaign, const TdCastIntent *intent, TdGameResult *result, TdError *error)
{
    if (!td_valid_id(intent->caster_id) || !memchr(intent->target.id, '\0', sizeof intent->target.id)
        || !td_valid_id(intent->target.id) || intent->face_count > TD_GAME_DICE_MAX
        || !intent->spell || strcmp(intent->spell, "enlarge-reduce") || !intent->variant
        || (strcmp(intent->variant, "enlarge") && strcmp(intent->variant, "reduce"))
        || (intent->target.kind != TD_NPC_ACTOR &&
            (intent->target.kind != TD_PLAYER_ACTOR || strcmp(intent->target.id, intent->caster_id))))
        return td_fail(error, "Invalid cast intent.");
    bool npc = intent->target.kind == TD_NPC_ACTOR;
    char target[TD_MAX_NAME + 1];
    snprintf(target, sizeof target, "%s %s%s%s", intent->spell, intent->variant,
             npc ? " " : "", npc ? intent->target.id : "");
    TdGameCommand command = {.id = intent->id, .actor_id = intent->caster_id, .action = "cast",
                             .target = target, .face_count = intent->face_count};
    memcpy(command.faces, intent->faces, intent->face_count * sizeof command.faces[0]);
    return td_game_submit(campaign, &command, result, error);
}

bool td_load_game_view(TdCampaign *campaign, TdGameView *view, TdError *error)
{
    TdPlayState state;
    bool present;
    if (!td_load_current_state(campaign, &state, &present, error)) return false;
    if (!present) return td_fail(error, "Start with a campaign actor first.");
    sqlite3 *db = campaign->db;
    if (!td_gear_apply_abilities(db, &state.actor, error)) return false;
    TdEncounter encounter;
    TdNpc rat;
    bool rat_found = false;
    if (!td_load_turn_flags(db, &state, error) || !td_encounter_load(db, &state, &encounter, error)
        || (encounter.count && !load_combat_pace(campaign, &state, &encounter, error))
        || (!state.independent && !td_npc_load(db, "granary-rat", &rat, &rat_found, error))) return false;
    *view = (TdGameView){
        .seconds = state.seconds, .copper = state.copper, .hp = state.hp, .max_hp = state.max_hp,
        .armor_class = td_combatant_ac(&state, &encounter, 0), .first_slots = state.spell_slots[0],
        .second_slots = state.spell_slots[1], .third_slots = state.spell_slots[2],
        .concentrating = td_active_concentration(&state) != TD_CONCENTRATION_NONE,
        .concentration_name = td_concentration_name(td_active_concentration(&state)),
        .invisible_seconds = td_active_concentration(&state) == TD_INVISIBILITY
            ? state.concentration_until - state.seconds : 0,
        .size_effect = td_concentration_name(td_size_effect(&state, TD_PLAYER_ACTOR, state.actor.id)),
        .moonbeam = td_zone_active(&state), .moonbeam_x = state.zone.x, .moonbeam_y = state.zone.y,
        .gust_of_wind = td_gust_active(&state),
        .death_successes = state.death_successes, .death_failures = state.death_failures,
        .petrified = td_petrified(&encounter, 0), .caltrops_wound = state.caltrops_wound,
        .spell_dc = state.profile ? td_player_spell_dc(&state, state.profile->casting) : 0,
        .character = state.actor, .hit_die = state.profile ? state.profile->hit_die : td_hit_die(&state.actor),
        .action_surge_available = td_has_action_surge(&state.actor) && !state.action_surge_spent,
        .second_wind_available = state.actor.character_class == TD_FIGHTER && !state.second_wind_spent,
        .hit_dice = state.hit_dice, .max_hit_dice = state.actor.level,
    };
    snprintf(view->actor_id, sizeof view->actor_id, "%s", state.actor.id);
    snprintf(view->location, sizeof view->location, "%s", state.place);
    view->temporary_hp = td_temporary_hp(&state);
    if (view->temporary_hp) {
        view->temporary_seconds = state.ward.expires - state.seconds;
        view->melee_cold = state.ward.cold;
    }
    if (state.projected_effect.kind && state.projected_effect.expires > state.seconds) {
        view->effect_target = state.projected_effect.target;
        view->effect_expires = state.projected_effect.expires;
    }
    memcpy(view->spell_slots, state.spell_slots, sizeof view->spell_slots);
    if (!td_spellbook_view(db, &state, view, error)
        || !td_regeneration_expiry(db, TD_PLAYER_ACTOR, state.actor.id, state.seconds, &view->regeneration_until, error))
        return false;
    td_encounter_view(&encounter, state.actor.id, state.actor.name, view);
    view->resource_turns = encounter.count && (state.turn_flags & TD_RESOURCE_TURNS);
    view->offhand_ready = view->player_turn && (state.turn_flags & TD_OFFHAND_READY)
        && encounter.fighters[0].bonus == TD_BONUS_READY;
    if (!td_familiar_view(db, &state, view, error)) return false;
    if (state.pocket.item) {
        view->has_pocket = true;
        view->pocket_limit = td_pocket_limit(&state);
        view->pocket_prepared = state.pocket.prepared;
        view->pocket_spent = state.pocket.spent;
        view->pocket_seconds = state.pocket.until ? state.pocket.until - state.seconds : 0;
        strcpy(view->pocket_origin, state.pocket.title);
    }
    if (state.profile && state.profile->vessel) {
        view->has_wrath = true;
        if (!td_vessel_carried(db, &state, &view->vessel_carried, error)) return false;
        view->wrath_ready = view->vessel_carried && view->player_turn && !encounter.wrath_used
            && !encounter.fighters[0].form.kind && state.hp && !td_incapacitated(&encounter, 0);
    }
    if (state.profile) {
        memcpy(view->granted_spells,state.profile->grants,sizeof view->granted_spells);
        view->spent_grants=state.spent_grants;
    }
    if (td_active_concentration(&state)==TD_HEX) {
        static const char *const names[]={"str","dex","con","int","wis","cha"};
        view->hex_ability=names[state.mark.ability];
        view->hex_seconds=state.concentration_until-state.seconds;
        view->hex_transfer=state.mark.transfer;
        for (size_t i=0;i<view->combatant_count;++i) {
            const TdCombatantView *f=&view->combatants[i];
            if (!f->player && f->visible_to_player && !view->hex_transfer && !strcmp(f->id,state.mark.target))
                snprintf(view->hex_visible_target,sizeof view->hex_visible_target,"%s",f->name);
        }
    }
    for (size_t i = 0; i < view->combatant_count; ++i) {
        TdCombatantView *actor = &view->combatants[i];
        TdActorKind kind = actor->player ? TD_PLAYER_ACTOR : TD_NPC_ACTOR;
        actor->size_effect = td_concentration_name(td_size_effect(&state, kind, actor->id));
        if (!td_regeneration_expiry(db, kind, actor->id, state.seconds, &actor->regeneration_until, error)) return false;
    }
    if (view->in_combat && view->moonbeam) {
        for (int y = 0; y < TD_BOARD_HEIGHT; ++y) {
            for (int x = 0; x < TD_BOARD_WIDTH; ++x) {
                if (td_zone_contains(&state, &encounter, x + 1, y + 1) && view->terrain[y][x] == '.') {
                    view->terrain[y][x] = '*';
                }
            }
        }
    }
    if (view->in_combat && view->gust_of_wind) {
        TdWindArea wind = td_wind_area(&state, &encounter);
        for (int y = 0; y < TD_BOARD_HEIGHT; ++y) {
            for (int x = 0; x < TD_BOARD_WIDTH; ++x) {
                if (wind.cells[y][x] && view->terrain[y][x] == '.') view->terrain[y][x] = '~';
            }
        }
    }
    if (state.independent) {
        const char *actions = view->in_combat
            ? (view->player_turn ? "step, attack, shoot, cast, disengage, withdraw, end-turn" : "enemy-turn")
            : "move to an exit, wait, short-rest, long-rest";
        snprintf(view->actions, sizeof view->actions, "%s", actions);
    } else {
        td_willowbank_hints(&state, rat_found && rat.hp > 0 && !strcmp(rat.location_id, state.location_id), view);
    }
    if (view->player_turn && view->resource_turns && encounter.action_spent)
        snprintf(view->actions, sizeof view->actions, "step, stand, %s%send-turn", view->offhand_ready ? "offhand, " : "",
                 view->can_surge ? "action-surge, " : "");
    if (view->second_wind_available && !state.petrified && (!encounter.count ||
        (view->player_turn && encounter.fighters[0].bonus == TD_BONUS_READY &&
         !encounter.fighters[0].form.kind && !td_incapacitated(&encounter, 0)))) {
        size_t len = strlen(view->actions);
        snprintf(view->actions + len, sizeof view->actions - len, ", second-wind");
    }
    if (state.pocket.until)
        snprintf(view->actions, sizeof view->actions, "exit-vessel, wait, short-rest, examine-prop (%d seconds left)", view->pocket_seconds);
    if (!state.hp) {
        const char *action = state.death_failures == 3 ? "" : state.death_successes == 3 ? "recover"
            : encounter.count && encounter.turn ? "enemy-turn" : "death-save";
        snprintf(view->actions, sizeof view->actions, "%s", action);
    }
    if (view->petrified && state.hp)
        snprintf(view->actions, sizeof view->actions, "%s", encounter.count
                 ? encounter.turn ? "enemy-turn" : "end-turn" : "wait");
    if (view->reaction_pending) strcpy(view->actions, "release, pass-ready");
    if (!td_local_npcs(db, state.location_id, view->occupants, sizeof view->occupants, error)) return false;

    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT COALESCE(body ->> '$.layoutDescription',''), COALESCE("
        " (SELECT group_concat(value, ', ') FROM json_each(body, '$.connections') WHERE type='text'),''),"
        " (SELECT count(*) FROM json_each(body, '$.connections') WHERE type='text')"
        " FROM world_record WHERE id=?1";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, state.location_id);
    int status = sqlite3_step(statement);
    if (status == SQLITE_ROW) {
        snprintf(view->description, sizeof view->description, "%s", td_column_text(statement, 0));
        snprintf(view->exits, sizeof view->exits, "%s", td_column_text(statement, 1));
        view->exit_count = sqlite3_column_int(statement, 2);
    } else {
        td_fail(error, "Could not load the active location.");
    }
    sqlite3_finalize(statement);
    return status == SQLITE_ROW && td_scene_view(db, &state, view, error)
        && td_festival_scene(db, &state, view, error)
        && td_market_scene(db, &state, view, error);
}

bool td_game_view(TdCampaign *campaign, TdGameView *view, TdError *error)
{
    sqlite3 *db = campaign->db;
    if (!td_execute(db, "BEGIN", error)) return false;
    return td_close_transaction(db, td_load_game_view(campaign, view, error), error);
}

bool td_game_load(TdCampaign *campaign, TdLoadView *view, TdLoadVisitor visit, void *context, TdError *error)
{
    sqlite3 *db = campaign->db;
    if (!td_execute(db, "BEGIN", error)) return false;
    TdPlayState state;
    bool present;
    bool ok = td_load_current_state(campaign, &state, &present, error)
        && (present || td_fail(error, "Start play before weighing your pack."))
        && td_gear_apply_abilities(db, &state.actor, error)
        && td_load_read(campaign, &state, view, NULL, visit, context, error);
    return td_close_transaction(db, ok, error);
}

static bool read_journal(TdCampaign *campaign, const char *id, TdJournalVisitor visit, void *context,
                         TdError *error)
{
    sqlite3 *db = campaign->db;
    sqlite3_stmt *statement = NULL;
    const char *sql = id ? "SELECT id,message,dice,details FROM game_event WHERE id=?1"
         : "SELECT id,message,dice,details FROM game_event ORDER BY sequence";
    if (!td_prepare(db, &statement, sql, error)) return false;
    if (id) td_bind_text(statement, 1, id);
    int status;
    while ((status = sqlite3_step(statement)) == SQLITE_ROW) {
        TdGameResult result = {0};
        read_result(statement, 1, &result);
        visit(context, td_column_text(statement, 0), &result);
    }
    bool ok = status == SQLITE_DONE || td_fail(error, "Campaign database: %s", sqlite3_errmsg(db));
    sqlite3_finalize(statement);
    return ok;
}

bool td_game_journal(TdCampaign *campaign, TdJournalVisitor visit, void *context, TdError *error)
{
    return read_journal(campaign, NULL, visit, context, error);
}

bool td_game_journal_entry(TdCampaign *campaign, const char *id, TdJournalVisitor visit, void *context,
                           TdError *error)
{
    if (!td_valid_id(id)) return td_fail(error, "Invalid journal entry ID.");
    return read_journal(campaign, id, visit, context, error);
}
