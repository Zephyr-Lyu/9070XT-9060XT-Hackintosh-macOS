// Lease-only local phase adapter. Kernel glue supplies unlocked sibling calls
// and the framebuffer's application-only raw AUX primitive. Pure host seam.
#ifndef RDNA4FB_I2CLOCAL_HPP
#define RDNA4FB_I2CLOCAL_HPP
#include "i2cowner.hpp"
namespace I2cLocal {
using namespace n48auxowner;
struct Client {
 void *context;
 Status (*control)(void*,const Request&,Reply&);
 bool (*ready)(void*);
 I2cAux::Environment env;
};
inline Request controlRequest(const Request&q,uint32_t op) {
 Request c{};c.reserved=op;c.aux=q.aux;c.epoch=q.epoch;c.serial=q.serial;c.round=q.round;
 return c;
}
struct Phase {
 const Client&client;Request token;
 bool cancelled=false,busy=false,touched=false,unsafe=false;
 static int raw(void*p,uint8_t action,uint32_t addr,const uint8_t*data,uint8_t len,
                uint8_t*reply,uint8_t cap,uint8_t*actual) {
  auto&s=*static_cast<Phase*>(p);*actual=0;
  const bool cleanup=!len&&!(action&0x40);
  const auto q=controlRequest(s.token,cleanup?LocalCleanup:LocalCheck);Reply o{};
  if(s.client.control(s.client.context,q,o)!=Ok||!replyValid(o)||o.status!=Ok||
     !s.client.ready(s.client.context)) {s.cancelled=true;return -2;}
  const auto&e=s.client.env;
  const int rc=e.io.transfer(e.io.context,action,addr,data,len,reply,cap,actual);
  if(rc==-3)s.busy=true;else s.touched=true;
  if(rc==-4)s.unsafe=true;
  return rc;
 }
 static void delay(void*p,unsigned us){const auto&e=static_cast<Phase*>(p)->client.env;if(e.io.delay)e.io.delay(e.io.context,us);}
 static uint64_t now(void*p){const auto&e=static_cast<Phase*>(p)->client.env;return e.nowUs(e.io.context);}
};
inline Status phase(const Client&client,const Request&q,Reply&o) {
 o={};auto acquire=controlRequest(q,LocalAcquire);Reply grant{};
 const auto rc=client.control(client.context,acquire,grant);
 if(rc!=Ok)return rc; // only unsupported dispatch permits legacy fallback
 if(!replyValid(grant)||grant.status!=Ok||!grant.serial){
  o.status=replyValid(grant)&&grant.status!=Ok?grant.status:NotReady;return Ok;
 }
 Phase p{client,q};p.token.serial=grant.serial;p.token.round=grant.round;
 const I2cAux::Environment env{{&p,Phase::raw,Phase::delay},Phase::now,[](void*,uint64_t){return false;}};
 bool closed=true;
 if(client.ready(client.context))closed=I2cOwner::execute(env,q,o);
 else o.status=NotReady;
 // Refusal before the first actual primitive cannot have opened a chain.
 closed=(closed||!p.touched)&&!p.unsafe;
 auto release=controlRequest(p.token,closed?LocalRelease:LocalPoison);Reply done{};
 const auto released=client.control(client.context,release,done);
 o.serial=grant.serial;o.round=grant.round;
 if(p.busy)o.status=Busy;
 if(p.cancelled||!closed||released!=Ok||!replyValid(done)||done.status!=Ok)o.status=NotReady;
 return Ok;
}
}
#endif
