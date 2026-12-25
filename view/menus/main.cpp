#include "study.hpp"

int main(int argc,char** argv) {
    menus::Study study;
    return lab::interact(argc,argv,study);
}
