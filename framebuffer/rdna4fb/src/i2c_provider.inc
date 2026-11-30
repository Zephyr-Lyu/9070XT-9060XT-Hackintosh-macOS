// Included after dp_provider.inc: use the existing protocol lock and writer
// admission. No new nub class, user client, memory mapper or kernel import.
#include <IOKit/i2c/IOI2CInterface.h>
#include "i2caux.hpp"
#include "i2c_owner_provider.inc"
#include "i2c_local_provider.inc"

// Reviewer (0.0.22): overriding doI2CRequest removes ONE entry from the 0.0.21 undefined-symbol list
// (__ZN13IOFramebuffer12doI2CRequestEjP14IOI2CBusTimingP12IOI2CRequest, formerly in the vtable slot). A removed import cannot
// fail to bind, so no dummy reference keeps it; the list must otherwise be identical.

namespace {
class I2cPowerGuard {
    IOLock *lock;
    uint32_t &changing;
public:
    I2cPowerGuard(IOLock *p,uint32_t &active,uint64_t &epoch):lock(p),changing(active) {
        DpProviderLock held(lock);++changing;++epoch;
    }
    ~I2cPowerGuard() { DpProviderLock held(lock);--changing; }
};
IOReturn i2cResult(I2cAux::Result r) {
    switch(r) {
        case I2cAux::Result::Ok:return kIOReturnSuccess;
        case I2cAux::Result::Argument:return kIOReturnBadArgument;
        case I2cAux::Result::Unsupported:return kIOReturnUnsupportedMode;
        case I2cAux::Result::NoDevice:return kIOReturnNoDevice;
        case I2cAux::Result::Timeout:return kIOReturnTimeout;
        case I2cAux::Result::Aborted:return kIOReturnNotReady;
        case I2cAux::Result::Io:return kIOReturnIOError;
    }
    return kIOReturnIOError;
}
}

void RDNA4FB::configureI2C() {
    uint32_t off=0;
    (void)PE_parse_boot_argn("rdna4-noi2c",&off,sizeof(off));
    if(!off) {
        if(IORegistryEntry *options=IORegistryEntry::fromPath("/options",gIODTPlane)) {
            if(OSObject *value=options->copyProperty("rdna4-noi2c")) {
                const char *text=nullptr;unsigned length=0;
                if(OSData *data=OSDynamicCast(OSData,value)) {
                    text=static_cast<const char *>(data->getBytesNoCopy());length=data->getLength();
                } else if(OSString *string=OSDynamicCast(OSString,value)) {
                    text=string->getCStringNoCopy();length=string->getLength();
                }
                off=rdna4_label_hz(text,length);
                value->release();
            }
            options->release();
        }
    }
    i2cEnabled=off==0;
    uint32_t owner=1;
    (void)PE_parse_boot_argn("rdna4-i2c-owner",&owner,sizeof(owner));
    i2cOwnerEnabled=owner!=0;
    FBLOG("i2c owner: %s (latched rdna4-i2c-owner)",i2cOwnerEnabled?"enabled":"disabled");
    // Do not inherit an injected/stale bus list when disabled or unmapped.
    removeProperty(kIOFBI2CInterfaceInfoKey);
    FBLOG("i2c: %s (latched rdna4-noi2c)",i2cEnabled?"enabled":"disabled");
}

void RDNA4FB::publishI2C() {
    if(!i2cEnabled || !sinkAuxValid || !rmmio || !ipDiscovery.isValid()) return;
    OSArray *buses=OSArray::withCapacity(1);
    OSDictionary *bus=OSDictionary::withCapacity(4);
    if(buses && bus) {
        auto number=[&](const char *key,uint32_t value) {
            OSNumber *n=OSNumber::withNumber(value,32);
            if(!n) return false;
            bool ok=bus->setObject(key,n);n->release();return ok;
        };
        const uint32_t types=(1u<<kIOI2CNoTransactionType)|(1u<<kIOI2CSimpleTransactionType)|
            (1u<<kIOI2CDDCciReplyTransactionType)|(1u<<kIOI2CCombinedTransactionType);
        if(number(kIOI2CInterfaceIDKey,0) && number(kIOI2CBusTypeKey,kIOI2CBusTypeDisplayPort) &&
           number(kIOI2CTransactionTypesKey,types) && number(kIOI2CSupportedCommFlagsKey,I2cAux::SubAddress) &&
           buses->setObject(bus)) i2cPublished=setProperty(kIOFBI2CInterfaceInfoKey,buses);
    }
    if(bus) bus->release();
    if(buses) buses->release();
    FBLOG("i2c: bus 0 -> selected AUX%u %s",sinkAuxInst,i2cPublished?"published":"allocation failed");
}

IOReturn RDNA4FB::doI2CRequest(UInt32 bus,IOI2CBusTiming *timing,IOI2CRequest *request) {
    (void)timing; // GPIO bit timing does not program an I2C-over-AUX engine.
    if(!request) return kIOReturnBadArgument;
    // IOI2CInterfaceUserClient supplies kernel buffers, not raw task pointers.
    // Direct kernel callers have the same responsibility. Do not map them a
    // second time or copyin using the current task. See FB022_REPORT.md.
    uint64_t delayNs=0;
    absolutetime_to_nanoseconds(request->minReplyDelay,&delayNs);
    I2cAux::Request r{request->sendTransactionType,request->replyTransactionType,
        request->sendAddress,request->replyAddress,request->commFlags,
        request->sendSubAddress,request->replySubAddress,
        reinterpret_cast<const uint8_t *>(request->sendBuffer),
        reinterpret_cast<uint8_t *>(request->replyBuffer),
        request->sendBytes,request->replyBytes,delayNs/1000+(delayNs%1000!=0)};
    // Reviewer (0.0.22): the reserved fields arrive unchanged from user space (IOI2CInterfaceUserClient::extIO, macOS 26.7.2
    // disassembly) and nothing here reads them: a client that leaves them unset must not be refused.
    request->sendBytes=0;request->replyBytes=0;
    IOReturn result=i2cResult(I2cAux::validate(r));
    if(!i2cEnabled || !i2cPublished) result=kIOReturnUnsupported;
    else if(bus!=0) result=kIOReturnBadArgument;
    if(result==kIOReturnSuccess && dpProtocolLock) {
        DpProviderLock held(dpProtocolLock);
        if(dpWriters.held()) {
            I2cAux::Counts counts;
            result=i2cOwnerRequest(r,counts);
            request->sendBytes=counts.sent;request->replyBytes=counts.received;
        } else {
        I2cAux::Counts localCounts;
        result=i2cLocalRequest(r,localCounts);
        request->sendBytes=localCounts.sent;request->replyBytes=localCounts.received;
        if(result==kIOReturnUnsupported) {
        n48fbw::Admission admission(dpWriters);
        if(!admission || dpWriters.held() || dpWriters.closing() ||
           dpMode.phase()==n48dpmode2::Fault || i2cBusy) result=kIOReturnBusy;
        else if(i2cPowerChanging || !displayPowerOn) result=kIOReturnNotReady;
        else {
            i2cBusy=true;
            struct Context { RDNA4FB *fb; uint64_t epoch; bool busy=false; } context{this,i2cPowerEpoch};
            I2cAux::Environment env{{&context,
                [](void *p,uint8_t action,uint32_t address,const uint8_t *data,uint8_t length,
                   uint8_t *reply,uint8_t capacity,uint8_t *actual)->int {
                    auto *c=static_cast<Context *>(p);
                    const int rc=c->fb->auxTransaction(c->fb->sinkAuxInst,action,address,data,length,reply,capacity,actual,true);
                    if(rc==-3)c->busy=true;return rc;
                },[](void *,unsigned us){IODelay(us);}},
                [](void *)->uint64_t{return dpProviderNow()/1000;},
                [](void *p,uint64_t us)->bool {
                    auto *c=static_cast<Context *>(p);auto *fb=c->fb;
                    IOLockUnlock(fb->dpProtocolLock);
                    // Round up: honour the minimum, with bounded requested
                    // sleep. Scheduler latency is not a hard realtime bound.
                    if(us) IOSleep(static_cast<unsigned>((us+999)/1000));
                    IOLockLock(fb->dpProtocolLock);
                    return c->epoch==fb->i2cPowerEpoch && !fb->i2cPowerChanging && fb->displayPowerOn &&
                        !fb->dpWriters.held() && !fb->dpWriters.closing() && fb->dpMode.phase()!=n48dpmode2::Fault;
                }};
            I2cAux::Counts counts;
            result=i2cResult(I2cAux::execute(env,r,counts));
            if(context.busy)result=kIOReturnBusy;
            request->sendBytes=counts.sent;request->replyBytes=counts.received;
            i2cBusy=false;
        }
        }
        }
    } else if(result==kIOReturnSuccess) result=kIOReturnNotReady;
    request->result=result;
    // Synchronous execution even when a completion was supplied. Call exactly
    // once, after releasing both admission and the lock; reentry is allowed.
    if(request->completion) request->completion(request);
    return kIOReturnSuccess;
}
