/* Zero-time corrections. Only the private adapter dispatches this transaction.
 * No ordinary game action, rest, damage, tick or turn-end hook is simulated. */
#include "game_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static bool stack(TdCampaign *campaign, const TdPlayState *s, const char *name, int count,
                  TdInventoryItem *item, TdError *error)
{
    sqlite3 *db=campaign->db;
    /* The normal inventory lookup can resolve aliases and choose a first row.
     * An absolute correction must identify one unambiguous, known stack. */
    sqlite3_stmt *row = NULL;
    if (!td_prepare(db,&row,"SELECT count(*) FROM inventory WHERE name=?1 COLLATE NOCASE"
                            " OR catalog_name=?1 COLLATE NOCASE",error)) return false;
    td_bind_text(row,1,name);
    bool ok = sqlite3_step(row)==SQLITE_ROW && sqlite3_column_int(row,0)<=1;
    sqlite3_finalize(row);
    if (!ok || !td_inventory_find(db,name,item,error)) return false;
    if (item->unidentified || (item->id && strcasecmp(name,item->name))
        || (s->profile && s->profile->vessel && !strcasecmp(s->profile->vessel,name))
        || (s->pocket.item && item->id==s->pocket.item)) return false;
    if (count < 0) return item->id != 0;
    if (count > 999 || item->treasure || td_ammo_read(name,item->catalog_name).named_count)
        return false;
    if (count > item->quantity) {
        double weight;
        if (!item->id) strcpy(item->name,name);
        if (!td_item_weight(campaign->catalog,item,&weight,error) || weight<=0) return false;
    }
    if (!item->id) return count && td_add_inventory_quantity(db,name,count,error);
    if (count < item->quantity)
        return td_inventory_take_row(db,item,item->quantity-count,error);
    if (count == item->quantity) return true;
    item->quantity = count-item->quantity;
    return td_inventory_add(db,item,error);
}

static bool resource(TdPlayState *s, const char *op, const char *key, int n)
{
    if (!strcmp(op,"slot")) {
        if (strlen(key)!=1 || *key<'1' || *key>'9' || !s->caster_loadout) return false;
        int i = *key-'1';
        TdPlayState full = *s;
        td_refill_spell_slots(&full);
        if (!full.spell_slots[i] || n>full.spell_slots[i]) return false;
        s->spell_slots[i]=n;
    } else if (!strcmp(op,"grant")) {
        unsigned bit=td_grant_bit(s,key);
        if (!bit || n>1) return false;
        if (n) s->spent_grants &= ~bit;
        else s->spent_grants |= bit;
    } else if (strcmp(key,"-")) return false;
    else if (!strcmp(op,"hp") && n && s->hp && n<=s->max_hp) s->hp=n;
    else if (!strcmp(op,"cp") && n<=1000000) s->copper=n;
    else if (!strcmp(op,"hit-dice") && n<=s->actor.level) s->hit_dice=n;
    else if (!strcmp(op,"second-wind") && n<=1 && s->actor.character_class==TD_FIGHTER)
        s->second_wind_spent=!n;
    else if (!strcmp(op,"action-surge") && n<=1 && td_has_action_surge(&s->actor))
        s->action_surge_spent=!n;
    else return false;
    return true;
}

static bool edit(TdCampaign *campaign, TdPlayState *s, char **fields, TdError *error)
{
    const char *op=fields[0], *key=fields[1], *value=fields[2];
    if (!*key || strlen(key)>TD_MAX_NAME) return false;
    TdInventoryItem item={0};
    if (!strcmp(op,"equip") || !strcmp(op,"equip-off") || !strcmp(op,"equip-two") || !strcmp(op,"unequip")) {
        if (strcmp(value,"-") || !stack(campaign,s,key,-1,&item,error)) return false;
        TdGameCommand cmd={.actor_id=s->actor.id,.action=op,.target=key};
        TdGameResult result={0};
        TdPlayDice dice={.command=&cmd,.result=&result};
        return td_gear_apply(campaign->db,&s->actor,&dice,error);
    }
    if (!*value || strlen(value)>7 || value[strspn(value,"0123456789")]) return false;
    int n=atoi(value);
    if (!strcmp(op,"quantity")) return stack(campaign,s,key,n,&item,error);
    return resource(s,op,key,n);
}

static bool log_edit(sqlite3 *db, const TdPlayState *s, const char *id,
                     const TdLoadView *before, const TdLoadView *after, TdError *error)
{
    sqlite3_stmt *row=NULL;
    if (!td_prepare(db,&row,
        "INSERT INTO game_event(id,actor_id,action,target,manual_dice,message,dice,details)"
        " SELECT ?1,?2,'admin-edit','','','Correction applied.','',"
        " json_object('seconds',?3,'turn_flags',?4,'second_wind',?5,'action_surge',?6)"
        " WHERE NOT EXISTS(SELECT 1 FROM check_event WHERE id=?1)",error)) return false;
    td_bind_text(row,1,id);
    td_bind_text(row,2,s->actor.id);
    sqlite3_bind_int(row,3,s->seconds);
    sqlite3_bind_int(row,4,s->turn_flags);
    sqlite3_bind_int(row,5,!s->second_wind_spent);
    sqlite3_bind_int(row,6,!s->action_surge_spent);
    bool ok=td_step_done(db,row,error) && sqlite3_changes(db)==1;
    sqlite3_finalize(row);
    char *body=sqlite3_mprintf(
        "{\"id\":\"%s\",\"elapsed\":0,\"loadBeforeLb\":%.3f,\"loadLb\":%.3f,"
        "\"capacityLb\":%.3f,\"speedFeet\":%d}",id,before->carried_lb,after->carried_lb,
        after->capacity_lb,after->speed_feet);
    ok=ok && body && td_dm_store(db,id,body);
    sqlite3_free(body);
    return ok;
}

/* Missing metadata only. Keep the last action, clock and combat journal intact. */
static bool repair_weight(sqlite3 *db, const char *id, const char *actor, char **edit, TdError *error)
{
    if (strncmp(edit[1],"npc:",4)) return false;
    const char *npc=edit[1]+4;
    sqlite3_stmt *q=NULL;
    if (!td_prepare(db,&q,
        "SELECT 1 FROM play_state p JOIN travel_party t ON t.npc_id=?1"
        " JOIN npc_combatant n ON n.id=t.npc_id WHERE p.actor_id=?2"
        " AND EXISTS(SELECT 1 FROM pressure_mass WHERE actor='@player')"
        " AND NOT EXISTS(SELECT 1 FROM game_event WHERE id=?3)"
        " AND NOT EXISTS(SELECT 1 FROM check_event WHERE id=?3)",error)) return false;
    td_bind_text(q,1,npc);
    td_bind_text(q,2,actor);
    td_bind_text(q,3,id);
    bool ok=sqlite3_step(q)==SQLITE_ROW;
    sqlite3_finalize(q);
    char *body=sqlite3_mprintf("{\"id\":\"%s\",\"elapsed\":0}",id);
    ok=ok && body && td_companion_weight(db,npc,edit[2],error) && td_dm_store(db,id,body);
    sqlite3_free(body);
    return ok;
}

static bool batch(TdCampaign *c, const char *id, const char *actor, bool hard,
                  int count, char **edits, TdError *error)
{
    if (!strcmp(edits[0],"companion-weight"))
        return count==3 && repair_weight(c->db,id,actor,edits,error);
    bool present=false;
    TdPlayState s={0};
    TdEncounter encounter;
    TdLoadView before,after;
    if (!td_load_current_state(c,&s,&present,error) || !present || strcmp(actor,s.actor.id)
        || !td_load_turn_flags(c->db,&s,error) || !td_gear_apply_abilities(c->db,&s.actor,error)
        || !td_encounter_load(c->db,&s,&encounter,error)
        || (encounter.count && encounter.fighters[0].form.kind)
        || !td_load_read(c,&s,&before,NULL,NULL,NULL,error)) return false;
    /* Combat batches use a separate namespace and validate the final board
     * together, so two occupants can exchange squares without a spare tile. */
    bool combat=!strncmp(edits[0],"combat-",7);
    if (combat && !td_admin_combat(c->db,&s,&encounter,count,edits,error)) return false;
    for (int i=0; !combat && i<count; i+=3) {
        TdActor old=s.actor;
        if (!edit(c,&s,edits+i,error) || !td_actor_effective(c,actor,&s.actor,error)) return false;
        if (old.main_hand!=s.actor.main_hand || old.off_hand!=s.actor.off_hand)
            s.turn_flags &= ~TD_OFFHAND_READY;
    }
    if (!td_load_read(c,&s,&after,NULL,NULL,NULL,error)
        || after.unweighed_stacks>before.unweighed_stacks
        || (!hard && after.over_capacity && (after.carried_lb>before.carried_lb || !before.over_capacity)))
        return false;
    /* Slowing down can remove remaining movement. Never grant a fresh turn. */
    if (encounter.count && after.speed_feet<before.speed_feet) {
        int *left=&encounter.fighters[0].remaining;
        *left-=(before.speed_feet-after.speed_feet)/5;
        if (*left<0) *left=0;
        if (!td_encounter_save(c->db,&encounter,error)) return false;
    }
    TdGameView view;
    return td_save_play_state(c->db,&s,false,error)
        && log_edit(c->db,&s,id,&before,&after,error)
        && td_load_game_view(c,&view,error);
}

bool td_admin_edit(const char *save, const char *id, const char *actor, bool hard,
                   int count, char **edits, TdError *error)
{
    TdCampaign campaign={0};
    bool ok=count>=3 && count<=48 && count%3==0 && td_valid_id(id) && !strncmp(id,"adm-",4)
        && td_dm_begin(&campaign,save,true);
    if (ok) {
        ok=td_dm_receipts(campaign.db) && batch(&campaign,id,actor,hard,count,edits,error);
        ok=td_close_transaction(campaign.db,ok,error);
    }
    sqlite3_close(campaign.db);
    return ok || td_fail(error,"Administrative edit rejected.");
}
