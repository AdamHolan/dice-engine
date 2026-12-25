#include "game_internal.h"
#include "population_traits.h"

#include <stdio.h>
#include <string.h>

/* A temperament extreme is worth two points. Keep the middle half neutral. */
static int leaning(int value)
{
    return value < 4 ? -2 : value >= 12 ? 2 : 0;
}

bool td_social_terms(const TdDisposition *p, const char *approach, TdSocialTerms *terms)
{
    if (!p || !approach || !terms || p->patience < 0 || p->patience > 15
        || p->sociability < 0 || p->sociability > 15 || p->risk < 0 || p->risk > 15
        || p->precision < 0 || p->precision > 15 || p->attitude < -3 || p->attitude > 3)
        return false;
    int patience = leaning(p->patience), social = leaning(p->sociability);
    int risk = leaning(p->risk), precision = leaning(p->precision);
    if (!strcmp(approach, "ask"))
        *terms = (TdSocialTerms){td_skill_find("persuasion"), 12-social-patience/2, "answers", 1, 0};
    else if (!strcmp(approach, "favor"))
        *terms = (TdSocialTerms){td_skill_find("persuasion"), 15-risk-social/2, "agrees", 1, 0};
    else if (!strcmp(approach, "distract"))
        *terms = (TdSocialTerms){td_skill_find("performance"), 15+precision-social/2, "distracted", 0, -1};
    else if (!strcmp(approach, "threaten"))
        *terms = (TdSocialTerms){td_skill_find("intimidation"), 15+risk, "complies", -2, -2};
    else return false;
    terms->dc -= p->attitude;
    return true;
}

bool td_e6_disposition(int64_t seed, int64_t count, int64_t resident,
                       int64_t attitude, TdDisposition *person)
{
    if (!person || seed < 0 || seed > UINT32_MAX || count < 5 || count > 1000000
        || resident < 0 || resident >= count
        || attitude < -3 || attitude > 3) return false;
    *person = (TdDisposition){
        .patience = td_population_trait(seed, resident, TD_PATIENCE),
        .sociability = td_population_trait(seed, resident, TD_SOCIABILITY),
        .risk = td_population_trait(seed, resident, TD_RISK_TOLERANCE),
        .precision = td_population_trait(seed, resident, TD_PRECISION),
        .attitude = attitude
    };
    return true;
}

/* Expand only the short private E6 form. Never let a caller supply both a
   resident and hand-picked traits. Store the resulting numbers in the same
   immutable document as their source. Ordinary reads never run the generator. */
bool td_social_expand_profiles(sqlite3 *db, const char *doc, char **expanded)
{
    const char *rows =
        "SELECT key,value->>'$.value.e6.seed',value->>'$.value.e6.count',"
        " value->>'$.value.e6.resident',value->>'$.value.attitude',"
        " (SELECT count(*) FROM json_each(f.value,'$.value'))=3"
        " AND (SELECT count(*) FROM json_each(f.value,'$.value.e6'))=3"
        " AND json_type(value,'$.value.e6.seed')='integer'"
        " AND json_type(value,'$.value.e6.count')='integer'"
        " AND json_type(value,'$.value.e6.resident')='integer'"
        " AND json_type(value,'$.value.attitude')='integer'"
        " FROM json_each(?1,'$.facts') f WHERE f.value->>'$.kind'='temperament'"
        " AND json_type(f.value,'$.value.e6') IS NOT NULL";
    const char *insert =
        "SELECT json_insert(?1,?2||'.patience',?3,?2||'.sociability',?4,"
        " ?2||'.risk',?5,?2||'.precision',?6)";
    sqlite3_stmt *s = NULL, *write = NULL;
    *expanded = NULL;
    if (!td_prepare(db, &s, rows, NULL)) return false;
    td_bind_text(s, 1, doc);
    int rc;
    while ((rc = sqlite3_step(s)) == SQLITE_ROW) {
        int index = sqlite3_column_int(s, 0);
        sqlite3_int64 seed = sqlite3_column_int64(s, 1), count = sqlite3_column_int64(s, 2);
        sqlite3_int64 resident = sqlite3_column_int64(s, 3), attitude = sqlite3_column_int64(s, 4);
        TdDisposition p;
        if (!sqlite3_column_int(s, 5) || index < 0 || index >= 32
            || !td_e6_disposition(seed, count, resident, attitude, &p))
            break;
        if (!write && !td_prepare(db, &write, insert, NULL)) break;
        char path[48];
        snprintf(path, sizeof path, "$.facts[%d].value", index);
        td_bind_text(write, 1, *expanded ? *expanded : doc);
        td_bind_text(write, 2, path);
        sqlite3_bind_int(write, 3, p.patience);
        sqlite3_bind_int(write, 4, p.sociability);
        sqlite3_bind_int(write, 5, p.risk);
        sqlite3_bind_int(write, 6, p.precision);
        char *next = NULL;
        if (sqlite3_step(write) == SQLITE_ROW && sqlite3_column_text(write, 0))
            next = sqlite3_mprintf("%s", td_column_text(write, 0));
        sqlite3_reset(write);
        sqlite3_clear_bindings(write);
        if (!next) break;
        sqlite3_free(*expanded);
        *expanded = next;
    }
    sqlite3_finalize(write);
    sqlite3_finalize(s);
    return rc == SQLITE_DONE;
}

/* Pin once, before the first exchange. The generic fact validator has already
   checked keys, duplicates, document shape and audiences. */
bool td_social_profile_valid(sqlite3 *db, const char *fact)
{
    const char *sql =
        "SELECT 1 FROM npc_combatant WHERE id=?1->>'$.value.npc'"
        " AND json_type(?1,'$.value.npc')='text' AND ?1->'$.audience'=json_array('gm')"
        " AND json_type(?1,'$.visit') IS NULL AND json_type(?1,'$.summary') IS NULL"
        " AND json_type(?1,'$.check') IS NULL AND json_type(?1,'$.event') IS NULL"
        " AND (SELECT count(*) FROM json_each(?1,'$.value'))=6+(json_type(?1,'$.value.e6') IS NOT NULL)"
        " AND NOT EXISTS(SELECT 1 FROM dm_fact WHERE kind='temperament'"
        " AND content->>'$.e6.seed'=?1->>'$.value.e6.seed'"
        " AND content->>'$.e6.resident'=?1->>'$.value.e6.resident')"
        " AND (SELECT count(*) FROM json_each(?1,'$.value') WHERE type='integer' AND"
        " ((key IN ('patience','sociability','risk','precision') AND value BETWEEN 0 AND 15)"
        " OR (key='attitude' AND value BETWEEN -3 AND 3)))=5"
        " AND NOT EXISTS(SELECT 1 FROM dm_fact WHERE kind='temperament'"
        " AND content->>'$.npc'=?1->>'$.value.npc')";
    sqlite3_stmt *s = NULL;
    if (!td_prepare(db, &s, sql, NULL)) return false;
    td_bind_text(s, 1, fact);
    bool ok = sqlite3_step(s) == SQLITE_ROW;
    sqlite3_finalize(s);
    return ok;
}

/* Replay consults the original assessment, even after the player leaves or
   the relationship changes. Native check replay verifies actor and dice. */
bool td_social_prepare(sqlite3 *db, const TdGameCommand *cmd, bool replay, TdSocialAttempt *a)
{
    char extra, verb[TD_MAX_ACTOR_ID + sizeof "belief:"];
    if (!td_valid_id(cmd->actor_id) || !cmd->target || cmd->face_count > 2
        || sscanf(cmd->target, "%63s %63s %70s %c", a->npc, a->issue, verb, &extra) != 3
        || !td_valid_id(a->npc) || !td_valid_id(a->issue)) return false;
    char canonical[3 * TD_MAX_ACTOR_ID + 10];
    snprintf(canonical, sizeof canonical, "%s %s %s", a->npc, a->issue, verb);
    if (strcmp(canonical, cmd->target)) return false;
    a->account = !strncmp(verb, "belief:", 7) ? "belief" :
                 !strncmp(verb, "heard:", 6) ? "heard" : NULL;
    if (a->account || !strncmp(verb, "ask:", 4)) {
        const char *key = strchr(verb, ':') + 1;
        if (!td_valid_id(key) || strlen(cmd->id) + sizeof "heard-" - 1 > TD_MAX_ACTOR_ID)
            return false;
        strcpy(a->topic, key);
        strcpy(a->approach, "ask");
    } else {
        if (!td_valid_id(verb)) return false;
        strcpy(a->approach, verb);
    }
    for (size_t i = 0; i < cmd->face_count; ++i)
        if (cmd->faces[i] < 1 || cmd->faces[i] > 20) return false;
    a->check = (TdCheck){.id=cmd->id, .actor_id=cmd->actor_id,
        .manual_first=cmd->face_count ? cmd->faces[0] : 0,
        .manual_second=cmd->face_count > 1 ? cmd->faces[1] : 0};
    const char *sql = replay ?
        "SELECT c.skill,c.dc FROM dm_fact f JOIN check_event c USING(id)"
        " WHERE f.kind='social' AND f.id=?1 AND f.content->>'$.npc'=?2 AND c.actor_id=?3"
        " AND f.content->>'$.issue'=?4 AND f.content->>'$.approach'=?5"
        " AND f.fact->>'$.evidence.topic' IS ?6 AND f.fact->>'$.evidence.account' IS ?7" :
        "WITH past AS (SELECT seq,content FROM dm_fact WHERE kind='social'"
        " AND content->>'$.npc'=?2 AND content->>'$.actor'=?3)"
        " SELECT content->>'$.patience',content->>'$.sociability',content->>'$.risk',"
        " content->>'$.precision',coalesce((SELECT content->>'$.after' FROM past"
        " ORDER BY seq DESC LIMIT 1),content->>'$.attitude')"
        " FROM dm_fact f JOIN npc_combatant n ON n.id=?2 JOIN play_state p ON p.location_id=n.location_id"
        " WHERE f.kind='temperament' AND f.content->>'$.npc'=?2 AND p.actor_id=?3"
        " AND n.hp>0 AND NOT n.petrified AND NOT EXISTS(SELECT 1 FROM dm_fact WHERE key=?1)"
        " AND NOT EXISTS(SELECT 1 FROM past WHERE content->>'$.issue'=?4)"
        " AND (?5 IS NULL OR NOT EXISTS(SELECT 1 FROM dm_fact WHERE key='heard-'||?1))";
    sqlite3_stmt *s = NULL;
    if (!td_prepare(db, &s, sql, NULL)) return false;
    td_bind_text(s, 1, cmd->id);
    td_bind_text(s, 2, a->npc);
    td_bind_text(s, 3, cmd->actor_id);
    td_bind_text(s, 4, a->issue);
    if (replay) td_bind_text(s, 5, a->approach);
    if (replay && a->account) td_bind_text(s, 7, a->account);
    if (*a->topic) td_bind_text(s, replay ? 6 : 5, a->topic);
    bool ok = sqlite3_step(s) == SQLITE_ROW;
    if (ok && replay) {
        a->check.skill = sqlite3_column_int(s, 0);
        a->check.dc = sqlite3_column_int(s, 1);
    } else if (ok) {
        TdDisposition p = {sqlite3_column_int(s, 0), sqlite3_column_int(s, 1),
            sqlite3_column_int(s, 2), sqlite3_column_int(s, 3), sqlite3_column_int(s, 4)};
        a->attitude = p.attitude;
        ok = td_social_terms(&p, a->approach, &a->terms);
        if (ok) {
            a->check.skill = a->terms.skill;
            a->check.dc = a->terms.dc;
        }
    }
    sqlite3_finalize(s);
    return ok;
}

bool td_social_record(sqlite3 *db, const TdGameView *view, const TdSocialAttempt *a,
                      const TdCheckResult *roll, TdSocialReply *reply)
{
    int after = a->attitude + (roll->success ? a->terms.success_change : a->terms.failure_change);
    if (after < -3) after = -3;
    if (after > 3) after = 3;
    bool request = a->check.skill == td_skill_find("persuasion");
    reply->response = roll->success ? a->terms.on_success :
        !strcmp(a->approach, "distract") ? "stays-alert" :
        request && roll->total >= a->check.dc-2 ? "asks-for-assurance" : "refuses";
    if (*a->topic && roll->success) {
        if (!td_dm_statement(db, a, reply)) return false;
        if (!*reply->statement) reply->response = "no-answer";
    }
    /* Only an actual utterance adds a second fact. Its public projection
       carries no speaker ID, selection key, private text or source ID. */
    const char *sql =
        "WITH exchange(doc) AS (SELECT json_object('facts',json_array(json_object("
        " 'key',?1,'kind','social','audience',json_array('gm'),'check',?1,"
        " 'success',json(iif(c.success,'true','false')),"
        " 'value',json_object('npc',?2,'actor',c.actor_id,'issue',?3,'approach',?4,"
        " 'before',?5,'after',?6,'response',?7),"
        " 'evidence',json_patch(json_object('dc',c.dc,'total',c.total),"
        " json_object('topic',?11,'account',?18,'source',?12,'speakerFact',?14))))) FROM check_event c WHERE c.id=?1)"
        " INSERT INTO dm_memory(id,doc,imported,seconds,position,scene,revision)"
        " SELECT ?1,CASE WHEN ?13 IS NULL THEN doc ELSE json_insert(doc,'$.facts[#]',"
        " json_object('key','heard-'||?1,'kind','testimony','audience',json_array('player'),"
        " 'value',json_patch(json_object('heard',?13),json_object('speaker',?15,"
        " 'reported',json(?16),'reportedSpeaker',?17)))) END,"
        " 0,?8,(SELECT max(sequence) FROM game_event),?9,?10 FROM exchange";
    sqlite3_stmt *s = NULL;
    if (!td_prepare(db, &s, sql, NULL)) return false;
    td_bind_text(s, 1, a->check.id);
    td_bind_text(s, 2, a->npc);
    td_bind_text(s, 3, a->issue);
    td_bind_text(s, 4, a->approach);
    sqlite3_bind_int(s, 5, a->attitude);
    sqlite3_bind_int(s, 6, after);
    td_bind_text(s, 7, reply->response);
    sqlite3_bind_int(s, 8, view->seconds);
    td_bind_text(s, 9, view->scene_id);
    sqlite3_bind_int(s, 10, view->scene_revision);
    if (a->account) td_bind_text(s, 18, a->account);
    if (*a->topic) td_bind_text(s, 11, a->topic);
    if (*reply->statement) {
        td_bind_text(s, 12, reply->source);
        td_bind_text(s, 13, reply->statement);
        if (reply->reported) td_bind_text(s, 16, "true");
        if (*reply->reported_speaker) td_bind_text(s, 17, reply->reported_speaker);
        if (*reply->speaker) {
            td_bind_text(s, 14, reply->speaker_fact);
            td_bind_text(s, 15, reply->speaker);
        }
    }
    bool ok = td_step_done(db, s, NULL) && sqlite3_changes(db) == 1;
    sqlite3_finalize(s);
    return ok;
}
