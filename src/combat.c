#include "game_internal.h"

#include <limits.h>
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

/* Resolve against the actual roller at this instant. A reaction may be
   off-turn, and an earlier hit in this command may have ended Bless. */
static const TdRollModifiers *combat_modifiers(const TdPlayState *state, const TdEncounter *encounter,
                                              int seat, TdRollDomain domain, TdRollModifiers *out)
{
    if (td_active_concentration(state) != TD_BLESS) return NULL;
    *out = (TdRollModifiers){
        .query = {.roller = td_combatant_ref(state, encounter, seat), .domain = domain,
                  .will_roll = true, .seconds = state->seconds},
        .sources = &state->bless, .count = 1,
    };
    return out;
}

bool td_combat_save(const TdPlayState *state, const TdEncounter *encounter, int seat, TdPlayDice *dice,
                    int modifier, int dc, TdEdge edge, int *total, bool *saved, TdError *error)
{
    TdRollModifiers snapshot;
    const TdRollModifiers *mods = combat_modifiers(state, encounter, seat, TD_ROLL_SAVE, &snapshot);
    return td_resolve_modified_save(dice, mods, modifier, dc, edge, total, saved, error);
}

bool td_combat_attack_roll(const TdPlayState *state, const TdEncounter *encounter, int seat, TdPlayDice *dice,
                           int modifier, int ac, TdEdge edge, int critical_min, bool critical_on_hit,
                           TdMeleeResult *result, TdError *error)
{
    TdRollModifiers snapshot;
    const TdRollModifiers *mods = combat_modifiers(state, encounter, seat, TD_ROLL_ATTACK, &snapshot);
    return td_resolve_modified_attack_roll(dice, mods, modifier, ac, edge, critical_min, critical_on_hit, result, error);
}

bool td_combat_attack_dice(const TdPlayState *state, const TdEncounter *encounter, int seat, TdPlayDice *dice,
                           int modifier, int ac, int count, int sides, int bonus, int size_rider,
                           const TdWeaponCheck *weapon, TdEdge edge, bool critical_on_hit,
                           TdMeleeResult *result, TdError *error)
{
    TdRollModifiers snapshot;
    const TdRollModifiers *mods = combat_modifiers(state, encounter, seat, TD_ROLL_ATTACK, &snapshot);
    return td_resolve_modified_attack_dice(dice, mods, modifier, ac, count, sides, bonus, size_rider,
                                           weapon, edge, critical_on_hit, result, error);
}

static int roll_modifier(TdPlayDice *dice, const TdModifierDie *die, TdActorRef actor,
                         TdRollDomain domain, int natural, TdError *error)
{
    static const char *const names[TD_MODIFIER_GROUP_LIMIT] = {
        [TD_MODIFIER_BLESS] = "bless", [TD_MODIFIER_BANE] = "bane", [TD_MODIFIER_RESISTANCE] = "resistance",
    };
    int value = td_play_die(dice, die->sides, error);
    if (!value) return 0;
    char roller[TD_MAX_ACTOR_ID + 40];
    TdTargetRef target = {.kind = TD_TARGET_ACTOR, .actor = actor};
    if (!td_target_ref_json(&target, roller, sizeof roller)) return td_fail(error, "Invalid modifier roller.");
    size_t used = strlen(dice->modifier_events), available = sizeof dice->modifier_events - used;
    int written = snprintf(dice->modifier_events + used, available,
        "%s{\"origin_cast_id\":\"%s\",\"spell\":\"%s\",\"roller\":%s,\"domain\":\"%s\","
        "\"natural\":%d,\"die_index\":%zu,\"sides\":%d,\"face\":%d,\"adjustment\":%d}",
        used ? "," : "", die->origin.id, names[die->group], roller,
        domain == TD_ROLL_ATTACK ? "attack" : "save", natural, dice->next - 1,
        die->sides, value, die->sign * value);
    if (written < 0 || (size_t)written >= available)
        return td_fail(error, "Too many roll modifier events.");
    return value;
}

/* Validate before drawing. Advantage selects a single natural face, then
   each automatic source contributes once, before any threshold or damage. */
static bool resolve_d20(TdPlayDice *dice, const TdRollModifiers *modifiers, TdRollDomain domain,
                        int fixed, TdEdge edge, int *natural, int *total, TdSaveOffer *offer, TdError *error)
{
    TdRollModifierCheck check = {0};
    if (modifiers) {
        if (!modifiers->query.will_roll || modifiers->query.domain != domain)
            return td_fail(error, "Modifier query does not match the requested roll.");
        if (!td_roll_modifier_check(&modifiers->query, modifiers->sources, modifiers->count, &check, error))
            return false;
        if (check.option_count && !offer)
            return td_fail(error, "An optional save die requires a decision.");
    }
    int face = td_play_d20(dice, edge, error);
    if (!face) return false;
    int64_t sum = (int64_t)face + fixed;
    for (size_t i = 0; i < check.count; ++i) {
        const TdModifierDie *die = &check.dice[i];
        int value = roll_modifier(dice, die, modifiers->query.roller, domain, face, error);
        if (!value) return false;
        if (offer) offer->automatic_faces[i] = value;
        sum += die->sign * value;
    }
    if (sum < INT_MIN || sum > INT_MAX) return td_fail(error, "Roll total is out of range.");
    if (offer) offer->modifiers = check;
    if (natural) *natural = face;
    *total = (int)sum;
    return true;
}

bool td_resolve_save(TdPlayDice *dice, int modifier, int dc, TdEdge edge, int *total, bool *saved, TdError *error)
{
    return td_resolve_modified_save(dice, NULL, modifier, dc, edge, total, saved, error);
}

bool td_resolve_modified_save(TdPlayDice *dice, const TdRollModifiers *modifiers, int modifier, int dc,
                              TdEdge edge, int *total, bool *saved, TdError *error)
{
    if (!resolve_d20(dice, modifiers, TD_ROLL_SAVE, modifier, edge, NULL, total, NULL, error)) return false;
    *saved = *total >= dc;
    return true;
}

/* The dice and event logs are append-only. A rejected answer must keep
   the already rolled prefix and allow a retry without another d20. */
typedef struct { size_t next, log, events; } DiceMark;

static DiceMark dice_mark(const TdPlayDice *dice)
{
    return (DiceMark){dice->next, strlen(dice->result->dice), strlen(dice->modifier_events)};
}

static void restore_dice(TdPlayDice *dice, DiceMark mark)
{
    dice->next = mark.next;
    dice->result->dice[mark.log] = '\0';
    dice->modifier_events[mark.events] = '\0';
}

static void finish_save(TdSaveRoll *roll)
{
    roll->total = roll->offer.subtotal + roll->bonus;
    roll->saved = roll->total >= roll->dc;
    roll->phase = TD_SAVE_RESOLVED;
}

bool td_begin_save(TdPlayDice *dice, const TdRollModifiers *modifiers, int fixed, int dc, TdEdge edge,
                   TdSaveRoll *roll, TdError *error)
{
    if (!roll || roll->phase != TD_SAVE_NEW || !dice || !dice->command || !dice->result
        || !td_valid_id(dice->command->id) || dice->command->face_count > TD_GAME_DICE_MAX
        || !modifiers || modifiers->query.roller.kind != TD_PLAYER_ACTOR
        || edge < TD_NORMAL || edge > TD_DISADVANTAGE)
        return td_fail(error, "Expected a new player saving throw.");
    DiceMark mark = dice_mark(dice);
    TdSaveRoll next = {.dc = dc, .seconds = modifiers->query.seconds};
    TdSaveOffer *offer = &next.offer;
    strcpy(offer->command_id, dice->command->id);
    offer->first_die = mark.next;
    offer->roller = modifiers->query.roller;
    offer->fixed = fixed;
    if (!resolve_d20(dice, modifiers, TD_ROLL_SAVE, fixed, edge, &offer->natural, &offer->subtotal, offer, error)) {
        restore_dice(dice, mark);
        return false;
    }
    next.next_die = dice->next;
    if (offer->modifiers.option_count) next.phase = TD_SAVE_PENDING;
    else finish_save(&next);
    *roll = next;
    return true;
}

static const TdModifierDie *save_option(const TdRollModifierCheck *check, const char *id)
{
    for (size_t i = 0; i < check->option_count; ++i)
        if (!strcmp(check->options[i].origin.id, id)) return &check->options[i];
    return NULL;
}

bool td_answer_save(TdPlayDice *dice, TdSaveRoll *roll, const TdSaveResponse *response,
                    TdModifierSource *sources, size_t *count, int seconds, TdError *error)
{
    if (!roll || roll->phase != TD_SAVE_PENDING || !response || !dice || !dice->command || !dice->result
        || !count || seconds < roll->seconds || dice->command->face_count > TD_GAME_DICE_MAX)
        return td_fail(error, "No matching pending save.");
    const TdSaveOffer *offer = &roll->offer;
    if (!response->command_id || strcmp(response->command_id, offer->command_id)
        || !dice->command->id || strcmp(dice->command->id, offer->command_id)
        || response->first_die != offer->first_die || dice->next != roll->next_die
        || response->responder.kind != offer->roller.kind
        || strncmp(response->responder.id, offer->roller.id, sizeof offer->roller.id))
        return td_fail(error, "Wrong save or responder.");
    if (response->choice == TD_SAVE_DECLINE && !response->origin_id) {
        finish_save(roll);
        return true;
    }
    if (response->choice != TD_SAVE_SPEND || !td_valid_id(response->origin_id))
        return td_fail(error, "Choose one offered save die or decline.");

    /* A response names a cast, never a slot. Recheck current eligibility
       without rerolling or repricing the already applied automatic dice. */
    TdRollQuery query = {.roller = offer->roller, .domain = TD_ROLL_SAVE, .will_roll = true, .seconds = seconds};
    TdRollModifierCheck live;
    if (!td_roll_modifier_check(&query, sources, *count, &live, error)) return false;
    const TdModifierDie *offered = save_option(&offer->modifiers, response->origin_id);
    const TdModifierDie *die = save_option(&live, response->origin_id);
    if (!offered || !die || die->caster.kind != offered->caster.kind || strcmp(die->caster.id, offered->caster.id)
        || die->applied_at != offered->applied_at || die->expires != offered->expires)
        return td_fail(error, "That save die is no longer available.");
    size_t index = 0;
    while (index < *count && strcmp(sources[index].origin.id, die->origin.id)) ++index;
    if (index == *count) return td_fail(error, "Missing save source.");

    DiceMark mark = dice_mark(dice);
    int bonus = roll_modifier(dice, die, offer->roller, TD_ROLL_SAVE, offer->natural, error);
    if (!bonus || offer->subtotal > INT_MAX - bonus) {
        restore_dice(dice, mark);
        return bonus ? td_fail(error, "Roll total is out of range.") : false;
    }
    /* No fallible work after this point. Spend even if the save fails. */
    roll->spent = die->origin;
    roll->bonus = bonus;
    memmove(sources + index, sources + index + 1, (*count - index - 1) * sizeof *sources);
    sources[--*count] = (TdModifierSource){0};
    finish_save(roll);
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
    return td_resolve_modified_attack_roll(dice, NULL, attack_modifier, target_ac, edge, critical_min,
                                          critical_on_hit, result, error);
}

bool td_resolve_modified_attack_roll(TdPlayDice *dice, const TdRollModifiers *modifiers,
                                     int attack_modifier, int target_ac, TdEdge edge, int critical_min,
                                     bool critical_on_hit, TdMeleeResult *result, TdError *error)
{
    int face, total;
    if (!resolve_d20(dice, modifiers, TD_ROLL_ATTACK, attack_modifier, edge, &face, &total, NULL, error)) return false;
    *result = (TdMeleeResult){
        .natural = face, .attack_total = total, .critical = face >= critical_min,
    };
    result->hit = result->critical || (face != 1 && result->attack_total >= target_ac);
    result->critical = result->critical || (result->hit && critical_on_hit);
    return true;
}

bool td_resolve_attack_dice(TdPlayDice *dice, int attack_modifier, int target_ac,
                           int damage_count, int damage_sides, int damage_modifier, int size_rider, const TdWeaponCheck *weapon,
                           TdEdge edge, bool critical_on_hit, TdMeleeResult *result, TdError *error)
{
    return td_resolve_modified_attack_dice(dice, NULL, attack_modifier, target_ac, damage_count, damage_sides,
                                          damage_modifier, size_rider, weapon, edge, critical_on_hit, result, error);
}

bool td_resolve_modified_attack_dice(TdPlayDice *dice, const TdRollModifiers *modifiers,
                                     int attack_modifier, int target_ac, int damage_count, int damage_sides,
                                     int damage_modifier, int size_rider, const TdWeaponCheck *weapon,
                                     TdEdge edge, bool critical_on_hit, TdMeleeResult *result, TdError *error)
{
    int critical_min = weapon && weapon->critical_min ? weapon->critical_min : 20;
    TdMeleeResult attack;
    if (!td_resolve_modified_attack_roll(dice, modifiers, attack_modifier, target_ac, edge, critical_min,
                                         critical_on_hit, &attack, error))
        return false;
    if (!attack.hit) {
        *result = attack;
        return true;
    }
    int damage = damage_sides ? 0 : 1;
    int count = damage_count * (attack.critical ? 2 : 1);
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
        int dice_count = attack.critical ? 2 : 1;
        for (int i = 0; i < dice_count; ++i) {
            int face4 = td_play_die(dice, 4, error);
            if (!face4) return false;
            damage += size_rider * face4;
        }
    }
    int floor = size_rider < 0 ? 1 : 0;
    attack.damage = damage + damage_modifier;
    if (attack.damage < floor) attack.damage = floor;
    *result = attack;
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
