// IOFramebuffer I2C request policy and sequencing, shared with host tests.
// No kernel dependencies. The transport/retry/MOT implementation is EdidAux.
#ifndef RDNA4FB_I2CAUX_HPP
#define RDNA4FB_I2CAUX_HPP
#include "edidaux.hpp"

namespace I2cAux {
enum Type : uint32_t { None=0, Simple=1, DdcReply=2, Combined=3 };
constexpr uint32_t SubAddress = 2;
constexpr uint32_t MaxBytes = 256;
constexpr uint64_t MaxDelayUs = 100000;
constexpr uint64_t TransferWindowUs = 100000;
enum class Result { Ok, Argument, Unsupported, NoDevice, Timeout, Io, Aborted };
struct Request {
    uint32_t sendType, replyType, sendAddress, replyAddress, flags;
    uint8_t sendSubAddress, replySubAddress;
    const uint8_t *send;
    uint8_t *reply;
    uint32_t sendBytes, replyBytes;
    uint64_t delayUs;
    bool reservedZero=true;
};
struct Counts { uint32_t sent=0, received=0; };
struct Environment {
    EdidAux::Transport io;
    uint64_t (*nowUs)(void *);
    // Called ONLY after STOP, with no MOT chain alive. Kernel adapter drops
    // its protocol lock, sleeps, reacquires and checks power/ownership epoch.
    bool (*between)(void *, uint64_t);
};
inline bool combined(const Request &r) {
    return r.sendType==Combined || r.replyType==Combined;
}
inline Result validate(const Request &r) {
    if(r.flags & ~SubAddress) return Result::Unsupported;
    if((r.sendType!=None && r.sendType!=Simple && r.sendType!=Combined) ||
       r.replyType>Combined) return Result::Unsupported;
    if(r.sendBytes>MaxBytes || r.replyBytes>MaxBytes || r.delayUs>MaxDelayUs)
        return Result::Argument;
    if((r.sendType==None && r.sendBytes) || (r.replyType==None && r.replyBytes) ||
       (r.sendBytes && !r.send) || (r.replyBytes && !r.reply)) return Result::Argument;
    if(!r.reservedZero || reinterpret_cast<uintptr_t>(r.send)>UINTPTR_MAX-r.sendBytes ||
       reinterpret_cast<uintptr_t>(r.reply)>UINTPTR_MAX-r.replyBytes) return Result::Argument;
    // IOI2C uses eight-bit wire addresses (including R/W), AUX uses seven.
    if(r.sendType!=None && (r.sendAddress<2 || r.sendAddress>0xfe || (r.sendAddress&1)))
        return Result::Argument;
    if(r.replyType!=None && (r.replyAddress<3 || r.replyAddress>0xff || !(r.replyAddress&1)))
        return Result::Argument;
    if(r.replyType!=None && !r.replyBytes) return Result::Argument;
    if(r.replyType==DdcReply && (r.replyBytes<3 || r.flags || r.sendType==Combined))
        return Result::Unsupported;
    // Combined is a repeated START pair, or a subaddress write/read. No
    // STOP or millisecond processing delay may be inserted into that chain.
    if(combined(r) && (r.delayUs || r.replyType==None ||
       (r.sendType==None && !(r.flags&SubAddress)))) return Result::Unsupported;
    return Result::Ok;
}

struct Runner {
    const Environment &env;
    uint64_t started;
    uint64_t paused=0;
    bool timedOut=false;
    int lastCode=0;
    static int transfer(void *p,uint8_t action,uint32_t address,const uint8_t *data,
                        uint8_t length,uint8_t *reply,uint8_t capacity,uint8_t *actual) {
        auto &s=*static_cast<Runner *>(p);
        *actual=0;
        // Cleanup (zero-length STOP) still reaches the hardware after expiry.
        if(length && s.env.nowUs(s.env.io.context)-s.started-s.paused>=TransferWindowUs) {
            s.timedOut=true;return -1;
        }
        s.lastCode=s.env.io.transfer(s.env.io.context,action,address,data,length,reply,capacity,actual);
        return s.lastCode;
    }
    static void delay(void *p,unsigned us) {
        auto &s=*static_cast<Runner *>(p);
        if(s.env.io.delay) s.env.io.delay(s.env.io.context,us);
    }
    Result result(EdidAux::Status s) const {
        if(timedOut || s==EdidAux::Status::Budget || s==EdidAux::Status::DeferLimit)
            return Result::Timeout;
        if(s==EdidAux::Status::Ok) return Result::Ok;
        if(s==EdidAux::Status::Transport && (lastCode==1 || lastCode==4)) return Result::NoDevice;
        return Result::Io;
    }
};

inline Result execute(const Environment &env,const Request &r,Counts &counts) {
    counts={};
    Result checked=validate(r);
    if(checked!=Result::Ok) return checked;
    if(!env.io.transfer || !env.nowUs || !env.between) return Result::Argument;
    Runner runner{env,env.nowUs(env.io.context)};
    EdidAux::Transport io{&runner,Runner::transfer,Runner::delay};
    EdidAux::Session session{io};
    session.remaining=32; // Shared across both phases, including short ACKs.
    auto write = [&](uint32_t addr,const uint8_t *data,uint32_t size,uint32_t &done) {
        size_t position=done;
        const auto s=session.writeBytes(addr,data,size,position);
        done=static_cast<uint32_t>(position);
        return s;
    };
    auto read = [&](uint32_t target) {
        size_t position=counts.received;
        const auto s=session.readBytes(r.replyAddress>>1,r.reply,target,position);
        counts.received=static_cast<uint32_t>(position);
        return s;
    };
    EdidAux::Status status=EdidAux::Status::Ok;
    if(r.sendType!=None) {
        if(r.flags&SubAddress) {
            uint32_t ignored=0;
            status=write(r.sendAddress>>1,&r.sendSubAddress,1,ignored);
        }
        if(status==EdidAux::Status::Ok) status=write(r.sendAddress>>1,r.send,r.sendBytes,counts.sent);
    }
    // Capture the failure before cleanup changes the last AUX reply code.
    Result result=runner.result(status);
    if(result==Result::Ok && r.sendType!=None && !combined(r)) {
        if(!session.stop()) result=Result::Io;
        session.attempted=false;
        if(result==Result::Ok && r.replyType!=None) {
            uint64_t delay=r.delayUs;
            // VCP Get needs sink processing time after STOP. Clients that
            // split send/read into separate requests must supply their delay.
            if(r.sendAddress==0x6e && r.replyAddress==0x6f && delay<40000) delay=40000;
            const uint64_t before=env.nowUs(env.io.context);
            if(!env.between(env.io.context,delay)) result=Result::Aborted;
            runner.paused+=env.nowUs(env.io.context)-before;
        }
    }
    if(result==Result::Ok && r.replyType!=None) {
        if(r.flags&SubAddress) {
            uint32_t ignored=0;
            status=write(r.replyAddress>>1,&r.replySubAddress,1,ignored);
        }
        if(status==EdidAux::Status::Ok) {
            if(r.replyType==DdcReply) {
                status=read(2);
                if(status==EdidAux::Status::Ok) {
                    const uint32_t total=(r.reply[1]&0x7fu)+3u;
                    if(total>r.replyBytes) status=EdidAux::Status::ReplyShape;
                    else status=read(total);
                }
            } else status=read(r.replyBytes);
        }
        result=runner.result(status);
    }
    if(!session.stop() && result==Result::Ok) result=Result::Io;
    return result;
}
} // namespace I2cAux
#endif
