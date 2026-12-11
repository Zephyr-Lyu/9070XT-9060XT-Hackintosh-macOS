#include "Navi48AuxOwner.h"
// Internal kernel protocol; no user selector, WindowServer injection or mode
// programming entrypoint. The coordinator must already have measured hardware.
namespace {
class DpProviderLock {
 IOLock *lock;
public:
 explicit DpProviderLock(IOLock*p):lock(p){if(lock)IOLockLock(lock);}
 ~DpProviderLock(){if(lock)IOLockUnlock(lock);}
 DpProviderLock(const DpProviderLock&)=delete;
 DpProviderLock&operator=(const DpProviderLock&)=delete;
};
uint64_t dpProviderNow(){uint64_t n=0;clock_get_uptime(&n);absolutetime_to_nanoseconds(n,&n);return n;}
}
bool RDNA4FB::dpCursorCapable()const {
 return dpProtocolLock&&dpCursorStore&&!dpCursorStore->failed&&dpCursorStore->frame.valid&&
  dpCursorStore->frame.sequence&&dpCursorStore->frame.imageSequence&&
  hwCursorReady&&hwCursorMode==2&&!hwCursorTest&&cursorMap&&cursorVram&&cursorStage&&
  cursorMcAddr&&cursorMcAddr>=scanoutMcAddr&&cursorMcAddr-scanoutMcAddr<=UINT64_MAX-fbPhysBase&&
  fbWidth==3840&&fbHeight==2160&&rmmio&&ipDiscovery.isValid();
}
bool RDNA4FB::dpCursorIngress(){
 if(dpWriters.closing()||dpMode.phase()==n48dpmode2::Fault)return false;
 const auto s=dpMode.phase();
 return !dpWriters.held()||s==n48dpmode2::Initial60||s==n48dpmode2::Live160||s==n48dpmode2::Returned60;
}
bool RDNA4FB::dpCursorGuard(void*p){
 auto*s=static_cast<RDNA4FB*>(p);
 return s->dpSibling&&s->dpWriters.healthy()&&s->dpCursorCapable()&&s->dpMode.phase()==n48dpmode2::CursorFrozen;
}
bool RDNA4FB::dpCursorRead(void*p,uint32_t seg,uint32_t off,uint32_t*v){
 auto*s=static_cast<RDNA4FB*>(p);
 if(!v||!dpCursorGuard(p)||!dcn41_dp_cursor_mask(seg,off,false))return false;
 // Never read a powered-down secondary HUBP after the single-pipe restore.
 if(seg==2&&((off>=0x90d&&off<=0x914)||(off>=0x1132&&off<=0x1137)||off==0x8e7||off==0x88b))return false;
 *v=s->regReadDmu(static_cast<uint8_t>(seg),off);return *v!=UINT32_MAX&&dpCursorGuard(p);
}
bool RDNA4FB::dpCursorWrite(void*p,uint32_t seg,uint32_t off,uint32_t v){
 auto*s=static_cast<RDNA4FB*>(p);uint32_t old=0;
 const uint32_t mask=dcn41_dp_cursor_mask(seg,off,true),status=dcn41_dp_cursor_status_mask(seg,off);
 if(!mask||!dpCursorRead(p,seg,off,&old)||((old^v)&~(mask|status))||(v&status))return false;
 return s->regWriteDmu(static_cast<uint8_t>(seg),off,v)&&dpCursorGuard(p);
}
void RDNA4FB::dpCursorDelay(void*,uint32_t us){if(us<=1)IODelay(us);}
bool RDNA4FB::dpCursorRestore(){
 if(!dpCursorGuard(this)||dpCursorReturn.state)return false;
 const auto&f=dpCursorStore->frame;
 // Freeze held ingress before copying. Restore the original allocation,
 // never the retired private split-cursor slots. Preserve legacy edge clamp.
 for(unsigned i=0;i<n48cursor::Pixels;i++)cursorVram[i]=f.pixels[i];
 __sync_synchronize();
 for(unsigned i=0;i<n48cursor::Pixels;i++)if(cursorVram[i]!=f.pixels[i]){dpMode.fault();return false;}
 const bool on=f.visible&&f.x<3840&&f.y<2160&&int64_t(f.x)+f.width>0&&int64_t(f.y)+f.height>0;
 const uint32_t x=f.x<0||f.x>=3840?0u:uint32_t(f.x),y=f.y<0||f.y>=2160?0u:uint32_t(f.y);
 dcn41_dp_cursor_image img{cursorMcAddr,x,y,f.width,f.height,on};
 dcn41_dp_cursor_io io{this,dpCursorRead,dpCursorWrite,dpCursorGuard,dpCursorDelay};
 const uint32_t curPixKhz=(mainList()&&mainRows[0].pixKhz)?mainRows[0].pixKhz:533250u;
 if(!dcn41_dp_cursor_restore_single(&dpCursorReturn,&io,&img,dpOldColor,curPixKhz,dpProviderNow()/1000)){
  dpMode.fault();return false;
 }
 return true;
}
IOReturn RDNA4FB::callPlatformFunction(const OSSymbol*fn,bool wait,void*p1,void*p2,void*p3,void*p4){
 if(fn&&fn->isEqualTo(N48_AUX_OWNER_CHECK_FUNCTION)){
  if(wait||p4)return kIOReturnBadArgument;
  return i2cOwnerCheck(p1,p2,p3);
 }
 const bool writers=fn&&fn->isEqualTo(N48_FB_WRITERS_FUNCTION);
 const bool probe=fn&&fn->isEqualTo(N48_DP_CURSOR_PROBE_FUNCTION);
 const bool abortProbe=fn&&fn->isEqualTo(N48_DP_ABORT_PROBE_FUNCTION);
 const bool cursor=fn&&fn->isEqualTo(N48_DP_CURSOR_FUNCTION);
 const bool cursorMeta=fn&&fn->isEqualTo(N48_DP_CURSOR_META_FUNCTION);
 const bool mode2=fn&&fn->isEqualTo(N48_DP_MODE2_FUNCTION);
 const bool mode1=fn&&fn->isEqualTo(N48_DP_MODE_FUNCTION);
 const bool want=fn&&fn->isEqualTo(N48_DP_WANT_FUNCTION);   // A1b
 const bool hdr=fn&&fn->isEqualTo(N48_DP_HDR_FUNCTION);     // HDR stage 2
 const bool mainRates=fn&&fn->isEqualTo(N48_MAIN_RATES_FUNCTION);   // Navi48MainRates.h
 const bool vrr=fn&&fn->isEqualTo(N48_DP_VRR_FUNCTION);   // Navi48DpVrr.h
 if(!writers&&!probe&&!abortProbe&&!cursor&&!cursorMeta&&!mode2&&!mode1&&!want&&!hdr&&!mainRates&&!vrr)return super::callPlatformFunction(fn,wait,p1,p2,p3,p4);
 if(!dpProtocolLock||wait||p4||!p1||!p2||!p3)return kIOReturnBadArgument;
 auto*caller=OSDynamicCast(IOService,static_cast<OSObject*>(p1));
 if(!caller||!caller->metaCast("Navi48Bringup")||caller->getProvider()!=pciDevice||caller->isInactive())return kIOReturnNotPermitted;
 DpProviderLock locked(dpProtocolLock);
 if(dpWriters.closing())return kIOReturnOffline;
 if(mainRates)return mainRatesCall(p2,p3);
 if(want){
  // (roadmap-4k160 A1b) READ ONLY. Which mode macOS selected last (setDisplayMode records it under this lock). No
  // sibling is needed and nothing changes here; the bring-up kext decides what to do with the answer (Navi48DpWant.h).
  const auto&q=*static_cast<const n48dpwant::Want*>(p2);auto&o=*static_cast<n48dpwant::Want*>(p3);
  if(q.version!=1||q.size!=sizeof(q)||q.active||q.milliHz||q.changes||q.reserved||q.changedAtNs)return kIOReturnBadArgument;
  o={};
  if(__atomic_load_n(&dpModesState,__ATOMIC_ACQUIRE)>=2u){   // Two or three modes
   o.active=1;o.milliHz=rdna4modes::mode_milli_hz(rdna4modes::rate_id(__atomic_load_n(&dpWantedMode,__ATOMIC_ACQUIRE)));
   if(!o.milliHz)o.milliHz=60000u;
   o.changes=__atomic_load_n(&dpModeChanges,__ATOMIC_ACQUIRE);o.changedAtNs=dpWantedAtNs;
  }
  return kIOReturnSuccess;
 }
 if(vrr){
  // READ ONLY. Whether macOS selected a Variable copy, and its range (the EDID's bottom, the 160 Hz mode's top).
  // (version 2) any main monitor: the exact rate of the selected row and its id in the foreign-monitor list (Navi48DpVrr.h).
  // A version-1 caller gets the 32 bytes it knows, and only the qualified monitor's answer.
  const auto&q=*static_cast<const n48dpvrr::State*>(p2);
  const bool v1=q.version==1&&q.size==n48dpvrr::kV1Size,v2=q.version==2&&q.size==sizeof(n48dpvrr::State);
  if((!v1&&!v2)||q.wanted||q.minHz||q.modeHz||q.changes||q.changedAtNs||(v2&&(q.modeMilliHz||q.rateId)))return kIOReturnBadArgument;
  n48dpvrr::State o{};
  if(__atomic_load_n(&vrrState,__ATOMIC_ACQUIRE)==2u&&__atomic_load_n(&vrrWanted,__ATOMIC_ACQUIRE)){
   if(mainList()){
    const uint32_t rid=rdna4modes::rate_id(__atomic_load_n(&dpWantedMode,__ATOMIC_ACQUIRE));const n48mainrates::Row*row=mainRow(rid);
    if(row&&!v1&&vrrMainRowOk(rid,vrrRange)){o.wanted=1;o.minHz=vrrRange.minHz;o.modeMilliHz=row->milliHz;o.modeHz=(row->milliHz+500u)/1000u;o.rateId=rid;}
   }else{o.wanted=1;o.minHz=vrrRange.minHz;o.modeHz=160u;o.modeMilliHz=160000u;}
  }
  o.changes=__atomic_load_n(&vrrChanges,__ATOMIC_ACQUIRE);o.changedAtNs=vrrChangedAtNs;
  if(v1){o.version=1;o.size=n48dpvrr::kV1Size;memcpy(p3,&o,n48dpvrr::kV1Size);}else memcpy(p3,&o,sizeof(o));
  return kIOReturnSuccess;
 }
 if(hdr){
  // (HDR stage 2) READ ONLY. Whether macOS selected an HDR10 twin mode, and the packet for it (built from this monitor's
  // EDID when HDR was decided). The bring-up kext sends it only while the link is stable (Navi48DpHdr.h).
  const auto&q=*static_cast<const n48dphdr::State*>(p2);auto&o=*static_cast<n48dphdr::State*>(p3);
  if(q.version!=1||q.size!=sizeof(q)||q.wanted||q.changes||q.flags||q.changedAtNs)return kIOReturnBadArgument;
  o={};
  const bool decided=__atomic_load_n(&hdrState,__ATOMIC_ACQUIRE)>=2u;
  if(decided&&hdrSdpOk&&(hdrSwitch&rdna4hdr::kSwSignal)&&(hdrSwitch&rdna4hdr::kSwTwins)&&(hdrSwitch&rdna4hdr::kSwTiming)&&
     __atomic_load_n(&hdrWanted,__ATOMIC_ACQUIRE)){
   o.wanted=1;memcpy(o.sdp,hdrSdp,sizeof(o.sdp));
   if(hdrVscSink&&(hdrSwitch&rdna4hdr::kSwVsc))o.flags|=n48dphdr::FlagVsc;   // BT.2020 colorimetry in a VSC SDP
  }
  // The 10-bit desktop is offered with HDR (the same monitor rule) and its own switch bit; asked when IOPresentment gathers.
  if(decided&&(hdrSwitch&rdna4hdr::kSw10Bit))o.flags|=n48dphdr::Flag10Bit;
  o.changes=__atomic_load_n(&hdrChanges,__ATOMIC_ACQUIRE);o.changedAtNs=hdrChangedAtNs;
  return kIOReturnSuccess;
 }
 if(abortProbe){
  const auto&q=*static_cast<const n48dpmode2::AbortProbe*>(p2);auto&o=*static_cast<n48dpmode2::AbortProbe*>(p3);
  if(q.version!=1||q.size!=sizeof(q)||q.supported||q.reserved)return kIOReturnBadArgument;
  // Also before ANOTHER round of the same sibling (Released60, writers given back).
  o={};o.supported=dpWriters.isReady()&&!dpWriters.held()&&dpCursorCapable()&&
   (dpMode.phase()==n48dpmode2::Initial60||(dpSibling==caller&&dpMode.phase()==n48dpmode2::Released60));
  return kIOReturnSuccess;
 }
 if(probe){
  const auto&q=*static_cast<const n48cursor::Probe*>(p2);auto&o=*static_cast<n48cursor::Probe*>(p3);
  if(q.version!=n48cursor::Version||q.size!=sizeof(q)||q.reserved)return kIOReturnBadArgument;
  o={};o.ready=dpWriters.isReady()&&!dpWriters.held()&&dpCursorCapable();
  if(o.ready){o.source=n48cursor::LegacyHardware;o.ownership=n48cursor::PrivateHardware;
   o.sequence=dpCursorStore->frame.sequence;o.imageSequence=dpCursorStore->frame.imageSequence;}
  return kIOReturnSuccess;
 }
 if(writers){
  const auto&q=*static_cast<const n48fbw::Message*>(p2);auto&o=*static_cast<n48fbw::Message*>(p3);
  o={};if(q.op!=n48fbw::Begin&&q.op!=n48fbw::Poll)return kIOReturnBadArgument;
  if(q.op==n48fbw::Begin&&!dpSibling){
   if(!dpCursorCapable()||!dpWriters.isReady())return kIOReturnNotReady;
   const n48fbw::Range oldCursor{fbPhysBase+(cursorMcAddr-scanoutMcAddr),n48cursor::Pixels*4};
   if(!n48fbw::disjoint(q,{fbPhysBase,fbLength},oldCursor)||q.held||q.ready||q.closing||q.active)return kIOReturnBadArgument;
   const uint32_t lo=regReadDmu(2,0x67a),hi=regReadDmu(2,0x67b),sz=regReadDmu(2,0x67c),cm=regReadDmu(2,0xcf1);
   if(lo==UINT32_MAX||hi==UINT32_MAX||sz==UINT32_MAX||cm==UINT32_MAX||
      (((uint64_t)(hi&0xffff)<<32)|lo)!=cursorMcAddr||
      (sz&0x1ff01ffu)!=(dpCursorStore->frame.width<<16|dpCursorStore->frame.height)||
      (cm&0x10070u)!=0x20u)return kIOReturnNotReady;
   if(!dpWriters.begin())return kIOReturnNotReady;
   dpOwner=q;dpSibling=caller;caller->retain();retain();dpSelfPinned=true;
   dpOldWidth=dpCursorStore->frame.width;dpOldHeight=dpCursorStore->frame.height;dpOldColor=cm&0xfeu;
   if(!dpMode.bind(q)){dpMode.fault();return kIOReturnError;}
  }
  // (roadmap-4k160 827, D1b-2) the SAME sibling begins ANOTHER round after it released the writers at the end of
  // the previous one (Released60). Exactly the first Begin's physical checks (the legacy hardware cursor is back and matches the
  // CPU frame), then the writer gate is taken again, the new owner message (same lease and generation) replaces the old one and
  // the mode control goes back to Initial60. Nothing is retained or released here; the retained objects of the first Begin stay.
  else if(q.op==n48fbw::Begin&&dpSibling==caller&&dpMode.phase()==n48dpmode2::Released60&&!dpWriters.held()){
   if(!dpCursorCapable()||!dpWriters.isReady())return kIOReturnNotReady;
   const n48fbw::Range oldCursor{fbPhysBase+(cursorMcAddr-scanoutMcAddr),n48cursor::Pixels*4};
   if(!n48fbw::disjoint(q,{fbPhysBase,fbLength},oldCursor)||q.held||q.ready||q.closing||q.active||
      q.lease!=dpOwner.lease||q.generation!=dpOwner.generation)return kIOReturnBadArgument;
   const uint32_t lo=regReadDmu(2,0x67a),hi=regReadDmu(2,0x67b),sz=regReadDmu(2,0x67c),cm=regReadDmu(2,0xcf1);
   if(lo==UINT32_MAX||hi==UINT32_MAX||sz==UINT32_MAX||cm==UINT32_MAX||
      (((uint64_t)(hi&0xffff)<<32)|lo)!=cursorMcAddr||
      (sz&0x1ff01ffu)!=(dpCursorStore->frame.width<<16|dpCursorStore->frame.height)||
      (cm&0x10070u)!=0x20u)return kIOReturnNotReady;
   if(!dpWriters.begin())return kIOReturnNotReady;
   dpOwner=q;
   dpOldWidth=dpCursorStore->frame.width;dpOldHeight=dpCursorStore->frame.height;dpOldColor=cm&0xfeu;
   dpCursorReturn={};
   if(!dpMode.rebind_released(q)){dpMode.fault();return kIOReturnError;}
   FBLOG("dp provider: round re-begin accepted (writers held again, mode control back to Initial60)");
  }
  if(caller!=dpSibling||!n48fbw::identity(dpOwner,q))return kIOReturnNotPermitted;
  o=dpOwner;o.op=q.op;o.held=dpWriters.held();o.ready=dpWriters.isReady();o.closing=dpWriters.closing();o.active=dpWriters.active();
  return dpMode.phase()==n48dpmode2::Fault?kIOReturnError:kIOReturnSuccess;
 }
 if(caller!=dpSibling)return kIOReturnNotReady;
 if(mode2&&static_cast<const n48dpmode2::Request*>(p2)->op==n48dpmode2::Quarantine){
  const auto&q=*static_cast<const n48dpmode2::Request*>(p2);auto&o=*static_cast<n48dpmode2::Reply*>(p3);
  if(dpModeProtocol==1||!dpMode.apply(q,dpProviderNow(),dpWriters))return kIOReturnNotPermitted;
  o={n48dpmode2::Version,sizeof(o),dpMode.milliHz(),dpMode.phase()};return kIOReturnSuccess;
 }
 if(!dpWriters.healthy())return kIOReturnNotReady;
 if(cursor||cursorMeta){
  const auto&q=*static_cast<const n48cursor::Request*>(p2);
  if(q.version!=n48cursor::Version||q.size!=sizeof(q)||!n48fbw::identity(dpOwner,q.owner)||!dpCursorCapable()||
     dpMode.phase()==n48dpmode2::Fault)return kIOReturnBadArgument;
  bool disjoint=false;
  if(q.storage.base||q.storage.bytes){
   if(!n48fbw::valid(q.storage)||(q.storage.base&8191u)||q.storage.bytes!=4ull*n48cursor::Pixels*4||
      n48fbw::overlap(q.storage,{fbPhysBase,fbLength})||
      n48fbw::overlap(q.storage,{fbPhysBase+(cursorMcAddr-scanoutMcAddr),n48cursor::Pixels*4}))return kIOReturnNotPermitted;
   for(unsigned i=0;i<dpOwner.count;i++)if(n48fbw::overlap(q.storage,dpOwner.ranges[i]))return kIOReturnNotPermitted;
   disjoint=true;
  }
  if(cursorMeta){
   auto&o=*static_cast<n48cursor::MetaSnapshot*>(p3);
   bzero(&o,sizeof(o));o.version=n48cursor::Version;o.size=sizeof(o);o.oldMc=cursorMcAddr;
   o.hardwareReady=1;o.hardwareMode=hwCursorMode;o.oldWidth=dpOldWidth;o.oldHeight=dpOldHeight;
   o.storageDisjoint=disjoint;o.source=n48cursor::LegacyHardware;o.ownership=n48cursor::PrivateHardware;
   n48cursor::fill_meta(o.frame,dpCursorStore->frame);return kIOReturnSuccess;
  }
  auto&o=*static_cast<n48cursor::Snapshot*>(p3);
  bzero(&o,sizeof(o));o.version=n48cursor::Version;o.size=sizeof(o);o.oldMc=cursorMcAddr;
  o.hardwareReady=1;o.hardwareMode=hwCursorMode;o.oldWidth=dpOldWidth;o.oldHeight=dpOldHeight;
  o.storageDisjoint=disjoint;o.source=n48cursor::LegacyHardware;o.ownership=n48cursor::PrivateHardware;
  memcpy(&o.frame,&dpCursorStore->frame,sizeof(o.frame));return kIOReturnSuccess;
 }
 const uint64_t now=dpProviderNow();
 if(mode1){
  const auto&q=*static_cast<const n48dpmode::Request*>(p2);auto&o=*static_cast<n48dpmode::Reply*>(p3);
  if(dpModeProtocol==2||q.version!=n48dpmode::Version||q.size!=sizeof(q)||q.reserved||!n48fbw::identity(dpOwner,q.owner))return kIOReturnBadArgument;
  if(q.op==n48dpmode::Check&&dpPublishedMilliHz==60000)dpModeProtocol=1;
  else if(q.op==n48dpmode::Publish&&dpModeProtocol==1&&dpPublishedMilliHz==60000&&n48dpmode::valid(q,now)){
   __atomic_store_n(&dpPublishedMilliHz,120000u,__ATOMIC_RELEASE);__atomic_store_n(&vblPeriodUS,8333u,__ATOMIC_RELEASE);
  }else return kIOReturnNotReady;
  o={n48dpmode::Version,sizeof(o),dpPublishedMilliHz,dpPublishedMilliHz==120000?2u:0u};return kIOReturnSuccess;
 }
 const auto&q=*static_cast<const n48dpmode2::Request*>(p2);auto&o=*static_cast<n48dpmode2::Reply*>(p3);
 if(dpModeProtocol==1||!dpMode.matches(q))return kIOReturnBadArgument;
 if(q.op==n48dpmode2::AbortUntouched60||q.op==n48dpmode2::AbortRetired60){
  // A read-only physical check, before changing the CPU protocol. Initial60
  // alone cannot prove that a partial cursor write did not occur.
  const uint32_t lo=regReadDmu(2,0x67a),hi=regReadDmu(2,0x67b),sz=regReadDmu(2,0x67c),
   ctl=regReadDmu(2,0x679),cm=regReadDmu(2,0xcf1);
  if(!dpCursorCapable()||dpMode.phase()!=n48dpmode2::Initial60||lo==UINT32_MAX||hi==UINT32_MAX||
     sz==UINT32_MAX||ctl==UINT32_MAX||cm==UINT32_MAX||
     (((uint64_t)(hi&0xffff)<<32)|lo)!=cursorMcAddr||(sz&0x1ff01ffu)!=(dpOldWidth<<16|dpOldHeight)||
     (cm&0x10070u)!=0x20u||
     (q.op==n48dpmode2::AbortRetired60&&((ctl|cm)&1u)))return kIOReturnNotReady;
 }
 if(q.op==n48dpmode2::RestoreCursor||q.op==n48dpmode2::PollCursor){
  if(!dpMode.cursorRequest(q))return kIOReturnNotReady;
  if(q.op==n48dpmode2::RestoreCursor){if(!dpCursorRestore())return kIOReturnError;}
  else if(dcn41_dp_cursor_poll_single(&dpCursorReturn,now/1000)){
   cursorCtlBase=dpCursorReturn.control;hwCursorVisible=dpCursorReturn.image.visible;
   if(!dpMode.cursorRestored())return kIOReturnError;
  }else if(dpCursorReturn.state==3){dpMode.fault();return kIOReturnError;}
 }else if(!dpMode.apply(q,now,dpWriters))return kIOReturnNotReady;
 dpModeProtocol=2;o={n48dpmode2::Version,sizeof(o),dpMode.milliHz(),dpMode.phase()};
 if(q.op==n48dpmode2::Publish160||q.op==n48dpmode2::Publish60){
  __atomic_store_n(&dpPublishedMilliHz,o.milliHz,__ATOMIC_RELEASE);
  __atomic_store_n(&vblPeriodUS,o.milliHz==160000?6250u:o.milliHz==120000?8333u:o.milliHz==144000?6952u:(o.milliHz?1000000000u/o.milliHz:16667u),__ATOMIC_RELEASE);   // The 120/144/160/dp4k pair rates
 }
 // Keep retained old/private allocations and sibling pinned through reboot.
 // ReleaseWriters opens admission only; it does not free a GPU allocation.
 return kIOReturnSuccess;
}

// (Navi48MainRates.h) the unqualified main monitor's own rates. Called by the bring-up kext only (checked above), under the
// provider lock. OpTable: taken once, only with the switch, only for an unqualified monitor and only before macOS has asked for the mode
// list (the list never changes under WindowServer). OpWant: READ ONLY, the rate id macOS selected last. OpNow: what the pipe scans now.
IOReturn RDNA4FB::mainRatesCall(const void*p2,void*p3){
 const auto&q=*static_cast<const n48mainrates::Msg*>(p2);auto&o=*static_cast<n48mainrates::Msg*>(p3);
 if(q.version!=n48mainrates::kVersion||q.size!=sizeof(q))return kIOReturnBadArgument;
 o=n48mainrates::Msg{};o.op=q.op;
 if(q.op==n48mainrates::OpTable){
  if(!n48mainrates::table_ok(q))return kIOReturnBadArgument;
  const bool qualified=rdna4modes::monitor_qualified(edidData,edidLen);
  if(!mainSwitch||qualified||__atomic_load_n(&listServed,__ATOMIC_ACQUIRE)||__atomic_load_n(&mainRowCount,__ATOMIC_ACQUIRE)||
     q.rows[0].width!=fbWidth||q.rows[0].height!=fbHeight){
   FBLOG("main rates: the kext's table of %u mode(s) NOT taken (switch %u, qualified monitor %u, list already served %u, rows %ux%u vs panel %ux%u)",
         (unsigned)q.count,(unsigned)mainSwitch,(unsigned)qualified,(unsigned)__atomic_load_n(&listServed,__ATOMIC_ACQUIRE),
         (unsigned)q.rows[0].width,(unsigned)q.rows[0].height,(unsigned)fbWidth,(unsigned)fbHeight);
   return kIOReturnSuccess;   // accepted stays 0
  }
  for(uint32_t i=0;i<q.count;++i)mainRows[i]=q.rows[i];
  __atomic_store_n(&mainNowId,1u,__ATOMIC_RELEASE);__atomic_store_n(&mainNowMilliHz,q.rows[0].milliHz,__ATOMIC_RELEASE);
  __atomic_store_n(&mainRowCount,q.count,__ATOMIC_RELEASE);
  o.accepted=1;
  char t[160];size_t at=0;t[0]=0;
  for(uint32_t i=0;i<q.count&&at<sizeof(t);++i)at+=(size_t)snprintf(t+at,sizeof(t)-at,"%s%u.%03u",i?", ":"",(unsigned)(q.rows[i].milliHz/1000u),(unsigned)(q.rows[i].milliHz%1000u));
  setProperty("RDNA4,MainRates",t);
  FBLOG("main rates: the monitor's own rates are offered: %s Hz (%u x %u)",t,(unsigned)fbWidth,(unsigned)fbHeight);
  return kIOReturnSuccess;
 }
 if(q.op==n48mainrates::OpWant){
  if(mainList()){
   o.wanted=rdna4modes::rate_id(__atomic_load_n(&dpWantedMode,__ATOMIC_ACQUIRE));
   o.changes=__atomic_load_n(&dpModeChanges,__ATOMIC_ACQUIRE);o.changedAtNs=dpWantedAtNs;
  }
  return kIOReturnSuccess;
 }
 if(q.op==n48mainrates::OpNow){
  if(!mainRow(q.now))return kIOReturnBadArgument;
  __atomic_store_n(&mainNowId,q.now,__ATOMIC_RELEASE);__atomic_store_n(&mainNowMilliHz,q.nowMilliHz,__ATOMIC_RELEASE);
  if(q.nowMilliHz)__atomic_store_n(&dpPublishedMilliHz,q.nowMilliHz,__ATOMIC_RELEASE);
  char t[64];snprintf(t,sizeof(t),"mode %u, %u.%03u Hz measured",(unsigned)q.now,(unsigned)(q.nowMilliHz/1000u),(unsigned)(q.nowMilliHz%1000u));
  setProperty("RDNA4,MainRateNow",t);
  FBLOG("main rates: the pipe scans %s",t);
  return kIOReturnSuccess;
 }
 return kIOReturnBadArgument;
}
