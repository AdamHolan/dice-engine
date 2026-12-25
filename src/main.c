#include "treedale.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void usage(FILE *stream)
{
    fputs(
        "DICE - Deterministic Interactive Campaign Engine\n"
        "  dice init SAVE WORKSHOP\n"
        "  dice world SAVE [--gm]\n"
        "  dice actor-add SAVE ID NAME LEVEL STR DEX CON INT WIS CHA [--rogue] [--half-elf] [--middle-ring] [SKILL | expert:SKILL ...]\n"
        "  dice actor-build SAVE ID BUILD.json\n"
        "  dice actor SAVE ID\n"
        "  dice check SAVE CHECK_ID ACTOR_ID SKILL DC [--passive]\n"
        "                 [--advantage | --disadvantage] [--dice FACE [FACE]]\n"
        "  save ABILITY DC [EFFECT], tool-check ABILITY DC TOOL\n"
        "  dice history SAVE\n"
        "  dice look SAVE\n"
        "  dice inventory SAVE\n"
        "  dice journal SAVE [COMMAND_ID]\n"
        "  dice session SAVE ACTOR_ID [--manual]\n"
        "  dice play SAVE COMMAND_ID ACTOR_ID ACTION [TARGET] [--dice FACE ...]\n"
        "  dice cast-json SAVE COMMAND_ID ACTOR_ID SPELL VARIANT self|npc:ID [--dice FACE ...]\n"
        "  dice play-json SAVE COMMAND_ID ACTOR_ID ACTION [TARGET] [--dice FACE ...]\n", stream);
    fputs("  dice dm SAVE (resume | look self|inventory|surroundings|work|vessel|party|services|water) [--continuity FILE]\n"
        "  dice dm SAVE observe|survey player|npc:ID | sight ID player|npc:ID X,Y|prop:ID | report|relay ID npc:ID SIGHT_ID\n"
        "  dice dm SAVE overhear ID npc:ID SOCIAL_ID\n"
        "  dice dm SAVE act ID ACTOR investigate 'player prop:ID' | 'npc:ID prop:ID'\n"
        "  dice dm SAVE pressure [COMMAND_ID]   GM only.\n"
        "  dice dm SAVE expedition [COMMAND_ID]   GM only. Use resupply at base.\n"
        "  dice dm SAVE expand|remember|import ID FILE | checkpoint | journal|facts [player|gm|npc:ID]\n"
        "  dice dm SAVE act ID ACTOR ACTION [TARGET] [--dice FACE ...]\n"
        "  dice dm SAVE act ID ACTOR check SKILL DC [check options] | dm SAVE receipt ID\n", stream);
    fputs("  dice look-json SAVE | journal-json SAVE COMMAND_ID\n"
        "  dice scene-prepare SAVE SCENE.json       GM setup\n"
        "  dice scene-detail SAVE OBJECT.json       GM details for a mentioned prop\n"
        "  dice scene-draft SAVE ID                Print a pinned map draft\n"
        "Scene actions: approach AREA, examine-prop ID, shift-prop ID, haul-prop ID|TACKLE, open-water ID, douse-prop ID.\n"
        "  dice npc-add SAVE ID NAME LOCATION PROFILE [HP SLOTS1 SLOTS3]\n"
        "  dice npc SAVE ID                         GM view\n"
        "  dice npc-goal SAVE ID hold|survive|hunt   GM setup\n"
        "  Water: cross 'swim DESTINATION' or cross 'CRAFT_ID DESTINATION'\n"
        "  Finds: recover-lot 'ID COUNT' | declare-lot ID | settle-lot 'ID [npc:COMPANION CP]'\n"
        "  Paid service: service 'ID [npc:COMPANION]' (purchase or present active proof)\n"
        "  Travel party actions: recruit ID, stay ID, follow ID, dismiss ID (allied NPCs)\n"
        "  dice npc-side SAVE ID party|hostile     GM setup before combat\n"
        "  dice npc-defense SAVE ID TYPE normal|resistance|immunity|vulnerability\n"
        "  dice npc-schedule SAVE ID DESTINATION DEPART_IN_SECONDS [reinforce]\n"
        "  dice npc-support SAVE CALLER_ID RESPONDER_ID   GM setup\n"
        "  dice witnesses SAVE [NPC_ID]             GM view\n"
        "  dice jobs SAVE\n"
        "  dice shops SAVE\n"
        "  dice npc-purse SAVE NPC_ID COPPER       GM setup\n"
        "  dice npc-size-consent SAVE NPC_ID yes|no    GM ruling\n"
        "  dice offer-delivery SAVE JOB_ID TITLE EMPLOYER RIVAL DESTINATION COPPER OFFER_SECONDS\n"
        "  dice terrain SAVE LOCATION X Y wall|cover|clear   GM setup\n"
        "  dice catalog PACK.sqlite\n"
        "  dice entry PACK.sqlite KIND SLUG_OR_NAME\n"
        "  dice spell PACK.sqlite SLUG_OR_NAME\n"
        "  dice price PACK.sqlite ITEM\n"
        "\n"
        "Examples of skill names: perception, athletics, sleight-of-hand.\n"
        "Willowbank actions: start, accept, move PLACE, wait MINUTES, wait-until HH:MM, action-surge, second-wind, short-rest [DICE], long-rest,\n"
        "                  ask-witness NPC_ID, inspect, search, secure, report, buy stew, load-cart.\n"
        "Spell preparation outside combat: prepare-spell ID, unprepare-spell ID.\n"
        "Potion action: drink [POTION OF HEALING].\n"
        "Gear actions outside combat: equip ITEM, equip-two ITEM, equip-off ITEM, unequip ITEM, attune ITEM, unattune ITEM.\n"
        "GM setup: species goliath|firbolg|bugbear|orc|centaur|half-elf|none.\n"
        "Market actions: buy VENDOR_ID ITEM_ID [QUANTITY], sell VENDOR_ID ITEM_ID [QUANTITY], haggle VENDOR_ID [SKILL].\n"
        "GM economy with TREEDALE_PACK set: trade-buy ITEM|QUANTITY|PRICE, trade-sell ITEM|QUANTITY|PRICE,\n"
        "                                  grant-item ITEM|QUANTITY|WORTH|TAG|CATALOG_NAME|WEIGHT_LB.\n"
        "  grant-unidentified DESCRIPTION|QUANTITY|WEIGHT_LB, reveal-item DESCRIPTION|NAME|WORTH|TAG|CATALOG_NAME,\n"
        "  appraise ITEM, remove-item ITEM|QUANTITY.\n"
        "  coins SIGNED_AMOUNT uses coin codes such as +3 gp 4 sp.\n"
        "  dice load SAVE shows pack weight and capacity.\n"
        "  encumbrance on|off, carry-size SIZE, lift|push|drag WEIGHT_LB.\n"
        "Combat actions: fight [NPC_ID,...], step X,Y, step-careful X,Y, stand, attack [NPC_ID], offhand NPC_ID, dual-attack NPC_ID, shoot [NPC_ID][|ARROW_NAME], shove NPC_ID,\n"
        "                ammo-tracking on|off (outside combat),\n"
        "                ready TRIGGER ACTION, release, pass-ready, cast SPELL [NPC_ID|X,Y], disengage, withdraw [EXIT], end-turn, enemy-turn, enemy-melee,\n"
        "                move-beam X,Y, aim-wind X,Y, spread-bearings X,Y, spread-caltrops X,Y, enemy-stand,\n"
        "                break-free [CASTER_ID] [str|dex], enemy-break-free [CASTER_ID] [str|dex], enemy-cast SPELL [X,Y],\n"
        "                enemy-escape EXIT, death-save, recover, end-concentration, call-companion NPC_ID ROUNDS,\n"
        "                use-item RULE-ID X,Y (with an authored area item).\n",
        stream);
}

static bool number(const char *text, int min, int max, int *value)
{
    char *end;
    errno = 0;
    long parsed = strtol(text, &end, 10);
    if (errno || end == text || *end || parsed < min || parsed > max) return false;
    *value = (int)parsed;
    return true;
}

static void print_text(const char *text)
{
    for (const unsigned char *byte = (const unsigned char *)text; *byte; ++byte) {
        if (*byte >= 0x20 && *byte != 0x7f) putchar(*byte);
    }
}

static bool actor_from_arguments(int argc, char **argv, TdActor *actor)
{
    if (strlen(argv[3]) >= sizeof actor->id || strlen(argv[4]) >= sizeof actor->name
        || !number(argv[5], 1, 20, &actor->level)) return false;
    strcpy(actor->id, argv[3]);
    strcpy(actor->name, argv[4]);
    for (int i = 0; i < TD_ABILITY_COUNT; ++i) {
        if (!number(argv[6 + i], 1, 30, &actor->ability[i])) return false;
    }
    for (int i = 12; i < argc; ++i) {
        if (!strcmp(argv[i], "--rogue")) { actor->character_class = TD_ROGUE; continue; }
        if (!strcmp(argv[i], "--half-elf")) { actor->species = TD_HALF_ELF; continue; }
        if (!strcmp(argv[i], "--middle-ring")) { actor->background = TD_MIDDLE_RING_URCHIN; continue; }
        bool expert = !strncmp(argv[i], "expert:", 7);
        int skill = td_skill_find(argv[i] + (expert ? 7 : 0));
        if (skill < 0) {
            fprintf(stderr, "Unknown skill '%s'.\n", argv[i]);
            return false;
        }
        if (expert) actor->expertise |= UINT32_C(1) << skill;
        actor->proficient_skills |= UINT32_C(1) << skill;
    }
    return true;
}

static bool check_from_arguments(int argc, char **argv, int skill, TdCheck *check)
{
    check->id = argv[3];
    check->actor_id = argv[4];
    check->skill = td_skill_find(argv[skill]);
    if (check->skill < 0 || !number(argv[skill+1], 1, 99, &check->dc)) return false;
    for (int i = skill+2; i < argc; ++i) {
        const char *option = argv[i];
        if (!strcmp(option, "--passive") && !check->passive) {
            check->passive = true;
        } else if (!strcmp(option, "--advantage") && check->edge == TD_NORMAL) {
            check->edge = TD_ADVANTAGE;
        } else if (!strcmp(option, "--disadvantage") && check->edge == TD_NORMAL) {
            check->edge = TD_DISADVANTAGE;
        } else if (!strcmp(option, "--dice") && !check->manual_first) {
            if (++i == argc || !number(argv[i], 1, 20, &check->manual_first)) return false;
            if (i + 1 < argc && number(argv[i + 1], 1, 20, &check->manual_second)) ++i;
        } else {
            return false;
        }
    }
    return true;
}

static void print_actor(const TdActor *actor)
{
    print_text(actor->name);
    printf(" (%s), level %d\n", actor->id, actor->level);
    if (actor->character_class == TD_FIGHTER) printf("Fighter | Hit Die d10 | Strength and Constitution saves | All armor, shields | Simple and martial weapons | Style %s\n", td_style_name(actor->style));
    if (actor->champion) printf("Champion | Improved Critical %d-20\n", td_weapon_critical_min(actor));
    if (actor->character_class == TD_WARLOCK) puts("Warlock | Light armour | Simple weapons");
    if (actor->species) printf("Species %s\n", td_species_name(actor->species));
    printf("STR %d  DEX %d  CON %d  INT %d  WIS %d  CHA %d\n",
           actor->ability[TD_STR], actor->ability[TD_DEX], actor->ability[TD_CON],
           actor->ability[TD_INT], actor->ability[TD_WIS], actor->ability[TD_CHA]);
    if (actor->character_class == TD_ROGUE)
        puts("Rogue | Light armour | Simple weapons, hand crossbows, longswords, rapiers, shortswords"
             " | Thieves' tools | Thieves' Cant | Sneak Attack 1d6");
    if (actor->background == TD_MIDDLE_RING_URCHIN)
        puts("Middle Ring Urchin | False Identity | Disguise kit | Forgery kit");
    if (td_fey_ancestry(actor))
        puts("Half-elf | Human, Elven, Dwarven | Darkvision 60 ft | Fey Ancestry");
    printf("Saving throws STR %+d DEX %+d CON %+d INT %+d WIS %+d CHA %+d\n",
           td_actor_save_modifier(actor, TD_STR), td_actor_save_modifier(actor, TD_DEX),
           td_actor_save_modifier(actor, TD_CON), td_actor_save_modifier(actor, TD_INT),
           td_actor_save_modifier(actor, TD_WIS), td_actor_save_modifier(actor, TD_CHA));
    printf("Passive Perception %d\n", 10 + td_skill_modifier(actor, td_skill_find("perception")));
    puts("Skill modifiers:");
    for (int i = 0; i < TD_SKILL_COUNT; ++i) {
        printf("  %-16s %+d%s\n", td_skill_name(i), td_skill_modifier(actor, i),
               actor->expertise & (UINT32_C(1) << i) ? " (expertise)" :
               actor->proficient_skills & (UINT32_C(1) << i) ? " (proficient)" : "");
    }
}

static void print_check(void *context, const TdCheck *check, const TdCheckResult *result)
{
    (void)context;
    printf("%s  %s  %s%s  DC %d  ", check->id, check->actor_id,
           check->passive ? "passive " : "", td_skill_name(check->skill), check->dc);
    if (check->passive) {
        int shift = result->total - (10 + result->modifier);
        printf("10 %+d", result->modifier);
        if (shift) printf(" %+d", shift);
    } else if (result->second) {
        printf("[%d, %d] kept %d %+d", result->first, result->second, result->kept, result->modifier);
    } else {
        printf("%d %+d", result->kept, result->modifier);
    }
    printf(" = %d  %s%s\n", result->total, result->success ? "success" : "failure",
           result->replayed ? " (replayed)" : "");
}

static void print_world_record(void *context, const char *kind, const char *id, const char *title, bool gm_only)
{
    (void)context;
    printf("%-11s ", kind);
    print_text(id);
    fputs("  ", stdout);
    print_text(title);
    puts(gm_only ? " [GM]" : "");
}

static bool game_from_arguments(int argc, char **argv, TdGameCommand *command)
{
    *command = (TdGameCommand){.id = argv[3], .actor_id = argv[4], .action = argv[5], .target = ""};
    const char *mode = getenv("TREEDALE_TURN_MODE");
    command->legacy_turns = mode && !strcmp(mode, "classic");
    int next = 6;
    if (next < argc && strcmp(argv[next], "--dice")) command->target = argv[next++];
    if (next == argc) return true;
    if (strcmp(argv[next], "--dice") || ++next == argc) return false;
    for (; next < argc; ++next) {
        if (command->face_count == TD_GAME_DICE_MAX
            || !number(argv[next], 1, 20, &command->faces[command->face_count])) return false;
        ++command->face_count;
    }
    return true;
}

static void print_game_result(void *context, const char *id, const TdGameResult *result)
{
    (void)context;
    printf("%s  ", id);
    print_text(result->message);
    if (result->dice[0]) printf(" [dice: %s]", result->dice);
    puts(result->replayed ? " (replayed)" : "");
}

static void print_json_string(const char *text)
{
    if (!text) {
        fputs("null", stdout);
        return;
    }
    putchar('"');
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p) {
        if (*p == '"' || *p == '\\') printf("\\%c", *p);
        else if (*p < 32) printf("\\u%04x", (unsigned)*p);
        else putchar(*p);
    }
    putchar('"');
}

static const char *target_rejection_name(TdTargetRejection rejection)
{
    switch (rejection) {
    case TD_TARGET_REJECT_SAME_SIDE: return "same-side";
    case TD_TARGET_REJECT_WRONG_TYPE: return "wrong-type";
    case TD_TARGET_REJECT_OUT_OF_RANGE: return "out-of-range";
    case TD_TARGET_REJECT_NO_LINE_OF_EFFECT: return "no-line-of-effect";
    case TD_TARGET_REJECT_NOT_VISIBLE: return "not-visible";
    case TD_TARGET_REJECT_NOT_FOUND: return "not-found";
    case TD_TARGET_REJECT_NOT_ACTIVE: return "not-active";
    case TD_TARGET_REJECT_NOT_TARGETABLE: return "not-targetable";
    case TD_TARGET_REJECT_OUT_OF_REACH: return "out-of-reach";
    case TD_TARGET_REJECT_BROKEN: return "broken";
    case TD_TARGET_REJECT_OPPOSING_SIDE: return "opposing-side";
    case TD_TARGET_REJECT_UNWILLING: return "unwilling";
    case TD_TARGET_REJECT_NONE: return "none";
    }
    return "unknown";
}

static void print_json_target_ref(const TdTargetRef *target)
{
    switch (target->kind) {
    case TD_TARGET_ACTOR:
        printf("{\"kind\":\"%s\",\"id\":", target->actor.kind == TD_NPC_ACTOR ? "npc" : "player");
        print_json_string(target->actor.id);
        putchar('}');
        break;
    case TD_TARGET_PROP:
        fputs("{\"kind\":\"prop\",\"scene\":", stdout);
        print_json_string(target->scene);
        fputs(",\"id\":", stdout);
        print_json_string(target->id);
        putchar('}');
        break;
    case TD_TARGET_POINT:
        fputs("{\"kind\":\"point\",\"scene\":", stdout);
        print_json_string(target->scene);
        printf(",\"x\":%d,\"y\":%d}", target->x, target->y);
        break;
    }
}

static void print_json_error(const TdError *error)
{
    fputs("{\"status\":\"rejected\",\"message\":", stdout);
    print_json_string(error->message);
    if (error->has_target_candidate) {
        fputs(",\"target_rejection\":{\"candidate\":{\"target\":", stdout);
        print_json_target_ref(&error->target_candidate.target);
        fputs(",\"decision\":\"rejected\",\"result_index\":null},\"reason\":", stdout);
        print_json_string(target_rejection_name(error->target_rejection));
        putchar('}');
    }
    puts("}");
}

static void print_json_result(void *context, const char *id, const TdGameResult *result)
{
    (void)context;
    fputs("{\"id\":", stdout);
    print_json_string(id);
    fputs(",\"message\":", stdout);
    print_json_string(result->message);
    printf(",\"replayed\":%s,\"details\":%s,\"rolls\":[",
           result->replayed ? "true" : "false", result->details[0] ? result->details : "{}");
    const char *next = result->dice;
    const char *separator = "";
    int sides, face, used;
    while (sscanf(next, " d%d:%d%n", &sides, &face, &used) == 2) {
        printf("%s{\"sides\":%d,\"face\":%d}", separator, sides, face);
        next += used;
        separator = ",";
    }
    puts("]}");
}

static void print_cell_mask(const bool cells[TD_BOARD_HEIGHT][TD_BOARD_WIDTH])
{
    const char *separator = "";
    putchar('[');
    for (int y = 0; y < TD_BOARD_HEIGHT; ++y) {
        for (int x = 0; x < TD_BOARD_WIDTH; ++x) {
            if (!cells[y][x]) continue;
            printf("%s[%d,%d]", separator, x + 1, y + 1);
            separator = ",";
        }
    }
    putchar(']');
}

static void print_character(const TdGameView *view)
{
    const TdActor *actor = &view->character;
    fputs(",\"character\":{\"name\":", stdout);
    print_json_string(actor->name);
    printf(",\"level\":%d,\"class\":\"%s\",\"species\":\"%s\",\"background\":\"%s\","
           "\"max_hp\":%d,\"armor_class\":%d,\"hit_die\":%d,\"hit_dice\":%d,\"copper\":%d,"
           "\"darkvision_feet\":%d,\"fey_ancestry\":%s,\"passive_perception\":%d,\"abilities\":{",
           actor->level, actor->character_class == TD_ROGUE ? "rogue" : actor->character_class == TD_WARLOCK ? "warlock" :
           actor->character_class == TD_FIGHTER ? "fighter" : "unset",
           td_species_name(actor->species), actor->background == TD_MIDDLE_RING_URCHIN ? "middle-ring-urchin" : "unset",
           view->max_hp, view->armor_class, view->hit_die, view->hit_dice, view->copper,
           td_darkvision_feet(actor), td_fey_ancestry(actor) ? "true" : "false",
           10 + td_skill_modifier(actor, td_skill_find("perception")));
    static const char *const names[] = {"str","dex","con","int","wis","cha"};
    for (int i = 0; i < TD_ABILITY_COUNT; ++i)
        printf("%s\"%s\":{\"score\":%d,\"save\":%d}", i ? "," : "", names[i],
               actor->ability[i], td_actor_save_modifier(actor, i));
    printf("},\"initiative_modifier\":%d,\"proficiency_bonus\":%d,\"sneak_attack_d6\":%d",
           actor->ability[TD_DEX] / 2 - 5, 2 + (actor->level - 1) / 4, actor->character_class == TD_ROGUE);
    if (actor->character_class == TD_FIGHTER) printf(",\"style\":\"%s\",\"second_wind\":%d",
        td_style_name(actor->style), view->second_wind_available);
    if (actor->champion) printf(",\"archetype\":\"champion\",\"weapon_critical_min\":%d", td_weapon_critical_min(actor));
    if (td_has_action_surge(actor)) printf(",\"action_surge\":%d,\"can_surge\":%s",
        view->action_surge_available, view->can_surge ? "true" : "false");
    if (actor->species == TD_HALF_ELF)
        fputs(",\"languages\":[\"human\",\"elven\",\"dwarven\"]", stdout);
    printf(",\"thieves_cant\":%s,\"false_identity\":%s,\"tool_proficiencies\":[",
           actor->character_class == TD_ROGUE ? "true" : "false",
           actor->background == TD_MIDDLE_RING_URCHIN ? "true" : "false");
    static const char *const tools[] = {"thieves", "disguise", "forgery"};
    bool first = true;
    for (size_t i = 0; i < sizeof tools / sizeof tools[0]; ++i) {
        if (!td_tool_proficient(actor, tools[i])) continue;
        if (!first) putchar(',');
        print_json_string(tools[i]);
        first = false;
    }
    fputs("],\"skills\":{", stdout);
    for (int i = 0; i < TD_SKILL_COUNT; ++i) {
        uint32_t bit = UINT32_C(1) << i;
        printf("%s\"%s\":{\"modifier\":%d,\"proficient\":%s,\"expertise\":%s}",
               i ? "," : "", td_skill_name(i), td_skill_modifier(actor, i),
               actor->proficient_skills & bit ? "true" : "false", actor->expertise & bit ? "true" : "false");
    }
    fputs("}}", stdout);
}

static void print_json_view(const TdGameView *view)
{
    fputs("{\"player\":", stdout);
    print_json_string(view->actor_id);
    print_character(view);
    if (*view->readied) {
        fputs(",\"readied\":", stdout);
        print_json_string(view->readied);
        printf(",\"reaction_pending\":%s", view->reaction_pending ? "true" : "false");
    }
    fputs(",\"location\":", stdout);
    print_json_string(view->location);
    printf(",\"hp\":%d,\"seconds\":%d,\"second_level_slots\":%d,\"concentration\":",
           view->hp, view->seconds, view->second_slots);
    print_json_string(view->concentration_name);
    printf(",\"gust_of_wind\":%s", view->gust_of_wind ? "true" : "false");
    if (view->gust_of_wind && view->in_combat) {
        fputs(",\"wind_cells\":[", stdout);
        bool any = false;
        for (int y = 0; y < TD_BOARD_HEIGHT; ++y) {
            for (int x = 0; x < TD_BOARD_WIDTH; ++x) {
                if (view->terrain[y][x] != '~') continue;
                printf("%s[%d,%d]", any ? "," : "", x + 1, y + 1);
                any = true;
            }
        }
        putchar(']');
    }
    fputs(",\"cloud_cells\":", stdout);
    print_cell_mask(view->obscured);
    fputs(",\"lightly_obscured_cells\":", stdout);
    print_cell_mask(view->lightly_obscured);
    fputs(",\"difficult_cells\":", stdout);
    print_cell_mask(view->difficult);
    fputs(",\"hazard_cells\":", stdout);
    print_cell_mask(view->hazards);
    fputs(",\"spell_wall_cells\":", stdout);
    print_cell_mask(view->spell_walls);
    fputs(",\"wall_heat_cells\":", stdout);
    print_cell_mask(view->wall_heat);
    fputs(",\"spell_cover_cells\":", stdout);
    print_cell_mask(view->spell_cover);
    fputs(",\"terrain_costs\":[", stdout);
    const char *separator = "";
    for (int y = 0; y < TD_BOARD_HEIGHT; ++y) {
        for (int x = 0; x < TD_BOARD_WIDTH; ++x) {
            if (!view->movement_cost[y][x]) continue;
            printf("%s[%d,%d,%u]", separator, x + 1, y + 1, (unsigned)view->movement_cost[y][x]);
            separator = ",";
        }
    }
    fputs("],\"spell_slots\":[", stdout);
    for (int i = 0; i < TD_SPELL_LEVELS; ++i) printf("%s%d", i ? "," : "", view->spell_slots[i]);
    fputs("]", stdout);
    if (view->character.character_class == TD_WARLOCK)
        printf(",\"spell_dc\":%d,\"spell_attack\":%d", view->spell_dc, view->spell_dc-8);
    fputs(",\"known_spells\":", stdout);
    print_json_string(view->known_spells);
    if (*view->familiar) {
        fputs(",\"familiar\":", stdout);
        print_json_string(view->familiar);
    }
    if (view->has_pocket) {
        printf(",\"respite\":{\"spent\":%s,\"remaining\":%d,\"limit\":%d,\"returnTo\":",
               view->pocket_spent ? "true" : "false", view->pocket_seconds, view->pocket_limit);
        print_json_string(view->pocket_origin);
        putchar('}');
    }
    if (view->has_wrath)
        printf(",\"vessel_carried\":%s,\"wrath_ready\":%s",
               view->vessel_carried ? "true" : "false", view->wrath_ready ? "true" : "false");
    if (view->illusion.expires) {
        const TdIllusionView *v = &view->illusion;
        printf(",\"illusion\":{\"kind\":\"%s\",\"x\":%d,\"y\":%d,\"seconds\":%d,\"dc\":%d,\"description\":",
               v->sound ? "sound" : "image", v->x, v->y, v->expires - view->seconds, v->dc);
        print_json_string(v->description);
        putchar('}');
    }
    if (view->invisible_seconds)
        printf(",\"invisible_seconds\":%d", view->invisible_seconds);
    if (view->temporary_hp)
        printf(",\"temporary_hp\":%d,\"temporary_seconds\":%d,\"melee_cold\":%d",
               view->temporary_hp, view->temporary_seconds, view->melee_cold);
    if (view->granted_spells[0]) {
        fputs(",\"free_casts\":{",stdout);
        for (int i=0;i<8 && view->granted_spells[i];++i)
            printf("%s\"%s\":%d", i?",":"", view->granted_spells[i], !(view->spent_grants & (1u<<i)));
        putchar('}');
    }
    fputs(",\"prepared_spells\":", stdout);
    print_json_string(view->prepared_spells);
    printf(",\"regeneration_until\":%d,\"petrified\":%s,\"caltrops_wound\":%s",
           view->regeneration_until, view->petrified ? "true" : "false", view->caltrops_wound ? "true" : "false");
    fputs(",\"size_effect\":", stdout);
    print_json_string(view->size_effect);
    fputs(",\"effect_target\":", stdout);
    if (view->effect_target.id[0]) {
        printf("{\"kind\":\"%s\",\"id\":", view->effect_target.kind == TD_NPC_ACTOR ? "npc" : "player");
        print_json_string(view->effect_target.id);
        printf(",\"expires\":%d}", view->effect_expires);
    } else {
        fputs("null", stdout);
    }
    fputs(",\"actors\":[", stdout);
    for (size_t i = 0; i < view->combatant_count; ++i) {
        const TdCombatantView *actor = &view->combatants[i];
        printf("%s{\"kind\":\"%s\",\"side\":\"%s\",\"id\":", i ? "," : "", actor->player ? "player" : "npc",
               actor->side == TD_SIDE_PARTY ? "party" : "hostile");
        print_json_string(actor->id);
        fputs(",\"name\":", stdout);
        print_json_string(actor->name);
        if (view->illusion.expires)
            printf(",\"perceives_illusion\":%s,\"knows_illusion\":%s",
                   actor->perceives_illusion ? "true" : "false", actor->knows_illusion ? "true" : "false");
        printf(",\"x\":%d,\"y\":%d,\"current\":%s,\"prone\":%s,\"paralyzed\":%s,\"frost_slowed\":%s,\"guiding_marked\":%s,"
               "\"shocked\":%s,\"reaction_available\":%s,\"action_spent\":%s,\"healing_blocked\":%s,"
               "\"acid_arrow_pending\":%s,\"frightened\":%s,\"restrained\":%s,\"petrified\":%s,"
               "\"caltrops_wound\":%s,\"movement_halted\":%s,"
               "\"regeneration_until\":%d,\"movement_feet\":%d,\"visible_to_player\":%s,\"size_effect\":",
               actor->x, actor->y, actor->current ? "true" : "false",
               actor->prone ? "true" : "false", actor->paralyzed ? "true" : "false",
               actor->frost_slowed ? "true" : "false", actor->guiding_marked ? "true" : "false",
               actor->shocked ? "true" : "false", actor->reaction_available ? "true" : "false",
               actor->action_spent ? "true" : "false", actor->healing_blocked ? "true" : "false",
               actor->acid_arrow_pending ? "true" : "false", actor->frightened ? "true" : "false",
               actor->restrained ? "true" : "false", actor->petrified ? "true" : "false",
               actor->caltrops_wound ? "true" : "false", actor->movement_halted ? "true" : "false",
               actor->regeneration_until, actor->movement_feet, actor->visible_to_player ? "true" : "false");
        print_json_string(actor->size_effect);
        printf(",\"seat\":%d,\"initiative\":%d", actor->seat, actor->initiative);
        if (actor->player && actor->current && view->resource_turns)
            printf(",\"bonus_available\":%s,\"disengaged\":%s,\"offhand_ready\":%s", actor->bonus_available ? "true" : "false",
                   actor->disengaged ? "true" : "false", view->offhand_ready ? "true" : "false");
        if (actor->form_slug) {
            fputs(",\"form\":{\"slug\":", stdout);
            print_json_string(actor->form_slug);
            fputs(",\"name\":", stdout);
            print_json_string(actor->form_name);
            printf(",\"hp\":%d,\"max_hp\":%d,\"armor_class\":%d,\"speed_feet\":%d,\"expires_at\":%d}",
                   actor->form_hp, actor->form_max_hp, actor->form_ac, actor->form_speed_feet, actor->form_expires);
        }
        if (actor->hidden_from_seats) printf(",\"hiddenFromSeats\":%u", actor->hidden_from_seats);
        if (actor->help_ally_seat >= 0)
            printf(",\"help\":{\"allySeat\":%d,\"targetSeat\":%d}", actor->help_ally_seat, actor->help_target_seat);
        if (actor->companion_until_round)
            printf(",\"companion_until_round\":%d", actor->companion_until_round);
        putchar('}');
    }
    fputs("],\"scene\":", stdout);
    if (!view->has_scene) {
        puts("null}");
        return;
    }
    printf("{\"lit\":%s,\"description\":", view->scene_lit ? "true" : "false");
    print_json_string(view->description);
    if (view->scene_id[0]) {
        fputs(",\"id\":", stdout);
        print_json_string(view->scene_id);
        printf(",\"revision\":%d,\"area\":", view->scene_revision);
        print_json_string(view->scene_area);
        fputs(",\"areas\":[", stdout);
        for (size_t i = 0; i < view->area_count; ++i) {
            const TdSceneAreaView *area = &view->areas[i];
            printf("%s{\"id\":", i ? "," : "");
            print_json_string(area->id);
            fputs(",\"name\":", stdout);
            print_json_string(area->name);
            printf(",\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d,\"reachable\":%s}",
                   area->x, area->y, area->width, area->height, area->reachable ? "true" : "false");
        }
        fputs("],\"entrances\":[", stdout);
        for (size_t i = 0; i < view->entrance_count; ++i) {
            const TdSceneEntranceView *entry = &view->entrances[i];
            printf("%s{\"destination\":", i ? "," : "");
            print_json_string(entry->destination);
            fputs(",\"area\":", stdout);
            print_json_string(entry->area);
            printf(",\"x\":%d,\"y\":%d}", entry->x, entry->y);
        }
        printf("],\"tactical\":%s", view->scene_tactical ? "true" : "false");
        if (view->scene_tactical) {
            fputs(",\"terrain\":[", stdout);
            for (int y = 0; y < TD_BOARD_HEIGHT; ++y) {
                char line[TD_BOARD_WIDTH + 1] = "";
                memcpy(line, view->terrain[y], TD_BOARD_WIDTH);
                if (y) putchar(',');
                print_json_string(line);
            }
            putchar(']');
        }
    }
    fputs(",\"objects\":[", stdout);
    for (size_t i = 0; i < view->prop_count; ++i) {
        const TdScenePropView *prop = &view->props[i];
        printf("%s{\"id\":", i ? "," : "");
        print_json_string(prop->id);
        fputs(",\"name\":", stdout);
        print_json_string(prop->name);
        printf(",\"realized\":%s,\"movable\":%s,\"moved\":%s,\"light\":%s,\"lit\":%s,"
               "\"wet\":%s,\"water_control\":%s,\"water_open\":%s,\"anchor\":%s",
               prop->realized ? "true" : "false", prop->movable ? "true" : "false", prop->moved ? "true" : "false",
               prop->is_light ? "true" : "false", prop->lit ? "true" : "false", prop->wet ? "true" : "false",
               prop->water_control ? "true" : "false", prop->water_open ? "true" : "false",
               prop->anchor ? "true" : "false");
        fputs(",\"area\":", stdout);
        print_json_string(prop->area);
        if (prop->max_hp)
            printf(",\"hp\":%d,\"max_hp\":%d,\"ac\":%d,\"broken\":%s",
                   prop->hp, prop->max_hp, prop->armor_class, prop->hp ? "false" : "true");
        if (prop->flammable)
            printf(",\"flammable\":true,\"burning\":%s", prop->burning ? "true" : "false");
        printf(",\"x\":%d,\"y\":%d,\"reachable\":%s}", prop->x, prop->y,
               prop->reachable ? "true" : "false");
    }
    puts("]}}");
}

static bool cast_from_arguments(int argc, char **argv, TdCastIntent *intent)
{
    *intent = (TdCastIntent){.id = argv[3], .caster_id = argv[4], .spell = argv[5], .variant = argv[6]};
    const char *id;
    if (!strcmp(argv[7], "self")) id = intent->caster_id;
    else if (!strncmp(argv[7], "npc:", 4)) {
        intent->target.kind = TD_NPC_ACTOR;
        id = argv[7] + 4;
    } else return false;
    if (strlen(id) >= sizeof intent->target.id) return false;
    strcpy(intent->target.id, id);
    if (argc == 8) return true;
    if (argc == 9 || strcmp(argv[8], "--dice")) return false;
    for (int i = 9; i < argc; ++i) {
        if (intent->face_count == TD_GAME_DICE_MAX
            || !number(argv[i], 1, 20, &intent->faces[intent->face_count])) return false;
        ++intent->face_count;
    }
    return true;
}

static void print_battlefield(const TdGameView *view)
{
    char map[TD_BOARD_HEIGHT][TD_BOARD_WIDTH];
    memcpy(map, view->terrain, sizeof map);
    bool any_cloud = false, any_difficult = false, any_hazard = false, any_light_obscurity = false;
    bool any_wall = false, any_heat = false;
    for (int y = 0; y < TD_BOARD_HEIGHT; ++y) {
        for (int x = 0; x < TD_BOARD_WIDTH; ++x) {
            if (view->spell_walls[y][x]) {
                map[y][x] = 'W';
                any_wall = true;
                continue;
            }
            if (view->wall_heat[y][x] && map[y][x] == '.') {
                map[y][x] = '!';
                any_heat = true;
            }
            if (view->obscured[y][x]) {
                if (map[y][x] == '.') map[y][x] = view->difficult[y][x] ? ':' : '%';
                any_cloud = true;
                any_difficult |= view->difficult[y][x];
            }
            if (view->lightly_obscured[y][x]) {
                if (map[y][x] == '.') map[y][x] = 'w';
                any_light_obscurity = true;
            }
            if (view->hazards[y][x]) {
                if (map[y][x] == '.') map[y][x] = '^';
                any_hazard = true;
            }
        }
    }
    if (view->scene_tactical) {
        for (size_t i = 0; i < view->entrance_count; ++i) {
            const TdSceneEntranceView *entry = &view->entrances[i];
            map[entry->y - 1][entry->x - 1] = '+';
        }
    } else {
        for (int i = 0; i < view->exit_count && i < 4; ++i) {
            int x, y;
            td_battle_gate((unsigned)i, &x, &y);
            map[y - 1][x - 1] = '+';
        }
    }
    char markers[TD_FIGHTERS_MAX];
    char next = '1';
    for (size_t i = 0; i < view->combatant_count; ++i) {
        const TdCombatantView *fighter = &view->combatants[i];
        markers[i] = fighter->player ? '@' : next++;
        if (fighter->player || fighter->visible_to_player)
            map[fighter->y - 1][fighter->x - 1] = markers[i];
    }
    printf("Round %d\n     ", view->round);
    for (int x = 1; x <= TD_BOARD_WIDTH; ++x) printf("%d ", x % 10);
    putchar('\n');
    for (int y = 0; y < TD_BOARD_HEIGHT; ++y) {
        printf("  %d  ", y + 1);
        for (int x = 0; x < TD_BOARD_WIDTH; ++x) printf("%c ", map[y][x]);
        putchar('\n');
    }
    if (view->scene_tactical) {
        for (size_t i = 0; i < view->entrance_count; ++i) {
            const TdSceneEntranceView *entry = &view->entrances[i];
            printf("Exit to %s (%d,%d)\n", entry->destination, entry->x, entry->y);
        }
    } else if (view->exit_count) {
        fputs("Exit squares in listed order", stdout);
        for (int i = 0; i < view->exit_count && i < 4; ++i) {
            int x, y;
            td_battle_gate((unsigned)i, &x, &y);
            printf(" (%d,%d)", x, y);
        }
        puts(view->exit_count > 4 ? " (repeats from the first square)" : "");
    }
    fputs("# wall   o cover   + exit", stdout);
    if (view->moonbeam) fputs("   * Moonbeam", stdout);
    if (view->gust_of_wind) fputs("   ~ Gust of Wind", stdout);
    if (any_cloud) fputs("   % heavy obscurity", stdout);
    if (any_difficult) fputs("   : obscured difficult terrain", stdout);
    if (any_hazard) fputs("   ^ ground hazard", stdout);
    if (any_light_obscurity) fputs("   w light obscurity", stdout);
    if (any_wall) fputs("   W spell wall", stdout);
    if (any_heat) fputs("   ! wall heat", stdout);
    putchar('\n');
    for (size_t i = 0; i < view->combatant_count; ++i) {
        const TdCombatantView *fighter = &view->combatants[i];
        if (!fighter->player && !fighter->visible_to_player) continue;
        printf("%c %c  ", fighter->current ? '>' : ' ', markers[i]);
        print_text(fighter->name);
        printf(" (%s) at %d,%d, initiative %d, %d ft left",
               fighter->id, fighter->x, fighter->y, fighter->initiative, fighter->movement_feet);
        if (fighter->form_slug)
            printf(" [%s form, %d/%d HP, AC %d]", fighter->form_name,
                   fighter->form_hp, fighter->form_max_hp, fighter->form_ac);
        if (fighter->companion_until_round) printf(" [companion until your round %d turn]", fighter->companion_until_round);
        if (fighter->size_effect) printf(" [%s]", fighter->size_effect);
        if (fighter->paralyzed) fputs(" [paralyzed]", stdout);
        if (fighter->prone) fputs(" [prone]", stdout);
        if (fighter->caltrops_wound) fputs(" [caltrops wound]", stdout);
        if (fighter->movement_halted) fputs(" [movement halted]", stdout);
        if (fighter->restrained) fputs(" [Restrained]", stdout);
        if (fighter->petrified) fputs(" [Petrified]", stdout);
        if (fighter->frost_slowed) fputs(" [Ray of Frost]", stdout);
        if (fighter->guiding_marked) fputs(" [Guiding Bolt]", stdout);
        if (fighter->shocked) fputs(" [Shocking Grasp]", stdout);
        if (fighter->healing_blocked) fputs(" [Chill Touch]", stdout);
        if (fighter->acid_arrow_pending) fputs(" [Acid Arrow]", stdout);
        if (fighter->frightened) fputs(" [Frightened]", stdout);
        if (fighter->regeneration_until) fputs(" [Regenerate]", stdout);
        if (fighter->action_spent) fputs(" [action spent]", stdout);
        if (!fighter->visible_to_player) fputs(" [out of sight]", stdout);
        putchar('\n');
    }
}

static void print_game_view(const TdGameView *view)
{
    print_text(view->location);
    printf("  Day %d, %02d:%02d:%02d\n", view->seconds / 86400 + 1,
           view->seconds / 3600 % 24, view->seconds / 60 % 60, view->seconds % 60);
    print_text(view->description);
    if (view->has_scene) {
        puts(view->scene_lit ? "\nThe scene is lit." : "\nThe scene is dark.");
        for (size_t i = 0; i < view->area_count; ++i) {
            const TdSceneAreaView *area = &view->areas[i];
            if (!strcmp(area->id, view->scene_area)) printf("You are in %s.\n", area->name);
            else if (area->reachable) printf("  Approach %s (%s)\n", area->id, area->name);
        }
        for (size_t i = 0; i < view->prop_count; ++i) {
            const TdScenePropView *prop = &view->props[i];
            printf("  %s  ", prop->id);
            print_text(prop->name);
            if (prop->area[0] && !prop->reachable) printf(" [in %s]", prop->area);
            if (prop->burning) fputs(" [burning]", stdout);
            else if (prop->is_light) fputs(prop->lit ? " [lit]" : " [unlit]", stdout);
            if (prop->wet) fputs(" [wet]", stdout);
            if (prop->moved) fputs(" [moved aside]", stdout);
            if (prop->max_hp && !prop->hp) fputs(" [broken]", stdout);
            else if (prop->hp < prop->max_hp) fputs(" [damaged]", stdout);
            if (prop->water_open) fputs(" [open]", stdout);
            putchar('\n');
        }
    }
    fputs("\nExits: ", stdout);
    print_text(view->exits);
    printf("\nHP %d/%d  AC %d  Purse ", view->hp, view->max_hp, view->armor_class);
    if (view->copper >= 1000) printf("%d pp, ", view->copper / 1000);
    printf("%d gp, %d sp, %d cp\n", view->copper / 100 % 10, view->copper / 10 % 10, view->copper % 10);
    printf("Hit Dice: %d/%d d%d\n", view->hit_dice, view->max_hit_dice, view->hit_die);
    if (view->petrified) puts("Petrified.");
    if (view->caltrops_wound && !view->in_combat) puts("Caltrops wound.");
    if (!view->hp) {
        if (view->death_failures == 3) puts("Dead.");
        else if (view->death_successes == 3) puts("Unconscious and stable.");
        else printf("Dying. Death saves: %d successes, %d failures.\n", view->death_successes, view->death_failures);
    }
    if (view->contract[0]) printf("Contract: %s\n", view->contract);
    printf("First-level slots: %d", view->first_slots);
    if (view->concentrating) printf("  Concentrating on %s.", view->concentration_name);
    putchar('\n');
    if (view->second_slots) printf("Second-level slots: %d\n", view->second_slots);
    if (view->third_slots) printf("Third-level slots: %d\n", view->third_slots);
    for (int i = 3; i < TD_SPELL_LEVELS; ++i) {
        if (view->spell_slots[i]) printf("Level %d slots: %d\n", i + 1, view->spell_slots[i]);
    }
    if (view->prepared_spells[0]) printf("Prepared spells: %s\n", view->prepared_spells);
    if (view->occupants[0]) {
        fputs("People here: ", stdout);
        print_text(view->occupants);
        putchar('\n');
    }
    if (view->in_combat) {
        fputs("Combat with ", stdout);
        print_text(view->opponent);
        bool allied_turn = false;
        for (size_t i = 0; i < view->combatant_count; ++i)
            allied_turn |= view->combatants[i].current && view->combatants[i].side == TD_SIDE_PARTY;
        puts(view->player_turn ? ": your turn." : allied_turn ? ": ally's turn." : ": opponent's turn.");
        print_battlefield(view);
    }
    if (*view->readied) printf("Readied %s.\n",view->readied);
    if (view->actions[0]) printf("Actions here: %s\n", view->actions);
}

static void print_inventory(void *context, const TdInventoryView *item)
{
    (void)context;
    printf("%d x ", item->quantity);
    print_text(item->name);
    if (item->unidentified) fputs(" [unidentified]", stdout);
    else if (item->worth_copper) printf(" [worth %d cp each]", item->worth_copper);
    if (item->equipped) fputs(" [equipped]", stdout);
    if (item->attuning) fputs(" [attuning at next rest]", stdout);
    if (item->attuned) fputs(" [attuned]", stdout);
    putchar('\n');
}

static void print_load_line(void *context, const char *name, int quantity, double each, double total)
{
    (void)context;
    printf("%d x ", quantity);
    print_text(name);
    if (each) printf("  %.2f lb\n", total);
    else puts("  unknown weight");
}

static bool print_load(TdCampaign *campaign, TdError *error)
{
    TdLoadView load;
    if (!td_game_load(campaign, &load, print_load_line, NULL, error)) return false;
    printf("Coins %.2f lb\n", load.coin_lb);
    printf("Carrying %.2f / %.2f lb.", load.carried_lb, load.capacity_lb);
    if (load.lift_lb == load.push_lb) printf(" Lift, push or drag up to %.2f lb.", load.lift_lb);
    else printf(" Lift up to %.2f lb. Push or drag up to %.2f lb.", load.lift_lb, load.push_lb);
    printf(" Speed %d ft.\n", load.speed_feet);
    if (load.unweighed_stacks) printf("Unknown weight for %d stack%s.\n",
                                     load.unweighed_stacks, load.unweighed_stacks == 1 ? "" : "s");
    if (load.over_capacity) puts("Over carrying capacity.");
    if (load.heavily_encumbered) puts("Heavily encumbered. Disadvantage on Strength, Dexterity and Constitution rolls.");
    else if (load.encumbered) puts("Encumbered.");
    return true;
}

static void print_npc(const TdNpcView *npc)
{
    print_text(npc->name);
    printf(" (%s) %s ", npc->id, npc->travelling ? "on the road from" : "in");
    print_text(npc->location);
    printf("\nHP %d/%d  AC %d  First-level slots %d  Third-level slots %d  Reaction %s\n",
           npc->hp, npc->max_hp, npc->armor_class, npc->first_slots, npc->third_slots,
           npc->reaction_available ? "ready" : "unavailable");
    if (npc->travel_member) printf("Travel order: %s\n", npc->following ? "follow" : "stay");
    printf("Goal: %s\nSide: %s\n", npc->goal, npc->side == TD_SIDE_PARTY ? "party" : "hostile");
    if (npc->petrified) puts("Petrified.");
    if (npc->caltrops_wound) puts("Caltrops wound.");
    if (npc->prepared_spells[0]) {
        printf("Prepared spells: %s\n", npc->prepared_spells);
        for (int i = 1; i < TD_SPELL_LEVELS; ++i) {
            if (i != 2) printf("Level %d slots: %d\n", i + 1, npc->spell_slots[i]);
        }
    }
}

static void print_witness(void *context, int seconds, const char *location, const char *name,
                          const char *report)
{
    (void)context;
    printf("Day %d %02d:%02d:%02d  ", seconds / 86400 + 1,
           seconds / 3600 % 24, seconds / 60 % 60, seconds % 60);
    print_text(location);
    fputs("  ", stdout);
    print_text(name);
    printf("  %s\n", report);
}

static void print_job(void *context, const TdJobView *job)
{
    (void)context;
    print_text(job->title);
    printf(" (%s) [%s]  %d cp from ", job->id, job->status, job->reward_copper);
    print_text(job->issuer);
    if (job->instructions) {
        fputs(". ", stdout);
        puts(job->instructions);
        return;
    }
    fputs(". Deliver to ", stdout);
    print_text(job->destination);
    if (!strcmp(job->status, "open")) {
        printf(". Accept before day %d at %02d:%02d:%02d", job->offer_until / 86400 + 1,
               job->offer_until / 3600 % 24, job->offer_until / 60 % 60, job->offer_until % 60);
    }
    puts(".");
}

static void print_shop_item(void *context, const TdShopItemView *item)
{
    char *previous = context;
    if (strcmp(previous, item->vendor_id)) {
        print_text(item->vendor);
        printf(" (%s), %s, %02d:00–%02d:00\n", item->vendor_id, item->open ? "open" : "closed",
               item->opens_hour, item->closes_hour);
        snprintf(previous, TD_MAX_ACTOR_ID + 1, "%s", item->vendor_id);
    }
    fputs("  ", stdout);
    print_text(item->item);
    printf(" (%s), %d cp, %d in stock", item->item_id, item->price_copper, item->stock);
    if (item->rounds_per_bundle) {
        printf(" (bundles of %d)", item->rounds_per_bundle);
        if (item->loose_rounds) printf(", %d loose", item->loose_rounds);
    }
    if (item->buys_for_copper) {
        printf(", buys for %d cp", item->buys_for_copper);
        if (item->rounds_per_bundle) printf(" per %d rounds", item->rounds_per_bundle);
    }
    putchar('\n');
}

static bool print_shops(TdCampaign *campaign, TdError *error)
{
    char vendor[TD_MAX_ACTOR_ID + 1] = "";
    if (!td_game_shops(campaign, print_shop_item, vendor, error)) return false;
    if (!vendor[0]) puts("There are no market stalls here.");
    return true;
}

static bool session_id(char id[23])
{
    unsigned char bytes[8];
    FILE *random = fopen("/dev/urandom", "rb");
    if (!random) return false;
    size_t got = fread(bytes, 1, sizeof bytes, random);
    fclose(random);
    if (got != sizeof bytes) return false;
    memcpy(id, "turn-", 5);
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < sizeof bytes; ++i) {
        id[5 + i * 2] = hex[bytes[i] >> 4];
        id[6 + i * 2] = hex[bytes[i] & 0xf];
    }
    id[21] = '\0';
    return true;
}

static bool automatic_turns(TdCampaign *campaign, const char *actor_id, TdError *error)
{
    for (int i = 0; i < TD_FIGHTERS_MAX; ++i) {
        TdGameView view;
        if (!td_game_view(campaign, &view, error)) return false;
        if (!view.in_combat || view.player_turn || view.reaction_pending || strcmp(view.actor_id, actor_id)) return true;
        char id[23];
        if (!session_id(id)) {
            snprintf(error->message, sizeof error->message, "Could not generate a command ID.");
            return false;
        }
        TdGameCommand request = {.id = id, .actor_id = actor_id, .action = "enemy-turn", .target = ""};
        TdGameResult result;
        if (!td_game_submit(campaign, &request, &result, error)) return false;
        print_game_result(NULL, id, &result);
    }
    snprintf(error->message, sizeof error->message, "NPC turns did not return control to the player.");
    return false;
}

static bool run_session(TdCampaign *campaign, const char *actor_id, bool manual, TdError *error)
{
    TdActor actor;
    if (!td_actor_get(campaign, actor_id, &actor, error)) return false;
    puts("DICE terminal. Type start for a new outing, look to see where you are, or help.");
    char input[TD_MAX_ACTOR_ID + TD_GAME_TARGET_MAX + 3];
    for (;;) {
        fputs("DICE> ", stdout);
        fflush(stdout);
        if (!fgets(input, sizeof input, stdin)) {
            putchar('\n');
            return !ferror(stdin);
        }
        size_t length = strlen(input);
        if (length == sizeof input - 1 && input[length - 1] != '\n') {
            int character;
            do { character = getchar(); } while (character != '\n' && character != EOF);
            fputs("Command too long.\n", stderr);
            continue;
        }
        while (length && strchr(" \t\r\n", input[length - 1])) input[--length] = '\0';
        char *action = input + strspn(input, " \t");
        if (!*action) continue;
        char *target = action + strcspn(action, " \t");
        if (*target) {
            *target++ = '\0';
            target += strspn(target, " \t");
        }
        if (!strcmp(action, "quit") && !target[0]) return true;
        if (!strcmp(action, "help") && !target[0]) {
            puts("start [caster | fighter SKILL SKILL [STYLE] [champion]], look, inventory, load, journal, accept, move PLACE, wait MINUTES, inspect, search, secure,\n"
                 "fight [NPC_ID,...], step X,Y, step-careful X,Y, stand, attack [NPC_ID], offhand NPC_ID, dual-attack NPC_ID, shoot [NPC_ID], shove NPC_ID, cast SPELL [NPC_ID|X,Y],\n"
                 "ready TRIGGER ACTION, release, pass-ready, disengage, break-free [CASTER_ID] [str|dex], withdraw [EXIT], end-turn, enemy-turn, enemy-stand,\n"
                 "enemy-break-free [CASTER_ID] [str|dex], enemy-melee, enemy-cast SPELL, end-concentration,\n"
                 "enemy-escape EXIT, call-companion NPC_ID ROUNDS, move-beam X,Y, aim-wind X,Y, spread-bearings X,Y, spread-caltrops X,Y,\n"
                 "death-save, recover, ask-witness NPC_ID, report, buy stew,\n"
                 "jobs, take-job ID, decline-job ID, deliver ID, load-cart, wait-until HH:MM,\n"
                 "shops, buy VENDOR_ID ITEM_ID [QUANTITY], sell VENDOR_ID ITEM_ID [QUANTITY], haggle VENDOR_ID [SKILL],\n"
                 "equip ITEM, equip-two ITEM, equip-off ITEM, unequip ITEM, attune ITEM, unattune ITEM, species SPECIES,\n"
                 "prepare-spell ID, unprepare-spell ID, drink [POTION],\n"
                 "lift|push|drag WEIGHT_LB, encumbrance on|off, action-surge, second-wind, short-rest [DICE], long-rest, quit");
            continue;
        }
        TdError problem = {0};
        bool ok;
        if (!strcmp(action, "look") && !target[0]) {
            TdGameView view;
            ok = td_game_view(campaign, &view, &problem);
            if (ok) print_game_view(&view);
        } else if (!strcmp(action, "inventory") && !target[0]) {
            ok = td_game_inventory_detail(campaign, print_inventory, NULL, &problem);
        } else if (!strcmp(action, "load") && !target[0]) {
            ok = print_load(campaign, &problem);
        } else if (!strcmp(action, "jobs") && !target[0]) {
            ok = td_game_jobs(campaign, print_job, NULL, &problem);
        } else if (!strcmp(action, "shops") && !target[0]) {
            ok = print_shops(campaign, &problem);
        } else if (!strcmp(action, "journal") && !target[0]) {
            ok = td_game_journal(campaign, print_game_result, NULL, &problem);
        } else {
            char id[23];
            if (!session_id(id)) {
                fputs("Could not generate a command ID.\n", stderr);
                return false;
            }
            TdGameCommand request = {.id = id, .actor_id = actor_id, .action = action, .target = target};
            TdGameResult result;
            ok = td_game_submit(campaign, &request, &result, &problem);
            if (ok) {
                print_game_result(NULL, id, &result);
                if (!manual) ok = automatic_turns(campaign, actor_id, &problem);
            }
        }
        if (!ok) fprintf(stderr, "%s\n", problem.message);
    }
}

static void print_catalog_count(void *context, const char *table, int64_t count)
{
    (void)context;
    printf("%-13s %" PRId64 "\n", table, count);
}

static void print_entry(void *context, const char *slug, const char *name,
                        const char *document, const char *data_json)
{
    (void)context;
    print_text(name);
    fputs(" (", stdout);
    print_text(slug);
    fputs("), source ", stdout);
    print_text(document);
    putchar('\n');
    print_text(data_json);
    putchar('\n');
}

static void print_spell(void *context, const TdSpell *spell)
{
    (void)context;
    print_text(spell->name);
    fputs(" (", stdout);
    print_text(spell->slug);
    printf("), level %d\n  Source: ", spell->level);
    print_text(spell->document);
    if (spell->document_license[0]) {
        fputs(" / ", stdout);
        print_text(spell->document_license);
    }
    fputs("\n  OGM mechanic reading: ", stdout);
    print_text(spell->reading_source[0] ? spell->reading_source : "not recorded");
    puts(spell->reading_checked ? " (checked)" : "");
    if (spell->unread_json[0] && strcmp(spell->unread_json, "[]")) {
        fputs("  Unread effects: ", stdout);
        print_text(spell->unread_json);
        putchar('\n');
    }
    if (spell->needs_json[0] && strcmp(spell->needs_json, "[]")) {
        fputs("  Additional rule needs: ", stdout);
        print_text(spell->needs_json);
        putchar('\n');
    }
    printf("  Native spell execution: %s\n", spell->native_support);
}

static int finish(bool ok, const TdError *error)
{
    if (!ok) fprintf(stderr, "dice: %s\n", error->message[0] ? error->message : "invalid arguments");
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}

static void print_dm(const char *json) { puts(json); }

int main(int argc, char **argv)
{
    TdError error = {0};
    if (argc == 1 || (argc == 2 && !strcmp(argv[1], "--help"))) {
        usage(stdout);
        return EXIT_SUCCESS;
    }
    const char *command = argv[1];
    if (!strcmp(command, "admin-edit") && argc >= 9
        && (!strcmp(argv[5],"soft") || !strcmp(argv[5],"hard")))
        return finish(td_admin_edit(argv[2],argv[3],argv[4],!strcmp(argv[5],"hard"),
                                    argc-6,argv+6,&error),&error);
    if (!strcmp(command, "dm")) {
        if ((argc==4 || argc==5) && !strcmp(argv[3],"pressure"))
            return finish(td_pressure_read(argv[2],argc==5 ? argv[4] : NULL,print_dm,&error),&error);
        if ((argc==4 || argc==5) && !strcmp(argv[3],"expedition"))
            return finish(td_expedition_read(argv[2],argc==5 ? argv[4] : NULL,print_dm,&error),&error);
        if (argc == 5 && (!strcmp(argv[3], "observe") || !strcmp(argv[3], "survey")))
            return finish(td_dm_observe(argv[2], argv[3], argv[4], NULL, NULL, print_dm, &error), &error);
        if (argc == 7 && (!strcmp(argv[3], "sight") || !strcmp(argv[3], "report") || !strcmp(argv[3], "relay")
                          || !strcmp(argv[3], "overhear")))
            return finish(td_dm_observe(argv[2], argv[3], argv[5], argv[4], argv[6], print_dm, &error), &error);
        if (argc == 6 && (!strcmp(argv[3], "expand") || !strcmp(argv[3], "remember") || !strcmp(argv[3], "import"))) {
            char document[32769];
            FILE *input = !strcmp(argv[5], "-") ? stdin : fopen(argv[5], "rb");
            if (!input) return finish(false, &error);
            size_t n = fread(document, 1, sizeof document, input);
            bool valid = n && n < sizeof document && !ferror(input) && !memchr(document, 0, n);
            if (input != stdin) fclose(input);
            if (!valid) return finish(false, &error);
            document[n] = 0;
            if (!strcmp(argv[3], "expand"))
                return finish(td_dm_expand(argv[2], argv[4], document, print_dm, &error), &error);
            return finish(td_dm_remember(argv[2], argv[4], document, !strcmp(argv[3], "import"),
                                         print_dm, &error), &error);
        }
        if ((argc == 4 || argc == 5) && (!strcmp(argv[3], "facts") || !strcmp(argv[3], "journal")))
            return finish(td_dm_history(argv[2], argc == 5 ? argv[4] : "player",
                                        !strcmp(argv[3], "journal"), print_dm, &error), &error);
        if (argc == 4 && !strcmp(argv[3], "checkpoint"))
            return finish(td_dm_read(argv[2], "checkpoint", NULL, print_dm, &error), &error);
        if (argc == 5 && !strcmp(argv[3], "receipt"))
            return finish(td_dm_receipt(argv[2], argv[4], print_dm, &error), &error);
        if (argc >= 7 && !strcmp(argv[3], "act")) {
            TdGameCommand game;
            TdCheck skill = {0};
            bool check = !strcmp(argv[6], "check");
            if (check) {
                if (argc < 9) return finish(false, &error);
                if (!check_from_arguments(argc - 1, argv + 1, 6, &skill)) return finish(false, &error);
            } else if (!game_from_arguments(argc - 1, argv + 1, &game)) return finish(false, &error);
            return finish(td_dm_act(argv[2], getenv("TREEDALE_PACK"), check ? NULL : &game,
                                    check ? &skill : NULL, print_dm, &error), &error);
        }
        bool look = argc >= 5 && !strcmp(argv[3], "look");
        int end = look ? 5 : 4;
        if (argc < end || (!look && strcmp(argv[3], "resume")) || (look && !strcmp(argv[4], "resume"))
            || (argc != end && (argc != end + 2 || strcmp(argv[end], "--continuity"))))
            return finish(false, &error);
        return finish(td_dm_read(argv[2], argv[end-1], argc == end ? NULL : argv[end+1],
                                 print_dm, &error), &error);
    }
    if (!strcmp(command, "init") && argc == 4) {
        bool ok = td_campaign_init(argv[2], argv[3], &error);
        if (ok) puts("Campaign ready.");
        return finish(ok, &error);
    }
    bool catalog_info = !strcmp(command, "catalog") && argc == 3;
    bool catalog_spell = !strcmp(command, "spell") && argc == 4;
    bool catalog_entry = !strcmp(command, "entry") && argc == 5;
    bool catalog_price = !strcmp(command, "price") && argc == 4;
    if (catalog_info || catalog_spell || catalog_entry || catalog_price) {
        TdCatalog *catalog = td_catalog_open(argv[2], &error);
        if (!catalog) return finish(false, &error);
        bool ok;
        if (catalog_info) {
            int revision;
            ok = td_catalog_info(catalog, &revision, print_catalog_count, NULL, &error);
            if (ok) printf("Pack revision %d\n", revision);
        } else if (catalog_spell) {
            ok = td_catalog_spell(catalog, argv[3], print_spell, NULL, &error);
        } else if (catalog_price) {
            int copper;
            bool magic;
            ok = td_catalog_price(catalog, argv[3], &copper, &magic, &error);
            if (ok && copper > 0) printf("List price %d cp (%s).\n", copper, magic ? "magic item" : "equipment");
            else if (ok) puts("No catalog list price.");
        } else {
            ok = td_catalog_entry(catalog, argv[3], argv[4], print_entry, NULL, &error);
        }
        td_catalog_close(catalog);
        return finish(ok, &error);
    }
    bool world = !strcmp(command, "world") && (argc == 3 || (argc == 4 && !strcmp(argv[3], "--gm")));
    bool build_actor = !strcmp(command, "actor-build") && argc == 5;
    bool add_actor = !strcmp(command, "actor-add") && argc >= 12;
    bool get_actor = !strcmp(command, "actor") && argc == 4;
    bool check = !strcmp(command, "check") && argc >= 7;
    bool history = !strcmp(command, "history") && argc == 3;
    bool look_json = !strcmp(command, "look-json");
    bool look = (!strcmp(command, "look") || look_json) && argc == 3;
    bool inventory = !strcmp(command, "inventory") && argc == 3;
    bool load = !strcmp(command, "load") && argc == 3;
    bool journal_json = !strcmp(command, "journal-json") && argc == 4;
    bool journal = (!strcmp(command, "journal") && (argc == 3 || argc == 4)) || journal_json;
    bool session = !strcmp(command, "session") && (argc == 4 || (argc == 5 && !strcmp(argv[4], "--manual")));
    bool play_json = !strcmp(command, "play-json");
    bool play = (!strcmp(command, "play") || play_json) && argc >= 6;
    bool cast_json = !strcmp(command, "cast-json") && argc >= 8;
    bool npc = !strcmp(command, "npc") && argc == 4;
    bool add_npc = !strcmp(command, "npc-add") && (argc == 7 || argc == 10);
    bool npc_goal = !strcmp(command, "npc-goal") && argc == 5;
    bool npc_side = !strcmp(command, "npc-side") && argc == 5;
    bool npc_defense = !strcmp(command, "npc-defense") && argc == 6;
    bool npc_schedule = !strcmp(command, "npc-schedule")
        && (argc == 6 || (argc == 7 && !strcmp(argv[6], "reinforce")));
    bool npc_support = !strcmp(command, "npc-support") && argc == 5;
    bool witnesses = !strcmp(command, "witnesses") && (argc == 3 || argc == 4);
    bool jobs = !strcmp(command, "jobs") && argc == 3;
    bool shops = !strcmp(command, "shops") && argc == 3;
    bool purse = !strcmp(command, "npc-purse") && argc == 5;
    bool consent = !strcmp(command, "npc-size-consent") && argc == 5;
    bool detail_scene = !strcmp(command, "scene-detail");
    bool scene_prepare = (!strcmp(command, "scene-prepare") || detail_scene) && argc == 4;
    bool scene_draft = !strcmp(command, "scene-draft") && argc == 4;
    bool offer = !strcmp(command, "offer-delivery") && argc == 10;
    bool terrain = !strcmp(command, "terrain") && argc == 7;
    if (!world && !build_actor && !add_actor && !get_actor && !check && !history && !look
        && !inventory && !load && !journal && !session && !play && !cast_json && !npc && !add_npc && !npc_goal && !npc_side && !npc_defense
        && !npc_schedule && !npc_support && !witnesses && !jobs && !shops && !purse && !consent && !offer && !terrain
        && !scene_prepare && !scene_draft) {
        usage(stderr);
        return EXIT_FAILURE;
    }
    TdCampaign *campaign = td_campaign_open(argv[2], &error);
    if (!campaign) return finish(false, &error);
    const char *pack = getenv("TREEDALE_PACK");
    if ((session || play || cast_json || load || check || look) && pack && pack[0] && !td_campaign_use_catalog(campaign, pack, &error)) {
        td_campaign_close(campaign);
        return finish(false, &error);
    }
    bool ok = false;
    if (world) {
        ok = td_world_list(campaign, argc == 4, print_world_record, NULL, &error);
    } else if (build_actor) {
        ok = td_actor_build_file(campaign, argv[3], argv[4], &error);
        if (ok) puts("Level 1 character ready.");
    } else if (add_actor) {
        TdActor actor = {0};
        ok = actor_from_arguments(argc, argv, &actor) && td_actor_add(campaign, &actor, &error);
        if (ok) print_actor(&actor);
    } else if (get_actor) {
        TdActor actor;
        ok = td_actor_effective(campaign, argv[3], &actor, &error);
        if (ok) print_actor(&actor);
    } else if (check) {
        TdCheck request = {0};
        TdCheckResult result;
        ok = check_from_arguments(argc, argv, 5, &request)
            && td_check_submit(campaign, &request, NULL, NULL, &result, &error);
        if (ok) print_check(NULL, &request, &result);
    } else if (history) {
        ok = td_check_history(campaign, print_check, NULL, &error);
    } else if (look) {
        TdGameView view;
        ok = td_game_view(campaign, &view, &error);
        if (ok) {
            if (look_json) print_json_view(&view);
            else print_game_view(&view);
        }
    } else if (inventory) {
        ok = td_game_inventory_detail(campaign, print_inventory, NULL, &error);
    } else if (load) {
        ok = print_load(campaign, &error);
    } else if (journal) {
        ok = argc == 4 ? td_game_journal_entry(campaign, argv[3], journal_json ? print_json_result : print_game_result,
                                               NULL, &error)
            : td_game_journal(campaign, print_game_result, NULL, &error);
    } else if (session) {
        ok = run_session(campaign, argv[3], argc == 5, &error);
    } else if (play) {
        TdGameCommand request;
        TdGameResult result;
        ok = game_from_arguments(argc, argv, &request)
            && td_game_submit(campaign, &request, &result, &error);
        if (ok) (play_json ? print_json_result : print_game_result)(NULL, request.id, &result);
        else if (play_json) print_json_error(&error);
    } else if (cast_json) {
        TdCastIntent intent;
        TdGameResult result;
        ok = cast_from_arguments(argc, argv, &intent) && td_game_cast(campaign, &intent, &result, &error);
        if (ok) print_json_result(NULL, intent.id, &result);
    } else if (npc) {
        TdNpcView view;
        ok = td_game_npc(campaign, argv[3], &view, &error);
        if (ok) print_npc(&view);
    } else if (add_npc) {
        int hp = -1, first = -1, third = -1;
        bool valid = argc == 7 || (number(argv[7], 0, 150, &hp)
                                  && number(argv[8], 0, 4, &first) && number(argv[9], 0, 3, &third));
        ok = valid && td_game_add_npc(campaign, argv[3], argv[4], argv[5], argv[6],
                                      hp, first, third, &error);
        if (ok) puts("NPC placed in the campaign.");
    } else if (npc_goal) {
        ok = td_game_npc_goal(campaign, argv[3], argv[4], &error);
        if (ok) puts("NPC goal updated.");
    } else if (npc_side) {
        TdCombatSide side = !strcmp(argv[4], "party") ? TD_SIDE_PARTY
            : !strcmp(argv[4], "hostile") ? TD_SIDE_HOSTILE : -1;
        ok = td_game_npc_side(campaign, argv[3], side, &error);
        if (ok) puts("NPC combat side updated.");
    } else if (npc_defense) {
        ok = td_game_npc_defense(campaign, argv[3], argv[4], argv[5], &error);
        if (ok) puts("NPC defense updated.");
    } else if (npc_schedule) {
        int delay;
        ok = number(argv[5], 0, INT32_MAX, &delay)
            && td_game_npc_schedule(campaign, argv[3], argv[4], delay, argc == 7, &error);
        if (ok) puts("NPC journey scheduled.");
    } else if (npc_support) {
        ok = td_game_npc_support(campaign, argv[3], argv[4], &error);
        if (ok) puts("NPC support assigned.");
    } else if (witnesses) {
        ok = td_game_witnesses(campaign, argc == 4 ? argv[3] : "", print_witness, NULL, &error);
    } else if (jobs) {
        ok = td_game_jobs(campaign, print_job, NULL, &error);
    } else if (shops) {
        ok = print_shops(campaign, &error);
    } else if (scene_prepare) {
        ok = detail_scene ? td_game_detail_prop_file(campaign, argv[3], &error)
                          : td_game_prepare_scene_file(campaign, argv[3], &error);
        if (ok) puts(detail_scene ? "Mentioned object detailed." : "Scene prepared.");
    } else if (scene_draft) {
        char document[TD_SCENE_DRAFT_MAX + 1];
        ok = td_game_scene_draft(campaign, argv[3], document, sizeof document, &error);
        if (ok) {
            fputs(document, stdout);
            if (document[strlen(document) - 1] != '\n') putchar('\n');
        }
    } else if (consent) {
        bool willing = !strcmp(argv[4], "yes");
        ok = (willing || !strcmp(argv[4], "no")) && td_game_npc_size_consent(campaign, argv[3], willing, &error);
        if (ok) puts("Spell consent updated.");
    } else if (purse) {
        int balance;
        ok = number(argv[4], 0, INT32_MAX, &balance)
            && td_game_npc_purse(campaign, argv[3], balance, &error);
        if (ok) puts("NPC purse updated.");
    } else if (offer) {
        int reward, window;
        ok = number(argv[8], 1, INT32_MAX, &reward) && number(argv[9], 1, INT32_MAX, &window)
            && td_game_offer_delivery(campaign, argv[3], argv[4], argv[5], argv[6], argv[7], reward, window, &error);
        if (ok) puts("Delivery offer posted and reward set aside.");
    } else if (terrain) {
        int x, y;
        ok = number(argv[4], 1, TD_BOARD_WIDTH, &x) && number(argv[5], 1, TD_BOARD_HEIGHT, &y)
            && td_game_terrain(campaign, argv[3], x, y, argv[6], &error);
        if (ok) puts("Battlefield terrain updated.");
    }
    td_campaign_close(campaign);
    return finish(ok, &error);
}
