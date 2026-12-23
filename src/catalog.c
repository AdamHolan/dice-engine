#include "game_internal.h"

#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

struct TdCatalog {
    sqlite3 *db;
};

static bool catalog_error(TdError *error, const char *message)
{
    if (error) snprintf(error->message, sizeof error->message, "Catalog: %s", message);
    return false;
}

static const char *text(sqlite3_stmt *statement, int column)
{
    const unsigned char *value = sqlite3_column_text(statement, column);
    return value ? (const char *)value : "";
}

TdCatalog *td_catalog_open(const char *path, TdError *error)
{
    sqlite3 *db = NULL;
    if (sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        catalog_error(error, db ? sqlite3_errmsg(db) : "out of memory");
        sqlite3_close(db);
        return NULL;
    }
    TdCatalog *catalog = malloc(sizeof *catalog);
    if (!catalog) {
        catalog_error(error, "out of memory");
        sqlite3_close(db);
        return NULL;
    }
    catalog->db = db;
    return catalog;
}

void td_catalog_close(TdCatalog *catalog)
{
    if (catalog) {
        sqlite3_close(catalog->db);
        free(catalog);
    }
}

/* Price from OGM trade-value.ts and magic-item-value.ts. See ../OGM-LICENSE. */
enum { ITEM_OTHER, ITEM_WEAPON, ITEM_SHIELD, ITEM_ARMOR };
typedef struct {
    int list, magic_price, kind;
    bool found, magic;
} PriceRows;

static int rarity_price(const char *rarity)
{
    static const char *const names[] = {"common", "uncommon", "rare", "very rare"};
    static const int cp[] = {10000, 50000, 500000, 5000000};
    for (size_t i = 0; i < sizeof cp / sizeof cp[0]; ++i) {
        if (!strcasecmp(rarity, names[i])) return cp[i];
    }
    return 0;
}

static int magic_price(const char *name, const char *rarity, const char *category)
{
    if (!strcasecmp(name, "Spell Scroll")) return 0;
    if ((!strncasecmp(category, "weapon (", 8) || !strncasecmp(category, "armor (", 7))
        && (strstr(category, "any") || strstr(category, " or ") || strstr(category, "medium")
            || strstr(category, "light") || strstr(category, "heavy"))) return 0;
    int price = rarity_price(rarity);
    if (!price && !strcasecmp(name, "Potion of Healing")) price = rarity_price("common");
    if (!strcasecmp(category, "potion") || !strcasecmp(category, "scroll")
        || !strcasecmp(category, "ammunition") || !strcasecmp(category, "weapon (arrow)")
        || !strncasecmp(name, "Dust of ", 8)) price /= 2;
    return price;
}

static bool price_rows(TdCatalog *catalog, const char *name, PriceRows *rows, TdError *error)
{
    *rows = (PriceRows){0};
    sqlite3_stmt *statement = NULL;
    const char *sql = "SELECT name,kind,cost,rarity,category FROM items"
        " WHERE name=?1 COLLATE NOCASE OR slug=?1 COLLATE NOCASE"
        " ORDER BY document_slug NOT IN ('wotc-srd','srd-2014'), kind<>'weapon' AND kind<>'armor',slug";
    if (!td_prepare(catalog->db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, name);
    int row;
    while ((row = sqlite3_step(statement)) == SQLITE_ROW) {
        rows->found = true;
        const char *kind = text(statement, 1);
        const char *category = text(statement, 4);
        if (!strcmp(kind, "magic_item")) {
            rows->magic = true;
            if (!rows->magic_price) rows->magic_price = magic_price(text(statement, 0), text(statement, 3), category);
        } else if (!rows->list) {
            int cp;
            if (td_parse_coins(text(statement, 2), true, &cp) && cp > 0) {
                rows->list = cp;
                rows->kind = !strcmp(kind, "weapon") ? ITEM_WEAPON : !strcmp(kind, "armor")
                    ? (!strcmp(category, "shield") ? ITEM_SHIELD : ITEM_ARMOR) : ITEM_OTHER;
            }
        }
    }
    bool ok = row == SQLITE_DONE || catalog_error(error, sqlite3_errmsg(catalog->db));
    sqlite3_finalize(statement);
    return ok;
}

bool td_catalog_weight(TdCatalog *catalog, const char *name, double *weight_lb, TdError *error)
{
    *weight_lb = 0;
    if (!catalog) return true;
    const char *sql =
        "SELECT weight,json_extract(data_json,'$.weight'),json_extract(data_json,'$.weight_unit') FROM items"
        " WHERE (name=?1 COLLATE NOCASE OR slug=?1 COLLATE NOCASE)"
        " AND kind<>'magic_item' AND document_slug NOT IN ('srd-2024','open5e-2024') ORDER BY rowid";
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(catalog->db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, name);
    int row;
    while ((row = sqlite3_step(statement)) == SQLITE_ROW) {
        const char *raw = text(statement, 1);
        double weight = raw[0] ? td_parse_weight(raw, text(statement, 2)) : sqlite3_column_double(statement, 0);
        if (weight > 0 && weight <= 1000000) {
            *weight_lb = weight;
            break;
        }
    }
    bool ok = row == SQLITE_ROW || row == SQLITE_DONE || catalog_error(error, sqlite3_errmsg(catalog->db));
    sqlite3_finalize(statement);
    return ok;
}

static bool scroll_price(TdCatalog *catalog, const char *inner, int *copper, TdError *error)
{
    int level = -1;
    size_t len = strlen(inner);
    if (!strcasecmp(inner, "cantrip")) level = 0;
    else if (len > 1 && inner[0] >= '0' && inner[0] <= '9'
             && (!strcasecmp(inner + 1, " level") || !strcasecmp(inner + 1, "-level")
                 || !strcasecmp(inner + 1, "st level") || !strcasecmp(inner + 1, "nd level")
                 || !strcasecmp(inner + 1, "rd level") || !strcasecmp(inner + 1, "th level"))) {
        level = inner[0] - '0';
    } else {
        sqlite3_stmt *statement = NULL;
        const char *sql = "SELECT level FROM spells WHERE name=?1 COLLATE NOCASE OR slug=?1 COLLATE NOCASE"
                          " ORDER BY document_slug NOT IN ('wotc-srd','srd-2014'),slug LIMIT 1";
        if (!td_prepare(catalog->db, &statement, sql, error)) return false;
        td_bind_text(statement, 1, inner);
        int row = sqlite3_step(statement);
        if (row == SQLITE_ROW) level = sqlite3_column_int(statement, 0);
        sqlite3_finalize(statement);
        if (row != SQLITE_ROW && row != SQLITE_DONE) return catalog_error(error, sqlite3_errmsg(catalog->db));
    }
    static const int prices[] = {5000,5000,25000,25000,250000,250000,2500000,2500000,2500000,0};
    *copper = level >= 0 && level <= 9 ? prices[level] : 0;
    return true;
}

bool td_catalog_price(TdCatalog *catalog, const char *name, int *copper, bool *magic, TdError *error)
{
    size_t len = strlen(name);
    if (!len || len > TD_MAX_NAME) return catalog_error(error, "an item name is needed");
    *copper = 0;
    *magic = false;
    char base[TD_MAX_NAME + 1];
    if (len > 15 && !strncasecmp(name, "Spell Scroll (", 14) && name[len - 1] == ')') {
        snprintf(base, sizeof base, "%.*s", (int)len - 15, name + 14);
        *magic = true;
        return scroll_price(catalog, base, copper, error);
    }
    if (len > 10 && !strncasecmp(name, "Scroll of ", 10)) {
        if (!scroll_price(catalog, name + 10, copper, error)) return false;
        if (*copper) {
            *magic = true;
            return true;
        }
    }
    const char *bonus = name;
    const char *plain = len > 3 ? name + 3 : name;
    size_t base_len = len > 3 ? len - 3 : 0;
    if (len > 3 && name[len - 3] == ' ') {
        bonus = name + len - 2;
        plain = name;
    }
    PriceRows rows;
    if (len > 3 && bonus[0] == '+' && bonus[1] >= '1' && bonus[1] <= '3'
        && (bonus == name ? bonus[2] == ' ' : bonus[2] == '\0')) {
        snprintf(base, sizeof base, "%.*s", (int)base_len, plain);
        if (!price_rows(catalog, base, &rows, error)) return false;
        if (rows.list && rows.kind != ITEM_OTHER) {
            static const int bonus_prices[] = {50000,500000,5000000,0};
            *magic = true;
            *copper = bonus_prices[bonus[1] - '1' + (rows.kind == ITEM_ARMOR)];
            return true;
        }
    }
    if (!price_rows(catalog, name, &rows, error)) return false;
    const char *note = strrchr(name, '(');
    if (!rows.found && note && name[len - 1] == ')') {
        size_t plain_len = (size_t)(note - name);
        while (plain_len && name[plain_len - 1] == ' ') --plain_len;
        snprintf(base, sizeof base, "%.*s", (int)plain_len, name);
        if (!price_rows(catalog, base, &rows, error)) return false;
    }
    *copper = rows.list ? rows.list : rows.magic_price;
    *magic = rows.magic && !rows.list;
    return true;
}

bool td_catalog_info(TdCatalog *catalog, int *revision, TdCatalogVisitor visit,
                     void *context, TdError *error)
{
    sqlite3 *db = catalog->db;
    sqlite3_stmt *statement = NULL;
    if (sqlite3_prepare_v2(db, "PRAGMA user_version", -1, &statement, NULL) != SQLITE_OK) {
        return catalog_error(error, sqlite3_errmsg(db));
    }
    int status = sqlite3_step(statement);
    if (status == SQLITE_ROW) *revision = sqlite3_column_int(statement, 0);
    sqlite3_finalize(statement);
    if (status != SQLITE_ROW) return catalog_error(error, "could not read the pack revision");

    const char *sql =
        "SELECT 'archetypes',count(*) FROM archetypes"
        " UNION ALL SELECT 'backgrounds',count(*) FROM backgrounds"
        " UNION ALL SELECT 'classes',count(*) FROM classes"
        " UNION ALL SELECT 'conditions',count(*) FROM conditions"
        " UNION ALL SELECT 'documents',count(*) FROM documents"
        " UNION ALL SELECT 'entry_needs',count(*) FROM entry_needs"
        " UNION ALL SELECT 'feats',count(*) FROM feats"
        " UNION ALL SELECT 'items',count(*) FROM items"
        " UNION ALL SELECT 'monsters',count(*) FROM monsters"
        " UNION ALL SELECT 'races',count(*) FROM races"
        " UNION ALL SELECT 'readings',count(*) FROM readings"
        " UNION ALL SELECT 'spells',count(*) FROM spells";
    if (sqlite3_prepare_v2(db, sql, -1, &statement, NULL) != SQLITE_OK) {
        return catalog_error(error, sqlite3_errmsg(db));
    }
    while ((status = sqlite3_step(statement)) == SQLITE_ROW) {
        visit(context, text(statement, 0), sqlite3_column_int64(statement, 1));
    }
    bool ok = status == SQLITE_DONE || catalog_error(error, sqlite3_errmsg(db));
    sqlite3_finalize(statement);
    return ok;
}

bool td_catalog_spell(TdCatalog *catalog, const char *name_or_slug, TdSpellVisitor visit,
                      void *context, TdError *error)
{
    sqlite3 *db = catalog->db;
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT s.slug,s.name,s.document_slug,d.license,s.level,r.source,r.checked,"
        " r.unread_json,n.needs_json FROM spells AS s"
        " LEFT JOIN documents AS d ON d.slug=s.document_slug"
        " LEFT JOIN readings AS r ON r.kind='spell' AND r.slug=s.slug AND r.document_slug=s.document_slug"
        " LEFT JOIN entry_needs AS n ON n.kind='spell' AND n.slug=s.slug AND n.document_slug=s.document_slug"
        " WHERE s.slug=?1 COLLATE NOCASE OR s.name=?1 COLLATE NOCASE"
        " OR instr(',' || lower(s.aliases_csv) || ',', ',' || lower(?1) || ',')>0"
        " ORDER BY CASE WHEN s.slug=?1 COLLATE NOCASE THEN 0 ELSE 1 END,s.document_slug,s.slug";
    if (sqlite3_prepare_v2(db, sql, -1, &statement, NULL) != SQLITE_OK) {
        return catalog_error(error, sqlite3_errmsg(db));
    }
    sqlite3_bind_text(statement, 1, name_or_slug, -1, SQLITE_STATIC);
    int status;
    bool found = false;
    while ((status = sqlite3_step(statement)) == SQLITE_ROW) {
        found = true;
        TdSpell spell = {
            .slug = text(statement, 0), .name = text(statement, 1),
            .document = text(statement, 2), .document_license = text(statement, 3),
            .level = sqlite3_column_int(statement, 4), .reading_source = text(statement, 5),
            .reading_checked = sqlite3_column_int(statement, 6) != 0,
            .unread_json = text(statement, 7), .needs_json = text(statement, 8),
            .native_support = !strcmp(text(statement, 2), "wotc-srd")
                ? td_native_spell_support(text(statement, 0)) : "pending",
        };
        visit(context, &spell);
    }
    bool ok = status == SQLITE_DONE || catalog_error(error, sqlite3_errmsg(db));
    sqlite3_finalize(statement);
    return ok && (found || catalog_error(error, "no matching spell"));
}

bool td_catalog_entry(TdCatalog *catalog, const char *kind, const char *name_or_slug,
                      TdEntryVisitor visit, void *context, TdError *error)
{
    static const char *const tables[] = {
        "archetypes", "backgrounds", "classes", "conditions", "documents",
        "feats", "items", "monsters", "races", "spells",
    };
    const char *table = NULL;
    for (size_t i = 0; i < sizeof tables / sizeof tables[0]; ++i) {
        if (!strcmp(kind, tables[i])) {
            table = tables[i];
            break;
        }
    }
    if (!table) return catalog_error(error, "unknown catalog kind");

    char sql[256];
    snprintf(sql, sizeof sql, "SELECT slug,name,%s,data_json FROM %s"
        " WHERE slug=?1 COLLATE NOCASE OR name=?1 COLLATE NOCASE ORDER BY 3,1",
        !strcmp(table, "documents") ? "slug" : "document_slug", table);
    sqlite3 *db = catalog->db;
    sqlite3_stmt *statement = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &statement, NULL) != SQLITE_OK) {
        return catalog_error(error, sqlite3_errmsg(db));
    }
    sqlite3_bind_text(statement, 1, name_or_slug, -1, SQLITE_STATIC);
    int status;
    bool found = false;
    while ((status = sqlite3_step(statement)) == SQLITE_ROW) {
        found = true;
        visit(context, text(statement, 0), text(statement, 1), text(statement, 2), text(statement, 3));
    }
    bool ok = status == SQLITE_DONE || catalog_error(error, sqlite3_errmsg(db));
    sqlite3_finalize(statement);
    return ok && (found || catalog_error(error, "no matching entry"));
}
