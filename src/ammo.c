/* Ammunition adapted from OGM ammo-bundles.ts, ammunition.ts, and ammo-tally.ts.
   Copyright (c) 2026 Kaleb Lutterman. See ../OGM-LICENSE. */
#include "game_internal.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

static const struct {
    const char *names[3];
    int count, copper;
} bundles[] = {
    [TD_ARROWS] = {{"Arrows", "Arrow"}, 20, 100},
    [TD_NEEDLES] = {{"Blowgun Needles", "Blowgun Needle", "Needles"}, 50, 100},
    [TD_BOLTS] = {{"Crossbow Bolts", "Crossbow Bolt", "Bolts"}, 20, 100},
    [TD_SLING_BULLETS] = {{"Sling Bullets", "Sling Bullet"}, 20, 4},
};

static int strip_count(char *name)
{
    size_t len = strlen(name);
    while (len && isspace((unsigned char)name[len - 1])) name[--len] = '\0';
    char *left = strrchr(name, '(');
    if (!left || !len || name[len - 1] != ')') return 0;
    size_t digits = strspn(left + 1, "0123456789");
    if (!digits || digits > 4 || left + digits + 1 != name + len - 1) return 0;
    int count = 0;
    if (sscanf(left + 1, "%4d", &count) != 1 || !count) return 0;
    while (left > name && isspace((unsigned char)left[-1])) --left;
    *left = '\0';
    return count;
}

static int strip_bonus(char *name)
{
    size_t len = strlen(name);
    if (len > 3 && name[0] == '+' && name[1] >= '1' && name[1] <= '3' && name[2] == ' ') {
        int bonus = name[1] - '0';
        memmove(name, name + 3, len - 2);
        return bonus;
    }
    if (len > 3 && name[len - 3] == ' ' && name[len - 2] == '+' && name[len - 1] >= '1' && name[len - 1] <= '3') {
        int bonus = name[len - 1] - '0';
        name[len - 3] = '\0';
        return bonus;
    }
    return 0;
}

static TdAmmo ammo_name(const char *name)
{
    char base[TD_MAX_NAME + 1];
    snprintf(base, sizeof base, "%s", name);
    int count = strip_count(base);
    int bonus = strip_bonus(base);
    for (size_t kind = TD_ARROWS; kind < sizeof bundles / sizeof bundles[0]; ++kind) {
        for (int i = 0; i < 3 && bundles[kind].names[i]; ++i) {
            if (!strcasecmp(base, bundles[kind].names[i])) {
                return (TdAmmo){(TdAmmoKind)kind, bundles[kind].count, bundles[kind].copper, count, bonus};
            }
        }
    }
    return (TdAmmo){.bonus = bonus};
}

TdAmmo td_ammo_read(const char *name, const char *catalog_name)
{
    TdAmmo named = ammo_name(name);
    TdAmmo listed = ammo_name(catalog_name);
    if (!listed.kind) return named;
    if (named.named_count) listed.named_count = named.named_count;
    if (named.bonus) listed.bonus = named.bonus;
    return listed;
}

bool td_ammo_normalize(TdInventoryItem *item, bool legacy, TdError *error)
{
    if (item->unidentified) return true;
    TdAmmo match = td_ammo_read(item->name, item->catalog_name);
    if (!match.kind || !match.named_count) return true;
    if (!legacy || item->quantity == 1) {
        if (item->quantity > INT32_MAX / match.named_count) return td_fail(error, "That ammunition quantity is too large.");
        item->quantity *= match.named_count;
    }
    strip_count(item->name);
    strip_count(item->catalog_name);
    if (!strcasecmp(item->name, item->catalog_name)) item->catalog_name[0] = '\0';
    return true;
}

int td_ammo_price(TdAmmo ammo, int rounds, bool sell)
{
    int64_t value = (int64_t)rounds * ammo.cost_copper;
    int64_t price = sell ? value / (2 * ammo.rounds_per_bundle)
                         : (value + ammo.rounds_per_bundle - 1) / ammo.rounds_per_bundle;
    return price > INT32_MAX ? 0 : price ? (int)price : 1;
}

static bool migrate_bundles(sqlite3 *db, TdError *error)
{
    sqlite3_int64 after = 0;
    for (;;) {
        sqlite3_stmt *statement = NULL;
        const char *next =
            "SELECT " TD_INVENTORY_COLUMNS " FROM inventory"
            " WHERE id>?1 AND unidentified=0 AND (name LIKE '%)' OR catalog_name LIKE '%)') ORDER BY id LIMIT 1";
        if (!td_prepare(db, &statement, next, error)) return false;
        sqlite3_bind_int64(statement, 1, after);
        int row = sqlite3_step(statement);
        TdInventoryItem item;
        if (row == SQLITE_ROW) td_inventory_read_row(statement, &item);
        sqlite3_finalize(statement);
        if (row == SQLITE_DONE) return true;
        if (row != SQLITE_ROW) return td_fail(error, "Could not read old ammunition.");
        after = item.id;
        if (!td_ammo_read(item.name, item.catalog_name).named_count) continue;
        if (!td_ammo_normalize(&item, true, error)) return false;
        if (!td_prepare(db, &statement, "UPDATE inventory SET name=?2,catalog_name=?3,quantity=?4 WHERE id=?1",
                        error)) return false;
        sqlite3_bind_int64(statement, 1, item.id);
        td_bind_text(statement, 2, item.name);
        td_bind_text(statement, 3, item.catalog_name);
        sqlite3_bind_int(statement, 4, item.quantity);
        bool ok = td_step_done(db, statement, error);
        sqlite3_finalize(statement);
        if (!ok) return false;
    }
}

static bool find_arrow(sqlite3 *db, const char *named, TdInventoryItem *item, TdError *error)
{
    *item = (TdInventoryItem){0};
    if (named[0]) return td_inventory_find(db, named, item, error);
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT " TD_INVENTORY_COLUMNS " FROM inventory WHERE unidentified=0 ORDER BY id";
    if (!td_prepare(db, &statement, sql, error)) return false;
    int row;
    while ((row = sqlite3_step(statement)) == SQLITE_ROW) {
        TdAmmo ammo = td_ammo_read(td_column_text(statement, 1), td_column_text(statement, 3));
        if (ammo.kind == TD_ARROWS && !ammo.bonus) {
            td_inventory_read_row(statement, item);
            break;
        }
    }
    sqlite3_finalize(statement);
    return row == SQLITE_DONE || row == SQLITE_ROW || td_fail(error, "Could not read the ammunition in your pack.");
}

bool td_ammo_migrate(sqlite3 *db, TdError *error)
{
    const char *schema =
        "CREATE TABLE ammo_rules (id INTEGER PRIMARY KEY CHECK(id=1), tracking INTEGER NOT NULL CHECK(tracking IN (0,1)));"
        "INSERT INTO ammo_rules VALUES(1,1);"
        "CREATE TABLE encounter_ammo (encounter_id INTEGER NOT NULL REFERENCES encounter(id) ON DELETE CASCADE,"
        " name TEXT NOT NULL, catalog_name TEXT NOT NULL, worth INTEGER NOT NULL, treasure INTEGER NOT NULL,"
        " bonus INTEGER NOT NULL CHECK(bonus BETWEEN 0 AND 3), spent INTEGER NOT NULL, hits INTEGER NOT NULL,"
        " PRIMARY KEY(encounter_id,name,catalog_name));"
        "INSERT OR IGNORE INTO market_stock(vendor,id,name,price,buys_for,quantity)"
        " SELECT npc_id,'arrows','Arrows (20)',100,50,80 FROM market_vendor"
        " WHERE npc_id='orren' AND location='location/native/gate-market';";
    if (!td_execute(db, schema, error) || !migrate_bundles(db, error)) return false;
    TdInventoryItem bow, arrows;
    if (!td_inventory_find(db, "Shortbow", &bow, error) || !find_arrow(db, "", &arrows, error)) return false;
    if (bow.id && !bow.unidentified && !arrows.id) {
        /* Older saves supplied the starter bow without tracking its quiver. */
        if (!td_execute(db, "INSERT INTO inventory(name,quantity) VALUES('Arrows',20)", error)) return false;
    }
    return td_execute(db, "PRAGMA user_version=14", error);
}

bool td_ammo_tracking(sqlite3 *db, bool *tracking, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, "SELECT tracking FROM ammo_rules WHERE id=1", error)) return false;
    int row = sqlite3_step(statement);
    if (row == SQLITE_ROW) *tracking = sqlite3_column_int(statement, 0) != 0;
    sqlite3_finalize(statement);
    return row == SQLITE_ROW || td_fail(error, "Could not read the ammunition setting.");
}

bool td_ammo_configure(sqlite3 *db, TdPlayDice *dice, TdError *error)
{
    const char *target = dice->command->target;
    bool on = !strcmp(target, "on");
    if (!on && strcmp(target, "off")) return td_fail(error, "Use ammo-tracking on or ammo-tracking off.");
    if (!td_execute(db, on ? "UPDATE ammo_rules SET tracking=1" : "UPDATE ammo_rules SET tracking=0", error)) return false;
    snprintf(dice->result->message, sizeof dice->result->message, "Ammunition tracking is %s.", on ? "on" : "off");
    return true;
}

bool td_ammo_select_arrow(sqlite3 *db, const char *named, TdInventoryItem *item, int *bonus, TdError *error)
{
    if (!find_arrow(db, named, item, error)) return false;
    TdAmmo ammo = td_ammo_read(item->name, item->catalog_name);
    if (!item->id || item->unidentified || ammo.kind != TD_ARROWS) {
        return td_fail(error, named[0] ? "You do not carry identified arrows named '%s'."
             : "You are out of ordinary arrows for the shortbow. Name a magical stack to use it.", named);
    }
    *bonus = ammo.bonus;
    return true;
}

bool td_ammo_spend(sqlite3 *db, const TdInventoryItem *item, int bonus, bool hit, TdError *error)
{
    if (!td_inventory_take_row(db, item, 1, error)) return false;
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "INSERT INTO encounter_ammo(encounter_id,name,catalog_name,worth,treasure,bonus,spent,hits)"
        " VALUES(1,?1,?2,?3,?4,?5,1,?6) ON CONFLICT(encounter_id,name,catalog_name)"
        " DO UPDATE SET spent=spent+1,hits=hits+excluded.hits";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, item->name);
    td_bind_text(statement, 2, item->catalog_name);
    sqlite3_bind_int(statement, 3, item->worth);
    sqlite3_bind_int(statement, 4, item->treasure);
    sqlite3_bind_int(statement, 5, bonus);
    sqlite3_bind_int(statement, 6, bonus > 0 && hit);
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    return ok;
}

static bool recover_line(sqlite3 *db, TdInventoryItem *item, int *recovered, TdError *error)
{
    if (item->quantity <= 0) return true;
    int room;
    if (!td_inventory_room(db, item, &room, error)) return false;
    if (item->quantity > room) item->quantity = room;
    if (!item->quantity) return true;
    if (!td_inventory_add(db, item, error)) return false;
    *recovered += item->quantity;
    return true;
}

bool td_ammo_recover(sqlite3 *db, TdPlayDice *dice, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql = "SELECT name,catalog_name,worth,treasure,spent,hits FROM encounter_ammo"
                      " WHERE encounter_id=1 ORDER BY name,catalog_name";
    if (!td_prepare(db, &statement, sql, error)) return false;
    int row, arrows = 0, plain = 0;
    bool ok = true;
    while (ok && (row = sqlite3_step(statement)) == SQLITE_ROW) {
        int spent = sqlite3_column_int(statement, 4), hits = sqlite3_column_int(statement, 5);
        TdInventoryItem item = {.quantity = (spent - hits) / 2, .worth = sqlite3_column_int(statement, 2),
                                .treasure = sqlite3_column_int(statement, 3)};
        plain += spent / 2 - item.quantity;
        snprintf(item.name, sizeof item.name, "%s", td_column_text(statement, 0));
        snprintf(item.catalog_name, sizeof item.catalog_name, "%s", td_column_text(statement, 1));
        ok = recover_line(db, &item, &arrows, error);
    }
    sqlite3_finalize(statement);
    if (!ok) return false;
    if (row != SQLITE_DONE) return td_fail(error, "Could not recover ammunition.");
    if (plain) {
        TdInventoryItem item;
        if (!find_arrow(db, "", &item, error)) return false;
        if (!item.id) snprintf(item.name, sizeof item.name, "%s", bundles[TD_ARROWS].names[0]);
        item.quantity = plain;
        if (!recover_line(db, &item, &arrows, error)) return false;
    }
    if (arrows) {
        size_t used = strlen(dice->reactions);
        int count = snprintf(dice->reactions + used, sizeof dice->reactions - used,
                             " You recover %d %s.", arrows, arrows == 1 ? "arrow" : "arrows");
        if (count < 0 || (size_t)count >= sizeof dice->reactions - used) {
            return td_fail(error, "Could not record recovered ammunition.");
        }
    }
    return true;
}
