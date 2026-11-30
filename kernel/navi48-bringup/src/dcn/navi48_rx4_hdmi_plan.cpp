#include "navi48_rx4_hdmi_plan.hpp"
#include "navi48_disp2.h"
#include "navi48_hdmi_source_plan.h"
namespace n48rx4 {
namespace {
uint32_t address(const ModeSet::Step&s){return s.seg==2?N48D2_SEG2+s.dword:s.seg==1?N48D2_SEG1+s.dword:0xffffffffu;}
uint32_t owned(uint32_t reg){uint32_t m=0;for(auto f:n48hdmiregs::kFields)if(f.reg==reg)m|=f.mask;return m;}
bool append(Plan&o,const ModeSet::Step&s,uint32_t zero=0){if(o.count>=192)return false;o.steps[o.count++]={s,zero};return true;}
bool update(Plan&o,uint32_t abs,uint32_t mask,uint32_t val,uint32_t zero,const char*name){
 return append(o,{ModeSet::Op::Update,2,false,abs-N48D2_SEG2,mask,val,0,name},zero);
}
}
bool build(uint32_t mode,const Edid::DetailedTiming&from,bool scdc,bool from_hdmi,ModeSet::Plan&scratch,Plan&out){
 out={};const auto*p=n48modeplans::find(mode);
 if(!p||(mode<2||mode>4)||from.hActive!=1920||from.vActive!=1080||
    !from.pixelClockKHz||!n48hdmiregs::plan_valid(*p))return false;
 ModeSet::Target t{};t.otg=t.opp=t.hubp=2;t.dig=t.link=3;t.hpd=4;t.ddcLine=3;
 t.encoderObjId=0x2120;t.connectorObjId=0x330c;t.sinkScdc=scdc;t.from=from;
 t.to={p->pix_khz,static_cast<uint16_t>(p->hactive),static_cast<uint16_t>(p->htotal-p->hactive),
  static_cast<uint16_t>(p->hfp),static_cast<uint16_t>(p->hsync),static_cast<uint16_t>(p->vactive),
  static_cast<uint16_t>(p->vtotal-p->vactive),static_cast<uint16_t>(p->vfp),static_cast<uint16_t>(p->vsync),p->hsync_pos,p->vsync_pos,false};
 const char*why=nullptr;if(!ModeSet::build(t,scratch,&why))return false;
 bool inserted=false,source=false;
 for(unsigned i=0;i<scratch.count;++i){auto s=scratch.steps[i];s.optional=false;
  const auto reg=address(s);const bool write=s.op==ModeSet::Op::Write||s.op==ModeSet::Op::Update;
  // Inject the ENTIRE validated DML image while VTG and OTG remain stopped.
  if(write&&reg==N48D2_VTG2_CONTROL&&(s.value&0x80000000u)){
   if(inserted)return false;
   for(unsigned j=0;j<n48hdmiregs::kCount;++j){auto f=n48hdmiregs::kFields[j];
    if(!update(out,f.reg,f.mask,n48hdmiregs::value(j,*p)<<f.shift,f.write_zero,"DML field"))return false;
   }inserted=true;
  }
  // Never let upstream heuristics or later viewport updates overwrite DML.
  if(write&&owned(reg)){
   if(s.op==ModeSet::Op::Write){
    if(reg!=N48D2_VTG2_CONTROL)continue;
    s.op=ModeSet::Op::Update;s.mask=0x80000000u;
   }else s.mask&=~owned(reg);
   s.value&=s.mask;if(!s.mask)continue;
  }
  // Use our full RGB8 HDMI source field plan instead of just scramble bits.
  if(write&&reg==n48hdmifields::DIG3_HDMI_CONTROL){
   n48hdmisource::Plan src{};if(!n48hdmisource::build(p->pix_khz,8,2,3,src)||source)return false;
   for(const auto&u:src.updates){
    ModeSet::Step q{ModeSet::Op::Update,static_cast<uint8_t>(u.reg<N48D2_SEG2?1:2),false,
     u.reg-(u.reg<N48D2_SEG2?N48D2_SEG1:N48D2_SEG2),u.mask,u.value,0,"RGB8 source"};
    if(!append(out,q,u.reg==n48hdmifields::DIG3_HDMI_CONTROL?n48hdmifields::HDMI_ERROR_ACK:0))return false;
   }source=true;continue;
  }
  if(!append(out,s))return false;
 }
 if(!inserted||!source||scratch.ncmds!=4)return false;
 // Establish a new observation window AFTER the intentional stop/start.
 // Never clear main status, active starvation, HUBP faults or VM faults.
 // One secondary historical-status acknowledgement only; no retry loop.
 auto require=[&](uint32_t reg,uint32_t mask,const char*name){
  return append(out,{ModeSet::Op::Require,2,false,reg-N48D2_SEG2,mask,0,0,name});
 };
 auto frames=[&](){return append(out,{ModeSet::Op::WaitFrames,2,false,0,0,0,4,"post-transition settle"});};
 if(!frames() ||
    !require(0x4f8a,0x3401,"main ODM healthy") ||
    !require(0x3ab4,0x70f00800,"main HUBP healthy") ||
    !require(0x3c6c,0x70f00800,"secondary HUBP healthy") ||
    !require(0x3a8c,0xffffffff,"VM healthy") ||
    !require(0x4faa,0x3001,"secondary not actively starving or reset") ||
    !update(out,0x4faa,0x1000,0x1000,0,"secondary transition status acknowledge") ||
    !update(out,0x4faa,0x1000,0,0,"secondary status detector rearm") ||
    !require(0x4faa,0x3401,"secondary status cleared and detector armed") ||
    !frames())return false;
 // Caller still must measure both frame rates and clean health for 400ms.

 for(unsigned c=0;c<4;++c)for(unsigned w=0;w<16;++w)out.commands[c][w]=scratch.cmds[c][w];
 // Resolve upstream's zero HPO byte against our pinned Linux TMDS packing.
 // This is still a candidate; no transport whitelist is changed here.
 out.commands[0][1]=from_hdmi?0x00030003u:0x00020003u;
 out.commands[0][3]=0xf60c0004u;out.commands[3][3]=0xf6000004u;
 out.commands_count=4;out.mode=mode;return true;
}
}
