#pragma once
#include "../lab/screen.hpp"
#include <array>

namespace menus {
using Text=std::string_view;
enum class Mode { Pocket, Line, Record };
inline constexpr Text subjectKeys="ski";
struct Entry {
    int page,row;
    bool operator==(Entry b) const { return page==b.page && row==b.row; }
};

struct Row {
    std::string label,context,value,detail;
    bool ability=false,showContext=true,group=false;
};
struct Card {
    std::string name,vocation,hp,ac;
    std::array<std::vector<Row>,3> pages;
    int count(int page) const { return int(pages[page].size()); }
    const Row& field(Entry e) const { return pages[e.page].at(e.row); }
};

// Own the display values. No campaign, map, or borrowed engine strings.
struct Reader {
    Card card;
    Mode mode=Mode::Pocket;
    bool reading=false,controls=false,detail=false;
    int page=0,selected[3]={};
    Entry current() const { return {page,selected[page]}; }
    bool key(char);
    bool click(int col,int row,const lab::Screen&);
};
struct Box {
    int x,y,w,h;
    bool contains(int col,int row) const {
        return col>=x && row>=y && col<x+w && row<y+h;
    }
};
struct List {
    Box box;
    int first,rows;
    int y(int index) const;
    List(const Reader&,int w,int h);
private:
    const std::vector<Row>& fields;
};
void draw(lab::Screen&,const Reader&,bool unicode,Text place,Text inspection,
          bool rightPocket,bool snapshot,bool marks=false);
} // namespace menus
