#pragma once
#include <stdint.h>
#include "navi48_dmubcmd.h"
#include "navi48_hdmi_encoder_packet.h"
// Clock/PHY packets for this board route only. Not added to userland DMUB
// allowlists. This layer cannot itself prove PLL3 ownership or hardware success.
namespace n48hdmiclock {
// Linux packet fields/policy path have source evidence; complete hardware
// transition and measured baseline restoration are NOT yet qualified.
// Refuse the entire high-refresh bundle BEFORE sending its pixel-clock packet.
constexpr bool k165ProtocolQualified=false;
struct Packet {uint32_t dw[16];};
enum class Kind:uint8_t {PixelClock,TransmitterEnable,Encoder};
struct Route {uint8_t otg,phy,dig,pll,encoder,hpd,connector;};
constexpr Route kRoute={2,3,3,0x17,0x20,4,0x0c};
inline bool route_ok(const Route&r){return r.otg==2&&r.phy==3&&r.dig==3&&r.pll==0x17&&r.encoder==0x20&&r.hpd==4&&r.connector==0xc;}
inline bool build165(Kind k,const Route&r,Packet&out){
 out={};if(!route_ok(r))return false;
 switch(k){
 case Kind::PixelClock:
  out.dw[0]=N48DM_HDR_PCLK;out.dw[1]=3898800; // units100Hz
  out.dw[2]=0x00032017;out.dw[3]=2;return true; // HDMI3, UNIPHY1,PLL3,OTG2; RGB8 misc0
 case Kind::TransmitterEnable:
  out.dw[0]=N48DM_HDR_XMIT;out.dw[1]=0x04030103;out.dw[2]=38988;
  out.dw[3]=0xf6000004;return true; // pinned Linux TMDS: HPD4, connector0, uint8(0-HPO_0)=0xf6
  // Captured sink does not match pinned Linux DEL4147 SSC quirk; not a live qualification.
 case Kind::Encoder:
  out.dw[0]=N48DM_HDR_DIGENC;out.dw[1]=0x04030f03;out.dw[2]=38988;return true;
 }
 return false;
}
// dcn10_link_encoder_disable_output zero-initializes cntl: no lane count
// or pixel clock. Signal determines DVI(2)/HDMI(3); PHYD/HPD4/connector0c stay.
// This differs deliberately from legacy template11; never modify that deployed
// path to make a new private sequence pass validation.
// Linux238650: zeroed hpo_engine_id=0, ENGINE_ID_HPO_0=10, hence
// uint8_t(0-10)=0xf6 for the TMDS path. Not the old assumed zero byte.
// Pinned Linux interlock is a no-op and captured sink does not match its SSC
// quirk (phy-policy-source-review.json). Candidate stays blocked until the
// complete transition/restore sequence is implemented and qualified.
inline bool buildDisableCandidate(const Route&r,bool hdmi,Packet&out){
 out={};if(!route_ok(r))return false;
 out.dw[0]=N48DM_HDR_XMIT;out.dw[1]=hdmi?0x00030003u:0x00020003u;
 out.dw[3]=0xf60c0004u;return true;
}
// Baseline must be established by startup provenance/live verification, not
// guessed from refresh metadata. Preserve complete original DVI packets.
struct Baseline {Packet clock,phy,encoder;bool verified;};
inline bool equals_template(const Packet&p,unsigned id){
 const auto*t=n48dm_tpl_get(id);if(!t)return false;
 for(unsigned i=0;i<16;++i)if(p.dw[i]!=(i<5?t->dw[i]:0))return false;
 return true;
}
inline bool baseline_ok(const Baseline&b){return b.verified&&equals_template(b.clock,8)&&equals_template(b.phy,10)&&equals_template(b.encoder,12);}
// Never retry after timeout, including a timeout returned after a command may
// have landed. Caller must keep the plane blank/leased if restoration fails.
enum class Result:uint8_t {Ok,Refused,Failed,Timeout};
template<class Transport>class Control {
 Transport&t;bool poisoned_=false;
 Result send(const Packet&p){
  if(poisoned_ || !t.guard())return Result::Refused;
  const auto r=t.send_exact(p);
  if(r==Result::Timeout)poisoned_=true;
  if(r!=Result::Ok)return r;
  return t.guard()?Result::Ok:Result::Failed;
 }
public:
 explicit Control(Transport&transport):t(transport){}
 bool poisoned()const{return poisoned_;}
 Result set165(const Route&r){
  if(!k165ProtocolQualified)return Result::Refused;
  Packet clk,phy,enc;
  if(!build165(Kind::PixelClock,r,clk)||!build165(Kind::TransmitterEnable,r,phy)||!build165(Kind::Encoder,r,enc))return Result::Refused;
  if(!t.secondary_stopped()||!t.route_owned())return Result::Refused;
  // Encoder belongs to the later Encoder stage, after PHY clock setup.
  auto result=send(clk);if(result!=Result::Ok)return result;
  return send(phy);
 }
 Result encoder165(const Route&r){if(!k165ProtocolQualified)return Result::Refused;Packet p;if(!build165(Kind::Encoder,r,p)||!t.secondary_stopped()||!t.route_owned())return Result::Refused;return send(p);}
 Result restoreClock(const Baseline&b){
  if(!baseline_ok(b)||!t.secondary_stopped()||!t.route_owned())return Result::Refused;
  auto r=send(b.clock);if(r!=Result::Ok)return r;return send(b.phy);
 }
 Result restoreEncoder(const Baseline&b){if(!baseline_ok(b)||!t.secondary_stopped()||!t.route_owned())return Result::Refused;return send(b.encoder);}
};
}
