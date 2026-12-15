#pragma once
#include <stdint.h>
// roadmap-4k160 834 / RDNA4FB 0.0.11 (A1b): which refresh rate macOS selected for the DP display, and what follows from it.
//
// RDNA4FB publishes two display modes (60 / 160 Hz) and only RECORDS macOS's selection; it never programs the link. The
// bring-up kext owns the link. It asks RDNA4FB (private kernel call below, read only) which rate is wanted and, when that
// differs from what the link is doing, runs the SAME engines the command-line tools run:
//     wanted 60, link live at 160 / 120          -> the return engine   (dp160Trial op 7)
//     wanted 160 or 120, link returned to 60     -> another round       (dp160TrialRate op 6 with that rate)
//     wanted 160, live at 120 (or the reverse)   -> the return first; the next look finds "returned 60" and starts the round
//                                                   (every change of the high rate goes through 60: 835, A3)
// The first 60 -> 160 transition of a boot is NOT started from here (it needs the DMUB firmware swap and its one-shot
// admission; the boot service does it as before). Pure rules; host-tested (tests/want_test.cpp).
#define N48_DP_WANT_FUNCTION "Navi48MainWantV1"
namespace n48dpwant {
struct Want {
 uint32_t version=1,size=sizeof(Want);
 uint32_t active=0;        // 1 = the two-mode list is published (otherwise nothing is ever reconciled)
 uint32_t milliHz=0;       // 60000, 120000, 144000 or 160000: the mode macOS selected last
 uint32_t changes=0;       // how many times the selection changed (a new number = a new request)
 uint32_t reserved=0;
 uint64_t changedAtNs=0;   // uptime of the last change
};
static_assert(sizeof(Want)==32,"private want ABI");
inline bool valid(const Want&w){
 return w.version==1&&w.size==sizeof(Want)&&!w.reserved&&w.active<=1&&(!w.active||w.milliHz==60000u||w.milliHz==120000u||w.milliHz==144000u||w.milliHz==160000u);
}
// What the link is doing, from the transition engine's own cached report.
enum class Link:uint32_t {Boot60=0,Live160=1,Returned60=2,Busy=3,Lost=4,Live120=5,Live144=6};   // 837: Live144
// operation: 0 none ran, 1 running, 2 finished. cachedOp / cachedRc / live: the finished operation's report. liveHz: the pair
// rate the engine recorded when it went live (160 or 120).
inline Link link_of(uint32_t operation,uint32_t cachedOp,uint32_t cachedRc,bool live,uint32_t liveHz=160u){
 if(operation==0)return Link::Boot60;
 if(operation==1)return Link::Busy;
 if(operation!=2)return Link::Lost;
 if(cachedOp==6&&cachedRc==0&&live)return liveHz==160u?Link::Live160:liveHz==120u?Link::Live120:liveHz==144u?Link::Live144:Link::Lost;
 if(cachedOp==7&&cachedRc==0)return Link::Returned60;
 return Link::Lost;   // a failed / refused / other operation: the state is not one this path may act on
}
enum class Act:uint32_t {None=0,Return60=1,Round160=2,Round120=3,Round144=4};
inline uint32_t round_hz(Act a){return a==Act::Round160?160u:a==Act::Round120?120u:a==Act::Round144?144u:0u;}
constexpr uint64_t SettleNs=1500000000ull;   // WindowServer finishes its own mode change before the engine pauses it
constexpr uint64_t RetryNs=1000000000ull;    // after "busy" / "not ready, nothing changed"
constexpr uint32_t MaxNotReady=30;           // then the request is dropped (a new selection starts over)
class Reconciler {
 uint32_t seen=0,notReady=0,runs=0;bool have=false,gaveUp=false,dead=false,redo=false;uint64_t nextAt=0;
public:
 // 10 Dec 2026 (hot-plug at a high rate): the monitor's cable was out and is back, so the live link is not trained any more. The same
 // return to 60 Hz trains it again, and the round to the wanted rate follows as after every return. One request; a refusal count starts over.
 void retrain(){if(dead)return;redo=true;notReady=0;gaveUp=false;nextAt=0;}
 bool retraining()const{return redo;}
 Act decide(const Want&w,Link link,uint64_t now){
  if(dead||!valid(w)||!w.active)return Act::None;
  if(!have||w.changes!=seen){have=true;seen=w.changes;notReady=0;gaveUp=false;nextAt=0;}
  Act a=Act::None;
  const bool live=link==Link::Live160||link==Link::Live120||link==Link::Live144;
  const uint32_t liveMilliHz=link==Link::Live160?160000u:link==Link::Live120?120000u:link==Link::Live144?144000u:0u;
  if(!live)redo=false;                                                   // nothing to train again: the link is at 60 Hz (or busy / lost)
  if(live&&(w.milliHz!=liveMilliHz||redo))a=Act::Return60;               // to 60, on the way to the other high rate, or to train the link again
  else if(link==Link::Returned60&&w.milliHz==160000u)a=Act::Round160;
  else if(link==Link::Returned60&&w.milliHz==120000u)a=Act::Round120;
  else if(link==Link::Returned60&&w.milliHz==144000u)a=Act::Round144;
  if(a==Act::None||gaveUp)return Act::None;
  if(now<w.changedAtNs||now-w.changedAtNs<SettleNs||now<nextAt)return Act::None;
  return a;
 }
 // rc of dp160Trial: 0 done | 2 busy | 4 not ready, nothing changed (both may be repeated) | 3 started and failed (the
 // transitions of this boot have ended) | 1, 5, anything else: refused, this request is dropped.
 void result(Act a,uint32_t rc,uint64_t now){
  if(a==Act::None)return;
  ++runs;
  if(rc==0){notReady=0;return;}
  if(rc==2||rc==4){if(++notReady>=MaxNotReady){gaveUp=true;redo=false;}else nextAt=now>UINT64_MAX-RetryNs?UINT64_MAX:now+RetryNs;return;}
  if(rc==3){dead=true;redo=false;return;}
  gaveUp=true;redo=false;
 }
 bool ended()const{return dead;}
 bool dropped()const{return gaveUp;}
 uint32_t attempts()const{return runs;}
 uint32_t refusals()const{return notReady;}
 // True iff the rate reconciler still has a pending transition, settle wait, or retry backoff
 // (excluding steady-state match, ended, dropped, or cable-disconnected wait).
 bool pending(const Want&w,Link link)const{
  if(dead||gaveUp||!valid(w)||!w.active)return false;
  if(link==Link::Busy)return true;
  const bool live=link==Link::Live160||link==Link::Live120||link==Link::Live144;
  const uint32_t liveMilliHz=link==Link::Live160?160000u:link==Link::Live120?120000u:link==Link::Live144?144000u:0u;
  if(live&&(w.milliHz!=liveMilliHz||redo))return true;
  if(link==Link::Returned60&&(w.milliHz==160000u||w.milliHz==120000u||w.milliHz==144000u))return true;
  return false;
 }
};
// Event-driven re-arm scheduler for dpWantTick:
// Returns 0 when neither the boot/runtime rate scheduler nor HDR/vivid has pending timed work,
// stopping background timer wakeups completely until an explicit dpWantKick() event arrives.
constexpr uint32_t tick_rearm_delay_ms(bool closing,bool s3Hold,
                                       bool earlyQueryRetry,bool bootRatePending,
                                       bool ratePending,bool noSinkWait,
                                       uint32_t hdrDelayMs){
 if(closing||s3Hold)return 0u;
 uint32_t rateMs=0u;
 if(bootRatePending||(ratePending&&!noSinkWait))rateMs=500u;
 else if(earlyQueryRetry)rateMs=1000u;
 if(rateMs&&hdrDelayMs)return rateMs<hdrDelayMs?rateMs:hdrDelayMs;
 return rateMs?rateMs:hdrDelayMs;
}
}
