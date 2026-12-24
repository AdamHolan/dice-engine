/* Carrying lineage and concentration rules adapted from Open Game Master
   mt-species-traits.ts and condition-effects-spells.ts.
   Copyright (c) 2026 Kaleb Lutterman. See ../OGM-LICENSE. */
#include "game_internal.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

static const char *const species_names[] = {
    [TD_SPECIES_UNSET] = "none",
    [TD_GOLIATH] = "goliath", [TD_FIRBOLG] = "firbolg", [TD_BUGBEAR] = "bugbear",
    [TD_ORC] = "orc", [TD_CENTAUR] = "centaur", [TD_HALF_ELF] = "half-elf",
};

bool td_actor_effects_migrate(sqlite3 *db, TdError *error)
{
    /* Before this migration the moonbeam row distinguished the two spells. */
    return td_execute(db,
        "ALTER TABLE actor ADD species INTEGER NOT NULL DEFAULT 0 CHECK(species BETWEEN 0 AND 6);"
        "ALTER TABLE play_state ADD concentration_kind INTEGER NOT NULL DEFAULT 0"
        " CHECK(concentration_kind BETWEEN 0 AND 5);"
        "UPDATE play_state SET concentration_kind=CASE"
        " WHEN EXISTS(SELECT 1 FROM moonbeam WHERE owner=play_state.id) THEN 2 ELSE 1 END"
        " WHERE concentration_until>seconds;", error);
}

const char *td_species_name(TdSpecies species)
{
    if (species == TD_CUSTOM_DARKVISION) return "custom-lineage";
    return species >= TD_SPECIES_UNSET && species <= TD_HALF_ELF ? species_names[species] : NULL;
}

bool td_species_apply(sqlite3 *db, const TdActor *actor, TdPlayDice *dice, TdError *error)
{
    if (actor->species == TD_CUSTOM_DARKVISION)
        return td_fail(error, "The starting profile fixes this actor's lineage.");
    for (TdSpecies species = TD_SPECIES_UNSET; species <= TD_HALF_ELF; ++species) {
        const char *name = td_species_name(species);
        if (strcasecmp(dice->command->target, name)) continue;
        sqlite3_stmt *statement = NULL;
        if (!td_prepare(db, &statement, "UPDATE actor SET species=?2 WHERE id=?1", error)) return false;
        td_bind_text(statement, 1, actor->id);
        sqlite3_bind_int(statement, 2, species);
        bool ok = td_step_done(db, statement, error);
        sqlite3_finalize(statement);
        if (ok) snprintf(dice->result->message, sizeof dice->result->message, "Species set to %s.", name);
        return ok;
    }
    return td_fail(error, "Use species goliath, firbolg, bugbear, orc, centaur, half-elf, or none.");
}

TdConcentration td_active_concentration(const TdPlayState *state)
{
    return state->concentration_until > state->seconds ? state->concentration : TD_CONCENTRATION_NONE;
}

const char *td_concentration_name(TdConcentration effect)
{
    static const char *const names[] = {
        [TD_SHIELD_OF_FAITH] = "Shield of Faith",
        [TD_MOONBEAM] = "Moonbeam",
        [TD_BULL_STRENGTH] = "Enhance Ability (Bull's Strength)",
        [TD_ENLARGED] = "Enlarge",
        [TD_REDUCED] = "Reduce",
        [TD_HOLD_PERSON] = "Hold Person",
        [TD_PHANTASMAL_KILLER] = "Phantasmal Killer",
        [TD_WEIRD] = "Weird",
        [TD_FLESH_TO_STONE] = "Flesh to Stone",
        [TD_HIDEOUS_LAUGHTER_CONC] = "Hideous Laughter",
        [TD_GUST_OF_WIND] = "Gust of Wind",
        [TD_FOG_CLOUD] = "Fog Cloud",
        [TD_STINKING_CLOUD] = "Stinking Cloud",
        [TD_CLOUDKILL] = "Cloudkill",
        [TD_INCENDIARY_CLOUD] = "Incendiary Cloud",
        [TD_SLEET_STORM] = "Sleet Storm",
        [TD_SPIKE_GROWTH] = "Spike Growth",
        [TD_ENTANGLE] = "Entangle",
        [TD_WEB] = "Web",
        [TD_BLACK_TENTACLES] = "Black Tentacles",
        [TD_INSECT_PLAGUE] = "Insect Plague",
        [TD_WALL_OF_FIRE] = "Wall of Fire",
        [TD_WALL_OF_THORNS] = "Wall of Thorns",
        [TD_BLADE_BARRIER] = "Blade Barrier",
        [TD_POLYMORPH] = "Polymorph",
        [TD_HOLD_MONSTER] = "Hold Monster", [TD_HEX] = "Hex", [TD_INVISIBILITY] = "Invisibility",
        [TD_HELD_SPELL] = "Readied spell", [TD_BLESS] = "Bless",
    };
    return names[effect];
}

void td_end_concentration(TdPlayState *state)
{
    memset(&state->mark, 0, sizeof state->mark);
    state->concentration = TD_CONCENTRATION_NONE;
    state->concentration_until = 0;
    state->zone = (TdZone){0};
    state->bless = (TdModifierSource){0};
    state->projected_effect = (TdActorEffect){0};
}

bool td_targeted_effects_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "CREATE TABLE actor_effect ("
        " source_id TEXT PRIMARY KEY REFERENCES actor(id) ON DELETE CASCADE,"
        " target_kind INTEGER NOT NULL CHECK(target_kind IN (0,1)),"
        " target_id TEXT NOT NULL, kind INTEGER NOT NULL CHECK(kind IN (4,5)), expires INTEGER NOT NULL);"
        "INSERT INTO actor_effect(source_id,target_kind,target_id,kind,expires)"
        " SELECT actor_id,0,actor_id,concentration_kind,concentration_until FROM play_state"
        " WHERE concentration_kind IN (4,5) AND concentration_until>seconds;"
        "CREATE TABLE spell_consent (npc_id TEXT NOT NULL REFERENCES npc_combatant(id) ON DELETE CASCADE,"
        " spell TEXT NOT NULL, willing INTEGER NOT NULL CHECK(willing IN (0,1)), PRIMARY KEY(npc_id,spell));"
        "ALTER TABLE game_event ADD details TEXT NOT NULL DEFAULT '{}';"
        "PRAGMA user_version=18;", error);
}

bool td_game_npc_size_consent(TdCampaign *campaign, const char *npc_id, bool willing, TdError *error)
{
    if (!td_valid_id(npc_id)) return td_fail(error, "Invalid NPC ID.");
    sqlite3 *db = campaign->db;
    sqlite3_stmt *statement = NULL;
    const char *sql = "INSERT INTO spell_consent(npc_id,spell,willing)"
        " SELECT id,'enlarge-reduce',?2 FROM npc_combatant WHERE id=?1"
        " ON CONFLICT(npc_id,spell) DO UPDATE SET willing=excluded.willing";
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, npc_id);
    sqlite3_bind_int(statement, 2, willing);
    bool ok = td_step_done(db, statement, error)
        && (sqlite3_changes(db) == 1 || td_fail(error, "No NPC with that ID."));
    sqlite3_finalize(statement);
    return ok;
}

bool td_npc_consent_query(sqlite3 *db, TdActorRef target, const char *scope,
                          TdConsentFacts *facts, TdError *error)
{
    if (!db || !facts || target.kind != TD_NPC_ACTOR || !td_valid_id(target.id) || !td_valid_id(scope))
        return td_fail(error, "A consent query needs a valid NPC, scope, database and output.");
    *facts = (TdConsentFacts){0};
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement,
                    "SELECT willing FROM spell_consent WHERE npc_id=?1 AND spell=?2", error)) return false;
    td_bind_text(statement, 1, target.id);
    td_bind_text(statement, 2, scope);
    int row = sqlite3_step(statement);
    if (row == SQLITE_ROW) {
        facts->recorded = true;
        facts->willing = sqlite3_column_int(statement, 0) != 0;
    }
    sqlite3_finalize(statement);
    return row == SQLITE_ROW || row == SQLITE_DONE || td_fail(error, "Could not read spell consent.");
}

bool td_actor_effect_load(sqlite3 *db, const char *source, TdActorEffect *effect, TdError *error)
{
    *effect = (TdActorEffect){0};
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, "SELECT target_kind,target_id,kind,expires FROM actor_effect WHERE source_id=?1",
                    error)) return false;
    td_bind_text(statement, 1, source);
    int row = sqlite3_step(statement);
    if (row == SQLITE_ROW) {
        effect->target.kind = sqlite3_column_int(statement, 0);
        snprintf(effect->target.id, sizeof effect->target.id, "%s", td_column_text(statement, 1));
        effect->kind = sqlite3_column_int(statement, 2);
        effect->expires = sqlite3_column_int(statement, 3);
    }
    sqlite3_finalize(statement);
    return row == SQLITE_ROW || row == SQLITE_DONE || td_fail(error, "Could not read timed actor effects.");
}

bool td_actor_effect_save(sqlite3 *db, const TdPlayState *state, TdError *error)
{
    const TdActorEffect *effect = &state->projected_effect;
    bool active = effect->kind && effect->expires > state->seconds && td_active_concentration(state) == effect->kind;
    const char *sql = active ?
        "INSERT INTO actor_effect(source_id,target_kind,target_id,kind,expires) VALUES(?1,?2,?3,?4,?5)"
        " ON CONFLICT(source_id) DO UPDATE SET target_kind=excluded.target_kind,target_id=excluded.target_id,"
        " kind=excluded.kind,expires=excluded.expires"
        : "DELETE FROM actor_effect WHERE source_id=?1";
    sqlite3_stmt *statement = NULL;
    if (!td_prepare(db, &statement, sql, error)) return false;
    td_bind_text(statement, 1, state->actor.id);
    if (active) {
        sqlite3_bind_int(statement, 2, effect->target.kind);
        td_bind_text(statement, 3, effect->target.id);
        sqlite3_bind_int(statement, 4, effect->kind);
        sqlite3_bind_int(statement, 5, effect->expires);
    }
    bool ok = td_step_done(db, statement, error);
    sqlite3_finalize(statement);
    return ok;
}

TdConcentration td_size_effect(const TdPlayState *state, TdActorKind kind, const char *id)
{
    const TdActorEffect *effect = &state->projected_effect;
    if (effect->expires > state->seconds && effect->kind == td_active_concentration(state)
        && effect->target.kind == kind && !strcmp(effect->target.id, id))
        return effect->kind;
    return TD_CONCENTRATION_NONE;
}
