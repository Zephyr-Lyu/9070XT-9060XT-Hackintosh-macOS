#include "i2clocal.hpp"
bool RDNA4FB::i2cLocalReady(uint64_t epoch)const {
 const auto state=dpMode.phase();
 return i2cEnabled&&sinkAuxValid&&!dpWriters.held()&&!dpWriters.closing()&&
  (state==n48dpmode2::Initial60||state==n48dpmode2::Released60)&&
  epoch==i2cPowerEpoch&&!i2cPowerChanging&&displayPowerOn;
}
IOReturn RDNA4FB::i2cLocalRequest(const I2cAux::Request&r,I2cAux::Counts&counts) {
 using namespace n48auxowner;
 counts={};if(i2cBusy)return kIOReturnBusy;
 if(!i2cLocalReady(i2cPowerEpoch))return kIOReturnNotReady;
 // dpSibling is intentionally not bound until Begin. Discover the same PCI
 // sibling for Initial60 without changing the writer ownership handshake.
 unsigned found=0;
 if(auto*it=pciDevice->getClientIterator()){
  while(auto*obj=it->getNextObject()){
   auto*s=OSDynamicCast(IOService,obj);
   if(s&&s->metaCast("Navi48Bringup")&&!s->isInactive()){
    ++found;if(!i2cLocalSibling){i2cLocalSibling=s;s->retain();}
   }
  }
  it->release();
 }
 if(found!=1){
  if(i2cLocalSibling){i2cLocalSibling->release();i2cLocalSibling=nullptr;}
  // Absence is not proof of an old service: do not race an attaching sibling.
  return kIOReturnBusy;
 }
 i2cBusy=true;
 struct Context {RDNA4FB*fb;uint64_t epoch;bool serviceSeen=false;} context{this,i2cPowerEpoch};
 I2cLocal::Client local{&context,
  [](void*p,const Request&q,Reply&o)->Status {
   auto&c=*static_cast<Context*>(p);auto*fb=c.fb;
   IOLockUnlock(fb->dpProtocolLock);
   const auto rc=fb->i2cLocalSibling->callPlatformFunction(N48_AUX_OWNER_FUNCTION,false,fb,
    const_cast<Request*>(&q),&o,nullptr);
   IOLockLock(fb->dpProtocolLock);
   if(rc==kIOReturnUnsupported&&!c.serviceSeen)return Unsupported;
   if(rc==kIOReturnSuccess)c.serviceSeen=true;
   return rc==kIOReturnSuccess?Ok:NotReady;
  },
  [](void*p){auto&c=*static_cast<Context*>(p);return c.fb->i2cLocalReady(c.epoch);},
  {{&context,
   [](void*p,uint8_t action,uint32_t addr,const uint8_t*data,uint8_t len,uint8_t*reply,uint8_t cap,uint8_t*actual)->int {
    auto&c=*static_cast<Context*>(p);auto*fb=c.fb;
    n48fbw::Admission admission(fb->dpWriters);
    if(!admission||!fb->i2cLocalReady(c.epoch))return -3;
    return fb->auxTransaction(fb->sinkAuxInst,action,addr,data,len,reply,cap,actual,true);
   },[](void*,unsigned us){IODelay(us);}},
   [](void*)->uint64_t{return dpProviderNow()/1000;},
   [](void*p,uint64_t us){auto&c=*static_cast<Context*>(p);auto*fb=c.fb;
    IOLockUnlock(fb->dpProtocolLock);
    if(us)IOSleep(static_cast<unsigned>((us+999)/1000));
    IOLockLock(fb->dpProtocolLock);
    return fb->i2cLocalReady(c.epoch);
   }}};
 Request q{};q.lease=1;q.generation=1;q.aux=sinkAuxInst;q.epoch=i2cPowerEpoch;
 I2cOwner::Client client{&local,
  [](void*p,const Request&req,Reply&out){return I2cLocal::phase(*static_cast<I2cLocal::Client*>(p),req,out);},
  [](void*p,uint64_t us){const auto&e=static_cast<I2cLocal::Client*>(p)->env;return e.between(e.io.context,us);}};
 const auto status=I2cOwner::route(client,q,r,counts);
 i2cBusy=false;i2cLocalSibling->release();i2cLocalSibling=nullptr;
 if(status==Unsupported){
  if(!i2cLegacyLogged){i2cLegacyLogged=true;FBLOG("i2c owner: old sibling has no v1 service; local 0.0.22 route (no operation lease)");}
  return kIOReturnUnsupported;
 }
 return ownerResult(status);
}
