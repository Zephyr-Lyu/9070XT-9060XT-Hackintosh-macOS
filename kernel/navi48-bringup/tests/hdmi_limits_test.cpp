#include "../src/amd/hdmi_limits.h"
#include <cassert>
int main(){
 using namespace n48hdlim;
 assert(spare(0,2,1,6)==1);
 assert(spare(0,2,3,6)==3);
 assert(spare(0,0,1,6)==3);
 assert(spare(0,2,1,42)==3);
 for(unsigned m=0;m<64;m++)for(unsigned p=0;p<3;p++)for(unsigned a=0;a<3;a++){
    auto s=spare(p,a,1u<<p,m);
    if(s<3)assert(s!=p && s!=a && ((m>>(s*2))&3)!=a);
 }
 assert(matches(73333,74972,2080,1119,2080,1119));
 assert(!matches(60000,74972,2080,1119,2080,1119));
 assert(!matches(75000,74972,2200,1125,2080,1119));
 assert(!matches(0,74972,2080,1119,2080,1119));
}
