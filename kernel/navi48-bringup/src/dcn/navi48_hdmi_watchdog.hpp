#pragma once
#include <stdint.h>
#include <kern/thread_call.h>
namespace n48hdmiwd {
// One-shot kernel watchdog; no user-client ownership. Timer only signals abort
// and queues recovery on a separate thread call. Context must outlive drain().
// Lifecycle init/arm/cancel/drain/fini is externally serialized. NEVER drain
// while holding the mode-owner lock: the recovery callback may need that lock.
// Recover must acquire the owner safely, use bounded operations, and retain
// scanout allocations on failure. false means recovery NOT verified.
class Watchdog {
public:
 using Recover=bool (*)(void *);
 enum State:uint32_t { Idle,Armed,Expired,Cancelled,Recovered,Failed };
 bool init(void *context,Recover recover);
 bool arm(uint32_t milliseconds);
 void cancel(); // nonblocking; never suppresses recovery after expiration
 bool drain();  // outside owner locks; false requires retaining object/context/module
 // Shutdown of an armed trial must request recovery, not cancel the timer.
 // Returns true ONLY for a completed, verified recovery. Does not free anything.
 // Call outside the owner lock after the request worker has been told to abort.
 bool recover_and_drain();
 bool fini();
 bool abort_requested() const {return __atomic_load_n(&abort_,__ATOMIC_ACQUIRE)!=0;}
 State state() const {return State(__atomic_load_n(&state_,__ATOMIC_ACQUIRE));}
 Watchdog()=default;
 Watchdog(const Watchdog&)=delete;Watchdog&operator=(const Watchdog&)=delete;
private:
 thread_call_t timer_=nullptr,worker_=nullptr;
 void *context_=nullptr;Recover recover_=nullptr;
 uint32_t state_=Idle,abort_=0;
 static void timer(void*,void*);
 static void worker(void*,void*);
};
}
