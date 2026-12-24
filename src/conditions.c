#include "game_internal.h"

#include <stdio.h>
#include <limits.h>
#include <string.h>

#include "condition-spells.inc"

typedef enum { NO_ATTACK_MODIFIER, ATTACK_BY_SUBJECT, ATTACK_AGAINST_SUBJECT } AttackRole;

typedef struct {
    const char *name, *application_note;
    TdAbility ability;
    bool repeat_at_turn_end;
    bool expires_at_turn_end;
    bool expires_on_target_turn;
    bool suppresses_reactions;
    bool blocks_healing;
    bool applies_to_dying;
    AttackRole next_attack;
    TdEdge attack_edge;
    bool frightens;
    bool incapacitates;
    TdConcentration concentration;
    int duration;
    int save_goal;
    int damage_sides;
    TdDamageType damage_type;
    const char *damage_name;
} TdConditionRule;

static const TdConditionRule condition_rules[] = {
    [TD_MOCKED] = {.name = "mocked", .expires_at_turn_end = true, .expires_on_target_turn = true,
                   .next_attack = ATTACK_BY_SUBJECT, .attack_edge = TD_DISADVANTAGE,
                   .application_note = " The target has disadvantage on its next attack before the end of its next turn."},
    [TD_PARALYZED] = {.name = "paralyzed", .suppresses_reactions = true,
                      .concentration = TD_HOLD_PERSON, .duration = HOLD_PERSON_DURATION},
    [TD_MONSTER_PARALYZED] = {.name = "paralyzed",
                              .suppresses_reactions = true,
                              .concentration = TD_HOLD_MONSTER, .duration = HOLD_MONSTER_DURATION},
    [TD_FROST_SLOWED] = {.name = "ray-of-frost", .application_note = " Speed drops by 10 feet until the caster's next turn."},
    [TD_GUIDING_MARK] = {.name = "guiding-bolt", .application_note = " The next attack against this target has advantage.",
                         .expires_at_turn_end = true, .next_attack = ATTACK_AGAINST_SUBJECT,
                         .attack_edge = TD_ADVANTAGE},
    [TD_SHOCKED] = {.name = "shocked", .application_note = " The target cannot take reactions until its next turn.",
                    .expires_on_target_turn = true, .suppresses_reactions = true},
    [TD_CHILL_TOUCH] = {.name = "chill-touch", .blocks_healing = true, .applies_to_dying = true,
                        .application_note = " The target cannot regain hit points until the caster's next turn."},
    [TD_ACID_ARROW] = {.name = "acid-arrow", .expires_at_turn_end = true, .expires_on_target_turn = true,
                       .applies_to_dying = true, .damage_sides = 4, .damage_type = TD_ACID, .damage_name = "acid"},
    [TD_PHANTASMAL_FEAR] = {.name = "phantasmal-killer", .ability = TD_WIS, .repeat_at_turn_end = true, .frightens = true,
                           .concentration = TD_PHANTASMAL_KILLER, .duration = PHANTASMAL_KILLER_DURATION,
                           .damage_sides = 10, .damage_type = TD_PSYCHIC, .damage_name = "psychic"},
    [TD_WEIRD_FEAR] = {.name = "weird", .ability = TD_WIS, .repeat_at_turn_end = true, .frightens = true,
                       .concentration = TD_WEIRD, .duration = WEIRD_DURATION,
                       .damage_sides = 10, .damage_type = TD_PSYCHIC, .damage_name = "psychic"},
    [TD_HIDEOUS_LAUGHTER] = {.name = "hideous-laughter", .ability = TD_WIS,
                            .repeat_at_turn_end = true, .incapacitates = true,
                            .concentration = TD_HIDEOUS_LAUGHTER_CONC, .duration = 60},
    [TD_CONTAGION] = {.name = "contagion", .ability = TD_CON, .repeat_at_turn_end = true,
                      .duration = 604800, .save_goal = 3},
    [TD_DISEASE_STUNNED] = {.name = "slimy-doom-stunned", .expires_at_turn_end = true,
                            .expires_on_target_turn = true, .suppresses_reactions = true, .incapacitates = true},
    [TD_STONE_RESTRAINT] = {.name = "flesh-to-stone", .ability = TD_CON, .repeat_at_turn_end = true,
                            .concentration = TD_FLESH_TO_STONE, .duration = FLESH_TO_STONE_DURATION, .save_goal = 3},
    [TD_STONE_TRANSFORMATION] = {.name = "flesh-to-stone", .concentration = TD_FLESH_TO_STONE, .save_goal = 3},
};

bool td_petrified_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "ALTER TABLE play_state ADD petrified INTEGER NOT NULL DEFAULT 0 CHECK(petrified IN (0,1));"
        "ALTER TABLE npc_combatant ADD petrified INTEGER NOT NULL DEFAULT 0 CHECK(petrified IN (0,1));", error);
}

bool td_conditions_migrate(sqlite3 *db, int from_version, TdError *error)
{
    if (from_version >= 23 && !td_execute(db, "ALTER TABLE encounter_condition RENAME TO previous_condition", error))
        return false;
    if (from_version < 26 && !td_execute(db,
        "ALTER TABLE encounter ADD action_spent INTEGER NOT NULL DEFAULT 0 CHECK(action_spent IN (0,1));", error))
        return false;
    const char *schema =
        "CREATE TABLE encounter_condition ("
        " encounter_id INTEGER NOT NULL REFERENCES encounter(id) ON DELETE CASCADE,"
        " source INTEGER NOT NULL, target INTEGER NOT NULL, kind INTEGER NOT NULL,"
        " concentration INTEGER NOT NULL, expires INTEGER NOT NULL, expires_round INTEGER NOT NULL, dc INTEGER NOT NULL,"
        " damage_dice INTEGER NOT NULL DEFAULT 0, successes INTEGER NOT NULL DEFAULT 0, failures INTEGER NOT NULL DEFAULT 0,"
        " linked_prone INTEGER NOT NULL DEFAULT 0 CHECK(linked_prone IN (0,1)),"
        " CHECK(source<>target OR kind IN (8,13,15)),"
        " CHECK((kind=1 AND concentration=6 AND expires>0 AND expires_round=0 AND dc>0)"
        " OR (kind=12 AND concentration=30 AND expires>0 AND expires_round=0 AND dc>0)"
        " OR (kind=7 AND concentration=7 AND expires>0 AND expires_round=0 AND dc>0)"
        " OR (kind=8 AND concentration=8 AND expires>0 AND expires_round=0 AND dc>0)"
        " OR (kind IN (9,10) AND concentration=9 AND expires>0 AND expires_round=0 AND dc>0)"
        " OR (kind=13 AND concentration=16 AND expires>0 AND expires_round=0 AND dc>0)"
        " OR (kind IN (2,3,4,5,6,11,15) AND concentration=0 AND expires=0 AND expires_round>0 AND dc=0)),"
        " CHECK((kind=6 AND damage_dice BETWEEN 2 AND 9) OR (kind=7 AND damage_dice BETWEEN 4 AND 9)"
        " OR (kind=8 AND damage_dice=4) OR (kind NOT IN (6,7,8) AND damage_dice=0)),"
        " CHECK((kind=9 AND successes BETWEEN 0 AND 2 AND failures BETWEEN 0 AND 2)"
        " OR (kind=10 AND successes BETWEEN 0 AND 2 AND failures=3)"
        " OR (kind NOT IN (9,10) AND successes=0 AND failures=0)),"
        " PRIMARY KEY(encounter_id,source,target,kind),"
        " FOREIGN KEY(encounter_id,source) REFERENCES encounter_fighter(encounter_id,seat) ON DELETE CASCADE,"
        " FOREIGN KEY(encounter_id,target) REFERENCES encounter_fighter(encounter_id,seat) ON DELETE CASCADE);";
    if (!td_execute(db, schema, error)) return false;
    if (from_version < 23) return true;
    const char *sql = from_version >= 32
        ? "INSERT INTO encounter_condition(encounter_id,source,target,kind,concentration,expires,expires_round,dc,damage_dice,successes,failures) SELECT encounter_id,source,target,kind,concentration,expires,expires_round,dc,"
          "damage_dice,successes,failures FROM previous_condition"
        : from_version >= 29
        ? "INSERT INTO encounter_condition(encounter_id,source,target,kind,concentration,expires,expires_round,dc,damage_dice,successes,failures) SELECT encounter_id,source,target,kind,concentration,expires,expires_round,dc,damage_dice,0,0"
          " FROM previous_condition"
        : from_version == 23
        ? "INSERT INTO encounter_condition(encounter_id,source,target,kind,concentration,expires,expires_round,dc,damage_dice,successes,failures) SELECT encounter_id,source,target,kind,concentration,expires,0,dc,0,0,0 FROM previous_condition"
        : "INSERT INTO encounter_condition(encounter_id,source,target,kind,concentration,expires,expires_round,dc,damage_dice,successes,failures) SELECT encounter_id,source,target,kind,concentration,expires,expires_round,dc,0,0,0"
          " FROM previous_condition";
    return td_execute(db, sql, error) && td_execute(db, "DROP TABLE previous_condition", error);
}

bool td_condition_stun_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "ALTER TABLE encounter_condition RENAME TO previous_condition;"
        "CREATE TABLE encounter_condition ("
        " encounter_id INTEGER NOT NULL REFERENCES encounter(id) ON DELETE CASCADE,"
        " source INTEGER NOT NULL, target INTEGER NOT NULL, kind INTEGER NOT NULL,"
        " concentration INTEGER NOT NULL, expires INTEGER NOT NULL, expires_round INTEGER NOT NULL, dc INTEGER NOT NULL,"
        " damage_dice INTEGER NOT NULL DEFAULT 0, successes INTEGER NOT NULL DEFAULT 0, failures INTEGER NOT NULL DEFAULT 0,"
        " linked_prone INTEGER NOT NULL DEFAULT 0 CHECK(linked_prone IN (0,1)),"
        " CHECK(source<>target OR kind IN (8,13,15)),"
        " CHECK((kind=1 AND concentration=6 AND expires>0 AND expires_round=0 AND dc>0)"
        " OR (kind=12 AND concentration=30 AND expires>0 AND expires_round=0 AND dc>0)"
        " OR (kind=7 AND concentration=7 AND expires>0 AND expires_round=0 AND dc>0)"
        " OR (kind=8 AND concentration=8 AND expires>0 AND expires_round=0 AND dc>0)"
        " OR (kind IN (9,10) AND concentration=9 AND expires>0 AND expires_round=0 AND dc>0)"
        " OR (kind=13 AND concentration=16 AND expires>0 AND expires_round=0 AND dc>0)"
        " OR (kind IN (2,3,4,5,6,11,15) AND concentration=0 AND expires=0 AND expires_round>0 AND dc=0)),"
        " CHECK((kind=6 AND damage_dice BETWEEN 2 AND 9) OR (kind=7 AND damage_dice BETWEEN 4 AND 9)"
        " OR (kind=8 AND damage_dice=4) OR (kind NOT IN (6,7,8) AND damage_dice=0)),"
        " CHECK((kind=9 AND successes BETWEEN 0 AND 2 AND failures BETWEEN 0 AND 2)"
        " OR (kind=10 AND successes BETWEEN 0 AND 2 AND failures=3)"
        " OR (kind NOT IN (9,10) AND successes=0 AND failures=0)),"
        " PRIMARY KEY(encounter_id,source,target,kind),"
        " FOREIGN KEY(encounter_id,source) REFERENCES encounter_fighter(encounter_id,seat) ON DELETE CASCADE,"
        " FOREIGN KEY(encounter_id,target) REFERENCES encounter_fighter(encounter_id,seat) ON DELETE CASCADE);"
        "INSERT INTO encounter_condition SELECT * FROM previous_condition;"
        "DROP TABLE previous_condition;", error);
}

bool td_contagion_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "CREATE TABLE IF NOT EXISTS contagion_effect ("
        " target_actor_id TEXT PRIMARY KEY,"
        " caster_actor_id TEXT NOT NULL,"
        " stage INTEGER NOT NULL CHECK(stage BETWEEN 0 AND 2),"
        " disease INTEGER NOT NULL CHECK(disease BETWEEN 0 AND 6),"
        " expires INTEGER NOT NULL CHECK(expires>0), dc INTEGER NOT NULL CHECK(dc BETWEEN 1 AND 30),"
        " successes INTEGER NOT NULL CHECK(successes BETWEEN 0 AND 2),"
        " failures INTEGER NOT NULL CHECK(failures BETWEEN 0 AND 3),"
        " CHECK((stage=0 AND disease=0 AND failures<3) OR (stage=1 AND disease=0 AND failures=3)"
        " OR (stage=2 AND disease BETWEEN 1 AND 6 AND failures=3)))", error);
}

bool td_contagion_prune_clock(sqlite3 *db, int seconds, TdError *error)
{
    sqlite3_stmt *row = NULL;
    if (!td_prepare(db, &row, "DELETE FROM contagion_effect WHERE expires<=?1", error)) return false;
    sqlite3_bind_int(row, 1, seconds);
    bool ok = td_step_done(db, row, error);
    sqlite3_finalize(row);
    return ok;
}

static const char *contagion_disease_name(TdDiseaseKind disease)
{
    static const char *const names[] = {NULL, "blinding-sickness", "filth-fever", "flesh-rot",
        "mindfire", "seizure", "slimy-doom"};
    return disease >= TD_BLINDING_SICKNESS && disease <= TD_SLIMY_DOOM ? names[disease] : NULL;
}

bool td_contagion_choose(sqlite3 *db, TdPlayState *state, TdEncounter *encounter,
                         TdPlayDice *dice, const char *request, TdError *error)
{
    static const struct { const char *slug; TdDiseaseKind kind; } choices[] = {
        {"blinding-sickness", TD_BLINDING_SICKNESS}, {"filth-fever", TD_FILTH_FEVER},
        {"flesh-rot", TD_FLESH_ROT}, {"mindfire", TD_MINDFIRE},
        {"seizure", TD_SEIZURE}, {"slimy-doom", TD_SLIMY_DOOM},
    };
    const char *space = strchr(request, ' ');
    if (!space || space == request || !space[1] || strchr(space + 1, ' '))
        return td_fail(error, "Use choose-disease <target-id> <disease-id>.");
    size_t target_length = (size_t)(space - request);
    if (target_length > TD_MAX_ACTOR_ID) return td_fail(error, "That target ID is too long.");
    char target[TD_MAX_ACTOR_ID + 1];
    memcpy(target, request, target_length);
    target[target_length] = '\0';
    if (!td_valid_id(target)) return td_fail(error, "That target ID is invalid.");
    TdDiseaseKind disease = TD_NO_DISEASE;
    const char *disease_slug = space + 1;
    for (size_t i = 0; i < sizeof choices / sizeof choices[0]; ++i)
        if (!strcmp(disease_slug, choices[i].slug)) disease = choices[i].kind;
    const TdRuleProgram *lifecycle = td_rule_find(TD_RULE_CONDITION_LIFECYCLE, "contagion");
    if (!disease || !lifecycle || !(lifecycle->condition_transition_outcomes & (1u << disease)))
        return td_fail(error, "Choose a disease declared by Contagion's condition lifecycle.");
    sqlite3_stmt *row = NULL;
    if (!td_prepare(db, &row,
        "UPDATE contagion_effect SET stage=2,disease=?2 WHERE target_actor_id=?1 AND stage=1"
        " AND expires>(SELECT seconds FROM play_state WHERE id=1)", error)) return false;
    td_bind_text(row, 1, target);
    sqlite3_bind_int(row, 2, disease);
    bool ok = td_step_done(db, row, error);
    int changed = sqlite3_changes(db);
    sqlite3_finalize(row);
    if (!ok) return false;
    if (!changed) return td_fail(error, "That target has no pending Contagion disease choice.");
    if (encounter->count) {
        for (size_t i = 0; i < TD_CONDITION_LIMIT; ++i) {
            TdTimedCondition *condition = &encounter->conditions[i];
            bool matches = condition->kind == TD_CONTAGION
                && (condition->target ? !strcmp(encounter->fighters[condition->target].npc.id, target)
                                      : !strcmp(state->actor.id, target));
            if (matches) {
                condition->contagion_stage = TD_CONTAGION_DISEASE_ACTIVE;
                condition->contagion_disease = disease;
            }
        }
    }
    snprintf(dice->result->message, sizeof dice->result->message,
             "%s is now subject to %s for Contagion's remaining duration.", target, contagion_disease_name(disease));
    char *events = dice->condition_events;
    size_t used = strlen(events), remaining = sizeof dice->condition_events - used;
    int written = snprintf(events + used, remaining,
        "%s{\"type\":\"condition-transition-completed\",\"condition\":\"contagion\","
        "\"target\":\"%s\",\"disease\":\"%s\"}", used ? "," : "", target,
        contagion_disease_name(disease));
    if (written < 0 || (size_t)written >= remaining)
        return td_fail(error, "Could not record the selected Contagion disease.");
    if (dice->receipt_owner.active
        && !td_receipt_ownership_add(dice, dice->receipt_owner.ref,
            (TdReceiptRef){TD_RECEIPT_CONDITION_EVENT, dice->condition_event_count}, error)) return false;
    ++dice->condition_event_count;
    return true;
}

bool td_condition_concentration_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "ALTER TABLE play_state RENAME COLUMN concentration_kind TO previous_concentration_kind;"
        "ALTER TABLE play_state ADD COLUMN concentration_kind INTEGER NOT NULL DEFAULT 0"
        " CHECK(concentration_kind BETWEEN 0 AND 16 OR concentration_kind IN (18,20,21) OR concentration_kind BETWEEN 23 AND 28 OR concentration_kind IN (30,31,32));"
        "UPDATE play_state SET concentration_kind=previous_concentration_kind;"
        "ALTER TABLE play_state DROP COLUMN previous_concentration_kind;", error);
}

bool td_condition_concentration_laughter_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "ALTER TABLE play_state RENAME COLUMN concentration_kind TO previous_concentration_kind;"
        "ALTER TABLE play_state ADD COLUMN concentration_kind INTEGER NOT NULL DEFAULT 0"
        " CHECK(concentration_kind BETWEEN 0 AND 16 OR concentration_kind IN (18,20,21) OR concentration_kind BETWEEN 23 AND 28 OR concentration_kind IN (30,31,32));"
        "UPDATE play_state SET concentration_kind=previous_concentration_kind;"
        "ALTER TABLE play_state DROP COLUMN previous_concentration_kind;", error);
}

bool td_conditions_load(sqlite3 *db, TdEncounter *encounter, TdError *error)
{
    if (!encounter->count) return true;
    sqlite3_stmt *row = NULL;
    if (!td_prepare(db, &row, "SELECT source,target,kind,concentration,expires,expires_round,dc,damage_dice,successes,failures,linked_prone"
                              " FROM encounter_condition WHERE encounter_id=1 ORDER BY source,target,kind", error)) return false;
    int status;
    size_t count = 0;
    bool ok = true;
    while ((status = sqlite3_step(row)) == SQLITE_ROW) {
        int source = sqlite3_column_int(row, 0), target = sqlite3_column_int(row, 1);
        if (count >= TD_CONDITION_LIMIT || source < 0 || source >= encounter->count || target < 0 || target >= encounter->count) {
            ok = false;
            break;
        }
        encounter->conditions[count++] = (TdTimedCondition){
            .source = source, .target = target, .kind = sqlite3_column_int(row, 2), .concentration = sqlite3_column_int(row, 3),
            .expires = sqlite3_column_int(row, 4), .expires_round = sqlite3_column_int(row, 5),
            .dc = sqlite3_column_int(row, 6), .damage_dice = sqlite3_column_int(row, 7),
            .successes = sqlite3_column_int(row, 8), .failures = sqlite3_column_int(row, 9),
            .linked_prone = sqlite3_column_int(row, 10) != 0,
        };
    }
    sqlite3_finalize(row);
    if (!ok || status != SQLITE_DONE) return td_fail(error, "Could not read saved encounter conditions.");
    if (!td_prepare(db, &row,
        "SELECT target_actor_id,caster_actor_id,stage,disease,expires,dc,successes,failures"
        " FROM contagion_effect WHERE expires>(SELECT seconds FROM play_state WHERE id=1) ORDER BY target_actor_id", error)) return false;
    while ((status = sqlite3_step(row)) == SQLITE_ROW) {
        const char *target_id = td_column_text(row, 0);
        sqlite3_stmt *player = NULL;
        int target = -1;
        if (td_prepare(db, &player, "SELECT actor_id FROM play_state WHERE id=1", error)) {
            if (sqlite3_step(player) == SQLITE_ROW && !strcmp(target_id, td_column_text(player, 0))) target = 0;
            sqlite3_finalize(player);
        } else {
            sqlite3_finalize(row);
            return false;
        }
        for (int seat = 1; target < 0 && seat < encounter->count; ++seat)
            if (!strcmp(target_id, encounter->fighters[seat].npc.id)) target = seat;
        if (target < 0) continue;
        if (count >= TD_CONDITION_LIMIT || target < 0 || target >= encounter->count) {
            ok = false;
            break;
        }
        TdTimedCondition condition = {.kind = TD_CONTAGION, .source = target, .target = target,
            .contagion_stage = sqlite3_column_int(row, 2), .contagion_disease = sqlite3_column_int(row, 3),
            .expires = sqlite3_column_int(row, 4), .dc = sqlite3_column_int(row, 5),
            .successes = sqlite3_column_int(row, 6), .failures = sqlite3_column_int(row, 7)};
        snprintf(condition.contagion_caster, sizeof condition.contagion_caster, "%s", td_column_text(row, 1));
        encounter->conditions[count++] = condition;
    }
    sqlite3_finalize(row);
    return (ok && status == SQLITE_DONE) || td_fail(error, "Could not read saved Contagion effects.");
}

static bool contagion_save(sqlite3 *db, const TdEncounter *encounter, TdError *error)
{
    if (!encounter->participants) return true;
    sqlite3_stmt *player = NULL, *remove = NULL, *insert = NULL;
    if (!td_prepare(db, &player, "SELECT actor_id FROM play_state WHERE id=1", error)
        || !td_prepare(db, &remove, "DELETE FROM contagion_effect WHERE target_actor_id=?1", error)
        || !td_prepare(db, &insert,
        "INSERT INTO contagion_effect(target_actor_id,caster_actor_id,stage,disease,expires,dc,successes,failures)"
        " VALUES(?1,?2,?3,?4,?5,?6,?7,?8)", error)) {
        sqlite3_finalize(player);
        sqlite3_finalize(remove);
        sqlite3_finalize(insert);
        return false;
    }
    bool ok = sqlite3_step(player) == SQLITE_ROW;
    char player_id[TD_MAX_ACTOR_ID + 1] = "";
    if (ok) snprintf(player_id, sizeof player_id, "%s", td_column_text(player, 0));
    for (int seat = 0; ok && seat < encounter->participants; ++seat) {
        const char *id = seat ? encounter->fighters[seat].npc.id : player_id;
        if (!id[0]) continue;
        td_bind_text(remove, 1, id);
        ok = td_step_done(db, remove, error);
        sqlite3_reset(remove);
    }
    sqlite3_finalize(player);
    sqlite3_finalize(remove);
    if (!ok) { sqlite3_finalize(insert); return td_fail(error, "Could not synchronize persistent Contagion targets."); }
    for (size_t i = 0; ok && i < TD_CONDITION_LIMIT; ++i) {
        const TdTimedCondition *condition = &encounter->conditions[i];
        if (condition->kind != TD_CONTAGION) continue;
        const char *target_id = condition->target ? encounter->fighters[condition->target].npc.id : player_id;
        td_bind_text(insert, 1, target_id);
        td_bind_text(insert, 2, condition->contagion_caster);
        sqlite3_bind_int(insert, 3, condition->contagion_stage);
        sqlite3_bind_int(insert, 4, condition->contagion_disease);
        sqlite3_bind_int(insert, 5, condition->expires);
        sqlite3_bind_int(insert, 6, condition->dc);
        sqlite3_bind_int(insert, 7, condition->successes);
        sqlite3_bind_int(insert, 8, condition->failures);
        ok = td_step_done(db, insert, error);
        sqlite3_reset(insert);
    }
    sqlite3_finalize(insert);
    return ok;
}

bool td_conditions_save(sqlite3 *db, const TdEncounter *encounter, TdError *error)
{
    if (!contagion_save(db, encounter, error)
        || !td_execute(db, "DELETE FROM encounter_condition WHERE encounter_id=1", error)) return false;
    sqlite3_stmt *row = NULL;
    if (!td_prepare(db, &row, "INSERT INTO encounter_condition VALUES(1,?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11)", error))
        return false;
    bool ok = true;
    for (size_t i = 0; ok && i < TD_CONDITION_LIMIT; ++i) {
        const TdTimedCondition *condition = &encounter->conditions[i];
        if (!condition->kind || condition->kind == TD_CONTAGION) continue;
        sqlite3_bind_int(row, 1, condition->source);
        sqlite3_bind_int(row, 2, condition->target);
        sqlite3_bind_int(row, 3, condition->kind);
        sqlite3_bind_int(row, 4, condition->concentration);
        sqlite3_bind_int(row, 5, condition->expires);
        sqlite3_bind_int(row, 6, condition->expires_round);
        sqlite3_bind_int(row, 7, condition->dc);
        sqlite3_bind_int(row, 8, condition->damage_dice);
        sqlite3_bind_int(row, 9, condition->successes);
        sqlite3_bind_int(row, 10, condition->failures);
        sqlite3_bind_int(row, 11, condition->linked_prone);
        ok = td_step_done(db, row, error);
        sqlite3_reset(row);
    }
    sqlite3_finalize(row);
    return ok;
}

static bool has_condition(const TdEncounter *encounter, int seat, TdConditionKind kind)
{
    for (size_t i = 0; i < TD_CONDITION_LIMIT; ++i) {
        if (encounter->conditions[i].kind == kind && encounter->conditions[i].target == seat) return true;
    }
    return false;
}

TdDiseaseKind td_contagion_disease(const TdEncounter *encounter, int seat)
{
    for (size_t i = 0; i < TD_CONDITION_LIMIT; ++i) {
        const TdTimedCondition *condition = &encounter->conditions[i];
        if (condition->kind == TD_CONTAGION && condition->target == seat
            && condition->contagion_stage == TD_CONTAGION_DISEASE_ACTIVE)
            return condition->contagion_disease;
    }
    return TD_NO_DISEASE;
}

TdRuleDiseaseTurnEffect td_contagion_turn_effect(TdDiseaseKind disease)
{
    const TdRuleProgram *rule = td_rule_find(TD_RULE_CONDITION_LIFECYCLE, "contagion");
    return disease == TD_MINDFIRE && rule ? rule->disease_turn_effect : TD_RULE_DISEASE_TURN_NONE;
}

TdRuleDiseaseDamageEffect td_contagion_damage_effect(TdDiseaseKind disease)
{
    const TdRuleProgram *rule = td_rule_find(TD_RULE_CONDITION_LIFECYCLE, "contagion");
    return disease == TD_SLIMY_DOOM && rule ? rule->disease_damage_effect : TD_RULE_DISEASE_DAMAGE_NONE;
}

bool td_contagion_poisoned(const TdEncounter *encounter, int seat)
{
    for (size_t i = 0; i < TD_CONDITION_LIMIT; ++i) {
        const TdTimedCondition *condition = &encounter->conditions[i];
        if (condition->kind == TD_CONTAGION && condition->target == seat
            && condition->contagion_stage == TD_CONTAGION_PROGRESSING)
            return true;
    }
    return false;
}

bool td_contagion_skill_edge(sqlite3 *db, const char *actor_id, TdAbility ability,
                             TdEdge *edge, TdError *error)
{
    sqlite3_stmt *row = NULL;
    if (!td_prepare(db, &row,
        "SELECT stage,disease FROM contagion_effect WHERE target_actor_id=?1"
        " AND expires>(SELECT seconds FROM play_state WHERE id=1)", error)) return false;
    td_bind_text(row, 1, actor_id);
    int status = sqlite3_step(row);
    bool disadvantage = false;
    if (status == SQLITE_ROW) {
        int stage = sqlite3_column_int(row, 0), disease = sqlite3_column_int(row, 1);
        disadvantage = stage == TD_CONTAGION_PROGRESSING
            || (disease == TD_BLINDING_SICKNESS && ability == TD_WIS)
            || (disease == TD_FILTH_FEVER && ability == TD_STR)
            || (disease == TD_FLESH_ROT && ability == TD_CHA)
            || (disease == TD_MINDFIRE && ability == TD_INT)
            || (disease == TD_SEIZURE && ability == TD_DEX)
            || (disease == TD_SLIMY_DOOM && ability == TD_CON);
    }
    sqlite3_finalize(row);
    if (status != SQLITE_ROW && status != SQLITE_DONE)
        return td_fail(error, "Could not read the actor's Contagion effect.");
    if (disadvantage) *edge = *edge == TD_ADVANTAGE ? TD_NORMAL : TD_DISADVANTAGE;
    return true;
}

static bool paralysis_kind(TdConditionKind kind)
{
    return kind == TD_PARALYZED || kind == TD_MONSTER_PARALYZED;
}

static const TdRuleProgram *condition_lifecycle_rule(TdConditionKind kind)
{
    const char *slug = kind == TD_PARALYZED ? "hold-person"
        : kind == TD_MONSTER_PARALYZED ? "hold-monster"
        : kind == TD_PHANTASMAL_FEAR ? "phantasmal-killer"
        : kind == TD_WEIRD_FEAR ? "weird"
        : kind == TD_STONE_RESTRAINT ? "flesh-to-stone"
        : kind == TD_CONTAGION ? "contagion"
        : kind == TD_HIDEOUS_LAUGHTER ? "hideous-laughter" : NULL;
    if (!slug) return NULL;
    const TdRuleProgram *rule = td_rule_find(TD_RULE_SAVE_CONDITION_SPELL, slug);
    if (!rule) rule = td_rule_find(TD_RULE_CONDITION_LIFECYCLE, slug);
    return rule ? rule : td_rule_find(TD_RULE_AREA_CONDITION_SPELL, slug);
}

bool td_paralyzed(const TdEncounter *encounter, int seat)
{
    return has_condition(encounter, seat, TD_PARALYZED) || has_condition(encounter, seat, TD_MONSTER_PARALYZED);
}

bool td_petrified(const TdEncounter *encounter, int seat)
{
    return has_condition(encounter, seat, TD_STONE_TRANSFORMATION)
        || (seat ? encounter->fighters[seat].npc.petrified : encounter->player_petrified);
}

bool td_restrained(const TdEncounter *encounter, int seat)
{
    return has_condition(encounter, seat, TD_STONE_RESTRAINT) || td_area_restrained(encounter, seat);
}

bool td_incapacitated(const TdEncounter *encounter, int seat)
{
    if (td_paralyzed(encounter, seat) || td_petrified(encounter, seat)) return true;
    for (size_t i = 0; i < TD_CONDITION_LIMIT; ++i) {
        const TdTimedCondition *condition = &encounter->conditions[i];
        if (condition->kind && condition->target == seat && condition_rules[condition->kind].incapacitates)
            return true;
    }
    return false;
}

TdEdge td_condition_save_edge(const TdEncounter *encounter, int seat, TdAbility ability)
{
    TdDiseaseKind disease = td_contagion_disease(encounter, seat);
    bool disease_disadvantage = (disease == TD_BLINDING_SICKNESS && ability == TD_WIS)
        || (disease == TD_FILTH_FEVER && ability == TD_STR)
        || (disease == TD_MINDFIRE && ability == TD_INT)
        || (disease == TD_SEIZURE && ability == TD_DEX)
        || (disease == TD_SLIMY_DOOM && ability == TD_CON);
    return (ability == TD_DEX && td_restrained(encounter, seat)) || disease_disadvantage
        ? TD_DISADVANTAGE : TD_NORMAL;
}

bool td_frost_slowed(const TdEncounter *encounter, int seat)
{
    return has_condition(encounter, seat, TD_FROST_SLOWED);
}

bool td_guiding_marked(const TdEncounter *encounter, int seat)
{
    return has_condition(encounter, seat, TD_GUIDING_MARK);
}

bool td_shocked(const TdEncounter *encounter, int seat)
{
    return has_condition(encounter, seat, TD_SHOCKED);
}

bool td_acid_arrow_pending(const TdEncounter *encounter, int seat)
{
    return has_condition(encounter, seat, TD_ACID_ARROW);
}

unsigned td_fear_sources(const TdEncounter *encounter, int target)
{
    unsigned sources = 0;
    for (size_t i = 0; i < TD_CONDITION_LIMIT; ++i) {
        const TdTimedCondition *condition = &encounter->conditions[i];
        if (condition->kind && condition->target == target && condition_rules[condition->kind].frightens
            && encounter->fighters[condition->source].active)
            sources |= 1u << condition->source;
    }
    return sources;
}

bool td_fear_in_sight(const TdEncounter *encounter, int target)
{
    unsigned sources = td_fear_sources(encounter, target);
    const TdFighter *victim = &encounter->fighters[target];
    for (int seat = 0; sources && seat < encounter->count; ++seat) {
        if (!(sources & (1u << seat))) continue;
        const TdFighter *source = &encounter->fighters[seat];
        if (td_actor_visible(encounter, victim, source)) return true;
    }
    return false;
}

bool td_reaction_available(const TdEncounter *encounter, int seat)
{
    const TdFighter *fighter = &encounter->fighters[seat];
    if (fighter->npc.familiar_walk && (!encounter->player_state || !encounter->player_state->profile
        || !encounter->player_state->profile->chain_attack.piercing_die)) return false;
    if (!fighter->active || !fighter->reaction || td_petrified(encounter, seat)
        || td_contagion_turn_effect(td_contagion_disease(encounter, seat)) == TD_RULE_DISEASE_TURN_CONFUSION)
        return false;
    for (size_t i = 0; i < TD_CONDITION_LIMIT; ++i) {
        const TdTimedCondition *condition = &encounter->conditions[i];
        if (condition->kind && condition->target == seat && condition_rules[condition->kind].suppresses_reactions)
            return false;
    }
    return true;
}

bool td_healing_blocked(const TdEncounter *encounter, int seat)
{
    for (size_t i = 0; i < TD_CONDITION_LIMIT; ++i) {
        const TdTimedCondition *condition = &encounter->conditions[i];
        if (condition->kind && condition->target == seat && condition_rules[condition->kind].blocks_healing)
            return true;
    }
    return false;
}

bool td_combat_caltrops_wound(const TdEncounter *encounter, int seat)
{
    const TdFighter *actor = &encounter->fighters[seat];
    if (actor->form.kind) return actor->form.caltrops_wound;
    return seat ? actor->npc.caltrops_wound : encounter->player_caltrops_wound;
}

int td_walk_penalty(const TdEncounter *encounter, int seat)
{
    return 2 * (td_combat_caltrops_wound(encounter, seat) + td_frost_slowed(encounter, seat));
}

int td_fighter_movement(const TdEncounter *encounter, int seat)
{
    return td_movement_budget(encounter, seat, encounter->fighters[seat].flying);
}

int td_movement_budget(const TdEncounter *encounter, int seat, bool flying)
{
    if (encounter->fighters[seat].movement_halted
        || td_incapacitated(encounter, seat) || td_restrained(encounter, seat)) return 0;
    const TdFighter *f = &encounter->fighters[seat];
    int remaining = f->remaining - td_walk_penalty(encounter, seat);
    int fly = td_flight_speed(encounter->player_state, f);
    if (flying && (!fly || f->prone)) return 0;
    if (fly) {
        int maximum = fly > f->npc.familiar_walk ? fly : f->npc.familiar_walk;
        remaining -= maximum - (flying ? fly : f->npc.familiar_walk);
        if (flying && td_combat_caltrops_wound(encounter, seat)) remaining += 2;
    }
    return remaining > 0 ? remaining : 0;
}

int td_cantrip_tier(int level)
{
    return level >= 17 ? 3 : level >= 11 ? 2 : level >= 5 ? 1 : 0;
}


int td_phantasmal_killer_dice(int level)
{
    return phantasmal_killer_dice[level - 4];
}

static bool record_condition(const TdPlayState *state, const TdEncounter *encounter, TdPlayDice *dice,
                             const TdTimedCondition *condition, const char *event,
                             int total, int dc, TdError *error)
{
    char *log = dice->condition_events;
    size_t used = strlen(log), space = sizeof dice->condition_events - used;
    int source = condition->source;
    const char *source_id = source ? encounter->fighters[source].npc.id : state->actor.id;
    int target = condition->target;
    const char *target_id = target ? encounter->fighters[target].npc.id : state->actor.id;
    char tally[48] = "";
    if (condition_rules[condition->kind].save_goal)
        snprintf(tally, sizeof tally, ",\"successes\":%d,\"failures\":%d", condition->successes, condition->failures);
    int bytes = snprintf(log + used, space,
                         "%s{\"type\":\"%s\",\"condition\":\"%s\",\"source\":\"%s\","
                         "\"target\":\"%s\",\"total\":%d,\"dc\":%d%s}",
                         used ? "," : "", event, condition_rules[condition->kind].name, source_id, target_id, total, dc, tally);
    if (bytes < 0 || (size_t)bytes >= space)
        return td_fail(error, "Could not record the condition transition.");
    if (dice->receipt_owner.active
        && !td_receipt_ownership_add(dice, dice->receipt_owner.ref,
            (TdReceiptRef){TD_RECEIPT_CONDITION_EVENT, dice->condition_event_count}, error)) return false;
    ++dice->condition_event_count;
    return true;
}

static bool end_condition(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                          TdTimedCondition *condition, const char *reason, TdError *error)
{
    if (!record_condition(state, encounter, dice, condition, reason, 0, 0, error)) return false;
    const TdRuleProgram *lifecycle = condition_lifecycle_rule(condition->kind);
    if (lifecycle && !td_rule_record_condition(lifecycle, state, encounter, dice, condition->source,
                                               condition->target, "condition-cleaned-up", 0, true, error)) return false;
    if (condition->linked_prone) encounter->fighters[condition->target].prone = false;
    bool player_focus = !condition->source && condition->concentration && state->concentration == condition->concentration;
    *condition = (TdTimedCondition){0};
    if (player_focus) {
        for (size_t i = 0; i < TD_CONDITION_LIMIT; ++i) {
            const TdTimedCondition *remaining = &encounter->conditions[i];
            if (remaining->kind && !remaining->source && remaining->concentration == state->concentration)
                return true;
        }
        td_end_concentration(state);
    }
    return true;
}

int td_remove_condition(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                        TdNpc *npc, int seat, TdCure cure, TdError *error)
{
    bool removed = false;
    for (size_t i = 0; seat >= 0 && i < TD_CONDITION_LIMIT; ++i) {
        TdTimedCondition *condition = &encounter->conditions[i];
        bool matches = cure == TD_CURE_PARALYSIS ? paralysis_kind(condition->kind)
            : condition->kind == TD_STONE_TRANSFORMATION;
        if (!matches || condition->target != seat) continue;
        if (!end_condition(state, encounter, dice, condition, "condition-restored", error)) return -1;
        removed = true;
    }
    if (cure == TD_CURE_PETRIFICATION) {
        bool *petrified = npc ? &npc->petrified : &state->petrified;
        removed |= *petrified;
        *petrified = false;
        if (!npc) encounter->player_petrified = false;
    }
    return removed;
}

bool td_condition_end_source(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                             int source, const char *reason, TdError *error)
{
    if (!td_area_end(state, encounter, dice, source, reason, error)
        || !td_forms_end_source(state, encounter, dice, source, error)) return false;
    for (size_t i = 0; i < TD_CONDITION_LIMIT; ++i) {
        TdTimedCondition *condition = &encounter->conditions[i];
        const TdRuleProgram *lifecycle = condition_lifecycle_rule(condition->kind);
        bool cleanup = lifecycle ? lifecycle->cleanup_on_source_end : true;
        if (condition->kind && condition->source == source && condition->concentration && cleanup
            && !end_condition(state, encounter, dice, condition, reason, error)) return false;
    }
    return true;
}

bool td_conditions_prune(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error)
{
    if (!td_areas_prune(state, encounter, dice, error)) return false;
    for (size_t i = 0; i < TD_CONDITION_LIMIT; ++i) {
        TdTimedCondition *condition = &encounter->conditions[i];
        if (!condition->kind) continue;
        int source = condition->source;
        const char *reason = NULL;
        bool persistent_disease = condition->kind == TD_CONTAGION;
        if (!persistent_disease && (!encounter->count || ((condition->concentration || !condition->damage_dice) && !encounter->fighters[source].active)
            || (condition->concentration && !source && !state->hp)))
            reason = "condition-source-left";
        else if (!persistent_disease && (!encounter->fighters[condition->target].active
                 || (!condition->target && state->death_failures == 3))) reason = "condition-target-left";
        else if (condition->kind == TD_STONE_TRANSFORMATION && state->seconds >= condition->expires
                 && (source || state->concentration == TD_FLESH_TO_STONE)) {
            if (condition->target) encounter->fighters[condition->target].npc.petrified = true;
            else state->petrified = encounter->player_petrified = true;
            reason = "condition-petrification-permanent";
        }
        else if (condition->expires && state->seconds >= condition->expires) reason = "condition-expired";
        else if (condition->concentration && !source && td_active_concentration(state) != condition->concentration
                 && (!condition_lifecycle_rule(condition->kind)
                     || condition_lifecycle_rule(condition->kind)->cleanup_on_source_end))
            reason = "condition-concentration-ended";
        if (reason && !end_condition(state, encounter, dice, condition, reason, error)) return false;
    }
    return td_forms_prune(state, encounter, dice, encounter->count, error);
}

static bool resolve_delayed_damage(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                                   const TdTimedCondition *condition, TdError *error)
{
    const TdConditionRule *rule = &condition_rules[condition->kind];
    int rolled = 0;
    for (int i = 0; i < condition->damage_dice; ++i) {
        int face = td_play_die(dice, rule->damage_sides, error);
        if (!face) return false;
        rolled += face;
    }
    int target = condition->target, source = condition->source;
    size_t reaction_start = strlen(dice->reactions);
    int damage = td_encounter_delayed_damage(state, encounter, dice, target, rolled, rule->damage_type, error);
    if (damage < 0) return false;
    char aftermath[TD_GAME_MESSAGE_MAX];
    snprintf(aftermath, sizeof aftermath, "%s", dice->reactions + reaction_start);
    const char *target_name = target ? encounter->fighters[target].npc.name : state->actor.name;
    size_t remaining = sizeof dice->reactions - reaction_start;
    int described = snprintf(dice->reactions + reaction_start, remaining,
                             " %s takes %d delayed %s damage.", target_name, damage, rule->damage_name);
    if (described >= 0 && (size_t)described < remaining)
        snprintf(dice->reactions + reaction_start + (size_t)described, remaining - (size_t)described, "%s", aftermath);
    char *log = dice->delayed_damage;
    size_t used = strlen(log), space = sizeof dice->delayed_damage - used;
    const char *source_id = source ? encounter->fighters[source].npc.id : state->actor.id;
    const char *target_id = target ? encounter->fighters[target].npc.id : state->actor.id;
    int bytes = snprintf(log + used, space,
        "%s{\"spell\":\"%s\",\"source\":\"%s\",\"target\":\"%s\",\"damage_type\":\"%s\",\"rolled_amount\":%d,\"damage\":%d}",
        used ? "," : "", rule->name, source_id, target_id, rule->damage_name, rolled, damage);
    return (bytes >= 0 && (size_t)bytes < space) || td_fail(error, "Could not record the delayed damage.");
}

static bool expire_by_turn(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                           bool end_of_turn, TdError *error)
{
    for (size_t i = 0; i < TD_CONDITION_LIMIT; ++i) {
        TdTimedCondition *condition = &encounter->conditions[i];
        if (!condition->kind || !condition->expires_round) continue;
        const TdConditionRule *rule = &condition_rules[condition->kind];
        int seat = rule->expires_on_target_turn ? condition->target : condition->source;
        if (seat != encounter->turn || condition->expires_round > encounter->round
            || rule->expires_at_turn_end != end_of_turn) continue;
        if (condition->damage_dice && !resolve_delayed_damage(state, encounter, dice, condition, error)) return false;
        const char *event = condition->damage_dice ? "condition-triggered" : "condition-expired";
        if (!end_condition(state, encounter, dice, condition, event, error)) return false;
    }
    return true;
}

bool td_conditions_begin_turn(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error)
{
    return expire_by_turn(state, encounter, dice, false, error);
}

/* Group order fixes the dice order regardless of the order of the sources. */
static const struct { int sign, sides; } modifier_rules[TD_MODIFIER_GROUP_LIMIT] = {
    [TD_MODIFIER_BLESS] = {1, 4},
    [TD_MODIFIER_BANE] = {-1, 4},
    [TD_MODIFIER_RESISTANCE] = {1, 4},
};

static TdModifierDie modifier_die(const TdModifierSource *source)
{
    return (TdModifierDie){
        .origin = source->origin, .caster = source->caster, .group = source->group,
        .sign = modifier_rules[source->group].sign, .sides = modifier_rules[source->group].sides,
        .applied_at = source->applied_at, .expires = source->expires,
    };
}

static bool modifier_actor_valid(const TdActorRef *actor)
{
    return (actor->kind == TD_PLAYER_ACTOR || actor->kind == TD_NPC_ACTOR)
        && memchr(actor->id, '\0', sizeof actor->id) && td_valid_id(actor->id);
}

static bool same_actor(const TdActorRef *a, const TdActorRef *b)
{
    return a->kind == b->kind && !strcmp(a->id, b->id);
}

static bool modifier_active(const TdModifierSource *source, int seconds)
{
    return source->applied_at <= seconds && seconds < source->expires;
}

bool td_validate_modifier_sources(const TdModifierSource *sources, size_t count, int seconds, TdError *error)
{
    if (count > TD_FIGHTERS_MAX || (count && !sources) || seconds < 0)
        return td_fail(error, "Invalid roll modifier sources.");
    /* Validate even suppressed rows before returning any dice. All groups
       require concentration, so a caster can own only one live source. */
    for (size_t i = 0; i < count; ++i) {
        const TdModifierSource *source = &sources[i];
        if (!memchr(source->origin.id, '\0', sizeof source->origin.id) || !td_valid_id(source->origin.id)
            || !modifier_actor_valid(&source->caster)
            || source->group <= TD_MODIFIER_NONE || source->group >= TD_MODIFIER_GROUP_LIMIT
            || source->applied_at < 0 || source->expires <= source->applied_at
            || (source->group == TD_MODIFIER_RESISTANCE && source->recipient_count != 1)
            || !source->recipient_count || source->recipient_count > TD_FIGHTERS_MAX)
            return td_fail(error, "Invalid roll modifier source.");
        bool active = modifier_active(source, seconds);
        for (size_t j = 0; j < i; ++j) {
            if (!strcmp(source->origin.id, sources[j].origin.id))
                return td_fail(error, "Duplicate roll modifier origin.");
            if (active && modifier_active(&sources[j], seconds)
                && same_actor(&source->caster, &sources[j].caster))
                return td_fail(error, "Overlapping concentration sources for one caster.");
        }
        for (size_t j = 0; j < source->recipient_count; ++j) {
            const TdActorRef *recipient = &source->recipients[j];
            if (!modifier_actor_valid(recipient)) return td_fail(error, "Invalid roll modifier recipient.");
            for (size_t k = 0; k < j; ++k)
                if (same_actor(recipient, &source->recipients[k]))
                    return td_fail(error, "Duplicate roll modifier recipient.");
        }
    }
    return true;
}

bool td_roll_modifier_check(const TdRollQuery *query, const TdModifierSource *sources, size_t count,
                            TdRollModifierCheck *check, TdError *error)
{
    if (!check) return td_fail(error, "Missing roll modifier result.");
    *check = (TdRollModifierCheck){0};
    if (!query || !modifier_actor_valid(&query->roller) || query->seconds < 0
        || query->domain < TD_ROLL_ATTACK || query->domain > TD_ROLL_HEALING)
        return td_fail(error, "Invalid roll modifier query.");

    if (!td_validate_modifier_sources(sources, count, query->seconds, error)) return false;
    if (!query->will_roll || (query->domain != TD_ROLL_ATTACK && query->domain != TD_ROLL_SAVE)) return true;

    const TdModifierSource *selected[TD_MODIFIER_GROUP_LIMIT] = {0};
    for (size_t i = 0; i < count; ++i) {
        const TdModifierSource *source = &sources[i];
        if (!modifier_active(source, query->seconds)) continue;
        bool applies = false;
        for (size_t j = 0; j < source->recipient_count; ++j)
            applies |= same_actor(&source->recipients[j], &query->roller);
        if (!applies) continue;
        if (source->group == TD_MODIFIER_RESISTANCE) {
            /* Distinct owners remain choices, never automatic contributions.
               Stable cast order survives compaction of the source array. */
            if (query->domain == TD_ROLL_SAVE && query->roller.kind == TD_PLAYER_ACTOR) {
                size_t at = check->option_count++;
                while (at && strcmp(source->origin.id, check->options[at - 1].origin.id) < 0) {
                    check->options[at] = check->options[at - 1];
                    --at;
                }
                check->options[at] = modifier_die(source);
            }
            continue;
        }
        const TdModifierSource *prior = selected[source->group];
        if (!prior || source->applied_at > prior->applied_at
            || (source->applied_at == prior->applied_at && strcmp(source->origin.id, prior->origin.id) < 0))
            selected[source->group] = source;
    }
    for (size_t i = TD_MODIFIER_BLESS; i < TD_MODIFIER_GROUP_LIMIT; ++i) {
        const TdModifierSource *source = selected[i];
        if (!source) continue;
        check->dice[check->count++] = modifier_die(source);
    }
    return true;
}

static void select_attack_modifiers(const TdEncounter *encounter, int seat, AttackRole role,
                                    TdAttackModifierCheck *check)
{
    for (size_t i = 0; i < TD_CONDITION_LIMIT; ++i) {
        const TdTimedCondition *condition = &encounter->conditions[i];
        if (!condition->kind || condition->target != seat) continue;
        const TdConditionRule *rule = &condition_rules[condition->kind];
        if (rule->next_attack != role) continue;
        check->advantage |= rule->attack_edge == TD_ADVANTAGE;
        check->disadvantage |= rule->attack_edge == TD_DISADVANTAGE;
        check->slots[check->count++] = i;
    }
}

void td_attack_modifier_check(const TdEncounter *encounter, int attacker, int target,
                              TdAttackModifierCheck *check)
{
    *check = (TdAttackModifierCheck){0};
    /* Each condition has one role. Keep every source in receipt order,
       even if several grant the same edge or the two sides cancel. */
    select_attack_modifiers(encounter, attacker, ATTACK_BY_SUBJECT, check);
    if (target >= 0) select_attack_modifiers(encounter, target, ATTACK_AGAINST_SUBJECT, check);
}

static bool apply_attack_modifiers(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                                   int attacker, int target, bool advantage, bool disadvantage,
                                   TdEdge *edge, TdError *error)
{
    TdAttackModifierCheck check;
    td_attack_modifier_check(encounter, attacker, target, &check);
    advantage |= check.advantage;
    disadvantage |= check.disadvantage;
    *edge = advantage == disadvantage ? TD_NORMAL : disadvantage ? TD_DISADVANTAGE : TD_ADVANTAGE;
    for (size_t i = 0; i < check.count; ++i) {
        TdTimedCondition *condition = &encounter->conditions[check.slots[i]];
        if (!end_condition(state, encounter, dice, condition, "condition-consumed", error)) return false;
    }
    return true;
}

bool td_noncreature_attack_edge(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                                int attacker, bool disadvantage, TdEdge *edge, TdError *error)
{
    return apply_attack_modifiers(state, encounter, dice, attacker, -1, false, disadvantage, edge, error);
}

bool td_condition_attack_edge(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int attacker, int target,
                              TdAbility attack_ability, bool advantage, bool disadvantage,
                              TdEdge *edge, TdError *error)
{
    TdFighter *protector = &encounter->fighters[0];
    if (dice->protect && attacker && target && state->hp && td_reaction_available(encounter, 0)
        && !td_incapacitated(encounter, 0)
        && !encounter->tracks[0][attacker].hidden
        && td_fighter_range(protector, &encounter->fighters[target]) <= 1
        && td_actor_visible(encounter, protector, &encounter->fighters[attacker])) {
        disadvantage = true;
        protector->reaction = false;
        dice->protected_attack = true;
        dice->protect = false;
    }
    td_reveal(encounter, attacker);
    TdDiseaseKind attacker_disease = td_contagion_disease(encounter, attacker);
    TdDiseaseKind target_disease = td_contagion_disease(encounter, target);
    disadvantage |= td_contagion_poisoned(encounter, attacker)
        || attacker_disease == TD_BLINDING_SICKNESS
        || (attacker_disease == TD_FILTH_FEVER && attack_ability == TD_STR)
        || (attacker_disease == TD_SEIZURE && attack_ability == TD_DEX);
    // Consume every matching offer on the roll, even on a miss or a cancelled edge.
    for (int i = 0; i < encounter->count; ++i) {
        TdFighter *helper = &encounter->fighters[i];
        if (helper->active && helper->help_ally == attacker + 1 && helper->help_target == target + 1) {
            advantage = dice->help_used = true;
            helper->help_ally = helper->help_target = 0;
        }
    }
    advantage |= target_disease == TD_BLINDING_SICKNESS;
    disadvantage |= td_fear_in_sight(encounter, attacker) || td_restrained(encounter, attacker);
    advantage |= td_restrained(encounter, target) || td_petrified(encounter, target);
    const TdFighter *a = &encounter->fighters[attacker], *b = &encounter->fighters[target];
    bool adjacent = td_board_distance(a->x, a->y, b->x, b->y) <= 1;
    advantage |= b->prone && adjacent;
    disadvantage |= a->prone || (b->prone && !adjacent);
    disadvantage |= !td_actor_visible(encounter, a, b);
    advantage |= !td_actor_visible(encounter, b, a);
    if (!apply_attack_modifiers(state, encounter, dice, attacker, target, advantage, disadvantage, edge, error))
        return false;
    // The attack uses its starting visibility. Subsequent attacks see the reveal,
    // including after a miss or an opportunity attack on another actor's turn.
    if (attacker) encounter->fighters[attacker].npc.invisible = false;
    if (!attacker && td_active_concentration(state) == TD_INVISIBILITY) td_end_concentration(state);
    return true;
}

static bool apply_condition(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                            const TdTimedCondition *condition, int total, TdError *error)
{
    TdTimedCondition *slot = NULL;
    for (size_t i = 0; i < TD_CONDITION_LIMIT; ++i) {
        TdTimedCondition *existing = &encounter->conditions[i];
        if (existing->kind == condition->kind && (existing->source == condition->source
            || (condition->damage_dice && !condition->concentration))
            && existing->target == condition->target) {
            slot = existing;
            break;
        }
        if (!existing->kind && !slot) slot = existing;
    }
    if (!slot) return td_fail(error, "This encounter has no room for another timed condition.");
    *slot = *condition;
    return record_condition(state, encounter, dice, condition, "condition-applied", total, condition->dc, error);
}

bool td_apply_turn_rider(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int target,
                           TdConditionKind kind, int total, int damage_dice, TdError *error)
{
    TdTimedCondition condition = {.kind = kind, .source = encounter->turn, .target = target,
                                  .damage_dice = damage_dice,
                                  .expires_round = encounter->round + !condition_rules[kind].expires_on_target_turn};
    return apply_condition(state, encounter, dice, &condition, total, error);
}

bool td_apply_contagion(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                        int target, int dc, TdError *error)
{
    const TdRuleProgram *lifecycle = td_rule_find(TD_RULE_CONDITION_LIFECYCLE, "contagion");
    int duration = lifecycle ? lifecycle->duration : condition_rules[TD_CONTAGION].duration;
    if (!lifecycle) return td_fail(error, "Contagion has no validated condition lifecycle.");
    if (state->seconds > INT_MAX - duration)
        return td_fail(error, "Contagion would exceed the playtest clock's limit.");
    for (size_t i = 0; i < TD_CONDITION_LIMIT; ++i) {
        TdTimedCondition *previous = &encounter->conditions[i];
        if (previous->kind == TD_CONTAGION && previous->target == target
            && !end_condition(state, encounter, dice, previous, "condition-replaced", error)) return false;
    }
    int source = encounter->turn;
    TdTimedCondition condition = {.kind = TD_CONTAGION, .source = source, .target = target,
        .expires = state->seconds + duration, .dc = dc, .contagion_stage = TD_CONTAGION_PROGRESSING};
    snprintf(condition.contagion_caster, sizeof condition.contagion_caster, "%s",
             source ? encounter->fighters[source].npc.id : state->actor.id);
    return apply_condition(state, encounter, dice, &condition, 0, error);
}

bool td_attack_condition_eligible(const TdPlayState *state, const TdEncounter *encounter,
                                  int target, TdConditionKind kind)
{
    if (!kind) return false;
    if (target) return encounter->fighters[target].active;
    return state->hp > 0 || (condition_rules[kind].applies_to_dying && state->death_failures < 3);
}

const char *td_turn_condition_note(TdConditionKind kind)
{
    return condition_rules[kind].application_note;
}

int td_fighter_check_modifier(const TdPlayState *state, const TdEncounter *encounter, int seat, TdAbility ability)
{
    if (!seat && !encounter->fighters[0].form.kind) return state->actor.ability[ability] / 2 - 5;
    return td_fighter_save_modifier(state, encounter, seat, ability);
}

int td_fighter_save_modifier(const TdPlayState *state, const TdEncounter *encounter, int seat, TdAbility ability)
{
    const TdFormRule *form = td_beast_rule(&encounter->fighters[seat]);
    if (form) return form->saves[ability];
    if (!seat) return td_actor_save_modifier(&state->actor, ability);
    const TdNpc *npc = &encounter->fighters[seat].npc;
    if (ability == TD_DEX) return npc->dexterity;
    if (ability == TD_CON) return npc->rat ? 0 : 1;
    if (ability == TD_STR) return npc->rat ? -2 : npc->caster ? 0 : 1;
    return ability == TD_WIS && npc->caster ? 6 : 0;
}

static bool condition_save(const TdPlayState *state, const TdEncounter *encounter, TdPlayDice *dice,
                           const TdTimedCondition *condition, TdEdge edge, int *total, bool *saved, TdError *error)
{
    const TdRuleProgram *rule = condition_lifecycle_rule(condition->kind);
    TdAbility ability = rule && rule->repeat_turn_end ? rule->condition_ability : condition_rules[condition->kind].ability;
    int modifier = td_fighter_save_modifier(state, encounter, condition->target, ability);
    return td_combat_save(state, encounter, condition->target, dice,
        modifier, condition->dc, edge, total, saved, error);
}

static bool petrify(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                    TdTimedCondition *condition, TdError *error)
{
    int target = condition->target;
    const TdRuleProgram *lifecycle = condition_lifecycle_rule(condition->kind);
    if (lifecycle && !td_rule_record_condition(lifecycle, state, encounter, dice, condition->source,
                                               target, "condition-transitioned", condition->dc, false, error))
        return false;
    if (!record_condition(state, encounter, dice, condition, "condition-petrified", 0, condition->dc, error)) return false;
    condition->kind = TD_STONE_TRANSFORMATION;
    if (!target) td_end_concentration(state);
    const char *name = target ? encounter->fighters[target].npc.name : state->actor.name;
    size_t used = strlen(dice->reactions);
    snprintf(dice->reactions + used, sizeof dice->reactions - used, " %s turns to stone.", name);
    return td_condition_end_source(state, encounter, dice, target, "condition-concentration-ended", error);
}

bool td_conditions_end_turn(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error)
{
    if (!expire_by_turn(state, encounter, dice, true, error)) return false;
    int target = encounter->turn;
    if (!encounter->fighters[target].active || (!target && state->death_failures == 3)) return true;
    for (size_t i = 0; i < TD_CONDITION_LIMIT; ++i) {
        TdTimedCondition *condition = &encounter->conditions[i];
        const TdRuleProgram *lifecycle = condition_lifecycle_rule(condition->kind);
        bool repeats = lifecycle ? lifecycle->repeat_turn_end : condition->kind
            && condition_rules[condition->kind].repeat_at_turn_end;
        if (!condition->kind || condition->target != target || !repeats
            || (condition->kind == TD_CONTAGION
                && condition->contagion_stage != TD_CONTAGION_PROGRESSING)) continue;
        int total;
        bool saved;
        if (!condition_save(state, encounter, dice, condition, TD_NORMAL, &total, &saved, error))
            return false;
        int success_goal = lifecycle && lifecycle->condition_success_goal
            ? lifecycle->condition_success_goal : condition_rules[condition->kind].save_goal;
        int failure_goal = lifecycle && lifecycle->condition_failure_goal
            ? lifecycle->condition_failure_goal : condition_rules[condition->kind].save_goal;
        int goal = success_goal > failure_goal ? success_goal : failure_goal;
        if (goal) {
            condition->successes += saved;
            condition->failures += !saved;
        }
        const char *name = target ? encounter->fighters[target].npc.name : state->actor.name;
        size_t used = strlen(dice->reactions);
        snprintf(dice->reactions + used, sizeof dice->reactions - used, " %s %s the repeat save (%d vs DC %d).",
                 name, saved ? "passes" : "fails", total, condition->dc);
        if (!record_condition(state, encounter, dice, condition,
                              saved ? "condition-save-succeeded" : "condition-save-failed", total, condition->dc, error))
            return false;
        if (lifecycle && !td_rule_record_condition(lifecycle, state, encounter, dice, condition->source,
                                                   condition->target, "repeat-save-resolved", total, saved, error)) return false;
        if (failure_goal && condition->failures == failure_goal && lifecycle
            && lifecycle->condition_failure_transition == TD_RULE_TRANSITION_DISEASE_SELECTION) {
            condition->contagion_stage = TD_CONTAGION_CHOICE_PENDING;
            if (!td_rule_record_condition(lifecycle, state, encounter, dice, condition->source,
                                          condition->target, "condition-transitioned", total, false, error)) return false;
            size_t used = strlen(dice->reactions);
            snprintf(dice->reactions + used, sizeof dice->reactions - used,
                     " %s's Contagion progression requires a disease choice.", name);
        } else if (failure_goal && condition->failures == failure_goal && lifecycle
            && lifecycle->condition_failure_transition == TD_RULE_TRANSITION_PETRIFY) {
            if (!petrify(state, encounter, dice, condition, error)) return false;
        } else if (saved && (!success_goal || condition->successes == success_goal)
                   && (!lifecycle || lifecycle->cleanup_on_save)) {
            if (!end_condition(state, encounter, dice, condition, "condition-saved", error)) return false;
        } else if (condition->damage_dice
                   && (!lifecycle || lifecycle->repeat_damage_on_failed_save)) {
            if (!resolve_delayed_damage(state, encounter, dice, condition, error)) return false;
            if (!encounter->fighters[target].active || (!target && state->death_failures == 3)) break;
        }
    }
    return true;
}

bool td_fighter_concentrating(const TdPlayState *state, const TdEncounter *encounter, int seat)
{
    if (!seat) return td_active_concentration(state) != TD_CONCENTRATION_NONE;
    if (encounter->areas[seat].kind || td_form_concentrating(encounter, seat)) return true;
    for (size_t i = 0; i < TD_CONDITION_LIMIT; ++i) {
        const TdTimedCondition *condition = &encounter->conditions[i];
        if (condition->kind && condition->source == seat && condition->concentration) return true;
    }
    return false;
}

bool td_condition_damage(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int seat,
                         int damage, TdError *error)
{
    if (damage <= 0 || (seat && !encounter->fighters[seat].active)) return true;
    if (td_contagion_damage_effect(td_contagion_disease(encounter, seat)) == TD_RULE_DISEASE_DAMAGE_STUN) {
        const TdFighter *current = &encounter->fighters[encounter->turn];
        const TdFighter *target_fighter = &encounter->fighters[seat];
        bool target_turn_is_upcoming = seat != encounter->turn
            && (current->initiative > target_fighter->initiative
                || (current->initiative == target_fighter->initiative && encounter->turn < seat));
        int expires_round = encounter->round + (target_turn_is_upcoming ? 0 : 1);
        TdTimedCondition *stun = NULL;
        for (size_t i = 0; i < TD_CONDITION_LIMIT; ++i) {
            TdTimedCondition *condition = &encounter->conditions[i];
            if (condition->kind == TD_DISEASE_STUNNED && condition->target == seat) { stun = condition; break; }
            if (!condition->kind && !stun) stun = condition;
        }
        if (!stun) return td_fail(error, "There is no room to track Slimy Doom's stun effect.");
        TdTimedCondition applied = {.kind = TD_DISEASE_STUNNED, .source = seat, .target = seat,
                                    .expires_round = expires_round};
        if (!apply_condition(state, encounter, dice, &applied, 0, error)) return false;
        size_t used = strlen(dice->reactions);
        const char *name = seat ? encounter->fighters[seat].npc.name : state->actor.name;
        snprintf(dice->reactions + used, sizeof dice->reactions - used,
                 " %s is stunned by Slimy Doom until the end of the next turn.", name);
    }
    for (size_t i = 0; i < TD_CONDITION_LIMIT; ++i) {
        TdTimedCondition *condition = &encounter->conditions[i];
        const TdRuleProgram *lifecycle = condition_lifecycle_rule(condition->kind);
        if (!condition->kind || condition->target != seat || !lifecycle || !lifecycle->repeat_on_damage) continue;
        TdEdge edge = lifecycle->damage_save_advantage ? TD_ADVANTAGE : TD_NORMAL;
        int total;
        bool saved;
        if (!condition_save(state, encounter, dice, condition, edge, &total, &saved, error)) return false;
        if (!record_condition(state, encounter, dice, condition,
                              saved ? "condition-damage-save-succeeded" : "condition-damage-save-failed",
                              total, condition->dc, error)
            || !td_rule_record_condition(lifecycle, state, encounter, dice, condition->source,
                                         condition->target, "damage-save-resolved", total, saved, error)) return false;
        if (saved && lifecycle->cleanup_on_save
            && !end_condition(state, encounter, dice, condition, "condition-saved", error)) return false;
    }
    if (!seat || !encounter->fighters[seat].active || !td_fighter_concentrating(state, encounter, seat)) return true;
    int dc = damage >= 20 ? damage / 2 : 10;
    int total;
    bool saved;
    int modifier = td_fighter_save_modifier(state, encounter, seat, TD_CON);
    if (!td_combat_save(state, encounter, seat, dice,
        modifier, dc, TD_NORMAL, &total, &saved, error)) return false;
    size_t used = strlen(dice->reactions);
    snprintf(dice->reactions + used, sizeof dice->reactions - used, " %s's concentration %s (%d vs DC %d).",
             encounter->fighters[seat].npc.name, saved ? "holds" : "breaks", total, dc);
    return saved || td_condition_end_source(state, encounter, dice, seat, "condition-concentration-ended", error);
}

bool td_apply_save_condition(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int target,
                             TdConditionKind kind, int dc, int damage_dice, int total, bool saved, TdError *error)
{
    int source = encounter->turn;
    const TdConditionRule *rule = &condition_rules[kind];
    TdTimedCondition condition = {.kind = kind, .concentration = rule->concentration, .source = source, .target = target,
                                  .expires = state->seconds + rule->duration, .dc = dc, .damage_dice = damage_dice};
    if (saved) return record_condition(state, encounter, dice, &condition, "condition-resisted", total, dc, error);

    if (rule->frightens || rule->save_goal || rule->incapacitates) {
        for (size_t i = 0; i < TD_CONDITION_LIMIT; ++i) {
            TdTimedCondition *previous = &encounter->conditions[i];
            if (previous->kind == kind && previous->target == target
                && !end_condition(state, encounter, dice, previous, "condition-replaced", error)) return false;
        }
    }
    if (kind == TD_HIDEOUS_LAUGHTER) {
        condition.linked_prone = !encounter->fighters[target].prone;
    }
    if (!apply_condition(state, encounter, dice, &condition, total, error)) return false;
    if (kind == TD_HIDEOUS_LAUGHTER) encounter->fighters[target].prone = true;
    if (!source) {
        state->concentration = rule->concentration;
        state->concentration_until = condition.expires;
    }
    if (!paralysis_kind(kind)) return true;
    if (!target) td_end_concentration(state);
    return td_condition_end_source(state, encounter, dice, target, "condition-concentration-ended", error);
}
