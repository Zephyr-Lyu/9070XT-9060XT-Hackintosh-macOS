#pragma once
#include "navi48_rx4_hdmi_plan.hpp"
// Executes the adapted plan, not an arbitrary upstream plan. No live IO owner
// registers this yet. IO must hold the lease/buffers for the whole call and
// preflight every firmware command before the first mutation. Failure retains
// ownership for captured-baseline recovery; this never publishes a mode.
namespace n48rx4 {
enum class ExecResult { Complete, Invalid, Refused, Cancelled, Timeout, IoFailed };
struct Execution { ExecResult result; unsigned step; bool mutation_attempted; };
// IO: now_us, aborted, guard, preflight(Plan), read(seg,dword,out),
// write(seg,dword,value), firmware(words,deadline), scdc(line,value,deadline),
// delay_us. All callbacks are bounded by the supplied deadline; firmware
// timeout must poison its transport, never be retried by this executor.
template<class IO> Execution execute(IO&io,const Plan&p,uint64_t deadline) {
 using Op=ModeSet::Op;
 Execution r{ExecResult::Invalid,0,false};
 if((p.mode<2||p.mode>4)||!p.count||p.count>192||p.commands_count!=4)return r;
 unsigned commands=0;
 for(unsigned i=0;i<p.count;++i){const auto&s=p.steps[i].op;
  if(s.optional)return r;
  switch(s.op){
   case Op::Write:case Op::Update:case Op::WaitSet:case Op::WaitClear:
   case Op::WaitValue:case Op::Require:
    if(s.seg!=1&&s.seg!=2)return r;
    if((s.op==Op::Update||s.op==Op::WaitValue||s.op==Op::Require)&&(s.value&~s.mask))return r;
    if((s.op==Op::WaitSet||s.op==Op::WaitClear||s.op==Op::WaitValue)&&(!s.arg||s.arg>200000))return r;
    break;
   case Op::Dmub:if(s.arg!=commands++||s.arg>=4)return r;break;
   case Op::Scdc:if(s.arg!=3||s.value!=(p.mode==4?3u:0u))return r;break;
   case Op::Delay:if(s.arg>200000)return r;break;
   case Op::WaitFrames:if(!s.arg||s.arg>4)return r;break;
   default:return r; // no Copy or DP AUX/training
  }
 }
 if(commands!=4)return r;
 const auto start=io.now_us();
 if(deadline<=start||deadline-start>3000000){r.result=ExecResult::Timeout;return r;}
 auto active=[&](){
  if(io.aborted()){r.result=ExecResult::Cancelled;return false;}
  if(io.now_us()>=deadline){r.result=ExecResult::Timeout;return false;}
  if(!io.guard()){r.result=ExecResult::Refused;return false;}
  return true;
 };
 if(!active())return r;
 if(!io.preflight(p)){r.result=ExecResult::Refused;return r;}
 for(r.step=0;r.step<p.count;++r.step){
  if(!active())return r;
  const auto&step=p.steps[r.step];const auto&s=step.op;uint32_t v=0;
  r.result=ExecResult::IoFailed;
  switch(s.op){
   case Op::Update:
    if(!io.read(s.seg,s.dword,v))return r;
    v=(v&~s.mask)|s.value;
    // fall through to write with W1C suppression
    [[fallthrough]];
   case Op::Write:
    if(s.op==Op::Write)v=s.value;
    if(!active())return r;
    r.mutation_attempted=true;
    if(!io.write(s.seg,s.dword,v&~step.write_zero))return r;
    break;
   case Op::Dmub:
    r.mutation_attempted=true;
    if(!io.firmware(p.commands[s.arg],deadline))return r;
    break;
   case Op::Scdc:
    r.mutation_attempted=true;
    if(!io.scdc(s.arg,s.value,deadline))return r;
    break;
   case Op::WaitFrames:{
    // OTG2 only, 24-bit hardware counter. Bound AVMUTE settle separately.
    if(!io.read(2,0x1c4d,v))return r;
    const uint32_t first=v&0xffffffu;
    const auto now=io.now_us();if(now>=deadline){r.result=ExecResult::Timeout;return r;}
    const uint64_t available=deadline-now,end=now+(available<200000?available:200000);
    for(;;){
     if(!active())return r;
     if(io.now_us()>=end){r.result=ExecResult::Timeout;return r;}
     if(!io.read(2,0x1c4d,v))return r;
     const uint32_t delta=(v-first)&0xffffffu;
     if(delta>120){r.result=ExecResult::Refused;return r;} // reset/backward jump
     if(delta>=s.arg)break;
     io.delay_us(50);
    }break;
   }
   case Op::Delay:{
    const auto now=io.now_us();if(now>=deadline||s.arg>=deadline-now){r.result=ExecResult::Timeout;return r;}
    uint32_t left=s.arg;
    while(left){if(!active())return r;const uint32_t n=left>50?50:left;io.delay_us(n);left-=n;}
    break;
   }
   case Op::Require:
    if(!io.read(s.seg,s.dword,v))return r;
    if((v&s.mask)!=s.value){r.result=ExecResult::Refused;return r;}
    break;
   default:{ // bounded WaitSet/WaitClear/WaitValue, validated above
    const auto now=io.now_us();if(now>=deadline){r.result=ExecResult::Timeout;return r;}const uint64_t available=deadline-now;
    const auto end=now+(s.arg<available?s.arg:available);
    const uint32_t wanted=s.op==Op::WaitSet?s.mask:s.op==Op::WaitClear?0:s.value;
    for(;;){
     if(!active())return r;
     if(io.now_us()>=end){r.result=ExecResult::Timeout;return r;}
     if(!io.read(s.seg,s.dword,v))return r;
     if((v&s.mask)==wanted)break;
     io.delay_us(10);
    }break;
   }
  }
  // Catch ownership loss, cancellation or deadline overrun inside a callback.
  if(!active())return r;
 }
 r.result=ExecResult::Complete;return r;
}
}
