#pragma once
#include "navi48_scanout_pure.h"
// A runtime transaction barrier, not a claim that paired presentation is ready.
// A draining reservation retains the table but still permits healthy single-
// pipe Present/Status/latch polling until the producer ACKs. Once held, those
// calls are blocked too. Neither state permits restore, unpin or teardown.
// Native teardown already leaks BOs when the restore verdict is false. Caller
// serializes this state with the scanout lock.
namespace n48dpscan {
enum Reason : uint32_t { None, OwnerRelease, BufferRelease, Watchdog, Shutdown, Transition, IrqStorm };
struct Hold { bool held=false, touched=false, faulted=false;uint32_t generation=0;Reason first=None;bool reserved=false,returned=false,aborted=false; };
inline bool reserve(Hold &h,uint32_t expected,uint32_t generation,bool acquired,
                    bool restoring,uint32_t width,uint32_t height) {
    if(h.returned||h.reserved||h.held||h.faulted||!expected||expected!=generation||!acquired||restoring||
       width!=3840||height!=2160)return false;
    h.reserved=true;h.touched=true;h.generation=generation;return true;
}
inline bool begin(Hold &h,uint32_t expected,uint32_t generation,bool acquired,
                  bool restoring,bool pending,uint32_t width,uint32_t height) {
    if(h.returned||h.held||h.faulted||!expected||expected!=generation||!acquired||restoring||pending||
       (h.reserved&&h.generation!=generation)||width!=3840||height!=2160)return false;
    h.reserved=false;h.held=true;h.generation=generation;return true;
}
inline bool mark_mutation(Hold &h,uint32_t generation) {
    if(!h.held||h.faulted||generation!=h.generation)return false;
    h.touched=true;return true;
}
inline void fault(Hold &h,Reason why) {
    if(!h.held&&!h.reserved&&!h.returned)return;
    if(!h.faulted)h.first=why;
    h.faulted=true;
}
inline bool cancel_unwritten(Hold &h,uint32_t generation) {
    if(!h.held||h.faulted||h.touched||generation!=h.generation)return false;
    h=Hold{};return true;
}
inline bool blocks(const Hold &h){return h.held||h.faulted;}
// Only the kernel cancellation adapter calls this after a fresh physical
// unchanged-60Hz proof. Keep teardown/pins protected and the attempt spent.
inline bool cancel_verified(Hold&h,uint32_t generation){
    if((!h.held&&!h.reserved)||h.returned||h.faulted||h.generation!=generation)return false;
    h.held=h.reserved=false;h.returned=h.aborted=true;return true;
}
inline bool return_single(Hold&h,uint32_t generation){
    if(!h.held||h.returned||!h.touched||h.faulted||h.reserved||h.generation!=generation)return false;
    h.held=false;h.returned=true;return true;
}
// roadmap-4k160 824 (D1): another forward round after a COMPLETED return. return_single kept the table and every pin, so the
// same generation takes the hold again. Never after a cancellation (aborted), a fault, or for another generation.
inline bool rehold_returned(Hold&h,uint32_t generation){
    if(!h.returned||h.aborted||h.held||h.reserved||h.faulted||!h.touched||h.generation!=generation)return false;
    h.returned=false;h.held=true;return true;
}
inline bool blocks_stop(const Hold &h){return h.returned||h.reserved||blocks(h);}
}
