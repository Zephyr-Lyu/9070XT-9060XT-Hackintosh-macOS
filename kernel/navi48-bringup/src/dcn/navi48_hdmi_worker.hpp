#pragma once
#include <stdint.h>
#include <IOKit/IOLocks.h>
#include <kern/thread_call.h>
// Kernel executor, NOT a hardware backend. Ops must implement bounded real
// request/restore+verification. No installed driver registers Ops yet.
namespace n48hdmiworker {
struct Reply { bool programmed; uint32_t mode; };
struct Ops {
 Reply (*request)(void *,uint32_t,const uint32_t *abort);
 bool (*restore60)(void *); // saved hardware state restored; NOT proof of scanning
 // Separate read-only measurement, holding the same drained lease/buffers.
 // A kernel backend must use hdmiMeasure, not cached mode or firmware success.
 bool (*verify)(void *,uint32_t,const uint32_t *abort);
 // Publish verified metadata and release admission only after verify succeeds.
 // Failure must retain resources for restore60, never discard the baseline.
 bool (*commit)(void *,uint32_t);
};
class Worker {
public:
 enum Phase:uint32_t { Unavailable,Idle,Queued,Running,Recovering,Failed,Stopped };
 struct View { Phase phase;uint32_t mode;bool closing; };
// Owner must retain context, service/provider and module until successful fini.
 // Stop/fini callers must exclude external submit/view calls before freeing.
 bool init(void *context,const Ops &ops); // before publication, serialized with fini
 bool submit(uint32_t mode);            // never waits for hardware or another request
 void request_shutdown();              // nonblocking; never cancels needed recovery
 bool drain_shutdown(unsigned max_ms); // outside owner/IOKit arbitration locks
 bool fini();                          // only after successful drain; failure retains all
 bool initialized()const{return call_!=nullptr;}
 View view();
 Worker()=default;Worker(const Worker&)=delete;Worker&operator=(const Worker&)=delete;
private:
 IOLock *lock_=nullptr;thread_call_t call_=nullptr,timer_=nullptr;
 Ops ops_{};void *context_=nullptr;
 Phase phase_=Unavailable;uint32_t mode_=0,target_=1,generation_=0,abort_=0;
 bool closing_=false,recover_=false;
 static void work(void*,void*);static void expire(void*,void*);
};
}
