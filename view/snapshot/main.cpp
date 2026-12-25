#include "player.hpp"
#include <iostream>

int main(int argc,char** argv) try {
    if (argc<2) {
        std::cerr<<"Supply one player snapshot.\n";
        return 2;
    }
    player::Viewer viewer(player::load(argv[1]));
    argv[1]=argv[0];
    return lab::interact(argc-1,argv+1,viewer);
} catch (const std::exception&) {
    std::cerr<<"Cannot open player snapshot.\n";
    return 1;
}
