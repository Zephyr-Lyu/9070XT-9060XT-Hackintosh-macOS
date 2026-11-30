#pragma once
#include <stdint.h>
#include "smu_dal_pure.h"

// Evidence-only boot query. The caller already holds the SMU setup mutex;
// this code acquires no owner, lease, display lock or capability receipt.
// A successful capture is not permission to change a clock or display mode.
namespace n48earlydal {
constexpr uint64_t kBudgetUs = 2000000ull;
constexpr uint32_t kMaxMessages = 6u;
constexpr uint32_t kPollUs = 1000u;
constexpr uint32_t kMaxPolls = 2002u;
enum class Fault : uint32_t {
    None, NotReady, Time, Deadline, Serial, Mailbox, Changed, Write,
    Response, Firmware, Interface, Header, Descriptor, Frequency
};
inline const char *name(Fault fault) {
    switch (fault) {
    case Fault::None: return "none";
    case Fault::NotReady: return "not-ready";
    case Fault::Time: return "clock-overflow-or-rewind";
    case Fault::Deadline: return "deadline";
    case Fault::Serial: return "traffic-serial";
    case Fault::Mailbox: return "mailbox-not-ready";
    case Fault::Changed: return "mailbox-changed";
    case Fault::Write: return "write-refused";
    case Fault::Response: return "response";
    case Fault::Firmware: return "firmware-identity";
    case Fault::Interface: return "interface-identity";
    case Fault::Header: return "header-identity";
    case Fault::Descriptor: return "dispclk-descriptor";
    case Fault::Frequency: return "dispclk-frequency";
    }
    return "unknown";
}
struct Snapshot { uint32_t dal[3]{}, ppsmc[3]{}; }; // MSG, ARG, RESP
struct Entry {
    uint32_t index=0, message=0, parameter=0, response=0, value=0, writes=0;
    bool sent=false;
    uint64_t startUs=0, endUs=0, serialBefore=0, serialAfter=0;
    Snapshot before{}, after{};
    Fault fault=Fault::None;
};
struct Report {
    bool attempted=false, valid=false, blocked=false;
    uint32_t issued=0, completed=0, firmware=0, driverIf=0, header=0;
    uint32_t descriptor=0, minMhz=0, maxMhz=0;
    uint64_t startUs=0, endUs=0;
    Fault fault=Fault::None;
};
struct State { bool claimed=false, blocked=false; Report report{}; };

inline bool same(const uint32_t (&a)[3],const uint32_t (&b)[3]) {
    return a[0]==b[0] && a[1]==b[1] && a[2]==b[2];
}
inline bool sane(const Snapshot &s) {
    for(unsigned i=0;i<3;++i)
        if(s.dal[i]==UINT32_MAX || s.ppsmc[i]==UINT32_MAX) return false;
    return s.dal[2]==n48dal::kRespOk && s.ppsmc[2]==n48dal::kRespOk;
}
template<class IO> Snapshot snapshot(IO &io) {
    Snapshot s{};
    s.dal[0]=io.read(n48dal::kRegMsg); s.dal[1]=io.read(n48dal::kRegArg);
    s.dal[2]=io.read(n48dal::kRegResp);
    s.ppsmc[0]=io.read(n48dal::kPpsmcMsg); s.ppsmc[1]=io.read(n48dal::kPpsmcArg);
    s.ppsmc[2]=io.read(n48dal::kPpsmcResp);
    return s;
}
inline bool level(uint32_t raw,uint32_t &mhz) {
    // Fine-grained responses may carry bit31; other upper bits are not a MHz value.
    if(raw & 0x7fff0000u) return false;
    mhz=raw&0xffffu;
    return mhz && mhz!=0xffffu;
}

// IO: now()/serial() -> uint64_t; read(dword) -> uint32_t;
// write(dword,value) -> bool (false means no successful write);
// sleep(microseconds), noteTraffic(), trace(const Entry&).
// The wrapper validates mapping/device/setup ownership before setting ready.
// The wrapper also serializes access to State; repeated/disabled calls do no IO.
template<class IO> const Report &run(IO &io,State &state,bool enabled,bool ready,
                                     uint32_t expectedFirmware,uint32_t expectedIf) {
    if(!enabled || state.claimed) return state.report;
    state.claimed=true;
    auto &r=state.report;
    r=Report{}; r.attempted=true;
    auto fail=[&](Fault fault) {
        if(r.fault==Fault::None) r.fault=fault;
        state.blocked=true; r.blocked=true; r.valid=false;
    };
    if(!ready || !expectedFirmware || expectedFirmware==UINT32_MAX ||
       !expectedIf || expectedIf==UINT32_MAX) { fail(Fault::NotReady); return r; }
    r.startUs=r.endUs=io.now();
    if(r.startUs>UINT64_MAX-kBudgetUs) { fail(Fault::Time); return r; }
    const uint64_t end=r.startUs+kBudgetUs;
    uint64_t last=r.startUs;
    auto clock=[&]() {
        const auto now=io.now(); r.endUs=now;
        if(now<last) { fail(Fault::Time); return false; }
        last=now;
        if(now>=end) { fail(Fault::Deadline); return false; }
        return true;
    };
    uint64_t expectedSerial=io.serial();
    if(expectedSerial>UINT64_MAX-kMaxMessages) { fail(Fault::Serial); return r; }
    Snapshot previous{};
    bool havePrevious=false;
    constexpr uint32_t messages[kMaxMessages]={2u,3u,4u,0xbu,0xbu,0xbu};
    constexpr uint32_t parameters[kMaxMessages]={0u,0u,0u,0x600ffu,0x60000u,0x60001u};
    for(uint32_t n=0;n<kMaxMessages;++n) {
        Entry e{}; e.index=n+1u; e.message=messages[n]; e.parameter=parameters[n];
        e.startUs=r.endUs;
        auto finish=[&]() {
            e.endUs=r.endUs; e.serialAfter=io.serial(); e.fault=r.fault;
            io.trace(e);
        };
        if(!clock()) { finish(); return r; }
        e.startUs=r.endUs; e.serialBefore=io.serial();
        e.before=snapshot(io); e.after=e.before;
        if(!clock()) { finish(); return r; }
        if(e.serialBefore!=expectedSerial || io.serial()!=expectedSerial) {
            fail(Fault::Serial); finish(); return r;
        }
        if(!sane(e.before)) { fail(Fault::Mailbox); finish(); return r; }
        if(havePrevious && (!same(e.before.dal,previous.dal) ||
                            !same(e.before.ppsmc,previous.ppsmc))) {
            fail(Fault::Changed); finish(); return r;
        }
        io.noteTraffic(); ++expectedSerial;
        if(io.serial()!=expectedSerial) { fail(Fault::Serial); finish(); return r; }
        const uint32_t regs[3]={n48dal::kRegResp,n48dal::kRegArg,n48dal::kRegMsg};
        const uint32_t values[3]={0u,e.parameter,e.message};
        for(unsigned w=0;w<3;++w) {
            if(!clock()) break;
            if(io.serial()!=expectedSerial) { fail(Fault::Serial); break; }
            if(!io.write(regs[w],values[w])) { fail(Fault::Write); break; }
            ++e.writes;
        }
        if(e.writes==3u) { e.sent=true; ++r.issued; }
        uint32_t polls=0;
        while(r.fault==Fault::None) {
            e.response=io.read(n48dal::kRegResp);
            if(!clock()) break;
            if(e.response) break;
            if(++polls>=kMaxPolls) { fail(Fault::Deadline); break; }
            const uint64_t remaining=end-last;
            io.sleep(static_cast<uint32_t>(remaining<kPollUs?remaining:kPollUs));
        }
        // Even a partial/failed send records both mailbox snapshots once.
        // No response is acknowledged or cleared during this readback.
        const auto observedResponse=e.response;
        e.after=snapshot(io); e.value=e.after.dal[1]; e.response=e.after.dal[2];
        clock();
        if(r.fault==Fault::None && io.serial()!=expectedSerial) fail(Fault::Serial);
        if(r.fault==Fault::None && (!same(e.before.ppsmc,e.after.ppsmc) ||
                                   e.after.dal[0]!=e.message ||
                                   e.after.dal[2]!=observedResponse)) fail(Fault::Changed);
        if(r.fault==Fault::None && e.response!=n48dal::kRespOk) fail(Fault::Response);
        if(r.fault==Fault::None) {
            switch(n) {
            case 0: r.firmware=e.value; if(e.value!=expectedFirmware) fail(Fault::Firmware); break;
            case 1: r.driverIf=e.value; if(e.value!=expectedIf) fail(Fault::Interface); break;
            case 2: r.header=e.value; if(e.value!=1u) fail(Fault::Header); break;
            case 3: r.descriptor=e.value; if(e.value!=0x80000002u) fail(Fault::Descriptor); break;
            case 4: if(!level(e.value,r.minMhz)) fail(Fault::Frequency); break;
            case 5: if(!level(e.value,r.maxMhz) || r.maxMhz<r.minMhz) fail(Fault::Frequency); break;
            }
        }
        if(r.fault==Fault::None) ++r.completed;
        previous=e.after; havePrevious=true;
        finish();
        if(r.fault!=Fault::None) return r;
    }
    // Logging may consume time or expose intervening traffic too.
    if(!clock()) return r;
    if(io.serial()!=expectedSerial) { fail(Fault::Serial); return r; }
    r.valid=true;
    return r;
}

// roadmap-4k160 E6: ONE DALSMC_MSG_NumOfDisplays (0xE, Linux dalsmc.h) right after a
// fully valid early-DAL run, with the same mailbox discipline as run(): sane idle
// mailbox, one counted traffic step, RESP/ARG/MSG writes re-checked by io.write,
// bounded poll, unchanged PPSMC, OK response. No retry; the reply value is unused.
constexpr uint32_t kNumDisplaysMsg = 0xEu;
constexpr uint64_t kNumDisplaysBudgetUs = 200000ull;
constexpr uint32_t kNumDisplaysMaxPolls = 202u;
struct NumDisplays { bool attempted=false, ok=false; uint32_t count=0; Entry entry{}; Fault fault=Fault::None; };
// roadmap-4k160 E7a: DALSMC_MSG_SetAlwaysWaitDmcubResp (0x16, Linux dalsmc.h); param 0 only
// (our DMCUB runs no FAMS, so PMFW must not wait for a DMCUB mclk acknowledgement).
constexpr uint32_t kSetAlwaysWaitDmcubRespMsg = 0x16u;
// roadmap-4k160 E7b: DALSMC_MSG_SetUclkPstateAllow (0x1A, Linux dalsmc.h); param 0 only (disallow).
constexpr uint32_t kSetUclkPstateAllowMsg = 0x1Au;
// roadmap-4k160 E7c: the Linux dcn401_notify_wm_ranges upload (dalsmc.h 0x5/0x6/0x8,
// smu14_driver_if TABLE_WATERMARKS=2), sent BEFORE NumOfDisplays like Linux init.
constexpr uint32_t kSetDalDramAddrHighMsg = 0x5u, kSetDalDramAddrLowMsg = 0x6u,
                   kTransferTableDram2SmuMsg = 0x8u, kTableWatermarks = 2u;
// WatermarksExternal_t: 4 x {WmSetting,Flags,Pad[2]} + Spare[16] u32 + MmHubPadding[8] u32.
constexpr uint32_t kWatermarkTableBytes = 4u*4u + 16u*4u + 8u*4u;
static_assert(kWatermarkTableBytes == 112u, "WatermarksExternal_t size");
// Exactly Linux DML21: memset 0; set A (row 0) WmSetting 0 / WATERMARKS_CLOCK_RANGE(0);
// set 1A (row 2) WmSetting 2 / WATERMARKS_DUMMY_PSTATE(1); B and 1B invalid (zero).
inline void watermarkTable(uint8_t (&t)[kWatermarkTableBytes]) {
    for (auto &b : t) b = 0;
    t[8] = 2u; t[9] = 1u;
}
// One allowlisted DAL message with the notifyDisplays discipline. Only (0xE, 1..4), (0x16, 0), (0x1A, 0),
// and for E7c (0x5, VRAM MC high 0x80..0x8f), (0x6, 4 KiB-aligned low), (0x8, TABLE_WATERMARKS).
inline bool allowedSingle(uint32_t msg,uint32_t param) {
    return (msg==kNumDisplaysMsg && param>=1u && param<=4u) || (msg==kSetAlwaysWaitDmcubRespMsg && param==0u) ||
           (msg==kSetUclkPstateAllowMsg && param==0u) ||
           (msg==kSetDalDramAddrHighMsg && param>=0x80u && param<=0x8fu) ||
           (msg==kSetDalDramAddrLowMsg && !(param&0xfffu)) ||
           (msg==kTransferTableDram2SmuMsg && param==kTableWatermarks);
}
template<class IO> NumDisplays sendSingle(IO &io,bool ready,uint32_t msg,uint32_t param,uint32_t index) {
    NumDisplays r{}; r.count=param;
    Entry &e=r.entry; e.index=index; e.message=msg; e.parameter=param;
    auto fail=[&](Fault f){ if(r.fault==Fault::None) r.fault=f; return r; };
    if(!ready || !allowedSingle(msg,param)) { e.fault=Fault::NotReady; return fail(Fault::NotReady); }
    r.attempted=true;
    const uint64_t start=io.now(); e.startUs=e.endUs=start;
    if(start>UINT64_MAX-kNumDisplaysBudgetUs) return fail(Fault::Time);
    const uint64_t end=start+kNumDisplaysBudgetUs; uint64_t last=start;
    auto clock=[&]() { const auto now=io.now(); e.endUs=now;
        if(now<last) { fail(Fault::Time); return false; } last=now;
        if(now>=end) { fail(Fault::Deadline); return false; } return true; };
    const uint64_t serial=io.serial(); e.serialBefore=serial;
    if(serial==UINT64_MAX) return fail(Fault::Serial);
    e.before=snapshot(io); e.after=e.before;
    if(!clock()) { e.fault=r.fault; return r; }
    if(!sane(e.before)) { e.fault=Fault::Mailbox; return fail(Fault::Mailbox); }
    io.noteTraffic();
    if(io.serial()!=serial+1) { e.fault=Fault::Serial; return fail(Fault::Serial); }
    const uint32_t regs[3]={n48dal::kRegResp,n48dal::kRegArg,n48dal::kRegMsg};
    const uint32_t values[3]={0u,param,msg};
    for(unsigned w=0;w<3 && r.fault==Fault::None;++w) {
        if(!clock()) break;
        if(!io.write(regs[w],values[w])) { fail(Fault::Write); break; }
        ++e.writes;
    }
    e.sent=e.writes==3u;
    uint32_t polls=0;
    while(r.fault==Fault::None) {
        e.response=io.read(n48dal::kRegResp);
        if(!clock()) break;
        if(e.response) break;
        if(++polls>=kNumDisplaysMaxPolls) { fail(Fault::Deadline); break; }
        const uint64_t remaining=end-last;
        io.sleep(static_cast<uint32_t>(remaining<kPollUs?remaining:kPollUs));
    }
    const auto observed=e.response;
    e.after=snapshot(io); e.value=e.after.dal[1]; e.response=e.after.dal[2];
    e.serialAfter=io.serial();
    if(r.fault==Fault::None && e.serialAfter!=serial+1) fail(Fault::Serial);
    if(r.fault==Fault::None && (!same(e.before.ppsmc,e.after.ppsmc) || e.after.dal[0]!=msg ||
                               e.after.dal[2]!=observed)) fail(Fault::Changed);
    if(r.fault==Fault::None && e.response!=n48dal::kRespOk) fail(Fault::Response);
    e.fault=r.fault; r.ok=r.fault==Fault::None;
    return r;
}
template<class IO> NumDisplays notifyDisplays(IO &io,bool ready,uint32_t count) {
    return sendSingle(io,ready,kNumDisplaysMsg,count,7u);
}
// OTG_MASTER_EN (bit 0) of OTG0..3 CONTROL, DCN BASE_IDX 2 (dcn_4_1_0_offset.h).
constexpr uint32_t kDcnSeg2 = 0x34c0u;
constexpr uint32_t kOtgControl[4] = {0x1b43u, 0x1bc3u, 0x1c43u, 0x1cc3u};
} // namespace n48earlydal
