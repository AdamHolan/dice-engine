#include "map.hpp"
#include <cmath>
#include <stdexcept>
#include <string>

namespace road {
namespace {
constexpr std::string_view codes = ".,w:~-=+*'";
struct Survey {
    int level, centre;
    std::string_view ground;
};
// Each survey row records elevation, road centre and the 80 ground parcels.
// A bridge retains the river beneath it. The object layer follows the survey.
constexpr Survey survey[] = {
#include "survey.inc"
};
static_assert(std::size(survey)==height);

constexpr Object features[] = {
    {Kind::Wall,{ 0, 9},30,2,5}, {Kind::Wall,{51, 9},29,2,5},
    {Kind::Tower,{30, 8},7,4,8}, {Kind::Tower,{44, 8},7,4,8},
    {Kind::Arch,{37,9},7,2,6},
    {Kind::Bridge,{34,27},9,11,1},
    {Kind::Fence,{12,21},12,1,2}, {Kind::Fence,{52,23},16,1,2},
    {Kind::Fence,{18,45},15,1,2}, {Kind::Fence,{57,43},17,1,2},
    {Kind::Sign,{44,39},1,1,4},
    {Kind::Pine,{11,14},1,1,10}, {Kind::Pine,{17,16},1,1,9},
    {Kind::Pine,{23,15},1,1,6}, {Kind::Oak,{55,17},1,1,8},
    {Kind::Pine,{63,15},1,1,10}, {Kind::Pine,{68,16},1,1,8},
    {Kind::Pine,{ 9,23},1,1,9}, {Kind::Oak,{19,26},1,1,8},
    {Kind::Pine,{71,24},1,1,10}, {Kind::Pine,{74,25},1,1,7},
    {Kind::Oak,{61,41},1,1,10}, {Kind::Pine,{69,40},1,1,9},
    {Kind::Pine,{12,42},1,1,11}, {Kind::Pine,{18,43},1,1,7},
    {Kind::Oak,{26,43},1,1,9}, {Kind::Pine,{ 6,46},1,1,7},
    {Kind::Pine,{13,54},1,1,9}, {Kind::Pine,{20,55},1,1,11},
    {Kind::Pine,{24,54},1,1,7}, {Kind::Pine,{58,55},1,1,9},
    {Kind::Pine,{65,52},1,1,11}, {Kind::Pine,{71,54},1,1,8},
    {Kind::Boulder,{29,29},2,1,2}, {Kind::Boulder,{48,26},2,1,2},
    {Kind::Boulder,{55,34},2,1,2}, {Kind::Boulder,{31,38},2,1,2},
    {Kind::Boulder,{28,39},1,1,1}, {Kind::Boulder,{50,50},2,1,2},
};

void require(bool ok, const char* message) {
    if (!ok) throw std::logic_error(message);
}
} // namespace

std::string_view name(Ground g) {
    constexpr std::string_view names[] = {"Meadow","Tall grass","Rye","Sand","River",
        "Earth road","Wheel rut","Paving","Poppy","Daisy"};
    return names[int(g)];
}
std::string_view name(Kind k) {
    constexpr std::string_view names[] = {"Wall","Tower","Bridge","Fence","Pine","Oak","Rock","Sign","Arch"};
    return names[int(k)];
}
bool Map::open(Point p) const {
    if (!inside(p)) return false;
    if (auto obj = object(p))
        return obj->kind==Kind::Arch || (obj->kind==Kind::Bridge && p.x>obj->origin.x && p.x<obj->origin.x+obj->w-1);
    return at(p).ground!=Ground::River;
}
void Map::place(Object o) {
    require(inside(o.origin) && o.w>0 && o.d>0 && o.w<=width-o.origin.x &&
            o.d<=height-o.origin.y && o.rise>=0 && o.rise<=height,"Bad footprint");
    for (int y=0; y<o.d; ++y) for (int x=0; x<o.w; ++x)
        require(!object({o.origin.x+x,o.origin.y+y}),"Overlapping footprints");
    int id = int(objects.size());
    objects.push_back(o);
    for (int y=0; y<o.d; ++y) for (int x=0; x<o.w; ++x)
        at({o.origin.x+x,o.origin.y+y}).object = id;
}
void Map::validate() const {
    for (int y=0; y<height; ++y) for (int x=0; x<width; ++x) {
        Point p{x,y};
        auto& t=at(p);
        require(int(t.ground)>=0 && int(t.ground)<int(codes.size()) &&
                t.level>=0 && t.level<=9,"Bad terrain");
        if (auto o=object(p)) {
            require(o->contains(p),"Orphan footprint");
            require(t.ground!=Ground::River || o->kind==Kind::Bridge,"Dry feature in river");
        }
    }
    for (const auto& o:objects) {
        require(int(o.kind)>=0 && o.kind<=Kind::Arch && o.rise>0 && o.rise<=height,"Invalid feature");
        if (o.kind==Kind::Pine || o.kind==Kind::Oak) require(o.rise>=3,"Short tree");
        require(inside(o.origin) && o.w>0 && o.d>0 && o.w<=width-o.origin.x &&
                o.d<=height-o.origin.y,"Bad object extent");
        for (int y=0; y<o.d; ++y) for (int x=0; x<o.w; ++x)
            require(object({o.origin.x+x,o.origin.y+y})==&o,"Incomplete footprint");
    }
    require(course.size()==height && open(you),"Incomplete course or blocked marker");
    for (int i=0; i<height; ++i) {
        Point p=course[i];
        require(p.y==height-1-i && open(p),"Blocked course");
        Ground g=at(p).ground;
        require(object(p) || g==Ground::Dirt || g==Ground::Paving,"Off road");
        if (i) {
            int last=course[i-1].x;
            require(std::abs(last-p.x)<=2,"Discontinuous course");
            for (int x=std::min(last,p.x); x<=std::max(last,p.x); ++x)
                require(open({x,p.y}) && open({x,p.y+1}),"Obstructed bend");
        }
    }
    require(course[height-1-you.y]==you,"Marker off course");
}

Map kingsRoad() {
    Map map;
    for (int y=0; y<height; ++y) {
        auto row=survey[y];
        require(row.ground.size()==width,"Bad survey width");
        for (int x=0; x<width; ++x) {
            auto material=codes.find(row.ground[x]);
            require(material!=codes.npos,"Unknown material");
            bool river=row.ground[x]=='~';
            map.at({x,y})={Ground(material),river ? 0 : row.level};
        }
    }
    for (int y=height-1; y>=0; --y) map.course.push_back({survey[y].centre,y});
    map.you={survey[46].centre,46};
    for (auto o:features) map.place(o);
    map.validate();
    return map;
}
} // namespace road
