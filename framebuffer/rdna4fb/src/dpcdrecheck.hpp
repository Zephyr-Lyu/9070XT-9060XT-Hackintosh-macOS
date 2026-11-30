// Boot-only diagnostic evidence. Repeated reads never qualify a capability,
// even when every response agrees or consists entirely of zero/0xff bytes.
#ifndef RDNA4FB_DPCDRECHECK_HPP
#define RDNA4FB_DPCDRECHECK_HPP
#include "dpcdaux.hpp"

namespace DpcdRecheck {
constexpr unsigned ReadCount = 9;
struct Request { uint32_t address; uint8_t length; };
constexpr Request Requests[ReadCount] = {
    {0x060,16}, {0x066,1}, {0x090,1}, {0x090,16}, {0x090,1},
    {0x060,16}, {0x066,1}, {0x090,16}, {0x090,1}
};

struct Attempt {
    int32_t replyCode;
    uint8_t actual;
    uint8_t dataBytes;
    uint8_t data[16];
};
struct Read {
    uint32_t address;
    uint8_t requested;
    uint8_t attemptCount;
    DpcdAux::Status status;
    Attempt attempts[DpcdAux::Attempts];
};
enum class Identity { InvalidBase, Matched, ReadFailed, Changed };
inline const char *identityName(Identity value) {
    switch(value) {
        case Identity::InvalidBase: return "invalid-base";
        case Identity::Matched: return "matched";
        case Identity::ReadFailed: return "read-failed";
        case Identity::Changed: return "changed";
    }
    return "invalid-base";
}
struct Snapshot {
    uint8_t edidBase[128];
    uint8_t edidAfter[128];
    Identity identity;
    unsigned readCount;
    Read reads[ReadCount];
};
static_assert(sizeof(Snapshot)<=2048,"Keep the boot diagnostic stack bounded");

// Each unsuccessful read is retained. Native DEFER (2) without payload is the
// only retryable response. Actual may exceed requested in a malformed reply;
// preserve that count but never copy beyond the fixed reply buffer.
inline void traceRead(const EdidAux::Transport &io,const Request &request,Read &read) {
    read=Read{};
    read.address=request.address;
    read.requested=request.length;
    if(!request.length || request.length>16 || request.address>0xfffff ||
       uint32_t(request.length-1)>0xfffff-request.address) {
        read.status=DpcdAux::Status::Argument;
        return;
    }
    read.status=DpcdAux::Status::Transport;
    for(unsigned i=0;i<DpcdAux::Attempts;++i) {
        uint8_t reply[16]={},actual=0;
        const int code=io.transfer ?
            io.transfer(io.context,0x90,request.address,nullptr,request.length,
                        reply,request.length,&actual) : -1;
        auto &attempt=read.attempts[read.attemptCount++];
        attempt.replyCode=code;
        attempt.actual=actual;
        attempt.dataBytes=actual<request.length?actual:request.length;
        for(unsigned b=0;b<attempt.dataBytes;++b) attempt.data[b]=reply[b];
        if(code==0) {
            read.status=actual==request.length?DpcdAux::Status::Ok:DpcdAux::Status::ReplyShape;
            return;
        }
        if(code!=2) return;
        if(actual) { read.status=DpcdAux::Status::ReplyShape; return; }
        if(i+1<DpcdAux::Attempts && io.delay) io.delay(io.context,DpcdAux::RetryDelayUs);
    }
    read.status=DpcdAux::Status::DeferLimit;
}

// The sole sink writes are the existing EDID I2C offset/STOP transactions at
// the end. DPCD accesses use native READ only; no link/mode/clock programming.
// No EDID cache is modified. Output stays diagnostic even when identity changes.
inline bool collect(const EdidAux::Transport &io,const uint8_t *base,Snapshot &output) {
    uint8_t identity[128]={};
    if(base) for(unsigned i=0;i<128;++i) identity[i]=base[i];
    output=Snapshot{};
    if(!EdidAux::baseValid(identity)) return false;
    for(unsigned i=0;i<128;++i) output.edidBase[i]=identity[i];
    for(unsigned i=0;i<ReadCount;++i) {
        traceRead(io,Requests[i],output.reads[i]);
        ++output.readCount;
    }
    if(EdidAux::readBlock(io,0,output.edidAfter)!=EdidAux::Status::Ok ||
       !EdidAux::baseValid(output.edidAfter)) {
        output.identity=Identity::ReadFailed;
        return true;
    }
    output.identity=Identity::Matched;
    for(unsigned i=0;i<128;++i) if(output.edidAfter[i]!=identity[i]) {
        output.identity=Identity::Changed;
        break;
    }
    return true;
}
} // namespace DpcdRecheck
#endif
