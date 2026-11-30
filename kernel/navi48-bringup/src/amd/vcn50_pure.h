// VCN50-BEGIN
#pragma once
#include "smu_dal_pure.h"
namespace n48vcn50 {
// DID25 is the entry/exit baseline. No other intermediate divider is admitted.
constexpr bool did(uint32_t raw){return (raw>=0x0au&&raw<=0x16u)||raw==25u;}
inline bool khz(uint32_t k){
 for(uint32_t d=10;d<=25;++d)if(did(d)&&n48dal::did_khz(4500000u,d)==k)return true;
 return false;
}
constexpr uint64_t FenceUs=2000000, DrainUs=2100000, DownUs=1000000; // 100ms cooperative exit allowance
enum class Emergency:uint32_t {Idle,Requested,Draining,Down,Restored,Retained};
// Caller supplies the real locks/owner and the ONE existing message transport.
// This helper never grants ownership, clears a fault, or manufactures a receipt.
template<class E> bool transaction(E&e,bool up){
 if(!e.owns())return e.fault();
 const uint64_t before=e.serial();e.before(before,e.receipt());
 if(before==UINT64_MAX||before!=e.receipt())return e.fault();
 const bool ack=e.send(up);
 const uint64_t after=e.serial();e.after(after);
 if(!ack||after!=before+1||!e.owns())return e.fault();
 e.receipt(after);return true;
}
inline bool expired(uint64_t start,uint64_t now,uint64_t budget){return now<start||now-start>=budget;}
}
// VCN50-END
