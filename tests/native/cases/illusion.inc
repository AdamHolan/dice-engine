/* illusion.py — 152 commands. Each save starts with a fresh caster. */
#define SAVE(s) "@tmp@/d0/" #s ".sqlite"
#define PLAY(s, id, ...) \
    OBSERVE(Classic, ("play", SAVE(s), id, "worker", __VA_ARGS__), HAS_TEXT(id "  "))
#define REJECT(s, id, reason, ...) \
    CLASSIC("1", "", "dice: " reason "\n", "play", SAVE(s), id, "worker", __VA_ARGS__)
#define START(s, init, profile) \
    init("0", "Campaign ready.\n", "", "init", SAVE(s), "@repo@/fixtures/village.odm.workshop"), \
    OBSERVE(Classic, ("actor-add", SAVE(s), "worker", "Trial", "3", "8", "14", "14", "8", "12", "18", "deception"), \
            HAS_TEXT("Trial (worker), level 3")), \
    PLAY(s, "start", "start", profile)
#define TARGET(s, id) \
    CLASSIC("0", "NPC placed in the campaign.\n", "", "npc-add", SAVE(s), id, id, "Willowbank", "archmage", "99", "0", "0"), \
    CLASSIC("0", "NPC goal updated.\n", "", "npc-goal", SAVE(s), id, "hold")
#define FIGHT(s, ...) \
    OBSERVE(Classic, ("play-json", SAVE(s), "fight", "worker", "fight", __VA_ARGS__), \
            J_TEXT("$.details.action", "fight"), J_BOOL("$.replayed", false))
#define POSITION(s, id, x) \
    SQL(SAVE(s), "BEGIN", ""), \
    SQL(SAVE(s), "UPDATE encounter_fighter SET x=" #x ", y=4 WHERE npc_id='" id "'", ""), \
    SQL(SAVE(s), "COMMIT", "")
#define PAIR(s) \
    TARGET(s, "ash"), TARGET(s, "birch"), FIGHT(s, "ash,birch", "--dice", "19", "1", "1"), \
    POSITION(s, "ash", 8), POSITION(s, "birch", 9)
#define LOOK(s, ...) OBSERVE(Classic, ("look-json", SAVE(s)), J_TEXT("$.player", "worker"), __VA_ARGS__)
#define KNOWS(s, who, b) LOOK(s, ACTOR_BOOL(who, "$.knows_illusion", b))
#define PUBLIC_ONLY \
    J_ABSENT("$.illusion.dc"), J_FORBID("investigation"), J_FORBID("discerned"), J_FORBID("knows_illusion"), J_FORBID("illusionEvent")
#define RESUME(s, ...) OBSERVE(Classic, ("dm", SAVE(s), "resume"), PUBLIC_ONLY, __VA_ARGS__)
#define IMAGE "minor-illusion image 6,4 a wooden toll chest"
#define VOICE "a clerk's voice saying \"halt\""
#define SOUND "minor-illusion sound 6,4 " VOICE
#define PUBLIC_SOUND \
    J_TEXT("$.illusion.kind", "sound"), J_INT("$.illusion.x", 6), J_INT("$.illusion.y", 4), \
    J_INT("$.illusion.seconds", 60), J_TEXT("$.illusion.description", VOICE), J_MEMBERS("$.illusion", 5)

static const Step case_illusion[] = {
    MKDIR("@tmp@/d0"),
    START(prior, MEMORY, "dao-v5"),
    REJECT(prior, "deny", "This caster does not know minor-illusion.", "cast", IMAGE),

    START(local, CLASSIC, "dao-v6"),
    REJECT(local, "bad0", "Unknown playable spell 'minor-illusion'.", "cast", "minor-illusion"),
    REJECT(local, "bad1", "Choose one sound or object image.", "cast", "minor-illusion smell 4,4 roses"),
    REJECT(local, "bad2", "Use minor-illusion image|sound X,Y DESCRIPTION.", "cast", "minor-illusion image 4,4"),
    REJECT(local, "bad3", "Choose an open point within 30 feet and line of effect.", "cast", "minor-illusion image 10,4 chest"),
    REJECT(local, "bad4", "Choose an open point within 30 feet and line of effect.", "cast", "minor-illusion sound 0,4 boom"),
    REJECT(local, "bad5", "Supply a single-line description of 1 to 120 bytes.", "cast",
           "minor-illusion sound 4,4 " "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
           "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"),

    /* The same public effect survives a retry and a reopen without spending a slot. */
    OBSERVE_REPLAY(Classic, ("dm", SAVE(local), "act", "decoy", "worker", "cast", SOUND),
                   J_TEXT("$.id", "decoy"), PUBLIC_ONLY, PUBLIC_SOUND),
    RESUME(local, PUBLIC_SOUND),
    LOOK(local, J_INT("$.spell_slots[1]", 2)),
    PLAY(local, "replace", "cast", IMAGE),
    LOOK(local, J_TEXT("$.illusion.kind", "image")),
    PLAY(local, "dismiss", "dismiss-illusion"),
    RESUME(local, J_TEXT("$.self.name", "Trial"), J_ABSENT("$.illusion")),
    PLAY(local, "again", "cast", SOUND),
    PLAY(local, "expire", "wait", "1"),
    LOOK(local, J_ABSENT("$.illusion")),

    /* Hex forces Ash to keep the lower roll. Birch meets the DC independently. */
    START(observers, CLASSIC, "dao-v6"),
    PAIR(observers),
    PLAY(observers, "hex", "cast", "hex int ash"),
    PLAY(observers, "image", "cast", IMAGE),
    LOOK(observers, J_TEXT("$.concentration", "Hex")),
    LOOK(observers, J_INT("$.illusion.dc", 14)),
    OBSERVE(Classic, ("play-json", SAVE(observers), "try", "worker", "npc-investigate", "", "--dice", "19", "13"),
            J_INT("$.details.investigation.total", 13), J_INT("$.details.investigation.dc", 14),
            J_MEMBERS("$.details.investigation", 2), J_TEXT("$.details.illusionEvent", "inconclusive")),
    KNOWS(observers, "ash", false),
    OBSERVE(Classic, ("play-json", SAVE(observers), "other", "worker", "npc-investigate", "", "--dice", "14"),
            J_INT("$.details.investigation.total", 14), J_TEXT("$.details.illusionEvent", "discerned")),
    KNOWS(observers, "birch", true),
    KNOWS(observers, "ash", false),
    RESUME(observers, J_TEXT("$.illusion.kind", "image")),
    PLAY(observers, "sound", "cast", SOUND),
    KNOWS(observers, "birch", false),
    KNOWS(observers, "ash", false),
    REJECT(observers, "bad-touch", "Only an adjacent image can be touched.", "npc-touch-image"),
    OBSERVE(Classic, ("play-json", SAVE(observers), "check", "worker", "npc-investigate", "", "--dice", "20", "20"),
            J_INT("$.details.investigation.total", 20), J_TEXT("$.details.illusionEvent", "discerned")),
    KNOWS(observers, "ash", true),
    KNOWS(observers, "birch", false),

    /* Touch reveals the image to witnesses on this side of the wall. */
    START(witness, MEMORY, "dao-v6"),
    TARGET(witness, "ash"), TARGET(witness, "birch"), TARGET(witness, "cedar"),
    FIGHT(witness, "ash,birch,cedar", "--dice", "19", "1", "1", "1"),
    POSITION(witness, "ash", 8), POSITION(witness, "birch", 9),
    POSITION(witness, "cedar", 10), POSITION(witness, "cedar", 12),
    CLASSIC("0", "Battlefield terrain updated.\n", "", "terrain", SAVE(witness), "Willowbank", "11", "4", "wall"),
    PLAY(witness, "chest", "cast", "minor-illusion image 7,4 a silver chest"),
    LOOK(witness, ACTOR_BOOL("ash", "$.perceives_illusion", true)),
    LOOK(witness, ACTOR_BOOL("cedar", "$.perceives_illusion", false)),
    PLAY(witness, "reach", "npc-touch-image"),
    KNOWS(witness, "ash", true),
    KNOWS(witness, "birch", true),
    KNOWS(witness, "cedar", false),
    PLAY(witness, "pass", "enemy-turn"),
    REJECT(witness, "blocked", "There is no perceptible illusion here.", "npc-investigate"),

    /* Both walking and forced movement can cross a nonphysical image. */
    START(cross, MEMORY, "dao-v6"),
    PAIR(cross),
    PLAY(cross, "box", "cast", "minor-illusion image 5,4 a barrel"),
    PLAY(cross, "pass1", "enemy-turn"),
    PLAY(cross, "pass2", "enemy-turn"),
    PLAY(cross, "walk", "step", "5,4"),
    LOOK(cross, ACTOR_INT("worker", "$.x", 5)),
    KNOWS(cross, "ash", true),
    KNOWS(cross, "birch", true),
    PLAY(cross, "dismiss", "dismiss-illusion"),
    LOOK(cross, J_ABSENT("$.illusion")),

    START(forced, MEMORY, "dao-v6"),
    TARGET(forced, "ash"), FIGHT(forced, "ash", "--dice", "19", "1"),
    POSITION(forced, "ash", 8),
    PLAY(forced, "box", "cast", "minor-illusion image 9,4 a barrel"),
    PLAY(forced, "pass", "enemy-turn"),
    OBSERVE(Classic, ("play-json", SAVE(forced), "blast", "worker", "cast", "eldritch-blast push10 ash", "--dice", "19", "5"),
            J_TEXT("$.details.forced_moves[0].effect", "repelling-blast"),
            J_TEXT("$.details.forced_moves[0].target", "ash")),
    LOOK(forced, ACTOR_INT("ash", "$.x", 10)),
    KNOWS(forced, "ash", true),

    /* A countered replacement leaves the original image in place. */
    START(counter, MEMORY, "dao-v6"),
    PLAY(counter, "first", "cast", IMAGE),
    CLASSIC("0", "NPC placed in the campaign.\n", "", "npc-add", SAVE(counter), "mage", "Wizard", "Willowbank", "archmage", "99", "0", "1"),
    FIGHT(counter, "mage", "--dice", "19", "1"),
    OBSERVE(Classic, ("play-json", SAVE(counter), "countered", "worker", "cast", SOUND), J_BOOL("$.details.countered", true)),
    LOOK(counter, J_TEXT("$.illusion.kind", "image"), J_TEXT("$.illusion.description", "a wooden toll chest")),

    /* Fog blocks sight while sound still reaches Ash. */
    START(fog, MEMORY, "dao-v6"),
    CLASSIC("0", "NPC placed in the campaign.\n", "", "npc-add", SAVE(fog), "ash", "Wizard", "Willowbank", "archmage", "99", "1", "0"),
    FIGHT(fog, "ash", "--dice", "19", "1"),
    PLAY(fog, "chest", "cast", IMAGE),
    OBSERVE(Classic, ("play-json", SAVE(fog), "fog", "worker", "enemy-cast", "fog-cloud 6,4"),
            J_TEXT("$.details.cloud_events[0].spell", "fog-cloud"), J_TEXT("$.details.cloud_events[0].type", "created")),
    LOOK(fog, ACTOR_BOOL("ash", "$.perceives_illusion", false)),
    PLAY(fog, "voice", "cast", SOUND),
    LOOK(fog, ACTOR_BOOL("ash", "$.perceives_illusion", true)),

    /* Bad dice roll back knowledge and turn. A valid retry stays private. */
    START(secret, CLASSIC, "dao-v6"),
    PAIR(secret),
    PLAY(secret, "cast", "cast", IMAGE),
    REJECT(secret, "fail", "This action used 1 of the 2 supplied dice.", "npc-investigate", "--dice", "20", "1"),
    KNOWS(secret, "ash", false),
    LOOK(secret, ACTOR_BOOL("ash", "$.current", true)),
    OBSERVE_REPLAY(Classic, ("dm", SAVE(secret), "act", "inspect", "worker", "npc-investigate", "--dice", "20"),
                   PUBLIC_ONLY, J_TEXT("$.id", "inspect"), J_TEXT("$.action", "npc-investigate")),
    KNOWS(secret, "ash", true),
    KNOWS(secret, "birch", false),
    /* Keep the reference's four reads. Check all four markers on each one. */
    RESUME(secret, J_TEXT("$.illusion.kind", "image")),
    RESUME(secret, J_TEXT("$.illusion.kind", "image")),
    RESUME(secret, J_TEXT("$.illusion.kind", "image")),
    RESUME(secret, J_TEXT("$.illusion.kind", "image")),
    PLAY(secret, "pass", "enemy-turn"),
    PLAY(secret, "replace", "cast", IMAGE),
    KNOWS(secret, "ash", false),

    /* A v63 save retains Invisibility through migration. Casting breaks it. */
    START(upgrade, CLASSIC, "dao-v5"),
    PLAY(upgrade, "vanish", "cast", "invisibility"),
    SQL(SAVE(upgrade), "DROP TABLE illusion_discovery;", ""),
    SQL(SAVE(upgrade), "DROP TABLE minor_illusion;", ""),
    SQL(SAVE(upgrade), "PRAGMA user_version=63;", ""),
    PLAY(upgrade, "time", "wait", "1"),
    LOOK(upgrade, J_INT("$.invisible_seconds", 3540)),
    LOOK(upgrade, J_ABSENT("$.illusion")),
    SQL(SAVE(upgrade), "PRAGMA user_version", "int 82"),

    START(interaction, MEMORY, "dao-v6"),
    PLAY(interaction, "vanish", "cast", "invisibility"),
    PLAY(interaction, "appear", "cast", IMAGE),
    LOOK(interaction, J_NULL("$.concentration"), J_TEXT("$.illusion.kind", "image")),
    LOOK(interaction, J_INT("$.spell_slots[1]", 1)),
};
#undef SAVE
#undef PLAY
#undef REJECT
#undef START
#undef TARGET
#undef FIGHT
#undef POSITION
#undef PAIR
#undef LOOK
#undef KNOWS
#undef PUBLIC_ONLY
#undef RESUME
#undef IMAGE
#undef VOICE
#undef SOUND
#undef PUBLIC_SOUND
