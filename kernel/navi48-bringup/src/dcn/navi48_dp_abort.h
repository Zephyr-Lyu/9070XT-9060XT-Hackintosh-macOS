#pragma once
#include <stdint.h>
// Cancellation before any modeset write. A completed clock inverse may earn
// the same unchanged-state admission; its owner authenticates that receipt.
// An uncertain copy/clock, missing ACK or close never earns cancellation.
namespace n48abort {
constexpr uint64_t BudgetUs=2000000;
// No live-qualified inverse exists for a partly applied 600 -> 720/750 floor.
// Full160 remains closed until the separate clock-only trial is qualified.
// Do not enable it from a boot argument or treat an SMU ACK as qualification.
// roadmap-4k160 777: qualified live by the 776 op 5 round trip (9 Nov 2026 16:10:
// raise 750/750, inverse to 620689/620689, cancellation resumed the desktop).
constexpr bool SharedClockRollbackQualified=true;
enum class Phase:uint32_t {Idle,Admission,Native,Measure,Cursor,Transport,Scan,Hdmi,Provider,Producer,Complete,Failed};
struct Report {Phase phase=Phase::Idle,first=Phase::Idle;bool attempted=false,desktopResumed=false;};
struct Facts {
 bool owner=false,closing=false,clockAttempted=false,modeAttempted=false;
 bool copyAttempted=false,copyComplete=false,cursorUncertain=false,privateLive=false;
};
inline bool eligible(const Facts&f){return f.owner&&!f.closing&&!f.clockAttempted&&!f.modeAttempted&&
 (!f.copyAttempted||f.copyComplete)&&!f.cursorUncertain&&!f.privateLive;}
inline bool preparations(uint32_t snapshot,uint32_t frames,bool busy,uint64_t snapshotHold,uint64_t frameHold){
 return ((snapshot==0&&frames==0)||(snapshot==1&&(frames==0||frames==2))||
         (snapshot==3&&frames==2))&&!busy&&!snapshotHold&&!frameHold;
}
// A separate bounded recovery deadline never changes the failed operation's
// deadline/result. Producer is LAST. Every failed step retains the barriers;
// no second attempt, firmware retry, resource free or fault clearing.
template<class IO> class Recovery {
 IO&io;Report r{};uint64_t last=0,end=0;
 bool guard(){const auto n=io.now();if(n<last||n>=end||!io.owned())return false;last=n;return true;}
 bool fail(){r.first=r.phase;r.phase=Phase::Failed;io.retain();return false;}
 template<class F>bool step(Phase p,F f){r.phase=p;return (guard()&&f()&&guard())||fail();}
public:
 explicit Recovery(IO&i):io(i){}
 const Report&report()const{return r;}
 bool run(){
  if(r.phase!=Phase::Idle)return false;
  r.phase=Phase::Admission;last=io.now();
  if(last>UINT64_MAX-BudgetUs||!eligible(io.facts()))return false;
  end=last+BudgetUs;r.attempted=true;
  if(!step(Phase::Native,[&]{return io.native_begin(end);})||
     !step(Phase::Measure,[&]{return io.measure(end);})||
     !step(Phase::Cursor,[&]{return io.cursor(end);})||
     !step(Phase::Transport,[&]{return io.transport();})||
     !step(Phase::Scan,[&]{return io.scan();})||
     !step(Phase::Hdmi,[&]{return io.hdmi();})||
     !step(Phase::Provider,[&]{return io.provider();}))return false;
  // A successful resume is the commit point. No fallible work follows it.
  r.phase=Phase::Producer;if(!guard()||!io.producer(end))return fail();
  r.phase=Phase::Complete;r.desktopResumed=true;return true;
 }
};
}
