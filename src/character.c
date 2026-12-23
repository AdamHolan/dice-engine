#include "game_internal.h"

#include <stdio.h>
#include <string.h>

static const char *const styles[] = {
    "none", "archery", "defense", "dueling", "great-weapon-fighting", "protection", "two-weapon-fighting"
};

const char *td_style_name(TdStyle style)
{
    return (unsigned)style < sizeof styles / sizeof styles[0] ? styles[style] : "none";
}

/* A pinned start carries the class choices separately from creation skills.
 * Both the start validator and effective actor reads use this parser. */
TdFighterStart td_fighter_start(const char *target)
{
    static const char *const choices[] = {
        "acrobatics", "animal-handling", "athletics", "history",
        "insight", "intimidation", "perception", "survival"
    };
    const TdFighterStart invalid = {0};
    TdFighterStart choice = {0};
    if (!target || strncmp(target, "fighter ", 8)) return invalid;
    const char *first = target + 8, *second = strchr(first, ' ');
    if (!second) return invalid;
    const char *suffix = strchr(second + 1, ' ');
    if (suffix) {
        const char *word = suffix + 1;
        size_t len = strcspn(word, " ");
        for (int i = TD_ARCHERY; i <= TD_TWO_WEAPON; ++i)
            if (strlen(styles[i]) == len && !strncmp(word, styles[i], len)) choice.style = (TdStyle)i;
        if (choice.style) word += len;
        if (*word) {
            if (strcmp(word, choice.style ? " champion" : "champion")) return invalid;
            choice.champion = true;
        } else if (!choice.style) return invalid;
    }
    size_t length = suffix ? (size_t)(suffix - second - 1) : strlen(second + 1);
    uint32_t mask = 0;
    for (size_t i=0; i<sizeof choices / sizeof choices[0]; ++i) {
        const char *name = choices[i];
        if ((strlen(name)==(size_t)(second-first) && !strncmp(first,name,strlen(name)))
            || (strlen(name)==length && !strncmp(second+1,name,length))) {
            int skill = td_skill_find(name);
            if (skill < 0) return invalid;
            mask |= UINT32_C(1) << skill;
        }
    }
    if (!(mask & (mask-1))) return invalid;
    choice.skills = mask;
    return choice;
}

int td_weapon_critical_min(const TdActor *actor)
{
    return actor->champion ? 19 : 20;
}

bool td_has_action_surge(const TdActor *actor)
{
    return actor->character_class == TD_FIGHTER && actor->level >= 2;
}

int td_hit_die(const TdActor *actor)
{
    if (actor->character_class == TD_FIGHTER) return 10;
    return actor->character_class == TD_ROGUE || actor->character_class == TD_WARLOCK ? 8 : 6;
}

bool td_fey_ancestry(const TdActor *actor)
{
    return actor->species == TD_HALF_ELF;
}

int td_darkvision_feet(const TdActor *actor)
{
    return actor->species == TD_HALF_ELF || actor->species == TD_CUSTOM_DARKVISION ? 60 : 0;
}

int td_actor_save_modifier(const TdActor *actor, TdAbility ability)
{
    if ((unsigned)ability >= TD_ABILITY_COUNT) return 0;
    bool trained = (actor->character_class == TD_ROGUE && (ability == TD_DEX || ability == TD_INT))
        || (actor->character_class == TD_FIGHTER && (ability == TD_STR || ability == TD_CON))
        || (actor->character_class == TD_WARLOCK && (ability == TD_WIS || ability == TD_CHA));
    return actor->ability[ability] / 2 - 5 + (trained ? 2 + (actor->level - 1) / 4 : 0);
}

bool td_tool_proficient(const TdActor *actor, const char *tool)
{
    if (!strcmp(tool, "thieves")) return actor->character_class == TD_ROGUE;
    return actor->background == TD_MIDDLE_RING_URCHIN
        && (!strcmp(tool, "disguise") || !strcmp(tool, "forgery"));
}

static const char *const ability_names[] = {"str","dex","con","int","wis","cha"};

/* Validate creation choices before writing an actor. Only the initial pack
   needs the source document after creation. Start never rereads a file. */
static bool build_skills(sqlite3 *db, const char *json, const char *path, int expected,
                         uint32_t *mask, TdError *error)
{
    sqlite3_stmt *row = NULL;
    if (!td_prepare(db, &row, "SELECT value FROM json_each(?1,?2)", error)) return false;
    td_bind_text(row, 1, json);
    td_bind_text(row, 2, path);
    *mask = 0;
    int status;
    while ((status = sqlite3_step(row)) == SQLITE_ROW) {
        const char *name = td_column_text(row, 0);
        int skill = name ? td_skill_find(name) : -1;
        if (skill < 0 || (*mask & (1u << skill))) break;
        *mask |= 1u << skill;
        --expected;
    }
    sqlite3_finalize(row);
    return (status == SQLITE_DONE && !expected) || td_fail(error, "Invalid skill choices for %s.", path);
}

static bool read_build(sqlite3 *db, const char *json, TdActor *actor, TdError *error)
{
    const char *query =
        "SELECT json_extract(?1,'$.name'),json_extract(?1,'$.ancestry_bonuses[0]'),"
        " json_extract(?1,'$.ancestry_bonuses[1]') WHERE"
        " (SELECT count(*)=13 AND count(DISTINCT key)=13 FROM json_each(?1))"
        " AND json_type(?1,'$.name')='text' AND json_extract(?1,'$.level')=1"
        " AND json_extract(?1,'$.species')='half-elf' AND json_extract(?1,'$.class')='rogue'"
        " AND json_extract(?1,'$.background')='middle-ring-urchin'"
        " AND json_array_length(?1,'$.point_buy')=6 AND json_array_length(?1,'$.ancestry_bonuses')=2"
        " AND json_array_length(?1,'$.class_skills')=4 AND json_array_length(?1,'$.ancestry_skills')=2"
        " AND json_array_length(?1,'$.background_skills')=2 AND json_array_length(?1,'$.expertise')=2"
        " AND json_type(?1,'$.copper')='integer' AND json_extract(?1,'$.copper') BETWEEN 0 AND 1000000"
        " AND json_type(?1,'$.inventory')='object'"
        " AND (SELECT count(*) BETWEEN 1 AND 60 AND count(DISTINCT lower(key))=count(*)"
        " AND min(type='integer' AND value BETWEEN 1 AND 999 AND length(trim(key))>0"
        " AND length(CAST(key AS BLOB))<=127) FROM json_each(?1,'$.inventory'))";
    sqlite3_stmt *row = NULL;
    if (!td_prepare(db, &row, query, error)) return false;
    td_bind_text(row, 1, json);
    bool valid = sqlite3_step(row) == SQLITE_ROW && sqlite3_column_bytes(row, 0) <= TD_MAX_NAME;
    int bonuses[TD_ABILITY_COUNT] = {[TD_CHA] = 2};
    if (valid) {
        snprintf(actor->name, sizeof actor->name, "%s", td_column_text(row, 0));
        for (int i = 1; i <= 2; ++i) {
            const char *choice = td_column_text(row, i);
            int index = 0;
            while (choice && index < TD_CHA && strcmp(choice, ability_names[index])) ++index;
            if (!choice || index == TD_CHA || bonuses[index]) valid = false;
            else bonuses[index] = 1;
        }
    }
    sqlite3_finalize(row);
    if (!valid) return td_fail(error, "Invalid level-one build, ancestry choices or inventory.");
    actor->level = 1;
    actor->species = TD_HALF_ELF;
    actor->character_class = TD_ROGUE;
    actor->background = TD_MIDDLE_RING_URCHIN;
    if (!td_prepare(db, &row, "SELECT key,value FROM json_each(?1,'$.point_buy')"
                             " WHERE type='integer' AND value BETWEEN 8 AND 15", error)) return false;
    td_bind_text(row, 1, json);
    int count = 0, points = 0;
    static const int costs[] = {0,1,2,3,4,5,7,9};
    int status;
    while ((status = sqlite3_step(row)) == SQLITE_ROW) {
        int index = sqlite3_column_int(row, 0), score = sqlite3_column_int(row, 1);
        actor->ability[index] = score + bonuses[index];
        points += costs[score - 8];
        ++count;
    }
    sqlite3_finalize(row);
    if (status != SQLITE_DONE || count != TD_ABILITY_COUNT || points > 27) return td_fail(error, "Invalid 27-point ability buy.");
    uint32_t trained, ancestry, background;
    if (!build_skills(db, json, "$.class_skills", 4, &trained, error)
        || !build_skills(db, json, "$.ancestry_skills", 2, &ancestry, error)
        || !build_skills(db, json, "$.background_skills", 2, &background, error)
        || !build_skills(db, json, "$.expertise", 2, &actor->expertise, error)) return false;
    const char *const rogue[] = {"acrobatics","athletics","deception","insight","intimidation",
        "investigation","perception","performance","persuasion","sleight-of-hand","stealth"};
    uint32_t allowed = 0;
    for (size_t i = 0; i < sizeof rogue / sizeof rogue[0]; ++i) allowed |= 1u << td_skill_find(rogue[i]);
    if ((trained & ~allowed) || (trained & ancestry) || ((trained | ancestry) & background))
        return td_fail(error, "Duplicate proficiency or invalid rogue skill.");
    actor->proficient_skills = trained | ancestry | background;
    return true;
}

bool td_actor_build(TdCampaign *campaign, const char *id, const char *json, TdError *error)
{
    if (!td_valid_id(id) || !json || strlen(json) > 16384 || strstr(json, "\\u0000"))
        return td_fail(error, "Invalid actor ID or build document.");
    TdActor actor = {0};
    strcpy(actor.id, id);
    sqlite3 *db = campaign->db;
    if (!read_build(db, json, &actor, error) || !td_execute(db, "BEGIN IMMEDIATE", error)) return false;
    sqlite3_stmt *row = NULL;
    bool ok = td_actor_add(campaign, &actor, error)
        && td_prepare(db, &row, "INSERT INTO starting_pack(actor_id,copper,items)"
            " VALUES(?1,json_extract(?2,'$.copper'),json_extract(?2,'$.inventory'))", error);
    if (ok) {
        td_bind_text(row, 1, id);
        td_bind_text(row, 2, json);
        ok = td_step_done(db, row, error);
    }
    sqlite3_finalize(row);
    return td_close_transaction(db, ok, error);
}

bool td_start_equipment(sqlite3 *db, TdPlayState *state, TdError *error)
{
    sqlite3_stmt *row = NULL;
    // A supplied workshop kit replaces the actor kit, including an empty kit.
    const char *sql =
        "WITH kit AS (SELECT p.copper,coalesce(json_extract(w.document,'$.treedaleStart.items'),p.items) items"
        " FROM workshop w LEFT JOIN starting_pack p ON p.actor_id=?1)"
        " SELECT kit.copper,i.key,i.value FROM kit LEFT JOIN json_each(kit.items) i WHERE kit.items IS NOT NULL";
    if (!td_prepare(db, &row, sql, error)) return false;
    td_bind_text(row, 1, state->actor.id);
    bool supplied = false, leather = false;
    int status;
    while ((status = sqlite3_step(row)) == SQLITE_ROW) {
        supplied = true;
        if (!state->independent) state->copper = sqlite3_column_int(row, 0);
        if (sqlite3_column_type(row, 1) == SQLITE_NULL) continue;
        const char *name = td_column_text(row, 1);
        leather |= !strcmp(name, "Leather");
        if (!td_add_inventory_quantity(db, name, sqlite3_column_int(row, 2), error)) break;
    }
    sqlite3_finalize(row);
    if (status == SQLITE_ROW) return false;
    if (status != SQLITE_DONE) return td_fail(error, "Could not read the saved starting pack.");
    if (!supplied) {
        if (state->actor.character_class == TD_FIGHTER) return td_fighter_kit(db,&state->actor,error);
        bool rogue = state->actor.character_class == TD_ROGUE;
        if (!td_add_inventory(db, "Shortbow", error) || !td_add_inventory_quantity(db, "Arrows", 20, error))
            return false;
        if (state->actor.character_class == TD_WARLOCK) {
            static const struct { const char *name; int quantity; } kit[] = {
                {"Leather",1}, {"Dagger",2}, {"Quarterstaff",1}, {"Arcane Focus",1},
                {"Backpack",1}, {"Crowbar",1}, {"Hammer",1}, {"Piton",10},
                {"Torch",10}, {"Tinderbox",1}, {"Rations (1 day)",10},
                {"Waterskin",1}, {"Rope, Hempen (50 feet)",1}
            };
            for (size_t i=0; i<sizeof kit/sizeof kit[0]; ++i)
                if (!td_add_inventory_quantity(db, kit[i].name, kit[i].quantity, error)) return false;
            return td_start_leather(db, &state->actor, error);
        }
        if (!rogue) return td_add_inventory(db, "Quarterstaff", error);
        if (!td_add_inventory(db, "Rapier", error) || !td_add_inventory(db, "Thieves' Tools", error)
            || !td_add_inventory(db, "Leather", error)) return false;
        leather = true;
    }
    return !leather || td_start_leather(db, &state->actor, error);
}

/* Manual GM inputs use a controlled vocabulary. A save asks for a ruling,
   never fabricates a spell, an affliction or its duration. */
bool td_character_roll(TdCampaign *campaign, const TdPlayState *state, const TdEncounter *encounter,
                       TdPlayDice *dice, TdError *error)
{
    static const char *const tools[] = {"thieves", "disguise", "forgery"};
    static const char *const items[] = {"Thieves' Tools", "Disguise Kit", "Forgery Kit"};
    const TdActor *actor = &state->actor;
    sqlite3 *db = campaign->db;
    bool tool = !strcmp(dice->command->action, "tool-check");
    char ability[4], tag[20] = "";
    const char *input = dice->command->target;
    int dc, end = 0;
    if (sscanf(input, "%3[a-z]%*[ ]%2d%n", ability, &dc, &end) != 2 || dc < 1
        || (input[end] && (input[end] != ' ' || strlen(input + end + 1) >= sizeof tag)))
        return td_fail(error, "Expected ability, DC and optional save effect or required tool.");
    if (input[end]) strcpy(tag, input + end + 1);
    int stat = TD_STR;
    while (stat < TD_ABILITY_COUNT && strcmp(ability, ability_names[stat])) ++stat;
    if (stat == TD_ABILITY_COUNT) return td_fail(error, "Unknown ability.");
    bool fey = td_fey_ancestry(actor);
    bool immune = false;
    int modifier = td_actor_save_modifier(actor, stat);
    TdEdge edge = td_condition_save_edge(encounter, 0, stat);
    if (tool) {
        int i = 0;
        while (i < 3 && strcmp(tag, tools[i])) ++i;
        if (i == 3) return td_fail(error, "Choose thieves, disguise or forgery.");
        TdInventoryItem item;
        if (!td_inventory_find(db, items[i], &item, error)) return false;
        if (!item.id || item.unidentified) return td_fail(error, "You need %s.", items[i]);
        bool trained = td_tool_proficient(actor, tag);
        modifier = actor->ability[stat] / 2 - 5 + (trained ? 2 + (actor->level - 1) / 4 : 0);
        edge = TD_NORMAL;
        if (!td_contagion_skill_edge(db, actor->id, stat, &edge, error)) return false;
    }
    if (stat <= TD_CON && !td_load_skill_edge(campaign, actor, stat, &edge, error)) return false;
    if (!tool && !strcmp(tag, "charm")) {
        if (fey) edge = edge == TD_DISADVANTAGE ? TD_NORMAL : TD_ADVANTAGE;
    } else if (!tool && !strcmp(tag, "magical-sleep")) {
        immune = fey;
    } else if (!tool && tag[0]) return td_fail(error, "Use charm, magical-sleep or omit the effect.");
    int total = 0;
    bool success = immune;
    if (!immune && !td_resolve_save(dice, modifier, dc, edge, &total, &success, error)) return false;
    snprintf(dice->character_roll, sizeof dice->character_roll,
             ",\"%s\":{\"ability\":\"%s\",\"tag\":\"%s\",\"modifier\":%d,\"dc\":%d,"
             "\"total\":%d,\"immune\":%s,\"success\":%s}", tool ? "tool_check" : "save",
             ability, tag, modifier, dc, total, immune ? "true" : "false", success ? "true" : "false");
    if (immune) snprintf(dice->result->message, sizeof dice->result->message, "Fey Ancestry prevents magical sleep.");
    else snprintf(dice->result->message, sizeof dice->result->message, "%s %s %d vs DC %d: %s.",
                  ability, tool ? "tool check" : "save", total, dc, success ? "success" : "failure");
    return true;
}
