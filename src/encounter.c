#include "game_internal.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MELEE_REACH = 1, MISSILE_RANGE = 24, COUNTER_RANGE = 12,
       MOONBEAM_RANGE = 24, MOONBEAM_MOVE = 12,
       TARGET_REF_MAX = TD_MAX_ACTOR_ID + sizeof "player:" - 1,
       ARCHMAGE_SPELL_DC = 17, ARCHMAGE_CASTING_MODIFIER = 5 };

typedef struct {
    const char *slug, *name, *damage_name, *second_name;
    TdAreaShape shape;
    TdDamageType type, second_type;
    TdAbility save;
    TdConditionKind condition;
    int level, sides, reach, range, push, ground;
    int dice[TD_SPELL_LEVELS], second_dice[TD_SPELL_LEVELS], second_sides;
} TdAreaSpell;

#include "area-spells.inc"

static const char *const slot_names[] = {
    "first", "second", "third", "fourth", "fifth", "sixth", "seventh", "eighth", "ninth",
};

static const TdAreaSpell *area_spell(const char *request)
{
    for (size_t i = 0; i < sizeof area_spells / sizeof area_spells[0]; ++i) {
        const TdAreaSpell *spell = area_spells[i];
        size_t len = strlen(spell->slug);
        if (!strncmp(request, spell->slug, len)
            && (request[len] == ' ' || request[len] == '@' || !request[len])) return spell;
    }
    return NULL;
}

bool td_initiative_precedes(const TdEncounter *encounter, int a, int b)
{
    if (b < 0) return true;
    int first = encounter->fighters[a].initiative, second = encounter->fighters[b].initiative;
    return first > second || (first == second && a < b);
}

static int first_seat_after(const TdEncounter *encounter, int current)
{
    int best = -1;
    for (int i = 0; i < encounter->count; ++i) {
        if (encounter->fighters[i].active && (current < 0 || td_initiative_precedes(encounter, current, i))
            && td_initiative_precedes(encounter, i, best)) best = i;
    }
    return best;
}

TdActorRef td_combatant_ref(const TdPlayState *state, const TdEncounter *encounter, int seat)
{
    TdActorRef actor = {.kind = seat ? TD_NPC_ACTOR : TD_PLAYER_ACTOR};
    snprintf(actor.id, sizeof actor.id, "%s", seat ? encounter->fighters[seat].npc.id : state->actor.id);
    return actor;
}

static void record_melee(const TdPlayState *state, const TdEncounter *encounter, TdPlayDice *dice,
                         int source, int target, const TdMeleeResult *attack)
{
    dice->melee = (TdMeleeReceipt){
        .source = td_combatant_ref(state, encounter, source), .target = td_combatant_ref(state, encounter, target),
        .total = attack->attack_total, .damage = attack->damage, .hit = attack->hit, .critical = attack->critical,
    };
}

static void record_companion(const TdPlayState *state, const TdEncounter *encounter,
                             TdPlayDice *dice, int seat, const char *event)
{
    const TdFighter *fighter = &encounter->fighters[seat];
    dice->companions[dice->companion_count++] = (TdCompanionEvent){
        .actor = td_combatant_ref(state, encounter, seat), .source = td_combatant_ref(state, encounter, 0),
        .event = event, .initiative = fighter->initiative, .until_round = fighter->companion_until_round,
    };
}

static bool can_surge(const TdPlayState *state, const TdEncounter *e)
{
    const TdFighter *player = &e->fighters[0];
    return td_has_action_surge(&state->actor) && !state->action_surge_spent
        && e->count && !e->turn && e->action_spent && state->hp && player->active
        && !player->form.kind && !td_incapacitated(e, 0)
        && !(player->movement_halted && td_contagion_turn_effect(td_contagion_disease(e, 0))
                                         == TD_RULE_DISEASE_TURN_CONFUSION);
}

void td_encounter_view(const TdEncounter *encounter, const char *player_id,
                       const char *player_name, TdGameView *view)
{
    view->illusion = encounter->illusion;
    if (!encounter->count) return;
    strcpy(view->readied,encounter->ready);
    view->reaction_pending = encounter->pending != TD_NO_PROMPT;
    view->in_combat = true;
    view->player_turn = encounter->turn == 0;
    view->can_surge = encounter->player_state && can_surge(encounter->player_state, encounter);
    view->round = encounter->round;
    for (int y = 0; y < TD_BOARD_HEIGHT; ++y) {
        for (int x = 0; x < TD_BOARD_WIDTH; ++x) {
            unsigned char tile = encounter->terrain[y][x];
            view->terrain[y][x] = tile == TD_WALL ? '#' : tile == TD_COVER ? 'o' : '.';
        }
    }
    if (!view->player_turn) {
        snprintf(view->opponent, sizeof view->opponent, "%s", encounter->fighters[encounter->turn].npc.name);
    }
    const TdFighter *player = &encounter->fighters[0];
    memcpy(view->obscured, encounter->obscured, sizeof view->obscured);
    memcpy(view->lightly_obscured, encounter->lightly_obscured, sizeof view->lightly_obscured);
    memcpy(view->movement_cost, encounter->movement_cost, sizeof view->movement_cost);
    memcpy(view->spell_walls, encounter->spell_walls, sizeof view->spell_walls);
    memcpy(view->wall_heat, encounter->wall_heat, sizeof view->wall_heat);
    memcpy(view->spell_cover, encounter->spell_cover, sizeof view->spell_cover);
    for (int y = 0; y < TD_BOARD_HEIGHT; ++y)
        for (int x = 0; x < TD_BOARD_WIDTH; ++x)
            view->difficult[y][x] = encounter->movement_cost[y][x] > 1;
    memcpy(view->hazards, encounter->hazards, sizeof view->hazards);
    for (int i = first_seat_after(encounter, -1); i >= 0; i = first_seat_after(encounter, i)) {
        const TdFighter *source = &encounter->fighters[i];
        TdCombatantView *target = &view->combatants[view->combatant_count++];
        snprintf(target->id, sizeof target->id, "%s", i ? source->npc.id : player_id);
        snprintf(target->name, sizeof target->name, "%s", i ? source->npc.name : player_name);
        target->x = source->x;
        target->y = source->y;
        target->initiative = source->initiative;
        target->seat = i;
        target->hidden_from_seats = 0;
        for (int eye = 0; eye < encounter->count; ++eye)
            if (encounter->tracks[eye][i].hidden) target->hidden_from_seats |= 1u << eye;
        target->help_ally_seat = source->help_ally - 1;
        target->help_target_seat = source->help_target - 1;
        const TdFormRule *form = td_form_rule(source->form.kind);
        if (form) {
            target->form_slug = form->slug;
            target->form_name = form->name;
            target->form_hp = source->form.hp;
            target->form_max_hp = form->hp;
            target->form_ac = form->ac;
            target->form_speed_feet = form->speed * 5;
            target->form_expires = source->form.expires;
        }
        target->companion_until_round = source->companion_until_round;
        target->paralyzed = td_paralyzed(encounter, i);
        target->restrained = td_restrained(encounter, i);
        target->petrified = td_petrified(encounter, i);
        target->frost_slowed = td_frost_slowed(encounter, i);
        target->guiding_marked = td_guiding_marked(encounter, i);
        target->shocked = td_shocked(encounter, i);
        target->healing_blocked = td_healing_blocked(encounter, i);
        target->acid_arrow_pending = td_acid_arrow_pending(encounter, i);
        target->frightened = td_fear_sources(encounter, i) != 0;
        target->reaction_available = td_reaction_available(encounter, i);
        target->action_spent = i == encounter->turn && encounter->action_spent;
        target->bonus_available = source->bonus == TD_BONUS_READY;
        target->disengaged = source->disengaged;
        target->movement_feet = td_fighter_movement(encounter, i) * 5;
        target->player = i == 0;
        target->side = td_combat_side(encounter, i);
        target->current = i == encounter->turn;
        target->prone = source->prone;
        target->caltrops_wound = td_combat_caltrops_wound(encounter, i);
        target->movement_halted = source->movement_halted;
        target->perceives_illusion = td_illusion_perceived(encounter, i);
        target->knows_illusion = encounter->knows_illusion[i];
        target->visible_to_player = !i || td_actor_visible(encounter, player, source);
        for (int j = 0; target->visible_to_player && j < encounter->count; ++j) {
            const TdFighter *helper = &encounter->fighters[j];
            if (helper->help_ally == 1 && helper->help_target == i + 1 && td_actor_visible(encounter, player, helper))
                target->helped_player_attack = true;
        }
    }
}

static int active_hostiles(const TdEncounter *encounter)
{
    int count = 0;
    for (int i = 1; i < encounter->count; ++i)
        count += encounter->fighters[i].active && td_opposing_sides(encounter, 0, i);
    return count;
}

static void advance(TdPlayState *state, TdEncounter *encounter)
{
    if (!active_hostiles(encounter) || state->death_failures == 3 || state->death_successes == 3
        || !encounter->fighters[0].active) {
        state->seconds += 6;
        encounter->count = 0;
        return;
    }
    int next = first_seat_after(encounter, encounter->turn);
    if (next < 0) {
        next = first_seat_after(encounter, -1);
        ++encounter->round;
        state->seconds += 6;
    }
    encounter->sneak_used = false;
    if (!next) encounter->wrath_used = false;
    encounter->turn = next;
    encounter->resuming = false;
    if (!next) {
        encounter->ready[0] = 0;
        if (state->concentration == TD_HELD_SPELL) td_end_concentration(state);
    }
    encounter->fighters[next].help_ally = encounter->fighters[next].help_target = 0;
    encounter->fighters[next].movement_halted = false;
    state->turn_flags &= TD_RESOURCE_TURNS;
    encounter->action_spent = false;
    encounter->zone_entries = 0;
    td_load_refresh_combat(state, encounter, !next);
    if (next) encounter->fighters[next].remaining = td_fighter_speed(state, encounter, next);
    encounter->fighters[next].bonus = TD_BONUS_READY;
    encounter->fighters[next].disengaged = false;
    if (!next || encounter->fighters[next].npc.familiar_walk) encounter->fighters[next].reaction = true;
}

int td_player_ac(const TdPlayState *state)
{
    return td_equipment_ac(&state->actor,state->armor_class) + (td_active_concentration(state) == TD_SHIELD_OF_FAITH ? 2 : 0);
}

int td_combatant_ac(const TdPlayState *state, const TdEncounter *encounter, int seat)
{
    const TdFighter *actor = &encounter->fighters[seat];
    const TdFormRule *form = td_form_rule(actor->form.kind);
    if (form) return form->ac;
    return seat ? td_npc_ac(&actor->npc, state->seconds) : td_player_ac(state);
}

typedef struct {
    const char *slug, *name, *damage_name, *rider_note, *support, *save_name;
    TdDamageType damage;
    TdAbility ability, save;
    TdConditionKind rider;
    int sides, range, min_slot, cluster_range;
    int scaling[4], slot_dice[TD_SPELL_LEVELS], tier_attacks[4];
    int base_attacks, attacks_per_slot, base_delayed_dice, delayed_dice_per_slot;
    bool melee, leaves_turn_open, half_on_miss, ignores_cover, targets_props;
} TdTargetSpell;

#include "direct-spells.inc"

static const TdTargetSpell *registered_target_spell(const char *request, size_t length)
{
    for (size_t i = 0; i < sizeof direct_spells / sizeof direct_spells[0]; ++i) {
        const TdTargetSpell *spell = &direct_spells[i];
        if (strlen(spell->slug) == length && !strncmp(request, spell->slug, length)) return spell;
    }
    return NULL;
}

bool td_registered_cantrip(const char *slug)
{
    const TdTargetSpell *spell = registered_target_spell(slug, strlen(slug));
    return spell && !spell->min_slot;
}

const char *td_native_spell_support(const char *slug)
{
    const TdTargetSpell *registered = registered_target_spell(slug, strlen(slug));
    if (registered) return registered->support;
    if (!strcmp(slug, "flame-strike")) return "burst with separate fire and radiant damage and Dexterity saves";
    if (!strcmp(slug, "circle-of-death")) return "necrotic burst with Constitution saves and upcasting";
    if (!strcmp(slug, "hold-monster")) return "Wisdom saves and concentration-linked paralysis for clustered targets";
    if (!strcmp(slug, "ice-storm")) return "mixed bludgeoning and cold burst with persistent difficult terrain";
    if (!strcmp(slug, "polymorph")) return "encounter beast form, separate hit points and concentration";
    if (!strcmp(slug, "magic-missile")) return "first-level casting, one target, upcasting through ninth level";
    if (!strcmp(slug, "bless")) return "encounter allies gain 1d4 on attacks and saves with concentration";
    if (!strcmp(slug, "shield-of-faith")) return "self-cast with concentration";
    if (!strcmp(slug, "counterspell")) return "archmage reaction against player spells through third level";
    if (!strcmp(slug, "mage-armor")) return "preexisting archmage effect with expiry";
    if (!strcmp(slug, "fireball")) return "third-level casting, board area, Dexterity saves and fire defenses";
    if (!strcmp(slug, "burning-hands")) return "first-level cone, Dexterity saves, fire defenses and upcasting";
    if (!strcmp(slug, "thunderwave")) return "first-level cube, Constitution saves, thunder damage and forced movement";
    if (!strcmp(slug, "fog-cloud")) return "persistent heavy obscurity with a radius that grows when upcast";
    if (!strcmp(slug, "stinking-cloud")) return "persistent heavy obscurity and turn-start Constitution saves";
    if (!strcmp(slug, "cloudkill")) return "drifting obscurity, poison damage on entry and turn start";
    if (!strcmp(slug, "incendiary-cloud")) return "drifting obscurity, fire damage on cast, entry and turn end";
    if (!strcmp(slug, "sleet-storm")) return "obscurity, difficult terrain, slipping and concentration saves";
    if (!strcmp(slug, "entangle")) return "difficult terrain and Strength saves against restraint when cast";
    if (!strcmp(slug, "web")) return "difficult terrain, light obscurity, restraint, and burning strands";
    if (!strcmp(slug, "black-tentacles")) return "difficult terrain, restraint, and bludgeoning damage on a failed save or while held";
    if (!strcmp(slug, "insect-plague")) return "light obscurity, difficult terrain, and piercing damage on cast, entry, and turn end";
    if (!strcmp(slug, "wall-of-fire")) return "opaque wall and directional heat, with fire damage on cast, entry, and turn end";
    if (!strcmp(slug, "wall-of-thorns")) return "opaque wall, quadruple movement cost, and slashing damage on cast, entry, and turn end";
    if (!strcmp(slug, "blade-barrier")) return "three-quarters cover, difficult terrain, and slashing damage on entry and turn start";
    if (!strcmp(slug, "spike-growth")) return "difficult terrain and piercing damage on each square entered";
    if (!strcmp(slug, "grease")) return "persistent difficult terrain and prone saves without concentration";
    if (!strcmp(slug, "gust-of-wind")) return "concentration line, turn-start Strength saves and headwind movement costs";
    if (!strcmp(slug, "phantasmal-killer")) return "concentration spell with fright and recurring psychic damage";
    if (!strcmp(slug, "flesh-to-stone")) return "sixth-level restraint and cumulative Constitution saves toward petrification";
    if (!strcmp(slug, "lesser-restoration")) return "touch spell that removes paralysis";
    if (!strcmp(slug, "greater-restoration")) return "touch spell that removes petrification and consumes diamond dust";
    if (!strcmp(slug, "weird")) return "ninth-level burst with independent fright saves under shared concentration";
    if (!strcmp(slug, "regenerate")) return "one-minute cast with initial healing and one hour of turn-start recovery";
    if (!strcmp(slug, "healing-word")) return "ranged bonus-action healing";
    if (!strcmp(slug, "mass-healing-word")) return "ranged bonus-action healing for up to six targets";
    if (!strcmp(slug, "mass-cure-wounds")) return "heals up to six chosen targets in a 30-foot burst";
    if (!strcmp(slug, "cure-wounds")) return "touch healing, capped at maximum hit points and blocked by healing conditions";
    if (!strcmp(slug, "hold-person")) return "second-level concentration, humanoid targeting, paralysis and repeat Wisdom saves";
    if (!strcmp(slug, "cone-of-cold")) return "fifth-level cone, Constitution saves, cold defenses and upcasting";
    if (!strcmp(slug, "lightning-bolt")) return "third-level line, Dexterity saves and lightning defenses";
    if (!strcmp(slug, "moonbeam")) return "persistent concentration area, turn and entry damage, relocation and third-level upcasting";
    if (!strcmp(slug, "enhance-ability")) return "self-cast Bull's Strength with concentration";
    if (!strcmp(slug, "enlargereduce")) return "self or an encounter target, Constitution save, size and weapon damage";
    return "pending";
}

bool td_add_combatant(sqlite3 *db, const TdPlayState *state, TdEncounter *encounter,
                          const char *id, bool companion, TdError *error)
{
    if (encounter->count == TD_FIGHTERS_MAX) return td_fail(error, "Seven NPCs fit in the current encounter.");
    for (int i = 1; i < encounter->count; ++i) {
        if (!strcmp(encounter->fighters[i].npc.id, id)) return td_fail(error, "Each NPC can join only once per encounter.");
    }
    TdFighter *fighter = &encounter->fighters[encounter->count];
    bool found;
    if (!td_npc_load(db, id, &fighter->npc, &found, error)) return false;
    if (!found || fighter->npc.travelling || strcmp(fighter->npc.location_id, state->location_id) || !fighter->npc.hp) {
        if (!strcmp(id, "granary-rat")) return td_fail(error, "There is no rat here to fight.");
        return td_fail(error, "That NPC is absent or dead (%s).", id);
    }
    if (companion && fighter->npc.familiar_walk) return td_fail(error, "Include the familiar in initiative instead.");
    if (companion && fighter->npc.side != TD_SIDE_PARTY)
        return td_fail(error, "Only a party NPC can join as a companion.");
    static const int formation[][2] = {{3,4},{4,4},{5,3},{5,5},{6,4},{7,3},{7,5},{8,4}};
    int x = companion ? encounter->fighters[0].x : formation[encounter->count][0];
    int y = companion ? encounter->fighters[0].y : formation[encounter->count][1];
    if (!td_scout_spawn(db, state, encounter, encounter->count, x, y, error)) return false;
    fighter->remaining = td_fighter_speed(state, encounter, encounter->count);
    fighter->reaction = fighter->active = true;
    fighter->bonus = TD_BONUS_READY;
    ++encounter->count;
    encounter->participants = encounter->count;
    return true;
}

static bool roll_join_initiative(TdFighter *fighter, TdPlayDice *dice, TdError *error)
{
    int face = td_play_die(dice, 20, error);
    if (!face) return false;
    fighter->initiative = face + fighter->npc.dexterity;
    return true;
}

static bool call_companion(sqlite3 *db, const TdPlayState *state, TdEncounter *encounter,
                           TdPlayDice *dice, TdError *error)
{
    const char *target = dice->command->target;
    const char *duration = strchr(target, ' ');
    if (!strncmp(target, "npc:", 4)) target += 4;
    char id[TD_MAX_ACTOR_ID + 1];
    if (!duration || duration <= target || (size_t)(duration - target) >= sizeof id)
        return td_fail(error, "Use call-companion NPC_ID ROUNDS (1-10).");
    snprintf(id, sizeof id, "%.*s", (int)(duration - target), target);
    char *end = NULL;
    long rounds = strtol(duration + 1, &end, 10);
    if (!td_valid_id(id) || *end || rounds < 1 || rounds > 10)
        return td_fail(error, "Use call-companion NPC_ID ROUNDS (1-10).");
    if (encounter->round > INT32_MAX - rounds) return td_fail(error, "The encounter reached its round limit.");

    int seat = encounter->count;
    if (!td_add_combatant(db, state, encounter, id, true, error)) return false;
    TdFighter *fighter = &encounter->fighters[seat];
    if (!roll_join_initiative(fighter, dice, error)) return false;
    fighter->companion_until_round = encounter->round + (int)rounds;
    record_companion(state, encounter, dice, seat, "joined");
    snprintf(dice->result->message, sizeof dice->result->message, "%s joins the fight (initiative %d).",
             fighter->npc.name, fighter->initiative);
    return true;
}

bool td_encounter_reinforce(sqlite3 *db, const TdPlayState *state, const char *opening,
                            const char *id, const char *origin, TdPlayDice *dice, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, "SELECT 1 FROM encounter_opening WHERE command_id=?1", error)) return false;
    td_bind_text(statement, 1, opening);
    int status = sqlite3_step(statement);
    sqlite3_finalize(statement);
    if (status == SQLITE_DONE || !state->hp) return true;
    if (status != SQLITE_ROW) return td_fail(error, "Could not check reinforcement encounter: %s", sqlite3_errmsg(db));
    TdEncounter encounter;
    if (!td_encounter_load(db, state, &encounter, error)) return false;
    if (encounter.count == TD_FIGHTERS_MAX) return true;
    for (int i = 1; i < encounter.count; ++i) {
        if (!strcmp(id, encounter.fighters[i].npc.id)) return true;
    }
    int seat = encounter.count;
    if (!td_add_combatant(db, state, &encounter, id, false, error)) return false;
    int x, y;
    char gate[TD_LOCATION_ID_SIZE], title[TD_MAX_NAME + 1];
    TdError route_error = {0};
    if (td_board_exit(db, state->location_id, origin, &x, &y, gate, title, &route_error)
        && !td_board_spawn(&encounter, seat, x, y, error)) return false;
    TdFighter *fighter = &encounter.fighters[seat];
    if (!roll_join_initiative(fighter, dice, error)) return false;
    size_t used = strlen(dice->result->message);
    int count = snprintf(dice->result->message + used, sizeof dice->result->message - used,
                         " %s arrives and joins the fight (initiative %d).", fighter->npc.name, fighter->initiative);
    if (count < 0 || (size_t)count >= sizeof dice->result->message - used) {
        return td_fail(error, "Could not record the reinforcement in the journal.");
    }
    return td_encounter_save(db, &encounter, error);
}

static bool begin_fight(sqlite3 *db, const TdPlayState *state, TdEncounter *encounter,
                        TdPlayDice *dice, TdError *error)
{
    if (encounter->count) return td_fail(error, "An encounter is already active.");
    const char *list = dice->command->target;
    if (!list[0]) {
        if (state->independent || strcmp(state->place, "Willowbank Granary")) return td_fail(error, "Name an NPC here to fight.");
        list = "granary-rat";
    }
    encounter->count = 1;
    encounter->round = 1;
    encounter->fighters[0] = (TdFighter){.remaining = state->speed,
                                         .reaction = true, .bonus = TD_BONUS_READY, .active = true};
    int x = 3, y = 4;
    if (!td_scene_spawn_point(db, state->location_id, encounter, &x, &y, error)
        || !td_board_spawn(encounter, 0, x, y, error)) return false;
    for (;;) {
        size_t leading = strspn(list, " ");
        list += leading;
        size_t length = strcspn(list, ",");
        size_t trimmed = length;
        while (trimmed && list[trimmed - 1] == ' ') --trimmed;
        if (!trimmed || trimmed > TD_MAX_ACTOR_ID) return td_fail(error, "List NPC IDs separated by commas.");
        char id[TD_MAX_ACTOR_ID + 1];
        memcpy(id, list, trimmed);
        id[trimmed] = '\0';
        if (!td_valid_id(id)) return td_fail(error, "Invalid opponent ID.");
        if (!td_add_combatant(db, state, encounter, id, false, error)) return false;
        if (!list[length]) break;
        list += length + 1;
    }
    if (!active_hostiles(encounter)) return td_fail(error, "Include at least one hostile NPC in the encounter.");
    for (int i = 0; i < encounter->count; ++i) {
        int modifier = i ? encounter->fighters[i].npc.dexterity : state->actor.ability[TD_DEX] / 2 - 5;
        int die = td_play_d20(dice, !i && state->heavy_load ? TD_DISADVANTAGE : TD_NORMAL, error);
        if (!die) return false;
        encounter->fighters[i].initiative = die + modifier;
    }
    encounter->turn = first_seat_after(encounter, -1);
    char cue[TD_MAX_NAME + 32];
    if (!encounter->turn) strcpy(cue, "You act first.");
    else if (encounter->fighters[encounter->turn].npc.rat) strcpy(cue, "The rat acts first.");
    else snprintf(cue, sizeof cue, "%s acts first.", encounter->fighters[encounter->turn].npc.name);
    if (encounter->count == 2) {
        snprintf(dice->result->message, sizeof dice->result->message, "You engage %s. Initiative %d to %d. %s",
                 encounter->fighters[1].npc.name, encounter->fighters[0].initiative,
                 encounter->fighters[1].initiative, cue);
    } else if (active_hostiles(encounter) == encounter->count - 1) {
        snprintf(dice->result->message, sizeof dice->result->message, "%d opponents join the encounter. %s",
                 encounter->count - 1, cue);
    } else {
        snprintf(dice->result->message, sizeof dice->result->message, "%d NPCs join the encounter. %s",
                 encounter->count - 1, cue);
    }
    return true;
}

static bool end_player_concentration(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error)
{
    if (!td_area_end(state, encounter, dice, 0, "concentration-ended", error)
        || !td_forms_end_source(state, encounter, dice, 0, error)) return false;
    if (state->concentration == TD_HELD_SPELL) encounter->ready[0] = 0;
    td_end_concentration(state);
    return true;
}

static bool end_companion(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                          int seat, const char *event, TdError *error)
{
    TdFighter *fighter = &encounter->fighters[seat];
    if (!fighter->companion_until_round) return true;
    record_companion(state, encounter, dice, seat, event);
    fighter->companion_until_round = 0;
    fighter->active = false;
    const TdActorRef *target = &state->projected_effect.target;
    if (target->kind == TD_NPC_ACTOR && !strcmp(target->id, fighter->npc.id)
        && !end_player_concentration(state, encounter, dice, error)) return false;
    if (!strcmp(event, "expired")) {
        size_t used = strlen(dice->reactions);
        size_t available = sizeof dice->reactions - used;
        int added = snprintf(dice->reactions + used, available, " %s leaves the fight.", fighter->npc.name);
        if (added < 0 || (size_t)added >= available)
            return td_fail(error, "Could not record the companion's departure in the journal.");
    }
    return true;
}

static int damage_after_defenses(const TdEncounter *encounter, int seat, int damage, TdDamageType type)
{
    const TdFighter *actor = &encounter->fighters[seat];
    const TdFormRule *form = td_form_rule(actor->form.kind);
    unsigned defenses = form ? form->defenses : seat ? actor->npc.defenses : 0;
    TdDamageDefense defense = (defenses >> (2 * type)) & 3u;
    if (td_contagion_disease(encounter, seat) == TD_FLESH_ROT) {
        if (defense == TD_IMMUNITY) return 0;
        if (defense == TD_RESISTANCE || td_petrified(encounter, seat)) return damage;
        return damage * 2;
    }
    if (td_petrified(encounter, seat) && defense != TD_RESISTANCE) damage /= 2;
    return td_damage_after_defense(damage, defense);
}

static int apply_npc_damage(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                            int seat, int damage, bool burns_web, TdError *error)
{
    TdFighter *fighter = &encounter->fighters[seat];
    TdNpc *npc = &fighter->npc;
    if (burns_web && !td_areas_burn_web(state, encounter, dice, seat, error)) return -1;
    int total = damage;
    if (!td_form_absorb_damage(state, encounter, dice, seat, &damage, error)) return -1;
    npc->hp = damage < npc->hp ? npc->hp - damage : 0;
    fighter->active = npc->hp > 0;
    if (!fighter->active && npc->familiar_walk) {
        strcpy(npc->location_id, TD_SPIRIT_AWAY);
        dice->familiar_event = "defeated";
    }
    if (!fighter->active && td_active_concentration(state)==TD_HEX && !strcmp(state->mark.target,npc->id))
        state->mark.transfer=true;
    if (!fighter->active && (!end_companion(state, encounter, dice, seat, "defeated", error)
        || !td_area_end(state, encounter, dice, seat, "source-left", error)
        || !td_forms_end_source(state, encounter, dice, seat, error))) return -1;
    if (npc->invisible && total > 0 && fighter->active && !td_incapacitated(encounter, seat)) {
        int roll, dc = total / 2 > 10 ? total / 2 : 10;
        bool saved;
        if (!td_combat_save(state, encounter, seat, dice,
            td_fighter_save_modifier(state, encounter, seat, TD_CON), dc,
            td_condition_save_edge(encounter, seat, TD_CON), &roll, &saved, error)) return -1;
        if (!saved) npc->invisible = false;
    }
    if (!fighter->active) npc->invisible = false;
    return td_condition_damage(state, encounter, dice, seat, total, error) ? total : -1;
}

static int damage_npc(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                      int seat, int damage, TdDamageType type, TdError *error)
{
    TdDamagePart part = {damage, type};
    int resolved[2] = {0}, total;
    if (!td_resolve_damage_event(state, encounter, dice, seat, &part, 1, false, 1, 1, false,
                              resolved, &total, NULL, 0, error)) return -1;
    return total;
}

// Compose one attack damage event so defenses apply per type and concentration
// is checked only once. Hazards and save-only effects never call this hook.
static bool marked(const TdPlayState *state, const TdEncounter *encounter, int seat)
{
    return seat > 0 && td_active_concentration(state) == TD_HEX && !state->mark.transfer
        && !strcmp(encounter->fighters[seat].npc.id, state->mark.target);
}

bool td_mark_check(const TdPlayState *state, const TdEncounter *encounter, int seat, TdAbility ability)
{
    return marked(state, encounter, seat) && state->mark.ability == ability;
}

static int strike_damage(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                         int source, int seat, int amount, TdDamageType type,
                         bool hit, bool critical, TdError *error)
{
    bool hex = !source && hit && marked(state, encounter, seat);
    bool wrath = !source && hit && dice->request_wrath && !encounter->turn && !encounter->wrath_used;
    if (!hex && !wrath) return damage_npc(state, encounter, dice, seat, amount, type, error);

    TdDamagePart parts[3] = {{amount, type}};
    int resolved[3] = {0}, total, count = 1;
    if (hex) {
        int extra = td_play_die(dice, 6, error);
        if (!extra) return -1;
        if (critical) {
            int roll = td_play_die(dice, 6, error);
            if (!roll) return -1;
            extra += roll;
        }
        parts[count++] = (TdDamagePart){extra, TD_NECROTIC};
    }
    int wrath_index = count;
    if (wrath) {
        dice->wrath_raw = 2 + (state->actor.level - 1) / 4;
        TdDamageType rider = state->profile->wrath_type;
        // A bludgeoning weapon and Dao bonus share one resistance rounding.
        if (rider == type) {
            wrath_index = 0;
            parts[0].amount += dice->wrath_raw;
        } else parts[count++] = (TdDamagePart){dice->wrath_raw, rider};
    }
    int base = wrath && !wrath_index ? damage_after_defenses(encounter, seat, amount, type) : 0;
    if (!td_resolve_damage_event(state, encounter, dice, seat, parts, count, false, 1, 1, critical,
                                 resolved, &total, NULL, 0, error)) return -1;
    if (hex) {
        dice->mark_raw += parts[1].amount;
        dice->mark_damage += resolved[1];
    }
    if (wrath) {
        dice->wrath_damage = resolved[wrath_index] - base;
        encounter->wrath_used = true;
    }
    return total;
}

static bool apply_player_damage(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                                int damage, bool burns_web, bool critical, char *note, size_t size, TdError *error)
{
    if (!damage) return true;
    if (burns_web && !td_areas_burn_web(state, encounter, dice, 0, error)) return false;
    int total_damage = damage;
    int pool = td_temporary_hp(state);
    int absorbed = damage < pool ? damage : pool;
    state->ward.points -= absorbed;
    dice->absorbed += absorbed;
    damage -= absorbed;
    if (!td_form_absorb_damage(state, encounter, dice, 0, &damage, error)) return false;
    int previous = state->hp;
    state->hp = damage < state->hp ? state->hp - damage : 0;
    if (!state->hp) {
        if (!end_player_concentration(state, encounter, dice, error)) return false;
        if (damage - previous >= state->max_hp) state->death_failures = 3;
        else if (!previous) state->death_failures += critical ? 2 : 1;
        if (state->death_failures >= 3) state->death_failures = 3;
        snprintf(note, size, state->death_failures == 3 ? " You die." : " You are down.");
    } else if (td_active_concentration(state)) {
        int dc = total_damage >= 20 ? total_damage / 2 : 10;
        int total;
        bool saved;
        if (!td_combat_save(state, encounter, 0, dice,
            td_fighter_save_modifier(state, encounter, 0, TD_CON), dc,
            td_combat_heavy_load(state, encounter, 0) ? TD_DISADVANTAGE : TD_NORMAL, &total, &saved, error)) {
            return false;
        }
        if (!saved && !end_player_concentration(state, encounter, dice, error)) return false;
        snprintf(note, size, " Concentration %s (%d against DC %d).",
                 saved ? "holds" : "breaks", total, dc);
    }
    return td_condition_damage(state, encounter, dice, 0, damage + absorbed, error);
}

/* One bounded damage event: save reduction, per-type defenses, then one state application. */
bool td_resolve_damage_event(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                                 int seat, const TdDamagePart *parts, size_t part_count,
                                 bool saved, int save_numerator, int save_denominator, bool critical,
                                 int *resolved, int *total, char *note, size_t note_size, TdError *error)
{
    if (!parts || !part_count || part_count > 3 || save_numerator < 0 || save_denominator <= 0)
        return td_fail(error, "A damage event needs one to three typed parts and a valid save fraction.");
    *total = 0;
    bool burns_web = false;
    for (size_t i = 0; i < part_count; ++i) {
        int amount = parts[i].amount;
        if (amount < 0 || parts[i].type < 0 || parts[i].type >= TD_DAMAGE_TYPES)
            return td_fail(error, "A damage event contains an invalid typed part.");
        if (saved) amount = amount * save_numerator / save_denominator;
        amount = damage_after_defenses(encounter, seat, amount, parts[i].type);
        if (amount > INT_MAX - *total) return td_fail(error, "A damage event exceeded its bounded total.");
        resolved[i] = amount;
        *total += amount;
        if (amount && parts[i].type == TD_FIRE) burns_web = true;
    }
    if (seat) {
        if (apply_npc_damage(state, encounter, dice, seat, *total, burns_web, error) < 0) return false;
    } else if (!apply_player_damage(state, encounter, dice, *total, burns_web, critical,
                                    note, note_size, error)) return false;
    return true;
}

static bool damage_player(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int *amount,
                          TdDamageType type, bool critical, char *note, size_t size, TdError *error)
{
    TdDamagePart part = {*amount, type};
    int resolved[2] = {0}, total;
    if (!td_resolve_damage_event(state, encounter, dice, 0, &part, 1, false, 1, 1, critical,
                              resolved, &total, note, size, error)) return false;
    *amount = total;
    return true;
}

// Snapshot before absorption. Only an actual melee hit can trigger a return,
// even if defenses negate its damage or the hit consumes the last point.
static bool incoming_attack(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                            int source, bool melee_hit, int *amount, TdDamageType type,
                            bool critical, char *note, size_t size, TdError *error)
{
    int cold = melee_hit && td_temporary_hp(state) ? state->ward.cold : 0;
    if (!damage_player(state, encounter, dice, amount, type, critical, note, size, error)) return false;
    if (!cold) return true;
    int dealt = damage_npc(state, encounter, dice, source, cold, TD_COLD, error);
    if (dealt < 0) return false;
    dice->retaliation_hits++;
    dice->cold_returned += dealt;
    return true;
}

int td_encounter_delayed_damage(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                                int target, int amount, TdDamageType type, TdError *error)
{
    if (target) return damage_npc(state, encounter, dice, target, amount, type, error);
    char note[128] = "";
    if (!damage_player(state, encounter, dice, &amount, type, false, note, sizeof note, error)) return -1;
    size_t used = strlen(dice->reactions);
    snprintf(dice->reactions + used, sizeof dice->reactions - used, "%s", note);
    return amount;
}

int td_player_spell_dc(const TdPlayState *state, int ability)
{
    if (state->profile) ability = state->profile->casting;
    return 8 + 2 + (state->actor.level - 1) / 4 + state->actor.ability[ability] / 2 - 5;
}

typedef struct { bool entering; int *entry_damage; int dc; } TdMoonbeamResolution;

static bool select_moonbeam_target(TdRuleFrame *frame, TdError *error)
{
    int seat = frame->target;
    const TdFighter *fighter = &frame->encounter->fighters[seat];
    if (!fighter->active || !td_zone_contains(frame->state, frame->encounter, fighter->x, fighter->y)) return true;
    frame->area_targets[0] = seat;
    frame->area_target_count = 1;
    frame->dice->area_cast.hit_count = 1;
    TdSpellSaveTarget *hit = &frame->dice->area_cast.hits[0];
    hit->target.kind = seat ? TD_NPC_ACTOR : TD_PLAYER_ACTOR;
    snprintf(hit->target.id, sizeof hit->target.id, "%s",
             seat ? fighter->npc.id : frame->state->actor.id);
    (void)error;
    return true;
}

static bool roll_moonbeam_save(TdRuleFrame *frame, TdError *error)
{
    int modifier = td_fighter_save_modifier(frame->state, frame->encounter, frame->target, TD_CON);
    TdEdge edge = td_combat_heavy_load(frame->state, frame->encounter, frame->target)
        ? TD_DISADVANTAGE : td_condition_save_edge(frame->encounter, frame->target, TD_CON);
    frame->spell_save->rolled = true;
    return td_combat_save(frame->state, frame->encounter, frame->target, frame->dice,
        modifier, frame->dice->area_cast.dc, edge,
        &frame->spell_save->total, &frame->spell_save->saved, error);
}

static bool resolve_moonbeam_damage(TdRuleFrame *frame, TdError *error)
{
    TdMoonbeamResolution *resolution = (TdMoonbeamResolution *)frame->rule_context;
    TdSpellSaveTarget *hit = frame->spell_save;
    int amount = hit->saved
        ? hit->pool * frame->state->zone.save_success_numerator / frame->state->zone.save_success_denominator
        : hit->pool;
    hit->damage = amount;
    if (frame->target) {
        amount = damage_npc(frame->state, frame->encounter, frame->dice, frame->target, amount, TD_RADIANT, error);
        if (amount < 0) return false;
    } else {
        char note[128] = "";
        if (!damage_player(frame->state, frame->encounter, frame->dice, &amount, TD_RADIANT,
                           false, note, sizeof note, error)) return false;
        size_t used = strlen(frame->dice->reactions);
        snprintf(frame->dice->reactions + used, sizeof frame->dice->reactions - used, "%s", note);
    }
    hit->damage = amount;
    if (resolution->entry_damage) *resolution->entry_damage = amount;
    const TdFighter *fighter = &frame->encounter->fighters[frame->target];
    size_t used = strlen(frame->dice->reactions);
    int written = snprintf(frame->dice->reactions + used, sizeof frame->dice->reactions - used,
        " Moonbeam deals %d radiant damage to %s (CON %d against DC %d).%s",
        amount, frame->target ? fighter->npc.name : frame->state->actor.name,
        hit->total, frame->dice->area_cast.dc, frame->target && !fighter->active ? " The NPC dies." : "");
    return (written >= 0 && (size_t)written < sizeof frame->dice->reactions - used)
        || td_fail(error, "Could not record the spell area in the journal.");
}

static bool moonbeam_damage(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int seat, bool entering,
                            int *entry_damage, TdError *error)
{
    TdFighter *fighter = &encounter->fighters[seat];
    unsigned entered = 1u << seat;
    if ((entering && (encounter->zone_entries & entered)) || !fighter->active
        || !td_zone_contains(state, encounter, fighter->x, fighter->y)) {
        return true;
    }
    int dc = td_player_spell_dc(state, TD_WIS);
    const TdRuleProgram *rule = td_rule_find(TD_RULE_AREA_TRIGGER_SPELL, "moonbeam");
    if (!rule) return td_fail(error, "The Moonbeam exposure rule is unavailable.");
    TdRuleProgram pinned_rule = *rule;
    pinned_rule.save_success_numerator = state->zone.save_success_numerator;
    pinned_rule.save_success_denominator = state->zone.save_success_denominator;
    for (size_t i = 0; i < pinned_rule.step_count; ++i)
        if (pinned_rule.steps[i].op == TD_RULE_ROLL_POOL)
            pinned_rule.steps[i].guard = (TdRuleGuard)state->zone.roll_pool_guard;
    TdMoonbeamResolution resolution = {.entering = entering, .entry_damage = entry_damage, .dc = dc};
    TdAreaCast enclosing_cast = dice->area_cast;
    dice->area_cast = (TdAreaCast){.spell = "moonbeam", .damage_type = "radiant", .save_ability = "con", .dc = dc,
                                   .level = state->zone.level};
    TdRuleFrame frame = {.state = state, .encounter = encounter, .dice = dice, .source = 0, .target = seat,
                         .area.origin = state->zone.origin,
                         .level = state->zone.level, .rule_context = &resolution, .area_rule = &pinned_rule,
                         .count = state->zone.level, .sides = 10, .select_area_targets = select_moonbeam_target,
                         .roll_area_save = roll_moonbeam_save, .resolve_area_damage = resolve_moonbeam_damage};
    bool resolved = td_rule_execute(&pinned_rule, &frame, error);
    dice->area_cast = enclosing_cast;
    if (!resolved) return false;
    if (!frame.area_target_count) return true;
    if (entering) encounter->zone_entries |= entered;
    return true;
}

static bool gust_at_turn_start(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error);
static bool mindfire_at_turn_start(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error);

static bool advance_turn(sqlite3 *db, TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error)
{
    do {
        advance(state, encounter);
        if (!encounter->turn) {
            for (int i = 1; i < encounter->count; ++i) {
                int until = encounter->fighters[i].companion_until_round;
                if (until && until <= encounter->round
                    && !end_companion(state, encounter, dice, i, "expired", error)) return false;
            }
        }
        if (!td_conditions_prune(state, encounter, dice, error)) return false;
        if (!encounter->count) return true;
        if (!td_conditions_begin_turn(state, encounter, dice, error)
            || !mindfire_at_turn_start(state, encounter, dice, error)
            || !td_regeneration_turn(db, state, encounter, dice, error)) return false;
        if (!td_areas_begin_turn(state, encounter, dice, error)
            || !moonbeam_damage(state, encounter, dice, encounter->turn, false, NULL, error)
            || !gust_at_turn_start(state, encounter, dice, error)
            || !td_areas_start_turn(state, encounter, dice, error)) return false;
    } while (!encounter->fighters[encounter->turn].active);
    return true;
}

static int weapon_size_rider(const TdPlayState *state, const TdNpc *npc)
{
    TdConcentration effect = td_size_effect(state, npc ? TD_NPC_ACTOR : TD_PLAYER_ACTOR,
                                           npc ? npc->id : state->actor.id);
    return effect == TD_ENLARGED ? 1 : effect == TD_REDUCED ? -1 : 0;
}

static bool enter_square(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                         int seat, TdSquare square, TdArrival arrival, int *entry_damage, bool *halted, TdError *error)
{
    TdFighter *mover = &encounter->fighters[seat];
    TdSquare from = {mover->x, mover->y};
    if (arrival == TD_ARRIVE_TELEPORT && seat == 0) {
        dice->teleport_from = from;
        dice->teleport_to = square;
    }
    bool started_inside = td_zone_contains(state, encounter, from.x, from.y);
    mover->x = square.x;
    mover->y = square.y;
    td_tracks_refresh(encounter);
    if (!td_illusion_contact(state, encounter, dice, seat, error)) return false;
    return (started_inside || moonbeam_damage(state, encounter, dice, seat, true, entry_damage, error))
        && (seat || td_areas_disperse(state, encounter, dice, error))
        && td_areas_after_arrival(state, encounter, dice, seat, from, arrival, halted, error);
}

static bool push_in_direction(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int target,
                              TdSquare direction, int steps, const char *effect, TdError *error)
{
    if (dice->forced_count >= TD_FIGHTERS_MAX) return td_fail(error, "Too many forced moves in this action.");
    const TdFighter *mover = &encounter->fighters[target];
    size_t move_index = dice->forced_count++;
    TdForcedMove *move = &dice->forced_moves[move_index];
    *move = (TdForcedMove){.effect = effect, .from = {mover->x, mover->y}, .distance = steps * 5, .moonbeam_damage = -1};
    snprintf(move->target, sizeof move->target, "%s", target ? mover->npc.id : state->actor.id);
    if (dice->receipt_owner.active
        && !td_receipt_ownership_add(dice, dice->receipt_owner.ref,
            (TdReceiptRef){TD_RECEIPT_FORCED_MOVE, move_index}, error)) return false;
    TdReceiptOwnerState previous_owner = td_receipt_owner_enter(dice,
        (TdReceiptRef){TD_RECEIPT_FORCED_MOVE, move_index});
    static const char *const stops[] = {
        [TD_PUSH_EDGE] = "board edge", [TD_PUSH_TERRAIN] = "terrain", [TD_PUSH_OCCUPIED] = "occupied square",
    };
    for (int i = 0; i < steps; ++i) {
        if (!mover->active || (!target && state->death_failures == 3)) {
            move->stop = "defeated";
            break;
        }
        TdSquare next = {mover->x + direction.x, mover->y + direction.y};
        TdPushStep step = td_board_push_step(encounter, target, next);
        if (step != TD_PUSH_OPEN) {
            move->stop = stops[step];
            break;
        }
        bool halted = false;
        if (!enter_square(state, encounter, dice, target, next, TD_ARRIVE_STEP, &move->moonbeam_damage, &halted, error)) {
            td_receipt_owner_leave(dice, previous_owner);
            return false;
        }
        move->moved += 5;
        if (halted) {
            move->stop = "caltrops";
            break;
        }
    }
    move->to = (TdSquare){mover->x, mover->y};
    size_t used = strlen(dice->reactions);
    const char *name = target ? mover->npc.name : state->actor.name;
    if (move->stop)
        snprintf(dice->reactions + used, sizeof dice->reactions - used,
                 " %s is pushed %d feet and stops at %s.", name, move->moved, move->stop);
    else
        snprintf(dice->reactions + used, sizeof dice->reactions - used, " %s is pushed %d feet.", name, move->moved);
    td_receipt_owner_leave(dice, previous_owner);
    return true;
}

static bool push_away(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int target,
                      TdSquare source, int steps, const char *effect, TdError *error)
{
    const TdFighter *mover = &encounter->fighters[target];
    TdSquare direction = {(mover->x > source.x) - (mover->x < source.x),
                          (mover->y > source.y) - (mover->y < source.y)};
    return push_in_direction(state, encounter, dice, target, direction, steps, effect, error);
}

static bool gust_at_turn_start(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error)
{
    int seat = encounter->turn;
    const TdFighter *fighter = &encounter->fighters[seat];
    if (!seat || !fighter->active || !td_gust_active(state)) return true;
    TdWindArea wind = td_wind_area(state, encounter);
    if (!wind.cells[fighter->y - 1][fighter->x - 1]) return true;

    TdWindSave *save = &dice->wind_save;
    save->dc = td_player_spell_dc(state, TD_WIS);
    snprintf(save->target, sizeof save->target, "%s", fighter->npc.id);
    if (!td_incapacitated(encounter, seat)) {
        TdConcentration size_effect = td_size_effect(state, TD_NPC_ACTOR, fighter->npc.id);
        TdEdge edge = size_effect == TD_ENLARGED ? TD_ADVANTAGE : size_effect == TD_REDUCED ? TD_DISADVANTAGE : TD_NORMAL;
        int strength = td_fighter_save_modifier(state, encounter, seat, TD_STR);
        if (!td_combat_save(state, encounter, seat, dice,
            strength, save->dc, edge, &save->total, &save->saved, error)) return false;
        save->rolled = true;
    }
    size_t used = strlen(dice->reactions);
    if (save->rolled)
        snprintf(dice->reactions + used, sizeof dice->reactions - used,
                 " %s %s the Gust of Wind save (%d vs DC %d).",
                 fighter->npc.name, save->saved ? "passes" : "fails", save->total, save->dc);
    else
        snprintf(dice->reactions + used, sizeof dice->reactions - used,
                 " %s automatically fails the Gust of Wind save.", fighter->npc.name);
    return save->saved || push_in_direction(state, encounter, dice, seat, wind.direction, 3, "gust-of-wind", error);
}

/* Inspect the resolved edge, after cancellation. A nearby enemy of the
   target can enable a normal hit. The player cannot count as their own ally. */
static bool sneak_attack(const TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                         const TdWeaponCheck *weapon, int target, TdEdge edge,
                         TdMeleeResult *hit, TdError *error)
{
    if (!hit->hit || state->actor.character_class != TD_ROGUE || encounter->sneak_used
        || edge == TD_DISADVANTAGE || weapon->transformed
        || (!weapon->finesse && !weapon->ranged)) return true;
    bool eligible = edge == TD_ADVANTAGE;
    for (int i = 1; !eligible && i < encounter->count; ++i) {
        const TdFighter *other = &encounter->fighters[i];
        eligible = i != target && other->active && td_opposing_sides(encounter, i, target)
            && !td_incapacitated(encounter, i)
            && td_fighter_range(other, &encounter->fighters[target]) <= MELEE_REACH;
    }
    if (!eligible) return true;
    for (int i = 0; i < (hit->critical ? 2 : 1); ++i) {
        int roll = td_play_die(dice, 6, error);
        if (!roll) return false;
        dice->sneak_damage += roll;
        hit->damage += roll;
    }
    encounter->sneak_used = true;
    return true;
}

static bool roll_form_bite(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                           const TdFormRule *form, int source, int target, bool vulnerable,
                           TdMeleeResult *attack, TdError *error)
{
    bool advantage = vulnerable;
    for (int i = 0; form->pack_tactics && !advantage && i < encounter->count; ++i) {
        const TdFighter *ally = &encounter->fighters[i];
        if (i != source && ally->active && (i || state->hp) && !td_opposing_sides(encounter, source, i)
            && !td_incapacitated(encounter, i) && td_fighter_range(ally, &encounter->fighters[target]) <= MELEE_REACH)
            advantage = true;
    }
    TdEdge edge;
    int ac = td_combatant_ac(state, encounter, target) + td_board_cover(encounter, source, target);
    return td_condition_attack_edge(state, encounter, dice, source, target, TD_STR, advantage, false, &edge, error)
        && td_combat_attack_dice(state, encounter, source, dice,
            form->attack, ac, form->dice, form->sides, form->bonus, 0, NULL,
            edge, vulnerable, attack, error);
}

static bool form_bite_rider(const TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                            const TdFormRule *form, int target, TdError *error)
{
    TdFighter *victim = &encounter->fighters[target];
    if (!form->prone_dc || !victim->active || (!target && !state->hp)) return true;
    int total;
    bool saved;
    if (!td_combat_save(state, encounter, target, dice,
        td_fighter_save_modifier(state, encounter, target, TD_STR),
        form->prone_dc, td_condition_save_edge(encounter, target, TD_STR),
        &total, &saved, error)) return false;
    if (!saved) {
        victim->prone = true;
        size_t used = strlen(dice->reactions);
        snprintf(dice->reactions + used, sizeof dice->reactions - used, " %s falls prone.",
                 target ? victim->npc.name : state->actor.name);
    }
    return true;
}

static bool form_melee(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                       const TdFormRule *form, int target, TdError *error)
{
    int source = encounter->turn;
    bool vulnerable = td_paralyzed(encounter, target) || (!target && !state->hp);
    TdMeleeResult attack;
    if (!roll_form_bite(state, encounter, dice, form, source, target, vulnerable, &attack, error)) return false;
    char tail[128] = "";
    if (attack.hit) {
        if (target) {
            attack.damage = strike_damage(state, encounter, dice, source, target, attack.damage, form->damage_type,
                                  attack.hit, attack.critical, error);
            if (attack.damage < 0) return false;
        } else if (!incoming_attack(state, encounter, dice, source, attack.hit, &attack.damage, form->damage_type, attack.critical,
                                  tail, sizeof tail, error)) return false;
        if (!form_bite_rider(state, encounter, dice, form, target, error)) return false;
    }
    record_melee(state, encounter, dice, source, target, &attack);
    if (form == td_form_rule(TD_BODY_JELLY))
        snprintf(dice->result->message, sizeof dice->result->message,
                 "Pseudopod %d %s for %d bludgeoning damage.%s", attack.attack_total,
                 attack.hit ? (attack.critical ? "critically hits" : "hits") : "misses", attack.damage, tail);
    else if (attack.hit)
        snprintf(dice->result->message, sizeof dice->result->message,
                 "%s Bite %d %shits for %d piercing damage.%s",
                 form->name, attack.attack_total, attack.critical ? "critically " : "", attack.damage, tail);
    else
        snprintf(dice->result->message, sizeof dice->result->message, "%s Bite %d misses.", form->name, attack.attack_total);
    return true;
}

typedef struct {
    char trigger[8], action[8], opponent[TD_MAX_ACTOR_ID+1];
    char spell[TD_MAX_ACTOR_ID+1];
    const TdTargetSpell *direct;
    int x, y, level;
} ReadyPlan;

static bool parse_ready(const char *text, ReadyPlan *p)
{
    *p = (ReadyPlan){0};
    char extra;
    if (sscanf(text,"%7s %7s",p->trigger,p->action) != 2) return false;
    if (strcmp(p->trigger,"move") && strcmp(p->trigger,"reach") && strcmp(p->trigger,"sight")
        && strcmp(p->trigger,"attack") && strcmp(p->trigger,"cast")) return false;
    if (!strcmp(p->action,"cast")) {
        int n = sscanf(text,"%*s %*s %63s %63s %c",p->spell,p->opponent,&extra);
        if (n != 1 && n != 2) return false;
        size_t length = strcspn(p->spell,"@");
        p->direct = registered_target_spell(p->spell,length);
        if (!p->direct && (length != strlen("magic-missile") || strncmp(p->spell,"magic-missile",length)))
            return false;
        p->level = p->direct ? p->direct->min_slot : 1;
        const char *suffix = p->spell + length;
        if (*suffix) {
            if (!p->level || suffix[1] < '0'+p->level || suffix[1] > '9' || suffix[2]) return false;
            p->level = suffix[1]-'0';
        }
    } else if (!strcmp(p->action,"step")) {
        int n = sscanf(text,"%*s %*s %3d,%3d %63s %c",&p->x,&p->y,p->opponent,&extra);
        if ((n != 2 && n != 3) || p->x < 1 || p->x > TD_BOARD_WIDTH || p->y < 1 || p->y > TD_BOARD_HEIGHT)
            return false;
    } else {
        if (strcmp(p->action,"attack") && strcmp(p->action,"shoot")) return false;
        if (sscanf(text,"%*s %*s %63s %c",p->opponent,&extra) > 1) return false;
    }
    return !*p->opponent || td_valid_id(p->opponent);
}

bool td_readied_spell(const char *plan)
{
    ReadyPlan p;
    return *plan && parse_ready(plan,&p) && *p.spell;
}

static bool ready_sees(const TdEncounter *e)
{
    return e->turn && e->fighters[e->turn].active && td_opposing_sides(e,0,e->turn)
        && !e->tracks[0][e->turn].hidden && td_actor_visible(e,e->fighters,&e->fighters[e->turn]);
}

/* Fire only on an observed edge. No target identity is inferred from a
 * hidden seat. Recheck the actual path, weapon and ammo on release. */
static bool ready_matches(const TdPlayState *state, const TdEncounter *e, const char *event,
                          bool was_visible, bool was_close)
{
    ReadyPlan p;
    if (!e->ready[0] || !state->hp || !td_reaction_available(e,0) || td_incapacitated(e,0)
        || !ready_sees(e) || !parse_ready(e->ready,&p)) return false;
    const TdFighter *foe = &e->fighters[e->turn];
    if (*p.opponent && strcmp(p.opponent,foe->npc.id)) return false;
    int distance = td_fighter_range(e->fighters,foe);
    if (!strcmp(event,"move")) {
        if (strcmp(p.trigger,"move") && (strcmp(p.trigger,"reach") || was_close || distance > MELEE_REACH)
            && (strcmp(p.trigger,"sight") || was_visible)) return false;
    } else if (strcmp(event,p.trigger)) return false;
    if (*p.spell)
        return !td_beast_rule(e->fighters) && td_active_concentration(state) == TD_HELD_SPELL
            && distance <= (p.direct ? p.direct->range : MISSILE_RANGE)
            && td_actor_line_of_effect(e,e->fighters,foe);
    if (!strcmp(p.action,"step")) return true;
    TdWeaponCheck weapon;
    TdError probe = {0};
    return td_player_weapon_check(state,e,!strcmp(p.action,"shoot"),false,&weapon,&probe)
        && weapon.eligible && distance <= weapon.range && td_actor_line_of_effect(e,e->fighters,foe);
}

/* A NULL destination leaves the local board and all adjacent reach. */
static bool leaving_reach(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                          const TdSquare *destination, bool disengage, TdError *error)
{
    int mover_seat = encounter->turn;
    TdFighter *mover = &encounter->fighters[mover_seat];
    for (int i = disengage ? -1 : first_seat_after(encounter, -1);
         i >= 0 && mover->active && (mover_seat || state->hp); i = first_seat_after(encounter, i)) {
        TdFighter *reactor = &encounter->fighters[i];
        if (!td_opposing_sides(encounter, i, mover_seat) || (!i && !state->hp)
            || reactor->npc.familiar_walk || !td_reaction_available(encounter, i)
            || td_fighter_range(reactor, mover) > MELEE_REACH
            || (destination && td_board_distance(reactor->x, reactor->y, destination->x, destination->y) <= MELEE_REACH)
            || !td_actor_visible(encounter, reactor, mover)) continue;

        TdWeaponCheck equipment = {0};
        if (!i && !td_player_weapon_check(state, encounter, false, false, &equipment, error)) return false;
        int strength = state->actor.ability[equipment.ability] / 2 - 5;
        int proficiency = equipment.proficiency + equipment.attack_bonus;
        int attack = i ? reactor->npc.attack : strength + proficiency;
        int sides = i ? reactor->npc.damage_sides : equipment.damage_sides;
        int modifier = i ? reactor->npc.damage_bonus : strength;
        int size_rider = i ? weapon_size_rider(state, &reactor->npc)
                           : sides ? weapon_size_rider(state, NULL) : 0;
        int ac = td_combatant_ac(state, encounter, mover_seat);
        TdMeleeResult result;
        reactor->reaction = false;
        const TdFormRule *form = td_beast_rule(reactor);
        TdDamageType type = form ? form->damage_type : i ? TD_BLUDGEONING : equipment.type;
        if (form) {
            if (!roll_form_bite(state, encounter, dice, form, i, mover_seat, false, &result, error)) return false;
        } else {
            TdEdge edge;
            if (!td_condition_attack_edge(state, encounter, dice, i, mover_seat, equipment.ability, false, !i && state->heavy_load, &edge, error)
                || !td_combat_attack_dice(state, encounter, i, dice,
                    attack, ac + td_board_cover(encounter, i, mover_seat),
                    i ? 1 : equipment.damage_count, sides, modifier + equipment.damage_bonus,
                    size_rider, &equipment, edge, false, &result, error)
                || (!i && !sneak_attack(state, encounter, dice, &equipment, mover_seat, edge, &result, error)))
                return false;
        }
        char tail[128] = "";
        if (result.hit) {
            if (mover_seat) {
                result.damage = strike_damage(state, encounter, dice, i, mover_seat, result.damage, type,
                              result.hit, result.critical, error);
                if (result.damage < 0) return false;
                if (!mover->active) snprintf(tail, sizeof tail, " The opponent falls before leaving reach.");
            } else if (!incoming_attack(state, encounter, dice, i, result.hit, &result.damage, type, result.critical, tail, sizeof tail, error)) {
                return false;
            }
            if (form && !form_bite_rider(state, encounter, dice, form, mover_seat, error)) return false;
        }
        size_t used = strlen(dice->reactions);
        if (result.hit) {
            snprintf(dice->reactions + used, sizeof dice->reactions - used,
                     " %s opportunity attack %shits (%d) for %d damage.%s",
                     i ? reactor->npc.name : "Your", result.critical ? "critically " : "", result.attack_total, result.damage, tail);
        } else {
            snprintf(dice->reactions + used, sizeof dice->reactions - used,
                     " %s opportunity attack misses (%d).",
                     i ? reactor->npc.name : "Your", result.attack_total);
        }
    }
    return true;
}

static bool follow_path(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                        const TdPath *path, bool disengage, bool careful, TdError *error)
{
    int mover_seat = encounter->turn;
    TdFighter *mover = &encounter->fighters[mover_seat];
    for (int step = 0; step < path->count && mover->active && state->hp; ++step) {
        int x = path->x[step], y = path->y[step];
        if (!leaving_reach(state,encounter,dice,&(TdSquare){x,y},disengage,error)) return false;
        td_load_refresh_combat(state, encounter, false);
        if (!mover->active || (!mover_seat && !state->hp)) break;
        TdWindArea wind = td_wind_area(state, encounter);
        int cost = td_movement_step_cost(encounter, &wind, mover_seat,
                                         (TdSquare){mover->x, mover->y}, (TdSquare){x, y});
        if (careful) cost *= 2;
        if (td_fighter_movement(encounter, mover_seat) < cost) break;
        mover->remaining -= cost;
        mover->landing = mover->flying && step + 1 == path->count;
        bool watching = dice->watching_steps && encounter->ready[0];
        bool seen = watching && ready_sees(encounter);
        bool close = watching && td_fighter_range(encounter->fighters,mover) <= MELEE_REACH;
        bool halted = false;
        if (!enter_square(state, encounter, dice, mover_seat, (TdSquare){x, y}, careful ? TD_ARRIVE_CAREFUL : TD_ARRIVE_STEP, NULL, &halted, error))
            return false;
        if (watching && ready_matches(state,encounter,"move",seen,close)) {
            encounter->pending = TD_AFTER_STEP;
            break;
        }
        if (halted || td_restrained(encounter, mover_seat)) break;
    }
    return true;
}

static int transformed_size(int size, TdConcentration effect)
{
    if (effect == TD_ENLARGED && size < 5) return size + 1;
    if (effect == TD_REDUCED && size > 0) return size - 1;
    return size;
}

static bool player_shove(TdCampaign *campaign, TdPlayState *state, TdEncounter *encounter,
                         TdPlayDice *dice, TdError *error)
{
    const TdFighter *player = &encounter->fighters[0];
    int target = td_opponent_target(state, encounter, dice->command->target, error);
    if (target < 0) return false;
    const TdFighter *victim = &encounter->fighters[target];
    TdTargetCheck target_check;
    TdTargetRef ref = {.kind = TD_TARGET_ACTOR, .actor = td_combatant_ref(state, encounter, target)};
    if (!td_target_check(NULL, state, encounter, td_combatant_ref(state, encounter, 0), ref,
            (TdTargetPolicy){.range_cells = MELEE_REACH, .require_line_of_effect = true},
            &target_check, error)) return false;
    if (!target_check.eligible)
        return td_fail(error, "A shove needs a reachable creature within 5 feet.");

    const TdFormRule *form = td_form_rule(player->form.kind);
    const TdFormRule *target_form = td_beast_rule(victim);
    int source_size = transformed_size(form ? form->size : state->load_size,
                                       td_size_effect(state, TD_PLAYER_ACTOR, state->actor.id));
    int target_size = transformed_size(target_form ? target_form->size : victim->npc.rat ? 1 : 2,
                                       td_size_effect(state, TD_NPC_ACTOR, victim->npc.id));
    if (target_size > source_size + 1) return td_fail(error, "That creature is too large to shove.");

    TdShoveResult *shove = &dice->shove;
    snprintf(shove->target, sizeof shove->target, "%s", victim->npc.id);
    shove->automatic = td_incapacitated(encounter, target);
    if (shove->automatic) {
        shove->won = true;
        snprintf(dice->result->message, sizeof dice->result->message, "You shove the incapacitated %s.", victim->npc.name);
    } else {
        TdEdge edge = td_fear_in_sight(encounter, 0) ? TD_DISADVANTAGE : TD_NORMAL;
        if (!form && !td_load_skill_edge(campaign, &state->actor, TD_STR, &edge, error)) return false;
        int mine = td_play_d20(dice, edge, error);
        if (!mine) return false;
        TdEdge defense_edge = td_fear_in_sight(encounter, target) || td_mark_check(state,encounter,target,TD_DEX) ? TD_DISADVANTAGE : TD_NORMAL;
        int theirs = td_play_d20(dice, defense_edge, error);
        if (!theirs) return false;
        shove->athletics = mine + (form ? form->saves[TD_STR] : td_skill_modifier(&state->actor, td_skill_find("athletics")));
        /* Dexterity is at least as high as Strength for the native NPC profiles. */
        shove->defense = theirs + td_fighter_check_modifier(state, encounter, target, TD_DEX);
        shove->won = shove->athletics > shove->defense;
        snprintf(dice->result->message, sizeof dice->result->message, "You %s %s (%d vs %d).",
                 shove->won ? "shove" : "fail to shove", victim->npc.name, shove->athletics, shove->defense);
    }
    return !shove->won || push_away(state, encounter, dice, target, (TdSquare){player->x, player->y}, 1, "shove", error);
}

static bool player_prop_attack(sqlite3 *db, TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                               const char *id, const TdTargetSpell *spell, TdError *error);

// The modifier opts into the first successful creature hit of this action.
// Validate the carried focus before rolling. Only strike_damage consumes it.
static bool request_wrath(const TdPlayState *state, const TdEncounter *encounter,
                          TdPlayDice *dice, const char **args, TdError *error)
{
    if (strncmp(*args, "wrath ", 6)) return true;
    bool carried;
    if (!td_vessel_carried(dice->action_db, state, &carried, error)) return false;
    if (!carried || encounter->turn || encounter->fighters[0].form.kind)
        return td_fail(error, "Genie's Wrath requires your carried vessel on your turn.");
    if (encounter->wrath_used || dice->request_wrath)
        return td_fail(error, "Genie's Wrath is limited to one hit on your turn.");
    *args += 6;
    if (!**args || !strncmp(*args, "prop:", 5)) return td_fail(error, "Name a creature for Genie's Wrath.");
    dice->request_wrath = true;
    return true;
}

static bool parse_square(const char *text, int *x, int *y);

static bool check_aim_point(const TdPlayState *state, const TdEncounter *encounter, int source,
                                 int range, TdSquare point, TdTargetCheck *check, TdError *error)
{
    TdTargetRef ref = {.kind = TD_TARGET_POINT, .x = point.x, .y = point.y};
    snprintf(ref.scene, sizeof ref.scene, "%s", state->location_id);
    return td_target_check(NULL, state, encounter, td_combatant_ref(state, encounter, source), ref,
        (TdTargetPolicy){.range_cells = range, .require_open_square = true,
            .require_line_of_effect = true}, check, error);
}

// Validate the point independently of occupancy. Only an opposing creature
// can intercept a weapon guess under the existing combat side policy.
static bool guessed_opponent(const TdPlayState *state, const TdEncounter *e, TdPlayDice *dice,
                             int range, int *seat, TdError *error)
{
    int source = e->turn;
    TdTargetCheck check;
    if (e->fighters[source].form.kind)
        return td_fail(error, "Transformed attacks require a creature target.");
    if (!check_aim_point(state, e, source, range, dice->guess, &check, error)) return false;
    if (!check.eligible || !check.facts.distance_cells)
        return td_fail(error, "Choose a reachable square in weapon range with a clear path.");
    *seat = -1;
    for (int i = 0; i < e->count; ++i) {
        const TdFighter *f = &e->fighters[i];
        if (f->active && f->x == dice->guess.x && f->y == dice->guess.y && td_opposing_sides(e, source, i)) {
            *seat = i;
            break;
        }
    }
    return true;
}

// There is no defender to supply AC, grant advantage, or receive damage.
// Even a natural 20 misses. Consume attacker-side effects and the blind roll.
static bool miss_square(TdPlayState *state, TdEncounter *e, TdPlayDice *dice, TdError *error)
{
    TdEdge edge;
    TdMeleeResult ignored;
    if (!td_noncreature_attack_edge(state, e, dice, e->turn, true, &edge, error)
        || !td_combat_attack_roll(state, e, e->turn, dice, 0, 0, edge, 20, false, &ignored, error)) return false;
    td_reveal(e, e->turn);
    snprintf(dice->result->message, sizeof dice->result->message, "Attack misses.");
    return true;
}

static bool player_weapon(sqlite3 *db, TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                           bool ranged, bool offhand, TdError *error)
{
    const char *target_id = dice->command->target;
    if (!request_wrath(state, encounter, dice, &target_id, error)) return false;
    TdWeaponCheck equipment;
    if (!td_hand_weapon_check(state, encounter, offhand, ranged, !strncmp(target_id, "prop:", 5),
                                &equipment, error)) return false;
    if (equipment.rejection == TD_WEAPON_MISSING_BOW)
        return td_fail(error, "You need a ready bow.");
    if (equipment.rejection == TD_WEAPON_FORM_BLOCKED)
        return td_fail(error, "This form can bite a creature and cannot use carried weapons.");
    const TdFormRule *form = td_form_rule(encounter->fighters[0].form.kind);
    if (!ranged && !strncmp(target_id, "prop:", 5))
        return player_prop_attack(db, state, encounter, dice, target_id + 5, NULL, error);
    const char *named = "";
    char opponent[TARGET_REF_MAX + 1];
    const char *bar = ranged ? strchr(target_id, '|') : NULL;
    if (bar) {
        size_t length = (size_t)(bar - target_id);
        while (length && target_id[length - 1] == ' ') --length;
        named = bar + 1 + strspn(bar + 1, " ");
        if (length > TARGET_REF_MAX || !named[0] || strchr(named, '|')) {
            return td_fail(error, "Use shoot NPC_ID|ARROW_NAME to name your ammunition.");
        }
        snprintf(opponent, sizeof opponent, "%.*s", (int)length, target_id);
        target_id = opponent;
    }
    const TdFighter *player = &encounter->fighters[0];
    int weapon_range = equipment.range;
    int seat;
    bool guess = strchr(target_id, ',') != NULL;
    if (guess) {
        if (!parse_square(target_id, &dice->guess.x, &dice->guess.y))
            return td_fail(error, "Use X,Y for a guessed weapon target.");
        if (!guessed_opponent(state, encounter, dice, weapon_range, &seat, error)) return false;
    } else {
        seat = *target_id ? td_explicit_combat_target(state, encounter, target_id) : -1;
        if (seat < 0) seat = td_opponent_target(state, encounter, target_id, error);
        if (seat < 0) return false;
        TdTargetCheck target_check;
        TdTargetRef ref = {.kind = TD_TARGET_ACTOR, .actor = td_combatant_ref(state, encounter, seat)};
        if (!td_target_check(db, state, encounter, td_combatant_ref(state, encounter, 0), ref,
                (TdTargetPolicy){.range_cells = weapon_range, .require_opposing = true,
                    .require_line_of_effect = true}, &target_check, error)) return false;
        if (target_check.rejection == TD_TARGET_REJECT_SAME_SIDE)
            return td_fail(error, "That combatant is on your side.");
        if (target_check.rejection == TD_TARGET_REJECT_OUT_OF_RANGE) {
            return td_fail(error, ranged ? "That opponent is beyond bow range." : "That opponent is beyond melee reach.");
        }
        if (target_check.rejection == TD_TARGET_REJECT_NO_LINE_OF_EFFECT)
            return td_fail(error, "A wall blocks line of sight to that opponent.");
        if (!target_check.eligible) return td_fail(error, "That combatant is not a legal target.");
        if (form) return form_melee(state, encounter, dice, form, seat, error);
    }
    TdInventoryItem arrow;
    int bonus = 0;
    bool tracking = false;
    if (ranged && !td_ammo_tracking(db, &tracking, error)) return false;
    if ((tracking || named[0]) && !td_ammo_select_arrow(db, named, &arrow, &bonus, error)) return false;
    dice->guess_ammo_spent = guess && tracking;
    if (seat < 0)
        return miss_square(state, encounter, dice, error)
            && (!tracking || td_ammo_spend(db, &arrow, bonus, false, error));
    TdFighter *target = &encounter->fighters[seat];
    bool disadvantage = state->heavy_load;
    for (int i = 1; ranged && !disadvantage && i < encounter->count; ++i) {
        const TdFighter *enemy = &encounter->fighters[i];
        if (enemy->active && td_opposing_sides(encounter, 0, i) && !td_incapacitated(encounter, i)
            && td_fighter_range(player, enemy) <= MELEE_REACH
            && td_actor_visible(encounter, enemy, player)) {
            disadvantage = true;
            break;
        }
    }
    TdMeleeResult attack;
    int modifier = state->actor.ability[equipment.ability] / 2 - 5;
    int proficiency = equipment.proficiency + equipment.attack_bonus;
    int cover = td_board_cover(encounter, 0, seat);
    int ac = td_combatant_ac(state, encounter, seat) + cover;
    int sides = equipment.damage_sides;
    int size_rider = sides ? weapon_size_rider(state, NULL) : 0;
    bool paralyzed = td_paralyzed(encounter, seat);
    TdEdge edge;
    if (!td_condition_attack_edge(state, encounter, dice, 0, seat, equipment.ability,
                                  paralyzed, disadvantage, &edge, error)
        || !td_combat_attack_dice(state, encounter, 0, dice,
            modifier + proficiency + bonus, ac, equipment.damage_count, sides,
            modifier + bonus + equipment.damage_bonus, size_rider, &equipment,
            edge, paralyzed && td_fighter_range(player, target) <= MELEE_REACH,
            &attack, error)) return false;
    if (!sneak_attack(state, encounter, dice, &equipment, seat, edge, &attack, error)) return false;
    if (tracking && !td_ammo_spend(db, &arrow, bonus, attack.hit, error)) return false;
    if (guess && !attack.hit) {
        snprintf(dice->result->message, sizeof dice->result->message, "Attack misses.");
        return true;
    }
    dice->guess_hit = guess && attack.hit;
    int raw_damage = attack.damage;
    attack.damage = strike_damage(state, encounter, dice, 0, seat, attack.damage, equipment.type,
                                  attack.hit, attack.critical, error);
    if (attack.damage < 0) return false;
    if (!ranged && !offhand) record_melee(state, encounter, dice, 0, seat, &attack);
    const char *weapon = equipment.weapon;
    TdWeaponAttackReceipt *receipt = offhand ? &dice->offhand_attack : &dice->weapon_attack;
    *receipt = (TdWeaponAttackReceipt){
        .source = td_combatant_ref(state, encounter, 0), .target = td_combatant_ref(state, encounter, seat),
        .weapon = weapon, .damage_type = td_damage_type_name(equipment.type),
        .ammo_kind = ranged && (tracking || named[0]) ? "arrows" : NULL,
        .attack_total = attack.attack_total, .target_ac = ac, .cover = cover,
        .raw_damage = raw_damage, .damage = attack.damage, .ammo_bonus = bonus,
        .ranged = ranged, .hit = attack.hit, .critical = attack.critical, .ammo_spent = tracking,
    };
    const char *cover_note = cover == 2 ? " Half cover gives +2 AC."
        : cover == 5 ? " Three-quarters cover gives +5 AC." : "";
    size_t offset = offhand ? strlen(dice->result->message) : 0;
    char *message = dice->result->message + offset;
    size_t room = sizeof dice->result->message - offset;
    const char *prefix = offhand ? " Off hand: " : "";
    int written;
    if (attack.hit) {
        const char *down = target->active ? "" : target->npc.rat ? " The rat is defeated." : " The NPC dies.";
        written = snprintf(message, room, "%s%s attack %d %s for %d damage.%s%s",
                           prefix, weapon, attack.attack_total, attack.critical ? "critically hits" : "hits",
                           attack.damage, down, cover_note);
    } else {
        written = snprintf(message, room, "%s%s attack %d misses.%s", prefix, weapon, attack.attack_total, cover_note);
    }
    if (written < 0 || (size_t)written >= room) return td_fail(error, "The attack message is too long.");
    if (tracking) {
        size_t used = strlen(dice->result->message);
        snprintf(dice->result->message + used, sizeof dice->result->message - used,
                 " Used one from %s. %d left in that stack.", arrow.name, arrow.quantity - 1);
    }
    return true;
}

static bool npc_melee(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int target, TdError *error)
{
    dice->npc_striking = true;
    int source = encounter->turn;
    const TdFighter *fighter = &encounter->fighters[source], *victim = &encounter->fighters[target];
    const TdNpc *npc = &fighter->npc;
    if (td_fighter_range(fighter, victim) > MELEE_REACH) {
        return td_fail(error, "The opponent is beyond melee reach.");
    }
    if (!td_actor_line_of_effect(encounter, fighter, victim)) {
        return td_fail(error, "A wall blocks line of effect to the target.");
    }
    const TdFormRule *form = td_beast_rule(fighter);
    if (form) return form_melee(state, encounter, dice, form, target, error);
    TdMeleeResult attack;
    int cover = td_board_cover(encounter, source, target);
    int ac = td_combatant_ac(state, encounter, target);
    bool vulnerable = (!target && !state->hp) || td_paralyzed(encounter, target);
    TdEdge edge;
    if (!td_condition_attack_edge(state, encounter, dice, source, target, TD_STR, vulnerable, false, &edge, error)
        || !td_combat_attack_dice(state, encounter, source, dice,
            npc->attack, ac + cover, 1, npc->damage_sides, npc->damage_bonus,
            weapon_size_rider(state, npc), NULL, edge, vulnerable, &attack, error)) return false;
    char tail[128] = "";
    if (target) {
        attack.damage = damage_npc(state, encounter, dice, target, attack.damage, TD_BLUDGEONING, error);
        if (attack.damage < 0) return false;
    } else if (!incoming_attack(state, encounter, dice, source, attack.hit, &attack.damage, TD_BLUDGEONING,
                              attack.critical, tail, sizeof tail, error)) return false;
    record_melee(state, encounter, dice, source, target, &attack);
    const char *label = npc->rat ? "Rat bite" : npc->name;
    if (target) {
        if (attack.hit)
            snprintf(dice->result->message, sizeof dice->result->message, "%s %shits %s for %d damage.",
                     label, attack.critical ? "critically " : "", victim->npc.name, attack.damage);
        else
            snprintf(dice->result->message, sizeof dice->result->message, "%s misses %s (%d).",
                     label, victim->npc.name, attack.attack_total);
        return true;
    }
    if (attack.hit) {
        snprintf(dice->result->message, sizeof dice->result->message, "%s %d %s for %d damage.%s",
                 label, attack.attack_total, attack.critical ? "critically hits" : "hits", attack.damage, tail);
    } else {
        snprintf(dice->result->message, sizeof dice->result->message, "%s %d misses.", label, attack.attack_total);
    }
    return true;
}

static bool confused_melee(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                           int source, int target, TdError *error)
{
    TdFighter *attacker = &encounter->fighters[source];
    TdFighter *victim = &encounter->fighters[target];
    const TdFormRule *form = td_beast_rule(attacker);
    if (form) return form_melee(state, encounter, dice, form, target, error);
    TdWeaponCheck equipment = {0};
    if (!source && !td_player_weapon_check(state, encounter, false, false, &equipment, error)) return false;
    int strength = source ? attacker->npc.attack : state->actor.ability[equipment.ability] / 2 - 5;
    int proficiency = equipment.proficiency + equipment.attack_bonus;
    int sides = source ? attacker->npc.damage_sides : equipment.damage_sides;
    int bonus = source ? attacker->npc.damage_bonus : strength;
    int ac = td_combatant_ac(state, encounter, target) + td_board_cover(encounter, source, target);
    TdEdge edge;
    TdMeleeResult attack;
    if (!td_condition_attack_edge(state, encounter, dice, source, target, equipment.ability,
                                  td_paralyzed(encounter, target), !source && state->heavy_load, &edge, error)
        || !td_combat_attack_dice(state, encounter, source, dice,
            strength + proficiency, ac, source ? 1 : equipment.damage_count, sides, bonus + equipment.damage_bonus,
            source ? weapon_size_rider(state, &attacker->npc)
                   : sides ? weapon_size_rider(state, NULL) : 0,
            &equipment, edge, td_paralyzed(encounter, target), &attack, error)
        || (!source && !sneak_attack(state, encounter, dice, &equipment, target, edge, &attack, error)))
        return false;
    char note[128] = "";
    if (target) {
        attack.damage = strike_damage(state, encounter, dice, source, target, attack.damage, equipment.type,
                                  attack.hit, attack.critical, error);
        if (attack.damage < 0) return false;
    } else if (!incoming_attack(state, encounter, dice, source, attack.hit, &attack.damage, TD_BLUDGEONING,
                              attack.critical, note, sizeof note, error)) return false;
    record_melee(state, encounter, dice, source, target, &attack);
    const char *attacker_name = source ? attacker->npc.name : state->actor.name;
    const char *target_name = target ? victim->npc.name : state->actor.name;
    size_t used = strlen(dice->reactions);
    snprintf(dice->reactions + used, sizeof dice->reactions - used,
             " Mindfire forces %s to %s %s (%d for %d damage).%s", attacker_name,
             attack.hit ? "strike" : "miss", target_name, attack.attack_total,
             attack.hit ? attack.damage : 0, note);
    return true;
}

static bool mindfire_at_turn_start(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error)
{
    int seat = encounter->turn;
    if (!encounter->fighters[seat].active
        || td_contagion_turn_effect(td_contagion_disease(encounter, seat)) != TD_RULE_DISEASE_TURN_CONFUSION)
        return true;
    int behavior = td_play_die(dice, 10, error);
    if (!behavior) return false;
    const char *name = seat ? encounter->fighters[seat].npc.name : state->actor.name;
    size_t used = strlen(dice->reactions);
    snprintf(dice->reactions + used, sizeof dice->reactions - used,
             " %s rolls %d on Mindfire's Confusion table.", name, behavior);
    if (behavior == 1) {
        static const int dx[] = {0,1,1,1,0,-1,-1,-1};
        static const int dy[] = {-1,-1,0,1,1,1,0,-1};
        int direction = td_play_die(dice, 8, error);
        if (!direction) return false;
        TdFighter *fighter = &encounter->fighters[seat];
        int max_steps = td_fighter_movement(encounter, seat);
        bool blocked = false;
        for (int step = 0; step < max_steps && !blocked && fighter->active && state->hp; ++step) {
            int x = fighter->x + dx[direction - 1], y = fighter->y + dy[direction - 1];
            TdPath path;
            TdError probe = {0};
            if (!td_board_step(state, encounter, seat, x, y, false, &path, &probe)
                || path.count != 1 || path.x[0] != x || path.y[0] != y) break;
            int before = fighter->remaining;
            if (!follow_path(state, encounter, dice, &path, false, false, error)) return false;
            if (fighter->remaining == before || fighter->x != x || fighter->y != y) break;
        }
        encounter->action_spent = true;
        encounter->fighters[seat].movement_halted = true;
        return true;
    }
    if (behavior >= 2 && behavior <= 6) {
        encounter->action_spent = true;
        encounter->fighters[seat].movement_halted = true;
        encounter->fighters[seat].remaining = 0;
        return true;
    }
    if (behavior == 7 || behavior == 8) {
        int nearby[TD_FIGHTERS_MAX];
        int count = 0;
        const TdFighter *attacker = &encounter->fighters[seat];
        for (int i = 0; i < encounter->count; ++i) {
            const TdFighter *target = &encounter->fighters[i];
            if (i != seat && target->active && td_fighter_range(attacker, target) <= MELEE_REACH
                && td_actor_line_of_effect(encounter, attacker, target)) nearby[count++] = i;
        }
        encounter->action_spent = true;
        encounter->fighters[seat].movement_halted = true;
        if (!count) return true;
        int choice = td_play_die(dice, count, error);
        if (!choice) return false;
        return confused_melee(state, encounter, dice, seat, nearby[choice - 1], error);
    }
    return true;
}

static int missile_damage(TdPlayDice *dice, int level, TdError *error)
{
    int darts = level + 2;
    int total = darts;
    for (int i = 0; i < darts; ++i) {
        int face = td_play_die(dice, 4, error);
        if (!face) return 0;
        total += face;
    }
    return total;
}

static bool cast_area_spell(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                            const TdAreaSpell *spell, int level, TdSquare aim, TdError *error);

static bool cast_area_request(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                              const TdAreaSpell *spell, const char *request, TdError *error)
{
    const char *args = request + strlen(spell->slug);
    int level = spell->level;
    if (*args == '@' && args[1] >= '1' && args[1] <= '9') {
        level = args[1] - '0';
        args += 2;
    }
    TdSquare aim;
    if (*args != ' ' || !parse_square(args + 1, &aim.x, &aim.y) || level < spell->level)
        return td_fail(error, "Use %s X,Y or %s@LEVEL X,Y with a supported slot.", spell->slug, spell->slug);
    return cast_area_spell(state, encounter, dice, spell, level, aim, error);
}

static bool spell_square(const TdEncounter *encounter, int x, int y)
{
    return x >= 1 && x <= TD_BOARD_WIDTH && y >= 1 && y <= TD_BOARD_HEIGHT
        && encounter->terrain[y - 1][x - 1] == TD_OPEN;
}

static bool area_point(const TdEncounter *encounter, const TdFighter *caster, int range,
                       TdSquare point)
{
    return spell_square(encounter, point.x, point.y)
        && td_board_distance(caster->x, caster->y, point.x, point.y) <= range
        && td_board_line_of_effect(encounter, caster->x, caster->y, point.x, point.y);
}

static void reject_spell_point(const TdPlayState *state, TdSquare point, TdTargetRejection rejection,
                               TdError *error)
{
    TdTargetRef ref = {.kind = TD_TARGET_POINT, .x = point.x, .y = point.y};
    snprintf(ref.scene, sizeof ref.scene, "%s", state->location_id);
    td_error_set_target_candidate(error, &ref, rejection);
}

static bool parse_wall(const TdEncounter *encounter, const TdFighter *caster, const TdZoneRule *rule,
                       const char *request, TdAreaEffect *area, TdError *error)
{
    int used = 0;
    if (sscanf(request, "%2d,%2d %2d,%2d%n", &area->x, &area->y, &area->end_x, &area->end_y, &used) != 4
        || !area_point(encounter, caster, rule->range, (TdSquare){area->x, area->y})
        || area->end_x < 1 || area->end_x > TD_BOARD_WIDTH || area->end_y < 1 || area->end_y > TD_BOARD_HEIGHT)
        return td_fail(error, "Use %s X,Y END_X,END_Y with an open start in range and line of effect.", rule->slug);
    int length = td_board_distance(area->x, area->y, area->end_x, area->end_y) + 1;
    if (length < 2 || length > rule->wall_length)
        return td_fail(error, "The wall must span between 2 and %d squares.", rule->wall_length);
    const char *args = request + used;
    args += strspn(args, " ");
    if (!rule->hot_depth) return !*args || td_fail(error, "This wall takes two end squares.");
    TdSquare facing = {caster->x, caster->y};
    if (*args && (!parse_square(args, &facing.x, &facing.y)
        || facing.x < 1 || facing.x > TD_BOARD_WIDTH || facing.y < 1 || facing.y > TD_BOARD_HEIGHT))
        return td_fail(error, "Choose an on-board square to mark the burning side.");
    int side = (area->end_x - area->x) * (facing.y - area->y)
             - (area->end_y - area->y) * (facing.x - area->x);
    if (*args && !side) return td_fail(error, "The burning side needs a square off the wall's line.");
    area->hot_side = *args ? (side > 0 ? 1 : -1) : (side > 0 ? -1 : 1);
    return true;
}

/* A low-level counter is automatic. Higher-level spells need an Intelligence check. */
static int counterspell(TdEncounter *encounter, TdPlayDice *dice, const char *name, int level, TdError *error)
{
    /* Counterspell responds to casting, never to releasing stored energy. */
    if (dice->unseen_cast || dice->releasing_spell) return 0;
    const TdFighter *player = &encounter->fighters[0];
    for (int i = first_seat_after(encounter, -1); i >= 0; i = first_seat_after(encounter, i)) {
        TdFighter *enemy = &encounter->fighters[i];
        if (!td_opposing_sides(encounter, 0, i) || !enemy->npc.caster || enemy->form.kind || !td_reaction_available(encounter, i) || !enemy->npc.spell_slots[2]
            || td_fighter_range(player, enemy) > COUNTER_RANGE || !td_actor_visible(encounter, enemy, player)) continue;
        --enemy->npc.spell_slots[2];
        enemy->reaction = false;
        if (level > 3) {
            int face = td_play_d20(dice, td_fear_in_sight(encounter, i) ? TD_DISADVANTAGE : TD_NORMAL, error);
            if (!face) return -1;
            if (face + 5 < 10 + level) {
                size_t used = strlen(dice->reactions);
                snprintf(dice->reactions + used, sizeof dice->reactions - used, " %s fails to counter %s (%d vs DC %d).",
                         enemy->npc.name, name, face + 5, 10 + level);
                continue;
            }
        }
        dice->countered = true;
        if (dice->area_cast.spell) {
            snprintf(dice->area_cast.countered_by, sizeof dice->area_cast.countered_by, "%s", enemy->npc.id);
        }
        if (dice->direct_save.spell) {
            snprintf(dice->direct_save.countered_by, sizeof dice->direct_save.countered_by, "%s", enemy->npc.id);
        }
        if (dice->spell_attacks.spell) {
            snprintf(dice->spell_attacks.countered_by, sizeof dice->spell_attacks.countered_by, "%s", enemy->npc.id);
        }
        snprintf(dice->result->message, sizeof dice->result->message,
                 "%s uses Counterspell and spends a third-level slot. Your %s is stopped.", enemy->npc.name, name);
        return 1;
    }
    return 0;
}

static bool rule_check_counterspell(TdRuleFrame *frame, TdError *error)
{
    if (frame->source) return true;
    int stopped = counterspell(frame->encounter, frame->dice, frame->name, frame->level, error);
    frame->stopped = stopped > 0;
    return stopped >= 0;
}

static bool rule_spend_slot(TdRuleFrame *frame, TdError *error)
{
    if (!frame->source && frame->dice->releasing_spell) return true;
    if (frame->level < 1 || frame->level > TD_SPELL_LEVELS)
        return td_fail(error, "The compiled rule needs a valid spell slot level.");
    int *slots = frame->source ? frame->encounter->fighters[frame->source].npc.spell_slots
        : frame->state->spell_slots;
    if (!slots[frame->level - 1])
        return td_fail(error, "%s no %s-level spell slots left.",
                       frame->source ? "The opponent has" : "You have", slot_names[frame->level - 1]);
    --slots[frame->level - 1];
    return rule_check_counterspell(frame, error);
}

static bool rule_area_spend_slot(TdRuleFrame *frame, TdError *error)
{
    if (frame->level < 1 || frame->level > TD_SPELL_LEVELS)
        return td_fail(error, "The compiled area rule needs a valid spell slot level.");
    int *slots = frame->source ? frame->encounter->fighters[frame->source].npc.spell_slots
        : frame->state->spell_slots;
    if (!slots[frame->level - 1])
        return td_fail(error, "%s no %s-level spell slots left.",
                       frame->source ? "The opponent has" : "You have", slot_names[frame->level - 1]);
    --slots[frame->level - 1];
    return true;
}

static bool cast_zone(sqlite3 *db, TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                       const TdZoneRule *spell, const char *request, TdError *error)
{
    const char *name = spell->kind == TD_GREASE_AREA ? "Grease" : td_concentration_name((TdConcentration)spell->kind);
    if (!encounter->count) return td_fail(error, "%s needs an active encounter.", name);
    int source = encounter->turn;
    TdFighter *caster = &encounter->fighters[source];
    if (!source && !td_player_spell_preparation(db, state, request, error)) return false;
    if (source && !caster->npc.caster) return td_fail(error, "That spell is unavailable to this opponent.");
    if (caster->bonus == TD_BONUS_SPELL)
        return td_fail(error, "You cannot cast a leveled spell after your bonus-action spell.");

    const char *args = request + strlen(spell->slug);
    int level = spell->min_level;
    if (*args == '@') {
        if (args[1] < '0' + level || args[1] > '9' || args[2] != ' ')
            return td_fail(error, "Use a supported slot level for %s.", name);
        level = args[1] - '0';
        args += 2;
    }
    TdAreaEffect area = {.kind = spell->kind, .level = level,
                         .dc = source ? ARCHMAGE_SPELL_DC : td_player_spell_dc(state, TD_INT)};
    if (spell->wall_length) {
        if (!parse_wall(encounter, caster, spell, args, &area, error)) return false;
    } else if (*args != ' ' || !parse_square(args + 1, &area.x, &area.y)) {
        return td_fail(error, "%s needs an open square in range and line of effect. Use %s X,Y.", name, spell->slug);
    } else {
        TdTargetCheck aim;
        if (!check_aim_point(state, encounter, encounter->turn, spell->range,
                                  (TdSquare){area.x, area.y}, &aim, error)) return false;
        if (!aim.eligible)
            return td_fail(error, "%s needs an open square in range and line of effect. Use %s X,Y.", name, spell->slug);
    }
    const TdRuleProgram *rule = td_rule_find(TD_RULE_AREA_SPELL, spell->slug);
    if (rule) {
        if (state->seconds > INT32_MAX - rule->duration)
            return td_fail(error, "The playtest clock reached its limit.");
        area.expires = state->seconds + rule->duration;
        TdRuleFrame frame = {.state = state, .encounter = encounter, .dice = dice, .source = source,
                             .target = -1, .name = name, .level = level, .area = area, .spend_slot = rule_spend_slot};
        snprintf(dice->result->message, sizeof dice->result->message, "%s %s %s around %d,%d.",
                 source ? caster->npc.name : "You", source ? "casts" : "cast", name, area.x, area.y);
        return td_rule_execute(rule, &frame, error);
    }
    int *slots = source ? caster->npc.spell_slots : state->spell_slots;
    if (!slots[level - 1])
        return td_fail(error, "%s no %s-level spell slots left.",
                       source ? "The opponent has" : "You have", slot_names[level - 1]);
    if (state->seconds > INT32_MAX - spell->duration) return td_fail(error, "The playtest clock reached its limit.");
    --slots[level - 1];
    if (!spell->independent
        && !td_condition_end_source(state, encounter, dice, source, "concentration-ended", error)) return false;
    if (!source) {
        if (!spell->independent && !end_player_concentration(state, encounter, dice, error)) return false;
        int stopped = counterspell(encounter, dice, name, level, error);
        if (stopped) return stopped > 0;
    }
    area.expires = state->seconds + spell->duration;
    const TdRuleProgram *trigger_rule = td_rule_find(TD_RULE_AREA_TRIGGER_SPELL, spell->slug);
    if (trigger_rule) td_area_rule_snapshot_capture(&area, trigger_rule);
    if (!source && area.kind == TD_INSECT_PLAGUE) strcpy(area.origin.id, dice->command->id);
    snprintf(dice->result->message, sizeof dice->result->message, "%s %s %s around %d,%d.",
             source ? caster->npc.name : "You", source ? "casts" : "cast", name, area.x, area.y);
    return td_area_place(state, encounter, dice, source, area, error);
}

typedef struct {
    const char *action, *name;
    int kind, dc;
    const char *aliases[5];
} TdGroundGear;

static const TdGroundGear bearings = {
    "spread-bearings", "ball bearings", TD_BEARINGS_AREA, 10,
    {"Ball Bearings (bag of 1000)", "Ball Bearings (bag of 1,000)", "Ball Bearings",
     "Bag of 1000 Ball Bearings", "Bag of 1,000 Ball Bearings"},
};

static const TdGroundGear caltrops = {
    "spread-caltrops", "caltrops", TD_CALTROPS_AREA, 15,
    {"Caltrops (bag of 20)", "Caltrops", "Bag of Caltrops", "Bag of 20 Caltrops"},
};

static bool spread_ground_gear(TdCampaign *campaign, TdPlayState *state, TdEncounter *encounter,
                               TdPlayDice *dice, const char *request, const TdGroundGear *gear, TdError *error)
{
    TdSquare aim;
    if (!parse_square(request, &aim.x, &aim.y))
        return td_fail(error, "Use %s X,Y on an open square within 5 feet.", gear->action);
    TdTargetCheck aim_check;
    if (!check_aim_point(state, encounter, 0, 1, aim, &aim_check, error)) return false;
    if (!aim_check.eligible)
        return td_fail(error, "Use %s X,Y on an open square within 5 feet.", gear->action);
    sqlite3_stmt *row = NULL;
    const char *sql = "SELECT " TD_INVENTORY_COLUMNS " FROM inventory WHERE unidentified=0"
        " AND coalesce(nullif(catalog_name,''),name) COLLATE NOCASE IN (?1,?2,?3,?4,?5) ORDER BY id LIMIT 1";
    if (!td_prepare(campaign->db, &row, sql, error)) return false;
    for (size_t i = 0; i < sizeof gear->aliases / sizeof gear->aliases[0]; ++i) {
        if (gear->aliases[i]) td_bind_text(row, (int)i + 1, gear->aliases[i]);
    }
    int status = sqlite3_step(row);
    TdInventoryItem item;
    if (status == SQLITE_ROW) td_inventory_read_row(row, &item);
    sqlite3_finalize(row);
    if (status == SQLITE_DONE) return td_fail(error, "You need an identified bag of %s.", gear->name);
    if (status != SQLITE_ROW) return td_fail(error, "Could not read the bag of %s.", gear->name);
    if (!td_inventory_take_row(campaign->db, &item, 1, error)
        || !td_load_read(campaign, state, &state->combat_load, &state->load_size, NULL, NULL, error)) return false;
    td_load_refresh_combat(state, encounter, false);
    snprintf(dice->result->message, sizeof dice->result->message,
             "You spread one bag of %s at %d,%d.", gear->name, aim.x, aim.y);
    TdAreaEffect area = {.kind = gear->kind, .x = aim.x, .y = aim.y, .dc = gear->dc};
    return td_area_place(state, encounter, dice, 0, area, error);
}

static bool use_area_item(TdCampaign *campaign, TdPlayState *state, TdEncounter *encounter,
                          TdPlayDice *dice, TdError *error)
{
    const char *request = dice->command->target;
    char id[32];
    size_t length = strcspn(request, " ");
    if (!length || length >= sizeof id || !request[length])
        return td_fail(error, "Use use-item RULE-ID X,Y.");
    memcpy(id, request, length);
    id[length] = '\0';
    const TdRuleProgram *rule = td_rule_find(TD_RULE_AREA_ITEM, id);
    if (!rule) return td_fail(error, "Unknown usable item rule '%s'.", id);
    TdSquare aim;
    if (!parse_square(request + length + 1, &aim.x, &aim.y))
        return td_fail(error, "Choose an open square within %d feet and line of effect.", rule->range * 5);
    TdTargetCheck aim_check;
    if (!check_aim_point(state, encounter, 0, rule->range, aim, &aim_check, error)) return false;
    if (!aim_check.eligible)
        return td_fail(error, "Choose an open square within %d feet and line of effect.", rule->range * 5);
    if (state->seconds > INT32_MAX - rule->duration)
        return td_fail(error, "The playtest clock reached its limit.");

    sqlite3_stmt *row = NULL;
    const char *sql = "SELECT " TD_INVENTORY_COLUMNS " FROM inventory WHERE unidentified=0"
        " AND coalesce(nullif(catalog_name,''),name) COLLATE NOCASE=?1 ORDER BY id LIMIT 1";
    if (!td_prepare(campaign->db, &row, sql, error)) return false;
    td_bind_text(row, 1, rule->item);
    int status = sqlite3_step(row);
    TdInventoryItem item;
    if (status == SQLITE_ROW) td_inventory_read_row(row, &item);
    sqlite3_finalize(row);
    if (status == SQLITE_DONE) return td_fail(error, "You need an identified %s.", rule->item);
    if (status != SQLITE_ROW) return td_fail(error, "Could not read the item.");
    TdRuleFrame frame = {
        .campaign = campaign, .state = state, .encounter = encounter, .dice = dice, .target = -1, .item = &item,
        .count = rule->pool.count, .sides = rule->pool.sides, .bonus = rule->pool.bonus,
        .area = {.x = aim.x, .y = aim.y, .dc = rule->dc,
                 .expires = state->seconds + rule->duration},
    };
    if (!td_rule_execute(rule, &frame, error)) return false;
    TdHealingResult *healing = &dice->healing;
    char *message = dice->result->message;
    size_t capacity = sizeof dice->result->message;
    size_t before_heal = frame.reactions_before_heal;
    int written = snprintf(message, capacity, "You use %s at %d,%d.%.*s", item.name, aim.x, aim.y,
                           (int)before_heal, dice->reactions);
    if (written < 0 || (size_t)written >= capacity)
        return td_fail(error, "Could not fit the item use in the journal.");
    if (rule->pool.count) {
        healing->item = rule->item;
        healing->item_remaining = item.quantity - 1;
        healing->caster.kind = healing->target.kind = TD_PLAYER_ACTOR;
        snprintf(healing->caster.id, sizeof healing->caster.id, "%s", state->actor.id);
        healing->target = healing->caster;
        size_t available = capacity - (size_t)written;
        int added = healing->blocked
            ? snprintf(message + written, available, " Chill Touch prevents the healing.")
            : snprintf(message + written, available, " You regain %d HP.", healing->restored);
        if (added < 0 || (size_t)added >= available)
            return td_fail(error, "Could not fit the healing result in the journal.");
        memmove(dice->reactions, dice->reactions + before_heal, strlen(dice->reactions + before_heal) + 1);
    }
    return true;
}

static bool cast_moonbeam(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, const char *point,
                          int level, TdError *error)
{
    int *slots = level == 3 ? &state->spell_slots[2] : &state->spell_slots[1];
    if (!*slots) return td_fail(error, "You have no %s-level spell slots left.", level == 3 ? "third" : "second");
    int x, y;
    bool parsed = parse_square(point, &x, &y);
    TdTargetCheck point_check;
    TdTargetRef ref = {.kind = TD_TARGET_POINT, .x = parsed ? x : 0, .y = parsed ? y : 0};
    snprintf(ref.scene, sizeof ref.scene, "%s", state->location_id);
    if (parsed && !td_target_check(NULL, state, encounter, td_combatant_ref(state, encounter, 0), ref,
            (TdTargetPolicy){.range_cells = MOONBEAM_RANGE, .require_open_square = true,
                .require_line_of_effect = true}, &point_check, error)) return false;
    if (!parsed || !point_check.eligible)
        return td_fail(error, "Moonbeam needs an open square in range and line of effect. Use cast moonbeam X,Y.");
    const TdRuleProgram *area_rule = td_rule_find(TD_RULE_AREA_TRIGGER_SPELL, "moonbeam");
    if (!area_rule) return td_fail(error, "The Moonbeam exposure rule is unavailable.");
    --*slots;
    /* Beginning a second concentration spell ends the previous effect. */
    if (!end_player_concentration(state, encounter, dice, error)) return false;
    if (counterspell(encounter, dice, "Moonbeam", level, error) > 0) return true;
    state->concentration = TD_MOONBEAM;
    state->concentration_until = state->seconds + 60;
    state->zone = (TdZone){.x = x, .y = y, .level = level,
        .save_success_numerator = area_rule->save_success_numerator,
        .save_success_denominator = area_rule->save_success_denominator,
        .roll_pool_guard = TD_RULE_IF_ALWAYS};
    for (size_t i = 0; i < area_rule->step_count; ++i)
        if (area_rule->steps[i].op == TD_RULE_ROLL_POOL)
            state->zone.roll_pool_guard = area_rule->steps[i].guard;
    snprintf(state->zone.location, sizeof state->zone.location, "%s", state->location_id);
    strcpy(state->zone.origin.id, dice->command->id);
    encounter->zone_entries = 0;
    snprintf(dice->result->message, sizeof dice->result->message, "Moonbeam fills the area around %d,%d.", x, y);
    return true;
}

static bool move_moonbeam(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error)
{
    if (!td_zone_active(state) || strcmp(state->zone.location, state->location_id)) {
        return td_fail(error, "There is no Moonbeam here to move.");
    }
    int x, y;
    if (!parse_square(dice->command->target, &x, &y) || !spell_square(encounter, x, y)
        || td_board_distance(state->zone.x, state->zone.y, x, y) > MOONBEAM_MOVE) {
        return td_fail(error, "Use move-beam X,Y for an open square within 60 feet of the beam.");
    }
    state->zone.x = x;
    state->zone.y = y;
    snprintf(dice->result->message, sizeof dice->result->message, "You move Moonbeam to %d,%d.", x, y);
    return true;
}

static bool wind_direction(const TdEncounter *encounter, const char *point, TdSquare *direction, TdError *error)
{
    int x, y;
    const TdFighter *caster = &encounter->fighters[0];
    if (!parse_square(point, &x, &y) || x < 1 || x > TD_BOARD_WIDTH || y < 1 || y > TD_BOARD_HEIGHT
        || (x == caster->x && y == caster->y))
        return td_fail(error, "Aim Gust of Wind toward a different square on the battlefield.");
    *direction = (TdSquare){x - caster->x, y - caster->y};
    return true;
}

static bool cast_gust(sqlite3 *db, TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                      const char *request, TdError *error)
{
    if (!encounter->count) return td_fail(error, "Gust of Wind needs an active encounter.");
    if (!td_player_spell_preparation(db, state, request, error)) return false;
    const TdFighter *caster = &encounter->fighters[0];
    if (caster->bonus == TD_BONUS_SPELL)
        return td_fail(error, "You cannot cast a leveled spell after your bonus-action spell.");

    const char *args = request + sizeof "gust-of-wind" - 1;
    int level = 2;
    if (*args == '@') {
        if (args[1] < '2' || args[1] > '9' || args[2] != ' ')
            return td_fail(error, "Use Gust of Wind with a slot level from 2 to 9 and an aim square.");
        level = args[1] - '0';
        args += 2;
    }
    TdSquare direction;
    if (!wind_direction(encounter, args + strspn(args, " "), &direction, error)) return false;
    if (!state->spell_slots[level - 1])
        return td_fail(error, "You have no %s-level spell slots left.", slot_names[level - 1]);
    --state->spell_slots[level - 1];
    if (!end_player_concentration(state, encounter, dice, error)) return false;
    int stopped = counterspell(encounter, dice, "Gust of Wind", level, error);
    if (stopped) return stopped > 0;
    state->concentration = TD_GUST_OF_WIND;
    state->concentration_until = state->seconds + 60;
    state->zone = (TdZone){.level = level, .dx = direction.x, .dy = direction.y};
    snprintf(dice->result->message, sizeof dice->result->message, "You cast Gust of Wind. Wind rushes along the line.");
    return td_areas_disperse(state, encounter, dice, error);
}

static bool aim_gust(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error)
{
    if (!td_gust_active(state)) return td_fail(error, "You are not concentrating on Gust of Wind.");
    TdFighter *caster = &encounter->fighters[0];
    if (caster->bonus != TD_BONUS_READY) return td_fail(error, "You already used your bonus action this turn.");
    TdSquare direction;
    if (!wind_direction(encounter, dice->command->target, &direction, error)) return false;
    caster->bonus = TD_BONUS_USED;
    state->zone.dx = direction.x;
    state->zone.dy = direction.y;
    snprintf(dice->result->message, sizeof dice->result->message, "You redirect Gust of Wind.");
    return td_areas_disperse(state, encounter, dice, error);
}

static bool cast_size_target(sqlite3 *db, const TdPlayState *state, const TdEncounter *encounter, const char *request,
                             TdActorRef *target, TdNpc *npc, bool *willing, TdError *error)
{
    *npc = (TdNpc){0};
    *willing = true;
    *target = (TdActorRef){.kind = TD_PLAYER_ACTOR};
    snprintf(target->id, sizeof target->id, "%s", state->actor.id);
    if (!request || !request[0]) return true;
    if (*request != ' ' || !td_valid_id(++request))
        return td_fail(error, "Name one NPC by ID after the spell variant.");
    for (int i = 1; i < encounter->count; ++i) {
        const TdFighter *candidate = &encounter->fighters[i];
        if (!candidate->active || strcmp(candidate->npc.id, request)) continue;
        TdTargetCheck check;
        TdTargetRef ref = {.kind = TD_TARGET_ACTOR, .actor = td_combatant_ref(state, encounter, i)};
        if (!td_target_check(db, state, encounter, td_combatant_ref(state, encounter, 0), ref,
                (TdTargetPolicy){.range_cells = 6, .require_visible = true}, &check, error)) return false;
        if (!check.eligible)
            return td_fail(error, "The target must be visible within 30 feet.");
        *npc = candidate->npc;
        break;
    }
    if (!encounter->count) {
        TdActorRef ref = {.kind = TD_NPC_ACTOR};
        snprintf(ref.id, sizeof ref.id, "%s", request);
        TdNpcPresenceCheck presence;
        if (!td_npc_presence_check(db, state, ref, &presence, error)) return false;
        if (!presence.eligible)
            return td_fail(error, "That NPC is not here to receive the spell.");
        *npc = presence.npc;
    } else if (!npc->id[0]) {
        return td_fail(error, "That NPC must be an active target on the encounter board.");
    }
    TdActorRef consent_target = {.kind = TD_NPC_ACTOR};
    snprintf(consent_target.id, sizeof consent_target.id, "%s", npc->id);
    TdConsentFacts consent;
    TdTargetRejection consent_rejection;
    if (!td_target_consent_check(db, consent_target, "enlarge-reduce", encounter->count != 0,
                                 true, &consent, &consent_rejection, error)) return false;
    *willing = consent.willing;
    if (consent_rejection == TD_TARGET_REJECT_UNWILLING)
        return td_fail(error, "An unwilling target needs an active encounter.");
    target->kind = TD_NPC_ACTOR;
    snprintf(target->id, sizeof target->id, "%s", npc->id);
    return true;
}

typedef struct {
    const char *slug, *name;
    TdConditionKind condition;
    TdAbility save;
    const char *effect, *save_name;
    int level, range;
    bool humanoid_only, upcasts;
    int cluster_range;
    int (*damage_dice)(int level);
} TdSaveConditionSpell;

static bool parse_target_declaration(const char *declaration, int expected_count,
                                     char tokens[TD_SPELL_ATTACKS_MAX][TARGET_REF_MAX + 1],
                                     int capacity, int *count, TdError *error);

static bool spell_attack_setup(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                               int target, bool melee, TdAbility ability, int *modifier, int *defense,
                               TdEdge *edge, bool *critical_on_hit, TdError *error);
static bool rule_spell_attack(TdRuleFrame *frame, TdError *error);
static bool rule_apply_contagion(TdRuleFrame *frame, TdError *error);

static const TdSaveConditionSpell *save_condition_spell(const char *request)
{
    static const TdSaveConditionSpell spells[] = {
        {.slug = "hold-person", .name = "Hold Person", .condition = TD_PARALYZED,
         .level = 2, .range = 12, .humanoid_only = true,
         .save = TD_WIS, .effect = "is paralyzed by", .save_name = "WIS"},
        {.slug = "hold-monster", .name = "Hold Monster", .condition = TD_MONSTER_PARALYZED,
         .level = 5, .range = 18, .upcasts = true, .cluster_range = 6,
         .save = TD_WIS, .effect = "is paralyzed by", .save_name = "WIS"},
        {.slug = "phantasmal-killer", .name = "Phantasmal Killer", .condition = TD_PHANTASMAL_FEAR,
         .level = 4, .range = 24, .upcasts = true, .damage_dice = td_phantasmal_killer_dice,
         .save = TD_WIS, .effect = "is frightened by", .save_name = "WIS"},
        {.slug = "flesh-to-stone", .name = "Flesh to Stone", .condition = TD_STONE_RESTRAINT,
         .level = 6, .range = 12, .upcasts = true,
         .save = TD_CON, .effect = "is restrained by", .save_name = "CON"},
        {.slug = "hideous-laughter", .name = "Hideous Laughter", .condition = TD_HIDEOUS_LAUGHTER,
         .level = 1, .range = 6,
         .save = TD_WIS, .effect = "falls into helpless laughter under", .save_name = "WIS"},
        {.slug = "contagion", .name = "Contagion", .condition = TD_CONTAGION,
         .level = 5, .range = 1,
         .save = TD_WIS, .effect = "is poisoned by", .save_name = "spell attack"},
    };
    size_t length = strcspn(request, " @");
    for (size_t i = 0; i < sizeof spells / sizeof spells[0]; ++i) {
        if (strlen(spells[i].slug) == length && !strncmp(request, spells[i].slug, length)) return &spells[i];
    }
    return NULL;
}

static bool parse_target_declaration(const char *declaration, int expected_count,
                                    char tokens[TD_SPELL_ATTACKS_MAX][TARGET_REF_MAX + 1],
                                    int capacity, int *count, TdError *error)
{
    if (!declaration || !tokens || !count || capacity < 1 || capacity > TD_SPELL_ATTACKS_MAX
        || expected_count < 0 || expected_count > capacity)
        return td_fail(error, "Target declaration parser received invalid bounds.");

    *count = 0;
    const char *cursor = declaration;
    bool has_separator = strchr(declaration, ',') != NULL;
    while (true) {
        cursor += strspn(cursor, " \t");
        size_t length = strcspn(cursor, ",");
        size_t trimmed = length;
        while (trimmed && (cursor[trimmed - 1] == ' ' || cursor[trimmed - 1] == '\t')) --trimmed;
        bool empty_single_target = !has_separator && *count == 0 && trimmed == 0;
        if ((!trimmed && !empty_single_target) || trimmed > TARGET_REF_MAX || *count >= capacity
            || (expected_count && *count >= expected_count))
            return td_fail(error, "List exactly %d target IDs, or name one target.",
                           expected_count ? expected_count : capacity);
        memcpy(tokens[*count], cursor, trimmed);
        tokens[*count][trimmed] = '\0';
        ++*count;
        if (cursor[length] == '\0') break;
        cursor += length + 1;
    }
    if (expected_count > 1 && !has_separator && *count == 1) {
        for (int i = 1; i < expected_count; ++i)
            memcpy(tokens[i], tokens[0], strlen(tokens[0]) + 1);
        *count = expected_count;
    }
    if (expected_count && *count != expected_count)
        return td_fail(error, "List exactly %d target IDs, or name one target.", expected_count);
    return true;
}

static bool opposing_spell_targets(const TdPlayState *state, const TdEncounter *encounter, const char *name,
                                    int range, bool visible, const char *args, int *targets, int count, TdError *error);

static bool spell_target_cluster(const TdEncounter *encounter, const char *name, const int *targets,
                                 int count, int range, TdError *error)
{
    for (int i = 1; i < count; ++i) {
        for (int j = 0; j < i; ++j) {
            if (targets[i] == targets[j] || td_fighter_range(&encounter->fighters[targets[i]],
                                                          &encounter->fighters[targets[j]]) > range)
                return td_fail(error, "%s needs distinct creatures within %d feet of each other.", name, range * 5);
        }
    }
    return true;
}

static bool rule_condition_save(TdRuleFrame *frame, TdError *error)
{
    int modifier = td_fighter_save_modifier(frame->state, frame->encounter, frame->target,
                                             frame->condition_rule->condition_ability);
    return td_combat_save(frame->state, frame->encounter, frame->target, frame->dice,
        modifier, frame->dice->direct_save.dc, TD_NORMAL,
        &frame->save_total, &frame->saved, error);
}

static bool rule_apply_save_condition(TdRuleFrame *frame, TdError *error)
{
    int dc = frame->spell_save ? frame->dice->area_cast.dc : frame->dice->direct_save.dc;
    int total = frame->spell_save ? frame->spell_save->total : frame->save_total;
    bool saved = frame->spell_save ? frame->spell_save->saved : frame->saved;
    return td_apply_save_condition(frame->state, frame->encounter, frame->dice, frame->target,
                                   frame->condition_rule->condition, dc,
                                   frame->condition_damage_dice,
                                   total, saved, error);
}

static bool rule_apply_contagion(TdRuleFrame *frame, TdError *error)
{
    return td_apply_contagion(frame->state, frame->encounter, frame->dice, frame->target,
                              frame->dice->direct_save.dc, error);
}

// A granted spell has an independent once-per-long-rest use. A requested
// slot bypasses the grant. All payment occurs in the action transaction.
static bool pay_granted_spell(TdPlayState *state, TdPlayDice *dice, const char *spell,
                              int base, bool slot, int *level, TdError *error)
{
    unsigned bit = td_grant_bit(state, spell);
    if (!bit) return td_fail(error, "This spell is not granted.");
    if (!slot && !(state->spent_grants & bit)) {
        state->spent_grants |= bit;
        dice->grant_payment = "grant";
        *level = base;
    } else {
        *level = state->profile->slot_level;
        if (*level < base || !state->spell_slots[*level-1])
            return td_fail(error, "No eligible spell slot remains.");
        --state->spell_slots[*level-1];
        dice->grant_payment = "slot";
    }
    return true;
}

// A visible relocation checks only the landing cell. Arrival shares zone
// entry and release with walking, but never traverses a step or spends speed.
static bool visible_landing(const TdEncounter *encounter, int seat, TdSquare to, int range)
{
    const TdFighter *from = &encounter->fighters[seat];
    if (!spell_square(encounter, to.x, to.y)
        || td_board_distance(from->x, from->y, to.x, to.y) > range
        || td_contagion_disease(encounter, seat) == TD_BLINDING_SICKNESS
        || !td_board_sight(encounter, seat, to.x, to.y)) return false;
    for (int i = 0; i < encounter->count; ++i) {
        const TdFighter *other = &encounter->fighters[i];
        if (other->active && other->x == to.x && other->y == to.y) return false;
    }
    return true;
}

static bool misty_request(const char *request)
{
    return !strncmp(request, "misty-step ", 11) || !strncmp(request, "misty-step@2 ", 13);
}

static bool cast_misty_step(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                            const char *request, bool *ends, TdError *error)
{
    if (!encounter->count || !td_grant_bit(state, "misty-step"))
        return td_fail(error, "Misty Step requires its grant and an active encounter.");
    TdFighter *caster = encounter->fighters;
    if (caster->bonus != TD_BONUS_READY)
        return td_fail(error, "You already used your bonus action.");
    TdSquare to;
    if (!parse_square(strchr(request, ' ') + 1, &to.x, &to.y)
        || !visible_landing(encounter, 0, to, 6))
        return td_fail(error, "Choose a visible unoccupied square within 30 feet.");
    int level = 0;
    if (!pay_granted_spell(state, dice, "misty-step", 2, request[10] == '@', &level, error))
        return false;
    *ends = false;
    caster->bonus = TD_BONUS_SPELL;
    int stopped = counterspell(encounter, dice, "Misty Step", level, error);
    if (stopped) return stopped > 0;
    bool halted = false;
    if (!enter_square(state, encounter, dice, 0, to, TD_ARRIVE_TELEPORT, NULL, &halted, error))
        return false;
    snprintf(dice->result->message, sizeof dice->result->message,
             "Misty Step takes you to %d,%d (%s).", to.x, to.y, dice->grant_payment);
    return true;
}

static bool hex_request(const char *request)
{
    return !strncmp(request, "hex ", 4) || !strncmp(request, "hex@2 ", 6)
        || !strncmp(request, "hex-move ", 9);
}

static bool cast_hex(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                     const char *request, bool *ends, TdError *error)
{
    if (!encounter->count || !td_grant_bit(state,"hex"))
        return td_fail(error,"Hex requires its grant and an active encounter.");
    TdFighter *caster = encounter->fighters;
    if (caster->bonus != TD_BONUS_READY)
        return td_fail(error,"You already used your bonus action.");
    bool transfer = request[3]=='-', slot = request[3]=='@';
    const char *args = strchr(request,' ')+1;
    static const char *const abilities[] = {"str","dex","con","int","wis","cha"};
    int stat = state->mark.ability;
    if (transfer) {
        if (td_active_concentration(state)!=TD_HEX || !state->mark.transfer)
            return td_fail(error,"The previous Hex target must first drop to zero HP.");
    } else {
        for (stat=0; stat<TD_ABILITY_COUNT; ++stat)
            if (!strncmp(args, abilities[stat], 3) && args[3]==' ') break;
        if (stat==TD_ABILITY_COUNT) return td_fail(error,"Use hex ABILITY TARGET.");
        args+=4;
    }
    int target;
    if (!*args) return td_fail(error,"Name a Hex target.");
    if (!opposing_spell_targets(state,encounter,"Hex",18,true,args,&target,1,error)) return false;
    *ends=false;
    if (transfer) {
        caster->bonus=TD_BONUS_USED;
        dice->grant_payment="transfer";
    } else {
        int level=0;
        if (state->seconds>INT32_MAX-3600) return td_fail(error,"Hex exceeds the clock limit.");
        if (!pay_granted_spell(state,dice,"hex",1,slot,&level,error)
            || !td_condition_end_source(state,encounter,dice,0,"condition-concentration-ended",error)
            || !end_player_concentration(state,encounter,dice,error)) return false;
        caster->bonus=TD_BONUS_SPELL;
        int stopped=counterspell(encounter,dice,"Hex",level,error);
        if (stopped) return stopped>0;
        state->concentration=TD_HEX;
        state->concentration_until=state->seconds+3600;
    }
    state->mark.ability=(TdAbility)stat;
    state->mark.transfer=false;
    const TdNpc *npc=&encounter->fighters[target].npc;
    snprintf(state->mark.target,sizeof state->mark.target,"%s",npc->id);
    snprintf(dice->result->message,sizeof dice->result->message,
             "Hex affects %s's %s checks (%s).",npc->name,abilities[stat],dice->grant_payment);
    return true;
}

static bool cast_save_condition(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                                const TdSaveConditionSpell *spell, const char *request, TdError *error)
{
    int source = encounter->turn;
    TdFighter *caster = &encounter->fighters[source];
    const TdRuleProgram *rule = td_rule_find(TD_RULE_SAVE_CONDITION_SPELL, spell->slug);
    if (!rule) rule = td_rule_find(TD_RULE_CONDITION_LIFECYCLE, spell->slug);
    if (source && !caster->npc.caster) return td_fail(error, "That spell is unavailable to this opponent.");
    const char *args = request + strlen(spell->slug);
    int level = spell->level;
    if (*args == '@') {
        if (!spell->upcasts || args[1] < '1' || args[1] > '9' || args[1] - '0' < spell->level
            || (args[2] != ' ' && args[2]))
            return td_fail(error, "Use a supported slot level for %s.", spell->name);
        level = args[1] - '0';
        args += 2;
    }
    args += strspn(args, " ");
    int targets[TD_FIGHTERS_MAX];
    int count = 1;
    if (spell->cluster_range) {
        char declared[TD_SPELL_ATTACKS_MAX][TARGET_REF_MAX + 1];
        if (!parse_target_declaration(args, 0, declared, TD_SPELL_ATTACKS_MAX, &count, error)) return false;
        if (count > 1 + level - spell->level)
            return td_fail(error, "%s can target up to %d creature(s) with that slot.",
                           spell->name, 1 + level - spell->level);
        if (!opposing_spell_targets(state, encounter, spell->name, spell->range, true, args, targets, count, error)
            || !spell_target_cluster(encounter, spell->name, targets, count, spell->cluster_range, error)) return false;
    } else {
        int target = *args ? td_explicit_combat_target(state, encounter, args) : -1;
        if (target < 0)
            target = source ? td_npc_attack_target(state, encounter, args, error)
                : td_opponent_target(state, encounter, args, error);
        if (target < 0) return false;
        if (spell->condition == TD_STONE_RESTRAINT && td_petrified(encounter, target))
            return td_fail(error, "That creature has already turned to stone.");
        bool check_type = rule || spell->humanoid_only;
        TdRuleTargetPolicy policy = rule ? rule->target_policy : TD_RULE_TARGET_ACTIVE_HUMANOID;
        TdTargetCheck target_check;
        TdTargetRef ref = {.kind = TD_TARGET_ACTOR, .actor = td_combatant_ref(state, encounter, target)};
        if (!td_target_check(NULL, state, encounter, td_combatant_ref(state, encounter, source), ref,
                (TdTargetPolicy){.range_cells = spell->range, .require_opposing = true,
                    .require_visible = true, .check_type = check_type, .type_policy = policy},
                &target_check, error)) return false;
        if (target_check.rejection == TD_TARGET_REJECT_SAME_SIDE)
            return td_fail(error, source ? "That combatant is on the same side." : "That combatant is on your side.");
        if (target_check.rejection == TD_TARGET_REJECT_WRONG_TYPE)
            return td_fail(error, rule && policy == TD_RULE_TARGET_INTELLIGENCE_OVER_4
                           ? "%s needs a target with Intelligence above 4."
                           : policy == TD_RULE_TARGET_ACTIVE_HUMANOID
                           ? "%s needs an active humanoid target."
                           : "%s needs an active creature target.", spell->name);
        if (target_check.rejection == TD_TARGET_REJECT_OUT_OF_RANGE
            || target_check.rejection == TD_TARGET_REJECT_NOT_VISIBLE)
            return td_fail(error, "%s needs a visible target within %d feet.", spell->name, spell->range * 5);
        if (!target_check.eligible) return td_fail(error, "That combatant is not a legal target.");
        targets[0] = target;
    }

    int *slots = source ? caster->npc.spell_slots : state->spell_slots;
    if (!source && td_grant_bit(state,spell->slug)) {
        if (!pay_granted_spell(state,dice,spell->slug,spell->level,strchr(request,'@')!=NULL,&level,error)) return false;
    } else {
        if (!slots[level - 1]) return td_fail(error, "%s no %s-level spell slots left.",
                                              source ? "The opponent has" : "You have", slot_names[level - 1]);
        --slots[level - 1];
    }
    if (spell->condition != TD_CONTAGION
        && !td_condition_end_source(state, encounter, dice, source, "condition-concentration-ended", error)) return false;
    if (!source && spell->condition != TD_CONTAGION) {
        if (!end_player_concentration(state, encounter, dice, error)) return false;
        int stopped = counterspell(encounter, dice, spell->name, level, error);
        if (stopped) return stopped > 0;
    } else if (!source && spell->condition == TD_CONTAGION) {
        int stopped = counterspell(encounter, dice, spell->name, level, error);
        if (stopped) return stopped > 0;
    }
    int dc = source ? ARCHMAGE_SPELL_DC
        : td_player_spell_dc(state, spell->condition == TD_CONTAGION ? TD_WIS : TD_INT);
    int damage_dice = spell->damage_dice ? spell->damage_dice(level) : 0;
    char *message = dice->result->message;
    size_t size = sizeof dice->result->message;
    for (int i = 0; i < count; ++i) {
        int target = targets[i];
        if (rule) {
            if (rule->condition_melee_attack) {
                dice->direct_save.dc = dc;
                TdRuleFrame frame = {.state = state, .encounter = encounter, .dice = dice, .source = source,
                    .target = target, .level = level, .condition_rule = rule, .name = spell->save_name,
                    .melee = rule->condition_melee_attack, .ability = rule->condition_attack_ability,
                    .roll_attack = rule_spell_attack, .apply_contagion = rule_apply_contagion};
                if (!td_rule_execute(rule, &frame, error)) return false;
                const char *name = target ? encounter->fighters[target].npc.name : state->actor.name;
                if (frame.attack.hit) snprintf(message, size,
                    "%s is poisoned by %s's Contagion attack (%d against AC %d). It makes a Constitution save at the end of each turn.",
                    name, source ? caster->npc.name : state->actor.name, frame.attack.attack_total,
                    td_combatant_ac(state, encounter, target) + td_board_cover(encounter, source, target));
                else snprintf(message, size, "%s misses with Contagion (%d against AC %d).",
                              source ? caster->npc.name : "You", frame.attack.attack_total,
                              td_combatant_ac(state, encounter, target) + td_board_cover(encounter, source, target));
                continue;
            }
            dice->direct_save.dc = dc;
            TdRuleFrame frame = {.state = state, .encounter = encounter, .dice = dice, .source = source,
                                 .target = target, .level = level, .rule_context = spell,
                                 .condition_rule = rule,
                                 .name = spell->save_name, .condition_damage_dice = damage_dice,
                                 .roll_condition_save = rule_condition_save,
                                 .apply_save_condition = rule_apply_save_condition};
            if (!td_rule_execute(rule, &frame, error)) return false;
            const char *name = target ? encounter->fighters[target].npc.name : state->actor.name;
            size_t used = i ? strlen(message) : 0;
            snprintf(message + used, size - used, "%s%s %s %s (%s %d vs DC %d).",
                     i ? " " : "", name, frame.saved ? "resists" : spell->effect,
                     spell->name, spell->save_name, frame.save_total, dc);
            continue;
        }
        int modifier = td_fighter_save_modifier(state, encounter, target, spell->save);
        int total;
        bool saved;
        if (!td_combat_save(state, encounter, target, dice,
            modifier, dc, TD_NORMAL, &total, &saved, error)) return false;
        const char *name = target ? encounter->fighters[target].npc.name : state->actor.name;
        size_t used = i ? strlen(message) : 0;
        snprintf(message + used, size - used, "%s%s %s %s (%s %d vs DC %d).",
                 i ? " " : "", name, saved ? "resists" : spell->effect,
                 spell->name, spell->save_name, total, dc);
        if (!td_apply_save_condition(state, encounter, dice, target, spell->condition, dc, damage_dice, total, saved, error))
            return false;
    }
    return true;
}

static const TdTargetSpell *target_spell(const char *request)
{
    size_t length = strcspn(request, " @");
    static const char acid_alias[] = "melfs-acid-arrow";
    if (length == sizeof acid_alias - 1 && !strncmp(request, acid_alias, length))
        return registered_target_spell("acid-arrow", sizeof "acid-arrow" - 1);
    return registered_target_spell(request, length);
}

static bool spell_saving_throw(const TdPlayState *state, const TdEncounter *encounter, TdPlayDice *dice,
                               int seat, TdAbility ability, int dc, bool allow_at_zero_hp,
                               TdSpellSaveTarget *hit, TdError *error)
{
    hit->rolled = (allow_at_zero_hp || seat || state->hp)
        && (ability != TD_DEX || !td_incapacitated(encounter, seat));
    if (!hit->rolled) return true;
    int modifier = td_fighter_save_modifier(state, encounter, seat, ability) + hit->cover;
    TdEdge edge = td_combat_heavy_load(state, encounter, seat) && ability == TD_DEX ? TD_DISADVANTAGE
        : td_condition_save_edge(encounter, seat, ability);
    return td_combat_save(state, encounter, seat, dice,
        modifier, dc, edge, &hit->total, &hit->saved, error);
}

static bool prepare_direct_save(TdPlayDice *dice, const TdPlayState *state, const TdEncounter *encounter,
                                const TdTargetSpell *spell, const int *targets, int count)
{
    TdDirectSave *cast = &dice->direct_save;
    int source = encounter->turn;
    cast->spell = spell->slug;
    cast->damage_type = spell->damage_name;
    cast->save_ability = spell->save_name;
    cast->dc = source ? ARCHMAGE_SPELL_DC : td_player_spell_dc(state, spell->ability);
    cast->caster.kind = source ? TD_NPC_ACTOR : TD_PLAYER_ACTOR;
    snprintf(cast->caster.id, sizeof cast->caster.id, "%s",
             source ? encounter->fighters[source].npc.id : state->actor.id);
    cast->hit_count = count;
    cast->candidate_count = count;
    for (int i = 0; i < count; ++i) {
        int seat = targets[i];
        TdActorRef *ref = &cast->hits[i].target;
        ref->kind = seat ? TD_NPC_ACTOR : TD_PLAYER_ACTOR;
        snprintf(ref->id, sizeof ref->id, "%s", seat ? encounter->fighters[seat].npc.id : state->actor.id);
        cast->candidates[i] = (TdTargetCandidate){
            .target = {.kind = TD_TARGET_ACTOR, .actor = *ref},
            .decision = TD_TARGET_CANDIDATE_SELECTED,
            .result_index = i,
        };
    }
    return true;
}

static bool ranged_threat(const TdPlayState *state, const TdEncounter *encounter, int source)
{
    const TdFighter *caster = &encounter->fighters[source];
    for (int i = 0; i < encounter->count; ++i) {
        const TdFighter *nearby = &encounter->fighters[i];
        if (!td_opposing_sides(encounter, source, i) || !nearby->active || td_incapacitated(encounter, i) || (!i && !state->hp)) continue;
        if (td_fighter_range(caster, nearby) <= MELEE_REACH && td_actor_visible(encounter, nearby, caster)) return true;
    }
    return false;
}

static bool spell_attack_setup(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                               int target, bool melee, TdAbility ability, int *modifier, int *defense,
                               TdEdge *edge, bool *critical_on_hit, TdError *error)
{
    int source = encounter->turn;
    const TdFighter *caster = &encounter->fighters[source];
    const TdFighter *victim = &encounter->fighters[target];
    bool disadvantage = !melee && ranged_threat(state, encounter, source);
    bool vulnerable = td_paralyzed(encounter, target) || (!target && !state->hp);
    bool adjacent = td_fighter_range(caster, victim) <= MELEE_REACH;
    bool advantage = td_paralyzed(encounter, target) || (!target && !state->hp && adjacent);
    disadvantage |= !target && !state->hp && !adjacent;
    if (!td_condition_attack_edge(state, encounter, dice, source, target, ability,
                                  advantage, disadvantage, edge, error)) return false;
    *modifier = (source ? ARCHMAGE_SPELL_DC : td_player_spell_dc(state, ability)) - 8;
    *defense = td_combatant_ac(state, encounter, target) + td_board_cover(encounter, source, target);
    *critical_on_hit = vulnerable && adjacent;

    return true;
}

static bool rule_spell_attack(TdRuleFrame *frame, TdError *error)
{
    int modifier, ac;
    int cover = 0;
    TdEdge edge;
    bool critical = false;
    if (frame->prop) {
        TdSquare square = {frame->prop->x, frame->prop->y};
        bool disadvantage = !td_board_sight(frame->encounter, 0, square.x, square.y)
            || ranged_threat(frame->state, frame->encounter, 0);
        if (!td_noncreature_attack_edge(frame->state, frame->encounter, frame->dice, 0, disadvantage, &edge, error))
            return false;
        modifier = td_player_spell_dc(frame->state, frame->ability) - 8;
        cover = td_board_cover_at(frame->encounter, 0, square);
        ac = frame->prop->armor_class + cover;
    } else if (!spell_attack_setup(frame->state, frame->encounter, frame->dice, frame->target,
                                   frame->melee, frame->ability, &modifier, &ac, &edge, &critical, error)) {
        return false;
    } else {
        cover = ac - td_combatant_ac(frame->state, frame->encounter, frame->target);
    }
    frame->attack_ac = ac;
    frame->attack_cover = cover;
    return td_combat_attack_roll(frame->state, frame->encounter, frame->source, frame->dice,
        modifier, ac, edge, 20, critical, &frame->attack, error);
}

static bool rule_prop_result(TdRuleFrame *frame, TdError *error)
{
    frame->attack.damage = frame->amount;
    return td_scene_damage_prop(frame->prop_db, frame->state, frame->encounter, frame->dice, frame->prop,
                                frame->name, frame->damage_name, &frame->attack, error);
}

static bool rule_spell_save(TdRuleFrame *frame, TdError *error)
{
    TdSpellSaveTarget *hit = frame->spell_save;
    if (frame->ability == TD_DEX && !frame->ignores_cover)
        hit->cover = td_board_cover(frame->encounter, frame->source, frame->target);
    return spell_saving_throw(frame->state, frame->encounter, frame->dice, frame->target,
                              frame->ability, frame->dice->direct_save.dc, false, hit, error);
}

static bool rule_spell_damage(TdRuleFrame *frame, TdError *error)
{
    if (frame->prop) return rule_prop_result(frame, error);
    if (frame->spell_save) {
        frame->amount = td_encounter_delayed_damage(frame->state, frame->encounter, frame->dice, frame->target,
                                                    frame->amount, frame->damage_type, error);
        frame->spell_save->damage = frame->amount;
        return frame->amount >= 0;
    }
    if (!frame->target) {
        bool ok = incoming_attack(frame->state, frame->encounter, frame->dice, frame->source,
                                frame->melee && frame->attack.hit, &frame->amount, frame->damage_type,
                                frame->attack.critical, frame->damage_note, sizeof frame->damage_note, error);
        if (ok) frame->attack.damage = frame->amount;
        return ok;
    }
    frame->amount = strike_damage(frame->state, frame->encounter, frame->dice, frame->source, frame->target,
                                  frame->amount, frame->damage_type, frame->attack.hit, frame->attack.critical, error);
    frame->attack.damage = frame->amount;
    return frame->amount >= 0;
}

static void describe_rule_saves(const TdRuleFrame *frame)
{
    const TdDirectSave *cast = &frame->dice->direct_save;
    char *message = frame->dice->result->message;
    size_t capacity = sizeof frame->dice->result->message;
    for (int i = 0; i < cast->hit_count; ++i) {
        int seat = frame->save_targets[i];
        const char *name = seat ? frame->encounter->fighters[seat].npc.name : frame->state->actor.name;
        const TdSpellSaveTarget *hit = &cast->hits[i];
        size_t used = i ? strlen(message) : 0;
        const char *separator = i ? " " : "";
        if (hit->saved)
            snprintf(message + used, capacity - used, "%s%s resists %s (%d vs DC %d).",
                     separator, name, frame->name, hit->total, cast->dc);
        else
            snprintf(message + used, capacity - used, "%s%s deals %d %s damage to %s.%s",
                     separator, frame->name, hit->damage, frame->damage_name, name,
                     frame->save_notes[i] ? frame->save_notes[i] : "");
    }
}

static bool resolve_rule_spell(const TdRuleProgram *rule, TdRuleFrame *frame, const TdTargetSpell *spell,
                                TdError *error)
{
    frame->name = spell->name;
    int caster_level = frame->source ? 18 : frame->state->actor.level;
    frame->count = frame->level ? spell->slot_dice[frame->level - 1] : spell->scaling[td_cantrip_tier(caster_level)];
    frame->sides = spell->sides;
    frame->melee = spell->melee;
    frame->ability = frame->save_targets ? spell->save : spell->ability;
    frame->ignores_cover = spell->ignores_cover;
    frame->damage_type = spell->damage;
    frame->damage_name = spell->damage_name;
    frame->spend_slot = rule_spend_slot;
    frame->check_counterspell = rule_check_counterspell;
    frame->roll_attack = rule_spell_attack;
    frame->roll_save = rule_spell_save;
    frame->damage = rule_spell_damage;
    TdReceiptOwnerState previous_owner = frame->dice->receipt_owner;
    bool resolved = td_rule_execute(rule, frame, error);
    td_receipt_owner_leave(frame->dice, previous_owner);
    if (!resolved) return false;
    if (frame->stopped) return true;
    if (rule->kind == TD_RULE_ATTACK_SPELL) {
        TdSpellAttackResult *receipt = &frame->dice->spell_attack_result;
        receipt->spell = spell->slug;
        receipt->damage_type = spell->damage_name;
        receipt->source = td_combatant_ref(frame->state, frame->encounter, frame->source);
        receipt->ability = frame->ability;
        receipt->natural = frame->attack.natural;
        receipt->total = frame->attack.attack_total;
        receipt->target_ac = frame->attack_ac;
        receipt->cover = frame->attack_cover;
        receipt->damage = frame->attack.damage;
        receipt->melee = frame->melee;
        receipt->hit = frame->attack.hit;
        receipt->critical = frame->attack.critical;
        if (frame->prop) {
            receipt->target.kind = TD_TARGET_PROP;
            snprintf(receipt->target.scene, sizeof receipt->target.scene, "%s", frame->state->location_id);
            snprintf(receipt->target.id, sizeof receipt->target.id, "%s", frame->prop->id);
        } else {
            receipt->target.kind = TD_TARGET_ACTOR;
            receipt->target.actor = td_combatant_ref(frame->state, frame->encounter, frame->target);
        }
    }
    if (frame->prop) return frame->attack.hit || rule_prop_result(frame, error);
    if (frame->save_targets) {
        describe_rule_saves(frame);
        return true;
    }
    int target = frame->target;
    const char *target_name = target ? frame->encounter->fighters[target].npc.name : frame->state->actor.name;
    char *message = frame->dice->result->message;
    size_t capacity = sizeof frame->dice->result->message;
    if (!frame->attack.hit)
        snprintf(message, capacity, "%s misses %s (%d).", spell->name, target_name, frame->attack.attack_total);
    else
        snprintf(message, capacity, "%s %shits %s for %d %s damage.%s%s",
                 spell->name, frame->attack.critical ? "critically " : "", target_name,
                 frame->amount, spell->damage_name, frame->damage_note,
                 frame->condition_note ? frame->condition_note : "");
    return true;
}

static bool player_prop_attack(sqlite3 *db, TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                               const char *id, const TdTargetSpell *spell, TdError *error)
{
    int range = spell ? spell->range : MELEE_REACH;
    TdTargetRef ref = {.kind = TD_TARGET_PROP};
    snprintf(ref.scene, sizeof ref.scene, "%s", state->location_id);
    snprintf(ref.id, sizeof ref.id, "%s", id);
    if (!td_valid_id(id)) return td_fail(error, "Name a scene object with prop:ID.");
    TdTargetCheck check;
    if (!td_target_check(db, state, encounter, td_combatant_ref(state, encounter, 0), ref,
            (TdTargetPolicy){.range_cells = range, .require_line_of_effect = true}, &check, error)) return false;
    if (!check.eligible) {
        if (check.rejection == TD_TARGET_REJECT_NOT_FOUND)
            return td_fail(error, "There is no visible object with ID '%s' here.", id);
        if (check.rejection == TD_TARGET_REJECT_NOT_TARGETABLE)
            return td_fail(error, "That object has no damageable placement.");
        if (check.rejection == TD_TARGET_REJECT_BROKEN)
            return td_fail(error, "%s is already broken.", check.prop.name);
        return td_fail(error, "The object needs to be within %d feet and line of effect.", range * 5);
    }
    TdScenePropView target = check.prop;
    if (spell) {
        const TdRuleProgram *rule = td_rule_find(TD_RULE_ATTACK_SPELL, spell->slug);
        if (!rule) return td_fail(error, "There is no compiled object attack for %s.", spell->name);
        TdRuleFrame frame = {.state = state, .encounter = encounter, .dice = dice, .target = -1,
                             .prop_db = db, .prop = &target};
        return resolve_rule_spell(rule, &frame, spell, error);
    }
    TdWeaponCheck equipment;
    if (!td_player_weapon_check(state, encounter, false, true, &equipment, error)) return false;
    if (!equipment.eligible)
        return td_fail(error, "This form can bite a creature and cannot use carried weapons.");
    bool unseen = !td_board_sight(encounter, 0, target.x, target.y);
    int ac = target.armor_class + td_board_cover_at(encounter, 0, (TdSquare){target.x, target.y});
    TdMeleeResult attack;
    TdEdge edge;
    if (!td_noncreature_attack_edge(state, encounter, dice, 0, unseen || state->heavy_load, &edge, error))
        return false;
    int modifier = state->actor.ability[equipment.ability] / 2 - 5;
    int proficiency = equipment.proficiency + equipment.attack_bonus;
    int sides = equipment.damage_sides;
    int size_rider = sides ? weapon_size_rider(state, NULL) : 0;
    if (!td_combat_attack_dice(state, encounter, 0, dice,
        modifier + proficiency, ac, equipment.damage_count, sides,
        modifier + equipment.damage_bonus, size_rider, &equipment, edge, false, &attack, error))
        return false;
    return td_scene_damage_prop(db, state, encounter, dice, &target, equipment.weapon,
                                td_damage_type_name(equipment.type), &attack, error);
}

static bool resolve_spell_strike(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                                 const TdTargetSpell *spell, int target, int level, int count,
                                 TdSpellStrike *strike, char *message, size_t capacity, TdError *error)
{
    const TdFighter *victim = &encounter->fighters[target];
    int modifier, ac;
    TdEdge edge;
    bool critical;
    TdMeleeResult attack;
    const TdCasterProfile *profile = encounter->turn ? NULL : state->profile;
    int bonus = profile && !strcmp(profile->strike_spell, spell->slug)
              ? state->actor.ability[profile->damage_modifier] / 2 - 5 : 0;
    TdAbility ability = profile ? profile->casting : spell->ability;
    if (!spell_attack_setup(state, encounter, dice, target, spell->melee, ability,
                            &modifier, &ac, &edge, &critical, error)
        || !td_combat_attack_dice(state, encounter, encounter->turn, dice,
            modifier, ac, count, spell->sides, bonus, 0, NULL, edge,
            critical, &attack, error)) return false;
    const char *name = target ? victim->npc.name : state->actor.name;
    strike->natural = attack.natural;
    strike->total = attack.attack_total;
    strike->ability = ability;
    strike->melee = spell->melee;
    strike->hit = attack.hit;
    strike->critical = attack.critical;
    strike->target_ac = td_combatant_ac(state, encounter, target);
    strike->cover = ac - strike->target_ac;
    if (!attack.hit && !spell->half_on_miss) {
        snprintf(message, capacity, "%s misses %s (%d).",
                 spell->name, name, attack.attack_total);
        return true;
    }
    int damage = attack.damage;
    if (!attack.hit) {
        for (int i = 0; i < count; ++i) {
            int face = td_play_die(dice, spell->sides, error);
            if (!face) return false;
            damage += face;
        }
        damage /= 2;
    }
    char tail[128] = "";
    if (target) {
        damage = strike_damage(state, encounter, dice, encounter->turn, target, damage, spell->damage,
                               attack.hit, attack.critical, error);
        if (damage < 0) return false;
    } else if (!incoming_attack(state, encounter, dice, encounter->turn, spell->melee && attack.hit, &damage, spell->damage, attack.critical, tail, sizeof tail, error)) {
        return false;
    }
    strike->damage = damage;
    bool apply = attack.hit && td_attack_condition_eligible(state, encounter, target, spell->rider);
    int delayed_dice = spell->base_delayed_dice + (level - spell->min_slot) * spell->delayed_dice_per_slot;
    if (apply && !td_apply_turn_rider(state, encounter, dice, target, spell->rider,
                                        attack.attack_total, delayed_dice, error))
        return false;
    if (attack.hit) {
        snprintf(message, capacity, "%s %shits %s for %d %s damage.%s%s",
                 spell->name, attack.critical ? "critically " : "", name, damage, spell->damage_name, tail,
                 apply ? spell->rider_note : "");
    } else {
        snprintf(message, capacity, "%s misses %s (%d) and splashes for %d %s damage.%s",
                 spell->name, name, attack.attack_total, damage, spell->damage_name, tail);
    }
    return true;
}

static bool opposing_spell_targets(const TdPlayState *state, const TdEncounter *encounter, const char *name,
                                    int range, bool visible, const char *args, int *targets, int count, TdError *error)
{
    int source = encounter->turn;
    char tokens[TD_SPELL_ATTACKS_MAX][TARGET_REF_MAX + 1];
    int parsed_count = 0;
    if (!parse_target_declaration(args, count, tokens, TD_SPELL_ATTACKS_MAX, &parsed_count, error)) return false;
    for (int i = 0; i < count; ++i) {
        const char *id = tokens[i];
        int target = *id ? td_explicit_combat_target(state, encounter, id) : -1;
        if (target < 0)
            target = source ? td_npc_attack_target(state, encounter, id, error)
                : td_opponent_target(state, encounter, id, error);
        if (target < 0) return false;
        TdTargetCheck check;
        TdTargetRef ref = {.kind = TD_TARGET_ACTOR, .actor = td_combatant_ref(state, encounter, target)};
        if (!td_target_check(NULL, state, encounter, td_combatant_ref(state, encounter, source), ref,
                (TdTargetPolicy){.range_cells = range, .require_opposing = true,
                    .require_line_of_effect = true, .require_visible = visible}, &check, error)) return false;
        if (check.rejection == TD_TARGET_REJECT_SAME_SIDE)
            return td_fail(error, source ? "That combatant is on the same side." : "That combatant is on your side.");
        if (check.rejection == TD_TARGET_REJECT_OUT_OF_RANGE
            || check.rejection == TD_TARGET_REJECT_NO_LINE_OF_EFFECT)
            return td_fail(error, "%s needs a target within %d feet and line of effect.", name, range * 5);
        if (check.rejection == TD_TARGET_REJECT_NOT_VISIBLE)
            return td_fail(error, "%s needs a visible target.", name);
        if (!check.eligible) return td_fail(error, "%s has an invalid target.", name);
        targets[i] = target;
    }
    return true;
}

static bool resolve_spell_attacks(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                                  const TdTargetSpell *spell, int level, int dice_count, const int *targets, int push, TdError *error)
{
    TdSpellAttacks *cast = &dice->spell_attacks;
    char *message = dice->result->message;
    size_t capacity = sizeof dice->result->message;
    for (int i = 0; i < cast->count; ++i) {
        int target = targets[i];
        const TdNpc *npc = &encounter->fighters[target].npc;
        TdSpellStrike *strike = &cast->strikes[i];
        if (!td_receipt_ownership_add(dice, (TdReceiptRef){TD_RECEIPT_SPELL_ATTACKS, 0},
                (TdReceiptRef){TD_RECEIPT_SPELL_ATTACK_TARGET, (size_t)i}, error)) return false;
        strike->target.kind = target ? TD_NPC_ACTOR : TD_PLAYER_ACTOR;
        snprintf(strike->target.id, sizeof strike->target.id, "%s", target ? npc->id : state->actor.id);
        size_t used = strlen(message);
        if (used && used + 1 < capacity) {
            message[used++] = ' ';
            message[used] = '\0';
        }
        if (target ? !encounter->fighters[target].active : state->death_failures >= 3) {
            strike->skipped = true;
            snprintf(message + used, capacity - used, "Attack %d skips %s, who was already defeated.",
                     i + 1, target ? npc->name : state->actor.name);
        } else {
            TdReceiptOwnerState previous_owner = td_receipt_owner_enter(dice,
                (TdReceiptRef){TD_RECEIPT_SPELL_ATTACK_TARGET, (size_t)i});
            bool ok = resolve_spell_strike(state, encounter, dice, spell, target, level, dice_count,
                                           strike, message + used, capacity - used, error);
            if (ok && push && strike->hit && encounter->fighters[target].active) {
                const TdFighter *player = &encounter->fighters[0];
                ok = push_away(state, encounter, dice, target, (TdSquare){player->x, player->y},
                               push, "repelling-blast", error);
            }
            td_receipt_owner_leave(dice, previous_owner);
            if (!ok) return false;
        }
    }
    return true;
}

static bool cast_target_spell(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                              const TdTargetSpell *spell, const char *request, TdError *error)
{
    int source = encounter->turn;
    TdFighter *caster = &encounter->fighters[source];
    if (source && !caster->npc.caster) return td_fail(error, "That spell is unavailable to this opponent.");
    const char *args = request + strcspn(request, " @");
    int level = spell->min_slot;
    if (*args == '@') {
        if (!level || args[1] < '1' || args[1] > '9' || (args[2] != ' ' && args[2]))
            return td_fail(error, "Use a supported slot level for %s.", spell->name);
        level = args[1] - '0';
        if (level < spell->min_slot) return td_fail(error, "Use a supported slot level for %s.", spell->name);
        args += 2;
    }
    args += strspn(args, " ");
    int caster_level = source ? 18 : state->actor.level;
    int tier = td_cantrip_tier(caster_level);
    bool attack_series = spell->base_attacks || spell->tier_attacks[0];
    int strikes = 1;
    if (spell->base_attacks) strikes = spell->base_attacks + (level - spell->min_slot) * spell->attacks_per_slot;
    else if (spell->tier_attacks[0]) strikes = spell->tier_attacks[tier];
    int push = 0;
    if (!source && state->profile && !strcmp(state->profile->strike_spell, spell->slug)) {
        if (!request_wrath(state, encounter, dice, &args, error)) return false;
        if (!strncmp(args, "push5 ", 6)) { push = 1; args += 6; }
        else if (!strncmp(args, "push10 ", 7)) { push = 2; args += 7; }
        if (push && !request_wrath(state, encounter, dice, &args, error)) return false;
        if (push > state->profile->push_steps) return td_fail(error, "Push exceeds the granted distance.");
    }
    bool cluster = spell->cluster_range && strchr(args, ',');
    if (cluster) strikes = 2;
    int targets[TD_SPELL_ATTACKS_MAX] = {0};
    if (strikes < 1 || strikes > TD_SPELL_ATTACKS_MAX)
        return td_fail(error, "The spell declares too many attacks for this cast.");
    if (!opposing_spell_targets(state, encounter, spell->name, spell->range, spell->save_name != NULL,
                                args, targets, strikes, error)) return false;
    int target = targets[0];
    if (cluster && !spell_target_cluster(encounter, spell->name, targets, strikes, spell->cluster_range, error))
        return false;
    const TdRuleProgram *rule = td_rule_find(spell->save_name ? TD_RULE_SAVE_SPELL : TD_RULE_ATTACK_SPELL, spell->slug);
    if (rule) {
        TdRuleFrame frame = {.state = state, .encounter = encounter, .dice = dice, .source = source,
                             .target = target, .level = level};
        if (spell->save_name) {
            if (strikes > TD_DIRECT_SAVE_TARGET_LIMIT)
                return td_fail(error, "The compiled rule has too many saving throw targets.");
            if (!prepare_direct_save(dice, state, encounter, spell, targets, strikes)) return false;
            frame.save_targets = targets;
        }
        return resolve_rule_spell(rule, &frame, spell, error);
    }
    if (spell->save_name)
        return td_fail(error, "There is no compiled saving throw rule for %s.", spell->name);
    if (level && !dice->releasing_spell) {
        int *slots = source ? caster->npc.spell_slots : state->spell_slots;
        if (!slots[level - 1]) return td_fail(error, "%s no %s-level spell slots left.",
                                              source ? "The opponent has" : "You have", slot_names[level - 1]);
        --slots[level - 1];
    }
    TdSpellAttacks *multi = &dice->spell_attacks;
    if (attack_series) {
        multi->spell = spell->slug;
        snprintf(multi->caster, sizeof multi->caster, "%s", source ? caster->npc.id : state->actor.id);
        multi->source = td_combatant_ref(state, encounter, source);
        multi->damage_type = spell->damage_name;
        multi->level = level;
        multi->count = strikes;
        multi->candidate_count = strikes;
        for (int i = 0; i < strikes; ++i) {
            multi->candidates[i] = (TdTargetCandidate){
                .target = {.kind = TD_TARGET_ACTOR,
                        .actor = td_combatant_ref(state, encounter, targets[i])},
                .decision = TD_TARGET_CANDIDATE_SELECTED,
                .result_index = i,
            };
        }
    }
    if (!source) {
        int stopped = counterspell(encounter, dice, spell->name, level, error);
        if (stopped) return stopped > 0;
    }
    int count = level ? spell->slot_dice[level - 1] : spell->scaling[tier];
    if (attack_series) return resolve_spell_attacks(state, encounter, dice, spell, level, count, targets, push, error);
    TdSpellStrike strike = {0};
    return resolve_spell_strike(state, encounter, dice, spell, target, level, count, &strike,
                                dice->result->message, sizeof dice->result->message, error);
}

typedef struct {
    const char *slug, *name;
    int level, range, sides, targets, radius;
    bool bonus;
    int dice[TD_SPELL_LEVELS];
} TdHealingSpell;

#include "healing-spells.inc"

static const TdHealingSpell *healing_spell(const char *request)
{
    size_t length = strcspn(request, " @");
    for (size_t i = 0; i < sizeof healing_spells / sizeof healing_spells[0]; ++i) {
        const TdHealingSpell *spell = &healing_spells[i];
        if (strlen(spell->slug) == length && !strncmp(request, spell->slug, length)) return spell;
    }
    return NULL;
}

static int named_living_target(const TdPlayState *state, const TdEncounter *encounter, const char *id,
                               const char *spell, TdError *error)
{
    int target = encounter->turn;
    if (*id && strcmp(id, "self")) {
        if (!strcmp(id, "player") || !strcmp(id, state->actor.id)) target = 0;
        else target = td_explicit_combat_target(state, encounter, id);
    }
    if (target < 0) {
        td_fail(error, "That target is not active in this encounter.");
        return -1;
    }
    if (!encounter->fighters[target].active || (!target && state->death_failures == 3)) {
        td_fail(error, "%s needs a living target in this encounter.", spell);
        return -1;
    }
    return target;
}

static int touch_target(const TdPlayState *state, const TdEncounter *encounter, const char *args,
                        const char *spell, TdError *error)
{
    int target = named_living_target(state, encounter, args, spell, error);
    if (target < 0) return -1;
    TdTargetCheck check;
    TdTargetRef ref = {.kind = TD_TARGET_ACTOR,
        .actor = td_combatant_ref(state, encounter, target)};
    if (!td_target_check(NULL, state, encounter, td_combatant_ref(state, encounter, encounter->turn),
            ref, (TdTargetPolicy){.range_cells = MELEE_REACH, .require_line_of_effect = true}, &check, error))
        return -1;
    if (!check.eligible) {
        td_fail(error, "%s needs a reachable target within 5 feet.", spell);
        return -1;
    }
    return target;
}

static bool healing_targets(const TdPlayState *state, const TdEncounter *encounter,
                            const TdHealingSpell *spell, const char *args, int seats[TD_HEAL_TARGET_LIMIT],
                            size_t *count, TdError *error)
{
    *count = 0;
    if (spell->range == MELEE_REACH) {
        int seat = touch_target(state, encounter, args, spell->name, error);
        if (seat < 0) return false;
        seats[(*count)++] = seat;
        return true;
    }

    bool tiles[TD_BOARD_HEIGHT][TD_BOARD_WIDTH] = {{false}};
    if (spell->radius) {
        TdSquare point;
        char square[8];
        size_t length = strcspn(args, " ");
        if (length >= sizeof square) return td_fail(error, "Use %s X,Y ID,ID.", spell->slug);
        memcpy(square, args, length);
        square[length] = '\0';
        bool parsed = parse_square(square, &point.x, &point.y);
        TdTargetCheck aim;
        TdTargetRef ref = {.kind = TD_TARGET_POINT,
            .x = parsed ? point.x : 0, .y = parsed ? point.y : 0};
        snprintf(ref.scene, sizeof ref.scene, "%s", state->location_id);
        if (!parsed)
            return td_fail(error, "%s needs an open square in range and line of effect.", spell->name);
        if (!td_target_check(NULL, state, encounter, td_combatant_ref(state, encounter, encounter->turn),
                ref, (TdTargetPolicy){.range_cells = spell->range, .require_open_square = true,
                    .require_line_of_effect = true}, &aim, error)) return false;
        if (!aim.eligible)
            return td_fail(error, "%s needs an open square in range and line of effect.", spell->name);
        td_board_area(encounter, TD_BURST, spell->radius, point, point, tiles);
        args += length;
    }
    if (spell->targets > 1 && !args[strspn(args, " ")])
        return td_fail(error, "%s needs an explicit list of targets.", spell->name);

    unsigned seen = 0;
    for (;;) {
        args += strspn(args, " ");
        size_t span = strcspn(args, ","), length = span;
        while (length && args[length - 1] == ' ') --length;
        if (length > TARGET_REF_MAX || (!length && (spell->targets > 1 || args[span])))
            return td_fail(error, "Name each healing target by ID.");
        if (*count >= (size_t)spell->targets)
            return td_fail(error, "%s can target up to %d creature(s).", spell->name, spell->targets);
        char id[TARGET_REF_MAX + 1];
        memcpy(id, args, length);
        id[length] = '\0';
        int seat = named_living_target(state, encounter, id, spell->name, error);
        if (seat < 0) return false;
        if (seen & (1u << seat)) return td_fail(error, "Each healing target may be named only once.");
        const TdFighter *victim = &encounter->fighters[seat];
        TdTargetCheck target_check;
        TdTargetRef target_ref = {.kind = TD_TARGET_ACTOR,
            .actor = td_combatant_ref(state, encounter, seat)};
        bool in_policy = true;
        if (!spell->radius) {
            if (!td_target_check(NULL, state, encounter,
                    td_combatant_ref(state, encounter, encounter->turn), target_ref,
                    (TdTargetPolicy){.range_cells = spell->range,
                        .require_line_of_effect = spell->range == MELEE_REACH,
                        .require_visible = spell->range != MELEE_REACH}, &target_check, error)) return false;
            in_policy = target_check.eligible;
        }
        if (spell->radius ? !tiles[victim->y - 1][victim->x - 1] : !in_policy)
            return td_fail(error, "%s cannot reach that target.", spell->name);
        seats[(*count)++] = seat;
        seen |= 1u << seat;
        if (!args[span]) return true;
        args += span + 1;
    }
}

static bool cast_healing_spell(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                                const TdHealingSpell *spell, const char *request, bool *ends_turn, TdError *error)
{
    int source = encounter->turn;
    TdFighter *caster = &encounter->fighters[source];
    if (source && !caster->npc.caster) return td_fail(error, "That spell is unavailable to this opponent.");
    if (spell->bonus && caster->bonus != TD_BONUS_READY)
        return td_fail(error, "You already used your bonus action this turn.");
    if (!spell->bonus && caster->bonus == TD_BONUS_SPELL)
        return td_fail(error, "You cannot cast a leveled spell after your bonus-action spell.");
    const char *args = request + strlen(spell->slug);
    int level = spell->level;
    if (*args == '@') {
        if (args[1] < '1' || args[1] > '9' || args[1] - '0' < level || (args[2] && args[2] != ' '))
            return td_fail(error, "Use a supported slot level for %s.", spell->name);
        level = args[1] - '0';
        args += 2;
    }
    args += strspn(args, " ");
    int seats[TD_HEAL_TARGET_LIMIT];
    size_t count;
    if (!healing_targets(state, encounter, spell, args, seats, &count, error)) return false;
    const TdRuleProgram *healing_rule = NULL;
    if (!strcmp(spell->slug, "cure-wounds")) {
        healing_rule = td_rule_find(TD_RULE_HEALING_SPELL, spell->slug);
        if (!healing_rule) return td_fail(error, "There is no compiled healing rule for %s.", spell->name);
    }

    int *slots = source ? caster->npc.spell_slots : state->spell_slots;
    if (!slots[level - 1]) return td_fail(error, "%s no %s-level spell slots left.",
                                          source ? "The opponent has" : "You have", slot_names[level - 1]);
    --slots[level - 1];
    *ends_turn = !spell->bonus;
    if (spell->bonus) caster->bonus = TD_BONUS_SPELL;
    TdHealingResult *heals = &dice->healing;
    if (spell->targets > 1) {
        heals = dice->mass_healing;
        dice->mass_healing_count = count;
    }
    for (size_t i = 0; i < count; ++i) {
        TdHealingResult *heal = &heals[i];
        int target = seats[i];
        heal->spell = spell->slug;
        heal->level = level;
        heal->caster.kind = source ? TD_NPC_ACTOR : TD_PLAYER_ACTOR;
        heal->target.kind = target ? TD_NPC_ACTOR : TD_PLAYER_ACTOR;
        snprintf(heal->caster.id, sizeof heal->caster.id, "%s", source ? caster->npc.id : state->actor.id);
        snprintf(heal->target.id, sizeof heal->target.id, "%s",
                 target ? encounter->fighters[target].npc.id : state->actor.id);
    }
    if (!source) {
        int stopped = counterspell(encounter, dice, spell->name, level, error);
        if (stopped < 0) return false;
        if (stopped) {
            for (size_t i = 0; i < count; ++i) heals[i].countered = true;
            return true;
        }
    }

    int modifier = source ? ARCHMAGE_CASTING_MODIFIER : state->actor.ability[TD_WIS] / 2 - 5;
    char *message = dice->result->message;
    size_t size = sizeof dice->result->message;
    if (spell->targets > 1) snprintf(message, size, "%s.", spell->name);
    for (size_t i = 0; i < count; ++i) {
        TdHealingResult *heal = &heals[i];
        int target = seats[i];
        if (healing_rule) {
            TdRuleFrame frame = {
                .state = state, .encounter = encounter, .dice = dice, .source = source, .target = target,
                .level = level, .name = spell->name, .count = spell->dice[level - 1],
                .sides = spell->sides, .bonus = modifier,
            };
            if (!td_rule_execute(healing_rule, &frame, error)) return false;
        } else {
            heal->amount = modifier;
            for (int d = 0; d < spell->dice[level - 1]; ++d) {
                int face = td_play_die(dice, spell->sides, error);
                if (!face) return false;
                heal->amount += face;
            }
            if (heal->amount < 0) heal->amount = 0;
            td_apply_combat_healing(state, encounter, target, heal);
        }
        const char *name = target ? encounter->fighters[target].npc.name : state->actor.name;
        size_t used = strlen(message);
        if (spell->targets > 1)
            snprintf(message + used, size - used, " %s regains %d HP.%s",
                     name, heal->restored, heal->blocked ? " Chill Touch prevents healing." : "");
        else if (heal->blocked)
            snprintf(message, size, "%s restores 0 HP. %s cannot regain hit points while affected by Chill Touch.",
                     spell->name, name);
        else snprintf(message, size, "%s restores %d HP to %s.", spell->name, heal->restored, name);
    }
    return true;
}

typedef struct {
    const char *slug, *name, *condition, *component;
    int level, material_cost;
    TdCure cure;
} TdRestorationSpell;

static const TdRestorationSpell *restoration_spell(const char *request)
{
    static const TdRestorationSpell spells[] = {
        {.slug = "lesser-restoration", .name = "Lesser Restoration", .condition = "paralyzed",
         .level = 2, .cure = TD_CURE_PARALYSIS},
        {.slug = "greater-restoration", .name = "Greater Restoration", .condition = "petrified",
         .level = 5, .cure = TD_CURE_PETRIFICATION, .component = "Diamond Dust", .material_cost = 10000},
    };
    size_t length = strcspn(request, " @");
    for (size_t i = 0; i < sizeof spells / sizeof spells[0]; ++i) {
        if (strlen(spells[i].slug) == length && !strncmp(request, spells[i].slug, length)) return &spells[i];
    }
    return NULL;
}

static bool cast_restoration(sqlite3 *db, TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                             const TdRestorationSpell *spell, const char *request, TdError *error)
{
    int source = encounter->turn;
    TdFighter *caster = &encounter->fighters[source];
    if (source && (!caster->npc.caster || spell->component))
        return td_fail(error, "That spell is unavailable to this opponent.");
    if (!source && !td_player_spell_preparation(db, state, request, error)) return false;
    const char *args = request + strlen(spell->slug);
    int level = spell->level;
    if (*args == '@') {
        if (args[1] < '1' || args[1] > '9' || args[1] - '0' < level || (args[2] && args[2] != ' '))
            return td_fail(error, "Use a supported slot level for %s.", spell->name);
        level = args[1] - '0';
        args += 2;
    }
    args += strspn(args, " ");
    TdNpc local = {0};
    TdNpc *target = NULL;
    int seat = -1;
    if (encounter->count) {
        if (!source && caster->bonus == TD_BONUS_SPELL)
            return td_fail(error, "You cannot cast %s after a bonus-action spell this turn.", spell->name);
        seat = touch_target(state, encounter, args, spell->name, error);
        if (seat < 0) return false;
        if (seat) target = &encounter->fighters[seat].npc;
    } else if (*args && strcmp(args, "self") && strcmp(args, "player") && strcmp(args, state->actor.id)) {
        bool found;
        if (!td_npc_load(db, args, &local, &found, error)) return false;
        if (!found || !local.hp || local.travelling || strcmp(local.location_id, state->location_id))
            return td_fail(error, "%s needs a living target at your location.", spell->name);
        target = &local;
    }

    int *slots = source ? caster->npc.spell_slots : state->spell_slots;
    if (!slots[level - 1]) return td_fail(error, "%s no %s-level spell slots left.",
                                          source ? "The opponent has" : "You have", slot_names[level - 1]);
    TdRestorationResult *result = &dice->restoration;
    *result = (TdRestorationResult){.spell = spell->slug, .condition = spell->condition, .level = level};
    result->caster.kind = source ? TD_NPC_ACTOR : TD_PLAYER_ACTOR;
    result->target.kind = target ? TD_NPC_ACTOR : TD_PLAYER_ACTOR;
    snprintf(result->caster.id, sizeof result->caster.id, "%s", source ? caster->npc.id : state->actor.id);
    snprintf(result->target.id, sizeof result->target.id, "%s", target ? target->id : state->actor.id);
    if (spell->component && !td_spend_component(db, state, spell->component, spell->material_cost, !encounter->count,
                                                &result->material_units, &result->material_copper, error)) return false;
    --slots[level - 1];
    if (encounter->count && !source) {
        int stopped = counterspell(encounter, dice, spell->name, level, error);
        if (stopped < 0) return false;
        if (stopped) {
            result->status = "countered";
            return true;
        }
    }
    int removed = td_remove_condition(state, encounter, dice, target, seat, spell->cure, error);
    if (removed < 0) return false;
    result->status = removed ? "restored" : "no-effect";
    snprintf(dice->result->message, sizeof dice->result->message, "%s %s %s.",
             spell->name, removed ? "removes the condition from" : "finds no eligible condition on",
             target ? target->name : state->actor.name);
    if (!encounter->count) {
        state->seconds += 6;
        if (removed && target && !td_npc_update(db, target, error)) return false;
    }
    return true;
}

static bool is_polymorph(const char *request)
{
    size_t length = strcspn(request, " @");
    return length == sizeof "polymorph" - 1 && !strncmp(request, "polymorph", length);
}

static bool cast_polymorph(sqlite3 *db, TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                           const char *request, TdError *error)
{
    enum { LEVEL = 4, RANGE = 12, DURATION = 3600 };
    if (!encounter->count) return td_fail(error, "Polymorph needs an active encounter.");
    int source = encounter->turn;
    const TdFighter *caster = &encounter->fighters[source];
    if (source && !caster->npc.caster) return td_fail(error, "That spell is unavailable to this opponent.");
    const char *args = request + sizeof "polymorph" - 1;
    int level = LEVEL;
    if (*args == '@' && args[1] >= '4' && args[1] <= '9') {
        level = args[1] - '0';
        args += 2;
    }
    if (*args != ' ') return td_fail(error, "Use polymorph TARGET wolf|giant-rat, optionally with @LEVEL.");
    args += strspn(args, " ");
    size_t length = strcspn(args, " ");
    if (!length || length > TARGET_REF_MAX || !args[length])
        return td_fail(error, "Name a target and a wolf or giant-rat form.");
    char id[TARGET_REF_MAX + 1];
    snprintf(id, sizeof id, "%.*s", (int)length, args);
    int target = !strcmp(id, "self") ? source : td_explicit_combat_target(state, encounter, id);
    TdFormKind kind = td_form_kind(args + length + strspn(args + length, " "));
    const TdFormRule *rule = td_form_rule(kind);
    if (target < 0 || !rule) return td_fail(error, "Name an active target and a wolf or giant-rat form.");
    const TdFighter *victim = &encounter->fighters[target];
    if (victim->form.kind) return td_fail(error, "That creature already has a temporary form.");
    const TdFormRule *natural = td_beast_rule(victim);
    int cr_cap = natural ? natural->cr_eighths : target ? (victim->npc.caster ? 12 * 8 : 1) : state->actor.level * 8;
    if (rule->cr_eighths > cr_cap) return td_fail(error, "That form exceeds the target's challenge rating or level.");
    TdTargetCheck target_check;
    TdTargetRef target_ref = {.kind = TD_TARGET_ACTOR,
        .actor = td_combatant_ref(state, encounter, target)};
    if (!td_target_check(db, state, encounter, td_combatant_ref(state, encounter, source), target_ref,
            (TdTargetPolicy){.range_cells = RANGE, .require_visible = true}, &target_check, error)) return false;
    if (!target_check.eligible)
        return td_fail(error, "Polymorph needs a visible target within 60 feet.");
    if (state->seconds > INT_MAX - DURATION) return td_fail(error, "The form would exceed the playtest clock's limit.");
    if (!source && !td_player_spell_preparation(db, state, "polymorph", error)) return false;
    int *slots = source ? encounter->fighters[source].npc.spell_slots : state->spell_slots;
    if (!slots[level - 1]) return td_fail(error, "No level %d spell slots left.", level);
    --slots[level - 1];
    if (!source) {
        int stopped = counterspell(encounter, dice, "Polymorph", level, error);
        if (stopped) return stopped > 0;
    }
    if (!td_condition_end_source(state, encounter, dice, source, "condition-concentration-ended", error)) return false;
    if (!source) td_end_concentration(state);
    const char *name = target ? victim->npc.name : state->actor.name;
    if (!target && !state->hp) {
        snprintf(dice->result->message, sizeof dice->result->message, "%s is at zero HP and keeps their form.", name);
        TdCreatureForm attempted = {.kind = kind, .source = source};
        return td_form_record(state, encounter, dice, target, &attempted, "form-no-effect", 0, error);
    }
    if (td_opposing_sides(encounter, source, target)) {
        int dc = source ? ARCHMAGE_SPELL_DC : td_player_spell_dc(state, TD_INT);
        int total;
        bool saved;
        if (!td_combat_save(state, encounter, target, dice,
            td_fighter_save_modifier(state, encounter, target, TD_WIS), dc,
            td_condition_save_edge(encounter, target, TD_WIS), &total, &saved, error)) return false;
        if (saved) {
            snprintf(dice->result->message, sizeof dice->result->message,
                     "%s resists Polymorph (Wisdom %d against DC %d).", name, total, dc);
            TdCreatureForm attempted = {.kind = kind, .source = source};
            return td_form_record(state, encounter, dice, target, &attempted, "form-resisted", 0, error);
        }
    }
    int expires = state->seconds + DURATION;
    if (!td_form_apply(state, encounter, dice, target, kind, expires, error)) return false;
    if (!source) {
        state->concentration = TD_POLYMORPH;
        state->concentration_until = expires;
    }
    snprintf(dice->result->message, sizeof dice->result->message,
             "Polymorph gives %s the form of a %s.", name, rule->name);
    return true;
}

static bool cast_ward(sqlite3 *db, TdPlayState *state, TdEncounter *encounter,
                      TdPlayDice *dice, TdError *error)
{
    const TdCasterProfile *profile = state->profile;
    if (!profile || !profile->ward_seconds)
        return td_fail(error, "This caster does not know Armor of Agathys.");
    if (!td_player_spell_preparation(db, state, dice->command->target, error)) return false;
    if (encounter->count && encounter->fighters[0].bonus == TD_BONUS_SPELL)
        return td_fail(error, "You already cast a bonus-action spell.");
    int level = profile->slot_level;
    if (!state->spell_slots[level-1]) return td_fail(error, "No eligible spell slot remains.");
    if (state->seconds > INT32_MAX - profile->ward_seconds)
        return td_fail(error, "The ward exceeds the clock limit.");
    --state->spell_slots[level-1];
    if (encounter->count) {
        int stopped = counterspell(encounter, dice, "Armor of Agathys", level, error);
        if (stopped) return stopped > 0;
    }
    // Recasting replaces the pool and its hit effect together. Never stack.
    state->ward.points = level * profile->ward_hp_per_slot;
    state->ward.cold = level * profile->ward_cold_per_slot;
    state->ward.expires = state->seconds + profile->ward_seconds;
    snprintf(dice->result->message, sizeof dice->result->message,
             "Armor of Agathys grants %d temporary HP and returns %d cold damage per melee hit.",
             state->ward.points, state->ward.cold);
    return true;
}

static bool cast_minor_illusion(sqlite3 *db, TdPlayState *state, TdEncounter *e,
                                TdPlayDice *dice, TdError *error)
{
    const char *request = dice->command->target;
    if (!td_player_spell_preparation(db, state, request, error)) return false;
    const char *args = request + sizeof "minor-illusion";
    TdIllusionView v = {0};
    if (!strncmp(args, "sound ", 6)) v.sound = true;
    else if (strncmp(args, "image ", 6)) return td_fail(error, "Choose one sound or object image.");
    args += 6;
    char point[8] = {0};
    size_t length = strcspn(args, " ");
    if (!length || length >= sizeof point || !args[length])
        return td_fail(error, "Use minor-illusion image|sound X,Y DESCRIPTION.");
    memcpy(point, args, length);
    const char *text = args + length + 1;
    for (const unsigned char *c = (const unsigned char *)text; *c; ++c)
        if (*c < 32 || *c == 127) return td_fail(error, "Use printable text for the illusion.");
    if (!*text || *text == ' ' || strlen(text) >= sizeof v.description)
        return td_fail(error, "Supply a single-line description of 1 to 120 bytes.");
    int x = 3, y = 4;
    if (e->count) {
        x = e->fighters[0].x;
        y = e->fighters[0].y;
    } else if (!td_scene_spawn_point(db, state->location_id, e, &x, &y, error)) return false;
    if (!parse_square(point, &v.x, &v.y) || !spell_square(e, v.x, v.y)
        || td_board_distance(x, y, v.x, v.y) > 6 || !td_board_line_of_effect(e, x, y, v.x, v.y))
        return td_fail(error, "Choose an open point within 30 feet and line of effect.");
    if (state->seconds > INT32_MAX - 60) return td_fail(error, "Minor Illusion exceeds the clock limit.");
    if (e->count) {
        int stopped = counterspell(e, dice, "Minor Illusion", 0, error);
        if (stopped) return stopped > 0;
    }
    v.expires = state->seconds + 60;
    v.dc = td_player_spell_dc(state, TD_CHA);
    snprintf(v.description, sizeof v.description, "%s", text);
    return td_illusion_place(db, state, e, dice, v, error);
}

static bool cast_bless(sqlite3 *db, TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error)
{
    const char *request = dice->command->target;
    if (!encounter->count) return td_fail(error, "Bless needs an active encounter.");
    if (!td_player_spell_preparation(db, state, request, error)) return false;
    if (encounter->fighters[0].bonus == TD_BONUS_SPELL)
        return td_fail(error, "You already cast a bonus-action spell.");
    const char *args = request + strlen("bless");
    int level = 1;
    if (*args == '@') {
        if (args[1] < '1' || args[1] > '9' || (args[2] && args[2] != ' '))
            return td_fail(error, "Use bless@1 through bless@9.");
        level = args[1] - '0';
        args += 2;
    }
    if (!state->spell_slots[level - 1]) return td_fail(error, "No level %d spell slots left.", level);
    if (state->seconds > INT32_MAX - TD_BLESS_DURATION) return td_fail(error, "Bless exceeds the clock limit.");

    char tokens[TD_SPELL_ATTACKS_MAX][TARGET_REF_MAX + 1];
    int count;
    if (!parse_target_declaration(args, 0, tokens, TD_FIGHTERS_MAX, &count, error)) return false;
    if (count > level + 2) return td_fail(error, "Bless can target up to %d allies at this level.", level + 2);
    TdModifierSource source = {.group = TD_MODIFIER_BLESS, .caster = td_combatant_ref(state, encounter, 0),
        .applied_at = state->seconds, .expires = state->seconds + TD_BLESS_DURATION, .recipient_count = count};
    snprintf(source.origin.id, sizeof source.origin.id, "%s", dice->command->id);
    for (int i = 0; i < count; ++i) {
        int seat = named_living_target(state, encounter, tokens[i], "Bless", error);
        if (seat < 0) return false;
        source.recipients[i] = td_combatant_ref(state, encounter, seat);
        TdTargetRef target = {.kind = TD_TARGET_ACTOR, .actor = source.recipients[i]};
        TdTargetCheck check;
        TdTargetPolicy policy = {.range_cells = 6, .relation = TD_TARGET_RELATION_SAME_SIDE,
                                 .require_line_of_effect = true};
        if (!td_target_check(db, state, encounter, source.caster, target, policy, &check, error)) return false;
        if (!check.eligible) {
            td_error_set_target_candidate(error, &target, check.rejection);
            return td_fail(error, check.rejection == TD_TARGET_REJECT_OPPOSING_SIDE
                ? "Choose yourself or allies for Bless." : "Bless needs a clear path within 30 feet.");
        }
    }
    if (!td_validate_modifier_sources(&source, 1, state->seconds, error)
        || !td_condition_end_source(state, encounter, dice, 0, "condition-concentration-ended", error)
        || !end_player_concentration(state, encounter, dice, error)) return false;
    --state->spell_slots[level - 1];
    dice->bless_cast = source;
    dice->bless_level = level;
    int stopped = counterspell(encounter, dice, "Bless", level, error);
    if (stopped) return stopped > 0;
    state->bless = source;
    state->concentration = TD_BLESS;
    state->concentration_until = source.expires;
    snprintf(dice->result->message, sizeof dice->result->message,
             "You cast Bless on %d %s. Add 1d4 to attacks and saving throws while you concentrate.",
             count, count == 1 ? "creature" : "creatures");
    return true;
}

static bool cast_invisibility(sqlite3 *db, TdPlayState *state, TdEncounter *encounter,
                              TdPlayDice *dice, TdError *error)
{
    const char *request = dice->command->target;
    if (!td_player_spell_preparation(db, state, request, error)) return false;
    if (encounter->count && encounter->fighters[0].bonus == TD_BONUS_SPELL)
        return td_fail(error, "You already cast a bonus-action spell.");
    if (!state->spell_slots[1]) return td_fail(error, "No second-level slot remains.");
    if (state->seconds > INT32_MAX - 3600) return td_fail(error, "Invisibility exceeds the clock limit.");
    if (!td_condition_end_source(state, encounter, dice, 0, "condition-concentration-ended", error)
        || !end_player_concentration(state, encounter, dice, error)) return false;
    --state->spell_slots[1];
    dice->cast_effect = TD_INVISIBILITY;
    dice->cast_target.kind = TD_PLAYER_ACTOR;
    snprintf(dice->cast_target.id, sizeof dice->cast_target.id, "%s", state->actor.id);
    int stopped = encounter->count ? counterspell(encounter, dice, "Invisibility", 2, error) : 0;
    if (stopped) {
        dice->cast_status = "countered";
        return stopped > 0;
    }
    state->concentration = TD_INVISIBILITY;
    state->concentration_until = state->seconds + 3600;
    dice->cast_status = "applied";
    snprintf(dice->result->message, sizeof dice->result->message,
             "You turn invisible. Your position is still known in combat.");
    return true;
}

static bool cast_missile(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                         const char *id, int level, TdError *error)
{
    int *slots = &state->spell_slots[level - 1];
    if (!dice->releasing_spell && !*slots)
        return td_fail(error, "You have no %s-level spell slots left.", slot_names[level - 1]);
    id += strspn(id, " ");
    int seat = td_opponent_target(state, encounter, id, error);
    if (seat < 0) return false;
    TdFighter *target = &encounter->fighters[seat];
    TdTargetCheck target_check;
    TdTargetRef target_ref = {.kind = TD_TARGET_ACTOR,
        .actor = td_combatant_ref(state, encounter, seat)};
    if (!td_target_check(NULL, state, encounter, td_combatant_ref(state, encounter, 0), target_ref,
            (TdTargetPolicy){.range_cells = MISSILE_RANGE, .require_opposing = true,
                .require_visible = true}, &target_check, error)) return false;
    if (target_check.rejection == TD_TARGET_REJECT_OUT_OF_RANGE)
        return td_fail(error, "The target is beyond spell range.");
    if (!target_check.eligible)
        return td_fail(error, target_check.facts.line_of_effect
                       ? "A spell area obscures that target." : "A wall blocks line of sight to that target.");
    if (!dice->releasing_spell) --*slots;
    int stopped = counterspell(encounter, dice, "Magic Missile", level, error);
    if (stopped) return stopped > 0;
    int damage = missile_damage(dice, level, error);
    if (!damage) return false;
    damage = damage_npc(state, encounter, dice, seat, damage, TD_FORCE, error);
    if (damage < 0) return false;
    snprintf(dice->result->message, sizeof dice->result->message,
             "Magic Missile hits %s for %d force damage.%s", target->npc.name, damage,
             target->active ? "" : " The NPC dies.");
    return true;
}

static bool player_cast(sqlite3 *db, TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                        bool *ends_turn, TdError *error)
{
    const char *request = dice->command->target;
    // Counterspell checks sight at the start of casting. Attack spells retain
    // the opening edge until their first attack. Failed commands roll back.
    dice->unseen_cast = td_active_concentration(state) == TD_INVISIBILITY;
    if (dice->unseen_cast && !target_spell(request)) td_end_concentration(state);
    if (!strncmp(request, "bless", 5) && (!request[5] || request[5] == ' ' || request[5] == '@')) {
        *ends_turn = true;
        return cast_bless(db, state, encounter, dice, error);
    }
    if (!strncmp(request, "minor-illusion ", sizeof "minor-illusion"))
        return cast_minor_illusion(db, state, encounter, dice, error);
    if (!strcmp(request, "invisibility") || !strcmp(request, "invisibility self")
        || !strcmp(request, "invisibility@2") || !strcmp(request, "invisibility@2 self"))
        return cast_invisibility(db, state, encounter, dice, error);
    if (!strcmp(request, "armor-of-agathys") || !strcmp(request, "armor-of-agathys@2"))
        return cast_ward(db, state, encounter, dice, error);
    if (misty_request(request)) return cast_misty_step(state, encounter, dice, request, ends_turn, error);
    if (hex_request(request)) return cast_hex(state,encounter,dice,request,ends_turn,error);
    if (is_polymorph(request)) return cast_polymorph(db, state, encounter, dice, request, error);
    TdFighter *player = &encounter->fighters[0];
    const TdZoneRule *cloud = td_zone_spell(request);
    if (cloud) return cast_zone(db, state, encounter, dice, cloud, request, error);
    size_t length_gust = sizeof "gust-of-wind" - 1;
    if (!strncmp(request, "gust-of-wind", length_gust)
        && (!request[length_gust] || request[length_gust] == ' ' || request[length_gust] == '@'))
        return cast_gust(db, state, encounter, dice, request, error);
    if (td_is_regenerate(request)) {
        if (encounter->count) return td_fail(error, "Regenerate takes one minute to cast. Cast it outside combat.");
        return td_cast_regenerate(db, state, dice, error);
    }
    const TdRestorationSpell *restoration = restoration_spell(request);
    if (restoration) return cast_restoration(db, state, encounter, dice, restoration, request, error);
    if (!strcmp(request, "shield-of-faith")) {
        if (!td_player_spell_preparation(db, state, request, error)) return false;
        if (!state->spell_slots[0]) return td_fail(error, "You have no first-level spell slots left.");
        if (encounter->count && player->bonus != TD_BONUS_READY)
            return td_fail(error, "You already used your bonus action this turn.");
        --state->spell_slots[0];
        if (!end_player_concentration(state, encounter, dice, error)) return false;
        state->concentration = TD_SHIELD_OF_FAITH;
        state->concentration_until = state->seconds + 600;
        if (encounter->count) player->bonus = TD_BONUS_SPELL;
        if (encounter->count) td_load_refresh_combat(state, encounter, false);
        snprintf(dice->result->message, sizeof dice->result->message,
                 "Shield of Faith takes one slot. Your AC is now %d while you concentrate.", td_player_ac(state));
        *ends_turn = false;
        return true;
    }
    TdConcentration load_effect = TD_CONCENTRATION_NONE;
    const char *size_target = NULL;
    static const char enlarge[] = "enlarge-reduce enlarge";
    static const char reduce[] = "enlarge-reduce reduce";
    if (!strcmp(request, "enhance-ability bulls-strength")) load_effect = TD_BULL_STRENGTH;
    else if (!strncmp(request, enlarge, sizeof enlarge - 1)) {
        load_effect = TD_ENLARGED;
        size_target = request + sizeof enlarge - 1;
    } else if (!strncmp(request, reduce, sizeof reduce - 1)) {
        load_effect = TD_REDUCED;
        size_target = request + sizeof reduce - 1;
    }
    if (load_effect) {
        if (!td_player_spell_preparation(db, state, request, error)) return false;
        if (!state->spell_slots[1]) return td_fail(error, "You have no second-level spell slots left.");
        if (encounter->count && player->bonus == TD_BONUS_SPELL)
            return td_fail(error, "You cannot cast a leveled spell after your bonus-action spell.");
        TdNpc npc;
        bool willing;
        TdActorRef target;
        if (!cast_size_target(db, state, encounter, size_target, &target, &npc, &willing, error)) return false;
        int duration = load_effect == TD_BULL_STRENGTH ? 3600 : 60;
        if (state->seconds > INT32_MAX - duration) return td_fail(error, "The playtest clock reached its limit.");
        const char *name = td_concentration_name(load_effect);
        --state->spell_slots[1];
        dice->cast_target = target;
        dice->cast_effect = load_effect;
        if (!end_player_concentration(state, encounter, dice, error)) return false;
        if (counterspell(encounter, dice, name, 2, error) > 0) {
            dice->cast_status = "countered";
        } else {
            bool saved = false;
            if (!willing) {
                dice->save_dc = td_player_spell_dc(state, TD_INT);
                const TdFormRule *beast = td_form_rule(npc.natural_kind);
                int modifier = beast ? beast->saves[TD_CON] : npc.rat ? 0 : 1;
                if (!td_resolve_save(dice, modifier, dice->save_dc, TD_NORMAL,
                                     &dice->save_total, &saved, error)) return false;
            }
            if (saved) {
                dice->cast_status = "saved";
                snprintf(dice->result->message, sizeof dice->result->message,
                         "%s resists %s (CON %d against DC %d).",
                         npc.name, name, dice->save_total, dice->save_dc);
            } else {
                dice->cast_status = "applied";
                state->concentration = load_effect;
                state->concentration_until = state->seconds + duration;
                if (size_target) state->projected_effect = (TdActorEffect){load_effect, target, state->concentration_until};
                if (npc.id[0]) snprintf(dice->result->message, sizeof dice->result->message,
                                       "You cast %s on %s and begin concentrating.",
                                       name, npc.name);
                else snprintf(dice->result->message, sizeof dice->result->message,
                              "You cast %s and begin concentrating.", name);
            }
        }
        if (encounter->count) td_load_refresh_combat(state, encounter, false);
        *ends_turn = true;
        return true;
    }
    const TdAreaSpell *area = area_spell(request);
    const TdSaveConditionSpell *condition_spell = save_condition_spell(request);
    const TdHealingSpell *heal = healing_spell(request);
    const TdTargetSpell *direct = target_spell(request);
    bool beam = !strncmp(request, "moonbeam ", 9) || !strncmp(request, "moonbeam@3 ", 11);
    static const char missile_name[] = "magic-missile";
    size_t length = sizeof missile_name - 1;
    int level = 1;
    if (!strncmp(request, missile_name, length) && request[length] == '@'
        && request[length + 1] >= '1' && request[length + 1] <= '9') {
        length += 2;
        level = request[length - 1] - '0';
    }
    if (!area && !beam && !condition_spell && !heal && !direct && (strncmp(request, missile_name, sizeof missile_name - 1)
        || (request[length] && request[length] != ' '))) {
        return td_fail(error, "Unknown playable spell '%s'.", request);
    }
    const char *name = area ? area->name : condition_spell ? condition_spell->name : heal ? heal->name
        : direct ? direct->name : beam ? "Moonbeam" : "Magic Missile";
    if (!encounter->count) return td_fail(error, "%s needs an active encounter.", name);
    if (!td_player_spell_preparation(db, state, direct ? direct->slug : request, error)) return false;
    if (heal) return cast_healing_spell(state, encounter, dice, heal, request, ends_turn, error);
    if (player->bonus == TD_BONUS_SPELL && (!direct || direct->min_slot))
        return td_fail(error, "You cannot cast %s on the same turn as your bonus-action spell.", name);
    *ends_turn = true;
    if (beam) {
        bool upcast = request[8] == '@';
        if (!cast_moonbeam(state, encounter, dice, request + (upcast ? 11 : 9), upcast ? 3 : 2, error))
            return false;
        td_load_refresh_combat(state, encounter, false);
        return true;
    }
    if (condition_spell) return cast_save_condition(state, encounter, dice, condition_spell, request, error);
    if (direct) {
        const char *args = request + strcspn(request, " ");
        args += strspn(args, " ");
        if (!strncmp(args, "prop:", 5)) {
            if (!direct->targets_props) {
                const char *id = args + 5;
                if (td_valid_id(id)) {
                    TdTargetRef ref = {.kind = TD_TARGET_PROP};
                    snprintf(ref.scene, sizeof ref.scene, "%s", state->location_id);
                    snprintf(ref.id, sizeof ref.id, "%s", id);
                    td_error_set_target_candidate(error, &ref, TD_TARGET_REJECT_NOT_TARGETABLE);
                }
                return td_fail(error, "%s cannot target a scene object.", direct->name);
            }
            if (request[strlen(direct->slug)] == '@')
                return td_fail(error, "Use %s without a slot level.", direct->name);
            return player_prop_attack(db, state, encounter, dice, args + 5, direct, error);
        }
        if (!cast_target_spell(state, encounter, dice, direct, request, error)) return false;
        if (direct->leaves_turn_open) {
            encounter->action_spent = true;
            *ends_turn = false;
        }
        return true;
    }
    if (area) return cast_area_request(state, encounter, dice, area, request, error);
    return cast_missile(state, encounter, dice, request + length, level, error);
}

static bool npc_cast(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int level, int target, TdError *error)
{
    TdFighter *fighter = &encounter->fighters[encounter->turn];
    TdNpc *npc = &fighter->npc;
    if (!npc->caster) return td_fail(error, "That spell is unavailable to this opponent.");
    int *slots = level == 3 ? &npc->spell_slots[2] : &npc->spell_slots[0];
    if (!*slots) return td_fail(error, "The opponent has no %s-level spell slots left.", slot_names[level - 1]);
    const TdFighter *victim = &encounter->fighters[target];
    TdTargetCheck target_check;
    TdTargetRef target_ref = {.kind = TD_TARGET_ACTOR,
        .actor = td_combatant_ref(state, encounter, target)};
    if (!td_target_check(NULL, state, encounter, td_combatant_ref(state, encounter, encounter->turn),
            target_ref, (TdTargetPolicy){.range_cells = MISSILE_RANGE, .require_opposing = true,
                .require_visible = true}, &target_check, error)) return false;
    if (target_check.rejection == TD_TARGET_REJECT_OUT_OF_RANGE) {
        return td_fail(error, "The target is beyond spell range.");
    }
    if (!target_check.eligible) {
        if (target_check.rejection == TD_TARGET_REJECT_NOT_VISIBLE && td_active_concentration(state) == TD_INVISIBILITY)
            return td_fail(error, "The caster cannot see the invisible target.");
        return td_fail(error, target_check.facts.line_of_effect
                       ? "A spell area obscures the target." : "A wall blocks line of sight to the target.");
    }
    int damage = missile_damage(dice, level, error);
    if (!damage) return false;
    --*slots;
    char tail[128] = "";
    if (target) {
        damage = damage_npc(state, encounter, dice, target, damage, TD_FORCE, error);
        if (damage < 0) return false;
        snprintf(dice->result->message, sizeof dice->result->message,
                 "%s casts Magic Missile at %s for %d force damage.", npc->name, victim->npc.name, damage);
        return true;
    }
    if (!damage_player(state, encounter, dice, &damage, TD_FORCE, false, tail, sizeof tail, error)) return false;
    snprintf(dice->result->message, sizeof dice->result->message,
             "%s casts Magic Missile for %d force damage.%s", npc->name, damage, tail);
    return true;
}

static bool parse_square(const char *text, int *x, int *y)
{
    char trailing;
    return strlen(text) <= 7 && sscanf(text, "%3d ,%3d%c", x, y, &trailing) == 2;
}

static bool select_rule_area_targets(TdRuleFrame *frame, TdError *error)
{
    const TdAreaSpell *spell = frame->rule_context;
    TdAreaCast *cast = &frame->dice->area_cast;
    bool tiles[TD_BOARD_HEIGHT][TD_BOARD_WIDTH] = {{false}};
    td_board_area(frame->encounter, spell->shape, spell->reach, cast->origin, cast->aim, tiles);
    for (int seat = 0; seat < frame->encounter->count; ++seat) {
        const TdFighter *fighter = &frame->encounter->fighters[seat];
        if (cast->candidate_count >= TD_FIGHTERS_MAX)
            return td_fail(error, "Area candidate selection exceeded the encounter limit.");
        TdTargetCandidate *candidate = &cast->candidates[cast->candidate_count++];
        candidate->target = (TdTargetRef){.kind = TD_TARGET_ACTOR,
            .actor = td_combatant_ref(frame->state, frame->encounter, seat)};
        candidate->result_index = -1;
        if (!fighter->active) {
            candidate->decision = TD_TARGET_CANDIDATE_INACTIVE;
            continue;
        }
        if (!tiles[fighter->y - 1][fighter->x - 1]) {
            candidate->decision = TD_TARGET_CANDIDATE_OUTSIDE_FOOTPRINT;
            continue;
        }
        if (frame->area_target_count >= TD_FIGHTERS_MAX)
            return td_fail(error, "Area target selection exceeded the encounter limit.");
        size_t index = frame->area_target_count++;
        candidate->decision = TD_TARGET_CANDIDATE_SELECTED;
        candidate->result_index = (int)index;
        frame->area_targets[index] = seat;
        if (!td_receipt_ownership_add(frame->dice,
                (TdReceiptRef){TD_RECEIPT_AREA_CAST, 0},
                (TdReceiptRef){TD_RECEIPT_AREA_TARGET, index}, error)) return false;
        TdSpellSaveTarget *hit = &cast->hits[index];
        hit->target.kind = seat ? TD_NPC_ACTOR : TD_PLAYER_ACTOR;
        snprintf(hit->target.id, sizeof hit->target.id, "%s",
                 seat ? fighter->npc.id : frame->state->actor.id);
        if (spell->save == TD_DEX)
            hit->cover = td_board_cover_from_point(frame->encounter, cast->origin.x, cast->origin.y, seat);
    }
    cast->hit_count = frame->area_target_count;
    return true;
}

static bool roll_rule_area_save(TdRuleFrame *frame, TdError *error)
{
    const TdAreaSpell *spell = frame->rule_context;
    return spell_saving_throw(frame->state, frame->encounter, frame->dice, frame->target,
                              spell->save, frame->dice->area_cast.dc, spell->condition != 0,
                              frame->spell_save, error);
}

static bool resolve_rule_area_damage(TdRuleFrame *frame, TdError *error)
{
    const TdAreaSpell *spell = frame->rule_context;
    TdAreaCast *cast = &frame->dice->area_cast;
    char damage_label[64];
    snprintf(damage_label, sizeof damage_label, "%s", spell->damage_name);
    if (spell->second_name)
        snprintf(damage_label, sizeof damage_label, "%s and %s", spell->damage_name, spell->second_name);
    for (size_t j = 0; j < frame->area_target_count; ++j) {
        int seat = frame->area_targets[j];
        TdFighter *fighter = &frame->encounter->fighters[seat];
        TdSpellSaveTarget *hit = &cast->hits[j];
        TdDamagePart parts[2] = {{cast->pool, spell->type}, {cast->second_pool, spell->second_type}};
        int resolved[2] = {0}, total = 0;
        char tail[128] = "";
        size_t part_count = spell->second_name ? 2 : 1;
        TdReceiptOwnerState previous_owner = td_receipt_owner_enter(frame->dice,
            (TdReceiptRef){TD_RECEIPT_AREA_TARGET, j});
        bool ok = td_resolve_damage_event(frame->state, frame->encounter, frame->dice, seat, parts, part_count,
                                       hit->saved, frame->area_rule->save_success_numerator,
                                       frame->area_rule->save_success_denominator, false,
                                       resolved, &total, tail, sizeof tail, error);
        td_receipt_owner_leave(frame->dice, previous_owner);
        if (!ok) return false;
        hit->damage = total;
        hit->second_damage = resolved[1];
        if (seat && !fighter->active) snprintf(tail, sizeof tail, " The NPC dies.");
        char *message = frame->dice->result->message;
        size_t used = strlen(message), size = sizeof frame->dice->result->message;
        snprintf(message + used, size - used, " %s %s (%d, cover +%d) and takes %d %s damage.%s",
                 seat ? fighter->npc.name : frame->state->actor.name, hit->saved ? "saves" : "fails",
                 hit->total, hit->cover, total, damage_label, tail);
    }
    return true;
}

static bool cast_area_spell(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                            const TdAreaSpell *spell, int level, TdSquare aim, TdError *error)
{
    const TdRuleProgram *area_rule = td_rule_find(TD_RULE_AREA_DAMAGE_SPELL, spell->slug);
    TdAreaSpell configured;
    if (area_rule && area_rule->has_area_definition) {
        configured = *spell;
        configured.shape = area_rule->area_shape;
        configured.reach = area_rule->area_reach;
        configured.range = area_rule->area_range;
        configured.level = area_rule->pool_base_level;
        for (int slot = area_rule->pool_base_level; slot <= TD_SPELL_LEVELS; ++slot)
            configured.dice[slot - 1] = area_rule->pool.count
                + (slot - area_rule->pool_base_level) * area_rule->pool_per_slot;
        configured.sides = area_rule->pool.sides;
        if (area_rule->second_pool.count) {
            if (!spell->second_name)
                return td_fail(error, "%s has a second dice group without a second damage type.", spell->name);
            for (int slot = area_rule->pool_base_level; slot <= TD_SPELL_LEVELS; ++slot)
                configured.second_dice[slot - 1] = area_rule->second_pool.count
                    + (slot - area_rule->pool_base_level) * area_rule->second_pool.per_slot;
            configured.second_sides = area_rule->second_pool.sides;
        }
        spell = &configured;
    }
    TdFighter *caster = &encounter->fighters[encounter->turn];
    bool player = encounter->turn == 0;
    if (!player && !caster->npc.caster)
        return td_fail(error, "That spell is unavailable to this opponent.");
    int duration = spell->ground ? td_area_duration(spell->ground) : 0;
    if (state->seconds > INT_MAX - duration) return td_fail(error, "The area would exceed the playtest clock's limit.");
    int *slots = player ? &state->spell_slots[level - 1] : &caster->npc.spell_slots[level - 1];
    if (!*slots) return td_fail(error, "%s no %s-level spell slots left.", player ? "You have" : "The opponent has",
                                slot_names[level - 1]);
    TdSquare origin = {caster->x, caster->y};
    if (spell->shape == TD_BURST) {
        TdTargetRef ref = {.kind = TD_TARGET_POINT, .x = aim.x, .y = aim.y};
        snprintf(ref.scene, sizeof ref.scene, "%s", state->location_id);
        TdTargetCheck point_check;
        if (!td_target_check(NULL, state, encounter, td_combatant_ref(state, encounter, encounter->turn), ref,
                (TdTargetPolicy){.range_cells = spell->range, .require_open_square = true,
                    .require_line_of_effect = true}, &point_check, error)) return false;
        if (!point_check.eligible)
            return td_fail(error, "%s needs an open square in range and line of effect.", spell->name);
        origin = aim;
    } else if (aim.x < 1 || aim.x > TD_BOARD_WIDTH || aim.y < 1 || aim.y > TD_BOARD_HEIGHT
               || (aim.x == origin.x && aim.y == origin.y)) {
        reject_spell_point(state, aim, TD_TARGET_REJECT_NOT_TARGETABLE, error);
        return td_fail(error, "%s needs a different on-board square to aim toward.", spell->name);
    }

    static const char *const save_names[] = {[TD_DEX] = "dex", [TD_CON] = "con", [TD_WIS] = "wis"};
    TdAreaCast *cast = &dice->area_cast;
    *cast = (TdAreaCast){.spell = spell->slug, .damage_type = spell->damage_name, .level = level,
                         .origin = origin, .aim = aim, .save_ability = save_names[spell->save],
                         .second_type = spell->second_name};
    snprintf(cast->caster, sizeof cast->caster, "%s", player ? state->actor.id : caster->npc.id);
    const TdRuleProgram *condition_rule = td_rule_find(TD_RULE_AREA_CONDITION_SPELL, spell->slug);
    TdRuleFrame rule_frame = {.state = state, .encounter = encounter, .dice = dice, .source = encounter->turn,
                              .target = -1, .name = spell->name, .level = level, .rule_context = spell,
                              .area_rule = area_rule, .condition_rule = condition_rule,
                              .condition_damage_dice = spell->condition ? spell->dice[level - 1] : 0,
                              .apply_save_condition = rule_apply_save_condition,
                              .spend_slot = rule_area_spend_slot,
                              .check_counterspell = rule_check_counterspell,
                              .resolve_area_damage = resolve_rule_area_damage,
                              .select_area_targets = select_rule_area_targets,
                              .roll_area_save = roll_rule_area_save,
                              .count = spell->dice[level - 1], .sides = spell->sides,
                              .bonus = area_rule ? area_rule->pool.bonus : 0,
                              .second_count = spell->second_dice[level - 1], .second_sides = spell->second_sides,
                              .second_bonus = area_rule ? area_rule->second_pool.bonus : 0};
    if (!area_rule) --*slots;
    if (spell->condition) {
        if (!td_condition_end_source(state, encounter, dice, encounter->turn, "condition-concentration-ended", error))
            return false;
        if (player && !end_player_concentration(state, encounter, dice, error)) return false;
    }
    if (!area_rule && player) {
        int stopped = counterspell(encounter, dice, spell->name, level, error);
        if (stopped) return stopped > 0;
    }

    cast->dc = player ? td_player_spell_dc(state, TD_INT) : ARCHMAGE_SPELL_DC;
    if (area_rule && !td_rule_execute_steps(area_rule, &rule_frame, 0, 3, error)) return false;
    if (!area_rule && !spell->condition) {
        cast->pool_group_count = spell->second_name ? 2 : 1;
        cast->pool_groups[0] = (TdPoolGroupReceipt){.first_die = dice->next,
            .count = spell->dice[level - 1], .sides = spell->sides};
    }
    for (int i = 0; !area_rule && !spell->condition && i < spell->dice[level - 1]; ++i) {
        int face = td_play_die(dice, spell->sides, error);
        if (!face) return false;
        cast->pool += face;
    }

    if (!area_rule && !spell->condition && spell->second_name)
        cast->pool_groups[1] = (TdPoolGroupReceipt){.first_die = dice->next,
            .count = spell->second_dice[level - 1], .sides = spell->second_sides};
    for (int i = 0; !area_rule && i < spell->second_dice[level - 1]; ++i) {
        int face = td_play_die(dice, spell->second_sides, error);
        if (!face) return false;
        cast->second_pool += face;
    }

    if (area_rule) {
        snprintf(dice->result->message, sizeof dice->result->message,
                 "%s casts %s %s %d,%d for %d %s damage (DC %d).",
                 player ? state->actor.name : caster->npc.name, spell->name,
                 spell->shape == TD_BURST ? "at" : "toward", aim.x, aim.y,
                 cast->pool + cast->second_pool, spell->damage_name, cast->dc);
        if (!td_rule_execute_steps(area_rule, &rule_frame, 3, area_rule->step_count, error)) return false;
        return true;
    }

    if (condition_rule) {
        snprintf(dice->result->message, sizeof dice->result->message,
                 "%s casts %s at %d,%d (DC %d).",
                 player ? state->actor.name : caster->npc.name, spell->name, aim.x, aim.y, cast->dc);
        if (!td_rule_execute(condition_rule, &rule_frame, error)) return false;
        char *message = dice->result->message;
        for (size_t i = 0; i < rule_frame.area_target_count; ++i) {
            int seat = rule_frame.area_targets[i];
            const TdSpellSaveTarget *hit = &cast->hits[i];
            const char *name = seat ? encounter->fighters[seat].npc.name : state->actor.name;
            size_t used = strlen(message), left = sizeof dice->result->message - used;
            snprintf(message + used, left, " %s %s (%d).",
                     name, hit->saved ? "resists" : "is frightened", hit->total);
        }
        return true;
    }

    bool tiles[TD_BOARD_HEIGHT][TD_BOARD_WIDTH] = {{false}};
    td_board_area(encounter, spell->shape, spell->reach, origin, aim, tiles);
    int seats[TD_FIGHTERS_MAX];
    for (int i = 0; i < encounter->count; ++i) {
        const TdFighter *fighter = &encounter->fighters[i];
        if (!fighter->active || !tiles[fighter->y - 1][fighter->x - 1]) continue;
        seats[cast->hit_count] = i;
        size_t target_index = cast->hit_count++;
        TdSpellSaveTarget *hit = &cast->hits[target_index];
        if (!td_receipt_ownership_add(dice, (TdReceiptRef){TD_RECEIPT_AREA_CAST, 0},
                (TdReceiptRef){TD_RECEIPT_AREA_TARGET, target_index}, error)) return false;
        hit->target.kind = i ? TD_NPC_ACTOR : TD_PLAYER_ACTOR;
        snprintf(hit->target.id, sizeof hit->target.id, "%s", i ? fighter->npc.id : state->actor.id);
        if (spell->save == TD_DEX) hit->cover = td_board_cover_from_point(encounter, origin.x, origin.y, i);
        if (!spell_saving_throw(state, encounter, dice, i, spell->save, cast->dc, spell->condition != 0,
                                hit, error)) return false;
    }


    char *message = dice->result->message;
    size_t size = sizeof dice->result->message;
    if (spell->condition) {
        snprintf(message, size, "%s casts %s at %d,%d (DC %d).",
                 player ? state->actor.name : caster->npc.name, spell->name, aim.x, aim.y, cast->dc);
        for (size_t j = 0; j < cast->hit_count; ++j) {
            int seat = seats[j];
            const TdSpellSaveTarget *hit = &cast->hits[j];
            TdReceiptOwnerState previous_owner = td_receipt_owner_enter(dice,
                (TdReceiptRef){TD_RECEIPT_AREA_TARGET, j});
            bool ok = td_apply_save_condition(state, encounter, dice, seat, spell->condition, cast->dc,
                                              spell->dice[level - 1], hit->total, hit->saved, error);
            td_receipt_owner_leave(dice, previous_owner);
            if (!ok) return false;
            const char *name = seat ? encounter->fighters[seat].npc.name : state->actor.name;
            size_t used = strlen(message);
            snprintf(message + used, size - used, " %s %s (%d).",
                     name, hit->saved ? "resists" : "is frightened", hit->total);
        }
        return true;
    }
    const TdRuleProgram *damage_rule = NULL;
    static const TdRuleProgram native_area_rule = {
        .kind = TD_RULE_AREA_DAMAGE_SPELL, .id = "native-area", .save_success_numerator = 1,
        .save_success_denominator = 2, .step_count = 1,
        .steps = {{TD_RULE_RESOLVE_AREA_DAMAGE, TD_RULE_IF_ALWAYS, TD_NO_CONDITION, NULL}},
    };
    damage_rule = &native_area_rule;
    snprintf(dice->result->message, sizeof dice->result->message,
             "%s casts %s %s %d,%d for %d %s damage (DC %d).",
             player ? state->actor.name : caster->npc.name, spell->name,
             spell->shape == TD_BURST ? "at" : "toward", aim.x, aim.y, cast->pool + cast->second_pool,
             spell->damage_name, cast->dc);
    TdRuleFrame frame = {.state = state, .encounter = encounter, .dice = dice, .source = encounter->turn,
                         .target = -1, .rule_context = spell, .area_rule = damage_rule,
                         .area_target_count = cast->hit_count,
                         .resolve_area_damage = resolve_rule_area_damage};
    memcpy(frame.area_targets, seats, cast->hit_count * sizeof seats[0]);
    if (!td_rule_execute(damage_rule, &frame, error)) return false;
    for (size_t j = 0; spell->push && j < cast->hit_count; ++j) {
        int seat = seats[j];
        if (cast->hits[j].saved || !encounter->fighters[seat].active || (!seat && state->death_failures == 3)) continue;
        TdReceiptOwnerState previous_owner = td_receipt_owner_enter(dice,
            (TdReceiptRef){TD_RECEIPT_AREA_CAST, 0});
        bool ok = push_away(state, encounter, dice, seat, origin, spell->push, spell->slug, error);
        td_receipt_owner_leave(dice, previous_owner);
        if (!ok) return false;
    }
    if (spell->ground) {
        TdAreaEffect ground = {.kind = spell->ground, .x = origin.x, .y = origin.y,
                               .level = level, .expires = state->seconds + duration, .dc = cast->dc};
        TdReceiptOwnerState previous_owner = td_receipt_owner_enter(dice,
            (TdReceiptRef){TD_RECEIPT_AREA_CAST, 0});
        bool ok = td_area_place(state, encounter, dice, encounter->turn, ground, error);
        td_receipt_owner_leave(dice, previous_owner);
        return ok;
    }
    return true;
}

static bool safe_fireball(const TdEncounter *encounter, int target, TdSquare *aim)
{
    int source = encounter->turn;
    const TdFighter *caster = &encounter->fighters[source], *victim = &encounter->fighters[target];
    for (int row = 1; row <= TD_BOARD_HEIGHT; ++row) {
        for (int col = 1; col <= TD_BOARD_WIDTH; ++col) {
            TdSquare point = {col, row};
            if (!area_point(encounter, caster, fireball.range, point)) continue;
            bool tiles[TD_BOARD_HEIGHT][TD_BOARD_WIDTH] = {{false}};
            td_board_area(encounter, fireball.shape, fireball.reach, point, point, tiles);
            if (!victim->active || !tiles[victim->y - 1][victim->x - 1]) continue;
            int seat = 0;
            for (; seat < encounter->count; ++seat) {
                const TdFighter *ally = &encounter->fighters[seat];
                if (ally->active && !td_opposing_sides(encounter, source, seat) && tiles[ally->y - 1][ally->x - 1]) break;
            }
            if (seat == encounter->count) {
                *aim = point;
                return true;
            }
        }
    }
    return false;
}

static bool escape(sqlite3 *db, TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                   const char *exit, TdError *error)
{
    TdFighter *fighter = &encounter->fighters[encounter->turn];
    bool npc = encounter->turn != 0;
    const char *name = npc ? (fighter->npc.rat && fighter->npc.hp < fighter->npc.max_hp ? "The wounded rat" : fighter->npc.name) : "You";
    char where[TD_LOCATION_ID_SIZE], title[TD_MAX_NAME + 1];
    int x, y;
    if (td_restrained(encounter, encounter->turn))
        return td_fail(error, "The restrained combatant cannot leave the battlefield.");
    int route_seconds;
    if (!td_board_exit(db, state->location_id, exit, &x, &y, where, title, error)
        || !td_route_seconds(db, state->location_id, where, &route_seconds, error)
        || !td_scene_route(db, state->location_id, where, error)) return false;
    TdPath path;
    td_board_approach(state, encounter, encounter->turn, x, y, 0, false, &path);
    if (!follow_path(state, encounter, dice, &path, true, false, error)) return false;
    if (!fighter->active || (!npc && !state->hp)) {
        snprintf(dice->result->message, sizeof dice->result->message, "%s %s before reaching the exit.",
                 name, npc ? "falls" : "fall");
        return true;
    }
    bool reached = fighter->x == x && fighter->y == y;
    if (reached) {
        dice->escaped = true;
        if (npc) {
            strcpy(fighter->npc.location_id, where);
            if (!end_companion(state, encounter, dice, encounter->turn, "escaped", error)) return false;
        }
        else {
            strcpy(state->location_id, where);
            strcpy(state->place, title);
        }
        fighter->active = false;
        snprintf(dice->result->message, sizeof dice->result->message, "%s %s to %s.",
                 name, npc ? "disengages and escapes" : "disengage and withdraw", title);
    } else {
        snprintf(dice->result->message, sizeof dice->result->message, "%s %s toward the exit to %s.",
                 name, npc ? "moves" : "move", title);
    }
    return true;
}

static int stand_cost(const TdPlayState *state, const TdEncounter *encounter, int seat)
{
    int speed = td_fighter_speed(state, encounter, seat) - td_walk_penalty(encounter, seat);
    return (speed + 1) / 2;
}

static bool stand_up(const TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                     int seat, TdError *error)
{
    TdFighter *fighter = &encounter->fighters[seat];
    if (!fighter->prone) return td_fail(error, "The combatant is already standing.");
    int cost = stand_cost(state, encounter, seat);
    if (cost <= 0 || td_fighter_movement(encounter, seat) < cost)
        return td_fail(error, "Standing needs half your speed in movement.");
    fighter->remaining -= cost;
    fighter->prone = false;
    snprintf(dice->stood_actor, sizeof dice->stood_actor, "%s", seat ? fighter->npc.id : state->actor.id);
    dice->stood_feet = cost * 5;
    return true;
}

static bool npc_decide(sqlite3 *db, TdPlayState *state, TdEncounter *encounter,
                       TdPlayDice *dice, TdError *error)
{
    int seat = encounter->turn;
    TdFighter *fighter = &encounter->fighters[seat];
    TdNpc *npc = &fighter->npc;
    int target = td_closest_opponent(state, encounter, seat, false);
    if (target < 0) {
        snprintf(dice->result->message, sizeof dice->result->message,
                 state->hp ? "%s has no located opponent." : "%s stops attacking while you lie unconscious.", npc->name);
        return true;
    }
    const TdFighter *victim = &encounter->fighters[target];
    if (!encounter->action_spent && td_area_restrained(encounter, seat)
        && !td_area_break_free(state, encounter, dice, "", error)) return false;
    int cost = stand_cost(state, encounter, seat);
    if (fighter->prone && cost > 0 && td_fighter_movement(encounter, seat) >= cost) {
        if (!stand_up(state, encounter, dice, seat, error)) return false;
        size_t used = strlen(dice->reactions);
        snprintf(dice->reactions + used, sizeof dice->reactions - used, " %s stands up.", npc->name);
    }
    bool can_act = !encounter->action_spent;
    if (can_act && !fighter->form.kind && npc->goal == TD_GOAL_SURVIVE && npc->hp <= npc->max_hp / 3 && !td_restrained(encounter, encounter->turn)) {
        const char *preferred = npc->rat && !strcmp(state->place, "Willowbank Granary") ? "Orchard Ditch" : "";
        char exit[TD_MAX_NAME + 1];
        if (!td_board_choose_exit(db, state, preferred, encounter, encounter->turn, exit, error)) {
            return false;
        }
        if (exit[0]) return escape(db, state, encounter, dice, exit, error);
    }
    bool called = false;
    if (can_act && !td_beast_rule(fighter) && !td_call_for_help(db, state, npc, dice, &called, error)) return false;
    if (called) return true;
    if (can_act && !fighter->form.kind && fighter->bonus != TD_BONUS_SPELL && npc->caster && npc->spell_slots[0]
        && td_fighter_range(fighter, victim) <= MISSILE_RANGE && td_actor_visible(encounter, fighter, victim)) {
        dice->npc_casting = true;
        return npc_cast(state, encounter, dice, 1, target, error);
    }
    TdSquare aim;
    if (can_act && !fighter->form.kind && fighter->bonus != TD_BONUS_SPELL && npc->caster && npc->spell_slots[2]
        && safe_fireball(encounter, target, &aim)) {
        dice->npc_casting = true;
        return cast_area_spell(state, encounter, dice, &fireball, 3, aim, error);
    }
    if (can_act && td_fighter_range(fighter, victim) <= MELEE_REACH && td_actor_line_of_effect(encounter, fighter, victim))
        return npc_melee(state, encounter, dice, target, error);
    if (npc->goal == TD_GOAL_HOLD) {
        snprintf(dice->result->message, sizeof dice->result->message, "%s holds position at %d,%d.",
                 npc->name, fighter->x, fighter->y);
        return true;
    }
    TdPath path;
    td_board_approach(state, encounter, encounter->turn, victim->x, victim->y, MELEE_REACH, true, &path);
    dice->watching_steps = true;
    if (!follow_path(state, encounter, dice, &path, false, false, error)) return false;
    dice->watching_steps = false;
    if (encounter->pending) {
        strcpy(dice->result->message,"Movement pauses for your reaction.");
        return true;
    }
    if (!fighter->active) {
        snprintf(dice->result->message, sizeof dice->result->message, "%s falls while moving.", npc->name);
        return true;
    }
    if (can_act && td_fighter_range(fighter, victim) <= MELEE_REACH && td_actor_line_of_effect(encounter, fighter, victim)) {
        return npc_melee(state, encounter, dice, target, error);
    }
    snprintf(dice->result->message, sizeof dice->result->message, "%s advances to %d,%d.",
             npc->name, fighter->x, fighter->y);
    return true;
}

static bool death_save(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error)
{
    if (state->hp || state->death_successes == 3) return td_fail(error, "You are not dying.");
    int face = td_play_die(dice, 20, error);
    if (!face) return false;
    if (face == 20) {
        TdHealingResult recovery = {.amount = 1};
        td_apply_combat_healing(state, encounter, 0, &recovery);
        if (recovery.blocked) {
            ++state->death_successes;
            snprintf(dice->result->message, sizeof dice->result->message,
                     "Death save 20. Chill Touch prevents the HP recovery. %d successes and %d failures.%s",
                     state->death_successes, state->death_failures, state->death_successes == 3 ? " You stabilize." : "");
            return true;
        }
    } else if (face >= 10) {
        ++state->death_successes;
    } else {
        state->death_failures += face == 1 ? 2 : 1;
        if (state->death_failures > 3) state->death_failures = 3;
    }
    snprintf(dice->result->message, sizeof dice->result->message,
             "Death save %d. %d successes and %d failures.%s",
             face, state->death_successes, state->death_failures,
             state->hp ? " You regain 1 HP." : state->death_successes == 3 ? " You stabilize."
             : state->death_failures == 3 ? " You die." : "");
    return true;
}

static bool recover(TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    if (state->hp || state->death_successes != 3) return td_fail(error, "Recovery requires a stable, unconscious actor.");
    int hours = td_play_die(dice, 4, error);
    if (!hours) return false;
    int elapsed = hours * 3600;
    if (state->seconds > INT32_MAX - elapsed) return td_fail(error, "The playtest clock reached its limit.");
    state->seconds += elapsed;
    TdHealingResult healing = {.amount = 1};
    td_apply_combat_healing(state, NULL, 0, &healing);
    snprintf(dice->result->message, sizeof dice->result->message,
             "You regain 1 HP after %d %s.", hours, hours == 1 ? "hour" : "hours");
    return true;
}

enum {
    FIGHT, ACTION_SURGE, SECOND_WIND, ATTACK, DUAL_ATTACK, OFFHAND, ENEMY_TURN, ENEMY_MELEE, WITHDRAW, ENEMY_ESCAPE, CAST, ENEMY_CAST,
    STEP, END_TURN, SHOOT, DISENGAGE, DEATH_SAVE, RECOVER, MOVE_BEAM, END_CONCENTRATION, DRINK, SHOVE,
    AIM_WIND, STAND, ENEMY_STAND, STEP_CAREFUL, SPREAD_BEARINGS, SPREAD_CALTROPS, BREAK_FREE, ENEMY_BREAK_FREE,
    OPEN_WATER, DOUSE_PROP, CALL_COMPANION, USE_ITEM, CHOOSE_DISEASE, INVESTIGATE_ILLUSION, TOUCH_ILLUSION, DISMISS_ILLUSION, FAMILIAR_STEP, HELP, NPC_HELP, HIDE, NPC_HIDE, SEARCH, NPC_SEARCH, CHAIN_ATTACK, FAMILIAR_FLY, FAMILIAR_VANISH, READY, RELEASE, PASS_READY, APPROACH, BREAK_CONTACT, ENCOUNTER_ACTIONS
};
static const char *const actions[ENCOUNTER_ACTIONS] = {
    "fight", "action-surge", "second-wind", "attack", "dual-attack", "offhand", "enemy-turn", "enemy-melee", "withdraw", "enemy-escape", "cast", "enemy-cast",
    "step", "end-turn", "shoot", "disengage", "death-save", "recover", "move-beam", "end-concentration", "drink", "shove",
    "aim-wind", "stand", "enemy-stand", "step-careful", "spread-bearings", "spread-caltrops", "break-free", "enemy-break-free",
    "open-water", "douse-prop", "call-companion", "use-item", "choose-disease",
    "npc-investigate", "npc-touch-image", "dismiss-illusion", "familiar-step", "help", "npc-help", "hide", "npc-hide", "search", "npc-search", "chain-attack", "familiar-fly", "familiar-vanish", "ready", "release", "pass-ready", "approach", "break-contact",
};

static int action_index(const char *action)
{
    if (!strcmp(action, "npc-turn")) return ENEMY_TURN;
    if (!strcmp(action, "npc-melee")) return ENEMY_MELEE;
    if (!strcmp(action, "npc-cast")) return ENEMY_CAST;
    for (int i = 0; i < ENCOUNTER_ACTIONS; ++i) if (!strcmp(action, actions[i])) return i;
    return -1;
}

bool td_encounter_action(const char *action) { return action_index(action) >= 0; }

static bool combat_help(const TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error)
{
    char ally_id[72], target_id[72], extra;
    if (sscanf(dice->command->target, "%71s %71s %c", ally_id, target_id, &extra) != 2
        || strlen(ally_id) > TD_MAX_ACTOR_ID + 7 || strlen(target_id) > TD_MAX_ACTOR_ID + 7)
        return td_fail(error, "Help requires an ally and an opposing target.");
    int source = encounter->turn;
    int ally = td_explicit_combat_target(state, encounter, ally_id);
    int target = td_explicit_combat_target(state, encounter, target_id);
    TdFighter *helper = &encounter->fighters[source];
    if (ally < 0 || ally == source || td_opposing_sides(encounter, source, ally))
        return td_fail(error, "Choose another active ally to help.");
    if (target < 0 || !td_opposing_sides(encounter, source, target))
        return td_fail(error, "Choose an active opponent to distract.");
    const TdFighter *enemy = &encounter->fighters[target];
    if (td_fighter_range(helper, enemy) > MELEE_REACH || !td_actor_line_of_effect(encounter, helper, enemy)
        || !td_actor_visible(encounter, helper, enemy))
        return td_fail(error, "Help requires a visible opponent within five feet and a clear path.");
    helper->help_ally = ally + 1;
    helper->help_target = target + 1;
    dice->help_given = true;
    snprintf(dice->result->message, sizeof dice->result->message,
             "Help grants advantage on the ally's first attack against that opponent before the helper's next turn.");
    return true;
}

static bool finish_action(sqlite3 *db, TdPlayState *state, TdEncounter *encounter,
                          TdPlayDice *dice, int seats, TdError *error)
{
    if (!encounter->count) {
        for (int i = 1; i < seats; ++i) {
            if (!end_companion(state, encounter, dice, i, "encounter-ended", error)) return false;
        }
    }
    for (int i = 0; i < encounter->count; ++i) {
        TdFighter *helper = &encounter->fighters[i];
        if (!helper->help_ally) continue;
        if (!helper->active || !encounter->fighters[helper->help_ally - 1].active
            || !encounter->fighters[helper->help_target - 1].active)
            helper->help_ally = helper->help_target = 0;
    }
    for (int i = 1; i < seats; ++i) {
        TdFighter *f = &encounter->fighters[i];
        if (f->npc.invisible && (!f->active || td_incapacitated(encounter, i))) f->npc.invisible = false;
    }
    if ((!encounter->count && !td_forms_prune(state, encounter, dice, seats, error))
        || !td_conditions_prune(state, encounter, dice, error)) return false;
    const TdFighter *player = &encounter->fighters[0];
    if (seats && player->active
        && !td_scene_sync_area(db, state->location_id, player->x, player->y, error)) return false;
    if (!encounter->count && seats && state->hp && player->active
        && !td_ammo_recover(db, dice, error)) return false;
    size_t used = strlen(dice->result->message);
    size_t available = sizeof dice->result->message - used;
    if (dice->sneak_damage) {
        int n = snprintf(dice->result->message + used, available,
                         " Sneak Attack adds %d before defenses.", dice->sneak_damage);
        if (n < 0 || (size_t)n >= available) return td_fail(error, "No room for Sneak Attack in the journal.");
        used += (size_t)n;
        available -= (size_t)n;
    }
    size_t reactions = strlen(dice->reactions);
    if (reactions >= available) return td_fail(error, "Could not fit all combat reactions in the journal.");
    memcpy(dice->result->message + used, dice->reactions, reactions + 1);
    for (int i = 1; i < seats; ++i) {
        const TdFighter *f = &encounter->fighters[i];
        if (!td_npc_update(db, &f->npc, error)
            || ((f->active || !strcmp(f->npc.location_id, state->location_id))
                && !td_scout_sync(db, &f->npc, f->x, f->y, !encounter->count, error))) return false;
    }
    if (state->concentration == TD_BLESS && !encounter->count) td_end_concentration(state);
    if (state->concentration == TD_HELD_SPELL && (!encounter->count || !encounter->ready[0]))
        td_end_concentration(state);
    if (td_readied_spell(encounter->ready) && td_active_concentration(state) != TD_HELD_SPELL) {
        encounter->ready[0] = 0;
        encounter->pending = TD_NO_PROMPT;
    }
    return td_encounter_save(db, encounter, error);
}

static bool hold_spell(sqlite3 *db, TdPlayState *state, TdEncounter *e, TdPlayDice *dice,
                       const ReadyPlan *p, TdError *error)
{
    if (td_beast_rule(e->fighters)) return td_fail(error,"This form cannot cast spells.");
    if (!td_player_spell_preparation(db,state,p->spell,error)) return false;
    if (p->level && e->fighters[0].bonus == TD_BONUS_SPELL)
        return td_fail(error,"You already cast a bonus-action spell.");
    if (p->level && !state->spell_slots[p->level-1])
        return td_fail(error,"No slot remains at that level.");
    dice->unseen_cast = td_active_concentration(state) == TD_INVISIBILITY;
    if (!td_condition_end_source(state,e,dice,0,"condition-concentration-ended",error)
        || !end_player_concentration(state,e,dice,error)) return false;
    td_load_refresh_combat(state,e,false);
    if (p->level) {
        --state->spell_slots[p->level-1];
        if (state->turn_flags & TD_RESOURCE_TURNS) state->turn_flags |= TD_BONUS_SPELL_LOCKED;
    }
    td_reveal(e,0);
    dice->cast_effect = TD_HELD_SPELL;
    dice->cast_target = td_combatant_ref(state,e,0);
    const char *name = p->direct ? p->direct->name : "Magic Missile";
    int stopped = counterspell(e,dice,name,p->level,error);
    if (stopped) {
        dice->cast_status = "countered";
        return stopped > 0;
    }
    state->concentration = TD_HELD_SPELL;
    state->concentration_until = INT32_MAX;
    dice->cast_status = "held";
    return true;
}

static bool ready_action(sqlite3 *db, TdPlayState *state, TdEncounter *e, TdPlayDice *dice, TdError *error)
{
    ReadyPlan p;
    const char *plan = dice->command->target;
    if (!parse_ready(plan,&p))
        return td_fail(error,"Use ready TRIGGER attack|shoot|step X,Y|cast SPELL [NPC_ID].");
    if (e->ready[0] || !td_reaction_available(e,0))
        return td_fail(error,"Ready needs an available reaction and no other readied action.");
    if (*p.spell) {
        if (!hold_spell(db,state,e,dice,&p,error)) return false;
        if (dice->countered) return true;
    }
    if (!strcmp(p.action,"shoot")) {
        TdWeaponCheck bow;
        bool tracking;
        TdInventoryItem arrow;
        if (!td_player_weapon_check(state,e,true,false,&bow,error) || !bow.eligible)
            return td_fail(error,"Ready a bow first.");
        if (!td_ammo_tracking(db,&tracking,error)
            || (tracking && !td_ammo_select_arrow(db,"",&arrow,&(int){0},error))) return false;
    }
    strcpy(e->ready,plan);
    snprintf(dice->result->message,sizeof dice->result->message,"Readied %s.",plan);
    return true;
}

/* Borrow the player's seat only for the shared action resolver. End-turn
 * effects, initiative and the interrupted actor's budget stay with that actor. */
static bool ready_choice(sqlite3 *db, TdPlayState *state, TdEncounter *e, TdPlayDice *dice,
                         bool release, TdError *error)
{
    ReadyPlan p;
    if (*dice->command->target || !e->pending || !parse_ready(e->ready,&p))
        return td_fail(error,"No matching reaction choice.");
    int seat = e->turn, seats = e->count;
    bool end = e->pending == TD_AFTER_ACTION;
    e->pending = TD_NO_PROMPT;
    if (!release) {
        strcpy(dice->result->message,"You let the trigger pass.");
    } else {
        if (!state->hp || !ready_sees(e) || !td_reaction_available(e,0) || td_incapacitated(e,0))
            return td_fail(error,"That reaction is unavailable.");
        TdFighter *player = e->fighters;
        player->reaction = false;
        e->ready[0] = 0;
        e->turn = 0;
        bool ok;
        if (*p.spell) {
            if (td_active_concentration(state) != TD_HELD_SPELL)
                return td_fail(error,"The readied spell has dissipated.");
            td_end_concentration(state);
            char request[2*TD_MAX_ACTOR_ID+2];
            snprintf(request,sizeof request,"%s %s",p.spell,e->fighters[seat].npc.id);
            dice->releasing_spell = true;
            ok = p.direct ? cast_target_spell(state,e,dice,p.direct,request,error)
                          : cast_missile(state,e,dice,e->fighters[seat].npc.id,p.level,error);
            dice->releasing_spell = false;
        } else if (!strcmp(p.action,"step")) {
            int old = player->remaining;
            player->remaining = td_fighter_speed(state,e,0);
            TdPath path;
            ok = td_board_step(state,e,0,p.x,p.y,false,&path,error)
                && follow_path(state,e,dice,&path,false,false,error);
            player->remaining = old;
            if (ok) snprintf(dice->result->message,sizeof dice->result->message,
                             "Readied movement ends at %d,%d.",player->x,player->y);
        } else {
            const TdGameCommand *original = dice->command;
            TdGameCommand strike = *original;
            strike.action = p.action;
            strike.target = e->fighters[seat].npc.id;
            dice->command = &strike;
            ok = player_weapon(db,state,e,dice,!strcmp(p.action,"shoot"),false,error);
            dice->command = original;
            td_reveal(e,0);
            if (td_active_concentration(state)==TD_INVISIBILITY) td_end_concentration(state);
        }
        e->turn = seat;
        if (!ok) return false;
    }
    if (end || !e->fighters[seat].active || !active_hostiles(e) || !state->hp) {
        if (!td_conditions_prune(state,e,dice,error) || !td_conditions_end_turn(state,e,dice,error)
            || !td_areas_end_turn(state,e,dice,error) || !advance_turn(db,state,e,dice,error)) return false;
    } else e->resuming = true;
    return finish_action(db,state,e,dice,seats,error);
}

/* Test resource eligibility. Range, terrain and targets are checked on use. */
static bool bonus_option(sqlite3 *db, const TdPlayState *state, const TdEncounter *encounter)
{
    const TdFighter *player = encounter->fighters;
    if (player->bonus != TD_BONUS_READY || player->form.kind) return false;
    if ((state->actor.character_class == TD_FIGHTER && !state->second_wind_spent)
        || (state->turn_flags & TD_OFFHAND_READY) || td_gust_active(state)
        || (td_active_concentration(state) == TD_HEX && state->mark.transfer)) return true;
    if (state->turn_flags & TD_BONUS_SPELL_LOCKED) return false;
    for (int level = 1; level <= 2; ++level) {
        unsigned bit = td_grant_bit(state, level == 1 ? "hex" : "misty-step");
        if (!bit) continue;
        int slot = state->profile->slot_level;
        if (!(state->spent_grants & bit) || (slot >= level && state->spell_slots[slot-1])) return true;
    }
    TdError probe = {0};
    if (state->spell_slots[0] && td_player_spell_preparation(db, state, "shield-of-faith", &probe)) return true;
    for (int i = 0; i < TD_SPELL_LEVELS; ++i)
        if (state->spell_slots[i] && (td_player_spell_preparation(db, state, "healing-word", &probe)
            || (i >= 2 && td_player_spell_preparation(db, state, "mass-healing-word", &probe)))) return true;
    return false;
}

/* A local board ends at a passage. A tactical board already spans the
 * areas, so leaving initiative there requires a separate decision. */
static bool leave_contact(sqlite3 *db, TdPlayState *state, TdEncounter *e, TdPlayDice *dice,
                          bool crossing, TdError *error)
{
    TdFighter *player = e->fighters;
    int here = e->area_at[player->y-1][player->x-1];
    if (!crossing && (!here || *dice->command->target))
        return td_fail(error,"Use break-contact without a target after crossing on a tactical map.");
    for (int i=1; i<e->count; ++i) {
        TdFighter *f = &e->fighters[i];
        if (!f->active) continue;
        if (!td_opposing_sides(e,0,i))
            return td_fail(error,"Resolve the other participants before leaving combat.");
        if (f->npc.goal != TD_GOAL_HOLD || f->npc.caster
            || (!crossing && here == e->area_at[f->y-1][f->x-1]))
            return td_fail(error,"Combat is still active across that passage.");
        if (!crossing && td_fighter_range(player,f)<=MELEE_REACH)
            return td_fail(error,"Move out of melee reach before breaking contact.");
    }
    if (crossing) {
        if (!leaving_reach(state,e,dice,NULL,player->disengaged,error)) return false;
        td_load_refresh_combat(state,e,false);
        if (!state->hp || !player->active || td_fighter_movement(e,0)<(player->prone ? 2 : 1)) {
            strcpy(dice->result->message,"You stop before crossing.");
            return true;
        }
        player->remaining -= player->prone ? 2 : 1;
    }
    for (int i=1; i<e->count; ++i) {
        TdFighter *f = &e->fighters[i];
        if (f->active && !td_scout_pin(db,f->npc.id,true,error)) return false;
    }
    if (crossing && !td_scene_approach(db,state,dice,error)) return false;
    if (!crossing) strcpy(dice->result->message,"You break contact.");
    dice->escaped = true;
    player->active = false; /* Same end-turn cleanup as a successful withdrawal. */
    return true;
}

static bool combat_approach(sqlite3 *db, TdPlayState *state, TdEncounter *e, TdPlayDice *dice,
                            TdError *error)
{
    int area, dx, dy;
    if (!td_scene_passage(db,state->location_id,dice->command->target,&area,&dx,&dy,error)) return false;
    TdFighter *player = e->fighters;
    if (area) {
        TdPath path;
        if (!td_board_enter_area(state,e,area,&path,error)
            || !follow_path(state,e,dice,&path,player->disengaged,false,error)) return false;
        snprintf(dice->result->message,sizeof dice->result->message,"Movement ends at %d,%d.",player->x,player->y);
        return true;
    }
    bool horizontal = dx && abs(dx)>=abs(dy) && player->x==(dx<0 ? 1 : TD_BOARD_WIDTH);
    bool vertical = dy && abs(dy)>=abs(dx) && player->y==(dy<0 ? 1 : TD_BOARD_HEIGHT);
    if (!horizontal && !vertical)
        return td_fail(error,"Step to the board edge facing that area before crossing.");
    if (td_fighter_movement(e,0)<(player->prone ? 2 : 1) || td_fear_sources(e,0))
        return td_fail(error,"You cannot cross with your current movement or conditions.");
    return leave_contact(db,state,e,dice,true,error);
}

static bool apply_action(TdCampaign *campaign, TdPlayState *state, TdEncounter *encounter,
                        TdPlayDice *dice, TdError *error)
{
    sqlite3 *db = campaign->db;
    int action = action_index(dice->command->action);
    const char *target = dice->command->target;
    bool npc_action = action == FAMILIAR_FLY || action == FAMILIAR_VANISH || action == NPC_SEARCH || action == NPC_HIDE || action == NPC_HELP || action == FAMILIAR_STEP || action == ENEMY_TURN || action == ENEMY_MELEE || action == ENEMY_CAST
        || action == ENEMY_ESCAPE || action == ENEMY_STAND || action == ENEMY_BREAK_FREE
        || action == INVESTIGATE_ILLUSION || action == TOUCH_ILLUSION;
    if ((action == INVESTIGATE_ILLUSION || action == TOUCH_ILLUSION || action == DISMISS_ILLUSION) && *target)
        return td_fail(error, "This action takes no target.");
    if (action == RELEASE || action == PASS_READY)
        return ready_choice(db,state,encounter,dice,action == RELEASE,error);
    if (encounter->pending) return td_fail(error,"Choose release or pass-ready first.");
    if (action == CHOOSE_DISEASE)
        return td_contagion_choose(db, state, encounter, dice, target, error);
    if ((action == DEATH_SAVE || action == RECOVER) && target[0]) {
        return td_fail(error, "This action takes no target or argument.");
    }
    if (!state->hp && !npc_action && action != DEATH_SAVE && action != RECOVER) {
        return td_fail(error, "Your actor is unconscious.");
    }
    if (!td_forms_prune(state, encounter, dice, encounter->count, error)) return false;
    if (action == END_CONCENTRATION) {
        if (target[0]) return td_fail(error, "End-concentration takes no argument.");
        TdConcentration effect = td_active_concentration(state);
        if (!effect) return td_fail(error, "You are not concentrating on a spell.");
        if (!end_player_concentration(state, encounter, dice, error)) return false;
        snprintf(dice->result->message, sizeof dice->result->message,
                 "You end concentration on %s.", td_concentration_name(effect));
        if (!encounter->count) return true;
        td_load_refresh_combat(state, encounter, false);
        return td_conditions_prune(state, encounter, dice, error) && td_encounter_save(db, encounter, error);
    }
    if (action == SECOND_WIND && !encounter->count) {
        if (!td_second_wind(campaign, state, encounter, dice, error)) return false;
        state->seconds += 6;
        return true;
    }
    if (!encounter->count && action == DRINK) {
        if (!td_drink_healing_potion(campaign, state, encounter, dice, error)) return false;
        state->seconds += 6;
        return true;
    }
    if (!encounter->count && action == RECOVER) return recover(state, dice, error);
    if (!encounter->count && action == DEATH_SAVE) {
        if (!death_save(state, encounter, dice, error)) return false;
        state->seconds += 6;
        return true;
    }
    if (action == FIGHT) {
        state->turn_flags = dice->command->legacy_turns ? 0 : TD_RESOURCE_TURNS;
        if (!begin_fight(db, state, encounter, dice, error) || !td_conditions_load(db, encounter, error)
            || !td_encounter_save(db, encounter, error)
            || !td_witness_opening(db, state, dice->command->id, error)) return false;
        int seats = encounter->count;
        return td_conditions_begin_turn(state, encounter, dice, error)
            && mindfire_at_turn_start(state, encounter, dice, error)
            && td_regeneration_turn(db, state, encounter, dice, error)
            && moonbeam_damage(state, encounter, dice, encounter->turn, false, NULL, error)
            && gust_at_turn_start(state, encounter, dice, error)
            && td_areas_start_turn(state, encounter, dice, error)
            && (encounter->fighters[encounter->turn].active || advance_turn(db, state, encounter, dice, error))
            && finish_action(db, state, encounter, dice, seats, error);
    }
    bool ends = true;
    if (action == DISMISS_ILLUSION && !encounter->count)
        return td_illusion_dismiss(state, encounter, dice, error);
    if (action == CAST && !encounter->count) return player_cast(db, state, encounter, dice, &ends, error);
    if (!encounter->count && (action == OPEN_WATER || action == DOUSE_PROP))
        return td_scene_apply(campaign, state, NULL, dice, error);
    if (!encounter->count && action == CALL_COMPANION)
        return td_fail(error, "A companion can join an active encounter.");
    if (!encounter->count || npc_action != (encounter->turn != 0)) {
        return td_fail(error, npc_action ? "It is not the opponent's turn." : "It is not your turn.");
    }
    bool spirit = npc_action && encounter->fighters[encounter->turn].npc.familiar_walk;
    if ((action == FAMILIAR_STEP || action == FAMILIAR_FLY || action == FAMILIAR_VANISH) && !spirit) return td_fail(error, "It is not the familiar's turn.");
    if (spirit && (action == ENEMY_MELEE || action == ENEMY_CAST || action == ENEMY_ESCAPE))
        return td_fail(error, "Familiar cannot take this action.");
    if ((action == ENEMY_TURN || action == END_TURN || action == DISENGAGE
         || action == STAND || action == ENEMY_STAND) && target[0]) {
        return td_fail(error, "This action takes no target or argument.");
    }
    if (action == SECOND_WIND && td_incapacitated(encounter, 0))
        return td_fail(error, "You cannot take bonus actions while incapacitated.");
    if (td_incapacitated(encounter, encounter->turn) && action != DEATH_SAVE) {
        const char *status = td_petrified(encounter, encounter->turn) ? "petrified"
            : td_paralyzed(encounter, encounter->turn) ? "paralyzed" : "incapacitated";
        if (action != END_TURN && action != ENEMY_TURN)
            return td_fail(error, "The %s combatant can only end their turn.", status);
        int seats = encounter->count;
        snprintf(dice->result->message, sizeof dice->result->message, "%s cannot act while %s.",
                 npc_action ? encounter->fighters[encounter->turn].npc.name : state->actor.name, status);
        return td_conditions_end_turn(state, encounter, dice, error)
            && td_areas_end_turn(state, encounter, dice, error) && advance_turn(db, state, encounter, dice, error)
            && finish_action(db, state, encounter, dice, seats, error);
    }
    if (td_beast_rule(&encounter->fighters[encounter->turn])
        && (action == CAST || action == ENEMY_CAST || action == DRINK || action == CALL_COMPANION
            || action == SPREAD_BEARINGS || action == SPREAD_CALTROPS || action == OPEN_WATER || action == DOUSE_PROP
            || action == USE_ITEM))
        return td_fail(error, "This form cannot cast spells, call for help, or use equipment.");
    const TdHealingSpell *heal = action == CAST || action == ENEMY_CAST ? healing_spell(target) : NULL;
    if (encounter->action_spent && action != OFFHAND && action != ACTION_SURGE && action != SECOND_WIND && action != APPROACH && action != BREAK_CONTACT && action != STEP && action != STEP_CAREFUL && action != END_TURN && action != DEATH_SAVE && action != AIM_WIND
        && action != ENEMY_TURN && action != STAND && action != ENEMY_STAND && !(heal && heal->bonus)
        && !(action == CAST && (misty_request(target) || hex_request(target) || !strcmp(target, "shield-of-faith"))))
        return td_fail(error, encounter->fighters[encounter->turn].disengaged
            ? "Disengage already used your action." : "You already spent your action. You can still move or end your turn.");
    if (npc_action && !spirit && !encounter->resuming && encounter->fighters[encounter->turn].bonus == TD_BONUS_READY) encounter->fighters[encounter->turn].reaction = true;
    bool ok;
    switch (action) {
        case APPROACH:
            ok = combat_approach(db,state,encounter,dice,error);
            ends = dice->escaped;
            break;
        case BREAK_CONTACT:
            ok = leave_contact(db,state,encounter,dice,false,error);
            break;
        case READY:
            ok = ready_action(db,state,encounter,dice,error);
            break;
        case CALL_COMPANION:
            ok = call_companion(db, state, encounter, dice, error);
            break;
        case OFFHAND:
        case DUAL_ATTACK: {
            TdFighter *player = &encounter->fighters[0];
            if (player->bonus != TD_BONUS_READY)
                return td_fail(error, "This needs your action and bonus action.");
            TdWeaponCheck off;
            if (!td_hand_weapon_check(state, encounter, true, false, false, &off, error)) return false;
            int seat = td_explicit_combat_target(state, encounter, target);
            if (seat <= 0 || encounter->tracks[0][seat].hidden || !td_actor_visible(encounter, player, &encounter->fighters[seat]))
                return td_fail(error, "Choose one visible foe for both attacks.");
            if (action == OFFHAND) {
                if (!(state->turn_flags & TD_OFFHAND_READY))
                    return td_fail(error, "Attack with your main light weapon first.");
                player->bonus = TD_BONUS_USED;
                ends = false;
                ok = player_weapon(db, state, encounter, dice, false, true, error);
                break;
            }
            if (!player_weapon(db, state, encounter, dice, false, false, error)) return false;
            ok = true;
            if (!encounter->fighters[seat].active || !state->hp) break;
            if (td_active_concentration(state) == TD_INVISIBILITY) td_end_concentration(state);
            player->bonus = TD_BONUS_USED;
            ok = player_weapon(db, state, encounter, dice, false, true, error);
            break;
        }
        case ATTACK:
        case SHOOT:
            ok = player_weapon(db, state, encounter, dice, action == SHOOT, false, error);
            break;
        case INVESTIGATE_ILLUSION:
        case TOUCH_ILLUSION:
            ok = td_illusion_examine(state, encounter, dice, action == TOUCH_ILLUSION, error);
            break;
        case DISMISS_ILLUSION:
            ok = td_illusion_dismiss(state, encounter, dice, error);
            break;
        case CAST: {
            bool bonus = (heal && heal->bonus) || misty_request(target) ||
                (hex_request(target) && target[3] != '-') || !strcmp(target, "shield-of-faith");
            if (bonus && (state->turn_flags & TD_BONUS_SPELL_LOCKED))
                return td_fail(error, "You already cast a leveled action spell this turn.");
            ok = player_cast(db, state, encounter, dice, &ends, error);
            const TdTargetSpell *direct = target_spell(target);
            if (ok && ends && (state->turn_flags & TD_RESOURCE_TURNS) &&
                (!direct || direct->min_slot) && strncmp(target, "minor-illusion ", 15))
                state->turn_flags |= TD_BONUS_SPELL_LOCKED;
            break;
        }
        case OPEN_WATER:
        case DOUSE_PROP:
            ok = td_scene_apply(campaign, state, encounter, dice, error);
            break;
        case SHOVE:
            ok = player_shove(campaign, state, encounter, dice, error);
            if (ok) encounter->action_spent = true;
            ends = false;
            break;
        case ACTION_SURGE:
            if (*target || !can_surge(state, encounter))
                return td_fail(error, "Action Surge takes no target and requires a level 2+ Fighter with a spent action and an unused surge.");
            state->action_surge_spent = true;
            encounter->action_spent = false;
            ends = false;
            ok = true;
            snprintf(dice->result->message, sizeof dice->result->message,
                     "You use Action Surge. You have one more action this turn.");
            break;
        case SECOND_WIND:
            ok = td_second_wind(campaign, state, encounter, dice, error);
            ends = false;
            break;
        case DRINK:
            ok = td_drink_healing_potion(campaign, state, encounter, dice, error);
            if (ok) {
                encounter->action_spent = true;
                ends = false;
            }
            break;
        case USE_ITEM:
            ok = use_area_item(campaign, state, encounter, dice, error);
            if (ok) encounter->action_spent = true;
            ends = false;
            break;
        case MOVE_BEAM: ok = move_moonbeam(state, encounter, dice, error); break;
        case AIM_WIND:
            ok = aim_gust(state, encounter, dice, error);
            ends = false;
            break;
        case STAND:
        case ENEMY_STAND:
            ok = stand_up(state, encounter, dice, encounter->turn, error);
            if (ok) snprintf(dice->result->message, sizeof dice->result->message, "%s %s up using %d feet of movement.",
                             npc_action ? encounter->fighters[encounter->turn].npc.name : "You",
                             npc_action ? "stands" : "stand", dice->stood_feet);
            ends = false;
            break;
        case BREAK_FREE:
        case ENEMY_BREAK_FREE:
            ok = td_area_break_free(state, encounter, dice, target, error);
            ends = false;
            break;
        case CHAIN_ATTACK:
            ok = td_chain_attack(db, state, encounter, dice, error);
            break;
        case SEARCH:
        case NPC_SEARCH:
            ok = td_search(campaign, state, encounter, dice, error);
            break;
        case HIDE:
        case NPC_HIDE:
            ok = td_hide(campaign, state, encounter, dice, error);
            break;
        case HELP:
        case NPC_HELP:
            ok = combat_help(state, encounter, dice, error);
            break;
        case FAMILIAR_VANISH: {
            TdFighter *f = &encounter->fighters[encounter->turn];
            if (*target || !state->profile || !state->profile->familiar_invisibility
                || f->form.kind || f->npc.invisible)
                return td_fail(error, "A visible familiar with Invisibility can vanish without a target.");
            f->npc.invisible = true;
            dice->familiar_event = "vanish";
            snprintf(dice->result->message, sizeof dice->result->message, "The familiar turns invisible.");
            ok = true;
            break;
        }
        case FAMILIAR_FLY:
        case FAMILIAR_STEP: {
            int x, y;
            TdPath path;
            TdFighter *f = &encounter->fighters[encounter->turn];
            if (!parse_square(target, &x, &y)) return td_fail(error, "Use familiar-step or familiar-fly with X,Y.");
            if (action == FAMILIAR_FLY) {
                if (!td_flight_speed(state, f) || f->prone) return td_fail(error, "This familiar cannot fly now.");
                f->flying = true;
            }
            ok = td_board_step(state, encounter, encounter->turn, x, y, false, &path, error)
                && follow_path(state, encounter, dice, &path, false, false, error);
            f->flying = f->landing = false;
            ends = !encounter->fighters[encounter->turn].active || !state->hp;
            if (ok) snprintf(dice->result->message, sizeof dice->result->message, "Familiar movement resolved.");
            break;
        }
        case ENEMY_TURN:
            if (spirit) {
                snprintf(dice->result->message, sizeof dice->result->message, "Your familiar ends its turn.");
                ok = true;
            } else ok = npc_decide(db, state, encounter, dice, error);
            break;
        case ENEMY_MELEE: {
            if (strchr(target, ',')) {
                int victim;
                if (!parse_square(target, &dice->guess.x, &dice->guess.y))
                    return td_fail(error, "Use X,Y for a guessed melee target.");
                if (!guessed_opponent(state, encounter, dice, MELEE_REACH, &victim, error)) return false;
                ok = victim < 0 ? miss_square(state, encounter, dice, error)
                    : npc_melee(state, encounter, dice, victim, error);
                dice->guess_hit = ok && dice->melee.hit;
                if (ok && !dice->guess_hit) {
                    dice->melee = (TdMeleeReceipt){0};
                    snprintf(dice->result->message, sizeof dice->result->message, "Attack misses.");
                }
            } else {
                int victim = td_npc_attack_target(state, encounter, target, error);
                ok = victim >= 0 && npc_melee(state, encounter, dice, victim, error);
            }
            break;
        }
        case ENEMY_CAST: {
            const TdAreaSpell *area = area_spell(target);
            const TdZoneRule *cloud = td_zone_spell(target);
            const TdTargetSpell *direct = target_spell(target);
            const TdSaveConditionSpell *condition_spell = save_condition_spell(target);
            const TdRestorationSpell *restoration = restoration_spell(target);
            if (encounter->fighters[encounter->turn].bonus == TD_BONUS_SPELL
                && !(direct && !direct->min_slot) && !(heal && heal->bonus))
                return td_fail(error, "The opponent already cast a bonus-action spell this turn.");
            if (!strcmp(target, "magic-missile") || !strcmp(target, "magic-missile@3")) {
                int victim = td_npc_attack_target(state, encounter, "", error);
                ok = victim >= 0 && npc_cast(state, encounter, dice, strchr(target, '@') ? 3 : 1, victim, error);
            } else if (is_polymorph(target)) ok = cast_polymorph(db, state, encounter, dice, target, error);
            else if (heal) ok = cast_healing_spell(state, encounter, dice, heal, target, &ends, error);
            else if (restoration) ok = cast_restoration(db, state, encounter, dice, restoration, target, error);
            else if (condition_spell) ok = cast_save_condition(state, encounter, dice, condition_spell, target, error);
            else if (direct) ok = cast_target_spell(state, encounter, dice, direct, target, error);
            else if (cloud) ok = cast_zone(db, state, encounter, dice, cloud, target, error);
            else if (area) {
                ok = cast_area_request(state, encounter, dice, area, target, error);
            } else {
                return td_fail(error, "Use enemy-cast with a supported spell, including X,Y for area spells.");
            }
            break;
        }
        case WITHDRAW:
        case ENEMY_ESCAPE: ok = escape(db, state, encounter, dice, target, error); break;
        case SPREAD_BEARINGS:
        case SPREAD_CALTROPS:
            ok = spread_ground_gear(campaign, state, encounter, dice, target,
                                    action == SPREAD_CALTROPS ? &caltrops : &bearings, error);
            break;
        case STEP:
        case STEP_CAREFUL: {
            bool careful = action == STEP_CAREFUL;
            int x, y;
            if (!parse_square(target, &x, &y)) {
                return td_fail(error, "Use step X,Y to move to a square.");
            }
            TdPath path;
            TdFighter *player = &encounter->fighters[0];
            ok = td_board_step(state, encounter, 0, x, y, careful, &path, error)
                && follow_path(state, encounter, dice, &path, player->disengaged, careful, error);
            if (ok && state->hp) snprintf(dice->result->message, sizeof dice->result->message,
                "You move to %d,%d with %d feet left.", player->x, player->y, td_fighter_movement(encounter, 0) * 5);
            else if (ok) snprintf(dice->result->message, sizeof dice->result->message,
                "You fall at %d,%d before reaching your destination.", player->x, player->y);
            ends = !state->hp;
            break;
        }
        case DISENGAGE:
            if (encounter->fighters[0].disengaged) return td_fail(error, "You already disengaged this turn.");
            encounter->action_spent = true;
            encounter->fighters[0].disengaged = true;
            snprintf(dice->result->message, sizeof dice->result->message,
                     "You disengage. Your movement will not provoke this turn.");
            ends = false;
            ok = true;
            break;
        case END_TURN:
            snprintf(dice->result->message, sizeof dice->result->message, "You end your turn.");
            ok = true;
            break;
        case DEATH_SAVE:
            ok = death_save(state, encounter, dice, error);
            ends = !state->hp;
            break;
        default: return td_fail(error, "Unknown encounter action.");
    }
    if (!ok) return false;
    dice->protect = false;
    if (encounter->ready[0] && (!state->hp || !encounter->fighters[0].reaction))
        encounter->ready[0] = 0;
    if (npc_action && ends && !encounter->pending && encounter->ready[0]) {
        const char *event = action == ENEMY_CAST || dice->npc_casting ? "cast"
                          : action == ENEMY_MELEE || dice->npc_striking ? "attack" : NULL;
        if (event && ready_matches(state,encounter,event,false,false)) encounter->pending = TD_AFTER_ACTION;
    }
    if (encounter->pending) ends = false;
    if (action == ATTACK || action == DUAL_ATTACK || action == OFFHAND || action == SHOOT || action == SHOVE) td_reveal(encounter, 0);
    if ((action == ATTACK || action == DUAL_ATTACK || action == OFFHAND || action == SHOOT || action == SHOVE
         || (action == CAST && dice->cast_effect != TD_INVISIBILITY))
        && td_active_concentration(state) == TD_INVISIBILITY) td_end_concentration(state);
    if (!npc_action && (state->turn_flags & TD_RESOURCE_TURNS)
        && action != END_TURN && action != WITHDRAW && action != DEATH_SAVE) {
        if (ends) encounter->action_spent = true;
        if (action == ATTACK || action == DUAL_ATTACK) {
            TdWeaponCheck off;
            TdError probe = {0};
            if (td_hand_weapon_check(state, encounter, true, false, false, &off, &probe))
                state->turn_flags |= TD_OFFHAND_READY;
        }
        ends = !state->hp || !encounter->fighters[0].active || !active_hostiles(encounter)
            || (encounter->action_spent && !can_surge(state, encounter)
                && !td_fighter_movement(encounter, 0) && !bonus_option(db, state, encounter));
    }
    int seats = encounter->count;
    return (!ends || (td_conditions_prune(state, encounter, dice, error)
                     && td_conditions_end_turn(state, encounter, dice, error)
                     && td_areas_end_turn(state, encounter, dice, error)
                     && advance_turn(db, state, encounter, dice, error)))
        && finish_action(db, state, encounter, dice, seats, error);
}

/* Opt in before resolving this NPC command. The original request remains
 * the replay key and no standing reaction policy survives the action. */
bool td_encounter_apply(TdCampaign *campaign, TdPlayState *state, TdEncounter *encounter,
                        TdPlayDice *dice, TdError *error)
{
    int action = action_index(dice->command->action);
    const char *target = dice->command->target;
    if ((action != ENEMY_TURN && action != ENEMY_MELEE && action != ENEMY_CAST)
        || (strcmp(target, "--protect") && strncmp(target, "--protect ", 10)))
        return apply_action(campaign, state, encounter, dice, error);
    if (!encounter->count || !state->hp || state->actor.style != TD_PROTECTION
        || !state->actor.shield || encounter->fighters[0].form.kind
        || !td_reaction_available(encounter, 0) || td_incapacitated(encounter, 0))
        return td_fail(error, "Protection requires a shield and an available reaction.");
    const TdGameCommand *original = dice->command;
    TdGameCommand inner = *original;
    inner.target = target + (target[9] ? 10 : 9);
    dice->command = &inner;
    dice->protect = true;
    bool ok = apply_action(campaign, state, encounter, dice, error);
    dice->command = original;
    dice->protect = false;
    return ok;
}
