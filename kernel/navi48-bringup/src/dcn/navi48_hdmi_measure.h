#pragma once
#include "navi48_hdmi_frame_verify.h"
// Read-only collector used by the kernel adapter. No write operation exists in
// this interface. Caller holds lifetime + drained mode lease for the whole call.
namespace n48hdmimeasure {
enum class Result { Verified, Refused, Aborted, ReadFailed, Unhealthy, Deadline, WrongRate };
// IO: guard(), aborted(), now_us(), read(abs_dword,out), sleep_ms().
// Reads are sequential, not atomic; reject batches slower than 2ms. Recheck
// totals and health around both frame-counter reads. No status clear allowed.
template<class IO> Result collect(IO &io,uint32_t clock,uint32_t ht,uint32_t vt,uint64_t deadline) {
 using namespace n48hdmiframe;
 if(clock<25000||clock>600000||ht<640||ht>8192||vt<480||vt>8192)return Result::Refused;
 Sample samples[5]{};
 const uint64_t start=io.now_us();
 if(deadline<=start||deadline-start>2000000)return Result::Deadline;
 for(unsigned i=0;i<5;++i){
  if(io.aborted())return Result::Aborted;
  if(!io.guard())return Result::Refused;
  auto&s=samples[i];s.begin_us=io.now_us();
  if(s.begin_us<start||s.begin_us>=deadline)return Result::Deadline;
  struct Field {uint32_t reg;uint32_t*value;};
  Field fields[]={{0x4fea,&s.main_h},{0x4fef,&s.main_v},{0x50ea,&s.secondary_h},{0x50ef,&s.secondary_v},
   {0x4f8a,&s.main_odm},{0x4faa,&s.odm},{0x3ab4,&s.main_hubp},{0x3c6c,&s.hubp},{0x3a8c,&s.vm_fault}};
  for(auto&f:fields)if(!io.read(f.reg,*f.value)||*f.value==0xffffffffu)return Result::ReadFailed;
  if(!io.read(0x500d,s.main_frame)||!io.read(0x510d,s.frame)||s.main_frame==0xffffffffu||s.frame==0xffffffffu)return Result::ReadFailed;
  s.main_frame&=0xffffff;s.frame&=0xffffff;
  for(unsigned j=0;j<9;++j){uint32_t value=0;if(!io.read(fields[j].reg,value)||value==0xffffffffu)return Result::ReadFailed;
   if(j<4){if(value!=*fields[j].value)return Result::Unhealthy;}
   else *fields[j].value|=value;
  }
  s.end_us=io.now_us();
  if(s.end_us>=deadline||s.end_us<s.begin_us)return Result::Deadline;
  if(io.aborted())return Result::Aborted;
  if(!io.guard())return Result::Refused;
  if(!healthy(s,ht,vt))return Result::Unhealthy;
  if(i<4)io.sleep_ms(100);
 }
 return verify(samples,5,clock,ht,vt)?Result::Verified:Result::WrongRate;
}
}
