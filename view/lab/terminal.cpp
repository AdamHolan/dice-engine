#include "terminal.hpp"
#include <cerrno>
#include <chrono>
#include <clocale>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <iostream>
#include <langinfo.h>
#include <optional>
#include <poll.h>
#include <stdexcept>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

namespace {
using namespace lab;
using Clock = std::chrono::steady_clock;
volatile sig_atomic_t done = 0, resized = 0, suspend = 0;
void onSignal(int signal) {
    if (signal == SIGWINCH || signal == SIGCONT) resized = 1;
    else if (signal == SIGTSTP) suspend = 1;
    else done = 1;
}

bool sendBytes(std::string_view data) {
    while (!data.empty()) {
        auto count = write(STDOUT_FILENO,data.data(),data.size());
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return false;
        data.remove_prefix(count);
    }
    return true;
}

class Session {
    termios original{};
public:
    Session() {
        if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO) ||
            tcgetattr(STDIN_FILENO,&original) != 0)
            throw std::runtime_error("Open the viewer in an interactive terminal");
        termios mode = original;
        mode.c_lflag &= ~(ICANON|ECHO);
        mode.c_iflag &= ~IXON;
        mode.c_cc[VMIN] = 1;
        mode.c_cc[VTIME] = 0;
        if (tcsetattr(STDIN_FILENO,TCSANOW,&mode) != 0)
            throw std::runtime_error("Cannot enter terminal input mode");
        if (!sendBytes("\033[?1049h\033[?25l\033[?1000h\033[?1006h")) {
            leave();
            throw std::runtime_error("Cannot write to terminal");
        }
    }
    void leave() {
        sendBytes("\033[0m\033[?1006l\033[?1000l\033[?25h\033[?1049l");
        while (tcsetattr(STDIN_FILENO,TCSANOW,&original) < 0 && errno == EINTR) {}
    }
    ~Session() { leave(); }
};

std::string_view env(const char* name) {
    auto value = std::getenv(name);
    return value ? value : "";
}

bool singleWidth() {
    if (std::string_view(nl_langinfo(CODESET)) != "UTF-8") return false;
    for (wchar_t ch : std::wstring_view(L"⠁⣿▀▄█˙│━≈●▲◢◣▪✦·╱┬─✿▐▌"))
        if (wcwidth(ch) != 1) return false;
    return true;
}

// Retain incomplete CSI sequences across reads. Ignore unrecognized keys.
struct Input {
    std::string escape;
    void feed(char c, TerminalApp& s, Caps caps, const Screen& screen) {
        if (c == '\033') { escape = c; return; }
        if (escape.empty()) {
            if (c >= 'A' && c <= 'Z') c += 'a'-'A';
            if (c == 'q' || c == 3) done = 1;
            else s.key(c,caps);
            return;
        }
        escape += c;
        if (escape == "\033[") return;
        if (escape.size() < 48 && c >= ' ' && c < '@') return;
        if (escape.size()==3 && escape[1]=='[' && c>='A' && c<='D')
            s.key("^v><"[c-'A'],caps);
        unsigned col, row;
        if (c == 'M' && std::sscanf(escape.c_str(),"\033[<0;%5u;%5uM",&col,&row)==2) {
            char key = screen.hit(int(col)-1,int(row)-1);
            if (s.help) s.help = false;
            else if (key == 'q') done = 1;
            else if (key) s.key(key,caps);
            else s.click(int(col)-1,int(row)-1,screen,caps);
        }
        escape.clear();
    }
};

void run(TerminalApp& state, Caps caps) {
    Session terminal;
    Input input;
    std::optional<Screen> prev;
    bool dirty = true;
    auto next = Clock::now()+std::chrono::milliseconds(intervalMs);
    int cols = 0, rows = 0;
    while (!done && !suspend) {
        if (resized || !prev) {
            resized = 0;
            winsize size{};
            if (ioctl(STDOUT_FILENO,TIOCGWINSZ,&size)<0)
                throw std::runtime_error("Cannot read terminal dimensions");
            cols = std::min<int>(size.ws_col,256);
            rows = std::min<int>(size.ws_row,128);
            prev.reset();
            dirty = true;
        }
        bool live = !state.paused && !state.help && cols>=minCols && rows>=minRows;
        if (live && Clock::now() >= next) {
            state.advance();
            dirty = true;
            next = Clock::now()+std::chrono::milliseconds(intervalMs);
        }
        if (dirty) {
            auto now = state.frame(caps,cols,rows);
            if (!sendBytes(paint(now,prev ? &*prev : nullptr,caps.depth))) break;
            prev = std::move(now);
            dirty = false;
        }
        int delay = live ? std::clamp<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
            next-Clock::now()).count()+1,0,intervalMs) : 200;
        pollfd fd{STDIN_FILENO,POLLIN,0};
        int ready = poll(&fd,1,delay);
        if (ready < 0 && errno == EINTR) continue;
        if (ready < 0 || (fd.revents & (POLLERR|POLLHUP|POLLNVAL))) break;
        if (fd.revents & POLLIN) {
            char bytes[128];
            auto n = read(STDIN_FILENO,bytes,sizeof bytes);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            for (int i=0; i<n && !done; ++i) input.feed(bytes[i],state,caps,*prev);
            dirty = true;
        }
    }
}
} // namespace

int lab::interact(int argc, char** argv, TerminalApp& state) try {
    std::setlocale(LC_CTYPE,"");
    Caps caps = detect(singleWidth(),env("TERM"),env("COLORTERM"),!env("NO_COLOR").empty());
    for (int i=1; i<argc; ++i) {
        std::string_view arg = argv[i];
        if (arg == "--ascii") caps.unicode = false;
        else if (arg == "--mono") caps.depth = Depth::Mono;
        else if (arg == "--256") caps.depth = Depth::Indexed;
        else if (arg == "--rgb") caps.depth = Depth::RGB;
        else if (arg == "--paused") state.paused = true;
        else {
            std::cerr << "Usage: " << argv[0] << " [--ascii] [--mono|--256|--rgb] [--paused]\n";
            return arg == "--help" ? 0 : 2;
        }
    }
    for (int sig : {SIGWINCH,SIGCONT,SIGTSTP,SIGINT,SIGHUP,SIGTERM,SIGQUIT})
        std::signal(sig,onSignal);
    while (!done) {
        run(state,caps);
        if (!suspend) break;
        suspend = 0;
        raise(SIGSTOP);
    }
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
