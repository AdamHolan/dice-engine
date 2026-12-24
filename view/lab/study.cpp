#include "study.hpp"

namespace lab {
void Study::select(Mode next) {
    if (next != mode) { previous = mode; mode = next; }
}

void Study::key(char k, Caps caps) {
    if (k == '?') { help = !help; return; }
    if (help) { help = false; return; }
    if ((k == '>' || k == '<') && rich(caps)) select(Mode((int(mode)+(k=='>'?1:3))%4));
    if (k >= '1' && k <= '4' && rich(caps)) select(Mode(k-'1'));
    if (k == '\t' && rich(caps)) select(previous);
    if (k == 'l') light = Light((int(light)+1)%4);
    if (k == 'b') bare = !bare;
    if (k == 'a') square = !square;
    if (k == 'z') zoom = !zoom;
    if (k == ' ') paused = !paused;
    if (k == '.') { paused = true; tick = (tick+1)%period; }
}

namespace {
constexpr std::string_view modes[] = {"Text","Dots","Blocks","Mixed"};
constexpr std::string_view lights[] = {"Dusk","Moon","Day","Flat"};

void keys(Screen& out, Color bg, Caps caps) {
    const char* lines[] = {
        rich(caps) ? "1-4   Text / Dots / Blocks / Mixed" : "1     Text only in this terminal",
        "Tab   Swap current and previous mode",
        "L     Cycle dusk, moon, day, flat",
        "B     Painted or terminal background",
        "A     Tall or square cell geometry",
        "Z     Change sampling scale",
        "Space Pause or resume ripples and glow",
        ".     Pause and step one frame",
        "?     Close this guide",
        "Q     Leave the laboratory"
    };
    int row = (out.rows-int(std::size(lines)))/2;
    int x = (out.cols-38)/2;
    out.label(x,row-2,"DICE    /    Terminal laboratory",gold,bg);
    for (std::string_view line : lines) {
        out.label(x,row,line.substr(0,5),gold,bg);
        out.label(x+6,row++,line.substr(6),white,bg);
    }
    out.label(x,row+1,"@  You      *  Lantern",dim,bg);
}
} // namespace

Screen render(const Study& state, Caps caps, int cols, int rows) {
    auto s = state;
    if (!rich(caps)) s.mode = Mode::Text;
    Color bg = s.bare ? clear : paper;
    Screen out(cols,rows,bg);
    if (cols < minCols || rows < minRows) {
        out.label(0,0,"Resize to 42 x 18 or larger. Q quits.",gold,bg);
        return out;
    }
    if (s.help) { keys(out,bg,caps); return out; }

    out.label(2,1,"Lantern Bend",gold,bg);
    std::string meter = caps.depth == Depth::Mono ? "mono" : caps.depth == Depth::RGB ? "RGB" : "256";
    meter += s.paused ? "   paused" : "   live";
    out.label(cols-2-int(meter.size()),1,meter,dim,bg);

    int left = (cols-38)/2;
    for (int i=0; i<4; ++i) {
        bool active = i==int(s.mode);
        if (!rich(caps) && i>0) continue;
        std::string tab = std::to_string(i+1)+" "+std::string(modes[i]);
        std::string title = active ? "["+tab+"]" : " "+tab+" ";
        out.label(left+i*10,3,title,active ? gold : dim,bg);
        out.buttons.push_back({left+i*10,3,int(title.size()),char('1'+i)});
    }
    if (!rich(caps)) out.label(left+10,3,"ASCII fallback",dim,bg);
    Projection p(s,cols-4,rows-9);
    landscape(out,s,p,2,5);

    auto toolbar = [&](int y, std::initializer_list<std::string_view> labels, std::string_view shortcuts) {
        int length = -3;
        for (auto label : labels) length += int(label.size())+3;
        int x = (cols-length)/2;
        int i = 0;
        for (auto label : labels) {
            out.label(x,y,label,dim,bg);
            out.label(x,y,label.substr(0,label.find(' ')),white,bg);
            out.buttons.push_back({x,y,int(label.size()),shortcuts[i++]});
            x += int(label.size())+3;
        }
    };
    toolbar(rows-3,{"L "+std::string(lights[int(s.light)]),s.square ? "A 1:1" : "A 2:1",
                    s.zoom ? "Z 1.5x" : "Z 1x",s.bare ? "B Clear" : "B Ink"},"lazb");
    if (s.paused) toolbar(rows-1,{"Space play",". step","? keys","Q quit"}," .?q");
    else toolbar(rows-1,{"Space pause","Tab A/B","? keys","Q quit"}," \t?q");
    return out;
}
Screen Study::frame(Caps caps, int cols, int rows) const {
    return render(*this,caps,cols,rows);
}
} // namespace lab
