#include "player.hpp"
#include <sqlite3.h>
#include <fstream>
#include <map>
#include <memory>
#include <stdexcept>

namespace player {
namespace {
using namespace std;
constexpr int limit=65536;
void require(bool ok) {
    if (!ok) throw invalid_argument("Invalid player snapshot");
}

// Use the engine's SQLite dependency only for JSON decoding, in memory.
// Walk the tree once so duplicates and unconsumed keys cannot be hidden
// behind a successful path lookup.
struct Node {
    string type,value;
    map<string,Node> members;
    vector<Node> elements;
    const Node& get(const string& key) const {
        auto it=members.find(key);
        require(it!=members.end());
        return it->second;
    }
    void keys(initializer_list<string_view> allowed) const {
        require(type=="object");
        for (auto& item:members)
            require(find(allowed.begin(),allowed.end(),item.first)!=allowed.end());
    }
    const vector<Node>& list(size_t max) const {
        require(type=="array" && elements.size()<=max);
        return elements;
    }
    string text(size_t max,bool empty=false) const {
        require(type=="text" && value.size()<=max && (empty || value.find_first_not_of(' ')!=string::npos));
        for (unsigned char c:value) require(c>=32 && c<127);
        return value;
    }
    int number(int low,int high) const {
        require(type=="integer" && value.size()<=9);
        int result=stoi(value);
        require(result>=low && result<=high);
        return result;
    }
};

Node parse(string_view data) {
    require(!data.empty() && data.size()<=limit && data.find('\0')==data.npos &&
            data.find("\\u0000")==data.npos);
    sqlite3* raw=nullptr;
    int rc=sqlite3_open(":memory:",&raw);
    unique_ptr<sqlite3,decltype(&sqlite3_close)> db(raw,sqlite3_close);
    require(rc==SQLITE_OK);
    sqlite3_stmt* stmt=nullptr;
    require(sqlite3_prepare_v2(raw,
        "SELECT id,parent,key,type,atom FROM json_tree(CASE WHEN json_valid(?1) THEN ?1 END)",
        -1,&stmt,nullptr)==SQLITE_OK);
    unique_ptr<sqlite3_stmt,decltype(&sqlite3_finalize)> query(stmt,sqlite3_finalize);
    require(sqlite3_bind_text(stmt,1,data.data(),int(data.size()),SQLITE_STATIC)==SQLITE_OK);
    Node root;
    // Only the current path is retained. Adding a sibling may move earlier
    // vector elements, but their pointers have already been popped.
    vector<pair<int,Node*>> path;
    auto column=[&](int i) {
        auto p=sqlite3_column_text(stmt,i);
        require(p!=nullptr);
        return string(reinterpret_cast<const char*>(p),sqlite3_column_bytes(stmt,i));
    };
    while ((rc=sqlite3_step(stmt))==SQLITE_ROW) {
        Node* n=&root;
        if (sqlite3_column_type(stmt,1)!=SQLITE_NULL) {
            int parent=sqlite3_column_int(stmt,1);
            while (!path.empty() && path.back().first!=parent) path.pop_back();
            require(!path.empty() && path.size()<8);
            auto& up=*path.back().second;
            if (up.type=="object") {
                auto inserted=up.members.try_emplace(column(2));
                require(inserted.second);
                n=&inserted.first->second;
            } else {
                require(up.type=="array" && up.elements.size()<width*height);
                n=&up.elements.emplace_back();
            }
        }
        n->type=column(3);
        if (n->type=="text" || n->type=="integer") n->value=column(4);
        else require(n->type=="object" || n->type=="array");
        path.emplace_back(sqlite3_column_int(stmt,0),n);
    }
    require(rc==SQLITE_DONE && root.type=="object");
    return root;
}

Position point(const Node& n) {
    auto& a=n.list(2);
    require(a.size()==2);
    return {a[0].number(1,width),a[1].number(1,height)};
}

Board grid(const Node& root,const Node& obs) {
    obs.keys({"from","round","visible","located","lastSeen"});
    Board b{point(obs.get("from")),obs.get("round").number(1,999999),{}};
    if (root.members.count("terrain")) {
        auto& rows=root.get("terrain").list(height);
        require(rows.size()==height);
        int index=0;
        for (auto& row:rows) {
            string line=row.text(width);
            require(line.size()==width);
            for (char ch:line) {
                require(string_view("?.#+o~rfT=").find(ch)!=string_view::npos);
                b.squares[index++].surface=ch;
            }
        }
    }
    for (auto& sight:obs.get("visible").list(width*height)) {
        sight.keys({"at","appearance"});
        Position p=point(sight.get("at"));
        auto& target=b.squares[p.index()];
        require(!(p==b.from) && target.appearance.empty());
        target.appearance=sight.get("appearance").text(24);
    }
    // The observation can include tracking evidence. Neither kind of
    // evidence is permission to place a currently visible actor.
    if (obs.members.count("located"))
        for (auto& p:obs.get("located").list(width*height)) point(p);
    if (obs.members.count("lastSeen"))
        for (auto& t:obs.get("lastSeen").list(width*height)) {
            t.keys({"at","round"});
            point(t.get("at"));
            t.get("round").number(1,b.round);
        }
    return b;
}

menus::Card character(const Node& n) {
    n.keys({"name","vocation","hp","max_hp","armor_class","status","skills","inventory"});
    menus::Card card;
    card.name=n.get("name").text(14);
    card.vocation=n.get("vocation").text(14);
    int maximum=n.get("max_hp").number(1,999);
    string hp=to_string(n.get("hp").number(0,maximum))+"/"+to_string(maximum);
    string ac=to_string(n.get("armor_class").number(0,99));
    card.hp="HP "+hp;
    card.ac="AC "+ac;
    card.pages[0]={{"Hit points","",hp,"Current / maximum"},{"Armor class","",ac,"Current armor class"}};
    const char* names[]={"status","skills","inventory"};
    for (int page=0;page<3;++page) {
        auto& dest=card.pages[page];
        for (auto& tuple:n.get(names[page]).list(64)) {
            auto& f=tuple.list(4);
            require(f.size()==4);
            menus::Row row{f[0].text(page==2?12:15),f[1].text(8,true),f[2].text(8),f[3].text(38)};
            require(row.label.size()+row.value.size()<=20);
            require(none_of(dest.begin(),dest.end(),[&](auto& x){return x.label==row.label;}));
            row.group=page==0 && dest.size()==2;
            dest.push_back(move(row));
        }
    }
    return card;
}
} // namespace

Snapshot decode(std::string_view data) {
    auto root=parse(data);
    root.keys({"version","observer","place","character","observation","terrain","marks"});
    root.get("version").number(1,1);
    require(root.get("observer").text(6)=="player");
    Snapshot result;
    result.place=root.get("place").text(18);
    result.card=character(root.get("character"));
    auto& obs=root.get("observation");
    if (obs.members.count("from")) result.board=grid(root,obs);
    else {
        require(!root.members.count("terrain"));
        obs.keys({"area","routes"});
        auto& area=result.area;
        area.name=obs.get("area").text(24);
        for (auto& dest:obs.get("routes").list(10)) {
            auto name=dest.text(24);
            require(name!=area.name && std::find(area.routes.begin(),area.routes.end(),name)==area.routes.end());
            area.routes.push_back(name);
        }
    }
    if (root.members.count("marks")) {
        const auto& entries=root.get("marks").list(maxMarks);
        result.marks.reserve(entries.size());
        for (const auto& entry:entries) {
            const auto& fields=entry.list(4);
            require(fields.size()==(result.board?4:2));
            auto kind=fields[0].text(1);
            require(kind=="p" || kind=="e");
            auto& mark=result.marks.emplace_back();
            mark.entrance=kind=="e";
            if (result.board) {
                Position p{fields[1].number(1,width),fields[2].number(1,height)};
                mark.square=static_cast<uint8_t>(p.index());
            }
            auto label=fields.back().text(sizeof(mark.label)-1);
            copy(label.begin(),label.end(),mark.label);
        }
    }
    return result;
}

Snapshot load(const char* path) {
    std::ifstream in(path,std::ios::binary);
    std::string text(limit+1,'\0');
    in.read(text.data(),text.size());
    require(in.eof() && !in.bad() && in.gcount()<=limit);
    text.resize(in.gcount());
    return decode(text);
}
} // namespace player
