// Boot capability acquisition only. No native AUX writes or link programming.
// Native AUX reply/action values and receiver-capability addresses follow:
// Linux v6.16 include/drm/display/drm_dp.h and drm_dp_helper.c.
#ifndef RDNA4FB_DPCDAUX_HPP
#define RDNA4FB_DPCDAUX_HPP
#include "edidaux.hpp"

namespace DpcdAux {
constexpr unsigned Attempts = 7;
constexpr unsigned RetryDelayUs = 500;
constexpr uint32_t ReceiverAddress = 0x000;
constexpr uint32_t ExtendedReceiverAddress = 0x2200;
constexpr uint32_t DscAddress = 0x060;
constexpr uint32_t FecAddress = 0x090;
constexpr uint32_t DprxFeatureAddress = 0x2210;   // RDNA4FB 0.0.29: DPRX_FEATURE_ENUMERATION_LIST (bit 3 = VSC SDP for colorimetry)
constexpr uint32_t IdentityAddress = 0xffffffff; // EDID recheck, not a DPCD address.

enum class Status { Ok, Argument, Transport, ReplyShape, DeferLimit,
                    IdentityRead, IdentityChanged };

inline const char *statusName(Status value) {
    switch(value) {
        case Status::Ok: return "complete";
        case Status::Argument: return "invalid-argument";
        case Status::Transport: return "native-read-failed";
        case Status::ReplyShape: return "native-reply-size";
        case Status::DeferLimit: return "native-defer-limit";
        case Status::IdentityRead: return "edid-recheck-failed";
        case Status::IdentityChanged: return "edid-identity-changed";
    }
    return "unknown-failure";
}

// Native reads have no I2C MOT/STOP or accepted-byte-count semantics. Require
// the complete requested block in one ACK; partial data never reaches output.
inline Status readExact(const EdidAux::Transport &io, uint32_t address,
                        uint8_t *output, uint8_t length) {
    if(!io.transfer || !output || !length || length>16 || address>0xfffff ||
       uint32_t(length-1)>0xfffff-address) return Status::Argument;
    for(unsigned attempt=0;attempt<Attempts;++attempt) {
        uint8_t pending[16]={}, actual=0;
        const int reply=io.transfer(io.context,0x90,address,nullptr,length,
                                    pending,length,&actual);
        if(reply==0) {
            if(actual!=length) return Status::ReplyShape;
            for(unsigned i=0;i<length;++i) output[i]=pending[i];
            return Status::Ok;
        }
        if(reply!=2) return Status::Transport; // Includes illegal I2C DEFER8.
        if(actual) return Status::ReplyShape;
        if(attempt+1<Attempts && io.delay) io.delay(io.context,RetryDelayUs);
    }
    return Status::DeferLimit;
}

struct Snapshot {
    uint8_t edidBase[128];
    uint8_t receiver[16];
    uint8_t extendedReceiver[16];
    uint8_t dsc[16];
    uint8_t fec[1];
    uint8_t dprxFeatures;   // 0.0.29: valid when hasDprx
    bool hasDprx;
    bool hasExtended;
    bool complete;
};

// A complete transport snapshot is not an eligibility decision. All-zero or
// unsupported capabilities remain raw evidence for the offline parser.
// The only writes to a sink in this routine are the EDID offset/STOP messages
// inside readBlock; capability registers are accessed with native READ only.
inline Status collect(const EdidAux::Transport &io,const uint8_t *base,
                      Snapshot &output,uint32_t &failedAddress) {
    // Preserve a possibly aliased base before clearing an earlier snapshot.
    uint8_t identity[128]={};
    if(base) for(unsigned i=0;i<128;++i) identity[i]=base[i];
    output=Snapshot{};
    failedAddress=ReceiverAddress;
    if(!io.transfer || !EdidAux::baseValid(identity)) return Status::Argument;
    Snapshot pending{};
    for(unsigned i=0;i<128;++i) pending.edidBase[i]=identity[i];
    auto read = [&](uint32_t address,uint8_t *data,uint8_t size) {
        failedAddress=address;
        return readExact(io,address,data,size);
    };
    Status status=read(ReceiverAddress,pending.receiver,sizeof(pending.receiver));
    if(status!=Status::Ok) return status;
    pending.hasExtended=(pending.receiver[14]&0x80)!=0;
    if(pending.hasExtended) {
        status=read(ExtendedReceiverAddress,pending.extendedReceiver,sizeof(pending.extendedReceiver));
        if(status!=Status::Ok) return status;
    }
    status=read(DscAddress,pending.dsc,sizeof(pending.dsc));
    if(status!=Status::Ok) return status;
    status=read(FecAddress,pending.fec,sizeof(pending.fec));
    if(status!=Status::Ok) return status;
    // 0.0.29: optional (DP 1.4 sinks with the extended field only). A failed read is not a failed snapshot: the feature is then
    // simply not claimed (no VSC SDP is ever sent without it).
    if(pending.hasExtended) {
        uint8_t feature[1]={};
        if(readExact(io,DprxFeatureAddress,feature,1)==Status::Ok){pending.dprxFeatures=feature[0];pending.hasDprx=true;}
    }
    failedAddress=IdentityAddress;
    uint8_t after[128]={};
    if(EdidAux::readBlock(io,0,after)!=EdidAux::Status::Ok || !EdidAux::baseValid(after))
        return Status::IdentityRead;
    for(unsigned i=0;i<128;++i) if(after[i]!=identity[i]) return Status::IdentityChanged;
    pending.complete=true;
    output=pending;
    failedAddress=0;
    return Status::Ok;
}
} // namespace DpcdAux
#endif
