#pragma once
#include <stdint.h>
// CPU-only barrier for the native scanout paths not covered by HDMI admission.
// Acquire closes only an ALREADY idle gate: admitted/nested operations are never
// cut in half. No waiting, engine lock or call-out occurs in this class.
namespace n48topology {
class Gate {
    static constexpr uint32_t Closed=0x80000000u;
    uint32_t word=0;uint64_t next=0,owner=0,event=1;
public:
    bool enter(){
        auto v=__atomic_load_n(&word,__ATOMIC_ACQUIRE);
        for(unsigned n=0;n<64;++n){
            if(v>=Closed-1u)return false;
            if(__atomic_compare_exchange_n(&word,&v,v+1u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return true;
        }return false;
    }
    void leave(){__atomic_fetch_sub(&word,1u,__ATOMIC_RELEASE);}
    uint64_t acquire(){
        uint32_t idle=0;
        if(!__atomic_compare_exchange_n(&word,&idle,Closed,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return 0;
        const auto n=__atomic_load_n(&next,__ATOMIC_RELAXED);
        if(n==UINT64_MAX||events()==UINT64_MAX){__atomic_store_n(&word,0u,__ATOMIC_RELEASE);return 0;}
        __atomic_store_n(&next,n+1u,__ATOMIC_RELAXED);
        __atomic_store_n(&owner,n+1u,__ATOMIC_RELEASE);return n+1u;
    }
    uint64_t events()const{return __atomic_load_n(&event,__ATOMIC_ACQUIRE);}
    void invalidate(){
        auto v=events();while(v!=UINT64_MAX&&!__atomic_compare_exchange_n(&event,&v,v+1u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)){}
    }
    bool current(uint64_t serial,uint64_t epoch)const{
        return serial&&epoch&&epoch!=UINT64_MAX&&events()==epoch&&
            __atomic_load_n(&owner,__ATOMIC_ACQUIRE)==serial&&__atomic_load_n(&word,__ATOMIC_ACQUIRE)==Closed;
    }
    bool held()const{return __atomic_load_n(&word,__ATOMIC_ACQUIRE)==Closed;}
    bool release(uint64_t serial){
        if(!serial||!__atomic_compare_exchange_n(&owner,&serial,0ull,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return false;
        __atomic_store_n(&word,0u,__ATOMIC_RELEASE);return true;
    }
};
class Admission {
    Gate&gate;bool admitted;
public:
    explicit Admission(Gate&g):gate(g),admitted(g.enter()){}
    ~Admission(){if(admitted)gate.leave();}
    explicit operator bool()const{return admitted;}
    Admission(const Admission&)=delete;Admission&operator=(const Admission&)=delete;
};
}
