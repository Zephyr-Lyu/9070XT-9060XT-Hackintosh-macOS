#pragma once
#include <stdint.h>
// AUX-only admission, independent of the completed forward's deadline and
// paused-frame/snapshot proofs. The adapter samples these under the DP lease.
namespace n48auxlive {
enum Failure : uint32_t {
 Device=1u<<0, Operation=1u<<1, Live=1u<<2, Owner=1u<<3,
 Transport=1u<<4, Return=1u<<5, Fault=1u<<6, Engine=1u<<7,
 Hpd=1u<<8, Stream=1u<<9, Aux=1u<<10, Provider=1u<<11,
 Workers=1u<<12, Continuation=1u<<13, Register=1u<<14, Terminal=1u<<15
};
struct LiveState {
 bool device,operation,live,owner,transport,noReturn,unfaulted,engineFree;
 bool hpd,stream,aux,provider,workers;
};
inline uint32_t refusal(const LiveState&s) {
 return (!s.device?Device:0u)|(!s.operation?Operation:0u)|(!s.live?Live:0u)|
  (!s.owner?Owner:0u)|(!s.transport?Transport:0u)|(!s.noReturn?Return:0u)|
  (!s.unfaulted?Fault:0u)|(!s.engineFree?Engine:0u)|(!s.hpd?Hpd:0u)|
  (!s.stream?Stream:0u)|(!s.aux?Aux:0u)|(!s.provider?Provider:0u)|(!s.workers?Workers:0u);
}
inline uint32_t localRefusal(bool device,bool continuation,bool provider) {
 return (!device?Device:0u)|(!continuation?Continuation:0u)|(!provider?Provider:0u);
}
// Exact, bounded per-boot deduplication of all 16-bit masks (no eviction/hash
// collision). Caller serializes with the operation lease, including cleanup.
struct Seen {
 uint64_t bits[1024]{};
 bool first(uint32_t mask) {
  const uint64_t bit=1ull<<(mask&63u);auto&word=bits[(mask&0xffffu)>>6];
  if(word&bit)return false;word|=bit;return true;
 }
};
}
