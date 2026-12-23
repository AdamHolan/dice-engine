#include "game_internal.h"

#include <stdio.h>
#include <string.h>

enum {
    FESTIVAL_DAY = 86400,
    SHIFT_START = FESTIVAL_DAY + 5 * 3600 + 30 * 60,
    SHIFT_CUTOFF = FESTIVAL_DAY + 5 * 3600 + 45 * 60,
    LOAD_SECONDS = 600,
    CART_LEAVES = FESTIVAL_DAY + 6 * 3600,
    ROAD_DEPARTURE = CART_LEAVES + 20 * 60,
};
enum { CREW_CUTOFF, FINISH_LOADING, LEAVE_YARD, LEAVE_ROAD, CART_FINISHED, CART_HELD_YARD, CART_HELD_ROAD };

static const char job_id[] = "festival-cart";
static const char teamster[] = "willowbank-festival-len";
static const char loader[] = "willowbank-festival-tess";

typedef struct {
    int phase, worker, due;
    char origin[TD_LOCATION_ID_SIZE], road[TD_LOCATION_ID_SIZE], gate[TD_LOCATION_ID_SIZE];
} FestivalCart;

bool td_festival_migrate(sqlite3 *db, TdError *error)
{
    const char *sql =
        "CREATE TABLE festival_cart ("
        " id INTEGER PRIMARY KEY CHECK(id=1),"
        " origin TEXT NOT NULL REFERENCES world_record(id), road TEXT NOT NULL REFERENCES world_record(id),"
        " gate TEXT NOT NULL REFERENCES world_record(id),"
        " phase INTEGER NOT NULL CHECK(phase BETWEEN 0 AND 6),"
        " worker INTEGER NOT NULL CHECK(worker BETWEEN 0 AND 4), due INTEGER NOT NULL);"
        "INSERT INTO world_record(id,kind,title,gm_only,body)"
        " SELECT 'location/native/treedale-south-gate','location','Treedale South Gate',0,"
        " json_object('name','Treedale South Gate','layoutDescription',"
        " 'The South Road ends at a timber toll gate. Grain carts queue beside a booth for festival deliveries."
        " The crown of the Great Oak rises above the roofs beyond the gate.', 'connections',json_array('South Road'))"
        " WHERE (SELECT json_type(document,'$.treedaleStart') IS NULL FROM workshop)"
        " AND EXISTS (SELECT 1 FROM world_record WHERE kind='npc' AND title='Len Alder')"
        " AND EXISTS (SELECT 1 FROM world_record WHERE kind='location' AND title='South Road')"
        " AND NOT EXISTS (SELECT 1 FROM world_record WHERE kind='location' AND title='Treedale South Gate');"
        "UPDATE world_record SET body=json_insert(body,'$.connections[#]','Treedale South Gate')"
        " WHERE kind='location' AND title='South Road'"
        " AND EXISTS (SELECT 1 FROM world_record WHERE id='location/native/treedale-south-gate')"
        " AND NOT EXISTS (SELECT 1 FROM json_each(body,'$.connections') WHERE value='Treedale South Gate');";
    if (!td_execute(db, sql, error)) return false;
    sqlite3_stmt *statement = NULL;
    const char *seed =
        "INSERT INTO festival_cart(id,origin,road,gate,phase,worker,due)"
        " SELECT 1,o.id,r.id,g.id,?1,?2,?3 FROM world_record o,world_record r,world_record g"
        " WHERE o.kind='location' AND o.title='Willowbank' AND r.kind='location' AND r.title='South Road'"
        " AND g.id='location/native/treedale-south-gate'"
        " AND NOT EXISTS (SELECT 1 FROM npc_combatant WHERE id IN (?4,?5))"
        " AND NOT EXISTS (SELECT 1 FROM delivery_job WHERE id=?6) LIMIT 1";
    if (!td_prepare(db, &statement, seed, error)) return false;
    sqlite3_bind_int(statement, 1, CREW_CUTOFF);
    sqlite3_bind_int(statement, 2, CART_OPEN);
    sqlite3_bind_int(statement, 3, SHIFT_CUTOFF);
    td_bind_text(statement, 4, teamster);
    td_bind_text(statement, 5, loader);
    td_bind_text(statement, 6, job_id);
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    if (!ok) return false;
    const char *add_crew =
        "INSERT INTO npc_combatant"
        " (id,name,location_id,hp,max_hp,base_ac,dexterity,attack,damage_sides,damage_bonus,"
        " slots_one,slots_three,armor_until,caster,rat,goal)"
        " SELECT ?1,'Len Alder',origin,4,4,10,0,2,4,0,0,0,0,0,0,0 FROM festival_cart"
        " UNION ALL SELECT ?2,'Tess Rook',origin,4,4,10,0,2,4,0,0,0,0,0,0,0 FROM festival_cart";
    if (!td_prepare(db, &statement, add_crew, error)) return false;
    td_bind_text(statement, 1, teamster);
    td_bind_text(statement, 2, loader);
    ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    return ok && td_game_advance_saved_clock(db, error) && td_execute(db, "PRAGMA user_version=10", error);
}

static bool load_cart(sqlite3 *db, FestivalCart *cart, TdError *error)
{
    *cart = (FestivalCart){.due = -1};
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, "SELECT phase,worker,due,origin,road,gate FROM festival_cart WHERE id=1",
                    error)) return false;
    int status = sqlite3_step(statement);
    if (status == SQLITE_ROW) {
        cart->phase = sqlite3_column_int(statement, 0);
        cart->worker = sqlite3_column_int(statement, 1);
        cart->due = sqlite3_column_int(statement, 2);
        snprintf(cart->origin, sizeof cart->origin, "%s", td_column_text(statement, 3));
        snprintf(cart->road, sizeof cart->road, "%s", td_column_text(statement, 4));
        snprintf(cart->gate, sizeof cart->gate, "%s", td_column_text(statement, 5));
    }
    bool ok = status == SQLITE_ROW || status == SQLITE_DONE
        || td_fail(error, "Could not read the festival cart: %s", sqlite3_errmsg(db));
    sqlite3_finalize(statement);
    return ok;
}

static bool save_cart(sqlite3 *db, const FestivalCart *cart, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, "UPDATE festival_cart SET phase=?1,worker=?2,due=?3 WHERE id=1", error)) {
        return false;
    }
    sqlite3_bind_int(statement, 1, cart->phase);
    sqlite3_bind_int(statement, 2, cart->worker);
    sqlite3_bind_int(statement, 3, cart->due);
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    return ok;
}

static bool available(sqlite3 *db, const char *id, const char *location, bool *present, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT 1 FROM npc_combatant WHERE id=?1 AND location_id=?2 AND hp>0"
        " AND NOT EXISTS (SELECT 1 FROM travel_party WHERE npc_id=?1)"
        " AND NOT EXISTS (SELECT 1 FROM npc_journey WHERE npc_id=?1)"
        " AND NOT EXISTS (SELECT 1 FROM encounter_fighter WHERE npc_id=?1 AND active=1)";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, id);
    td_bind_text(statement, 2, location);
    int status = sqlite3_step(statement);
    *present = status == SQLITE_ROW;
    bool ok = status == SQLITE_ROW || status == SQLITE_DONE
        || td_fail(error, "Could not check the cart crew: %s", sqlite3_errmsg(db));
    sqlite3_finalize(statement);
    return ok;
}

static bool pay_loader(sqlite3 *db, TdError *error)
{
    return td_npc_coins(db, loader, TD_CART_WAGE_CP, "", error);
}

static bool send_crew(sqlite3 *db, const char *id, const char *from, const char *to, int seconds, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql = "INSERT INTO npc_journey(npc_id,origin,destination,departure,arrival,travelling,opening)"
                      " VALUES(?1,?2,?3,?4,?5,1,'')";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, id);
    td_bind_text(statement, 2, from);
    td_bind_text(statement, 3, to);
    sqlite3_bind_int(statement, 4, seconds);
    sqlite3_bind_int(statement, 5, seconds + TD_TRAVEL_SECONDS);
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    return ok;
}

bool td_festival_tick(sqlite3 *db, int seconds, TdError *error)
{
    FestivalCart cart;
    if (!load_cart(db, &cart, error)) return false;
    if (cart.due < 0 || cart.due > seconds) return true;
    bool leave_yard = cart.phase == LEAVE_YARD;
    const char *at = cart.phase == LEAVE_ROAD ? cart.road : cart.origin;
    bool len, tess;
    if (!available(db, teamster, at, &len, error) || !available(db, loader, at, &tess, error)) return false;
    switch (cart.phase) {
        case CREW_CUTOFF:
            if (cart.worker != CART_PLAYER) cart.worker = len && tess ? CART_RIVAL : CART_LEN;
            cart.phase = FINISH_LOADING;
            cart.due = SHIFT_CUTOFF + LOAD_SECONDS;
            break;
        case FINISH_LOADING:
            if (cart.worker == CART_RIVAL) {
                if (!len || !tess) cart.worker = CART_LEN;
                else if (!pay_loader(db, error)) return false;
            }
            cart.phase = LEAVE_YARD;
            cart.due = CART_LEAVES;
            break;
        case LEAVE_YARD:
        case LEAVE_ROAD: {
            const char *to = leave_yard ? cart.road : cart.gate;
            if (len && !send_crew(db, teamster, at, to, cart.due, error)) return false;
            if (len && tess && cart.worker == CART_RIVAL && !send_crew(db, loader, at, to, cart.due, error)) {
                return false;
            }
            cart.phase = !len ? (leave_yard ? CART_HELD_YARD : CART_HELD_ROAD)
                : leave_yard ? LEAVE_ROAD : CART_FINISHED;
            cart.due = cart.phase == LEAVE_ROAD ? ROAD_DEPARTURE : -1;
            break;
        }
        default: return td_fail(error, "Invalid festival cart schedule.");
    }
    return save_cart(db, &cart, error);
}

bool td_festival_job_id(const char *id)
{
    return !strcmp(id, job_id);
}

bool td_festival_has_job(sqlite3 *db, bool *present, TdError *error)
{
    FestivalCart cart;
    if (!load_cart(db, &cart, error)) return false;
    *present = cart.origin[0] != '\0';
    return true;
}

bool td_festival_action(sqlite3 *db, TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    FestivalCart cart;
    if (!load_cart(db, &cart, error)) return false;
    if (!cart.origin[0]) return td_fail(error, "Len's cart job is unavailable in this campaign.");
    if (strcmp(state->location_id, cart.origin)) return td_fail(error, "Meet Len at the Willowbank notice board.");
    bool len;
    if (!available(db, teamster, cart.origin, &len, error)) return false;
    if (!len || cart.phase != CREW_CUTOFF || state->seconds >= SHIFT_CUTOFF) {
        return td_fail(error, "The cart loading shift is closed.");
    }
    char *message = dice->result->message;
    size_t size = sizeof dice->result->message;
    if (!strcmp(dice->command->action, "take-job")) {
        if (cart.worker != CART_OPEN) return td_fail(error, "The cart loading shift is already assigned.");
        cart.worker = CART_BOOKED;
        snprintf(message, size, "Len books you for 3 sp. Report to Willowbank from 05:30 and before 05:45 on Day 2. Use load-cart to work the shift.");
    } else if (!strcmp(dice->command->action, "decline-job")) {
        if (cart.worker != CART_OPEN && cart.worker != CART_BOOKED) {
            return td_fail(error, "The loading shift is already complete.");
        }
        bool tess;
        if (!available(db, loader, cart.origin, &tess, error)) return false;
        cart.worker = tess ? CART_RIVAL : CART_LEN;
        snprintf(message, size, "%s", tess ? "Len asks Tess Rook to take the shift."
                 : "Len will load the cart himself.");
    } else {
        if (cart.worker != CART_BOOKED) return td_fail(error, "Book the shift first with take-job festival-cart.");
        if (state->seconds < SHIFT_START) return td_fail(error, "Loading begins at 05:30 on Day 2.");
        if (!td_player_coins(state, TD_CART_WAGE_CP, "", error)) return false;
        cart.worker = CART_PLAYER;
        state->seconds += LOAD_SECONDS;
        snprintf(message, size, "You stack and lash the grain sacks. Ten minutes later Len pays you 3 sp. The cart leaves for South Road at 06:00.");
    }
    return save_cart(db, &cart, error);
}

bool td_festival_list(sqlite3 *db, TdJobVisitor visit, void *context, TdError *error)
{
    FestivalCart cart;
    if (!load_cart(db, &cart, error)) return false;
    if (!cart.origin[0]) return true;
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, "SELECT 1 FROM play_state WHERE location_id=?1", error)) return false;
    td_bind_text(statement, 1, cart.origin);
    int status = sqlite3_step(statement);
    sqlite3_finalize(statement);
    if (status == SQLITE_DONE) return true;
    if (status != SQLITE_ROW) return td_fail(error, "Could not check where to show the cart job.");
    static const char *const standings[] = {"open", "booked", "paid", "claimed by Tess", "handled by Len"};
    TdJobView job = {.id = job_id, .title = "Load the festival cart", .issuer = "Len Alder",
                     .status = standings[cart.worker], .reward_copper = TD_CART_WAGE_CP,
                     .instructions = "Load in Willowbank on Day 2 from 05:30, before 05:45."};
    visit(context, &job);
    return true;
}

bool td_festival_scene(sqlite3 *db, const TdPlayState *state, TdGameView *view, TdError *error)
{
    FestivalCart cart;
    if (!load_cart(db, &cart, error)) return false;
    const char *detail = "";
    if (cart.origin[0] && !strcmp(state->location_id, cart.origin)) {
        if (cart.phase < LEAVE_ROAD && state->seconds < CART_LEAVES) {
            detail = cart.worker == CART_PLAYER ? "Len's loaded wagon waits for dawn."
                : cart.worker == CART_RIVAL ? "Tess Rook has the loading shift at Len's wagon."
                : cart.worker == CART_LEN ? "Len has taken on his own loading."
                : "Len Alder has posted a dawn loading shift. Type jobs to see the terms.";
        } else if (cart.phase == CART_HELD_YARD) {
            detail = "Len's wagon missed its dawn departure.";
        } else {
            detail = "Fresh wheel tracks lead from Len's loading yard toward South Road.";
        }
    } else if (cart.road[0] && !strcmp(state->location_id, cart.road)) {
        if (cart.phase == LEAVE_ROAD && state->seconds >= CART_LEAVES + TD_TRAVEL_SECONDS) {
            detail = "Len's grain wagon is stopped here. The crew is checking the lashings before the gate.";
        } else if (cart.phase == CART_HELD_ROAD) {
            detail = "Len's grain wagon is still pulled up beside the road.";
        } else if (cart.phase == CART_FINISHED) {
            detail = "Len's wagon has gone ahead toward the south gate.";
        }
    } else if (cart.gate[0] && !strcmp(state->location_id, cart.gate)
               && cart.phase == CART_FINISHED && state->seconds >= ROAD_DEPARTURE + TD_TRAVEL_SECONDS) {
        detail = "Len's grain wagon stands in the festival delivery queue.";
    }
    if (detail[0]) {
        size_t used = strlen(view->description);
        snprintf(view->description + used, sizeof view->description - used, " %s", detail);
    }
    return true;
}

bool td_wait_until(TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    const char *time = dice->command->target;
    int hours, minutes;
    char trailing;
    if (strlen(time) != 5 || time[2] != ':' || strspn(time, "0123456789") != 2
        || strspn(time + 3, "0123456789") != 2
        || sscanf(time, "%2d:%2d%c", &hours, &minutes, &trailing) != 2
        || hours > 23 || minutes > 59) return td_fail(error, "Use wait-until HH:MM on the 24-hour clock.");
    int elapsed = hours * 3600 + minutes * 60 - state->seconds % 86400;
    if (elapsed < 0) elapsed += 86400;
    if (state->seconds > INT32_MAX - elapsed) return td_fail(error, "The playtest clock reached its limit.");
    state->seconds += elapsed;
    snprintf(dice->result->message, sizeof dice->result->message,
             "You wait until Day %d, %02d:%02d.", state->seconds / 86400 + 1, hours, minutes);
    return true;
}
