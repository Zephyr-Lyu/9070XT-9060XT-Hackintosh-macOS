// host test: c++ -std=c++17 -I ../k994/kernel/navi48-bringup/src -I ../fb027/rdna4fb/src dphdr_abi_test.cpp
#include "Navi48DpHdr.h"
#include "hdrcaps.hpp"
#include <cstdio>
#include <cstring>
static int fails=0;
#define CHECK(x) do{if(!(x)){std::printf("FAIL %d: %s\n",__LINE__,#x);fails++;}}while(0)
static size_t hex(const char*h,uint8_t*o){size_t n=std::strlen(h)/2;for(size_t i=0;i<n;i++){unsigned v;std::sscanf(h+2*i,"%2x",&v);o[i]=(uint8_t)v;}return n;}
int main(){
 uint8_t e[384]; size_t n=hex("00ffffffffffff0006b354270101010128210104b53c22783baea0ac5240b1240e5054254a0081c081408180a940d1c00101010101014dd000a0f0703e803020350055502100001a000000fd0c30a07d7da0010a202020202020000000fc00584732375543530a2020202020000000ff0053354c4d54463139393831300a029c02033ef155767561605f5e5d403f2221201f131211100403020123090707830100006d1a0000020130a0000000000000e305c000e6060501696924e200ea6fc200a0a0a055503020350055502100001a0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000d1701279030003016494240204ff0e5f002f801f006f08450002000400fbf20104ff0e9f002f801f006f083b0030000400ceac0104ff0e9f006f801f006f087e007600040058fa0004ff095f002f801f009f05450013000700555e0004ff099f002f801f009f05280002000400000000000000000000000000000000000000ca90",e); CHECK(n==384);
 rdna4hdr::Sink s=rdna4hdr::parse(e,n); CHECK(rdna4hdr::offered(s));
 std::printf("XG27UCS: EOTF %02x meta %02x max cv %02x (%u) avg cv %02x (%u) min cv %02x\n",s.eotf,s.metadata,s.maxLum,rdna4hdr::max_nits(s.maxLum),s.maxAvg,rdna4hdr::max_nits(s.maxAvg),s.minLum);
 n48dphdr::Meta m{}; CHECK(n48dphdr::meta_from_edid(e,rdna4hdr::max_nits(s.maxLum),rdna4hdr::max_nits(s.maxAvg),s.minLum,&m));
 std::printf("G %u,%u B %u,%u R %u,%u W %u,%u max %u min %u (x0.0001) cll %u fall %u\n",m.primary[0][0],m.primary[0][1],m.primary[1][0],m.primary[1][1],m.primary[2][0],m.primary[2][1],m.white[0],m.white[1],m.maxLum,m.minLum,m.maxCll,m.maxFall);
 // plausibility: D65 white ~ (0.3127, 0.3290) -> 15635, 16450 within 1%; red x > 0.6, green y > 0.6, blue y < 0.1
 CHECK(m.white[0]>15400&&m.white[0]<15900&&m.white[1]>16200&&m.white[1]<16700);
 CHECK(m.primary[2][0]>30000&&m.primary[0][1]>30000&&m.primary[1][1]<5000);
 uint8_t sdp[36]; n48dphdr::build(m,sdp); CHECK(n48dphdr::sdp_ok(sdp));
 std::printf("SDP:"); for(int i=0;i<36;i++)std::printf(" %02x",sdp[i]); std::printf("\n");
 CHECK(sdp[6]==2&&sdp[7]==0&&sdp[6+18]==(m.maxLum&0xff)&&sdp[6+19]==(m.maxLum>>8));
 n48dphdr::State st{}; CHECK(n48dphdr::valid(st)); st.wanted=1; CHECK(!n48dphdr::valid(st)); std::memcpy(st.sdp,sdp,36); CHECK(n48dphdr::valid(st));
 st.sdp[6]=3; CHECK(!n48dphdr::valid(st)); st.sdp[6]=2; st.sdp[33]=1; CHECK(!n48dphdr::valid(st)); st.sdp[33]=0; st.flags=4; CHECK(!n48dphdr::valid(st)); st.flags=2; CHECK(n48dphdr::valid(st)); st.flags=1; CHECK(n48dphdr::valid(st)); st.flags=0;
 {uint8_t v[36]; n48dphdr::build_vsc(v,10); CHECK(v[0]==0&&v[1]==7&&v[2]==5&&v[3]==0x13&&v[20]==6&&v[21]==2&&v[22]==0); n48dphdr::build_vsc(v,8); CHECK(v[21]==1);}
 using n48dphdr::Act; using n48dphdr::decide;
 CHECK(decide(true,false,false,true,10,0)==Act::On);
 CHECK(decide(true,true,true,true,10,0)==Act::None);
 CHECK(decide(true,true,false,true,10,0)==Act::Reload);
 CHECK(decide(true,false,false,true,10,20)==Act::None);    // hold after a transition
 CHECK(decide(true,true,true,false,10,0)==Act::Off);       // a transition is coming: off
 CHECK(decide(false,true,true,true,10,0)==Act::Off);
 CHECK(decide(false,false,true,true,10,0)==Act::None);
 CHECK(decide(true,false,false,false,10,0)==Act::None);
 CHECK(n48dphdr::chroma(1023)==49951&&n48dphdr::chroma(0)==0);
 std::printf(fails?"dphdr: %d FAILED\n":"dphdr: all passed\n",fails); return fails!=0;}
