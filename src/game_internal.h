#ifndef TREEDALE_GAME_INTERNAL_H
#define TREEDALE_GAME_INTERNAL_H

#include "internal.h"

/* Project a snapshot under the caller's read or write transaction. */
bool td_dm_project(sqlite3 *db, const TdGameView *view, const char *request,
                   const char *facts, char **result);
const char *td_dm_next(sqlite3 *db, const TdGameView *view);
typedef struct {
    char npc[TD_MAX_ACTOR_ID+1], issue[TD_MAX_ACTOR_ID+1], approach[TD_MAX_ACTOR_ID+1];
    char topic[TD_MAX_ACTOR_ID+1];
    const char *account;
    TdSocialTerms terms;
    int attitude;
    TdCheck check;
} TdSocialAttempt;
typedef struct {
    const char *response;
    char statement[1025], source[TD_MAX_ACTOR_ID+1];
    char speaker[TD_MAX_NAME+1], speaker_fact[TD_MAX_ACTOR_ID+1];
    bool reported;
    char reported_speaker[TD_MAX_NAME+1];
} TdSocialReply;
bool td_dm_overhear(TdCampaign *campaign, const char *id, const char *observer,
                    const char *exchange, char **body);
bool td_dm_statement(sqlite3 *db, const TdSocialAttempt *attempt, TdSocialReply *reply);
bool td_social_expand_profiles(sqlite3 *db, const char *doc, char **expanded);
bool td_social_profile_valid(sqlite3 *db, const char *fact);
bool td_social_prepare(sqlite3 *db, const TdGameCommand *cmd, bool replay, TdSocialAttempt *attempt);
bool td_social_record(sqlite3 *db, const TdGameView *view, const TdSocialAttempt *attempt,
                      const TdCheckResult *roll, TdSocialReply *reply);
bool td_dm_receipts(sqlite3 *db);
bool td_dm_store(sqlite3 *db, const char *id, const char *body);
bool td_dm_allows_fixture(sqlite3 *db);
bool td_dm_memory(sqlite3 *db, const TdGameView *view, char **facts);
bool td_dm_begin(TdCampaign *campaign, const char *save, bool write);
bool td_load_game_view(TdCampaign *campaign, TdGameView *view, TdError *error);
enum { GRAIN_DEADLINE = 18 * 3600, BALANCE_CP = 40 };
enum { CART_OPEN, CART_BOOKED, CART_PLAYER, CART_RIVAL, CART_LEN };
enum { TD_CART_WAGE_CP = 30 };
enum { TD_GRAIN_OFFER, TD_GRAIN_ACCEPTED, TD_GRAIN_PAID };
enum { TD_LOCATION_ID_SIZE = 128 };
enum { TD_GOAL_HOLD, TD_GOAL_SURVIVE, TD_GOAL_HUNT };
enum { TD_OPEN, TD_COVER, TD_WALL, TD_SPEED = 6 };
enum { TD_TRAVEL_SECONDS = 60 };
typedef enum { TD_BLUDGEONING, TD_PIERCING, TD_FORCE, TD_FIRE, TD_RADIANT, TD_LIGHTNING, TD_COLD,
               TD_NECROTIC, TD_ACID, TD_PSYCHIC, TD_THUNDER, TD_POISON, TD_SLASHING, TD_DAMAGE_TYPES } TdDamageType;
typedef struct TdWeaponDef {
    const char *name;
    TdDamageType type;
    int count, sides, versatile, range;
    bool martial, finesse, light, two_handed;
} TdWeaponDef;
typedef enum { TD_LIGHT_ARMOR, TD_MEDIUM_ARMOR, TD_HEAVY_ARMOR, TD_SHIELD_ARMOR } TdArmorKind;
typedef struct TdArmorDef {
    const char *name;
    TdArmorKind kind;
    int ac, strength;
    bool stealth;
} TdArmorDef;
const TdWeaponDef *td_weapon_def(const char *);
bool td_weapon_proficient(const TdActor *, const TdWeaponDef *);
bool td_armor_proficient(const TdActor *, TdArmorKind);
int td_equipment_ac(const TdActor *, int);
bool td_fighter_kit(sqlite3 *, const TdActor *, TdError *);
typedef struct { int amount; TdDamageType type; } TdDamagePart;
typedef enum { TD_NORMAL_DAMAGE, TD_RESISTANCE, TD_IMMUNITY, TD_VULNERABILITY } TdDamageDefense;
typedef enum {
    TD_CONCENTRATION_NONE, TD_SHIELD_OF_FAITH, TD_MOONBEAM, TD_BULL_STRENGTH, TD_ENLARGED, TD_REDUCED,
    TD_HOLD_PERSON, TD_PHANTASMAL_KILLER, TD_WEIRD, TD_FLESH_TO_STONE, TD_GUST_OF_WIND,
    TD_FOG_CLOUD, TD_STINKING_CLOUD, TD_CLOUDKILL, TD_INCENDIARY_CLOUD, TD_SLEET_STORM, TD_HIDEOUS_LAUGHTER_CONC = 16,
    TD_SPIKE_GROWTH = 18, TD_ENTANGLE = 20, TD_WEB, TD_BLACK_TENTACLES = 23, TD_INSECT_PLAGUE,
    TD_WALL_OF_FIRE, TD_WALL_OF_THORNS, TD_BLADE_BARRIER, TD_POLYMORPH, TD_HOLD_MONSTER = 30, TD_HEX = 31, TD_INVISIBILITY = 32,
    TD_HELD_SPELL, TD_BLESS
} TdConcentration;

typedef struct {
    TdConcentration kind;
    TdActorRef target;
    int expires;
} TdActorEffect;

/* Empty for pre-v82 areas and sources without a player cast. Copy by value
   into the trigger frame: a hit can end concentration before it is recorded. */
typedef struct { char id[TD_MAX_ACTOR_ID + 1]; } TdCastOrigin;

enum { TD_BLESS_DURATION = 60 };
typedef enum {
    TD_MODIFIER_NONE, TD_MODIFIER_BLESS, TD_MODIFIER_BANE, TD_MODIFIER_RESISTANCE, TD_MODIFIER_GROUP_LIMIT
} TdModifierGroup;
typedef struct {
    TdCastOrigin origin;
    TdActorRef caster;
    TdModifierGroup group;
    int applied_at, expires;
    size_t recipient_count;
    TdActorRef recipients[TD_FIGHTERS_MAX];
} TdModifierSource;

enum { TD_ORIGIN_JSON_SIZE = TD_MAX_ACTOR_ID + sizeof(",\"origin_cast_id\":\"\"") };
/* Reserve additions separately from the original event limit. A single
   cleanup can end every source, each holding every seat. */
enum { TD_EVENT_BYTES = 4096, TD_TRIGGER_ORIGIN_BYTES = TD_FIGHTERS_MAX * TD_ORIGIN_JSON_SIZE };
enum {
    TD_HOLD_RELEASE_BYTES = sizeof(",\"released_holds\":[]")
        + TD_FIGHTERS_MAX * (TD_MAX_ACTOR_ID + sizeof(",{\"target\":\"\",\"still_restrained\":false}"))
};
bool td_cast_origin_load(sqlite3_stmt *row, int column, TdCastOrigin *origin);
void td_cast_origin_json(const TdCastOrigin *origin, char field[TD_ORIGIN_JSON_SIZE]);

typedef struct {
    char location[TD_LOCATION_ID_SIZE];
    int x, y, level, dx, dy;
    int save_success_numerator, save_success_denominator, roll_pool_guard;
    TdCastOrigin origin;
} TdZone;

typedef struct {
    char name[TD_MAX_NAME + 1], catalog_name[TD_MAX_NAME + 1];
    int quantity, worth, treasure;
    sqlite3_int64 id;
    double weight_lb, pack_weight_lb;
    bool unidentified;
} TdInventoryItem;
#define TD_INVENTORY_COLUMNS "id,name,quantity,catalog_name,worth,treasure,unidentified,weight_lb,pack_weight_lb"

typedef enum { TD_NO_AMMO, TD_ARROWS, TD_NEEDLES, TD_BOLTS, TD_SLING_BULLETS } TdAmmoKind;
typedef struct {
    TdAmmoKind kind;
    int rounds_per_bundle, cost_copper, named_count, bonus;
} TdAmmo;

typedef struct {
    int darkvision_cells;
    bool devils_sight;
} TdVision;

typedef struct {
    int to_hit, piercing_die, bonus, poison_d6, con_dc;
} TdChainAttack;

typedef struct {
    const char *id;
    int level, hit_die;
    TdAbility casting;
    int slot_level, slots;
    bool short_recovery;
    const char *known, *strike_spell;
    TdAbility damage_modifier;
    int push_steps;
    const char *grants[8];
    int ward_hp_per_slot, ward_cold_per_slot, ward_seconds;
    const char *vessel;
    TdDamageType wrath_type;
    bool respite;
    const char *familiar;
    int familiar_hp, familiar_ac, familiar_dex, familiar_walk;
    TdVision familiar_vision;
    TdChainAttack chain_attack;
    int familiar_fly;
    bool familiar_invisibility;
    TdClass character_class;
    TdSpecies lineage;
} TdCasterProfile;
const TdCasterProfile *td_caster_profile(const char *id);

typedef struct {
    TdActor actor;
    char location_id[TD_LOCATION_ID_SIZE];
    char place[TD_MAX_NAME + 1];
    int seconds;
    int copper;
    int hp;
    int max_hp;
    int armor_class;
    int job;
    int secured_at;
    bool found_culvert;
    int stew_stock;
    bool independent; /* Explicit workshop start, no Willowbank scenario. */
    int spell_slots[TD_SPELL_LEVELS];
    int concentration_until;
    TdConcentration concentration;
    TdActorEffect projected_effect;
    TdZone zone;
    int death_successes, death_failures;
    int hit_dice, last_long_rest;
    unsigned turn_flags;
    bool second_wind_spent, action_surge_spent;
    const TdCasterProfile *profile;
    unsigned spent_grants;
    struct {
        sqlite3_int64 item;
        int until;
        bool spent, prepared;
        char outside[TD_LOCATION_ID_SIZE], title[TD_MAX_NAME + 1];
    } pocket;
    struct { int points, expires, cold; } ward;
    struct {
        char target[TD_MAX_ACTOR_ID+1];
        TdAbility ability;
        bool transfer;
    } mark;
    bool caster_loadout, petrified, caltrops_wound;
    bool has_staff, has_bow, has_rapier, has_dagger;
    int speed;
    bool heavy_load;
    TdLoadView combat_load;
    int load_size;
    TdModifierSource bless;
} TdPlayState;


typedef struct {
    char id[TD_MAX_ACTOR_ID + 1];
    char name[TD_MAX_NAME + 1];
    char location_id[TD_LOCATION_ID_SIZE];
    int hp, max_hp, base_ac, dexterity, attack, damage_sides, damage_bonus;
    int spell_slots[TD_SPELL_LEVELS];
    int armor_until;
    int goal;
    TdCombatSide side;
    unsigned defenses;
    bool caster;
    bool rat;
    bool travelling, petrified, caltrops_wound;
    int familiar_walk;
    bool invisible;
    TdFormKind natural_kind;
} TdNpc;

enum { TD_MAX_FORM_SPEED = 8 };
typedef struct {
    const char *slug, *name;
    int cr_eighths, size, hp, ac, speed, saves[TD_ABILITY_COUNT];
    int attack, dice, sides, bonus, prone_dc;
    TdDamageType damage_type;
    unsigned defenses;
    bool pack_tactics;
} TdFormRule;
typedef struct {
    TdFormKind kind;
    int hp, source, expires;
    bool caltrops_wound;
} TdCreatureForm;

typedef enum { TD_BONUS_SPELL, TD_BONUS_READY, TD_BONUS_USED } TdBonus;
typedef struct {
    TdNpc npc;
    TdCreatureForm form;
    int x, y, initiative, remaining;
    int companion_until_round;
    bool reaction, active, disengaged, prone, movement_halted;
    bool flying, landing; /* Path-local. Every flight lands before the command commits. */
    int help_ally, help_target; /* Seat plus one, zero when idle. */
    TdBonus bonus;
} TdFighter;

typedef enum { TD_NO_CONDITION, TD_PARALYZED, TD_FROST_SLOWED, TD_GUIDING_MARK, TD_SHOCKED, TD_CHILL_TOUCH, TD_ACID_ARROW,
               TD_PHANTASMAL_FEAR, TD_WEIRD_FEAR, TD_STONE_RESTRAINT, TD_STONE_TRANSFORMATION, TD_MOCKED, TD_MONSTER_PARALYZED,
               TD_HIDEOUS_LAUGHTER, TD_CONTAGION, TD_DISEASE_STUNNED } TdConditionKind;
typedef enum { TD_CONTAGION_PROGRESSING, TD_CONTAGION_CHOICE_PENDING, TD_CONTAGION_DISEASE_ACTIVE } TdContagionStage;
typedef enum { TD_NO_DISEASE, TD_BLINDING_SICKNESS, TD_FILTH_FEVER, TD_FLESH_ROT,
               TD_MINDFIRE, TD_SEIZURE, TD_SLIMY_DOOM } TdDiseaseKind;
typedef enum { TD_RULE_DISEASE_TURN_NONE, TD_RULE_DISEASE_TURN_CONFUSION } TdRuleDiseaseTurnEffect;
typedef enum { TD_RULE_DISEASE_DAMAGE_NONE, TD_RULE_DISEASE_DAMAGE_STUN } TdRuleDiseaseDamageEffect;
enum { TD_CONDITION_LIMIT = 10 * TD_FIGHTERS_MAX };
typedef struct {
    TdConditionKind kind;
    TdConcentration concentration;
    int source, target, expires, expires_round, dc, damage_dice, successes, failures;
    bool linked_prone;
    TdContagionStage contagion_stage;
    TdDiseaseKind contagion_disease;
    char contagion_caster[TD_MAX_ACTOR_ID + 1];
} TdTimedCondition;

typedef struct {
    int kind, source;
    int x, y, level, expires, dc;
    int end_x, end_y, hot_side;
    unsigned entries, held, burned;
    int rule_snapshot_version, rule_roll_timing, rule_pool_scope;
    int rule_save_numerator, rule_save_denominator, rule_step_count;
    int rule_pool_base_level, rule_pool_count, rule_pool_sides, rule_pool_bonus, rule_pool_per_slot;
    int rule_second_pool_count, rule_second_pool_sides, rule_second_pool_bonus, rule_second_pool_per_slot;
    int rule_second_damage_type;
    int rule_step_ops[6], rule_step_guards[6];
    TdCastOrigin origin;
} TdAreaEffect;

enum {
    TD_GREASE_AREA = 16, TD_BEARINGS_AREA, TD_CALTROPS_AREA = 19, TD_BURNING_WEB_AREA = 22, TD_ICE_STORM_AREA = 29,
    TD_AREA_LIMIT = TD_FIGHTERS_MAX + 24
};

typedef struct {
    const char *slug, *damage_name;
    int kind;
    int min_level, range, duration, drift_steps, damage_dice, dice_per_slot, damage_sides;
    unsigned triggers;
    TdAbility save;
    TdDamageType damage;
    bool dispersible, obscures, knocks_prone, ground_only;
    bool independent, careful_skips, wounds_on_failure, restrains, lightly_obscures;
    bool dexterity_escape, damages_held_at_start;
    int square_size, move_cost, wall_length, hot_depth, cover;
} TdZoneRule;

typedef struct { int x, y, round; bool hidden; int stealth; bool located; } TdTrack;

typedef struct {
    TdTrack tracks[TD_FIGHTERS_MAX][TD_FIGHTERS_MAX];
    TdAreaEffect areas[TD_AREA_LIMIT]; /* Concentration areas use caster seats. Ground hazards use the remaining slots. */
    bool obscured[TD_BOARD_HEIGHT][TD_BOARD_WIDTH];
    bool lightly_obscured[TD_BOARD_HEIGHT][TD_BOARD_WIDTH];
    unsigned char air_cost[TD_BOARD_HEIGHT][TD_BOARD_WIDTH];
    unsigned char movement_cost[TD_BOARD_HEIGHT][TD_BOARD_WIDTH];
    bool spell_walls[TD_BOARD_HEIGHT][TD_BOARD_WIDTH];
    bool wall_heat[TD_BOARD_HEIGHT][TD_BOARD_WIDTH];
    bool spell_cover[TD_BOARD_HEIGHT][TD_BOARD_WIDTH];
    bool hazards[TD_BOARD_HEIGHT][TD_BOARD_WIDTH];
    bool has_difficult_terrain, scene_dark, sneak_used, wrath_used;
    bool magical_darkness;
    TdIllusionView illusion;
    bool knows_illusion[TD_FIGHTERS_MAX];
    const TdPlayState *player_state; /* Borrowed for live observer queries during this command. */
    TdFighter fighters[TD_FIGHTERS_MAX]; /* Seat zero is the player. */
    TdTimedCondition conditions[TD_CONDITION_LIMIT];
    int count, participants, turn, round;
    unsigned zone_entries;
    char ready[TD_MAX_NAME+1];
    enum { TD_NO_PROMPT, TD_AFTER_STEP, TD_AFTER_ACTION } pending;
    bool resuming;
    bool action_spent, player_petrified, player_caltrops_wound;
    unsigned char terrain[TD_BOARD_HEIGHT][TD_BOARD_WIDTH];
    unsigned char area_at[TD_BOARD_HEIGHT][TD_BOARD_WIDTH];
    bool area_links[TD_SCENE_AREAS_MAX + 1][TD_SCENE_AREAS_MAX + 1];
} TdEncounter;

typedef enum { TD_BURST, TD_CONE, TD_LINE, TD_CUBE } TdAreaShape;
typedef struct {
    int x, y;
} TdSquare;

typedef enum { TD_ARRIVE_STEP, TD_ARRIVE_CAREFUL, TD_ARRIVE_TELEPORT } TdArrival;

typedef struct {
    TdSquare origin, direction;
    bool cells[TD_BOARD_HEIGHT][TD_BOARD_WIDTH];
    bool active;
} TdWindArea;

typedef struct {
    char target[TD_MAX_ACTOR_ID + 1];
    int total, dc;
    bool saved, rolled;
} TdWindSave;

typedef enum { TD_PUSH_OPEN, TD_PUSH_EDGE, TD_PUSH_TERRAIN, TD_PUSH_OCCUPIED } TdPushStep;
typedef struct {
    const char *effect, *stop;
    char target[TD_MAX_ACTOR_ID + 1];
    TdSquare from, to;
    int distance, moved, moonbeam_damage;
} TdForcedMove;

typedef struct {
    char target[TD_MAX_ACTOR_ID + 1];
    int athletics, defense;
    bool won, automatic;
} TdShoveResult;
typedef struct {
    size_t first_die;
    int count, sides, bonus;
} TdPoolGroupReceipt;
typedef struct {
    TdActorRef target;
    int total, cover, damage, second_damage, pool, second_pool;
    size_t pool_group_count;
    TdPoolGroupReceipt pool_groups[2];
    bool saved, rolled;
} TdSpellSaveTarget;
typedef struct {
    int distance_cells;
    bool within_range, line_of_effect, visible;
} TdActorTargetFacts;
typedef struct {
    TdActorTargetFacts facts;
    TdTargetRejection rejection;
    bool eligible;
} TdActorTargetCheck;
typedef struct {
    int distance_cells;
    bool open_square, within_range, line_of_effect;
    TdTargetRejection rejection;
    bool eligible;
} TdTargetGeometryCheck;
typedef struct {
    const char *spell, *damage_type, *save_ability, *second_type;
    char caster[TD_MAX_ACTOR_ID + 1], countered_by[TD_MAX_ACTOR_ID + 1];
    int level, dc, pool, second_pool;
    size_t pool_group_count;
    TdPoolGroupReceipt pool_groups[2];
    TdSquare origin, aim;
    size_t hit_count, candidate_count;
    TdSpellSaveTarget hits[TD_FIGHTERS_MAX];
    TdTargetCandidate candidates[TD_FIGHTERS_MAX];
} TdAreaCast;

enum { TD_DIRECT_SAVE_TARGET_LIMIT = 2 };
typedef struct {
    const char *spell, *damage_type, *save_ability;
    TdActorRef caster;
    TdSpellSaveTarget hits[TD_DIRECT_SAVE_TARGET_LIMIT];
    TdTargetCandidate candidates[TD_DIRECT_SAVE_TARGET_LIMIT];
    char countered_by[TD_MAX_ACTOR_ID + 1];
    int dc, hit_count, candidate_count;
} TdDirectSave;

typedef struct {
    TdActorRef target;
    int natural, total, damage, target_ac, cover;
    TdAbility ability;
    bool melee, hit, critical, skipped;
} TdSpellStrike;

typedef struct {
    const char *spell, *damage_type;
    char caster[TD_MAX_ACTOR_ID + 1], countered_by[TD_MAX_ACTOR_ID + 1];
    TdActorRef source;
    int level, count, candidate_count;
    TdTargetCandidate candidates[TD_SPELL_ATTACKS_MAX];
    TdSpellStrike strikes[TD_SPELL_ATTACKS_MAX];
} TdSpellAttacks;

typedef struct {
    const char *spell, *item, *ability;
    TdActorRef caster, target;
    int level, amount, restored, item_remaining;
    bool blocked, bonus_spent;
    bool countered;
} TdHealingResult;

enum { TD_HEAL_TARGET_LIMIT = 6 };

typedef enum { TD_CURE_PARALYSIS, TD_CURE_PETRIFICATION } TdCure;

typedef struct {
    const char *spell, *condition, *status;
    TdActorRef caster, target;
    int level, material_units, material_copper;
} TdRestorationResult;

typedef struct {
    char prop[TD_MAX_ACTOR_ID + 1], ignited_by[TD_MAX_ACTOR_ID + 1];
    int ticks, damage, hp;
    bool broken;
} TdPropFireReport;

typedef struct {
    TdActorRef source, target;
    int total, damage;
    bool hit, critical;
} TdMeleeReceipt;

typedef struct {
    TdActorRef source, target;
    const char *weapon, *damage_type, *ammo_kind;
    int attack_total, target_ac, cover, raw_damage, damage, ammo_bonus;
    bool ranged, hit, critical, ammo_spent;
} TdWeaponAttackReceipt;

typedef struct {
    TdActorRef source;
    TdTargetRef target;
    const char *spell, *damage_type;
    TdAbility ability;
    int natural, total, target_ac, cover, damage;
    bool melee, hit, critical;
} TdSpellAttackResult;

typedef enum {
    TD_RECEIPT_AREA_CAST, TD_RECEIPT_FORCED_MOVE, TD_RECEIPT_CLOUD_EVENT,
    TD_RECEIPT_HAZARD_EVENT, TD_RECEIPT_RULE_EVENT, TD_RECEIPT_AREA_TARGET,
    TD_RECEIPT_CONDITION_EVENT, TD_RECEIPT_FORM_EVENT, TD_RECEIPT_DIRECT_SAVE,
    TD_RECEIPT_DIRECT_SAVE_TARGET, TD_RECEIPT_SPELL_ATTACK_RESULT,
    TD_RECEIPT_SPELL_ATTACKS, TD_RECEIPT_SPELL_ATTACK_TARGET,
    TD_RECEIPT_SCENE_EVENT
} TdReceiptCollection;
typedef struct { TdReceiptCollection collection; size_t index; } TdReceiptRef;
typedef struct { TdReceiptRef parent, child; } TdReceiptOwnership;
#ifndef TD_RECEIPT_OWNERSHIP_MAX
#define TD_RECEIPT_OWNERSHIP_MAX 128
#endif
typedef struct { bool active; TdReceiptRef ref; } TdReceiptOwnerState;

typedef struct {
    TdActorRef actor, source;
    const char *event;
    int initiative, until_round;
} TdCompanionEvent;

typedef struct {
    TdActorRef actor, source;
    const char *type, *slug;
    int hp, overflow;
} TdFormEvent;

typedef struct {
    const TdGameCommand *command;
    TdGameResult *result;
    size_t next;
    char reactions[TD_GAME_MESSAGE_MAX];
    char shared_sight[8192];
    char scene_events[640];
    char removed_item[2048];
    size_t scene_event_count;
    size_t cloud_event_count, hazard_event_count, rule_event_count, condition_event_count;
    TdReceiptOwnership receipt_ownership[TD_RECEIPT_OWNERSHIP_MAX];
    size_t receipt_ownership_count;
    TdReceiptOwnerState receipt_owner;
    TdPropFireReport prop_fire[TD_SCENE_PROPS_MAX];
    size_t prop_fire_count;
    TdMeleeReceipt melee;
    char character_roll[192];
    int sneak_damage;
    TdWeaponAttackReceipt weapon_attack, offhand_attack;
    bool protect, protected_attack;
    int weapon_rerolls;
    TdSquare guess;
    bool guess_hit, guess_ammo_spent;
    TdSpellAttackResult spell_attack_result;
    TdCompanionEvent companions[TD_FIGHTERS_MAX];
    TdFormEvent form_events[2 * TD_FIGHTERS_MAX];
    size_t form_event_count;
    size_t companion_count;
    char condition_events[4096];
    char recurring_heals[1024];
    char delayed_damage[512];
    char cloud_events[4096];
    char hazard_events[TD_EVENT_BYTES + 2 * TD_TRIGGER_ORIGIN_BYTES + TD_FIGHTERS_MAX * TD_HOLD_RELEASE_BYTES];
    size_t hazard_extra_bytes;
    int mark_raw, mark_damage;
    bool request_wrath;
    int wrath_raw, wrath_damage;
    int absorbed, cold_returned, retaliation_hits;
    const char *grant_payment;
    TdSquare teleport_from, teleport_to;
    char rule_events[TD_EVENT_BYTES + 4 * TD_TRIGGER_ORIGIN_BYTES];
    size_t rule_origin_bytes;
    char stood_actor[TD_MAX_ACTOR_ID + 1];
    int stood_feet;
    TdAreaCast area_cast;
    TdDirectSave direct_save;
    TdSpellAttacks spell_attacks;
    TdForcedMove forced_moves[TD_FIGHTERS_MAX];
    size_t forced_count;
    TdShoveResult shove;
    TdWindSave wind_save;
    TdHealingResult healing;
    TdHealingResult mass_healing[TD_HEAL_TARGET_LIMIT];
    size_t mass_healing_count;
    TdRestorationResult restoration;
    char method[TD_MAX_ACTOR_ID+1];
    int travelers;
    int exploration_total;
    char ascent_from[TD_LOCATION_ID_SIZE];
    int plate, plate_save;
    bool plate_triggered, fell;
    char lot[1024];
    char service[1024];
    bool countered, escaped, unseen_cast, interrupted;
    sqlite3 *action_db; /* Borrowed for transactional arrival effects. */
    bool watching_steps, npc_casting, npc_striking, releasing_spell;
    bool searching;
    int perception_total, found_count;
    TdSquare found[TD_FIGHTERS_MAX];
    bool hiding;
    int stealth_total;
    bool help_given, help_used;
    const char *familiar_event;
    bool chain_used, chain_observed, chain_saved;
    int chain_piercing, chain_poison;
    const char *illusion_event;
    int investigation_total, investigation_dc;
    const char *cast_status;
    TdConcentration cast_effect;
    TdActorRef cast_target;
    int save_total, save_dc;
    int scene_check_total, scene_check_dc;
    TdModifierSource bless_cast;
    int bless_level;
    char modifier_events[TD_EVENT_BYTES];
} TdPlayDice;

bool td_conditions_load(sqlite3 *db, TdEncounter *encounter, TdError *error);
bool td_conditions_save(sqlite3 *db, const TdEncounter *encounter, TdError *error);
bool td_apply_contagion(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                        int target, int dc, TdError *error);
bool td_contagion_choose(sqlite3 *db, TdPlayState *state, TdEncounter *encounter,
                         TdPlayDice *dice, const char *request, TdError *error);
TdDiseaseKind td_contagion_disease(const TdEncounter *encounter, int seat);
bool td_contagion_poisoned(const TdEncounter *encounter, int seat);
TdRuleDiseaseTurnEffect td_contagion_turn_effect(TdDiseaseKind disease);
TdRuleDiseaseDamageEffect td_contagion_damage_effect(TdDiseaseKind disease);
bool td_contagion_skill_edge(sqlite3 *db, const char *actor_id, TdAbility ability,
                             TdEdge *edge, TdError *error);
TdAbility td_skill_ability(int skill);
bool td_paralyzed(const TdEncounter *encounter, int seat);
bool td_petrified(const TdEncounter *encounter, int seat);
bool td_restrained(const TdEncounter *encounter, int seat);
bool td_incapacitated(const TdEncounter *encounter, int seat);
TdEdge td_condition_save_edge(const TdEncounter *encounter, int seat, TdAbility ability);
bool td_frost_slowed(const TdEncounter *encounter, int seat);
bool td_guiding_marked(const TdEncounter *encounter, int seat);
bool td_shocked(const TdEncounter *encounter, int seat);
bool td_healing_blocked(const TdEncounter *encounter, int seat);
int td_restore_hp(int *hp, int maximum, int amount);
bool td_second_wind(TdCampaign *campaign, TdPlayState *state, TdEncounter *encounter,
                    TdPlayDice *dice, TdError *error);
bool td_drink_healing_potion(TdCampaign *campaign, TdPlayState *state, TdEncounter *encounter,
                             TdPlayDice *dice, TdError *error);
void td_apply_combat_healing(TdPlayState *state, TdEncounter *encounter, int target, TdHealingResult *result);
void td_apply_actor_healing(TdPlayState *state, TdNpc *npc, bool blocked, TdHealingResult *result);
bool td_is_regenerate(const char *request);
bool td_cast_regenerate(sqlite3 *db, TdPlayState *state, TdPlayDice *dice, TdError *error);
bool td_regeneration_turn(sqlite3 *db, TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error);
bool td_regeneration_clock(sqlite3 *db, TdPlayState *state, const TdEncounter *encounter, int combat_seats,
                           TdPlayDice *dice, TdError *error);
bool td_regeneration_expiry(sqlite3 *db, TdActorKind kind, const char *target, int now, int *expires, TdError *error);
bool td_reaction_available(const TdEncounter *encounter, int seat);
/* Slots refer to the current encounter only. Recheck after any mutation.
   Use target -1 for an attack against an object or an empty square. */
typedef struct {
    bool advantage, disadvantage;
    size_t count, slots[TD_CONDITION_LIMIT];
} TdAttackModifierCheck;
void td_attack_modifier_check(const TdEncounter *encounter, int attacker, int target,
                              TdAttackModifierCheck *check);

/* A caller supplies a snapshot, one row per cast. Time is in game seconds.
   The roller can differ from the actor whose turn it is. */
typedef enum {
    TD_ROLL_ATTACK = 1, TD_ROLL_SAVE, TD_ROLL_CHECK, TD_ROLL_INITIATIVE, TD_ROLL_DAMAGE, TD_ROLL_HEALING
} TdRollDomain;
typedef struct {
    TdActorRef roller;
    TdRollDomain domain;
    bool will_roll;
    int seconds;
} TdRollQuery;
typedef struct {
    TdCastOrigin origin;
    TdActorRef caster;
    TdModifierGroup group;
    int sign, sides, applied_at, expires;
} TdModifierDie;
typedef struct {
    size_t count;
    TdModifierDie dice[TD_MODIFIER_GROUP_LIMIT - 1];
    size_t option_count;
    TdModifierDie options[TD_FIGHTERS_MAX];
} TdRollModifierCheck;
bool td_validate_modifier_sources(const TdModifierSource *sources, size_t count, int seconds, TdError *error);
/* At most TD_FIGHTERS_MAX sources. A valid query can yield zero dice.
   Invalid snapshots return false with an empty result. No dice are rolled. */
bool td_roll_modifier_check(const TdRollQuery *query, const TdModifierSource *sources, size_t count,
                            TdRollModifierCheck *check, TdError *error);

/* Borrowed for a single rolled attack or save. NULL uses ordinary dice.
   Never attach a modifier snapshot to a whole command or damage pool. */
typedef struct {
    TdRollQuery query;
    const TdModifierSource *sources;
    size_t count;
} TdRollModifiers;

/* In-memory player save only. Expose the offer without the DC or outcome.
   The starting die index distinguishes multiple saves in one command. */
typedef struct {
    char command_id[TD_MAX_ACTOR_ID + 1];
    size_t first_die;
    TdActorRef roller;
    int natural, fixed, subtotal;
    TdRollModifierCheck modifiers;
    int automatic_faces[TD_MODIFIER_GROUP_LIMIT - 1];
} TdSaveOffer;

typedef struct {
    enum { TD_SAVE_NEW, TD_SAVE_PENDING, TD_SAVE_RESOLVED } phase;
    TdSaveOffer offer;
    int seconds, dc;
    size_t next_die;
    /* Only valid in TD_SAVE_RESOLVED. Empty spent ID means no optional die. */
    TdCastOrigin spent;
    int bonus, total;
    bool saved;
} TdSaveRoll;

typedef struct {
    const char *command_id;
    size_t first_die;
    TdActorRef responder;
    enum { TD_SAVE_DECLINE = 1, TD_SAVE_SPEND } choice;
    const char *origin_id; /* NULL on decline. */
} TdSaveResponse;

/* Start with a zeroed roll. A successful spend removes exactly one live
   source from the caller's array. A rejected answer leaves the roll open. */
bool td_begin_save(TdPlayDice *dice, const TdRollModifiers *modifiers, int fixed, int dc, TdEdge edge,
                   TdSaveRoll *roll, TdError *error);
bool td_answer_save(TdPlayDice *dice, TdSaveRoll *roll, const TdSaveResponse *response,
                    TdModifierSource *sources, size_t *count, int seconds, TdError *error);

bool td_noncreature_attack_edge(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                                int attacker, bool disadvantage, TdEdge *edge, TdError *error);
bool td_condition_attack_edge(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int attacker, int target,
                              TdAbility attack_ability, bool advantage, bool disadvantage,
                              TdEdge *edge, TdError *error);
int td_movement_budget(const TdEncounter *encounter, int seat, bool flying);
enum { TD_RESOURCE_TURNS = 1, TD_OFFHAND_READY = 2, TD_BONUS_SPELL_LOCKED = 4 };
int td_fighter_movement(const TdEncounter *encounter, int seat);
int td_walk_penalty(const TdEncounter *encounter, int seat);
int td_cantrip_tier(int level);
bool td_registered_cantrip(const char *slug);
bool td_acid_arrow_pending(const TdEncounter *encounter, int seat);
int td_encounter_delayed_damage(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                                int target, int amount, TdDamageType type, TdError *error);
bool td_resolve_damage_event(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                             int seat, const TdDamagePart *parts, size_t part_count,
                             bool saved, int save_numerator, int save_denominator, bool critical,
                             int *resolved, int *total, char *note, size_t note_size, TdError *error);
bool td_apply_turn_rider(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int target,
                           TdConditionKind kind, int total, int damage_dice, TdError *error);
bool td_attack_condition_eligible(const TdPlayState *state, const TdEncounter *encounter,
                                  int target, TdConditionKind kind);
const char *td_turn_condition_note(TdConditionKind kind);
bool td_conditions_begin_turn(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error);
int td_fighter_check_modifier(const TdPlayState *state, const TdEncounter *encounter, int seat, TdAbility ability);
int td_fighter_save_modifier(const TdPlayState *state, const TdEncounter *encounter, int seat, TdAbility ability);
bool td_conditions_prune(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error);
int td_remove_condition(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                        TdNpc *npc, int seat, TdCure cure, TdError *error);
bool td_conditions_end_turn(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error);
bool td_condition_end_source(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int source,
                             const char *reason, TdError *error);
bool td_condition_damage(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int seat,
                         int damage, TdError *error);
bool td_fighter_concentrating(const TdPlayState *state, const TdEncounter *encounter, int seat);
bool td_apply_save_condition(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int target,
                             TdConditionKind kind, int dc, int damage_dice, int total, bool saved, TdError *error);
int td_phantasmal_killer_dice(int level);
unsigned td_fear_sources(const TdEncounter *encounter, int target);
bool td_fear_in_sight(const TdEncounter *encounter, int target);

bool td_scene_action(const char *action);
bool td_scene_apply(TdCampaign *campaign, TdPlayState *state, TdEncounter *encounter,
                    TdPlayDice *dice, TdError *error);
bool td_scene_refresh_light(sqlite3 *db, const char *location, TdEncounter *encounter, TdError *error);
bool td_scene_fire_clock(sqlite3 *db, const TdPlayState *state, TdPlayDice *dice, TdError *error);
bool td_scene_view(sqlite3 *db, const TdPlayState *state, TdGameView *view, TdError *error);
bool td_scene_open(sqlite3 *db, const char *location, TdError *error);
bool td_scene_arrive(sqlite3 *db, const char *location, const char *from, TdError *error);
bool td_scene_route(sqlite3 *db, const char *from, const char *to, TdError *error);
bool td_scene_depart(sqlite3 *db, const char *from, const char *to, TdError *error);
bool td_scene_extend_tx(sqlite3 *, const char *, bool, const char *, TdError *);
bool td_scene_map_prepare(sqlite3 *db, const char *location, const char *document, const char *patch, TdError *error);
bool td_scene_map_view(sqlite3 *db, const char *location, TdGameView *view, TdError *error);
bool td_scene_map_prop(sqlite3 *db, const char *location, TdScenePropView *prop, TdError *error);
typedef struct {
    TdScenePropView prop;
    TdTargetRejection rejection;
    bool eligible;
} TdPropTargetCheck;
bool td_prop_interaction_check(const TdScenePropView *prop, const TdEncounter *encounter,
                                bool examine, TdPropTargetCheck *check, TdError *error);
bool td_scene_damage_target_check(sqlite3 *db, const TdPlayState *state, const char *id,
                                  TdPropTargetCheck *check, TdError *error);
bool td_scene_damage_target(sqlite3 *db, const TdPlayState *state, const char *id, TdScenePropView *target,
                            TdError *error);
bool td_scene_shift_destination(sqlite3 *db, const char *location, const TdScenePropView *prop,
                                TdSquare *destination, TdError *error);
bool td_scene_store_position(sqlite3 *db, const char *location, const TdScenePropView *prop,
                             TdSquare destination, TdError *error);
/* Correlated with npc_combatant n. Unplaced allies start at the map start,
   except a bonded spirit which accompanies its owner until stationed. */
#define TD_SCOUT_REMOTE " EXISTS(SELECT 1 FROM scene_map sm LEFT JOIN scout_position sp" \
    " ON sp.npc=n.id AND sp.location=sm.location WHERE sm.location=n.location_id AND sm.current_area<>" \
    " coalesce(sp.area,CASE WHEN n.side=1 AND NOT EXISTS(SELECT 1 FROM familiar_bond WHERE spirit=n.id)" \
    " AND NOT EXISTS(SELECT 1 FROM travel_party WHERE npc_id=n.id AND following)" \
    " THEN sm.start_area ELSE sm.current_area END))"
bool td_share_senses(sqlite3 *, TdPlayState *, TdPlayDice *, TdError *);
bool td_scout_move(sqlite3 *, TdPlayState *, TdPlayDice *, TdError *);
bool td_scout_view(sqlite3 *, const TdPlayState *, const char *, char **);
bool td_scout_together(sqlite3 *, const char *, bool *, TdError *);
bool td_scout_pin(sqlite3 *, const char *, bool, TdError *);
bool td_scout_spawn(sqlite3 *, const TdPlayState *, TdEncounter *, int, int, int, TdError *);
bool td_scout_sync(sqlite3 *, const TdNpc *, int, int, bool, TdError *);
bool td_scene_passage(sqlite3 *, const char *, const char *, int *, int *, int *, TdError *);
bool td_scene_approach(sqlite3 *db, TdPlayState *state, TdPlayDice *dice, TdError *error);
bool td_scene_spawn_point(sqlite3 *db, const char *location, const TdEncounter *encounter,
                          int *x, int *y, TdError *error);

typedef struct {
    int natural;
    int attack_total;
    bool hit;
    bool critical;
    int damage;
} TdMeleeResult;

typedef enum {
    TD_RULE_ATTACK_SPELL, TD_RULE_SAVE_SPELL, TD_RULE_DRINK, TD_RULE_HEALING_SPELL, TD_RULE_AREA_SPELL, TD_RULE_AREA_DAMAGE_SPELL,
    TD_RULE_AREA_TRIGGER_SPELL, TD_RULE_AREA_RESTRAINT_SPELL, TD_RULE_SAVE_CONDITION_SPELL,
    TD_RULE_AREA_CONDITION_SPELL, TD_RULE_CONDITION_LIFECYCLE,
    TD_RULE_AREA_ITEM, TD_RULE_AREA_EXPOSURE, TD_RULE_HEALING_ABILITY
} TdRuleKind;

typedef enum {
    TD_RULE_SPEND_SPELL_SLOT, TD_RULE_CHECK_COUNTERSPELL, TD_RULE_SPELL_ATTACK, TD_RULE_ROLL_POOL, TD_RULE_DAMAGE,
    TD_RULE_CONSUME_ITEM, TD_RULE_HEAL, TD_RULE_PLACE_AREA, TD_RULE_DEXTERITY_SAVE, TD_RULE_APPLY_PRONE,
    TD_RULE_APPLY_TURN_CONDITION, TD_RULE_SAVING_THROW, TD_RULE_SELECT_AREA_TARGETS,
    TD_RULE_AREA_SAVING_THROWS, TD_RULE_RESOLVE_AREA_DAMAGE, TD_RULE_RESOLVE_RESTRAINT,
    TD_RULE_APPLY_SAVE_CONDITION, TD_RULE_APPLY_CONTAGION
} TdRuleOp;

typedef enum { TD_RULE_IF_ALWAYS, TD_RULE_IF_HIT, TD_RULE_IF_FAILED_SAVE } TdRuleGuard;
typedef enum { TD_RULE_ROLL_AFTER_SAVES, TD_RULE_ROLL_BEFORE_SAVES } TdRuleRollTiming;
typedef enum {
    TD_RULE_POOL_NONE, TD_RULE_POOL_CAST_SHARED, TD_RULE_POOL_PER_RECIPIENT, TD_RULE_POOL_PER_EVENT
} TdRulePoolScope;
typedef enum { TD_RULE_TRANSITION_NONE, TD_RULE_TRANSITION_PETRIFY, TD_RULE_TRANSITION_DISEASE_SELECTION } TdRuleTransition;
typedef enum { TD_RULE_TARGET_ACTIVE_CREATURE, TD_RULE_TARGET_ACTIVE_HUMANOID, TD_RULE_TARGET_INTELLIGENCE_OVER_4 } TdRuleTargetPolicy;
typedef struct {
    TdRuleOp op;
    TdRuleGuard guard;
    TdConditionKind condition;
    const char *condition_id;
} TdRuleStep;

typedef struct {
    TdRuleKind kind;
    const char *id, *item;
    int area_kind, duration, dc, range, save_success_numerator, save_success_denominator;
    TdRuleRollTiming roll_timing;
    TdRulePoolScope pool_scope;
    struct { int count, sides, bonus, per_slot; } pool;
    struct { int count, sides, bonus, per_slot; } second_pool;
    size_t step_count;
    TdRuleStep steps[6];
    TdConditionKind condition;
    TdAbility condition_ability;
    bool repeat_turn_end;
    TdRuleTargetPolicy target_policy;
    bool cleanup_on_save, cleanup_on_source_end, repeat_damage_on_failed_save;
    int condition_success_goal, condition_failure_goal;
    TdRuleTransition condition_failure_transition;
    unsigned condition_transition_outcomes;
    TdRuleDiseaseTurnEffect disease_turn_effect;
    TdRuleDiseaseDamageEffect disease_damage_effect;
    bool condition_melee_attack;
    TdAbility condition_attack_ability;
    bool repeat_on_damage, damage_save_advantage;
    bool has_area_definition;
    TdAreaShape area_shape;
    int area_reach, area_range, pool_base_level, pool_per_slot;
    TdDamageType second_damage_type;
    const char *second_damage_name;
} TdRuleProgram;

typedef struct TdRuleFrame TdRuleFrame;
typedef struct {
    int pool, second_pool;
    size_t pool_group_count;
    TdPoolGroupReceipt pool_groups[2];
    bool rolled, receipt_recorded;
} TdRuleEventPool;
struct TdRuleFrame {
    TdCampaign *campaign;
    TdPlayState *state;
    TdEncounter *encounter;
    TdPlayDice *dice;
    int source, target, level;
    const char *name, *trigger, *damage_name, *condition_note;
    const void *rule_context;
    const TdRuleProgram *area_rule;
    const TdRuleProgram *condition_rule;
    TdRuleEventPool *event_pool;
    const TdInventoryItem *item;
    const TdScenePropView *prop;
    sqlite3 *prop_db;
    int count, sides, bonus, amount, second_count, second_sides, second_bonus, condition_damage_dice;
    TdAreaEffect area;
    TdMeleeResult attack;
    int attack_ac, attack_cover;
    const int *save_targets;
    int area_targets[TD_FIGHTERS_MAX];
    size_t area_target_count;
    TdSpellSaveTarget *spell_save;
    const char *save_notes[TD_DIRECT_SAVE_TARGET_LIMIT];
    bool (*spend_slot)(TdRuleFrame *, TdError *);
    bool (*check_counterspell)(TdRuleFrame *, TdError *);
    bool (*roll_attack)(TdRuleFrame *, TdError *);
    bool (*roll_save)(TdRuleFrame *, TdError *);
    bool (*damage)(TdRuleFrame *, TdError *);
    bool (*resolve_area_damage)(TdRuleFrame *, TdError *);
    bool (*select_area_targets)(TdRuleFrame *, TdError *);
    bool (*roll_area_save)(TdRuleFrame *, TdError *);
    bool (*resolve_area_restraint)(TdRuleFrame *, TdError *);
    bool (*roll_condition_save)(TdRuleFrame *, TdError *);
    bool (*apply_save_condition)(TdRuleFrame *, TdError *);
    bool (*apply_contagion)(TdRuleFrame *, TdError *);
    bool stopped, saved, save_rolled;
    bool melee, fell, restraint_applied, restraint_active, ignores_cover;
    int save_total;
    size_t save_rule_event_index;
    bool has_save_rule_event;
    size_t reactions_before_heal;
    TdAbility ability;
    TdDamageType damage_type;
    char damage_note[128];
};

const TdRuleProgram *td_rule_find(TdRuleKind kind, const char *key);
void td_area_rule_snapshot_capture(TdAreaEffect *area, const TdRuleProgram *rule);
bool td_area_rule_snapshot_restore(const TdAreaEffect *area, const TdRuleProgram *base,
                                   TdRuleProgram *snapshot, TdError *error);
bool td_rule_execute(const TdRuleProgram *rule, TdRuleFrame *frame, TdError *error);
bool td_rule_execute_steps(const TdRuleProgram *rule, TdRuleFrame *frame, size_t first, size_t end, TdError *error);
bool td_rule_record_condition(const TdRuleProgram *rule, TdPlayState *state, TdEncounter *encounter,
                              TdPlayDice *dice, int source, int target, const char *event,
                              int total, bool saved, TdError *error);
bool td_rule_slick_ended(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                        const TdAreaEffect *area, const char *reason, TdError *error);
bool td_combat_save(const TdPlayState *state, const TdEncounter *encounter, int seat, TdPlayDice *dice,
                    int modifier, int dc, TdEdge edge, int *total, bool *saved, TdError *error);
bool td_combat_attack_roll(const TdPlayState *state, const TdEncounter *encounter, int seat, TdPlayDice *dice,
                           int modifier, int ac, TdEdge edge, int critical_min, bool critical_on_hit,
                           TdMeleeResult *result, TdError *error);
bool td_resolve_attack_roll(TdPlayDice *dice, int attack_modifier, int target_ac, TdEdge edge,
                            int critical_min, bool critical_on_hit, TdMeleeResult *result, TdError *error);
bool td_resolve_modified_attack_roll(TdPlayDice *dice, const TdRollModifiers *modifiers,
                                     int attack_modifier, int target_ac, TdEdge edge, int critical_min,
                                     bool critical_on_hit, TdMeleeResult *result, TdError *error);
bool td_scene_damage_prop(sqlite3 *db, const TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                          const TdScenePropView *target, const char *source, const char *damage_type,
                          const TdMeleeResult *attack, TdError *error);
int td_play_die(TdPlayDice *dice, int sides, TdError *error);
int td_play_d20(TdPlayDice *dice, TdEdge edge, TdError *error);
bool td_resolve_save(TdPlayDice *dice, int modifier, int dc, TdEdge edge, int *total, bool *saved, TdError *error);
bool td_resolve_modified_save(TdPlayDice *dice, const TdRollModifiers *modifiers, int modifier, int dc,
                              TdEdge edge, int *total, bool *saved, TdError *error);
bool td_item_weight(TdCatalog *catalog, const TdInventoryItem *item, double *weight, TdError *error);
bool td_load_read(TdCampaign *campaign, const TdPlayState *state, TdLoadView *view, int *base_size,
                  TdLoadVisitor visit, void *context, TdError *error);
void td_load_refresh_combat(TdPlayState *state, TdEncounter *encounter, bool fresh_turn);
bool td_species_apply(sqlite3 *db, const TdActor *actor, TdPlayDice *dice, TdError *error);
TdConcentration td_active_concentration(const TdPlayState *state);
const char *td_concentration_name(TdConcentration effect);
void td_end_concentration(TdPlayState *state);
bool td_actor_effect_load(sqlite3 *db, const char *source, TdActorEffect *effect, TdError *error);
bool td_actor_effect_save(sqlite3 *db, const TdPlayState *state, TdError *error);
TdConcentration td_size_effect(const TdPlayState *state, TdActorKind kind, const char *id);
typedef struct { bool recorded, willing; } TdConsentFacts;
bool td_target_consent_check(sqlite3 *db, TdActorRef target, const char *scope,
                             bool encounter_active, bool require_willing_outside_encounter,
                             TdConsentFacts *facts, TdTargetRejection *rejection, TdError *error);
bool td_npc_consent_query(sqlite3 *db, TdActorRef target, const char *scope,
                          TdConsentFacts *facts, TdError *error);
bool td_load_action(const char *action);
bool td_load_apply(TdCampaign *campaign, const TdPlayState *state, TdPlayDice *dice, TdError *error);
bool td_investigate(sqlite3 *, TdPlayState *, TdPlayDice *, TdError *);
bool td_discovery_record(sqlite3 *, const char *, TdError *);
bool td_dm_recover(sqlite3 *db, const TdPlayState *state, const TdGameCommand *cmd, TdError *error);
bool td_load_guarded(const char *action);
double td_parse_weight(const char *raw, const char *unit);
bool td_load_stamp(TdCatalog *catalog, TdInventoryItem *item, TdError *error);
typedef enum { TD_UNATTUNED, TD_ATTUNING, TD_ATTUNED } TdAttunement;
bool td_start_leather(sqlite3 *db, const TdActor *actor, TdError *error);
bool td_gear_action(const char *action);
bool td_gear_apply(sqlite3 *db, const TdActor *actor, TdPlayDice *dice, TdError *error);
bool td_gear_finish_attunement(sqlite3 *db, const TdActor *actor, TdGameResult *result, TdError *error);
int td_damage_after_defense(int damage, TdDamageDefense defense);
bool td_roll_initiative(TdPlayDice *dice, int first_modifier, int second_modifier, int totals[2],
                        TdError *error);
bool td_resolve_melee(TdPlayDice *dice, int attack_modifier, int target_ac,
                      int damage_sides, int damage_modifier, TdMeleeResult *result, TdError *error);
bool td_find_location(sqlite3 *db, const char *name, char id[TD_LOCATION_ID_SIZE], TdError *error);
bool td_companion_weight(sqlite3 *, const char *, const char *, TdError *);
bool td_pressure_ascend(sqlite3 *, TdPlayState *, TdPlayDice *, TdError *);
bool td_pressure_begin(TdCampaign *, TdPlayState *, const char *, TdPlayDice *, TdError *);
bool td_pressure_arrive(sqlite3 *, const TdPlayState *, TdPlayState *, TdPlayDice *, TdError *);
bool td_walk_seconds(sqlite3 *, const char *, const char *, int *, TdError *);
bool td_route_seconds(sqlite3 *, const char *, const char *, int *, TdError *);
bool td_lots_prepare(sqlite3 *, const char *, const char *, TdError *);
bool td_lot(sqlite3 *, TdPlayState *, TdPlayDice *, TdError *);
bool td_services_prepare(sqlite3 *, const char *, const char *, TdError *);
#define TD_WATER_ROSTER "(SELECT json_group_array(npc_id) FROM (SELECT npc_id FROM travel_party WHERE following ORDER BY npc_id))"
bool td_cross(TdCampaign *, TdPlayState *, TdPlayDice *, TdError *);
bool td_cross_finish(sqlite3 *, const TdPlayState *, const TdPlayState *, const TdPlayDice *, TdError *);
bool td_service(sqlite3 *, TdPlayState *, TdPlayDice *, TdError *);
bool td_resupply(sqlite3 *, const TdPlayState *, TdPlayDice *, TdError *);
/* Shared between the draw query and the private availability report. */
#define TD_AVAILABLE_RESIDENTS \
    " FROM expedition_resident r JOIN expedition_population p ON p.token=r.token" \
    " JOIN npc_combatant n ON n.id=r.npc_id WHERE r.roams AND n.location_id=p.home AND n.hp>0 AND NOT n.petrified" \
    " AND NOT EXISTS(SELECT 1 FROM npc_journey j WHERE j.npc_id=n.id)" \
    " AND NOT EXISTS(SELECT 1 FROM travel_party t WHERE t.npc_id=n.id)" \
    " AND NOT EXISTS(SELECT 1 FROM encounter_fighter f WHERE f.npc_id=n.id)"
bool td_residents_schema(sqlite3 *, TdError *);
bool td_residents_import(sqlite3 *, TdError *);
bool td_residents_draw(sqlite3 *, TdPlayDice *, sqlite3_int64, const char *, int, bool *, TdError *);
bool td_expedition_roll(TdPlayDice *, int, int *, TdError *);
bool td_expedition_tick(sqlite3 *, const TdPlayState *, TdPlayState *, TdPlayDice *, TdError *);
bool td_route(sqlite3 *db, const char *from, const char *destination,
              char to[TD_LOCATION_ID_SIZE], char title[TD_MAX_NAME + 1], TdError *error);
bool td_add_inventory(sqlite3 *db, const char *item, TdError *error);
bool td_add_inventory_quantity(sqlite3 *db, const char *item, int quantity, TdError *error);
bool td_inventory_find(sqlite3 *db, const char *name, TdInventoryItem *item, TdError *error);
bool td_inventory_find_mystery(sqlite3 *db, const char *name, TdInventoryItem *item, TdError *error);
bool td_inventory_add(sqlite3 *db, const TdInventoryItem *item, TdError *error);
bool td_inventory_room(sqlite3 *db, const TdInventoryItem *item, int *room, TdError *error);
bool td_inventory_take(sqlite3 *db, const char *item, int quantity, const char *short_message, TdError *error);
bool td_inventory_take_row(sqlite3 *db, const TdInventoryItem *item, int quantity, TdError *error);
bool td_spend_component(sqlite3 *db, TdPlayState *state, const char *name, int cost, bool buy,
                        int *units, int *copper, TdError *error);
bool td_inventory_reveal(sqlite3 *db, const TdInventoryItem *item, TdError *error);
void td_inventory_read_row(sqlite3_stmt *statement, TdInventoryItem *item);
TdAmmo td_ammo_read(const char *name, const char *catalog_name);
bool td_ammo_normalize(TdInventoryItem *item, bool legacy, TdError *error);
int td_ammo_price(TdAmmo ammo, int rounds, bool sell);
bool td_ammo_tracking(sqlite3 *db, bool *tracking, TdError *error);
bool td_ammo_configure(sqlite3 *db, TdPlayDice *dice, TdError *error);
bool td_ammo_select_arrow(sqlite3 *db, const char *named, TdInventoryItem *item, int *bonus, TdError *error);
bool td_ammo_spend(sqlite3 *db, const TdInventoryItem *item, int bonus, bool hit, TdError *error);
bool td_ammo_recover(sqlite3 *db, TdPlayDice *dice, TdError *error);
bool td_parse_coins(const char *text, bool pack, int *copper);
int td_sale_price(int list, bool full);
int td_shop_markup(int percent, int steps);
int td_shop_asking_price(int list, int percent);
bool td_player_coins(TdPlayState *state, int change, const char *short_message, TdError *error);
bool td_npc_coins(sqlite3 *db, const char *id, int change, const char *short_message, TdError *error);
bool td_economy_action(TdCampaign *campaign, TdPlayState *state, TdPlayDice *dice, bool *handled,
                       TdError *error);
bool td_save_play_state(sqlite3 *db, const TdPlayState *state, bool first, TdError *error);
bool td_character_roll(TdCampaign *campaign, const TdPlayState *state, const TdEncounter *encounter,
                       TdPlayDice *dice, TdError *error);
bool td_start_equipment(sqlite3 *db, TdPlayState *state, TdError *error);
bool td_willowbank_start(sqlite3 *db, TdPlayState *state, TdError *error);
bool td_willowbank_action(sqlite3 *db, TdPlayState *state, TdPlayDice *dice, TdError *error);
void td_willowbank_hints(const TdPlayState *state, bool rat_here, TdGameView *view);
bool td_load_turn_flags(sqlite3 *, TdPlayState *, TdError *);
bool td_load_current_state(TdCampaign *, TdPlayState *, bool *, TdError *);
bool td_dm_evidence_begin(sqlite3 *, const char *, const char *, const char *, const char *, char **);
bool td_dm_evidence_store(TdCampaign *, const char *, const char *, const char *, char **);
bool td_readied_spell(const char *plan);
bool td_load_bless(sqlite3 *db, TdPlayState *state, TdError *error);
bool td_save_bless(sqlite3 *db, const TdPlayState *state, TdError *error);
bool td_load_held_spell(sqlite3 *db, TdPlayState *state, TdError *error);
bool td_encounter_load(sqlite3 *db, const TdPlayState *state, TdEncounter *encounter, TdError *error);
void td_tracks_refresh(TdEncounter *e);
void td_reveal(TdEncounter *e, int seat);
bool td_tracks_load(sqlite3 *db, TdEncounter *e, TdError *error);
bool td_tracks_save(sqlite3 *db, TdEncounter *e, TdError *error);
bool td_search(TdCampaign *campaign, TdPlayState *state, TdEncounter *e, TdPlayDice *dice, TdError *error);
bool td_hide(TdCampaign *campaign, TdPlayState *state, TdEncounter *e, TdPlayDice *dice, TdError *error);
bool td_initiative_precedes(const TdEncounter *, int, int);
bool td_add_combatant(sqlite3 *, const TdPlayState *, TdEncounter *, const char *, bool, TdError *);
bool td_admin_combat(sqlite3 *, const TdPlayState *, TdEncounter *, int, char **, TdError *);
bool td_encounter_save(sqlite3 *db, TdEncounter *encounter, TdError *error);
const TdFormRule *td_form_rule(TdFormKind kind);
const TdFormRule *td_beast_rule(const TdFighter *fighter);
TdFormKind td_form_kind(const char *slug);
bool td_forms_load(sqlite3 *db, TdEncounter *encounter, TdError *error);
bool td_forms_save(sqlite3 *db, const TdEncounter *encounter, TdError *error);
bool td_combat_heavy_load(const TdPlayState *state, const TdEncounter *encounter, int seat);
bool td_combat_caltrops_wound(const TdEncounter *encounter, int seat);
int td_flight_speed(const TdPlayState *state, const TdFighter *fighter);
int td_fighter_speed(const TdPlayState *state, const TdEncounter *encounter, int seat);
int td_combatant_ac(const TdPlayState *state, const TdEncounter *encounter, int seat);
TdActorRef td_combatant_ref(const TdPlayState *state, const TdEncounter *encounter, int seat);
int td_explicit_combat_target(const TdPlayState *state, const TdEncounter *encounter, const char *id);
int td_opponent_target(const TdPlayState *state, const TdEncounter *encounter, const char *id, TdError *error);
int td_npc_attack_target(const TdPlayState *state, const TdEncounter *encounter, const char *id, TdError *error);
int td_closest_opponent(const TdPlayState *state, const TdEncounter *encounter, int source, bool allow_downed);
int td_fighter_range(const TdFighter *a, const TdFighter *b);
bool td_opposing_sides(const TdEncounter *encounter, int first, int second);
TdCombatSide td_combat_side(const TdEncounter *encounter, int seat);
bool td_actor_visible(const TdEncounter *encounter, const TdFighter *a, const TdFighter *b);
bool td_actor_line_of_effect(const TdEncounter *encounter, const TdFighter *a, const TdFighter *b);
bool td_actor_target_facts(const TdPlayState *state, const TdEncounter *encounter,
                           TdActorRef source, TdActorRef target, int range_cells,
                           TdActorTargetFacts *facts, TdError *error);
bool td_actor_target_type_eligible(const TdPlayState *state, const TdEncounter *encounter,
                                  TdActorRef target, TdRuleTargetPolicy policy,
                                  bool *eligible, TdError *error);
typedef enum { TD_TARGET_RELATION_ANY, TD_TARGET_RELATION_OPPOSING, TD_TARGET_RELATION_SAME_SIDE } TdTargetRelation;
bool td_actor_target_check(const TdPlayState *state, const TdEncounter *encounter,
                           TdActorRef source, TdActorRef target, int range_cells,
                           TdTargetRelation relation, bool require_line_of_effect, bool require_visible,
                           bool check_type, TdRuleTargetPolicy type_policy,
                           TdActorTargetCheck *check, TdError *error);
bool td_target_geometry_check(const TdEncounter *encounter, TdSquare origin, TdSquare point, int range_cells,
                           bool require_open_square, TdTargetGeometryCheck *check, TdError *error);
typedef struct {
    int range_cells;
    TdTargetRelation relation;
    bool require_opposing, require_line_of_effect, require_visible, check_type, require_open_square;
    TdRuleTargetPolicy type_policy;
} TdTargetPolicy;
typedef struct {
    TdActorTargetFacts facts;
    TdScenePropView prop;
    TdTargetRejection rejection;
    bool eligible;
} TdTargetCheck;
typedef struct {
    TdNpc npc;
    bool found, alive, travelling, same_location, eligible;
    TdTargetRejection rejection;
} TdNpcPresenceCheck;
bool td_npc_presence_check(sqlite3 *db, const TdPlayState *state, TdActorRef target,
                            TdNpcPresenceCheck *check, TdError *error);
typedef enum { TD_WEAPON_ALLOWED, TD_WEAPON_MISSING_BOW, TD_WEAPON_FORM_BLOCKED } TdWeaponEligibility;
typedef struct {
    bool has_bow, has_staff, transformed, eligible, finesse, ranged;
    TdAbility ability;
    TdDamageType type;
    int damage_sides, damage_count, proficiency, range;
    int attack_bonus, damage_bonus;
    bool reroll_low;
    int critical_min; /* Zero uses the standard natural 20. */
    const char *weapon;
    TdWeaponEligibility rejection;
} TdWeaponCheck;
bool td_hand_weapon_check(const TdPlayState *state, const TdEncounter *encounter, bool offhand,
                          bool ranged, bool object_target, TdWeaponCheck *check, TdError *error);
bool td_player_weapon_check(const TdPlayState *state, const TdEncounter *encounter,
                             bool ranged, bool object_target, TdWeaponCheck *check, TdError *error);
bool td_target_check(sqlite3 *db, const TdPlayState *state, const TdEncounter *encounter,
                     TdActorRef source, TdTargetRef target, TdTargetPolicy policy,
                     TdTargetCheck *check, TdError *error);
bool td_form_record(const TdPlayState *state, const TdEncounter *encounter, TdPlayDice *dice,
                    int seat, const TdCreatureForm *form, const char *type, int overflow, TdError *error);
bool td_form_apply(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                   int seat, TdFormKind kind, int expires, TdError *error);
bool td_form_absorb_damage(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice,
                           int seat, int *damage, TdError *error);
bool td_form_concentrating(const TdEncounter *encounter, int source);
bool td_forms_end_source(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int source, TdError *error);
bool td_forms_prune(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int seats, TdError *error);
void td_encounter_view(const TdEncounter *encounter, const char *player_id,
                       const char *player_name, TdGameView *view);
bool td_encounter_action(const char *action);
bool td_encounter_apply(TdCampaign *campaign, TdPlayState *state, TdEncounter *encounter,
                        TdPlayDice *dice, TdError *error);
bool td_encounter_reinforce(sqlite3 *db, const TdPlayState *state, const char *opening,
                            const char *id, const char *origin, TdPlayDice *dice, TdError *error);
bool td_witness_opening(sqlite3 *db, const TdPlayState *state, const char *id, TdError *error);
bool td_ask_witness(sqlite3 *db, const TdPlayState *state, TdPlayDice *dice, TdError *error);
bool td_world_tick(sqlite3 *db, const TdPlayState *state, TdPlayDice *dice, TdError *error);
bool td_game_advance_saved_clock(sqlite3 *db, TdError *error);
bool td_call_for_help(sqlite3 *db, const TdPlayState *state, const TdNpc *caller, TdPlayDice *dice,
                      bool *called, TdError *error);
bool td_jobs_tick(sqlite3 *db, int seconds, TdError *error);
bool td_festival_tick(sqlite3 *db, int seconds, TdError *error);
bool td_festival_scene(sqlite3 *db, const TdPlayState *state, TdGameView *view, TdError *error);
bool td_market_seed(TdCampaign *, const TdNpc *, const char *, TdError *);
bool td_market_scene(sqlite3 *db, const TdPlayState *state, TdGameView *view, TdError *error);
bool td_market_trade(TdCampaign *campaign, TdPlayState *state, TdPlayDice *dice, bool *handled, TdError *error);
bool td_festival_list(sqlite3 *db, TdJobVisitor visit, void *context, TdError *error);
bool td_festival_job_id(const char *id);
bool td_festival_has_job(sqlite3 *db, bool *present, TdError *error);
bool td_festival_action(sqlite3 *db, TdPlayState *state, TdPlayDice *dice, TdError *error);
bool td_wait_until(TdPlayState *state, TdPlayDice *dice, TdError *error);
bool td_jobs_arrival(sqlite3 *db, const char *id, TdError *error);
bool td_job_action(const char *action);
bool td_job_apply(sqlite3 *db, TdPlayState *state, TdPlayDice *dice, TdError *error);
static inline int td_temporary_hp(const TdPlayState *state)
{
    return state->ward.expires > state->seconds ? state->ward.points : 0;
}

const char *td_damage_type_name(TdDamageType type);
#define TD_POCKET_ID "genie-interior"
#define TD_POCKET_TITLE "Genie's Vessel Interior"
bool td_prepare_scene_tx(sqlite3 *, const char *, bool, TdError *);
int td_pocket_limit(const TdPlayState *);
bool td_pocket_init(sqlite3 *, const TdPlayState *, TdError *);
bool td_pocket_load(sqlite3 *, TdPlayState *, TdError *);
bool td_pocket_allowed(const TdPlayState *, const char *);
bool td_pocket_transition(sqlite3 *, TdPlayState *, TdPlayDice *, bool, TdError *);
bool td_pocket_tick(sqlite3 *, TdPlayState *, TdPlayDice *, TdError *);
bool td_vessel_carried(sqlite3 *, const TdPlayState *, bool *, TdError *);
unsigned td_grant_bit(const TdPlayState *state, const char *spell);
bool td_illusion_load(sqlite3 *, const TdPlayState *, TdEncounter *, TdError *);
bool td_illusion_place(sqlite3 *, const TdPlayState *, TdEncounter *, TdPlayDice *, TdIllusionView, TdError *);
bool td_illusion_contact(const TdPlayState *, TdEncounter *, TdPlayDice *, int, TdError *);
bool td_illusion_perceived(const TdEncounter *, int);
bool td_illusion_examine(const TdPlayState *, TdEncounter *, TdPlayDice *, bool, TdError *);
bool td_illusion_dismiss(const TdPlayState *, TdEncounter *, TdPlayDice *, TdError *);
bool td_mark_check(const TdPlayState *state, const TdEncounter *encounter, int seat, TdAbility ability);
void td_full_caster_slots(int level, int slots[TD_SPELL_LEVELS]);
int td_pack_spell_slots(const int slots[TD_SPELL_LEVELS], int first);
void td_unpack_spell_slots(int packed, int slots[TD_SPELL_LEVELS], int first);
const char *td_known_spells(bool archmage, int level);
bool td_player_spell_preparation(sqlite3 *db, const TdPlayState *state, const char *request, TdError *error);
bool td_spellbook_view(sqlite3 *db, const TdPlayState *state, TdGameView *view, TdError *error);
bool td_prepare_spell(sqlite3 *db, const TdPlayState *state, TdPlayDice *dice, TdError *error);
void td_refill_spell_slots(TdPlayState *state);
bool td_rest_action(const char *action);
bool td_take_rest(TdPlayState *state, TdPlayDice *dice, TdError *error);
#define TD_SPIRIT_ID "chain-spirit"
#define TD_SPIRIT_AWAY "familiar-away"
bool td_place_profile(sqlite3 *, TdNpc *, const char *, int, TdError *);
bool td_npc_profile(TdNpc *, const char *, const char *, const char *, int, int, int, TdError *);
bool td_insert_npc(sqlite3 *, const TdNpc *, TdError *);
bool td_chain_attack(sqlite3 *, TdPlayState *, TdEncounter *, TdPlayDice *, TdError *);
bool td_familiar_apply(sqlite3 *, TdPlayState *, TdPlayDice *, TdError *);
bool td_familiar_follow(sqlite3 *, const TdPlayState *, const TdPlayState *, TdError *);
bool td_familiar_view(sqlite3 *, const TdPlayState *, TdGameView *, TdError *);
bool td_npc_load(sqlite3 *db, const char *id, TdNpc *npc, bool *found, TdError *error);
bool td_npc_update(sqlite3 *db, const TdNpc *npc, TdError *error);
bool td_seed_rat(sqlite3 *db, TdError *error);
bool td_local_npcs(sqlite3 *db, const char *location, char *display, size_t size, TdError *error);
int td_player_spell_dc(const TdPlayState *state, int ability);
int td_player_ac(const TdPlayState *state);
bool td_areas_load(sqlite3 *db, const TdPlayState *state, TdEncounter *encounter, TdError *error);
bool td_areas_save(sqlite3 *db, const TdEncounter *encounter, TdError *error);
int td_area_duration(int kind);
const TdZoneRule *td_zone_spell(const char *request);
bool td_area_place(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int source,
                   TdAreaEffect cloud, TdError *error);
bool td_area_end(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int source,
                  const char *event, TdError *error);
bool td_areas_prune(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error);
bool td_areas_disperse(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error);
bool td_areas_begin_turn(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error);
bool td_areas_start_turn(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error);
bool td_areas_end_turn(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, TdError *error);
bool td_areas_after_arrival(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int seat,
                         TdSquare from, TdArrival arrival, bool *halted, TdError *error);
bool td_area_restrained(const TdEncounter *encounter, int seat);
bool td_area_break_free(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, const char *source_id,
                        TdError *error);
bool td_areas_burn_web(TdPlayState *state, TdEncounter *encounter, TdPlayDice *dice, int seat, TdError *error);
bool td_zone_load(sqlite3 *db, TdPlayState *state, TdError *error);
bool td_zone_save(sqlite3 *db, const TdPlayState *state, TdError *error);
bool td_zone_contains(const TdPlayState *state, const TdEncounter *encounter, int x, int y);
bool td_zone_active(const TdPlayState *state);
bool td_gust_active(const TdPlayState *state);
TdWindArea td_wind_area(const TdPlayState *state, const TdEncounter *encounter);
int td_movement_step_cost(const TdEncounter *encounter, const TdWindArea *wind, int seat, TdSquare from, TdSquare to);
int td_npc_ac(const TdNpc *npc, int seconds);
const char *td_native_spell_support(const char *slug);
const char *td_goal_name(int goal);
typedef struct {
    int x[TD_MAX_FORM_SPEED], y[TD_MAX_FORM_SPEED], count;
} TdPath;
bool td_board_enter_area(const TdPlayState *, const TdEncounter *, int, TdPath *, TdError *);

int td_board_distance(int ax, int ay, int bx, int by);
bool td_board_step(const TdPlayState *state, const TdEncounter *encounter, int seat, int x, int y,
                   bool careful, TdPath *path, TdError *error);
void td_board_approach(const TdPlayState *state, const TdEncounter *encounter, int seat, int x, int y, int reach,
                       bool require_sight, TdPath *path);
TdPushStep td_board_push_step(const TdEncounter *encounter, int seat, TdSquare step);
bool td_board_spawn_area(TdEncounter *, int, int, int, int, TdError *);
bool td_board_spawn(TdEncounter *encounter, int seat, int x, int y, TdError *error);
bool td_scene_overlay(sqlite3 *db, const char *location, TdEncounter *encounter, TdError *error);
bool td_scene_sync_area(sqlite3 *db, const char *location, int x, int y, TdError *error);
void td_board_area(const TdEncounter *encounter, TdAreaShape shape, int reach, TdSquare origin, TdSquare aim,
                   bool tiles[TD_BOARD_HEIGHT][TD_BOARD_WIDTH]);
bool td_load_terrain(sqlite3 *db, const char *location, TdEncounter *encounter, TdError *error);
bool td_board_line_of_effect(const TdEncounter *encounter, int ax, int ay, int bx, int by);
TdVision td_vision(const TdPlayState *state, const TdNpc *npc);
bool td_vision_in_dark(TdVision vision, bool magical, int distance_cells);
bool td_board_sight(const TdEncounter *encounter, int seat, int bx, int by);
int td_board_cover(const TdEncounter *encounter, int source, int target);
int td_board_cover_from_point(const TdEncounter *encounter, int x, int y, int target);
int td_board_cover_at(const TdEncounter *encounter, int source, TdSquare target);
bool td_combat_attack_dice(const TdPlayState *state, const TdEncounter *encounter, int seat, TdPlayDice *dice,
                           int modifier, int ac, int count, int sides, int bonus, int size_rider,
                           const TdWeaponCheck *weapon, TdEdge edge, bool critical_on_hit,
                           TdMeleeResult *result, TdError *error);
bool td_resolve_attack_dice(TdPlayDice *dice, int attack_modifier, int target_ac,
                           int damage_count, int damage_sides, int damage_modifier, int size_rider, const TdWeaponCheck *weapon,
                           TdEdge edge, bool critical_on_hit, TdMeleeResult *result, TdError *error);
bool td_resolve_modified_attack_dice(TdPlayDice *dice, const TdRollModifiers *modifiers,
                                     int attack_modifier, int target_ac, int damage_count, int damage_sides,
                                     int damage_modifier, int size_rider, const TdWeaponCheck *weapon,
                                     TdEdge edge, bool critical_on_hit, TdMeleeResult *result, TdError *error);
bool td_resolve_attack(TdPlayDice *dice, int attack_modifier, int target_ac,
                       int damage_sides, int damage_modifier, int size_rider, TdEdge edge, bool critical_on_hit,
                       TdMeleeResult *result, TdError *error);
bool td_board_exit(sqlite3 *db, const char *from, const char *destination, int *x, int *y,
                   char to[TD_LOCATION_ID_SIZE], char title[TD_MAX_NAME + 1], TdError *error);
bool td_board_choose_exit(sqlite3 *db, const TdPlayState *state, const char *preferred,
                          const TdEncounter *encounter, int seat, char title[TD_MAX_NAME + 1],
                          TdError *error);
bool td_target_ref_json(const TdTargetRef *target, char *json, size_t capacity);
TdReceiptOwnerState td_receipt_owner_enter(TdPlayDice *dice, TdReceiptRef ref);
void td_receipt_owner_leave(TdPlayDice *dice, TdReceiptOwnerState previous);
bool td_receipt_ownership_add(TdPlayDice *dice, TdReceiptRef parent, TdReceiptRef child, TdError *error);
void td_error_set_target_candidate(TdError *error, const TdTargetRef *target, TdTargetRejection rejection);

#endif
