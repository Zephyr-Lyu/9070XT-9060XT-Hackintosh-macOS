#pragma once
#include "smu_dispstep_pure.h"

// DP-only clock floor under the existing display reservation. Unlike the old
// experimental step_raise(), an attempted failed raise NEVER unwinds itself.
// Owner serializes calls. The forward clock request runs before producer pause.
namespace n48dpclock {
// DAL allows up to 2s for the single request ACK. Reserve separate bounded
// completion/readback windows rather than clipping that request at 1s.
constexpr uint64_t kRaiseBudgetUs=4000000, kCompletionBudgetUs=1000000, kReadbackBudgetUs=1000000;
enum State : uint32_t { Idle, Held, Faulted, Restored };
enum Result : uint32_t { Ok, Refused, Ownership, Send, Readback, Timeout, BadRestore };
// The adapter reports the exact unresolved DML premise. A momentary UCLK
// sample cannot replace ownership of the no-memory-clock-switch policy.
enum Qualification : uint32_t { Ready, NoOwner, BadStartClock, MemoryPolicyMissing, BadReferenceClock, BadDcfClock };
struct Control {
    uint32_t token=0; State state=Idle; Result first=Ok;
    bool attempted=false, blocked=false, baseline=false;
    bool live=false; // 0.0.701: holding the live start clocks, no firmware request was sent
    n48dal::Decoded base{};
};
struct Report { Result result=Refused; uint32_t messages=0, khz=0; bool attempted=false; };
struct Io {
    void *ctx;
    bool (*owns)(void *,uint32_t);
    bool (*decode)(void *,n48dal::Decoded *);
    // true only after successful hard-min acknowledgement/status. sent must
    // become true if ANY mailbox write was attempted, including a timeout.
    bool (*hardmin)(void *,uint32_t,uint64_t,bool *sent);
    uint64_t (*now)(void *);
    void (*sleep)(void *,uint32_t);
};
inline bool valid(const Io &i) { return i.owns&&i.decode&&i.hardmin&&i.now&&i.sleep; }
inline Result fault(Control &c,Report &r,Result why) {
    if(!c.blocked)c.first=why;
    c.blocked=true;c.state=Faulted;r.result=why;r.attempted=c.attempted;return why;
}
inline bool alive(const Io&i,const Control&c,uint64_t begin,uint64_t end) {
    const auto t=i.now(i.ctx);return t>=begin&&t<end&&i.owns(i.ctx,c.token);
}
// 0.0.701: the live clocks are held exactly: same VCO and the same DISPCLK / DPPCLK DIDs as at the start.
inline bool unchanged(const n48dal::Decoded&base,const n48dal::Decoded&d) {
    return d.ok&&d.dentAgree&&d.chgDone&&d.vcoKhz==base.vcoKhz&&d.dispDid==base.dispDid&&d.dppDid==base.dppDid;
}
// A retained owner is not evidence that the hardware clock is still held.
// Read-only, bounded, sticky on drift; never sends a restore or new floor.
inline bool verify_held(const Io&i,Control&c,uint32_t token) {
    if(!valid(i)||!token||token!=c.token||!c.baseline||!(c.attempted||c.live)||c.blocked||c.state!=Held)return false;
    Report r{};
    if(!i.owns(i.ctx,token)){fault(c,r,Ownership);return false;}
    n48dal::Decoded d{};
    if(!i.decode(i.ctx,&d)||(c.live?!unchanged(c.base,d):n48dispstep::raised_check(c.base,d)!=n48dispstep::kSrOk)){fault(c,r,Readback);return false;}
    if(!i.owns(i.ctx,token)){fault(c,r,Ownership);return false;}
    return true;
}
// Narrow continuation of an already-held DP memory policy. Level1 permits
// only this exact owned620/verified-manual272 sequence, not legacy hard-min
// callers. Fresh DISP/DPP table bounds must cover the actual rounded clock.
inline uint32_t allow_owned_step(uint32_t level,uint32_t msg,uint32_t param,
                                 uint32_t max6,uint32_t max7,bool ownedTables) {
    using namespace n48dal;
    if(level!=1u)return kRefLevel;
    if(!ownedTables||!max6||!max7)return kRefNoMax;
    if(uint64_t(max6)*1000ull<n48dal::did_khz(4500000u,29u)||max7<600u)return kRefAboveMax;
    if(msg==kMsgReturnHardMinStatus)return param==0u?kAllow:kRefParam;
    if(msg!=kMsgSetHardMinByFreq)return kRefMsg;
    return param==param_hardmin(kClkDispclk,620u)||param==param_hardmin(kClkDispclk,kRestoreMhz)?kAllow:kRefParam;
}
inline Result raise_admitted(const Io&i,Control&c,Report&r,uint32_t token,bool admitted,uint64_t deadline) {
    r=Report{};
    if(!admitted||!valid(i)||!token||c.blocked||(c.state!=Idle&&c.state!=Restored)||!i.owns(i.ctx,token))return Refused;
    n48dal::Decoded base{};
    if(!i.decode(i.ctx,&base)||n48dispstep::start_check(base)!=n48dispstep::kSrOk)return Refused;
    const auto begin=i.now(i.ctx);if(begin>UINT64_MAX-kRaiseBudgetUs||begin>=deadline)return Refused;
    const auto limit=begin+kRaiseBudgetUs;const auto end=deadline<limit?deadline:limit;
    c.token=token;c.base=base;c.baseline=true;
    if(!alive(i,c,begin,end))return Refused;
    bool sent=false;
    const bool ok=i.hardmin(i.ctx,620,end,&sent);r.messages=sent?1u:0u;c.attempted=sent;r.attempted=sent;
    if(!sent){r.result=Refused;return Refused;}
    if(!ok)return fault(c,r,Send);
    const auto readBegin=i.now(i.ctx);
    if(readBegin<begin||readBegin>=end||readBegin>UINT64_MAX-kReadbackBudgetUs)return fault(c,r,Timeout);
    const auto readLimit=readBegin+kReadbackBudgetUs;
    const auto readEnd=end<readLimit?end:readLimit;
    for(unsigned n=0;n<201;++n){
        if(!alive(i,c,begin,readEnd))return fault(c,r,Ownership);
        n48dal::Decoded d{};
        if(!i.decode(i.ctx,&d))return fault(c,r,Readback);
        if(!alive(i,c,begin,readEnd))return fault(c,r,Timeout);
        const auto check=n48dispstep::raised_check(c.base,d);r.khz=d.dispKhz;
        if(check==n48dispstep::kSrOk){c.state=Held;r.result=Ok;return Ok;}
        if(check!=n48dispstep::kSrNotYet)return fault(c,r,Readback);
        i.sleep(i.ctx,5);
    }
    return fault(c,r,Timeout);
}
// 0.0.701: the DisplayID 4K120 plan is programmed at the live 600 MHz DISPCLK / DPPCLK (DML need 562.5 MHz),
// so the forward path sends NO firmware request. It proves the start clocks once and holds them; verify_held
// then faults on any drift. Firmware clock requests are not answered while HDMI 165 runs (700 late-DAL query).
inline Result hold_live(const Io&i,Control&c,Report&r,uint32_t token,bool admitted,uint64_t deadline) {
    r=Report{};
    if(!admitted||!valid(i)||!token||c.blocked||(c.state!=Idle&&c.state!=Restored)||!i.owns(i.ctx,token))return Refused;
    const auto begin=i.now(i.ctx);if(begin>=deadline)return Refused;
    n48dal::Decoded base{};
    if(!i.decode(i.ctx,&base)||n48dispstep::start_check(base)!=n48dispstep::kSrOk)return Refused;
    if(!i.owns(i.ctx,token)||i.now(i.ctx)>=deadline)return Refused;
    c.token=token;c.base=base;c.baseline=true;c.attempted=false;c.live=true;c.state=Held;
    r.result=Ok;r.khz=base.dispKhz;return Ok;
}
// Retain the original standalone host/legacy contract unchanged. Production
// DP continuation uses raise_owned and cannot borrow this legacy E1b proof.
inline Result raise(const Io&i,Control&c,Report&r,uint32_t token,bool qualified,
                    uint32_t level,bool e1b,bool stopped,uint32_t max6) {
    const bool admitted=qualified&&e1b&&!stopped&&n48dispstep::allow_check_step(level,n48dal::kMsgSetHardMinByFreq,
        n48dal::param_hardmin(n48dal::kClkDispclk,620),max6,0,true)==n48dal::kAllow;
    return raise_admitted(i,c,r,token,admitted,UINT64_MAX);
}
inline Result raise_owned(const Io&i,Control&c,Report&r,uint32_t token,bool ownedTables,
                          uint32_t level,bool stopped,uint32_t max6,uint32_t max7,uint64_t deadline) {
    const bool admitted=!stopped&&allow_owned_step(level,n48dal::kMsgSetHardMinByFreq,
        n48dal::param_hardmin(n48dal::kClkDispclk,620),max6,max7,ownedTables)==n48dal::kAllow;
    return raise_admitted(i,c,r,token,admitted,deadline);
}
inline Result manual_release_until(const Io&i,Control&c,Report&r,uint32_t token,bool verified60,uint64_t deadline) {
    r=Report{};
    if(!valid(i)||!token||token!=c.token||!c.baseline||!(c.attempted||c.live)||
       (c.state!=Held&&c.state!=Faulted)||!i.owns(i.ctx,token))return Refused;
    if(!verified60)return fault(c,r,BadRestore); // no command, no automatic downclock
    const auto begin=i.now(i.ctx);if(begin>=deadline||begin>UINT64_MAX-1000000)return fault(c,r,Timeout);
    const auto limit=begin+1000000;
    const auto end=deadline<limit?deadline:limit;bool sent=false;
    if(!alive(i,c,begin,end))return fault(c,r,Ownership);
    // A600MHz hold never raised a firmware floor. Its verified release is a
    // software ownership transition, not a request for the legacy272MHz floor.
    // A faulted or mixed live/attempted state may not use this path.
    if(c.live){
        if(c.attempted||c.blocked||c.state!=Held)return Refused;
        n48dal::Decoded d{};
        if(!i.decode(i.ctx,&d)||!unchanged(c.base,d))return fault(c,r,Readback);
        if(!alive(i,c,begin,end)||i.now(i.ctx)>=end)return fault(c,r,Timeout);
        c.state=Restored;c.live=false;r.khz=d.dispKhz;r.result=Ok;return Ok;
    }
    const bool ok=i.hardmin(i.ctx,n48dal::kRestoreMhz,end,&sent);r.messages=sent?1u:0u;r.attempted=sent;
    if(!ok||!sent)return fault(c,r,Send);
    for(unsigned n=0;n<201;++n){
        if(!alive(i,c,begin,end))return fault(c,r,Ownership);
        n48dal::Decoded d{};
        if(!i.decode(i.ctx,&d))return fault(c,r,Readback);
        if(!alive(i,c,begin,end))return fault(c,r,Timeout);
        const auto check=n48dispstep::released_check(c.base,d);r.khz=d.dispKhz;
        if(d.vcoKhz!=c.base.vcoKhz)return fault(c,r,Readback);
        if(check==n48dispstep::kSrOk){c.state=Restored;r.result=Ok;return Ok;}
        if(check!=n48dispstep::kSrNotYet)return fault(c,r,Readback);
        i.sleep(i.ctx,5);
    }
    return fault(c,r,Timeout);
}
inline Result manual_release(const Io&i,Control&c,Report&r,uint32_t token,bool verified60) {
    return manual_release_until(i,c,r,token,verified60,UINT64_MAX);
}
}
