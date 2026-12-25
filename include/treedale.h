#ifndef TREEDALE_H
#define TREEDALE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct TdCampaign TdCampaign;
typedef struct TdCatalog TdCatalog;
typedef struct TdError TdError;

enum { TD_SPELL_LEVELS = 9, TD_SPELL_LIST_MAX = 1024 };

enum { TD_ABILITY_COUNT = 6, TD_SKILL_COUNT = 18, TD_MAX_ACTOR_ID = 63, TD_MAX_NAME = 127 };

typedef enum {
    TD_STR, TD_DEX, TD_CON, TD_INT, TD_WIS, TD_CHA
} TdAbility;

typedef enum {
    TD_SPECIES_UNSET, TD_GOLIATH, TD_FIRBOLG, TD_BUGBEAR, TD_ORC, TD_CENTAUR, TD_HALF_ELF, TD_CUSTOM_DARKVISION
} TdSpecies;

typedef enum { TD_CLASS_UNSET, TD_ROGUE, TD_WARLOCK, TD_FIGHTER } TdClass;
typedef enum {
    TD_STYLE_NONE, TD_ARCHERY, TD_DEFENSE, TD_DUELING, TD_GREAT_WEAPON, TD_PROTECTION, TD_TWO_WEAPON
} TdStyle;
const char *td_style_name(TdStyle style);
typedef enum { TD_BACKGROUND_UNSET, TD_MIDDLE_RING_URCHIN } TdBackground;

typedef struct {
    char id[TD_MAX_ACTOR_ID + 1];
    char name[TD_MAX_NAME + 1];
    int level;
    int ability[TD_ABILITY_COUNT];
    uint32_t proficient_skills;
    TdSpecies species;
    TdClass character_class;
    TdStyle style;
    bool champion;
    TdBackground background;
    uint32_t expertise;
    bool wearing_leather, shield, two_handed, armor_stealth;
    int armor_strength;
    /* Derived from equipment slots. Definitions have static lifetime. */
    const struct TdWeaponDef *main_hand, *off_hand;
    const struct TdArmorDef *armor;
} TdActor;

typedef enum { TD_NORMAL, TD_ADVANTAGE, TD_DISADVANTAGE } TdEdge;

typedef struct {
    const char *id;
    const char *actor_id;
    int skill;
    int dc;
    bool passive;
    TdEdge edge;
    /* Zero means draw from the supplied die source or system randomness. */
    int manual_first;
    int manual_second;
} TdCheck;

typedef int (*TdD20)(void *context);

typedef struct {
    int modifier;
    int first;
    int second;
    int kept;
    int total;
    bool success;
    bool replayed;
} TdCheckResult;

/* View strings are borrowed for the duration of the callback. */
typedef void (*TdWorldVisitor)(void *context, const char *kind, const char *id,
                               const char *title, bool gm_only);

typedef void (*TdCheckVisitor)(void *context, const TdCheck *check, const TdCheckResult *result);

typedef struct {
    const char *slug;
    const char *name;
    const char *document;
    const char *document_license;
    int level;
    const char *reading_source;
    bool reading_checked;
    const char *unread_json;
    const char *needs_json;
    const char *native_support;
} TdSpell;

typedef void (*TdSpellVisitor)(void *context, const TdSpell *spell);
typedef void (*TdCatalogVisitor)(void *context, const char *table, int64_t count);
typedef void (*TdEntryVisitor)(void *context, const char *slug, const char *name,
                               const char *document, const char *data_json);

/* Initialize an empty file or reopen an identical import. Other databases are rejected. */
bool td_campaign_init(const char *save, const char *workshop, TdError *error);
TdCampaign *td_campaign_open(const char *save, TdError *error);
void td_campaign_close(TdCampaign *campaign);
bool td_actor_build(TdCampaign *campaign, const char *id, const char *json, TdError *error);
bool td_actor_build_file(TdCampaign *campaign, const char *id, const char *path, TdError *error);
bool td_actor_add(TdCampaign *campaign, const TdActor *actor, TdError *error);
bool td_actor_get(TdCampaign *campaign, const char *id, TdActor *actor, TdError *error);
/* Resolve the actor's current scores while leaving the saved base scores intact. */
bool td_actor_effective(TdCampaign *campaign, const char *id, TdActor *actor, TdError *error);
const char *td_species_name(TdSpecies species);
int td_weapon_critical_min(const TdActor *actor);
bool td_has_action_surge(const TdActor *actor);
int td_hit_die(const TdActor *actor);
int td_darkvision_feet(const TdActor *actor);
bool td_tool_proficient(const TdActor *actor, const char *tool);
bool td_fey_ancestry(const TdActor *actor);
int td_actor_save_modifier(const TdActor *actor, TdAbility ability);
int td_skill_find(const char *name);
const char *td_skill_name(int skill);
int td_skill_modifier(const TdActor *actor, int skill);
bool td_check_submit(TdCampaign *campaign, const TdCheck *check, TdD20 die,
                     void *die_context, TdCheckResult *result, TdError *error);
/* E6 traits are 0..15. Attitude is toward one actor, from -3 to +3.
   Querying terms consumes no die and changes no standing. */
typedef struct {
    int patience, sociability, risk, precision, attitude;
} TdDisposition;
typedef struct {
    int skill, dc;
    const char *on_success; /* static storage */
    int success_change, failure_change;
} TdSocialTerms;
/* Read only the four immutable E6 traits. The attitude is local to play. */
bool td_e6_disposition(int64_t seed, int64_t count, int64_t resident,
                       int64_t attitude, TdDisposition *person);
bool td_social_terms(const TdDisposition *person, const char *approach, TdSocialTerms *terms);

bool td_check_history(TdCampaign *campaign, TdCheckVisitor visit, void *context, TdError *error);
bool td_world_list(TdCampaign *campaign, bool gm_view, TdWorldVisitor visit,
                   void *context, TdError *error);

enum {
    TD_GAME_DICE_MAX = 64, TD_GAME_DICE_LOG_MAX = 512, TD_GAME_MESSAGE_MAX = 2048, TD_FIGHTERS_MAX = 8,
    TD_SPELL_ATTACKS_MAX = 10,
    TD_GAME_TARGET_MAX = TD_MAX_ACTOR_ID + 2 + TD_SPELL_ATTACKS_MAX * (TD_MAX_ACTOR_ID + 9),
    TD_BOARD_WIDTH = 15, TD_BOARD_HEIGHT = 9,
};

typedef struct {
    int x, y, expires, dc;
    bool sound;
    char description[121];
} TdIllusionView;

typedef enum { TD_SIDE_HOSTILE, TD_SIDE_PARTY } TdCombatSide;

typedef struct {
    char id[TD_MAX_ACTOR_ID + 1];
    char name[TD_MAX_NAME + 1];
    int x, y;
    int initiative;
    int seat, companion_until_round;
    bool helped_player_attack;
    unsigned hidden_from_seats;
    int help_ally_seat, help_target_seat; /* -1 when idle */
    const char *form_slug, *form_name;
    int form_hp, form_max_hp, form_ac, form_speed_feet, form_expires;
    TdCombatSide side;
    int movement_feet;
    bool player;
    bool current;
    bool visible_to_player;
    bool perceives_illusion, knows_illusion;
    bool prone, caltrops_wound, movement_halted;
    bool paralyzed;
    bool restrained, petrified;
    bool frost_slowed;
    bool guiding_marked;
    bool shocked, reaction_available, action_spent, bonus_available, disengaged;
    bool healing_blocked;
    bool acid_arrow_pending;
    bool frightened;
    int regeneration_until;
    const char *size_effect;
} TdCombatantView;

typedef enum { TD_PLAYER_ACTOR, TD_NPC_ACTOR } TdActorKind;
typedef struct {
    TdActorKind kind;
    char id[TD_MAX_ACTOR_ID + 1];
} TdActorRef;

typedef enum { TD_TARGET_ACTOR, TD_TARGET_PROP, TD_TARGET_POINT } TdTargetRefKind;
typedef struct {
    TdTargetRefKind kind;
    TdActorRef actor;
    char scene[TD_MAX_NAME + 1], id[TD_MAX_ACTOR_ID + 1];
    int x, y;
} TdTargetRef;

typedef enum {
    TD_TARGET_REJECT_NONE,
    TD_TARGET_REJECT_SAME_SIDE,
    TD_TARGET_REJECT_WRONG_TYPE,
    TD_TARGET_REJECT_OUT_OF_RANGE,
    TD_TARGET_REJECT_NO_LINE_OF_EFFECT,
    TD_TARGET_REJECT_NOT_VISIBLE,
    TD_TARGET_REJECT_NOT_FOUND,
    TD_TARGET_REJECT_NOT_ACTIVE,
    TD_TARGET_REJECT_NOT_TARGETABLE,
    TD_TARGET_REJECT_OUT_OF_REACH,
    TD_TARGET_REJECT_BROKEN,
    TD_TARGET_REJECT_OPPOSING_SIDE,
    TD_TARGET_REJECT_UNWILLING
} TdTargetRejection;

typedef enum {
    TD_TARGET_CANDIDATE_SELECTED,
    TD_TARGET_CANDIDATE_INACTIVE,
    TD_TARGET_CANDIDATE_OUTSIDE_FOOTPRINT,
    TD_TARGET_CANDIDATE_REJECTED
} TdTargetCandidateDecision;
typedef struct {
    TdTargetRef target;
    TdTargetCandidateDecision decision;
    int result_index;
} TdTargetCandidate;

struct TdError {
    char message[512];
    bool has_target_candidate;
    TdTargetCandidate target_candidate;
    TdTargetRejection target_rejection;
};

typedef struct {
    const char *id;
    const char *caster_id;
    const char *spell;
    const char *variant;
    TdActorRef target;
    int faces[TD_GAME_DICE_MAX];
    size_t face_count;
} TdCastIntent;

typedef struct {
    const char *id;
    const char *actor_id;
    const char *action;
    const char *target;
    int faces[TD_GAME_DICE_MAX];
    size_t face_count;
    bool legacy_turns; /* Pin pre-F5 timing when opening a scripted fight. */
} TdGameCommand;

typedef struct {
    char message[TD_GAME_MESSAGE_MAX];
    char dice[TD_GAME_DICE_LOG_MAX];
    char details[20480]; /* JSON object containing the structured outcome. */
    bool replayed;
} TdGameResult;

enum { TD_SCENE_PROPS_MAX = 12, TD_SCENE_AREAS_MAX = 16, TD_SCENE_ENTRANCES_MAX = 8,
       TD_SCENE_DRAFT_MAX = 32768 };
typedef struct {
    char id[TD_MAX_ACTOR_ID + 1], name[TD_MAX_NAME + 1];
    int x, y, width, height;
    bool reachable;
} TdSceneAreaView;
typedef struct {
    char destination[TD_MAX_NAME + 1], area[TD_MAX_ACTOR_ID + 1];
    int x, y;
} TdSceneEntranceView;
typedef struct {
    char id[TD_MAX_ACTOR_ID + 1], name[TD_MAX_NAME + 1];
    char area[TD_MAX_ACTOR_ID + 1];
    int x, y;
    int armor_class, hp, max_hp;
    bool flammable, burning;
    bool reachable;
    bool realized, movable, moved, is_light, lit, wet, water_control, water_open, anchor;
} TdScenePropView;

typedef struct {
    char actor_id[TD_MAX_ACTOR_ID + 1];
    char location[TD_MAX_NAME + 1];
    char description[TD_GAME_MESSAGE_MAX];
    char exits[512];
    char actions[256];
    char occupants[512];
    char opponent[TD_MAX_NAME + 1];
    int seconds;
    int copper;
    int hp;
    int max_hp;
    int death_successes, death_failures;
    int hit_dice, max_hit_dice, hit_die;
    bool second_wind_available, action_surge_available, can_surge, resource_turns, offhand_ready;
    TdActor character;
    int armor_class;
    bool in_combat;
    bool petrified;
    bool caltrops_wound;
    bool player_turn;
    char readied[TD_MAX_NAME+1];
    bool reaction_pending;
    int first_slots;
    int second_slots;
    int third_slots;
    int spell_slots[TD_SPELL_LEVELS];
    const char *granted_spells[8];
    unsigned spent_grants;
    bool has_wrath, vessel_carried, wrath_ready;
    bool has_pocket, pocket_prepared, pocket_spent;
    char familiar[80];
    int pocket_seconds, pocket_limit;
    char pocket_origin[TD_MAX_NAME+1];
    int temporary_hp, temporary_seconds, melee_cold;
    const char *hex_ability;
    int hex_seconds;
    bool hex_transfer;
    char hex_visible_target[TD_MAX_NAME+1];
    int spell_dc;
    const char *known_spells;
    char prepared_spells[TD_SPELL_LIST_MAX];
    bool concentrating;
    int invisible_seconds;
    TdIllusionView illusion;
    const char *concentration_name;
    const char *size_effect;
    TdActorRef effect_target;
    int effect_expires;
    int regeneration_until;
    bool moonbeam;
    bool gust_of_wind;
    int moonbeam_x, moonbeam_y;
    TdCombatantView combatants[TD_FIGHTERS_MAX];
    size_t combatant_count;
    int round;
    int exit_count;
    char terrain[TD_BOARD_HEIGHT][TD_BOARD_WIDTH];
    bool obscured[TD_BOARD_HEIGHT][TD_BOARD_WIDTH];
    bool lightly_obscured[TD_BOARD_HEIGHT][TD_BOARD_WIDTH];
    bool difficult[TD_BOARD_HEIGHT][TD_BOARD_WIDTH];
    unsigned char movement_cost[TD_BOARD_HEIGHT][TD_BOARD_WIDTH];
    bool spell_walls[TD_BOARD_HEIGHT][TD_BOARD_WIDTH];
    bool wall_heat[TD_BOARD_HEIGHT][TD_BOARD_WIDTH];
    bool spell_cover[TD_BOARD_HEIGHT][TD_BOARD_WIDTH];
    bool hazards[TD_BOARD_HEIGHT][TD_BOARD_WIDTH];
    char contract[64];
    bool has_scene, scene_lit;
    char scene_id[TD_MAX_ACTOR_ID + 1], scene_area[TD_MAX_ACTOR_ID + 1];
    int scene_revision;
    bool scene_tactical;
    size_t area_count, entrance_count;
    TdSceneAreaView areas[TD_SCENE_AREAS_MAX];
    TdSceneEntranceView entrances[TD_SCENE_ENTRANCES_MAX];
    size_t prop_count;
    TdScenePropView props[TD_SCENE_PROPS_MAX];
} TdGameView;

typedef struct {
    char id[TD_MAX_ACTOR_ID + 1];
    char name[TD_MAX_NAME + 1];
    char location[TD_MAX_NAME + 1];
    int hp;
    int max_hp;
    int armor_class;
    int first_slots;
    int third_slots;
    int spell_slots[TD_SPELL_LEVELS];
    const char *prepared_spells;
    bool reaction_available;
    bool travelling, petrified, caltrops_wound;
    TdCombatSide side;
    char goal[16];
    bool travel_member, following;
} TdNpcView;

typedef void (*TdInventoryVisitor)(void *context, const char *name, int quantity);
typedef struct {
    const char *name;
    const char *catalog_name;
    int quantity, worth_copper;
    bool unidentified;
    bool equipped, attuning, attuned;
} TdInventoryView;
typedef void (*TdInventoryDetailVisitor)(void *context, const TdInventoryView *item);
typedef struct {
    double carried_lb, coin_lb, capacity_lb, lift_lb, push_lb;
    int unweighed_stacks, speed_feet;
    bool variant, heavily_encumbered, encumbered, over_capacity;
} TdLoadView;
typedef void (*TdLoadVisitor)(void *context, const char *name, int quantity,
                              double each_lb, double total_lb);
typedef void (*TdJournalVisitor)(void *context, const char *id, const TdGameResult *result);
typedef void (*TdWitnessVisitor)(void *context, int seconds, const char *location, const char *name,
                                 const char *report);
typedef struct {
    const char *id;
    const char *title;
    const char *issuer;
    const char *destination;
    const char *status;
    const char *instructions;
    int reward_copper;
    int offer_until;
} TdJobView;
typedef void (*TdJobVisitor)(void *context, const TdJobView *job);
typedef struct {
    const char *vendor_id;
    const char *vendor;
    const char *item_id;
    const char *item;
    int price_copper, buys_for_copper, stock;
    int rounds_per_bundle, loose_rounds;
    int opens_hour, closes_hour;
    bool open;
} TdShopItemView;
typedef void (*TdShopVisitor)(void *context, const TdShopItemView *item);

bool td_game_submit(TdCampaign *campaign, const TdGameCommand *command, TdGameResult *result,
                    TdError *error);
bool td_game_cast(TdCampaign *campaign, const TdCastIntent *intent, TdGameResult *result, TdError *error);
bool td_game_npc_size_consent(TdCampaign *campaign, const char *npc_id, bool willing, TdError *error);
/* Read-only snapshot. The callback receives borrowed JSON once on success. */
/* Private expedition state and checks. Never include in player views. */
bool td_pressure_read(const char *save, const char *id, void (*receive)(const char *), TdError *error);
bool td_expedition_read(const char *save, const char *id, void (*receive)(const char *), TdError *error);
bool td_dm_read(const char *save, const char *request, const char *fixture_path,
                void (*receive)(const char *json), TdError *error);
/* Supply exactly one command or check. catalog_path is optional. The callback
   receives borrowed player-facing JSON only after commit. Use public request IDs. */
/* Private administrative adapter. The caller holds the disposable branch lock. */
bool td_admin_edit(const char *save, const char *id, const char *actor, bool hard,
                   int count, char **edits, TdError *error);
bool td_dm_act(const char *save, const char *catalog_path, const TdGameCommand *command,
               const TdCheck *check, void (*receive)(const char *json), TdError *error);
/* Reviewed JSON only. Import requires a matching historical checkpoint.
   audience is player, npc:NAME or gm. Private reads are explicit. */
bool td_dm_expand(const char *save, const char *id, const char *document,
                  void (*receive)(const char *json), TdError *error);
bool td_dm_remember(const char *save, const char *id, const char *document, bool importing,
                    void (*receive)(const char *json), TdError *error);
/* Observer is player or npc:ID. Read-only observe takes NULL id and selection.
   survey reads local props. sight takes a square or prop:ID. report and relay take a sight ID.
   overhear takes an NPC observer and the current spoken social exchange ID. */
bool td_dm_observe(const char *save, const char *action, const char *observer, const char *id,
                   const char *selection, void (*receive)(const char *json), TdError *error);
bool td_dm_history(const char *save, const char *audience, bool journal,
                   void (*receive)(const char *json), TdError *error);
bool td_dm_receipt(const char *save, const char *id, void (*receive)(const char *json), TdError *error);
bool td_game_view(TdCampaign *campaign, TdGameView *view, TdError *error);
bool td_game_prepare_scene(TdCampaign *campaign, const char *document, TdError *error);
bool td_game_prepare_scene_file(TdCampaign *campaign, const char *path, TdError *error);
bool td_game_scene_draft(TdCampaign *campaign, const char *key, char *draft, size_t size, TdError *error);
bool td_game_detail_prop(TdCampaign *campaign, const char *document, TdError *error);
bool td_game_detail_prop_file(TdCampaign *campaign, const char *path, TdError *error);
bool td_game_inventory(TdCampaign *campaign, TdInventoryVisitor visit, void *context, TdError *error);
bool td_game_inventory_detail(TdCampaign *campaign, TdInventoryDetailVisitor visit, void *context, TdError *error);
bool td_game_load(TdCampaign *campaign, TdLoadView *view, TdLoadVisitor visit, void *context, TdError *error);
bool td_game_journal(TdCampaign *campaign, TdJournalVisitor visit, void *context, TdError *error);
bool td_game_journal_entry(TdCampaign *campaign, const char *id, TdJournalVisitor visit, void *context,
                           TdError *error);
/* GM setup. Negative overrides select the profile's starting values. */
bool td_game_add_npc(TdCampaign *campaign, const char *id, const char *name, const char *location,
                    const char *profile, int hp, int first_slots, int third_slots, TdError *error);
bool td_game_npc(TdCampaign *campaign, const char *id, TdNpcView *view, TdError *error);
bool td_game_npc_goal(TdCampaign *campaign, const char *id, const char *goal, TdError *error);
bool td_game_npc_side(TdCampaign *campaign, const char *id, TdCombatSide side, TdError *error);
bool td_game_npc_defense(TdCampaign *campaign, const char *id, const char *type, const char *defense,
                         TdError *error);
bool td_game_npc_schedule(TdCampaign *campaign, const char *id, const char *destination, int delay,
                           bool reinforce, TdError *error);
bool td_game_npc_support(TdCampaign *campaign, const char *caller, const char *responder, TdError *error);
bool td_game_witnesses(TdCampaign *campaign, const char *id, TdWitnessVisitor visit, void *context,
                       TdError *error);
bool td_game_npc_purse(TdCampaign *campaign, const char *id, int copper, TdError *error);
bool td_game_offer_delivery(TdCampaign *campaign, const char *id, const char *title, const char *issuer,
                            const char *rival, const char *destination, int reward, int window, TdError *error);
bool td_game_jobs(TdCampaign *campaign, TdJobVisitor visit, void *context, TdError *error);
bool td_campaign_use_catalog(TdCampaign *campaign, const char *path, TdError *error);
bool td_game_shops(TdCampaign *campaign, TdShopVisitor visit, void *context, TdError *error);
bool td_game_terrain(TdCampaign *campaign, const char *location, int x, int y, const char *kind,
                     TdError *error);
void td_battle_gate(unsigned index, int *x, int *y);

/* Opens the full OGM pack read-only. Readings describe OGM coverage. */
TdCatalog *td_catalog_open(const char *path, TdError *error);
void td_catalog_close(TdCatalog *catalog);
bool td_catalog_price(TdCatalog *catalog, const char *name, int *copper, bool *magic, TdError *error);
bool td_catalog_info(TdCatalog *catalog, int *revision, TdCatalogVisitor visit,
                     void *context, TdError *error);
bool td_catalog_spell(TdCatalog *catalog, const char *name_or_slug, TdSpellVisitor visit,
                      void *context, TdError *error);
bool td_catalog_entry(TdCatalog *catalog, const char *kind, const char *name_or_slug,
                      TdEntryVisitor visit, void *context, TdError *error);

#ifdef __cplusplus
}
#endif

#endif
