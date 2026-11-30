#pragma once
#include <stdint.h>

// Observation only. A changed buffer or a late reply never qualifies a thermal
// sample, clears quarantine, sends a command, or authorizes a display change.
namespace n48smutrace {
constexpr uint32_t Bytes=4096, PrefixBytes=412, RegisterCount=6;
constexpr uint64_t BudgetUs=10000;
enum class Stage:uint32_t {None,Channels,FeaturesLow,FeaturesHigh,Poison,Export,Copy,Validate};
enum class Stop:uint32_t {None,RetainedMapping,Time};
struct Record {
 uint32_t version=1,sequence=0;
 Stage stage=Stage::None;Stop stop=Stop::None;
 uint32_t requestedMsg=0,requestedParam=0,sent=0,rc=0,rcKnown=0;
 uint32_t poison=0,poisonVerified=0,exportSent=0;
 uint32_t mailboxBefore[RegisterCount]{},mailboxAfter[RegisterCount]{};
 uint32_t registersRead=0,firstBytes=0,secondBytes=0;
 uint32_t changedPrefix=0,changedTail=0,changedEnd=0,differingBytes=0;
 uint32_t hashFirst=2166136261u,hashSecond=2166136261u;
 uint32_t mailboxStable=0,bufferComplete=0,bufferStable=0;
 uint64_t requestUs=0,returnUs=0,observationStartUs=0,observationEndUs=0;
 uint64_t serialStart=0,serialEnd=0,mc=0;
};
template<class IO> void capture(IO&io,Record&r,uint8_t*scratch) {
 // The caller holds the SMU sequence lock and a lifetime-pinned BAR mapping.
 // This separate read budget does NOT extend the firmware request deadline.
 uint64_t last=io.now();r.observationStartUs=last;
 if(last>UINT64_MAX-BudgetUs){r.stop=Stop::Time;return;}
 const auto end=last+BudgetUs;
 auto guard=[&](){
  const auto now=io.now();r.observationEndUs=now;
  if(now<last||now>=end){r.stop=Stop::Time;return false;}last=now;
  if(!io.retained()){r.stop=Stop::RetainedMapping;return false;}return true;
 };
 for(unsigned i=0;i<RegisterCount;++i){
  if(!guard())return;
  r.mailboxBefore[i]=io.reg(i);++r.registersRead;
 }
 if(r.poisonVerified&&r.exportSent&&scratch){
  io.barrier();
  for(unsigned i=0;i<Bytes;++i){
   if(!(i&63u)&&!guard())return;
   const auto value=io.byte(i);scratch[i]=value;++r.firstBytes;
   r.hashFirst=(r.hashFirst^value)*16777619u;
   if(value!=r.poison){if(i<PrefixBytes)++r.changedPrefix;else ++r.changedTail;r.changedEnd=i+1;}
  }
  io.barrier();
  for(unsigned i=0;i<Bytes;++i){
   if(!(i&63u)&&!guard())return;
   const auto value=io.byte(i);++r.secondBytes;
   r.hashSecond=(r.hashSecond^value)*16777619u;
   if(value!=scratch[i])++r.differingBytes;
  }
  io.barrier();
 }
 for(unsigned i=0;i<RegisterCount;++i){
  if(!guard())return;
  r.mailboxAfter[i]=io.reg(i);++r.registersRead;
 }
 if(!guard())return;
 r.mailboxStable=1;
 for(unsigned i=0;i<RegisterCount;++i)if(r.mailboxBefore[i]!=r.mailboxAfter[i])r.mailboxStable=0;
 r.bufferComplete=r.firstBytes==Bytes&&r.secondBytes==Bytes;
 r.bufferStable=r.bufferComplete&&!r.differingBytes;
}
}
