/* Load, capacity and lift rules adapted from Open Game Master
   encumbrance.ts, load-rules.ts and weight.ts.
   Copyright (c) 2026 Kaleb Lutterman. See ../OGM-LICENSE. */
#include "game_internal.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

typedef struct {
    const char *name;
    double pounds;
} WeightEntry;

#include "load_weights.inc"

enum { BASE_SPEED_FEET = TD_SPEED * 5 };
static const char *const sizes[] = {"tiny", "small", "medium", "large", "huge", "gargantuan"};
static const double size_factors[] = {0.5, 1, 1, 2, 4, 8};

bool td_load_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "ALTER TABLE inventory ADD weight_lb REAL NOT NULL DEFAULT 0 CHECK(weight_lb BETWEEN 0 AND 1000000);"
        "ALTER TABLE inventory ADD pack_weight_lb REAL NOT NULL DEFAULT 0 CHECK(pack_weight_lb BETWEEN 0 AND 1000000);"
        "CREATE TABLE load_rules (id INTEGER PRIMARY KEY CHECK(id=1),"
        " variant INTEGER NOT NULL CHECK(variant IN (0,1)),"
        " size INTEGER NOT NULL CHECK(size BETWEEN 0 AND 5));"
        "INSERT INTO load_rules VALUES(1,0,2);", error);
}

static const char *skip_spaces(const char *text)
{
    while (isspace((unsigned char)*text)) ++text;
    return text;
}

static double unit_factor(const char *unit)
{
    static const WeightEntry units[] = {
        {"",1}, {"lb",1}, {"lbs",1}, {"pound",1}, {"pounds",1},
        {"oz",0.0625}, {"ounce",0.0625}, {"ounces",0.0625},
        {"kg",2.20462}, {"kgs",2.20462}, {"kilogram",2.20462}, {"kilograms",2.20462},
        {"g",0.00220462}, {"gram",0.00220462}, {"grams",0.00220462},
    };
    unit = skip_spaces(unit);
    size_t length = strspn(unit, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ");
    const char *end = unit + length;
    if (*end == '.') ++end;
    if (*skip_spaces(end)) return 0;
    for (size_t i = 0; i < sizeof units / sizeof units[0]; ++i)
        if (strlen(units[i].name) == length && !strncasecmp(units[i].name, unit, length))
            return units[i].pounds;
    return 0;
}

static double decimal(const char *text, const char **end, bool grouped)
{
    *end = text;
    const char *next = text;
    double value = 0;
    size_t digits = strspn(next, "0123456789");
    for (; isdigit((unsigned char)*next); ++next) value = value * 10 + (*next - '0');
    if (*next == ',' && grouped && digits >= 1 && digits <= 3) {
        do {
            ++next;
            if (strspn(next, "0123456789") != 3) return 0;
            for (int i = 0; i < 3; ++i, ++next) value = value * 10 + (*next - '0');
        } while (*next == ',');
    }
    if (*next == '.' && isdigit((unsigned char)next[1])) {
        double place = 0.1;
        for (++next; isdigit((unsigned char)*next); ++next) {
            value += (*next - '0') * place;
            place /= 10;
        }
    }
    *end = next;
    return value;
}

double td_parse_weight(const char *raw, const char *unit)
{
    raw = skip_spaces(raw);
    const char *glyph = skip_spaces(raw + strspn(raw, "0123456789"));
    static const struct { const char *glyph, *fraction; } fractions[] = {
        {"¼","1/4"}, {"½","1/2"}, {"¾","3/4"}, {"⅓","1/3"}, {"⅔","2/3"},
        {"⅕","1/5"}, {"⅖","2/5"}, {"⅗","3/5"}, {"⅘","4/5"}, {"⅙","1/6"},
        {"⅚","5/6"}, {"⅛","1/8"}, {"⅜","3/8"}, {"⅝","5/8"}, {"⅞","7/8"},
    };
    char expanded[TD_MAX_NAME + 1];
    for (size_t i = 0; i < sizeof fractions / sizeof fractions[0]; ++i) {
        size_t count = strlen(fractions[i].glyph);
        if (strncmp(glyph, fractions[i].glyph, count)) continue;
        if ((size_t)(glyph - raw) + strlen(glyph + count) + 5 >= sizeof expanded) return 0;
        snprintf(expanded, sizeof expanded, "%.*s %s%s",
                 (int)(glyph - raw), raw, fractions[i].fraction, glyph + count);
        raw = skip_spaces(expanded);
        break;
    }
    const char *end;
    double amount = decimal(raw, &end, true);
    if (end == raw) return 0;
    const char *next = skip_spaces(end);
    if (*next == '/') {
        const char *denominator = skip_spaces(next + 1);
        double divisor = decimal(denominator, &end, false);
        if (!(divisor > 0)) return 0;
        amount /= divisor;
        next = skip_spaces(end);
    } else if (*next == '-' || (next != end && isdigit((unsigned char)*next))) {
        if (*next == '-') next = skip_spaces(next + 1);
        double numerator = decimal(next, &end, false);
        const char *slash = skip_spaces(end);
        if (end == next || *slash != '/') return 0;
        double divisor = decimal(skip_spaces(slash + 1), &end, false);
        if (!(divisor > 0)) return 0;
        amount += numerator / divisor;
        next = skip_spaces(end);
    }
    double pounds = amount * unit_factor(*next ? next : unit);
    if (!(pounds > 0 && pounds <= 1000000)) return 0;
    return (int64_t)(pounds * 10000 + 0.5) / 10000.0;
}

static void without_bonus(const char *name, char base[TD_MAX_NAME + 1])
{
    snprintf(base, TD_MAX_NAME + 1, "%s", name);
    for (char *p = base; *p; ++p) {
        if ((p == base || p[-1] == ' ' || p[-1] == ',') && (*p == '+' || *p == '-')
            && isdigit((unsigned char)p[1])) {
            char *end = p + 1 + strspn(p + 1, "0123456789");
            if (!*end || *end == ' ') {
                if (!*end) while (p > base && (p[-1] == ' ' || p[-1] == ',')) --p;
                memmove(p, skip_spaces(end), strlen(skip_spaces(end)) + 1);
                break;
            }
        }
    }
}

static double table_weight(const WeightEntry *table, size_t count, const char *name)
{
    for (size_t i = 0; i < count; ++i)
        if (!strcasecmp(table[i].name, name)) return table[i].pounds;
    return 0;
}

#define TABLE_WEIGHT(table, name) table_weight(table, sizeof table / sizeof *(table), name)

static double armor_weight(const char *base)
{
    char suit[TD_MAX_NAME + 1];
    snprintf(suit, sizeof suit, "%s", base);
    char *name = suit;
    size_t length = strlen(name);
    double factor = 1;
    if (!strncasecmp(name, "barding ", 8) || !strncasecmp(name, "barding, ", 9)) {
        name += name[7] == ',' ? 9 : 8;
        factor = 2;
        length = strlen(name);
        if (length > 2 && name[0] == '(' && name[length - 1] == ')') {
            name[--length] = '\0';
            ++name;
            --length;
        }
    } else if (length > 8 && !strcasecmp(name + length - 8, " barding")) {
        name[length -= 8] = '\0';
        factor = 2;
    }
    if (length > 6 && !strcasecmp(name + length - 6, " armor")) name[length - 6] = '\0';
    else if (length > 7 && !strcasecmp(name + length - 7, " armour")) name[length - 7] = '\0';
    else if (!strncasecmp(name, "armor ", 6)) name += 6;
    else if (!strncasecmp(name, "armour ", 7)) name += 7;
    if (factor == 2 && (!strcasecmp(name, "shield") || !strcasecmp(name, "wooden shield"))) return 0;
    return factor * TABLE_WEIGHT(armor_weights, name);
}

bool td_load_stamp(TdCatalog *catalog, TdInventoryItem *item, TdError *error)
{
    if (item->unidentified || item->weight_lb || td_ammo_read(item->name, item->catalog_name).kind) return true;
    char base[TD_MAX_NAME + 1];
    without_bonus(item->catalog_name[0] ? item->catalog_name : item->name, base);
    return td_catalog_weight(catalog, base, &item->pack_weight_lb, error);
}

bool td_item_weight(TdCatalog *catalog, const TdInventoryItem *item, double *weight, TdError *error)
{
    *weight = item->weight_lb;
    if (item->unidentified) return true;
    TdAmmo ammo = td_ammo_read(item->name, item->catalog_name);
    static const double round_weights[] = {
        [TD_ARROWS] = 0.05, [TD_NEEDLES] = 0.02, [TD_BOLTS] = 0.075, [TD_SLING_BULLETS] = 0.075,
    };
    if (ammo.kind) {
        *weight = round_weights[ammo.kind];
        return true;
    }
    if (*weight > 0) return true;
    if (item->pack_weight_lb > 0) {
        *weight = item->pack_weight_lb;
        return true;
    }
    const char *name = item->catalog_name[0] ? item->catalog_name : item->name;
    char base[TD_MAX_NAME + 1];
    without_bonus(name, base);
    if (!td_catalog_weight(catalog, base, weight, error)) return false;
    if (*weight) return true;
    *weight = armor_weight(base);
    if (!*weight) *weight = TABLE_WEIGHT(gear_weights, base);
    static const WeightEntry personal[] = {
        {"Black Hair Dye", .25}, {"Identity Papers", .05}, {"Forest-green Cloak", 2}
    };
    if (!*weight) *weight = TABLE_WEIGHT(personal, base);
    if (!*weight) *weight = TABLE_WEIGHT(weapon_weights, base);
    if (!*weight) *weight = TABLE_WEIGHT(base_weights, base);
    /* The common plural still points to the same unit (Torches, Darts). */
    size_t length = strlen(base);
    if (!*weight && length > 1 && (base[length - 1] == 's' || base[length - 1] == 'S')) {
        base[--length] = '\0';
        *weight = armor_weight(base);
        if (!*weight) *weight = TABLE_WEIGHT(gear_weights, base);
        if (!*weight) *weight = TABLE_WEIGHT(weapon_weights, base);
        if (!*weight && length > 1 && (base[length - 1] == 'e' || base[length - 1] == 'E')) {
            base[length - 1] = '\0';
            *weight = TABLE_WEIGHT(gear_weights, base);
        }
        if (!*weight && !td_catalog_weight(catalog, base, weight, error)) return false;
    }
    return true;
}

static int coin_count(int copper)
{
    return copper / 100 + copper / 10 % 10 + copper % 10;
}

static int next_size(int size)
{
    return size < (int)(sizeof size_factors / sizeof size_factors[0]) - 1 ? size + 1 : size;
}

static void load_limits(const TdPlayState *state, TdLoadView *view, int size)
{
    TdConcentration effect = td_active_concentration(state);
    TdConcentration size_effect = td_size_effect(state, TD_PLAYER_ACTOR, state->actor.id);
    if (size_effect == TD_ENLARGED) size = next_size(size);
    if (size_effect == TD_REDUCED && size > 0) --size;
    TdSpecies species = state->actor.species;
    bool powerful = species >= TD_GOLIATH && species <= TD_ORC;
    bool equine = species == TD_CENTAUR;
    int carry_size = powerful || equine ? next_size(size) : size;
    int lift_size = powerful ? next_size(size) : size;
    double strength = state->actor.ability[TD_STR] * (effect == TD_BULL_STRENGTH ? 2 : 1);
    double capacity_strength = strength * size_factors[carry_size];
    view->capacity_lb = capacity_strength * 15;
    view->push_lb = capacity_strength * 30;
    view->lift_lb = strength * size_factors[lift_size] * 30;
    view->over_capacity = view->carried_lb > view->capacity_lb;
    view->heavily_encumbered = view->variant && view->carried_lb > capacity_strength * 10;
    view->encumbered = view->variant && view->carried_lb > capacity_strength * 5;
    view->speed_feet = view->over_capacity ? 5 : view->heavily_encumbered ? BASE_SPEED_FEET - 20
                    : view->encumbered ? BASE_SPEED_FEET - 10 : BASE_SPEED_FEET;
    if (!view->variant && !view->over_capacity && state->actor.ability[TD_STR]<state->actor.armor_strength)
        view->speed_feet-=10;
}

bool td_combat_heavy_load(const TdPlayState *state, const TdEncounter *encounter, int seat)
{
    return !seat && !encounter->fighters[0].form.kind && state->heavy_load;
}

void td_load_refresh_combat(TdPlayState *state, TdEncounter *encounter, bool fresh_turn)
{
    int old_speed = state->speed;
    load_limits(state, &state->combat_load, state->load_size);
    state->speed = state->combat_load.speed_feet / 5;
    state->heavy_load = state->combat_load.heavily_encumbered;
    TdFighter *player = &encounter->fighters[0];
    int remaining = player->remaining;
    if (fresh_turn) remaining = td_fighter_speed(state, encounter, 0);
    else if (!player->form.kind) remaining += state->speed - old_speed;
    player->remaining = remaining > 0 ? remaining : 0;
}

bool td_load_read(TdCampaign *campaign, const TdPlayState *state, TdLoadView *view, int *base_size,
                  TdLoadVisitor visit, void *context, TdError *error)
{
    sqlite3 *db = campaign->db;
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, "SELECT variant,size,(SELECT coalesce(sum(held/unit+(held%unit)/10+(held%unit)%10),0) FROM coin_lot) FROM load_rules WHERE id=1", error)) return false;
    int row = sqlite3_step(statement);
    *view = (TdLoadView){0};
    int size = 0;
    int64_t lots = 0;
    if (row == SQLITE_ROW) {
        lots = sqlite3_column_int64(statement, 2);
        view->variant = sqlite3_column_int(statement, 0) != 0;
        size = sqlite3_column_int(statement, 1);
    }
    sqlite3_finalize(statement);
    if (row != SQLITE_ROW) return td_fail(error, "Could not read carrying rules.");
    if (base_size) *base_size = size;
    int64_t hundredths = (lots + coin_count(state->copper)) * 2;
    view->coin_lb = hundredths / 100.0;
    if (!td_prepare(db, &statement, "SELECT " TD_INVENTORY_COLUMNS " FROM inventory ORDER BY name,id", error))
        return false;
    while ((row = sqlite3_step(statement)) == SQLITE_ROW) {
        TdInventoryItem item;
        td_inventory_read_row(statement, &item);
        double each;
        if (!td_item_weight(campaign->catalog, &item, &each, error)) {
            sqlite3_finalize(statement);
            return false;
        }
        int64_t total = (int64_t)(each * item.quantity * 100 + 0.5);
        hundredths += total;
        if (!each) ++view->unweighed_stacks;
        if (visit) visit(context, item.name, item.quantity, each, total / 100.0);
    }
    sqlite3_finalize(statement);
    if (row != SQLITE_DONE) return td_fail(error, "Could not weigh the inventory.");
    view->carried_lb = hundredths / 100.0;
    load_limits(state, view, size);
    return true;
}

bool td_load_skill_edge(TdCampaign *campaign, const TdActor *actor, TdAbility ability, TdEdge *edge, TdError *error)
{
    sqlite3 *db = campaign->db;
    sqlite3_stmt *statement = NULL;
    const char *sql = "SELECT copper,seconds,concentration_until,concentration_kind,"
                      " (SELECT variant FROM load_rules WHERE id=1) FROM play_state WHERE actor_id=?1";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, actor->id);
    int row = sqlite3_step(statement);
    TdPlayState state = {.actor = *actor};
    bool variant = false;
    if (row == SQLITE_ROW) {
        state.copper = sqlite3_column_int(statement, 0);
        state.seconds = sqlite3_column_int(statement, 1);
        state.concentration_until = sqlite3_column_int(statement, 2);
        state.concentration = sqlite3_column_int(statement, 3);
        variant = sqlite3_column_int(statement, 4) != 0;
    }
    sqlite3_finalize(statement);
    if (row == SQLITE_DONE) return true;
    if (row != SQLITE_ROW) return td_fail(error, "Could not read the purse.");
    if (!td_actor_effect_load(db, actor->id, &state.projected_effect, error)) return false;
    TdConcentration effect = td_active_concentration(&state);
    TdConcentration size_effect = td_size_effect(&state, TD_PLAYER_ACTOR, actor->id);
    bool advantage = *edge == TD_ADVANTAGE || (ability == TD_STR && (effect == TD_BULL_STRENGTH || size_effect == TD_ENLARGED));
    bool disadvantage = *edge == TD_DISADVANTAGE || (ability == TD_STR && size_effect == TD_REDUCED);
    if (variant && !disadvantage) {
        TdLoadView view;
        if (!td_load_read(campaign, &state, &view, NULL, NULL, NULL, error)) return false;
        disadvantage = view.heavily_encumbered;
    }
    *edge = advantage == disadvantage ? TD_NORMAL : advantage ? TD_ADVANTAGE : TD_DISADVANTAGE;
    return true;
}

bool td_load_guarded(const char *action)
{
    return !strcmp(action,"recover-lot") || !strcmp(action,"declare-lot") || !strcmp(action,"settle-lot")
        || !strcmp(action, "recover-drop") || !strcmp(action, "grant-item") || !strcmp(action, "grant-unidentified")
        || !strcmp(action, "trade-buy") || !strcmp(action, "trade-sell")
        || !strcmp(action, "buy") || !strcmp(action, "take-job");
}

bool td_load_action(const char *action)
{
    return !strcmp(action, "encumbrance") || !strcmp(action, "carry-size")
        || !strcmp(action, "lift") || !strcmp(action, "push") || !strcmp(action, "drag");
}

static bool configure(sqlite3 *db, TdPlayDice *dice, bool variant, TdError *error)
{
    const char *target = dice->command->target;
    int value = -1;
    if (variant) {
        if (!strcmp(target, "on")) value = 1;
        if (!strcmp(target, "off")) value = 0;
        if (value < 0) return td_fail(error, "Use encumbrance on or off.");
    } else {
        for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; ++i)
            if (!strcasecmp(target, sizes[i])) value = (int)i;
        if (value < 0) return td_fail(error, "Use carry-size tiny, small, medium, large, huge, or gargantuan.");
    }
    const char *sql = variant ? "UPDATE load_rules SET variant=?1 WHERE id=1"
                              : "UPDATE load_rules SET size=?1 WHERE id=1";
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, sql, error)) return false;
    sqlite3_bind_int(statement, 1, value);
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    if (ok) snprintf(dice->result->message, sizeof dice->result->message,
                     variant ? "Variant encumbrance is %s." : "Your size for carrying is %s.",
                     variant ? (value ? "on" : "off") : sizes[value]);
    return ok;
}

bool td_load_apply(TdCampaign *campaign, const TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    const char *action = dice->command->action;
    if (!strcmp(action, "encumbrance")) return configure(campaign->db, dice, true, error);
    if (!strcmp(action, "carry-size")) return configure(campaign->db, dice, false, error);

    double weight = td_parse_weight(dice->command->target, "lb");
    if (weight < 1) return td_fail(error, "Give a weight of at least 1 lb, for example %s 120.", action);
    TdLoadView view;
    if (!td_load_read(campaign, state, &view, NULL, NULL, NULL, error)) return false;
    bool lifting = !strcmp(action, "lift");
    TdInventoryItem tackle = {0};
    if (lifting && !td_inventory_find(campaign->db, "Block and Tackle", &tackle, error)) return false;
    bool pulley = tackle.id && !tackle.unidentified;
    double limit = lifting ? view.lift_lb * (pulley ? 4 : 1) : view.push_lb;
    if (weight > limit) return td_fail(error, "You can %s at most %.2f lb. %.2f lb does not move.",
                                       pulley ? "hoist" : action, limit, weight);
    char *message = dice->result->message;
    size_t size = sizeof dice->result->message;
    if (pulley && weight > view.lift_lb)
        snprintf(message, size, "You hoist %.2f lb with the block and tackle.", weight);
    else if (view.carried_lb + weight > view.capacity_lb)
        snprintf(message, size, "You %s %.2f lb and can move at 5 feet while handling it.", action, weight);
    else
        snprintf(message, size, "You %s %.2f lb. It is within what you can carry.", action, weight);
    return true;
}
