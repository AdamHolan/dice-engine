/* Test adapter for a single player save. The driver owns a temporary SQLite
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
    sqlite3_str_appendall(json, "]}");
    return sqlite3_str_finish(json);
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
    /* An earlier die makes the pending save's starting index nonzero. */
    trial->command = (TdGameCommand){.id = args[0], .faces = {5, d20, blessing}, .face_count = 3};
    if (!td_play_die(&trial->dice, 6, error)
        || !td_begin_save(&trial->dice, &modifiers, 0, 13, TD_NORMAL, &trial->roll, error)) return false;
    if (trial->roll.phase != TD_SAVE_PENDING || trial->dice.next != trial->command.face_count)
        return td_fail(error, "Expected Bless and an optional save die.");
    if (!td_execute(db, "INSERT INTO frozen SELECT * FROM live", error)) return false;
    sqlite3_stmt *q;
    if (!td_prepare(db, &q, "INSERT INTO pending VALUES(1,?1,?2,?3)", error)) return false;
    td_bind_text(q, 1, args[0]);
    sqlite3_bind_int(q, 2, trial->roll.dc);
    sqlite3_bind_int(q, 3, trial->roll.seconds);
    bool ok = td_step_done(db, q, error);
    sqlite3_finalize(q);
    if (ok) *receipt = offer_receipt(trial);
    return ok;
}

/* Reload only recorded values. The manual face slots before next_die stay
   zero, so attempting to draw any part of the prefix again would fail. */
static bool restore_roll(sqlite3 *db, Trial *trial, TdError *error)
{
    TdSaveRoll *roll = &trial->roll;
    TdSaveOffer *o = &roll->offer;
    sqlite3_stmt *q;
    const char *sql =
        "SELECT p.id,p.dc,p.seconds,json_extract(receipt,'$.roller'),json_extract(receipt,'$.first'),"
        " json_extract(receipt,'$.next'),json_extract(receipt,'$.natural'),json_extract(receipt,'$.fixed'),"
        " json_extract(receipt,'$.subtotal'),json_extract(receipt,'$.dice'),"
        " json_extract(receipt,'$.events[0]'),json_extract(receipt,'$.events[0].face'),"
        " json_extract(receipt,'$.events[0].origin_cast_id'),receipt"
        " FROM pending p JOIN journal j ON j.id=p.id WHERE p.singleton=1"
        " AND json_extract(receipt,'$.events[0].spell')='bless'"
        " AND json_extract(receipt,'$.events[0].roller.kind')='player'"
        " AND json_extract(receipt,'$.events[0].roller.id')=json_extract(receipt,'$.roller')"
        " AND json_extract(receipt,'$.events[0].domain')='save'"
        " AND json_extract(receipt,'$.events[0].natural')=json_extract(receipt,'$.natural')"
        " AND json_extract(receipt,'$.events[0].die_index')=2"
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
        && integer(q, 4, &first) && first == 1 && integer(q, 5, &next) && next == first + 2
        && integer(q, 6, &o->natural) && o->natural >= 1 && o->natural <= 20
        && integer(q, 7, &o->fixed) && integer(q, 8, &o->subtotal)
        && copy_text(q, 9, trial->log.dice, sizeof trial->log.dice)
        && copy_text(q, 10, trial->dice.modifier_events, sizeof trial->dice.modifier_events)
        && integer(q, 11, &face) && face >= 1 && face <= 4
        && (int64_t)o->natural + o->fixed + face == o->subtotal
        && copy_text(q, 12, origin, sizeof origin)
        && read_sources(db, true, sources, &count, error);
    if (ok) {
        o->roller.kind = TD_PLAYER_ACTOR;
        o->first_die = first;
        o->automatic_faces[0] = face;
        trial->dice.next = roll->next_die = next;
        trial->command.id = o->command_id;
        trial->command.face_count = next;
        TdRollQuery query = {o->roller, TD_ROLL_SAVE, true, roll->seconds};
        char expected[64];
        snprintf(expected, sizeof expected, "d6:5 d20:%d d4:%d", o->natural, face);
        ok = !strcmp(expected, trial->log.dice)
            && td_roll_modifier_check(&query, sources, count, &o->modifiers, error)
            && o->modifiers.count == 1 && !strcmp(o->modifiers.dice[0].origin.id, origin)
            && o->modifiers.option_count > 0;
        char *rebuilt = ok ? offer_receipt(trial) : NULL;
        ok = rebuilt && !strcmp(rebuilt, td_column_text(q, 13));
        sqlite3_free(rebuilt);
    }
    sqlite3_finalize(q);
    if (!ok) return td_fail(error, "Missing or invalid pending save.");
    roll->phase = TD_SAVE_PENDING;
    return true;
}

static bool answer_roll(sqlite3 *db, Trial *trial, char **args, char **receipt, TdError *error)
{
    if (trial->roll.phase == TD_SAVE_NEW && !restore_roll(db, trial, error)) return false;
    TdModifierSource sources[TD_FIGHTERS_MAX];
    size_t count;
    if (!read_sources(db, false, sources, &count, error)) return false;
    bool spend = strcmp(args[4], "-") != 0;
    TdSaveResponse response = {.command_id = args[2], .responder.kind = TD_PLAYER_ACTOR,
        .choice = spend ? TD_SAVE_SPEND : TD_SAVE_DECLINE, .origin_id = spend ? args[4] : NULL};
    strcpy(response.responder.id, args[1]);
    int index = number(args[3]);
    if (index < 0) return td_fail(error, "Bad roll index.");
    response.first_die = (size_t)index;
    if (strcmp(args[5], "-")) {
        if (!spend) return td_fail(error, "Unexpected face.");
        trial->command.faces[trial->dice.next] = number(args[5]);
        trial->command.face_count++;
    }
    TdSaveRoll *roll = &trial->roll;
    if (!td_answer_save(&trial->dice, roll, &response, sources, &count, roll->seconds, error)) return false;
    if (roll->spent.id[0]) {
        sqlite3_stmt *q;
        if (!td_prepare(db, &q, "DELETE FROM live WHERE origin=?1", error)) return false;
        td_bind_text(q, 1, roll->spent.id);
        bool ok = td_step_done(db, q, error) && sqlite3_changes(db) == 1;
        sqlite3_finalize(q);
        if (!ok) return false;
    }
    if (!td_execute(db, "DELETE FROM pending; DELETE FROM frozen", error)) return false;
    *receipt = sqlite3_mprintf(
        "{\"id\":\"%s\",\"parent\":\"%s\",\"first\":%d,\"spent\":\"%s\",\"bonus\":%d,"
        "\"total\":%d,\"saved\":%s,\"dice\":\"%s\",\"events\":[%s]}",
        args[0], roll->offer.command_id, (int)roll->offer.first_die, roll->spent.id, roll->bonus,
        roll->total, roll->saved ? "true" : "false", trial->log.dice, trial->dice.modifier_events);
    return true;
}

static bool submit(sqlite3 *db, Trial *trial, char **args, int length, TdError *error)
{
    /* IDs cannot contain spaces, so this key includes the complete input,
       including the responder, cast, and every supplied face. */
    char payload[6 * (TD_MAX_ACTOR_ID + 1)] = "";
    for (int i = 0; i < length; ++i) {
        if (!td_valid_id(args[i])) return td_fail(error, "Invalid fixture argument.");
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
        ok = length == 4 ? open_roll(db, trial, args, &receipt, error)
                         : answer_roll(db, trial, args, &receipt, error);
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
    if (ok) puts(receipt);
    sqlite3_free(receipt);
    return ok;
}

int main(int argc, char **argv)
{
    /* Pass both requests at once for the uninterrupted control, or one
       request per process to destroy every pointer between decisions. */
    if (argc != 6 && argc != 8 && argc != 12) return 2;
    sqlite3 *db = NULL;
    TdError error = {0};
    Trial trial = {0};
    trial.dice.command = &trial.command;
    trial.dice.result = &trial.log;
    bool ok = sqlite3_open_v2(argv[1], &db, SQLITE_OPEN_READWRITE, NULL) == SQLITE_OK
        && td_execute(db, "PRAGMA foreign_keys=ON", &error)
        && submit(db, &trial, argv + 2, argc == 8 ? 6 : 4, &error);
    if (ok && argc == 12) ok = submit(db, &trial, argv + 6, 6, &error);
    if (!ok) fprintf(stderr, "%s\n", error.message);
    return sqlite3_close(db) == SQLITE_OK && ok ? 0 : 1;
}
