#include "view.hpp"
#include <cmath>

namespace road {
using namespace lab;
using D=Detail;

Viewport::Viewport(int w,int h,Point center) {
    cols=std::min(width,w-4);
    rows=std::min(height/2,h-9);
    left=(w-cols)/2;
    top=5+(h-9-rows)/2;
    x0=std::clamp(center.x-cols/2,0,width-cols);
    y0=std::clamp(center.y-rows,0,height-2*rows);
}

namespace {
constexpr std::string_view styles[]={"Glyph","Mosaic","Hybrid","Map"};
constexpr std::string_view contourNames[]={"Off","Soft","Bold"};

int priority(D d) {
    switch(d) {
    case D::Soil: return 0;
    case D::Grass: return 1;
    case D::Ripple: case D::Bloom: return 2;
    case D::Brick: case D::Board: case D::Trunk: return 3;
    case D::Flag: case D::Window: case D::Marker: return 6;
    default: return 4;
    }
}

// Source selection and rendering share the same tie break for two vertical samples.
const Pixel& dominant(const Map& map,const Pixel& a,const Pixel& b) {
    int diff=priority(b.detail)-priority(a.detail);
    if (!diff && map.at(a.source).ground==Ground::Rut) return a;
    return diff>=0 ? b : a;
}

Cell glyph(const Map& map, const Pixel& v, Point p, Color bg, bool hybrid, unsigned tick) {
    auto g=map.at(v.source).ground;
    Color ink=tint(v.color,0xf9f8dc,hybrid ? 35:16);
    char32_t mark=U' ';
    auto obj=map.object(v.source);
    int i=obj ? p.x-obj->origin.x : 0;
    int j=obj ? obj->origin.y+obj->d-1-p.y : 0;
    switch(v.detail) {
    case D::Crown:
        if (obj->kind==Kind::Pine) mark=i==0 ? U'▲' : i<0 ? U'◢' : U'◣';
        else {
            constexpr char32_t leaves[]=U"⣴⢿⠶⡿⠿⣦⣾⣧";
            mark=leaves[unsigned(p.x*5+j*3+i*i)%8];
        }
        ink=tint(v.color,0xaedd72,hybrid ? 19:28);
        break;
    case D::Branch: break; // assembled from both samples in art()
    case D::Trunk: mark=U'│'; ink=0xca8a53; break;
    case D::Rail:
        mark=obj->kind==Kind::Bridge ? U'│' : (i%4==0 || i==obj->w-1 ? U'┬' : U'─');
        ink=0xe4ad69;
        break;
    case D::Board: mark=U'━'; break;
    case D::Brick: mark=i==0 ? U'▌' : i==obj->w-1 ? U'▐' : (i+j)%4==0 ? U'▪' : U'·'; break;
    case D::Merlon: mark=U'▀'; break;
    case D::Door: mark=i==0 || i==obj->w-1 ? U'│' : U' '; ink=0xc3a68c; break;
    case D::Window: mark=U'▪'; ink=0xffdf83; break;
    case D::Beam: mark=U'│'; break;
    case D::Flag: mark=i==7 ? U'◣' : U'▀'; ink=0xff7255; break;
    case D::Stone: mark=U'●'; break;
    case D::Marker: mark=i==2 ? U'>' : U'━'; break;
    case D::Ripple: mark=U'≈'; break;
    case D::Bloom: mark=g==Ground::Poppy ? U'✿' : U'✦'; ink=v.color; break;
    case D::Soil: case D::Grass:
        switch(g) {
        case Ground::Rye:
            mark=v.detail==D::Grass ? ((tick/8+p.x/3+p.y)%4==0 ? U'╱':U'˙') : U' ';
            break;
        case Ground::River: mark=U'~'; ink=0x3997ad; break;
        case Ground::Sand: mark=U'⠤'; ink=0xacb57d; break;
        case Ground::Paving: mark=(p.x+p.y)%3 ? U'·':U'▪'; break;
        case Ground::Rut: mark=U'·'; ink=0xffbc68; break;
        case Ground::Dirt: mark=(p.x*3+p.y)%5==0 ? U'˙':U' '; break;
        default: if (v.detail==D::Grass) mark=U'˙'; break;
        }
        break;
    }
    return {mark,ink,bg};
}

Cell survey(const Map& map,Point p,Color bg) {
    auto o=map.object(p);
    constexpr char features[]="#T=|PAo!H";
    constexpr char ground[]=".,W:~-+%*'";
    if (o) return {char32_t(features[int(o->kind)]),map.open(p)?gold:0xf08575,bg};
    auto g=map.at(p).ground;
    bool road=g==Ground::Dirt || g==Ground::Rut || g==Ground::Paving;
    Color color=g==Ground::River ? 0x459fc0 : road ? gold : g==Ground::Rye ? 0xac985c : 0x628965;
    return {char32_t(ground[int(g)]),color,bg};
}

} // namespace

Point plot(const Map& map, const Scene& scene, Style style, Point p) {
    Point lower{p.x,p.y+1};
    if (map.you==p || map.you==lower) return map.you;
    if (style==Style::Survey) return map.object(p) ? p : lower;
    return dominant(map,scene.at(p),scene.at(lower)).source;
}

namespace {
Cell art(const View& view,const Scene& scene,Style style,Point p,Color bg) {
    const auto& map=view.map;
    auto tick=view.tick;
    if (style==Style::Survey) return survey(map,plot(map,scene,style,p),bg);
    if (view.pass!=Pass::Composite) return isolate(scene,p,view.pass,bg);
    if (style==Style::Mosaic) return mosaic(scene,p,view.contours);
    const Pixel& a=scene.at(p);
    const Pixel& b=scene.at({p.x,p.y+1});
    auto& v=dominant(map,a,b);
    if (v.detail==D::Branch) {
        constexpr unsigned dots[]={1,8,2,16,4,32,64,128};
        unsigned bits=a.twigs|(b.twigs<<4),mask=0;
        for (int i=0;i<8;++i) if (bits&(1u<<i)) mask|=dots[i];
        Cell branch{char32_t(0x2800+mask),tint(v.color,0xffdeae,47),bg};
        if (style==Style::Glyph) return branch;
        return foliage(scene,p,v,branch);
    }
    bool winter=view.sky.season==Season::Winter;
    if (style==Style::Glyph) {
        auto cell=simplify(map,scene,p,v,glyph(map,v,p,bg,false,tick),view.density,view.oldFlowers);
        if (v.detail==D::Bloom && winter) cell.glyph=U'·';
        if (v.detail==D::Crown && winter) cell.fg=tint(cell.fg,0xc8eafa,32);
        if (view.sky.weather==Weather::Wind && v.detail==D::Grass &&
            ((tick/2+p.x+2*p.y)%16)<2) {
            cell.glyph=U'╱';
            cell.fg=tint(v.color,0x97b867,32);
        }
        return cell;
    }
    Color base=tint(a.color,b.color,50);
    if (v.detail==D::Crown || v.detail==D::Trunk)
        return foliage(scene,p,v,glyph(map,v,p,base,true,tick));
    if (v.detail==D::Bloom) {
        auto cell=glyph(map,v,p,0x4c753b,true,tick);
        if (!view.oldFlowers || winter) cell=flowers(scene,p,v,cell,true);
        if (winter) cell.glyph=U'·';
        return cell;
    }
    if (v.detail==D::Grass ||
        v.detail==D::Ripple || v.detail==D::Rail || v.detail==D::Window ||
        v.detail==D::Board || v.detail==D::Marker) {
        auto cell=glyph(map,v,p,base,true,tick);
        if (v.detail==D::Grass) {
            cell.fg=tint(base,0xfff3a2,29);
            if (view.sky.weather==Weather::Wind && ((tick/2+p.x+2*p.y)%16)<2) cell.glyph=U'╱';
        }
        return cell;
    }
    return {U'▀',a.color,b.color};
}

// Trace the surveyed centre or an actual shoulder at two dots per parcel.
// A terminal cell spans two parcels vertically, hence four dot rows.
void trace(Screen& out,const Viewport& port,const Map& map,int edge,Style style,bool unicode,int night=0) {
    constexpr unsigned dots[]={1,8,2,16,4,32,64,128};
    std::vector<unsigned> strokes(port.cols*port.rows);
    auto dot=[&](int u,int v) {
        int a=u-port.x0*2, b=v-port.y0*2;
        if (a<0 || b<0 || a>=port.cols*2 || b>=port.rows*4) return;
        strokes[b/4*port.cols+a/2]|=dots[(b%4)*2+a%2];
    };
    auto road=[&](Point q) {
        if (!inside(q)) return false;
        auto g=map.at(q).ground;
        return g==Ground::Dirt || g==Ground::Rut || g==Ground::Paving;
    };
    std::optional<Point> last;
    for (auto p:map.course) {
        if (edge) {
            if (map.object(p) || map.at(p).ground==Ground::Paving) { last.reset(); continue; }
            while (road({p.x+edge,p.y})) p.x+=edge;
        }
        Point end{p.x*2+(edge>0),p.y*2};
        auto from=last.value_or(end);
        int n=std::max({1,std::abs(end.x-from.x),std::abs(end.y-from.y)});
        for (int i=0;i<=n;++i)
            dot(from.x+(end.x-from.x)*i/n,from.y+(end.y-from.y)*i/n);
        last=end;
    }
    for (int y=0; y<port.rows; ++y) for (int x=0; x<port.cols; ++x) {
        unsigned mask=strokes[y*port.cols+x];
        if (!mask) continue;
        auto& c=out.at(port.left+x,port.top+y);
        bool filled=style==Style::Mosaic || style==Style::Hybrid;
        Color bg=filled && c.glyph==U'▀' ? tint(c.fg,c.bg,50) : c.bg;
        Color ink=edge ? (filled ? 0x8a502b:0xe6a759) :
                         0x6df1ff;
        if (edge && night) ink=tint(ink,filled ? 0x292341 : 0xbdbbee,night);
        if (!edge && filled && bg!=clear) bg=tint(bg,0x82faff,48);
        if (!edge && filled) ink=0x122e51;
        c={unicode ? char32_t(0x2800+mask) : U'+',ink,bg};
    }
}

void helpPage(Screen& out,Color bg) {
    const char* lines[]={
        "1 / 3   Glyph / Layered Hybrid",
        "D E Y   Time / weather / season",
        "A       Run or hold the day cycle",
        "N / R   Rainy night / reset sky",
        "Tab     Swap styles",
        "Space   Play or pause, . steps",
        "4 / 2   Map / archived Mosaic",
        "T / O   Density or edges / flowers",
        "W S L   Wire / shadows / layers 5-8",
        "B / P   Background / road path",
        "Arrows  Inspect parcels and scroll",
        "Click   Find a mark's source parcel",
        "C       Clear selection and recenter",
        "? / Q   Close guide / quit"
    };
    int x=(out.cols-38)/2, y=(out.rows-int(std::size(lines)))/2;
    out.label(x,y-2,"The King's Road    /    Controls",gold,bg);
    for (std::string_view line:lines) {
        out.label(x,y,line.substr(0,8),gold,bg);
        out.label(x+8,y++,line.substr(8),white,bg);
    }
    out.label(x,y+1,"@  You    Map red  Blocked footprint",dim,bg);
}

} // namespace

void toolbar(Screen& out,int y,Color bg,std::string_view keys,
             std::initializer_list<std::string> labels,char active) {
    int len=-2;
    for (auto& l:labels) len+=int(l.size())+2;
    int x=(out.cols-len)/2;
    for (auto& l:labels) {
        char key=keys.front();
        keys.remove_prefix(1);
        out.label(x,y,l,key==active ? gold:dim,bg);
        out.buttons.push_back({x,y,int(l.size()),key});
        x+=int(l.size())+2;
    }
}

void skyControls(Screen& out,int y,Color bg,Conditions sky) {
    toolbar(out,y,bg,"deya",{"D "+sky.timeLabel(),
            "E "+std::string(weatherNames[int(sky.weather)]),
            "Y "+std::string(seasonNames[int(sky.season)]),
            sky.cycling?"A Stop":"A Cycle"},sky.cycling?'a':'d');
}

Cell View::sample(const Scene& scene,const Light& light,Style mode,Point p,Color bg) const {
    auto cell=art(*this,scene,mode,p,bg);
    if ((mode==Style::Glyph || mode==Style::Hybrid) && pass==Pass::Composite) {
        auto& mark=dominant(map,scene.at(p),scene.at({p.x,p.y+1}));
        cell=light.air(cell,mark,p,tick,mode==Style::Glyph);
    }
    return cell;
}

Screen View::frame(Caps caps,int cols,int rows) const {
    Style mode=rich(caps) ? style : Style::Survey;
    Color bg=backgrounds[int(back)];
    Screen out(cols,rows,bg);
    if (cols<minCols || rows<minRows) {
        out.label(0,0,"Resize to 42 x 18 or larger. Q quits.",gold,bg);
        return out;
    }
    if (help) { helpPage(out,bg); return out; }
    out.label(2,1,"The King's Road",gold,bg);
    std::string status="B "+std::string(bgNames[int(back)])+(paused?"   paused":"   live");
    int right=cols-2-int(status.size());
    out.label(right,1,status,dim,bg);
    out.buttons.push_back({right,1,int(bgNames[int(back)].size())+2,'b'});
    if (rich(caps)) {
        auto tab=[&](int i) {
            std::string s=std::to_string(i+1)+" "+std::string(styles[i]);
            return i==int(mode) ? "["+s+"]" : " "+s+" ";
        };
        if (mode==Style::Mosaic) toolbar(out,3,bg,"1234",{tab(0),tab(1),tab(2),tab(3)},'2');
        else if (mode==Style::Glyph)
            toolbar(out,3,bg,"134t",{tab(0),tab(2),tab(3),"T "+std::string(densities[density])},'1');
        else if (mode==Style::Hybrid)
            toolbar(out,3,bg,"134o",{tab(0),tab(2),tab(3),oldFlowers?"O Old":"O New"},'3');
        else toolbar(out,3,bg,"134",{tab(0),tab(2),tab(3)},char('1'+int(mode)));
    } else out.label(2,3,"Map   /   ASCII fallback",white,bg);

    Viewport port(cols,rows,center);
    // Survey reads the footprint grid directly, including the ASCII fallback.
    bool isolated=mode!=Style::Survey && pass!=Pass::Composite;
    bool landscape=mode==Style::Glyph || mode==Style::Hybrid;
    auto conditions=landscape ? sky : Conditions{};
    Light light(conditions);
    auto scene=mode==Style::Survey ? Scene{} : project(map,tick,shadows,conditions);
    for (int y=0; y<port.rows; ++y) for (int x=0; x<port.cols; ++x) {
        Point p{port.x0+x,port.y0+2*y};
        out.at(port.left+x,port.top+y)=sample(scene,light,mode,p,bg);
    }
    if (!isolated && (mode==Style::Glyph || mode==Style::Hybrid))
        for (int edge:{-1,1}) trace(out,port,map,edge,mode,true,light.night);
    if (!isolated && path) trace(out,port,map,0,mode,mode!=Style::Survey);
    if (!isolated && port.shows(map.you))
        out.at(port.col(map.you.x),port.row(map.you.y))={U'@',0xfff6c4,0x402234};
    if (mode==Style::Survey) {
        std::string desc="Map   /   Arrows inspect   C recenters";
        out.label((cols-int(desc.size()))/2,rows-3,desc,dim,bg);
    } else if (isolated) {
        toolbar(out,rows-3,bg,"5678",{"5 Ground","6 Shadows","7 Objects","8 Edges"},char('4'+int(pass)));
    } else if (mode==Style::Mosaic) {
        toolbar(out,rows-3,bg,"tswl",{"T "+std::string(contourNames[contours]),"S Shadows","W Wire","L Layers"},'t');
    } else {
        skyControls(out,rows-3,bg,sky);
    }
    if (focus) {
        auto p=*focus;
        if (port.shows(p)) {
            auto& cell=out.at(port.col(p.x),port.row(p.y));
            cell={U'X',0x18202e,0xffdf94};
        }
        const auto& tile=map.at(p);
        auto obj=map.object(p);
        auto desc=std::to_string(p.x)+","+std::to_string(p.y)+"  "+
             (obj ? std::string(name(obj->kind))+"/" : "")+std::string(name(tile.ground))+
             "  h"+std::to_string(tile.level)+(map.open(p)?"  open":"  blocked");
        out.label((cols-int(desc.size()))/2,rows-4,desc,white,bg);
    } else if (!isolated && mode!=Style::Survey) {
        std::string note=shadows ? "" : "Shadows off";
        if (oldFlowers && landscape) note+=note.empty() ? "Old flowers" : "   Old flowers";
        out.label((cols-int(note.size()))/2,rows-4,note,gold,bg);
    }
    toolbar(out,rows-1,bg," \tp?q",{paused?"Space play":"Space pause","Tab A/B","P path","? help",cols>=46 ? "Q quit":"Q"},
            path?'p':0);
    return out;
}

void View::advance() {
    TerminalApp::advance();
    if (sky.cycling) sky.time=(sky.time+1)%Conditions::day;
}

void View::reset() { focus.reset(); center={width/2,38}; }

void View::key(char k,Caps caps) {
    if (k=='?') { help=!help; return; }
    if (help) { help=false; return; }
    if (rich(caps) && ((k>='1' && k<='4') || k=='\t')) pass=Pass::Composite;
    if (k>='1' && k<='4' && rich(caps) && Style(k-'1')!=style) {
        previous=style;
        style=Style(k-'1');
    }
    if (k=='\t' && rich(caps)) std::swap(style,previous);
    if (rich(caps) && style!=Style::Survey) {
        if (style!=Style::Mosaic && sky.key(k)) {
            pass=Pass::Composite;
            return;
        }
        if (k=='o' && style!=Style::Mosaic) {
            pass=Pass::Composite;
            oldFlowers=!oldFlowers;
        }
        if (k=='t' && style!=Style::Hybrid) {
            pass=Pass::Composite;
            auto& setting=style==Style::Glyph ? density : contours;
            setting=(setting+1)%3;
        }
        if (k=='s') {
            pass=Pass::Composite;
            shadows=!shadows;
        }
        if (k=='w') k='8';
        if (k>='5' && k<='8') pass=pass==Pass(k-'4') ? Pass::Composite : Pass(k-'4');
        if (k=='l') pass=Pass((int(pass)+1)%5);
    }
    if (k=='b') back=Back((int(back)+1)%3);
    if (k=='p') path=!path;
    if (k==' ') paused=!paused;
    if (k=='.') { paused=true; advance(); }
    if (k=='c') reset();
    if (k=='<' || k=='>' || k=='^' || k=='v') {
        auto p=focus.value_or(map.you);
        center.x=std::clamp(p.x+(k=='>')-(k=='<'),0,width-1);
        center.y=std::clamp(p.y+(k=='v')-(k=='^'),0,height-1);
        focus=center;
    }
}

void View::click(int col,int row,const Screen& screen,Caps caps) {
    if (screen.cols<minCols || screen.rows<minRows) return;
    Viewport port(screen.cols,screen.rows,center);
    int x=col-port.left, y=row-port.top;
    if (x<0 || x>=port.cols || y<0 || y>=port.rows) return;
    Point p{port.x0+x,port.y0+2*y};
    Style mode=rich(caps) ? style : Style::Survey;
    Point hit;
    if (mode==Style::Survey) hit=plot(map,Scene{},mode,p);
    else if (pass==Pass::Ground || pass==Pass::Shadows) hit=p;
    else {
        auto scene=project(map,tick,shadows,mode==Style::Mosaic ? Conditions{} : sky);
        if (pass==Pass::Composite) hit=plot(map,scene,mode,p);
        else {
            Point lower{p.x,p.y+1};
            if (pass==Pass::Edges && scene.layer(p).boundary!=scene.layer(lower).boundary)
                hit=scene.at(scene.layer(p).boundary>scene.layer(lower).boundary ? p : lower).source;
            else hit=dominant(map,scene.at(p),scene.at(lower)).source;
        }
    }
    if (focus && port.shows(*focus) && port.col(focus->x)==col && port.row(focus->y)==row)
        focus.reset();
    else {
        focus=hit;
        if (!port.shows(hit)) center=hit;
    }
}
} // namespace road
