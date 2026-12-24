#include "game_internal.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

static const TdRuleProgram rules[] = {
#include "rule-pilot.inc"
};

static const char *damage_type_name(TdDamageType type)
{
    static const char *names[TD_DAMAGE_TYPES] = {"bludgeoning", "piercing", "force", "fire", "radiant",
        "lightning", "cold", "necrotic", "acid", "psychic", "thunder", "poison", "slashing"};
    return type >= 0 && type < TD_DAMAGE_TYPES ? names[type] : "bludgeoning";
}

const TdRuleProgram *td_rule_find(TdRuleKind kind, const char *key)
{
    for (size_t i = 0; i < sizeof rules / sizeof rules[0]; ++i) {
        const TdRuleProgram *rule = &rules[i];
        if (rule->kind == kind && !strcasecmp(key, kind == TD_RULE_DRINK ? rule->item : rule->id))
            return rule;
    }
    return NULL;
}

void td_area_rule_snapshot_capture(TdAreaEffect *area, const TdRuleProgram *rule)
{
    if (!area || !rule || rule->kind != TD_RULE_AREA_TRIGGER_SPELL || rule->step_count > 6) return;
    area->rule_snapshot_version = 3;
    area->rule_roll_timing = rule->roll_timing;
    area->rule_pool_scope = rule->pool_scope;
    area->rule_save_numerator = rule->save_success_numerator;
    area->rule_save_denominator = rule->save_success_denominator;
    area->rule_step_count = (int)rule->step_count;
    area->rule_pool_base_level = rule->pool_base_level;
    area->rule_pool_count = rule->pool.count;
    area->rule_pool_sides = rule->pool.sides;
    area->rule_pool_bonus = rule->pool.bonus;
    area->rule_pool_per_slot = rule->pool.per_slot;
    area->rule_second_pool_count = rule->second_pool.count;
    area->rule_second_pool_sides = rule->second_pool.sides;
    area->rule_second_pool_bonus = rule->second_pool.bonus;
    area->rule_second_pool_per_slot = rule->second_pool.per_slot;
    area->rule_second_damage_type = rule->second_damage_type;
    for (size_t i = 0; i < rule->step_count; ++i) {
        area->rule_step_ops[i] = rule->steps[i].op;
        area->rule_step_guards[i] = rule->steps[i].guard;
    }
}

bool td_area_rule_snapshot_restore(const TdAreaEffect *area, const TdRuleProgram *base,
                                   TdRuleProgram *snapshot, TdError *error)
{
    if (!base || !snapshot || base->kind != TD_RULE_AREA_TRIGGER_SPELL)
        return td_fail(error, "The saved area trigger rule is unavailable.");
    *snapshot = *base;
    if (!area || !area->rule_snapshot_version) return true;
    if ((area->rule_snapshot_version < 1 || area->rule_snapshot_version > 3)
        || area->rule_roll_timing < TD_RULE_ROLL_AFTER_SAVES
        || area->rule_roll_timing > TD_RULE_ROLL_BEFORE_SAVES
        || area->rule_pool_scope < TD_RULE_POOL_NONE || area->rule_pool_scope > TD_RULE_POOL_PER_EVENT
        || area->rule_save_numerator < 0 || area->rule_save_denominator < 1
        || area->rule_save_numerator > area->rule_save_denominator
        || area->rule_step_count < 2 || area->rule_step_count > 6)
        return td_fail(error, "The saved area trigger rule snapshot is invalid.");
    snapshot->roll_timing = (TdRuleRollTiming)area->rule_roll_timing;
    snapshot->pool_scope = (TdRulePoolScope)area->rule_pool_scope;
    snapshot->save_success_numerator = area->rule_save_numerator;
    snapshot->save_success_denominator = area->rule_save_denominator;
    snapshot->step_count = (size_t)area->rule_step_count;
    if (area->rule_snapshot_version >= 2) {
        if (area->rule_pool_count < 0 || area->rule_pool_count > 20
            || area->rule_pool_sides < 0 || area->rule_pool_sides > 20
            || area->rule_pool_bonus < 0 || area->rule_pool_bonus > 100
            || area->rule_pool_per_slot < 0 || area->rule_pool_per_slot > 10
            || (area->rule_pool_count && (area->rule_pool_base_level < 1 || area->rule_pool_base_level > 9)))
            return td_fail(error, "The saved area trigger pool is invalid.");
        snapshot->pool_base_level = area->rule_pool_base_level;
        snapshot->pool.count = area->rule_pool_count;
        snapshot->pool.sides = area->rule_pool_sides;
        snapshot->pool.bonus = area->rule_pool_bonus;
        snapshot->pool.per_slot = area->rule_pool_per_slot;
    }
    if (area->rule_snapshot_version >= 3) {
        if (area->rule_second_pool_count < 0 || area->rule_second_pool_count > 20
            || area->rule_second_pool_sides < 0 || area->rule_second_pool_sides > 20
            || area->rule_second_pool_bonus < 0 || area->rule_second_pool_bonus > 100
            || area->rule_second_pool_per_slot < 0 || area->rule_second_pool_per_slot > 10
            || area->rule_second_damage_type < 0 || area->rule_second_damage_type >= TD_DAMAGE_TYPES)
            return td_fail(error, "The saved second area trigger pool is invalid.");
        snapshot->second_pool.count = area->rule_second_pool_count;
        snapshot->second_pool.sides = area->rule_second_pool_sides;
        snapshot->second_pool.bonus = area->rule_second_pool_bonus;
        snapshot->second_pool.per_slot = area->rule_second_pool_per_slot;
        snapshot->second_damage_type = (TdDamageType)area->rule_second_damage_type;
        snapshot->second_damage_name = damage_type_name(snapshot->second_damage_type);
    }
    for (size_t i = 0; i < snapshot->step_count; ++i) {
        int op = area->rule_step_ops[i], guard = area->rule_step_guards[i];
        if (op < TD_RULE_SPEND_SPELL_SLOT || op > TD_RULE_APPLY_CONTAGION
            || guard < TD_RULE_IF_ALWAYS || guard > TD_RULE_IF_FAILED_SAVE)
            return td_fail(error, "The saved area trigger operation is invalid.");
        snapshot->steps[i].op = (TdRuleOp)op;
        snapshot->steps[i].guard = (TdRuleGuard)guard;
    }
    if (snapshot->steps[0].op != TD_RULE_SELECT_AREA_TARGETS)
        return td_fail(error, "The saved area trigger order is invalid.");
    return true;
}

static const char *actor_id(const TdRuleFrame *frame, int seat)
{
    return seat ? frame->encounter->fighters[seat].npc.id : frame->state->actor.id;
}

void td_cast_origin_json(const TdCastOrigin *origin, char field[TD_ORIGIN_JSON_SIZE])
{
    /* Both command submission and save loading restrict IDs to safe ASCII. */
    if (!origin->id[0]) field[0] = '\0';
    else snprintf(field, TD_ORIGIN_JSON_SIZE, ",\"origin_cast_id\":\"%s\"", origin->id);
}

static bool record(const TdRuleProgram *rule, TdRuleFrame *frame, int recipient,
                   const char *event, const char *outcome, TdError *error)
{
    char *events = frame->dice->rule_events;
    size_t used = strlen(events), left = sizeof frame->dice->rule_events - used;
    char target[TD_LOCATION_ID_SIZE + TD_MAX_ACTOR_ID + 48] = "";
    char target_ref[TD_LOCATION_ID_SIZE + TD_MAX_ACTOR_ID + 64] = "";
    if (recipient >= 0)
        snprintf(target, sizeof target, ",\"target\":{\"kind\":\"%s\",\"id\":\"%s\"}",
                 recipient ? "npc" : "player", actor_id(frame, recipient));
    else if (frame->prop) {
        snprintf(target, sizeof target, ",\"target\":{\"kind\":\"prop\",\"id\":\"%s\"}", frame->prop->id);
        snprintf(target_ref, sizeof target_ref,
                 ",\"target_ref\":{\"kind\":\"prop\",\"scene\":\"%s\",\"id\":\"%s\"}",
                 frame->state->location_id, frame->prop->id);
    }
    char origin[TD_ORIGIN_JSON_SIZE];
    td_cast_origin_json(&frame->area.origin, origin);
    int written = snprintf(events + used, left,
        "%s{\"type\":\"%s\",\"rule\":\"%s\",\"source\":{\"kind\":\"%s\",\"id\":\"%s\"}%s%s%s%s}",
        used ? "," : "", event, rule->id, frame->source ? "npc" : "player",
        actor_id(frame, frame->source), origin, target, target_ref, outcome);
    frame->dice->rule_origin_bytes += strlen(origin);
    if (written < 0 || (size_t)written >= left
        || used + (size_t)written >= TD_EVENT_BYTES + frame->dice->rule_origin_bytes)
        return td_fail(error, "The rule receipt reached its event limit.");
    size_t event_index = frame->dice->rule_event_count;
    if (frame->dice->receipt_owner.active
        && !td_receipt_ownership_add(frame->dice, frame->dice->receipt_owner.ref,
            (TdReceiptRef){TD_RECEIPT_RULE_EVENT, event_index}, error)) return false;
    if (!strcmp(event, "saving-throw")) {
        frame->save_rule_event_index = event_index;
        frame->has_save_rule_event = true;
    }
    ++frame->dice->rule_event_count;
    return true;
}

bool td_rule_record_condition(const TdRuleProgram *rule, TdPlayState *state, TdEncounter *encounter,
                              TdPlayDice *dice, int source, int target, const char *event,
                              int total, bool saved, TdError *error)
{
    TdRuleFrame frame = {.state = state, .encounter = encounter, .dice = dice, .source = source};
    char detail[96];
    if (!strcmp(event, "condition-cleaned-up")) detail[0] = '\0';
    else if (!strcmp(event, "condition-transitioned"))
        snprintf(detail, sizeof detail, ",\"total\":%d,\"stage\":\"%s\"", total,
                 rule->condition_failure_transition == TD_RULE_TRANSITION_DISEASE_SELECTION
                    ? "disease-selection" : "petrified");
    else snprintf(detail, sizeof detail, ",\"total\":%d,\"saved\":%s", total, saved ? "true" : "false");
    return record(rule, &frame, target, event, detail, error);
}

static bool pool_group_detail(char *detail, size_t capacity, const TdSpellSaveTarget *hit,
                              const TdAreaCast *cast, const char *scope, TdError *error)
{
    if (!hit->pool_group_count || hit->pool_group_count > 2)
        return td_fail(error, "A triggered area pool has no bounded roll groups.");
    int written = snprintf(detail, capacity,
        ",\"amount\":%d,\"scope\":\"%s\",\"pool_groups\":[",
        hit->pool, scope);
    if (written < 0 || (size_t)written >= capacity)
        return td_fail(error, "The area pool receipt reached its size limit.");
    size_t used = (size_t)written;
    for (size_t i = 0; i < hit->pool_group_count; ++i) {
        const TdPoolGroupReceipt *group = &hit->pool_groups[i];
        const char *damage_type = i && cast->second_type ? cast->second_type : cast->damage_type;
        written = snprintf(detail + used, capacity - used,
            "%s{\"damage_type\":\"%s\",\"first_die\":%zu,\"dice\":%d,\"sides\":%d,\"bonus\":%d}",
            i ? "," : "", damage_type ? damage_type : "unknown", group->first_die,
            group->count, group->sides, group->bonus);
        if (written < 0 || (size_t)written >= capacity - used)
            return td_fail(error, "The area pool receipt reached its size limit.");
        used += (size_t)written;
    }
    written = snprintf(detail + used, capacity - used, "]");
    return (written >= 0 && (size_t)written < capacity - used)
        || td_fail(error, "The area pool receipt reached its size limit.");
}

static bool roll_pool(TdRuleFrame *frame, TdError *error)
{
    int count = frame->count * (frame->attack.critical ? 2 : 1);
    if (frame->area_rule && frame->area_rule->kind == TD_RULE_AREA_TRIGGER_SPELL) {
        if (frame->area_rule->pool_scope != TD_RULE_POOL_PER_RECIPIENT
            && frame->area_rule->pool_scope != TD_RULE_POOL_PER_EVENT)
            return td_fail(error, "A triggered area pool needs recipient or event scope.");
        if (!frame->spell_save) return td_fail(error, "A triggered area pool needs its target save result.");
        TdSpellSaveTarget *hit = frame->spell_save;
        if (frame->area_rule->pool_scope == TD_RULE_POOL_PER_EVENT) {
            if (!frame->event_pool)
                return td_fail(error, "A per-event pool needs an active event scope.");
            if (!frame->event_pool->rolled) {
                frame->event_pool->pool = frame->bonus;
                frame->event_pool->second_pool = frame->second_bonus;
                frame->event_pool->pool_group_count = frame->second_count ? 2 : 1;
                frame->event_pool->pool_groups[0] = (TdPoolGroupReceipt){
                    .first_die = frame->dice->next, .count = count, .sides = frame->sides,
                    .bonus = frame->bonus};
                for (int i = 0; i < count; ++i) {
                    int face = td_play_die(frame->dice, frame->sides, error);
                    if (!face) return false;
                    frame->event_pool->pool += face;
                }
                if (frame->second_count) frame->event_pool->pool_groups[1] = (TdPoolGroupReceipt){
                    .first_die = frame->dice->next, .count = frame->second_count,
                    .sides = frame->second_sides, .bonus = frame->second_bonus};
                for (int i = 0; i < frame->second_count; ++i) {
                    int face = td_play_die(frame->dice, frame->second_sides, error);
                    if (!face) return false;
                    frame->event_pool->second_pool += face;
                }
                frame->event_pool->rolled = true;
            }
            hit->pool = frame->event_pool->pool;
            hit->second_pool = frame->event_pool->second_pool;
            hit->pool_group_count = frame->event_pool->pool_group_count;
            memcpy(hit->pool_groups, frame->event_pool->pool_groups, sizeof hit->pool_groups);
            frame->amount = hit->pool;
            if (frame->event_pool->receipt_recorded) return true;
            char detail[384];
            if (!pool_group_detail(detail, sizeof detail, hit, &frame->dice->area_cast,
                                   "per-event", error)) return false;
            if (!record(frame->area_rule, frame, frame->target, "damage-pool-rolled", detail, error)) return false;
            frame->event_pool->receipt_recorded = true;
            return true;
        }
        hit->pool = frame->bonus;
        hit->second_pool = frame->second_bonus;
        hit->pool_group_count = frame->second_count ? 2 : 1;
        hit->pool_groups[0] = (TdPoolGroupReceipt){
            .first_die = frame->dice->next, .count = count, .sides = frame->sides,
            .bonus = frame->bonus};
        for (int i = 0; i < count; ++i) {
            int face = td_play_die(frame->dice, frame->sides, error);
            if (!face) return false;
            hit->pool += face;
        }
        if (frame->second_count) hit->pool_groups[1] = (TdPoolGroupReceipt){
            .first_die = frame->dice->next, .count = frame->second_count,
            .sides = frame->second_sides, .bonus = frame->second_bonus};
        for (int i = 0; i < frame->second_count; ++i) {
            int face = td_play_die(frame->dice, frame->second_sides, error);
            if (!face) return false;
            hit->second_pool += face;
        }
        frame->amount = hit->pool;
        char detail[384];
        if (!pool_group_detail(detail, sizeof detail, hit, &frame->dice->area_cast,
                               "per-recipient", error)) return false;
        return record(frame->area_rule, frame, frame->target, "damage-pool-rolled", detail, error);
    }
    if (frame->area_rule && frame->area_rule->kind == TD_RULE_AREA_DAMAGE_SPELL
        && frame->area_rule->pool_scope != TD_RULE_POOL_CAST_SHARED)
        return td_fail(error, "An area cast pool must be shared by the cast.");
    frame->amount = frame->bonus;
    for (int i = 0; i < count; ++i) {
        int face = td_play_die(frame->dice, frame->sides, error);
        if (!face) return false;
        frame->amount += face;
    }
    if (frame->area_rule) frame->dice->area_cast.pool = frame->amount;
    if (frame->area_rule) {
        frame->dice->area_cast.second_pool = frame->second_bonus;
        frame->dice->area_cast.pool_group_count = frame->second_count ? 2 : 1;
        frame->dice->area_cast.pool_groups[0] = (TdPoolGroupReceipt){
            .first_die = frame->dice->next - (size_t)count, .count = count,
            .sides = frame->sides, .bonus = frame->bonus};
        if (frame->second_count) frame->dice->area_cast.pool_groups[1] = (TdPoolGroupReceipt){
            .first_die = frame->dice->next, .count = frame->second_count,
            .sides = frame->second_sides, .bonus = frame->second_bonus};
        for (int i = 0; i < frame->second_count; ++i) {
            int face = td_play_die(frame->dice, frame->second_sides, error);
            if (!face) return false;
            frame->dice->area_cast.second_pool += face;
        }
    }
    return true;
}

static bool save_dexterity(TdRuleFrame *frame, TdError *error)
{
    int seat = frame->target;
    frame->save_rolled = (seat || frame->state->hp) && !td_incapacitated(frame->encounter, seat);
    if (!frame->save_rolled) return true;
    TdEdge edge = td_combat_heavy_load(frame->state, frame->encounter, seat) ? TD_DISADVANTAGE
        : td_condition_save_edge(frame->encounter, seat, TD_DEX);
    return td_combat_save(frame->state, frame->encounter, seat, frame->dice,
        td_fighter_save_modifier(frame->state, frame->encounter, seat, TD_DEX),
        frame->area.dc, edge, &frame->save_total, &frame->saved, error);
}

static bool run_step(const TdRuleProgram *rule, TdRuleFrame *frame, const TdRuleStep *step, TdError *error)
{
    TdHealingResult *healing = &frame->dice->healing;
    char detail[512];
    switch (step->op) {
    case TD_RULE_SPEND_SPELL_SLOT:
        if (!frame->spend_slot(frame, error)) return false;
        snprintf(detail, sizeof detail, ",\"level\":%d,\"countered\":%s",
                 frame->level, frame->stopped ? "true" : "false");
        return record(rule, frame, frame->target, "spell-slot-spent", detail, error);
    case TD_RULE_CHECK_COUNTERSPELL:
        if (!frame->check_counterspell(frame, error)) return false;
        return !frame->stopped || record(rule, frame, frame->target, "spell-countered", "", error);
    case TD_RULE_SPELL_ATTACK:
        if (!frame->roll_attack(frame, error)) return false;
        if (frame->prop)
            snprintf(detail, sizeof detail,
                ",\"total\":%d,\"hit\":%s,\"critical\":%s",
                frame->attack.attack_total, frame->attack.hit ? "true" : "false",
                frame->attack.critical ? "true" : "false");
        else {
            const TdActorRef target = td_combatant_ref(frame->state, frame->encounter, frame->target);
            TdTargetCandidate candidate = {.target = {.kind = TD_TARGET_ACTOR, .actor = target},
                .decision = TD_TARGET_CANDIDATE_SELECTED, .result_index = 0};
            char target_json[TD_LOCATION_ID_SIZE + TD_MAX_ACTOR_ID + 64];
            if (!td_target_ref_json(&candidate.target, target_json, sizeof target_json))
                return td_fail(error, "Spell attack has an invalid target reference.");
            snprintf(detail, sizeof detail,
                ",\"total\":%d,\"hit\":%s,\"critical\":%s,"
                "\"candidates\":[{\"target\":%s,"
                "\"decision\":\"selected\",\"result_index\":0}],"
                "\"results\":[{\"total\":%d,\"hit\":%s,\"critical\":%s}]",
                frame->attack.attack_total, frame->attack.hit ? "true" : "false",
                frame->attack.critical ? "true" : "false", target_json,
                frame->attack.attack_total, frame->attack.hit ? "true" : "false",
                frame->attack.critical ? "true" : "false");
        }
        size_t event_index = frame->dice->rule_event_count;
        if (!record(rule, frame, frame->target, "attack", detail, error)) return false;
        if (rule->kind == TD_RULE_ATTACK_SPELL) {
            if (!td_receipt_ownership_add(frame->dice,
                    (TdReceiptRef){TD_RECEIPT_SPELL_ATTACK_RESULT, 0},
                    (TdReceiptRef){TD_RECEIPT_RULE_EVENT, event_index}, error)) return false;
            frame->dice->receipt_owner = (TdReceiptOwnerState){.active = true,
                .ref = {TD_RECEIPT_SPELL_ATTACK_RESULT, 0}};
        }
        return true;
    case TD_RULE_SAVING_THROW: {
        bool ok = rule->kind == TD_RULE_SAVE_CONDITION_SPELL || rule->kind == TD_RULE_CONDITION_LIFECYCLE
            ? frame->roll_condition_save && frame->roll_condition_save(frame, error)
            : frame->roll_save && frame->roll_save(frame, error);
        if (!ok) return false;
        if (rule->kind == TD_RULE_SAVE_CONDITION_SPELL || rule->kind == TD_RULE_CONDITION_LIFECYCLE) {
            snprintf(detail, sizeof detail, ",\"ability\":\"%s\",\"dc\":%d,\"total\":%d,\"saved\":%s",
                     frame->name, frame->dice->direct_save.dc, frame->save_total, frame->saved ? "true" : "false");
            return record(rule, frame, frame->target, "saving-throw", detail, error);
        }
        const TdDirectSave *cast = &frame->dice->direct_save;
        const TdSpellSaveTarget *save = frame->spell_save;
        char total[24] = "null";
        if (save->rolled) snprintf(total, sizeof total, "%d", save->total);
        snprintf(detail, sizeof detail, ",\"ability\":\"%s\",\"dc\":%d,\"cover\":%d,\"total\":%s,\"saved\":%s",
                 cast->save_ability, cast->dc, save->cover, total, save->saved ? "true" : "false");
        return record(rule, frame, frame->target, "saving-throw", detail, error);
    }
    case TD_RULE_APPLY_SAVE_CONDITION:
    {
        if (frame->spell_save) {
            frame->saved = frame->spell_save->saved;
            frame->save_total = frame->spell_save->total;
        }
        size_t condition_event_start = frame->dice->condition_event_count;
        size_t form_event_start = frame->dice->form_event_count;
        if (!frame->apply_save_condition || !frame->apply_save_condition(frame, error)) return false;
        if (frame->has_save_rule_event) {
            for (size_t i = condition_event_start; i < frame->dice->condition_event_count; ++i)
                if (!td_receipt_ownership_add(frame->dice,
                        (TdReceiptRef){TD_RECEIPT_RULE_EVENT, frame->save_rule_event_index},
                        (TdReceiptRef){TD_RECEIPT_CONDITION_EVENT, i}, error)) return false;
            for (size_t i = form_event_start; i < frame->dice->form_event_count; ++i)
                if (!td_receipt_ownership_add(frame->dice,
                        (TdReceiptRef){TD_RECEIPT_RULE_EVENT, frame->save_rule_event_index},
                        (TdReceiptRef){TD_RECEIPT_FORM_EVENT, i}, error)) return false;
        }
        snprintf(detail, sizeof detail, ",\"condition\":\"%s\",\"saved\":%s",
                 rule->id, frame->saved ? "true" : "false");
        return record(rule, frame, frame->target, "save-condition-resolved", detail, error);
    }
    case TD_RULE_APPLY_CONTAGION:
        if (!frame->apply_contagion || !frame->apply_contagion(frame, error)) return false;
        snprintf(detail, sizeof detail, ",\"dc\":%d", frame->dice->direct_save.dc);
        return record(rule, frame, frame->target, "condition-applied", detail, error);
    case TD_RULE_ROLL_POOL:
        if ((rule->kind == TD_RULE_ATTACK_SPELL || rule->kind == TD_RULE_SAVE_SPELL)
            && rule->pool_scope != TD_RULE_POOL_CAST_SHARED)
            return td_fail(error, "A direct spell pool must have an explicit cast-shared scope.");
        return roll_pool(frame, error);
    case TD_RULE_DAMAGE:
        if (!frame->damage(frame, error)) return false;
        snprintf(detail, sizeof detail, ",\"amount\":%d,\"damage_type\":\"%s\"",
                 frame->amount, frame->damage_name);
        return record(rule, frame, frame->target, "damage", detail, error);
    case TD_RULE_RESOLVE_AREA_DAMAGE:
        if (!frame->resolve_area_damage || !frame->resolve_area_damage(frame, error)) return false;
        if (rule->kind == TD_RULE_AREA_TRIGGER_SPELL || rule->kind == TD_RULE_AREA_RESTRAINT_SPELL) {
            const TdSpellSaveTarget *hit = frame->spell_save;
            const TdAreaCast *cast = &frame->dice->area_cast;
            if (cast->second_type) {
                snprintf(detail, sizeof detail,
                    ",\"amount\":%d,\"damage_parts\":[{\"damage_type\":\"%s\",\"pool\":%d,\"damage\":%d},"
                    "{\"damage_type\":\"%s\",\"pool\":%d,\"damage\":%d}]",
                    hit->damage, cast->damage_type, hit->pool, hit->damage - hit->second_damage,
                    cast->second_type, hit->second_pool, hit->second_damage);
            } else {
                snprintf(detail, sizeof detail, ",\"amount\":%d,\"rolled_damage\":%d,\"damage_type\":\"%s\"",
                         hit->damage, hit->pool, cast->damage_type);
            }
            return record(rule, frame, frame->target, "damage", detail, error);
        }
        for (size_t i = 0; i < frame->area_target_count; ++i) {
            const TdSpellSaveTarget *hit = &frame->dice->area_cast.hits[i];
            const TdAreaCast *cast = &frame->dice->area_cast;
            int seat = frame->area_targets[i];
            if (cast->second_type) {
                snprintf(detail, sizeof detail,
                    ",\"amount\":%d,\"damage_parts\":[{\"damage_type\":\"%s\",\"pool\":%d,\"damage\":%d},"
                    "{\"damage_type\":\"%s\",\"pool\":%d,\"damage\":%d}]",
                    hit->damage, cast->damage_type, cast->pool, hit->damage - hit->second_damage,
                    cast->second_type, cast->second_pool, hit->second_damage);
            } else {
                snprintf(detail, sizeof detail, ",\"amount\":%d,\"damage_type\":\"%s\"",
                         hit->damage, cast->damage_type);
            }
            TdReceiptOwnerState previous_owner = td_receipt_owner_enter(frame->dice,
                (TdReceiptRef){TD_RECEIPT_AREA_TARGET, i});
            bool ok = record(rule, frame, seat, "damage", detail, error);
            td_receipt_owner_leave(frame->dice, previous_owner);
            if (!ok) return false;
        }
        return true;
    case TD_RULE_SELECT_AREA_TARGETS:
        if (!frame->select_area_targets || !frame->select_area_targets(frame, error)) return false;
        {
            const TdAreaCast *cast = &frame->dice->area_cast;
            char detail[2048];
            size_t used = (size_t)snprintf(detail, sizeof detail, ",\"count\":%zu,\"targets\":[",
                                           frame->area_target_count);
            for (size_t i = 0; i < frame->area_target_count; ++i) {
                int seat = frame->area_targets[i];
                int written = snprintf(detail + used, sizeof detail - used,
                    "%s{\"kind\":\"%s\",\"id\":\"%s\"}", i ? "," : "",
                    seat ? "npc" : "player", actor_id(frame, seat));
                if (written < 0 || (size_t)written >= sizeof detail - used)
                    return td_fail(error, "Area target receipt reached its event limit.");
                used += (size_t)written;
            }
            int written = snprintf(detail + used, sizeof detail - used, "],\"candidates\":[");
            if (written < 0 || (size_t)written >= sizeof detail - used)
                return td_fail(error, "Area target receipt reached its event limit.");
            used += (size_t)written;
            for (size_t i = 0; i < cast->candidate_count; ++i) {
                const TdTargetCandidate *candidate = &cast->candidates[i];
                char target[TD_LOCATION_ID_SIZE + TD_MAX_ACTOR_ID + 64];
                if (!td_target_ref_json(&candidate->target, target, sizeof target))
                    return td_fail(error, "Area candidate has an invalid target reference.");
                const char *decision = candidate->decision == TD_TARGET_CANDIDATE_SELECTED ? "selected"
                    : candidate->decision == TD_TARGET_CANDIDATE_INACTIVE ? "inactive" : "outside-footprint";
                if (candidate->result_index >= 0)
                    written = snprintf(detail + used, sizeof detail - used,
                        "%s{\"target\":%s,\"decision\":\"%s\",\"result_index\":%d}",
                        i ? "," : "", target, decision, candidate->result_index);
                else
                    written = snprintf(detail + used, sizeof detail - used,
                        "%s{\"target\":%s,\"decision\":\"%s\",\"result_index\":null}",
                        i ? "," : "", target, decision);
                if (written < 0 || (size_t)written >= sizeof detail - used)
                    return td_fail(error, "Area candidate receipt reached its event limit.");
                used += (size_t)written;
            }
            if (used + 2 > sizeof detail) return td_fail(error, "Area candidate receipt reached its event limit.");
            detail[used++] = ']';
            detail[used] = '\0';
            return record(rule, frame, -1, "area-targets-selected", detail, error);
        }
    case TD_RULE_AREA_SAVING_THROWS:
        if (!frame->roll_area_save) return td_fail(error, "Area saves need native save rules.");
        if (rule->kind == TD_RULE_AREA_TRIGGER_SPELL
            || rule->kind == TD_RULE_AREA_RESTRAINT_SPELL
            || rule->kind == TD_RULE_AREA_CONDITION_SPELL) {
            if (!frame->spell_save || !frame->roll_area_save(frame, error)) return false;
            frame->saved = frame->spell_save->saved;
            if (rule->kind == TD_RULE_AREA_TRIGGER_SPELL && !frame->spell_save->rolled) return true;
            char detail[128];
            snprintf(detail, sizeof detail,
                     ",\"ability\":\"%s\",\"dc\":%d,\"cover\":%d,\"total\":%d,\"saved\":%s",
                     frame->dice->area_cast.save_ability, frame->dice->area_cast.dc,
                     frame->spell_save->cover, frame->spell_save->total,
                     frame->spell_save->saved ? "true" : "false");
            return record(rule, frame, frame->target, "saving-throw", detail, error);
        }
        for (size_t i = 0; i < frame->area_target_count; ++i) {
            frame->target = frame->area_targets[i];
            frame->spell_save = &frame->dice->area_cast.hits[i];
            if (!frame->roll_area_save(frame, error)) return false;
            char detail[128];
            snprintf(detail, sizeof detail,
                     ",\"ability\":\"%s\",\"dc\":%d,\"cover\":%d,\"total\":%d,\"saved\":%s",
                     frame->dice->area_cast.save_ability, frame->dice->area_cast.dc,
                     frame->spell_save->cover, frame->spell_save->total,
                     frame->spell_save->saved ? "true" : "false");
            if (!record(rule, frame, frame->target, "saving-throw", detail, error)) return false;
        }
        return true;
    case TD_RULE_APPLY_TURN_CONDITION: {
        if (frame->target < 0)
            return td_fail(error, "A turn condition needs an actor target.");
        if (!td_attack_condition_eligible(frame->state, frame->encounter, frame->target, step->condition))
            return true;
        int total = frame->spell_save ? frame->spell_save->total : frame->attack.attack_total;
        if (!td_apply_turn_rider(frame->state, frame->encounter, frame->dice, frame->target,
                                 step->condition, total, 0, error))
            return false;
        frame->condition_note = td_turn_condition_note(step->condition);
        snprintf(detail, sizeof detail, ",\"condition\":\"%s\"", step->condition_id);
        return record(rule, frame, frame->target, "condition-applied", detail, error);
    }
    case TD_RULE_CONSUME_ITEM:
        if (!td_inventory_take_row(frame->campaign->db, frame->item, 1, error)) return false;
        if (rule->kind == TD_RULE_AREA_ITEM) {
            TdPlayState *state = frame->state;
            if (!td_load_read(frame->campaign, state, &state->combat_load, &state->load_size, NULL, NULL, error))
                return false;
            td_load_refresh_combat(state, frame->encounter, false);
        }
        snprintf(detail, sizeof detail, ",\"remaining\":%d", frame->item->quantity - 1);
        return record(rule, frame, frame->target, "item-consumed", detail, error);
    case TD_RULE_HEAL:
        frame->reactions_before_heal = strlen(frame->dice->reactions);
        healing->amount = frame->amount < 0 ? 0 : frame->amount;
        int target = frame->target >= 0 ? frame->target : frame->source;
        td_apply_combat_healing(frame->state, frame->encounter, target, healing);
        snprintf(detail, sizeof detail, ",\"rolled_amount\":%d,\"restored\":%d,\"blocked\":%s",
                 healing->amount, healing->restored, healing->blocked ? "true" : "false");
        return record(rule, frame, target, "healing", detail, error);
    case TD_RULE_PLACE_AREA:
        frame->area.kind = rule->area_kind;
        snprintf(detail, sizeof detail, ",\"x\":%d,\"y\":%d,\"expires\":%d,\"dc\":%d",
                 frame->area.x, frame->area.y, frame->area.expires, frame->area.dc);
        return record(rule, frame, frame->target, "area-placed", detail, error)
            && td_area_place(frame->state, frame->encounter, frame->dice, frame->source, frame->area, error);
    case TD_RULE_DEXTERITY_SAVE: {
        if (!save_dexterity(frame, error)) return false;
        char total[24] = "null";
        if (frame->save_rolled) snprintf(total, sizeof total, "%d", frame->save_total);
        snprintf(detail, sizeof detail, ",\"trigger\":\"%s\",\"dc\":%d,\"total\":%s,\"saved\":%s",
                 frame->trigger, frame->area.dc, total, frame->saved ? "true" : "false");
        return record(rule, frame, frame->target, "dexterity-save", detail, error);
    }
    case TD_RULE_APPLY_PRONE:
        frame->encounter->fighters[frame->target].prone = frame->fell = true;
        return record(rule, frame, frame->target, "prone-applied", "", error);
    case TD_RULE_RESOLVE_RESTRAINT:
        if (!frame->resolve_area_restraint) return td_fail(error, "Area restraint needs a native state adapter.");
        frame->restraint_applied = false;
        frame->restraint_active = false;
        if (!frame->resolve_area_restraint(frame, error)) return false;
        snprintf(detail, sizeof detail, ",\"applied\":%s,\"active\":%s",
                 frame->restraint_applied ? "true" : "false", frame->restraint_active ? "true" : "false");
        return record(rule, frame, frame->target, "restraint-resolved", detail, error);
    }
    return td_fail(error, "Unknown compiled rule operation.");
}

static bool run_save_targets(const TdRuleProgram *rule, TdRuleFrame *frame, const TdRuleStep *step,
                             TdError *error)
{
    TdDirectSave *cast = &frame->dice->direct_save;
    bool all_saved = true;
    for (int i = 0; i < cast->hit_count; ++i) {
        TdSpellSaveTarget *save = &cast->hits[i];
        if (step->guard == TD_RULE_IF_FAILED_SAVE && save->saved) continue;

        /* Each damage step starts with the same rolled pool. A target's defenses
           and condition note belong only to that target. */
        TdRuleFrame target = *frame;
        target.target = frame->save_targets[i];
        target.spell_save = save;
        if (step->op == TD_RULE_SAVING_THROW
            && !td_receipt_ownership_add(frame->dice,
                (TdReceiptRef){TD_RECEIPT_DIRECT_SAVE, 0},
                (TdReceiptRef){TD_RECEIPT_DIRECT_SAVE_TARGET, (size_t)i}, error)) return false;
        TdReceiptOwnerState previous_owner = td_receipt_owner_enter(frame->dice,
            (TdReceiptRef){TD_RECEIPT_DIRECT_SAVE_TARGET, (size_t)i});
        bool ok = run_step(rule, &target, step, error);
        td_receipt_owner_leave(frame->dice, previous_owner);
        if (!ok) return false;
        all_saved &= save->saved;
        if (target.condition_note) frame->save_notes[i] = target.condition_note;
    }
    if (step->op == TD_RULE_SAVING_THROW) frame->saved = all_saved;
    return true;
}

bool td_rule_execute_steps(const TdRuleProgram *rule, TdRuleFrame *frame, size_t first, size_t end, TdError *error)
{
    if (first > end || end > rule->step_count) return td_fail(error, "Invalid compiled rule step range.");
    if ((rule->kind == TD_RULE_AREA_TRIGGER_SPELL || rule->kind == TD_RULE_AREA_RESTRAINT_SPELL
         || rule->kind == TD_RULE_AREA_CONDITION_SPELL)
        && first == 0 && end == rule->step_count) {
        if (!rule->step_count || rule->steps[0].op != TD_RULE_SELECT_AREA_TARGETS
            || !run_step(rule, frame, &rule->steps[0], error)) return false;
        size_t target_count = frame->area_target_count;
        TdRuleEventPool event_pool = {0};
        for (size_t i = 0; i < target_count; ++i) {
            TdRuleFrame target = *frame;
            target.event_pool = &event_pool;
            target.target = frame->area_targets[i];
            target.area_targets[0] = target.target;
            target.area_target_count = 1;
            target.spell_save = &frame->dice->area_cast.hits[i];
            TdReceiptOwnerState previous_owner = td_receipt_owner_enter(frame->dice,
                (TdReceiptRef){TD_RECEIPT_AREA_TARGET, i});
            for (size_t step = 1; step < end && !target.stopped; ++step) {
                const TdRuleStep *operation = &rule->steps[step];
                if (operation->guard == TD_RULE_IF_FAILED_SAVE && target.saved) continue;
                if (!run_step(rule, &target, operation, error)) return false;
                if (operation->op == TD_RULE_AREA_SAVING_THROWS)
                    target.saved = target.spell_save->saved;
            }
            td_receipt_owner_leave(frame->dice, previous_owner);
        }
        return true;
    }
    for (size_t i = first; i < end && !frame->stopped; ++i) {
        const TdRuleStep *step = &rule->steps[i];
        if ((step->guard == TD_RULE_IF_HIT && !frame->attack.hit)
            || (step->guard == TD_RULE_IF_FAILED_SAVE && frame->saved)) continue;
        bool per_target = frame->save_targets && (step->op == TD_RULE_SAVING_THROW
            || step->op == TD_RULE_DAMAGE || step->op == TD_RULE_APPLY_TURN_CONDITION);
        bool ok = per_target ? run_save_targets(rule, frame, step, error) : run_step(rule, frame, step, error);
        if (!ok) return false;
    }
    return true;
}

bool td_rule_execute(const TdRuleProgram *rule, TdRuleFrame *frame, TdError *error)
{
    return td_rule_execute_steps(rule, frame, 0, rule->step_count, error);
}

bool td_rule_slick_ended(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                        const TdAreaEffect *area, const char *reason, TdError *error)
{
    const TdRuleProgram *rule = td_rule_find(TD_RULE_AREA_EXPOSURE, "slick-v1");
    TdRuleFrame frame = {.state = state, .encounter = encounter, .dice = dice, .source = area->source, .target = -1};
    char detail[104];
    snprintf(detail, sizeof detail, ",\"x\":%d,\"y\":%d,\"reason\":\"%s\"", area->x, area->y, reason);
    return record(rule, &frame, frame.target, "area-ended", detail, error);
}
