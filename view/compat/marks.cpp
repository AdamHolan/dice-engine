#include "scenes.hpp"
#include <iostream>
#include <stdexcept>

namespace {
using namespace compat;
using namespace lab;
using namespace std;
using player::Viewer;
using player::Grid;
using player::decode;
constexpr Caps rgb{true,Depth::RGB};

void check(bool ok,const char* why) {
    if (!ok) throw runtime_error(why);
}
template<class F> void reject(F f) {
    try { f(); }
    catch (const invalid_argument&) { return; }
    throw runtime_error("invalid disclosure accepted");
}
string text(const Screen& s) {
    string result;
    for (auto c:s.cells) result+=c.glyph<128?char(c.glyph):' ';
    return result;
}
bool has(const Screen& s,string_view word) {
    return text(s).find(word)!=string::npos;
}
void same(const Screen& a,const Screen& b,Caps caps) {
    check(a.cells==b.cells && paint(a,nullptr,caps.depth)==paint(b,nullptr,caps.depth),"frame changed");
    for (int y=0;y<a.rows;++y) for (int x=0;x<a.cols;++x)
        check(a.hit(x,y)==b.hit(x,y),"hit changed");
}
string attach(string doc,string entries) {
    doc.pop_back();
    return doc+",\"marks\":["+entries+"]}";
}
// Independent, full-coordinate reference. No packing or draft lookups.
struct Reference {
    int x,y;
    bool entrance;
    char label[25];
};
void reference(const player::Snapshot& s,initializer_list<Reference> expected) {
    check(s.marks.size()==expected.size(),"wrong number of marks");
    size_t i=0;
    for (auto& item:expected) {
        const auto& m=s.marks[i++];
        bool area=m.square==player::areaOnly;
        check(area==!s.board && (area?0:1+m.square%player::width)==item.x &&
              (area?0:1+m.square/player::width)==item.y && m.entrance==item.entrance &&
              string_view(m.label)==item.label,"lost placement, order, role or label");
    }
}
void disclosure(const Draft& mill,const Draft& wash) {
    auto quiet=marked(mill,"quiet"),known=marked(mill,"mill");
    auto moved=mill;
    moved.props.at("hook").square=Position{4,4};
    check(quiet==marked(moved,"quiet") && quiet.find("hook")==string::npos,"concealed hook");
    check(known!=marked(moved,"mill") && known==marked(mill,"mill"),"correction or replay");
    check(known==attach(project(mill,example("mill")),
        R"(["p",3,4,"Iron hook"],["e",8,4,"Treedale South Gate"],["p",9,4,"Loose timber"],["e",1,4,"Willowbank"])"),
        "ordered projection");
    check(marked(wash,"wash")==attach(project(wash,example("wash")),
        R"(["p","Oak cabinet"],["p","Candle"],["e","Willowbank"])"),"area disclosure");
    auto far=decode(marked(mill,"far")),channel=decode(marked(mill,"channel"));
    reference(far,{{3,4,false,"Iron hook"},{8,4,true,"Treedale South Gate"},
                   {9,4,false,"Loose timber"},{1,4,true,"Willowbank"},{11,4,false,"Sluice handle"},
                   {13,5,false,"Oil lamp"},{14,4,false,"Waterline gauge"}});
    reference(decode(marked(wash,"wash")),{{0,0,false,"Oak cabinet"},{0,0,false,"Candle"},
                                          {0,0,true,"Willowbank"}});
    cout<<"Reference and decoded bytes per entry: "<<sizeof(Reference)<<" / "<<sizeof(player::Mark)<<'\n';
    check(far.marks.size()==7 && !channel.board && channel.marks.size()==3,"channel disclosure");
    for (int i=0;i<3;++i) {
        const auto& detail=far.marks[4+i];
        check(string_view(detail.label)==channel.marks[i].label &&
              channel.marks[i].square==player::areaOnly && !detail.entrance,"area precision");
    }
    auto missing=mill;
    missing.props.erase("hook");
    check(quiet==marked(missing,"quiet"),"resolved concealed anchor");
    reject([&]{marked(missing,"mill");});
    missing=mill;
    missing.props.at("hook").square=Position{12,4};
    reject([&]{marked(missing,"mill");});
    reject([&]{marked(missing,"far");});
    missing=wash;
    missing.props.at("cabinet").area="linen-store";
    reject([&]{marked(missing,"wash");});
    cout<<"Exact ordered disclosures, concealed edits, corrections and stale references passed\n";
}

void boards(const Draft& mill) {
    const auto doc=marked(mill,"mill"),quiet=marked(mill,"quiet");
    auto moved=mill;
    moved.props.at("hook").square=Position{4,4};
    const auto corrected=marked(moved,"mill");
    int cases=0;
    for (auto [w,h]:{pair{42,18},pair{54,37},pair{68,37},pair{96,45}})
    for (Caps caps:{rgb,Caps{true,Depth::Indexed},Caps{false,Depth::Mono}})
    for (char style:string("1234")) {
        Viewer v(decode(doc)),hidden(decode(quiet)),after(decode(corrected));
        auto frame=[&](Viewer& viewer){return viewer.frame(caps,w,h);};
        Grid g(w,h);
        int x=g.x+g.w/2,y=g.y+3*g.h+g.h/2;
        bool symbols=rich(caps) && style!='4';
        for (auto viewer:{&v,&hidden,&after}) viewer->key(style,caps);
        auto first=frame(v);
        check(paint(first,&first,caps.depth).empty(),"unchanged frame emitted bytes");
        check(first.at(x,y).glyph=='@' && first.at(x-1,y).glyph==(symbols?U'∩':U']'),"occupied entry");
        check(first.at(x+2*g.w,y).glyph==(symbols?U'◆':U'*'),"prop symbol");
        check(first.at(x+7*g.w,y).glyph==(symbols?U'∩':U']'),"entrance symbol");
        auto before=frame(hidden);
        int differences=0;
        for (size_t i=0;i<first.cells.size();++i) differences+=!(first.cells[i]==before.cells[i]);
        check(differences==1 && first.at(x+2*g.w,y).bg==before.at(x+2*g.w,y).bg,"terrain changed");
        for (auto viewer:{&v,&hidden,&after}) {
            viewer->key('>',caps); viewer->key('>',caps);
            auto s=frame(*viewer);
            check(has(s,"3,4   Floor") && has(s,"Iron hook")==(viewer==&v),"inspection");
        }
        after.key('>',caps);
        check(has(frame(after),"Iron hook") && has(frame(after),"4,4   Floor"),"corrected pick");
        auto inspected=frame(v);
        v.key('c',caps);
        same(frame(v),first,caps);
        v.key('\t',caps);
        same(frame(v),inspected,caps);
        v.key('\t',caps);
        check(has(frame(v),"Treedale South Gate") && has(frame(v),"Entrance 2/4"),"entry inspection");
        v.click(x-1,y,frame(v),caps);
        auto under=frame(v);
        check(has(under,"Willowbank") && has(under,"1,4   Wren") && under.at(x,y).glyph=='@',"entry under player");
        v.click(x,y,under,caps);
        check(has(frame(v),"Hit points"),"player shortcut");
        v.key('s',caps);
        check(has(v.frame(caps,42,18),"Willowbank"),"resize lost selection");
        same(frame(v),under,caps);
        v.key('\t',caps);
        same(frame(v),inspected,caps);
        v.key('?',caps);
        check(has(frame(v),"Next object or entrance"),"missing control");
        ++cases;
    }
    cout<<cases<<" board cases passed with picks, disclosure, occupied entry, resize and replay\n";
}

void rooms(const Draft& wash) {
    for (auto name:{"wash","open"}) {
        Viewer v(decode(marked(wash,name)));
        auto first=v.frame(rgb,42,18);
        auto pos=text(first).find("Oak cabinet");
        check(pos!=string::npos && has(first,"Linen store")==(string_view(name)=="open"),"route or cabinet");
        v.click(int(pos%42),int(pos/42),first,rgb);
        check(has(v.frame(rgb,42,18),"Object 1/3"),"room click");
        v.key('\t',rgb); v.key('\t',rgb);
        check(has(v.frame(rgb,54,37),"Entrance 3/3"),"room tab");
        v.key('c',rgb);
        same(first,v.frame(rgb,42,18),rgb);
    }
    auto e=example("wash");
    auto data=project(wash,e);
    auto i=data.find("\"routes\":[]");
    check(i!=string::npos,"route fixture");
    data.replace(i,11,R"("routes":["A","B","C","D","E","F","G","H","I","Last route"])");
    string all;
    for (int j=1;j<=player::maxMarks;++j) {
        if (j>1) all+=',';
        all+="[\"p\",\"Item "+to_string(j)+"\"]";
    }
    Viewer crowded(decode(attach(data,all)));
    for (int j=1;j<=player::maxMarks;++j) {
        crowded.key('\t',rgb);
        auto frame=crowded.frame(rgb,42,18);
        check(has(frame,"Last route") && has(frame,"Item "+to_string(j)+" ") &&
              has(frame,"Object "+to_string(j)+"/64"),"room scrolling");
    }
    reject([&]{decode(attach(data,all+R"(,["p","Overflow"])"));});
    cout<<"Area-only inspection and 64 marks alongside ten routes at 42 x 18 passed\n";
}

void limits(const Draft& mill,const Draft& wash) {
    auto board=project(mill,example("mill")),area=project(wash,example("wash"));
    for (auto invalid:{R"(["p","No point"])",R"(["p",0,1,"X"])",R"(["p",1,10,"X"])",
            R"(["z",1,1,"X"])",R"(["e",1,1," "])",R"(["p",1,1,"\u001b"])",
            R"(["p",1,1,"1234567890123456789012345"])",R"(["p",1,1,"X","id"])",R"({"hidden":1})"})
        reject([&]{decode(attach(board,invalid));});
    reject([&]{decode(attach(area,R"(["e",1,1,"Imagined"])"));});
    check(decode(board).marks.empty() && decode(attach(area,"")).marks.empty(),"old or empty");
    auto i=board.find("\"visible\":[]");
    check(i!=string::npos,"visible fixture");
    board.replace(i,12,R"("visible":[{"at":[8,5],"appearance":"Rook"}])");
    auto stack=attach(board,R"(["p",8,5,"Key"],["p",8,5,"Key"],["e",15,9,"123456789012345678901234"])");
    Viewer v(decode(stack));
    for (int n=1;n<=2;++n) {
        v.key('\t',rgb);
        auto frame=v.frame(rgb,42,18);
        check(has(frame,"8,5   Rook") && has(frame,"Key  Object "+to_string(n)+"/3") && has(frame,"&"),"stacked marks");
    }
    v.key('\t',rgb);
    auto last=v.frame(rgb,42,18);
    check(has(last,"123456789012345678901234") && has(last,"15,9   Unknown"),"fabricated terrain");
    cout<<"Malformed entries, legacy data, repeated labels, actor overlap and unknown surface passed\n";
}
} // namespace

int main() try {
    auto mill=readDraft(Fixture::Millrace,source(Fixture::Millrace));
    auto wash=readDraft(Fixture::Washhouse,source(Fixture::Washhouse));
    disclosure(mill,wash);
    boards(mill);
    rooms(wash);
    limits(mill,wash);
} catch (const exception& e) {
    cerr<<e.what()<<'\n';
    return 1;
}
