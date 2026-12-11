#pragma once
#include <stdint.h>
// One bounded160->60 trial. No automatic retries or recovery from unknown
// hardware state. Healthy completion alone can enter the existing return path.
namespace n48dp160 {
constexpr uint64_t PreparationUs=2000000,ForwardUs=10000000,ReturnUs=12000000;
enum class Phase:uint32_t {Idle,MemoryQuery,Memory,ThermalFirst,ThermalWait,ThermalSecond,
 Policy,Preflight,Mark,Quiesce,Capture,CursorOff,Clock,Blank,LinkStop,Registers,
 Source,Stream,Unblank,Measure,Publish,Producer,Live,Return60,Complete,ThermalComplete,
 // Appended (ABI order preserved): pre-desktop hold adoption path.
 Adopt,ClockHeld,Return60Held,ClockCancel,ClockComplete};
// Live (appended, roadmap-4k160 789): the forward transaction completed and the desktop STAYS at 160 Hz;
// no Return60 was attempted. The only way back in that boot is a restart.
enum class Result:uint32_t {Fresh,Running,Refused,Failed,Complete,ThermalComplete,ClockComplete,Live};
struct Report {Result result=Result::Fresh;Phase phase=Phase::Idle,first=Phase::Idle;
 uint32_t stage=0;bool displayPossible=false,returnedDesktop=false;};
inline bool rate(uint32_t before,uint32_t after,uint64_t us,uint32_t hz){
 if(us<1000000||us>1100000||!(hz==60||(hz>=100&&hz<=240)))return false;   // 835 / dp4k: 60 Hz rest or 100..240 Hz DSC pair
 const uint64_t frames=(after-before)&0xffffffu,want=us*hz;
 return frames*1000000+2000000>=want&&frames*1000000<=want+2000000;
}
template<class Parts> class Coordinator {
 Parts&p;Report r{};uint64_t last=0,end=0;
 uint32_t round=0;   // roadmap-4k160 824 (D1): 0 = the boot's first transaction; >0 after rearm_after_return()
 bool guard(){auto now=p.now_us();if(now<last||now>=end||p.abort())return false;last=now;return true;}
 bool fail(){r.first=r.phase;r.result=Result::Failed;p.retain_failure(r);return false;}
 template<class F> bool step(Phase phase,F f){r.phase=phase;return (guard()&&f()&&guard())||fail();}
public:
 explicit Coordinator(Parts&parts):p(parts){}
 const Report&status()const{return r;}
 template<bool clockOnly=false,bool stayLive=false> bool run(bool thermalOnly=false){
  if(r.result!=Result::Fresh||round)return false;   // 824: the full first-round path never runs again in a boot
  last=p.now_us();if(last>UINT64_MAX-ForwardUs||p.abort()||!p.admitted()){r.result=Result::Refused;return false;}
  const auto whole=last+ForwardUs;end=last+PreparationUs;r.result=Result::Running;
  if(!step(Phase::MemoryQuery,[&]{return p.query(end);})||
     !step(Phase::Memory,[&]{return p.inherit_memory(end);})||
     !step(Phase::ThermalFirst,[&]{return p.sample(false,end);})||
     !step(Phase::ThermalWait,[&]{return p.separate_samples(end);})||
     !step(Phase::ThermalSecond,[&]{return p.sample(true,end);}))return false;
  if(thermalOnly){
   // Dedicated diagnostic terminal state: no clock policy, display pause,
   // cursor change, framebuffer capture, mode change or return sequence.
   if(!step(Phase::ThermalComplete,[&]{return p.finish_thermal_only();}))return false;
   r.result=Result::ThermalComplete;return true;
  }
  if(!step(Phase::Policy,[&]{return p.pin_dcf(end);}))return false;
  // Forward has ONE immutable total deadline, supplied to every transport.
  // Never extend/rearm a live DpTransport or clear any of its faults.
  if(!guard())return fail();end=whole;
  if(!step(Phase::Preflight,[&]{return p.preflight(end);})||
     !step(Phase::Mark,[&]{r.displayPossible=true;return p.mark_mutation();})||
     !step(Phase::Quiesce,[&]{return p.quiesce(end);})||
     !step(Phase::Capture,[&]{return p.capture(end);})||
     !step(Phase::CursorOff,[&]{return p.cursor_off(end);})||
     !step(Phase::Clock,[&]{return p.raise720(end);}))return false;
  if constexpr(clockOnly){
   r.phase=Phase::ClockCancel;last=p.now_us();
   if(last>UINT64_MAX-ReturnUs||p.abort())return fail();
   end=last+ReturnUs;
   // cancel_clocks owns its bounded inverse AND terminal producer handback.
   // No fallible callback may run after it has resumed the desktop.
   if(!guard()||!p.cancel_clocks(end))return fail();
   r.returnedDesktop=true;r.phase=Phase::ClockComplete;r.result=Result::ClockComplete;return true;
  }
  if(!step(Phase::Blank,[&]{return p.blank(end);})||
     !step(Phase::LinkStop,[&]{return p.link_stop(end);}))return false;
  for(unsigned stage=0;stage<9;++stage){r.stage=stage;
   if(!step(Phase::Registers,[&]{return p.register_stage(stage,end);}))return false;}
  if(!step(Phase::Source,[&]{return p.source(end);})||
     !step(Phase::Stream,[&]{return p.stream(end);})||
     !step(Phase::Unblank,[&]{return p.unblank(end);})||
     !step(Phase::Measure,[&]{return p.measure(160,165,end);})||
     !step(Phase::Publish,[&]{return p.pair_live(end);})||
     !step(Phase::Producer,[&]{return p.producer_resume(end);}))return false;
  r.phase=Phase::Live;if(!guard()||last>UINT64_MAX-ReturnUs)return fail();
  if constexpr(stayLive){
   // roadmap-4k160 789 (op 6): the measured, paired and resumed 160 Hz desktop is the terminal state.
   // No return backend is bound, no callback runs after this point and nothing is released.
   r.result=Result::Live;return true;
  }
  // A new return backend adopts the healthy, completed forward transaction;
  // the original deadline/history remain untouched. No failure auto-return.
  end=last+ReturnUs;
  if(!step(Phase::Return60,[&]{return p.return_desktop(end);}))return false;
  r.returnedDesktop=true;r.phase=Phase::Complete;r.result=Result::Complete;return true;
 }
 // Pre-desktop hold mode (dcn/navi48_dp160_prehold.h). Every SMU-bound step
 // already ran before the native desktop; here only CPU checks, readbacks and
 // DCN programming happen. Parts used here must not send any SMU message:
 //   adopt_prehold(end)        receipt + fresh readback (n48prehold::adopt)
 //   verify_clock_held(end)    DISP/DPP/DCF 720 + DTO readback, no DAL
 //   return_desktop_held(end)  60 Hz restore keeping the 720 floors, no DAL
 // Same single immutable forward deadline; first fault is final; no retry.
 bool run_preheld(){
  if(r.result!=Result::Fresh||round)return false;
  last=p.now_us();if(last>UINT64_MAX-ForwardUs||p.abort()||!p.admitted()){r.result=Result::Refused;return false;}
  end=last+ForwardUs;r.result=Result::Running;
  if(!step(Phase::Adopt,[&]{return p.adopt_prehold(end);})||
     !step(Phase::Preflight,[&]{return p.preflight(end);})||
     !step(Phase::Mark,[&]{r.displayPossible=true;return p.mark_mutation();})||
     !step(Phase::Quiesce,[&]{return p.quiesce(end);})||
     !step(Phase::Capture,[&]{return p.capture(end);})||
     !step(Phase::CursorOff,[&]{return p.cursor_off(end);})||
     !step(Phase::ClockHeld,[&]{return p.verify_clock_held(end);})||
     !step(Phase::Blank,[&]{return p.blank(end);})||
     !step(Phase::LinkStop,[&]{return p.link_stop(end);}))return false;
  for(unsigned stage=0;stage<9;++stage){r.stage=stage;
   if(!step(Phase::Registers,[&]{return p.register_stage(stage,end);}))return false;}
  if(!step(Phase::Source,[&]{return p.source(end);})||
     !step(Phase::Stream,[&]{return p.stream(end);})||
     !step(Phase::Unblank,[&]{return p.unblank(end);})||
     !step(Phase::Measure,[&]{return p.measure(160,165,end);})||
     !step(Phase::Publish,[&]{return p.pair_live(end);})||
     !step(Phase::Producer,[&]{return p.producer_resume(end);}))return false;
  r.phase=Phase::Live;if(!guard()||last>UINT64_MAX-ReturnUs)return fail();
  end=last+ReturnUs;
  if(!step(Phase::Return60Held,[&]{return p.return_desktop_held(end);}))return false;
  r.returnedDesktop=true;r.phase=Phase::Complete;r.result=Result::Complete;return true;
 }
 // ---- roadmap-4k160 824 (D1): another 60 -> 160 round in the SAME boot ---------------------------------------------------
 // A completed return does NOT restore the boot state: the display owner (HDMI lease), every pin, the scan table and the
 // memory / DCF policy stay with the transaction on purpose (n48desktop::Report::pinsRetained, n48return60 memoryPolicyRetained).
 // Only the DISP / DPP clock raise was released and the link is back at the saved 60 Hz mode. So a second round does not start
 // over (no memory query, no policy message): it ADOPTS what the first round still holds and repeats the display half.
 //   rearm_after_return()  only from Live (op 6, then the owner's return engine) or Complete (op 1's own return), and only when
 //                         the owner re-verified every retained fact NOW (Parts::round_ready()). It forgets the old report;
 //                         a refusal changes nothing.
 //   run_round()           Adopt (retained owner, pins, held policy, fresh thermal reading: Parts::adopt_round), a preflight
 //                         against the SAVED 60 Hz snapshot instead of the firmware's boot state (Parts::preflight_round), then
 //                         the unchanged display path. Ends Live (stayLive) exactly like op 6. One immutable deadline, the first
 //                         fault is final, no retry: a failed round ends the rounds of this boot.
 uint32_t rounds()const{return round;}
 bool rearm_after_return(){
  if(r.result!=Result::Live&&r.result!=Result::Complete)return false;
  if(round==0xffffffffu||p.abort()||!p.round_ready())return false;
  r=Report{};last=end=0;++round;return true;
 }
 bool run_round(){
  if(r.result!=Result::Fresh||!round)return false;
  last=p.now_us();if(last>UINT64_MAX-ForwardUs||p.abort()||!p.admitted_round()){r.result=Result::Refused;return false;}
  end=last+ForwardUs;r.result=Result::Running;
  if(!step(Phase::Adopt,[&]{return p.adopt_round(end);})||
     !step(Phase::Preflight,[&]{return p.preflight_round(end);})||
     !step(Phase::Mark,[&]{r.displayPossible=true;return p.mark_round();})||
     !step(Phase::Quiesce,[&]{return p.quiesce(end);})||
     !step(Phase::Capture,[&]{return p.capture(end);})||
     !step(Phase::CursorOff,[&]{return p.cursor_off(end);})||
     !step(Phase::Clock,[&]{return p.raise720(end);})||
     !step(Phase::Blank,[&]{return p.blank(end);})||
     !step(Phase::LinkStop,[&]{return p.link_stop(end);}))return false;
  for(unsigned stage=0;stage<9;++stage){r.stage=stage;
   if(!step(Phase::Registers,[&]{return p.register_stage(stage,end);}))return false;}
  if(!step(Phase::Source,[&]{return p.source(end);})||
     !step(Phase::Stream,[&]{return p.stream(end);})||
     !step(Phase::Unblank,[&]{return p.unblank(end);})||
     !step(Phase::Measure,[&]{return p.measure(160,165,end);})||
     !step(Phase::Publish,[&]{return p.pair_live(end);})||
     !step(Phase::Producer,[&]{return p.producer_resume(end);}))return false;
  r.phase=Phase::Live;if(!guard()||last>UINT64_MAX-ReturnUs)return fail();
  r.result=Result::Live;return true;
 }
};
}
