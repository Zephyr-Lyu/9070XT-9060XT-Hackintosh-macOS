#pragma once
#include "navi48_dp_pair_slots.h"
extern "C" {
#include "dcn41_pair.h"
}
// Actual gScan table adapter. Every operation is serialized by gScan.lock.
// This calls the compiled DCN pair IO, not a simulated production backend.
namespace n48dppair {
// Option 4, stage 3: which ODM pair. The 4K as the main display: OTG0 over HUBP0 + HUBP3 (kMain, every caller's default);
// as the second display: OTG1 over HUBP1 + HUBP3 (kSecond).
struct Pipes { uint32_t otg, a, b; };
constexpr Pipes kMain{0u, 0u, 3u}, kSecond{1u, 1u, 3u};
struct Runtime {
 bool prepared=false,live=false,qualified=false,haveProgress=false,ended=false;
 Fault first=Fault::None;uint32_t stage=0;
 uint64_t initial=0,prepareFrame=0,afterFrame=0,deadline=0;
 uint64_t progressFrame=0,progressNs=0,endMc=0;
 Sample observed{};
};
inline bool failed(const Runtime&r){return r.first!=Fault::None;}
inline void fail(Runtime&r,Fault why,uint32_t stage=0){if(!failed(r)){r.first=why;r.stage=stage;}}
inline bool allocation(const n48scan::Table&t,uint64_t mc,uint32_t pitch){
 uint64_t bytes=0;
 if(t.consoleMc==mc)bytes=t.consoleBytes;
 for(unsigned i=0;i<n48scan::kMaxSlots;++i)if(t.s[i].used&&t.s[i].mc==mc)bytes=t.s[i].bytes;
 return valid({mc,bytes,pitch,3840,2160});
}
inline bool observe(Runtime&r,dcn41_dev&dev,n48scan::FcExt&fc,const Pipes&p=kMain){
 if(failed(r))return false;
 struct dcn41_pair_sample raw{};
 if(dcn41_pair_sample(&dev,p.otg,p.a,p.b,&raw)!=DCN41_OK||!raw.valid){fail(r,Fault::Readback);return false;}
 r.observed={true,raw.pending[0],raw.pending[1],raw.current[0],raw.current[1],
     n48scan::fc_extend(fc,raw.frame),raw.earliest[0],raw.earliest[1]};
 return true;
}
inline bool exact(const Sample&s,uint64_t mc){return s.valid&&!s.pending0&&!s.pending3&&s.address0==mc&&s.address3==mc&&s.earliest0==mc&&s.earliest3==mc;}
inline bool prepare(Runtime&r,dcn41_dev&dev,n48scan::FcExt&fc,n48scan::Table&t,uint64_t mc,uint32_t pitch,bool groupQualified,const Pipes&p=kMain){
 if(r.prepared||r.live||failed(r)||!groupQualified||t.pendActive||!allocation(t,mc,pitch))return false;
 // Mode executor used checked register IO rather than the legacy flip helper.
 // Associate its expected address with both engines, then require real readback;
 // this bookkeeping is never treated as proof of pending-clear or retirement.
 dev.hubp_request_addr[p.a]=mc;dev.hubp_request_addr[p.b]=mc;
 dev.hubp_request_valid[p.a]=1;dev.hubp_request_valid[p.b]=1;
 if(!observe(r,dev,fc,p))return false;
 if(!exact(r.observed,mc)){fail(r,Fault::Mismatch);return false;}
 r.qualified=true;r.prepared=true;r.initial=mc;r.prepareFrame=r.observed.frame;
 // Bind front only after both pipes prove the same known allocation. Console
 // has no slot; all registered storage remains pinned by the outer DP hold.
 t.front=n48scan::kNoSlot;
 for(unsigned i=0;i<n48scan::kMaxSlots;++i)if(t.s[i].used&&t.s[i].mc==mc)t.front=i;
 return true;
}
inline bool activate(Runtime&r,dcn41_dev&dev,n48scan::FcExt&fc,const Pipes&p=kMain){
 if(!r.prepared||r.live||failed(r)||!r.qualified)return false;
 if(!observe(r,dev,fc,p))return false;
 if(!exact(r.observed,r.initial)){fail(r,Fault::Mismatch);return false;}
 if(r.observed.frame<=r.prepareFrame)return false; // caller may poll; no write
 r.live=true;return true;
}
inline bool poll(Runtime&r,dcn41_dev&dev,n48scan::FcExt&fc,n48scan::Table&t,uint64_t now,const Pipes&p=kMain){
 if(!r.live||failed(r)||!observe(r,dev,fc,p))return false;
 const Sample&s=r.observed;
 // A static desktop still needs a moving timing generator. Status and the
 // existing50ms watchdog call here even without a new Present.500ms allows
 // polling jitter; expiry retains all storage and never performs cleanup.
 if(!r.haveProgress || s.frame>r.progressFrame){r.haveProgress=true;r.progressFrame=s.frame;r.progressNs=now;}
 else if(now<r.progressNs || now-r.progressNs>=500000000ull){fail(r,Fault::Timeout);return false;}
 if(!t.pendActive){
  const uint64_t front=t.front<n48scan::kMaxSlots?t.s[t.front].mc:t.consoleMc;
  if(!exact(s,front))fail(r,Fault::Mismatch);
  return false;
 }
 if(!s.pending0&&!s.pending3&&s.frame>r.afterFrame){
  if(s.address0!=t.pendMc||s.address3!=t.pendMc){fail(r,Fault::Mismatch);return false;}
  if(s.earliest0==t.pendMc&&s.earliest3==t.pendMc)
   return n48scan::latch_observe(t,false,s.frame); // ONLY both-earliest retirement boundary
 }
 if(now>=r.deadline)fail(r,Fault::Timeout);
 return false;
}
// Manual 4K60 return (the DP 4K120 coordinator's pair_end). From LIVE with no pending present: both halves must be settled on the table's front
// (current and EARLIEST_INUSE equal, nothing pending) - then the pair stops (no further paired submit / poll), the settled address is kept and every
// pin stays (the table is NOT released). A pending pair returns false without a fault (the caller polls within its deadline); any other
// disagreement faults. No register write.
inline bool end(Runtime&r,dcn41_dev&dev,n48scan::FcExt&fc,const n48scan::Table&t,const Pipes&p=kMain){
 if(!r.live||failed(r)||t.pendActive)return false;
 if(!observe(r,dev,fc,p))return false;
 const Sample&s=r.observed;
 if(s.pending0||s.pending3)return false;
 const uint64_t front=t.front<n48scan::kMaxSlots?t.s[t.front].mc:t.consoleMc;
 if(!exact(s,front)){fail(r,Fault::Mismatch);return false;}
 r.live=false;r.ended=true;r.endMc=front;return true;
}
// After the 4K60 register restore, the 4K60 link / stream and the measured 60 / 165 (scan_resume_single): HUBP0 ALONE must scan `mc` (the
// snapshot's single-pipe address, a known allocation) with no pending flip. Only then the single-pipe table's front is that allocation and the
// pair state is cleared. HUBP3 is not read (its clock is off at 4K60). Pins stay with the outer DP hold. No register write.
inline bool resume_single(Runtime&r,dcn41_dev&dev,n48scan::Table&t,uint64_t mc,uint32_t pitch,const Pipes&p=kMain){
 if(!r.ended||r.live||failed(r)||t.pendActive||!allocation(t,mc,pitch))return false;
 // The register restore wrote HUBP0's address with checked IO, not the flip helper: associate the expected address first (as prepare does),
 // so the pending test compares EARLIEST_INUSE against it; this bookkeeping is never proof - the readback below decides.
 if(p.a>=DCN41_NUM_PIPES||dev.hubp_power_gated[p.a]){fail(r,Fault::Readback);return false;}   // a gated HUBP reports "not pending" without reading EARLIEST
 dev.hubp_request_addr[p.a]=mc;dev.hubp_request_valid[p.a]=1;
 bool pending=true;uint64_t early=0,cur=0;
 if(dcn41_hubp_is_flip_pending(&dev,p.a,&pending,&early)!=DCN41_OK||dcn41_hubp_read_primary_addr(&dev,p.a,&cur)!=DCN41_OK){fail(r,Fault::Readback);return false;}
 if(pending)return false;
 if(cur!=mc||early!=mc){fail(r,Fault::Mismatch);return false;}
 t.front=n48scan::kNoSlot;
 for(unsigned i=0;i<n48scan::kMaxSlots;++i)if(t.s[i].used&&t.s[i].mc==mc)t.front=i;
 r.ended=false;r.prepared=false;r.qualified=false;r.haveProgress=false;r.observed=Sample{};return true;
}
inline uint32_t submit(Runtime&r,dcn41_dev&dev,n48scan::FcExt&fc,n48scan::Table&t,
    uint32_t slot,uint32_t pitch,uint64_t id,uint64_t now,uint64_t&target,const Pipes&p=kMain){
 using namespace n48scan;
 if(!r.live||failed(r)||!r.qualified)return kNotReady;
 // Caller polls first to account latch timestamps/counters in the actual owner.
 if(t.pendActive||slot>=kMaxSlots||!t.s[slot].used)return kNotReady;
 if(!allocation(t,t.s[slot].mc,pitch)||!reusable(t,slot,r.observed,false))return kNotReady;
 constexpr uint64_t timeout=500000000ull;
 if(now>UINT64_MAX-timeout||fc.v==UINT64_MAX)return kNotReady;
 const Table saved=t;target=fc.v+1;r.afterFrame=fc.v;r.deadline=now+timeout;
 const uint64_t mc=present_begin(t,slot,id,target);
 if(!mc){t=saved;return kBadArg;}
 dcn41_pair_result result{};
 const int rc=dcn41_pair_flip(&dev,p.otg,p.a,p.b,mc,r.qualified,&result);
 if(rc!=DCN41_OK){
  if(!result.mutation_possible)t=saved;
  else fail(r,Fault::Commit,result.stage); // retain old+pending; NEVER unlock/restore here
  return kNotReady;
 }
 return kOk;
}
}
