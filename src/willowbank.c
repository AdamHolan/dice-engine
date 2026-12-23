#include "game_internal.h"

#include <stdio.h>
#include <string.h>

enum {
    ARRIVAL_TIME = 17 * 3600 + 40 * 60,
    ADVANCE_CP = 20, STEW_CP = 2,
};

static const char village[] = "Willowbank";
static const char granary[] = "Willowbank Granary";
static const char ditch[] = "Orchard Ditch";
static const char cookhouse[] = "Willowbank Cookhouse";

bool td_willowbank_start(sqlite3 *db, TdPlayState *state, TdError *error)
{
    *state = (TdPlayState){.seconds = ARRIVAL_TIME, .copper = 2, .secured_at = -1, .stew_stock = 6};
    if (!td_find_location(db, village, state->location_id, error)) return false;
    strcpy(state->place, village);
    return td_seed_rat(db, error);
}

static bool at(const TdPlayState *state, const char *name)
{
    return !strcmp(state->place, name);
}

void td_willowbank_hints(const TdPlayState *state, bool rat_here, TdGameView *view)
{
    const char *contract;
    if (state->job == TD_GRAIN_PAID) contract = "granary job paid";
    else if (state->secured_at > GRAIN_DEADLINE
             || (state->secured_at < 0 && state->seconds >= GRAIN_DEADLINE)
             || (state->job == TD_GRAIN_OFFER && state->seconds >= GRAIN_DEADLINE)) {
        contract = "granary job deadline passed";
    } else if (state->job == TD_GRAIN_OFFER) contract = "granary job available";
    else if (state->secured_at >= 0) contract = "granary secured";
    else contract = "granary job accepted";
    snprintf(view->contract, sizeof view->contract, "%s", contract);

    const char *actions = "move to an exit";
    if (!state->hp) actions = "you are down";
    else if (view->in_combat) actions = view->player_turn
        ? "step X,Y, attack NPC_ID, shoot NPC_ID, cast SPELL [NPC_ID], disengage, withdraw EXIT, end-turn"
        : "enemy-turn";
    else if (at(state, village) && state->job == TD_GRAIN_OFFER && state->seconds < GRAIN_DEADLINE) {
        actions = "accept, move to an exit";
    } else if (at(state, village) && state->job == TD_GRAIN_ACCEPTED
               && state->secured_at >= 0 && state->secured_at <= GRAIN_DEADLINE) {
        actions = "report, move to an exit";
    } else if (at(state, cookhouse) && state->stew_stock) actions = "buy stew, move to an exit";
    else if ((at(state, granary) || at(state, ditch)) && state->secured_at < 0) {
        const char *clue = state->found_culvert ? "secure" : "inspect, search";
        const char *fight = at(state, granary) && rat_here ? ", fight" : "";
        snprintf(view->actions, sizeof view->actions, "%s%s, move to an exit", clue, fight);
        return;
    }
    snprintf(view->actions, sizeof view->actions, "%s", actions);
}

static bool accept_job(TdPlayState *state, TdGameResult *result, TdError *error)
{
    if (!at(state, village)) return td_fail(error, "Mara takes contracts at the Willowbank notice board.");
    if (state->job != TD_GRAIN_OFFER) return td_fail(error, "The granary contract was already accepted.");
    if (state->seconds >= GRAIN_DEADLINE) return td_fail(error, "The offer expired at nightfall.");
    if (!td_player_coins(state, ADVANCE_CP, "", error)) return false;
    state->job = TD_GRAIN_ACCEPTED;
    snprintf(result->message, sizeof result->message,
             "Mara gives you 2 sp now and promises 4 sp if you make the bins safe by 18:00.");
    return true;
}

static bool inspect(sqlite3 *db, TdPlayState *state, TdPlayDice *dice, bool search, TdError *error)
{
    if (!at(state, granary) && !at(state, ditch)) {
        return td_fail(error, "Inspect the granary or the orchard ditch to look for signs.");
    }
    if (state->found_culvert) return td_fail(error, "You already found the loose grate and the tracks.");
    int skill = td_skill_find("perception");
    int modifier = td_skill_modifier(&state->actor, skill);
    TdEdge edge = TD_NORMAL;
    if (!td_contagion_skill_edge(db, state->actor.id, td_skill_ability(skill), &edge, error)) return false;
    int face = search ? td_play_d20(dice, edge, error)
        : 10 + (edge == TD_ADVANTAGE ? 5 : edge == TD_DISADVANTAGE ? -5 : 0);
    if (!face) return false;
    int total = face + modifier;
    state->found_culvert = total >= 12;
    if (search) state->seconds += 60;
    snprintf(dice->result->message, sizeof dice->result->message, "%sPerception %d against DC 12. %s",
             search ? "" : "Passive ", total, state->found_culvert
                 ? "The culvert holds fresh rat tracks. Its loose grate is in the weeds."
                 : "You see torn sacks, but no clear sign of how the animal is getting in.");
    return true;
}

static bool secure_grain(sqlite3 *db, TdPlayState *state, TdGameResult *result, TdError *error)
{
    if (!at(state, granary) && !at(state, ditch)) return td_fail(error, "You must be at the granary or ditch.");
    if (!state->found_culvert) return td_fail(error, "Find the rat's route in before trying to secure the bins.");
    if (state->secured_at >= 0) return td_fail(error, "The granary is already secured.");
    state->seconds += 120;
    state->secured_at = state->seconds;
    TdNpc rat;
    bool found;
    char granary_id[TD_LOCATION_ID_SIZE];
    if (!td_npc_load(db, "granary-rat", &rat, &found, error)
        || !td_find_location(db, granary, granary_id, error)) return false;
    if (found && rat.hp && !strcmp(rat.location_id, granary_id)) {
        char title[TD_MAX_NAME + 1];
        if (!td_route(db, granary_id, ditch, rat.location_id, title, error)
            || !td_npc_update(db, &rat, error)) return false;
        snprintf(result->message, sizeof result->message,
                 "You rattle a bin lid until the rat bolts down the culvert, then wedge the loose grate into place.");
    } else {
        snprintf(result->message, sizeof result->message,
                 "You fit the grate over the culvert and check the feed bins. The grain is safe for the night.");
    }
    return true;
}

static bool report_to_mara(TdPlayState *state, TdGameResult *result, TdError *error)
{
    if (!at(state, village)) return td_fail(error, "Report back to Mara at the Willowbank notice board.");
    if (state->job == TD_GRAIN_PAID) return td_fail(error, "Mara already paid the balance.");
    if (state->job != TD_GRAIN_ACCEPTED || state->secured_at < 0) {
        return td_fail(error, "Accept the job and secure the grain before reporting back.");
    }
    if (state->secured_at > GRAIN_DEADLINE) {
        return td_fail(error, "The bins were secured after the agreed deadline. Mara declines to pay the balance.");
    }
    if (!td_player_coins(state, BALANCE_CP, "", error)) return false;
    state->job = TD_GRAIN_PAID;
    snprintf(result->message, sizeof result->message, "Mara checks the bins and pays the remaining 4 sp.");
    return true;
}

static bool buy_stew(sqlite3 *db, TdPlayState *state, const char *target,
                     TdGameResult *result, TdError *error)
{
    if (!at(state, cookhouse)) return td_fail(error, "Buy supper at the Willowbank Cookhouse.");
    if (strcmp(target, "stew")) return td_fail(error, "Esme's menu for this playtest is stew.");
    if (!state->stew_stock) return td_fail(error, "Esme is out of stew.");
    if (!td_player_coins(state, -STEW_CP, "Stew costs 2 cp.", error)) return false;
    if (!td_add_inventory(db, "Bowl of stew", error)) return false;
    --state->stew_stock;
    snprintf(result->message, sizeof result->message, "Esme serves a bowl of barley stew for 2 cp.");
    return true;
}

bool td_willowbank_action(sqlite3 *db, TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    const char *action = dice->command->action;
    const char *target = dice->command->target;
    TdGameResult *result = dice->result;
    if (target[0] && strcmp(action, "buy")) {
        return td_fail(error, "This action does not use a target.");
    }

    if (!strcmp(action, "accept")) return accept_job(state, result, error);
    if (!strcmp(action, "inspect")) return inspect(db, state, dice, false, error);
    if (!strcmp(action, "search")) return inspect(db, state, dice, true, error);
    if (!strcmp(action, "secure")) return secure_grain(db, state, result, error);
    if (!strcmp(action, "report")) return report_to_mara(state, result, error);
    if (!strcmp(action, "buy")) return buy_stew(db, state, target, result, error);
    return td_fail(error, "Unknown Willowbank action '%s'.", action);
}
