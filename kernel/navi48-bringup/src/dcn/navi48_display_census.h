#pragma once
#include "../amd/display_memory_state.h"
#include "navi48_display_census_regs.h"
// Complete census of supported legacy DIO paths. Unknown firmware/GOP streams,
// HPO/UHBR/FRL, cloned routes and non-native compositor chains are REFUSED, never
// silently omitted from NumOfDisplays. No register writes or sink transactions.
namespace n48topology {
struct Census {
    uint32_t otg[4]{},odm[4]{},fe[4]{},feOn[4]{},be[4]{},beOn[4]{},hpd[4]{};
    uint32_t mux[4]{},top[4]{},bot[4]{},opp[4]{},hpo[4]{},frl[2]{};
};
inline bool same(const Census&a,const Census&b){
    for(unsigned i=0;i<4;++i)if(a.otg[i]!=b.otg[i]||a.odm[i]!=b.odm[i]||
        a.fe[i]!=b.fe[i]||a.feOn[i]!=b.feOn[i]||a.be[i]!=b.be[i]||a.beOn[i]!=b.beOn[i]||
        a.hpd[i]!=b.hpd[i]||a.mux[i]!=b.mux[i]||a.top[i]!=b.top[i]||a.bot[i]!=b.bot[i]||
        a.opp[i]!=b.opp[i]||a.hpo[i]!=b.hpo[i])return false;
    return a.frl[0]==b.frl[0]&&a.frl[1]==b.frl[1];
}
inline bool source_pipes(uint32_t odm,uint32_t&pipes){
    pipes=0;const auto count=(odm&3u)+1u;
    if(count>2u)return false;
    for(unsigned i=0;i<count;++i){const auto p=(odm>>(16u+4u*i))&15u;
        if(p>=4u||(pipes&(1u<<p)))return false;pipes|=1u<<p;
    }
    return true;
}
inline bool streams(const n48dm::Record&r){
    if(!n48dm::displays_ready(r)||r.activeMask&~7u)return false;
    uint32_t used=0;
    for(unsigned i=0;i<3;++i)if(r.activeMask&(1u<<i)){
        if(!r.stream[i].owner||!r.stream[i].prepared||!r.stream[i].active||
           !n48dm::valid_pipes(i,r.stream[i].pipes)||(used&r.stream[i].pipes))return false;
        used|=r.stream[i].pipes;
    }
    return true;
}
template<class IO> bool capture(IO&io,const n48dm::Record&r,Census&out,uint32_t&physical){
    out={};physical=0;if(!streams(r)||!io.guard())return false;Census c{};
    auto read=[&](Reg reg,uint32_t&v){uint32_t raw=0;
        if(!io.guard()||!io.read(reg.segment,reg.offset,raw)||raw==0xffffffffu)return false;
        v=raw&reg.mask;return true;
    };
    uint32_t active=0,usedPipes=0;
    for(unsigned i=0;i<4;++i){
        if(!read(Otg[i],c.otg[i])||!read(Hpd[i],c.hpd[i])||!read(Hpo[i],c.hpo[i]))return false;
        if(c.hpo[i])return false; // a legacy encoder census cannot own UHBR
        if(c.otg[i]&1u)active|=1u<<i;
    }
    // Reject an unseen GOP OTG before reading its possibly gated compositor.
    if(active!=r.activeMask)return false;
    for(unsigned i=0;i<2;++i)if(!read(Frl[i],c.frl[i])||c.frl[i])return false;
    for(unsigned i=0;i<4;++i){
        if(!read(FeOn[i],c.feOn[i])||!read(BeOn[i],c.beOn[i]))return false;
        if(c.feOn[i]&&!read(Fe[i],c.fe[i]))return false;
        if(c.beOn[i]&&!read(Be[i],c.be[i]))return false;
    }
    uint32_t routed=0,usedFront=0;
    for(unsigned i=0;i<4;++i)if(c.beOn[i]){
        if(c.be[i]&1u)return false; // dual-link is not this board's owned path
        const auto frontMask=(c.be[i]>>8u)&127u,hpd=(c.be[i]>>28u)&7u;
        if(!frontMask||(frontMask&~15u)||(frontMask&(frontMask-1u))||
           (usedFront&frontMask)||hpd>=4u||(c.hpd[hpd]&0x13u)!=0x12u)return false;
        unsigned front=0;while(!(frontMask&(1u<<front)))++front;
        if(!c.feOn[front]||(c.fe[front]&0x00100000u))return false;
        const auto timing=c.fe[front]&7u;
        if(timing>=4u||!(active&(1u<<timing))||(routed&(1u<<timing)))return false;
        routed|=1u<<timing;usedFront|=frontMask;
    }
    if(routed!=active)return false;
    for(unsigned i=0;i<4;++i)if(bool(c.feOn[i])!=bool(usedFront&(1u<<i)))return false;
    for(unsigned i=0;i<3;++i)if(active&(1u<<i)){
        uint32_t pipes=0;if(!read(Odm[i],c.odm[i])||!source_pipes(c.odm[i],pipes)||
            pipes!=r.stream[i].pipes||(usedPipes&pipes))return false;
        usedPipes|=pipes;
        for(unsigned p=0;p<4;++p)if(pipes&(1u<<p)){
            // The supported native route is OPP p -> MPCC p -> DPP/HUBP p,
            // with no blended lower layer. A firmware composition is unknown.
            if(!read(Mux[p],c.mux[p])||c.mux[p]!=p||!read(Top[p],c.top[p])||c.top[p]!=p||
               !read(Bot[p],c.bot[p])||c.bot[p]!=15u||!read(Opp[p],c.opp[p])||c.opp[p]!=p)return false;
        }
    }
    if(!io.guard())return false;out=c;physical=usedPipes;return true;
}
}
