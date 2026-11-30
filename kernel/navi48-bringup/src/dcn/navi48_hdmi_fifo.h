#pragma once
#include <stdint.h>
// DIG3 only. Sequence follows Linux v6.16 enc35_disable/enable/reset_fifo,
// referenced by DCN401's stream-encoder vtable. Not a full link transition.
namespace n48hdmififo {
constexpr uint32_t kClock=0x58c0,kEnable=0x58c1,kFifo=0x58c7;
struct Image {uint32_t level=0;bool valid=false;};
// IO must own secondary, keep it blank/stopped, exclude all other writers and
// bound its accessors. No callbacks are permitted to write another register.
template<class IO>bool check(IO&io,uint64_t start,uint64_t deadline){const auto n=io.now_us();return n>=start&&n<deadline&&io.guard()&&io.stopped();}
template<class IO>bool capture(IO&io,Image&image){
 image={};if(!io.guard())return false;
 uint32_t clock=0,enable=0,fifo=0;
 if(!io.read(kClock,clock)||!io.read(kEnable,enable)||!io.read(kFifo,fifo)||
    clock==0xffffffff||enable==0xffffffff||fifo==0xffffffff||
    !(clock&0x10)||!(enable&1)||!(fifo&1)||(fifo&2))return false;
 image.level=fifo&0x7c;image.valid=io.guard();return image.valid;
}
template<class IO>bool update(IO&io,uint32_t reg,uint32_t mask,uint32_t value,uint64_t start,uint64_t deadline){
 if(!check(io,start,deadline))return false;
 uint32_t old=0,readback=0;
 if(!io.read(reg,old)||old==0xffffffff||!check(io,start,deadline)||!io.write(reg,(old&~mask)|(value&mask)))return false;
 return io.read(reg,readback)&&readback!=0xffffffff&&(readback&mask)==(value&mask)&&check(io,start,deadline);
}
template<class IO>bool reset(IO&io,bool asserted,uint64_t start,uint64_t deadline){
 if(!update(io,kFifo,2,asserted?2:0,start,deadline))return false;
 uint32_t clock=0;if(!io.read(kClock,clock)||clock==0xffffffff)return false;
 if(!(clock&0x800)){io.delay_us(10);return check(io,start,deadline);}
 for(unsigned i=0;i<5000;++i){
  uint32_t value=0;if(!check(io,start,deadline)||!io.read(kFifo,value)||value==0xffffffff)return false;
  if(bool(value&0x100000)==asserted)return true;
  io.delay_us(10);
 }
 return false;
}
template<class IO>bool disable(IO&io,uint64_t deadline){
 const auto start=io.now_us();if(deadline<=start||deadline-start>200000)return false;
 return update(io,kFifo,1,0,start,deadline)&&update(io,kEnable,1,0,start,deadline)&&update(io,kClock,0x10,0,start,deadline);
}
template<class IO>bool enable(IO&io,const Image&image,uint64_t deadline){
 const auto start=io.now_us();if(!image.valid||(image.level&~0x7cu)||deadline<=start||deadline-start>200000)return false;
 return update(io,kFifo,0x7c,image.level,start,deadline)&&update(io,kClock,0x10,0x10,start,deadline)&&
  update(io,kEnable,1,1,start,deadline)&&reset(io,true,start,deadline)&&reset(io,false,start,deadline)&&update(io,kFifo,1,1,start,deadline);
}
}
