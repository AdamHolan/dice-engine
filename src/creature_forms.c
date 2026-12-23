#include "game_internal.h"

#include <stdio.h>
#include <string.h>

/* SRD 5.1 walking forms from the OGM bestiary. Stable IDs are saved. */
static const TdFormRule rules[] = {
    [TD_FORM_WOLF] = {
        .slug = "wolf", .name = "Wolf", .cr_eighths = 2, .size = 2, .hp = 11, .ac = 13, .speed = 8,
        .saves = {1, 2, 1, -4, 1, -2}, .attack = 4, .dice = 2, .sides = 4, .bonus = 2,
        .damage_type = TD_PIERCING, .pack_tactics = true, .prone_dc = 11,
    },
    [TD_FORM_GIANT_RAT] = {
        .slug = "giant-rat", .name = "Giant Rat", .cr_eighths = 1, .size = 1, .hp = 7, .ac = 12, .speed = 6,
        .saves = {-2, 2, 0, -4, 0, -3}, .attack = 4, .dice = 1, .sides = 4, .bonus = 2,
        .damage_type = TD_PIERCING, .pack_tactics = true,
    },
    [TD_BODY_JELLY] = {
        .slug = "gray-jelly", .name = "Gray Jelly", .cr_eighths = 8, .size = 2, .hp = 12, .ac = 12, .speed = 1,
        .saves = {2,-3,2,-5,-2,-5}, .attack = 4, .dice = 2, .sides = 8, .damage_type = TD_BLUDGEONING,
    },
    [TD_BODY_BEETLE] = {
        .slug = "bombardier-beetle", .name = "Bombardier Beetle", .cr_eighths = 4, .size = 2,
        .hp = 16, .ac = 16, .speed = 8, .saves = {1,0,1,-5,0,-4},
        .attack = 3, .dice = 1, .sides = 6, .damage_type = TD_PIERCING,
    },
};

const TdFormRule *td_form_rule(TdFormKind kind)
{
    return kind > TD_FORM_NONE && (size_t)kind < sizeof rules / sizeof rules[0] ? &rules[kind] : NULL;
}

/* Share physical rules only. Temporary HP, expiry and concentration belong
   exclusively to the spell overlay. */
const TdFormRule *td_beast_rule(const TdFighter *fighter)
{
    return td_form_rule(fighter->form.kind ? fighter->form.kind : fighter->npc.natural_kind);
}

TdFormKind td_form_kind(const char *slug)
{
    for (TdFormKind kind = TD_FORM_WOLF; kind <= TD_FORM_GIANT_RAT; ++kind)
        if (!strcmp(rules[kind].slug, slug)) return kind;
    return TD_FORM_NONE;
}

bool td_forms_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "CREATE TABLE IF NOT EXISTS encounter_form("
        " encounter_id INTEGER NOT NULL, seat INTEGER NOT NULL, source INTEGER NOT NULL,"
        " kind INTEGER NOT NULL CHECK(kind IN (1,2)), hp INTEGER NOT NULL CHECK(hp>0),"
        " expires INTEGER NOT NULL CHECK(expires>0), remaining INTEGER NOT NULL CHECK(remaining>=0),"
        " wounded INTEGER NOT NULL CHECK(wounded IN (0,1)),"
        " PRIMARY KEY(encounter_id,seat), UNIQUE(encounter_id,source),"
        " FOREIGN KEY(encounter_id,seat) REFERENCES encounter_fighter(encounter_id,seat) ON DELETE CASCADE,"
        " FOREIGN KEY(encounter_id,source) REFERENCES encounter_fighter(encounter_id,seat) ON DELETE CASCADE)", error);
}

bool td_forms_load(sqlite3 *db, TdEncounter *encounter, TdError *error)
{
    if (!encounter->count) return true;
    sqlite3_stmt *row = NULL;
    if (!td_prepare(db, &row, "SELECT seat,source,kind,hp,expires,remaining,wounded FROM encounter_form WHERE encounter_id=1", error))
        return false;
    int status;
    bool ok = true;
    while ((status = sqlite3_step(row)) == SQLITE_ROW) {
        int seat = sqlite3_column_int(row, 0), source = sqlite3_column_int(row, 1);
        TdFormKind kind = sqlite3_column_int(row, 2);
        int hp = sqlite3_column_int(row, 3);
        int remaining = sqlite3_column_int(row, 5);
        const TdFormRule *rule = td_form_rule(kind);
        if (seat < 0 || seat >= encounter->count || source < 0 || source >= encounter->count
            || !rule || hp <= 0 || hp > rule->hp || remaining < 0 || remaining > rule->speed) {
            ok = td_fail(error, "Invalid saved creature form.");
            break;
        }
        encounter->fighters[seat].form = (TdCreatureForm){
            .kind = kind, .hp = hp, .source = source, .expires = sqlite3_column_int(row, 4),
            .caltrops_wound = sqlite3_column_int(row, 6) != 0,
        };
        encounter->fighters[seat].remaining = remaining;
    }
    sqlite3_finalize(row);
    return ok && (status == SQLITE_DONE || td_fail(error, "Could not read saved creature forms."));
}

bool td_forms_save(sqlite3 *db, const TdEncounter *encounter, TdError *error)
{
    if (!td_execute(db, "DELETE FROM encounter_form WHERE encounter_id=1", error)) return false;
    sqlite3_stmt *row = NULL;
    if (!td_prepare(db, &row, "INSERT INTO encounter_form VALUES(1,?1,?2,?3,?4,?5,?6,?7)", error)) return false;
    bool ok = true;
    for (int seat = 0; ok && seat < encounter->count; ++seat) {
        const TdFighter *actor = &encounter->fighters[seat];
        const TdCreatureForm *form = &actor->form;
        if (!form->kind) continue;
        sqlite3_bind_int(row, 1, seat);
        sqlite3_bind_int(row, 2, form->source);
        sqlite3_bind_int(row, 3, form->kind);
        sqlite3_bind_int(row, 4, form->hp);
        sqlite3_bind_int(row, 5, form->expires);
        sqlite3_bind_int(row, 6, actor->remaining);
        sqlite3_bind_int(row, 7, form->caltrops_wound);
        ok = td_step_done(db, row, error);
        sqlite3_reset(row);
    }
    sqlite3_finalize(row);
    return ok;
}

int td_flight_speed(const TdPlayState *state, const TdFighter *fighter)
{
    return state && state->profile && fighter->npc.familiar_walk && !fighter->form.kind
        ? state->profile->familiar_fly : 0;
}

int td_fighter_speed(const TdPlayState *state, const TdEncounter *encounter, int seat)
{
    const TdFormRule *rule = td_beast_rule(&encounter->fighters[seat]);
    /* One foot per round on a five-foot board. */
    if (rule == td_form_rule(TD_BODY_JELLY)) return encounter->round % 5 == 0;
    if (rule) return rule->speed;
    if (!seat) return state->speed;
    int walk = encounter->fighters[seat].npc.familiar_walk;
    int fly = td_flight_speed(state, &encounter->fighters[seat]);
    return fly > walk ? fly : walk ? walk : TD_SPEED;
}

bool td_form_record(const TdPlayState *state, const TdEncounter *encounter, TdPlayDice *dice,
                    int seat, const TdCreatureForm *form, const char *type, int overflow, TdError *error)
{
    if (dice->form_event_count >= sizeof dice->form_events / sizeof dice->form_events[0])
        return td_fail(error, "Too many creature form changes in one action.");
    size_t index = dice->form_event_count;
    dice->form_events[index] = (TdFormEvent){
        .actor = td_combatant_ref(state, encounter, seat),
        .source = td_combatant_ref(state, encounter, form->source),
        .type = type, .slug = rules[form->kind].slug, .hp = form->hp, .overflow = overflow,
    };
    if (dice->receipt_owner.active
        && !td_receipt_ownership_add(dice, dice->receipt_owner.ref,
            (TdReceiptRef){TD_RECEIPT_FORM_EVENT, index}, error)) return false;
    ++dice->form_event_count;
    return true;
}

bool td_form_apply(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                   int seat, TdFormKind kind, int expires, TdError *error)
{
    TdFighter *actor = &encounter->fighters[seat];
    int used = td_fighter_speed(state, encounter, seat) - actor->remaining;
    const TdFormRule *rule = &rules[kind];
    actor->form = (TdCreatureForm){.kind = kind, .source = encounter->turn, .hp = rule->hp, .expires = expires};
    actor->remaining = rule->speed > used ? rule->speed - used : 0;
    return td_form_record(state, encounter, dice, seat, &actor->form, "form-applied", 0, error);
}

static bool revert(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                   int seat, const char *type, int overflow, TdError *error)
{
    TdFighter *actor = &encounter->fighters[seat];
    TdCreatureForm prior = actor->form;
    int used = td_fighter_speed(state, encounter, seat) - actor->remaining;
    actor->form = (TdCreatureForm){0};
    int speed = td_fighter_speed(state, encounter, seat);
    actor->remaining = speed > used ? speed - used : 0;
    if (!prior.source && state->concentration == TD_POLYMORPH) td_end_concentration(state);
    const char *name = seat ? actor->npc.name : state->actor.name;
    size_t size = sizeof dice->reactions, used_text = strlen(dice->reactions);
    int added = snprintf(dice->reactions + used_text, size - used_text, " %s reverts from %s form.",
                         name, rules[prior.kind].name);
    if (added < 0 || (size_t)added >= size - used_text)
        return td_fail(error, "Could not record the creature's reversion.");
    return td_form_record(state, encounter, dice, seat, &prior, type, overflow, error);
}

bool td_form_absorb_damage(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                           int seat, int *damage, TdError *error)
{
    TdCreatureForm *form = &encounter->fighters[seat].form;
    if (!form->kind || !*damage) return true;
    if (*damage < form->hp) {
        form->hp -= *damage;
        *damage = 0;
        return td_form_record(state, encounter, dice, seat, form, "form-damaged", 0, error);
    }
    *damage -= form->hp;
    form->hp = 0;
    return revert(state, encounter, dice, seat, "form-depleted", *damage, error);
}

bool td_form_concentrating(const TdEncounter *encounter, int source)
{
    for (int seat = 0; seat < encounter->count; ++seat) {
        const TdCreatureForm *form = &encounter->fighters[seat].form;
        if (form->kind && form->source == source) return true;
    }
    return false;
}

bool td_forms_end_source(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int source, TdError *error)
{
    for (int seat = 0; seat < encounter->count; ++seat) {
        const TdCreatureForm *form = &encounter->fighters[seat].form;
        if (form->kind && form->source == source
            && !revert(state, encounter, dice, seat, "form-concentration-ended", 0, error)) return false;
    }
    return true;
}

bool td_forms_prune(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int seats, TdError *error)
{
    for (int seat = 0; seat < seats; ++seat) {
        const TdFighter *actor = &encounter->fighters[seat];
        const TdCreatureForm *form = &actor->form;
        if (!form->kind) continue;
        const char *reason = NULL;
        if (!encounter->count) reason = "form-encounter-ended";
        else if (!actor->active) reason = "form-actor-left";
        else if (!encounter->fighters[form->source].active || (!form->source && !state->hp))
            reason = "form-source-left";
        else if (state->seconds >= form->expires) reason = "form-expired";
        else if (td_incapacitated(encounter, form->source)
                 || (!form->source && td_active_concentration(state) != TD_POLYMORPH))
            reason = "form-concentration-ended";
        if (reason && !revert(state, encounter, dice, seat, reason, 0, error)) return false;
    }
    return true;
}
