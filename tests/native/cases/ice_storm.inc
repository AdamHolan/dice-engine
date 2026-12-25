/* ice_storm.py — 31 commands. The burst and the ground effect resolve independently. */
#define HAIL "@tmp@/d0/damage.sqlite"
#define EMPTY "@tmp@/d0/empty.sqlite"
#define START_CASTER(save, level) \
    MEMORY("0", "Campaign ready.\n", "", "init", save, "@repo@/fixtures/village.odm.workshop"), \
    OBSERVE(Classic, ("actor-add", save, "worker", "Reed", level, "14", "14", "18", "16", "12", "10", "perception"), \
            HAS_TEXT("Reed (worker), level " level)), \
    OBSERVE(Classic, ("play", save, "arrive", "worker", "start", "caster"), HAS_TEXT("Willowbank"))
#define POSITION(save, id, x, y) \
    SQL(save, "BEGIN", ""), \
    SQL(save, "UPDATE encounter_fighter SET x=" #x ", y=" #y " WHERE npc_id='" id "'", ""), \
    SQL(save, "COMMIT", "")
#define STORM ("play-json", HAIL, "storm", "worker", "cast", "ice-storm@5 9,4", "--dice", "1", "2", "4", "2", "2", "2", "3", "20")
#define AREA "$.details.area_cast"
#define MAGE AREA ".targets[0]"
#define EVENT "$.details.hazard_events[0]"
#define HAZARD(kind, level, x, y) \
    J_LENGTH("$.details.hazard_events", 1), J_TEXT(EVENT ".type", kind), J_TEXT(EVENT ".spell", "ice-storm"), \
    J_INT(EVENT ".slot_level", level), J_INT(EVENT ".x", x), J_INT(EVENT ".y", y)
#define AFTER_CAST J_INTS("$.spell_slots", 3,3,3,3,0,0,0,0,0), J_TEXT("$.concentration", "Shield of Faith")

static const Step case_ice_storm[] = {
    OBSERVE(Classic, ("spell", "@pack@", "ice-storm"), HAS_TEXT("mixed bludgeoning and cold")),
    MKDIR("@tmp@/d0"),
    START_CASTER(HAIL, "9"),
    CLASSIC("0", "NPC placed in the campaign.\n", "", "npc-add", HAIL, "mage", "Mage", "Willowbank", "archmage", "99", "0", "0"),
    OBSERVE(Classic, ("play-json", HAIL, "fight", "worker", "fight", "mage", "--dice", "19", "1"),
            J_TEXT("$.details.action", "fight")),
    POSITION(HAIL, "mage", 8, 4),
    CLASSIC("0", "NPC defense updated.\n", "", "npc-defense", HAIL, "mage", "cold", "resistance"),
    OBSERVE(Classic, ("play-json", HAIL, "ward", "worker", "cast", "shield-of-faith"),
            J_INTS("$.details.spell_slot_deltas", -1,0,0,0,0,0,0,0,0)),
    OBSERVE(Classic, ("play-json", HAIL, "pass", "worker", "end-turn", ""), J_TEXT("$.details.action", "end-turn")),
    OBSERVE(Classic, ("play-json", HAIL, "hold", "worker", "enemy-turn", "", "--dice", "1"),
            J_TEXT("$.details.action", "enemy-turn")),
    POSITION(HAIL, "mage", 8, 4),

    /* The invalid aim must leave the fifth-level slot and the action available. */
    OBSERVE(Classic, ("look-json", HAIL), J_TEXT("$.concentration", "Shield of Faith"),
            J_INTS("$.spell_slots", 3,3,3,3,1,0,0,0,0), J_REMEMBER("$.spell_slots")),
    CLASSIC("1", "", "dice: Ice Storm needs an open square in range and line of effect.\n",
            "play", HAIL, "bad-point", "worker", "cast", "ice-storm@5 16,4"),
    OBSERVE(Classic, ("look-json", HAIL), J_SAME("$.spell_slots"), ACTOR_BOOL("worker", "$.current", true),
            ACTOR_BOOL("worker", "$.action_spent", false), J_CELL("$.difficult_cells", 6, 4, false)),

    /* The save halves 7 and 9 separately. Only the remaining cold damage is resisted. */
    OBSERVE(Classic, STORM,
            J_BOOL("$.replayed", false), J_TEXT(AREA ".spell", "ice-storm"), J_INT(AREA ".slot_level", 5),
            J_TEXT(AREA ".save_ability", "dex"), J_INT(AREA ".dc", 15),
            J_LENGTH(AREA ".damage_parts", 2),
            J_TEXT(AREA ".damage_parts[0].damage_type", "bludgeoning"), J_INT(AREA ".damage_parts[0].pool", 7),
            J_TEXT(AREA ".damage_parts[1].damage_type", "cold"), J_INT(AREA ".damage_parts[1].pool", 9),
            J_MEMBERS(AREA ".damage_parts[0]", 2), J_MEMBERS(AREA ".damage_parts[1]", 2),
            J_LENGTH(AREA ".targets", 1), J_TEXT(MAGE ".id", "mage"), J_BOOL(MAGE ".saved", true),
            J_INT(MAGE ".damage", 5), J_LENGTH(MAGE ".damage_parts", 2),
            J_TEXT(MAGE ".damage_parts[0].damage_type", "bludgeoning"), J_INT(MAGE ".damage_parts[0].damage", 3),
            J_TEXT(MAGE ".damage_parts[1].damage_type", "cold"), J_INT(MAGE ".damage_parts[1].damage", 2),
            J_MEMBERS(MAGE ".damage_parts[0]", 2), J_MEMBERS(MAGE ".damage_parts[1]", 2),
            HAZARD("created", 5, 9, 4), J_INTS("$.details.spell_slot_deltas", 0,0,0,0,-1,0,0,0,0),
            J_REMEMBER("$.details")),
    OBSERVE(Classic, ("npc", HAIL, "mage"), HAS_TEXT("HP 94/99")),
    OBSERVE(Classic, ("look-json", HAIL), AFTER_CAST, J_CELL("$.difficult_cells", 6, 4, true)),
    OBSERVE(Classic, STORM, J_BOOL("$.replayed", true), J_SAME("$.details")),

    /* Replaying costs nothing. Hail still slows movement after the target leaves. */
    POSITION(HAIL, "mage", 15, 9),
    OBSERVE(Classic, ("play-json", HAIL, "hold-after-storm", "worker", "enemy-turn", ""),
            J_TEXT("$.details.action", "enemy-turn")),
    OBSERVE(Classic, ("look-json", HAIL), AFTER_CAST, J_CELL("$.difficult_cells", 6, 4, true)),
    OBSERVE(Classic, ("play-json", HAIL, "cross-hail", "worker", "step", "6,4"), J_TEXT("$.details.action", "step")),
    OBSERVE(Classic, ("look-json", HAIL), ACTOR_INT("worker", "$.x", 6), ACTOR_INT("worker", "$.y", 4),
            ACTOR_INT("worker", "$.movement_feet", 5), J_CELL("$.difficult_cells", 6, 4, true)),
    OBSERVE(Classic, ("play-json", HAIL, "end-hail-turn", "worker", "end-turn", ""), J_TEXT("$.details.action", "end-turn")),
    OBSERVE(Classic, ("play-json", HAIL, "hail-expires", "worker", "enemy-turn", ""), HAZARD("expired", 5, 9, 4)),
    OBSERVE(Classic, ("look-json", HAIL), J_CELL("$.difficult_cells", 6, 4, false), AFTER_CAST),

    /* Even an empty burst consumes a fourth-level slot and creates difficult ground. */
    START_CASTER(EMPTY, "7"),
    CLASSIC("0", "NPC placed in the campaign.\n", "", "npc-add", EMPTY, "guard", "Guard", "Willowbank", "guard"),
    OBSERVE(Classic, ("play-json", EMPTY, "fight", "worker", "fight", "guard", "--dice", "19", "1"),
            J_TEXT("$.details.action", "fight")),
    POSITION(EMPTY, "guard", 14, 9),
    OBSERVE(Classic, ("play-json", EMPTY, "hail", "worker", "cast", "ice-storm 8,2", "--dice", "1", "1", "1", "1", "1", "1"),
            J_LENGTH(AREA ".targets", 0), J_INTS("$.details.spell_slot_deltas", 0,0,0,-1,0,0,0,0,0),
            HAZARD("created", 4, 8, 2)),
    OBSERVE(Classic, ("look-json", EMPTY), J_CELL("$.difficult_cells", 8, 2, true), J_INTS("$.spell_slots", 4,3,3,0,0,0,0,0,0)),
};
#undef HAIL
#undef EMPTY
#undef START_CASTER
#undef POSITION
#undef STORM
#undef AREA
#undef MAGE
#undef EVENT
#undef HAZARD
#undef AFTER_CAST
