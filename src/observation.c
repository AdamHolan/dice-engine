#include "game_internal.h"

#include <stdio.h>
#include <string.h>

// Never derive a sensory projection from the owner's view. Only positions and
// visible forms cross this boundary. Actor references stay in GM evidence.
static char *appearance(sqlite3 *db, const TdFighter *target)
{
    const TdFormRule *form = td_beast_rule(target);
    sqlite3_stmt *q = NULL;
    if (!td_prepare(db, &q, "SELECT json_object('at',json_array(?1,?2),'appearance',?3)", NULL)) return NULL;
    sqlite3_bind_int(q, 1, target->x);
    sqlite3_bind_int(q, 2, target->y);
    td_bind_text(q, 3, form ? form->name : target->npc.familiar_walk ? target->npc.name : "creature");
    char *out = sqlite3_step(q) == SQLITE_ROW ? sqlite3_mprintf("%s", td_column_text(q, 0)) : NULL;
    sqlite3_finalize(q);
    return out;
}

static char *observe(sqlite3 *db, const TdEncounter *e, int seat, const char *square, int *subject)
{
    const TdFighter *eye = &e->fighters[seat];
    sqlite3_str *out = sqlite3_str_new(db);
    sqlite3_str_appendf(out, "{\"from\":[%d,%d],\"round\":%d,", eye->x, eye->y, e->round);
    if (!square && eye->npc.familiar_walk && e->player_state && e->player_state->profile
        && (e->player_state->profile->familiar_invisibility || e->player_state->profile->familiar_fly))
        sqlite3_str_appendf(out, "\"invisible\":%s,\"walkFeet\":%d,\"flyFeet\":%d,",
            eye->npc.invisible ? "true" : "false", td_fighter_movement(e, seat) * 5,
            td_movement_budget(e, seat, true) * 5);
    sqlite3_str_appendall(out, "\"visible\":[");
    bool comma = false;
    for (int i = 0; i < e->count; ++i) {
        const TdFighter *f = &e->fighters[i];
        if (i == seat || !f->active || !td_actor_visible(e, eye, f)) continue;
        if (square) {
            char at[32];
            snprintf(at, sizeof at, "%d,%d", f->x, f->y);
            if (strcmp(square, at)) continue;
            *subject = i;
        }
        char *item = appearance(db, f);
        if (!item) {
            sqlite3_free(sqlite3_str_finish(out));
            return NULL;
        }
        sqlite3_str_appendf(out, "%s%s", comma ? "," : "", item);
        sqlite3_free(item);
        comma = true;
    }
    if (!square) {
        bool first = true;
        for (int i = 0; i < e->count; ++i) {
            const TdFighter *f = &e->fighters[i];
            if (!f->active || !e->tracks[seat][i].located || !td_actor_line_of_effect(e, eye, f)
                || td_actor_visible(e, eye, f)) continue;
            sqlite3_str_appendf(out, "%s[%d,%d]", first ? "],\"located\":[" : ",", f->x, f->y);
            first = false;
        }
        first = true;
        for (int i = 0; i < e->count; ++i) {
            const TdTrack *t = &e->tracks[seat][i];
            if (!t->round || !e->fighters[i].active || td_actor_visible(e, eye, &e->fighters[i])) continue;
            sqlite3_str_appendf(out, "%s{\"at\":[%d,%d],\"round\":%d}",
                first ? "],\"lastSeen\":[" : ",", t->x, t->y, t->round);
            first = false;
        }
    }
    sqlite3_str_appendall(out, "]}");
    return sqlite3_str_finish(out);
}

// Survey is area-level. Do not project the owner's prop list, descriptions,
// exit information, actor identities or the underlying interaction rules.
static char *survey(sqlite3 *db, const TdPlayState *state, const char *observer,
                    const char *prop, bool include_ids)
{
    char *origin = NULL;
    TdEncounter light = {0};
    TdError err = {0};
    if (!td_scene_refresh_light(db, state->location_id, &light, &err)
        || !td_scout_view(db, state, observer, &origin)) return NULL;
    TdNpc npc;
    bool player = !strcmp(observer, "player"), found;
    if (!player && (!td_npc_load(db, observer + 4, &npc, &found, &err) || !found)) {
        sqlite3_free(origin);
        return NULL;
    }
    TdVision vision = td_vision(state, player ? NULL : &npc);
    const char *sql =
        "SELECT json_object('area',?1->>'$.area','visible',json_group_array(json(item))) FROM ("
        " SELECT json_patch(json_object('name',p.name),json_object("
        " 'ref',CASE WHEN ?4 THEN 'prop:'||p.id END,"
        " 'lit',CASE WHEN p.is_light THEN p.lit END,'wet',CASE WHEN p.wet THEN 1 END,"
        " 'broken',CASE WHEN d.hp=0 THEN 1 END)) item"
        " FROM scene_placement a JOIN scene_prop p ON p.location=a.location AND p.id=a.prop"
        " LEFT JOIN scene_prop_damage d ON d.location=a.location AND d.prop=a.prop"
        " WHERE a.location=?2 AND a.area=?1->>'$.area' AND (?3 OR NOT p.needs_light)"
        " AND (?5 IS NULL OR p.id=?5) ORDER BY p.id) HAVING ?5 IS NULL OR count(*)=1";
    sqlite3_stmt *q = NULL;
    char *out = NULL;
    if (td_prepare(db, &q, sql, &err)) {
        td_bind_text(q, 1, origin);
        td_bind_text(q, 2, state->location_id);
        sqlite3_bind_int(q, 3, !light.scene_dark || td_vision_in_dark(vision, light.magical_darkness, 0));
        sqlite3_bind_int(q, 4, include_ids);
        if (prop) td_bind_text(q, 5, prop);
        if (sqlite3_step(q) == SQLITE_ROW) out = sqlite3_mprintf("%s", td_column_text(q, 0));
    }
    sqlite3_finalize(q);
    sqlite3_free(origin);
    return out;
}

// The validated tactical board is 15 by 9 five-foot cells. Even the farthest
// two possible exploration positions fit the bond. Abstract links have no scale.
static bool bond_in_range(sqlite3 *db, const TdPlayState *state, const TdEncounter *e,
                          int seat, const char *observer)
{
    if (!state->hp || state->petrified || state->pocket.until || !state->profile
        || !state->profile->familiar || strncmp(observer, "npc:", 4)) return false;
    if (e && e->count) {
        if (seat <= 0 || !e->fighters[0].active || td_incapacitated(e, 0)
            || td_fighter_range(&e->fighters[0], &e->fighters[seat]) > 20) return false;
    } else if (td_board_distance(1, 1, TD_BOARD_WIDTH, TD_BOARD_HEIGHT) > 20) return false;
    sqlite3_stmt *q = NULL;
    const char *sql = "SELECT 1 FROM familiar_bond b JOIN npc_combatant n ON b.spirit=n.id"
        " WHERE b.owner=?1 AND b.spirit=?2 AND n.hp>0 AND NOT n.petrified AND n.location_id=?3"
        " AND (?4 OR EXISTS(SELECT 1 FROM scene_map m WHERE m.location=?3 AND m.tactical))";
    if (!td_prepare(db, &q, sql, NULL)) return false;
    td_bind_text(q, 1, state->actor.id);
    td_bind_text(q, 2, observer + 4);
    td_bind_text(q, 3, state->location_id);
    sqlite3_bind_int(q, 4, e && e->count);
    bool ok = sqlite3_step(q) == SQLITE_ROW;
    sqlite3_finalize(q);
    return ok;
}

bool td_share_senses(sqlite3 *db, TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    const char *observer = "npc:" TD_SPIRIT_ID;
    if (*dice->command->target || !bond_in_range(db, state, NULL, -1, observer))
        return td_fail(error, "Shared sight needs a reachable bonded familiar on a scaled map.");
    char *snapshot = survey(db, state, observer, NULL, false);
    if (!snapshot || strlen(snapshot) >= sizeof dice->shared_sight) {
        sqlite3_free(snapshot);
        return td_fail(error, "Cannot capture the familiar's view.");
    }
    strcpy(dice->shared_sight, snapshot);
    sqlite3_free(snapshot);
    state->seconds += 6;
    snprintf(dice->result->message, sizeof dice->result->message, "You look through your familiar's eyes for one turn.");
    return true;
}

static char *evidence(sqlite3 *db, const TdPlayState *state, const TdEncounter *e, int seat,
                      const char *observer, const char *id, const char *selection, const char *action)
{
    bool report = strcmp(action, "sight") != 0;
    bool relay = !strcmp(action, "relay");
    // A report copies just one prior observation, never today's live target.
    const char *sql = report ?
        "SELECT json_object('facts',json_array(json_object('key',?1,'kind','report',"
        "'audience',json_array('player'),'value',json_object('reported',json(content)),"
        "'evidence',json_object('observer',?2,'selection',?3,'channel',?4)))) FROM dm_fact"
        " WHERE id=?3 AND kind='sighting' AND fact->>'$.evidence.observer'=?2"
        " AND fact->>'$.audience[0]'=?2" :
        "SELECT json_object('facts',json_array(json_object('key',?1,'kind','sighting',"
        "'audience',json_array(?2),'value',json_patch(json(?4),json_object('seenAt',?5,'place',?6)),"
        "'evidence',json_object('observer',?2,'selection',?3,'subject',?7))))";
    int subject = -1;
    char *snapshot = NULL;
    if (relay) {
        if (!bond_in_range(db, state, e, seat, observer)) return NULL;
    } else if (report) {
        if (!state->hp || state->petrified || !strcmp(observer, "player")) return NULL;
        if (e->count) {
            const TdFighter *a = &e->fighters[seat], *b = &e->fighters[0];
            if (!b->active || td_incapacitated(e, 0) || td_fighter_range(a, b) > 1
                || !td_actor_line_of_effect(e, a, b)) return NULL;
        } else {
            bool together;
            if (!td_scout_together(db, observer + 4, &together, NULL) || !together) return NULL;
        }
    } else if (!e->count) {
        if (strncmp(selection, "prop:", 5) || !td_valid_id(selection + 5)) return NULL;
        snapshot = survey(db, state, observer, selection + 5, false);
        if (!snapshot) return NULL;
    } else {
        snapshot = observe(db, e, seat, selection, &subject);
        if (!snapshot || subject < 0) {
            sqlite3_free(snapshot);
            return NULL;
        }
    }
    sqlite3_stmt *q = NULL;
    char *doc = NULL;
    if (td_prepare(db, &q, sql, NULL)) {
        td_bind_text(q, 1, id);
        td_bind_text(q, 2, observer);
        td_bind_text(q, 3, selection);
        if (report) {
            td_bind_text(q, 4, relay ? "telepathy" : "speech");
        } else {
            td_bind_text(q, 4, snapshot);
            sqlite3_bind_int(q, 5, state->seconds);
            td_bind_text(q, 6, state->place);
            char ref[TD_MAX_ACTOR_ID + 8];
            if (!e->count) strcpy(ref, selection);
            else snprintf(ref, sizeof ref, "%s:%s", subject ? "npc" : "player",
                          subject ? e->fighters[subject].npc.id : state->actor.id);
            td_bind_text(q, 7, ref);
        }
        if (sqlite3_step(q) == SQLITE_ROW) doc = sqlite3_mprintf("%s", td_column_text(q, 0));
    }
    sqlite3_finalize(q);
    sqlite3_free(snapshot);
    return doc;
}

static bool resolve(TdCampaign *c, const char *action, const char *observer, const char *id,
                    const char *selection, char **out)
{
    if (!strcmp(action, "overhear"))
        return td_dm_overhear(c, id, observer, selection, out);
    TdPlayState state;
    TdEncounter e;
    TdError err = {0};
    bool present;
    if (!td_load_current_state(c, &state, &present, &err) || !present
        || !td_gear_apply_abilities(c->db, &state.actor, &err)
        || !td_encounter_load(c->db, &state, &e, &err)) return false;
    int seat = -1;
    if (!e.count) {
        if (!strcmp(action, "survey")) {
            *out = survey(c->db, &state, observer, NULL, true);
            return *out != NULL;
        }
        if (!id) return td_scout_view(c->db, &state, observer, out);
        if (strcmp(action, "sight")) {
            char *origin = NULL;
            if (!td_scout_view(c->db, &state, observer, &origin)) return false;
            sqlite3_free(origin);
        }
    } else {
        if (!strcmp(action, "survey")) return false;
        seat = !strcmp(observer, "player") ? 0 : td_explicit_combat_target(&state, &e, observer);
        if (seat < 0 || !e.fighters[seat].active || (!seat && !state.hp) || td_incapacitated(&e, seat)) return false;
        if (!id) {
            *out = observe(c->db, &e, seat, NULL, NULL);
            return *out != NULL;
        }
    }
    char *doc = evidence(c->db, &state, &e, seat, observer, id, selection, action);
    bool ok = doc && td_dm_evidence_store(c, id, action, doc, out);
    sqlite3_free(doc);
    return ok;
}

bool td_dm_observe(const char *save, const char *action, const char *observer, const char *id,
                   const char *selection, void (*receive)(const char *), TdError *error)
{
    TdCampaign c = {0};
    char *out = NULL;
    bool ok = save && action && receive && observer && (!strcmp(observer, "player")
        || (!strncmp(observer, "npc:", 4) && td_valid_id(observer + 4)))
        && (id ? td_valid_id(id) && selection && ((!strcmp(action, "sight") && strlen(selection) <= TD_MAX_ACTOR_ID + 5)
            || ((!strcmp(action, "report") || !strcmp(action, "relay")
                || (!strcmp(action, "overhear") && strcmp(observer, "player"))) && td_valid_id(selection)))
            : !selection && (!strcmp(action, "observe") || !strcmp(action, "survey")))
        && td_dm_begin(&c, save, id != NULL);
    if (ok) {
        ok = (!id || td_dm_evidence_begin(c.db, id, action, observer, selection, &out))
            && (out || resolve(&c, action, observer, id, selection, &out));
        ok = td_close_transaction(c.db, ok, NULL);
    }
    sqlite3_close(c.db);
    if (ok) receive(out);
    sqlite3_free(out);
    return ok || td_fail(error, "Observation unavailable. Check encounter, sight, speaker and request ID.");
}

/* One turn spent on any surveyable object. Neither timing nor the die
   depends on whether the pinned draft actually contains a discovery. */
bool td_investigate(sqlite3 *db, TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    const char *input=dice->command->target;
    const char *space=strchr(input,' ');
    char observer[TD_MAX_ACTOR_ID+5];
    if (!space || (size_t)(space-input)>=sizeof observer || strncmp(space+1,"prop:",5)
        || !td_valid_id(space+6)) return td_fail(error,"Use investigate OBSERVER prop:ID.");
    snprintf(observer,sizeof observer,"%.*s",(int)(space-input),input);
    bool player=!strcmp(observer,"player");
    if (!player && (strncmp(observer,"npc:",4) || !td_valid_id(observer+4)))
        return td_fail(error,"Choose player or npc:ID.");
    char *visible=survey(db,state,observer,space+6,false);
    if (!visible) return td_fail(error,"The observer cannot inspect that object here.");
    sqlite3_free(visible);

    int modifier;
    TdEdge edge=TD_NORMAL;
    if (player) {
        modifier=td_skill_modifier(&state->actor,td_skill_find("investigation"));
        if (!td_contagion_skill_edge(db,state->actor.id,TD_INT,&edge,error)) return false;
    } else {
        TdEncounter frame={.count=2};
        bool found;
        if (!td_npc_load(db,observer+4,&frame.fighters[1].npc,&found,error) || !found) return false;
        modifier=td_fighter_check_modifier(state,&frame,1,TD_INT);
        if (td_mark_check(state,&frame,1,TD_INT)) edge=TD_DISADVANTAGE;
        sqlite3_stmt *q=NULL;
        if (!td_prepare(db,&q,"SELECT 1 FROM npc_journey WHERE npc_id=?1 AND departure<=?2",error)) return false;
        td_bind_text(q,1,observer+4);
        sqlite3_bind_int(q,2,state->seconds+600);
        int rc=sqlite3_step(q);
        sqlite3_finalize(q);
        if (rc!=SQLITE_DONE) return td_fail(error,"The observer cannot stay for the investigation.");
    }

    TdPlayState before=*state;
    state->seconds+=600;
    if (!td_expedition_tick(db,&before,state,dice,error)) return false;
    if (dice->interrupted) return true;
    int face=td_play_d20(dice,edge,error);
    if (!face) return false;
    dice->exploration_total=face+modifier;
    strcpy(dice->result->message,"The investigation is complete.");
    return true;
}
