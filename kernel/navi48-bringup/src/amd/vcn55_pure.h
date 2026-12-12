// VCN55-BEGIN
#pragma once
#include <stdint.h>
namespace n48vcn55 {
enum Layout : uint32_t { Unknown, Hdmi165, Pipe1Dp165, OneDisplay, Hdmi60 };
// The second DisplayPort display (pipe 1) qualifies at ANY mode of the dp2 engine's table, not only 1920x1080 @ 165 Hz
// (raster 2080 x 1136): `pix1` = the pixel clock in Hz of the mode the engine says is scanning this raster (0 = it knows none).
// The bound is the proven mode's clock: a slower pipe 1 asks less of DCFCLK during the VCN window than the 165 Hz one the bracket
// was proven with; a faster one stays refused. The plane stays 1920 x 1080 (the bracket's plane checks are unchanged).
constexpr uint64_t kPipe1ProvenHz=389880000ull;
constexpr bool pipe1Mode(uint32_t h1,uint32_t v1,uint64_t pix1){return (h1==2080&&v1==1136)||(h1&&v1&&pix1&&pix1<=kPipe1ProvenHz);}
constexpr Layout layout(bool noHdmi,bool pipe1,uint32_t h1,uint32_t v1,uint32_t h2,uint32_t v2,uint64_t pix1=0) {
 return noHdmi ? (h2||v2 ? Unknown : pipe1 ? (pipe1Mode(h1,v1,pix1)?Pipe1Dp165:Unknown) :
                 (!h1&&!v1?OneDisplay:Unknown)) :
        pipe1||h1||v1 ? Unknown : h2==2080&&v2==1136 ? Hdmi165 : h2==2200&&v2==1125 ? Hdmi60 : Unknown;
}
constexpr bool qualified(Layout l){return l==Hdmi165||l==Pipe1Dp165||l==OneDisplay;}
constexpr uint32_t pipe(Layout l){return l==Pipe1Dp165?1u:l==Hdmi165?2u:UINT32_MAX;}
constexpr uint32_t owners(Layout l){return l==Pipe1Dp165?11u:l==OneDisplay?9u:15u;}
constexpr uint32_t enabled(Layout l){return l==Pipe1Dp165?11u:l==OneDisplay?9u:13u;}
inline const char*name(Layout l){switch(l){case Hdmi165:return "HDMI165";case Pipe1Dp165:return "pipe-1-DP165";   // the name is kept (logs, tools); since 0.0.998 = any qualified pipe-1 DP mode
 case OneDisplay:return "one-display";case Hdmi60:return "HDMI60-closed";default:return "unknown-closed";}}
inline bool frames(uint32_t delta,uint32_t us,uint32_t hz){
 return us>=250000&&us<=1000000&&uint64_t(delta)*1000000+2000000>=uint64_t(us)*hz&&
  uint64_t(delta)*1000000<=uint64_t(us)*hz+2000000;
}
// No DCF dependency: pipe 1 keeps exactly its retained physical DTO and DET.
// The shared controller independently checks all four DTOs and enables.
// 0.1.174: Tier 2 (navi48-dp4k=2) holds DPPCLK/DISPCLK at 750000 (DID 24), 782608 (DID 23), or 818181 kHz (DID 22, PMFW 1-step round-up).
constexpr bool dppDidOk(uint32_t raw,bool tier2=false){
 return raw==24u||raw==25u||(tier2&&(raw==22u||raw==23u));
}
constexpr bool legacyMainTiming(uint32_t liveHz,bool allowPairRates,uint32_t&eh,uint32_t&ev,uint32_t&es){
 eh=liveHz==160u?3935u:(liveHz==144u||liveHz==120u)?3999u:0u;
 ev=liveHz==160u?2229u:liveHz==144u?2219u:liveHz==120u?2286u:0u;
 es=liveHz==160u?69u:liveHz==144u?59u:liveHz==120u?126u:0u;
 return eh!=0u&&(liveHz==160u||allowPairRates);
}
inline bool pipe1Dto(uint32_t word,uint32_t reference){
 return reference==720000?(word==0xff00d5u||word==0xff00dcu):
        reference==750000?(word==0xff00ccu||word==0xff00d4u):
        reference==782608?(word==0xff00c4u||word==0xff00cbu||word==0xff00ebu||word==0xff00f5u):
        reference==818181?(word==0xff00bcu||word==0xff00c2u||word==0xff00e1u||word==0xff00eau):false;
}
}
// VCN55-END
