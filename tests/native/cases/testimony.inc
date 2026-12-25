/* Two E6 residents hear different versions. Only volunteered words can cross audiences. */
#define T_SAVE "@tmp@/testimony.sqlite"
#define T_ACT(id,target,face) "dm",T_SAVE,"act",id,"worker","social",target,"--dice",face
#define T_DENY(...) CLASSIC("1","","dice: DM action rejected. Check action, actor, request ID and current state.\n",__VA_ARGS__)
#define T_NOTE(id,doc) CALL("0","{\"id\":\"" id "\",\"action\":\"remember\",\"elapsed\":0}\n","", \
    "{\"facts\":[" doc "]}","","classic","@unset@","@engine@","dm",T_SAVE,"remember",id,"-")
#define T_BAD(doc) CALL("1","","dice: Continuity conflict. Review document, evidence, audience, previous revision and request ID.\n", \
    "{\"facts\":[" doc "]}","","classic","@unset@","@engine@","dm",T_SAVE,"remember","bad","-")
#define T_TOPIC "{\"key\":\"private-road\",\"kind\":\"knowledge\","
#define T_CLOSED "The bridge is closed."
#define T_OPEN "The bridge is open."
#define T_PRIVATE J_FORBID("private"),J_FORBID("guide"),J_FORBID("porter"),J_FORBID("source"),J_FORBID("topic")
#define SPEAKER(key,npc) "{\"key\":\"" key "\",\"kind\":\"speaker\",\"npc\":\"" npc "\",\"audience\":[\"player\"],\"value\":"
#define LABEL(text) "{\"label\":\"" text "\"}"
#define LINK(text,prior) "{\"label\":\"" text "\",\"identifies\":[\"" prior "\"]}"
#define REVISE(prior) ",\"replaces\":\"" prior "\"}"
#define T_VOICE(audience) "{\"key\":\"voice\",\"kind\":\"speaker\",\"npc\":\"guide\",\"audience\":[\"" audience "\"],\"value\":"
#define T_HEAR(id,who,exchange) "dm",T_SAVE,"overhear",id,who,exchange
#define T_MISS(id,who,exchange) CLASSIC("1","","dice: Observation unavailable. Check encounter, sight, speaker and request ID.\n", \
    T_HEAR(id,who,exchange))
static const Step case_testimony[] = {
    CLASSIC("0","Campaign ready.\n","","init",T_SAVE,"@repo@/fixtures/village.odm.workshop"),
    OBSERVE(Classic,("actor-add",T_SAVE,"worker","Trial","1","14","14","14","10","12","10","perception"),
        HAS_TEXT("Trial (worker), level 1")),
    OBSERVE(Classic,("play",T_SAVE,"arrival","worker","start"),HAS_TEXT("Willowbank")),
    CLASSIC("0","NPC placed in the campaign.\n","","npc-add",T_SAVE,"guide","Guide","Willowbank","guard"),
    CLASSIC("0","NPC placed in the campaign.\n","","npc-add",T_SAVE,"porter","Porter","Willowbank","guard"),
    OBSERVE(Classic,("dm",T_SAVE,"remember","profiles","@repo@/fixtures/green-residents.json"),
        J_TEXT("$.action","remember")),
    T_BAD(T_TOPIC "\"value\":null,\"statement\":\"x\",\"audience\":[\"npc:guide\"]}"),
    T_BAD(T_TOPIC "\"value\":\"x\",\"statement\":\"x\",\"audience\":[\"player\"]}"),
    T_BAD(T_TOPIC "\"value\":\"x\",\"statement\":\"x\",\"audience\":[\"gm\"]}"),
    T_BAD(T_TOPIC "\"value\":\"x\",\"statement\":\"  \",\"audience\":[\"npc:guide\"]}"),
    T_BAD(T_TOPIC "\"value\":\"x\",\"statement\":{},\"audience\":[\"npc:guide\"]}"),
    T_NOTE("private-old",T_TOPIC "\"value\":{\"source\":\"private rumor\"},\"summary\":\"private summary\","
        "\"statement\":\"" T_CLOSED "\",\"audience\":[\"npc:guide\"]},"
        "{\"key\":\"private-name\",\"kind\":\"knowledge\",\"value\":\"private name\",\"audience\":[\"gm\"]},"
        "{\"key\":\"heard-taken\",\"kind\":\"knowledge\",\"value\":\"private key\",\"audience\":[\"gm\"]}"),
    T_DENY(T_ACT("bad","guide road ask:","12")),
    T_DENY(T_ACT("bad","guide road favor:private-road","12")),
    T_DENY(T_ACT("taken","guide road ask:private-road","12")),
    SQL(T_SAVE,"SELECT count(*) FROM check_event","int 0"),
    /* Willing, but never told. A second willing speaker cannot disclose GM notes. */
    OBSERVE_REPLAY(Classic,(T_ACT("q0","porter crossing ask:private-road","20")),
        J_BOOL("$.success",true), J_TEXT("$.response","no-answer"), J_ABSENT("$.statement"), T_PRIVATE),
    OBSERVE(Classic,(T_ACT("q1","guide name ask:private-name","20")),
        J_BOOL("$.success",true), J_TEXT("$.response","no-answer"), J_ABSENT("$.statement"), T_PRIVATE),
    T_NOTE("private-new",T_TOPIC "\"replaces\":\"private-old\",\"value\":\"private inspection\","
        "\"statement\":\"" T_OPEN "\",\"audience\":[\"npc:porter\"]}"),
    OBSERVE(Classic,(T_ACT("q2","porter arrival ask:private-road","1")),
        J_BOOL("$.success",false),J_TEXT("$.response","refuses"),J_ABSENT("$.statement"),T_PRIVATE),
    CLASSIC("0","[]\n","","dm",T_SAVE,"facts","player"),
    /* A refusal stays spent. Retry the earlier unknown result after the porter learns. */
    T_DENY(T_ACT("repeat","porter arrival ask:private-road","20")),
    OBSERVE(Classic,(T_ACT("q0","porter crossing ask:private-road","20")),
        J_TEXT("$.response","no-answer"), J_ABSENT("$.statement")),
    /* A failed receipt must roll back the die, attitude and testimony together. */
    SQL(T_SAVE,"CREATE TRIGGER refuse_receipt BEFORE INSERT ON dm_receipt BEGIN SELECT raise(ABORT,'failed'); END",""),
    T_DENY(T_ACT("q3","guide arrival ask:private-road","12")),
    SQL(T_SAVE,"DROP TRIGGER refuse_receipt",""),
    SQL(T_SAVE,"SELECT count(*) FROM check_event WHERE id='q3'","int 0"),
    SQL(T_SAVE,"SELECT count(*) FROM dm_fact WHERE id='q3'","int 0"),
    OBSERVE_REPLAY(Classic,(T_ACT("q3","guide arrival ask:private-road","12")),
        J_TEXT("$.response","answers"), J_TEXT("$.statement",T_CLOSED), J_FORBID(T_OPEN), T_PRIVATE),
    OBSERVE(Classic,("dm",T_SAVE,"resume"), J_TEXT("$.surroundings.knowledge.heard-q3.heard",T_CLOSED),
        J_FORBID(T_OPEN),T_PRIVATE),
    SQL(T_SAVE,"SELECT count(*) FROM dm_fact WHERE kind='social' AND id='q3' AND "
        "fact->>'$.evidence.source'='private-old' AND fact->>'$.evidence.topic'='private-road'","int 1"),
    OBSERVE(Classic,(T_ACT("q4","porter departure ask:private-road","20")),
        J_TEXT("$.statement",T_OPEN),T_PRIVATE),
    T_NOTE("private-fix",T_TOPIC "\"replaces\":\"private-new\",\"value\":\"private letter\","
        "\"statement\":\"They reopened it at dawn.\",\"audience\":[\"npc:guide\"]}"),
    T_DENY(T_ACT("q3","guide arrival ask:private-name","12")),
    T_DENY(T_ACT("q3","guide arrival ask","12")),
    OBSERVE(Classic,(T_ACT("q3","guide arrival ask:private-road","12")),
        J_TEXT("$.statement",T_CLOSED),J_FORBID("dawn"),T_PRIVATE),
    OBSERVE(Classic,("dm",T_SAVE,"receipt","q3"), J_TEXT("$.statement",T_CLOSED),T_PRIVATE),
    CLASSIC("0","[{\"key\":\"heard-q3\",\"value\":{\"heard\":\"" T_CLOSED "\"},\"seconds\":63600},"
        "{\"key\":\"heard-q4\",\"value\":{\"heard\":\"" T_OPEN "\"},\"seconds\":63600}]\n","","dm",T_SAVE,"facts","player"),
    OBSERVE(Classic,(T_ACT("q5","guide departure ask:private-road","20")),
        J_TEXT("$.statement","They reopened it at dawn."),T_PRIVATE),
    /* A newer unshared or retired belief must suppress earlier statements. */
    T_NOTE("private-quiet",T_TOPIC "\"replaces\":\"private-fix\",\"value\":\"private only\",\"audience\":[\"npc:guide\"]}"),
    T_NOTE("private-retire",T_TOPIC "\"replaces\":\"private-quiet\",\"value\":null,\"audience\":[\"npc:porter\"]}"),
    OBSERVE(Classic,(T_ACT("q6","guide dusk ask:private-road","20")),
        J_TEXT("$.response","no-answer"),J_ABSENT("$.statement"),T_PRIVATE),
    OBSERVE(Classic,(T_ACT("q7","porter dusk ask:private-road","20")),
        J_TEXT("$.response","no-answer"),J_ABSENT("$.statement"),T_PRIVATE),
    OBSERVE(Classic,("dm",T_SAVE,"resume"),J_MEMBERS("$.surroundings.knowledge",3),
        J_TEXT("$.surroundings.knowledge.heard-q3.heard",T_CLOSED),
        J_TEXT("$.surroundings.knowledge.heard-q4.heard",T_OPEN),
        J_TEXT("$.surroundings.knowledge.heard-q5.heard","They reopened it at dawn."),T_PRIVATE),
    SQL(T_SAVE,"SELECT count(*) FROM dm_fact WHERE kind='testimony'","int 3"),
    SQL(T_SAVE,"SELECT count(*) FROM check_event","int 8"),
    /* Visit-scoped knowledge expires on departure. Never revive the older claim. */
    T_NOTE("private-yard","{\"key\":\"private-cart\",\"kind\":\"knowledge\",\"value\":\"private wagon\","
        "\"statement\":\"An old wagon.\",\"audience\":[\"npc:guide\"]}"),
    T_NOTE("private-sight","{\"key\":\"private-cart\",\"kind\":\"knowledge\",\"value\":\"private detail\","
        "\"statement\":\"The sign says \\\"East\\\".\",\"visit\":true,\"replaces\":\"private-yard\","
        "\"audience\":[\"npc:guide\"]}"),
    OBSERVE(Classic,(T_ACT("q8","guide sign ask:private-cart","20")),
        J_TEXT("$.statement","The sign says \"East\"."),T_PRIVATE),
    OBSERVE(Classic,("play",T_SAVE,"out","worker","move","South Road"),HAS_TEXT("South Road")),
    OBSERVE(Classic,("play",T_SAVE,"back","worker","move","Willowbank"),HAS_TEXT("Willowbank")),
    OBSERVE(Classic,(T_ACT("q9","guide revisit ask:private-cart","20")),
        J_TEXT("$.response","no-answer"), J_ABSENT("$.statement"), T_PRIVATE),
    OBSERVE(Classic,("dm",T_SAVE,"resume"),J_MEMBERS("$.surroundings.knowledge",4),
        J_TEXT("$.surroundings.knowledge.heard-q8.heard","The sign says \"East\"."),J_FORBID("old wagon"),T_PRIVATE),

    /* The public label is known independently of the speaker's belief.
       The earlier anonymous testimony must not acquire a name on replay. */
    T_BAD(SPEAKER("w1","missing") LABEL("A stranger") "}"),
    T_BAD(SPEAKER("w1","guide") LABEL("   ") "}"),
    T_BAD(SPEAKER("w1","guide") "{\"label\":\"Red\",\"npc\":\"guide\"}}"),
    T_BAD(SPEAKER("w1","guide") LABEL("Red") "}," SPEAKER("w2","guide") LABEL("Blue") "}"),
    T_BAD("{\"key\":\"w1\",\"kind\":\"speaker\",\"npc\":\"guide\",\"audience\":[\"gm\"],"
          "\"value\":{\"label\":\"Hidden\"}}"),
    T_BAD(SPEAKER("w1","guide") LINK("Red","heard-q4") "}"),
    T_BAD(SPEAKER("w1","guide") LINK("Red","heard-q1") "}"),
    T_BAD(SPEAKER("w1","guide") "{\"label\":\"Red\",\"identifies\":[\"heard-q3\",\"heard-q3\"]}}"),
    T_NOTE("private-observed",SPEAKER("w1","guide") LABEL("The red scarf") "},"
          SPEAKER("w2","porter") LABEL("The boatman") "}"),
    T_NOTE("private-west","{\"key\":\"private-ferry\",\"kind\":\"knowledge\",\"value\":\"private departure\","
          "\"statement\":\"West bank.\",\"audience\":[\"npc:guide\"]}"),
    T_NOTE("private-east","{\"key\":\"private-ferry\",\"kind\":\"knowledge\",\"value\":\"private arrival\","
          "\"statement\":\"East bank.\",\"audience\":[\"npc:porter\"],\"replaces\":\"private-west\"}"),
    OBSERVE(Classic,(T_ACT("q3","guide arrival ask:private-road","12")),
        J_TEXT("$.statement",T_CLOSED), J_ABSENT("$.speaker"), T_PRIVATE),
    OBSERVE(Classic,(T_ACT("s0","guide missing ask:private-name","20")),
        J_TEXT("$.response","no-answer"), J_ABSENT("$.speaker"),T_PRIVATE),
    OBSERVE(Classic,(T_ACT("s1","guide ferry ask:private-ferry","1")),
        J_BOOL("$.success",false), J_ABSENT("$.speaker"),J_ABSENT("$.statement"),T_PRIVATE),
    OBSERVE_REPLAY(Classic,(T_ACT("s2","guide crossing2 ask:private-ferry","20")),
        J_TEXT("$.statement","West bank."),J_TEXT("$.speaker","The red scarf"),T_PRIVATE),
    OBSERVE(Classic,(T_ACT("s3","porter crossing2 ask:private-ferry","20")),
        J_TEXT("$.statement","East bank."),J_TEXT("$.speaker","The boatman"),T_PRIVATE),
    SQL(T_SAVE,"SELECT count(*) FROM dm_fact WHERE id='s2' AND kind='social' AND "
        "fact->>'$.evidence.speakerFact'='private-observed'","int 1"),
    OBSERVE(Classic,("dm",T_SAVE,"resume"), J_TEXT("$.surroundings.knowledge.heard-s2.speaker","The red scarf"),
        J_TEXT("$.surroundings.knowledge.heard-s3.speaker","The boatman"),
        J_ABSENT("$.surroundings.knowledge.heard-q3.speaker"), J_ABSENT("$.surroundings.knowledge.w1.identifies"), T_PRIVATE),

    /* A public cue cannot be rebound to a different person or another's testimony. */
    T_BAD(SPEAKER("w1","porter") LABEL("Roe") REVISE("private-observed")),
    T_BAD(SPEAKER("w1","guide") LINK("Roe","heard-s3") REVISE("private-observed")),
    T_BAD(SPEAKER("w1","guide") LINK("Roe","heard-s1") REVISE("private-observed")),
    T_NOTE("private-intro",SPEAKER("w1","guide") LINK("Roe","heard-q3") REVISE("private-observed")),
    T_NOTE("private-intro",SPEAKER("w1","guide") LINK("Roe","heard-q3") REVISE("private-observed")),
    OBSERVE(Classic,("dm",T_SAVE,"checkpoint"),
        J_TEXT("$.surroundings.knowledge.w1.label","Roe"),
        J_TEXT("$.surroundings.knowledge.w1.identifies[0]","heard-q3"),
        J_LENGTH("$.surroundings.knowledge.w1.identifies",1),
        J_ABSENT("$.surroundings.knowledge.heard-q3.speaker"),
        J_TEXT("$.surroundings.knowledge.heard-s2.speaker","The red scarf"),T_PRIVATE),
    OBSERVE(Classic,("dm",T_SAVE,"receipt","q3"),J_ABSENT("$.speaker"),J_FORBID("Roe"),T_PRIVATE),
    OBSERVE(Classic,(T_ACT("s2","guide crossing2 ask:private-ferry","20")),
        J_TEXT("$.speaker","The red scarf"), J_FORBID("Roe"),T_PRIVATE),
    OBSERVE(Classic,(T_ACT("s4","guide sunset ask:private-ferry","20")),
        J_TEXT("$.speaker","Roe"),J_TEXT("$.statement","West bank."),T_PRIVATE),
    T_NOTE("private-mask",SPEAKER("w3","guide") LABEL("A mask") ",\"visit\":true}"),
    OBSERVE(Classic,(T_ACT("s5","guide night ask:private-ferry","20")),
        J_TEXT("$.speaker","A mask"), J_FORBID("Roe"),T_PRIVATE),
    OBSERVE(Classic,("play",T_SAVE,"leave2","worker","move","South Road"),HAS_TEXT("South Road")),
    OBSERVE(Classic,("play",T_SAVE,"return2","worker","move","Willowbank"),HAS_TEXT("Willowbank")),
    OBSERVE(Classic,(T_ACT("s6","guide dawn ask:private-ferry","20")),
        J_TEXT("$.statement","West bank."),J_ABSENT("$.speaker"),J_FORBID("Roe"),T_PRIVATE),
    T_NOTE("private-retired",SPEAKER("w2","porter") "null" REVISE("private-observed")),
    OBSERVE(Classic,(T_ACT("s7","porter dawn ask:private-ferry","20")),
        J_TEXT("$.statement","East bank."),J_ABSENT("$.speaker"),T_PRIVATE),
    OBSERVE(Classic,("dm",T_SAVE,"resume"), J_ABSENT("$.surroundings.knowledge.w2"),
        J_ABSENT("$.surroundings.knowledge.w3"), J_TEXT("$.surroundings.knowledge.heard-s3.speaker","The boatman"),
        J_TEXT("$.surroundings.knowledge.heard-s5.speaker","A mask"),
        J_ABSENT("$.surroundings.knowledge.heard-s6.speaker"), T_PRIVATE),

    /* A listener recognizes the guide differently from the player. A second
       local resident has the same opportunity to answer but heard nothing. */
    CLASSIC("0","NPC placed in the campaign.\n","","npc-add",T_SAVE,"baker","Baker","Willowbank","guard"),
    CLASSIC("0","NPC placed in the campaign.\n","","npc-add",T_SAVE,"absent","Away","South Road","guard"),
    T_NOTE("private-baker","{\"key\":\"baker-profile\",\"kind\":\"temperament\",\"audience\":[\"gm\"],"
        "\"value\":{\"npc\":\"baker\",\"patience\":8,\"sociability\":15,\"risk\":2,\"precision\":8,\"attitude\":0}}"),
    T_BAD(T_VOICE("npc:missing") LABEL("The pilot") "}"),
    T_BAD(T_VOICE("npc:guide") LABEL("The pilot") "}"),
    T_BAD(T_VOICE("npc:porter") LINK("The pilot","heard-s2") "}"),
    T_NOTE("private-voices",T_VOICE("npc:porter") LABEL("The pilot") "},"
        SPEAKER("w4","guide") LABEL("The traveler") "},"
        SPEAKER("w5","porter") LABEL("Sam") "}"),
    T_BAD(T_VOICE("npc:baker") LABEL("Other") REVISE("private-voices")),
    T_BAD(SPEAKER("voice","guide") LABEL("Other") REVISE("private-voices")),
    T_NOTE("private-tide","{\"key\":\"tide\",\"kind\":\"knowledge\",\"audience\":[\"npc:guide\"],"
        "\"value\":{\"speaker\":\"private informant\"},\"statement\":\"Low at noon.\"}"),
    OBSERVE(Classic,(T_ACT("h0","guide help ask","20")),J_TEXT("$.response","answers"),J_ABSENT("$.statement")),
    T_MISS("failed","npc:porter","h0"),
    OBSERVE(Classic,(T_ACT("h1","guide now ask:tide","1")),J_BOOL("$.success",false)),
    T_MISS("failed","npc:porter","h1"),
    OBSERVE(Classic,(T_ACT("h2","guide sunrise ask:tide","20")),J_TEXT("$.statement","Low at noon."),
        J_TEXT("$.speaker","The traveler"),J_ABSENT("$.reported"),J_ABSENT("$.reportedSpeaker"),T_PRIVATE),
    T_MISS("failed","npc:guide","h2"),
    T_MISS("failed","player","h2"),
    T_MISS("failed","npc:missing","h2"),
    T_MISS("failed","npc:absent","h2"),
    T_MISS("failed","npc:porter","heard-h2"),
    T_MISS("failed","npc:porter","s7"),
    T_MISS("tide","npc:porter","h2"),
    SQL(T_SAVE,"CREATE TRIGGER block_ear BEFORE INSERT ON dm_receipt BEGIN SELECT raise(ABORT,'failed'); END",""),
    T_MISS("ear","npc:porter","h2"),
    SQL(T_SAVE,"DROP TRIGGER block_ear",""),
    SQL(T_SAVE,"SELECT count(*) FROM dm_fact WHERE id='ear'","int 0"),
    OBSERVE_REPLAY(Classic,(T_HEAR("ear","npc:porter","h2")),J_TEXT("$.action","overhear"),J_INT("$.elapsed",0),T_PRIVATE),
    T_MISS("again","npc:porter","h2"),
    T_MISS("ear","npc:baker","h2"),
    T_MISS("ear","npc:porter","s7"),
    SQL(T_SAVE,"SELECT count(*) FROM dm_fact WHERE key='tide' AND id='ear' AND fact->>'$.replaces'='private-tide'"
        " AND fact->>'$.evidence.selection'='h2' AND fact->>'$.evidence.speakerFact'='private-voices'","int 1"),
    OBSERVE(Classic,("dm",T_SAVE,"journal","npc:porter"),HAS_TEXT("heard-h2"),
        HAS_TEXT("\"heard\":\"Low at noon.\",\"speaker\":\"The pilot\"")),
    CLASSIC("0","[]\n","","dm",T_SAVE,"facts","npc:baker"),
    OBSERVE(Classic,("dm",T_SAVE,"resume"),J_FORBID("The pilot"),J_FORBID("overhear"),T_PRIVATE),
    /* The original speaker changes their mind. The listener learns a new
       name but recalls the old description when quoting that earlier voice. */
    T_NOTE("private-update","{\"key\":\"tide\",\"kind\":\"knowledge\",\"audience\":[\"npc:guide\"],"
        "\"value\":\"private correction\",\"statement\":\"High at noon.\",\"replaces\":\"ear\"},"
        T_VOICE("npc:porter") LABEL("New name") REVISE("private-voices")),
    T_MISS("late","npc:baker","h2"),
    OBSERVE(Classic,(T_ACT("h3","guide chart ask:tide","20")),J_TEXT("$.statement","High at noon."),T_PRIVATE),
    OBSERVE(Classic,(T_ACT("h4","baker chart ask:tide","20")),J_BOOL("$.success",true),
        J_TEXT("$.response","no-answer"),J_ABSENT("$.reported"),J_ABSENT("$.statement"),T_PRIVATE),
    T_MISS("failed","npc:porter","h4"),
    OBSERVE(Classic,(T_ACT("h5","porter chart ask:tide","1")),J_BOOL("$.success",false),
        J_ABSENT("$.statement"),J_ABSENT("$.reported"),J_ABSENT("$.reportedSpeaker"),T_PRIVATE),
    OBSERVE_REPLAY(Classic,(T_ACT("h6","porter pier ask:tide","20")),J_TEXT("$.statement","Low at noon."),
        J_TEXT("$.speaker","Sam"),J_BOOL("$.reported",true),J_TEXT("$.reportedSpeaker","The pilot"),
        J_FORBID("New name"),J_FORBID("High"),T_PRIVATE),
    OBSERVE(Classic,("dm",T_SAVE,"resume"),J_TEXT("$.surroundings.knowledge.heard-h6.speaker","Sam"),
        J_TEXT("$.surroundings.knowledge.heard-h6.reportedSpeaker","The pilot"),
        J_BOOL("$.surroundings.knowledge.heard-h6.reported",true),J_FORBID("New name"),T_PRIVATE),
    T_BAD(SPEAKER("w4","guide") LINK("Alias","heard-h6") REVISE("private-voices")),
    /* A new encounter with the corrected statement, this time with no
       recognized source. The player's own label must not fill that gap. */
    T_NOTE("private-fog",T_VOICE("npc:porter") "null" REVISE("private-update")),
    OBSERVE(Classic,(T_ACT("h7","guide harbor ask:tide","20")),J_TEXT("$.speaker","The traveler")),
    OBSERVE(Classic,(T_HEAR("ear2","npc:porter","h7")),J_TEXT("$.action","overhear")),
    OBSERVE(Classic,(T_ACT("h8","porter harbor ask:tide","20")),J_TEXT("$.statement","High at noon."),
        J_BOOL("$.reported",true),J_ABSENT("$.reportedSpeaker"),J_TEXT("$.speaker","Sam"),J_FORBID("The traveler"),T_PRIVATE),
    OBSERVE(Classic,(T_HEAR("ear","npc:porter","h2")),J_TEXT("$.action","overhear")),
    OBSERVE(Classic,(T_ACT("h6","porter pier ask:tide","20")),J_TEXT("$.statement","Low at noon."),
        J_TEXT("$.reportedSpeaker","The pilot"),J_FORBID("High"),T_PRIVATE),
    SQL(T_SAVE,"SELECT count(*) FROM dm_fact WHERE kind='knowledge' AND fact->>'$.evidence.observer'='npc:porter'","int 2"),
    SQL(T_SAVE,"SELECT count(*) FROM dm_fact WHERE kind='social' AND id='h8' AND fact->>'$.evidence.source'='ear2'","int 1"),
    T_NOTE("private-quiet2","{\"key\":\"tide\",\"kind\":\"knowledge\",\"audience\":[\"npc:porter\"],"
        "\"value\":null,\"replaces\":\"ear2\"}"),
    OBSERVE(Classic,(T_ACT("h9","porter next ask:tide","20")),J_TEXT("$.response","no-answer"),J_ABSENT("$.reported")),

    /* Two explicit witnesses can hear the same words with distinct recognition.
       A return to this location cannot retroactively create a new witness. */
    T_NOTE("private-friend",T_VOICE("npc:porter") LABEL("A friend") REVISE("private-fog")),
    OBSERVE(Classic,(T_ACT("h10","guide bell ask:tide","20")),J_TEXT("$.speaker","The traveler")),
    OBSERVE(Classic,(T_HEAR("ear3","npc:porter","h10")),J_TEXT("$.action","overhear")),
    OBSERVE(Classic,(T_HEAR("ear4","npc:baker","h10")),J_TEXT("$.action","overhear")),
    T_MISS("again","npc:porter","h10"),
    SQL(T_SAVE,"SELECT count(*) FROM dm_fact WHERE id='ear4' AND fact->>'$.replaces'='ear3'","int 1"),
    OBSERVE(Classic,(T_ACT("h11","baker bell ask:tide","20")),J_BOOL("$.reported",true),
        J_TEXT("$.statement","High at noon."),J_ABSENT("$.reportedSpeaker"),J_ABSENT("$.speaker"),T_PRIVATE),
    OBSERVE(Classic,(T_ACT("h12","porter bell ask:tide","20")),J_BOOL("$.reported",true),
        J_TEXT("$.reportedSpeaker","A friend"),J_TEXT("$.speaker","Sam"),T_PRIVATE),
    OBSERVE(Classic,("play",T_SAVE,"leave3","worker","move","South Road"),HAS_TEXT("South Road")),
    OBSERVE(Classic,(T_HEAR("ear3","npc:porter","h10")),J_TEXT("$.action","overhear")),
    OBSERVE(Classic,("play",T_SAVE,"return3","worker","move","Willowbank"),HAS_TEXT("Willowbank")),
    T_MISS("late","npc:baker","h12"),
    /* The porter works the ferry. Hearing a closure does not decide belief. */
#define BRIDGE "{\"kind\":\"knowledge\",\"key\":\"private-crossing\",\"audience\":[\"npc:porter\"],"
    T_NOTE("saw",BRIDGE "\"value\":\"private sight\",\"statement\":\"Open at dawn.\"}"),
    T_NOTE("notice","{\"kind\":\"knowledge\",\"key\":\"private-crossing\",\"audience\":[\"npc:guide\"],"
        "\"value\":\"private notice\",\"statement\":\"Closed at dawn.\"" REVISE("saw")),
    OBSERVE(Classic,(T_ACT("b0","baker ferry heard:private-crossing","20")),J_TEXT("$.response","no-answer"),T_PRIVATE),
    OBSERVE(Classic,(T_ACT("b1","guide ferry-news ask:private-crossing","20")),J_TEXT("$.statement","Closed at dawn.")),
    OBSERVE(Classic,(T_HEAR("listen1","npc:porter","b1")),J_TEXT("$.action","overhear")),
    OBSERVE(Classic,(T_HEAR("listen2","npc:baker","b1")),J_TEXT("$.action","overhear")),
    OBSERVE(Classic,(T_ACT("b2","baker quote heard:private-crossing","20")),J_TEXT("$.statement","Closed at dawn."),
        J_BOOL("$.reported",true),J_ABSENT("$.reportedSpeaker"),T_PRIVATE),
    OBSERVE(Classic,(T_ACT("b3","baker view belief:private-crossing","20")),J_TEXT("$.response","no-answer"),T_PRIVATE),
    OBSERVE(Classic,(T_ACT("b4","porter ferry heard:private-crossing","1")),J_TEXT("$.response","refuses"),
        J_ABSENT("$.statement"),J_ABSENT("$.reportedSpeaker"),T_PRIVATE),
    SQL(T_SAVE,"CREATE TRIGGER stop_reply BEFORE INSERT ON dm_receipt BEGIN SELECT raise(ABORT,'failed'); END",""),
    T_DENY(T_ACT("b5","porter view belief:private-crossing","20")),
    SQL(T_SAVE,"DROP TRIGGER stop_reply",""),
    SQL(T_SAVE,"SELECT count(*) FROM check_event WHERE id='b5'","int 0"),
    OBSERVE(Classic,(T_ACT("b5","porter view belief:private-crossing","20")),J_TEXT("$.statement","Open at dawn."),
        J_ABSENT("$.reported"),T_PRIVATE),
    T_DENY(T_ACT("b5","porter view heard:private-crossing","20")),
    T_DENY(T_ACT("b5","porter view ask:private-crossing","20")),
    OBSERVE(Classic,(T_ACT("b6","porter quote heard:private-crossing","20")),J_TEXT("$.statement","Closed at dawn."),
        J_TEXT("$.reportedSpeaker","A friend"),T_PRIVATE),
    T_NOTE("recheck",BRIDGE "\"value\":\"private inspection\",\"statement\":\"Foot traffic only.\"" REVISE("listen2")),
    OBSERVE(Classic,(T_ACT("b7","porter update belief:private-crossing","20")),J_TEXT("$.statement","Foot traffic only."),
        J_ABSENT("$.reported"),T_PRIVATE),
    OBSERVE(Classic,(T_ACT("b8","porter recall heard:private-crossing","20")),J_TEXT("$.statement","Closed at dawn."),
        J_TEXT("$.reportedSpeaker","A friend"),T_PRIVATE),
    OBSERVE(Classic,(T_ACT("b5","porter view belief:private-crossing","20")),J_TEXT("$.statement","Open at dawn."),T_PRIVATE),
    OBSERVE(Classic,(T_ACT("b6","porter quote heard:private-crossing","20")),J_TEXT("$.statement","Closed at dawn."),
        J_TEXT("$.reportedSpeaker","A friend"),T_PRIVATE),
    OBSERVE(Classic,("dm",T_SAVE,"journal","player"),HAS_TEXT("\"key\":\"heard-b5\",\"value\":{\"heard\":\"Open at dawn.\""),
        HAS_TEXT("\"key\":\"heard-b6\",\"value\":{\"heard\":\"Closed at dawn.\"")),
    OBSERVE(Classic,("dm",T_SAVE,"resume"),T_PRIVATE),
    T_NOTE("forget",BRIDGE "\"value\":null" REVISE("recheck")),
    OBSERVE(Classic,(T_ACT("b9","porter forgotten heard:private-crossing","20")),J_TEXT("$.response","no-answer"),T_PRIVATE),
#undef BRIDGE
};
#undef T_VOICE
#undef T_HEAR
#undef T_MISS
#undef SPEAKER
#undef LABEL
#undef LINK
#undef REVISE
#undef T_SAVE
#undef T_ACT
#undef T_DENY
#undef T_NOTE
#undef T_BAD
#undef T_TOPIC
#undef T_CLOSED
#undef T_OPEN
#undef T_PRIVATE
