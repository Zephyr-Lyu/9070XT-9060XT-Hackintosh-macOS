// VCN46-BEGIN
#include "vcn_runtime46.h"
#ifdef KERNEL
#include <IOKit/IOLib.h>
#else
#include <stdio.h>
#endif
namespace n48vcnrt {
void pack46(const Report&r,uint64_t*w){
 if(r.op!=Op::Decode)return;
 pack(r,w);w[0]=(w[0]&0x00ffffffffffffffull)|(3ull<<56);
 const auto&d=r.decode;
 w[2]=pair(uint32_t(d.error),d.phase|(d.retainedMask<<8)|(d.completed<<16)|(d.matched<<20)|
  (uint32_t(r.test.ring.stopped)<<24)|(d.attempted<<25));
 w[3]=pair(d.createFence,d.destroyFence);w[4]=pair(d.createUs,d.destroyUs);
 for(unsigned i=0;i<3;++i){w[5+i]=pair(d.frame[i].crc,d.frame[i].waitUs);w[8+i]=pair(d.frame[i].fence,d.frame[i].status[0]);}
 w[11]=pair(d.totalUs,uint32_t(d.parseError));w[12]=pair(r.test.ring.stopRptr,r.test.ring.stopWptr);
}
unsigned format46(const Report&r,char*out,size_t cap){
 const auto&d=r.decode;
 int n=snprintf(out,cap," decode_attempt=%u decode_retained=%x decode_addr=%llx,%llx,%llx,%llx,%llx,%llx",
  d.attempted,d.retainedMask,(unsigned long long)d.addresses[0],(unsigned long long)d.addresses[1],(unsigned long long)d.addresses[2],
  (unsigned long long)d.addresses[3],(unsigned long long)d.addresses[4],(unsigned long long)d.addresses[5]);
 if(r.op!=Op::Decode)return n<0?0u:unsigned(n);
 if(n>0&&unsigned(n)<cap)n+=snprintf(out+n,cap-unsigned(n)," decode_error=%u parse=%u phase46=%u completed=%u matched=%u create_destroy=%u,%u cd_us=%u,%u decode_us=%u",
  uint32_t(d.error),uint32_t(d.parseError),d.phase,d.completed,d.matched,d.createFence,d.destroyFence,d.createUs,d.destroyUs,d.totalUs);
 for(unsigned i=0;i<3&&n>0&&unsigned(n)<cap;++i){const auto&f=d.frame[i];
  n+=snprintf(out+n,cap-unsigned(n)," F%u(sub=%u done=%u fence=%u us=%u/%u crc=%08x ref=%08x status=%x,%x,%x,%x Y=",
   i,f.submitted,f.complete,f.fence,f.waitUs,f.elapsedUs,f.crc,n48vcn46::ReferenceCrc[i],f.status[0],f.status[1],f.status[2],f.status[3]);
  for(unsigned j=0;j<16&&n>0&&unsigned(n)<cap;++j)n+=snprintf(out+n,cap-unsigned(n),"%02x",f.firstY[j]);
  if(n>0&&unsigned(n)<cap)n+=snprintf(out+n,cap-unsigned(n),")");
 }
 return n<0?0u:unsigned(n);
}
}
// VCN46-END
