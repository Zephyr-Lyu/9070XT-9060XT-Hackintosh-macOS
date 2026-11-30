#pragma once
#include <stdint.h>
// Read-only evidence evaluator for future backend verify(). No MMIO, no timer.
// Reader provides monotonic microseconds around each sequential MMIO batch.
// Bounded observation: >=250ms, <=2s, <=2ms per batch, 24-bit frame counter.
// This proves sampled frame progression only, not PHY quality or UCLK safety.
namespace n48hdmiframe {
struct Sample {
 uint64_t begin_us,end_us;uint32_t frame,main_h,main_v;
 uint32_t secondary_h,secondary_v,odm,hubp,vm_fault;
 uint32_t main_frame,main_odm,main_hubp;
};
inline bool healthy(const Sample &s,uint32_t ht,uint32_t vt) {
 return s.end_us>=s.begin_us && s.end_us-s.begin_us<=2000 &&
  s.main_h==3999 && s.main_v==2221 && s.secondary_h==ht-1 && s.secondary_v==vt-1 &&
  !(s.odm&0x2400u) && !(s.hubp&0x70f00800u) && s.vm_fault==0 && s.frame<=0xffffffu && s.main_frame<=0xffffffu &&
  !(s.main_odm&0x2400u) && !(s.main_hubp&0x70f00800u);
}
// clock_khz and totals must come from verified saved baseline/selected plan.
inline bool verify(const Sample *s,unsigned n,uint32_t clock_khz,uint32_t ht,uint32_t vt) {
 if(!s || n<3 || n>256 || clock_khz<25000 || clock_khz>600000 || ht<640 || ht>8192 || vt<480 || vt>8192)return false;
 uint64_t frames=0,main_frames=0;
 for(unsigned i=0;i<n;++i){
  if(!healthy(s[i],ht,vt))return false;
  if(i){
   if(s[i].begin_us<=s[i-1].end_us)return false;
   const uint32_t delta=(s[i].frame-s[i-1].frame)&0xffffffu;
   // Refuse resets/ambiguous wrap or an unbounded sample gap.
   if(delta>1024 || s[i].end_us-s[i-1].begin_us>1000000)return false;
   const uint32_t main_delta=(s[i].main_frame-s[i-1].main_frame)&0xffffffu;
   if(main_delta>1024)return false;
   main_frames+=main_delta;frames+=delta;
  }
 }
 const uint64_t min_us=s[n-1].begin_us-s[0].end_us;
 const uint64_t max_us=s[n-1].end_us-s[0].begin_us;
 if(min_us<250000 || max_us>2000000 || frames<10 || frames>1024)return false;
 // One-frame endpoint quantization + 1% clock tolerance. Integer units:
 // expected frames = clock_khz * us / (1000 * htotal * vtotal).
 // Main must keep advancing at 60 Hz, not merely retain the same totals.
 const uint64_t main_low=60ull*min_us*99/100;
 const uint64_t main_high=60ull*max_us*101/100;
 const uint64_t main_measured=main_frames*1000000ull;
 if(main_measured+1000000ull<main_low || main_measured>main_high+1000000ull)return false;
 const uint64_t denom=1000ull*ht*vt;
 const uint64_t measured=frames*denom;
 const uint64_t low=uint64_t(clock_khz)*min_us*99/100;
 const uint64_t high=uint64_t(clock_khz)*max_us*101/100;
 return measured+denom>=low && measured<=high+denom;
}
}
