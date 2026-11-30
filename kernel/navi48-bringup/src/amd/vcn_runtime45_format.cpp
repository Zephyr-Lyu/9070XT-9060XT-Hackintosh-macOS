// VCN45-BEGIN
#include "vcn_runtime45_pure.h"
#ifdef KERNEL
#include <IOKit/IOLib.h>
#else
#include <stdio.h>
#endif
namespace n48vcnrt {
unsigned format45(const Report&r,uint64_t seq,char*line,size_t capacity) {
// VCN46-BEGIN
 const bool isTest=r.op==Op::Ring||r.op==Op::Ib||r.op==Op::Decode;
#if 0
// VCN46-END
 const bool isTest=r.op==Op::Ring||r.op==Op::Ib;
// VCN46-BEGIN
#endif
// VCN46-END
 const auto&t=r.test;const auto&x=t.ring;
 int n=snprintf(line,capacity,
  "VCNRT %s seq=%llu result=%u(%s) powered=%u quarantine=%u reserved=%u sent=%u response=%x "
  "main_mHz=%u activity=%x DFS=%x/%x->%x/%x PLL=%x->%x discovery=%x fw=%x lit=%x->%x "
  "OTGdelta=%u,%u,%u,%u->%u,%u,%u,%u sample_us=%u/%u "
  "phase=%u attempts=%x retained=%x addr=%llx,%llx,%llx,%llx tmr=%llx "
  "ring_error=%u table_dw=%u applied=%u RPTR=%x->%x WPTR=%x ring_us=%u "
  "stop=%u stop_RPTR=%x stop_WPTR=%x power=%x/%x/%x status=%x last_reg=%x:%x "
  "ib_jobs=%u fences=%u,%u ib_us=%u,%u ib_ok=%u total_us=%u psp_poison=%u",
  opName(r.op),(unsigned long long)seq,uint32_t(r.code),name(r.code),(r.flags>>1)&1u,(r.flags>>2)&1u,(r.flags>>3)&1u,r.sent,r.response,
  r.after.mainMilliHz,r.after.activity,r.before.dfsF,r.before.dfsD,r.after.dfsF,r.after.dfsD,r.before.pll,r.after.pll,r.discovery,r.firmware,r.before.lit,r.after.lit,
  r.before.delta[0],r.before.delta[1],r.before.delta[2],r.before.delta[3],r.after.delta[0],r.after.delta[1],r.after.delta[2],r.after.delta[3],r.before.elapsedUs,r.after.elapsedUs,
  t.phase,t.attempted,t.retainedMask,(unsigned long long)t.addresses[0],(unsigned long long)t.addresses[1],(unsigned long long)t.addresses[2],(unsigned long long)t.addresses[3],(unsigned long long)t.tmr,
  uint32_t(x.error),x.tableDwords,x.sramApplied,x.rptrBefore,x.rptrAfter,x.wptr,x.waitedUs,x.stopped,x.stopRptr,x.stopWptr,x.powerAfterStart,x.powerAfterTest,x.powerAfterStop,x.statusAfterTest,x.lastRegister,x.lastValue,
  x.ibJobs,x.ibFence[0],x.ibFence[1],x.ibWaitedUs[0],x.ibWaitedUs[1],x.ibOk,t.elapsedUs,t.pspPoisoned);
 if(isTest)for(unsigned j=0;j<2;++j){const auto&p=j?t.table:t.fw;
  if(n>0&&unsigned(n)<capacity)n+=snprintf(line+n,capacity-unsigned(n),
   " PSP%u(sent=%u kr=%x status=%x fence=%u/%u wptr=%x->%x us=%u raw=",j?49:13,p.sent,p.kr,p.status,p.expected,p.observed,p.wptrBefore,p.wptrAfter,p.elapsedUs);
  for(unsigned i=0;i<24&&n>0&&unsigned(n)<capacity;++i)n+=snprintf(line+n,capacity-unsigned(n),"%s%08x",i?",":"",p.raw[i]);
  if(n>0&&unsigned(n)<capacity)n+=snprintf(line+n,capacity-unsigned(n),")");
 }
 return n<0?0u:unsigned(n);
}
}
// VCN45-END
