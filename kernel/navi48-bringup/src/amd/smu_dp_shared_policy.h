#pragma once
#include "smu_dal_pure.h"
namespace n48sharedpolicy {
// Narrow IF33 command shape, separate from the historical620/272 path.
// This is NOT thermal admission. The sender must also hold current board,
// memory/clock ownership, complete boot capabilities and the thermal gate.
inline uint32_t allow(uint32_t level,uint32_t msg,uint32_t param,uint32_t maxDisp,uint32_t maxDpp,
                      bool currentTables,uint32_t firmware,uint32_t driverIf,bool tier2=false){
 using namespace n48dal;
 if(level!=1)return kRefLevel;
 if(!currentTables||!maxDisp||!maxDpp)return kRefNoMax;
 if(firmware!=0x00685000u||driverIf!=0x33u)return kRefMsg;
 if(maxDisp<720||maxDpp<720||maxDisp>=65535||maxDpp>=65535)return kRefAboveMax;
 if(msg==kMsgReturnHardMinStatus)return param==0?kAllow:kRefParam;
 if(msg!=kMsgSetHardMinByFreq)return kRefMsg;
 const auto clock=param>>16,mhz=param&65535u;
 if(clock!=kClkDispclk&&clock!=kClkDppclk)return kRefParam;
 if(mhz==600||mhz==720)return kAllow;
 if(tier2&&mhz==750)return (maxDisp>=750&&maxDpp>=750)?kAllow:kRefAboveMax;
 if(tier2&&mhz==782)return (maxDisp>=783&&maxDpp>=783)?kAllow:kRefAboveMax;
 return kRefParam;
}
}
