#define _GNU_SOURCE
#include <poll.h>
#include <pty.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

// Exercise the real launcher from outside its directory. Compare its paused
// terminal stream against a direct make invocation, including colour escapes.
#define VIEW "view/view"
#define PROMPT "(q quits)  > "
#define END "\033[?1049l"
static int fd;
static pid_t pid;
static char output[262144];
static const char *example;

static void check(int ok, const char *why) {
    if (!ok) {
        fprintf(stderr, "%s: %s\n%.240s\n", example, why, output);
        if (pid > 0) kill(-pid, SIGKILL);
        exit(1);
    }
}

static void start(char *const args[]) {
    struct winsize size = {.ws_row=37, .ws_col=54};
    pid = forkpty(&fd, NULL, NULL, &size);
    check(pid >= 0, "forkpty failed");
    if (!pid) {
        execvp(args[0], args);
        _exit(127);
    }
}

static void send_keys(const char *keys) {
    check(write(fd, keys, strlen(keys)) == (ssize_t)strlen(keys), "key write failed");
}

static void receive(const char *start_at, const char *needle) {
    size_t n = 0;
    output[0] = 0;
    for (;;) {
        const char *at = strstr(output,start_at);
        if (at && strstr(at,needle)) return;
        struct pollfd p = {fd, POLLIN, 0};
        check(poll(&p, 1, 30000) > 0, "timeout");
        ssize_t got = read(fd, output+n, sizeof output-1-n);
        check(got > 0, needle);
        n += (size_t)got;
        output[n] = 0;
    }
}

static long finish(int code) {
    int status;
    struct rusage usage;
    check(wait4(pid, &status, 0, &usage) == pid, "wait failed");
    pid = 0;
    close(fd);
    check(WIFEXITED(status) && WEXITSTATUS(status) == code, "wrong exit status");
    return usage.ru_maxrss;
}

static void expect(const char *needle) { receive("",needle); }
static void frame(void) { receive("\033[2J","\033[0m"); }

static void compare(void) {
    static const struct { char *name, *target, *flags, *param; } cases[] = {
        {"forest","forest","FOREST_FLAGS",NULL}, {"road","road","ROAD_FLAGS",NULL},
        {"village","village","VILLAGE_FLAGS",NULL}, {"menus","menus","MENUS_FLAGS",NULL},
        {"sheet","sheet","SHEET_FLAGS",NULL}, {"lab","lab","LAB_FLAGS",NULL},
        {"far","v1b","V1_FLAGS","CASE=far"}, {"mill","v1b","V1_FLAGS","CASE=mill"},
        {"quiet","v1b","V1_FLAGS","CASE=quiet"}, {"channel","v1b","V1_FLAGS","CASE=channel"},
        {"wash","v1b","V1_FLAGS","CASE=wash"}, {"open","v1b","V1_FLAGS","CASE=open"},
        {"inn","v1","V1_FLAGS","SNAPSHOT=snapshot/inn.json"}, {"reveal","v1-reveal","V1_FLAGS",NULL},
        {"lane","v1","V1_FLAGS","SNAPSHOT=snapshot/lane.json"}
    };
    for (size_t i=0; i<sizeof cases/sizeof cases[0]; ++i) {
        example = cases[i].name;
        char flags[64];
        snprintf(flags,sizeof flags,"%s=--rgb --paused",cases[i].flags);
        start((char *[]){"make","-s","-C","view",cases[i].target,flags,cases[i].param,NULL});
        frame();
        char *reference = strdup(output);
        check(reference && strstr(reference,"\033[?1049h") && strstr(reference,"[38;2;"), "missing RGB frame");
        send_keys("q");
        expect(END);
        long before = finish(0);

        start((char *[]){VIEW,cases[i].name,"--paused",NULL});
        frame();
        check(!strcmp(reference,output), "direct launch differs from make");
        send_keys("q");
        expect(END);
        long after = finish(0);
        if (!i) printf("Forest first frame %zu bytes, make/launcher max RSS %ld/%ld KiB\n",
                       strlen(reference),before,after);
        free(reference);
    }
    puts("15 paused RGB launches matched make byte for byte");
}

static void picker(void) {
    example = "picker";
    start((char *[]){VIEW,"--paused","--256",NULL});
    expect(PROMPT);
    check(strstr(output,"forest") && strstr(output,"lane"),"missing choices");
    send_keys("clean\n");
    expect(PROMPT);
    check(strstr(output,"Unknown example") != NULL,"invalid choice accepted");
    for (int n=0; n<2; ++n) {
        send_keys(n ? "open\n" : "11\n");
        frame();
        check(strstr(output,"[38;5;") && strstr(output,"Oak cabinet"),"missing indexed cabinet");
        check((strstr(output,"Linen store")!=NULL)==n,"wrong route disclosure");
        struct winsize size = {.ws_row=18,.ws_col=42};
        check(ioctl(fd,TIOCSWINSZ,&size)==0,"resize failed");
        frame();
        check(strstr(output,"Oak cabinet")!=NULL,"lost cabinet");
        send_keys("q");
        expect(PROMPT);
        struct termios t;
        check(strstr(output,END) && !tcgetattr(fd,&t) && (t.c_lflag & ICANON) && (t.c_lflag & ECHO),
              "picker terminal was not restored");
        size.ws_row=37; size.ws_col=54;
        check(ioctl(fd,TIOCSWINSZ,&size)==0,"restore size failed");
    }
    send_keys("q\n");
    finish(0);
    puts("Picker recovery, number/name, route disclosure, resize and terminal restoration passed");
}

int main(void) {
    example = "launcher";
    check(chdir("..")==0,"repository root");
    unsetenv("MAKEFLAGS"); unsetenv("MFLAGS"); unsetenv("MAKELEVEL");
    setenv("TERM","xterm-256color",1);
    setenv("NO_COLOR","1",1);
    setenv("LC_ALL","C.UTF-8",1);
    start((char *[]){VIEW,"--help",NULL}); expect("--paused"); finish(0);
    start((char *[]){VIEW,"clean",NULL}); expect("Unknown example"); finish(2);
    start((char *[]){VIEW,"forest","--bad",NULL}); expect("Unknown option"); finish(2);
    start((char *[]){VIEW,"far","CASE=mill",NULL}); expect("Choose one example"); finish(2);
    compare();
    picker();
    start((char *[]){VIEW,"--mono","far","--ascii","--paused",NULL});
    frame();
    check(!strstr(output,"[38;") && !strstr(output,"[48;") && strstr(output,"*"), "mono/ASCII override");
    send_keys("q"); expect(END); finish(0);
    puts("Help, rejections and monochrome ASCII override passed");
    return 0;
}
