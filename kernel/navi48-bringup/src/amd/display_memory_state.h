#pragma once
#include <stdint.h>

// CPU evidence only. This state machine never sends a firmware message, reads
// MMIO, waits, allocates, or grants a display/clock operation. A prepared native
// scanout is not an active-stream witness. Counts describe observed native
// scanouts, NOT all physical connectors (firmware/GOP scanouts remain unknown).
namespace n48dm {
struct Scope { uintptr_t device=0; uint64_t boot=0; };
inline bool same(Scope a, Scope b) { return a.device && a.device==b.device && a.boot && a.boot==b.boot; }
enum class Life:uint32_t { Empty, Initializing, Online, Failed, Closed };
enum class Phase:uint32_t { AwaitDisplays, AwaitClocks, ObservedReady, Invalidated, NeedTables, NeedFloor, NeedQualification, Failed, Closed };
enum class Fault:uint32_t { None, Scope, Stale, Topology, Clock, Mailbox, Cancelled, Init, Contention, Exhausted, UnplannedNotification };
struct Stream {
    uint32_t owner=0, pipes=0;
    bool prepared=false, active=false;
};
struct Proof {
    Scope scope{};
    uint64_t displayGeneration=0, epoch=0, floorEpoch=0, floorSerial=0, serial=0;
    bool sequenceOwned=false, mailboxesIdle=false, quarantined=true, memoryValid=false;
};
struct Record {
    uint32_t version=1;
    Scope scope{};
    Life life=Life::Empty;
    Phase phase=Phase::AwaitDisplays;
    Fault fault=Fault::None;
    uint64_t generation=0, epoch=0, tableEpoch=0, tableSerial=0, floorEpoch=0, floorSerial=0;
    uint64_t notificationGeneration=0, notificationOldEpoch=0, notificationOldSerial=0, qualificationSerial=0;
    uint32_t preparedMask=0, activeMask=0, notificationCount=0;
    uint32_t notificationCurrentMask=0, notificationTargetMask=0;
    bool notificationSeen=false, notificationAck=false, lost=false;
    Stream stream[3]{}; // logical DP0, secondary A1, HDMI B2; HUBP3 is DP0's half
};
inline unsigned count(uint32_t mask) { return (mask&1u)+((mask>>1)&1u)+((mask>>2)&1u); }
inline bool valid_pipes(unsigned logical,uint32_t pipes) {
    return logical==0 ? (pipes==1u||pipes==9u) : logical<3 && pipes==(1u<<logical);
}
inline bool advance(Record&r) {
    if(r.generation==UINT64_MAX){r.lost=true;r.fault=Fault::Exhausted;r.phase=Phase::Failed;return false;}
    ++r.generation;r.qualificationSerial=0;return true;
}
inline bool usable(const Record&r,Scope s) {
    return same(r.scope,s)&&!r.lost&&(r.life==Life::Initializing||r.life==Life::Online);
}
inline bool displays_ready(const Record&r) {
    return !r.lost&&r.life==Life::Online&&r.preparedMask&&r.preparedMask==r.activeMask;
}
inline bool clocks_ready(const Record&r) {
    return r.epoch&&r.epoch!=UINT64_MAX&&r.tableEpoch==r.epoch&&r.floorEpoch==r.epoch&&r.floorSerial;
}
inline void refresh(Record&r) {
    if(r.lost||r.life==Life::Failed){r.phase=Phase::Failed;return;}
    if(r.life==Life::Closed){r.phase=Phase::Closed;return;}
    if(r.notificationSeen&&r.notificationGeneration!=r.generation){
        r.lost=true;r.fault=Fault::Stale;r.phase=Phase::Failed;return;
    }
    if(!displays_ready(r)){r.phase=Phase::AwaitDisplays;return;}
    if(r.notificationSeen){
        if(!r.notificationAck){r.phase=Phase::Invalidated;return;}
        if(r.epoch<=r.notificationOldEpoch||r.tableEpoch!=r.epoch){r.phase=Phase::NeedTables;return;}
        if(r.floorEpoch!=r.epoch||!r.floorSerial){r.phase=Phase::NeedFloor;return;}
    }
    r.phase=clocks_ready(r)?Phase::NeedQualification:Phase::AwaitClocks;
}
inline void begin(Record&r,Scope s) {
    if(!s.device||!s.boot||s.boot==UINT64_MAX)return;
    // A retry cannot recycle an old lifecycle or erase uncertainty.
    if(r.lost||(r.scope.device&&(r.scope.device!=s.device||s.boot<=r.scope.boot)))return;
    const auto generation=r.generation;
    r=Record{};r.generation=generation;r.scope=s;r.life=Life::Initializing;advance(r);
}
inline void finish(Record&r,Scope s,bool ok) {
    if(!usable(r,s)||r.life!=Life::Initializing)return;
    r.life=ok?Life::Online:Life::Failed;
    if(!ok){r.fault=Fault::Init;r.preparedMask=r.activeMask=0;}
    advance(r);refresh(r);
}
inline void close(Record&r,Scope s) {
    if(!same(r.scope,s)||r.life==Life::Closed||r.life==Life::Empty)return;
    r.life=Life::Closed;r.fault=Fault::Cancelled;r.preparedMask=r.activeMask=0;
    advance(r);refresh(r);
}
inline void prepare(Record&r,Scope s,unsigned logical,uint32_t owner,uint32_t pipes) {
    if(!usable(r,s)||r.life!=Life::Online||!owner||!valid_pipes(logical,pipes))return;
    auto&v=r.stream[logical];
    if(owner<=v.owner)return; // duplicate/late acquisition cannot resurrect a released stream
    v={owner,pipes,true,false};r.preparedMask|=1u<<logical;r.activeMask&=~(1u<<logical);
    advance(r);refresh(r);
}
inline void suspend(Record&r,Scope s,unsigned logical,uint32_t owner,bool release) {
    if(!usable(r,s)||logical>=3)return;
    auto&v=r.stream[logical];if(!v.prepared||v.owner!=owner)return;
    v.active=false;r.activeMask&=~(1u<<logical);
    if(release){v.prepared=false;r.preparedMask&=~(1u<<logical);}
    advance(r);refresh(r);
}
inline void latch(Record&r,Scope s,unsigned logical,uint32_t owner,uint32_t pipes) {
    if(!usable(r,s)||!valid_pipes(logical,pipes))return;
    auto&v=r.stream[logical];if(!v.prepared||v.owner!=owner)return;
    for(unsigned i=0;i<3;++i)if(i!=logical&&r.stream[i].prepared&&(r.stream[i].pipes&pipes)){
        r.lost=true;r.fault=Fault::Topology;refresh(r);return;
    }
    if(v.active&&v.pipes==pipes)return; // frame traffic does not invalidate a stable topology
    v.pipes=pipes;v.active=true;r.activeMask|=1u<<logical;advance(r);refresh(r);
}
inline void invalidate(Record&r,uint64_t epoch) {
    if(r.life!=Life::Initializing&&r.life!=Life::Online)return;
    if(!epoch||epoch<=r.epoch)return;
    r.epoch=epoch;r.tableEpoch=r.tableSerial=r.floorEpoch=r.floorSerial=0;
    r.qualificationSerial=0;r.phase=Phase::Invalidated;
    if(epoch==UINT64_MAX){r.lost=true;r.fault=Fault::Exhausted;}
}
inline void tables(Record&r,Scope s,uint64_t epoch,uint64_t serial) {
    if(!usable(r,s)||!epoch||epoch!=r.epoch||epoch==UINT64_MAX||!serial||
       (r.notificationSeen&&serial<=r.notificationOldSerial))return;
    r.tableEpoch=epoch;r.tableSerial=serial;refresh(r);
}
inline void floor(Record&r,Scope s,uint64_t epoch,uint64_t serial) {
    if(!usable(r,s)||!serial||epoch!=r.epoch||r.tableEpoch!=epoch||serial<=r.tableSerial)return;
    r.floorEpoch=epoch;r.floorSerial=serial;refresh(r);
}
inline bool qualify(Record&r,const Proof&p) {
    r.qualificationSerial=0;
    if(!usable(r,p.scope)){return false;}
    if(!displays_ready(r)||p.displayGeneration!=r.generation){r.fault=Fault::Stale;refresh(r);return false;}
    if(!p.sequenceOwned||!p.mailboxesIdle||p.quarantined){r.fault=Fault::Mailbox;refresh(r);return false;}
    if(!clocks_ready(r)||!p.memoryValid||p.epoch!=r.epoch||p.floorEpoch!=r.epoch||
       p.floorSerial!=r.floorSerial||!p.serial||p.serial<p.floorSerial||
       (r.notificationSeen&&!r.notificationAck)){
        r.fault=Fault::Clock;refresh(r);return false;
    }
    r.qualificationSerial=p.serial;r.fault=Fault::None;r.phase=Phase::ObservedReady;return true;
}
inline void notification(Record&r,uint32_t count) {
    // Called BEFORE the existing DAL invalidator. No sender is introduced.
    // Even an unsolicited/early notification invalidates all old evidence.
    const bool expected=r.phase==Phase::ObservedReady&&displays_ready(r)&&count==n48dm::count(r.activeMask);
    r.notificationSeen=true;r.notificationAck=false;r.notificationCount=count;
    r.notificationGeneration=r.generation;r.notificationOldEpoch=r.epoch;
    r.notificationOldSerial=r.qualificationSerial;
    r.notificationCurrentMask=r.activeMask;r.notificationTargetMask=r.preparedMask;
    r.tableEpoch=r.tableSerial=r.floorEpoch=r.floorSerial=r.qualificationSerial=0;
    r.phase=Phase::Invalidated;
    if(!expected){r.lost=true;r.fault=Fault::UnplannedNotification;r.phase=Phase::Failed;}
}
// The private owned refresh sender records only a validated ACK here. This
// alone never supplies new tables, a UCLK policy or a clock-change permission.
inline bool acknowledge(Record&r,Scope s,uint64_t generation,bool ok) {
    if(!usable(r,s)||!r.notificationSeen||r.notificationAck||generation!=r.notificationGeneration||generation!=r.generation)return false;
    if(!ok){r.lost=true;r.fault=Fault::Mailbox;refresh(r);return false;}
    r.notificationAck=true;refresh(r);return true;
}
}
