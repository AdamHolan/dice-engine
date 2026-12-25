/* poison_spray.py — 14 commands. At caster level five, a failed save triggers two damage dice. */
#define SPRAY "@tmp@/d0/poison-spray.sqlite"
#define SAVE_RESULT "$.details.spell_save"
#define CANDIDATE SAVE_RESULT ".candidates[0]"
#define VICTIM SAVE_RESULT ".targets[0]"
#define NO_COST J_INTS("$.details.spell_slot_deltas", 0,0,0,0,0,0,0,0,0)
#define SAVE_OUTCOME(total, saved, damage) \
    J_TEXT(SAVE_RESULT ".ability", "con"), J_INT(SAVE_RESULT ".dc", 14), \
    J_INT(SAVE_RESULT ".total", total), J_BOOL(SAVE_RESULT ".saved", saved), J_INT(SAVE_RESULT ".damage", damage), \
    J_LENGTH(SAVE_RESULT ".targets", 1), J_TEXT(VICTIM ".target", "mage"), \
    J_INT(VICTIM ".total", total), J_BOOL(VICTIM ".saved", saved), J_INT(VICTIM ".damage", damage)

static const Step case_poison_spray[] = {
    MKDIR("@tmp@/d0"),
    MEMORY("0", "Campaign ready.\n", "", "init", SPRAY, "@repo@/fixtures/village.odm.workshop"),
    OBSERVE(Classic, ("actor-add", SPRAY, "worker", "Reed", "5", "14", "14", "18", "16", "12", "10", "perception"),
            HAS_TEXT("Reed (worker), level 5")),
    OBSERVE(Classic, ("play", SPRAY, "arrive", "worker", "start", "caster"), HAS_TEXT("Willowbank")),
    CLASSIC("0", "NPC placed in the campaign.\n", "", "npc-add", SPRAY, "mage", "Wizard", "Willowbank", "archmage", "99", "0", "0"),
    CLASSIC("0", "NPC goal updated.\n", "", "npc-goal", SPRAY, "mage", "hold"),
    OBSERVE(Classic, ("play-json", SPRAY, "fight", "worker", "fight", "mage", "--dice", "19", "1"),
            J_TEXT("$.details.action", "fight")),
    SQL(SPRAY, "BEGIN", ""),
    SQL(SPRAY, "UPDATE encounter_fighter SET x=6, y=4 WHERE npc_id='mage'", ""),
    SQL(SPRAY, "COMMIT", ""),
    OBSERVE(Classic, ("look-json", SPRAY), J_TOKEN("$.prepared_spells", "poison-spray"),
            ACTOR_INT("worker", "$.x", 3), ACTOR_INT("mage", "$.x", 6),
            J_INTS("$.spell_slots", 4,3,2,0,0,0,0,0,0), J_REMEMBER("$.spell_slots")),
    OBSERVE(Classic, ("spell", "@pack@", "poison-spray"), HAS_TEXT("failed Constitution save")),

    /* Reject fifteen feet without spending the turn. Ten feet is legal. */
    CLASSIC("1", "", "dice: Poison Spray needs a target within 10 feet and line of effect.\n",
            "play", SPRAY, "range", "worker", "cast", "poison-spray mage"),
    SQL(SPRAY, "BEGIN", ""),
    SQL(SPRAY, "UPDATE encounter_fighter SET x=5, y=4 WHERE npc_id='mage'", ""),
    SQL(SPRAY, "COMMIT", ""),
    OBSERVE(Classic, ("look-json", SPRAY), ACTOR_INT("mage", "$.x", 5), ACTOR_BOOL("mage", "$.visible_to_player", true),
            ACTOR_BOOL("worker", "$.current", true), ACTOR_BOOL("worker", "$.action_spent", false)),

    /* One selected candidate must agree with the per-target and aggregate result. */
    OBSERVE(Classic, ("play-json", SPRAY, "failed-save", "worker", "cast", "poison-spray mage", "--dice", "1", "12", "10"),
            J_TEXT(SAVE_RESULT ".spell", "poison-spray"), J_TEXT(SAVE_RESULT ".status", "resolved"),
            J_TEXT(SAVE_RESULT ".caster", "worker"), J_TEXT(SAVE_RESULT ".caster_kind", "player"),
            J_TEXT(SAVE_RESULT ".target", "mage"), J_TEXT(SAVE_RESULT ".target_kind", "npc"),
            J_TEXT(SAVE_RESULT ".damage_type", "poison"), J_INT(SAVE_RESULT ".cover", 0),
            J_LENGTH(SAVE_RESULT ".candidates", 1), J_TEXT(CANDIDATE ".target.id", "mage"),
            J_TEXT(CANDIDATE ".target.kind", "npc"), J_TEXT(CANDIDATE ".decision", "selected"),
            J_INT(CANDIDATE ".result_index", 0), J_TEXT(VICTIM ".target_kind", "npc"), J_INT(VICTIM ".cover", 0),
            SAVE_OUTCOME(2, false, 22), NO_COST,
            J_MEMBERS(SAVE_RESULT, 15), J_MEMBERS(CANDIDATE, 3), J_MEMBERS(CANDIDATE ".target", 2), J_MEMBERS(VICTIM, 6),
            J_LENGTH("$.rolls", 3), J_INT("$.rolls[0].sides", 20), J_INT("$.rolls[1].sides", 12), J_INT("$.rolls[2].sides", 12)),
    OBSERVE(Classic, ("play-json", SPRAY, "hold", "worker", "enemy-turn", ""), J_TEXT("$.details.action", "enemy-turn")),
    OBSERVE(Classic, ("play-json", SPRAY, "successful-save", "worker", "cast", "poison-spray mage", "--dice", "20"),
            SAVE_OUTCOME(21, true, 0), NO_COST, J_LENGTH("$.rolls", 1), J_INT("$.rolls[0].sides", 20)),
    OBSERVE(Classic, ("look-json", SPRAY), J_SAME("$.spell_slots")),
};
#undef SPRAY
#undef SAVE_RESULT
#undef CANDIDATE
#undef VICTIM
#undef NO_COST
#undef SAVE_OUTCOME
