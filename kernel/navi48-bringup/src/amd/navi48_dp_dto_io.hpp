#pragma once
#include "navi48_dp_shared_clock.hpp"

// DCN401 register adapter. regDPPCLK{0..3}_DTO_PARAM BASE_IDX1 offsets99..9c;
// CTRL a8 enables at0,3,6,9; DTO_CTRL b6 double-buffer bits1,5,9,13.
// The segment base MUST come from this device's IP discovery. This object
// does not obtain ownership and must only run inside the retained owner.
namespace n48shared {
struct Registers {
    void *ctx = nullptr;
    uint32_t base1 = 0;
    uint64_t dwords = 0;
    bool (*owned)(void *) = nullptr;
    bool (*read)(void *, uint32_t, uint32_t *) = nullptr;
    bool (*write)(void *, uint32_t, uint32_t) = nullptr;
    bool valid() const {
        return owned && read && uint64_t(base1) + 0xb6 < dwords &&
            uint64_t(base1) + 0xb6 <= UINT32_MAX && 0x16e75u < dwords;
    }
    bool get(uint32_t addr, uint32_t &word) const {
        return addr < dwords && owned(ctx) && read(ctx, addr, &word) &&
            word != UINT32_MAX && owned(ctx);
    }
    struct Raw {
        uint32_t clock[7]{}, dto[Pipes]{}, ctrl = 0, db = 0;
    };
    // Only after an authenticated, completed inverse. Two consecutive fresh
    // samples must still match EXACTLY. Linux DCN4.1 sh_mask identifies these
    // four bits as DISP/DPP CHGTOG/DONETOG, not divisors or clock mode bits.
    // Require each request/completion pair to agree and both CHG_DONE bits.
    static bool sameAfterInverse(const Raw&a,const Raw&b){
        constexpr uint32_t toggles=0x00660000u;
        if(a.ctrl!=b.ctrl||a.db!=b.db||(b.db&0x2222u))return false;
        for(unsigned n=0;n<7;n++)if(((a.clock[n]^b.clock[n])&
            (n==3?~toggles:UINT32_MAX))!=0)return false;
        for(unsigned n=0;n<Pipes;n++)if(a.dto[n]!=b.dto[n])return false;
        for(unsigned n=0;n<2;n++){
            const uint32_t d=(n?a:b).clock[3];
            if((d&n48dal::kDentistChgDone)!=n48dal::kDentistChgDone||
               ((d>>17)&1)!=((d>>18)&1)||((d>>21)&1)!=((d>>22)&1))return false;
        }
        return true;
    }
    // roadmap-4k160 776: as sameAfterInverse, but the completed inverse may land
    // one DFS step above the boot floor (PMFW rounds 600 -> 620689 kHz). Only the
    // DISP/DPP divider fields (DFS0, DFS1, DENTIST 6:0, 14:8, 30:24) may differ;
    // PLL, DPREF, DCF, DTB, DTO, CTRL and DB stay exact. The caller decodes b and
    // must accept only 600000/620689 kHz with DENTIST agreeing.
    static bool sameAfterRoundedInverse(const Raw&a,const Raw&b){
        constexpr uint32_t toggles=0x00660000u,dividers=0x7f007f7fu;
        if(a.ctrl!=b.ctrl||a.db!=b.db||(b.db&0x2222u))return false;
        for(unsigned n=0;n<7;n++){
            if(n==1||n==2){if(b.clock[n]!=a.clock[n]&&!(a.clock[n]==30u&&b.clock[n]==29u))return false;continue;}
            if(((a.clock[n]^b.clock[n])&(n==3?~(toggles|dividers):UINT32_MAX))!=0)return false;
        }
        for(unsigned n=0;n<Pipes;n++)if(a.dto[n]!=b.dto[n])return false;
        for(unsigned n=0;n<2;n++){
            const uint32_t d=(n?a:b).clock[3];
            if((d&n48dal::kDentistChgDone)!=n48dal::kDentistChgDone||
               ((d>>17)&1)!=((d>>18)&1)||((d>>21)&1)!=((d>>22)&1))return false;
        }
        return true;
    }
    bool sample(Raw &v) const {
        const uint32_t regs[] = { n48dal::kRegPllReq, n48dal::kRegDfs0,
            n48dal::kRegDfs1, n48dal::kRegDentist, 0x16e6fu, 0x16e72u, 0x16e75u };
        if (!valid()) return false;
        for (unsigned n = 0; n < 7; ++n) if (!get(regs[n], v.clock[n])) return false;
        if (!get(base1 + 0xa8, v.ctrl) || !get(base1 + 0xb6, v.db) || (v.db & 0x2222u)) return false;
        for (unsigned n = 0; n < Pipes; ++n) if (!get(base1 + 0x99 + n, v.dto[n])) return false;
        return true;
    }
// VCN50-BEGIN
    bool snapshot(Snapshot &out, bool vcnWindow = false) const {
#if 0
// VCN50-END
    bool snapshot(Snapshot &out) const {
// VCN50-BEGIN
#endif
// VCN50-END
        Raw a{}, b{};
        if (!sample(a) || !sample(b) || a.ctrl != b.ctrl || a.db != b.db) return false;
// VCN50-BEGIN
        for (unsigned n = 0; n < 7; ++n) {
            if(n==5&&vcnWindow){if(!n48vcn50::did(a.clock[n])||!n48vcn50::did(b.clock[n]))return false;}
            else if(a.clock[n]!=b.clock[n])return false;
        }
#if 0
// VCN50-END
        for (unsigned n = 0; n < 7; ++n) if (a.clock[n] != b.clock[n]) return false;
// VCN50-BEGIN
#endif
// VCN50-END
        for (unsigned n = 0; n < Pipes; ++n) if (a.dto[n] != b.dto[n]) return false;
        out = {};
        out.clock = n48dal::decode_clocks(a.clock[0], a.clock[1], a.clock[2], a.clock[3]);
        if (!out.clock.ok) return false;
        for (unsigned n = 4; n < 7; ++n) if (!n48dal::dfs_did_ok(a.clock[n])) return false;
        out.dprefKHz = n48dal::did_khz(out.clock.vcoKhz, a.clock[4]);
        out.dcfKHz = n48dal::did_khz(out.clock.vcoKhz, a.clock[5]);
        out.dtbKHz = n48dal::did_khz(out.clock.vcoKhz, a.clock[6]);
        out.knownMask = 15;
        out.dentist = a.clock[3];
        for (unsigned n = 0; n < Pipes; ++n) {
            out.dto[n] = a.dto[n];
            if (a.ctrl & (1u << (3 * n))) out.enabledMask |= 1u << n;
        }
        return owned(ctx);
    }
// VCN56-BEGIN
    // Explicit baseline for non-HDMI VCN. No changes to snapshot(), inverse,
    // or generic round readers. BOTH DCF samples must be in this layout's set.
    bool retainedSnapshot(Snapshot&out,uint32_t steady,bool window) const {
        Raw a{},b{};
        if(!sample(a)||!sample(b)||a.ctrl!=b.ctrl||a.db!=b.db)return false;
        for(unsigned n=0;n<7;++n){
            if(n==5){if(!n48vcn56::did(a.clock[n],steady,window)||!n48vcn56::did(b.clock[n],steady,window))return false;}
            else if(a.clock[n]!=b.clock[n])return false;
        }
        for(unsigned n=0;n<Pipes;++n)if(a.dto[n]!=b.dto[n])return false;
        out={};out.clock=n48dal::decode_clocks(a.clock[0],a.clock[1],a.clock[2],a.clock[3]);
        if(!out.clock.ok)return false;
        for(unsigned n=4;n<7;++n)if(!n48dal::dfs_did_ok(a.clock[n]))return false;
        out.dprefKHz=n48dal::did_khz(out.clock.vcoKhz,a.clock[4]);
        out.dcfKHz=n48dal::did_khz(out.clock.vcoKhz,a.clock[5]);
        out.dtbKHz=n48dal::did_khz(out.clock.vcoKhz,a.clock[6]);out.knownMask=15;
        for(unsigned n=0;n<Pipes;++n){out.dto[n]=a.dto[n];if(a.ctrl&(1u<<(3*n)))out.enabledMask|=1u<<n;}
        return owned(ctx);
    }
// VCN56-END
// VCN57-BEGIN
    // DP165 powered window only. Both DCF samples are qualified independently;
    // outside it snapshot() still requires exact two-sample equality. Landing
    // uses snapshot(), followed by the full held checks and stable poll pair.
    bool poweredSnapshot57(Snapshot&out) const {
        Raw a{},b{};
        if(!sample(a)||!sample(b)||a.ctrl!=b.ctrl||a.db!=b.db)return false;
        for(unsigned n=0;n<7;++n){
            if(n==5){if(!n48vcn57::powered(a.clock[n])||!n48vcn57::powered(b.clock[n]))return false;}
            else if(a.clock[n]!=b.clock[n])return false;
        }
        for(unsigned n=0;n<Pipes;++n)if(a.dto[n]!=b.dto[n])return false;
        out={};out.clock=n48dal::decode_clocks(a.clock[0],a.clock[1],a.clock[2],a.clock[3]);
        if(!out.clock.ok)return false;
        for(unsigned n=4;n<7;++n)if(!n48dal::dfs_did_ok(a.clock[n]))return false;
        out.dprefKHz=n48dal::did_khz(out.clock.vcoKhz,a.clock[4]);
        out.dcfKHz=n48dal::did_khz(out.clock.vcoKhz,a.clock[5]);
        out.dtbKHz=n48dal::did_khz(out.clock.vcoKhz,a.clock[6]);out.knownMask=15;
        for(unsigned n=0;n<Pipes;++n){out.dto[n]=a.dto[n];if(a.ctrl&(1u<<(3*n)))out.enabledMask|=1u<<n;}
        return owned(ctx);
    }
// VCN57-END
// VCN60-BEGIN
    // 933 DP165 only. A raw mismatch outside the proof fields is not a
    // clock fault. DFS current dividers, completed DENTIST dividers, PLL,
    // enable and DTO phase/modulo are the proof. No HUBP/flip/cursor reads.
    bool snapshot60(Snapshot&out,bool window,n48vcn60::Failure&f) const {
        using namespace n48vcn60;
        if(!check(valid(),ReaderValid,base1,f))return false;
        Raw a{},b{};
        const uint32_t regs[]={n48dal::kRegPllReq,n48dal::kRegDfs0,n48dal::kRegDfs1,
            n48dal::kRegDentist,0x16e6fu,0x16e72u,0x16e75u};
        const Id ids[]={Pll,DispDfs,DppDfs,Dentist,Dpref,Dcf,Dtb};
        const uint32_t masks[]={0xffff01ffu,UINT32_MAX,UINT32_MAX,0x7f18007fu,UINT32_MAX,UINT32_MAX,UINT32_MAX};
        const auto word=[&](uint32_t addr,uint32_t&v,Id id){const bool ok=get(addr,v);return check(ok,id,v,f);};
        Raw* samples[]={&a,&b};
        for(auto*r:samples){
            for(unsigned n=0;n<7;++n)if(!word(regs[n],r->clock[n],ids[n]))return false;
            if(!word(base1+0xa8,r->ctrl,Enable)||
               !word(base1+0xb6,r->db,DtoDb)||!check(!(r->db&0x2222u),DtoDb,r->db,f))return false;
            for(unsigned n=0;n<Pipes;++n)if(!word(base1+0x99+n,r->dto[n],Id(Dto0+n)))return false;
            if(!check(window?n48vcn57::powered(r->clock[5]):n48vcn57::steady(r->clock[5],true),Dcf,r->clock[5],f))return false;
            if(!check(n48dal::dentist_chg_done(r->clock[3]),DentistDone,r->clock[3],f))return false;
            if(!check(n48dal::dentist_disp_w(r->clock[3])==r->clock[1]&&
               n48dal::dentist_dpp_w(r->clock[3])==r->clock[2],DentistAgree,r->clock[3],f))return false;
        }
        for(unsigned n=0;n<7;++n){
            if(n==5&&window)continue;
            if(!check(!((a.clock[n]^b.clock[n])&(window?masks[n]:UINT32_MAX)),ids[n],b.clock[n],f))return false;
        }
        if(!check(!((a.ctrl^b.ctrl)&(window?0x249u:UINT32_MAX)),Enable,b.ctrl,f)||
           !check(!((a.db^b.db)&(window?0x2222u:UINT32_MAX)),DtoDb,b.db,f))return false;
        for(unsigned n=0;n<Pipes;++n)if(!check(!((a.dto[n]^b.dto[n])&(window?DtoMask:UINT32_MAX)),Id(Dto0+n),b.dto[n],f))return false;
        out={};out.clock=n48dal::decode_clocks(b.clock[0],b.clock[1],b.clock[2],b.clock[3]);
        for(unsigned n=0;n<7;++n)out.raw60[n]=b.clock[n];
        if(!check(out.clock.ok,Decode,b.clock[0],f))return false;
        for(unsigned n=4;n<7;++n)if(!check(n48dal::dfs_did_ok(b.clock[n]),ids[n],b.clock[n],f))return false;
        out.dprefKHz=n48dal::did_khz(out.clock.vcoKhz,b.clock[4]);
        out.dcfKHz=n48dal::did_khz(out.clock.vcoKhz,b.clock[5]);
        out.dtbKHz=n48dal::did_khz(out.clock.vcoKhz,b.clock[6]);out.knownMask=15;
        for(unsigned n=0;n<Pipes;++n){out.dto[n]=b.dto[n];if(b.ctrl&(1u<<(3*n)))out.enabledMask|=1u<<n;}
        return owned(ctx);
    }

// VCN60-END
    bool set(unsigned pipe, uint32_t expected, uint32_t next, bool *attempted) const {
        if (!attempted) return false;
        *attempted = false;
        if (!valid() || !write || pipe >= Pipes || ((expected ^ next) & ~DtoMask)) return false;
        uint32_t db = 0, word = 0;
        if (!get(base1 + 0xb6, db) || (db & 0x2222u) ||
            !get(base1 + 0x99 + pipe, word) || word != expected || !owned(ctx)) return false;
        *attempted = true; // set BEFORE a possible partial MMIO mutation
        if (!write(ctx, base1 + 0x99 + pipe, next) || !owned(ctx)) return false;
        return get(base1 + 0x99 + pipe, word) && word == next;
    }
};
} // namespace n48shared
