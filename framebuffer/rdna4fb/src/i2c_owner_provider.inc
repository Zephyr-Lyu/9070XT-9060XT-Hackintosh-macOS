// Called with dpProtocolLock held, except the explicit sibling call / sleep.
#include "i2cowner.hpp"
namespace {
IOReturn ownerResult(uint32_t s) {
 switch(s){case n48auxowner::Ok:return kIOReturnSuccess;case n48auxowner::Busy:return kIOReturnBusy;
 case n48auxowner::NotReady:return kIOReturnNotReady;case n48auxowner::Argument:return kIOReturnBadArgument;
 case n48auxowner::Unsupported:return kIOReturnUnsupportedMode;case n48auxowner::NoDevice:return kIOReturnNoDevice;
 case n48auxowner::Timeout:return kIOReturnTimeout;default:return kIOReturnIOError;}
}
}
IOReturn RDNA4FB::i2cOwnerCheck(void*p1,void*p2,void*p3) {
 if(!dpProtocolLock||!p1||!p2||!p3)return kIOReturnBadArgument;
 DpProviderLock held(dpProtocolLock);
 const auto&q=*static_cast<const n48auxowner::Request*>(p2);
 auto&o=*static_cast<n48auxowner::Reply*>(p3);o={};
 if(q.reserved>=n48auxowner::LocalAcquire){
  if(p1!=i2cLocalSibling||!n48auxowner::localEnvelope(q))return kIOReturnNotPermitted;
  o.status=i2cBusy&&i2cLocalReady(q.epoch)&&q.aux==sinkAuxInst?n48auxowner::Ok:n48auxowner::NotReady;
  return kIOReturnSuccess;
 }
 if(p1!=dpSibling||!n48auxowner::envelope(q,true))return kIOReturnNotPermitted;
 if(!i2cEnabled||!i2cOwnerEnabled||!i2cBusy||!dpWriters.healthy()||
    dpMode.phase()!=n48dpmode2::Live160||q.lease!=dpOwner.lease||q.generation!=dpOwner.generation||
    !sinkAuxValid||q.aux!=sinkAuxInst)o.status=n48auxowner::Busy;
 else if(q.epoch!=i2cPowerEpoch||i2cPowerChanging||!displayPowerOn)o.status=n48auxowner::NotReady;
 else if(!n48auxowner::demandAllows(q.reserved==1,__atomic_load_n(&dpModesState,__ATOMIC_ACQUIRE)>=2u,
         rdna4modes::mode_milli_hz(rdna4modes::rate_id(__atomic_load_n(&dpWantedMode,__ATOMIC_ACQUIRE)))))
  o.status=n48auxowner::Busy; // mode selection has priority over new DDC phases
 else o.status=n48auxowner::Ok;
 return kIOReturnSuccess;
}
IOReturn RDNA4FB::i2cOwnerRequest(const I2cAux::Request&r,I2cAux::Counts&counts) {
 counts={};
 if(!i2cOwnerEnabled||!dpSibling||i2cBusy||!dpWriters.healthy()||dpMode.phase()!=n48dpmode2::Live160)
  return kIOReturnBusy;
 if(i2cPowerChanging||!displayPowerOn)return kIOReturnNotReady;
 if(!n48auxowner::demandAllows(false,__atomic_load_n(&dpModesState,__ATOMIC_ACQUIRE)>=2u,
    rdna4modes::mode_milli_hz(rdna4modes::rate_id(__atomic_load_n(&dpWantedMode,__ATOMIC_ACQUIRE)))))return kIOReturnBusy;
 i2cBusy=true;
 n48auxowner::Request q{};
 q.lease=dpOwner.lease;q.generation=dpOwner.generation;q.aux=sinkAuxInst;q.epoch=i2cPowerEpoch;
 struct Context {RDNA4FB*fb;uint64_t epoch;} context{this,i2cPowerEpoch};
 I2cOwner::Client client{&context,
  [](void*p,const n48auxowner::Request&request,n48auxowner::Reply&o)->n48auxowner::Status {
   auto&c=*static_cast<Context*>(p);auto*fb=c.fb;
   // Bringup calls back into CHECK and the writer provider. Never enter the
   // sibling under dpProtocolLock; i2cBusy protects buffers and epochs.
   IOLockUnlock(fb->dpProtocolLock);
   const auto rc=fb->dpSibling->callPlatformFunction(N48_AUX_OWNER_FUNCTION,false,fb,
     const_cast<n48auxowner::Request*>(&request),&o,nullptr);
   IOLockLock(fb->dpProtocolLock);
   if(rc==kIOReturnSuccess&&n48auxowner::replyValid(o)&&
      (c.epoch!=fb->i2cPowerEpoch||fb->i2cPowerChanging||!fb->displayPowerOn))o.status=n48auxowner::NotReady;
   // 908 inherits IOService's unsupported dispatch. Never fall back to MMIO.
   return rc==kIOReturnSuccess?n48auxowner::Ok:n48auxowner::Busy;
  },
  [](void*p,uint64_t delay)->bool {
   auto&c=*static_cast<Context*>(p);auto*fb=c.fb;
   IOLockUnlock(fb->dpProtocolLock);
   if(delay)IOSleep(static_cast<unsigned>((delay+999)/1000));
   IOLockLock(fb->dpProtocolLock);
   return c.epoch==fb->i2cPowerEpoch&&!fb->i2cPowerChanging&&fb->displayPowerOn&&
    fb->dpWriters.healthy()&&fb->dpMode.phase()==n48dpmode2::Live160;
  }};
 const IOReturn result=ownerResult(I2cOwner::route(client,q,r,counts));
 i2cBusy=false;return result;
}
