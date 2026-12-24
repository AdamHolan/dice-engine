#include "companion.hpp"

namespace sheet {
using namespace lab;
namespace {
using Text=std::string_view;
constexpr Color parchment=0xffebca, jade=0x86debe, coral=0xf09577;
constexpr Color rule=0x455466, dark=0x101622, selectedInk=0x2b374b;

// A single read-only example. Bonuses, saves and inventory are supplied
// observations. The viewer neither calculates rules nor equips anything.
constexpr Text hero="Aldric Vale", vocation="Fighter 4";
constexpr int current=32, maximum=38;
const std::string health=std::to_string(current)+" / "+std::to_string(maximum);
struct Field {
    Text label,context,value,detail;
};
const Field profile[]={
    {"Strength",    "16   +3","+5 save","Trained in Strength saves."},
    {"Dexterity",   "12   +1","+1 save","Quick enough to catch a loose rein."},
    {"Constitution","14   +2","+4 save","Trained in Constitution saves."},
    {"Intelligence","10   +0","+0 save","Reads Common and Dwarvish."},
    {"Wisdom",      "13   +1","+1 save","Trained in Perception and Survival."},
    {"Charisma",    " 8   -1","-1 save","More at ease with the road patrol."},
    {"Hit points","Current",health,"Six points below maximum."},
    {"Armor class","Mail","17","Chain mail and Defence fighting style."},
    {"Initiative","DEX","+1","No other initiative bonuses."},
    {"Speed","Walking","30 ft","Walking speed on clear ground."},
    {"Proficiency","Level 4","+2","Included in trained skills and saves."},
    {"Perception","Passive","13","Active Perception is on the Skills tab."},
    {"Hit dice","d10","3 / 4","One hit die spent since the last rest."},
    {"Second Wind","Recovery","1 / 1","One use left before the next rest."},
    {"Action Surge","Burst","0 / 1","Spent on the way to Emberford."},
    {"Conditions","Current","None","No conditions recorded."},
    {"Background","Soldier","Scout","Former scout on the western road."},
    {"Languages","Spoken","2","Common and Dwarvish."}
};
constexpr Field skills[]={
    {"Acrobatics","DEX","+1","Balance and controlled movement."},
    {"Animal Handling","WIS","+1","Settle a nervous mount."},
    {"Arcana","INT","+0","Recognize traces of magic."},
    {"Athletics","STR  *","+5","Trained. Climbing, swimming, jumping."},
    {"Deception","CHA","-1","Conceal your intentions."},
    {"History","INT","+0","Recall people, places and events."},
    {"Insight","WIS","+1","Read a stranger's intentions."},
    {"Intimidation","CHA  *","+1","Trained. Project a credible threat."},
    {"Investigation","INT","+0","Reason from the evidence at hand."},
    {"Medicine","WIS","+1","Recognize a wound or illness."},
    {"Nature","INT","+0","Identify plants, terrain and weather."},
    {"Perception","WIS  *","+3","Trained. Passive Perception is 13."},
    {"Performance","CHA","-1","Hold an audience's attention."},
    {"Persuasion","CHA","-1","Win someone over in conversation."},
    {"Religion","INT","+0","Recognize rites and sacred symbols."},
    {"Sleight of Hand","DEX","+1","Handle small objects discreetly."},
    {"Stealth","DEX","+1","Chain mail makes quiet travel hard."},
    {"Survival","WIS  *","+3","Trained. Follow tracks or find food."}
};
constexpr Field pack[]={
    {"Longsword","At hip","+5 hit","1d8 + 3 slashing, one-handed."},
    {"Chain mail","Worn","16 AC","Heavy armor. Disadvantage on Stealth."},
    {"Shortbow","Slung","+3 hit","1d6 + 1 piercing. Range 80 / 320 ft."},
    {"Arrows","Quiver","17","Three empty slots in the quiver."},
    {"Dagger","Belt","+5 hit","A worn leather grip. 1d4 + 3 piercing."},
    {"Lantern","Pack","1","Hooded lantern. Currently unlit."},
    {"Oil","Pack","2 flasks","Wrapped in cloth to keep them quiet."},
    {"Hemp rope","Pack","50 ft","Coiled beneath the bedroll."},
    {"Waterskin","Belt","1","Filled at the last crossing."},
    {"Rations","Pack","4 days","Oatcakes, dried pears and salt pork."},
    {"Bedroll","Strapped","1","Smoke still clings to the wool."},
    {"Tinderbox","Pack","1","Flint, steel and dry tinder."},
    {"Chalk","Pouch","3 sticks","One stick has snapped in half."},
    {"Patrol badge","Pocket","1","A copper finch with a bent pin."},
    {"Coin purse","Belt","12 gp","Also holds 7 sp and 3 cp."}
};
struct Page {
    Text title,middle,end;
    const Field* data;
    int count;
};
constexpr Page pages[]={
    {"1 Profile","Score / mod","Value",profile,int(std::size(profile))},
    {"2 Skills","Ability *","Bonus",skills,int(std::size(skills))},
    {"3 Pack","Location","Value",pack,int(std::size(pack))}
};
// Each score and modifier comes from the same entry as the full sheet.
Text score(int i) { return profile[i].context.substr(0,2); }
Text modifier(int i) { return profile[i].context.substr(profile[i].context.size()-2); }

enum Trait { Health=6, Armor, Initiative, Speed, Proficiency, Passive, HitDice, Wind, Surge, Conditions };
constexpr Text shortName[]={"STR","DEX","CON","INT","WIS","CHA"};

struct Paper {
    Screen& out;
    Box box;
    bool rich;
    void fill(int y,Color color) const {
        for (int x=0;x<box.w;++x) out.at(x+box.x,y+box.y)={U' ',white,color};
    }
    void print(int x,int y,Text text,Color fg) const {
        if (x<0 || y<0 || y>=box.h || x+int(text.size())>box.w)
            throw std::logic_error("Sheet text exceeds its panel");
        out.label(x+box.x,y+box.y,text,fg,out.at(x+box.x,y+box.y).bg);
    }
    void right(int pad,int y,Text text,Color fg) const {
        print(box.w-pad-int(text.size()),y,text,fg);
    }
    void line(int y,int pad=1) const {
        for (int x=pad;x<box.w-pad;++x) {
            auto& cell=out.at(box.x+x,box.y+y);
            cell.glyph=rich?U'─':U'-';
            cell.fg=rule;
        }
    }
    void star(int x,int y) const {
        auto& cell=out.at(box.x+x,box.y+y);
        cell.glyph=rich?U'✦':U'*';
        cell.fg=gold;
    }
    void meter(int x,int y,int length) const {
        for (int i=0;i<length;++i) {
            auto& cell=out.at(box.x+x+i,box.y+y);
            bool lit=(i*2+1)*maximum<2*length*current;
            cell.glyph=rich ? U'━':lit?U'=':U'-';
            cell.fg=lit?road::tint(0xc5515b,0xffba77,i*100/length):rule;
        }
    }
    void button(int x,int y,Text text,char key,Color color) const {
        print(x,y,text,color);
        out.buttons.push_back({x+box.x,y+box.y,int(text.size()),key});
    }
};

void folio(const Paper& p) {
    int w=p.box.w,h=p.box.h;
    int y=h>=24?1:0;
    p.print(2,y,hero,gold);
    p.star(w-3,y++);
    p.print(2,y++,vocation,dim);
    if (h>=20) ++y;
    p.print(2,y,"HP",coral);
    p.right(2,y++,health,parchment);
    p.meter(2,y++,w-4);
    p.print(2,y,"AC "+std::string(profile[Armor].value),white);
    p.right(2,y++,"Init "+std::string(profile[Initiative].value),white);
    if (h>=22) {
        p.print(2,y,"Speed",dim);
        p.right(2,y++,profile[Speed].value,jade);
    }
    if (h>=24) ++y;
    bool saves=w>=19;
    p.line(y);
    p.print(2,y,"Ability ",dim);
    if (saves) p.right(2,y," Save",dim);
    ++y;
    for (int i=0;i<6;++i) {
        auto& a=profile[i];
        p.print(2,y,shortName[i],dim);
        p.print(7,y,score(i),white);
        p.print(11,y,modifier(i),jade);
        if (saves) p.right(2,y,a.value.substr(0,2),gold);
        ++y;
    }
    if (h-y>=6) {
        p.line(y++);
        p.print(2,y,"Passive",dim);
        p.right(2,y++,profile[Passive].value,white);
        p.print(2,y,"Hit dice",dim);
        p.right(2,y++,profile[HitDice].value,white);
    }
    if (h-y>=7) {
        ++y;
        for (int i:{Wind,Surge}) {
            p.print(2,y,w>=22 ? profile[i].label : i==Wind ? "Wind" : "Surge",dim);
            p.right(2,y++,profile[i].value,i==Wind?jade:coral);
        }
    }
    if (h-y>=8) {
        p.line(++y);
        p.print(2,y++," Equipped ",dim);
        for (int i=0;i<3;++i) p.print(2,y++,pack[i].label,parchment);
    }
    if (h-y>=5) {
        ++y;
        p.print(2,y,w>=19?"Conditions":"Status",dim);
        p.right(2,y,profile[Conditions].value,jade);
    }
    p.line(h-2);
    p.button(2,h-1,"K Skills",'k',gold);
    p.button(w-7,h-1,"P Pack",'p',gold);
}

void ledger(const Paper& p) {
    int w=p.box.w;
    p.line(0);
    p.print(2,0," "+std::string(hero)+" ",gold);
    p.right(2,0," "+std::string(vocation)+" ",dim);
    p.print(2,1,"HP",coral);
    p.print(5,1,health,parchment);
    p.meter(13,1,w-32);
    p.right(11,1,"AC "+std::string(profile[Armor].value),white);
    p.right(2,1,"Init "+std::string(profile[Initiative].value),white);
    int extra=p.box.h==7 ? 1:0;
    for (int i=0;i<6;++i) {
        int x=1+(2*i+1)*(w-2)/12-2;
        p.print(x,2+extra,shortName[i],dim);
        p.print(x-1,3+extra,score(i),white);
        p.print(x+2,3+extra,modifier(i),jade);
    }
    if (extra) {
        p.print(2,6,"Speed "+std::string(profile[Speed].value),dim);
        if (w>=52) p.print(16,6,"Passive "+std::string(profile[Passive].value),dim);
        p.button(w-19,6,"K Skills",'k',gold);
        p.button(w-9,6,"P Pack",'p',gold);
    }
}

struct Table {
    Box box;
    int top,first,visible;
    Table(const Companion& c,int w,int h) {
        int width=std::min(76,w);
        box={(w-width)/2,0,width,h};
        top=h>=27?8:6;
        int count=fieldCount(c.page);
        visible=std::min(count,h-top-5);
        first=std::clamp(c.selected[c.page]-visible/2,0,count-visible);
    }
};
} // namespace

void panel(Screen& out,Box box,Layout layout,bool rich) {
    Paper paper{out,box,rich};
    for (int y=0;y<box.h;++y)
        paper.fill(y,road::tint(0x1b2534,dark,std::min(100,y*8)));
    if (layout==Layout::Ledger) ledger(paper);
    else {
        for (int y=0;y<box.h;++y) {
            auto& cell=out.at(box.x,y+box.y);
            cell.glyph=rich?U'│':U'|';
            cell.fg=rule;
        }
        folio(paper);
    }
}

int fieldCount(int page) { return pages[page].count; }

void selectField(Companion& c,int col,int row,const Screen& out) {
    Table t(c,out.cols,out.rows);
    if (t.box.contains(col,row) && row>=t.top && row<t.top+t.visible)
        c.selected[c.page]=t.first+row-t.top;
}

void sheetPage(Screen& out,const Companion& c,bool rich) {
    Table t(c,out.cols,out.rows);
    Paper p{out,t.box,rich};
    int w=t.box.w,h=t.box.h;
    auto& page=pages[c.page];
    int n=c.selected[c.page];
    auto& chosen=page.data[n];
    for (int y=0;y<h;++y) p.fill(y,y<3 ? 0x1b2534:dark);
    p.star(2,0);
    p.print(4,0,hero,gold);
    p.right(2,0,"Human  /  "+std::string(vocation),parchment);
    p.print(2,1,"HP "+std::string(health),white);
    p.meter(13,1,w-32);
    p.right(11,1,"AC "+std::string(profile[Armor].value),white);
    p.right(2,1,profile[Speed].value,jade);

    for (int i=0;i<3;++i) {
        auto title=std::string(pages[i].title);
        if (c.page==i) title="["+title+"]";
        p.button((2*i+1)*w/6-int(title.size())/2,3,title,char('1'+i),c.page==i?gold:dim);
    }
    if (t.top>=8) {
        constexpr Text hints[]={"Abilities, saves and resources","* Trained skill","Carried gear and coin"};
        p.print(3,5,hints[c.page],gold);
    }
    int mid=w/2;
    p.line(t.top-1);
    p.print(3,t.top-2,c.page==0?"Trait":c.page==1?"Skill":"Item",dim);
    p.print(mid-1,t.top-2,page.middle,dim);
    p.right(3,t.top-2,page.end,dim);
    for (int i=0;i<t.visible;++i) {
        int y=t.top+i,index=t.first+i;
        const auto& a=page.data[index];
        bool active=index==n;
        p.fill(y,active?selectedInk:index%2?0x141c29:dark);
        if (active) p.print(1,y,">",gold);

        p.print(3,y,a.label,active?gold:parchment);
        p.print(mid,y,a.context,dim);
        p.right(3,y,a.value,jade);
    }
    int y=std::min(h-5,t.top+t.visible+1);
    p.line(y);
    p.fill(y+1,0x201f2a);
    p.fill(y+2,0x201f2a);
    p.print(2,y+1,chosen.label,gold);
    p.right(2,y+1,std::to_string(n+1)+" / "+std::to_string(page.count),dim);
    p.print(2,y+2,chosen.detail,white);
    p.button(2,h-1,"I Back",'i',gold);
    p.button(w/2-9,h-1,"<",'<',gold);
    p.print(w/2-7,h-1,"Page",dim);
    p.button(w/2-2,h-1,">",'>',gold);
    p.button(w/2+1,h-1,"^",'^',gold);
    p.print(w/2+3,h-1,"Row",dim);
    p.button(w/2+7,h-1,"v",'v',gold);
    p.button(w-10,h-1,"?",'?',dim);
    p.button(w-6,h-1,"Q",'q',dim);
}
} // namespace sheet
