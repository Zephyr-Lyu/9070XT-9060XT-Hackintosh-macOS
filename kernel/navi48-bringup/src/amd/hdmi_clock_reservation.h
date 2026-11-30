#pragma once
#include "smu_dal_pure.h"
// Reserve the same atomic word used by DAL steps AND HoldCtl. No firmware IO.
// Caller supplies unique HDMI lease tokens and serializes release for a token.
namespace n48dal {
class HdmiReservation {
 uint32_t token_=0;
public:
 bool acquire(uint32_t&owner,uint32_t token){
  if(!token)return false;
  uint32_t idle=kOwnerIdle;
  if(!__atomic_compare_exchange_n(&owner,&idle,kOwnerHdmi,false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST))return false;
  __atomic_store_n(&token_,token,__ATOMIC_RELEASE);return true;
 }
 bool owns(const uint32_t&owner,uint32_t token)const{
  return token&&__atomic_load_n(&token_,__ATOMIC_ACQUIRE)==token&&
   __atomic_load_n(&owner,__ATOMIC_SEQ_CST)==kOwnerHdmi;
 }
 bool release(uint32_t&owner,uint32_t token){
  if(!owns(owner,token))return false;
  uint32_t expected=token;
  if(!__atomic_compare_exchange_n(&token_,&expected,0u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return false;
  expected=kOwnerHdmi;
  return __atomic_compare_exchange_n(&owner,&expected,kOwnerIdle,false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST);
 }
};
}
