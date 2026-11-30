#pragma once
#include <stdint.h>
// Bounded RAM flight recorder. Caller serializes; no allocation, MMIO or logging here.
namespace n48firstfault {
constexpr unsigned Capacity=32, RegCount=25;
// Sequential reads; ODM0 is bracketed. Frequencies require the saved VCO/DIDs.
constexpr uint32_t Registers[RegCount]={0x4f8a,0x4faa,0x3ab4,0x3c6c,0x3a8c,
 0x500d,0x510d,0x4fea,0x4fef,0x50ea,0x50ef,
 0x16e37,0x16e69,0x16e6c,0x16e6f,0x16e72,0x16e75,0x124,
 0x39bc,0x39ca,0x39fa,0x3aca,0x3acb,0x3c82,0x4f8a};
enum Phase:uint32_t { Verified=1, BeforePresent=2, AfterPresent=3, Watch=4, Released=5, FirstAcquire=6 };
struct Sample {uint64_t begin,end,slot,sequence;uint32_t phase,instance,result,mode;uint32_t reg[RegCount];};
struct Recorder {
 Sample rows[Capacity]{};unsigned next=0,count=0;bool armed=false,frozen=false;
 uint64_t deadline=0;uint32_t reason=0;
 bool arm(uint64_t now){if(armed)return false;armed=true;deadline=now+120000000000ull;return true;}
 bool add(const Sample&s){
  if(!armed||frozen)return false;
  rows[next]=s;next=(next+1)%Capacity;if(count<Capacity)++count;
  bool invalid=s.end<s.begin;
  for(auto v:s.reg)invalid|=v==0xffffffffu;
  // reason1 = main fault first OBSERVED; reason2 = unreadable;3=timing changed;4=window ended.
  if(invalid)reason=2;
  else if((s.reg[0]|s.reg[24])&0x2400u || s.reg[2]&0x70f00800u || s.reg[4])reason=1;
  else if(s.reg[7]!=3999||s.reg[8]!=2221)reason=3;
  else if(s.end>=deadline)reason=4;
  frozen=reason!=0;return frozen;
 }
 const Sample&at(unsigned i)const{return rows[(next+Capacity-count+i)%Capacity];}
};
}
