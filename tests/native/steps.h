/* Native regression cases. Command expectations are exit status, stdout, stderr. */
typedef enum {
    Classic, Turn, Clone, Call, Sql, Write, Splice, Copy, Backup, Mkdir, Unlink, Glob,
    Snapshot, Unchanged, CheckFile, Race, Profile, Observe, Import, Compile, Workshop
} Op;
typedef struct {
    const char *type, *path, *value, *actor;
} OutputCheck;
typedef struct {
    Op mode;
    bool retry;
    const char *const *args;
    const OutputCheck *checks;
} Observation;
typedef struct {
    Op op;
    int line;
    union {
        const char *const *args;
        const Observation *observation;
    };
} Step;
typedef struct { const char *name; const Step *steps; size_t count; } Test;
#define STEP(kind, ...) {kind, __LINE__, .args=(const char *const[]){__VA_ARGS__, NULL}}

/* Only observed commands need check and retry metadata. */
#define CLI_ARGS(...) __VA_ARGS__
#define WITH_CHECKS(retry, mode, command, ...) \
    {Observe, __LINE__, .observation=&(const Observation){mode, retry, \
        (const char *const[]){"0", "", "", CLI_ARGS command, NULL}, (const OutputCheck[]){__VA_ARGS__, {0}}}}
#define OBSERVE(...) WITH_CHECKS(false, __VA_ARGS__)
#define OBSERVE_REPLAY(...) WITH_CHECKS(true, __VA_ARGS__)
#define HAS_TEXT(s)          {"contains", NULL, s, NULL}
#define J_TEXT(path, s)      {"text", path, s, NULL}
#define J_INT(path, n)       {"integer", path, #n, NULL}
#define J_BOOL(path, b)      {(b) ? "true" : "false", path, NULL, NULL}
#define J_NULL(path)         {"null", path, NULL, NULL}
#define J_ABSENT(path)       {"missing", path, NULL, NULL}
#define J_MEMBERS(path, n)   {"members", path, #n, NULL}
#define J_LENGTH(path, n)    {"length", path, #n, NULL}
#define J_INTS(path, ...)    {"integers", path, "[" #__VA_ARGS__ "]", NULL}
#define J_TOKEN(path, item)  {"token", path, item, NULL}
#define J_CELL(path, x, y, b) {(b) ? "cell" : "no cell", path, "[" #x "," #y "]", NULL}
#define J_REMEMBER(path)     {"remember", path, NULL, NULL}
#define J_SAME(path)         {"same", path, NULL, NULL}
#define J_FORBID(s)          {"forbidden", NULL, s, NULL}
#define ACTOR_BOOL(id, p, b) {(b) ? "true" : "false", p, NULL, id}
#define ACTOR_INT(id, p, n)  {"integer", p, #n, id}

/* Only for isolated import checks. File and process modes retain both CLI calls. */
#define REJECT_IMPORT(save, source, why) \
    STEP(Import, "1", "", "dice: " why "\n", "init", save, source)
#define RETRY_IMPORT(save, source, why, valid) \
    REJECT_IMPORT(save, source, why), STEP(Import, "0", "Campaign ready.\n", "", "init", save, valid)
#define CLASSIC(...) STEP(Classic, __VA_ARGS__)
#define TURN(...) STEP(Turn, __VA_ARGS__)
#define WORKSHOP(save, source) STEP(Workshop, "0", "Campaign ready.\n", "", "init", save, source)
#define MEMORY(...) STEP(Clone, __VA_ARGS__)
#define CALL(...) STEP(Call, __VA_ARGS__)
#define COMPILE(status, err, mode, ...) \
    STEP(Compile, status, "", err, "", "", mode, "@unset@", "python3", \
         "@repo@/tools/compile_rules.py", __VA_ARGS__)
#define SQL(...) STEP(Sql, __VA_ARGS__)
#define WRITE(...) STEP(Write, __VA_ARGS__)
#define SPLICE(...) STEP(Splice, __VA_ARGS__)
#define COPY(...) STEP(Copy, __VA_ARGS__)
#define BACKUP(...) STEP(Backup, __VA_ARGS__)
#define MKDIR(...) STEP(Mkdir, __VA_ARGS__)
#define UNLINK(...) STEP(Unlink, __VA_ARGS__)
#define GLOB(...) STEP(Glob, __VA_ARGS__)
#define SNAPSHOT(...) STEP(Snapshot, __VA_ARGS__)
#define UNCHANGED(...) STEP(Unchanged, __VA_ARGS__)
#define CHECKFILE(...) STEP(CheckFile, __VA_ARGS__)
#define RACE(...) STEP(Race, __VA_ARGS__)
#define PROFILE(...) STEP(Profile, __VA_ARGS__)
#define TEST(name) {#name, case_##name, sizeof case_##name / sizeof *case_##name}
