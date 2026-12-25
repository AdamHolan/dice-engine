#include "scenes.hpp"
#include <iostream>

int main(int argc,char** argv) try {
    if (argc==2 && std::string_view(argv[1])=="--report") {
        compat::report();
        return 0;
    }
    bool marks=argc==3 && std::string_view(argv[1])=="--marks";
    if (!marks && argc!=2) throw std::invalid_argument("case");
    std::string_view name=argv[argc-1];
    if (!marks && name=="quiet") throw std::invalid_argument("case");
    auto e=compat::example(name);
    auto d=compat::readDraft(e.fixture,compat::source(e.fixture));
    std::cout<<(marks?compat::marked(d,name):compat::project(d,e))<<'\n';
    return std::cout ? 0:1;
} catch (const std::exception&) {
    std::cerr<<"Cannot project the fixture. Choose mill, far, channel, wash or open (also quiet with --marks).\n";
    return 1;
}
