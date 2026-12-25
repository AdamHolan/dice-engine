#include "player.hpp"
#include <clocale>
#include <cwchar>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
using namespace player;
using namespace lab;
using namespace std;
constexpr Caps rgb{true,Depth::RGB},ascii{false,Depth::Mono};
void check(bool ok,const char* reason) {
    if (!ok) throw runtime_error(reason);
}

string read(const char* path) {
    ifstream f(path);
    check(bool(f),"missing fixture");
    return string(istreambuf_iterator<char>(f),{});
}
string replaceOne(string s,string_view before,string_view after) {
    auto i=s.find(before);
    check(i!=s.npos,"missing mutation target");
    s.replace(i,before.size(),after);
    return s;
}
string text(const Screen& s) {
    string result;
    for (auto c:s.cells) result+=c.glyph<128?char(c.glyph):' ';
    return result;
}
void keys(Viewer& v,string_view input,Caps caps=rgb) {
    for (char k:input) v.key(k,caps);
}

void invalid(const string& inn,const string& lane) {
    int cases=0;
    auto reject=[&](const string& data) {
        try { decode(data); }
        catch (const invalid_argument&) { ++cases; return; }
        throw runtime_error("accepted invalid snapshot");
    };
    reject("");
    reject("{}");
    reject(string(65537,' ')+inn);
    reject(inn+string(1,0));
    reject(inn+" false");
    reject(lane.substr(0,lane.size()/2));
    for (auto [a,b]:initializer_list<pair<string,string>>{
        {"\"version\": 1","\"version\": 2"},{"\"player\"","\"gm\""},{"\"player\"","\"npc:scout\""},
        {"\"player\"","\"player\",\"observer\":\"player\""},
        {"\"player\"","\"player\",\"private\":{}"},
        {"\"character\":","\"terrain\":[],\"character\":"},
        {"\"vocation\":","\"catalogName\":\"hidden\",\"vocation\":"},
        {"\"visible\":","\"exits\":[],\"visible\":"},
        {"\"appearance\":","\"id\":\"hidden\",\"appearance\":"},
        {"\"appearance\":","\"appearance\":\"other\",\"appearance\":"},
        {"[8,7]","[0,7]"},{"[8,7]","[16,1]"},{"[5,4]","[5,10]"},
        {"[5,4]","[8,7]"},{"[5,4]","[5,4,1]"},{"[5,4]","[5.0,4]"},
        {"[5,4]","[5,\"4\"]"},{"\"creature\"","null"},
        {"\"creature\"}","\"creature\"},{\"at\":[5,4],\"appearance\":\"other\"}"},
        {"\"round\": 3","\"round\": 3,\"lastSeen\":[{\"at\":[2,1],\"round\":4}]"},
        {"##fff","##@ff"},{"##fff","##ff"},{"##fff","##ffff"},
        {"Aldric Vale","\\u001b[2J"},{"Aldric Vale","X\\u0000Y"},
        {"Aldric Vale","\\n"},{"Aldric Vale","123456789012345"},
        {"\"hp\": 32","\"hp\": 40"},{"\"hp\": 32","\"hp\": -1"},
        {"Longsword","Chain mail"},{"At hip","123456789"},{"At hip\",",""},
        {"Athletics","1234567890123456"}
    }) {
        reject(replaceOne(inn,a,b));
    }
    reject(replaceOne(lane,"\"area\":","\"from\":[3,4],\"area\":"));
    reject(replaceOne(lane,"\"Bridge\"","\"Bakery\""));
    reject(replaceOne(lane,"\"Bridge\"","\"Mill Lane\""));
    reject(replaceOne(lane,"\"routes\":","\"terrain\":[],\"routes\":"));
    cout<<cases<<" invalid snapshots rejected\n";
}

// Synthetic producer, linked only into the check executable. No private
// field or visibility mask goes to the viewer.
struct Candidate {
    char surface;
    string appearance,item;
    int x;
};
const Candidate revealed{'+',"raven","Rune blade",14};
string publish(string s,const Candidate& change,bool reveal) {
    string row="?#......====???";
    row[12]=reveal ? change.surface:'?';
    s=replaceOne(s,"?#......====???",row);
    if (reveal) {
        s=replaceOne(s,"??##fff#####???","??##fff#######?");
        s=replaceOne(s,"?#..........???","?#.............");
    }
    string visible="\"creature\"}";
    if (reveal) visible+=",{\"at\":["+to_string(change.x)+",2],\"appearance\":\""+change.appearance+"\"}";
    s=replaceOne(s,"\"creature\"}",visible);
    return replaceOne(s,"Longsword",reveal?change.item:"Longsword");
}

void same(const Screen& a,const Screen& b,Caps caps) {
    check(a.cells==b.cells && a.buttons.size()==b.buttons.size(),"hidden screen difference");
    for (auto button:a.buttons)
        for (int i=0;i<button.length;++i)
            check(b.hit(button.x+i,button.y)==button.key,"hidden pick difference");
    check(paint(a,nullptr,caps.depth)==paint(b,nullptr,caps.depth),"hidden terminal difference");
    for (auto c:a.cells) check(wcwidth(c.glyph)==1 && (rich(caps) || c.glyph<128),"cell width");
}

void privacy(const string& inn) {
    Candidate one{'#',"creature","Old sword",13};
    auto& two=revealed;
    string a=publish(inn,one,false),b=publish(inn,two,false);
    check(a==b && a==inn,"producer leaked concealed information");
    // Different authorized tracking facts must also leave current sightings unchanged.
    b=replaceOne(b,"\"visible\":",R"("located":[[13,2]],"lastSeen":[{"at":[14,2],"round":2}],"visible":)");
    auto original=decode(a),tracked=decode(b);
    int frames=0;
    for (auto caps:{rgb,ascii}) for (auto [w,h]:{pair{42,18},pair{54,37},pair{82,38}}) {
        Grid g(w,h);
        for (char mode:string("567")) for (char style:string("1234")) {
            Viewer first(original),second(tracked);
            for (auto v:{&first,&second}) { v->key(mode,caps); v->key(style,caps); }
            for (string_view command:{"",".","s","v\r","k","^^\r","i","v\r","i","?","?",">>","c"}) {
                keys(first,command,caps); keys(second,command,caps);
                auto screen=first.frame(caps,w,h);
                same(screen,second.frame(caps,w,h),caps);
                if (command.empty()) {
                    for (int y=0;y<height*g.h;++y) for (int x=0;x<width*g.w;++x) {
                        Position p{x/g.w+1,y/g.h+1};
                        if (original.board->at(p).surface=='?')
                            check(screen.at(g.x+x,g.y+y)==Cell{U' ',white,clear},"unknown square painted");
                    }
                    check(text(screen).find('&')!=string::npos && text(screen).find('@')!=string::npos,"lost tokens");
                }
                ++frames;
            }
        }
    }
    Viewer wall(decode(publish(inn,one,true))),door(decode(publish(inn,two,true)));
    Grid g(54,37);
    for (char style:string("234")) {
        wall.key(style,rgb); door.key(style,rgb);
        auto w=wall.frame(rgb,54,37),d=door.frame(rgb,54,37);
        check(w.cells!=d.cells,"reveal ineffective");
        int x=g.x+12*g.w,y=g.y+2*g.h;
        check(g.pick(x,y)==Position{13,3},"wrong square");
        wall.click(x,y,w,rgb); door.click(x,y,d,rgb);
        check(text(wall.frame(rgb,54,37)).find("13,3   Wall")!=string::npos,"wall misplaced");
        check(text(door.frame(rgb,54,37)).find("13,3   Door")!=string::npos,"door misplaced");
        door.click(g.x+13*g.w,g.y+g.h,d,rgb);
        check(text(door.frame(rgb,54,37)).find("14,2   raven")!=string::npos,"appearance misplaced");
        keys(wall,"c"); keys(door,"c");
    }
    keys(wall,"i"); keys(door,"i");
    check(text(wall.frame(rgb,54,37)).find("Old sword")!=string::npos &&
          text(door.frame(rgb,54,37)).find("Rune blade")!=string::npos,"sheet reveal");
    cout<<frames<<" map, sheet, hit and ANSI comparisons passed with reveal controls\n";
}

void observations(const string& inn,const string& lane) {
    Viewer v(decode(inn));
    auto frame=[&](){return v.frame(rgb,54,37);};
    auto start=frame();
    v.advance(); v.advance(); v.advance();
    check(start.cells!=frame().cells,"hearth frozen");
    for (int i=3;i<period;++i) v.advance();
    same(start,frame(),rgb);
    keys(v,"k^^\r");
    check(text(frame()).find("Chain mail makes quiet")!=string::npos,"skill detail");
    v.advance(); keys(v,"k");
    same(start,frame(),rgb);
    Grid g(54,37);
    v.click(g.x+4*g.w,g.y+3*g.h,start,rgb);
    check(text(frame()).find("5,4   creature")!=string::npos,"appearance");
    v.click(g.x,g.y,start,rgb);
    check(text(frame()).find("1,1   Unknown")!=string::npos,"unexpected inspection");
    keys(v,"c");
    v.click(g.x+7*g.w,g.y+6*g.h,start,rgb);
    check(text(frame()).find("Hit points")!=string::npos,"player pick");
    check(text(v.frame(rgb,41,17)).find("42 x 18")!=string::npos,"resize");

    auto noTerrain=inn;
    noTerrain.erase(noTerrain.find("\"terrain\""),noTerrain.find("\"character\"")-noTerrain.find("\"terrain\""));
    Viewer bare(decode(noTerrain));
    keys(bare,"7");
    int marks=0;
    for (auto c:bare.frame(rgb,54,37).cells) if (c.glyph!=' ' || c.bg!=clear) ++marks;
    check(marks==2,"invented geometry");
    Viewer area(decode(lane));
    keys(area,"6");
    auto links=text(area.frame(rgb,42,18));
    for (auto word:{"Mill Lane","Bakery","Copper Finch","Bridge","Emberford","HP 9/12"})
        check(links.find(word)!=string::npos,"missing route or current area");
    keys(area,"7i\r");
    auto sheet=text(area.frame(rgb,42,18));
    check(sheet.find("Wren")!=string::npos && sheet.find("damp")!=string::npos &&
          sheet.find("Aldric")==string::npos,"wrong character");
    Viewer empty(decode(replaceOne(lane,R"(["Cloak","Worn","1","The hem is still damp."])","")));
    keys(empty,"i^v\r");
    check(text(empty.frame(rgb,42,18)).find("Cloak")==string::npos,"inventory fallback");
    for (int w=minCols;w<=256;++w) for (int h=minRows;h<=128;++h) {
        Grid grid(w,h);
        check(grid.x>=0 && grid.y>=5 && grid.x+grid.w*width<=w && grid.y+grid.h*height<h &&
              grid.pick(grid.x,grid.y)==Position{1,1} && !grid.pick(grid.x-1,grid.y),"grid bounds");
    }
    cout<<"Route-only, no terrain, empty inventory, inspection, resize and replay passed\n";
}
} // namespace

int main(int argc,char** argv) try {
    setlocale(LC_CTYPE,"C.UTF-8");
    auto inn=read("snapshot/inn.json"),lane=read("snapshot/lane.json");
    if (argc==2 && string_view(argv[1])=="--revealed") {
        auto example=publish(inn,revealed,true);
        decode(example);
        cout<<example;
        return 0;
    }
    invalid(inn,lane);
    privacy(inn);
    observations(inn,lane);
} catch (const exception& e) {
    cerr<<e.what()<<'\n';
    return 1;
}
