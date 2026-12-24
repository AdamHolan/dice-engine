#include "game_internal.h"

#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

static bool select_two_targets(TdRuleFrame *frame, TdError *error)
{
    (void)error;
    frame->area_targets[0] = 1;
    frame->area_targets[1] = 2;
    frame->area_target_count = 2;
    return true;
}

static bool save_fixture_target(TdRuleFrame *frame, TdError *error)
{
    (void)error;
    frame->spell_save->rolled = true;
    frame->spell_save->total = 1;
    frame->spell_save->saved = false;
    return true;
}

static bool resolve_fixture_damage(TdRuleFrame *frame, TdError *error)
{
    (void)error;
    frame->spell_save->damage = frame->spell_save->pool + frame->spell_save->second_pool;
    return true;
}

static int count_events(const char *events, const char *needle)
{
    int count = 0;
    for (const char *at = events; (at = strstr(at, needle)); ++at) ++count;
    return count;
}

static void test_area_pool_scope(TdRulePoolScope scope, const int *faces, size_t face_count,
                                 int expected_first, int expected_second, size_t expected_dice,
                                 int expected_pool_receipts)
{
    TdGameCommand command = {.face_count = face_count};
    memcpy(command.faces, faces, face_count * sizeof faces[0]);
    TdGameResult result = {0};
    TdPlayDice dice = {.command = &command, .result = &result};
    TdPlayState state = {0};
    snprintf(state.actor.id, sizeof state.actor.id, "worker");
    TdEncounter encounter = {.count = 3};
    snprintf(encounter.fighters[1].npc.id, sizeof encounter.fighters[1].npc.id, "first");
    snprintf(encounter.fighters[2].npc.id, sizeof encounter.fighters[2].npc.id, "second");
    const TdRuleProgram rule = {
        .kind = TD_RULE_AREA_TRIGGER_SPELL, .id = "scope-fixture", .pool_scope = scope,
        .step_count = 4,
        .steps = {
            {.op = TD_RULE_SELECT_AREA_TARGETS}, {.op = TD_RULE_AREA_SAVING_THROWS},
            {.op = TD_RULE_ROLL_POOL}, {.op = TD_RULE_RESOLVE_AREA_DAMAGE},
        },
    };
    TdRuleFrame frame = {
        .state = &state, .encounter = &encounter, .dice = &dice, .source = 0, .target = -1,
        .area_rule = &rule, .count = 2, .sides = 6,
        .select_area_targets = select_two_targets, .roll_area_save = save_fixture_target,
        .resolve_area_damage = resolve_fixture_damage,
    };
    TdError error = {0};
    assert(td_rule_execute(&rule, &frame, &error));
    assert(dice.next == expected_dice);
    assert(dice.area_cast.hits[0].pool == expected_first);
    assert(dice.area_cast.hits[1].pool == expected_second);
    assert(dice.area_cast.hits[0].pool_group_count == 1);
    assert(dice.area_cast.hits[1].pool_group_count == 1);
    assert(dice.area_cast.hits[0].pool_groups[0].first_die == 0);
    assert(dice.area_cast.hits[0].pool_groups[0].count == 2);
    assert(dice.area_cast.hits[0].pool_groups[0].sides == 6);
    assert(dice.area_cast.hits[1].pool_groups[0].first_die == (scope == TD_RULE_POOL_PER_EVENT ? 0 : 2));
    assert(strstr(dice.rule_events, "\"pool_groups\":["));
    assert(count_events(dice.rule_events, "\"type\":\"damage-pool-rolled\"") == expected_pool_receipts);
}

static void test_actor_target_facts(void)
{
    TdPlayState state = {0};
    snprintf(state.actor.id, sizeof state.actor.id, "same-id");
    TdEncounter encounter = {.count = 2};
    encounter.fighters[0].active = true;
    encounter.fighters[0].x = 2;
    encounter.fighters[0].y = 2;
    encounter.fighters[1].active = true;
    snprintf(encounter.fighters[1].npc.id, sizeof encounter.fighters[1].npc.id, "same-id");
    encounter.fighters[1].x = 6;
    encounter.fighters[1].y = 2;
    TdActorRef player = {.kind = TD_PLAYER_ACTOR};
    TdActorRef npc = {.kind = TD_NPC_ACTOR};
    snprintf(player.id, sizeof player.id, "same-id");
    snprintf(npc.id, sizeof npc.id, "same-id");
    TdActorTargetFacts facts;
    TdError error = {0};
    assert(td_actor_target_facts(&state, &encounter, player, npc, 3, &facts, &error));
    assert(facts.distance_cells == 4 && !facts.within_range && facts.line_of_effect && facts.visible);
    encounter.scene_dark = true;
    assert(td_actor_target_facts(&state, &encounter, player, npc, 4, &facts, &error));
    assert(facts.within_range && facts.line_of_effect && !facts.visible);
    TdPlayState warlock = state;
    td_profile_traits(&warlock.actor, "dao-v13");
    TdVision eyes = td_vision(&warlock, NULL);
    assert(td_vision_in_dark(eyes, false, 12) && !td_vision_in_dark(eyes, false, 13));
    assert(!td_vision_in_dark(eyes, true, 1) && !td_fey_ancestry(&warlock.actor));
    state.actor.species = TD_HALF_ELF;
    state.actor.character_class = TD_ROGUE;
    state.actor.ability[TD_DEX] = 16;
    state.actor.level = 1;
    assert(td_fighter_check_modifier(&state, &encounter, 0, TD_DEX) == 3);
    assert(td_fighter_save_modifier(&state, &encounter, 0, TD_DEX) == 5);
    encounter.player_state = &state;
    const TdCasterProfile *profile = td_caster_profile("dao-v10");
    assert(profile && td_vision_in_dark(profile->familiar_vision, true, 24));
    assert(!td_vision_in_dark(profile->familiar_vision, true, 25));
    state.profile = profile;
    encounter.fighters[1].npc.familiar_walk = 4;
    encounter.magical_darkness = true;
    assert(!td_board_sight(&encounter, 0, 6, 2));
    assert(td_board_sight(&encounter, 1, 2, 2));
    encounter.obscured[1][3] = true;
    assert(!td_board_sight(&encounter, 1, 2, 2));
    encounter.obscured[1][3] = false;
    encounter.terrain[1][3] = TD_WALL;
    assert(!td_board_sight(&encounter, 1, 2, 2));
    encounter.terrain[1][3] = TD_OPEN;
    encounter.fighters[1].npc.familiar_walk = 0;
    encounter.magical_darkness = false;
    state.profile = NULL;
    assert(td_board_sight(&encounter, 0, 14, 2));
    assert(!td_board_sight(&encounter, 0, 15, 2));
    assert(!td_board_sight(&encounter, 1, 2, 2));
    encounter.terrain[1][3] = TD_WALL;
    assert(!td_board_sight(&encounter, 0, 6, 2));
    encounter.terrain[1][3] = TD_OPEN;
    state.actor.species = TD_SPECIES_UNSET;
    state.actor.character_class = TD_CLASS_UNSET;
    encounter.scene_dark = false;
    encounter.terrain[1][3] = TD_WALL;
    assert(td_actor_target_facts(&state, &encounter, player, npc, 4, &facts, &error));
    assert(facts.within_range && !facts.line_of_effect && !facts.visible);
    TdActorTargetCheck check;
    assert(td_actor_target_check(&state, &encounter, player, npc, 4, true, true, true, false,
                                 TD_RULE_TARGET_ACTIVE_CREATURE, &check, &error));
    assert(!check.eligible && check.rejection == TD_TARGET_REJECT_NO_LINE_OF_EFFECT);
    encounter.terrain[1][3] = TD_OPEN;
    encounter.scene_dark = true;
    assert(td_actor_target_check(&state, &encounter, player, npc, 4, true, true, true, false,
                                 TD_RULE_TARGET_ACTIVE_CREATURE, &check, &error));
    assert(!check.eligible && check.rejection == TD_TARGET_REJECT_NOT_VISIBLE
           && check.facts.line_of_effect);
    encounter.scene_dark = false;
    assert(td_actor_target_check(&state, &encounter, player, npc, 3, true, true, false, false,
                                 TD_RULE_TARGET_ACTIVE_CREATURE, &check, &error));
    assert(check.rejection == TD_TARGET_REJECT_OUT_OF_RANGE);
    encounter.fighters[1].npc.side = TD_SIDE_PARTY;
    assert(td_actor_target_check(&state, &encounter, player, npc, 4, true, false, false, false,
                                 TD_RULE_TARGET_ACTIVE_CREATURE, &check, &error));
    assert(check.rejection == TD_TARGET_REJECT_SAME_SIDE);
    TdTargetRef related = {.kind = TD_TARGET_ACTOR, .actor = npc};
    TdTargetCheck relation_check;
    assert(td_target_check(NULL, &state, &encounter, player, related,
                           (TdTargetPolicy){.range_cells = 4, .relation = TD_TARGET_RELATION_SAME_SIDE},
                           &relation_check, &error));
    assert(relation_check.eligible && relation_check.rejection == TD_TARGET_REJECT_NONE);
    encounter.fighters[1].npc.side = TD_SIDE_HOSTILE;
    assert(td_target_check(NULL, &state, &encounter, player, related,
                           (TdTargetPolicy){.range_cells = 4, .relation = TD_TARGET_RELATION_SAME_SIDE},
                           &relation_check, &error));
    assert(!relation_check.eligible && relation_check.rejection == TD_TARGET_REJECT_OPPOSING_SIDE
           && error.has_target_candidate && error.target_rejection == TD_TARGET_REJECT_OPPOSING_SIDE);
    assert(td_target_check(NULL, &state, &encounter, player, related,
                           (TdTargetPolicy){.range_cells = 4, .relation = TD_TARGET_RELATION_OPPOSING},
                           &relation_check, &error));
    assert(relation_check.eligible);
    encounter.fighters[1].npc.rat = true;
    assert(td_actor_target_check(&state, &encounter, player, npc, 4, true, false, false, true,
                                 TD_RULE_TARGET_ACTIVE_HUMANOID, &check, &error));
    assert(check.rejection == TD_TARGET_REJECT_WRONG_TYPE);
    encounter.fighters[1].npc.rat = false;
    bool eligible;
    assert(td_actor_target_type_eligible(&state, &encounter, npc, TD_RULE_TARGET_ACTIVE_HUMANOID,
                                         &eligible, &error) && eligible);
    encounter.fighters[1].npc.rat = true;
    assert(td_actor_target_type_eligible(&state, &encounter, npc, TD_RULE_TARGET_ACTIVE_CREATURE,
                                         &eligible, &error) && eligible);
    assert(td_actor_target_type_eligible(&state, &encounter, npc, TD_RULE_TARGET_ACTIVE_HUMANOID,
                                         &eligible, &error) && !eligible);
    encounter.fighters[1].npc.rat = false;
    encounter.fighters[1].form.kind = TD_FORM_WOLF;
    assert(td_actor_target_type_eligible(&state, &encounter, npc, TD_RULE_TARGET_INTELLIGENCE_OVER_4,
                                         &eligible, &error) && !eligible);
    npc.kind = (TdActorKind)99;
    assert(!td_actor_target_facts(&state, &encounter, player, npc, 4, &facts, &error));

    TdTargetGeometryCheck point_check;
    assert(td_target_geometry_check(&encounter, (TdSquare){2, 2}, (TdSquare){3, 2}, 1, true,
                                 &point_check, &error));
    assert(point_check.eligible && point_check.open_square && point_check.within_range
           && point_check.line_of_effect && point_check.distance_cells == 1);
    assert(td_target_geometry_check(&encounter, (TdSquare){2, 2}, (TdSquare){6, 2}, 3, true,
                                 &point_check, &error));
    assert(!point_check.eligible && point_check.rejection == TD_TARGET_REJECT_OUT_OF_RANGE);
    encounter.terrain[1][3] = TD_WALL;
    assert(td_target_geometry_check(&encounter, (TdSquare){2, 2}, (TdSquare){6, 2}, 4, true,
                                 &point_check, &error));
    assert(!point_check.eligible && point_check.open_square && point_check.within_range
           && !point_check.line_of_effect && point_check.rejection == TD_TARGET_REJECT_NO_LINE_OF_EFFECT);
    assert(td_target_geometry_check(&encounter, (TdSquare){2, 2}, (TdSquare){4, 2}, 4, true,
                                 &point_check, &error));
    assert(!point_check.eligible && !point_check.open_square
           && point_check.rejection == TD_TARGET_REJECT_NOT_TARGETABLE);
    assert(td_target_geometry_check(&encounter, (TdSquare){2, 2}, (TdSquare){4, 2}, 4, false,
                                 &point_check, &error));
    assert(point_check.eligible && !point_check.open_square
           && point_check.rejection == TD_TARGET_REJECT_NONE);
    for (int require_open = 0; require_open <= 1; ++require_open) {
        assert(td_target_geometry_check(&encounter, (TdSquare){2, 2}, (TdSquare){INT_MIN, INT_MAX},
                                         4, require_open, &point_check, &error));
        assert(!point_check.eligible && !point_check.line_of_effect && !point_check.within_range
               && point_check.rejection == TD_TARGET_REJECT_NOT_TARGETABLE);
    }
    assert(!td_target_geometry_check(&encounter, (TdSquare){INT_MIN, INT_MAX}, (TdSquare){2, 2},
                                     4, false, &point_check, &error));
    TdTargetCheck shared;
    TdTargetRef ref = {.kind = TD_TARGET_ACTOR, .actor = player};
    assert(td_target_check(NULL, &state, &encounter, player, ref,
                           (TdTargetPolicy){.range_cells = 0}, &shared, &error));
    assert(shared.eligible && shared.facts.distance_cells == 0);
    ref = (TdTargetRef){.kind = TD_TARGET_POINT, .x = 6, .y = 2};
    assert(td_target_check(NULL, &state, &encounter, player, ref,
                           (TdTargetPolicy){.range_cells = 4, .require_line_of_effect = true}, &shared, &error));
    assert(!shared.eligible && shared.rejection == TD_TARGET_REJECT_NO_LINE_OF_EFFECT);
    assert(error.has_target_candidate && error.target_candidate.target.kind == TD_TARGET_POINT);
    assert(!td_target_check(NULL, &state, &encounter, player, ref,
                            (TdTargetPolicy){.range_cells = 4, .require_opposing = true}, &shared, &error));
    snprintf(ref.scene, sizeof ref.scene, "another-scene");
    assert(!td_target_check(NULL, &state, &encounter, player, ref,
                            (TdTargetPolicy){.range_cells = 4}, &shared, &error));

}

static void test_typed_target_refs(void)
{
    char json[256];
    TdTargetRef target = {.kind = TD_TARGET_ACTOR, .actor = {.kind = TD_NPC_ACTOR}};
    snprintf(target.actor.id, sizeof target.actor.id, "oak");
    assert(td_target_ref_json(&target, json, sizeof json));
    assert(!strcmp(json, "{\"kind\":\"npc\",\"id\":\"oak\"}"));
    target.actor.kind = (TdActorKind)99;
    assert(!td_target_ref_json(&target, json, sizeof json));
    target = (TdTargetRef){.kind = TD_TARGET_PROP};
    snprintf(target.scene, sizeof target.scene, "millrace");
    snprintf(target.id, sizeof target.id, "timber");
    assert(td_target_ref_json(&target, json, sizeof json));
    assert(!strcmp(json, "{\"kind\":\"prop\",\"scene\":\"millrace\",\"id\":\"timber\"}"));
    target = (TdTargetRef){.kind = TD_TARGET_POINT, .x = 3, .y = 8};
    snprintf(target.scene, sizeof target.scene, "millrace");
    assert(td_target_ref_json(&target, json, sizeof json));
    assert(!strcmp(json, "{\"kind\":\"point\",\"scene\":\"millrace\",\"x\":3,\"y\":8}"));
    target.kind = (TdTargetRefKind)99;
    assert(!td_target_ref_json(&target, json, sizeof json));
    target = (TdTargetRef){.kind = TD_TARGET_PROP};
    assert(!td_target_ref_json(&target, json, sizeof json));
}

static void test_prop_query_errors(void)
{
    sqlite3 *db = NULL;
    assert(sqlite3_open(":memory:", &db) == SQLITE_OK);
    TdPlayState state = {0};
    TdPropTargetCheck check;
    TdError error = {0};
    /* Invalid input and database failures are query errors, not missing props. */
    assert(!td_scene_damage_target_check(db, &state, "bad id", &check, &error));
    assert(!check.eligible && check.rejection == TD_TARGET_REJECT_NONE && !error.has_target_candidate);
    error = (TdError){0};
    assert(!td_scene_damage_target_check(db, &state, "timber", &check, &error));
    assert(!check.eligible && check.rejection == TD_TARGET_REJECT_NONE && !error.has_target_candidate);
    sqlite3_close(db);
}

static void test_scoped_consent(void)
{
    sqlite3 *db = NULL;
    assert(sqlite3_open(":memory:", &db) == SQLITE_OK);
    assert(sqlite3_exec(db, "CREATE TABLE spell_consent(npc_id TEXT,spell TEXT,willing INTEGER);"
        "INSERT INTO spell_consent VALUES('helper','enlarge-reduce',1),('helper','other-scope',0);",
        NULL, NULL, NULL) == SQLITE_OK);
    TdActorRef target = {.kind = TD_NPC_ACTOR};
    snprintf(target.id, sizeof target.id, "helper");
    TdConsentFacts facts;
    TdError error = {0};
    assert(td_npc_consent_query(db, target, "enlarge-reduce", &facts, &error));
    assert(facts.recorded && facts.willing);
    assert(td_npc_consent_query(db, target, "other-scope", &facts, &error));
    assert(facts.recorded && !facts.willing);
    assert(td_npc_consent_query(db, target, "unrecorded", &facts, &error));
    assert(!facts.recorded && !facts.willing);
    target.kind = TD_PLAYER_ACTOR;
    assert(!td_npc_consent_query(db, target, "enlarge-reduce", &facts, &error));
    target.kind = TD_NPC_ACTOR;
    assert(!td_npc_consent_query(db, target, "invalid scope", &facts, &error));
    assert(sqlite3_total_changes(db) == 2);
    sqlite3_close(db);
}

static void test_weapon_eligibility(void)
{
    TdPlayState state = {0};
    TdEncounter encounter = {.count = 1};
    encounter.fighters[0].active = true;
    TdWeaponCheck check;
    TdError error = {0};
    assert(td_player_weapon_check(&state, &encounter, true, false, &check, &error));
    assert(!check.eligible && check.rejection == TD_WEAPON_MISSING_BOW);
    assert(td_player_weapon_check(&state, &encounter, false, true, &check, &error));
    assert(check.eligible && check.damage_sides == 0 && !strcmp(check.weapon, "Unarmed"));
    state.has_staff = true;
    assert(td_player_weapon_check(&state, &encounter, false, true, &check, &error));
    assert(check.eligible && check.damage_sides == 6 && !strcmp(check.weapon, "Quarterstaff"));
    encounter.fighters[0].form.kind = TD_FORM_WOLF;
    assert(td_player_weapon_check(&state, &encounter, false, false, &check, &error));
    assert(check.eligible && check.transformed); /* Caller selects the form's natural attack. */
    assert(td_player_weapon_check(&state, &encounter, false, true, &check, &error));
    assert(!check.eligible && check.rejection == TD_WEAPON_FORM_BLOCKED);
    assert(td_player_weapon_check(&state, &encounter, true, false, &check, &error));
    assert(check.rejection == TD_WEAPON_MISSING_BOW); /* Preserve missing-gear precedence. */
    state.has_bow = true;
    assert(td_player_weapon_check(&state, &encounter, true, false, &check, &error));
    assert(check.rejection == TD_WEAPON_FORM_BLOCKED);
    encounter.fighters[0].active = false;
    assert(!td_player_weapon_check(&state, &encounter, false, false, &check, &error));
}

static void test_prop_interaction_policy(void)
{
    TdScenePropView prop = {.max_hp = 18};
    snprintf(prop.id, sizeof prop.id, "timber");
    TdPropTargetCheck check;
    TdError error = {0};
    assert(td_prop_interaction_check(&prop, NULL, false, &check, &error));
    assert(check.rejection == TD_TARGET_REJECT_OUT_OF_REACH); /* Reach precedes broken. */
    assert(td_prop_interaction_check(&prop, NULL, true, &check, &error));
    assert(check.eligible); /* Examination can describe an unreachable broken prop. */
    prop.reachable = true;
    assert(td_prop_interaction_check(&prop, NULL, false, &check, &error));
    assert(check.rejection == TD_TARGET_REJECT_BROKEN);
    prop.hp = 18;
    assert(td_prop_interaction_check(&prop, NULL, false, &check, &error));
    assert(check.eligible);
    TdEncounter encounter = {.count = 1};
    encounter.fighters[0].active = true;
    encounter.fighters[0].x = 2;
    encounter.fighters[0].y = 2;
    assert(td_prop_interaction_check(&prop, &encounter, true, &check, &error));
    assert(check.rejection == TD_TARGET_REJECT_OUT_OF_REACH); /* Combat examine needs placement. */
    prop.x = 3; prop.y = 2;
    encounter.area_at[1][2] = 1;
    assert(td_prop_interaction_check(&prop, &encounter, false, &check, &error));
    assert(check.eligible);
    prop.x = INT_MAX;
    assert(td_prop_interaction_check(&prop, &encounter, false, &check, &error));
    assert(check.rejection == TD_TARGET_REJECT_OUT_OF_REACH);
}

static void test_attack_modifier_check(void)
{
    /* Encounter turn and effect source need not be the attacker. */
    TdEncounter encounter = {.count = 4, .turn = 3, .conditions = {
        [0] = {.kind = TD_GUIDING_MARK, .source = 2, .target = 1},
        [1] = {.kind = TD_MOCKED, .source = 1, .target = 0},
        [2] = {.kind = TD_FROST_SLOWED, .source = 3, .target = 0},
        [TD_CONDITION_LIMIT - 1] = {.kind = TD_MOCKED, .source = 3, .target = 0},
    }};
    TdTimedCondition before[TD_CONDITION_LIMIT];
    memcpy(before, encounter.conditions, sizeof before);
    TdAttackModifierCheck check;
    td_attack_modifier_check(&encounter, 0, 1, &check);
    assert(check.advantage && check.disadvantage && check.count == 3);
    assert(check.slots[0] == 1 && check.slots[1] == TD_CONDITION_LIMIT - 1 && check.slots[2] == 0);
    td_attack_modifier_check(&encounter, 1, 0, &check);
    assert(!check.advantage && !check.disadvantage && !check.count);
    td_attack_modifier_check(&encounter, 0, -1, &check);
    assert(!check.advantage && check.disadvantage && check.count == 2);
    td_attack_modifier_check(&encounter, 3, 1, &check);
    assert(check.advantage && !check.disadvantage && check.count == 1 && check.slots[0] == 0);
    assert(!memcmp(before, encounter.conditions, sizeof before));
}

static void test_roll_modifier_check(void)
{
    const TdActorRef hero = {TD_PLAYER_ACTOR, "river"}, ally = {TD_NPC_ACTOR, "oak"};
    const TdModifierSource older = {
        .origin = {"first"}, .caster = {TD_NPC_ACTOR, "priest"}, .group = TD_MODIFIER_BLESS,
        .applied_at = 1, .expires = 50, .recipient_count = 2, .recipients = {ally, hero},
    };
    const TdModifierSource newer = {
        .origin = {"second"}, .caster = hero, .group = TD_MODIFIER_BLESS,
        .applied_at = 10, .expires = 20, .recipient_count = 1, .recipients = {hero},
    };
    const TdModifierSource penalty = {
        .origin = {"curse"}, .caster = {TD_NPC_ACTOR, "mage"}, .group = TD_MODIFIER_BANE,
        .applied_at = 2, .expires = 60, .recipient_count = 1, .recipients = {hero},
    };
    TdModifierSource sources[] = {penalty, newer, older};
    TdModifierSource before[3];
    memcpy(before, sources, sizeof before);
    TdRollQuery query = {.roller = hero, .domain = TD_ROLL_ATTACK, .will_roll = true, .seconds = 10};
    TdRollModifierCheck check;
    TdError error = {0};
    for (int i = 0; i < 2; ++i) {
        query.domain = i ? TD_ROLL_SAVE : TD_ROLL_ATTACK;
        assert(td_roll_modifier_check(&query, sources, 3, &check, &error));
        assert(check.count == 2);
        const TdModifierDie *bonus = &check.dice[0], *loss = &check.dice[1];
        assert(bonus->group == TD_MODIFIER_BLESS && bonus->sign == 1 && bonus->sides == 4);
        assert(!strcmp(bonus->origin.id, "second") && bonus->caster.kind == TD_PLAYER_ACTOR
               && !strcmp(bonus->caster.id, "river"));
        assert(loss->group == TD_MODIFIER_BANE && loss->sign == -1 && loss->sides == 4);
        assert(!strcmp(loss->origin.id, "curse") && loss->caster.kind == TD_NPC_ACTOR
               && !strcmp(loss->caster.id, "mage"));
        /* Automatic hit or skipped save. */
        query.will_roll = false;
        assert(td_roll_modifier_check(&query, sources, 3, &check, &error) && !check.count);
        query.will_roll = true;
    }
    const TdRollDomain excluded[] = {TD_ROLL_CHECK, TD_ROLL_INITIATIVE, TD_ROLL_DAMAGE, TD_ROLL_HEALING};
    for (size_t i = 0; i < sizeof excluded / sizeof excluded[0]; ++i) {
        query.domain = excluded[i];
        assert(td_roll_modifier_check(&query, sources, 3, &check, &error) && !check.count);
    }
    query.domain = TD_ROLL_SAVE;
    query.roller = (TdActorRef){TD_NPC_ACTOR, "river"};
    assert(td_roll_modifier_check(&query, sources, 3, &check, &error) && !check.count);
    query.roller = ally;
    assert(td_roll_modifier_check(&query, sources, 3, &check, &error));
    assert(check.count == 1 && !strcmp(check.dice[0].origin.id, "first"));

    /* The older cast remains eligible for its other target and resumes on
       the hero at the exact instant the newer one expires. */
    query.roller = hero;
    query.seconds = 9;
    assert(td_roll_modifier_check(&query, sources, 3, &check, &error));
    assert(check.count == 2 && !strcmp(check.dice[0].origin.id, "first"));
    query.seconds = 20;
    assert(td_roll_modifier_check(&query, sources, 3, &check, &error));
    assert(check.count == 2 && !strcmp(check.dice[0].origin.id, "first"));
    query.seconds = 50;
    assert(td_roll_modifier_check(&query, sources, 3, &check, &error));
    assert(check.count == 1 && !strcmp(check.dice[0].origin.id, "curse") && check.dice[0].sign == -1);
    query.seconds = 60;
    assert(td_roll_modifier_check(&query, sources, 3, &check, &error) && !check.count);
    assert(!memcmp(sources, before, sizeof before));

    /* End either overlapping cast early. Only the remaining source applies. */
    query.seconds = 12;
    assert(td_roll_modifier_check(&query, sources, 2, &check, &error));
    assert(check.count == 2 && !strcmp(check.dice[0].origin.id, "second"));
    sources[1] = older;
    assert(!strcmp(check.dice[0].origin.id, "second")); /* Result owns its identity. */
    assert(td_roll_modifier_check(&query, sources, 2, &check, &error));
    assert(check.count == 2 && !strcmp(check.dice[0].origin.id, "first"));

    /* A simultaneous application uses ascending cast ID, independent of input order. */
    sources[1].applied_at = newer.applied_at;
    sources[2] = newer;
    for (int i = 0; i < 2; ++i) {
        assert(td_roll_modifier_check(&query, sources, 3, &check, &error));
        assert(check.count == 2 && !strcmp(check.dice[0].origin.id, "first")
               && !strcmp(check.dice[1].origin.id, "curse"));
        TdModifierSource swap = sources[1];
        sources[1] = sources[2];
        sources[2] = swap;
    }
}

static void test_roll_modifier_limits(void)
{
    TdRollQuery query = {.roller = {TD_PLAYER_ACTOR, "hero"}, .domain = TD_ROLL_SAVE, .will_roll = true};
    TdRollModifierCheck check;
    TdError error = {0};
    assert(td_roll_modifier_check(&query, NULL, 0, &check, &error) && !check.count);
    assert(!td_roll_modifier_check(&query, NULL, 1, &check, &error) && !check.count);
    query.domain = (TdRollDomain)0;
    assert(!td_roll_modifier_check(&query, NULL, 0, &check, &error) && !check.count);
    query.domain = TD_ROLL_SAVE;
    TdModifierSource sources[TD_FIGHTERS_MAX] = {0};
    for (int i = 0; i < TD_FIGHTERS_MAX; ++i) {
        TdModifierSource *source = &sources[i];
        source->caster.kind = TD_NPC_ACTOR;
        snprintf(source->caster.id, sizeof source->caster.id, "caster-%d", i);
        snprintf(source->origin.id, sizeof source->origin.id, "cast-%d", i);
        source->group = TD_MODIFIER_BLESS;
        source->expires = 1;
        source->recipient_count = 1;
        source->recipients[0] = query.roller;
    }
    TdModifierSource *last = &sources[TD_FIGHTERS_MAX - 1];
    last->group = TD_MODIFIER_BANE;
    last->recipient_count = TD_FIGHTERS_MAX;
    for (int i = 0; i < TD_FIGHTERS_MAX - 1; ++i) last->recipients[i] = sources[i].caster;
    last->recipients[TD_FIGHTERS_MAX - 1] = query.roller;
    assert(td_roll_modifier_check(&query, sources, TD_FIGHTERS_MAX, &check, &error));
    assert(check.count == 2 && check.dice[1].group == TD_MODIFIER_BANE);
    assert(!td_roll_modifier_check(&query, sources, TD_FIGHTERS_MAX + 1, &check, &error) && !check.count);

    /* A bad row after a valid contribution must never produce a partial result. */
    TdModifierSource good = sources[1];
    sources[1].group = TD_MODIFIER_NONE;
    assert(!td_roll_modifier_check(&query, sources, 2, &check, &error) && !check.count);
    sources[1].group = TD_MODIFIER_GROUP_LIMIT;
    assert(!td_roll_modifier_check(&query, sources, 2, &check, &error) && !check.count);
    sources[1] = good;
    sources[1].origin = sources[0].origin;
    assert(!td_roll_modifier_check(&query, sources, 2, &check, &error) && !check.count);
    sources[1] = good;
    sources[1].caster = sources[0].caster;
    assert(!td_roll_modifier_check(&query, sources, 2, &check, &error) && !check.count);
    /* The same caster can supply a distinct replacement once the old cast ends. */
    sources[1].applied_at = sources[0].expires;
    sources[1].expires = 2;
    query.seconds = 1;
    assert(td_roll_modifier_check(&query, sources, 2, &check, &error));
    assert(check.count == 1 && !strcmp(check.dice[0].origin.id, "cast-1"));
    query.seconds = 0;
    sources[1] = good;
    sources[1].expires = sources[1].applied_at;
    assert(!td_roll_modifier_check(&query, sources, 2, &check, &error) && !check.count);
    sources[1] = good;
    sources[1].recipient_count = TD_FIGHTERS_MAX + 1;
    assert(!td_roll_modifier_check(&query, sources, 2, &check, &error) && !check.count);
    sources[1].recipient_count = 2;
    sources[1].recipients[1] = query.roller;
    assert(!td_roll_modifier_check(&query, sources, 2, &check, &error) && !check.count);
    sources[1] = good;
    sources[1].recipients[0].kind = (TdActorKind)99;
    assert(!td_roll_modifier_check(&query, sources, 2, &check, &error) && !check.count);
    sources[1] = good;
    memset(sources[1].origin.id, 'a', sizeof sources[1].origin.id);
    assert(!td_roll_modifier_check(&query, sources, 2, &check, &error) && !check.count);
}

static TdRollModifiers roll_modifiers(TdRollDomain domain)
{
    /* Reverse input order and overlap two Bless casts. Only the later
       Bless and the independent Bane contribute, in that order. */
    static const TdModifierSource sources[] = {
        {{"curse"}, {TD_NPC_ACTOR, "mage"}, TD_MODIFIER_BANE, 0, 20, 1, {{TD_PLAYER_ACTOR, "river"}}},
        {{"early"}, {TD_NPC_ACTOR, "oak"}, TD_MODIFIER_BLESS, 0, 30, 1, {{TD_PLAYER_ACTOR, "river"}}},
        {{"late"}, {TD_PLAYER_ACTOR, "river"}, TD_MODIFIER_BLESS, 5, 15, 1, {{TD_PLAYER_ACTOR, "river"}}},
    };
    return (TdRollModifiers){
        .query = {.roller = {TD_PLAYER_ACTOR, "river"}, .domain = domain, .will_roll = true, .seconds = 10},
        .sources = sources, .count = sizeof sources / sizeof sources[0],
    };
}

static void test_modified_attacks(void)
{
    const TdRollModifiers modifiers = roll_modifiers(TD_ROLL_ATTACK);
    const TdGameCommand command = {
        .faces = {9, 4, 2, 2, 19, 11, 1, 2, 5, 19, 1, 4, 1, 5, 3, 3, 1},
        .face_count = 17,
    };
    TdGameResult log = {0};
    TdPlayDice dice = {.command = &command, .result = &log};
    TdError error = {0};
    TdMeleeResult attack;
    /* Bless turns a miss into an exact hit. The d6 gets only its own fixed bonus. */
    assert(td_resolve_modified_attack_dice(&dice, &modifiers, 5, 16, 1, 6, 2, 0, NULL,
                                           TD_NORMAL, false, &attack, &error));
    assert(attack.natural == 9 && attack.attack_total == 16 && attack.hit && !attack.critical);
    assert(attack.damage == 4 && dice.next == 4);
    /* Disadvantage takes 11. Bane turns an exact hit into a miss, even with
       critical-on-hit. No damage die or size rider is drawn. */
    assert(td_resolve_modified_attack_dice(&dice, &modifiers, 5, 16, 1, 6, 2, 1, NULL,
                                           TD_DISADVANTAGE, true, &attack, &error));
    assert(attack.natural == 11 && attack.attack_total == 15 && !attack.hit && !attack.critical);
    assert(!attack.damage && dice.next == 8);
    /* A weapon critical doubles damage and the size rider. Reroll only
       the low weapon die, even though Bless also rolled a 1. */
    const TdWeaponCheck weapon = {.critical_min = 19, .reroll_low = true};
    assert(td_resolve_modified_attack_dice(&dice, &modifiers, 0, 25, 1, 6, 2, 1, &weapon,
                                           TD_ADVANTAGE, false, &attack, &error));
    assert(attack.natural == 19 && attack.attack_total == 16 && attack.hit && attack.critical);
    assert(attack.damage == 14 && dice.weapon_rerolls == 1 && dice.next == command.face_count);
    assert(!strcmp(log.dice, "d20:9 d4:4 d4:2 d6:2 d20:19 d20:11 d4:1 d4:2 "
                             "d20:5 d20:19 d4:1 d4:4 d6:1 d6:5 d6:3 d4:3 d4:1"));
}

static void test_modified_naturals(void)
{
    const TdRollModifiers modifiers = roll_modifiers(TD_ROLL_ATTACK);
    const TdGameCommand command = {.faces = {1,4,1, 20,1,4, 18,4,2, 9,3,2}, .face_count = 12};
    TdGameResult log = {0};
    TdPlayDice dice = {.command = &command, .result = &log};
    TdError error = {0};
    TdMeleeResult attack;
    assert(td_resolve_modified_attack_roll(&dice, &modifiers, 16, 15, TD_NORMAL, 20, false, &attack, &error));
    assert(attack.natural == 1 && attack.attack_total == 20 && !attack.hit && !attack.critical);
    assert(td_resolve_modified_attack_roll(&dice, &modifiers, 0, 25, TD_NORMAL, 20, false, &attack, &error));
    assert(attack.natural == 20 && attack.attack_total == 17 && attack.hit && attack.critical);
    assert(td_resolve_modified_attack_roll(&dice, &modifiers, 0, 20, TD_NORMAL, 19, false, &attack, &error));
    assert(attack.natural == 18 && attack.attack_total == 20 && attack.hit && !attack.critical);
    assert(td_resolve_modified_attack_roll(&dice, &modifiers, 0, 10, TD_NORMAL, 20, true, &attack, &error));
    assert(attack.natural == 9 && attack.attack_total == 10 && attack.hit && attack.critical);
    assert(dice.next == command.face_count);
}

static void test_modified_saves(void)
{
    TdRollModifiers modifiers = roll_modifiers(TD_ROLL_SAVE);
    const TdGameCommand command = {.faces = {3,10,4,2, 20,1,4, 1,4, 10, 9}, .face_count = 11};
    TdGameResult log = {0};
    TdPlayDice dice = {.command = &command, .result = &log};
    TdError error = {0};
    int total;
    bool saved;
    assert(td_resolve_modified_save(&dice, &modifiers, 1, 13, TD_ADVANTAGE, &total, &saved, &error));
    assert(total == 13 && saved && dice.next == 4);
    /* Ordinary saves use the total even on a natural 20 or 1. */
    assert(td_resolve_modified_save(&dice, &modifiers, 0, 18, TD_NORMAL, &total, &saved, &error));
    assert(total == 17 && !saved);
    modifiers.query.seconds = 20; /* Only the early Bless remains. */
    assert(td_resolve_modified_save(&dice, &modifiers, 5, 10, TD_NORMAL, &total, &saved, &error));
    assert(total == 10 && saved);
    /* An unmodified check using the save helper cannot inherit the bonus. */
    assert(td_resolve_save(&dice, 2, 13, TD_NORMAL, &total, &saved, &error));
    assert(total == 12 && !saved);
    modifiers.query.seconds = 30;
    assert(td_resolve_modified_save(&dice, &modifiers, 1, 10, TD_NORMAL, &total, &saved, &error));
    assert(total == 10 && saved && dice.next == command.face_count);
    assert(!strcmp(log.dice, "d20:3 d20:10 d4:4 d4:2 d20:20 d4:1 d4:4 d20:1 d4:4 d20:10 d20:9"));
}

static const TdModifierSource bless = {
    {"bless"}, {TD_NPC_ACTOR, "oak"}, TD_MODIFIER_BLESS, 0, 60, 1, {{TD_PLAYER_ACTOR, "river"}}
};
static const TdModifierSource ward = {
    {"ward"}, {TD_NPC_ACTOR, "pine"}, TD_MODIFIER_RESISTANCE, 5, 20, 1, {{TD_PLAYER_ACTOR, "river"}}
};
static const TdModifierSource alternate = {
    {"other"}, {TD_PLAYER_ACTOR, "river"}, TD_MODIFIER_RESISTANCE, 0, 30, 1, {{TD_PLAYER_ACTOR, "river"}}
};

static TdRollModifiers player_save(const TdModifierSource *sources, size_t count)
{
    return (TdRollModifiers){
        .query = {.roller = {TD_PLAYER_ACTOR, "river"}, .domain = TD_ROLL_SAVE, .will_roll = true, .seconds = 5},
        .sources = sources, .count = count,
    };
}

static TdSaveResponse answer(const TdSaveRoll *roll, const char *origin)
{
    return (TdSaveResponse){
        .command_id = roll->offer.command_id, .first_die = roll->offer.first_die,
        .responder = roll->offer.roller, .choice = origin ? TD_SAVE_SPEND : TD_SAVE_DECLINE,
        .origin_id = origin,
    };
}

static void test_save_options(void)
{
    TdError error = {0};
    TdModifierSource sources[TD_FIGHTERS_MAX] = {ward, bless};
    TdRollQuery query = player_save(sources, 2).query;
    TdRollModifierCheck check;
    for (int domain = TD_ROLL_ATTACK; domain <= TD_ROLL_HEALING; ++domain) {
        query.domain = (TdRollDomain)domain;
        assert(td_roll_modifier_check(&query, sources, 2, &check, &error));
        assert(check.count == (size_t)(domain == TD_ROLL_ATTACK || domain == TD_ROLL_SAVE));
        assert(check.option_count == (size_t)(domain == TD_ROLL_SAVE));
    }
    query.domain = TD_ROLL_SAVE;
    query.will_roll = false;
    assert(td_roll_modifier_check(&query, sources, 2, &check, &error) && !check.option_count);
    query.will_roll = true;
    query.roller.kind = TD_NPC_ACTOR;
    sources[0].recipients[0] = query.roller;
    assert(td_roll_modifier_check(&query, sources, 2, &check, &error) && !check.option_count);
    query.roller.kind = TD_PLAYER_ACTOR;
    assert(td_roll_modifier_check(&query, sources, 2, &check, &error) && !check.option_count);
    sources[0] = ward;
    sources[0].caster = bless.caster;
    assert(!td_roll_modifier_check(&query, sources, 2, &check, &error));
    sources[0] = ward;
    sources[0].recipients[1] = bless.caster;
    sources[0].recipient_count = 2;
    assert(!td_roll_modifier_check(&query, sources, 2, &check, &error));
    assert(!check.count && !check.option_count);

    for (int i = 0; i < TD_FIGHTERS_MAX; ++i) {
        sources[i] = ward;
        snprintf(sources[i].origin.id, sizeof sources[i].origin.id, "ward-%d", TD_FIGHTERS_MAX - i);
        snprintf(sources[i].caster.id, sizeof sources[i].caster.id, "owner-%d", i);
    }
    assert(td_roll_modifier_check(&query, sources, TD_FIGHTERS_MAX, &check, &error));
    assert(!check.count && check.option_count == TD_FIGHTERS_MAX);
    for (size_t i = 1; i < check.option_count; ++i)
        assert(strcmp(check.options[i - 1].origin.id, check.options[i].origin.id) < 0);
}

static void test_save_thresholds(void)
{
    /* Even a foregone outcome must offer the same choice. A failed spend
       still consumes the source. A decline never draws the extra face. */
    const struct { int dc, spend; } cases[] = {{13, 0}, {13, 1}, {13, 2}, {1, 0}, {30, 4}};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        int bonus = cases[i].spend;
        TdGameCommand command = {.id = "mock", .faces = {9, 2, bonus}, .face_count = bonus ? 3 : 2};
        TdGameResult log = {0};
        TdPlayDice dice = {.command = &command, .result = &log};
        TdError error = {0};
        TdModifierSource sources[] = {ward, bless};
        size_t count = 2;
        TdRollModifiers modifiers = player_save(sources, count);
        int total = -1;
        bool saved = false;
        assert(!td_resolve_modified_save(&dice, &modifiers, 0, cases[i].dc, TD_NORMAL, &total, &saved, &error));
        assert(!dice.next && !log.dice[0] && total == -1 && !saved);
        TdSaveRoll roll = {0};
        assert(td_begin_save(&dice, &modifiers, 0, cases[i].dc, TD_NORMAL, &roll, &error));
        assert(roll.phase == TD_SAVE_PENDING && roll.offer.natural == 9 && roll.offer.subtotal == 11);
        assert(roll.offer.modifiers.count == 1 && roll.offer.automatic_faces[0] == 2);
        assert(!strcmp(roll.offer.modifiers.dice[0].origin.id, "bless"));
        assert(roll.offer.modifiers.option_count == 1 && !strcmp(roll.offer.modifiers.options[0].origin.id, "ward"));
        assert(!strcmp(log.dice, "d20:9 d4:2") && dice.next == 2 && !strstr(dice.modifier_events, "ward"));
        TdSaveResponse reply = answer(&roll, bonus ? "ward" : NULL);
        assert(td_answer_save(&dice, &roll, &reply, sources, &count, 5, &error));
        assert(roll.phase == TD_SAVE_RESOLVED && roll.bonus == bonus && roll.total == 11 + bonus);
        assert(roll.saved == (11 + bonus >= cases[i].dc));
        assert(!strcmp(roll.spent.id, bonus ? "ward" : ""));
        assert(count == (bonus ? 1u : 2u) && !strcmp(sources[count - 1].origin.id, "bless"));
        assert(!bonus || strstr(dice.modifier_events, "\"origin_cast_id\":\"ward\",\"spell\":\"resistance\""));
        assert(!td_answer_save(&dice, &roll, &reply, sources, &count, 5, &error));
        assert(dice.next == command.face_count && count == (bonus ? 1u : 2u));
    }
}

static void test_save_reuse(void)
{
    TdGameCommand command = {.id = "area", .faces = {3, 9, 2, 14, 9, 2, 3, 8, 1, 7, 4}, .face_count = 11};
    TdGameResult log = {0};
    TdPlayDice dice = {.command = &command, .result = &log};
    TdError error = {0};
    TdModifierSource sources[] = {ward, bless, alternate};
    size_t count = 3;
    TdRollModifiers modifiers = player_save(sources, count);
    TdSaveRoll first = {0}, second = {0}, third = {0}, last = {0};
    assert(td_begin_save(&dice, &modifiers, 1, 13, TD_ADVANTAGE, &first, &error));
    assert(first.offer.subtotal == 12 && first.offer.natural == 9 && first.offer.modifiers.option_count == 2);
    assert(!strcmp(first.offer.modifiers.options[0].origin.id, "other"));
    TdSaveResponse stale = answer(&first, "ward"), decline = answer(&first, NULL);
    assert(td_answer_save(&dice, &first, &decline, sources, &count, 5, &error));
    assert(!first.saved && count == 3 && dice.next == 3);
    assert(!td_answer_save(&dice, &first, &stale, sources, &count, 5, &error));

    assert(td_begin_save(&dice, &modifiers, -1, 13, TD_DISADVANTAGE, &second, &error));
    assert(second.offer.first_die == 3 && second.offer.natural == 9 && second.offer.subtotal == 10);
    assert(!td_answer_save(&dice, &second, &stale, sources, &count, 5, &error));
    /* Move both choices. Spending the second offered ID must spare the first. */
    sources[0] = alternate;
    sources[2] = ward;
    TdSaveResponse spend = answer(&second, "ward");
    assert(td_answer_save(&dice, &second, &spend, sources, &count, 5, &error));
    assert(second.saved && second.total == 13 && count == 2 && dice.next == 7);
    assert(!strcmp(sources[0].origin.id, "other") && !strcmp(sources[1].origin.id, "bless"));
    spend.origin_id = "other";
    assert(!td_answer_save(&dice, &second, &spend, sources, &count, 5, &error));
    modifiers.count = count;
    assert(td_begin_save(&dice, &modifiers, 0, 10, TD_NORMAL, &third, &error));
    assert(third.offer.modifiers.option_count == 1 && third.offer.subtotal == 9);
    TdSaveResponse keep = answer(&third, NULL);
    assert(td_answer_save(&dice, &third, &keep, sources, &count, 5, &error));
    modifiers.query.seconds = alternate.expires;
    assert(td_begin_save(&dice, &modifiers, 0, 11, TD_NORMAL, &last, &error));
    assert(last.phase == TD_SAVE_RESOLVED && last.saved && !last.offer.modifiers.option_count);
    assert(last.total == 11 && !strcmp(log.dice, "d20:3 d20:9 d4:2 d20:14 d20:9 d4:2 d4:3 d20:8 d4:1 d20:7 d4:4"));
}

static void test_save_retry(void)
{
    TdGameCommand command = {.id = "spell", .faces = {9, 2, 5}, .face_count = 1};
    TdGameResult log = {0};
    TdPlayDice dice = {.command = &command, .result = &log};
    TdError error = {0};
    TdModifierSource sources[] = {ward, bless};
    size_t count = 2;
    TdRollModifiers modifiers = player_save(sources, count);
    TdSaveRoll roll = {0};
    assert(!td_begin_save(&dice, &modifiers, 0, 13, TD_NORMAL, &roll, &error));
    assert(roll.phase == TD_SAVE_NEW && !dice.next && !log.dice[0] && !dice.modifier_events[0]);
    command.face_count = 2;
    assert(td_begin_save(&dice, &modifiers, 0, 13, TD_NORMAL, &roll, &error));
    assert(!td_begin_save(&dice, &modifiers, 0, 13, TD_NORMAL, &roll, &error));
    TdSaveResponse spend = answer(&roll, "ward");
    TdSaveRoll pending;
    memcpy(&pending, &roll, sizeof pending);
    char events[TD_EVENT_BYTES];
    strcpy(events, dice.modifier_events);

    TdSaveResponse bad[] = {spend, spend, spend, spend, spend, spend, spend};
    bad[0].command_id = "previous";
    bad[1].responder.kind = TD_NPC_ACTOR;
    strcpy(bad[2].responder.id, "other");
    bad[3].origin_id = "bless";
    bad[4].origin_id = NULL;
    bad[5].choice = TD_SAVE_DECLINE;
    bad[6].choice = 0;
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i)
        assert(!td_answer_save(&dice, &roll, &bad[i], sources, &count, 5, &error));
    assert(!td_answer_save(&dice, &roll, &spend, sources, &count, ward.expires, &error));
    sources[0] = alternate;
    TdSaveResponse unseen = answer(&roll, "other");
    assert(!td_answer_save(&dice, &roll, &unseen, sources, &count, 5, &error));
    assert(!td_answer_save(&dice, &roll, &spend, sources, &count, 5, &error));
    sources[0].origin = ward.origin;
    assert(!td_answer_save(&dice, &roll, &spend, sources, &count, 5, &error));
    sources[0] = ward;
    sources[0].expires++;
    assert(!td_answer_save(&dice, &roll, &spend, sources, &count, 5, &error));
    sources[0] = ward;
    sources[0].recipients[0].kind = TD_NPC_ACTOR;
    assert(!td_answer_save(&dice, &roll, &spend, sources, &count, 5, &error));
    sources[0] = ward;

    /* Missing face, bad face, and receipt overflow all leave the same offer. */
    assert(!td_answer_save(&dice, &roll, &spend, sources, &count, 5, &error));
    assert(strstr(error.message, "Missing a manual d4"));
    command.face_count = 3;
    assert(!td_answer_save(&dice, &roll, &spend, sources, &count, 5, &error));
    assert(strstr(error.message, "A d4 needs"));
    command.faces[2] = 2;
    assert(!strcmp(events, dice.modifier_events));
    size_t n = sizeof dice.modifier_events - 10;
    memset(dice.modifier_events, 'x', n);
    dice.modifier_events[n] = '\0';
    assert(!td_answer_save(&dice, &roll, &spend, sources, &count, 5, &error));
    assert(strstr(error.message, "modifier events") && strlen(dice.modifier_events) == n);
    strcpy(dice.modifier_events, events);
    assert(!memcmp(&roll, &pending, sizeof roll) && count == 2 && dice.next == 2);
    assert(!strcmp(log.dice, "d20:9 d4:2") && !strcmp(sources[0].origin.id, "ward"));
    assert(td_answer_save(&dice, &roll, &spend, sources, &count, 5, &error));
    assert(roll.saved && roll.total == 13 && count == 1 && dice.next == 3);
    assert(!strcmp(log.dice, "d20:9 d4:2 d4:2") && strstr(dice.modifier_events, "\"die_index\":2"));
}

static void test_save_overflow(void)
{
    TdGameCommand command = {.id = "limit", .faces = {9, 2, 1}, .face_count = 3};
    TdGameResult log = {0};
    TdPlayDice dice = {.command = &command, .result = &log};
    TdError error = {0};
    TdModifierSource sources[] = {ward, bless};
    size_t count = 2;
    TdRollModifiers modifiers = player_save(sources, count);
    TdSaveRoll roll = {0};
    assert(td_begin_save(&dice, &modifiers, INT_MAX - 11, 13, TD_NORMAL, &roll, &error));
    TdSaveResponse spend = answer(&roll, "ward");
    assert(!td_answer_save(&dice, &roll, &spend, sources, &count, 5, &error));
    assert(strstr(error.message, "out of range") && roll.phase == TD_SAVE_PENDING && count == 2);
    assert(dice.next == 2 && !strstr(dice.modifier_events, "ward") && !strcmp(log.dice, "d20:9 d4:2"));
    TdSaveResponse decline = answer(&roll, NULL);
    assert(td_answer_save(&dice, &roll, &decline, sources, &count, 5, &error));
    assert(roll.total == INT_MAX && roll.saved && count == 2);
}

static void test_empty_modifiers(void)
{
    TdRollModifiers empty = {.query = {.roller = {TD_NPC_ACTOR, "oak"},
                                       .domain = TD_ROLL_ATTACK, .will_roll = true}};
    const TdGameCommand command = {.faces = {13,8,5, 13,8,5, 12, 12}, .face_count = 8};
    TdGameResult log = {0};
    TdPlayDice dice = {.command = &command, .result = &log};
    TdError error = {0};
    TdMeleeResult plain, checked;
    assert(td_resolve_attack_dice(&dice, 3, 16, 1, 6, 2, 0, NULL, TD_ADVANTAGE, false, &plain, &error));
    assert(td_resolve_modified_attack_dice(&dice, &empty, 3, 16, 1, 6, 2, 0, NULL,
                                           TD_ADVANTAGE, false, &checked, &error));
    assert(plain.natural == checked.natural && plain.attack_total == checked.attack_total);
    assert(plain.hit && checked.hit && !checked.critical && plain.damage == checked.damage);
    int total, other;
    bool saved, other_saved;
    empty.query.domain = TD_ROLL_SAVE;
    assert(td_resolve_save(&dice, 2, 15, TD_NORMAL, &total, &saved, &error));
    assert(td_resolve_modified_save(&dice, &empty, 2, 15, TD_NORMAL, &other, &other_saved, &error));
    assert(total == other && !saved && !other_saved && dice.next == command.face_count);
    assert(!strcmp(log.dice, "d20:13 d20:8 d6:5 d20:13 d20:8 d6:5 d20:12 d20:12"));
}

static void test_modifier_failures(void)
{
    TdRollModifiers modifiers = roll_modifiers(TD_ROLL_ATTACK);
    TdGameCommand command = {.faces = {12, 3, 1, 5}, .face_count = 2};
    TdGameResult log = {0};
    TdPlayDice dice = {.command = &command, .result = &log};
    TdError error = {0};
    int total = -1;
    bool saved = false;
    TdMeleeResult attack = {.natural = -1};
    /* Wrong domain, skipped roll and malformed binding fail before any draw. */
    assert(!td_resolve_modified_save(&dice, &modifiers, 0, 10, TD_NORMAL, &total, &saved, &error));
    modifiers.query.will_roll = false;
    assert(!td_resolve_modified_attack_roll(&dice, &modifiers, 0, 10, TD_NORMAL, 20, false, &attack, &error));
    modifiers.query.will_roll = true;
    modifiers.count = TD_FIGHTERS_MAX + 1;
    assert(!td_resolve_modified_attack_roll(&dice, &modifiers, 0, 10, TD_NORMAL, 20, false, &attack, &error));
    assert(!dice.next && !log.dice[0] && attack.natural == -1 && total == -1 && !saved);

    modifiers = roll_modifiers(TD_ROLL_SAVE);
    assert(!td_resolve_modified_save(&dice, &modifiers, 0, 10, TD_NORMAL, &total, &saved, &error));
    assert(strstr(error.message, "Missing a manual d4") && total == -1 && !saved);
    command.face_count = 3;
    command.faces[2] = 5;
    log = (TdGameResult){0};
    dice.next = 0;
    assert(!td_resolve_modified_save(&dice, &modifiers, 0, 10, TD_NORMAL, &total, &saved, &error));
    assert(strstr(error.message, "A d4 needs") && total == -1 && !saved);
    command.faces[2] = 1;
    log = (TdGameResult){0};
    dice.next = 0;
    assert(!td_resolve_modified_save(&dice, &modifiers, INT_MAX, 10, TD_NORMAL, &total, &saved, &error));
    assert(strstr(error.message, "out of range") && total == -1 && !saved);
    /* Failed commands discard their provisional dice. Retry each prefix
       on a fresh log and check that no partial attack was published. */
    modifiers = roll_modifiers(TD_ROLL_ATTACK);
    for (size_t n = 1; n <= 4; ++n) {
        command.face_count = n;
        log = (TdGameResult){0};
        dice.next = 0;
        bool ok = td_resolve_modified_attack_dice(&dice, &modifiers, 0, 14, 1, 6, 0, 0, NULL,
                                                  TD_NORMAL, false, &attack, &error);
        assert(dice.next == n && ok == (n == 4));
        if (!ok) {
            assert(attack.natural == -1);
            assert(strstr(error.message, n == 3 ? "Missing a manual d6" : "Missing a manual d4"));
        }
    }
    assert(attack.natural == 12 && attack.attack_total == 14 && attack.hit && attack.damage == 5);
}

static void test_receipt_ownership_capacity(void)
{
    TdPlayDice dice = {0};
    TdError error = {0};
    const TdReceiptRef parent = {TD_RECEIPT_AREA_CAST, 0};
    const TdReceiptRef child = {TD_RECEIPT_FORCED_MOVE, 0};
    for (size_t i = 0; i < TD_RECEIPT_OWNERSHIP_MAX; ++i)
        assert(td_receipt_ownership_add(&dice, parent, child, &error));
    assert(dice.receipt_ownership_count == TD_RECEIPT_OWNERSHIP_MAX);
    assert(!td_receipt_ownership_add(&dice, parent, child, &error));
    assert(dice.receipt_ownership_count == TD_RECEIPT_OWNERSHIP_MAX);
    assert(strstr(error.message, "receipt ownership limit"));
    TdReceiptOwnerState previous = td_receipt_owner_enter(&dice, child);
    assert(dice.receipt_owner.active && dice.receipt_owner.ref.collection == TD_RECEIPT_FORCED_MOVE);
    td_receipt_owner_leave(&dice, previous);
    assert(!dice.receipt_owner.active);
}

int main(void)
{
    /* Compare a level-one hireling with the SRD archmage's AC while Mage Armor
       is already active. No encounter template or rat state enters these calls. */
    enum { WIZARD_AC = 15, WIZARD_HP = 99, WIZARD_DEX = 2, WORKER_DEX = 1, WORKER_ATTACK = 4 };
    const TdGameCommand command = {.faces = {17, 8, 12, 4}, .face_count = 4};
    TdGameResult log = {0};
    TdPlayDice dice = {.command = &command, .result = &log};
    TdError error = {0};
    int totals[2];
    TdMeleeResult attack;
    assert(td_roll_initiative(&dice, WORKER_DEX, WIZARD_DEX, totals, &error));
    assert(totals[0] == 18 && totals[1] == 10);
    assert(td_resolve_melee(&dice, WORKER_ATTACK, WIZARD_AC, 6, 2, &attack, &error));
    assert(attack.hit && attack.attack_total == 16 && WIZARD_HP - attack.damage == 93);
    assert(dice.next == command.face_count);
    const int event_faces[] = {2, 3};
    test_area_pool_scope(TD_RULE_POOL_PER_EVENT, event_faces, 2, 5, 5, 2, 1);
    const int recipient_faces[] = {2, 3, 1, 2};
    test_area_pool_scope(TD_RULE_POOL_PER_RECIPIENT, recipient_faces, 4, 5, 3, 4, 2);
    test_actor_target_facts();
    test_prop_query_errors();
    test_scoped_consent();
    test_weapon_eligibility();
    test_prop_interaction_policy();
    test_typed_target_refs();
    test_attack_modifier_check();
    test_roll_modifier_check();
    test_roll_modifier_limits();
    test_modified_attacks();
    test_modified_naturals();
    test_modified_saves();
    test_save_options();
    test_save_thresholds();
    test_save_reuse();
    test_save_retry();
    test_save_overflow();
    test_empty_modifiers();
    test_modifier_failures();
    test_receipt_ownership_capacity();
    puts("Initiative and melee resolved against the archmage fixture.");
    return 0;
}
