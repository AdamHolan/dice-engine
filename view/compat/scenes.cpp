#include "scenes.hpp"
#include <sqlite3.h>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace compat {
using namespace std;
using player::width;
using player::height;
namespace {
void require(bool ok) {
    if (!ok) throw invalid_argument("Unsupported fixture or observation");
}

string readFile(const char* path) {
    ifstream in(path);
    require(bool(in));
    return string(istreambuf_iterator<char>(in),{});
}

// Query the small public fixtures directly. The native scene importer owns
// full validation. Check just the assumptions needed by this comparison.
struct Json {
    unique_ptr<sqlite3,decltype(&sqlite3_close)> db{nullptr,sqlite3_close};
    explicit Json() {
        sqlite3* raw=nullptr;
        int rc=sqlite3_open(":memory:",&raw);
        db.reset(raw);
        require(rc==SQLITE_OK);
    }
    template<class F>
    void query(const char* sql,initializer_list<string_view> args,F row) const {
        sqlite3_stmt* raw=nullptr;
        require(sqlite3_prepare_v2(db.get(),sql,-1,&raw,nullptr)==SQLITE_OK);
        unique_ptr<sqlite3_stmt,decltype(&sqlite3_finalize)> stmt(raw,sqlite3_finalize);
        int i=0;
        for (auto arg:args)
            require(sqlite3_bind_text(raw,++i,arg.data(),int(arg.size()),SQLITE_TRANSIENT)==SQLITE_OK);
        int rc;
        while ((rc=sqlite3_step(raw))==SQLITE_ROW) row(raw);
        require(rc==SQLITE_DONE);
    }
};
string text(sqlite3_stmt* row,int i) {
    require(sqlite3_column_type(row,i)==SQLITE_TEXT);
    auto p=sqlite3_column_text(row,i);
    require(p && *p);
    return string(reinterpret_cast<const char*>(p),sqlite3_column_bytes(row,i));
}
int number(sqlite3_stmt* row,int i,int bound) {
    require(sqlite3_column_type(row,i)==SQLITE_INTEGER);
    auto n=sqlite3_column_int64(row,i);
    require(n>=1 && n<=bound);
    return int(n);
}
Position point(sqlite3_stmt* row,int i) {
    return {number(row,i,width),number(row,i+1,height)};
}
bool inside(Position p) {
    return p.x>=1 && p.x<=width && p.y>=1 && p.y<=height;
}
string quotedName(const string& name) {
    // Keep the same printable ASCII limit as the V1 decoder.
    string s="\"";
    for (unsigned char c:name) {
        require(c>=32 && c<127);
        if (c=='"' || c=='\\') s+='\\';
        s+=char(c);
    }
    return s+'"';
}
} // namespace

string source(Fixture f) {
    return readFile(f==Fixture::Millrace ? "../fixtures/millrace.json":"../fixtures/washhouse.json");
}

Draft readDraft(Fixture f,const string& input) {
    Draft d;
    d.terrain.fill('?');
    Json json;
    json.query("SELECT ?1->>'schema_version',?1->>'scene_id',?1->>'revision',"
               "?1->>'$.layout.tactical.width',?1->>'$.layout.tactical.height',"
               "?1->>'$.layout.tactical.feet_per_square',json_type(?1,'$.layout.tactical')",
               {input},[&](auto row){
        number(row,0,1);
        require(text(row,1)==(f==Fixture::Millrace?"south-road-millrace":"willowbank-washhouse"));
        number(row,2,1);
        d.tactical=sqlite3_column_type(row,6)!=SQLITE_NULL;
        require(d.tactical==(f==Fixture::Millrace));
        if (d.tactical) require(number(row,3,width)==width && number(row,4,height)==height &&
                               number(row,5,5)==5);
    });
    json.query("SELECT value->>'id',value->>'name',value->>'x',value->>'y',"
               "value->>'width',value->>'height' FROM json_each(?1,'$.layout.areas')",
               {input},[&](auto row){
        string id=text(row,0);
        require(d.areas.emplace(id,text(row,1)).second);
        auto p=point(row,2);
        int w=number(row,4,width),h=number(row,5,height);
        require(inside({p.x+w-1,p.y+h-1}));
        for (int y=p.y;y<p.y+h;++y) for (int x=p.x;x<p.x+w;++x) {
            int index=Position{x,y}.index();
            require(d.owner[index].empty());
            d.owner[index]=id;
            // A diagram's rectangles have no implied scale.
            if (d.tactical) d.terrain[index]='.';
        }
    });
    require(!d.areas.empty());
    json.query("SELECT value->>'from',value->>'to' FROM json_each(?1,'$.layout.links')",
               {input},[&](auto row){
        string a=text(row,0),b=text(row,1);
        require(a!=b && d.areas.count(a) && d.areas.count(b));
        require(d.links.emplace(a,b).second && d.links.emplace(b,a).second);
    });
    json.query("SELECT value->>'kind',value->>'x',value->>'y' FROM json_each(?1,'$.layout.tactical.features')",
               {input},[&](auto row){
        char& cell=d.terrain[point(row,1).index()];
        string kind=text(row,0);
        require(cell=='.' && (kind=="wall" || kind=="cover"));
        cell=kind=="wall"?'#':'o';
    });
    json.query("SELECT 0,value->>'destination',value->>'area',value->>'x',value->>'y'"
               " FROM json_each(?1,'$.layout.entrances') UNION ALL"
               " SELECT 1,value->>'object',value->>'area',value->>'x',value->>'y'"
               " FROM json_each(?1,'$.layout.placements')",{input},[&](auto row){
        bool prop=sqlite3_column_int(row,0);
        Anchor a{text(row,2),{}};
        require(d.areas.count(a.area));
        if (d.tactical || sqlite3_column_type(row,3)!=SQLITE_NULL || sqlite3_column_type(row,4)!=SQLITE_NULL) {
            a.square=point(row,3);
            int index=a.square->index();
            require(d.owner[index]==a.area);
            if (d.tactical) require(d.terrain[index]=='.' || (prop && d.terrain[index]=='o'));
        }
        require((prop?d.props:d.entrances).emplace(text(row,1),a).second);
    });
    set<string> objects;
    json.query("SELECT value->>'id' FROM json_each(?1,'$.objects')",{input},[&](auto row){
        auto id=text(row,0);
        require(d.props.count(id) && objects.insert(id).second);
    });
    require(objects.size()==d.props.size());
    return d;
}

Example example(string_view name) {
    // These route lists represent separate observations. A draft link
    // alone never establishes that a blocked passage has opened.
    if (name=="wash") return {Fixture::Washhouse,"wash-floor",{},{}};
    if (name=="open") return {Fixture::Washhouse,"wash-floor",{"linen-store"},{}};
    if (name=="channel") return {Fixture::Millrace,"side-channel",{"covered-walk","inspection-nook"},{}};
    require(name=="mill" || name=="far" || name=="quiet");
    Example e{Fixture::Millrace,"covered-walk",{},Position{1,4}};
    // Explicit synthetic observations, independent of area bounds, light,
    // line of sight and terrain. The engine must supply these facts in play.
    for (int y=3;y<=6;++y) for (int x=1;x<=(name=="far"?14:10);++x)
        e.seen[Position{x,y}.index()]=true;
    return e;
}

static string document(const Draft& d,const Example& e,const string& marks) {
    require(d.tactical==(e.fixture==Fixture::Millrace) && d.areas.count(e.area));
    string observation,terrain;
    if (e.from) {
        require(d.tactical && inside(*e.from) && e.routes.empty());
        int start=e.from->index();
        require(d.owner[start]==e.area && d.terrain[start]=='.');
        observation="{\"from\":["+to_string(e.from->x)+","+to_string(e.from->y)+"],\"round\":1,\"visible\":[]}";
        terrain=",\"terrain\":[";
        for (int y=0;y<height;++y) {
            string line(width,'?');
            for (int x=0;x<width;++x) {
                int index=y*width+x;
                if (!e.seen[index]) continue;
                require(d.terrain[index]!='?');
                line[x]=d.terrain[index];
            }
            if (y) terrain+=',';
            terrain+=quotedName(line);
        }
        terrain+=']';
    } else {
        require(none_of(e.seen.begin(),e.seen.end(),[](bool b){return b;}));
        observation="{\"area\":"+quotedName(d.areas.at(e.area))+",\"routes\":[";
        for (auto& dest:e.routes) {
            require(d.links.count({e.area,dest}));
            if (observation.back()!='[') observation+=',';
            observation+=quotedName(d.areas.at(dest));
        }
        observation+="]}";
    }
    // Explicit public aliases and Wren's synthetic card. No generic draft
    // fields, descriptions, IDs, or visibility masks cross.
    string doc;
    Json{}.query("SELECT json_patch(json_object('version',1,'observer','player','place',?1,"
                 "'character',json_extract(?2,'$.character')),?3)",
                 {e.fixture==Fixture::Millrace?"South Road":"Washhouse",readFile("snapshot/lane.json"),
                  "{\"observation\":"+observation+terrain+marks+"}"},[&](auto row){doc=text(row,0);});
    player::decode(doc);
    return doc;
}

string project(const Draft& d,const Example& e) {
    return document(d,e,{});
}

string marked(const Draft& d,string_view name) {
    const auto e=example(name);
    // Only these explicit synthetic disclosures may resolve a placement.
    // Never enumerate all objects within the terrain mask or read draft prose.
    string marks;
    auto add=[&](const string& id,const string& label,bool entrance=false) {
        const auto& anchors=entrance?d.entrances:d.props;
        auto found=anchors.find(id);
        require(found!=anchors.end());
        const auto& a=found->second;
        if (!marks.empty()) marks+=',';
        marks+=entrance?"[\"e\",":"[\"p\",";
        if (e.from) {
            require(a.square && inside(*a.square) && e.seen[a.square->index()]);
            require(d.owner[a.square->index()]==a.area);
            marks+=to_string(a.square->x)+","+to_string(a.square->y)+",";
        } else require(a.area==e.area);
        marks+=quotedName(label)+"]";
    };
    if (e.fixture==Fixture::Washhouse) {
        add("cabinet","Oak cabinet");
        add("candle","Candle");
        add("Willowbank","Willowbank",true);
    } else {
        if (e.from) {
            if (name!="quiet") add("hook","Iron hook");
            add("Treedale South Gate","Treedale South Gate",true);
            add("timber","Loose timber");
            add("Willowbank","Willowbank",true);
        }
        if (name=="far" || name=="channel") {
            add("sluice","Sluice handle");
            add("lamp","Oil lamp");
            add("gauge","Waterline gauge");
        }
    }
    return document(d,e,",\"marks\":["+marks+"]");
}

void report() {
    for (auto fixture:{Fixture::Millrace,Fixture::Washhouse}) {
        auto d=readDraft(fixture,source(fixture));
        cout<<(d.tactical?"Millrace   15 x 9, five-foot squares":"Washhouse  area diagram")<<"\n"
            <<"  Areas "<<d.areas.size()<<"   Links "<<d.links.size()/2<<"   Entrances "
            <<d.entrances.size()<<"   Props "<<d.props.size()<<"\n";
        if (d.tactical) {
            cout<<"  V1 terrain   "<<count(d.terrain.begin(),d.terrain.end(),'.')<<" open, "
                <<count(d.terrain.begin(),d.terrain.end(),'#')<<" wall, "
                <<count(d.terrain.begin(),d.terrain.end(),'o')<<" cover\n";
            auto cells=d.terrain;
            vector<string> labels;
            for (auto anchors:{&d.entrances,&d.props}) for (auto& [name,a]:*anchors) {
                auto p=*a.square;
                char mark=char('A'+labels.size());
                cells[p.index()]=mark;
                labels.push_back(string(1,mark)+"  "+name+" ("+to_string(p.x)+","+to_string(p.y)+")");
            }
            cout<<"\n    123456789012345   Placements absent from V1\n";
            for (int y=0;y<height;++y) {
                cout<<" "<<y+1<<"  ";
                for (int x=0;x<width;++x) {
                    char c=cells[y*width+x];
                    cout<<(c=='?'?' ':c);
                }
                if (y<int(labels.size())) cout<<"   "<<labels[y];
                cout<<'\n';
            }
        } else {
            for (auto& [name,a]:d.props) cout<<"  "<<d.areas.at(a.area)<<"   "<<name<<"\n";
            cout<<"  V1 can show observed connections. No measured squares.\n";
        }
    }
}
} // namespace compat
