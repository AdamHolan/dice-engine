#pragma once
#include "../snapshot/player.hpp"
#include <map>
#include <set>

namespace compat {
// Only the two published test drafts. The player executable never links this code.
using player::Position;
enum class Fixture { Millrace, Washhouse };
struct Anchor {
    std::string area;
    std::optional<Position> square;
};
struct Draft {
    bool tactical=false;
    std::map<std::string,std::string> areas;
    std::set<std::pair<std::string,std::string>> links;
    std::map<std::string,Anchor> entrances,props;
    std::array<char,player::width*player::height> terrain;
    std::array<std::string,player::width*player::height> owner;
};
struct Example {
    Fixture fixture;
    std::string area;
    std::vector<std::string> routes;
    std::optional<Position> from;
    std::array<bool,player::width*player::height> seen{};
};

std::string source(Fixture);
Draft readDraft(Fixture,const std::string&);
Example example(std::string_view);
std::string project(const Draft&,const Example&);
std::string marked(const Draft&,std::string_view);
void report();
} // namespace compat
