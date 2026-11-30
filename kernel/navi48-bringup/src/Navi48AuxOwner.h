// Kernel-only, synchronous phase ABI. No pointers in either wire structure.
#ifndef NAVI48_AUX_OWNER_H
#define NAVI48_AUX_OWNER_H
#include <stdint.h>
#define N48_AUX_OWNER_FUNCTION "navi48.aux-owner.v1"
#define N48_AUX_OWNER_CHECK_FUNCTION "rdna4.aux-owner-check.v1"
namespace n48auxowner {
constexpr uint32_t Version=1, MaxBytes=256, Attempts=32, WindowUs=100000;
constexpr uint64_t QuietGapUs=20000;
enum Status:uint32_t { Ok, Busy, NotReady, Argument, Unsupported, NoDevice, Timeout, Io };
struct Request {
 uint32_t version=Version,size=sizeof(Request);
 uint32_t lease=0,generation=0,aux=0,round=0;
 uint64_t epoch=0,serial=0;
 uint32_t sendType=0,replyType=0,sendAddress=0,replyAddress=0,flags=0;
 uint32_t sendSubAddress=0,replySubAddress=0,sendBytes=0,replyBytes=0;
 uint32_t attempts=Attempts,windowUs=WindowUs,reserved=0; // 0 phase, 1 Held cleanup CHECK, 2..6 LocalOp
 uint8_t data[MaxBytes]={};
};
struct Reply {
 uint32_t version=Version,size=sizeof(Reply),status=NotReady,round=0;
 uint32_t sent=0,received=0,attempts=0,windowUs=0;
 uint64_t serial=0;
 uint8_t data[MaxBytes]={};
};
static_assert(sizeof(Request)==344 && sizeof(Reply)==296,"owner ABI layout");
inline bool envelope(const Request&q,bool check=false) {
 return q.version==Version&&q.size==sizeof(q)&&q.lease&&q.generation&&q.aux<3&&
  q.sendBytes<=MaxBytes&&q.replyBytes<=MaxBytes&&q.sendSubAddress<256&&q.replySubAddress<256&&
  q.attempts<=Attempts&&q.windowUs<=WindowUs&&(q.reserved==0||(check&&q.reserved==1))&&(q.serial||!q.round);
}
inline bool replyValid(const Reply&r) {
 return r.version==Version&&r.size==sizeof(r)&&r.status<=Io&&r.sent<=MaxBytes&&
  r.received<=MaxBytes&&r.attempts<=Attempts&&r.windowUs<=WindowUs;
}
inline bool demandAllows(bool cleanup,bool offered,uint32_t wantedMilliHz) {
 return cleanup||!offered||wantedMilliHz==160000u;
}
// First round is numbered zero by the existing coordinator.
inline bool continuation(const Request&q,uint64_t serial,uint32_t round,uint64_t now,uint64_t next) {
 return q.serial ? q.serial==serial&&q.round==round : now>=next;
}
// Pure engine seam, implemented in its own translation unit. Keep Bringup's
// older boot-EDID Session untouched (the two EdidAux headers differ).
struct Environment {
 void *context;
 int (*transfer)(void *,uint8_t,uint32_t,const uint8_t *,uint8_t,uint8_t *,uint8_t,uint8_t *);
 void (*delay)(void *,unsigned);
 uint64_t (*now)(void *);
};
bool validatePhase(const Request &);
bool executePhase(const Environment &,const Request &,Reply &);
// 0 free, 1 real operation, 2 I2C lease, 3 contended I2C lease.
// No exchange-to-1: that would erase the distinction needed by waiters.
inline bool roundTry(uint32_t &gate,uint32_t *observed=nullptr) {
 uint32_t expected=0;
 if(__atomic_compare_exchange_n(&gate,&expected,1u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return true;
 if(observed)*observed=expected;
 if(expected==2u)__atomic_compare_exchange_n(&gate,&expected,3u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
 return false;
}
template<class Now,class Sleep> bool roundAcquire(uint32_t &gate,Now now,Sleep sleep) {
 const uint64_t start=now();uint32_t observed=0;
 if(roundTry(gate,&observed))return true;
 if(observed==1u)return false; // even if that operation releases immediately
 for(;;){
  const auto value=__atomic_load_n(&gate,__ATOMIC_ACQUIRE);
  if(value==1u||now()-start>=300000u)return false;
  // 0 can be observed immediately after a contended lease releases.
  sleep(1);
  if(now()-start>=300000u)return false;
  if(roundTry(gate,&observed))return true;
  if(observed==1u)return false;
 }
}
inline bool finishLease(uint32_t &gate,uint64_t now,uint64_t &next) {
 __atomic_store_n(&next,now+QuietGapUs,__ATOMIC_RELEASE);
 uint32_t expected=2;
 const bool contended=!__atomic_compare_exchange_n(&gate,&expected,0u,false,__ATOMIC_RELEASE,__ATOMIC_RELAXED);
 if(contended){__atomic_store_n(&next,now+500000,__ATOMIC_RELEASE);__atomic_store_n(&gate,0u,__ATOMIC_RELEASE);}
 return contended;
}
class Lease {
 uint32_t &gate; bool held,closed=true;
public:
 explicit Lease(uint32_t&g):gate(g),held(false){
  uint32_t expected=0;
  held=__atomic_compare_exchange_n(&g,&expected,2u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
 }
 bool revoked()const{return held&&__atomic_load_n(&gate,__ATOMIC_ACQUIRE)!=2u;}
 ~Lease(){if(held&&closed)__atomic_store_n(&gate,0u,__ATOMIC_RELEASE);}
 explicit operator bool()const{return held;}
 bool finish(uint64_t now,uint64_t&next){
  if(!held||!closed)return revoked();
  const bool contended=finishLease(gate,now,next);held=false;return contended;
 }
 void retain(){closed=false;} // lost release / uncertain STOP: never time-reopen
 Lease(const Lease&)=delete;Lease&operator=(const Lease&)=delete;
};
// Lease-only extension of v1, using the previously rejected reserved field.
// Initial60 has no writer lease/generation yet. serial is the operation token;
// epoch + AUX + round + caller identity bind release to exactly that grant.
enum LocalOp:uint32_t { LocalAcquire=2,LocalCheck=3,LocalCleanup=4,LocalRelease=5,LocalPoison=6 };
inline bool localEnvelope(const Request&q) {
 return q.version==Version&&q.size==sizeof(q)&&q.aux<3&&q.reserved>=LocalAcquire&&q.reserved<=LocalPoison&&
  !q.lease&&!q.generation&&!q.sendType&&!q.replyType&&!q.sendAddress&&!q.replyAddress&&!q.flags&&
  !q.sendSubAddress&&!q.replySubAddress&&!q.sendBytes&&!q.replyBytes&&
  q.attempts<=Attempts&&q.windowUs<=WindowUs&&(q.serial||!q.round);
}
struct LocalToken {
 uint64_t serial=0,epoch=0;uint32_t aux=0,round=0;
 bool matches(const Request&q)const {
  return serial&&q.serial==serial&&q.epoch==epoch&&q.aux==aux&&q.round==round;
 }
};
inline bool applicationEngineFree(uint32_t arb,uint32_t control,uint32_t sw) {
 return arb!=UINT32_MAX&&control!=UINT32_MAX&&sw!=UINT32_MAX&&
  (control&1u)&&!(arb&0x0101000cu)&&!(sw&1u);
}
}
#endif
