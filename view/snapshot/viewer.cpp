#include "player.hpp"

namespace player {
using namespace lab;
namespace {
bool inside(Position p) { return p.x>=1 && p.x<=width && p.y>=1 && p.y<=height; }

const char* name(char surface) {
    switch (surface) {
    case '.': return "Floor";
    case '#': return "Wall";
    case '+': return "Door";
    case 'f': return "Hearth";
    case 'o': return "Low obstacle";
    case 'r': return "Runner";
    case 'T': return "Table";
    case '=': return "Bar";
    case '~': return "Water";
    default: return "";
    }
}

Color blend(Color a,Color b,int amount) {
    Color out=0;
    for (int shift:{0,8,16}) {
        int u=(a>>shift)&255,v=(b>>shift)&255;
        out|=Color(u+(v-u)*amount/100)<<shift;
    }
    return out;
}

// Light sources, edges and textures depend exclusively on supplied surfaces.
void paintSquare(Screen& s,const Grid& grid,const Board& board,Position p,Style style,unsigned tick) {
    char t=board.at(p).surface;
    if (t=='?') return;
    int x=grid.x+(p.x-1)*grid.w,y=grid.y+(p.y-1)*grid.h;
    int mx=grid.w/2,my=grid.h/2;
    if (style==Style::Survey) {
        s.at(x+mx,y+my)={char32_t(t),white,clear};
        return;
    }
    auto same=[&](int dx,int dy) {
        Position q{p.x+dx,p.y+dy};
        return inside(q) && board.at(q).surface==t;
    };
    int heat=0;
    for (int i=0;i<width*height;++i) {
        if (board.squares[i].surface!='f') continue;
        int dx=i%width+1-p.x,dy=i/width+1-p.y;
        heat=std::max(heat,80-3*(dx*dx+dy*dy));
    }
    bool hybrid=style==Style::Hybrid;
    int phase=(tick/3)%8;
    for (int j=0;j<grid.h;++j) for (int i=0;i<grid.w;++i) {
        bool left=i==0 && !same(-1,0),right=i==grid.w-1 && !same(1,0);
        bool top=j==0 && !same(0,-1),bottom=j==grid.h-1 && !same(0,1);
        bool center=i==mx && j==my;
        int grain=(p.x*37+p.y*11+j*5+i/2)%13;
        Color wood=blend(0x412630,0xbf7643,14+grain);
        Color fill=blend(wood,0xffab48,heat/2),ink=0xb37551;
        char32_t ch=center ? U'·':U' ';
        switch (t) {
        case '#':
            fill=0x30202b; ink=0xc19478; ch=U' ';
            if (j==my && (same(-1,0)||same(1,0))) ch=U'═';
            else if (i==mx && (same(0,1) || same(0,-1) || (!same(-1,0) && !same(1,0)))) ch=U'║';
            if (center && (same(0,1)||same(0,-1))) {
                if (same(1,0)) ch=same(0,1)?U'╔':U'╚';
                else if (same(-1,0)) ch=same(0,1)?U'╗':U'╝';
            }
            break;
        case '+':
            ch=j==my ? U'━':U' '; fill=0x934631; ink=0xffcd75; break;
        case 'r':
            fill=blend(0x802438,0xe75938,heat/2);
            ink=0xf8b975;
            ch=left || right ? U'│':top || bottom ? U'─':center && !((p.x+p.y)%2)?U'◇':U' ';
            break;
        case '=': case 'T':
            fill=blend(0x7e432c,0xe3904d,grain+heat/3);
            ink=0xe9a45e;
            ch=top ? (left?U'▛':right?U'▜':U'▀'):bottom ? U'▂':left||right?U'│':U' ';
            break;
        case 'o': ch=center?U'●':U' '; ink=0xffbc72; break;
        case 'f':
            ch=j==my ? U"▃▅▇▆▄▂▅▃"[(phase+i+p.x*3)%8]:U' ';
            fill=j<my?0x59212a:0xc54219;
            ink=blend(0xff9132,0xffef96,12+((phase+i)*37)%88);
            break;
        case '~':
            fill=0x14465b; ink=0x74c1c7; ch=center?U'≈':U' '; break;
        }
        if (t!='f') ink=blend(ink,0xffdb83,heat/2);
        s.at(x+i,y+j)={ch,style==Style::Ink ? white:ink,hybrid?fill:clear};
    }
}

void symbol(Cell& cell,const Mark& mark,bool unicode,bool color) {
    cell.glyph=mark.entrance ? (unicode?U'∩':U']') : (unicode?U'◆':U'*');
    cell.fg=color ? (mark.entrance?0x83e5dd:0xffb384) : white;
}

// Leave every route visible. On the shortest screens Tab scrolls the
// objects independently, without adding a branch to the route diagram.
struct RoomList {
    int header,y,first,count;
    RoomList(int rows,int links,int n,int selected) {
        int gap=links && rows>=8+links+n ? 1:0;
        count=std::min(n,rows-7-links-gap);
        first=std::clamp(selected-count+1,0,n-count);
        header=n?std::max(5,(rows-links-count-gap-2)/2):std::max(6,(rows-links-2)/2);
        y=header+links+1+gap;
    }
};

void routes(Screen& out,const Area& area,bool unicode,const std::vector<Mark>& marks,int selected) {
    int links=int(area.routes.size()),n=int(marks.size());
    RoomList list(out.rows,links,n,selected);
    int y=list.header;
    int x=(out.cols-28)/2;
    out.label(x,y,"@  "+area.name,white,clear);
    out.buttons.push_back({x,y,int(area.name.size())+3,'s'});
    for (auto& dest:area.routes) {
        ++y;
        out.at(x,y)={unicode?U'├':U'+',dim,clear};
        out.at(x+1,y)={unicode?U'─':U'-',dim,clear};
        out.label(x+3,y,dest,white,clear);
    }
    if (!area.routes.empty() && unicode) out.at(x,y).glyph=U'└';
    for (int i=0;i<list.count;++i) {
        int j=list.first+i,row=list.y+i;
        if (selected==j) out.at(x-2,row)={unicode?U'▶':U'>',white,clear};
        symbol(out.at(x,row),marks[j],unicode,unicode);
        out.label(x+3,row,marks[j].label,selected==j?white:dim,clear);
    }
    if (list.count<n) out.at(x+28,list.y)={unicode?U'…':U'+',dim,clear};
}
} // namespace

Grid::Grid(int cols,int rows) {
    // Reserve the corner above the map even in Record. Switching layouts
    // keeps the same square under the pointer.
    h=std::min({3,(rows-7)/height,((cols-2)/width+1)/2});
    w=std::min((cols-2)/width,h*2);
    x=(cols-width*w)/2;
    y=std::max(5,(rows-height*h)/2);
}
std::optional<Position> Grid::pick(int col,int row) const {
    if (col<x || row<y || col>=x+w*width || row>=y+h*height) return {};
    return Position{1+(col-x)/w,1+(row-y)/h};
}

Viewer::Viewer(Snapshot s) : place(std::move(s.place)),board(std::move(s.board)),
    area(std::move(s.area)),marks(std::move(s.marks)),reader{std::move(s.card)} {}

void Viewer::inspect(std::optional<Position> p) {
    focus=p;
    selected=-1;
    if (!p) return;
    for (int i=0;i<int(marks.size());++i)
        if (marks[i].square==p->index()) { selected=i; break; }
}

Screen Viewer::frame(Caps caps,int cols,int rows) const {
    Screen out(cols,rows,clear);
    if (cols<minCols || rows<minRows) {
        out.label(0,0,"42 x 18",white,clear);
        return out;
    }
    bool unicode=rich(caps);
    std::string inspection;
    if (!reader.controls && (!reader.reading || reader.mode==menus::Mode::Pocket)) {
        if (!board) routes(out,area,unicode,marks,selected);
        else {
            Grid g(cols,rows);
            auto art=unicode?style:Style::Survey;
            for (int j=1;j<=height;++j) for (int i=1;i<=width;++i) {
                Position p{i,j};
                paintSquare(out,g,*board,p,art,tick);
                auto& cell=out.at(g.x+(i-1)*g.w+g.w/2,g.y+(j-1)*g.h+g.h/2);
                auto& sq=board->at(p);
                bool color=art==Style::Hybrid || art==Style::Glyph;
                if (!sq.appearance.empty()) cell={U'&',color?0x9eebed:white,cell.bg};
                if (p==board->from) cell={U'@',color?0xffefac:white,color?0x402234:clear};
                if (focus && *focus==p) {
                    if (selected<0) cell={U'X',color?0x18202e:white,color?0xffdf94:clear};
                    inspection=std::to_string(i)+","+std::to_string(j)+"   ";
                    if (p==board->from) inspection+=reader.card.name;
                    else if (!sq.appearance.empty()) inspection+=sq.appearance;
                    else inspection+=sq.surface=='?'?"Unknown":name(sq.surface);
                }
            }
            // Paint first-known on top. An occupied square has a spare
            // column even at 42 x 18. Keep its actor at the centre.
            auto drawMark=[&](const Mark& m,bool active) {
                int x=m.square%width,y=m.square/width;
                bool occupied=m.square==board->from.index() || !board->squares[m.square].appearance.empty();
                int col=g.x+x*g.w+g.w/2-int(occupied),row=g.y+y*g.h+g.h/2;
                auto& cell=out.at(col,row);
                bool color=art==Style::Glyph || art==Style::Hybrid;
                symbol(cell,m,unicode && art!=Style::Survey,color);
                if (active) {
                    if (color) {cell.bg=cell.fg; cell.fg=0x18202e;}
                    else if (!occupied) out.at(col-1,row).glyph=U'>';
                    else cell.glyph=U'>';
                }
            };
            for (auto it=marks.rbegin();it!=marks.rend();++it) drawMark(*it,false);
            if (selected>=0) drawMark(marks[selected],true);
        }
        if (!reader.reading && selected>=0) {
            const auto& m=marks[selected];
            auto count=std::to_string(selected+1)+"/"+std::to_string(marks.size());
            auto info=(m.entrance?"Entrance ":"Object ")+count;
            if (board) {
                std::string_view label=m.label;
                int start=(cols-int(label.size()+info.size())-2)/2;
                out.label(start,rows-2,label,white,clear);
                out.label(start+int(label.size())+2,rows-2,info,unicode?dim:white,clear);
            } else inspection=info;
        }
    }
    menus::draw(out,reader,unicode,place,inspection,false,true,!marks.empty());
    return out;
}

void Viewer::advance() {
    if (!reader.reading && !reader.controls) TerminalApp::advance();
}

void Viewer::key(char k,Caps) {
    if (reader.key(k)) return;
    if (k>='1' && k<='4') style=Style(k-'1');
    if (k==' ') paused=!paused;
    if (k=='.') { paused=true; advance(); }
    if (k=='c' || k=='\b' || k==127) inspect({});
    if (k=='\t' && !marks.empty()) {
        selected=(selected+1)%int(marks.size());
        int i=marks[selected].square;
        if (board) focus=Position{i%width+1,i/width+1};
    }
    if (board && std::string_view("<>^v").find(k)!=std::string_view::npos) {
        Position p=focus.value_or(board->from);
        p.x+=(k=='>')-(k=='<');
        p.y+=(k=='v')-(k=='^');
        if (inside(p)) inspect(p);
    }
}

void Viewer::click(int col,int row,const Screen& s,Caps caps) {
    if (s.cols<minCols || s.rows<minRows || reader.click(col,row,s)) return;
    if (!board) {
        RoomList list(s.rows,int(area.routes.size()),int(marks.size()),selected);
        int x=(s.cols-28)/2;
        int i=list.first+row-list.y;
        if (row>=list.y && row<list.y+list.count && col>=x-2 &&
            col<x+3+int(std::string_view(marks[i].label).size()))
            selected=selected==i?-1:i;
        else selected=-1;
        return;
    }
    Grid grid(s.cols,s.rows);
    auto p=grid.pick(col,row);
    bool underPlayer=p==board->from && (col-grid.x)%grid.w==grid.w/2-1 &&
        std::any_of(marks.begin(),marks.end(),[&](auto& m){return m.square==p->index();});
    if (p==board->from && !underPlayer) key('s',caps);
    else inspect(p==focus ? std::nullopt:p);
}
} // namespace player
