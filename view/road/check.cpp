#include "view.hpp"
#include "climate.hpp"
#include <iostream>
#include <stdexcept>

namespace {
using namespace road;
constexpr lab::Caps rgb{true,lab::Depth::RGB};
void check(bool ok,const char* message) {
    if (!ok) throw std::runtime_error(message);
}

template<class F>
void rejects(F invalid) {
    auto m=kingsRoad();
    try { invalid(m); m.validate(); }
    catch (const std::logic_error&) { return; }
    throw std::runtime_error("Bad fixture accepted");
}

void survey() {
    auto m=kingsRoad();
    check(m.open({38,32}) && m.at({38,32}).ground==Ground::River,"bridge lost river");
    check(!m.open({34,32}) && !m.open({33,32}),"rail or open river traversable");
    check(m.open({40,9}) && !m.open({31,9}),"gate or tower");
    check(!m.open({-1,1}),"outside survey");
    rejects([](Map& a){a.at({width,1}).level=0;});
    rejects([](Map& a){a.at({40,1}).level=-1;});
    rejects([](Map& a){a.place({Kind::Fence,{31,9},3,1,2});});
    rejects([](Map& a){a.place({Kind::Oak,{79,1},2,1,4});});
    rejects([](Map& a){a.place({Kind::Pine,{32,33},1,1,5});});
    rejects([](Map& a){a.at({38,32}).object=-1;});
    rejects([](Map& a){a.place({Kind::Boulder,a.course.front(),1,1,1});});
    rejects([](Map& a){a.course.pop_back();});
    rejects([](Map& a){a.you={31,9};});
    // A new test rock must propagate through all four views from one map edit.
    View v;
    View changed=v;
    changed.map.place({Kind::Boulder,{46,21},1,1,2});
    changed.map.validate();
    for (char k: {'1','2','3','4'}) {
        v.key(k,rgb);
        changed.key(k,rgb);
        auto a=v.frame(rgb,68,37), b=changed.frame(rgb,68,37);
        Viewport port(68,37,v.center);
        int x=port.col(46),y=port.row(21);
        check(!(a.at(x,y)==b.at(x,y)),"renderer ignored new rock");
        changed.click(x,y,b,rgb);
        check(changed.focus==Point{46,21},"wrong new rock location");
        changed.reset();
    }
}

void frames() {
    View v;
    v.paused=true;
    int count=0;
    for (auto [w,h]:{std::pair{42,18},{54,37},{68,37},{82,38},{101,48}}) {
        for (auto t:{0u,13u,49u}) for (bool route:{false,true}) for (int bg=0;bg<3;++bg) {
            v.tick=t;
            v.path=route;
            v.back=Back(bg);
            Viewport port(w,h,v.center);
            for (char key:{'1','2','3','4'}) {
                v.key(key,rgb);
                auto a=v.frame(rgb,w,h);
                int actors=0;
                for (auto c:a.cells) {
                    actors+=c.glyph=='@';
                    if (key=='4') check(c.glyph<128,"non ASCII survey");
                    if (key=='1' && c.glyph!='@')
                        check(c.bg==std::array<lab::Color,3>{0x0b1420,0,lab::clear}[bg],"Glyph background");
                }
                check(actors==1 && a.at(port.col(v.map.you.x),port.row(v.map.you.y)).glyph=='@',
                      "marker shifted or clipped");
                for (auto b:a.buttons)
                    check(b.x>=0 && b.x+b.length<=w && a.hit(b.x,b.y)==b.key,"toolbar hit region");
                v.key('\t',rgb);
                v.key('\t',rgb);
                check(v.style==Style(key-'1') && v.tick==t && v.path==route && v.paused,
                      "comparison state");
                check(v.frame(rgb,w,h).cells==a.cells,"non-repeatable");
                ++count;
            }
        }
    }
    std::cout << count << " comparison frames passed\n";
}

void inspection() {
    View v;
    auto scene=project(v.map,0);
    for (const auto& pixel:scene.image) {
        check(inside(pixel.source),"unknown source");
        if (pixel.detail==Detail::Crown || pixel.detail==Detail::Trunk)
            check(v.map.object(pixel.source) && !v.map.open(pixel.source),"detached tree");
    }
    for (char k:{'1','2','3'}) {
        v.key(k,rgb);
        Viewport port(68,37,v.center);
        auto screen=v.frame(rgb,68,37);
        v.click(port.col(20),port.row(46),screen,rgb);
        check(v.focus==Point{20,55},"crown should select trunk");
        v.key('4',rgb);
        check(v.focus==Point{20,55},"diagnostic lost selection");
        auto selected=v.frame(rgb,68,37);
        check(selected.at(port.col(20),port.row(55)).glyph=='X',"inspection marker");
        v.key('c',rgb);
    }
    v.key('2',rgb);
    lab::Caps fallback{false,lab::Depth::Mono};
    auto plain=v.frame(fallback,68,37);
    for (auto c:plain.cells) check(c.glyph<128,"fallback");
    for (int i=0;i<90;++i) v.key('<',rgb);
    for (int i=0;i<90;++i) v.key('^',rgb);
    check(v.focus==Point{0,0},"northwest edge");
    check(v.frame(rgb,54,37).at(2,5).glyph=='X',"pan");
    check(v.frame(rgb,1,1).cells.at(0).glyph=='R',"tiny terminal");
    v.key('c',rgb);
    v.paused=true;
    auto a=v.frame(rgb,68,37);
    v.key('.',rgb);
    auto b=v.frame(rgb,68,37);
    auto diff=lab::paint(b,&a,rgb.depth);
    check(!diff.empty() && diff.size()<lab::paint(a,nullptr,rgb.depth).size()/2,"incremental repaint");
    for (int i=1;i<lab::period;++i) v.key('.',rgb);
    check(v.frame(rgb,68,37).cells==a.cells,"motion loop");
}
void compositing() {
    // This pine's tip covers a meadow and a fence. Changing only the parcel
    // behind the tip must affect the new background, not the old tree stamp.
    View v;
    v.key('3',rgb);
    v.paused=true;
    Viewport port(68,37,v.center);
    Point tip{20,44}, lower{20,45};
    auto first=project(v.map,0);
    check(first.at(tip).detail==Detail::Crown && first.at(tip).source==Point{20,55},
          "test crown missed its trunk");
    // The near pine covers both a cast shadow and an intervening fence.
    Map behind=v.map;
    behind.objects.clear();
    for (auto& tile:behind.land) tile.object=-1;
    for (auto o:v.map.objects) if (!(o.origin==Point{20,55})) behind.place(o);
    behind.validate();
    auto exposed=project(behind,0);
    check(exposed.at(lower).detail==Detail::Rail &&
          first.at(tip).behind==exposed.at(tip).color &&
          first.at(lower).behind==exposed.at(lower).color,"intervening fence lost");
    auto sample=[&](const View& app) {
        auto screen=app.frame(rgb,68,37);
        return screen.at(port.col(tip.x),port.row(tip.y));
    };
    auto cell=sample(v);
    check(cell.bg==tint(first.at(tip).behind,first.at(lower).behind,50),"crown edge backing");
    View changed=v;
    changed.map.at(tip).ground=Ground::Rye;
    changed.map.validate();
    auto altered=sample(changed);
    check(cell.fg==altered.fg && cell.glyph==altered.glyph && cell.bg!=altered.bg,
          "new crown should respond to the field behind it");
    changed.key('o',rgb);
    v.key('o',rgb);
    check(sample(changed)==altered && sample(v)==cell,"flower comparison changed tree backing");

    v.key('o',rgb);
    auto layered=v.frame(rgb,68,37);
    v.key('t',rgb);
    check(v.frame(rgb,68,37).cells==layered.cells,"Hybrid should stay Layered");
    auto original=project(v.map,0,false);
    int shadowed=0;
    for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
        Point p{x,y};
        const auto& unlit=original.at(p);
        if (!unlit.raised()) {
            check(unlit.color==first.layer(p).ground,"ground changed without shadow");
            if (unlit.color!=first.at(p).color) {
                check(first.layer(p).shade>0,"unaccounted shadow");
                ++shadowed;
            }
        }
    }
    check(shadowed>0,"no projected shadows");
}

void wildflowers() {
    View v;
    v.paused=true;
    Viewport port(84,37,v.center);
    for (char mode:{'1','3'}) {
        v.key(mode,rgb);
        auto scene=project(v.map,0);
        auto now=v.frame(rgb,84,37);
        v.key('o',rgb);
        auto old=v.frame(rgb,84,37);
        v.key('o',rgb);
        auto later=v;
        later.tick=29;
        auto wind=later.frame(rgb,84,37);
        later.shadows=false;
        later.tick=0;
        auto unshaded=later.frame(rgb,84,37);
        int accents=0,dots=0,shade=0;
        for (int y=0;y<height;y+=2) for (int x=0;x<width;++x) {
            int col=port.col(x),row=port.row(y);
            const auto& a=now.at(col,row);
            const auto& b=old.at(col,row);
            if (a==b) continue;
            auto& top=scene.at({x,y});
            auto& bottom=scene.at({x,y+1});
            check(top.detail==Detail::Bloom || bottom.detail==Detail::Bloom,
                  "flower comparison changed another feature");
            check(a.glyph==wind.at(col,row).glyph,"wind changed flower hierarchy");
            if (mode=='1') check(a.bg==lab::clear && a.glyph==b.glyph,"Glyph got a flower matte");
            else {
                auto under=[](const Pixel& v) { return v.detail==Detail::Bloom ? v.behind : v.color; };
                check(b.bg==0x4c753b && a.bg==tint(under(top),under(bottom),50),
                      "flower backing lost the meadow");
                if (a.bg!=unshaded.at(col,row).bg && a.fg!=unshaded.at(col,row).fg) ++shade;
            }
            check(a.fg!=a.bg,"lost flower contrast");
            accents+=a.glyph==U'✿' || a.glyph==U'✦';
            dots+=a.glyph==U'·';
        }
        check(accents && dots,"missing full blossoms or secondary dots");
        if (mode=='3') check(shade>0,"shade missed the flower layer");
        v.click(port.col(42),port.row(16),now,rgb);
        check(v.focus==Point{42,16} && v.map.at(*v.focus).ground==Ground::Poppy,
              "flower inspection lost its source");
        v.reset();
    }
    Point p{42,16};
    auto patch=[&](Ground g) {
        auto map=v.map;
        for (int x=41;x<=43;++x) for (int y=15;y<=17;++y)
            if (!(Point{x,y}==p)) map.at({x,y}).ground=g;
        map.validate();
        return project(map,0).at(p).behind;
    };
    check(patch(Ground::Grass)!=patch(Ground::LongGrass),"vegetation ignored");
}

void geometry() {
    auto m=kingsRoad();
    auto scene=project(m,0);
    auto next=project(m,17,false);
    int strokes=0,accented=0;
    for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
        Point p{x,y};
        const auto& layer=scene.layer(p);
        if (y>3) check(layer.sides==next.layer(p).sides &&
                       layer.boundary==next.layer(p).boundary,"motion altered static edges");
        if (x+1<width && (layer.sides&East))
            check(!(scene.layer({x+1,y}).sides&West),"duplicate east seam");
        if (y+1<height && (layer.sides&South))
            check(!(scene.layer({x,y+1}).sides&North),"duplicate south seam");
        if (y%2) continue;
        bool line=layer.sides || scene.layer({x,y+1}).sides;
        auto wire=isolate(scene,p,Pass::Edges,lab::paper);
        check(line==(wire.glyph!=U' '),"wire did not match contour");
        auto plain=mosaic(scene,p,0);
        auto soft=mosaic(scene,p,1);
        auto bold=mosaic(scene,p,2);
        if (!line) check(plain==soft && soft==bold,"contours affected interior");
        strokes+=bold.glyph!=U'▀';
        accented+=!(plain==soft);
    }
    check(strokes>0 && accented>0,"no visible outlines");
    check(scene.layer({34,32}).sides&East,"missing rail boundary");
    check(!scene.layer({38,32}).sides,"plank texture became a seam");
    check(!scene.layer({38,46}).sides,"meadow or bloom became a seam");
    m.at({38,46}).level+=3;
    m.validate();
    check(project(m,0).layer({38,46}).boundary==Boundary::Step,"height break missing");
    m.place({Kind::Boulder,{46,21},1,1,2});
    m.validate();
    auto changed=project(m,0);
    check(changed.layer({46,21}).boundary==Boundary::Structure &&
          scene.layer({46,21}).boundary!=Boundary::Structure,"geometry ignored rock");
}

void controls() {
    View v;
    v.tick=13;
    v.paused=true;
    auto marks=[&] {
        auto screen=v.frame(rgb,68,37);
        Viewport port(68,37,v.center);
        int n=0;
        for (int y=0;y<port.rows;++y) for (int x=0;x<port.cols;++x)
            n+=screen.at(port.left+x,port.top+y).glyph!=U' ';
        return n;
    };
    check(v.back==Back::Terminal && v.style==Style::Glyph && v.density==0,"startup defaults");
    v.key('\t',rgb);
    check(v.style==Style::Hybrid,"first Tab missed Hybrid");
    v.key('\t',rgb);
    int sparse=marks();
    v.key('t',rgb);
    int quiet=marks();
    v.key('t',rgb);
    check(sparse<quiet && quiet<marks(),"Glyph density order");
    v.key('t',rgb);

    for (char style:{'1','2','3'}) for (int level=0;level<3;++level) {
        v.key(style,rgb);
        auto start=v.frame(rgb,54,37);
        v.key('o',rgb);
        auto baseline=v.frame(rgb,54,37);
        check((start.cells==baseline.cells)==(style=='2'),"flower toggle scope");
        v.key('o',rgb);
        v.key('s',rgb);
        v.key('s',rgb);
        v.key('w',rgb);
        check(v.pass==Pass::Edges,"wire toggle");
        v.key('w',rgb);
        for (int i=1;i<=5;++i) {
            v.key('l',rgb);
            check(int(v.pass)==i%5,"layer cycle");
            auto small=v.frame(rgb,42,18);
            for (auto b:small.buttons)
                check(b.x>=0 && b.x+b.length<=small.cols && small.hit(b.x,b.y)==b.key,
                      "study control too wide");
            if (i!=5) for (auto c:small.cells) check(c.glyph!='@',"actor on isolated layer");
        }
        check(v.tick==13 && v.paused && start.cells==v.frame(rgb,54,37).cells,
              "layer round trip changed frame");
        v.key('t',rgb);
    }
    v.key('w',rgb);
    v.key('4',rgb);
    check(v.pass==Pass::Composite && v.style==Style::Survey,"layer leaked to survey");
}
void conditions() {
    View v;
    v.paused=true;
    auto initial=v.frame(rgb,68,37);
    auto map=v.frame({false,lab::Depth::Mono},68,37);
    for (char mode:{'1','3'}) {
        v.key(mode,rgb);
        std::vector<std::vector<lab::Cell>> seen;
        for (int year=0;year<4;++year) {
            for (int weather=0;weather<6;++weather) {
                for (int hour=0;hour<4;++hour) {
                    check(v.sky.time==hour*Conditions::quarter && int(v.sky.season)==year &&
                          int(v.sky.weather)==weather,"sky settings coupled");
                    auto frame=v.frame(rgb,68,37);
                    Viewport port(68,37,v.center);
                    std::vector<lab::Cell> region;
                    for (int y=port.top;y<port.top+port.rows;++y)
                        for (int x=port.left;x<port.left+port.cols;++x) {
                            auto cell=frame.at(x,y);
                            if (mode=='1' && cell.glyph!='@') check(cell.bg==lab::clear,"paint on Glyph");
                            if (mode=='3') check(cell.bg!=lab::clear,"unpainted Hybrid");
                            region.push_back(cell);
                        }
                    check(std::find(seen.begin(),seen.end(),region)==seen.end(),"duplicate atmosphere");
                    seen.push_back(std::move(region));
                    check(frame.at(port.col(v.map.you.x),port.row(v.map.you.y)).glyph=='@',
                          "weather covered player");
                    v.click(port.col(38),port.row(32),frame,rgb);
                    check(v.focus && v.map.object(*v.focus) && v.map.object(*v.focus)->kind==Kind::Bridge &&
                          v.map.at(*v.focus).ground==Ground::River,"lost crossing");
                    v.key('c',rgb);
                    v.key('\t',rgb);
                    v.key('\t',rgb);
                    check(v.frame(rgb,68,37).cells==frame.cells,"comparison changed the sky");
                    auto small=v.frame(rgb,42,18);
                    for (auto b:small.buttons)
                        check(b.x>=0 && b.x+b.length<=42 && small.hit(b.x,b.y)==b.key,"sky control width");
                    v.key('d',rgb);
                }
                v.key('e',rgb);
            }
            v.key('y',rgb);
        }
        check(seen.size()==96,"incomplete sky matrix");
    }
    v.key('1',rgb);
    v.key('y',rgb);
    v.key('n',rgb);
    check(v.sky.timeLabel()=="Night" && v.sky.weather==Weather::Rain &&
          v.sky.season==Season::Autumn,"night rain shortcut");
    check(v.frame({false,lab::Depth::Mono},68,37).cells==map.cells,"weather leaked to fallback");
    v.key('r',rgb);
    check(v.frame(rgb,68,37).cells==initial.cells,"failed to reset sky");
    std::cout<<"192 distinct time, weather and season comparisons passed across both styles\n";
}

void dayCycle() {
    View v;
    v.key('3',rgb);
    v.key('a',rgb);
    v.key(' ',rgb);
    auto first=v.frame(rgb,54,37);
    check(v.sky.timeLabel()=="12:00","cycle start");
    for (unsigned i=1;i<=Conditions::day;++i) {
        v.key('.',rgb);
        check(v.paused && v.sky.time==i%Conditions::day && v.tick==i%lab::period,
              "manual and ambient clocks diverged");
        if (i==Conditions::day/2) check(v.sky.timeLabel()=="00:00","midnight");
        auto frame=v.frame(rgb,54,37);
        if (i==Conditions::day) check(frame.cells==first.cells,"day cycle seam");
        else check(frame.cells!=first.cells,"day repeated too early");
    }
    v.advance();
    v.key('a',rgb);
    v.advance();
    check(v.sky.time==1 && v.tick==2,"holding sun should leave ambient motion live");
    v.key('a',rgb);
    v.key('d',rgb);
    check(!v.sky.cycling && v.sky.timeLabel()=="Sunset","manual time while cycling");
    auto dusk=project(v.map,0,true,v.sky);
    auto noon=project(v.map,0);
    auto shadowCount=[](const Scene& s) {
        return std::count_if(s.layers.begin(),s.layers.end(),[](auto& l){return l.shade>0;});
    };
    check(shadowCount(dusk)>shadowCount(noon),"low sun cast no longer shadows");
    v.key('d',rgb);
    auto night=project(v.map,0,true,v.sky);
    auto warm=night.at({31,8});
    check(warm.detail==Detail::Window && (warm.color>>16)>(warm.color&255),"unlit tower");
    check((night.at({20,44}).color&255)>(night.at({20,44}).color>>16),"no moonlit foliage");
}

void weatherMotion() {
    // A green crown in Glyph fog should lose saturation while its silhouette
    // and terminal background survive. The Hybrid cell keeps its painted fill.
    Conditions fog;
    fog.weather=Weather::Fog;
    Light air(fog);
    Pixel pine{0x218860,Detail::Crown,{5,5}};
    lab::Cell mark{U'▲',pine.color,lab::clear};
    auto grey=air.air(mark,pine,{5,5},0,true);
    check(grey.glyph==mark.glyph && grey.bg==lab::clear &&
          ((grey.fg>>8)&255)-(grey.fg>>16)<90,"Glyph fog tint");
    lab::Cell painted{U'▲',pine.color,0x113344};
    auto hybrid=air.air(painted,pine,{5,5},0,false);
    check(hybrid.bg!=lab::clear && hybrid.fg!=grey.fg,"shared fog ink");
    View v;
    v.paused=true;
    for (auto w:{Weather::Rain,Weather::Fog,Weather::Snow,Weather::Wind}) {
        v.sky.weather=w;
        for (char mode:{'1','3'}) {
            v.key(mode,rgb);
            auto first=v.frame(rgb,84,37);
            v.advance();
            auto next=v.frame(rgb,84,37);
            View reference=v;
            reference.sky.weather=Weather::Clear;
            auto plainNext=reference.frame(rgb,84,37);
            reference.tick=0;
            auto plainFirst=reference.frame(rgb,84,37);
            int motion=0;
            for (int y=5;y<33;++y) for (int x=2;x<82;++x)
                motion+=!(first.at(x,y)==next.at(x,y)) && plainFirst.at(x,y)==plainNext.at(x,y);
            check(motion>0,"weather has no independent motion");
            for (int i=1;i<lab::period;++i) v.advance();
            check(first.cells==v.frame(rgb,84,37).cells,"weather loop changed");
        }
    }
    v.sky.season=Season::Winter;
    auto winter=project(v.map,v.tick,true,v.sky);
    auto frame=v.frame(rgb,84,37);
    int branches=0;
    for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
        auto& px=winter.at({x,y});
        if (px.detail!=Detail::Branch) continue;
        check(px.twigs && v.map.object(px.source)->kind==Kind::Oak,"orphan twig");
        if (winter.at({x,y^1}).raised()) continue;
        v.click(2+x,5+y/2,frame,rgb);
        check(v.focus==px.source,"winter branch picked wrong tree");
        v.reset();
        ++branches;
    }
    check(branches>0,"no winter branches");
}
} // namespace

int main() try {
    survey();
    frames();
    inspection();
    geometry();
    compositing();
    wildflowers();
    controls();
    conditions();
    dayCycle();
    weatherMotion();
    std::cout << "Survey, inspection, playback, fallback, compositing, flowers, contours and layer controls passed\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
