#pragma once
#include "display_memory_state.h"
namespace n48dm {
// All functions are bounded CPU-only observations. On writer contention the
// record becomes permanently uncertain; presentation/SMU admission is unchanged.
void observe_begin(Scope);
void observe_finish(Scope,bool);
void observe_close(Scope);
void observe_close_current(); // known GPU hang / display nub withdrawal only
void observe_prepare(Scope,unsigned,uint32_t,uint32_t);
void observe_latch(Scope,unsigned,uint32_t,uint32_t);
void observe_suspend(Scope,unsigned,uint32_t,bool release);
void observe_invalidate(uint64_t);
void observe_tables(Scope,uint64_t,uint64_t);
void observe_floor(Scope,uint64_t,uint64_t);
void observe_notification(uint32_t);
bool observe_acknowledge(Scope,uint64_t generation,uint64_t epoch);
void observe_qualification(const Proof&);
bool snapshot(Record&);
class InitObservation {
    Scope s; bool completed=false;
public:
    explicit InitObservation(Scope scope):s(scope){observe_begin(s);}
    ~InitObservation(){if(!completed)observe_finish(s,false);}
    void complete(){observe_finish(s,true);completed=true;}
};
// The atomic guard is a try-lock, never a spinlock. No call-outs, kernel locks,
// I/O or waits may be introduced inside its critical section.
class Store {
    uint32_t busy=0,lost=0;
    Record record{};
public:
    template<class F> void write(F f){
        if(__atomic_load_n(&lost,__ATOMIC_ACQUIRE))return;
        if(__atomic_exchange_n(&busy,1u,__ATOMIC_ACQUIRE)){
            __atomic_store_n(&lost,1u,__ATOMIC_RELEASE);return;
        }
        f(record);
        __atomic_store_n(&busy,0u,__ATOMIC_RELEASE);
    }
    bool read(Record&out){
        out=Record{};
        if(__atomic_exchange_n(&busy,1u,__ATOMIC_ACQUIRE))return false;
        out=record;
        __atomic_store_n(&busy,0u,__ATOMIC_RELEASE);
        if(__atomic_load_n(&lost,__ATOMIC_ACQUIRE)){
            out.lost=true;out.fault=Fault::Contention;out.phase=Phase::Failed;out.qualificationSerial=0;
        }
        return true;
    }
};
}
