/* Only COMPILE steps share the interpreter. The input and optional output are
 * paths, so each invocation sees the latest file contents and shipped defaults.
 * Linux sequenced packets preserve boundaries even for multiline diagnostics. */
#include <sys/socket.h>

typedef struct { pid_t pid; int fd; } Compiler;

static void compile_step(Compiler *session,Command *cmd)
{
    enum { limit=65536 };
    CHECK(cmd->argc==3 || cmd->argc==4);
    if (!session->pid) {
        int pair[2];
        CHECK(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair));
        session->pid=fork();
        CHECK(session->pid>=0);
        if (!session->pid) {
            if (dup2(pair[1],STDIN_FILENO)<0 || dup2(pair[1],STDOUT_FILENO)<0) _exit(126);
            alarm(30);
            execlp(cmd->argv[0],cmd->argv[0],"tests/native/compiler_session.py",cmd->argv[1],(char *)NULL);
            _exit(127);
        }
        close(pair[1]);
        session->fd=pair[0];
    }

    /* Request = NUL-terminated turn mode and arguments. Reply = status byte, stdout, NUL, stderr. */
    char *mode=getenv("TREEDALE_TURN_MODE");
    if (!mode) mode="";
    struct iovec args[3]={{mode,strlen(mode)+1}};
    size_t size=args[0].iov_len;
    for (int i=2;i<cmd->argc;i++) {
        size_t n=strlen(cmd->argv[i])+1;
        args[i-1]=(struct iovec){cmd->argv[i],n};
        size+=n;
    }
    struct msghdr request={.msg_iov=args,.msg_iovlen=(size_t)cmd->argc-1};
    CHECK(size<=limit && sendmsg(session->fd,&request,MSG_NOSIGNAL)==(ssize_t)size);
    char reply[limit+1];
    ssize_t n=recv(session->fd,reply,limit,MSG_TRUNC);
    if (n<2 || n>limit) fail("missing or oversized compiler response for %s",cmd->argv[2]);
    reply[n]=0;
    char *separator=memchr(reply+1,0,(size_t)n-1);
    CHECK(separator && !memchr(separator+1,0,(size_t)(reply+n-separator-1)));
    cmd->status=(unsigned char)reply[0];
    cmd->out=strdup(reply+1);
    cmd->err=strdup(separator+1);
    CHECK(cmd->out && cmd->err);
}

static void close_compiler(Compiler *session)
{
    if (!session->pid) return;
    int status;
    CHECK(!close(session->fd));
    CHECK(waitpid(session->pid,&status,0)==session->pid && WIFEXITED(status) && !WEXITSTATUS(status));
}
