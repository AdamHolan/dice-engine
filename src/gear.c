/* Wearing and attunement rules and belt effects adapted from Open Game Master
   wear-slots.ts, rest-logic.ts and magic-items.json.
   Copyright (c) 2026 Kaleb Lutterman. See ../OGM-LICENSE. */
#include "game_internal.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

enum { ATTUNEMENT_SLOTS = 3 };

typedef struct {
    const char *name, *slug, *slot;
    TdAbility ability;
    int minimum;
} TdGearDef;

static const TdGearDef gears[] = {
    {"Leather", "leather-armor", "body", TD_DEX, 0},
    {"Belt of Hill Giant Strength", "belt-of-hill-giant-strength", "belt", TD_STR, 21},
    {"Belt of Frost Giant Strength", "belt-of-frost-giant-strength", "belt", TD_STR, 23},
    {"Belt of Stone Giant Strength", "belt-of-stone-giant-strength", "belt", TD_STR, 23},
    {"Belt of Fire Giant Strength", "belt-of-fire-giant-strength", "belt", TD_STR, 25},
    {"Belt of Cloud Giant Strength", "belt-of-cloud-giant-strength", "belt", TD_STR, 27},
    {"Belt of Storm Giant Strength", "belt-of-storm-giant-strength", "belt", TD_STR, 29},
};

/* Mundane weapon profiles use five-foot cells. Zero range means melee.
 * A versatile weapon uses its larger die only in the both-hands slot. */
static const TdWeaponDef weapons[] = {
    // name, damage, count, sides, versatile, range, martial, finesse, light, two-handed
    {"Club", TD_BLUDGEONING,1,4,0,0, false,false,true,false},
    {"Dagger", TD_PIERCING,1,4,0,0, false,true,true,false},
    {"Greatclub", TD_BLUDGEONING,1,8,0,0, false,false,false,true},
    {"Handaxe", TD_SLASHING,1,6,0,0, false,false,true,false},
    {"Javelin", TD_PIERCING,1,6,0,0, false,false,false,false},
    {"Light Hammer", TD_BLUDGEONING,1,4,0,0, false,false,true,false},
    {"Mace", TD_BLUDGEONING,1,6,0,0, false,false,false,false},
    {"Quarterstaff", TD_BLUDGEONING,1,6,8,0, false,false,false,false},
    {"Sickle", TD_SLASHING,1,4,0,0, false,false,true,false},
    {"Spear", TD_PIERCING,1,6,8,0, false,false,false,false},
    {"Shortbow", TD_PIERCING,1,6,0,16, false,false,false,true},
    {"Battleaxe", TD_SLASHING,1,8,10,0, true,false,false,false},
    {"Flail", TD_BLUDGEONING,1,8,0,0, true,false,false,false},
    {"Greataxe", TD_SLASHING,1,12,0,0, true,false,false,true},
    {"Greatsword", TD_SLASHING,2,6,0,0, true,false,false,true},
    {"Longsword", TD_SLASHING,1,8,10,0, true,false,false,false},
    {"Maul", TD_BLUDGEONING,2,6,0,0, true,false,false,true},
    {"Morningstar", TD_PIERCING,1,8,0,0, true,false,false,false},
    {"Rapier", TD_PIERCING,1,8,0,0, true,true,false,false},
    {"Scimitar", TD_SLASHING,1,6,0,0, true,true,true,false},
    {"Shortsword", TD_PIERCING,1,6,0,0, true,true,true,false},
    {"Trident", TD_PIERCING,1,6,8,0, true,false,false,false},
    {"War Pick", TD_PIERCING,1,8,0,0, true,false,false,false},
    {"Warhammer", TD_BLUDGEONING,1,8,10,0, true,false,false,false},
    {"Longbow", TD_PIERCING,1,8,0,30, true,false,false,true},
};

static const TdArmorDef armors[] = {
    {"Padded", TD_LIGHT_ARMOR,11,0,true},
    {"Leather", TD_LIGHT_ARMOR,11,0,false},
    {"Studded Leather", TD_LIGHT_ARMOR,12,0,false},
    {"Hide", TD_MEDIUM_ARMOR,12,0,false},
    {"Chain Shirt", TD_MEDIUM_ARMOR,13,0,false},
    {"Scale Mail", TD_MEDIUM_ARMOR,14,0,true},
    {"Breastplate", TD_MEDIUM_ARMOR,14,0,false},
    {"Half Plate", TD_MEDIUM_ARMOR,15,0,true},
    {"Ring Mail", TD_HEAVY_ARMOR,14,0,true},
    {"Chain Mail", TD_HEAVY_ARMOR,16,13,true},
    {"Splint", TD_HEAVY_ARMOR,17,15,true},
    {"Plate", TD_HEAVY_ARMOR,18,15,true},
    {"Shield", TD_SHIELD_ARMOR,2,0,false},
};

const TdWeaponDef *td_weapon_def(const char *key)
{
    for (size_t i=0; i<sizeof weapons/sizeof weapons[0]; ++i)
        if (!strcasecmp(key,weapons[i].name)) return &weapons[i];
    return NULL;
}

static const TdArmorDef *armor_def(const char *key)
{
    for (size_t i=0; i<sizeof armors/sizeof armors[0]; ++i)
        if (!strcasecmp(key,armors[i].name)) return &armors[i];
    return NULL;
}

bool td_weapon_proficient(const TdActor *actor, const TdWeaponDef *weapon)
{
    if (!weapon || actor->character_class==TD_FIGHTER) return true;
    if (actor->character_class==TD_ROGUE)
        return !weapon->martial || !strcmp(weapon->name,"Rapier") || !strcmp(weapon->name,"Longsword")
            || !strcmp(weapon->name,"Shortsword");
    return !weapon->martial;
}

bool td_armor_proficient(const TdActor *actor, TdArmorKind kind)
{
    return actor->character_class==TD_FIGHTER || kind==TD_LIGHT_ARMOR;
}

int td_equipment_ac(const TdActor *actor, int base)
{
    const TdArmorDef *armor=actor->armor;
    if (armor) {
        int dex=actor->ability[TD_DEX]/2-5;
        if (armor->kind==TD_HEAVY_ARMOR) dex=0;
        if (armor->kind==TD_MEDIUM_ARMOR && dex>2) dex=2;
        base=armor->ac+dex+(actor->style == TD_DEFENSE);
    }
    return base + (actor->shield ? 2 : 0);
}

bool td_gear_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "CREATE TABLE actor_equipment ("
        " item_id INTEGER PRIMARY KEY REFERENCES inventory(id) ON DELETE CASCADE,"
        " actor_id TEXT NOT NULL REFERENCES actor(id) ON DELETE CASCADE,"
        " worn_slot TEXT, attunement INTEGER NOT NULL CHECK(attunement BETWEEN 0 AND 2),"
        " UNIQUE(actor_id,worn_slot));"
        "PRAGMA user_version=16;", error);
}

static const TdGearDef *definition(const char *name, const char *catalog_name)
{
    const char *key = catalog_name[0] ? catalog_name : name;
    size_t length = strlen(key);
    if (length > 3 && key[0] == '+' && key[1] >= '0' && key[1] <= '9' && key[2] == ' ') {
        key += 3;
        length -= 3;
    }
    const char *note = length && key[length - 1] == ')' ? strrchr(key, '(') : NULL;
    if (note) {
        length = (size_t)(note - key);
        while (length && key[length - 1] == ' ') --length;
    }
    for (size_t i = 0; i < sizeof gears / sizeof gears[0]; ++i) {
        if ((length == strlen(gears[i].name) && !strncasecmp(gears[i].name, key, length))
            || (length == strlen(gears[i].slug) && !strncasecmp(gears[i].slug, key, length))) return &gears[i];
    }
    return NULL;
}

bool td_gear_apply_abilities(sqlite3 *db, TdActor *actor, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT i.name,i.catalog_name,e.worn_slot FROM actor_equipment e JOIN inventory i ON i.id=e.item_id"
        " WHERE e.actor_id=?1 AND e.worn_slot IS NOT NULL AND (e.attunement=?2 OR e.worn_slot IN ('body','main','off','both','pair')) AND i.unidentified=0";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, actor->id);
    actor->wearing_leather = actor->shield = actor->two_handed = actor->armor_stealth = false;
    actor->armor_strength = 0;
    actor->main_hand = actor->off_hand = NULL;
    actor->armor = NULL;
    sqlite3_bind_int(statement, 2, TD_ATTUNED);
    int row;
    while ((row = sqlite3_step(statement)) == SQLITE_ROW) {
        const char *name=td_column_text(statement,0), *catalog=td_column_text(statement,1);
        const char *key=*catalog ? catalog : name, *slot=td_column_text(statement,2);
        const TdGearDef *def=definition(name,catalog);
        if (!strcmp(slot,"body")) {
            actor->wearing_leather = def && !def->minimum;
            actor->armor = armor_def(actor->wearing_leather ? "Leather" : key);
            if (actor->armor) {
                actor->armor_strength=actor->armor->strength;
                actor->armor_stealth=actor->armor->stealth;
            }
        } else if (!strcmp(slot,"pair")) {
            actor->main_hand = actor->off_hand = td_weapon_def(key);
        } else if (!strcmp(slot,"off")) {
            actor->shield=!strcasecmp(key,"Shield");
            actor->off_hand=td_weapon_def(key);
        } else if (!strcmp(slot,"main") || !strcmp(slot,"both")) {
            actor->main_hand=td_weapon_def(key);
            actor->two_handed=!strcmp(slot,"both");
        } else if (def && !strcmp(slot,def->slot) && actor->ability[def->ability]<def->minimum)
            actor->ability[def->ability]=def->minimum;
    }
    sqlite3_finalize(statement);
    return row == SQLITE_DONE || td_fail(error, "Could not read the actor's worn magic items.");
}

bool td_gear_action(const char *action)
{
    return !strcmp(action, "equip-off") || !strcmp(action, "equip-two")
        || !strcmp(action, "equip") || !strcmp(action, "unequip")
        || !strcmp(action, "attune") || !strcmp(action, "unattune");
}

typedef struct {
    bool equipped, main, slot_used, duplicate_attunement;
    TdAttunement attunement;
    int reserved;
} TdGearStatus;

static bool gear_status(sqlite3 *db, const TdActor *actor, sqlite3_int64 item_id,
                        const TdGearDef *def, TdGearStatus *status, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT i.id,i.name,i.catalog_name,e.worn_slot,e.attunement"
        " FROM actor_equipment e JOIN inventory i ON i.id=e.item_id WHERE e.actor_id=?1";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, actor->id);
    *status = (TdGearStatus){0};
    int row;
    while ((row = sqlite3_step(statement)) == SQLITE_ROW) {
        const char *slot = td_column_text(statement, 3);
        TdAttunement attunement = sqlite3_column_int(statement, 4);
        if (sqlite3_column_int64(statement, 0) == item_id) {
            status->equipped = slot != NULL;
            status->main = slot && !strcmp(slot,"main");
            status->attunement = attunement;
        } else {
            if (slot && !strcmp(slot, def->slot)) status->slot_used = true;
            if (attunement != TD_UNATTUNED) {
                ++status->reserved;
                if (definition(td_column_text(statement, 1), td_column_text(statement, 2)) == def)
                    status->duplicate_attunement = true;
            }
        }
    }
    sqlite3_finalize(statement);
    return row == SQLITE_DONE || td_fail(error, "Could not read equipment and attunement slots.");
}

static bool save_gear(sqlite3 *db, const TdActor *actor, sqlite3_int64 id, const char *slot,
                      TdAttunement attunement, TdError *error)
{
    bool remove = !slot && attunement == TD_UNATTUNED;
    const char *sql = remove ? "DELETE FROM actor_equipment WHERE item_id=?1 AND actor_id=?2"
        : "INSERT INTO actor_equipment(item_id,actor_id,worn_slot,attunement) VALUES(?1,?2,?3,?4)"
          " ON CONFLICT(item_id) DO UPDATE SET worn_slot=excluded.worn_slot,attunement=excluded.attunement"
          " WHERE actor_id=excluded.actor_id";
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, sql, error)) return false;
    sqlite3_bind_int64(statement, 1, id);
    td_bind_text(statement, 2, actor->id);
    if (!remove) {
        if (slot) td_bind_text(statement, 3, slot);
        sqlite3_bind_int(statement, 4, attunement);
    }
    bool ok = td_step_done(db, statement, error) && (sqlite3_changes(db) == 1
        || td_fail(error, "Could not update this actor's equipment."));
    sqlite3_finalize(statement);
    return ok;
}

bool td_start_leather(sqlite3 *db, const TdActor *actor, TdError *error)
{
    TdInventoryItem item;
    if (!td_inventory_find(db, "Leather", &item, error)) return false;
    return item.id && save_gear(db, actor, item.id, "body", TD_UNATTUNED, error);
}

static bool equip_mundane(sqlite3 *db, const TdActor *actor, const TdInventoryItem *item,
                          const TdWeaponDef *weapon, const TdArmorDef *armor,
                          const char *action, TdPlayDice *dice, TdError *error)
{
    bool off=!strcmp(action,"equip-off"), both=!strcmp(action,"equip-two");
    bool remove=!strcmp(action,"unequip");
    if (!remove && !off && !both && strcmp(action,"equip"))
        return td_fail(error,"This item needs no attunement.");
    if (off && (!weapon || !weapon->light)) return td_fail(error,"Select a light off-hand weapon.");
    if (both && (!weapon || !weapon->versatile)) return td_fail(error,"Select a versatile weapon.");
    const char *slot = armor ? (armor->kind==TD_SHIELD_ARMOR ? "off" : "body")
                     : off ? "off" : both || weapon->two_handed ? "both" : "main";
    TdGearDef def={.slot=slot};
    TdGearStatus status;
    if (!gear_status(db,actor,item->id,&def,&status,error)) return false;
    if (remove) {
        if (!status.equipped) return td_fail(error,"That item is not equipped.");
    } else {
        if (armor && !td_armor_proficient(actor,armor->kind))
            return td_fail(error,"This armor requires training.");
        /* A stack has one persistent slot. Pair reserves two of its units. */
        bool pair = off && status.main && item->quantity >= 2;
        if (pair) slot = "pair";
        if ((!armor || armor->kind == TD_SHIELD_ARMOR) &&
            ((off || armor) ? (actor->off_hand || actor->shield) : actor->main_hand != NULL))
            return td_fail(error,"That hand is already occupied.");
        if ((status.equipped && !pair) || status.slot_used) return td_fail(error,"Unequip the current item first.");
        if (!strcmp(slot,"both") && (actor->main_hand || actor->off_hand || actor->shield))
            return td_fail(error,"Free both hands first.");
        if (strcmp(slot,"body") && actor->two_handed) return td_fail(error,"Both hands are occupied.");
    }
    if (!save_gear(db,actor,item->id,remove ? NULL : slot,TD_UNATTUNED,error)) return false;
    snprintf(dice->result->message,sizeof dice->result->message,
             remove ? "You unequip %s." : "You equip %s.",item->name);
    return true;
}

bool td_fighter_kit(sqlite3 *db, const TdActor *actor, TdError *error)
{
    static const struct { const char *name, *slot; int count; } kit[] = {
        {"Chain Mail","body",1},{"Longsword","main",1},{"Shield","off",1},{"Handaxe",NULL,2},
        {"Backpack",NULL,1},{"Bedroll",NULL,1},{"Mess Kit",NULL,1},{"Tinderbox",NULL,1},
        {"Torch",NULL,10},{"Rations (1 day)",NULL,10},{"Waterskin",NULL,1},{"Rope, Hempen (50 feet)",NULL,1}
    };
    for (size_t i=0; i<sizeof kit/sizeof kit[0]; ++i) {
        if (!td_add_inventory_quantity(db,kit[i].name,kit[i].count,error)) return false;
        if (kit[i].slot) {
            TdInventoryItem item;
            if (!td_inventory_find(db,kit[i].name,&item,error) || !item.id
                || !save_gear(db,actor,item.id,kit[i].slot,TD_UNATTUNED,error)) return false;
        }
    }
    return true;
}

bool td_gear_apply(sqlite3 *db, const TdActor *actor, TdPlayDice *dice, TdError *error)
{
    const char *action = dice->command->action;
    const char *target = dice->command->target;
    if (!target[0]) return td_fail(error, "Name the item you want to %s.", action);
    TdInventoryItem item;
    if (!td_inventory_find(db, target, &item, error)) return false;
    if (!item.id) return td_fail(error, "You are not carrying that item.");
    if (item.unidentified) return td_fail(error, "Identify that item before changing its gear state.");
    const TdGearDef *def = definition(item.name, item.catalog_name);
    const char *key=*item.catalog_name ? item.catalog_name : item.name;
    const TdWeaponDef *weapon=td_weapon_def(key);
    const TdArmorDef *armor=armor_def(key);
    if (!def && (weapon || armor)) return equip_mundane(db,actor,&item,weapon,armor,action,dice,error);
    if (!def || !strcmp(action,"equip-off") || !strcmp(action,"equip-two"))
        return td_fail(error,"Unsupported equipment or grip.");

    if (!def->minimum && !strcmp(action, "attune")) return td_fail(error, "Leather needs no attunement.");
    TdGearStatus status;
    if (!gear_status(db, actor, item.id, def, &status, error)) return false;
    const char *message;
    if (!strcmp(action, "equip")) {
        if (status.equipped) return td_fail(error, "You are already wearing that item.");
        if (status.slot_used) return td_fail(error, "Take off the item you are wearing first.");
        status.equipped = true;
        message = "You put on %s.";
    } else if (!strcmp(action, "unequip")) {
        if (!status.equipped) return td_fail(error, "You are not wearing that item.");
        status.equipped = false;
        message = "You take off %s.";
    } else if (!strcmp(action, "attune")) {
        if (status.attunement != TD_UNATTUNED) return td_fail(error, "This item already has an attunement or is waiting for a rest.");
        if (status.duplicate_attunement) return td_fail(error, "You can attune to only one copy of %s.", def->name);
        if (status.reserved >= ATTUNEMENT_SLOTS) return td_fail(error, "All three attunement slots are reserved.");
        status.attunement = TD_ATTUNING;
        message = "You prepare to attune to %s. Finish a rest to complete it.";
    } else {
        if (status.attunement == TD_UNATTUNED) return td_fail(error, "You have no attunement to end for that item.");
        status.attunement = TD_UNATTUNED;
        message = "You end your attunement to %s.";
    }
    if (!save_gear(db, actor, item.id, status.equipped ? def->slot : NULL, status.attunement, error)) return false;
    snprintf(dice->result->message, sizeof dice->result->message, message, item.name);
    return true;
}

bool td_gear_finish_attunement(sqlite3 *db, const TdActor *actor, TdGameResult *result, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql = "UPDATE actor_equipment SET attunement=?2 WHERE actor_id=?1 AND attunement=?3";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, actor->id);
    sqlite3_bind_int(statement, 2, TD_ATTUNED);
    sqlite3_bind_int(statement, 3, TD_ATTUNING);
    bool ok = td_step_done(db, statement, error);
    int count = sqlite3_changes(db);
    sqlite3_finalize(statement);
    if (ok && count) {
        size_t used = strlen(result->message);
        snprintf(result->message + used, sizeof result->message - used,
                 " You complete %d attunement%s.", count, count == 1 ? "" : "s");
    }
    return ok;
}
