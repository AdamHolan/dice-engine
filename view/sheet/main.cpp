#include "companion.hpp"

int main(int argc,char** argv) {
    sheet::Companion companion;
    return lab::interact(argc,argv,companion);
}
