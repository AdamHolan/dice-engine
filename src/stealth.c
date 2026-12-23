#include "game_internal.h"
#include <stdio.h>

static bool watching(const TdEncounter *e, int i)
{
    return e->fighters[i].active && (i || !e->player_state || e->player_state->hp > 0)
        && !td_incapacitated(e, i);
}

void td_tracks_refresh(TdEncounter *e)
{
    for (int i = 0; i < e->count; ++i) {
        if (!watching(e, i)) continue;
        for (int j = 0; j < e->count; ++j) {
            const TdFighter *f = &e->fighters[j];
            if (i != j && f->active && td_actor_visible(e, &e->fighters[i], f))
                e->tracks[i][j] = (TdTrack){f->x, f->y, e->round, false, 0, false};
        }
    }
}

void td_reveal(TdEncounter *e, int seat)
{
    for (int i = 0; i < e->count; ++i) e->tracks[i][seat].hidden = false;
}

bool td_tracks_load(sqlite3 *db, TdEncounter *e, TdError *error)
{
    sqlite3_stmt *s = NULL;
    if (!td_prepare(db, &s, "SELECT observer,target,x,y,seen_round,hidden,stealth_total,located FROM encounter_track WHERE encounter_id=1", error))
        return false;
    int rc;
    while ((rc = sqlite3_step(s)) == SQLITE_ROW) {
        int i = sqlite3_column_int(s, 0), j = sqlite3_column_int(s, 1);
        TdTrack t = {sqlite3_column_int(s, 2), sqlite3_column_int(s, 3),
                     sqlite3_column_int(s, 4), sqlite3_column_int(s, 5),
                     sqlite3_column_int(s, 6), sqlite3_column_int(s, 7)};
        if (i < 0 || j < 0 || i >= e->count || j >= e->count || i == j
            || (t.hidden && t.located) || t.round < 0 || t.round > e->round || t.x > TD_BOARD_WIDTH || t.y > TD_BOARD_HEIGHT
            || (t.round ? t.x < 1 || t.y < 1 : t.x || t.y)) break;
        e->tracks[i][j] = t;
    }
    sqlite3_finalize(s);
    if (rc != SQLITE_DONE) return td_fail(error, "Invalid encounter observation history.");
    td_tracks_refresh(e);
    return true;
}

bool td_tracks_save(sqlite3 *db, TdEncounter *e, TdError *error)
{
    td_tracks_refresh(e);
    sqlite3_stmt *s = NULL;
    if (!td_execute(db, "DELETE FROM encounter_track WHERE encounter_id=1", error)
        || !td_prepare(db, &s, "INSERT INTO encounter_track VALUES(1,?1,?2,?3,?4,?5,?6,?7,?8)", error))
        return false;
    bool ok = true;
    for (int i = 0; ok && i < e->count; ++i)
        for (int j = 0; ok && j < e->count; ++j) {
            TdTrack t = e->tracks[i][j];
            if ((!t.round && !t.hidden && !t.located) || !e->fighters[i].active || !e->fighters[j].active) continue;
            int values[] = {i, j, t.x, t.y, t.round, t.hidden, t.stealth, t.located};
            for (int k = 0; k < 8; ++k) sqlite3_bind_int(s, k+1, values[k]);
            ok = td_step_done(db, s, error);
            sqlite3_reset(s);
        }
    sqlite3_finalize(s);
    return ok;
}

static int perception(const TdPlayState *state, const TdEncounter *e, int seat)
{
    return !seat && !e->fighters[seat].form.kind
        ? td_skill_modifier(&state->actor, td_skill_find("perception")) : 0;
}

static bool distracted(const TdPlayState *state, const TdEncounter *e, int seat)
{
    return td_mark_check(state, e, seat, TD_WIS) || td_fear_in_sight(e, seat)
        || td_contagion_poisoned(e, seat);
}

bool td_hide(TdCampaign *campaign, TdPlayState *state, TdEncounter *e, TdPlayDice *dice, TdError *error)
{
    int seat = e->turn;
    const TdFighter *actor = &e->fighters[seat];
    if (*dice->command->target) return td_fail(error, "Hide takes no target.");
    bool eligible[TD_FIGHTERS_MAX] = {false}, any = false;
    for (int i = 0; i < e->count; ++i) {
        if (!e->fighters[i].active || !td_opposing_sides(e, seat, i)) continue;
        eligible[i] = !watching(e, i) || !td_actor_visible(e, &e->fighters[i], actor);
        any |= eligible[i];
    }
    if (!any) return td_fail(error, "Break sight with at least one opponent before hiding.");
    TdEdge edge = td_fear_in_sight(e, seat) || td_mark_check(state, e, seat, TD_DEX)
        || td_contagion_poisoned(e, seat) ? TD_DISADVANTAGE : TD_NORMAL;
    bool player = !seat && !actor->form.kind;
    if (player && state->actor.armor_stealth) edge = TD_DISADVANTAGE;
    if (player && (!td_load_skill_edge(campaign, &state->actor, TD_DEX, &edge, error)
        || !td_contagion_skill_edge(campaign->db, state->actor.id, TD_DEX, &edge, error))) return false;
    int roll = td_play_d20(dice, edge, error);
    if (roll < 1) return false;
    dice->hiding = true;
    dice->stealth_total = roll + (player ? td_skill_modifier(&state->actor, td_skill_find("stealth"))
        : td_fighter_check_modifier(state, e, seat, TD_DEX));
    for (int i = 0; i < e->count; ++i) {
        if (!eligible[i]) continue;
        int passive = 10 + perception(state, e, i) - (distracted(state, e, i) ? 5 : 0);
        TdTrack *track = &e->tracks[i][seat];
        track->hidden = !watching(e, i) || dice->stealth_total >= passive;
        track->stealth = dice->stealth_total;
        track->located = false;
    }
    snprintf(dice->result->message, sizeof dice->result->message, "Hide attempted.");
    return true;
}

// Always spend the action and roll, even if there are no hidden opponents.
// A tie preserves the existing hidden state. Search never grants sight.
bool td_search(TdCampaign *campaign, TdPlayState *state, TdEncounter *e, TdPlayDice *dice, TdError *error)
{
    int seat = e->turn;
    const TdFighter *actor = &e->fighters[seat];
    if (*dice->command->target) return td_fail(error, "Search takes no target.");
    TdEdge edge = distracted(state, e, seat) ? TD_DISADVANTAGE : TD_NORMAL;
    if (!seat && !actor->form.kind
        && !td_contagion_skill_edge(campaign->db, state->actor.id, TD_WIS, &edge, error)) return false;
    int roll = td_play_d20(dice, edge, error);
    if (roll < 1) return false;
    dice->searching = true;
    dice->perception_total = roll + perception(state, e, seat);
    for (int i = 0; i < e->count; ++i) {
        TdTrack *track = &e->tracks[seat][i];
        const TdFighter *f = &e->fighters[i];
        if (!track->hidden || !f->active || !td_opposing_sides(e, seat, i)
            || dice->perception_total <= track->stealth || !td_actor_line_of_effect(e, actor, f)) continue;
        track->hidden = false;
        track->located = true;
        dice->found[dice->found_count++] = (TdSquare){f->x, f->y};
    }
    snprintf(dice->result->message, sizeof dice->result->message, "Search completed.");
    return true;
}
