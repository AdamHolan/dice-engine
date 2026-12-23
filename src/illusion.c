#include "game_internal.h"
#include <stdio.h>
#include <string.h>

/* A local sensory effect never enters the terrain, occupancy or prop layers.
   Perception is computed now. Discovery follows a stable NPC id until recast. */
bool td_illusion_load(sqlite3 *db, const TdPlayState *state, TdEncounter *e, TdError *error)
{
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db, &q,
            "SELECT x,y,expires,sound,description,dc,observer FROM minor_illusion"
            " LEFT JOIN illusion_discovery USING(caster) WHERE caster=?1 AND location=?2 AND expires>?3",
            error)) return false;
    td_bind_text(q, 1, state->actor.id);
    td_bind_text(q, 2, state->location_id);
    sqlite3_bind_int(q, 3, state->seconds);
    int status;
    while ((status = sqlite3_step(q)) == SQLITE_ROW) {
        TdIllusionView *v = &e->illusion;
        v->x = sqlite3_column_int(q, 0);
        v->y = sqlite3_column_int(q, 1);
        v->expires = sqlite3_column_int(q, 2);
        v->sound = sqlite3_column_int(q, 3);
        snprintf(v->description, sizeof v->description, "%s", td_column_text(q, 4));
        v->dc = sqlite3_column_int(q, 5);
        e->knows_illusion[0] = true;
        const char *id = td_column_text(q, 6);
        for (int i = 1; id && i < e->count; ++i)
            if (!strcmp(id, e->fighters[i].npc.id)) e->knows_illusion[i] = true;
    }
    sqlite3_finalize(q);
    return status == SQLITE_DONE || td_fail(error, "Cannot load illusion observers.");
}

bool td_illusion_perceived(const TdEncounter *e, int seat)
{
    const TdIllusionView *v = &e->illusion;
    const TdFighter *f = &e->fighters[seat];
    if (!v->expires || v->expires <= e->player_state->seconds || !f->active) return false;
    // Local prototype acoustics: 60 feet with an unobstructed path.
    if (v->sound)
        return td_board_distance(f->x, f->y, v->x, v->y) <= 12
            && td_board_line_of_effect(e, f->x, f->y, v->x, v->y);
    return td_contagion_disease(e, seat) != TD_BLINDING_SICKNESS
        && td_board_sight(e, seat, v->x, v->y);
}

static bool discover(TdEncounter *e, TdPlayDice *dice, int seat, TdError *error)
{
    if (!seat || e->knows_illusion[seat]) return true;
    sqlite3_stmt *q = NULL;
    if (!td_prepare(dice->action_db, &q, "INSERT OR IGNORE INTO illusion_discovery VALUES(?1,?2)", error))
        return false;
    td_bind_text(q, 1, e->player_state->actor.id);
    td_bind_text(q, 2, e->fighters[seat].npc.id);
    bool ok = td_step_done(dice->action_db, q, error);
    sqlite3_finalize(q);
    if (ok) e->knows_illusion[seat] = true;
    return ok;
}

static bool witness_contact(TdEncounter *e, TdPlayDice *dice, int seat, TdError *error)
{
    const TdFighter *actor = &e->fighters[seat];
    for (int i = 1; i < e->count; ++i) {
        bool witnessed = td_illusion_perceived(e, i) && td_actor_visible(e, &e->fighters[i], actor);
        if ((i == seat || witnessed) && !discover(e, dice, i, error)) return false;
    }
    return true;
}

bool td_illusion_contact(const TdPlayState *state, TdEncounter *e, TdPlayDice *dice, int seat, TdError *error)
{
    const TdIllusionView *v = &e->illusion;
    const TdFighter *f = &e->fighters[seat];
    if (v->expires <= state->seconds || v->sound || f->x != v->x || f->y != v->y) return true;
    return witness_contact(e, dice, seat, error);
}

bool td_illusion_place(sqlite3 *db, const TdPlayState *state, TdEncounter *e, TdPlayDice *dice,
                       TdIllusionView v, TdError *error)
{
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db, &q, "INSERT OR REPLACE INTO minor_illusion VALUES(?1,?2,?3,?4,?5,?6,?7,?8)", error))
        return false;
    td_bind_text(q, 1, state->actor.id);
    td_bind_text(q, 2, state->location_id);
    sqlite3_bind_int(q, 3, v.expires);
    sqlite3_bind_int(q, 4, v.x);
    sqlite3_bind_int(q, 5, v.y);
    sqlite3_bind_int(q, 6, v.sound);
    td_bind_text(q, 7, v.description);
    sqlite3_bind_int(q, 8, v.dc);
    bool ok = td_step_done(db, q, error);
    sqlite3_finalize(q);
    if (!ok) return false;
    memset(e->knows_illusion, 0, sizeof e->knows_illusion);
    e->knows_illusion[0] = true;
    e->illusion = v;
    for (int i = 0; i < e->count; ++i)
        if (e->fighters[i].active && !td_illusion_contact(state, e, dice, i, error)) return false;
    dice->illusion_event = v.sound ? "sound" : "image";
    snprintf(dice->result->message, sizeof dice->result->message,
             "Minor Illusion creates a %s at %d,%d for one minute.", v.sound ? "sound" : "visual image", v.x, v.y);
    return true;
}

bool td_illusion_examine(const TdPlayState *state, TdEncounter *e, TdPlayDice *dice, bool touch, TdError *error)
{
    int seat = e->turn;
    const TdFighter *f = &e->fighters[seat];
    const TdIllusionView *v = &e->illusion;
    if (!td_illusion_perceived(e, seat)) return td_fail(error, "There is no perceptible illusion here.");
    if (touch) {
        if (v->sound || td_board_distance(f->x, f->y, v->x, v->y) > 1)
            return td_fail(error, "Only an adjacent image can be touched.");
        if (!witness_contact(e, dice, seat, error)) return false;
        dice->illusion_event = "touch";
    } else {
        if (e->knows_illusion[seat]) return td_fail(error, "This observer has already discerned the illusion.");
        bool disadvantage = td_mark_check(state, e, seat, TD_INT) || td_fear_in_sight(e, seat)
            || td_contagion_disease(e, seat) == TD_MINDFIRE;
        int face = td_play_d20(dice, disadvantage ? TD_DISADVANTAGE : TD_NORMAL, error);
        if (!face) return false;
        dice->investigation_total = face + td_fighter_check_modifier(state, e, seat, TD_INT);
        dice->investigation_dc = v->dc;
        bool success = dice->investigation_total >= v->dc;
        if (success && !discover(e, dice, seat, error)) return false;
        dice->illusion_event = success ? "discerned" : "inconclusive";
    }
    snprintf(dice->result->message, sizeof dice->result->message, "%s examines the %s.",
             f->npc.name, v->sound ? "sound" : "image");
    return true;
}

bool td_illusion_dismiss(const TdPlayState *state, TdEncounter *e, TdPlayDice *dice, TdError *error)
{
    if (e->illusion.expires <= state->seconds) return td_fail(error, "No active local illusion.");
    sqlite3_stmt *q = NULL;
    if (!td_prepare(dice->action_db, &q, "DELETE FROM minor_illusion WHERE caster=?1", error)) return false;
    td_bind_text(q, 1, state->actor.id);
    bool ok = td_step_done(dice->action_db, q, error);
    sqlite3_finalize(q);
    if (!ok) return false;
    e->illusion = (TdIllusionView){0};
    dice->illusion_event = "dismissed";
    snprintf(dice->result->message, sizeof dice->result->message, "You dismiss Minor Illusion.");
    return true;
}
