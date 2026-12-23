#include "game_internal.h"

#include <stdio.h>
#include <string.h>

bool td_damage_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "ALTER TABLE npc_combatant ADD defenses INTEGER NOT NULL DEFAULT 0 CHECK(defenses BETWEEN 0 AND 255);"
        "ALTER TABLE play_state ADD death_successes INTEGER NOT NULL DEFAULT 0 CHECK(death_successes BETWEEN 0 AND 3);"
        "ALTER TABLE play_state ADD death_failures INTEGER NOT NULL DEFAULT 0 CHECK(death_failures BETWEEN 0 AND 3);"
        "ALTER TABLE play_state ADD slots_three INTEGER NOT NULL DEFAULT 0 CHECK(slots_three BETWEEN 0 AND 3);"
        "PRAGMA user_version=6;", error);
}

int td_play_die(TdPlayDice *dice, int sides, TdError *error)
{
    const TdGameCommand *command = dice->command;
    if (command->face_count && dice->next >= command->face_count) {
        td_fail(error, "Missing a manual d%d face.", sides);
        return 0;
    }
    int face = command->face_count ? command->faces[dice->next] : td_random_die(sides);
    if (face < 1 || face > sides) {
        td_fail(error, "A d%d needs a face between 1 and %d.", sides, sides);
        return 0;
    }
    size_t used = strlen(dice->result->dice);
    int count = snprintf(dice->result->dice + used, sizeof dice->result->dice - used,
                         "%sd%d:%d", used ? " " : "", sides, face);
    if (count < 0 || (size_t)count >= sizeof dice->result->dice - used) {
        td_fail(error, "Too many dice for this action.");
        return 0;
    }
    ++dice->next;
    return face;
}

int td_play_d20(TdPlayDice *dice, TdEdge edge, TdError *error)
{
    int face = td_play_die(dice, 20, error);
    if (!face || edge == TD_NORMAL) return face;
    int second = td_play_die(dice, 20, error);
    if (!second) return 0;
    return (edge == TD_DISADVANTAGE ? second < face : second > face) ? second : face;
}

bool td_resolve_save(TdPlayDice *dice, int modifier, int dc, TdEdge edge, int *total, bool *saved, TdError *error)
{
    int face = td_play_d20(dice, edge, error);
    if (!face) return false;
    *total = face + modifier;
    *saved = *total >= dc;
    return true;
}

int td_damage_after_defense(int damage, TdDamageDefense defense)
{
    switch (defense) {
        case TD_RESISTANCE: return damage / 2;
        case TD_IMMUNITY: return 0;
        case TD_VULNERABILITY: return damage * 2;
        default: return damage;
    }
}

bool td_roll_initiative(TdPlayDice *dice, int first_modifier, int second_modifier, int totals[2],
                        TdError *error)
{
    int first = td_play_die(dice, 20, error);
    if (!first) return false;
    int second = td_play_die(dice, 20, error);
    if (!second) return false;
    totals[0] = first + first_modifier;
    totals[1] = second + second_modifier;
    return true;
}

bool td_resolve_melee(TdPlayDice *dice, int attack_modifier, int target_ac,
                      int damage_sides, int damage_modifier, TdMeleeResult *result, TdError *error)
{
    return td_resolve_attack(dice, attack_modifier, target_ac, damage_sides, damage_modifier, 0,
                             TD_NORMAL, false, result, error);
}

bool td_resolve_attack(TdPlayDice *dice, int attack_modifier, int target_ac,
                       int damage_sides, int damage_modifier, int size_rider, TdEdge edge, bool critical_on_hit,
                       TdMeleeResult *result, TdError *error)
{
    return td_resolve_attack_dice(dice, attack_modifier, target_ac, 1, damage_sides, damage_modifier,
                                  size_rider, NULL, edge, critical_on_hit, result, error);
}

bool td_resolve_attack_roll(TdPlayDice *dice, int attack_modifier, int target_ac, TdEdge edge,
                            int critical_min, bool critical_on_hit, TdMeleeResult *result, TdError *error)
{
    int face = td_play_d20(dice, edge, error);
    if (!face) return false;
    *result = (TdMeleeResult){
        .natural = face, .attack_total = face + attack_modifier, .critical = face >= critical_min,
    };
    result->hit = result->critical || (face != 1 && result->attack_total >= target_ac);
    result->critical = result->critical || (result->hit && critical_on_hit);
    return true;
}

bool td_resolve_attack_dice(TdPlayDice *dice, int attack_modifier, int target_ac,
                           int damage_count, int damage_sides, int damage_modifier, int size_rider, const TdWeaponCheck *weapon,
                           TdEdge edge, bool critical_on_hit, TdMeleeResult *result, TdError *error)
{
    int critical_min = weapon && weapon->critical_min ? weapon->critical_min : 20;
    if (!td_resolve_attack_roll(dice, attack_modifier, target_ac, edge, critical_min, critical_on_hit, result, error))
        return false;
    if (!result->hit) return true;
    int damage = damage_sides ? 0 : 1;
    int count = damage_count * (result->critical ? 2 : 1);
    for (int i = 0; damage_sides && i < count; ++i) {
        int roll = td_play_die(dice, damage_sides, error);
        if (!roll) return false;
        if (weapon && weapon->reroll_low && roll <= 2) {
            roll = td_play_die(dice, damage_sides, error);
            if (!roll) return false;
            ++dice->weapon_rerolls;
        }
        damage += roll;
    }
    if (size_rider) {
        int dice_count = result->critical ? 2 : 1;
        for (int i = 0; i < dice_count; ++i) {
            int face4 = td_play_die(dice, 4, error);
            if (!face4) return false;
            damage += size_rider * face4;
        }
    }
    int floor = size_rider < 0 ? 1 : 0;
    result->damage = damage + damage_modifier;
    if (result->damage < floor) result->damage = floor;
    return true;
}

bool td_hand_weapon_check(const TdPlayState *state, const TdEncounter *encounter, bool offhand,
                          bool ranged, bool object_target, TdWeaponCheck *check, TdError *error)
{
    if (!state || !encounter || !check || !encounter->count || !encounter->fighters[0].active)
        return td_fail(error, "A weapon eligibility query needs the active player and encounter.");
    *check = (TdWeaponCheck){.has_bow = state->has_bow, .has_staff = state->has_staff,
        .transformed = td_form_rule(encounter->fighters[0].form.kind) != NULL};
    const TdActor *actor = &state->actor;
    const TdWeaponDef *held = offhand ? actor->off_hand : actor->main_hand;
    if (offhand && (!held || !held->light || !actor->main_hand || !actor->main_hand->light
                    || ranged || object_target || check->transformed))
        return td_fail(error, "Two light melee weapons are required.");
    if (actor->character_class != TD_FIGHTER && !held && !actor->off_hand && !actor->shield) {
        /* Preserve implicit inventory selection for old profiles. */
        if (ranged && state->has_bow) held = td_weapon_def("Shortbow");
        else if (state->has_rapier && actor->character_class == TD_ROGUE) held = td_weapon_def("Rapier");
        else if (state->has_dagger && (actor->character_class == TD_ROGUE
                 || actor->character_class == TD_WARLOCK || !state->has_staff)) held = td_weapon_def("Dagger");
        else if (state->has_staff) held = td_weapon_def("Quarterstaff");
    } else check->has_bow = held && held->range;

    /* A bow leaves the actor able to make unarmed melee strikes. */
    if (held && (held->range != 0) != ranged) held = NULL;
    check->critical_min = check->transformed ? 20 : td_weapon_critical_min(actor);
    check->ranged = ranged;
    check->weapon = held ? held->name : "Unarmed";
    check->type = held ? held->type : TD_BLUDGEONING;
    check->damage_count = held ? held->count : 1;
    check->damage_sides = !held ? 0 : actor->two_handed && held->versatile ? held->versatile : held->sides;
    check->range = ranged && held ? held->range : 1;
    check->finesse = held && held->finesse;
    check->ability = ranged || (check->finesse && actor->ability[TD_DEX] >= actor->ability[TD_STR])
                   ? TD_DEX : TD_STR;
    check->proficiency = td_weapon_proficient(actor, held) ? 2 + (actor->level - 1) / 4 : 0;
    if (held && !check->transformed) {
        check->attack_bonus = ranged && actor->style == TD_ARCHERY ? 2 : 0;
        if (!ranged && !actor->two_handed && !actor->off_hand && actor->style == TD_DUELING)
            check->damage_bonus = 2;
        check->reroll_low = !ranged && actor->two_handed && actor->style == TD_GREAT_WEAPON;
        int modifier = actor->ability[check->ability] / 2 - 5;
        if (offhand && actor->style != TD_TWO_WEAPON && modifier > 0)
            check->damage_bonus = -modifier;
    }
    if (ranged && !check->has_bow) check->rejection = TD_WEAPON_MISSING_BOW;
    else if (check->transformed && (ranged || object_target)) check->rejection = TD_WEAPON_FORM_BLOCKED;
    check->eligible = check->rejection == TD_WEAPON_ALLOWED;
    return true;
}

bool td_player_weapon_check(const TdPlayState *state, const TdEncounter *encounter,
                             bool ranged, bool object_target, TdWeaponCheck *check, TdError *error)
{
    return td_hand_weapon_check(state, encounter, false, ranged, object_target, check, error);
}
