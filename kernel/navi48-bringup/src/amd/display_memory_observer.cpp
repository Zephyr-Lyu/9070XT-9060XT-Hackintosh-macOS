#include "display_memory_observer.h"
namespace n48dm {
static Store observer;
void observe_begin(Scope s){observer.write([&](Record&r){begin(r,s);});}
void observe_finish(Scope s,bool ok){observer.write([&](Record&r){finish(r,s,ok);});}
void observe_close(Scope s){observer.write([&](Record&r){close(r,s);});}
void observe_close_current(){observer.write([](Record&r){close(r,r.scope);});}
void observe_prepare(Scope s,unsigned i,uint32_t owner,uint32_t pipes){observer.write([&](Record&r){prepare(r,s,i,owner,pipes);});}
void observe_latch(Scope s,unsigned i,uint32_t owner,uint32_t pipes){observer.write([&](Record&r){latch(r,s,i,owner,pipes);});}
void observe_suspend(Scope s,unsigned i,uint32_t owner,bool release){observer.write([&](Record&r){suspend(r,s,i,owner,release);});}
void observe_invalidate(uint64_t epoch){observer.write([&](Record&r){invalidate(r,epoch);});}
void observe_tables(Scope s,uint64_t epoch,uint64_t serial){observer.write([&](Record&r){tables(r,s,epoch,serial);});}
void observe_floor(Scope s,uint64_t epoch,uint64_t serial){observer.write([&](Record&r){floor(r,s,epoch,serial);});}
void observe_notification(uint32_t count){observer.write([&](Record&r){notification(r,count);});}
bool observe_acknowledge(Scope s,uint64_t generation,uint64_t epoch){
    bool ok=false;observer.write([&](Record&r){
        if(epoch&&epoch!=UINT64_MAX&&r.epoch==epoch&&epoch>r.notificationOldEpoch)
            ok=acknowledge(r,s,generation,true);
    });
    return ok;
}
void observe_qualification(const Proof&p){observer.write([&](Record&r){qualify(r,p);});}
bool snapshot(Record&r){return observer.read(r);}
}
