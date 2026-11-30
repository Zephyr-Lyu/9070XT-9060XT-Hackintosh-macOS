// host test: the pure parts of HDR stage 3 (kernel 0.0.996): geometry accepts ARGB2101010, the 0x711 scaler formats, and what IOPresentment
// makes of them (its AGDCPixelFormatTypeToIOPresentment, transcribed from IOPresentment 26.7.3) against CoreDisplay's masks for 'BGRA' / 'l10r'.
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstring>
static inline void n48_le32(uint8_t *p, uint32_t off, uint32_t v) { p[off]=v; p[off+1]=v>>8; p[off+2]=v>>16; p[off+3]=v>>24; }
static inline void n48_le64(uint8_t *p, uint32_t off, uint64_t v) { n48_le32(p,off,(uint32_t)v); n48_le32(p,off+4,(uint32_t)(v>>32)); }
#include "../k996/kernel/navi48-bringup/src/dcn/navi48_scanout_pure.h"
static int fails=0;
#define CHECK(x) do{if(!(x)){std::printf("FAIL %d: %s\n",__LINE__,#x);fails++;}}while(0)
static uint64_t agdc_to_iop(uint64_t x){ if(!x)return 0; uint64_t r=0;
 r|=x&0x100; r|=(x>>7)&4; r|=(x<<14)&0x1000000; r|=(x<<17)&0x10000000; r|=(x<<13)&0x2000000; r|=(uint64_t)(x&0x1000000)<<10;
 r|=(uint64_t)(x&0x30003)<<32; r|=(uint64_t)(x&0x40004)<<34; return r; }
int main(){
 using namespace n48scan;
 CHECK(geom_check(3840,2160,3840,8,0,false)==kGeomOk);
 CHECK(geom_check(3840,2160,3840,10,0,false)==kGeomOk);
 CHECK(geom_check(3840,2160,3840,9,0,false)==kGeomFormat&&geom_check(3840,2160,3840,26,0,false)==kGeomFormat);
 const uint64_t BGRA=0x1000100000000ull, L10R=0x2000200000000ull, RGHA=0x4000400000000ull;
 CHECK((agdc_to_iop(0x00050005)&BGRA)&&!(agdc_to_iop(0x00050005)&L10R)&&!(agdc_to_iop(0x00050005)&RGHA));   // today: 8-bit only
 CHECK((agdc_to_iop(0x00070007)&BGRA)&&(agdc_to_iop(0x00070007)&L10R)&&!(agdc_to_iop(0x00070007)&RGHA));    // 0.0.996: + 'l10r', never FP16
 CHECK(!(agdc_to_iop(1)&L10R)&&(agdc_to_iop(1)&BGRA));
 std::printf(fails?"stage3: %d FAILED\n":"stage3: all passed\n",fails); return fails!=0; }
