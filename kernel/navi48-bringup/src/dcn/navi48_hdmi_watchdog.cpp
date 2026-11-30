#include "navi48_hdmi_watchdog.hpp"
#include <kern/clock.h>
#include <IOKit/IOLib.h>
namespace n48hdmiwd {
bool Watchdog::init(void *context,Recover recover) {
 if(timer_ || worker_ || !context || !recover)return false;
 context_=context;recover_=recover;
 timer_=thread_call_allocate(timer,this);
 worker_=thread_call_allocate(worker,this);
 if(!timer_ || !worker_){fini();return false;}
 return true;
}
bool Watchdog::arm(uint32_t ms) {
 if(!timer_ || !worker_ || ms<1 || ms>10000)return false;
 uint32_t idle=Idle;
 if(!__atomic_compare_exchange_n(&state_,&idle,Armed,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return false;
 __atomic_store_n(&abort_,0u,__ATOMIC_RELEASE);
 uint64_t deadline=0;clock_interval_to_deadline(ms,kMillisecondScale,&deadline);
 thread_call_enter_delayed(timer_,deadline);
 return true;
}
void Watchdog::timer(void *p,void*) {
 auto &w=*static_cast<Watchdog*>(p);uint32_t armed=Armed;
 if(!__atomic_compare_exchange_n(&w.state_,&armed,Expired,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return;
 __atomic_store_n(&w.abort_,1u,__ATOMIC_RELEASE);
 thread_call_enter(w.worker_);
}
void Watchdog::worker(void *p,void*) {
 auto &w=*static_cast<Watchdog*>(p);
 if(w.state()!=Expired)return;
 const bool verified=w.recover_(w.context_);
 __atomic_store_n(&w.state_,verified?Recovered:Failed,__ATOMIC_RELEASE);
}
void Watchdog::cancel() {
 uint32_t armed=Armed;
 if(__atomic_compare_exchange_n(&state_,&armed,Cancelled,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))
  thread_call_cancel(timer_);
}
bool Watchdog::drain() {
 cancel();
 if(timer_)thread_call_cancel_wait(timer_);
 // Expired recovery must run to completion; do not cancel it. A pending call
 // may not have started yet. enter is coalesced for this one-shot worker.
 if(state()==Expired){
  // thread_call_enter followed by cancel_wait would cancel needed recovery.
  // Wait via the worker completion state; recover callback has its own deadline.
  for(unsigned waited=0;state()==Expired && waited<10000;++waited) IOSleep(1);
  if(state()==Expired)return false;
 }
 if(worker_)thread_call_cancel_wait(worker_);
 return true;
}
bool Watchdog::recover_and_drain() {
 if(!timer_ || !worker_)return false;
 // Share the exact expiration CAS with the timer: racing shutdown/expiration
 // must schedule one recovery, and cancel() must not suppress that recovery.
 timer(this,nullptr);
 if(!drain())return false;
 return state()==Recovered;
}
bool Watchdog::fini() {
 if(!drain())return false;
 if(timer_){thread_call_free(timer_);timer_=nullptr;}
 if(worker_){thread_call_free(worker_);worker_=nullptr;}
 context_=nullptr;recover_=nullptr;
 // A fresh lifecycle may be initialized after both callbacks are drained.
 __atomic_store_n(&state_,Idle,__ATOMIC_RELEASE);
 return true;
}
}
