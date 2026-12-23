/* Economy behavior adapted from Open Game Master currency.ts and purchase-math.ts.
   Copyright (c) 2026 Kaleb Lutterman. See ../OGM-LICENSE. */
#include "game_internal.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

enum { MAX_UNPRICED_CP = 10000000 };
enum { GEM = 1, ART_OBJECT, TRADE_GOOD };

bool td_economy_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "ALTER TABLE inventory ADD catalog_name TEXT NOT NULL DEFAULT '';"
        "ALTER TABLE inventory ADD worth INTEGER NOT NULL DEFAULT 0 CHECK(worth BETWEEN 0 AND 2147483647);"
        "ALTER TABLE inventory ADD treasure INTEGER NOT NULL DEFAULT 0 CHECK(treasure BETWEEN 0 AND 3);"
        "ALTER TABLE market_vendor ADD markup INTEGER NOT NULL DEFAULT 100 CHECK(markup BETWEEN 80 AND 200);"
        "ALTER TABLE market_vendor ADD size INTEGER NOT NULL DEFAULT 3 CHECK(size BETWEEN 0 AND 3);"
        "CREATE TABLE market_haggle (vendor TEXT NOT NULL REFERENCES market_vendor(npc_id),"
        " actor_id TEXT NOT NULL REFERENCES actor(id), steps INTEGER NOT NULL CHECK(steps BETWEEN -1 AND 2),"
        " skill TEXT NOT NULL CHECK(skill IN ('persuasion','intimidation','deception')),"
        " PRIMARY KEY(vendor,actor_id));"
        "CREATE UNIQUE INDEX one_deception_per_shop ON market_haggle(vendor) WHERE skill='deception';"
        "PRAGMA user_version=12;", error);
}

static bool digits(char c) { return c >= '0' && c <= '9'; }

static size_t group_mark(const char *text)
{
    if (*text && strchr("., '", *text)) return 1;
    if (!strncmp(text, "\u00a0", 2)) return 2;
    if (!strncmp(text, "\u202f", 3) || !strncmp(text, "\u2019", 3)) return 3;
    return 0;
}

static bool coin_number(const char **text, bool pack, long double *amount)
{
    const char *p = *text;
    if (!digits(*p)) return false;
    long double value = 0;
    int group = 0;
    const char *separator = NULL;
    size_t separator_len = 0;
    for (;;) {
        if (digits(*p)) {
            value = value * 10 + (*p - '0');
            if (value > INT32_MAX) return false;
            ++group;
            ++p;
            continue;
        }
        size_t length = pack ? (*p == ',' ? 1 : 0) : group_mark(p);
        if (!length || !digits(p[length])) break;
        if (!pack && (separator ? group != 3 || length != separator_len || memcmp(separator, p, length) != 0
                                 : group > 3)) return false;
        separator = p;
        separator_len = length;
        group = 0;
        p += length;
    }
    if (!pack && separator && group != 3) return false;
    if (pack && *p == '.') {
        long double place = 0.1L;
        while (digits(*++p)) {
            value += (*p - '0') * place;
            place /= 10;
        }
    }
    *text = p;
    *amount = value;
    return true;
}

bool td_parse_coins(const char *text, bool pack, int *copper)
{
    static const char *const codes[] = {"cp", "sp", "ep", "gp", "pp"};
    static const int values[] = {1, 10, 50, 100, 1000};
    const char *pos = text;
    long double total = 0;
    bool found = false;
    for (;;) {
        while (isspace((unsigned char)*pos)) ++pos;
        if (!*pos) break;
        long double amount;
        if (!coin_number(&pos, pack, &amount)) return false;
        while (isspace((unsigned char)*pos)) ++pos;
        int unit = 100;
        if (isalpha((unsigned char)*pos)) {
            size_t match = 0;
            while (match < sizeof values / sizeof values[0] && strncasecmp(pos, codes[match], 2)) ++match;
            if (match == sizeof values / sizeof values[0]) return false;
            unit = values[match];
            pos += 2;
        }
        total += amount * unit;
        if (total >= (long double)INT32_MAX + 0.5L) return false;
        found = true;
    }
    if (found) *copper = (int)(total + 0.5L);
    return found;
}

int td_sale_price(int list, bool full)
{
    return full ? list : list >= 2 ? list / 2 : 1;
}

int td_shop_markup(int percent, int steps)
{
    static const int ladder[] = {80, 90, 100, 110, 125, 150, 200};
    enum { TOP = sizeof ladder / sizeof ladder[0] - 1 };
    if (percent < ladder[0]) percent = ladder[0];
    if (percent > ladder[TOP]) percent = ladder[TOP];
    if (!steps) return percent;
    int rung = 0;
    for (int i = 1; i <= TOP; ++i) {
        int distance = percent > ladder[i] ? percent - ladder[i] : ladder[i] - percent;
        int best = percent > ladder[rung] ? percent - ladder[rung] : ladder[rung] - percent;
        if (distance < best) rung = i;
    }
    int moved = rung + steps;
    return ladder[moved < 0 ? 0 : moved > TOP ? TOP : moved];
}

int td_shop_asking_price(int list, int percent)
{
    int price = (list * percent + 50) / 100;
    return price > 0 ? price : 1;
}

bool td_player_coins(TdPlayState *state, int change, const char *short_message, TdError *error)
{
    int64_t total = (int64_t)state->copper + change;
    if (total < 0) return td_fail(error, "%s", short_message);
    if (total > INT32_MAX) return td_fail(error, "Your purse cannot hold that amount.");
    state->copper = (int)total;
    return true;
}

bool td_npc_coins(sqlite3 *db, const char *id, int change, const char *short_message, TdError *error)
{
    const char *debit = "UPDATE npc_purse SET copper=copper+?2 WHERE npc_id=?1 AND copper>=-?2";
    const char *credit = "INSERT INTO npc_purse(npc_id,copper) VALUES(?1,?2)"
                         " ON CONFLICT(npc_id) DO UPDATE SET copper=copper+excluded.copper"
                         " WHERE copper<=9223372036854775807-excluded.copper";
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, change < 0 ? debit : credit, error)) return false;
    td_bind_text(statement, 1, id);
    sqlite3_bind_int(statement, 2, change);
    bool ok = td_step_done(db, statement, error) && (sqlite3_changes(db) == 1
        || td_fail(error, "%s", change < 0 ? short_message : "The NPC's purse cannot hold that amount."));
    sqlite3_finalize(statement);
    return ok;
}

static bool adjust_purse(TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    const char *request = dice->command->target;
    bool subtract = request[0] == '-';
    size_t sign = subtract || request[0] == '+' ? 1 : 0;
    if (!strncmp(request, "−", sizeof "−" - 1)) {
        subtract = true;
        sign = sizeof "−" - 1;
    }
    int copper;
    if (!sign || !td_parse_coins(request + sign, false, &copper)) {
        return td_fail(error, "Specify gain or spend with a signed amount, such as +3 gp 4 sp or -5 sp.");
    }
    int applied = subtract && copper > state->copper ? state->copper : copper;
    if (!td_player_coins(state, subtract ? -applied : applied, "", error)) return false;
    if (applied < copper) {
        snprintf(dice->result->message, sizeof dice->result->message,
                 "You spend %d cp. Your purse was %d cp short.", applied, copper - applied);
    } else {
        snprintf(dice->result->message, sizeof dice->result->message,
                 "You %s %d cp.", subtract ? "spend" : "receive", applied);
    }
    return true;
}

static bool item_fields(const char *target, char parts[][TD_MAX_NAME + 1], size_t limit, TdError *error)
{
    size_t count = 0;
    for (;;) {
        size_t length = strcspn(target, "|");
        bool more = target[length] != '\0';
        while (length && isspace((unsigned char)target[length - 1])) --length;
        size_t leading = strspn(target, " \t");
        if (leading > length) leading = length;
        memcpy(parts[count++], target + leading, length - leading);
        if (!more) return parts[0][0] || td_fail(error, "An item name or description is required.");
        if (count == limit) return td_fail(error, "Too many item fields.");
        target = strchr(target, '|') + 1;
    }
}

static bool parse_quantity(const char *text, int *quantity, TdError *error)
{
    *quantity = 1;
    if (!text[0]) return true;
    size_t length = strlen(text);
    if (length > 2 || strspn(text, "0123456789") != length
        || sscanf(text, "%2d", quantity) != 1 || *quantity < 1) return td_fail(error, "Quantity must be from 1 to 99.");
    return true;
}

static bool item_facts(TdInventoryItem *item, const char *worth, const char *tag, const char *catalog_name,
                       TdError *error)
{
    if (worth[0] && (!td_parse_coins(worth, false, &item->worth)
        || item->worth < 1 || item->worth > MAX_UNPRICED_CP)) {
        return td_fail(error, "Give a positive price using coin codes, up to 100000 gp.");
    }
    if (tag[0]) {
        item->treasure = !strcmp(tag, "gem") ? GEM : !strcmp(tag, "art_object") ? ART_OBJECT
            : !strcmp(tag, "trade_good") ? TRADE_GOOD : 0;
        if (!item->treasure) return td_fail(error, "Use gem, art_object, or trade_good for the treasure tag.");
    }
    snprintf(item->catalog_name, sizeof item->catalog_name, "%s", catalog_name);
    return true;
}

static bool parse_item(const char *target, TdInventoryItem *item, size_t fields, TdError *error)
{
    char parts[6][TD_MAX_NAME + 1] = {{0}};
    if (!item_fields(target, parts, fields, error)) return false;
    *item = (TdInventoryItem){0};
    snprintf(item->name, sizeof item->name, "%s", parts[0]);
    return parse_quantity(parts[1], &item->quantity, error)
        && item_facts(item, parts[2], parts[3], parts[4], error)
        && (!parts[5][0] || (item->weight_lb = td_parse_weight(parts[5], "lb")) > 0
            || td_fail(error, "Give a positive weight per item in pounds."));
}

static bool item_price(TdCampaign *campaign, const TdInventoryItem *item, int *catalog, int *list, bool *full,
                       TdError *error)
{
    bool magic;
    if (!campaign->catalog) return td_fail(error, "Set TREEDALE_PACK to the OGM content database to adjudicate trades.");
    const char *listed = item->catalog_name[0] ? item->catalog_name : item->name;
    TdAmmo ammo = td_ammo_read(item->name, item->catalog_name);
    if (ammo.kind && !ammo.bonus) {
        *catalog = *list = ammo.cost_copper;
        *full = false;
        return true;
    }
    if (!td_catalog_price(campaign->catalog, listed, catalog, &magic, error)) return false;
    *list = *catalog > 0 ? *catalog : item->worth;
    *full = item->treasure && !magic && (*catalog == 0 || item->treasure == TRADE_GOOD);
    return true;
}

static bool grant_mystery(sqlite3 *db, TdPlayDice *dice, TdError *error)
{
    char parts[3][TD_MAX_NAME + 1] = {{0}};
    if (!item_fields(dice->command->target, parts, 3, error)) return false;
    TdInventoryItem item = {.unidentified = true};
    snprintf(item.name, sizeof item.name, "%s", parts[0]);
    if (!parse_quantity(parts[1], &item.quantity, error)) return false;
    if (parts[2][0] && !(item.weight_lb = td_parse_weight(parts[2], "lb")))
        return td_fail(error, "Give a positive weight per item in pounds.");
    if (!td_inventory_add(db, &item, error)) return false;
    snprintf(dice->result->message, sizeof dice->result->message,
             "You receive %d x %s (unidentified).", item.quantity, item.name);
    return true;
}

static bool reveal_item(TdCampaign *campaign, TdPlayDice *dice, TdError *error)
{
    char parts[5][TD_MAX_NAME + 1] = {{0}};
    if (!item_fields(dice->command->target, parts, 5, error)) return false;
    TdInventoryItem item;
    if (!td_inventory_find_mystery(campaign->db, parts[0], &item, error)) return false;
    if (!item.id) return td_fail(error, "You do not carry an unidentified item with that description.");
    char description[TD_MAX_NAME + 1];
    snprintf(description, sizeof description, "%s", item.name);
    if (parts[1][0]) snprintf(item.name, sizeof item.name, "%s", parts[1]);
    if (!item_facts(&item, parts[2], parts[3], parts[4], error)) return false;
    int catalog, list;
    bool full;
    if (!item_price(campaign, &item, &catalog, &list, &full, error)) return false;
    if (catalog > 0 && item.worth) return td_fail(error, "The catalog sets its price. Omit the worth.");
    item.unidentified = false;
    if (!td_load_stamp(campaign->catalog, &item, error) || !td_inventory_reveal(campaign->db, &item, error)) return false;
    snprintf(dice->result->message, sizeof dice->result->message, "%s is identified as %s.",
             description, item.name);
    return true;
}

static bool appraise_item(TdCampaign *campaign, TdPlayDice *dice, TdError *error)
{
    TdInventoryItem item;
    if (!td_inventory_find(campaign->db, dice->command->target, &item, error)) return false;
    if (!item.id) return td_fail(error, "You are not carrying that item.");
    if (item.unidentified) return td_fail(error, "The item is unidentified. Its worth is still unknown.");
    TdAmmo ammo = td_ammo_read(item.name, item.catalog_name);
    if (ammo.kind && !ammo.bonus) {
        snprintf(dice->result->message, sizeof dice->result->message,
                 "%s lists for %d cp per %d rounds, with %d cp resale for that many.",
                 item.name, ammo.cost_copper, ammo.rounds_per_bundle, td_ammo_price(ammo, ammo.rounds_per_bundle, true));
        return true;
    }
    int catalog, list;
    bool full;
    if (!item_price(campaign, &item, &catalog, &list, &full, error)) return false;
    if (!list) snprintf(dice->result->message, sizeof dice->result->message, "%s has no known list price.", item.name);
    else snprintf(dice->result->message, sizeof dice->result->message,
                  "%s is worth %d cp, with an ordinary resale value of %d cp.", item.name, list, td_sale_price(list, full));
    return true;
}

static bool remove_item(sqlite3 *db, TdPlayDice *dice, TdError *error)
{
    TdInventoryItem request, item;
    if (!parse_item(dice->command->target, &request, 2, error)
        || !td_inventory_find(db, request.name, &item, error)) return false;
    if (!item.id) return td_fail(error, "You are not carrying that item.");
    int removed = request.quantity < item.quantity ? request.quantity : item.quantity;
    if (!td_inventory_take_row(db, &item, removed, error)) return false;
    /* Preserve evidence for later reconciliation. Removal alone does not
       establish that an item was left here or that it can be retrieved. */
    sqlite3_stmt *s = NULL;
    const char *sql = "SELECT json_object('item',?1,'quantity',?2,'scene',m.id,"
        " 'revision',m.revision,'area',m.current_area,'ordinary',?3,'packWeight',?4)"
        " FROM play_state p LEFT JOIN scene_map m ON m.location=p.location_id";
    if (!td_prepare(db, &s, sql, error)) return false;
    td_bind_text(s, 1, item.name);
    sqlite3_bind_int(s, 2, removed);
    sqlite3_bind_int(s, 3, !item.catalog_name[0] && !item.unidentified && !item.worth
                     && !item.treasure && !item.weight_lb);
    sqlite3_bind_double(s, 4, item.pack_weight_lb);
    bool ok = sqlite3_step(s) == SQLITE_ROW && sqlite3_column_text(s, 0)
        && (size_t)sqlite3_column_bytes(s, 0) < sizeof dice->removed_item;
    if (ok) strcpy(dice->removed_item, td_column_text(s, 0));
    sqlite3_finalize(s);
    if (!ok) return td_fail(error, "Cannot record the removed item.");
    snprintf(dice->result->message, sizeof dice->result->message, "You give up %d x %s.", removed, item.name);
    return true;
}

bool td_economy_action(TdCampaign *campaign, TdPlayState *state, TdPlayDice *dice, bool *handled,
                       TdError *error)
{
    const char *action = dice->command->action;
    *handled = true;
    if (!strcmp(action, "ammo-tracking")) return td_ammo_configure(campaign->db, dice, error);
    if (!strcmp(action, "coins")) return adjust_purse(state, dice, error);
    if (!strcmp(action, "grant-unidentified")) return grant_mystery(campaign->db, dice, error);
    if (!strcmp(action, "reveal-item")) return reveal_item(campaign, dice, error);
    if (!strcmp(action, "appraise")) return appraise_item(campaign, dice, error);
    if (!strcmp(action, "remove-item")) return remove_item(campaign->db, dice, error);
    bool grant = !strcmp(action, "grant-item");
    bool sell = !strcmp(action, "trade-sell");
    if (!grant && !sell && strcmp(action, "trade-buy")) {
        *handled = false;
        return true;
    }
    TdInventoryItem request;
    if (!parse_item(dice->command->target, &request, grant ? 6 : 3, error)) return false;
    TdInventoryItem item = request;
    if (sell) {
        int quantity = request.quantity;
        if (!td_ammo_normalize(&request, true, error)
            || !td_inventory_find(campaign->db, request.name, &item, error)) return false;
        /* Sales are by the round, including when addressed by an old bundle label. */
        request.quantity = quantity;
    }
    if (sell && item.quantity < request.quantity) return td_fail(error, "You do not have that quantity to sell.");
    if (item.unidentified) return td_fail(error, "Appraise the unidentified item before trading it.");
    int catalog, list;
    bool full;
    int offered = request.worth;
    if (!sell) item.worth = 0;
    if (!item_price(campaign, &item, &catalog, &list, &full, error)) return false;
    if (grant) {
        if (catalog > 0 && offered) return td_fail(error, "The catalog sets its price. Omit the worth.");
        item.worth = offered;
        if (!td_load_stamp(campaign->catalog, &item, error) || !td_inventory_add(campaign->db, &item, error)) return false;
        snprintf(dice->result->message, sizeof dice->result->message, "You receive %d x %s.", item.quantity, item.name);
        return true;
    }
    if (!list && !offered) return td_fail(error, "No list price is known. Supply the adjudicated price.");
    TdAmmo ammo = td_ammo_read(item.name, item.catalog_name);
    int units = request.quantity;
    if (!sell && ammo.named_count) units *= ammo.named_count;
    int total;
    if (ammo.kind && !ammo.bonus) {
        total = td_ammo_price(ammo, units, sell);
        if (!total) return td_fail(error, "The total price is too large.");
    } else {
        int unit = !list ? offered : sell ? td_sale_price(list, full) : list;
        if (unit > INT32_MAX / units) return td_fail(error, "The total price is too large.");
        total = unit * units;
    }
    if (!td_player_coins(state, sell ? total : -total, "You cannot afford that purchase.", error)) return false;
    if (!sell && !list) item.worth = offered;
    bool ok = sell ? td_inventory_take_row(campaign->db, &item, request.quantity, error)
                   : td_load_stamp(campaign->catalog, &item, error) && td_inventory_add(campaign->db, &item, error);
    if (!ok) return false;
    snprintf(dice->result->message, sizeof dice->result->message,
             "You %s %d x %s for %d cp.", sell ? "sell" : "buy", request.quantity, item.name, total);
    return true;
}
