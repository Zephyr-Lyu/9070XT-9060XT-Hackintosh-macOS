#include "navi48_hdmi_worker.hpp"
#include <IOKit/IOLib.h>
#include <kern/clock.h>
namespace n48hdmiworker {
bool Worker::init(void*c,const Ops&o){
 if(lock_||!c||!o.request||!o.restore60||!o.verify||!o.commit)return false;
 lock_=IOLockAlloc();if(!lock_)return false;
 call_=thread_call_allocate_with_options(work,this,THREAD_CALL_PRIORITY_KERNEL,THREAD_CALL_OPTIONS_ONCE);
 timer_=thread_call_allocate_with_options(expire,this,THREAD_CALL_PRIORITY_KERNEL,THREAD_CALL_OPTIONS_ONCE);
 if(!call_||!timer_){if(call_)thread_call_free(call_);if(timer_)thread_call_free(timer_);call_=timer_=nullptr;IOLockFree(lock_);lock_=nullptr;return false;}
 context_=c;ops_=o;phase_=Idle;mode_=0;target_=1;generation_=0;closing_=recover_=false;abort_=0;return true;
}
Worker::View Worker::view(){
 if(!lock_)return {Unavailable,0,false};
 IOLockLock(lock_);View v{phase_,mode_,closing_};IOLockUnlock(lock_);return v;
}
bool Worker::submit(uint32_t mode){
 if(!lock_||mode<1||mode>4||!IOLockTryLock(lock_))return false;
 if(closing_||phase_!=Idle||generation_==0xffffffffu){IOLockUnlock(lock_);return false;}
 ++generation_;target_=mode;phase_=Queued;recover_=false;
 __atomic_store_n(&abort_,0u,__ATOMIC_RELEASE);
 uint64_t deadline=0;clock_interval_to_deadline(3000,kMillisecondScale,&deadline);
 thread_call_enter1_delayed(timer_,reinterpret_cast<void*>(static_cast<uintptr_t>(generation_)),deadline);
 thread_call_enter(call_);IOLockUnlock(lock_);return true;
}
void Worker::expire(void*p,void*g){
 auto&w=*static_cast<Worker*>(p);IOLockLock(w.lock_);
 if(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(g))==w.generation_ &&
    (w.phase_==Queued||w.phase_==Running)){
  __atomic_store_n(&w.abort_,1u,__ATOMIC_RELEASE);w.recover_=true;
  thread_call_enter(w.call_);
 }
 IOLockUnlock(w.lock_);
}
void Worker::request_shutdown(){
 if(!lock_)return;
 IOLockLock(lock_);closing_=true;__atomic_store_n(&abort_,1u,__ATOMIC_RELEASE);
 if(phase_!=Failed&&phase_!=Stopped){recover_=true;thread_call_enter(call_);}
 IOLockUnlock(lock_);
}
void Worker::work(void*p,void*){
 auto&w=*static_cast<Worker*>(p);
 // OPTIONS_ONCE prevents re-entering this callback concurrently when timeout
 // or termination queues it while a bounded backend operation is still running.
 for(;;){
  IOLockLock(w.lock_);
  if(w.phase_==Failed||w.phase_==Stopped){IOLockUnlock(w.lock_);return;}
  if(w.recover_){
   w.phase_=Recovering;IOLockUnlock(w.lock_);
   // Request cancellation must not cancel its own recovery measurement.
   // Context ownership remains held through both callbacks; recovery verifies
   // with a fresh cancellation value and its own bounded hardware deadline.
   const uint32_t recovery_abort=0;
   const bool restored=w.ops_.restore60(w.context_)&&
     w.ops_.verify(w.context_,1,&recovery_abort)&&w.ops_.commit(w.context_,1);
   IOLockLock(w.lock_);w.recover_=false;w.mode_=restored?1u:0u;
   w.phase_=restored?(w.closing_?Stopped:Idle):Failed;
   // No next submit can arm a new timer before this cancellation (same lock).
   thread_call_cancel(w.timer_);IOLockUnlock(w.lock_);return;
  }
  if(w.phase_!=Queued){IOLockUnlock(w.lock_);return;}
  const uint32_t target=w.target_;w.phase_=Running;IOLockUnlock(w.lock_);
  const Reply result=w.ops_.request(w.context_,target,&w.abort_);
  // Do not spend time measuring a request already superseded by timeout or
  // shutdown. A cancellation during measurement still wins at commit below.
  const bool verified=result.programmed&&result.mode==target&&
    !__atomic_load_n(&w.abort_,__ATOMIC_ACQUIRE)&&
    w.ops_.verify(w.context_,target,&w.abort_)&&
    !__atomic_load_n(&w.abort_,__ATOMIC_ACQUIRE)&&w.ops_.commit(w.context_,target);
  IOLockLock(w.lock_);
  if(!verified||__atomic_load_n(&w.abort_,__ATOMIC_ACQUIRE))w.recover_=true;
  if(w.closing_)w.recover_=true;
  if(w.recover_){IOLockUnlock(w.lock_);continue;}
  w.mode_=result.mode;w.phase_=Idle;thread_call_cancel(w.timer_);
  IOLockUnlock(w.lock_);return;
 }
}
bool Worker::drain_shutdown(unsigned max_ms){
 if(!lock_)return true;
 if(max_ms>10000)return false;
 request_shutdown();
 for(unsigned i=0;;++i){
  const auto s=view().phase;
  if(s==Stopped){thread_call_cancel_wait(timer_);thread_call_cancel_wait(call_);return true;}
  if(s==Failed||i==max_ms)return false;
  IOSleep(1);
 }
}
bool Worker::fini(){
 if(!lock_)return true;
 if(!drain_shutdown(0))return false;
 thread_call_free(timer_);thread_call_free(call_);timer_=call_=nullptr;
 IOLockFree(lock_);lock_=nullptr;context_=nullptr;ops_={};phase_=Unavailable;return true;
}
}
