#include "reader.hpp"

namespace menus {
bool Reader::key(char k) {
    if (k=='?') { controls=!controls; return true; }
    if (k>='5' && k<='7') {
        controls=false;
        mode=Mode(k-'5');
        return true;
    }
    if (controls) { controls=false; return true; }
    if (k=='\r' || k=='\n') {
        if (reading) {
            if (card.count(page)) detail=!detail;
            return true;
        }
        k='s';
    }
    if (k=='p') k='i';
    auto subject=subjectKeys.find(k);
    if (subject!=subjectKeys.npos) {
        reading=!reading || page!=int(subject);
        page=int(subject);
        detail=false;
        return true;
    }
    if (!reading) return false;
    if (k=='\b' || k==127) {
        if (detail) detail=false;
        else reading=false;
    } else if (k=='^' || k=='v') {
        int n=card.count(page);
        if (n) selected[page]=(selected[page]+(k=='^'?n-1:1))%n;
    } else if (k=='<' || k=='>' || k=='\t' || (k>='1' && k<='3')) {
        detail=false;
        page=k>='1' && k<='3' ? k-'1':(page+(k=='<'?2:1))%3;
    }
    return true;
}

bool Reader::click(int col,int row,const lab::Screen& s) {
    if (controls) { controls=false; return true; }
    if (!reading) return false;
    List list(*this,s.cols,s.rows);
    if (list.box.contains(col,row)) {
        for (int i=list.first;i<list.first+list.rows;++i) {
            if (row!=list.y(i)) continue;
            if (selected[page]==i) detail=!detail;
            else selected[page]=i;
            break;
        }
    } else if (detail) detail=false;
    else reading=false;
    return true;
}
} // namespace menus
