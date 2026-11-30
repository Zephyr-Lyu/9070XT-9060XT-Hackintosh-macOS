#pragma once
#include "../Navi48PostEngineABI.h"

namespace n48post {
constexpr uint64_t BudgetUs=1500000;
constexpr uint32_t RegisterMask=0x1ff;
inline void init(Navi48PostEngineReport&r) {
    r={};r.version=2;r.bytes=sizeof(r);r.stage=17;
}
// IO owns a retained, exact-board private startup ticket. All actual queries
// use the existing fixed TABLE5 backend and its 100ms/101-poll failure latch.
// The separate observations do not extend that query deadline or retry it.
template<class IO> void run(IO&io,Navi48PostEngineReport&r,uint32_t preCounter) {
    if(r.state!=N48PostAbsent)return;
    init(r);r.state=N48PostRunning;r.pre_engine_counter=preCounter;
    r.started_us=io.now();uint64_t last=r.started_us;
    auto stop=[&](uint32_t reason){r.state=N48PostStopped;r.reason=reason;r.completed_us=io.now();};
    if(!preCounter || preCounter==UINT32_MAX || last>UINT64_MAX-BudgetUs){stop(N48PostCounter);return;}
    const auto end=last+BudgetUs;
    auto guard=[&](){
        const auto t=io.now();if(t<last || t>=end){stop(N48PostTime);return false;}last=t;
        if(!io.current()){stop(N48PostOwner);return false;}return true;
    };
    for(unsigned i=0;i<2;++i){
        if(!guard())return;
        auto &e=r.entries[i];io.observe(e.before);
        if(!guard())return;
        if(e.before.state!=N48MailboxComplete){stop(N48PostSnapshot);return;}
        io.sample(e.metrics);++r.count;
        // On timeout the existing sampler has already latched its fault.
        // A bounded read-only observation may record a late ACK; even if it
        // does, the failed request remains failed and no second query runs.
        io.observe(e.after);
        if(!guard())return;
        const auto &m=e.metrics;
        // Completion describes transport only. The old requirement that
        // MetricsCounter exceed its predecessor incorrectly rejects valid
        // IF33 observations; no freshness or fan-policy admission follows.
        if(m.status!=N48LiveObserved) {stop(N48PostSample);return;}
        if(m.counter==UINT32_MAX){stop(N48PostCounter);return;}
        if(e.after.state!=N48MailboxComplete){stop(N48PostSnapshot);return;}
        if(!i){
            if(m.next_allowed_us>UINT64_MAX-10000 || m.next_allowed_us+10000>=end ||
               !io.pauseUntil(m.next_allowed_us+10000,end)) {stop(N48PostWait);return;}
        }
    }
    if(!guard())return;
    r.completed_us=io.now();
    if(r.completed_us<last || r.completed_us>=end){stop(N48PostTime);return;}
    r.state=N48PostComplete;
}
} // namespace n48post
