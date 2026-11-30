#pragma once
#include "navi48_dp_return60.h"
#include "navi48_dp_shared_clock.hpp"
// After real stream/register/clock completion, restore legacy cursor first,
// then reopen scan/provider admission, and publish RESUMED to the producer
// last. No rollback, pin release, automatic retry, or user callback.
namespace n48desktop {
enum class Phase:uint32_t{Admission,Cursor,Scan,Hdmi,Provider,Producer,Complete,Fault};
struct Io {
 void*ctx=nullptr;uint64_t(*now)(void*)=nullptr;
 bool(*owned)(void*)=nullptr;
 bool(*cursor)(void*,uint64_t)=nullptr;
 bool(*scan)(void*)=nullptr;
 bool(*hdmi)(void*)=nullptr;
 bool(*provider)(void*)=nullptr;
 bool(*producer)(void*)=nullptr;
 void(*fault)(void*)=nullptr;
};
struct Report {Phase phase=Phase::Admission;bool resumed=false,pinsRetained=true,attempted=false;};
class Return {
 Report result{};bool spent=false;uint64_t last=0,end=0;
 bool check(const Io&i){const auto n=i.now(i.ctx);const bool ok=n>=last&&n<end;last=n;return ok&&i.owned(i.ctx);}
 bool fail(const Io&i){result.phase=Phase::Fault;i.fault(i.ctx);return false;}
public:
 const Report&report()const{return result;}
 // heldFloor (roadmap-4k160 pre-desktop hold): the DISP/DPP 720 floors are
 // deliberately KEPT for the boot. The display report must then say so
 // (clockMayBeHeld) and the clock must still be Held; never Restored.
 bool run(const Io&i,const n48return60::Report&display,const n48shared::Report&clock,uint64_t deadline,
          bool heldFloor=false){
  if(spent)return false;spent=true;
  if(!i.now||!i.owned||!i.cursor||!i.scan||!i.hdmi||!i.provider||!i.producer||!i.fault||
     display.result!=n48return60::Result::Complete||display.phase!=n48return60::Phase::Complete||
     display.mainHz!=60||display.clockMayBeHeld!=heldFloor||!display.pinsRetained||!display.memoryPolicyRetained||
     display.desktopResumed||
     clock.state!=(heldFloor?n48shared::State::Held:n48shared::State::Restored))return false;
  last=i.now(i.ctx);end=deadline;
  if(!last||end<=last||end-last>1000000||!check(i))return false;
  result.attempted=true;result.phase=Phase::Cursor;
  if(!i.cursor(i.ctx,end)||!check(i))return fail(i);
  result.phase=Phase::Scan;if(!i.scan(i.ctx)||!check(i))return fail(i);
  result.phase=Phase::Hdmi;if(!i.hdmi(i.ctx)||!check(i))return fail(i);
  result.phase=Phase::Provider;if(!i.provider(i.ctx)||!check(i))return fail(i);
  result.phase=Phase::Producer;if(!i.producer(i.ctx))return fail(i);
  // Producer admission has opened. Never pretend it remains paused if the
  // callback returned late; report actual completion without stale hold reads.
  result.resumed=true;result.phase=Phase::Complete;return true;
 }
};
}
