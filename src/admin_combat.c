/* Corrections to an already running encounter. No action, path or turn hooks. */
#include "game_internal.h"
#include <stdlib.h>
#include <string.h>

static bool number(const char *text, int low, int high, int *out)
{
    char *end;
    if (!*text || strlen(text)>4) return false;
    long n=strtol(text,&end,10);
    if (*end || n<low || n>high) return false;
    *out=(int)n;
    return true;
}

static bool initiative(const TdPlayState *s, TdFighter *f, int seat, const char *value)
{
    int modifier=seat ? f->npc.dexterity : s->actor.ability[TD_DEX]/2-5;
    return number(value,modifier+1,modifier+20,&f->initiative);
}

static int seat_for(const TdEncounter *e, const char *key)
{
    if (!strcmp(key,"self")) return 0;
    if (!strncmp(key,"npc:",4))
        for (int i=1;i<e->count;i++)
            if (!strcmp(key+4,e->fighters[i].npc.id)) return i;
    return -1;
}

/* Keep the original seat and NPC. No death, loot, travel or renumbering.
 * Restrict withdrawal to uncomplicated mistaken inclusions. */
static bool withdraw(const TdPlayState *s, TdEncounter *e, int seat)
{
    TdFighter *f=&e->fighters[seat];
    if (!seat || seat==e->turn || f->companion_until_round || f->npc.familiar_walk
        || td_active_concentration(s) || f->help_target || f->help_ally) return false;
    for (int i=0;i<e->count;i++) {
        TdFighter *other=&e->fighters[i];
        if (other->help_target==seat+1 || other->help_ally==seat+1
            || (other->form.kind && other->form.source==seat)) return false;
    }
    for (int i=0;i<TD_CONDITION_LIMIT;i++) {
        TdTimedCondition *c=&e->conditions[i];
        if (c->kind && (c->source==seat || c->target==seat)) return false;
    }
    for (int i=0;i<TD_AREA_LIMIT;i++) if (e->areas[i].kind) return false;
    f->active=false;
    return true;
}

static bool correct(sqlite3 *db, const TdPlayState *s, TdEncounter *e,
                    const char *op, const char *key, const char *value, TdError *error)
{
    int seat=seat_for(e,key), n;
    if (!strcmp(op,"combat-join")) {
        if (seat>=0 || strncmp(key,"npc:",4) || !td_valid_id(key+4)
            || !td_add_combatant(db,s,e,key+4,false,error)) return false;
        return initiative(s,&e->fighters[e->count-1],e->count-1,value);
    }
    if (seat<0) return false;
    TdFighter *f=&e->fighters[seat];
    if (!f->active || f->form.kind) return false;
    if (!strcmp(op,"combat-position")) {
        if (td_area_restrained(e,seat)) return false;
        const char *comma=strchr(value,',');
        if (!comma || comma==value || comma-value>2) return false;
        char x[3]={0};
        memcpy(x,value,comma-value);
        return number(x,1,TD_BOARD_WIDTH,&f->x) && number(comma+1,1,TD_BOARD_HEIGHT,&f->y);
    }
    if (!strcmp(op,"combat-initiative")) return initiative(s,f,seat,value);
    if (!strcmp(op,"combat-withdraw")) return !strcmp(value,"-") && withdraw(s,e,seat);
    if (!strcmp(op,"combat-npc-hp"))
        return seat && f->npc.hp && number(value,1,f->npc.max_hp,&f->npc.hp)
            && td_npc_update(db,&f->npc,error);
    if (!number(value,0,1,&n)) return false;
    if (!strcmp(op,"combat-prone")) {
        for (int i=0;i<TD_CONDITION_LIMIT;i++) {
            TdTimedCondition *c=&e->conditions[i];
            if (c->kind && c->target==seat && c->linked_prone) return false;
        }
        f->prone=n;
    } else if (!strcmp(op,"combat-halted")) f->movement_halted=n;
    else return false;
    return true;
}

bool td_admin_combat(sqlite3 *db, const TdPlayState *s, TdEncounter *e,
                     int count, char **edits, TdError *error)
{
    if (!e->count) return false;
    int initial=e->count;
    bool acted[TD_FIGHTERS_MAX]={0};
    for (int i=0;i<initial;i++) acted[i]=td_initiative_precedes(e,i,e->turn);
    for (int i=0;i<count;i+=3)
        if (!correct(db,s,e,edits[i],edits[i+1],edits[i+2],error)) return false;

    bool opponent=false;
    for (int i=0;i<e->count;i++) {
        TdFighter *f=&e->fighters[i];
        if (!f->active) continue;
        /* Existing participants must not gain or lose a turn this round. */
        if (i<initial && acted[i]!=td_initiative_precedes(e,i,e->turn)) return false;
        if (i && td_opposing_sides(e,0,i)) opponent=true;
        if (e->terrain[f->y-1][f->x-1]!=TD_OPEN || e->spell_walls[f->y-1][f->x-1]) return false;
        for (int j=0;j<i;j++) {
            TdFighter *other=&e->fighters[j];
            if (other->active && other->x==f->x && other->y==f->y) return false;
        }
    }
    return opponent && td_encounter_save(db,e,error);
}
