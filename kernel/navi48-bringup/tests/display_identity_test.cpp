#include "display_identity.h"
#include "edidaux.hpp"
#include <cassert>
#include <cstring>
static int pad(void*,uint8_t,uint32_t,const uint8_t*,uint8_t,uint8_t*,uint8_t,uint8_t *count){
    *count=1; return 0;
}
int main(){
    uint8_t p[256]={},q[256]={};
    for(int i=1;i<=6;i++) p[i]=255;
    p[8]=1;p[127]=5;
    memcpy(q,p,128);q[126]=1;q[127]--;q[145]=45;
    assert(!n48identity::distinct(p,q,0));
    assert(n48identity::distinct(p,q,1));
    assert(q[15]==128 && q[145]==45 && q[126]==1 && n48identity::valid(q));
    assert(!n48identity::distinct(p,q,1));
    memcpy(q,p,128);q[12]++;q[127]--;
    assert(!n48identity::distinct(p,q,1));
    memcpy(q,p,128);q[127]--;
    assert(!n48identity::distinct(p,q,2));
    memcpy(q,p,128);
    assert(n48identity::distinct(p,q,2) && q[15]==64 && n48identity::valid(q));
    EdidAux::Transport io{nullptr,pad,nullptr};
    EdidAux::Session session{io};
    session.attempted=true; assert(session.stop());
    assert(session.writeByte(0x50,1)==EdidAux::Status::ReplyShape);
}
