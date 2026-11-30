// Pure owner-phase policy, used by both kexts and mock tests.
#ifndef RDNA4FB_I2COWNER_HPP
#define RDNA4FB_I2COWNER_HPP
#include "i2caux.hpp"
#include "../../kernel/navi48-bringup/src/Navi48AuxOwner.h"
namespace I2cOwner {
using namespace n48auxowner;
inline I2cAux::Request request(const Request&q,uint8_t *reply) {
 return {q.sendType,q.replyType,q.sendAddress,q.replyAddress,q.flags,
  static_cast<uint8_t>(q.sendSubAddress),static_cast<uint8_t>(q.replySubAddress),
  q.data,reply,q.sendBytes,q.replyBytes,0};
}
inline bool valid(const Request&q) {
 uint8_t scratch[MaxBytes];const auto r=request(q,scratch);
 return envelope(q)&&I2cAux::validate(r)==I2cAux::Result::Ok&&
  !(q.sendType&&q.replyType&&!I2cAux::combined(r)); // no sleep / open lease between calls
}
inline Status status(I2cAux::Result r) {
 switch(r){case I2cAux::Result::Ok:return Ok;case I2cAux::Result::Argument:return Argument;
 case I2cAux::Result::Unsupported:return Unsupported;case I2cAux::Result::NoDevice:return NoDevice;
 case I2cAux::Result::Timeout:return Timeout;case I2cAux::Result::Aborted:return NotReady;
 case I2cAux::Result::Io:return Io;}return Io;
}
// Execution uses exactly the existing I2C framing, DDC length parsing and DEFER
// policy. Budgets carry across the stopped send/reply phases, including STOP.
// Reserve the last attempt for cleanup; STOP may consume up to seven of the
// remaining shared attempts, using the existing 500 us DEFER spacing.
struct Phase {
 const I2cAux::Environment &env;const Request&q;
 uint64_t start;uint32_t left;bool open=false,expired=false;uint32_t stopAttempts=0;
 static int transfer(void*p,uint8_t action,uint32_t address,const uint8_t*data,
                     uint8_t length,uint8_t*reply,uint8_t cap,uint8_t*actual) {
  auto&s=*static_cast<Phase*>(p);*actual=0;
  const bool stop=!(action&0x40)&&length==0;
  if(stop){
   if(!s.open)return 0; // no wire attempt was admitted
   if(s.stopAttempts==7||!s.left)return -1;
   ++s.stopAttempts;--s.left;
  }
  else {
   if(s.left<=1||s.env.nowUs(s.env.io.context)-s.start>=s.q.windowUs){s.expired=true;return -1;}
   --s.left;s.open=true;
  }
  const int rc=s.env.io.transfer(s.env.io.context,action,address,data,length,reply,cap,actual);
  if(stop&&rc==0&&!*actual)s.open=false;
  return rc;
 }
 static void delay(void*p,unsigned us){auto&s=*static_cast<Phase*>(p);if(s.env.io.delay)s.env.io.delay(s.env.io.context,us);}
 static uint64_t now(void*p){auto&s=*static_cast<Phase*>(p);return s.env.nowUs(s.env.io.context);}
 static bool between(void*,uint64_t){return false;} // forbidden by valid()
};
inline bool execute(const I2cAux::Environment&env,const Request&q,Reply&out) {
 out={};if(!valid(q)){out.status=Argument;return true;}
 Phase p{env,q,env.nowUs(env.io.context),q.attempts};
 I2cAux::Environment e{{&p,Phase::transfer,Phase::delay},Phase::now,Phase::between};
 I2cAux::Counts counts;out.status=status(I2cAux::execute(e,request(q,out.data),counts));
 if(p.expired)out.status=Timeout;
 out.sent=counts.sent;out.received=counts.received;out.attempts=p.left;
 const uint64_t used=env.nowUs(env.io.context)-p.start;
 out.windowUs=used<q.windowUs?q.windowUs-static_cast<uint32_t>(used):0;
 return !p.open;
}
struct Client {
 void *context;
 Status (*call)(void *,const Request &,Reply &);
 bool (*between)(void *,uint64_t);
};
// Kernel adapter supplies identity, lock handoff, transport call and the power
// epoch check. This pure code is also exercised against every traced ASUS call.
inline Status route(const Client&client,Request q,const I2cAux::Request&r,I2cAux::Counts&counts) {
 counts={};const auto checked=I2cAux::validate(r);
 if(checked!=I2cAux::Result::Ok)return status(checked);
 q.sendType=r.sendType;q.replyType=r.replyType;q.sendAddress=r.sendAddress;q.replyAddress=r.replyAddress;
 q.flags=r.flags;q.sendSubAddress=r.sendSubAddress;q.replySubAddress=r.replySubAddress;
 q.sendBytes=r.sendBytes;q.replyBytes=r.replyBytes;
 for(unsigned i=0;i<r.sendBytes;++i)q.data[i]=r.send[i];
 const bool split=r.sendType&&r.replyType&&!I2cAux::combined(r);
 if(split){q.replyType=0;q.replyBytes=0;}
 for(unsigned phase=0;phase<(split?2u:1u);++phase) {
  Reply o{};const Status rc=client.call(client.context,q,o);
  if(rc!=Ok)return rc;
  if(!replyValid(o)||o.sent>q.sendBytes||o.received>q.replyBytes||o.attempts>q.attempts||o.windowUs>q.windowUs)return Io;
  counts.sent+=o.sent;counts.received=o.received;
  for(unsigned i=0;i<o.received;++i)r.reply[i]=o.data[i];
  if(o.status!=Ok)return static_cast<Status>(o.status);
  if(split&&phase==0){
   if(!o.serial)return Io;
   q.round=o.round;q.serial=o.serial;q.attempts=o.attempts;q.windowUs=o.windowUs;
   q.sendType=0;q.sendBytes=0;q.replyType=r.replyType;q.replyBytes=r.replyBytes;
   uint64_t delay=r.delayUs;
   if(r.sendAddress==0x6e&&r.replyAddress==0x6f&&delay<40000)delay=40000;
   if(!client.between(client.context,delay))return NotReady;
  }
 }
 return Ok;
}

}
#endif
