#pragma once
#include <stdint.h>
#include <stddef.h>
// Narrow DIG1/PHYB/HPD2/AUX1 board profile. These are identity/configuration
// checks, never caller-supplied completion claims. No IO or writes here.
namespace n48dpboot {
struct Rule { uint32_t off,mask,value; };
// Exact working AUX timings from dp-ontani capture; HPD numbering in register
// blocks is zero based. Pinmux source: Linux hw_ddc.c MODE_AUX; DCN401's
// AUXN/P_IMPCAL addresses are0, so the legacy calibration sequence is absent.
static constexpr Rule stable[] = {
 // roadmap-4k160 781: DIG_BE_CNTL HPD_SELECT and link-mode bits stay; DIG_FE_SOURCE_SELECT (0x7f00) is NOT
 // stable across a transaction: the VBIOS transmitter DISABLE clears it (live 777 + 780: 0x10000200 -> 0x10000000)
 // and Linux reconnects it on enable (connect_dig_be_to_fe). Its boot value is an INITIAL rule below.
 {0x21b7,7,0}, {0x21e0,0x70000007,0x10000000},
 {0x16ce,0x11750131,0x01140101},
 {0x16d7,0x00073f7f,0x00021c7a},
 {0x16d8,0x703f3770,0x103d1110}, {0x16d9,0x0001ffff,0x4500},
 {0x28d4,0x10000,0x10000}, {0x291d,0x2000,0}, // AUX2 pad, not I2C
 {0x28f7,0x100,0x100}, {0x1762,0x12,0x12}, {0x1764,0x10000000,0x10000000}
};
static constexpr Rule initial[] = {
 {0x21b8,0x37,0x10}, {0x21b9,1,1}, {0x21df,0x37,0x10}, {0x21e1,1,1},
 {0x16d0,0x0101000c,0}, {0x16cf,1,0},
 {0x21e0,0x7f00,0x200}   // 781: DIG BE fed by DIG FE 1 at transaction start
};
inline bool rule(const Rule&r,uint32_t v){return v!=UINT32_MAX&&(v&r.mask)==r.value;}
// 691: Linux hw_ddc.c GPIO_DDC_CONFIG_TYPE_MODE_AUX clears DDC_PAD_I2CMODE
// before AUX use; it does not merely require it. On this card the boot value
// of DC_GPIO_AUX_CTRL_5 is 0x0001f2aa (pads 1..5 in I2C mode). Only pad 2's
// bit is cleared, and only when DC_GPIO_DDC2_MASK already selects AUX mode.
constexpr uint32_t kDdc2Mask=0x28d4,kAuxCtrl5=0x291d,kAuxPad2Mode=0x10000,kDdcPad2I2c=0x2000;
enum PadStep:uint32_t{PadReady=0,PadClear=1,PadBad=2};
inline PadStep aux_pad_step(uint32_t ddc2Mask,uint32_t auxCtrl5,uint32_t&want){
 want=auxCtrl5;
 if(ddc2Mask==UINT32_MAX||auxCtrl5==UINT32_MAX||!(ddc2Mask&kAuxPad2Mode))return PadBad;
 if(!(auxCtrl5&kDdcPad2I2c))return PadReady;
 want=auxCtrl5&~kDdcPad2I2c;return PadClear;
}
// First failing stable/initial rule (index into stable then initial), or -1.
template<class Read> inline int first_failing_rule(Read rd,uint32_t&off,uint32_t&val){
 int n=0;
 for(const auto&r:stable){val=rd(r.off);off=r.off;if(!rule(r,val))return n;++n;}
 for(const auto&r:initial){val=rd(r.off);off=r.off;if(!rule(r,val))return n;++n;}
 return -1;
}
// The AUX block's stable rules (0x16ce..0x16d9: the timings the firmware used on its own AUX) made to hold on the main connector's
// AUX. The firmware writes them on every connector at boot; after a wake from sleep only the main connector's are written back
// (s3RoundPrep), every other connector holds the reset words (0x16d8 reads 0x103d1010), and the transport's guard refuses the first
// step on such a connector. rd(off) reads and wr(off, want, was) writes a seg2 offset in the engine's frame; only a failing rule's
// bits change. Returns the number of words written. Used when the main display moves to another connector (navi48_mainmove.inc).
constexpr uint32_t kAuxRuleFirst=0x16ce,kAuxRuleLast=0x16d9;
template<class Read,class Write> inline unsigned close_aux_rules(Read rd,Write wr){
 unsigned n=0;
 for(const auto&r:stable){
  if(r.off<kAuxRuleFirst||r.off>kAuxRuleLast)continue;
  const uint32_t v=rd(r.off);
  if(v==UINT32_MAX||rule(r,v))continue;
  wr(r.off,(v&~r.mask)|r.value,v);++n;
 }
 return n;
}
// Full captured ROM fingerprint plus literal display-object table comparison.
// FNV is an identity/corruption check on trusted kernel-cached ROM, not signing.
inline uint64_t fingerprint(const uint8_t*b,size_t n){
 uint64_t x=14695981039346656037ull;
 for(size_t i=0;i<n;++i)x=(x^b[i])*1099511628211ull;
 return x;
}
static constexpr uint8_t objectTable[] = {0xc8,0x0,0x1,0x5,0x88,0x6,0x4,0x0,0x13,0x31,0x48,0x0,0x1e,0x21,0x0,0x0,0x0,0x0,0x0,0x0,0x8,0x0,0x0,0x0,0x13,0x32,0x68,0x0,0x1e,0x22,0x0,0x0,0x0,0x0,0x0,0x0,0x80,0x0,0x0,0x0,0x13,0x33,0x88,0x0,0x20,0x21,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x2,0x0,0x0,0xc,0x34,0xa8,0x0,0x20,0x22,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x4,0x0,0x0,0x1,0x4,0x90,0x0,0x2,0x4,0x1,0x0,0x3,0x4,0x0,0x0,0x4,0x8,0xbc,0x34,0x0,0x0,0x0,0x0,0x19,0x8,0x12,0x9,0x1,0x0,0x0,0x0,0xff,0x0,0x0,0x0,0x1,0x4,0x91,0x0,0x2,0x4,0x2,0x0,0x3,0x4,0x0,0x0,0x4,0x8,0xbc,0x34,0x0,0x0,0x0,0x0,0x19,0x8,0x12,0x9,0x2,0x0,0x0,0x0,0xff,0x0,0x0,0x0,0x1,0x4,0x92,0x0,0x2,0x4,0x3,0x0,0x3,0x4,0x0,0x0,0x4,0x8,0xbc,0x34,0x0,0x0,0x0,0x0,0x19,0x8,0x0,0x0,0x3,0x0,0x0,0x0,0xff,0x0,0x0,0x0,0x1,0x4,0x93,0x0,0x2,0x4,0x4,0x0,0x3,0x4,0x0,0x0,0x4,0x8,0xe0,0x2e,0x0,0x0,0x0,0x0,0x19,0x8,0xf,0x7,0x4,0x0,0x0,0x0,0xff,0x0,0x0,0x0};
static constexpr uint8_t asusEdid[] = {0x0,0xff,0xff,0xff,0xff,0xff,0xff,0x0,0x6,0xb3,0x54,0x27,0x1,0x1,0x1,0x1,0x28,0x21,0x1,0x4,0xb5,0x3c,0x22,0x78,0x3b,0xae,0xa0,0xac,0x52,0x40,0xb1,0x24,0xe,0x50,0x54,0x25,0x4a,0x0,0x81,0xc0,0x81,0x40,0x81,0x80,0xa9,0x40,0xd1,0xc0,0x1,0x1,0x1,0x1,0x1,0x1,0x4d,0xd0,0x0,0xa0,0xf0,0x70,0x3e,0x80,0x30,0x20,0x35,0x0,0x55,0x50,0x21,0x0,0x0,0x1a,0x0,0x0,0x0,0xfd,0xc,0x30,0xa0,0x7d,0x7d,0xa0,0x1,0xa,0x20,0x20,0x20,0x20,0x20,0x20,0x0,0x0,0x0,0xfc,0x0,0x58,0x47,0x32,0x37,0x55,0x43,0x53,0xa,0x20,0x20,0x20,0x20,0x20,0x0,0x0,0x0,0xff,0x0,0x53,0x35,0x4c,0x4d,0x54,0x46,0x31,0x39,0x39,0x38,0x31,0x30,0xa,0x2,0x9c};
inline bool equal(const uint8_t*a,const uint8_t*b,size_t n){
 if(!a||!b)return false;for(size_t i=0;i<n;++i)if(a[i]!=b[i])return false;return true;
}
inline bool board(const uint8_t*b,size_t n){
 return b&&n==131072&&fingerprint(b,n)==0x6b00fabd5a616f73ull&&equal(b+0x22ac,objectTable,sizeof(objectTable));
}
// roadmap-4k160 E13: no RDNA4FB build publishes AtomBIOS,DiagnosticImage. Its published, parsed
// facts of the SAME expansion-ROM image identify this exact board instead (captured 9 Nov 2026):
// ImageName "NAVI48.bin", FirmwareRevision 386400324, FirmwareCapability 16384, 4 connectors
// "DisplayPort/ddc0/hpd1,DisplayPort/ddc1/hpd2,DisplayPort/ddc2/hpd3,HDMI-A/ddc3/hpd4", source
// "PCI-expansion-ROM". All six must match exactly; there is no partial or fuzzy acceptance.
static constexpr char kFactImage[]="NAVI48.bin";
static constexpr char kFactConnectors[]="DisplayPort/ddc0/hpd1,DisplayPort/ddc1/hpd2,DisplayPort/ddc2/hpd3,HDMI-A/ddc3/hpd4";
static constexpr char kFactSource[]="PCI-expansion-ROM";
constexpr uint64_t kFactRevision=386400324u,kFactCapability=16384u,kFactConnectorCount=4u;
inline bool cstrEqual(const char*a,size_t an,const char*b){
 if(!a)return false;size_t i=0;for(;b[i];++i)if(i>=an||a[i]!=b[i])return false;return i==an;
}
inline bool boardFacts(const char*image,size_t imageLen,uint64_t revision,uint64_t capability,uint64_t count,
                       const char*connectors,size_t connectorsLen,const char*source,size_t sourceLen){
 return cstrEqual(image,imageLen,kFactImage)&&revision==kFactRevision&&capability==kFactCapability&&
  count==kFactConnectorCount&&cstrEqual(connectors,connectorsLen,kFactConnectors)&&cstrEqual(source,sourceLen,kFactSource);
}
inline bool sinkIdentity(const uint8_t*b,size_t n){
 if(!b||(n!=128&&n!=384)||!equal(b,asusEdid,sizeof(asusEdid)))return false;
 if(n==128)return true; // compatibility with the original base-only cache
 // Full DisplayID readback from this monitor, SHA256 8ddf49be29c9385a...
 if(b[126]!=2||fingerprint(b,n)!=0x6f1bea4c7a8f6545ull)return false;
 for(unsigned block=0;block<3;block++){uint8_t sum=0;for(unsigned i=0;i<128;i++)sum+=b[block*128+i];if(sum)return false;}
 return true;
}
// Captured ASUS XG27UCS: DP1.2 base advertises extended receiver capabilities.
// The extended block is DP1.4/HBR3x4/TPS4, direct receiver (no downstream port),
// 8b10b, no MST. Current D0 and no LTTPR are required, not assumed from EDID.
static constexpr uint8_t baseCaps[16]={0x12,0x14,0xc4,0x81,1,0,1,0x80,2,0,6,0,0,0,0x82,0};
static constexpr uint8_t extCaps[16] ={0x14,0x1e,0xc4,0x81,1,0,1,0x80,2,0,6,0,0,0,0x82,0};
// DOWN_STREAM_PORT_COUNT (byte 7) bit 6 = MSA_TIMING_PAR_IGNORED is the monitor's Adaptive-Sync switch: the XG27UCS
// reports 0xc0 instead of 0x80 with "Variable Refresh Rate" on in its menu. The same receiver either way: that bit is not compared.
inline bool equal_caps(const uint8_t*a,const uint8_t*ref){
 for(unsigned i=0;i<16;i++){const uint8_t m=i==7?(uint8_t)0xbfu:(uint8_t)0xffu;if((a[i]&m)!=(ref[i]&m))return false;}
 return true;
}
inline bool receiver(const uint8_t*b,const uint8_t*e,uint8_t mst,uint8_t power,const uint8_t*lttpr){
 return equal_caps(b,baseCaps)&&equal_caps(e,extCaps)&&!(mst&1)&&power==1&&
  lttpr&&lttpr[2]==0&&lttpr[0]!=0xff&&lttpr[1]!=0xff&&lttpr[3]!=0xff;
}
// Linux training_wait: 8b10b CR uses100us atDPCD1.4, EQ interval2 is8ms.
static constexpr uint32_t crUs=100,eqUs=8000;
// 693: which receiver() condition failed, for the pre-pause log.
enum ReceiverCheck:uint32_t{RxOk=0,RxBase=1,RxExt=2,RxMst=3,RxPower=4,RxLttpr=5};
inline ReceiverCheck receiver_check(const uint8_t*b,const uint8_t*e,uint8_t mst,uint8_t power,const uint8_t*lttpr){
 if(!equal_caps(b,baseCaps))return RxBase;
 if(!equal_caps(e,extCaps))return RxExt;
 if(mst&1)return RxMst;
 if(power!=1)return RxPower;
 if(!lttpr||lttpr[2]!=0||lttpr[0]==0xff||lttpr[1]==0xff||lttpr[3]==0xff)return RxLttpr;
 return RxOk;
}
}
