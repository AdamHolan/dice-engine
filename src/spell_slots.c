#include "game_internal.h"
#include "registered-spells.inc"

#include <stdio.h>
#include <string.h>

static const int full_caster_slots[21][TD_SPELL_LEVELS] = {
#include "spell-slots.inc"
};

void td_full_caster_slots(int level, int slots[TD_SPELL_LEVELS])
{
    memcpy(slots, full_caster_slots[level], sizeof full_caster_slots[level]);
}

/* Existing saves keep their original low-level columns. Each higher count fits in three bits. */
int td_pack_spell_slots(const int slots[TD_SPELL_LEVELS], int first)
{
    unsigned packed = 0;
    for (int i = TD_SPELL_LEVELS - 1; i >= first; --i) packed = (packed << 3) | (unsigned)slots[i];
    return (int)packed;
}

void td_unpack_spell_slots(int packed, int slots[TD_SPELL_LEVELS], int first)
{
    unsigned remaining = (unsigned)packed;
    for (int i = first; i < TD_SPELL_LEVELS; ++i) {
        slots[i] = (int)(remaining & 7);
        remaining >>= 3;
    }
}

bool td_extended_spell_slots_migrate(sqlite3 *db, TdError *error)
{
    return td_execute(db,
        "ALTER TABLE play_state ADD higher_slots INTEGER NOT NULL DEFAULT 0 CHECK(higher_slots BETWEEN 0 AND 262143);"
        "ALTER TABLE npc_combatant ADD higher_slots INTEGER NOT NULL DEFAULT 0 CHECK(higher_slots BETWEEN 0 AND 262143);"
        "ALTER TABLE npc_combatant ADD second_slots INTEGER NOT NULL DEFAULT 0 CHECK(second_slots BETWEEN 0 AND 3);"
        "ALTER TABLE npc_combatant ADD cold_defense INTEGER NOT NULL DEFAULT 0 CHECK(cold_defense BETWEEN 0 AND 3);"
        "CREATE TABLE unprepared_spell(actor_id TEXT NOT NULL REFERENCES actor(id),"
        " spell TEXT NOT NULL, PRIMARY KEY(actor_id,spell));", error);
}

bool td_seed_extended_spell_slots(sqlite3 *db, TdError *error)
{
    sqlite3_stmt *row = NULL;
    const char *sql = "UPDATE play_state SET higher_slots=?2 WHERE caster_loadout AND actor_id IN"
                      " (SELECT id FROM actor WHERE level=?1)";
    if (!td_prepare(db, &row, sql, error)) return false;
    bool ok = true;
    for (int level = 7; ok && level <= 20; ++level) {
        sqlite3_bind_int(row, 1, level);
        sqlite3_bind_int(row, 2, td_pack_spell_slots(full_caster_slots[level], 3));
        ok = td_step_done(db, row, error);
        sqlite3_reset(row);
    }
    sqlite3_finalize(row);
    if (!ok || !td_prepare(db, &row,
        "UPDATE npc_combatant SET second_slots=?1,higher_slots=?2 WHERE caster", error)) return false;
    sqlite3_bind_int(row, 1, full_caster_slots[18][1]);
    sqlite3_bind_int(row, 2, td_pack_spell_slots(full_caster_slots[18], 3));
    ok = td_step_done(db, row, error);
    sqlite3_finalize(row);
    return ok;
}

const char *td_known_spells(bool archmage, int level)
{
    if (archmage) return TD_REGISTERED_THROUGH_9 "hold-monster, polymorph, cure-wounds, healing-word, mass-healing-word, mass-cure-wounds, magic-missile, fog-cloud, grease, entangle, mage-armor, hold-person, spike-growth, web, lesser-restoration, counterspell, stinking-cloud, sleet-storm, cloudkill, insect-plague, incendiary-cloud, black-tentacles, wall-of-fire, phantasmal-killer, flesh-to-stone, wall-of-thorns, blade-barrier";
    if (level >= 17) return TD_REGISTERED_THROUGH_9 "hold-monster, polymorph, cure-wounds, healing-word, mass-healing-word, mass-cure-wounds, magic-missile, shield-of-faith, bless, fog-cloud, grease, entangle, moonbeam, enhance-ability, enlarge-reduce, hold-person, spike-growth, web, lesser-restoration, greater-restoration, gust-of-wind, stinking-cloud, sleet-storm, cloudkill, insect-plague, incendiary-cloud, black-tentacles, wall-of-fire, phantasmal-killer, flesh-to-stone, wall-of-thorns, blade-barrier, regenerate";
    if (level >= 15) return TD_REGISTERED_THROUGH_8 "hold-monster, polymorph, cure-wounds, healing-word, mass-healing-word, mass-cure-wounds, magic-missile, shield-of-faith, bless, fog-cloud, grease, entangle, moonbeam, enhance-ability, enlarge-reduce, hold-person, spike-growth, web, lesser-restoration, greater-restoration, gust-of-wind, stinking-cloud, sleet-storm, cloudkill, insect-plague, incendiary-cloud, black-tentacles, wall-of-fire, phantasmal-killer, flesh-to-stone, wall-of-thorns, blade-barrier, regenerate";
    if (level >= 13) return TD_REGISTERED_THROUGH_7 "hold-monster, polymorph, cure-wounds, healing-word, mass-healing-word, mass-cure-wounds, magic-missile, shield-of-faith, bless, fog-cloud, grease, entangle, moonbeam, enhance-ability, enlarge-reduce, hold-person, spike-growth, web, lesser-restoration, greater-restoration, gust-of-wind, stinking-cloud, sleet-storm, cloudkill, insect-plague, black-tentacles, wall-of-fire, phantasmal-killer, flesh-to-stone, wall-of-thorns, blade-barrier, regenerate";
    if (level >= 11) return TD_REGISTERED_THROUGH_6 "hold-monster, polymorph, cure-wounds, healing-word, mass-healing-word, mass-cure-wounds, magic-missile, shield-of-faith, bless, fog-cloud, grease, entangle, moonbeam, enhance-ability, enlarge-reduce, hold-person, spike-growth, web, lesser-restoration, greater-restoration, gust-of-wind, stinking-cloud, sleet-storm, cloudkill, insect-plague, black-tentacles, wall-of-fire, phantasmal-killer, flesh-to-stone, wall-of-thorns, blade-barrier";
    if (level >= 9) return TD_REGISTERED_THROUGH_5 "hold-monster, polymorph, cure-wounds, healing-word, mass-healing-word, mass-cure-wounds, magic-missile, shield-of-faith, bless, fog-cloud, grease, entangle, moonbeam, enhance-ability, enlarge-reduce, hold-person, spike-growth, web, lesser-restoration, greater-restoration, gust-of-wind, stinking-cloud, sleet-storm, cloudkill, insect-plague, black-tentacles, wall-of-fire, phantasmal-killer";
    if (level >= 7) return TD_REGISTERED_THROUGH_4 "polymorph, cure-wounds, healing-word, mass-healing-word, magic-missile, shield-of-faith, bless, fog-cloud, grease, entangle, moonbeam, enhance-ability, enlarge-reduce, hold-person, spike-growth, web, lesser-restoration, gust-of-wind, stinking-cloud, sleet-storm, black-tentacles, wall-of-fire, phantasmal-killer";
    if (level >= 5) return TD_REGISTERED_THROUGH_3 "cure-wounds, healing-word, mass-healing-word, magic-missile, shield-of-faith, bless, fog-cloud, grease, entangle, moonbeam, enhance-ability, enlarge-reduce, hold-person, spike-growth, web, lesser-restoration, gust-of-wind, stinking-cloud, sleet-storm";
    if (level >= 3) return TD_REGISTERED_THROUGH_2 "cure-wounds, healing-word, magic-missile, shield-of-faith, bless, fog-cloud, grease, entangle, moonbeam, enhance-ability, enlarge-reduce, hold-person, spike-growth, web, lesser-restoration, gust-of-wind";
    return level > 0 ? TD_REGISTERED_THROUGH_1 "cure-wounds, healing-word, magic-missile, shield-of-faith, bless, fog-cloud, grease, entangle" : "";
}

static bool known_cantrip(const char *slug)
{
    return !strcmp(slug, "minor-illusion") || td_registered_cantrip(slug);
}

const TdCasterProfile *td_caster_profile(const char *id)
{
    static const TdCasterProfile profiles[] = {
#include "caster-profiles.inc"
    };
    for (size_t i=0; i<sizeof profiles / sizeof profiles[0]; ++i)
        if (!strcmp(id, profiles[i].id)) return &profiles[i];
    return NULL;
}

// The start event pins effective traits. Keep the creation row and legacy
// loadouts intact, including generic actors that only use spell fixtures.
void td_profile_traits(TdActor *actor, const char *profile_id)
{
    TdFighterStart fighter = td_fighter_start(profile_id);
    if (fighter.skills) {
        actor->character_class = TD_FIGHTER;
        actor->style = fighter.style;
        actor->champion = fighter.champion && actor->level >= 3;
        actor->proficient_skills |= fighter.skills;
        return;
    }
    const TdCasterProfile *p = profile_id ? td_caster_profile(profile_id) : NULL;
    if (!p) return;
    if (p->character_class) actor->character_class = p->character_class;
    if (p->lineage) actor->species = p->lineage;
}

bool td_vessel_carried(sqlite3 *db, const TdPlayState *state, bool *carried, TdError *error)
{
    *carried = false;
    if (!state->profile || !state->profile->vessel) return true;
    TdInventoryItem item;
    if (!td_inventory_find(db, state->profile->vessel, &item, error)) return false;
    *carried = (!state->profile->respite || (item.id == state->pocket.item && !state->pocket.until))
        && item.quantity > 0 && !item.unidentified && !strcmp(item.name, state->profile->vessel);
    return true;
}

unsigned td_grant_bit(const TdPlayState *state, const char *spell)
{
    if (state->profile) for (unsigned i=0; i<8 && state->profile->grants[i]; ++i)
        if (!strcmp(state->profile->grants[i], spell)) return 1u<<i;
    return 0;
}

static const char *player_book(const TdPlayState *state)
{
    if (state->profile) return state->profile->known;
    return td_known_spells(false, state->caster_loadout ? state->actor.level : 0);
}

static bool spell_in_list(const char *list, const char *slug)
{
    while (*list) {
        size_t length = strcspn(list, ",");
        if (strlen(slug) == length && !strncmp(list, slug, length)) return true;
        list += length;
        if (*list) list += 2;
    }
    return false;
}

static bool load_unprepared(sqlite3 *db, const char *actor, char list[TD_SPELL_LIST_MAX], TdError *error)
{
    sqlite3_stmt *row = NULL;
    if (!td_prepare(db, &row,
        "SELECT COALESCE(group_concat(spell,', '),'') FROM unprepared_spell WHERE actor_id=?1", error)) return false;
    td_bind_text(row, 1, actor);
    bool ok = sqlite3_step(row) == SQLITE_ROW;
    if (ok) snprintf(list, TD_SPELL_LIST_MAX, "%s", td_column_text(row, 0));
    sqlite3_finalize(row);
    return ok || td_fail(error, "Could not read the caster's preparation.");
}

bool td_player_spell_preparation(sqlite3 *db, const TdPlayState *state, const char *request, TdError *error)
{
    char slug[TD_MAX_ACTOR_ID + 1] = "";
    size_t length = strcspn(request, " @");
    if (!length || length >= sizeof slug) return td_fail(error, "Name a spell in the caster's spellbook.");
    memcpy(slug, request, length);
    if (!spell_in_list(player_book(state), slug))
        return td_fail(error, "This caster does not know %s.", slug);
    if (known_cantrip(slug)) return true;
    char unprepared[TD_SPELL_LIST_MAX];
    return load_unprepared(db, state->actor.id, unprepared, error)
        && (!spell_in_list(unprepared, slug) || td_fail(error, "%s is not prepared.", slug));
}

bool td_spellbook_view(sqlite3 *db, const TdPlayState *state, TdGameView *view, TdError *error)
{
    const char *known = player_book(state);
    view->known_spells = known;
    if (!*known) return true;
    char unprepared[TD_SPELL_LIST_MAX];
    if (!load_unprepared(db, state->actor.id, unprepared, error)) return false;
    size_t used = 0;
    while (*known) {
        size_t length = strcspn(known, ",");
        char slug[TD_MAX_ACTOR_ID + 1];
        snprintf(slug, sizeof slug, "%.*s", (int)length, known);
        if (known_cantrip(slug) || !spell_in_list(unprepared, slug)) {
            size_t space = sizeof view->prepared_spells - used;
            int written = snprintf(view->prepared_spells + used, space, "%s%s", used ? ", " : "", slug);
            if (written < 0 || (size_t)written >= space) return td_fail(error, "Prepared spell list is too long.");
            used += (size_t)written;
        }
        known += length;
        if (*known) known += 2;
    }
    return true;
}

bool td_prepare_spell(sqlite3 *db, const TdPlayState *state, TdPlayDice *dice, TdError *error)
{
    if (state->profile) return td_fail(error, "This profile has a fixed spell list.");
    const char *slug = dice->command->target;
    const char *known = player_book(state);
    if (!spell_in_list(known, slug)) return td_fail(error, "Name a spell in the caster's spellbook.");
    if (known_cantrip(slug)) return td_fail(error, "%s is a known cantrip and needs no preparation.", slug);
    bool prepare = !strcmp(dice->command->action, "prepare-spell");
    const char *sql = prepare ? "DELETE FROM unprepared_spell WHERE actor_id=?1 AND spell=?2"
        : "INSERT OR IGNORE INTO unprepared_spell(actor_id,spell) VALUES(?1,?2)";
    sqlite3_stmt *row = NULL;
    if (!td_prepare(db, &row, sql, error)) return false;
    td_bind_text(row, 1, state->actor.id);
    td_bind_text(row, 2, slug);
    bool ok = td_step_done(db, row, error);
    sqlite3_finalize(row);
    if (ok) snprintf(dice->result->message, sizeof dice->result->message,
                     "%s is %s.", slug, prepare ? "prepared" : "no longer prepared");
    return ok;
}
