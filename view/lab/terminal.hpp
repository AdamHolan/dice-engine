#pragma once
#include "screen.hpp"

namespace lab {
constexpr int minCols = 42, minRows = 18;
constexpr int period = 64, intervalMs = 125;
constexpr bool rich(Caps caps) { return caps.unicode && caps.depth != Depth::Mono; }

struct Playback {
    bool paused = false, help = false;
    unsigned tick = 0;
};

struct TerminalApp : Playback {
    virtual void advance() { tick = (tick+1)%period; }
    virtual Screen frame(Caps caps, int cols, int rows) const = 0;
    virtual void key(char k, Caps caps) = 0;
    virtual void click(int, int, const Screen&, Caps) {}
    virtual ~TerminalApp() = default;
};

int interact(int argc, char** argv, TerminalApp& app);
} // namespace lab
