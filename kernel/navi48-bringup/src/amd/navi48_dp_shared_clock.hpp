#pragma once
// VCN50-BEGIN
#include "vcn50_pure.h"
// VCN50-END
// VCN56-BEGIN
#include "vcn56_pure.h"
// VCN56-END
// VCN60-BEGIN
#include "vcn60_pure.h"
// VCN60-END
#include <stdint.h>
#include "dpp_dto_plan.hpp"
#include "smu_dal_pure.h"
// VCN57-BEGIN
#include "vcn57_pure.h"
// VCN57-END

// Internal, dormant driver candidate. No selector, boot hook, ownership grant,
// thermal-policy bypass or display programming lives here. Io callbacks must
// be bound to the retained kernel owner; mocks only qualify control flow.
namespace n48shared {
constexpr unsigned Pipes = 4;
constexpr uint32_t DtoMask = 0x00ff00ffu;
constexpr uint64_t BudgetUs = 8000000;
enum class State : uint32_t { Fresh, Raising, Held, Returning, Restored, Faulted, Cancelling, Cancelled };
enum class Fault : uint32_t { None, Admission, Owner, Deadline, Snapshot, Plan, Send, Dto, Return60 };
enum class Domain : uint32_t { Disp = 6, Dpp = 7 };
struct Lease { uint32_t token = 0, generation = 0; uint64_t epoch = 0; };
struct Snapshot {
// VCN60-BEGIN
    uint32_t raw60[7]{};
// VCN60-END
    n48dal::Decoded clock{};
    uint32_t dto[Pipes]{};
    uint32_t knownMask = 0, enabledMask = 0;
    uint32_t dprefKHz = 0, dcfKHz = 0, dtbKHz = 0;
    uint32_t dentist = 0;   // The raw DENTIST_DISPCLK_CNTL word of the first sample (log / S3 cold-dentist rule only)
};
struct Plan {
    // Physical mapping must come from the owned plane/BO state, not DML's
    // logical indices. No hard-coded assignment of HDMI to physical pipe2.
    uint32_t ownerMask = 0, mainMask = 0, hdmiMask = 0;
    uint32_t requiredKHz[Pipes]{};
    bool dcf750 = false;   // E2 opt-in: DCF may read 750000 (PMFW rounding of the 720 floor)
    bool roundedDisplay = false; // accept only observed 720/750 MHz, separately per domain
    bool noSecondary = false;    // roadmap-4k160 852 (H2): no second display: hdmiMask must be 0 (otherwise exactly one HDMI pipe)
    uint32_t floorMhz = 0;       // 0 = legacy 720 MHz; explicit Tier 2 opt-in: 750 or 782 MHz
};
struct Write { bool attempted = false, ack = false, complete = false; uint32_t rawReply = 0; };
struct Io {
    void *ctx = nullptr;
    // CPU-only: lease, epoch, traffic receipt, memory floor, all writers/BO
    // lifetime and board/power policy. Never fabricate these from saved JSON.
    bool (*guard)(void *, const Lease &) = nullptr;
    uint64_t (*now)(void *) = nullptr;
    // Coherent clocks + all four DTOs, before/after shared-clock comparison.
    bool (*snapshot)(void *, Snapshot *) = nullptr;
    // DAL SetHardMin + domain completion, with the same owner and deadline.
    // ACK/raw reply never substitutes for the following hardware readback.
    bool (*floor)(void *, Domain, uint32_t, uint64_t, Write *) = nullptr;
    // Compare current word to expected immediately before the write. Preserve
    // other bits and clock enables. Set attempted before the first MMIO write.
    bool (*dto)(void *, unsigned, uint32_t expected, uint32_t next, uint64_t, bool *attempted) = nullptr;
    // Requires returned single-pipe60 timing and actual 60/165 measurements,
    // plus a quiesced/pinned producer. No register writes or handback here.
    bool (*measured60_165)(void *, const Lease &, uint64_t) = nullptr;
    // CPU-only sticky retention: no firmware retry, restore or pin release.
    void (*retainFault)(void *, Fault) = nullptr;
    // Optional: unchanged original scanout/transport + a fresh 60/165Hz
    // measurement. Never supplied by a user boolean. No mode was programmed.
    bool (*preparation60_165)(void *, const Lease &, uint64_t) = nullptr;
};
struct Report {
    State state = State::Fresh; Fault first = Fault::None;
    bool mutationPossible = false;
    uint32_t floorAttempts = 0, dtoAttempts = 0;
    uint32_t lastRawReply = 0;
    uint32_t raisedDispKHz = 0, raisedDppKHz = 0, restDispKHz = 0, restDppKHz = 0;
    uint32_t cancelFloorAttempts = 0, cancelDtoAttempts = 0;
    bool cancelAttempted = false, cancelComplete = false;
    Fault cancelFirst = Fault::None;
};
inline bool valid(const Io &i) {
    return i.guard && i.now && i.snapshot && i.floor && i.dto && i.measured60_165 && i.retainFault;
}
inline unsigned bits(uint32_t x) { unsigned n = 0; for (; x; x &= x - 1) ++n; return n; }
inline uint32_t floorTargetKHz(uint32_t floorMhz) {
    return floorMhz == 782u ? 782608u : floorMhz == 750u ? 750000u : 720000u;
}
inline bool valid(const Plan &p) {
    if (p.floorMhz != 0u && p.floorMhz != 720u && p.floorMhz != 750u && p.floorMhz != 782u) return false;
    const uint32_t maxReq = floorTargetKHz(p.floorMhz);
    if (!p.ownerMask || (p.ownerMask & ~15u) || bits(p.mainMask) != 2 || (p.noSecondary ? p.hdmiMask != 0u : bits(p.hdmiMask) != 1) ||
        (p.mainMask & p.hdmiMask) || ((p.mainMask | p.hdmiMask) & ~p.ownerMask)) return false;
    for (unsigned n = 0; n < Pipes; ++n) {
        const uint32_t bit = 1u << n, r = p.requiredKHz[n];
        if (r && (!(p.ownerMask & bit) || r < 1000 || r > maxReq)) return false;
        if ((p.mainMask & bit) && r < 705882) return false;
        if ((p.hdmiMask & bit) && r < 392470) return false;
    }
    return true;
}
// roadmap-4k160 776: PMFW (IF33) rounds a 600 MHz hard-min one DFS step up, to
// 620689 kHz (DID 29), exactly as it rounds 720 to 750 (DID 24). Either value is
// an accepted "returned" floor; both are >= the boot 600000 kHz (DID 30).
inline bool restKHz(uint32_t k){return k==600000||k==620689;}
inline bool gridKHz(uint32_t k){return restKHz(k)||k==720000||k==750000||k==782608||k==818181;}
inline uint32_t gridDid(uint32_t k){return k==600000?30u:k==620689?29u:k==720000?25u:k==750000?24u:k==782608?23u:k==818181?22u:0u;}
inline bool floorActualOk(uint32_t mhz,uint32_t actual){
    if(mhz==600u)return restKHz(actual);
    if(mhz==720u)return actual==720000u||actual==750000u;
    if(mhz==750u)return actual==750000u||actual==782608u;
    if(mhz==782u)return actual==782608u||actual==818181u;
    return false;
}
inline bool floorRoundedUp(uint32_t mhz,uint32_t actual){
    return (mhz==720u&&actual==750000u)||(mhz==750u&&actual==782608u)||(mhz==782u&&actual==818181u);
}
// VCN50-BEGIN
inline bool clocks(const Snapshot &s, uint32_t disp, uint32_t dpp, bool dcf750 = false, bool vcnWindow = false) {
#if 0
// VCN50-END
inline bool clocks(const Snapshot &s, uint32_t disp, uint32_t dpp, bool dcf750 = false) {
// VCN50-BEGIN
#endif
// VCN50-END
    const auto &c = s.clock;
    return c.ok && c.dentAgree && c.chgDone && c.vcoKhz == 4500000 &&
        c.dispKhz == disp && c.dppKhz == dpp &&
        gridKHz(disp) && gridKHz(dpp) &&
        c.dispDid == gridDid(disp) && c.dppDid == gridDid(dpp) &&
        s.dprefKHz == 720000 && s.dtbKHz == 720000 &&
// VCN50-BEGIN
        (vcnWindow?n48vcn50::khz(s.dcfKHz):(s.dcfKHz == 720000 || (dcf750 && s.dcfKHz == 750000)));
#if 0
// VCN50-END
        (s.dcfKHz == 720000 || (dcf750 && s.dcfKHz == 750000));
// VCN50-BEGIN
#endif
// VCN50-END
}
// VCN56-BEGIN
// Explicit retained baseline, used only by the non-HDMI VCN path. The
// original clocks() and all non-VCN callers keep their exact predicates.
inline bool retainedClocks(const Snapshot&s,uint32_t disp,uint32_t dpp,uint32_t steady,bool window) {
 const auto&c=s.clock;
 return c.ok&&c.dentAgree&&c.chgDone&&c.vcoKhz==4500000&&
  c.dispKhz==disp&&c.dppKhz==dpp&&
  gridKHz(disp)&&gridKHz(dpp)&&
  c.dispDid==gridDid(disp)&&c.dppDid==gridDid(dpp)&&s.dprefKHz==720000&&s.dtbKHz==720000&&
  n48vcn56::khz(s.dcfKHz,steady,window);
}
// VCN56-END
class Controller {
    Io io{}; Lease lease{}; Snapshot saved{}, expected{};
    uint32_t planned[Pipes]{};
    uint32_t targetEnabledMask = 0;
    bool dcf750 = false;
    Plan activePlan{};
    uint32_t dispKHz=600000,dppKHz=600000,heldDispKHz=0,heldDppKHz=0;
    // roadmap-4k160 827 (D1b-2): the rest clocks a raise starts from. 600000 at boot; a completed return leaves what PMFW gave for
    // the 600 MHz floor (600000 or 620689, restKHz) and the next raise of the same boot must start from exactly that.
    uint32_t baseDispKHz=600000,baseDppKHz=600000;
    // Option 4, stage 6 (the 4K as the second display beside a foreign main display): the boot's clock floors are ANOTHER owner's
    // raised floors (720000 / 750000, navi48_foreign_clock.inc), kept for the whole boot because the second display's 4K60 needs them.
    // They are this controller's rest clocks then: a raise starts from them (its two floor messages ask for what is already there),
    // and a return / cancellation restores the DTOs only and never lowers a floor (the DTO ratios of the running displays were made
    // against that reference: the 600 MHz floors would underclock them). Set once, by boot_rebase_external, before any raise.
    bool extFloor=false;
    bool rest(uint32_t k) const { return restKHz(k) || (extFloor && (k==720000||k==750000)); }
    // (S3 resume) after a system sleep the card starts cold and no UEFI/VBIOS display init runs: DENTIST_DISPCLK_CNTL keeps its
    // reset dividers (0.1.61: 0x64190064) while the DFS dividers PMFW gave read 0x1e/0x1e (600 MHz). At boot the UEFI init had written
    // DENTIST to match; PMFW rewrites it with every DFS change (boot log: 0x1e7f1e1e -> 0x1e1f1818 -> 0x18791818 on the 720/750 raise).
    // So ONLY a rest snapshot taken before the first DFS change after a resume may show the two disagree; every later check keeps
    // the full rule (after the raise PMFW has written DENTIST again).
    // PMFW rewrites only the W field of the domain it changed (0.1.62: the DISP floor to 720 left DENTIST's DPP field at the
    // cold 0x64 -> the floor's own check refused after the mark). Each field must equal its DFS divider OR still hold the cold value
    // recorded at the resume; the rule ends by itself once a snapshot agrees fully (both fields written by PMFW).
    bool s3ColdDentist=false;
    uint32_t coldDispW=0, coldDppW=0;
    bool dentOk(const Snapshot &s) const {
        if (s.clock.dentAgree) return true;
        if (!s3ColdDentist || !s.clock.chgDone) return false;
        const uint32_t dw = s.dentist & 0x7Fu, pw = (s.dentist >> 24) & 0x7Fu;
        return (dw == s.clock.dispDid || dw == coldDispW) && (pw == s.clock.dppDid || pw == coldDppW);
    }
    bool restClocks(const Snapshot &s, uint32_t d, uint32_t p, bool dcf) const {
        if (clocks(s, d, p, dcf)) return true;
        if (s.clock.dentAgree || !dentOk(s)) return false;
        Snapshot t = s; t.clock.dentAgree = true; return clocks(t, d, p, dcf);
    }
    void dentSeen(const Snapshot &s) { if (s.clock.dentAgree) s3ColdDentist = false; }
    bool prefixKnown=false;
    uint64_t begin = 0, last = 0, end = 0;
    Report result{};
// VCN57-BEGIN
    // Written only by the retained owner. VCN IRQ readers can overlap down;
    // atomic publication keeps their read path independent of the mailbox.
    uint32_t vcn57DcfKHz = 0;
    uint64_t vcn57Receipt = 0;
    bool exactDcf57(const Snapshot&s) const {
        const auto k=__atomic_load_n(&vcn57DcfKHz,__ATOMIC_ACQUIRE);
        return !k||s.dcfKHz==k;
    }
// VCN57-END
    bool fail(Fault f,bool cancelKnownPrefix=false) {
        if(result.state==State::Faulted||result.state==State::Cancelled)return false;
        if(result.state==State::Cancelling){
            if(result.cancelFirst==Fault::None)result.cancelFirst=f;
            if(result.first==Fault::None)result.first=f;
        }else if(result.first==Fault::None)result.first=f;
        // Only a fully completed, coherently observed prefix can be undone.
        // No response/read failure, timeout, lost owner or attempted DTO write
        // without verified completion ever reaches this branch.
        if(cancelKnownPrefix&&result.state==State::Raising&&prefixKnown&&io.preparation60_165){
            (void)cancelPrepare(end);
            return false; // preserve the original failed operation, even if cancelled
        }
        result.state=State::Faulted;
        io.retainFault(io.ctx,result.first==Fault::None?f:result.first);
        return false;
    }
    bool alive() {
        // guard itself is checked against the deadline on return, too.
        const auto a = io.now(io.ctx);
        if (a < last || a < begin || a >= end) return fail(Fault::Deadline);
        last = a;
        if (!io.guard(io.ctx, lease)) return fail(Fault::Owner);
        const auto b = io.now(io.ctx);
        if (b < last || b >= end) return fail(Fault::Deadline);
        last = b; return true;
    }
    bool window(uint64_t deadline) {
        begin = last = io.now(io.ctx);
        if (begin >= deadline || begin > UINT64_MAX - BudgetUs) return false;
        end = deadline < begin + BudgetUs ? deadline : begin + BudgetUs;
        return true;
    }
    Snapshot lastRead{};uint32_t lastReadOk=0;   // Log only (the last snapshot any step read)
    bool read(Snapshot &s) {
        if (!alive()) return false;
        const bool ok = io.snapshot(io.ctx, &s);
        lastRead = s; lastReadOk = ok ? 1u : 2u;
        if (!alive()) return false;
        return ok ? true : fail(Fault::Snapshot);
    }
    bool check(uint32_t disp, uint32_t dpp) {
        Snapshot s{};
        if (!read(s)) return false;
// VCN57-BEGIN
        if(!exactDcf57(s))return fail(Fault::Snapshot);
// VCN57-END
        if (!restClocks(s, disp, dpp, dcf750) || s.knownMask != 15 || s.enabledMask != expected.enabledMask)
            return fail(Fault::Snapshot);
        for (unsigned n = 0; n < Pipes; ++n)
            if (s.dto[n] != expected.dto[n]) return fail(Fault::Snapshot);
        dentSeen(s);
        return true;
    }
    bool setFloor(Domain domain, uint32_t mhz) {
        if (!alive()) return false;
        // Even an attempted-but-unacknowledged write may have taken effect.
        result.mutationPossible = true;
        prefixKnown=false;
        Write w{}; const bool ok = io.floor(io.ctx, domain, mhz, end, &w);
        result.floorAttempts += w.attempted ? 1u : 0u;
        if(result.state==State::Cancelling)result.cancelFloorAttempts+=w.attempted?1u:0u;
        result.lastRawReply = w.rawReply;
        if (!alive()) return false;
        if (!ok || !w.attempted || !w.ack || !w.complete) return fail(Fault::Send);
        Snapshot s{};if(!read(s))return false;
// VCN57-BEGIN
        if(!exactDcf57(s))return fail(Fault::Snapshot);
// VCN57-END
        const uint32_t actual=domain==Domain::Disp?s.clock.dispKhz:s.clock.dppKhz;
        const uint32_t nextDisp=domain==Domain::Disp?actual:dispKHz;
        const uint32_t nextDpp=domain==Domain::Dpp?actual:dppKHz;
        // The reply is kHz on this IF33 firmware. It must agree with BOTH
        // DFS/DENTIST reads; neither a response nor a target substitutes for it.
        if(!floorActualOk(mhz,actual)||
           w.rawReply!=actual||!restClocks(s,nextDisp,nextDpp,dcf750)||s.knownMask!=15||
           s.enabledMask!=expected.enabledMask)return fail(Fault::Snapshot);
        for(unsigned n=0;n<Pipes;n++)if(s.dto[n]!=expected.dto[n])return fail(Fault::Snapshot);
        dispKHz=nextDisp;dppKHz=nextDpp;prefixKnown=true;dentSeen(s);
        if(result.state==State::Raising){
            if(domain==Domain::Disp)result.raisedDispKHz=actual;else result.raisedDppKHz=actual;
            if(floorRoundedUp(mhz,actual)&&!activePlan.roundedDisplay)return fail(Fault::Snapshot,true);
        }
        return true;
    }
    bool setDto(unsigned n, uint32_t word) {
        if (word == expected.dto[n]) return true;
        if (!alive()) return false;
        result.mutationPossible = true;
        prefixKnown=false;
        bool attempted = false;
        const bool ok = io.dto(io.ctx, n, expected.dto[n], word, end, &attempted);
        result.dtoAttempts += attempted ? 1u : 0u;
        if(result.state==State::Cancelling)result.cancelDtoAttempts+=attempted?1u:0u;
        if (!alive()) return false;
        if (!ok || !attempted) return fail(Fault::Dto);
        expected.dto[n] = word;
        if(!check(dispKHz,dppKHz))return false;
        prefixKnown=true;return true;
    }
    bool planDtos(uint32_t reference){
        for(unsigned n=0;n<Pipes;n++){
            const uint32_t word=saved.dto[n];if(word==UINT32_MAX)return fail(Fault::Snapshot);
            planned[n]=word;
            const bool active=(saved.enabledMask&(1u<<n))!=0;
            if(!active&&!activePlan.requiredKHz[n])continue;
            const n48dto::OldPipe old{true,active,word&255u,(word>>16)&255u};
            uint32_t req=activePlan.requiredKHz[n];
            if(!req){if(!old.modulo)return fail(Fault::Plan,true);
                req=static_cast<uint32_t>(n48dto::ceilDiv(uint64_t(baseDppKHz)*old.phase,old.modulo));}
            const auto p=n48dto::plan(baseDppKHz,reference,req,old);
            if(p.status!=n48dto::Status::Planned)return fail(Fault::Plan,true);
            planned[n]=(word&~DtoMask)|p.phase|(p.modulo<<16);
        }
        return true;
    }
    bool restoreFloors(){
        // Restore the original ratios while the reference is still high.
        // Lowering DPP first with the new smaller ratios could underclock HDMI.
        for(unsigned n=0;n<Pipes;n++)if(!setDto(n,saved.dto[n]))return false;
        const uint32_t restMhz=extFloor?720u:600u;
        if(!rest(dppKHz)&&!setFloor(Domain::Dpp,restMhz))return false;
        if(!rest(dispKHz)&&!setFloor(Domain::Disp,restMhz))return false;
        result.restDispKHz=dispKHz;result.restDppKHz=dppKHz;
        return rested();
    }
    bool rested(){return rest(dispKHz)&&rest(dppKHz)&&check(dispKHz,dppKHz);}
    bool measured() {
        if (!alive()) return false;
        const bool ok = io.measured60_165(io.ctx, lease, end);
        if (!alive()) return false;
        return ok ? true : fail(Fault::Return60);
    }
public:
    const Report &report() const { return result; }
    // roadmap-4k160 827 (D1b-2): ANOTHER raise in the same boot. Only after a completed, unfaulted return whose floors rested on
    // an accepted value and whose last readback is that value. The finished report is forgotten; the rest clocks become the next
    // raise's base. Nothing is sent or written here. A cancelled, faulted, held or fresh controller is never re-armed.
    bool rearm_after_restored() {
        if (result.state != State::Restored || result.first != Fault::None || result.cancelAttempted ||
            !rest(result.restDispKHz) || !rest(result.restDppKHz) ||
            dispKHz != result.restDispKHz || dppKHz != result.restDppKHz) return false;
        baseDispKHz = result.restDispKHz; baseDppKHz = result.restDppKHz;
        result = Report{}; saved = Snapshot{}; expected = Snapshot{};
        for (unsigned n = 0; n < Pipes; ++n) planned[n] = 0;
        targetEnabledMask = 0; heldDispKHz = heldDppKHz = 0; prefixKnown = false; begin = last = end = 0;
        return true;
    }
    // (S3 resume) after a system sleep PMFW starts again and the rest clocks are whatever it gave then (0.1.59: the round's
    // raise refused its first snapshot against the pre-sleep base). Accepts Restored (return before sleep completed) or Fresh
    // (sleep before the first round), and any rest clock valid for this boot (600/620.689 MHz, or 720/750 MHz when external
    // floors are active). The VCN57 DCF record follows the DCF policy acquired again after the resume.
    bool s3_rebase(const Snapshot &now) {
        if ((result.state != State::Restored && result.state != State::Fresh) || result.first != Fault::None ||
            !now.clock.ok || !rest(now.clock.dispKhz) || !rest(now.clock.dppKhz)) return false;
        if (result.state == State::Restored) {
            result.restDispKHz = now.clock.dispKhz; result.restDppKHz = now.clock.dppKhz;
        } else {
            baseDispKHz = now.clock.dispKhz; baseDppKHz = now.clock.dppKhz;
        }
        dispKHz = now.clock.dispKhz; dppKHz = now.clock.dppKhz;
        s3ColdDentist = !now.clock.dentAgree && now.clock.chgDone;
        coldDispW = now.dentist & 0x7Fu; coldDppW = (now.dentist >> 24) & 0x7Fu;
        if (__atomic_load_n(&vcn57DcfKHz, __ATOMIC_ACQUIRE) && (now.dcfKHz == 720000 || now.dcfKHz == 750000))
            __atomic_store_n(&vcn57DcfKHz, now.dcfKHz, __ATOMIC_RELEASE);
        return true;
    }
    // Role swap (a boot whose 4K this driver lit, Navi48Bringup roleswap): PMFW answered the 600 MHz floors with 600000 or 620689 like
    // after a resume; the first raise of the boot starts from what it gave. Only before any raise (Fresh), only the two rest values.
    bool boot_rebase(const Snapshot &now) {
        if (result.state != State::Fresh || !now.clock.ok || !now.clock.dentAgree || !restKHz(now.clock.dispKhz) || !restKHz(now.clock.dppKhz)) return false;
        baseDispKHz = now.clock.dispKhz; baseDppKHz = now.clock.dppKhz; dispKHz = now.clock.dispKhz; dppKHz = now.clock.dppKhz;
        return true;
    }
    // Stage 6: the external floors as the base (see extFloor). Only before any raise, only the two raised values, both domains raised.
    // The snapshot must already pass the raise's own first-snapshot rule (clocks(): PLL, both dividers on the grid, DENTIST agreeing,
    // DPREF / DTB 720000, the DCF rule; every DTO readable): what a raise would refuse after the mark is refused here, at boot.
    bool boot_rebase_external(const Snapshot &now, bool dcf750Plan) {
        const auto raised = [](uint32_t k) { return k == 720000 || k == 750000; };
        if (result.state != State::Fresh || extFloor || !raised(now.clock.dispKhz) || !raised(now.clock.dppKhz) ||
            !clocks(now, now.clock.dispKhz, now.clock.dppKhz, dcf750Plan) || now.knownMask != 15) return false;
        baseDispKHz = now.clock.dispKhz; baseDppKHz = now.clock.dppKhz; dispKHz = now.clock.dispKhz; dppKHz = now.clock.dppKhz;
        extFloor = true; return true;
    }
    bool external_floor() const { return extFloor; }
    bool rest_ok(uint32_t k) const { return rest(k); }
    bool s3_cold_dentist() const { return s3ColdDentist; }
    const Snapshot &last_read(uint32_t *ok) const { if (ok) *ok = lastReadOk; return lastRead; }
    uint32_t cold_disp_w() const { return coldDispW; }
    uint32_t cold_dpp_w() const { return coldDppW; }
    uint32_t vcn57_dcf_khz() const { return __atomic_load_n(&vcn57DcfKHz, __ATOMIC_ACQUIRE); }
    // The raise's first-snapshot rules, read only, BEFORE a round's mark (0.1.59 / 0.1.60: a raise that refused its first
    // snapshot after the mark left the desktop frozen until a restart). 0 = the raise would accept it; 1 DCF record, 2 clocks, 3 mask.
    uint32_t round_precheck(const Snapshot &s, bool dcf750Plan) const {
        const uint32_t d = result.state == State::Restored ? result.restDispKHz : baseDispKHz;
        const uint32_t p = result.state == State::Restored ? result.restDppKHz : baseDppKHz;
        if (!exactDcf57(s)) return 1u;
        if (!restClocks(s, d, p, dcf750Plan)) return 2u;
        if (s.knownMask != 15) return 3u;
        return 0u;
    }
    uint32_t rest_disp_khz() const { return result.state == State::Restored ? result.restDispKHz : baseDispKHz; }
    uint32_t rest_dpp_khz() const { return result.state == State::Restored ? result.restDppKHz : baseDppKHz; }
    uint32_t base_disp_khz() const { return baseDispKHz; }
    uint32_t base_dpp_khz() const { return baseDppKHz; }
    // Called under the DAL reader reservation. No callbacks, ownership grants
    // or mutation: scan IRQ/native callers may already hold the scan lock.
    // Before programming, original enables are expected; after programming,
    // exactly the additional main split pipe is allowed. HDMI never disappears.
// VCN50-BEGIN
    bool accepts_held_snapshot(const Snapshot &s, bool vcnWindow = false) const {
// VCN57-BEGIN
        if(__atomic_load_n(&vcn57DcfKHz,__ATOMIC_ACQUIRE))
            return accepts_retained_snapshot(s,vcnWindow&&n48vcn57::did(s.dcfKHz)?
                n48vcn57::did(s.dcfKHz):n48vcn57::did(held_dcf57()),vcnWindow)&&
                (vcnWindow||exactDcf57(s));
// VCN57-END
        if (result.state != State::Held || !clocks(s,heldDispKHz,heldDppKHz,dcf750,vcnWindow) || s.knownMask != 15 ||
#if 0
// VCN50-END
    bool accepts_held_snapshot(const Snapshot &s) const {
        if (result.state != State::Held || !clocks(s,heldDispKHz,heldDppKHz,dcf750) || s.knownMask != 15 ||
// VCN50-BEGIN
#endif
// VCN50-END
            (s.enabledMask != saved.enabledMask && s.enabledMask != targetEnabledMask)) return false;
        for (unsigned n=0;n<Pipes;++n) if (s.dto[n] != expected.dto[n]) {
            // The mode return restores the added pipe's captured DTO after
            // disabling it. This exception never applies to an enabled pipe.
            const uint32_t bit=1u<<n;
            if((s.enabledMask&bit)||(saved.enabledMask&bit)||!(activePlan.mainMask&bit)||
               s.dto[n]!=saved.dto[n])return false;
        }
        return true;
    }
// VCN56-BEGIN
    // Same held DTO/enable rules, with an exact layout DCF outside the window.
    bool accepts_retained_snapshot(const Snapshot&s,uint32_t steady,bool window) const {
        if(result.state!=State::Held||!retainedClocks(s,heldDispKHz,heldDppKHz,steady,window)||s.knownMask!=15||
           (s.enabledMask!=saved.enabledMask&&s.enabledMask!=targetEnabledMask))return false;
        for(unsigned n=0;n<Pipes;++n)if(s.dto[n]!=expected.dto[n]){
            const uint32_t bit=1u<<n;
            if((s.enabledMask&bit)||(saved.enabledMask&bit)||!(activePlan.mainMask&bit)||
               s.dto[n]!=saved.dto[n])return false;
        }
        return true;
    }
// VCN56-END
// VCN57-BEGIN
// VCN60-BEGIN
    // Detailed equivalent of the retained proof. Only a live VCN window
    // masks non-clock bits; the strict caller retains complete-word equality.
    bool accepts60(const Snapshot&s,bool window,n48vcn60::Failure&f) const {
        using namespace n48vcn60;
#define C60(c,id,raw) if(!n48vcn60::check((c),id,uint32_t(raw),f))return false
        C60(result.state==State::Held,ClockState,uint32_t(result.state));
        C60(s.clock.ok,Decode,s.raw60[0]);
        C60(s.clock.vcoKhz==4500000,Vco,s.raw60[0]);
        C60(s.clock.dentAgree,DentistAgree,s.raw60[3]);
        C60(s.clock.chgDone,DentistDone,s.raw60[3]);
        C60(s.clock.dispKhz==heldDispKHz&&s.clock.dispDid==gridDid(heldDispKHz),DispClock,s.raw60[1]);
        C60(s.clock.dppKhz==heldDppKHz&&s.clock.dppDid==gridDid(heldDppKHz),DppClock,s.raw60[2]);
        C60(s.dprefKHz==720000,Dpref,s.raw60[4]);
        C60(s.dtbKHz==720000,Dtb,s.raw60[6]);
        C60(window?n48vcn57::powered(n48vcn57::did(s.dcfKHz))||n48vcn50::khz(s.dcfKHz):
            n48vcn57::steady(n48vcn57::did(s.dcfKHz),true),Dcf,s.raw60[5]);
        C60(s.knownMask==15,KnownMask,s.knownMask);
        C60(s.enabledMask==saved.enabledMask||s.enabledMask==targetEnabledMask,HeldEnable,s.enabledMask);
        for(unsigned n=0;n<Pipes;++n){
            const auto mask=window?DtoMask:UINT32_MAX;
            if((s.dto[n]&mask)==(expected.dto[n]&mask))continue;
            const auto bit=1u<<n;
            C60(!(s.enabledMask&bit)&&!(saved.enabledMask&bit)&&(activePlan.mainMask&bit)&&
                (s.dto[n]&mask)==(saved.dto[n]&mask),Id(HeldDto0+n),s.dto[n]);
        }
        return true;
#undef C60
    }

// VCN60-END
    uint32_t held_dcf57() const {return __atomic_load_n(&vcn57DcfKHz,__ATOMIC_ACQUIRE);}
    uint64_t dcf_receipt57() const {return __atomic_load_n(&vcn57Receipt,__ATOMIC_ACQUIRE);}
    // Admission under the DAL reader reservation: no clock writer can race.
    // This ONLY tightens the captured snapshot, and never learns a new value.
    bool begin_vcn57(const Snapshot&s,const Lease&l) {
        if(l.token!=lease.token||l.generation!=lease.generation||l.epoch!=lease.epoch||
           !activePlan.noSecondary||(activePlan.ownerMask!=11u&&activePlan.ownerMask!=9u)||
           !n48vcn57::steady(n48vcn57::did(s.dcfKHz),activePlan.dcf750)||
           !accepts_retained_snapshot(s,n48vcn57::did(s.dcfKHz),false)||
           (held_dcf57()?s.dcfKHz!=held_dcf57():s.dcfKHz!=expected.dcfKHz))return false;
        __atomic_store_n(&vcn57DcfKHz,s.dcfKHz,__ATOMIC_RELEASE);return true;
    }
    // Only the authenticated down caller invokes this, still holding the DAL
    // writer and SMU owner in the odd epoch. Every other snapshot word must
    // match. Never call this from a reader, return, or a fresh rate round.
    bool recapture_vcn57(const Snapshot&s,const Lease&l,uint64_t before,uint64_t after) {
        if(!held_dcf57()||l.token!=lease.token||l.generation!=lease.generation||l.epoch!=lease.epoch||
           before==UINT64_MAX||after!=before+1||after<=dcf_receipt57()||
           !n48vcn57::steady(n48vcn57::did(s.dcfKHz),activePlan.dcf750)||
           !accepts_retained_snapshot(s,n48vcn57::did(s.dcfKHz),false))return false;
        expected.dcfKHz=s.dcfKHz; // same held snapshot; DTO/reference/enable stay exact
        __atomic_store_n(&vcn57DcfKHz,s.dcfKHz,__ATOMIC_RELEASE);
        __atomic_store_n(&vcn57Receipt,after,__ATOMIC_RELEASE);return true;
    }
// VCN57-END
    bool raise(const Io &binding, const Lease &owner, const Plan &plan, uint64_t deadline) {
        if (result.state != State::Fresh || !valid(binding) || !valid(plan) ||
            !owner.token || !owner.generation || !owner.epoch) return false;
        io = binding; lease = owner; dcf750 = plan.dcf750;activePlan=plan;
        if (!window(deadline)) return false;
        result.state = State::Raising;
        if (!read(saved)) return false;
// VCN57-BEGIN
        if(!exactDcf57(saved))return fail(Fault::Snapshot);
// VCN57-END
        if (!restClocks(saved, baseDispKHz, baseDppKHz, dcf750) || saved.knownMask != 15 ||
            (saved.enabledMask & ~plan.ownerMask) || (saved.enabledMask & ~15u) ||
            (saved.enabledMask & plan.hdmiMask) != plan.hdmiMask) return fail(Fault::Snapshot);
        expected = saved;
        prefixKnown=true;
        targetEnabledMask = saved.enabledMask | plan.mainMask;
        const uint32_t reqMhz=plan.floorMhz?plan.floorMhz:720u;
        const uint32_t reqKHz=floorTargetKHz(reqMhz);
        const uint32_t planRef=(extFloor&&baseDppKHz>reqKHz)?baseDppKHz:reqKHz;
        // validate all pipe ratios before writing; from external floors the reference can stay or rise
        if(!planDtos(planRef))return false;
        if (!setFloor(Domain::Disp,reqMhz) || !setFloor(Domain::Dpp,reqMhz)) return false;
        if(!planDtos(dppKHz))return false; // use the measured DPP reference, not DISP
        for (unsigned n = 0; n < Pipes; ++n)
            if (!setDto(n, planned[n])) return false;
        if (!check(dispKHz,dppKHz) || !alive()) return false;
        heldDispKHz=dispKHz;heldDppKHz=dppKHz;
        result.state = State::Held; return true;
    }
    bool cancelPrepare(uint64_t deadline){
        if((result.state!=State::Raising&&result.state!=State::Held)||!prefixKnown||
           result.cancelAttempted||!io.preparation60_165)return false;
        result.cancelAttempted=true;result.state=State::Cancelling;
        if(!window(deadline)||!alive())return fail(Fault::Deadline);
        // Original modes, cursor retirement and all owners must still be held.
        if(!io.preparation60_165(io.ctx,lease,end)||!alive()||!check(dispKHz,dppKHz))return fail(Fault::Return60);
        if(!restoreFloors())return false;
        if(!io.preparation60_165(io.ctx,lease,end)||!alive()||!rested())return fail(Fault::Return60);
        result.cancelComplete=true;result.state=State::Cancelled;
        return true; // deliberately no producer/provider/pin release
    }
    bool return60(uint64_t deadline) {
        // A failed/uncertain transition never earns an automatic retry or
        // rollback. Recovery from Faulted requires a separately qualified path.
        if (result.state != State::Held || !window(deadline)) return false;
        result.state = State::Returning;
        // Caller restores timings and disables the added DPP first. Require
        // the exact saved enable mask; this layer never enables/disables pipes.
        if(!measured())return false;
        Snapshot current{};if(!read(current)||!clocks(current,dispKHz,dppKHz,dcf750)||
            current.knownMask!=15||current.enabledMask!=saved.enabledMask)return fail(Fault::Snapshot);
// VCN57-BEGIN
        if(!exactDcf57(current))return fail(Fault::Snapshot);
// VCN57-END
        for(unsigned n=0;n<Pipes;n++)if(current.dto[n]!=expected.dto[n]){
            const uint32_t bit=1u<<n;
            if((saved.enabledMask&bit)||!(activePlan.mainMask&bit)||current.dto[n]!=saved.dto[n])return fail(Fault::Snapshot);
            expected.dto[n]=current.dto[n];
        }
        if(!restoreFloors())return false;
        if (!measured() || !rested() || !alive()) return false;
        result.state = State::Restored;
        // Memory floor and lease/pins remain owned; no implicit release.
        return true;
    }
};
} // namespace n48shared
