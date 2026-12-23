#ifndef TREEDALE_INTERNAL_H
#define TREEDALE_INTERNAL_H

#include "treedale.h"
#include <sqlite3.h>

enum { TD_SAVE_VERSION = 81 };
typedef enum { TD_FORM_NONE, TD_FORM_WOLF, TD_FORM_GIANT_RAT, TD_BODY_JELLY, TD_BODY_BEETLE } TdFormKind;

struct TdCampaign {
    sqlite3 *db;
    TdCatalog *catalog;
};

bool td_fail(TdError *error, const char *format, ...);
bool td_execute(sqlite3 *db, const char *sql, TdError *error);
bool td_prepare(sqlite3 *db, sqlite3_stmt **statement, const char *sql, TdError *error);
bool td_step_done(sqlite3 *db, sqlite3_stmt *statement, TdError *error);
void td_bind_text(sqlite3_stmt *statement, int index, const char *value);
const char *td_column_text(sqlite3_stmt *statement, int index);
bool td_close_transaction(sqlite3 *db, bool ok, TdError *error);
/* Caller holds a write transaction and must roll it back on failure.
   Results are provisional until that transaction commits. */
bool td_game_submit_in_transaction(TdCampaign *campaign, const TdGameCommand *command,
                                   TdGameResult *result, TdError *error);
bool td_check_submit_in_transaction(TdCampaign *campaign, const TdCheck *check, TdD20 die,
                                    void *die_context, TdCheckResult *result, TdError *error);
/* from_version=0 initializes game tables after the base workshop is indexed.
   Upgrades back up existing saves. Caller owns the write transaction. */
bool td_pressure_schema(sqlite3 *, TdError *);
bool td_pressure_import(sqlite3 *, TdError *);
bool td_water_schema(sqlite3 *, TdError *);
bool td_water_import(sqlite3 *, TdError *);
bool td_lot_schema(sqlite3 *, TdError *);
bool td_service_schema(sqlite3 *, TdError *);
bool td_expedition_schema(sqlite3 *, TdError *);
bool td_expedition_import(sqlite3 *, TdError *);
bool td_save_migrate(sqlite3 *db, int from_version, TdError *error);
bool td_valid_id(const char *id);
int td_random_die(int sides);
bool td_contagion_skill_edge(sqlite3 *db, const char *actor_id, TdAbility ability,
                             TdEdge *edge, TdError *error);
bool td_game_migrate(sqlite3 *db, TdError *error);
bool td_encounter_migrate(sqlite3 *db, TdError *error);
bool td_tactics_migrate(sqlite3 *db, TdError *error);
bool td_terrain_migrate(sqlite3 *db, TdError *error);
bool td_regeneration_migrate(sqlite3 *db, TdError *error);
bool td_petrified_migrate(sqlite3 *db, TdError *error);
bool td_conditions_migrate(sqlite3 *db, int from_version, TdError *error);
bool td_contagion_migrate(sqlite3 *db, TdError *error);
bool td_condition_stun_migrate(sqlite3 *db, TdError *error);
bool td_contagion_prune_clock(sqlite3 *db, int seconds, TdError *error);
bool td_condition_concentration_migrate(sqlite3 *db, TdError *error);
bool td_condition_concentration_laughter_migrate(sqlite3 *db, TdError *error);
bool td_extended_spell_slots_migrate(sqlite3 *db, TdError *error);
bool td_seed_extended_spell_slots(sqlite3 *db, TdError *error);
bool td_necrotic_defense_migrate(sqlite3 *db, TdError *error);
bool td_acid_defense_migrate(sqlite3 *db, TdError *error);
bool td_thunder_defense_migrate(sqlite3 *db, TdError *error);
bool td_areas_migrate(sqlite3 *db, int from_version, TdError *error);
bool td_poison_defense_migrate(sqlite3 *db, TdError *error);
bool td_gust_migrate(sqlite3 *db, TdError *error);
bool td_zone_entries_migrate(sqlite3 *db, TdError *error);
bool td_psychic_defense_migrate(sqlite3 *db, TdError *error);
bool td_lightning_defense_migrate(sqlite3 *db, TdError *error);
bool td_damage_migrate(sqlite3 *db, TdError *error);
bool td_simulation_migrate(sqlite3 *db, TdError *error);
bool td_jobs_migrate(sqlite3 *db, TdError *error);
bool td_zones_migrate(sqlite3 *db, TdError *error);
typedef struct {
    uint32_t skills;
    TdStyle style;
    bool champion;
} TdFighterStart;
TdFighterStart td_fighter_start(const char *target);
void td_profile_traits(TdActor *actor, const char *profile_id);
bool td_zone_profile_migrate(sqlite3 *db, TdError *error);
bool td_zone_roll_guard_migrate(sqlite3 *db, TdError *error);
bool td_support_migrate(sqlite3 *db, TdError *error);
bool td_rest_migrate(sqlite3 *db, TdError *error);
bool td_festival_migrate(sqlite3 *db, TdError *error);
bool td_market_migrate(sqlite3 *db, TdError *error);
bool td_economy_migrate(sqlite3 *db, TdError *error);
bool td_inventory_migrate(sqlite3 *db, TdError *error);
bool td_ammo_migrate(sqlite3 *db, TdError *error);
bool td_load_migrate(sqlite3 *db, TdError *error);
bool td_gear_migrate(sqlite3 *db, TdError *error);
bool td_gear_apply_abilities(sqlite3 *db, TdActor *actor, TdError *error);
bool td_actor_effects_migrate(sqlite3 *db, TdError *error);
bool td_targeted_effects_migrate(sqlite3 *db, TdError *error);
bool td_scene_migrate(sqlite3 *db, TdError *error);
bool td_scene_map_migrate(sqlite3 *db, TdError *error);
bool td_scene_positions_migrate(sqlite3 *db, TdError *error);
bool td_scene_damage_migrate(sqlite3 *db, TdError *error);
bool td_scene_fire_migrate(sqlite3 *db, TdError *error);
bool td_forms_migrate(sqlite3 *db, TdError *error);
bool td_companions_migrate(sqlite3 *db, TdError *error);
bool td_load_skill_edge(TdCampaign *campaign, const TdActor *actor, TdAbility ability, TdEdge *edge, TdError *error);
bool td_catalog_weight(TdCatalog *catalog, const char *name, double *weight_lb, TdError *error);

#endif
