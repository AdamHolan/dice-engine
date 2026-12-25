#define SOC_SAVE "@tmp@/social.sqlite"
#define SOC_ACT(id,target,face) "dm",SOC_SAVE,"act",id,"worker","social",target,"--dice",face
#define SOC_REJECT(...) CLASSIC("1","","dice: DM action rejected. Check action, actor, request ID and current state.\n",__VA_ARGS__)
#define SOC_PROFILE(key,npc,who,social,risk,precision) \
    "{\"key\":\"" key "\",\"kind\":\"temperament\",\"audience\":[\"" who "\"]," \
    "\"value\":{\"npc\":\"" npc "\",\"sociability\":" social ",\"patience\":8," \
    "\"risk\":" risk ",\"precision\":" precision ",\"attitude\":0}}"
#define SOC_KIND SOC_PROFILE("kind-profile","sun","gm","15","2","8")
#define SOC_WARY SOC_PROFILE("wary-profile","ash","gm","1","15","15")
#define SOC_BAD(doc) CALL("1","","dice: Continuity conflict. Review document, evidence, audience, previous revision and request ID.\n", \
    "{\"facts\":[" doc "]}","","classic","@unset@","@engine@","dm",SOC_SAVE,"remember","bad","-")
static const Step case_social[] = {
    CLASSIC("0","Campaign ready.\n","","init",SOC_SAVE,"@repo@/fixtures/village.odm.workshop"),
    OBSERVE(Classic, ("actor-add",SOC_SAVE,"worker","Trial","1","14","14","14","10","12","10","perception"),
            HAS_TEXT("Trial (worker), level 1")),
    OBSERVE(Classic, ("play",SOC_SAVE,"arrival","worker","start"), HAS_TEXT("Willowbank")),
    CLASSIC("0","NPC placed in the campaign.\n","","npc-add",SOC_SAVE,"sun","Sunny","Willowbank","guard"),
    CLASSIC("0","NPC placed in the campaign.\n","","npc-add",SOC_SAVE,"ash","Ash","Willowbank","guard"),
    SOC_REJECT(SOC_ACT("early","sun passage ask","12")),
    SOC_BAD(SOC_PROFILE("bad","sun","player","15","2","8")),
    SOC_BAD(SOC_PROFILE("bad","sun","gm","16","2","8")),
    SOC_BAD(SOC_KIND "," SOC_PROFILE("bad","sun","gm","1","2","8")),
    CALL("0","{\"id\":\"prep\",\"action\":\"remember\",\"elapsed\":0}\n","",
        "{\"facts\":[" SOC_KIND "," SOC_WARY "]}","","classic","@unset@","@engine@","dm",SOC_SAVE,"remember","prep","-"),
    SOC_BAD(SOC_PROFILE("alt","sun","gm","1","2","8")),
    SOC_REJECT(SOC_ACT("x","ash passage improvise","12")),
    SOC_REJECT(SOC_ACT("y","ash passage ask extra","12")),
    SOC_REJECT(SOC_ACT("z","unknown passage ask","12")),
    SQL(SOC_SAVE,"SELECT count(*) FROM check_event","int 0"),
    /* A single changed trait separates these thresholds for asking. */
    OBSERVE_REPLAY(Classic,(SOC_ACT("s1","sun passage ask","12")),
        J_TEXT("$.action","social"), J_TEXT("$.skill","persuasion"), J_INT("$.roll",12), J_INT("$.dc",10),
        J_BOOL("$.success",true), J_TEXT("$.response","answers"), J_ABSENT("$.attitude")),
    CLASSIC("0","[{\"id\":\"s1\",\"action\":\"social\",\"elapsed\":0,\"next\":\"choose an action\","
        "\"skill\":\"persuasion\",\"roll\":12,\"modifier\":0,\"total\":12,\"dc\":10,"
        "\"success\":true,\"response\":\"answers\"}]\n","","dm",SOC_SAVE,"journal","player"),
    OBSERVE(Classic,(SOC_ACT("s2","ash passage ask","12")),
        J_INT("$.dc",14), J_BOOL("$.success",false), J_TEXT("$.response","asks-for-assurance")),
    SOC_REJECT(SOC_ACT("s3","ash passage threaten","20")),
    SOC_REJECT(SOC_ACT("s1","sun other ask","12")),
    SOC_REJECT(SOC_ACT("s1","ash passage ask","12")),
    SOC_REJECT(SOC_ACT("s1","sun passage ask","13")),
    SOC_REJECT("dm",SOC_SAVE,"act","s1","worker","check","persuasion","10","--dice","12"),
    OBSERVE(Classic,(SOC_ACT("s3","sun supply threaten","12")),
        J_INT("$.dc",12), J_TEXT("$.skill","intimidation"), J_TEXT("$.response","complies")),
    OBSERVE(Classic,(SOC_ACT("s4","sun crossing favor","16")),
        J_INT("$.dc",17), J_BOOL("$.success",false), J_TEXT("$.response","asks-for-assurance")),
    OBSERVE(Classic,(SOC_ACT("s5","ash guard distract","15")),
        J_TEXT("$.skill","performance"), J_INT("$.dc",18), J_TEXT("$.response","stays-alert")),
    OBSERVE(Classic,(SOC_ACT("s6","ash help favor","12")),
        J_INT("$.dc",15), J_TEXT("$.response","refuses")),
    CLASSIC("0","[]\n","","dm",SOC_SAVE,"facts","npc:ash"),
    CLASSIC("0","[]\n","","dm",SOC_SAVE,"facts","player"),
    OBSERVE(Classic,("dm",SOC_SAVE,"facts","gm"), HAS_TEXT("\"before\":1,\"after\":-1"),
        HAS_TEXT("\"kind\":\"temperament\"")),
    OBSERVE(Classic,("dm",SOC_SAVE,"resume"), J_FORBID("sociability"), J_FORBID("attitude")),
    /* A receipt failure after rolling must unwind both history and reaction. */
    SQL(SOC_SAVE,"CREATE TRIGGER fail_social BEFORE INSERT ON dm_receipt BEGIN SELECT raise(ABORT,'receipt failed'); END",""),
    SOC_REJECT(SOC_ACT("s7","sun request ask","20")),
    SQL(SOC_SAVE,"DROP TRIGGER fail_social",""),
    SQL(SOC_SAVE,"SELECT (SELECT count(*) FROM check_event)=6 AND count(*)=6 FROM dm_fact WHERE kind='social'","int 1"),
    OBSERVE_REPLAY(Classic,("dm",SOC_SAVE,"act","s7","worker","social","sun request ask"),
        J_INT("$.dc",11), J_TEXT("$.skill","persuasion")),
    SQL(SOC_SAVE,"SELECT manual_first=0 AND manual_second=0 FROM check_event WHERE id='s7'","int 1"),
    /* Threats cost standing even when they work. Saturate at -3. */
    OBSERVE(Classic,(SOC_ACT("a1","ash passage2 threaten","20")),
        J_TEXT("$.response","complies"), J_INT("$.dc",18)),
    OBSERVE(Classic,(SOC_ACT("a2","ash passage3 threaten","1")),
        J_TEXT("$.response","refuses"), J_INT("$.dc",20)),
    OBSERVE(Classic,(SOC_ACT("a3","ash passage4 ask","12")),
        J_TEXT("$.response","refuses"), J_INT("$.dc",17)),
    /* A successful distraction earns no goodwill. */
    OBSERVE(Classic,(SOC_ACT("a4","ash bell distract","20")),
        J_TEXT("$.response","stays-alert"), J_INT("$.dc",21)),
    OBSERVE(Classic,(SOC_ACT("a5","ash conciliate ask","20")), J_INT("$.dc",17)),
    OBSERVE(Classic,(SOC_ACT("a6","ash bell2 distract","20")),
        J_TEXT("$.response","distracted"), J_INT("$.dc",20)),
    OBSERVE(Classic,(SOC_ACT("a7","ash joint favor","20")),
        J_TEXT("$.response","agrees"), J_INT("$.dc",16)),
    OBSERVE(Classic,("play",SOC_SAVE,"road","worker","move","South Road"),HAS_TEXT("South Road")),
    SOC_REJECT(SOC_ACT("s8","sun return ask","12")),
    OBSERVE(Classic,(SOC_ACT("s1","sun passage ask","12")), J_INT("$.dc",10), J_TEXT("$.response","answers")),
    SQL(SOC_SAVE,"SELECT count(*) FROM check_event","int 14"),

    /* A generated participant can coexist with authored ones in this save.
       These two seed-42 profiles are fixed independently of the importer. */
    CLASSIC("0","NPC placed in the campaign.\n","","npc-add",SOC_SAVE,"guide","Guide","South Road","guard"),
    CLASSIC("0","NPC placed in the campaign.\n","","npc-add",SOC_SAVE,"porter","Porter","South Road","guard"),
    SOC_BAD("{\"key\":\"g\",\"kind\":\"temperament\",\"audience\":[\"gm\"],"
            "\"value\":{\"npc\":\"guide\",\"attitude\":0,\"e6\":{\"seed\":42,\"count\":100,\"resident\":2},\"risk\":0}}"),
    OBSERVE_REPLAY(Classic,("dm",SOC_SAVE,"remember","profiles","@repo@/fixtures/green-residents.json"),
        J_TEXT("$.action","remember"),J_FORBID("seed")),
    SQL(SOC_SAVE,"SELECT count(*) FROM dm_fact WHERE id='profiles' AND kind='temperament' AND "
        "((content->>'$.npc'='guide' AND content->>'$.patience'=5 AND content->>'$.sociability'=14 AND "
        "content->>'$.risk'=10 AND content->>'$.precision'=6) OR "
        "(content->>'$.npc'='porter' AND content->>'$.patience'=7 AND content->>'$.sociability'=0 AND "
        "content->>'$.risk'=1 AND content->>'$.precision'=11))","int 2"),
    OBSERVE(Classic,(SOC_ACT("e1","guide route ask","12")), J_TEXT("$.response","answers"), J_INT("$.dc",10)),
    OBSERVE(Classic,(SOC_ACT("e2","porter route ask","12")), J_TEXT("$.response","asks-for-assurance"), J_INT("$.dc",14)),
};
#undef SOC_SAVE
#undef SOC_ACT
#undef SOC_REJECT
#undef SOC_PROFILE
#undef SOC_KIND
#undef SOC_WARY
#undef SOC_BAD
