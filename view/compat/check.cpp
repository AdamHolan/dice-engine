#include "scenes.hpp"
#include <iostream>
#include <stdexcept>

namespace {
using namespace compat;
using namespace std;
using namespace lab;
using player::Viewer;
using player::Grid;

void check(bool ok,const char* message) {
    if (!ok) throw runtime_error(message);
}
string changed(string s,string_view before,string_view after) {
    auto pos=s.find(before);
    check(pos!=s.npos,"fixture mutation target missing");
    s.replace(pos,before.size(),after);
    return s;
}
string text(const Screen& s) {
    string result;
    for (auto c:s.cells) result+=c.glyph<128?char(c.glyph):' ';
    return result;
}
void layout(const Draft& mill,const Draft& wash) {
    check(mill.tactical && mill.areas.size()==3 && mill.links.size()==4,"mill layout");
    check(mill.entrances.size()==2 && mill.props.size()==5,"mill anchors");
    check(mill.entrances.at("Willowbank").square==Position{1,4} &&
          mill.entrances.at("Treedale South Gate").square==Position{8,4},"entrance position");
    check(mill.props.at("timber").square==Position{9,4} && mill.props.at("hook").square==Position{3,4} &&
          mill.props.at("gauge").square==Position{14,4} && mill.props.at("lamp").square==Position{13,5} &&
          mill.props.at("sluice").square==Position{11,4},"prop position");
    check(count(mill.terrain.begin(),mill.terrain.end(),'.')==62 &&
          mill.terrain[Position{11,3}.index()]=='#' && mill.terrain[Position{8,5}.index()]=='o',"terrain");
    check(!wash.tactical && wash.areas.size()==2 && wash.links.size()==2,"washhouse layout");
    check(wash.props.size()==4 && wash.entrances.size()==1,"washhouse anchors");
    for (auto& [id,p]:wash.props)
        check(!p.square && p.area=="wash-floor","invented washhouse square");
    check(!wash.entrances.at("Willowbank").square,"invented entry");
    cout<<"Two fixture layouts, 12 anchors and tactical terrain passed\n";
}

void routes(const Draft& mill,const Draft& wash) {
    auto closed=project(wash,example("wash"));
    auto open=project(wash,example("open"));
    check(closed.find("Linen store")==closed.npos && closed.find("linen-store")==closed.npos,
          "unobserved route escaped");
    auto known=player::decode(open);
    check(!known.board && known.area.name=="Wash floor" &&
          known.area.routes==vector<string>{"Linen store"},"observed opening");
    auto back=example("open");
    swap(back.area,back.routes[0]);
    check(player::decode(project(wash,back)).area.routes==vector<string>{"Wash floor"},"reverse link");
    auto area=player::decode(project(mill,example("channel")));
    check(!area.board && area.area.routes==vector<string>{"Covered walk","Inspection nook"},
          "area observation invented scale");
    auto revision=readDraft(Fixture::Washhouse,changed(source(Fixture::Washhouse),"Linen store","Other room"));
    check(project(revision,example("wash"))==closed &&
          project(revision,example("open"))!=open,"route disclosure");
    cout<<"Blocked, open, reverse and unscaled routes passed\n";
}

void compare(const Draft& mill) {
    auto near=example("mill"),far=example("far");
    auto original=project(mill,near);
    auto altered=changed(source(Fixture::Millrace),"\"kind\": \"wall\"","\"kind\": \"cover\"");
    altered=changed(altered,"Waterline gauge","Private canary");
    altered=changed(altered,"The city road","Second canary");
    auto variant=readDraft(Fixture::Millrace,altered);
    check(original==project(variant,near),"hidden fixture change affected output");
    auto known=project(mill,far),other=project(variant,far);
    check(known!=other && project(mill,near)==original,"reveal or replay");
    for (auto& s:{original,known,other}) {
        for (auto name:{"canary","Willowbank","hook","timber","covered-walk","npc:","scene_id","description"})
            check(s.find(name)==s.npos,"draft detail leaked");
    }
    int frames=0;
    for (auto size:{pair{42,18},pair{54,37},pair{68,37}}) {
        auto [w,h]=size;
        Grid grid(w,h);
        for (Caps caps:{Caps{true,Depth::RGB},Caps{false,Depth::Mono}}) for (char style:string("1234")) {
            Viewer before(player::decode(original)),after(player::decode(known)),changedView(player::decode(other));
            for (auto v:{&before,&after,&changedView}) v->key(style,caps);
            auto inspect=[&](Viewer& v,Position p,string_view label) {
                int x=grid.x+(p.x-1)*grid.w,y=grid.y+(p.y-1)*grid.h;
                auto out=v.frame(caps,w,h);
                check(grid.pick(x,y)==p,"incorrect inverse grid");
                v.click(x,y,out,caps);
                check(text(v.frame(caps,w,h)).find(label)!=string::npos,"incorrect inspection");
                v.key('c',caps);
            };
            auto s=before.frame(caps,w,h);
            check(text(s).find('@')!=string::npos && text(s).find('&')==string::npos,"incorrect player or actor");
            for (int y=0;y<player::height*grid.h;++y) for (int x=0;x<player::width*grid.w;++x) {
                Position p{x/grid.w+1,y/grid.h+1};
                if (!near.seen[p.index()])
                    check(s.at(grid.x+x,grid.y+y)==Cell{U' ',white,clear},"paint outside observation");
            }
            inspect(before,{8,5},"8,5   Low obstacle");
            inspect(before,{11,3},"11,3   Unknown");
            inspect(after,{11,3},"11,3   Wall");
            inspect(changedView,{11,3},"11,3   Low obstacle");
            inspect(after,{11,7},"11,7   Unknown");
            check(after.frame(caps,w,h).cells!=changedView.frame(caps,w,h).cells,"disclosure invisible");
            check(s.cells==before.frame(caps,w,h).cells,"pick changed map");
            ++frames;
        }
    }
    cout<<frames<<" style, size and terminal cases passed with 5 picks each and concealed edits\n";
}

void failures(const Draft& mill,const Draft& wash) {
    int cases=0;
    auto reject=[&](auto run) {
        try { run(); }
        catch (const invalid_argument&) { ++cases; return; }
        throw runtime_error("expected projection refusal");
    };
    for (auto [before,after]:initializer_list<pair<string,string>>{
        {"\"revision\": 1","\"revision\": 2"},{"\"feet_per_square\": 5","\"feet_per_square\": 10"},
        {"\"kind\": \"wall\"","\"kind\": \"wood\""},{"\"width\": 15","\"width\": 16"},
        {"\"x\": 9","\"x\": 12"},{"\"x\": 9","\"x\": 99"},
        {"\"x\": 9,",""},{"\"object\": \"hook\"","\"object\": \"timber\""},
        {"\"x\": 11","\"x\": 10"},{"\"x\": 1,","\"x\": 0,"}
    }) reject([&]{ readDraft(Fixture::Millrace,changed(source(Fixture::Millrace),before,after)); });
    auto e=example("mill");
    reject([&]{project(wash,e);});
    e.from=Position{8,5};
    reject([&]{project(mill,e);});
    e.from=Position{11,4};
    reject([&]{project(mill,e);});
    e=example("wash");
    e.from=Position{2,2};
    reject([&]{project(wash,e);});
    e=example("channel");
    e.seen[0]=true;
    reject([&]{project(mill,e);});
    e=example("channel");
    e.area="covered-walk";
    e.routes={"inspection-nook"};
    reject([&]{project(mill,e);});
    reject([&]{example("../fixtures/millrace.json");});
    cout<<cases<<" incompatible cases rejected\n";
}
} // namespace

int main() try {
    auto mill=readDraft(Fixture::Millrace,source(Fixture::Millrace));
    auto wash=readDraft(Fixture::Washhouse,source(Fixture::Washhouse));
    layout(mill,wash);
    routes(mill,wash);
    compare(mill);
    failures(mill,wash);
} catch (const exception& e) {
    cerr<<e.what()<<'\n';
    return 1;
}
