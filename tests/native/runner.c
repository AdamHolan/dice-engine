/* Linux C17 integration tests. The production command parser and library are
 * linked without changing their transaction boundaries or return values. */
#define _GNU_SOURCE
#include "game_internal.h"
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <glob.h>
#include <inttypes.h>
#include <stdatomic.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include "steps.h"
#include "suite.inc"

int test_dispatch(int, char **);
static const char *family = "setup";
static int line;
static char *repo, *scratch, *folder, *pack, *engine, *runner, *build;
static bool external;
static unsigned calls, queries, pairs, clones;
static FILE *diagnostics;

static void fail(const char *fmt, ...)
{
    va_list ap;
    fprintf(diagnostics, "%s.inc:%d: ", family, line);
    va_start(ap, fmt);
    vfprintf(diagnostics, fmt, ap);
    va_end(ap);
    fputc('\n', diagnostics);
    exit(1);
}
#define CHECK(x) do { if (!(x)) fail("%s (%s:%d)", #x, __FILE__, __LINE__); } while (0)

static char *format(const char *fmt, ...)
{
    va_list ap;
    char *s;
    va_start(ap, fmt);
    int n = vasprintf(&s,fmt,ap);
    va_end(ap);
    CHECK(n>=0);
    return s;
}

static int erase(const char *p, const struct stat *st, int type, struct FTW *info)
{
    (void)st; (void)type; (void)info;
    return remove(p);
}
static void cleanup(void)
{
    if (scratch && nftw(scratch,erase,32,FTW_PHYS|FTW_DEPTH))
        fprintf(diagnostics,"Unable to remove temporary directory %s\n",scratch);
}

static char *expand(const char *src)
{
    const char *tokens[] = {"@tmp@", "@repo@", "@pack@", "@engine@", "@runner@"};
    const char *values[] = {folder, repo, pack, engine, runner};
    if (!strchr(src,'@')) return strdup(src);
    char *out;
    size_t size;
    FILE *stream = open_memstream(&out,&size);
    CHECK(stream);
    while (*src) {
        bool found = false;
        if (*src=='@') for (size_t i=0;i<5;i++) {
            size_t n=strlen(tokens[i]);
            if (!strncmp(src,tokens[i],n)) {
                fputs(values[i],stream);
                src+=n;
                found=true;
                break;
            }
        }
        if (!found) fputc(*src++,stream);
    }
    CHECK(!fclose(stream));
    return out;
}

typedef struct { char *s; size_t n; } Bytes;
static Bytes slurp(FILE *f)
{
    CHECK(f && !fseek(f,0,SEEK_END));
    long n=ftell(f);
    CHECK(n>=0 && !fseek(f,0,SEEK_SET));
    char *s=malloc((size_t)n+1);
    CHECK(s && fread(s,1,n,f)==(size_t)n);
    s[n]=0;
    return (Bytes){s,(size_t)n};
}
static Bytes load(const char *path)
{
    FILE *f=fopen(path,"rb");
    if (!f) fail("open %s: %s",path,strerror(errno));
    Bytes data=slurp(f);
    CHECK(!fclose(f));
    return data;
}
static void save(const char *path, const void *data, size_t n)
{
    CHECK(!strncmp(path,scratch,strlen(scratch)) && !strstr(path,"/../"));
    FILE *f=fopen(path,"wb");
    CHECK(f && fwrite(data,1,n,f)==n && !fclose(f));
}

typedef struct { uint64_t value; size_t n; } Digest;
#define SEED ((Digest){UINT64_C(14695981039346656037),0})
static void feed(Digest *d, const void *buf, size_t n)
{
    const unsigned char *s=buf;
    d->n+=n;
    for (size_t i=0; i<n; ++i) d->value=(d->value^s[i])*UINT64_C(1099511628211);
}
static Digest fingerprint(Bytes b)
{
    Digest d=SEED;
    feed(&d,b.s,b.n);
    return d;
}
static void render(char buf[48], Digest d)
{
    snprintf(buf,48,"#%zu:%016" PRIx64,d.n,d.value);
}
static bool matches(const char *expected, const char *actual)
{
    if (*expected!='#') return !strcmp(expected,actual);
    char buf[48];
    render(buf,fingerprint((Bytes){(char *)actual,strlen(actual)}));
    return !strcmp(expected,buf);
}
static void compare(const char *what,const char *expected,const char *actual)
{
    if (!matches(expected,actual)) {
        char buf[48];
        render(buf,fingerprint((Bytes){(char *)actual,strlen(actual)}));
        fail("%s: expected %.160s, got %s %.200s",what,expected,buf,actual);
    }
}

static sqlite3 *database(const char *path, int flags)
{
    sqlite3 *db=NULL;
    CHECK(sqlite3_open_v2(path,&db,flags,NULL)==SQLITE_OK);
    return db;
}
static void execute(sqlite3 *db, const char *sql)
{
    if (sqlite3_exec(db,sql,NULL,NULL,NULL)!=SQLITE_OK)
        fail("%.100s: %s",sql,sqlite3_errmsg(db));
}
#include "memory.h"
static sqlite3 *edit;
static char *editing;
static void finish_sql(void)
{
    if (!edit) return;
    CHECK(sqlite3_get_autocommit(edit));
    if (!lookup(editing)) CHECK(sqlite3_close(edit)==SQLITE_OK);
    free(editing);
    editing=NULL;
    edit=NULL;
}
static void sql_step(char **a)
{
    if (!edit || strcmp(editing,a[0])) {
        finish_sql();
        editing=strdup(a[0]);
        TdCampaign *game=lookup(editing);
        if (game) edit=game->db;
        else {
            char *path=editing;
            glob_t g={0};
            if (strchr(path,'*')) {
                CHECK(!glob(path,0,NULL,&g) && g.gl_pathc==1);
                path=g.gl_pathv[0];
            }
            bool ro=!strcmp(path,pack) || strstr(path,"-backup.");
            edit=database(path,ro ? SQLITE_OPEN_READONLY : SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE);
            globfree(&g);
        }
    }
    if (!*a[2]) { execute(edit,a[1]); return; }
    sqlite3_stmt *q=NULL;
    if (sqlite3_prepare_v2(edit,a[1],-1,&q,NULL)!=SQLITE_OK)
        fail("%s: %s",a[1],sqlite3_errmsg(edit));
    CHECK(q && sqlite3_stmt_readonly(q));
    Digest d=SEED;
    char scalar[64]="no rows";
    int rows=0;
    int status;
    while ((status=sqlite3_step(q))==SQLITE_ROW) {
        if (++rows==1 && sqlite3_column_count(q)==1) {
            int kind=sqlite3_column_type(q,0);
            if (kind==SQLITE_INTEGER)
                snprintf(scalar,sizeof scalar,"int %lld",(long long)sqlite3_column_int64(q,0));
            else if (kind==SQLITE_NULL) strcpy(scalar,"NULL");
            else if (kind==SQLITE_TEXT && sqlite3_column_bytes(q,0)==2 &&
                     !strcmp((const char *)sqlite3_column_text(q,0),"ok")) strcpy(scalar,"ok");
            else strcpy(scalar,"other value");
        } else strcpy(scalar,"multiple values");
        feed(&d,"|",1);
        for (int i=0;i<sqlite3_column_count(q);++i) {
            int kind=sqlite3_column_type(q,i);
            if (kind==SQLITE_NULL) { feed(&d,"N",1); continue; }
            const void *b=kind==SQLITE_BLOB ? sqlite3_column_blob(q,i) :
                                               (const void *)sqlite3_column_text(q,i);
            int n=sqlite3_column_bytes(q,i);
            char header[32];
            int len=snprintf(header,sizeof header,"%c%d:","?ifsb"[kind],n);
            feed(&d,header,len);
            feed(&d,b,n);
        }
    }
    CHECK(status==SQLITE_DONE && sqlite3_finalize(q)==SQLITE_OK);
    char hash[48];
    render(hash,d);
    const char *actual=*a[2]=='#' ? hash : scalar;
    if (strcmp(a[2],actual)) fail("%s: expected %s, got %s",a[1],a[2],actual);
    queries++;
}

static void backup(const char *src, const char *dst)
{
    sqlite3 *from=database(src,SQLITE_OPEN_READONLY);
    sqlite3 *to=database(dst,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE);
    sqlite3_backup *b=sqlite3_backup_init(to,"main",from,"main");
    CHECK(b && sqlite3_backup_step(b,-1)==SQLITE_DONE && sqlite3_backup_finish(b)==SQLITE_OK);
    CHECK(!sqlite3_close(from) && !sqlite3_close(to));
}

static Digest snapshots[1024];
static void file_step(Op op,char **a)
{
    Bytes b;
    switch (op) {
    case Mkdir: CHECK(!mkdir(a[0],0700)); break;
    case Unlink: CHECK(!unlink(a[0])); break;
    case Copy:
        b=load(a[0]); save(a[1],b.s,b.n); free(b.s); break;
    case Backup: backup(a[0],a[1]); break;
    case Write: save(a[0],a[1],strlen(a[1])); break;
    case Splice: {
        size_t front=strtoul(a[1],NULL,10), back=strtoul(a[2],NULL,10);
        b=load(a[0]);
        CHECK(front+back<=b.n);
        char *text=format("%.*s%s%s",(int)front,b.s,a[3],b.s+b.n-back);
        save(a[0],text,strlen(text));
        free(text); free(b.s); break;
    }
    case CheckFile:
        b=load(a[0]); compare(a[0],a[1],b.s); free(b.s); break;
    case Glob: {
        glob_t g={0};
        int rc=glob(a[0],0,NULL,&g);
        CHECK((!rc || rc==GLOB_NOMATCH) && g.gl_pathc==strtoul(a[1],NULL,10));
        if (strstr(a[0],"-backup.")) for (size_t i=0;i<g.gl_pathc;i++) {
            struct stat st;
            CHECK(!stat(g.gl_pathv[i],&st) && (st.st_mode&0777)==0600);
        }
        globfree(&g);
        break;
    }
    case Snapshot: case Unchanged: {
        unsigned idx=(unsigned)atoi(a[1]);
        CHECK(idx<1024);
        b=load(a[0]);
        Digest d=fingerprint(b);
        free(b.s);
        if (op==Snapshot) snapshots[idx]=d;
        else if (snapshots[idx].value!=d.value || snapshots[idx].n!=d.n)
            fail("unexpected file change: %s",a[0]);
        break;
    }
    default: fail("unexpected step %d",op);
    }
}

/* Each process gets separate streams. Starting both children before waiting
 * retains the concurrent submission tests, with no assumed winner. */
typedef struct {
    char *argv[128];
    int argc, status;
    bool in_memory;
    const char *input, *cwd, *out_expected, *err_expected;
    int expected;
    char *out, *err;
    FILE *infile, *outfile, *errfile;
    pid_t pid;
} Command;

static void setting(const char *key,const char *v)
{
    CHECK(v ? !setenv(key,v,1) : !unsetenv(key));
}
static void prepare(Command *c,Op op,char **a)
{
    c->in_memory=op==Clone && !files_only && !external;
    c->expected=atoi(a[0]);
    c->out_expected=a[1];
    c->err_expected=a[2];
    const char *mode=op==Classic ? "classic" : "";
    const char *catalog="@unset@";
    if (op==Call) {
        c->input=a[3]; c->cwd=a[4];
        mode=a[5]; catalog=a[6];
        a+=7;
    } else {
        c->input=c->cwd="";
        c->argv[c->argc++]=engine;
        a+=3;
    }
    setting("TREEDALE_TURN_MODE",*mode ? mode : NULL);
    setting("TREEDALE_PACK",strcmp(catalog,"@unset@") ? catalog : NULL);
    while (*a) {
        CHECK(c->argc<127);
        c->argv[c->argc++]=*a++;
    }
}
static void launch(Command *c)
{
    c->infile=tmpfile(); c->outfile=tmpfile(); c->errfile=tmpfile();
    CHECK(c->infile && c->outfile && c->errfile);
    CHECK(fputs(c->input,c->infile)>=0 && !fseek(c->infile,0,SEEK_SET));
    c->pid=fork();
    CHECK(c->pid>=0);
    if (!c->pid) {
        if ((*c->cwd && chdir(c->cwd)) || dup2(fileno(c->infile),0)<0 ||
            dup2(fileno(c->outfile),1)<0 || dup2(fileno(c->errfile),2)<0) _exit(126);
        alarm(30);
        execvp(c->argv[0],c->argv);
        _exit(127);
    }
}
static void collect(Command *c)
{
    int status;
    CHECK(waitpid(c->pid,&status,0)==c->pid && WIFEXITED(status));
    c->status=WEXITSTATUS(status);
    c->out=slurp(c->outfile).s;
    c->err=slurp(c->errfile).s;
    fclose(c->infile); fclose(c->outfile); fclose(c->errfile);
}

static Bytes base;
static char *bundle;
static void dispatch(Command *c)
{
    char **v=c->argv;
    if (external || !strcmp(c->out_expected,"?lost-response") || strcmp(v[0],engine) || *c->cwd || *c->input ||
        !strcmp(family,"pending_save") || !strcmp(family,"ownership_overflow")) {
        launch(c); collect(c); return;
    }
    /* Cache only an unmodified, successful start of the standard workshop.
     * Each case still owns its file and reopens it through the real parser. */
    bool common=c->argc==4 && !strcmp(v[1],"init") && !strcmp(v[3],bundle) &&
                !c->expected && access(v[2],F_OK)!=0 && errno==ENOENT;
    if (c->in_memory) {
        CHECK(common && initial);
        clone_memory(v[2]);
        c->out=strdup("Campaign ready.\n");
        c->err=strdup("");
        return;
    }
    if (common && base.s && strcmp(family,"smoke")) {
        save(v[2],base.s,base.n);
        c->out=strdup("Campaign ready.\n");
        c->err=strdup("");
        clones++;
        return;
    }
    FILE *out=stdout,*err=stderr;
    size_t nout,nerr;
    stdout=open_memstream(&c->out,&nout);
    stderr=open_memstream(&c->err,&nerr);
    CHECK(stdout && stderr);
    c->status=test_dispatch(c->argc,v);
    CHECK(!fclose(stdout) && !fclose(stderr));
    stdout=out; stderr=err;

}

static void check_json(const char *text,const char *predicate)
{
    sqlite3 *db=database(":memory:",SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE);
    sqlite3_stmt *stmt=NULL;
    char *sql=format("SELECT %s",predicate);
    CHECK(sqlite3_prepare_v2(db,sql,-1,&stmt,NULL)==SQLITE_OK);
    CHECK(sqlite3_bind_text(stmt,1,text,-1,SQLITE_STATIC)==SQLITE_OK);
    if (sqlite3_step(stmt)!=SQLITE_ROW || !sqlite3_column_int(stmt,0)) fail("expected %s",predicate);
    CHECK(!sqlite3_finalize(stmt) && !sqlite3_close(db));
    free(sql);
}
static void expectations(const Command *c)
{
    char *const *v=c->argv;
    if (c->argc<4 || strcmp(v[0],engine)) return;
    if (!strcmp(family,"portable_start") && !strcmp(v[1],"play") && !strcmp(v[3],"begin") && !c->status) {
        TdError error={0};
        TdCampaign *game=td_campaign_open(v[2],&error);
        TdPlayState state;
        memset(&state,0xa5,sizeof state);
        bool present;
        CHECK(game && td_load_current_state(game,&state,&present,&error) && present);
        CHECK(state.pocket.until==0);
        td_campaign_close(game);
    }
    if (!strcmp(family,"rest")) {
        if (!strcmp(v[3],"failed-rest")) CHECK(strstr(c->err,"Missing a manual d6"));
        if (!strcmp(v[3],"repeat-camp")) CHECK(strstr(c->err,"24-hour period"));
    }
}
#include "contracts.h"

/* One pristine file per family. A case can rewrite the same source between
 * starts, and mutates its own campaign immediately after each start. */
typedef struct { Bytes input, image; } WorkshopTemplate;
static void start_workshop(Command *c,WorkshopTemplate *t)
{
    const char *path=c->argv[2];
    size_t n=strlen(folder);
    CHECK(!strncmp(path,folder,n) && path[n]=='/' && !strstr(path,"/../"));
    struct stat st;
    if (c->expected || !lstat(path,&st) || errno!=ENOENT) { dispatch(c); return; }
    FILE *f=fopen(c->argv[3],"rb");
    if (!f) { dispatch(c); return; }
    Bytes input=slurp(f);
    CHECK(!fclose(f));
    if (t->image.s && input.n==t->input.n && !memcmp(input.s,t->input.s,input.n)) {
        free(input.s);
        f=fopen(path,"wbx");
        if (!f) { dispatch(c); return; }
        CHECK(fwrite(t->image.s,1,t->image.n,f)==t->image.n && !fclose(f));
        c->out=strdup("Campaign ready.\n");
        c->err=strdup("");
        clones++;
        return;
    }
    dispatch(c);
    if (c->status) { free(input.s); return; }
    free(t->input.s);
    free(t->image.s);
    *t=(WorkshopTemplate){input,load(path)};
}

#include "output.h"

static void verify(Command *c, const OutputCheck *checks, SavedField *saved)
{
    if (c->status!=c->expected)
        fail("%s returned %d instead of %d: %.240s",c->argv[1],c->status,c->expected,c->err);
    expectations(c);
    if (checks) check_output(c,checks,saved);
    else if (*c->out_expected=='?') variable(c);
    else compare("stdout",c->out_expected,c->out);
    compare("stderr",c->err_expected,c->err);
    if (!c->in_memory && !c->status && !strcmp(c->argv[1],"init") && !*c->cwd) {
        struct stat st;
        CHECK(!stat(c->argv[2],&st) && (st.st_mode&0777)==0600);
    }
    calls++;
}
static char **arguments(const Step *s)
{
    const char *const *args=s->op==Observe ? s->observation->args : s->args;
    size_t n=0;
    while (args[n]) n++;
    char **v=calloc(n+1,sizeof *v);
    CHECK(v);
    for (size_t i=0;i<n;i++) v[i]=expand(args[i]);
    return v;
}
static void release(char **args)
{
    for (size_t i=0;args[i];i++) free(args[i]);
    free(args);
}

static void race(const Step *s)
{
    Command c[2]={0};
    char **args[2];
    for (int i=0;i<2;i++) {
        CHECK(s[i].op!=Observe);
        args[i]=arguments(s+i);
        prepare(c+i,s[i].op,args[i]);
        launch(c+i);
    }
    collect(c); collect(c+1);
    check_pair(c,c+1);
    if (*c[0].out_expected!='?' && !matches(c[0].out_expected,c[0].out)) {
        const char *swap=c[0].out_expected;
        c[0].out_expected=c[1].out_expected;
        c[1].out_expected=swap;
    }
    for (int i=0;i<2;i++) verify(c+i,NULL,NULL);
    for (int i=0;i<2;i++) {
        free(c[i].out); free(c[i].err); release(args[i]);
    }
    pairs++;
}

static void profile(char **a)
{
    char *input=format("%s/profiles.json",folder);
    char *output=format("%s/profiles.inc",folder);
    save(input,a[0],strlen(a[0]));
    Command c={.argc=4,.argv={"python3","tools/caster_profiles.py",input,output},.input="",.cwd=""};
    launch(&c); collect(&c);
    CHECK(c.status==atoi(a[1]));
    if (c.status) CHECK(strstr(c.err,"ValueError"));
    else {
        Bytes data=load(output);
        CHECK(strstr(data.s,"TD_INT"));
        free(data.s);
        CHECK(!unlink(output));
    }
    free(input); free(output);
    free(c.out); free(c.err);
}

#include "imports.h"
#include "compiler.h"

static void run(const Test *test)
{
    family=test->name;
    folder=format("%s/%s",scratch,family);
    CHECK(!mkdir(folder,0700));
    const char *program=!strcmp(family,"pending_save") ? "pending-save" : "treedale";
    engine=format("%s%s/%s",build,!strcmp(family,"ownership_overflow") ? "-ownership-small" : "",program);
    unsigned before=calls;
    SavedField saved={0};
    sqlite3 *imports=NULL;
    Compiler compiler={0};
    WorkshopTemplate workshop={0};
    memset(snapshots,0,sizeof snapshots);
    for (size_t i=0;i<test->count;i++) {
        const Step *s=&test->steps[i];
        line=s->line;
        char **a=arguments(s);
        if (s->op!=Sql) finish_sql();
        switch (s->op) {
        case Sql: sql_step(a); break;
        case Race: CHECK(i+2<test->count); race(s+1); i+=2; break;
        case Profile: profile(a); break;
        case Compile: case Import: case Classic: case Turn: case Clone: case Call: case Observe: case Workshop: {
            const Observation *obs=s->op==Observe ? s->observation : NULL;
            if (obs) CHECK((obs->mode==Classic || obs->mode==Turn) && obs->checks->type && a[3] && a[4]);
            Command c={0};
            Op mode=obs ? obs->mode : s->op;
            if (mode==Import) prepare(&c,Classic,a);
            else prepare(&c,mode==Compile ? Call : mode,a);
            if (mode==Import && !external && !files_only) {
                check_import(&imports,&c);
                calls++;
                break;
            }
            if (mode==Compile && !external && !files_only) compile_step(&compiler,&c);
            else if (mode==Workshop && !external && !files_only) start_workshop(&c,&workshop);
            else dispatch(&c);
            verify(&c,obs ? obs->checks : NULL,&saved);
            if (obs && obs->retry) {
                Command retry={0};
                prepare(&retry,obs->mode,a);
                dispatch(&retry);
                verify(&retry,obs->checks,&saved);
                if (strcmp(c.out,retry.out))
                    fail("%s: replay changed the receipt",basename(c.argv[2]));
                free(retry.out); free(retry.err);
            }
            free(c.out); free(c.err);
            break;
        }
        default: file_step(s->op,a);
        }
        release(a);
    }
    if (saved.json) fail("unmatched J_REMEMBER for %s",saved.path);
    finish_sql();
    close_compiler(&compiler);
    free(workshop.input.s);
    free(workshop.image.s);
    if (imports) CHECK(sqlite3_close(imports)==SQLITE_OK);
    clear_memory();
    CHECK(!nftw(folder,erase,32,FTW_PHYS|FTW_DEPTH));
    printf("PASS %-24s %u calls\n",family,calls-before);
    fflush(stdout);
    for (int k=0;k<2;k++) { free(expansion[k]); expansion[k]=NULL; }
    free(random_check); random_check=NULL;
    free(first_service); first_service=NULL;
    free(folder);
    free(engine);
}

/* Test-only model for the production narration adapter. */
static int model(int argc,char **argv)
{
    char *doc=NULL;
    size_t cap=0;
    CHECK(getdelim(&doc,&cap,0,stdin)>0);
    bool proposal=strstr(doc,"\"propose\"")!=NULL;
    if (argc==2) {
        if (proposal) {
            check_json(doc,"json_extract(?1,'$.state.scene.lit')=1");
            puts("{\"action\":\"open-water\",\"target\":\"sluice\"}");
        } else {
            check_json(doc,"json_extract(?1,'$.resolution.details.events[#-1].type')='light-extinguished' "
                           "AND json_extract(?1,'$.resolution.details.events[#-1].object')='lamp' "
                           "AND json_extract(?1,'$.state.scene.lit')=0");
            puts("The lamp sputters out and the gauge disappears into the dark.");
        }
    } else {
        CHECK(argc==4);
        bool draft=strstr(doc,"\"draft-delivery\"")!=NULL;
        FILE *log=fopen(argv[2],"a");
        CHECK(log);
        fprintf(log,"%s\n",proposal ? "propose" : draft ? "draft-delivery" : "narrate");
        CHECK(!fclose(log));
        if (!strcmp(argv[3],"cast")) {
            if (proposal) {
                check_json(doc,"json_type(?1,'$.state.concentration')='null'");
                puts("{\"cast\":{\"spell\":\"enlarge-reduce\",\"variant\":\"enlarge\","
                     "\"target\":{\"kind\":\"npc\",\"id\":\"helper\"}}}");
            } else {
                check_json(doc,"json_extract(?1,'$.resolution.details.events[0].target.id')='helper' "
                     "AND json_extract(?1,'$.resolution.details.events[0].target.kind')='npc' "
                     "AND json_array_length(?1,'$.resolution.rolls')=0 "
                     "AND json_extract(?1,'$.state.effect_target.id')='helper'");
                puts("The helper grows taller.");
            }
        } else if (proposal) {
            check_json(doc,"instr(json_extract(?1,'$.jobs'),'[player]') AND NOT instr(json_extract(?1,'$.jobs'),'Reed')");
            puts("{\"action\":\"deliver\",\"target\":\"seed\"}");
        } else if (draft) {
            puts("{\"title\":\"Orchard seed\",\"issuer\":\"farmer\",\"rival\":\"porter\","
                 "\"destination\":\"South Road\",\"reward\":16,\"window\":120}");
        } else {
            check_json(doc,"instr(json_extract(?1,'$.recorded_outcome'),'receive 16 cp')");
            if (!strcmp(argv[3],"fail")) { free(doc); return 1; }
            puts("The buyer takes the seed parcel and counts coins into your hand.");
        }
    }
    free(doc);
    return 0;
}

typedef struct {
    size_t families;
    unsigned calls, queries, races, copies, memory;
} Summary;

/* One shared ticket per family. No test data is published through the counter,
 * so uniqueness is enough. A process-local fallback lock would be unsafe. */
_Static_assert(ATOMIC_INT_LOCK_FREE==2, "Workers require lock-free atomic unsigned");
typedef struct {
    atomic_uint next;
    Summary parts[];
} Work;

static Summary batch(int argc,char **argv,atomic_uint *next)
{
    umask(0077);
    runner=realpath("/proc/self/exe",NULL);
    repo=realpath(".",NULL);
    CHECK(runner && repo);
    build=strdup(runner);
    *strrchr(build,'/')=0;
    const char *tmp=getenv("TMPDIR");
    char *top=realpath(tmp && *tmp ? tmp : "/tmp",NULL);
    CHECK(top);
    char *pattern=format("%s/dice-native-XXXXXX",top);
    free(top);
    scratch=mkdtemp(pattern);
    CHECK(scratch && !atexit(cleanup));
    setting("TMPDIR",scratch);
    setting("PYTHONDONTWRITEBYTECODE","1");
    pack=format("%s/catalog.sqlite",scratch);
    bundle=format("%s/fixtures/village.odm.workshop",repo);
    sqlite3 *db=database(pack,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE);
    Bytes fixture=load("fixtures/catalog.sql");
    execute(db,fixture.s);
    free(fixture.s);
    CHECK(!sqlite3_close(db) && !chmod(pack,0444));
    Bytes original=load(pack);
    const size_t n=sizeof tests/sizeof *tests;
    size_t total=0;
    int first=1;
    if (argc>1 && !strcmp(argv[1],"--process")) { external=true; first++; }
    if (argc>1 && !strcmp(argv[1],"--files")) { files_only=true; first++; }
    if (!external) {
        char *path=format("%s/template.sqlite",scratch);
        TdError error={0};
        CHECK(td_campaign_init(path,bundle,&error));
        base=load(path);
        initial=database(path,SQLITE_OPEN_READONLY);
        free(path);
    }
    if (argc==first) {
        for (;;) {
            size_t i=next ? atomic_fetch_add_explicit(next,1,memory_order_relaxed) : total;
            if (i>=n) break;
            run(tests+i);
            total++;
        }
    } else for (int j=first;j<argc;j++) {
        size_t i=0;
        while (i<n && strcmp(tests[i].name,argv[j])) i++;
        if (i==n) fail("Unknown test family %s",argv[j]);
        run(tests+i); total++;
    }
    Bytes current=load(pack);
    CHECK(original.n==current.n && !memcmp(original.s,current.s,current.n));
    free(original.s); free(current.s);
    if (initial) CHECK(!sqlite3_close(initial));
    free(base.s); free(repo); free(pack); free(bundle); free(build); free(runner);
    CHECK(!nftw(scratch,erase,32,FTW_PHYS|FTW_DEPTH));
    free(scratch); scratch=NULL;
    return (Summary){total,calls,queries,pairs,clones,memory_count};
}

/* Fork before opening SQLite. Each process owns its template, saves and
 * cleanup. Read each worker's summary only after a successful wait. */
static Summary parallel_suite(size_t jobs,char **argv)
{
    pid_t children[sizeof tests/sizeof *tests];
    size_t bytes=sizeof(Work)+jobs*sizeof(Summary);
    Work *work=mmap(NULL,bytes,PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0);
    CHECK(work!=MAP_FAILED);
    atomic_init(&work->next,0);
    Summary *parts=work->parts;
    size_t started=0;
    for (;started<jobs;started++) {
        pid_t pid=fork();
        if (pid<0) { perror("fork"); break; }
        if (!pid) {
            parts[started]=batch(1,argv,&work->next);
            _exit(0);
        }
        children[started]=pid;
    }
    Summary total={0};
    bool ok=started==jobs;
    for (size_t i=0;i<started;i++) {
        int status;
        pid_t pid;
        do pid=waitpid(children[i],&status,0); while (pid<0 && errno==EINTR);
        if (pid<0 || !WIFEXITED(status) || WEXITSTATUS(status)!=0) {
            fprintf(stderr,"Native test worker %zu failed.\n",i+1);
            ok=false;
            continue;
        }
        total.families+=parts[i].families;
        total.calls+=parts[i].calls;
        total.queries+=parts[i].queries;
        total.races+=parts[i].races;
        total.copies+=parts[i].copies;
        total.memory+=parts[i].memory;
    }
    CHECK(!munmap(work,bytes));
    if (!ok) exit(1);
    CHECK(total.families==sizeof tests/sizeof *tests);
    return total;
}

int main(int argc,char **argv)
{
    diagnostics=stderr;
    if (argc>1 && (!strcmp(argv[1],"stub") || !strcmp(argv[1],"--stub"))) return model(argc,argv);
    size_t jobs=1;
    if (argc>1 && !strcmp(argv[1],"--jobs")) {
        char *end=NULL;
        long n=argc==3 ? strtol(argv[2],&end,10) : 0;
        if (n<1 || (size_t)n>sizeof tests/sizeof *tests || *end)
            fail("--jobs expects a full-suite worker count from 1 to %zu",sizeof tests/sizeof *tests);
        jobs=(size_t)n;
        argc=1;
    }
    Summary total=jobs==1 ? batch(argc,argv,NULL) : parallel_suite(jobs,argv);
    printf("PASS %zu families, %u calls, %u SQL results, %u races, %u file copies, %u memory clones\n",
           total.families,total.calls,total.queries,total.races,total.copies,total.memory);
    return 0;
}
