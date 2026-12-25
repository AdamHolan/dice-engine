#pragma once
#include "../sheet/companion.hpp"
#include "reader.hpp"

namespace menus {
struct Study final : sheet::Companion {
    Study();
    Reader menu;
    bool ink=true;
    void advance() override;
    void key(char k,lab::Caps caps) override;
    void click(int col,int row,const lab::Screen&,lab::Caps) override;
    lab::Screen frame(lab::Caps,int cols,int rows) const override;
};
} // namespace menus
