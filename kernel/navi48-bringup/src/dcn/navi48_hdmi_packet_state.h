#pragma once
#include <stdint.h>
// Configuration fields touched by enc401_stream_encoder_hdmi_set_stream_attribute.
// Does not snapshot VPG packet RAM or AFMT. Caller must not modify those blocks
// and must keep stream/FIFO stopped while restoring these configuration fields.
namespace n48hdmipacket {
struct Field {uint32_t reg,mask;};
constexpr Field fields[]={{0x58ce,0x1031},{0x58cf,0x10},{0x58d0,0x3f00},{0x58d4,1}};
struct Image {uint32_t bits[4]{};bool valid=false;};
inline bool valid(const Image&s){if(!s.valid)return false;for(unsigned i=0;i<4;++i)if(s.bits[i]&~fields[i].mask)return false;return true;}
template<class IO>bool capture(IO&io,Image&s){
 s={};Image next{};for(unsigned i=0;i<4;++i){uint32_t v=0;if(!io.guard()||!io.read(fields[i].reg,v)||v==0xffffffff)return false;next.bits[i]=v&fields[i].mask;}
 if(!io.guard())return false;next.valid=true;s=next;return true;
}
template<class IO>bool write(IO&io,unsigned i,uint32_t value){
 if(i>=4||!io.guard()||!io.stopped())return false;
 const auto f=fields[i];uint32_t before=0,after=0;
 if(!io.read(f.reg,before)||before==0xffffffff||!io.guard()||!io.stopped())return false;
 if(!io.write(f.reg,(before&~f.mask)|(value&f.mask)))return false;
 return io.read(f.reg,after)&&after!=0xffffffff&&(after&f.mask)==(value&f.mask)&&io.guard()&&io.stopped();
}
template<class IO>bool quiesce(IO&io){return write(io,0,0)&&write(io,1,0);}
template<class IO>bool restore(IO&io,const Image&s){
 if(!valid(s)||!quiesce(io))return false;
 // Restore line and mute configuration before restoring any saved SEND bits.
 return write(io,2,s.bits[2])&&write(io,3,s.bits[3])&&write(io,1,s.bits[1])&&write(io,0,s.bits[0]);
}
}
