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
    test_receipt_ownership_capacity();
    puts("Initiative and melee resolved against the archmage fixture.");
    return 0;
}
