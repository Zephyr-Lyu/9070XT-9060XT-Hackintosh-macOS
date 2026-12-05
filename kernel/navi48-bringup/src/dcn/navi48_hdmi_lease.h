#pragma once
#include <stdint.h>
// Nonblocking admission barrier, separate from per-engine locks. Ordinary
// calls retain an admission for their ENTIRE operation, including unlocked
// sleeps. A reservation can leave admission open for firmware queries. The
// transition then closes that same reservation and waits for the count to
// drain OUTSIDE engine/client locks. No lock is held by this class.
// The owner must serialize close/mark/cancel/finish and recovery for a token.
// This barrier does not itself pin buffers or protect module teardown.
namespace n48hdmilease {
class Gate {
 static constexpr uint32_t Closed=0x80000000u,Count=0x7fffffffu;
 uint32_t word_=0,owner_=0,next_=0,mutated_=0,presentation_=0;
public:
 bool enter_present(){
  uint32_t v=__atomic_load_n(&word_,__ATOMIC_ACQUIRE);
  for(unsigned tries=0;tries<64;++tries){
   if((v&Closed)||(v&Count)==Count)return false;
   if(__atomic_compare_exchange_n(&word_,&v,v+1,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return true;
  }
  return false;
 }
 bool enter(){
  if(presentation_only() || !enter_present())return false;
  // A closed/drained handoff may have happened between the first load and CAS.
  if(presentation_only()){leave();return false;}
  return true;
 }
 void leave(){__atomic_fetch_sub(&word_,1u,__ATOMIC_RELEASE);}
 uint32_t reserve(){
  // Generation saturation refuses permanently instead of reusing an old token.
  uint32_t n=__atomic_load_n(&next_,__ATOMIC_RELAXED);
  do {if(n==0xffffffffu)return 0;}while(!__atomic_compare_exchange_n(&next_,&n,n+1,false,__ATOMIC_RELAXED,__ATOMIC_RELAXED));
  uint32_t none=0;
  if(!__atomic_compare_exchange_n(&owner_,&none,n+1,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return 0;
  __atomic_store_n(&mutated_,0u,__ATOMIC_RELEASE);
  return n+1;
 }
 bool close_reserved(uint32_t t){
  if(!owns(t)||presentation_only()||__atomic_load_n(&mutated_,__ATOMIC_ACQUIRE))return false;
  __atomic_fetch_or(&word_,Closed,__ATOMIC_ACQ_REL);return true;
 }
 uint32_t begin(){const uint32_t t=reserve();return t&&close_reserved(t)?t:0;}
 bool owns(uint32_t t)const{return t&&__atomic_load_n(&owner_,__ATOMIC_ACQUIRE)==t;}
// VCN60-BEGIN
 // Read-only evidence for the DP165 retained secondary mutation barrier.
 uint32_t owner60()const{return __atomic_load_n(&owner_,__ATOMIC_ACQUIRE);}
 uint32_t word60()const{return __atomic_load_n(&word_,__ATOMIC_ACQUIRE);}
// VCN60-END
 bool ready(uint32_t t)const{return owns(t)&&__atomic_load_n(&word_,__ATOMIC_ACQUIRE)==Closed;}
 bool presentation_only()const{return __atomic_load_n(&presentation_,__ATOMIC_ACQUIRE)!=0;}
 bool presentation_owner(uint32_t t)const{return owns(t)&&presentation_only();}
 // Manual 160->60 return closes presentations without releasing the owner,
 // mutation history, or pins. Already admitted operations drain normally.
 bool close_present(uint32_t t){
  if(!presentation_owner(t))return false;
  __atomic_fetch_or(&word_,Closed,__ATOMIC_ACQ_REL);return owns(t);
 }
 bool reopen_present(uint32_t t){
  if(!presentation_owner(t)||!ready(t)||!__atomic_load_n(&mutated_,__ATOMIC_ACQUIRE))return false;
  uint32_t expected=Closed;
  return __atomic_compare_exchange_n(&word_,&expected,0u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
 }
 bool open_present(uint32_t t){
  if(!ready(t)||!__atomic_load_n(&mutated_,__ATOMIC_ACQUIRE)||presentation_only())return false;
  // Keep owner and mutation forever. No config/teardown caller may reopen this.
  __atomic_store_n(&presentation_,1u,__ATOMIC_RELEASE);
  __atomic_fetch_and(&word_,Count,__ATOMIC_RELEASE);return true;
 }
 // roadmap-4k160 827 (D1b-2): the pair of ANOTHER round goes live on a lease that is already presentation-only (reopen); the
 // boot's first transaction opens it for the first time. Same checks either way: owner, closed and drained, mutation recorded.
 bool open_present_again(uint32_t t){return presentation_only()?reopen_present(t):open_present(t);}
 bool mark_mutating(uint32_t t){if(!ready(t))return false;__atomic_store_n(&mutated_,1u,__ATOMIC_RELEASE);return true;}
 bool keep_open_before_mutation(uint32_t t){
  if(presentation_only()||!owns(t)||__atomic_load_n(&mutated_,__ATOMIC_ACQUIRE))return false;
  // Retain the unique owner after firmware traffic while ordinary presents
  // remain admitted. No display mutation or producer pause may precede this.
  __atomic_fetch_and(&word_,Count,__ATOMIC_RELEASE);return true;
 }
 bool cancel_before_mutation(uint32_t t){
  if(presentation_only()||!owns(t)||__atomic_load_n(&mutated_,__ATOMIC_ACQUIRE))return false;
  __atomic_fetch_and(&word_,Count,__ATOMIC_RELEASE);__atomic_store_n(&owner_,0u,__ATOMIC_RELEASE);return true;
 }
 bool finish(uint32_t t,bool verified){
  if(presentation_only()||!ready(t)||!verified)return false; // unresolved restoration retains the barrier
  __atomic_store_n(&word_,0u,__ATOMIC_RELEASE);__atomic_store_n(&owner_,0u,__ATOMIC_RELEASE);return true;
 }
 // roadmap-4k160 Option A: the same verified end state as finish(), but the
 // owner is retained (a pre-desktop DP160 hold owns the DAL reservation for the
 // whole boot). Presentation reopens and the mutation history is cleared only
 // after the caller's VERIFIED measurement, exactly as finish() requires.
 bool handoff_verified(uint32_t t,bool verified){
  if(presentation_only()||!ready(t)||!verified)return false;
  __atomic_store_n(&mutated_,0u,__ATOMIC_RELEASE);
  __atomic_store_n(&word_,0u,__ATOMIC_RELEASE);return owns(t);
 }
 bool blocked()const{return presentation_only()||(__atomic_load_n(&word_,__ATOMIC_ACQUIRE)&Closed)!=0;}
 // 0.1.129: closed()  = presentations are closed right now (a return in progress, or one that did not hand the desktop back).
 bool closed()const{return (__atomic_load_n(&word_,__ATOMIC_ACQUIRE)&Closed)!=0;}
};
class Admission {
 Gate *gate_;bool ok_;
public:
 explicit Admission(Gate&g,bool needed=true,bool present=false):gate_(needed?&g:nullptr),ok_(!needed||(present?g.enter_present():g.enter())){}
 ~Admission(){if(gate_&&ok_)gate_->leave();}
 explicit operator bool()const{return ok_;}
 Admission(const Admission&)=delete;Admission&operator=(const Admission&)=delete;
};
}
