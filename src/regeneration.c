#include "game_internal.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

#include "recurring-heals.inc"

enum { REGENERATE_CAST_SECONDS = 60, REGENERATE_BONUS = 15, HEAL_TICK_SECONDS = 6 };

typedef struct {
    TdActorKind kind;
    char target[TD_MAX_ACTOR_ID + 1], source[TD_MAX_ACTOR_ID + 1];
    int expires, cursor, hp_per_tick;
} TdRecurringHeal;

bool td_regeneration_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "CREATE TABLE recurring_heal ("
        " target_kind INTEGER NOT NULL CHECK(target_kind IN (0,1)), target_id TEXT NOT NULL,"
        " caster_id TEXT NOT NULL REFERENCES actor(id), expires INTEGER NOT NULL,"
        " cursor INTEGER NOT NULL CHECK(cursor>=0), hp_per_tick INTEGER NOT NULL CHECK(hp_per_tick>0),"
        " CHECK(expires>0), PRIMARY KEY(target_kind,target_id));", error);
}

static void read_effect(sqlite3_stmt *row, TdRecurringHeal *effect)
{
    effect->kind = sqlite3_column_int(row, 0);
    snprintf(effect->target, sizeof effect->target, "%s", td_column_text(row, 1));
    snprintf(effect->source, sizeof effect->source, "%s", td_column_text(row, 2));
    effect->expires = sqlite3_column_int(row, 3);
    effect->cursor = sqlite3_column_int(row, 4);
    effect->hp_per_tick = sqlite3_column_int(row, 5);
}

static bool load_effect(sqlite3 *db, TdActorKind kind, const char *target, TdRecurringHeal *effect, TdError *error)
{
    const char *sql = "SELECT target_kind,target_id,caster_id,expires,cursor,hp_per_tick FROM recurring_heal"
                      " WHERE target_kind=?1 AND target_id=?2";
    sqlite3_stmt *row = NULL;
    if (!td_prepare(db, &row, sql, error)) return false;
    sqlite3_bind_int(row, 1, kind);
    td_bind_text(row, 2, target);
    int status = sqlite3_step(row);
    if (status == SQLITE_ROW) read_effect(row, effect);
    sqlite3_finalize(row);
    return status == SQLITE_ROW || status == SQLITE_DONE || td_fail(error, "Could not read recurring healing.");
}

bool td_regeneration_expiry(sqlite3 *db, TdActorKind kind, const char *target, int now, int *expires, TdError *error)
{
    TdRecurringHeal effect = {0};
    if (!load_effect(db, kind, target, &effect, error)) return false;
    *expires = effect.expires > now ? effect.expires : 0;
    return true;
}

bool td_is_regenerate(const char *request)
{
    static const char slug[] = "regenerate";
    size_t n = sizeof slug - 1;
    return !strncmp(request, slug, n) && (!request[n] || request[n] == ' ' || request[n] == '@');
}

bool td_cast_regenerate(sqlite3 *db, TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    const char *request = dice->command->target;
    if (!td_player_spell_preparation(db, state, request, error)) return false;
    const char *args = request + strlen("regenerate");
    int level = 7;
    if (*args == '@') {
        if (args[1] < '7' || args[1] > '9' || (args[2] && args[2] != ' '))
            return td_fail(error, "Use a seventh-, eighth-, or ninth-level slot for Regenerate.");
        level = args[1] - '0';
        args += 2;
    }
    args += strspn(args, " ");
    TdNpc npc;
    TdNpc *target = NULL;
    if (*args && strcmp(args, "self") && strcmp(args, state->actor.id)) {
        bool found;
        if (!td_npc_load(db, args, &npc, &found, error)) return false;
        if (!found || !npc.hp || npc.travelling || strcmp(npc.location_id, state->location_id))
            return td_fail(error, "Regenerate needs a living target here to touch for one minute.");
        target = &npc;
    }

    if (!state->spell_slots[level - 1]) return td_fail(error, "You have no level %d spell slots left.", level);
    if (state->seconds > INT_MAX - REGENERATE_CAST_SECONDS - REGENERATE_DURATION)
        return td_fail(error, "The cast would exceed the playtest clock's limit.");
    --state->spell_slots[level - 1];
    state->seconds += REGENERATE_CAST_SECONDS;
    if (!td_world_tick(db, state, dice, error) || !td_regeneration_clock(db, state, NULL, 0, dice, error))
        return false;
    if (target) {
        bool found;
        if (!td_npc_load(db, args, target, &found, error)) return false;
        if (!found || !target->hp || target->travelling || strcmp(target->location_id, state->location_id))
            return td_fail(error, "The target would leave before the Regenerate casting finishes.");
    }

    TdHealingResult *healing = &dice->healing;
    healing->spell = "regenerate";
    healing->level = level;
    healing->caster.kind = TD_PLAYER_ACTOR;
    healing->target.kind = target ? TD_NPC_ACTOR : TD_PLAYER_ACTOR;
    snprintf(healing->caster.id, sizeof healing->caster.id, "%s", state->actor.id);
    snprintf(healing->target.id, sizeof healing->target.id, "%s", target ? target->id : state->actor.id);
    healing->amount = REGENERATE_BONUS;
    for (int i = 0; i < REGENERATE_DICE; ++i) {
        int face = td_play_die(dice, REGENERATE_SIDES, error);
        if (!face) return false;
        healing->amount += face;
    }
    td_apply_actor_healing(state, target, false, healing);
    if (target && !td_npc_update(db, target, error)) return false;

    sqlite3_stmt *row = NULL;
    const char *sql = "INSERT INTO recurring_heal VALUES(?1,?2,?3,?4,?5,1)"
        " ON CONFLICT(target_kind,target_id) DO UPDATE SET caster_id=excluded.caster_id,"
        " expires=excluded.expires,cursor=excluded.cursor,hp_per_tick=excluded.hp_per_tick";
    if (!td_prepare(db, &row, sql, error)) return false;
    sqlite3_bind_int(row, 1, healing->target.kind);
    td_bind_text(row, 2, healing->target.id);
    td_bind_text(row, 3, state->actor.id);
    sqlite3_bind_int(row, 4, state->seconds + REGENERATE_DURATION);
    sqlite3_bind_int(row, 5, state->seconds);
    bool ok = td_step_done(db, row, error);
    sqlite3_finalize(row);
    if (ok) snprintf(dice->result->message, sizeof dice->result->message,
                     "After one minute, Regenerate restores %d HP to %s and lasts for one hour.",
                     healing->restored, target ? target->name : state->actor.name);
    return ok;
}

static bool update_cursor(sqlite3 *db, const TdRecurringHeal *effect, int cursor, TdError *error)
{
    if (cursor <= effect->cursor) return true;
    sqlite3_stmt *row = NULL;
    if (!td_prepare(db, &row, "UPDATE recurring_heal SET cursor=?3 WHERE target_kind=?1 AND target_id=?2", error))
        return false;
    sqlite3_bind_int(row, 1, effect->kind);
    td_bind_text(row, 2, effect->target);
    sqlite3_bind_int(row, 3, cursor);
    bool ok = td_step_done(db, row, error);
    sqlite3_finalize(row);
    return ok;
}

static bool record_tick(TdPlayDice *dice, const TdRecurringHeal *effect, const TdHealingResult *heal,
                        int ticks, TdError *error)
{
    char *json = dice->recurring_heals;
    size_t offset = strlen(json), capacity = sizeof dice->recurring_heals - offset;
    int bytes = snprintf(json + offset, capacity,
        "%s{\"spell\":\"regenerate\",\"caster\":\"%s\",\"target\":\"%s\",\"ticks\":%d,"
        "\"amount\":%d,\"restored\":%d,\"blocked\":%s}",
        offset ? "," : "", effect->source, effect->target, ticks, heal->amount, heal->restored,
        heal->blocked ? "true" : "false");
    return (bytes >= 0 && (size_t)bytes < capacity) || td_fail(error, "Could not record recurring healing.");
}

bool td_regeneration_turn(sqlite3 *db, TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error)
{
    int target = encounter->turn;
    const TdFighter *fighter = &encounter->fighters[target];
    TdRecurringHeal effect = {0};
    if (!load_effect(db, target ? TD_NPC_ACTOR : TD_PLAYER_ACTOR,
                     target ? fighter->npc.id : state->actor.id, &effect, error)) return false;
    if (effect.expires <= state->seconds) return true;
    TdHealingResult tick = {.amount = effect.hp_per_tick};
    td_apply_combat_healing(state, encounter, target, &tick);
    if (!record_tick(dice, &effect, &tick, 1, error) || !update_cursor(db, &effect, state->seconds, error)) return false;

    if (tick.restored || tick.blocked) {
        size_t used = strlen(dice->reactions), available = sizeof dice->reactions - used;
        int bytes = snprintf(dice->reactions + used, available,
                             " Regenerate restores %d HP to %s.%s", tick.restored,
                             target ? fighter->npc.name : state->actor.name,
                             tick.blocked ? " Chill Touch prevents healing." : "");
        if (bytes < 0 || (size_t)bytes >= available) return td_fail(error, "Could not describe recurring healing.");
    }
    return true;
}

static bool participated(const TdPlayState *state, const TdEncounter *encounter, int combat_seats,
                         const TdRecurringHeal *effect)
{
    if (!combat_seats) return false;
    if (effect->kind == TD_PLAYER_ACTOR) return !strcmp(effect->target, state->actor.id);
    for (int i = 1; i < combat_seats; ++i) {
        if (!strcmp(effect->target, encounter->fighters[i].npc.id)) return true;
    }
    return false;
}

static bool advance_downtime_effect(sqlite3 *db, TdPlayState *state, const TdEncounter *encounter, int combat_seats,
                                   TdPlayDice *dice, const TdRecurringHeal *effect, TdError *error)
{
    int now = state->seconds;
    if (participated(state, encounter, combat_seats, effect)) return update_cursor(db, effect, now, error);
    int last = now < effect->expires ? now : effect->expires - 1;
    int ticks = (last - effect->cursor) / HEAL_TICK_SECONDS;
    if (ticks <= 0) return true;
    TdHealingResult healing = {.amount = ticks * effect->hp_per_tick};
    if (effect->kind == TD_PLAYER_ACTOR && !strcmp(effect->target, state->actor.id)) {
        td_apply_actor_healing(state, NULL, false, &healing);
        if (healing.restored && !record_tick(dice, effect, &healing, ticks, error)) return false;
    } else if (effect->kind == TD_NPC_ACTOR) {
        TdNpc npc;
        bool found;
        if (!td_npc_load(db, effect->target, &npc, &found, error)) return false;
        if (found) {
            td_apply_actor_healing(state, &npc, false, &healing);
            if (healing.restored && !td_npc_update(db, &npc, error)) return false;
        }
    }
    return update_cursor(db, effect, effect->cursor + ticks * HEAL_TICK_SECONDS, error);
}

bool td_regeneration_clock(sqlite3 *db, TdPlayState *state, const TdEncounter *encounter, int combat_seats,
                           TdPlayDice *dice, TdError *error)
{
    sqlite3_stmt *row = NULL;
    const char *sql = "SELECT target_kind,target_id,caster_id,expires,cursor,hp_per_tick FROM recurring_heal"
                      " WHERE cursor<?1 ORDER BY target_kind,target_id";
    if (!td_prepare(db, &row, sql, error)) return false;
    sqlite3_bind_int(row, 1, state->seconds);
    int status;
    bool ok = true;
    while (ok && (status = sqlite3_step(row)) == SQLITE_ROW) {
        TdRecurringHeal effect = {0};
        read_effect(row, &effect);
        ok = advance_downtime_effect(db, state, encounter, combat_seats, dice, &effect, error);
    }
    sqlite3_finalize(row);
    if (!ok) return false;
    if (status != SQLITE_DONE) return td_fail(error, "Could not advance recurring healing.");

    if (!td_prepare(db, &row, "DELETE FROM recurring_heal WHERE expires<=?1", error)) return false;
    sqlite3_bind_int(row, 1, state->seconds);
    ok = td_step_done(db, row, error);
    sqlite3_finalize(row);
    return ok;
}
