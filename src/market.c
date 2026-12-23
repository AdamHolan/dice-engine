#include "game_internal.h"

#include <stdio.h>
#include <string.h>

bool td_market_migrate(sqlite3 *db, TdError *error)
{
    const char *schema =
        "ALTER TABLE delivery_job ADD offer_from INTEGER NOT NULL DEFAULT 0 CHECK(offer_from>=0);"
        "CREATE TABLE market_vendor ("
        " npc_id TEXT PRIMARY KEY REFERENCES npc_combatant(id), location TEXT NOT NULL REFERENCES world_record(id),"
        " opens INTEGER NOT NULL CHECK(opens BETWEEN 0 AND 23),"
        " closes INTEGER NOT NULL CHECK(closes BETWEEN 1 AND 24 AND closes>opens));"
        "CREATE TABLE market_stock ("
        " vendor TEXT NOT NULL REFERENCES market_vendor(npc_id), id TEXT NOT NULL, name TEXT NOT NULL,"
        " price INTEGER NOT NULL CHECK(price BETWEEN 1 AND 10000),"
        " buys_for INTEGER NOT NULL CHECK(buys_for>=0 AND buys_for<price),"
        " quantity INTEGER NOT NULL CHECK(quantity BETWEEN 0 AND 2147483647), PRIMARY KEY(vendor,id));";
    const char *places =
        "INSERT INTO world_record(id,kind,title,gm_only,body)"
        " SELECT 'location/native/gate-market','location','Gate Market',0,"
        " json_object('name','Gate Market','layoutDescription',"
        " 'Just inside the gate, canvas stalls line a broad stretch of the outer ring."
        " Chandlers trim wicks under their awnings and a provisions seller weighs dried apples."
        " Teamsters bring invoices to a board beside the lane into the yard.',"
        " 'connections',json_array('Treedale South Gate','Carters'' Yard'))"
        " WHERE EXISTS (SELECT 1 FROM world_record WHERE id='location/native/treedale-south-gate')"
        " AND NOT EXISTS (SELECT 1 FROM world_record WHERE kind='location' AND title IN ('Gate Market','Carters'' Yard'));"
        "INSERT INTO world_record(id,kind,title,gm_only,body)"
        " SELECT 'location/native/carters-yard','location','Carters'' Yard',0,"
        " json_object('name','Carters'' Yard','layoutDescription',"
        " 'Grain wagons stand axle to axle between warehouses. Drivers read the chalked bay numbers"
        " while clerks match sacks and barrels to manifests. Beyond the sheds, the roofs rise toward the Great Oak.',"
        " 'connections',json_array('Gate Market'))"
        " WHERE EXISTS (SELECT 1 FROM world_record WHERE id='location/native/gate-market');"
        "UPDATE world_record SET body=json_insert(body,'$.connections[#]','Gate Market')"
        " WHERE id='location/native/treedale-south-gate'"
        " AND EXISTS (SELECT 1 FROM world_record WHERE id='location/native/gate-market');";
    const char *people =
        "WITH residents(id,name) AS (VALUES ('nell','Nell Briar'),('orren','Orren Pike'),"
        " ('gate-factor','Ione Vetch'),('yard-porter','Tern Ash'))"
        " INSERT OR IGNORE INTO npc_combatant"
        " (id,name,location_id,hp,max_hp,base_ac,dexterity,attack,damage_sides,damage_bonus,"
        " slots_one,slots_three,armor_until,caster,rat,goal)"
        " SELECT r.id,r.name,w.id,4,4,10,0,2,4,0,0,0,0,0,0,0 FROM residents r"
        " JOIN world_record w ON w.id='location/native/gate-market';"
        "INSERT INTO market_vendor(npc_id,location,opens,closes)"
        " SELECT id,location_id,6,18 FROM npc_combatant"
        " WHERE location_id='location/native/gate-market'"
        " AND ((id='nell' AND name='Nell Briar') OR (id='orren' AND name='Orren Pike'));"
        "WITH goods(vendor,id,name,price,bid,qty) AS (VALUES"
        " ('nell','ration','Trail ration',5,2,4), ('nell','blanket','Wool blanket',20,10,1),"
        " ('orren','torch','Torch',2,1,3), ('orren','oil','Flask of lantern oil',10,5,2))"
        " INSERT INTO market_stock SELECT g.vendor,g.id,g.name,g.price,g.bid,g.qty"
        " FROM goods g JOIN market_vendor v ON v.npc_id=g.vendor;"
        "INSERT OR IGNORE INTO npc_purse(npc_id,copper) SELECT npc_id,40 FROM market_vendor;"
        "INSERT OR IGNORE INTO npc_purse(npc_id,copper)"
        " SELECT id,36 FROM npc_combatant"
        " WHERE id='gate-factor' AND name='Ione Vetch' AND location_id='location/native/gate-market';";
    const char *job =
        "INSERT OR IGNORE INTO delivery_job(id,title,issuer,rival,origin,destination,reward,offer_from,offer_until)"
        " SELECT 'gate-manifest','Carry the grain manifest',issuer.id,rival.id,issuer.location_id,yard.id,"
        " 18,86400+6*3600,86400+7*3600 FROM npc_combatant issuer"
        " JOIN npc_purse funds ON funds.npc_id=issuer.id AND funds.copper>=18"
        " JOIN npc_combatant rival ON rival.id='yard-porter' AND rival.name='Tern Ash'"
        " JOIN world_record yard ON yard.id='location/native/carters-yard'"
        " WHERE issuer.id='gate-factor' AND issuer.name='Ione Vetch'"
        " AND issuer.location_id='location/native/gate-market' AND rival.location_id=issuer.location_id;";
    if (!td_execute(db, schema, error) || !td_execute(db, places, error) || !td_execute(db, people, error)
        || !td_execute(db, job, error)) return false;
    if (sqlite3_changes(db) && !td_execute(db, "UPDATE npc_purse SET copper=copper-18 WHERE npc_id='gate-factor'",
                                          error)) return false;
    return td_game_advance_saved_clock(db, error) && td_execute(db, "PRAGMA user_version=11", error);
}

/* Optional workshop NPC shop. Called inside npc-add, never on resume.
 * Stock tuples are [id, carried name, price cp, bid cp, units]. */
bool td_market_seed(TdCampaign *campaign, const TdNpc *npc, const char *location, TdError *error)
{
    sqlite3 *db=campaign->db;
    sqlite3_stmt *spec=NULL, *write=NULL;
    const char *sql=
        "WITH sellers AS (SELECT n.value->'$.treedaleShop' AS s,n.value->>'$.location' AS place"
        " FROM workshop,json_each(document,'$.npcs') n WHERE n.type='object'"
        " AND n.value->>'$.ref'=?1 AND json_type(n.value,'$.treedaleShop') IS NOT NULL)"
        " SELECT s,place, json_type(s)='object' AND instr(s,'\\u0000')=0"
        " AND (SELECT count(*) FROM json_each(s))=4"
        " AND json_type(s,'$.opens')='integer' AND json_type(s,'$.closes')='integer'"
        " AND s->>'$.opens' < s->>'$.closes' AND json_type(s,'$.copper')='integer'"
        " AND s->>'$.copper' BETWEEN 0 AND 1000000 AND json_type(s,'$.stock')='array'"
        " AND json_array_length(s,'$.stock') BETWEEN 1 AND 64"
        " AND (SELECT count(DISTINCT lower(value->>1)) FROM json_each(s,'$.stock'))=json_array_length(s,'$.stock')"
        " FROM sellers";
    if (!td_prepare(db,&spec,sql,error)) return false;
    td_bind_text(spec,1,npc->id);
    int rc=sqlite3_step(spec);
    if (rc==SQLITE_DONE) {
        sqlite3_finalize(spec);
        return true;
    }
    bool ok=rc==SQLITE_ROW && sqlite3_column_int(spec,2)
        && !strcmp(location,td_column_text(spec,1));
    const char *data=ok ? td_column_text(spec,0) : NULL;
    if (ok) ok=td_prepare(db,&write,
        "INSERT INTO market_vendor(npc_id,location,opens,closes) VALUES(?1,?2,?3->>'$.opens',?3->>'$.closes')",error);
    if (ok) {
        td_bind_text(write,1,npc->id);
        td_bind_text(write,2,npc->location_id);
        td_bind_text(write,3,data);
        ok=td_step_done(db,write,error);
    }
    sqlite3_finalize(write);
    write=NULL;
    if (ok) ok=td_prepare(db,&write,"INSERT INTO npc_purse(npc_id,copper) VALUES(?1,?2->>'$.copper')",error);
    if (ok) {
        td_bind_text(write,1,npc->id);
        td_bind_text(write,2,data);
        ok=td_step_done(db,write,error);
    }
    sqlite3_finalize(write);
    write=NULL;
    sqlite3_stmt *rows=NULL;
    if (ok) ok=td_prepare(db,&rows,
        "SELECT value->>0,value->>1,value->>2,value->>3,value->>4,"
        " type='array' AND json_array_length(value)=5 AND json_type(value,'$[0]')='text'"
        " AND json_type(value,'$[1]')='text' AND json_type(value,'$[2]')='integer'"
        " AND json_type(value,'$[3]')='integer' AND json_type(value,'$[4]')='integer'"
        " FROM json_each(?1,'$.stock')",error)
        && td_prepare(db,&write,"INSERT INTO market_stock(vendor,id,name,price,buys_for,quantity) VALUES(?1,?2,?3,?4,?5,?6)",error);
    if (ok) td_bind_text(rows,1,data);
    while (ok && (rc=sqlite3_step(rows))==SQLITE_ROW) {
        const char *id=td_column_text(rows,0), *name=td_column_text(rows,1);
        if (!sqlite3_column_int(rows,5) || !td_valid_id(id) || !*name || strlen(name)>TD_MAX_NAME) {
            ok=false;
            break;
        }
        /* Bundled ammo is sold back by individual round using the shared
         * tariff. Reject a conflicting posted bid or a nonstandard bundle. */
        TdAmmo ammo=td_ammo_read(name,"");
        int bid=sqlite3_column_int(rows,3);
        if (ammo.named_count && (ammo.bonus || ammo.named_count!=ammo.rounds_per_bundle
            || (bid && bid!=td_ammo_price(ammo,ammo.named_count,true)))) {
            ok=false;
            break;
        }
        TdInventoryItem item={0};
        double weight;
        strcpy(item.name,name);
        if (!td_item_weight(campaign->catalog,&item,&weight,error) || weight<=0) {
            ok=false;
            break;
        }
        td_bind_text(write,1,npc->id);
        for (int i=0;i<5;i++) sqlite3_bind_value(write,i+2,sqlite3_column_value(rows,i));
        ok=td_step_done(db,write,error);
        sqlite3_reset(write);
    }
    sqlite3_finalize(rows);
    sqlite3_finalize(write);
    ok=ok && rc==SQLITE_DONE && sqlite3_step(spec)==SQLITE_DONE;
    sqlite3_finalize(spec);
    return ok || td_fail(error,"Invalid workshop shop for %s.",npc->id);
}

/* Shop reads and trades use the same check for hours and the vendor's presence. */
static bool shop_rows(sqlite3 *db, sqlite3_stmt **statement, const char *vendor, const char *item, TdError *error)
{
    const char *sql =
        "SELECT n.id,n.name,s.id,s.name,s.price,s.buys_for,s.quantity,v.opens,v.closes,"
        " (p.seconds/3600%24>=v.opens AND p.seconds/3600%24<v.closes AND n.hp>0 AND n.petrified=0 AND n.location_id=v.location"
        " AND NOT EXISTS (SELECT 1 FROM npc_journey j WHERE j.npc_id=n.id AND j.travelling=1)),"
        " v.markup,COALESCE(h.steps,0),v.size,h.actor_id IS NOT NULL,"
        " EXISTS(SELECT 1 FROM market_haggle deception WHERE deception.vendor=v.npc_id AND deception.skill='deception')"
        " FROM play_state p JOIN market_vendor v ON v.location=p.location_id"
        " JOIN npc_combatant n ON n.id=v.npc_id JOIN market_stock s ON s.vendor=v.npc_id"
        " LEFT JOIN market_haggle h ON h.vendor=v.npc_id AND h.actor_id=p.actor_id"
        " WHERE (?1='' OR n.id=?1) AND (?2='' OR s.id=?2) ORDER BY n.id,s.id";
    if (!td_prepare(db, statement, sql, error)) return false;
    td_bind_text(*statement, 1, vendor);
    td_bind_text(*statement, 2, item);
    return true;
}

static int counter_price(sqlite3_stmt *statement)
{
    int percent = td_shop_markup(sqlite3_column_int(statement, 10), sqlite3_column_int(statement, 11));
    return td_shop_asking_price(sqlite3_column_int(statement, 4), percent);
}

bool td_game_shops(TdCampaign *campaign, TdShopVisitor visit, void *context, TdError *error)
{
    sqlite3 *db = campaign->db;
    sqlite3_stmt *statement = NULL;
    if (!shop_rows(db, &statement, "", "", error)) return false;
    int row;
    while ((row = sqlite3_step(statement)) == SQLITE_ROW) {
        TdAmmo ammo = td_ammo_read(td_column_text(statement, 3), "");
        int bundle = ammo.bonus ? 0 : ammo.named_count;
        int quantity = sqlite3_column_int(statement, 6);
        TdShopItemView item = {
            .vendor_id = td_column_text(statement, 0), .vendor = td_column_text(statement, 1),
            .item_id = td_column_text(statement, 2), .item = td_column_text(statement, 3),
            .price_copper = counter_price(statement), .buys_for_copper = sqlite3_column_int(statement, 5),
            .stock = bundle ? quantity / bundle : quantity, .opens_hour = sqlite3_column_int(statement, 7),
            .rounds_per_bundle = bundle, .loose_rounds = bundle ? quantity % bundle : 0,
            .closes_hour = sqlite3_column_int(statement, 8), .open = sqlite3_column_int(statement, 9) != 0,
        };
        visit(context, &item);
    }
    bool ok = row == SQLITE_DONE || td_fail(error, "Could not read market stock: %s", sqlite3_errmsg(db));
    sqlite3_finalize(statement);
    return ok;
}

bool td_market_scene(sqlite3 *db, const TdPlayState *state, TdGameView *view, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql = "SELECT EXISTS(SELECT 1 FROM delivery_job WHERE origin=?1)"
                      " FROM market_vendor WHERE location=?1 LIMIT 1";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, state->location_id);
    int row = sqlite3_step(statement);
    bool jobs = row == SQLITE_ROW && sqlite3_column_int(statement, 0);
    sqlite3_finalize(statement);
    if (row == SQLITE_ROW) {
        size_t used = strlen(view->description);
        snprintf(view->description + used, sizeof view->description - used,
                 "%s", jobs ? " Type shops for stall stock and jobs for the work board."
                            : " Type shops for stock and prices.");
        return true;
    }
    return row == SQLITE_DONE || td_fail(error, "Could not read the local stalls.");
}

static bool read_trade_id(const char **text, char *id)
{
    const char *start = *text + strspn(*text, " \t");
    size_t length = strcspn(start, " \t");
    if (!length || length > TD_MAX_ACTOR_ID) return false;
    memcpy(id, start, length);
    id[length] = '\0';
    *text = start + length;
    return td_valid_id(id);
}

static bool trade_target(const char *text, char *vendor, char *item, int *count)
{
    if (!read_trade_id(&text, vendor) || !read_trade_id(&text, item)) return false;
    text += strspn(text, " \t");
    *count = 1;
    if (!text[0]) return true;
    size_t digits = strspn(text, "0123456789");
    const char *tail = text + digits;
    return digits > 0 && digits <= 2 && !tail[strspn(tail, " \t")]
        && sscanf(text, "%2d", count) == 1 && *count > 0;
}

static bool transfer_stock(sqlite3 *db, const char *vendor, const char *item, int delta, TdError *error)
{
    sqlite3_stmt *statement = NULL;
    const char *sql = "UPDATE market_stock SET quantity=quantity+?3 WHERE vendor=?1 AND id=?2";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, vendor);
    td_bind_text(statement, 2, item);
    sqlite3_bind_int(statement, 3, delta);
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    return ok;
}

static bool haggle(sqlite3 *db, const TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    const char *target = dice->command->target;
    char vendor[TD_MAX_ACTOR_ID + 1], skill[TD_MAX_ACTOR_ID + 1] = "persuasion";
    if (!read_trade_id(&target, vendor)) return td_fail(error, "Use haggle VENDOR_ID [SKILL].");
    if (target[strspn(target, " \t")] && !read_trade_id(&target, skill)) {
        return td_fail(error, "Use haggle VENDOR_ID [SKILL].");
    }
    bool intimidate = !strcmp(skill, "intimidation");
    bool deceive = !strcmp(skill, "deception");
    if (target[strspn(target, " \t")] || (!intimidate && !deceive && strcmp(skill, "persuasion"))) {
        return td_fail(error, "Haggle with Persuasion, Intimidation, or Deception.");
    }
    sqlite3_stmt *statement = NULL;
    if (!shop_rows(db, &statement, vendor, "", error)) return false;
    int row = sqlite3_step(statement);
    bool open = false, tried = false, lied_to = false;
    int markup = 100, size = 3;
    if (row == SQLITE_ROW) {
        open = sqlite3_column_int(statement, 9) != 0;
        markup = sqlite3_column_int(statement, 10);
        size = sqlite3_column_int(statement, 12);
        tried = sqlite3_column_int(statement, 13) != 0;
        lied_to = sqlite3_column_int(statement, 14) != 0;
    }
    sqlite3_finalize(statement);
    if (row == SQLITE_DONE || !open) return td_fail(error, "There is no open stall by that ID here.");
    if (row != SQLITE_ROW) return td_fail(error, "Could not read the stall.");
    if (tried) return td_fail(error, "You have already haggled with this stallkeeper.");
    if (deceive && lied_to) return td_fail(error, "This stallkeeper has already been deceived.");
    TdEdge edge = TD_NORMAL;
    int skill_id = td_skill_find(skill);
    if (!td_contagion_skill_edge(db, state->actor.id, td_skill_ability(skill_id), &edge, error)) return false;
    int face = td_play_d20(dice, edge, error);
    if (!face) return false;
    static const int difficulty[] = {17, 15, 13, 12};
    int dc = difficulty[size];
    int total = face + td_skill_modifier(&state->actor, skill_id);
    int steps = total >= dc ? -1 : dc - total < 5 ? 0 : intimidate ? 2 : 1;
    if (!td_prepare(db, &statement, "INSERT INTO market_haggle VALUES(?1,?2,?3,?4)", error)) return false;
    td_bind_text(statement, 1, vendor);
    td_bind_text(statement, 2, state->actor.id);
    sqlite3_bind_int(statement, 3, steps);
    td_bind_text(statement, 4, skill);
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    if (!ok) return false;
    snprintf(dice->result->message, sizeof dice->result->message,
             "Haggle using %s: %d against DC %d. Your asking prices now use %d%% of list.",
             skill, total, dc, td_shop_markup(markup, steps));
    return true;
}

bool td_market_trade(TdCampaign *campaign, TdPlayState *state, TdPlayDice *dice, bool *handled, TdError *error)
{
    sqlite3 *db = campaign->db;
    if (!strcmp(dice->command->action, "haggle")) {
        *handled = true;
        return haggle(db, state, dice, error);
    }
    bool sell = !strcmp(dice->command->action, "sell");
    if (!sell && strcmp(dice->command->action, "buy")) return true;
    sqlite3_stmt *statement = NULL;
    if (!shop_rows(db, &statement, "", "", error)) return false;
    int row = sqlite3_step(statement);
    sqlite3_finalize(statement);
    if (row == SQLITE_DONE) return sell ? td_fail(error, "There are no market stalls here.") : true;
    if (row != SQLITE_ROW) return td_fail(error, "Could not read the local stalls.");
    *handled = true;
    char vendor[TD_MAX_ACTOR_ID + 1], item[TD_MAX_ACTOR_ID + 1];
    int count;
    if (!trade_target(dice->command->target, vendor, item, &count)) {
        return td_fail(error, "Use %s VENDOR_ID ITEM_ID [QUANTITY]. Type shops for the IDs.", sell ? "sell" : "buy");
    }
    if (!shop_rows(db, &statement, vendor, item, error)) return false;
    row = sqlite3_step(statement);
    char name[TD_MAX_NAME + 1], goods[TD_MAX_NAME + 1];
    int unit = 0, stock = 0;
    bool open = false;
    if (row == SQLITE_ROW) {
        snprintf(name, sizeof name, "%s", td_column_text(statement, 1));
        snprintf(goods, sizeof goods, "%s", td_column_text(statement, 3));
        unit = sell ? sqlite3_column_int(statement, 5) : counter_price(statement);
        stock = sqlite3_column_int(statement, 6);
        open = sqlite3_column_int(statement, 9) != 0;
    }
    sqlite3_finalize(statement);
    if (row == SQLITE_DONE) return td_fail(error, "That vendor does not trade that item here.");
    if (row != SQLITE_ROW) return td_fail(error, "Could not read that stall's stock.");
    if (!open) return td_fail(error, "%s's stall is closed.", name);
    if (!unit) return td_fail(error, "%s does not buy that item.", name);
    TdAmmo ammo = td_ammo_read(goods, "");
    int bundle = ammo.bonus ? 0 : ammo.named_count;
    int stock_change = !sell && bundle ? count * bundle : count;
    int price = sell && bundle ? td_ammo_price(ammo, count, true) : unit * count;
    int shelf = !sell && bundle ? stock / bundle : stock;
    if (!sell && shelf < count) return td_fail(error, "%s has only %d of that item in stock.", name, shelf);
    if (!sell && state->copper < price) return td_fail(error, "You need %d cp to make that purchase.", price);
    if (!td_player_coins(state, sell ? price : -price, "You cannot afford that purchase.", error)
        || !td_npc_coins(db, vendor, sell ? -price : price, "The stallkeeper cannot cover that payment.", error)
        || !transfer_stock(db, vendor, item, sell ? stock_change : -stock_change, error)) return false;
    TdInventoryItem merchandise = {.quantity = count};
    snprintf(merchandise.name, sizeof merchandise.name, "%s", goods);
    if (sell && bundle && !td_ammo_normalize(&merchandise, true, error)) return false;
    bool moved = sell ? td_inventory_take(db, merchandise.name, count, "You do not have that quantity to sell.", error)
        : td_load_stamp(campaign->catalog, &merchandise, error) && td_inventory_add(db, &merchandise, error);
    if (!moved) return false;
    snprintf(dice->result->message, sizeof dice->result->message,
             "You %s %d x %s %s %s for %d cp.", sell ? "sell" : "buy", count,
             merchandise.name, sell ? "to" : "from", name, price);
    return true;
}
