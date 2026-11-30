#pragma once
#include "../Navi48LiveTelemetryABI.h"
#include "smu_board_probe.h"

namespace n48live {
constexpr uint64_t IntervalUs=1000000, BudgetUs=100000;
struct Binding { uint64_t generation{},capabilityEpoch{};uint32_t firmware{},driverIf{},scpm{}; };
struct State {
    Binding binding{};
    uint64_t sequence{},nextUs{},lastUs{};
    uint32_t lastCounter{},stopReason{};
    bool baseline{},stopped{};
    // Static kernel state, never a 4096-byte kernel-stack allocation.
    uint8_t scratch[n48board::RawBytes]{};
};
inline void empty(Navi48LiveTelemetry&r,uint32_t status=N48LiveNotReady,uint32_t reason=N48LiveNone) {
    r={};r.version=NAVI48_LIVE_TELEMETRY_VERSION;r.bytes=sizeof(r);
    r.status=status;r.reason=reason;r.reference_layout_only=1;
}
inline bool same(const Binding&a,const Binding&b) {
    return a.generation==b.generation && a.capabilityEpoch==b.capabilityEpoch &&
        a.firmware==b.firmware && a.driverIf==b.driverIf && a.scpm==b.scpm;
}
template<class IO> void capture(IO&io,State&s,const Binding&b,Navi48LiveTelemetry&r) {
    empty(r);r.sequence=s.sequence;r.next_allowed_us=s.nextUs;
    if(s.stopped){r.status=N48LiveStopped;r.reason=s.stopReason;return;}
    if(!b.generation || b.generation==UINT64_MAX || !b.capabilityEpoch || b.capabilityEpoch==UINT64_MAX ||
       b.firmware!=0x685000 || b.driverIf!=0x33 || b.scpm!=0x40000000){r.reason=N48LiveProfile;return;}
    if(s.sequence && !same(s.binding,b)){s.stopped=true;s.stopReason=r.reason=N48LiveOwner;r.status=N48LiveStopped;return;}
    const auto start=io.now();uint64_t last=start;
    auto fail=[&](uint32_t reason,bool uncertain){
        s.stopped=true;s.stopReason=reason;r.status=N48LiveStopped;r.reason=reason;
        r.completed_us=io.now();r.serial_after=io.serial();
        // Failure never returns an old sample as the new request's data.
        for(auto &v:r.raw)v=0;
        if(uncertain && r.attempted)io.quarantine();
    };
    if(start<s.lastUs || start>UINT64_MAX-IntervalUs || s.sequence==UINT64_MAX){fail(N48LiveTime,false);return;}
    if(start<s.nextUs){r.status=N48LiveRateLimited;return;}
    // MetricsCounter has no established monotonic/age semantics on IF33.
    // Record a bounded, acknowledged, rewritten table; never label it fresh.
    const auto end=start+BudgetUs;
    auto guard=[&](){
        const auto t=io.now();if(t<last || t>=end){fail(N48LiveTime,true);return false;}last=t;
        if(!io.owns(b)){fail(N48LiveOwner,true);return false;}
        const auto after=io.now();if(after<last || after>=end){fail(N48LiveTime,true);return false;}last=after;
        return true;
    };
    if(!guard())return;
    // Busy mailboxes cause no write and no automatic retry.
    if(!io.idle(r)){r.status=N48LiveBusy;return;}
    if(!guard())return;
    const auto serial=io.serial();if(!serial || serial==UINT64_MAX){fail(N48LiveSerial,false);return;}
    s.binding=b;s.lastUs=start;s.nextUs=start+IntervalUs;
    r.firmware=b.firmware;r.driver_if=b.driverIf;r.scpm_raw=b.scpm;
    r.generation=b.generation;r.capability_epoch=b.capabilityEpoch;
    r.requested_us=start;r.next_allowed_us=s.nextUs;r.serial_before=serial;
    const uint8_t poison=(s.sequence&1u)?0x5a:0xa5;
    r.attempted=1; // includes the reserved driver-table poison write
    if(!io.prepare(poison)){fail(N48LivePrepare,true);return;}
    if(!guard())return;
    if(io.serial()!=serial){fail(N48LiveSerial,true);return;}
    if(!io.transfer(end,r)){fail(N48LiveTransport,true);return;}
    if(!guard())return;
    r.serial_after=io.serial();
    if(r.serial_after!=serial+1){fail(N48LiveSerial,true);return;}
    if(!io.copy(s.scratch,n48board::RawBytes)){fail(N48LiveCopy,true);return;}
    if(!guard())return;
    if(io.serial()!=r.serial_after){fail(N48LiveSerial,true);return;}
    r.copied_us=io.now();
    if(!guard())return;
    for(uint32_t i=0;i<n48board::RawBytes;++i)if(s.scratch[i]!=poison)r.changed_bytes=i+1;
    if(r.changed_bytes!=n48board::ExternalBytes){fail(N48LiveLength,false);return;}
    const auto v=n48board::project(s.scratch);
    if(!n48board::plausible(v)){fail(N48LiveValues,false);return;}
    if(!guard())return;
    r.counter=v.counter;r.status=N48LiveObserved;
    s.baseline=true;s.lastCounter=v.counter;r.sequence=++s.sequence;
    for(uint32_t i=0;i<n48board::ExternalBytes;++i)r.raw[i]=s.scratch[i];
    r.completed_us=io.now();
    if(r.completed_us<last || r.completed_us>=end){fail(N48LiveTime,true);return;}
    s.lastUs=r.completed_us;
}
} // namespace n48live
