#include "game_internal.h"

#include <stdio.h>
#include <string.h>

/* One owner and one bound inventory row per prototype save. The pocket has
   its own world location but no graph edge to the changing exterior. */
static const char default_scene[] =
#include "vessel-interior.inc"
;

int td_pocket_limit(const TdPlayState *state)
{
    return 7200 * (2 + (state->actor.level - 1) / 4);
}

static bool changed(sqlite3 *db, sqlite3_stmt *q, TdError *error)
{
    bool ok = td_step_done(db, q, error) && (sqlite3_changes(db) == 1
        || td_fail(error, "The vessel binding could not be updated."));
    sqlite3_finalize(q);
    return ok;
}

bool td_pocket_init(sqlite3 *db, const TdPlayState *state, TdError *error)
{
    TdInventoryItem item;
    if (!td_inventory_find(db, state->profile->vessel, &item, error)) return false;
    if (!item.id || item.quantity != 1) return td_fail(error, "A unique vessel is required.");
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db, &q, "INSERT INTO world_record(id,kind,title,gm_only,body)"
            " SELECT ?1,'location',?2,0,json_object('connections',json_array(),'layoutDescription','',"
            " 'interior',json_object('shape','cylinder','radiusFeet',20,'heightFeet',20,"
            " 'maxAreaSpan',8,'tacticalAllowed',0,'vessel',?3,'entrances',json_array()))"
            " WHERE NOT EXISTS(SELECT 1 FROM world_record WHERE kind='location' AND title=?2 COLLATE NOCASE)", error))
        return false;
    td_bind_text(q, 1, TD_POCKET_ID);
    td_bind_text(q, 2, TD_POCKET_TITLE);
    td_bind_text(q, 3, state->profile->vessel);
    if (!changed(db, q, error) || !td_prepare(db, &q,
            "INSERT INTO vessel_space(owner,item,interior) VALUES(?1,?2,?3)", error)) return false;
    td_bind_text(q, 1, state->actor.id);
    sqlite3_bind_int64(q, 2, item.id);
    td_bind_text(q, 3, TD_POCKET_ID);
    return changed(db, q, error);
}

bool td_pocket_load(sqlite3 *db, TdPlayState *state, TdError *error)
{
    if (!state->profile || !state->profile->respite) return true;
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db, &q,
            "SELECT v.item,v.until,v.spent,w.id,w.title,m.id FROM vessel_space v"
            " LEFT JOIN world_record w ON w.id=v.outside LEFT JOIN scene_map m ON m.location=v.interior"
            " WHERE v.owner=?1 AND v.interior=?2", error)) return false;
    td_bind_text(q, 1, state->actor.id);
    td_bind_text(q, 2, TD_POCKET_ID);
    bool ok = sqlite3_step(q) == SQLITE_ROW;
    if (ok) {
        state->pocket.item = sqlite3_column_int64(q, 0);
        state->pocket.until = sqlite3_column_int(q, 1);
        state->pocket.spent = sqlite3_column_int(q, 2);
        state->pocket.prepared = td_column_text(q, 5) != NULL;
        bool inside = !strcmp(state->location_id, TD_POCKET_ID);
        ok = inside == (state->pocket.until != 0);
        if (inside && ok) {
            ok = td_column_text(q, 3) && td_column_text(q, 4) && state->pocket.prepared;
            if (ok) {
                snprintf(state->pocket.outside, sizeof state->pocket.outside, "%s", td_column_text(q, 3));
                snprintf(state->pocket.title, sizeof state->pocket.title, "%s", td_column_text(q, 4));
            }
        }
    }
    sqlite3_finalize(q);
    return ok || td_fail(error, "The vessel and its return location disagree with the save.");
}

bool td_pocket_allowed(const TdPlayState *state, const char *action)
{
    if (!state->pocket.until) return true;
    return !strcmp(action, "exit-vessel") || !strcmp(action, "wait") || !strcmp(action, "wait-until")
        || !strcmp(action, "short-rest") || !strcmp(action, "cast") || !strcmp(action, "end-concentration")
        || !strcmp(action, "dismiss-illusion") || !strcmp(action, "drink") || td_scene_action(action);
}

static bool leave(sqlite3 *db, TdPlayState *state, TdPlayDice *dice, bool expired, TdError *error)
{
    sqlite3_stmt *q = NULL;
    // The starting vessel has no catalog, value, or weight metadata. Restore
    // the same identity. Inventory acquisitions are unavailable inside.
    if (!td_prepare(db, &q, "INSERT INTO inventory(id,name,quantity) VALUES(?1,?2,1)", error)) return false;
    sqlite3_bind_int64(q, 1, state->pocket.item);
    td_bind_text(q, 2, state->profile->vessel);
    if (!changed(db, q, error) || !td_prepare(db, &q,
            "UPDATE vessel_space SET outside=NULL,until=0 WHERE owner=?1 AND until>0", error)) return false;
    td_bind_text(q, 1, state->actor.id);
    if (!changed(db, q, error)) return false;
    strcpy(state->location_id, state->pocket.outside);
    strcpy(state->place, state->pocket.title);
    state->pocket.until = 0;
    size_t n = expired ? strlen(dice->result->message) : 0;
    snprintf(dice->result->message + n, sizeof dice->result->message - n, "%sYou return to %s.",
             expired ? " Bottled Respite ends. " : "", state->place);
    return true;
}

bool td_pocket_transition(sqlite3 *db, TdPlayState *state, TdPlayDice *dice, bool enter, TdError *error)
{
    if (!state->pocket.item || *dice->command->target)
        return td_fail(error, "Bottled Respite requires its bound vessel and no target.");
    if (!enter) return state->pocket.until ? leave(db, state, dice, false, error)
        : td_fail(error, "You are outside the vessel.");
    if (state->pocket.spent) return td_fail(error, "Bottled Respite needs a long rest.");
    int duration = td_pocket_limit(state);
    if (state->seconds > INT32_MAX - duration - 600) return td_fail(error, "Not enough clock time for entry.");
    TdInventoryItem item;
    if (!td_inventory_find(db, state->profile->vessel, &item, error)) return false;
    if (item.id != state->pocket.item || item.quantity != 1 || item.unidentified)
        return td_fail(error, "Carry the original bound vessel to enter.");
    if (!state->pocket.prepared && !td_prepare_scene_tx(db, default_scene, false, error)) return false;
    if (!td_inventory_take_row(db, &item, 1, error)) return false;
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db, &q, "UPDATE vessel_space SET outside=?1,until=?2,spent=1 WHERE owner=?3 AND spent=0", error))
        return false;
    td_bind_text(q, 1, state->location_id);
    sqlite3_bind_int(q, 2, state->seconds + duration);
    td_bind_text(q, 3, state->actor.id);
    if (!changed(db, q, error)) return false;
    state->pocket.until = state->seconds + duration;
    state->pocket.spent = true;
    strcpy(state->location_id, TD_POCKET_ID);
    strcpy(state->place, TD_POCKET_TITLE);
    snprintf(dice->result->message, sizeof dice->result->message, "You enter the vessel for up to %d hours.", duration / 3600);
    return true;
}

bool td_pocket_tick(sqlite3 *db, TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    if (!state->pocket.item) return true;
    if (!strcmp(dice->command->action, "long-rest")) {
        sqlite3_stmt *q = NULL;
        if (!td_prepare(db, &q, "UPDATE vessel_space SET spent=0 WHERE owner=?1 AND until=0", error)) return false;
        td_bind_text(q, 1, state->actor.id);
        return changed(db, q, error);
    }
    if (!state->pocket.until || state->seconds < state->pocket.until) return true;
    if (state->seconds > state->pocket.until) {
        if (strcmp(dice->command->action, "wait") && strcmp(dice->command->action, "wait-until"))
            return td_fail(error, "That would exceed Bottled Respite. Use a shorter action or exit first.");
        state->seconds = state->pocket.until;
        snprintf(dice->result->message, sizeof dice->result->message, "Your wait is interrupted.");
    }
    return leave(db, state, dice, true, error);
}
