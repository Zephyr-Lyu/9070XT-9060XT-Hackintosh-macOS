// 0.0.5: host test of the NVRAM refresh-label parser.
#include <cstdio>
#include <cstring>
#include "../src/labelhz.hpp"
static int fails;
#define CHECK(c) do{if(!(c)){std::printf("FAIL %d %s\n",__LINE__,#c);fails++;}}while(0)
static unsigned p(const char*s){return rdna4_label_hz(s,(unsigned)std::strlen(s));}
int main(){
 CHECK(p("160")==160&&p("60")==60&&p("165")==165&&p("0")==0);
 CHECK(rdna4_label_hz("160\0",4)==160&&rdna4_label_hz("160\n",4)==160&&rdna4_label_hz("160\n\0",5)==160);
 CHECK(p("")==0&&rdna4_label_hz(nullptr,3)==0&&rdna4_label_hz("160",0)==0);
 CHECK(p("160x")==0&&p("x160")==0&&p(" 160")==0&&p("16 0")==0&&p("-160")==0&&p("1600")==0&&p("160.0")==0);
 CHECK(rdna4_label_hz("160\n\n",5)==0&&rdna4_label_hz("160\0x",5)==0&&p("%31%36%30")==0);
 CHECK(rdna4_label_hz("16",2)==16&&rdna4_label_hz("160",2)==16);   // only the given bytes are read
 std::printf("0.0.5 label parser: %s (%d failures)\n",fails?"FAIL":"PASS",fails);return fails!=0;
}
