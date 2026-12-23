/* Item stacks and revealing adapted from Open Game Master mutation-math.ts.
   Copyright (c) 2026 Kaleb Lutterman. See ../OGM-LICENSE. */
#include "game_internal.h"

#include <stdio.h>

enum { ITEM_STACK_MAX = 999, INVENTORY_ROWS_MAX = 60 };

bool td_inventory_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "ALTER TABLE inventory RENAME TO inventory_v12;"
        "CREATE TABLE inventory ("
        " id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL,"
        " quantity INTEGER NOT NULL CHECK(quantity BETWEEN 1 AND 2147483647),"
        " catalog_name TEXT NOT NULL DEFAULT '',"
        " worth INTEGER NOT NULL DEFAULT 0 CHECK(worth BETWEEN 0 AND 2147483647),"
        " treasure INTEGER NOT NULL DEFAULT 0 CHECK(treasure BETWEEN 0 AND 3),"
        " unidentified INTEGER NOT NULL DEFAULT 0 CHECK(unidentified IN (0,1)),"
        " CHECK(unidentified=0 OR (catalog_name='' AND worth=0 AND treasure=0)));"
        "INSERT INTO inventory(id,name,quantity,catalog_name,worth,treasure)"
        " SELECT rowid,name,quantity,catalog_name,worth,treasure FROM inventory_v12;"
        "DROP TABLE inventory_v12;"
        "PRAGMA user_version=13;", error);
}

void td_inventory_read_row(sqlite3_stmt *statement, TdInventoryItem *item)
{
    *item = (TdInventoryItem){
        .id = sqlite3_column_int64(statement, 0), .quantity = sqlite3_column_int(statement, 2),
        .worth = sqlite3_column_int(statement, 4), .treasure = sqlite3_column_int(statement, 5),
        .unidentified = sqlite3_column_int(statement, 6) != 0,
        .weight_lb = sqlite3_column_double(statement, 7),
        .pack_weight_lb = sqlite3_column_double(statement, 8),
    };
    snprintf(item->name, sizeof item->name, "%s", td_column_text(statement, 1));
    snprintf(item->catalog_name, sizeof item->catalog_name, "%s", td_column_text(statement, 3));
}

static bool find_item(sqlite3 *db, const char *sql, const char *name, TdInventoryItem *item, TdError *error)
{
    *item = (TdInventoryItem){0};
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, name);
    int row = sqlite3_step(statement);
    if (row == SQLITE_ROW) td_inventory_read_row(statement, item);
    bool ok = row == SQLITE_ROW || row == SQLITE_DONE || td_fail(error, "Could not read that inventory item.");
    sqlite3_finalize(statement);
    return ok;
}

bool td_inventory_find(sqlite3 *db, const char *name, TdInventoryItem *item, TdError *error)
{
    const char *sql = "SELECT " TD_INVENTORY_COLUMNS " FROM inventory"
                      " WHERE name=?1 COLLATE NOCASE OR (catalog_name<>'' AND catalog_name=?1 COLLATE NOCASE)"
                      " ORDER BY name=?1 COLLATE NOCASE DESC,unidentified,id LIMIT 1";
    return find_item(db, sql, name, item, error);
}

bool td_spend_component(sqlite3 *db, TdPlayState *state, const char *name, int cost, bool buy,
                        int *units, int *copper, TdError *error)
{
    sqlite3_stmt *row = NULL;
    const char *sql = "SELECT " TD_INVENTORY_COLUMNS " FROM inventory"
                      " WHERE unidentified=0 AND worth>0 AND (name=?1 COLLATE NOCASE OR catalog_name=?1 COLLATE NOCASE)"
                      " ORDER BY worth DESC,id LIMIT 1";
    if (!td_prepare(db, &row, sql, error)) return false;
    td_bind_text(row, 1, name);
    int left = cost;
    int status = SQLITE_DONE;
    bool ok = true;
    while (left > 0 && (status = sqlite3_step(row)) == SQLITE_ROW) {
        TdInventoryItem item;
        td_inventory_read_row(row, &item);
        sqlite3_reset(row);
        int quantity = (left - 1) / item.worth + 1;
        if (quantity > item.quantity) quantity = item.quantity;
        if (!td_inventory_take_row(db, &item, quantity, error)) {
            ok = false;
            break;
        }
        left -= quantity * item.worth;
        *units += quantity;
    }
    sqlite3_finalize(row);
    if (!ok) return false;
    if (left <= 0) return true;
    if (status != SQLITE_DONE) return td_fail(error, "Could not read %s from inventory.", name);
    if (!buy || state->copper < left)
        return td_fail(error, "This spell requires %s worth at least %d gp.", name, cost / 100);
    state->copper -= left;
    *copper = left;
    return true;
}

bool td_inventory_find_mystery(sqlite3 *db, const char *name, TdInventoryItem *item, TdError *error)
{
    const char *sql = "SELECT " TD_INVENTORY_COLUMNS " FROM inventory"
                      " WHERE name=?1 COLLATE NOCASE AND unidentified=1 ORDER BY id LIMIT 1";
    return find_item(db, sql, name, item, error);
}

static bool expand_stack(sqlite3 *db, const TdInventoryItem *item, bool *merged, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql = "UPDATE inventory SET quantity=quantity+?2,"
        " pack_weight_lb=COALESCE(NULLIF(pack_weight_lb,0),?7)"
        " WHERE id=(SELECT id FROM inventory WHERE name=?1 COLLATE NOCASE AND unidentified=?4 AND"
        " COALESCE(NULLIF(catalog_name,''),name)=COALESCE(NULLIF(?3,''),?1) COLLATE NOCASE"
        " AND weight_lb=?6 ORDER BY id LIMIT 1)"
        " AND quantity<=?5-?2";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, item->name);
    sqlite3_bind_int(statement, 2, item->quantity);
    td_bind_text(statement, 3, item->catalog_name);
    sqlite3_bind_int(statement, 4, item->unidentified);
    sqlite3_bind_int(statement, 5, ITEM_STACK_MAX);
    sqlite3_bind_double(statement, 6, item->weight_lb);
    sqlite3_bind_double(statement, 7, item->pack_weight_lb);
    bool ok = td_step_done(db, statement, error);
    *merged = ok && sqlite3_changes(db) > 0;
    sqlite3_finalize(statement);
    return ok;
}

bool td_inventory_add(sqlite3 *db, const TdInventoryItem *item, TdError *error)
{
    TdInventoryItem normalized = *item;
    if (!td_ammo_normalize(&normalized, false, error)) return false;
    item = &normalized;
    if (item->quantity < 1 || item->quantity > ITEM_STACK_MAX) {
        return td_fail(error, "A stack holds up to %d items.", ITEM_STACK_MAX);
    }
    bool merged;
    if (!expand_stack(db, item, &merged, error)) return false;
    if (merged) return true;
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "INSERT INTO inventory(name,quantity,catalog_name,worth,treasure,unidentified,weight_lb,pack_weight_lb)"
        " SELECT ?1,?2,?3,?4,?5,?6,?8,?9 WHERE (SELECT count(*) FROM inventory)<?7"
        " AND NOT EXISTS (SELECT 1 FROM inventory WHERE name=?1 COLLATE NOCASE AND unidentified=?6"
        " AND COALESCE(NULLIF(catalog_name,''),name)=COALESCE(NULLIF(?3,''),?1) COLLATE NOCASE AND weight_lb=?8)";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, item->name);
    sqlite3_bind_int(statement, 2, item->quantity);
    td_bind_text(statement, 3, item->catalog_name);
    sqlite3_bind_int(statement, 4, item->worth);
    sqlite3_bind_int(statement, 5, item->treasure);
    sqlite3_bind_int(statement, 6, item->unidentified);
    sqlite3_bind_int(statement, 7, INVENTORY_ROWS_MAX);
    sqlite3_bind_double(statement, 8, item->weight_lb);
    sqlite3_bind_double(statement, 9, item->pack_weight_lb);
    bool ok = td_step_done(db, statement, error) && (sqlite3_changes(db) == 1
        || td_fail(error, "The pack holds up to %d stacks and %d items per stack.", INVENTORY_ROWS_MAX, ITEM_STACK_MAX));
    sqlite3_finalize(statement);
    return ok;
}

bool td_inventory_room(sqlite3 *db, const TdInventoryItem *item, int *room, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT COALESCE((SELECT max(0,?4-quantity) FROM inventory WHERE name=?1 COLLATE NOCASE AND unidentified=?3"
        " AND COALESCE(NULLIF(catalog_name,''),name)=COALESCE(NULLIF(?2,''),?1) COLLATE NOCASE"
        " AND weight_lb=?6 ORDER BY id LIMIT 1),"
        " CASE WHEN count(*)<?5 THEN ?4 ELSE 0 END) FROM inventory";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, item->name);
    td_bind_text(statement, 2, item->catalog_name);
    sqlite3_bind_int(statement, 3, item->unidentified);
    sqlite3_bind_int(statement, 4, ITEM_STACK_MAX);
    sqlite3_bind_int(statement, 5, INVENTORY_ROWS_MAX);
    sqlite3_bind_double(statement, 6, item->weight_lb);
    int row = sqlite3_step(statement);
    if (row == SQLITE_ROW) *room = sqlite3_column_int(statement, 0);
    sqlite3_finalize(statement);
    return row == SQLITE_ROW || td_fail(error, "Could not check space in the pack.");
}

bool td_inventory_take_row(sqlite3 *db, const TdInventoryItem *item, int quantity, TdError *error)
{
    if (!item->id || quantity < 1 || quantity > item->quantity) return td_fail(error, "Invalid item removal quantity.");
    if (item->quantity - quantity == 1) {
        sqlite3_stmt *gear = NULL;
        if (!td_prepare(db, &gear,
                "UPDATE actor_equipment SET worn_slot='main' WHERE item_id=?1 AND worn_slot='pair'", error))
            return false;
        sqlite3_bind_int64(gear, 1, item->id);
        bool ok = td_step_done(db, gear, error);
        sqlite3_finalize(gear);
        if (!ok) return false;
    }
    const char *sql = item->quantity == quantity ? "DELETE FROM inventory WHERE id=?1"
                                                 : "UPDATE inventory SET quantity=quantity-?2 WHERE id=?1";
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, sql, error)) return false;
    sqlite3_bind_int64(statement, 1, item->id);
    if (item->quantity > quantity) sqlite3_bind_int(statement, 2, quantity);
    bool ok = td_step_done(db, statement, error) && (sqlite3_changes(db) == 1
        || td_fail(error, "The inventory row disappeared."));
    sqlite3_finalize(statement);
    return ok;
}

bool td_inventory_take(sqlite3 *db, const char *name, int quantity, const char *short_message, TdError *error)
{
    TdInventoryItem item;
    if (!td_inventory_find(db, name, &item, error)) return false;
    if (item.quantity < quantity) return td_fail(error, "%s", short_message);
    if (item.unidentified) return td_fail(error, "Appraise the unidentified item before trading it.");
    return td_inventory_take_row(db, &item, quantity, error);
}

bool td_inventory_reveal(sqlite3 *db, const TdInventoryItem *item, TdError *error)
{
    TdInventoryItem normalized = *item;
    normalized.unidentified = false;
    if (!td_ammo_normalize(&normalized, true, error)) return false;
    item = &normalized;
    sqlite3_stmt *statement = NULL;
    const char *sql = "UPDATE inventory SET name=?2,catalog_name=?3,worth=?4,treasure=?5,quantity=?6,unidentified=0,"
                      " pack_weight_lb=?7"
                      " WHERE id=?1 AND unidentified=1";
    if (!td_prepare(db, &statement, sql, error)) return false;
    sqlite3_bind_int64(statement, 1, item->id);
    td_bind_text(statement, 2, item->name);
    td_bind_text(statement, 3, item->catalog_name);
    sqlite3_bind_int(statement, 4, item->worth);
    sqlite3_bind_int(statement, 5, item->treasure);
    sqlite3_bind_int(statement, 6, item->quantity);
    sqlite3_bind_double(statement, 7, item->pack_weight_lb);
    bool ok = td_step_done(db, statement, error) && (sqlite3_changes(db) == 1
        || td_fail(error, "The item is no longer unidentified."));
    sqlite3_finalize(statement);
    return ok;
}

static bool visit_inventory(TdCampaign *campaign, TdInventoryVisitor visit, TdInventoryDetailVisitor detail,
                            void *context, TdError *error)
{
    if (!visit && !detail) return td_fail(error, "An inventory visitor is required.");
    sqlite3 *db = campaign->db;
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT i.name,i.quantity,i.catalog_name,i.worth,i.unidentified,e.worn_slot IS NOT NULL,e.attunement"
        " FROM inventory i LEFT JOIN actor_equipment e"
        " ON e.item_id=i.id AND e.actor_id=(SELECT actor_id FROM play_state) ORDER BY i.name,i.id";
    if (!td_prepare(db, &statement, sql, error)) return false;
    int status;
    while ((status = sqlite3_step(statement)) == SQLITE_ROW) {
        bool hidden = sqlite3_column_int(statement, 4) != 0;
        TdInventoryView view = {
            .name = td_column_text(statement, 0), .quantity = sqlite3_column_int(statement, 1),
            .catalog_name = hidden ? "" : td_column_text(statement, 2),
            .worth_copper = hidden ? 0 : sqlite3_column_int(statement, 3), .unidentified = hidden,
            .equipped = !hidden && sqlite3_column_int(statement, 5),
            .attuning = !hidden && sqlite3_column_int(statement, 6) == TD_ATTUNING,
            .attuned = !hidden && sqlite3_column_int(statement, 6) == TD_ATTUNED,
        };
        if (detail) detail(context, &view);
        else visit(context, view.name, view.quantity);
    }
    bool ok = status == SQLITE_DONE || td_fail(error, "Campaign database: %s", sqlite3_errmsg(db));
    sqlite3_finalize(statement);
    return ok;
}

bool td_game_inventory(TdCampaign *campaign, TdInventoryVisitor visit, void *context, TdError *error)
{
    return visit_inventory(campaign, visit, NULL, context, error);
}

bool td_game_inventory_detail(TdCampaign *campaign, TdInventoryDetailVisitor detail, void *context, TdError *error)
{
    return visit_inventory(campaign, NULL, detail, context, error);
}
