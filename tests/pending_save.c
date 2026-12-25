/* Test adapter for one pending player save at a time. The driver owns a temporary SQLite
   database. Only this executable understands its tables and request format. */
#include "game_internal.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    TdGameCommand command;
    TdGameResult log;
    TdPlayDice dice;
    TdSaveRoll roll;
    enum { PLAIN, SPRAY, SPRAY_BLESS, CONCENTRATION } mode;
} Trial;

static bool copy_text(sqlite3_stmt *row, int col, char *out, size_t capacity)
{
    if (sqlite3_column_type(row, col) != SQLITE_TEXT) return false;
    const char *s = td_column_text(row, col);
    size_t n = (size_t)sqlite3_column_bytes(row, col);
    if (n >= capacity || n != strlen(s)) return false;
    memcpy(out, s, n + 1);
    return true;
}

static bool integer(sqlite3_stmt *row, int col, int *out)
{
    sqlite3_int64 n = sqlite3_column_int64(row, col);
    if (sqlite3_column_type(row, col) != SQLITE_INTEGER || n < INT_MIN || n > INT_MAX) return false;
    *out = (int)n;
    return true;
}

/* Only small, unsigned manual faces and die indices occur in this fixture. */
static int number(const char *text)
{
    if (!*text || strlen(text) > 2) return -1;
    int n = 0;
    for (; *text; ++text) {
        if (*text < '0' || *text > '9') return -1;
        n = n * 10 + *text - '0';
    }
    return n;
}

/* The fixture uses one recipient per cast. The two lists are independent:
   a replacement in live cannot become an option on a previously rolled save. */
static bool read_sources(sqlite3 *db, bool frozen, TdModifierSource *sources, size_t *count, TdError *error)
{
    sqlite3_stmt *q;
    if (!td_prepare(db, &q, frozen ? "SELECT * FROM frozen ORDER BY origin"
                                   : "SELECT * FROM live ORDER BY origin", error)) return false;
    *count = 0;
    int rc;
    while ((rc = sqlite3_step(q)) == SQLITE_ROW) {
        if (*count >= TD_FIGHTERS_MAX) break;
        TdModifierSource *s = &sources[*count];
        *s = (TdModifierSource){.recipient_count = 1};
        int kind;
        const char *spell = td_column_text(q, 1);
        if (!spell || !copy_text(q, 0, s->origin.id, sizeof s->origin.id)
            || !integer(q, 2, &kind) || !copy_text(q, 3, s->caster.id, sizeof s->caster.id)
            || !integer(q, 4, &s->applied_at) || !integer(q, 5, &s->expires)
            || !copy_text(q, 6, s->recipients[0].id, sizeof s->recipients[0].id)) break;
        s->caster.kind = kind;
        s->recipients[0].kind = TD_PLAYER_ACTOR;
        if (!strcmp(spell, "bless")) s->group = TD_MODIFIER_BLESS;
        else if (!strcmp(spell, "resistance")) s->group = TD_MODIFIER_RESISTANCE;
        else break;
        ++*count;
    }
    sqlite3_finalize(q);
    return rc == SQLITE_DONE || td_fail(error, "Invalid source rows.");
}

static char *offer_receipt(const Trial *trial)
{
    const TdSaveOffer *o = &trial->roll.offer;
    sqlite3_str *json = sqlite3_str_new(NULL);
    sqlite3_str_appendf(json,
        "{\"id\":\"%s\",\"roller\":\"%s\",\"first\":%d,\"next\":%d,\"natural\":%d,"
        "\"fixed\":%d,\"subtotal\":%d,\"dice\":\"%s\",\"events\":[%s],\"options\":[",
        o->command_id, o->roller.id, (int)o->first_die, (int)trial->roll.next_die,
        o->natural, o->fixed, o->subtotal, trial->log.dice, trial->dice.modifier_events);
    for (size_t i = 0; i < o->modifiers.option_count; ++i) {
        const TdModifierDie *die = &o->modifiers.options[i];
        sqlite3_str_appendf(json, "%s{\"origin\":\"%s\",\"sides\":%d}", i ? "," : "", die->origin.id, die->sides);
    }
    sqlite3_str_appendall(json, "]");
    if (trial->mode != PLAIN) {
        const char *effect = trial->mode == CONCENTRATION ? "concentration"
            : trial->mode == SPRAY_BLESS ? "poison-spray-bless" : "poison-spray";
        sqlite3_str_appendf(json, ",\"effect\":\"%s\"", effect);
    }
    sqlite3_str_appendall(json, "}");
    return sqlite3_str_finish(json);
}

/* Pending points at the journal entry that contains the offer. The roll
   itself keeps the original cast ID across both decisions. */
static bool freeze(sqlite3 *db, const Trial *trial, const char *entry, TdError *error)
{
    if (!td_execute(db, "INSERT INTO frozen SELECT * FROM live", error)) return false;
    sqlite3_stmt *q;
    if (!td_prepare(db, &q, "INSERT INTO pending VALUES(1,?1,?2,?3)", error)) return false;
    td_bind_text(q, 1, entry);
    sqlite3_bind_int(q, 2, trial->roll.dc);
    sqlite3_bind_int(q, 3, trial->roll.seconds);
    bool ok = td_step_done(db, q, error);
    sqlite3_finalize(q);
    return ok;
}

static bool self_bless(const TdSaveOffer *offer)
{
    const TdModifierDie *die = &offer->modifiers.dice[0];
    return offer->modifiers.count == 1 && die->group == TD_MODIFIER_BLESS
        && die->caster.kind == TD_PLAYER_ACTOR && !strcmp(die->caster.id, offer->roller.id);
}

static int concentration_dc(int damage)
{
    return damage >= 20 ? damage / 2 : 10;
}

static bool victim_hp(sqlite3 *db, const char *id, int *hp, TdError *error)
{
    sqlite3_stmt *q;
    if (!td_prepare(db, &q, "SELECT hp FROM victim WHERE id=?1", error)) return false;
    td_bind_text(q, 1, id);
    bool ok = sqlite3_step(q) == SQLITE_ROW && integer(q, 0, hp) && *hp > 0 && *hp <= 40;
    sqlite3_finalize(q);
    return ok || td_fail(error, "Missing or invalid victim.");
}

static bool open_roll(sqlite3 *db, Trial *trial, char **args, char **receipt, TdError *error)
{
    TdModifierSource sources[TD_FIGHTERS_MAX];
    size_t count;
    if (!read_sources(db, false, sources, &count, error)) return false;
    TdRollModifiers modifiers = {
        .query = {.roller.kind = TD_PLAYER_ACTOR, .domain = TD_ROLL_SAVE, .will_roll = true, .seconds = 10},
        .sources = sources, .count = count,
    };
    strcpy(modifiers.query.roller.id, args[1]);
    int d20 = number(args[2]), blessing = number(args[3]);
    if (!td_execute(db, "UPDATE budget SET slots=slots-1 WHERE slots>0 AND NOT EXISTS(SELECT 1 FROM pending)", error))
        return false;
    if (sqlite3_changes(db) != 1) return td_fail(error, "Pending save or no slot available.");
    bool npc = trial->mode == SPRAY_BLESS;
    if (npc) {
        trial->command = (TdGameCommand){.id = args[0], .faces = {d20, blessing}, .face_count = 2};
    } else {
        /* The original controls start after an earlier die. */
        trial->command = (TdGameCommand){.id = args[0], .faces = {5, d20, blessing}, .face_count = 3};
        if (!td_play_die(&trial->dice, 6, error)) return false;
    }
    if (!td_begin_save(&trial->dice, &modifiers, npc ? 4 : 0, npc ? 17 : 13,
                       TD_NORMAL, &trial->roll, error)) return false;
    if (trial->roll.phase != TD_SAVE_PENDING || trial->dice.next != trial->command.face_count)
        return td_fail(error, "Expected Bless and an optional save die.");
    if (npc && !self_bless(&trial->roll.offer)) return td_fail(error, "Expected self Bless.");
    if (!freeze(db, trial, args[0], error)) return false;
    *receipt = offer_receipt(trial);
    return *receipt != NULL;
}

/* Reload only recorded values. The manual face slots before next_die stay
   zero, so attempting to draw any part of the prefix again would fail. */
static bool restore_roll(sqlite3 *db, Trial *trial, TdError *error)
{
    TdSaveRoll *roll = &trial->roll;
    TdSaveOffer *o = &roll->offer;
    sqlite3_stmt *q;
    const char *sql =
        "WITH current AS (SELECT p.dc,p.seconds,r.id,r.payload,"
        " coalesce(j.receipt->'$.concentration',j.receipt) AS receipt,"
        " j.receipt->>'$.spent' AS spent,j.receipt->>'$.damage.rolled' AS damage,"
        " j.receipt->>'$.damage.hp_after' AS hp,j.id<>r.id AS second"
        " FROM pending p JOIN journal j ON j.id=p.id"
        " JOIN journal r ON r.id=coalesce(j.receipt->>'$.parent',p.id)"
        " WHERE p.singleton=1 AND j.receipt->>'$.id'=p.id AND r.receipt->>'$.id'=r.id"
        " AND (j.id=r.id OR (r.payload GLOB '* poison-spray-bless'"
        " AND instr(j.payload,j.id||' '||(r.receipt->>'$.roller')||' '||r.id||' 0 ')=1"
        " AND r.receipt->>'$.effect'='poison-spray-bless' AND j.receipt->>'$.saved'=0"
        " AND j.receipt->>'$.damage.hp_before' - (j.receipt->>'$.damage.rolled')=j.receipt->>'$.damage.hp_after'"
        " AND j.receipt->>'$.first'=0 AND j.receipt->>'$.concentration.roller'=r.receipt->>'$.roller')))"
        " SELECT id,dc,seconds,json_extract(receipt,'$.roller'),json_extract(receipt,'$.first'),"
        " json_extract(receipt,'$.next'),json_extract(receipt,'$.natural'),json_extract(receipt,'$.fixed'),"
        " json_extract(receipt,'$.subtotal'),json_extract(receipt,'$.dice'),"
        " json_extract(receipt,'$.events[0]'),json_extract(receipt,'$.events[0].face'),"
        " json_extract(receipt,'$.events[0].origin_cast_id'),receipt,"
        " payload GLOB '* poison-spray',payload GLOB '* poison-spray-bless',second,spent<>'',damage,hp"
        " FROM current WHERE json_extract(receipt,'$.events[0].spell')='bless'"
        " AND json_extract(receipt,'$.events[0].roller.kind')='player'"
        " AND json_extract(receipt,'$.events[0].roller.id')=json_extract(receipt,'$.roller')"
        " AND json_extract(receipt,'$.events[0].domain')='save'"
        " AND json_extract(receipt,'$.events[0].natural')=json_extract(receipt,'$.natural')"
        " AND json_extract(receipt,'$.events[0].die_index')=json_extract(receipt,'$.first')+1"
        " AND json_extract(receipt,'$.events[0].sides')=4"
        " AND json_extract(receipt,'$.events[0].adjustment')=json_extract(receipt,'$.events[0].face')";
    if (!td_prepare(db, &q, sql, error)) return false;
    TdModifierSource sources[TD_FIGHTERS_MAX];
    size_t count;
    int first, next, face;
    char origin[TD_MAX_ACTOR_ID + 1];
    bool ok = sqlite3_step(q) == SQLITE_ROW
        && copy_text(q, 0, o->command_id, sizeof o->command_id) && td_valid_id(o->command_id)
        && integer(q, 1, &roll->dc) && integer(q, 2, &roll->seconds)
        && copy_text(q, 3, o->roller.id, sizeof o->roller.id)
        && integer(q, 4, &first) && first >= 0 && first <= 7 && integer(q, 5, &next) && next == first + 2
        && integer(q, 6, &o->natural) && o->natural >= 1 && o->natural <= 20
        && integer(q, 7, &o->fixed) && integer(q, 8, &o->subtotal)
        && copy_text(q, 9, trial->log.dice, sizeof trial->log.dice)
        && copy_text(q, 10, trial->dice.modifier_events, sizeof trial->dice.modifier_events)
        && integer(q, 11, &face) && face >= 1 && face <= 4
        && (int64_t)o->natural + o->fixed + face == o->subtotal
        && copy_text(q, 12, origin, sizeof origin)
        && read_sources(db, true, sources, &count, error);
    if (ok) {
        /* The opening request selects the continuation. Rebuilding its
           receipt below also checks that the stored effect agrees. */
        bool npc = sqlite3_column_int(q, 15);
        bool second = sqlite3_column_int(q, 16);
        if (npc) trial->mode = second ? CONCENTRATION : SPRAY_BLESS;
        else trial->mode = sqlite3_column_int(q, 14) ? SPRAY : PLAIN;
        int dc = npc ? 17 : 13;
        int start = npc ? 0 : 1;
        if (second) {
            int damage, hp, actual, spent;
            ok = integer(q, 17, &spent) && integer(q, 18, &damage) && damage >= 4 && damage <= 48
                && integer(q, 19, &hp) && victim_hp(db, o->roller.id, &actual, error) && actual == hp;
            if (ok) {
                start = 6 + spent;
                dc = concentration_dc(damage);
            }
        }
        o->roller.kind = TD_PLAYER_ACTOR;
        o->first_die = first;
        o->automatic_faces[0] = face;
        trial->dice.next = roll->next_die = next;
        trial->command.id = o->command_id;
        trial->command.face_count = next;
        TdRollQuery query = {o->roller, TD_ROLL_SAVE, true, roll->seconds};
        char expected[64];
        snprintf(expected, sizeof expected, "%sd20:%d d4:%d", npc ? "" : "d6:5 ", o->natural, face);
        ok = ok && first == start && o->fixed == (npc ? 4 : 0) && roll->dc == dc && roll->seconds == 10
            && !strcmp(expected, trial->log.dice)
            && td_roll_modifier_check(&query, sources, count, &o->modifiers, error)
            && o->modifiers.count == 1 && !strcmp(o->modifiers.dice[0].origin.id, origin)
            && o->modifiers.option_count > 0 && (!npc || self_bless(o));
        char *rebuilt = ok ? offer_receipt(trial) : NULL;
        ok = rebuilt && !strcmp(rebuilt, td_column_text(q, 13));
        sqlite3_free(rebuilt);
    }
    sqlite3_finalize(q);
    if (!ok) return td_fail(error, "Missing or invalid pending save.");
    roll->phase = TD_SAVE_PENDING;
    return true;
}

/* Let the rule record the completed save without drawing its prefix again. */
static bool completed_save(TdRuleFrame *frame, TdError *error)
{
    const TdSaveRoll *roll = frame->rule_context;
    if (roll->phase != TD_SAVE_RESOLVED) return td_fail(error, "Expected a resolved save.");
    frame->spell_save->rolled = true;
    frame->spell_save->total = roll->total;
    frame->spell_save->saved = roll->saved;
    return true;
}

static bool apply_damage(TdRuleFrame *frame, TdError *error)
{
    frame->amount = td_encounter_delayed_damage(frame->state, frame->encounter, frame->dice,
                                                frame->target, frame->amount, frame->damage_type, error);
    frame->spell_save->damage = frame->amount;
    return frame->amount >= 0;
}

/* Start after counterspell. The NPC control uses 4d12. The original
   2d12 control and its receipts stay unchanged. */
static bool resume_spray(sqlite3 *db, Trial *trial, int *remaining, char **detail, TdError *error)
{
    const TdRuleProgram *rule = td_rule_find(TD_RULE_SAVE_SPELL, "poison-spray");
    if (!rule || rule->step_count != 4 || rule->roll_timing != TD_RULE_ROLL_AFTER_SAVES
        || rule->steps[0].op != TD_RULE_CHECK_COUNTERSPELL
        || rule->steps[1].op != TD_RULE_SAVING_THROW || rule->steps[1].guard != TD_RULE_IF_ALWAYS
        || rule->steps[2].op != TD_RULE_ROLL_POOL || rule->steps[2].guard != TD_RULE_IF_FAILED_SAVE
        || rule->steps[3].op != TD_RULE_DAMAGE || rule->steps[3].guard != TD_RULE_IF_FAILED_SAVE)
        return td_fail(error, "Unexpected Poison Spray rule.");

    const TdSaveRoll *roll = &trial->roll;
    const char *id = roll->offer.roller.id;
    int hp;
    if (!victim_hp(db, id, &hp, error)) return false;

    /* The fixture owns concentration in live. Leave it off the transient
       player so the synchronous damage callback cannot roll it as well. */
    TdPlayState player = {.hp = hp, .max_hp = 40, .seconds = roll->seconds};
    strcpy(player.actor.id, id);
    TdEncounter encounter = {.count = 2, .player_state = &player};
    encounter.fighters[0].active = encounter.fighters[1].active = true;
    strcpy(encounter.fighters[1].npc.id, "mage");
    trial->dice.direct_save = (TdDirectSave){.spell = rule->id, .dc = roll->dc, .hit_count = 1,
                                             .save_ability = "con", .damage_type = "poison"};
    int target = 0;
    TdRuleFrame frame = {.state = &player, .encounter = &encounter, .dice = &trial->dice,
        .source = 1, .save_targets = &target, .count = trial->mode == SPRAY_BLESS ? 4 : 2, .sides = 12,
        .damage_type = TD_POISON, .damage_name = "poison", .rule_context = roll,
        .roll_save = completed_save, .damage = apply_damage};
    if (!td_rule_execute_steps(rule, &frame, 1, rule->step_count, error)) return false;
    *remaining = player.hp;
    if (player.hp != hp) {
        sqlite3_stmt *q;
        if (!td_prepare(db, &q, "UPDATE victim SET hp=?1 WHERE id=?2", error)) return false;
        sqlite3_bind_int(q, 1, player.hp);
        td_bind_text(q, 2, id);
        bool ok = td_step_done(db, q, error) && sqlite3_changes(db) == 1;
        sqlite3_finalize(q);
        if (!ok) return false;
    }
    *detail = sqlite3_mprintf(",\"damage\":{\"rolled\":%d,\"hp_before\":%d,\"hp_after\":%d,\"events\":[%s]}",
                              frame.amount, hp, player.hp, trial->dice.rule_events);
    return *detail != NULL;
}

static bool remove_source(sqlite3 *db, const char *origin, TdError *error)
{
    sqlite3_stmt *q;
    if (!td_prepare(db, &q, "DELETE FROM live WHERE origin=?1", error)) return false;
    td_bind_text(q, 1, origin);
    bool ok = td_step_done(db, q, error) && sqlite3_changes(db) == 1;
    sqlite3_finalize(q);
    return ok || td_fail(error, "Failed to remove save source.");
}

static void append_answer(sqlite3_str *json, const Trial *trial, const char *id, const char *detail)
{
    const TdSaveRoll *roll = &trial->roll;
    sqlite3_str_appendf(json,
        "{\"id\":\"%s\",\"parent\":\"%s\",\"first\":%d,\"spent\":\"%s\",\"bonus\":%d,"
        "\"total\":%d,\"saved\":%s,\"dice\":\"%s\",\"events\":[%s]%s%s",
        id, roll->offer.command_id, (int)roll->offer.first_die, roll->spent.id, roll->bonus,
        roll->total, roll->saved ? "true" : "false", trial->log.dice, trial->dice.modifier_events,
        trial->mode == CONCENTRATION ? ",\"effect\":\"concentration\"" : "", detail ? detail : "");
}

static bool begin_concentration(sqlite3 *db, Trial *trial, const char *entry,
                                const TdModifierSource *sources, size_t count, sqlite3_str *json, TdError *error)
{
    int damage = trial->dice.direct_save.hits[0].damage;
    TdRollModifiers modifiers = {
        .query = {trial->roll.offer.roller, TD_ROLL_SAVE, true, trial->roll.seconds},
        .sources = sources, .count = count,
    };
    /* Keep the absolute cursor, but store each roll's trace with its own
       result. Never repeat the damage event in the second answer. */
    trial->log.dice[0] = trial->dice.modifier_events[0] = 0;
    TdSaveRoll next = {0};
    if (!td_begin_save(&trial->dice, &modifiers, 4, concentration_dc(damage),
                       TD_NORMAL, &next, error)) return false;
    if (!self_bless(&next.offer)) return td_fail(error, "Expected self Bless.");
    trial->roll = next;
    trial->mode = CONCENTRATION;
    sqlite3_str_appendall(json, ",\"concentration\":");
    if (next.phase == TD_SAVE_PENDING) {
        if (!freeze(db, trial, entry, error)) return false;
        char *offer = offer_receipt(trial);
        if (!offer) return false;
        sqlite3_str_appendall(json, offer);
        sqlite3_free(offer);
    } else {
        if (!next.saved && !remove_source(db, next.offer.modifiers.dice[0].origin.id, error)) return false;
        append_answer(json, trial, entry, NULL);
        sqlite3_str_appendall(json, "}");
    }
    return true;
}

static bool answer_roll(sqlite3 *db, Trial *trial, char **args, int length, char **receipt, TdError *error)
{
    if (trial->roll.phase == TD_SAVE_NEW && !restore_roll(db, trial, error)) return false;
    if ((trial->mode == PLAIN || trial->mode == CONCENTRATION) && length != 6)
        return td_fail(error, "Unexpected damage faces.");
    TdModifierSource sources[TD_FIGHTERS_MAX];
    size_t count;
    if (!read_sources(db, false, sources, &count, error)) return false;
    bool spend = strcmp(args[4], "-") != 0;
    TdSaveResponse response = {.command_id = args[2], .responder.kind = TD_PLAYER_ACTOR,
        .choice = spend ? TD_SAVE_SPEND : TD_SAVE_DECLINE, .origin_id = spend ? args[4] : NULL};
    strcpy(response.responder.id, args[1]);
    int index = number(args[3]);
    if (index < 0 || (trial->mode == SPRAY_BLESS && index == 0 && strcmp(args[3], "0")))
        return td_fail(error, "Bad roll index.");
    response.first_die = (size_t)index;
    if (strcmp(args[5], "-")) {
        if (!spend) return td_fail(error, "Unexpected face.");
        trial->command.faces[trial->dice.next] = number(args[5]);
        trial->command.face_count++;
    }
    TdSaveRoll *roll = &trial->roll;
    if (trial->mode == SPRAY_BLESS || trial->mode == CONCENTRATION) {
        const TdModifierDie *bless = &roll->offer.modifiers.dice[0];
        bool present = false;
        for (size_t i = 0; i < count; ++i) {
            const TdModifierSource *s = &sources[i];
            if (s->group == TD_MODIFIER_BLESS && !strcmp(s->origin.id, bless->origin.id)
                && s->caster.kind == TD_PLAYER_ACTOR && !strcmp(s->caster.id, roll->offer.roller.id)
                && !strcmp(s->recipients[0].id, roll->offer.roller.id)
                && s->applied_at == bless->applied_at && s->expires == bless->expires) present = true;
        }
        if (!present) return td_fail(error, "Concentration source changed.");
    }
    if (!td_answer_save(&trial->dice, roll, &response, sources, &count, roll->seconds, error)) return false;
    if (roll->spent.id[0] && !remove_source(db, roll->spent.id, error)) return false;
    if (!td_execute(db, "DELETE FROM pending; DELETE FROM frozen", error)) return false;
    char *detail = NULL;
    int remaining = 0;
    if (trial->mode == SPRAY || trial->mode == SPRAY_BLESS) {
        /* Damage faces are never available to satisfy a missing optional die. */
        for (int i = 6; i < length; ++i) trial->command.faces[trial->command.face_count++] = number(args[i]);
        if (!resume_spray(db, trial, &remaining, &detail, error)) return false;
    }
    sqlite3_str *json = sqlite3_str_new(NULL);
    append_answer(json, trial, args[0], detail);
    sqlite3_free(detail);
    bool ok = true;
    if (!roll->saved && trial->mode == SPRAY_BLESS && remaining > 0)
        ok = begin_concentration(db, trial, args[0], sources, count, json, error);
    else if (!roll->saved && (trial->mode == CONCENTRATION || trial->mode == SPRAY_BLESS))
        ok = remove_source(db, roll->offer.modifiers.dice[0].origin.id, error);
    sqlite3_str_appendall(json, "}");
    *receipt = sqlite3_str_finish(json);
    if (!ok || !*receipt) return false;
    return trial->dice.next == trial->command.face_count || td_fail(error, "Unused damage faces.");
}

static bool submit(sqlite3 *db, Trial *trial, char **args, int length, bool publish, TdError *error)
{
    /* IDs cannot contain spaces, so this key includes the complete input,
       including the responder, cast, and every supplied face. */
    /* The first six arguments cover all IDs. Only faces follow. */
    char payload[6 * (TD_MAX_ACTOR_ID + 1) + 6 * 3] = "";
    if (length < 4 || length > 12) return td_fail(error, "Invalid fixture request.");
    for (int i = 0; i < length; ++i) {
        if (!td_valid_id(args[i]) || (i >= 6 && strlen(args[i]) > 2))
            return td_fail(error, "Invalid fixture argument.");
        if (i) strcat(payload, " ");
        strcat(payload, args[i]);
    }
    if (!td_execute(db, "BEGIN IMMEDIATE", error)) return false;
    sqlite3_stmt *q = NULL;
    char *receipt = NULL;
    bool ok = td_prepare(db, &q, "SELECT payload,receipt FROM journal WHERE id=?1", error);
    bool replay = false;
    if (ok) {
        td_bind_text(q, 1, args[0]);
        int rc = sqlite3_step(q);
        replay = rc == SQLITE_ROW;
        if (replay) {
            ok = !strcmp(td_column_text(q, 0), payload) || td_fail(error, "Changed request under existing ID.");
            if (ok) receipt = sqlite3_mprintf("%s", td_column_text(q, 1));
        } else ok = rc == SQLITE_DONE;
        sqlite3_finalize(q);
    }
    if (ok && !replay) {
        if (length <= 5) {
            if (length == 4) trial->mode = PLAIN;
            else if (!strcmp(args[4], "poison-spray")) trial->mode = SPRAY;
            else if (!strcmp(args[4], "poison-spray-bless")) trial->mode = SPRAY_BLESS;
            else ok = td_fail(error, "Unknown fixture effect.");
            if (ok) ok = open_roll(db, trial, args, &receipt, error);
        } else ok = answer_roll(db, trial, args, length, &receipt, error);
        if (ok && receipt) {
            ok = td_prepare(db, &q, "INSERT INTO journal VALUES(?1,?2,?3)", error);
            if (ok) {
                td_bind_text(q, 1, args[0]);
                td_bind_text(q, 2, payload);
                td_bind_text(q, 3, receipt);
                ok = td_step_done(db, q, error);
                sqlite3_finalize(q);
            }
        }
    }
    ok = td_close_transaction(db, ok && receipt, error);
    if (ok && publish) puts(receipt);
    sqlite3_free(receipt);
    return ok;
}

int main(int argc, char **argv)
{
    /* Pass requests together for the uninterrupted control, or one per
       process to destroy every pointer between decisions. In :series
       mode a standalone ':' separates requests, each with its own commit. */
    int length = argc - 2;
    if (length < 4) return 2;
    bool series = !strcmp(argv[2], ":series");
    if (series && !strcmp(argv[argc - 1], ":")) return 2;
    if (!series && (length == 9 || length > 13)) return 2;
    /* Original paired requests print both receipts. Paired spray controls
       print the final JSON object alone for comparison with a fresh process. */
    int first = length == 10 ? 4 : length > 10 ? 5 : length;
    sqlite3 *db = NULL;
    TdError error = {0};
    Trial trial = {0};
    trial.dice.command = &trial.command;
    trial.dice.result = &trial.log;
    bool ok = sqlite3_open_v2(argv[1], &db, SQLITE_OPEN_READWRITE, NULL) == SQLITE_OK
        && td_execute(db, "PRAGMA foreign_keys=ON", &error);
    if (series) {
        for (int start = 3; ok && start < argc;) {
            int end = start;
            while (end < argc && strcmp(argv[end], ":")) ++end;
            ok = submit(db, &trial, argv + start, end - start, end == argc, &error);
            start = end + 1;
        }
    } else {
        if (ok) ok = submit(db, &trial, argv + 2, first, length <= 10, &error);
        if (ok && length > first) ok = submit(db, &trial, argv + 2 + first, length - first, true, &error);
    }
    if (!ok) fprintf(stderr, "%s\n", error.message);
    return sqlite3_close(db) == SQLITE_OK && ok ? 0 : 1;
}
