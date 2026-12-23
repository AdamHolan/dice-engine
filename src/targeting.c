#include "game_internal.h"

#include <stdio.h>
#include <string.h>

TdCombatSide td_combat_side(const TdEncounter *encounter, int seat)
{
    return seat ? encounter->fighters[seat].npc.side : TD_SIDE_PARTY;
}

bool td_opposing_sides(const TdEncounter *encounter, int first, int second)
{
    return td_combat_side(encounter, first) != td_combat_side(encounter, second);
}

int td_explicit_combat_target(const TdPlayState *state, const TdEncounter *encounter, const char *id)
{
    if (!strncmp(id, "player:", 7))
        return encounter->fighters[0].active && !strcmp(id + 7, state->actor.id) ? 0 : -1;
    if (!strncmp(id, "npc:", 4)) id += 4;
    for (int i = 1; i < encounter->count; ++i) {
        if (encounter->fighters[i].active && !strcmp(encounter->fighters[i].npc.id, id)) return i;
    }
    return -1;
}

int td_opponent_target(const TdPlayState *state, const TdEncounter *encounter, const char *id, TdError *error)
{
    if (id[0]) {
        int seat = td_explicit_combat_target(state, encounter, id);
        if (seat >= 0 && td_opposing_sides(encounter, 0, seat)) {
            if (!encounter->tracks[0][seat].hidden) return seat;
            td_fail(error, "The opponent's position is unknown.");
            return -1;
        }
        const char *target_id = id;
        TdActorKind kind = TD_NPC_ACTOR;
        if (!strncmp(target_id, "player:", 7)) { kind = TD_PLAYER_ACTOR; target_id += 7; }
        else if (!strncmp(target_id, "npc:", 4)) target_id += 4;
        if (td_valid_id(target_id)) {
            TdTargetRef ref = {.kind = TD_TARGET_ACTOR, .actor = {.kind = kind}};
            snprintf(ref.actor.id, sizeof ref.actor.id, "%s", target_id);
            TdTargetRejection reason = TD_TARGET_REJECT_NOT_FOUND;
            if (seat >= 0) reason = TD_TARGET_REJECT_SAME_SIDE;
            else for (int i = 1; i < encounter->count; ++i)
                if (!strcmp(encounter->fighters[i].npc.id, target_id)) { reason = TD_TARGET_REJECT_NOT_ACTIVE; break; }
            td_error_set_target_candidate(error, &ref, reason);
        }
        td_fail(error, seat >= 0 ? "That combatant is on your side." : "That opponent is not active in this encounter.");
        return -1;
    }
    int found = -1;
    for (int i = 1; i < encounter->count; ++i) {
        if (!encounter->fighters[i].active || !td_opposing_sides(encounter, 0, i) || encounter->tracks[0][i].hidden) continue;
        if (found >= 0) {
            td_fail(error, "Name the opponent's ID when more than one is active.");
            return -1;
        }
        found = i;
    }
    if (found < 0) td_fail(error, "That opponent is not active in this encounter.");
    return found;
}

int td_fighter_range(const TdFighter *a, const TdFighter *b)
{
    return td_board_distance(a->x, a->y, b->x, b->y);
}

int td_closest_opponent(const TdPlayState *state, const TdEncounter *encounter, int source, bool allow_downed)
{
    int best = -1;
    for (int i = 0; i < encounter->count; ++i) {
        if (!encounter->fighters[i].active || encounter->tracks[source][i].hidden || !td_opposing_sides(encounter, source, i)
            || (!i && !state->hp && !allow_downed)) continue;
        if (best < 0 || td_fighter_range(&encounter->fighters[source], &encounter->fighters[i])
            < td_fighter_range(&encounter->fighters[source], &encounter->fighters[best])) best = i;
    }
    return best;
}

int td_npc_attack_target(const TdPlayState *state, const TdEncounter *encounter,
                             const char *id, TdError *error)
{
    int source = encounter->turn;
    int seat = *id ? td_explicit_combat_target(state, encounter, id)
        : td_closest_opponent(state, encounter, source, true);
    if (seat >= 0 && td_opposing_sides(encounter, source, seat)) {
        if (!encounter->tracks[source][seat].hidden) return seat;
        td_fail(error, "The opponent's position is unknown.");
        return -1;
    }
    if (*id) {
        const char *target_id = id;
        TdActorKind kind = TD_NPC_ACTOR;
        if (!strncmp(target_id, "player:", 7)) { kind = TD_PLAYER_ACTOR; target_id += 7; }
        else if (!strncmp(target_id, "npc:", 4)) target_id += 4;
        if (td_valid_id(target_id)) {
            TdTargetRef ref = {.kind = TD_TARGET_ACTOR, .actor = {.kind = kind}};
            snprintf(ref.actor.id, sizeof ref.actor.id, "%s", target_id);
            TdTargetRejection reason = seat >= 0 ? TD_TARGET_REJECT_SAME_SIDE : TD_TARGET_REJECT_NOT_FOUND;
            for (int i = 1; seat < 0 && i < encounter->count; ++i)
                if (!strcmp(encounter->fighters[i].npc.id, target_id)) { reason = TD_TARGET_REJECT_NOT_ACTIVE; break; }
            td_error_set_target_candidate(error, &ref, reason);
        }
    }
    td_fail(error, seat >= 0 ? "That combatant is on the same side." : "Name an active opposing combatant.");
    return -1;
}

bool td_actor_visible(const TdEncounter *encounter, const TdFighter *a, const TdFighter *b)
{
    if (a != b && b->npc.invisible) return false;
    if (a != b && b == encounter->fighters && encounter->player_state
        && td_active_concentration(encounter->player_state) == TD_INVISIBILITY) return false;
    int seat = (int)(a - encounter->fighters);
    if (seat >= 0 && seat < encounter->count
        && td_contagion_disease(encounter, seat) == TD_BLINDING_SICKNESS) return false;
    return td_board_sight(encounter, seat, b->x, b->y);
}


bool td_actor_line_of_effect(const TdEncounter *encounter, const TdFighter *a, const TdFighter *b)
{
    return td_board_line_of_effect(encounter, a->x, a->y, b->x, b->y);
}

static int encounter_seat_for_ref(const TdPlayState *state, const TdEncounter *encounter, TdActorRef actor)
{
    if (actor.kind == TD_PLAYER_ACTOR)
        return encounter->count && encounter->fighters[0].active
            && !strcmp(actor.id, state->actor.id) ? 0 : -1;
    if (actor.kind != TD_NPC_ACTOR) return -1;
    for (int i = 1; i < encounter->count; ++i) {
        if (encounter->fighters[i].active && !strcmp(actor.id, encounter->fighters[i].npc.id)) return i;
    }
    return -1;
}

bool td_actor_target_facts(const TdPlayState *state, const TdEncounter *encounter,
                           TdActorRef source, TdActorRef target, int range_cells,
                           TdActorTargetFacts *facts, TdError *error)
{
    if (!state || !encounter || !facts || range_cells < 0)
        return td_fail(error, "An actor-target query needs a current encounter, references, and nonnegative range.");
    int source_seat = encounter_seat_for_ref(state, encounter, source);
    int target_seat = encounter_seat_for_ref(state, encounter, target);
    if (source_seat < 0 || target_seat < 0)
        return td_fail(error, "An actor-target query contains a stale encounter reference.");
    const TdFighter *from = &encounter->fighters[source_seat];
    const TdFighter *to = &encounter->fighters[target_seat];
    TdTargetGeometryCheck geometry;
    if (!td_target_geometry_check(encounter, (TdSquare){from->x, from->y}, (TdSquare){to->x, to->y},
                               range_cells, false, &geometry, error)) return false;
    *facts = (TdActorTargetFacts){
        .distance_cells = geometry.distance_cells,
        .within_range = geometry.within_range,
        .line_of_effect = geometry.line_of_effect,
        .visible = td_actor_visible(encounter, from, to),
    };
    return true;
}

bool td_actor_target_type_eligible(const TdPlayState *state, const TdEncounter *encounter,
                                  TdActorRef target, TdRuleTargetPolicy policy,
                                  bool *eligible, TdError *error)
{
    if (!state || !encounter || !eligible
        || policy < TD_RULE_TARGET_ACTIVE_CREATURE || policy > TD_RULE_TARGET_INTELLIGENCE_OVER_4)
        return td_fail(error, "A target-type query needs a current encounter, target, and supported policy.");
    int seat = encounter_seat_for_ref(state, encounter, target);
    if (seat < 0) return td_fail(error, "A target-type query contains a stale encounter reference.");
    const TdFighter *fighter = &encounter->fighters[seat];
    bool active_creature = fighter->active && (seat || state->hp > 0);
    bool humanoid = !td_beast_rule(fighter) && (seat ? !fighter->npc.rat : state->hp > 0);
    bool intelligence_over_four = seat ? !fighter->npc.rat && !td_beast_rule(fighter)
        : state->actor.ability[TD_INT] > 4;
    *eligible = policy == TD_RULE_TARGET_ACTIVE_CREATURE ? active_creature
        : policy == TD_RULE_TARGET_ACTIVE_HUMANOID ? active_creature && humanoid
        : active_creature && intelligence_over_four;
    return true;
}

bool td_actor_target_check(const TdPlayState *state, const TdEncounter *encounter,
                           TdActorRef source, TdActorRef target, int range_cells,
                           TdTargetRelation relation, bool require_line_of_effect, bool require_visible,
                           bool check_type, TdRuleTargetPolicy type_policy,
                           TdActorTargetCheck *check, TdError *error)
{
    if (!check) return td_fail(error, "An actor-target check needs an output value.");
    memset(check, 0, sizeof *check);
    if (!td_actor_target_facts(state, encounter, source, target, range_cells, &check->facts, error))
        return false;
    int source_seat = encounter_seat_for_ref(state, encounter, source);
    int target_seat = encounter_seat_for_ref(state, encounter, target);
    bool opposing = td_opposing_sides(encounter, source_seat, target_seat);
    if (opposing && encounter->tracks[source_seat][target_seat].hidden)
        check->rejection = TD_TARGET_REJECT_NOT_VISIBLE;
    else if (relation == TD_TARGET_RELATION_OPPOSING && !opposing)
        check->rejection = TD_TARGET_REJECT_SAME_SIDE;
    else if (relation == TD_TARGET_RELATION_SAME_SIDE && opposing)
        check->rejection = TD_TARGET_REJECT_OPPOSING_SIDE;
    else if (check_type) {
        bool eligible;
        if (!td_actor_target_type_eligible(state, encounter, target, type_policy, &eligible, error))
            return false;
        if (!eligible) check->rejection = TD_TARGET_REJECT_WRONG_TYPE;
    }
    if (check->rejection == TD_TARGET_REJECT_NONE && !check->facts.within_range)
        check->rejection = TD_TARGET_REJECT_OUT_OF_RANGE;
    if (check->rejection == TD_TARGET_REJECT_NONE && require_line_of_effect
        && !check->facts.line_of_effect)
        check->rejection = TD_TARGET_REJECT_NO_LINE_OF_EFFECT;
    if (check->rejection == TD_TARGET_REJECT_NONE && require_visible && !check->facts.visible)
        check->rejection = TD_TARGET_REJECT_NOT_VISIBLE;
    check->eligible = check->rejection == TD_TARGET_REJECT_NONE;
    if (!check->eligible) {
        TdTargetRef rejected = {.kind = TD_TARGET_ACTOR, .actor = target};
        td_error_set_target_candidate(error, &rejected, check->rejection);
    }
    return true;
}

bool td_target_check(sqlite3 *db, const TdPlayState *state, const TdEncounter *encounter,
                     TdActorRef source, TdTargetRef target, TdTargetPolicy policy,
                     TdTargetCheck *check, TdError *error)
{
    if (!state || !encounter || !check || policy.range_cells < 0)
        return td_fail(error, "A target check needs state, encounter, output and nonnegative range.");
    *check = (TdTargetCheck){0};
    if (target.kind == TD_TARGET_ACTOR) {
        if (policy.require_open_square) return td_fail(error, "Actor targeting does not support open-square policy.");
        if (policy.relation < TD_TARGET_RELATION_ANY || policy.relation > TD_TARGET_RELATION_SAME_SIDE)
            return td_fail(error, "Actor targeting contains an unsupported side-relation policy.");
        TdTargetRelation relation = policy.require_opposing
            ? TD_TARGET_RELATION_OPPOSING : policy.relation;
        TdActorTargetCheck actor;
        if (!td_actor_target_check(state, encounter, source, target.actor, policy.range_cells,
                relation, policy.require_line_of_effect, policy.require_visible,
                policy.check_type, policy.type_policy, &actor, error)) return false;
        check->facts = actor.facts;
        check->rejection = actor.rejection;
        check->eligible = actor.eligible;
        return true;
    }
    if (target.kind != TD_TARGET_PROP && target.kind != TD_TARGET_POINT)
        return td_fail(error, "Unsupported target kind.");
    if (policy.relation != TD_TARGET_RELATION_ANY || policy.require_opposing || policy.check_type || policy.require_visible)
        return td_fail(error, "Non-actor target policy contains unsupported actor constraints.");
    int seat = encounter_seat_for_ref(state, encounter, source);
    if (seat < 0) return td_fail(error, "A target check contains a stale source reference.");
    if (strcmp(target.scene, state->location_id))
        return td_fail(error, "A target check refers to another scene.");
    TdSquare point = {target.x, target.y};
    if (target.kind == TD_TARGET_PROP) {
        if (policy.require_open_square) return td_fail(error, "Prop targeting does not support open-square policy.");
        TdPropTargetCheck prop;
        if (!td_scene_damage_target_check(db, state, target.id, &prop, error)) return false;
        check->prop = prop.prop;
        check->rejection = prop.rejection;
        if (!prop.eligible) goto finished;
        point = (TdSquare){prop.prop.x, prop.prop.y};
    }
    TdTargetGeometryCheck geometry;
    const TdFighter *from = &encounter->fighters[seat];
    if (!td_target_geometry_check(encounter, (TdSquare){from->x, from->y}, point, policy.range_cells,
                                  policy.require_open_square, &geometry, error)) return false;
    check->facts = (TdActorTargetFacts){.distance_cells = geometry.distance_cells,
        .within_range = geometry.within_range, .line_of_effect = geometry.line_of_effect};
    if (geometry.rejection == TD_TARGET_REJECT_NOT_TARGETABLE) check->rejection = geometry.rejection;
    else if (!geometry.within_range) check->rejection = TD_TARGET_REJECT_OUT_OF_RANGE;
    else if ((policy.require_line_of_effect && !geometry.line_of_effect)
             || (target.kind == TD_TARGET_PROP && !encounter->area_at[point.y - 1][point.x - 1]))
        check->rejection = TD_TARGET_REJECT_NO_LINE_OF_EFFECT;
finished:
    check->eligible = check->rejection == TD_TARGET_REJECT_NONE;
    if (!check->eligible) td_error_set_target_candidate(error, &target, check->rejection);
    return true;
}
