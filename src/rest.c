#include "game_internal.h"

#include <stdio.h>
#include <string.h>

enum { SHORT_REST_SECONDS = 3600, LONG_REST_SECONDS = 8 * 3600, DAY_SECONDS = 24 * 3600 };

bool td_rest_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "ALTER TABLE play_state ADD hit_dice INTEGER NOT NULL DEFAULT 0 CHECK(hit_dice BETWEEN 0 AND 20);"
        "ALTER TABLE play_state ADD last_long_rest INTEGER NOT NULL DEFAULT -1 CHECK(last_long_rest>=-1);"
        "ALTER TABLE play_state ADD caster_loadout INTEGER NOT NULL DEFAULT 0 CHECK(caster_loadout IN (0,1));"
        "UPDATE play_state SET hit_dice=a.level,caster_loadout=EXISTS"
        " (SELECT 1 FROM game_event g WHERE g.actor_id=a.id AND g.action='start' AND g.target='caster')"
        " FROM actor a WHERE a.id=play_state.actor_id;", error);
}

void td_refill_spell_slots(TdPlayState *state)
{
    if (!state->caster_loadout) return;
    if (state->profile) {
        memset(state->spell_slots, 0, sizeof state->spell_slots);
        state->spell_slots[state->profile->slot_level-1] = state->profile->slots;
    } else td_full_caster_slots(state->actor.level, state->spell_slots);
}

bool td_rest_action(const char *action)
{
    return !strcmp(action, "short-rest") || !strcmp(action, "long-rest");
}

static bool short_rest(TdPlayState *state, TdPlayDice *dice, int count, TdError *error)
{
    int healing = 0, constitution = state->actor.ability[TD_CON] / 2 - 5;
    for (int i = 0; i < count; ++i) {
        int roll = td_play_die(dice, state->profile ? state->profile->hit_die : td_hit_die(&state->actor), error);
        if (!roll) return false;
        int amount = roll + constitution;
        if (amount > 0) healing += amount;
    }
    healing = td_restore_hp(&state->hp, state->max_hp, healing);
    if (healing) state->caltrops_wound = false;
    state->hit_dice -= count;
    bool refill = state->profile && state->profile->short_recovery;
    if (refill) td_refill_spell_slots(state);
    snprintf(dice->result->message, sizeof dice->result->message,
             "You rest for an hour, spend %d Hit Dice, and regain %d HP. %d Hit Dice left.%s",
             count, healing, state->hit_dice, refill ? " Your spell slots are restored." : "");
    return true;
}

static bool long_rest(TdPlayState *state, TdPlayDice *dice)
{
    int recovered = state->actor.level / 2;
    if (!recovered) recovered = 1;
    int spent = state->actor.level - state->hit_dice;
    if (recovered > spent) recovered = spent;
    state->hit_dice += recovered;
    if (td_restore_hp(&state->hp, state->max_hp, state->max_hp)) state->caltrops_wound = false;
    state->spent_grants = 0;
    state->last_long_rest = state->seconds;
    td_refill_spell_slots(state);
    snprintf(dice->result->message, sizeof dice->result->message,
             "You rest for eight hours, recover all HP and regain %d Hit Dice.%s", recovered,
             state->caster_loadout ? " Your spell slots are restored." : "");
    return true;
}

bool td_take_rest(TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    bool long_one = !strcmp(dice->command->action, "long-rest");
    int duration = long_one ? LONG_REST_SECONDS : SHORT_REST_SECONDS;
    if (state->seconds > INT32_MAX - duration) return td_fail(error, "The playtest clock reached its limit.");
    int count = 0;
    if (long_one) {
        if (*dice->command->target) return td_fail(error, "Long rest takes no argument.");
        if (state->last_long_rest >= 0 && state->seconds + duration - state->last_long_rest < DAY_SECONDS)
            return td_fail(error, "Only one long rest can restore resources in a 24-hour period.");
    } else if (*dice->command->target) {
        char trailing;
        if (strlen(dice->command->target) > 2 || sscanf(dice->command->target, "%2d%c", &count, &trailing) != 1
            || count < 0 || count > state->hit_dice)
            return td_fail(error, "Specify how many Hit Dice to spend. You have %d left.", state->hit_dice);
    }
    TdPlayState before = *state;
    state->seconds += duration;
    if (!td_expedition_tick(dice->action_db, &before, state, dice, error)) return false;
    if (dice->interrupted) return true;
    state->second_wind_spent = state->action_surge_spent = false;
    return long_one ? long_rest(state, dice) : short_rest(state, dice, count, error);
}
