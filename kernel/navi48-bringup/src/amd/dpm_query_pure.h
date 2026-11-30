#pragma once
#include <stdint.h>
// Fixed query planner shared by kernel diagnostics and host tests.
// Reference: Linux dcn401_init_single_clock / dcn401_smu_get_dpm_freq_by_index.
namespace n48dpm {
constexpr unsigned kRows=7, kLevels=16;
constexpr uint32_t kClocks[kRows]={9,3,2,6,7,10,1}; // DCF,F,U,DISP,DPP,DTB,SOC
constexpr bool allowed(uint32_t level,uint32_t msg,uint32_t param) {
 if(level!=1u)return false;
 if(msg==0x1cu)return param==0u;
 if(msg!=0xbu)return false;
 bool clock=false;for(auto id:kClocks)clock|=(param>>16)==id;
 const uint32_t index=param&0xffffu;
 return clock && (index<kLevels || index==0xffu);
}
struct Row { uint32_t clock, descriptor, count, mhz[kLevels]; };
struct Capture { bool valid; uint32_t channels; Row rows[kRows]; };
template<class IO> bool collect(IO &io,Capture &out) {
 out=Capture{};
 if(!io.authorized() || !io.idle())return false;
 const uint64_t start=io.milliseconds();
 Capture tmp{};
 auto query=[&](uint32_t msg,uint32_t param,uint32_t &reply) {
  if(io.milliseconds()-start>=10000 || !io.idle())return false;
  if(!io.query(msg,param,reply))return false;
  return io.milliseconds()-start<10000 && io.idle();
 };
 for(unsigned r=0;r<kRows;r++) {
  auto &row=tmp.rows[r];row.clock=kClocks[r];
  if(!query(0xbu,(row.clock<<16)|0xffu,row.descriptor))return false;
  row.count=(row.descriptor&0x80000000u)?2u:(row.descriptor&0xffu);
  if(!row.count || row.count>kLevels)return false;
  for(unsigned i=0;i<row.count;i++) {
   uint32_t value=0;
   if(!query(0xbu,(row.clock<<16)|i,value))return false;
   row.mhz[i]=value&0xffffu;
   if(!row.mhz[i] || (i && row.mhz[i]<row.mhz[i-1]))return false;
  }
 }
 if(!query(0x1cu,0,tmp.channels) || !tmp.channels || tmp.channels>64)return false;
 tmp.valid=true;out=tmp;return true;
}
}
