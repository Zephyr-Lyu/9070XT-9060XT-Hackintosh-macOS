#pragma once
#include "dcn41_dmub.h"
#include "navi48_dmub_mode.h"
namespace n48dpringreturn {
constexpr uint32_t RingMagic=0x42554d44u; // dcn41_dmub.c attach/ready marker
// roadmap-4k160 831 (measured on 830, d1b6-065140, DAL firmware, 8192-byte inbox): this driver's ring code does not wrap yet, so
// every 60 <-> 160 transition consumes inbox room for the rest of the boot. One forward transition = 14 commands = 896 bytes
// (0x40 -> 0x3c0 -> 0x740 -> 0xac0 -> 0xe40 -> 0x11c0), one return = 896 bytes. A transition may START only when its whole
// command sequence plus a margin still fits before the end of the ring; otherwise it is refused BEFORE anything is changed
// (830 had no such check: the old continuation rule wanted 4096 free bytes and would have stopped the third return of a boot
// after its Pause step, with the desktop frozen).
constexpr uint32_t kForwardBytes=896u,kReturnBytes=896u,kRoomMargin=512u;
constexpr bool room_for(uint32_t capacity,uint32_t wptr,uint32_t bytes){
 return capacity&&wptr<capacity&&!(wptr&63u)&&capacity-wptr>bytes+kRoomMargin;
}
constexpr bool room_for_return(uint32_t capacity,uint32_t wptr){return room_for(capacity,wptr,kReturnBytes);}
constexpr bool room_for_forward(uint32_t capacity,uint32_t wptr){return room_for(capacity,wptr,kForwardBytes);}
// roadmap-4k160 832: the DAL firmware is the Linux firmware and speaks the Linux ring protocol (dmub_rb): the write pointer
// wraps to 0 at capacity and the firmware's read pointer follows it. This driver submits ONE command, waits until RPTR == WPTR,
// then submits the next, so the ring never holds more than one entry. With that, 831's room rules apply only to the pre-OS
// firmware (whose GOP convention keeps variables beside the ring and was never proven to wrap).
constexpr bool wraps(uint32_t mode){return mode==n48dmubmode::Dal;}
constexpr uint32_t kNoPointer=0xffffffffu;
// The only write pointer a command at `wptr` may produce; kNoPointer when the pointer is not sane or the ring may not wrap there.
constexpr uint32_t next_wptr(uint32_t mode,uint32_t capacity,uint32_t wptr){
 return (!capacity||(capacity&63u)||wptr>=capacity||(wptr&63u))?kNoPointer:
        wptr+64u<capacity?wptr+64u:(wraps(mode)&&wptr+64u==capacity?0u:kNoPointer);
}
constexpr bool mode_room_for_return(uint32_t mode,uint32_t capacity,uint32_t wptr){
 return wraps(mode)?next_wptr(mode,capacity,wptr)!=kNoPointer:room_for_return(capacity,wptr);
}
constexpr bool mode_room_for_forward(uint32_t mode,uint32_t capacity,uint32_t wptr){
 return wraps(mode)?next_wptr(mode,capacity,wptr)!=kNoPointer:room_for_forward(capacity,wptr);
}
static_assert(next_wptr(n48dmubmode::Dal,8192,0)==64&&next_wptr(n48dmubmode::Dal,8192,8064)==8128&&next_wptr(n48dmubmode::Dal,8192,8128)==0&&
              next_wptr(n48dmubmode::PreOs,8192,8128)==kNoPointer&&next_wptr(n48dmubmode::PreOs,8192,8064)==8128&&
              next_wptr(n48dmubmode::Dal,8192,8192)==kNoPointer&&next_wptr(n48dmubmode::Dal,8192,65)==kNoPointer&&next_wptr(n48dmubmode::Dal,0,0)==kNoPointer,"ring pointer");
static_assert(mode_room_for_forward(n48dmubmode::Dal,8192,7232)&&mode_room_for_return(n48dmubmode::Dal,8192,8128)&&!mode_room_for_forward(n48dmubmode::PreOs,8192,7232),"wrap removes the room rule");
static_assert(room_for_return(8192,960)&&room_for_return(8192,2752)&&room_for_return(8192,4544)&&room_for_return(8192,6336)&&!room_for_return(8192,7232),"returns per boot");
static_assert(room_for_forward(8192,64)&&room_for_forward(8192,1856)&&room_for_forward(8192,3648)&&room_for_forward(8192,5440)&&!room_for_forward(8192,7232),"rounds per boot");
// A new bounded transaction inherits the exact consumed cursor. It never
// resets RPTR/WPTR or pretends an old, expired transport became healthy again.
// roadmap-4k160 D4 (0.0.780): the firmware rule is per DMUB mode (navi48_dmub_mode.h); PreOs is the old rule.
inline bool continuation(const dcn41_dmub_state&old,const dcn41_dmub_state&live,const dcn41_dmub_ring&ring,
                         uint32_t mode=n48dmubmode::PreOs){
 if(!n48dmubmode::firmware(mode,live)||!live.enabled||live.soft_reset||
    !ring.dev||ring.magic!=RingMagic||ring.wptr!=ring.rptr||ring.submitted!=ring.reported||
    (ring.wptr&63)||ring.capacity<128||ring.capacity>65536||ring.wptr>=ring.capacity||
    !(mode==n48dmubmode::Dal?mode_room_for_return(mode,ring.capacity,ring.wptr):ring.capacity-ring.wptr>64u*64u)||live.inbox1_wptr!=ring.wptr||live.inbox1_rptr!=ring.rptr||
    live.inbox1_size!=ring.capacity||live.ring_addr!=ring.ring_addr)return false;
 return live.ring_addr==old.ring_addr&&live.ring_map==old.ring_map&&
  live.cntl==old.cntl&&live.cntl2==old.cntl2&&live.sec_cntl==old.sec_cntl&&
  live.scratch0==old.scratch0&&live.scratch14==old.scratch14&&live.scratch15==old.scratch15&&
  live.fault_addr==old.fault_addr&&live.inbox1_base==old.inbox1_base&&live.inbox1_size==old.inbox1_size&&
  live.region4_offset==old.region4_offset&&live.region4_offset_high==old.region4_offset_high&&
  live.region4_top==old.region4_top&&live.fb_base_mc==old.fb_base_mc&&
  live.fb_location_base==old.fb_location_base&&live.fb_location_top==old.fb_location_top&&live.fb_offset==old.fb_offset;
}
}
