#include "game_internal.h"
#include <string.h>

/* The plan owns the hold, including its lifetime across a round boundary.
 * Rehydrate the ordinary damage/concentration machinery without widening
 * the legacy play_state constraint or inventing a second expiry clock. */
bool td_load_held_spell(sqlite3 *db, TdPlayState *state, TdError *error)
{
    if (sqlite3_table_column_metadata(db,"main","encounter_ready","plan",NULL,NULL,NULL,NULL,NULL) != SQLITE_OK)
        return true;
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db,&q,"SELECT plan FROM encounter_ready WHERE id=1",error)) return false;
    int rc = sqlite3_step(q);
    bool held = rc == SQLITE_ROW && td_readied_spell(td_column_text(q,0));
    sqlite3_finalize(q);
    if (rc != SQLITE_DONE && rc != SQLITE_ROW) return td_fail(error,"Cannot restore a readied spell.");
    if (held) {
        if (td_active_concentration(state)) return td_fail(error,"Conflicting concentration effects.");
        state->concentration = TD_HELD_SPELL;
        state->concentration_until = INT32_MAX;
    }
    return true;
}

/* The journal owns the immutable cast. Only its active link lives in the
 * encounter, so replaying an older action cannot resurrect or retarget it.
 * The event is appended later in the same command transaction. */
static bool bless_table(sqlite3 *db, bool *present, TdError *error)
{
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db, &q, "SELECT 1 FROM sqlite_schema WHERE type='table' AND name='encounter_bless'", error))
        return false;
    int rc = sqlite3_step(q);
    sqlite3_finalize(q);
    *present = rc == SQLITE_ROW;
    return *present || rc == SQLITE_DONE || td_fail(error, "Cannot inspect Bless state.");
}

bool td_save_bless(sqlite3 *db, const TdPlayState *state, TdError *error)
{
    bool present;
    if (!bless_table(db, &present, error)) return false;
    if (td_active_concentration(state) != TD_BLESS)
        return !present || td_execute(db, "DELETE FROM encounter_bless", error);
    if (!present && !td_execute(db,
        "CREATE TABLE encounter_bless("
        " id INTEGER PRIMARY KEY CHECK(id=1) REFERENCES encounter(id) ON DELETE CASCADE,"
        " origin_cast_id TEXT NOT NULL REFERENCES game_event(id) DEFERRABLE INITIALLY DEFERRED)", error))
        return false;
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db, &q, "INSERT INTO encounter_bless VALUES(1,?1)"
        " ON CONFLICT(id) DO UPDATE SET origin_cast_id=excluded.origin_cast_id", error)) return false;
    td_bind_text(q, 1, state->bless.origin.id);
    bool ok = td_step_done(db, q, error);
    sqlite3_finalize(q);
    return ok;
}

bool td_load_bless(sqlite3 *db, TdPlayState *state, TdError *error)
{
    bool present;
    if (!bless_table(db, &present, error)) return false;
    if (!present) return true;
    /* LEFT joins keep broken links and empty lists visible as invalid rows.
       Seats, distance and allegiance at roll time do not select recipients. */
    const char *sql =
        "SELECT b.origin_cast_id, json_extract(e.details,'$.bless.applied_at'),"
        " json_extract(e.details,'$.bless.expires'), json_extract(e.details,'$.bless.level'),"
        " json_extract(r.value,'$.kind'), json_extract(r.value,'$.id'),"
        " e.actor_id=?1 AND e.action='cast' AND json_extract(e.details,'$.bless.caster')=?1"
        " AND json_extract(e.details,'$.bless.status')='applied'"
        " AND json_extract(e.details,'$.bless.origin_cast_id')=e.id"
        " AND json_type(e.details,'$.bless.recipients')='array'"
        " AND json_type(r.value,'$.id')='text'"
        " AND EXISTS(SELECT 1 FROM encounter_fighter f WHERE f.encounter_id=b.id AND"
        " ((json_extract(r.value,'$.kind')='player' AND f.seat=0 AND json_extract(r.value,'$.id')=?1)"
        " OR (json_extract(r.value,'$.kind')='npc' AND f.npc_id=json_extract(r.value,'$.id'))))"
        " FROM encounter_bless b LEFT JOIN game_event e ON e.id=b.origin_cast_id"
        " LEFT JOIN json_each(e.details,'$.bless.recipients') r ON true ORDER BY r.key";
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db, &q, sql, error)) return false;
    td_bind_text(q, 1, state->actor.id);
    TdModifierSource source = {.group = TD_MODIFIER_BLESS, .caster.kind = TD_PLAYER_ACTOR};
    strcpy(source.caster.id, state->actor.id);
    int rc;
    while ((rc = sqlite3_step(q)) == SQLITE_ROW) {
        sqlite3_int64 start = sqlite3_column_int64(q, 1), level = sqlite3_column_int64(q, 3);
        const char *id = td_column_text(q, 5);
        if (!sqlite3_column_int(q, 6) || !td_cast_origin_load(q, 0, &source.origin)
            || sqlite3_column_type(q, 1) != SQLITE_INTEGER || start < 0 || start > state->seconds
            || start > INT32_MAX - TD_BLESS_DURATION || sqlite3_column_type(q, 2) != SQLITE_INTEGER
            || sqlite3_column_int64(q, 2) != start + TD_BLESS_DURATION || sqlite3_column_type(q, 3) != SQLITE_INTEGER
            || level < 1 || level > 9 || source.recipient_count >= (size_t)level + 2
            || source.recipient_count >= TD_FIGHTERS_MAX || !td_valid_id(id)
            || (size_t)sqlite3_column_bytes(q, 5) != strlen(id)) break;
        source.applied_at = (int)start;
        source.expires = source.applied_at + TD_BLESS_DURATION;
        TdActorRef *actor = &source.recipients[source.recipient_count++];
        actor->kind = !strcmp(td_column_text(q, 4), "player") ? TD_PLAYER_ACTOR : TD_NPC_ACTOR;
        strcpy(actor->id, id);
    }
    sqlite3_finalize(q);
    if (rc != SQLITE_DONE) return td_fail(error, "Invalid saved Bless source.");
    if (!source.recipient_count) return true;
    if (!td_validate_modifier_sources(&source, 1, state->seconds, error)) return false;
    if (source.expires <= state->seconds) return true;
    if (td_active_concentration(state)) return td_fail(error, "Conflicting concentration effects.");
    state->bless = source;
    state->concentration = TD_BLESS;
    state->concentration_until = source.expires;
    return true;
}

/* Legacy saves need no migration. Only a live declaration or interrupted
 * NPC activation needs an extra row. Deleting the fight expires both. */
static bool ready_state(sqlite3 *db, TdEncounter *e, bool save, TdError *error)
{
    bool needed = e->ready[0] || e->resuming;
    if (save && needed && !td_execute(db,
        "CREATE TABLE IF NOT EXISTS encounter_ready("
        " id INTEGER PRIMARY KEY CHECK(id=1) REFERENCES encounter(id) ON DELETE CASCADE,"
        " plan TEXT NOT NULL, pending INTEGER NOT NULL CHECK(pending BETWEEN 0 AND 2),"
        " resuming INTEGER NOT NULL CHECK(resuming IN (0,1)))", error)) return false;
    if (!save || !needed) {
        sqlite3_stmt *exists = NULL;
        if (!td_prepare(db,&exists,"SELECT 1 FROM sqlite_schema WHERE type='table' AND name='encounter_ready'",error))
            return false;
        int rc = sqlite3_step(exists);
        sqlite3_finalize(exists);
        if (rc != SQLITE_ROW) return rc == SQLITE_DONE || td_fail(error,"Cannot inspect readied actions.");
    }
    if (save && !needed) return td_execute(db,"DELETE FROM encounter_ready",error);
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db,&q,save ? "INSERT OR REPLACE INTO encounter_ready VALUES(1,?1,?2,?3)"
                               : "SELECT plan,pending,resuming FROM encounter_ready",error)) return false;
    bool ok;
    if (save) {
        td_bind_text(q,1,e->ready);
        sqlite3_bind_int(q,2,e->pending);
        sqlite3_bind_int(q,3,e->resuming);
        ok = td_step_done(db,q,error);
    } else {
        int rc = sqlite3_step(q);
        ok = rc == SQLITE_DONE;
        if (rc == SQLITE_ROW && sqlite3_column_bytes(q,0) <= TD_MAX_NAME) {
            strcpy(e->ready,td_column_text(q,0));
            e->pending = sqlite3_column_int(q,1);
            e->resuming = sqlite3_column_int(q,2);
            ok = (!e->pending || (e->turn && e->ready[0])) && (!e->resuming || e->turn);
        }
        if (!ok) td_fail(error,"Invalid readied action state.");
    }
    sqlite3_finalize(q);
    return ok;
}



/* Encounter row serialization only. The command owns the transaction; loading
   and saving delegate form, condition and area state to their existing owners.
   Action resolution and receipt construction stay in encounter.c. */

bool td_companions_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "CREATE TABLE IF NOT EXISTS encounter_companion("
        " encounter_id INTEGER NOT NULL, seat INTEGER NOT NULL CHECK(seat>0),"
        " until_round INTEGER NOT NULL CHECK(until_round>0), PRIMARY KEY(encounter_id,seat),"
        " FOREIGN KEY(encounter_id,seat) REFERENCES encounter_fighter(encounter_id,seat) ON DELETE CASCADE)", error);
}

bool td_encounter_load(sqlite3 *db, const TdPlayState *state, TdEncounter *encounter, TdError *error)
{
    *encounter = (TdEncounter){.player_state = state, .player_petrified = state->petrified,
                               .player_caltrops_wound = state->caltrops_wound};
    if (!td_load_terrain(db, state->location_id, encounter, error)
        || !td_scene_refresh_light(db, state->location_id, encounter, error)) return false;
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT e.turn,e.round,f.seat,f.npc_id,f.initiative,f.x,f.y,f.remaining,f.reaction,f.bonus,f.active,f.disengaged,"
        " e.zone_used,e.action_spent,f.prone,f.movement_halted,c.until_round,e.sneak_used,e.wrath_used,f.help_ally,f.help_target,f.extra_movement"
        " FROM encounter e JOIN encounter_fighter f ON f.encounter_id=e.id"
        " LEFT JOIN encounter_companion c ON c.encounter_id=f.encounter_id AND c.seat=f.seat WHERE e.id=1 ORDER BY f.seat";
    if (!td_prepare(db, &statement, sql, error)) return false;
    int status;
    bool ok = true;
    while (ok && (status = sqlite3_step(statement)) == SQLITE_ROW) {
        int seat = sqlite3_column_int(statement, 2);
        if (seat != encounter->count || seat >= TD_FIGHTERS_MAX) {
            ok = td_fail(error, "Invalid saved combatant order.");
            break;
        }
        encounter->turn = sqlite3_column_int(statement, 0);
        encounter->round = sqlite3_column_int(statement, 1);
        encounter->zone_entries = (unsigned)sqlite3_column_int(statement, 12);
        encounter->sneak_used = sqlite3_column_int(statement, 17) != 0;
        encounter->wrath_used = sqlite3_column_int(statement, 18) != 0;
        encounter->action_spent = sqlite3_column_int(statement, 13) != 0;
        TdFighter *fighter = &encounter->fighters[encounter->count++];
        fighter->help_ally = sqlite3_column_int(statement, 19);
        fighter->help_target = sqlite3_column_int(statement, 20);
        fighter->initiative = sqlite3_column_int(statement, 4);
        fighter->x = sqlite3_column_int(statement, 5);
        fighter->y = sqlite3_column_int(statement, 6);
        fighter->remaining = sqlite3_column_int(statement, 7) + sqlite3_column_int(statement, 21);
        fighter->reaction = sqlite3_column_int(statement, 8) != 0;
        fighter->bonus = sqlite3_column_int(statement, 9);
        fighter->active = sqlite3_column_int(statement, 10) != 0;
        fighter->disengaged = sqlite3_column_int(statement, 11) != 0;
        fighter->prone = sqlite3_column_int(statement, 14) != 0;
        fighter->movement_halted = sqlite3_column_int(statement, 15) != 0;
        fighter->companion_until_round = sqlite3_column_int(statement, 16);
        if (seat) {
            bool found;
            ok = td_npc_load(db, td_column_text(statement, 3), &fighter->npc, &found, error)
                && (found || td_fail(error, "The encounter has a missing NPC."));
        }
    }
    if (ok && status != SQLITE_DONE) ok = td_fail(error, "Campaign database: %s", sqlite3_errmsg(db));
    sqlite3_finalize(statement);
    for (int i = 0; ok && i < encounter->count; ++i) {
        const TdFighter *f = &encounter->fighters[i];
        if (!f->help_ally && !f->help_target) continue;
        int ally = f->help_ally - 1, enemy = f->help_target - 1;
        if (ally < 0 || ally >= encounter->count || enemy < 0 || enemy >= encounter->count
            || ally == i || !f->active || !encounter->fighters[ally].active || !encounter->fighters[enemy].active
            || td_opposing_sides(encounter, i, ally) || !td_opposing_sides(encounter, i, enemy))
            return td_fail(error, "Invalid saved Help participants.");
    }
    /* Before explicit action costs, Disengage alone marked the action spent.
     * A subsequent surge is the only way to have this protection and a free action. */
    if (encounter->count && !encounter->turn && encounter->fighters[0].disengaged
        && !state->action_surge_spent) encounter->action_spent = true;
    encounter->participants = encounter->count;
    return ok && (!encounter->count || (encounter->turn < encounter->count
        && encounter->fighters[encounter->turn].active)
        || td_fail(error, "The saved encounter has an invalid current turn."))
        && td_forms_load(db, encounter, error)
        && td_conditions_load(db, encounter, error) && td_areas_load(db, state, encounter, error)
        && td_illusion_load(db, state, encounter, error)
        && td_tracks_load(db, encounter, error)
        && (!encounter->count || ready_state(db, encounter, false, error));
}

static bool save_companions(sqlite3 *db, const TdEncounter *encounter, TdError *error)
{
    if (!td_execute(db, "DELETE FROM encounter_companion WHERE encounter_id=1", error)) return false;
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement,
        "INSERT INTO encounter_companion(encounter_id,seat,until_round) VALUES(1,?1,?2)", error)) return false;
    bool ok = true;
    for (int i = 1; ok && i < encounter->count; ++i) {
        const TdFighter *fighter = &encounter->fighters[i];
        if (!fighter->active || !fighter->companion_until_round) continue;
        sqlite3_bind_int(statement, 1, i);
        sqlite3_bind_int(statement, 2, fighter->companion_until_round);
        ok = td_step_done(db, statement, error);
        sqlite3_reset(statement);
    }
    sqlite3_finalize(statement);
    return ok;
}

bool td_encounter_save(sqlite3 *db, TdEncounter *encounter, TdError *error)
{
    if (!encounter->count)
        return td_conditions_save(db, encounter, error)
            && td_execute(db, "DELETE FROM encounter WHERE id=1", error);
    sqlite3_stmt *statement = NULL;
    const char *header =
        "INSERT INTO encounter(id,turn,round,zone_used,action_spent,sneak_used,wrath_used) VALUES(1,?1,?2,?3,?4,?5,?6)"
        " ON CONFLICT(id) DO UPDATE SET turn=excluded.turn,round=excluded.round,zone_used=excluded.zone_used,"
        " action_spent=excluded.action_spent,sneak_used=excluded.sneak_used,wrath_used=excluded.wrath_used";
    if (!td_prepare(db, &statement, header, error)) return false;
    sqlite3_bind_int(statement, 1, encounter->turn);
    sqlite3_bind_int(statement, 2, encounter->round);
    sqlite3_bind_int(statement, 3, (int)encounter->zone_entries);
    sqlite3_bind_int(statement, 4, encounter->action_spent);
    sqlite3_bind_int(statement, 5, encounter->sneak_used);
    sqlite3_bind_int(statement, 6, encounter->wrath_used);
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    const char *row =
        "INSERT INTO encounter_fighter(encounter_id,seat,npc_id,initiative,x,y,remaining,reaction,bonus,active,disengaged,prone,movement_halted,help_ally,help_target,extra_movement)"
        " VALUES(1,?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15)"
        " ON CONFLICT(encounter_id,seat) DO UPDATE SET initiative=excluded.initiative,x=excluded.x,y=excluded.y,remaining=excluded.remaining,"
        " reaction=excluded.reaction,bonus=excluded.bonus,active=excluded.active,disengaged=excluded.disengaged,prone=excluded.prone,"
        " movement_halted=excluded.movement_halted,help_ally=excluded.help_ally,help_target=excluded.help_target,extra_movement=excluded.extra_movement";
    if (!ok || !td_prepare(db, &statement, row, error)) return false;
    for (int i = 0; ok && i < encounter->count; ++i) {
        const TdFighter *fighter = &encounter->fighters[i];
        sqlite3_bind_int(statement, 1, i);
        if (i) td_bind_text(statement, 2, fighter->npc.id);
        else sqlite3_bind_null(statement, 2);
        const int values[] = {
            fighter->initiative, fighter->x, fighter->y,
            fighter->remaining > TD_SPEED ? TD_SPEED : fighter->remaining,
            fighter->reaction, fighter->bonus, fighter->active, fighter->disengaged, fighter->prone, fighter->movement_halted,
            fighter->help_ally, fighter->help_target,
            fighter->remaining > TD_SPEED ? fighter->remaining - TD_SPEED : 0,
        };
        for (size_t j = 0; j < sizeof values / sizeof values[0]; ++j) {
            sqlite3_bind_int(statement, (int)j + 3, values[j]);
        }
        ok = td_step_done(db, statement, error);
        sqlite3_reset(statement);
    }
    sqlite3_finalize(statement);
    return ok && save_companions(db, encounter, error) && td_forms_save(db, encounter, error)
        && td_conditions_save(db, encounter, error) && td_areas_save(db, encounter, error)
        && td_tracks_save(db, encounter, error) && ready_state(db, encounter, true, error);
}
