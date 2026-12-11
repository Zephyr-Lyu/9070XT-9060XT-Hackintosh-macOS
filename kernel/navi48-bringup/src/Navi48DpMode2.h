#pragma once
#include "Navi48FbWriters.h"
#define N48_DP_MODE2_FUNCTION "Navi48MainModeV2"
#define N48_DP_ABORT_PROBE_FUNCTION "Navi48MainAbortV1"
namespace n48dpmode2 {
constexpr uint32_t Version=2;
// Append-only private extension. Old providers reject the separate capability
// probe BEFORE the coordinator pauses WindowServer; Check alone is insufficient.
struct AbortProbe {uint32_t version=1,size=sizeof(AbortProbe),supported=0,reserved=0;};
enum Op:uint32_t {Check=0,Publish160=1,Publish60=2,FreezeCursor=3,ReleaseWriters=4,RestoreCursor=5,PollCursor=6,Quarantine=7,AbortUntouched60=8,AbortRetired60=9};
enum State:uint32_t {Initial60=0,Live160=1,Returned60=2,CursorFrozen=3,CursorRestored=4,Released60=5,Fault=6};
struct Request {
 uint32_t version=Version,size=sizeof(Request),op=Check,milliHz=0;
 n48fbw::Message owner{};
 uint64_t windowUs=0,measuredAtNs=0;
 uint32_t mainDelta=0,hdmiDelta=0;
};
struct Reply {uint32_t version=Version,size=sizeof(Reply),milliHz=60000,state=Initial60;};
static_assert(sizeof(Request)==136&&sizeof(Reply)==16,"private mode V2 ABI");
inline bool rate(uint32_t frames,uint64_t us,uint32_t hz){
 // One second separates160 from165 despite two-frame counter quantisation.
 if(us<1000000u||us>1100000u||!frames)return false;
 const auto actual=uint64_t(frames)*1000000u,expected=us*hz;
 return actual+2000000u>=expected&&actual<=expected+2000000u;
}
inline bool measured(const Request&r,uint64_t now,uint32_t hz){
 return r.measuredAtNs&&now>=r.measuredAtNs&&now-r.measuredAtNs<=2000000000ull&&
  r.milliHz==hz*1000u&&rate(r.mainDelta,r.windowUs,hz)&&rate(r.hdmiDelta,r.windowUs,165);
}
// Provider serialises this CPU state with cursor conversion and publication.
// Hardware completion is supplied only by that provider/coordinator; this
// class never turns an unmeasured mode request into a display change.
class Control {
 n48fbw::Message owner{};bool bound=false;
 State state=Initial60;uint64_t lastMeasurement=0;uint32_t publishedHz=60000;
public:
 bool bind(const n48fbw::Message&o){
  if(bound||!o.lease||!o.generation)return false;owner=o;bound=true;return true;
 }
 // roadmap-4k160 827 (D1b-2, RDNA4FB 0.0.6): ANOTHER 60 -> 160 round in the same boot. Only from Released60 (the previous round
 // went Live160 -> Returned60 -> cursor frozen / restored -> writers released) and only for the SAME owner (lease and generation;
 // the private ranges may be the same three buffers in another order). The provider has re-taken its writer gate and re-verified
 // the legacy cursor before it calls this. The measurement watermark is kept: a new Publish160 needs a newer measurement.
 bool rebind_released(const n48fbw::Message&o){
  if(!bound||state!=Released60||publishedHz!=60000||!o.lease||!o.generation||o.lease!=owner.lease||o.generation!=owner.generation)return false;
  owner=o;state=Initial60;return true;
 }
 bool matches(const Request&r)const {
  return bound&&r.version==Version&&r.size==sizeof(r)&&n48fbw::identity(owner,r.owner);
 }
 State phase()const{return state;}
 uint32_t milliHz()const{return publishedHz;}
 bool cursorRequest(const Request&r)const{
  return matches(r)&&state==CursorFrozen&&(r.op==RestoreCursor||r.op==PollCursor)&&
   r.milliHz==60000&&!r.windowUs&&!r.measuredAtNs&&!r.mainDelta&&!r.hdmiDelta;
 }
 bool apply(const Request&r,uint64_t now,n48fbw::Gate&gate){
  if(!matches(r))return false;
  if(r.op==Quarantine){
   if(r.milliHz||r.windowUs||r.measuredAtNs||r.mainDelta||r.hdmiDelta)return false;
   gate.close();state=Fault;return true;
  }
  if(state==Fault||gate.closing())return false;
  if(r.op==Check)return r.milliHz==publishedHz&&!r.windowUs&&!r.measuredAtNs&&!r.mainDelta&&!r.hdmiDelta;
  if(!gate.healthy())return false;
  if(r.op==AbortUntouched60||r.op==AbortRetired60){
   if(state!=Initial60||r.measuredAtNs<=lastMeasurement||!measured(r,now,60))return false;
   // The provider separately verifies the old cursor hardware. No invented
   // Publish160/Publish60 cycle and no admission release in this operation.
   lastMeasurement=r.measuredAtNs;
   state=r.op==AbortUntouched60?CursorRestored:Returned60;return true;
  }
  if(r.op==Publish160||r.op==Publish60){
   const bool forward=r.op==Publish160;
   // 835 (A3): the forward publish is measured at the pair rate it names: 160 or 120 Hz (measured() requires milliHz to
   // equal the rate checked, so nothing else passes). Live160 = "live at the high rate".
   const uint32_t wantHz=forward?((r.milliHz+500u)/1000u):60u;
   if(state!=(forward?Initial60:Live160)||r.measuredAtNs<=lastMeasurement||
      (forward&&(wantHz<100u||wantHz>240u))||!measured(r,now,wantHz))return false;
   lastMeasurement=r.measuredAtNs;state=forward?Live160:Returned60;publishedHz=r.milliHz;return true;
  }
  if(r.milliHz!=60000||r.windowUs||r.measuredAtNs||r.mainDelta||r.hdmiDelta)return false;
  if(r.op==FreezeCursor&&state==Returned60){state=CursorFrozen;return true;}
  if(r.op==ReleaseWriters&&state==CursorRestored){
   if(!gate.resume())return false;state=Released60;return true;
  }
  return false;
 }
 bool cursorRestored(){if(state!=CursorFrozen)return false;state=CursorRestored;return true;}
 void fault(){state=Fault;}
};
}
