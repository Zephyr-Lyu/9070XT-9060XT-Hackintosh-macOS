#pragma once
#include <stdint.h>
#include "navi48_dispread.h"

// Experimental, not wired to a user-client selector or an active display path.
// SCDC offsets/bits: Linux include/drm/display/drm_scdc.h.
// Bus ownership and a blanked secondary link are mandatory for *every* call.
// guard() must include the same monitor generation, exclusive DDC ownership,
// and unchanged primary-display state. Callbacks must be bounded, not retry forever.
namespace n48scdc {
enum class State { Idle, Saved, Applied, Restored, Poisoned };
enum class Result { Ok, Refused, Io, RestoredAfterFailure, RestoreFailed };

// One explicitly scoped sink write: no arbitrary address, register or DDC line.
// The additional data byte is in fifo[2]; wdata remains the register offset.
inline uint32_t write_plan(uint32_t line, uint32_t offset, uint32_t value, n48dr_plan *p);
// 0.1.110: the same one write for the HDMI ROUTE's DDC line (3 = UNIPHY_D, 2 = UNIPHY_C on an RX 9060 XT). The plan holds no line (the transfer
// takes it), so this is the line-3 plan after the line check; every other caller keeps "line 3 only".
inline uint32_t write_plan_route(uint32_t line, uint32_t offset, uint32_t value, n48dr_plan *p) { return (line == 2u || line == 3u) ? write_plan(3u, offset, value, p) : N48DR_BAD_ARG; }
inline uint32_t write_plan(uint32_t line, uint32_t offset, uint32_t value, n48dr_plan *p) {
    if (!p) return N48DR_BAD_ARG;
    for (unsigned i=0;i<sizeof(*p);++i) reinterpret_cast<uint8_t *>(p)[i]=0;
    if (line!=3 || value>255 || (offset!=2 && offset!=0x20) || (offset==2 && value>1)) return N48DR_BAD_ARG;
    p->ntxn=1; p->offset=static_cast<uint8_t>(offset);
    p->t[0].addr8=0xa8; p->t[0].wlen=2; p->t[0].wdata=p->offset; p->t[0].stop=1;
    p->fifo_len=3; p->fifo[0]=0xa8; p->fifo[1]=p->offset; p->fifo[2]=static_cast<uint8_t>(value);
    p->read_index=3;
    return N48DR_OK;
}

// No transmitter programming here: this transaction covers monitor-side state.
// Integration MUST pair this with a separately verified source-side transaction.
template<class Bus> class Trial {
    Bus &b;
    State s=State::Idle;
    uint8_t old_source=0,old_config=0;
    bool dirty_source=false,dirty_config=false;
    bool read(uint8_t off,uint8_t &v) { return b.guard() && b.read(3,off,v); }
    bool write(uint8_t off,uint8_t v) { return b.guard() && b.write(3,off,v); }
    bool equals(uint8_t off,uint8_t expected) { uint8_t value=0;return read(off,value)&&value==expected; }
public:
    explicit Trial(Bus &bus):b(bus) {}
    Trial(const Trial &)=delete;
    Trial &operator=(const Trial &)=delete;
    State state() const { return s; }
    Result save() {
        if(s!=State::Idle || !b.guard())return Result::Refused;
        uint8_t version=0;
        if(!read(1,version)||version!=1||!read(2,old_source)||!read(0x20,old_config))return Result::Io;
        // Unknown future source versions are not overwritten by this v1 path.
        if(old_source>1)return Result::Refused;
        s=State::Saved;return Result::Ok;
    }
    Result restore() {
        if(s!=State::Saved && s!=State::Applied)return Result::Refused;
        if(!b.guard()){s=State::Poisoned;return Result::RestoreFailed;}
        bool ok=true;
        // A failed write may have reached the sink, so dirtiness precedes I/O.
        // Restore configuration first, then source version, while link is blanked.
        if(dirty_config){if(!write(0x20,old_config))ok=false; if(!equals(0x20,old_config))ok=false;}
        if(dirty_source){if(!write(2,old_source))ok=false; if(!equals(2,old_source))ok=false;}
        if(!b.guard())ok=false;
        s=ok?State::Restored:State::Poisoned;
        return ok?Result::Ok:Result::RestoreFailed;
    }
    Result apply_high_rate() {
        if(s!=State::Saved || !b.guard())return Result::Refused;
        // Detect drift since snapshot rather than clobbering another writer.
        if(!equals(2,old_source)||!equals(0x20,old_config))return Result::Refused;
        dirty_source=true;
        bool ok=write(2,1)&&equals(2,1);
        if(ok){dirty_config=true;const uint8_t desired=static_cast<uint8_t>((old_config&0xfc)|3);
            ok=write(0x20,desired)&&equals(0x20,desired);}
        if(!ok)return restore()==Result::Ok?Result::RestoredAfterFailure:Result::RestoreFailed;
        s=State::Applied;return Result::Ok;
    }
};
} // namespace n48scdc
