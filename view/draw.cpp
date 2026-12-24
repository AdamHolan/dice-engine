#include "draw.hpp"
#include <string>

namespace view {
const Palette& palette(Style style) {
    static constexpr Palette colors[] = {
        {0xf7f4ec,0x2b302e,0x696962,0xdad6cb,0xfffdf7,0xd8d2c5,0x67665e,0x006f65,0xb64d27},
        {0x18212b,0xf1efe7,0xacb7c0,0x39444f,0x354352,0x5b6b79,0xb4bec5,0x75dfca,0xffad7d},
        {0xf1f5f1,0x233830,0x596b63,0xced9d2,0xf1f5f1,0xb3c6bc,0x53685e,0x006954,0xb84b26}
    };
    return colors[static_cast<int>(style)];
}

Action Layout::hit(int x, int y) const {
    if (y < 49) {
        if (x < width/3) return Action::Plan;
        return x < 2*width/3 ? Action::Tiles : Action::Trace;
    }
    if (y < 116 && x >= width-123) return Action::Switch;
    if (y >= height-70) {
        if (x < width/2) return Action::Distance;
        if (x >= width-52) return Action::Next;
        if (x >= width-148 && x < width-96) return Action::Previous;
    }
    return Action::Idle;
}

namespace {
void arrow(Canvas& c, int x, int y, Cell d, double size, Ink color) {
    double tipX = x+d.x*size, tipY = y+d.y*size;
    c.line(x-d.x*size, y-d.y*size, tipX, tipY, 2, color);
    for (int sign : {-1,1})
        c.line(tipX, tipY, x+(d.x*.25+sign*d.y*.7)*size,
               y+(d.y*.25+sign*d.x*.7)*size, 2, color);
}

void mark(Canvas& c, Style style, char symbol, int x, int y, int pitch) {
    auto& p = palette(style);
    double r = pitch*.29;
    if (symbol == '#') {
        if (style == Style::Plan) {
            c.box(x-r, y-r, 2*r, 2*r, p.block, 1);
            for (int i : {-1,0,1}) {
                double a = i*r*.6;
                c.line(x+a-r*.32, y+a+r*.32, x+a+r*.32, y+a-r*.32, 1.3, p.floor);
            }
        } else if (style == Style::Tiles) {
            for (int i : {-1,1})
                c.line(x-r*.75, y+i*r*.75, x+r*.75, y-i*r*.75, r*.35, p.block);
        } else {
            c.dot(x,y,r,p.floor);
            for (int i : {-1,1})
                c.line(x+i*r*.42-r*.43,y+r*.75,x+i*r*.42+r*.43,y-r*.75,2.5,p.block);
        }
        return;
    }
    if (auto i = arrows.find(symbol); i != string_view::npos) {
        arrow(c, x, y, directions[i], r, p.ink);
        return;
    }
    bool self = symbol == 'Y';
    Ink ink = self ? p.you : p.scout;
    if (style == Style::Plan) {
        if (self) {
            c.dot(x,y,r*1.18,ink);
            c.dot(x,y,r*.99,p.floor);
            c.dot(x,y,r*.75,ink);
        } else {
            c.dot(x,y,r,ink);
            c.dot(x,y,r*.58,p.floor);
        }
    } else if (style == Style::Tiles) {
        c.box(x-r,y-r,2*r,2*r,ink,r*.4);
        if (self) c.dot(x,y,r*.3,p.paper);
        else c.box(x-r*.62,y-r*.62,1.24*r,1.24*r,p.floor,r*.2);
    } else {
        c.dot(x,y,r,p.floor);
        if (self) {
            for (int i = -int(r); i <= int(r); ++i) {
                int half = int(r)-std::abs(i);
                c.box(x-half,y+i,2*half,1,ink);
            }
        }
        for (int i : {-1,1})
            for (int j : {-1,1}) c.line(x+i*r,y,x,y+j*r,r*.36,ink);
        if (self) c.dot(x,y,r*.25,p.floor);
    }
}

void ground(Canvas& c, const State& s, const Layout& layout) {
    auto& p = palette(s.style);
    auto& scene = s.example();
    int n = layout.pitch, r = n/2;
    for (int row = 0; row < side; ++row)
        for (int col = 0; col < side; ++col) {
            Cell here{col,row};
            char ch = scene.at(here);
            if (ch == ' ') continue;
            int x = layout.x(col), y = layout.y(row);
            if (s.style == Style::Plan) {
                c.box(x-r,y-r,n,n,p.floor);
                if (ch == '.') c.dot(x,y,1.45,p.guide);
            } else if (s.style == Style::Tiles) {
                int gap = s.distance ? 2 : 1;
                c.box(x-r+gap,y-r+gap,n-2*gap,n-2*gap,p.floor,n*.13);
            }
            for (int i = 0; i < 4; ++i) {
                Cell d = directions[i];
                int a = x+r*d.x, b = y+r*d.y;
                char neighbor = scene.at(here+d);
                if (s.style == Style::Trace && neighbor != ' ' && ch != '#' && neighbor != '#') {
                    if (i < 2) c.line(x,y,x+n*d.x,y+n*d.y,s.distance ? 2 : 1.4,p.guide);
                } else if (s.style == Style::Plan) {
                    // Draw the boundary inside the footprint and each grid line only once.
                    bool edge = neighbor == ' ' && ch != arrows[i];
                    if (!edge && !(s.distance && i < 2 && neighbor != ' ')) continue;
                    int weight = edge ? 2 : 1;
                    Ink color = edge ? p.ink : p.rule;
                    int inset = edge ? 0 : 2;
                    if (d.x) c.box(a-(d.x>0 ? weight : 0),y-r+inset,weight,n-2*inset,color);
                    else c.box(x-r+inset,b-(d.y>0 ? weight : 0),n-2*inset,weight,color);
                }
            }
            if (s.style == Style::Trace && ch == '.') c.dot(x,y,2.4,p.block);
            if (ch != '.') mark(c,s.style,ch,x,y,n);
        }
    auto actor = [&](Cell cell, char symbol) {
        mark(c,s.style,symbol,layout.x(cell.x),layout.y(cell.y),n);
    };
    actor(s.frame().you, 'Y');
    if (s.frame().scout) actor(*s.frame().scout, 'S');
}

void key(Canvas& c, int x, int y, string_view label, Ink ink, Ink paper) {
    int w = label.size() == 1 ? 22 : 34;
    c.box(x,y-11,w,22,ink,5);
    c.text(x+w/2,y+4,label,12,paper,Face::Bold,Align::Center);
}
} // namespace

Canvas draw(const State& s, Layout l) {
    auto& p = palette(s.style);
    int w = l.width, h = l.height;
    Canvas c(w,h,p.paper);
    c.box(0,48,w,1,p.rule);
    for (int i = 0; i < 3; ++i) {
        bool active = i == static_cast<int>(s.style);
        int mid = w*(2*i+1)/6;
        Ink color = active ? p.you : p.muted;
        c.text(mid,30,std::to_string(i+1)+"  "+std::string(names[i]),14,
               color,active ? Face::Bold : Face::Sans,Align::Center);
        if (active) c.box(mid-36,46,72,3,color,1.5);
    }
    c.text(20,87,s.example().name,26,p.ink,Face::Serif);
    c.text(21,111,"Unplaced link  /  "+std::string(s.example().link),13,p.muted);
    key(c,w-112,81,"Tab",p.muted,p.paper);
    c.text(w-69,86,s.scene ? "Indoors" : "Outside",13,p.ink);

    ground(c,s,l);

    int count = s.frame().scout ? 4 : 3;
    int span = std::min(98,(w-8)/count);
    int x = (w-count*span)/2+(span-62)/2;
    int y = h-99;
    auto item = [&](char symbol, string_view label) {
        mark(c,s.style,symbol,x+9,y,24);
        c.text(x+23,y+5,label,13,p.ink);
        x += span;
    };
    item('Y',"You");
    if (s.frame().scout) item('S',"Scout");
    item('#',"Block");
    item('>',"Exit");

    c.box(0,h-70,w,1,p.rule);
    y = h-35;
    key(c,20,y,"D",s.distance ? p.you : p.muted,p.paper);
    if (s.distance) {
        int length = 2*l.pitch;
        c.text(52+length/2,y-2,"10 ft",12,p.you,Face::Bold,Align::Center);
        c.box(52,y+8,length,2,p.you);
        for (int i : {0,1,2}) c.box(51+i*l.pitch,y+4,2,6,p.you);
    } else c.text(52,y+5,"Distance",14,p.ink);
    arrow(c,w-122,y,{-1,0},7,p.ink);
    c.text(w-74,y+5,std::to_string(s.step+1)+" / 3",14,p.ink,Face::Bold,Align::Center);
    arrow(c,w-26,y,{1,0},7,p.ink);
    return c;
}
} // namespace view
