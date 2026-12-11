// One-shot private DP4K120 coordinator, selector21; disabled until all runtime
// qualifications exist. Kernel-private3-slot destinations receive only bounded
// trusted final copies. Metal staging/HDMI rendering can continue after actual
// paired scanout activation. No automatic4K60, release or retry on failure.
// Included inside n48dcn after transport/commit. No live install authorization.
void dpltHdmiTouch();   // defined beside hdmiLeaseFinish: keeps the HDMI idle timer from undoing the handoff (as that does)
namespace {
// Implementation is present for a controlled trial. The opt-in only admits GO;
// current owner, clocks, frontend, receiver and cursor are still checked at runtime.
// This flag is not a claim of hardware qualification or a successful120Hz desktop.
constexpr bool kDpLinkTestQualified = true;
uint32_t gDpLtRan = 0, gDpLtBusy = 0;
bool dpOperationAcquire() {
// VCN45-BEGIN
 if(!n48psp::allowOuter(n48psp::Outer::Display))return false;
// VCN45-END
 if(!n48auxowner::roundAcquire(gDpLtBusy,[](){return ::now_ns()/1000;},[](unsigned ms){IOSleep(ms);}))return false;
 vrrOpWait();   // A VRR look that uses AUX ends first (navi48_vrr.inc)
 return true;
}
uint32_t gDpLtOperationSeen = 0; // independent of legacy untouched-GO retry policy
bool dplt_armed() { uint32_t v = 0; return PE_parse_boot_argn("navi48-dp120-linktest", &v, sizeof(v)) && v == 1u; }
bool dplt_closing() { return __atomic_load_n(&gTrialClosing, __ATOMIC_ACQUIRE) != 0u; }
// Same-PCI CPU-only v3 ingress probe. Software ingress must convert an actual
// current image while IOGraphics still owns the software cursor. It does not
// claim hardwareReady. The later owned snapshot and disabled-engine capture
// remain mandatory; no lease, pause, firmware or register write occurs here.
bool dplt_cursor_ready() {
 if(dpprod::second())return true;   // stage 5: the second display's pointer is its own hardware cursor (navi48_dp2_cursor.inc, 4d), not the engine's
 if(!gDcn.owner)return false;
 auto*pci=gDcn.owner->getProvider();if(!pci)return false;
 uint32_t mode=0;
 if(PE_parse_boot_argn("rdna4-curmode",&mode,sizeof(mode))&&mode==3u)return false;
 OSIterator*it=pci->getChildIterator(gIOServicePlane);if(!it)return false;
 IOFramebuffer*fb=nullptr;unsigned found=0;
 while(auto*o=it->getNextObject()){
  auto*s=OSDynamicCast(IOService,o);
  if(s&&s->metaCast("RDNA4FB")&&s->metaCast("IOFramebuffer")){
   ++found;if(!fb){fb=static_cast<IOFramebuffer*>(s);fb->retain();}
  }
 }
 it->release();
 bool ready=false;
 if(found==1&&fb&&!fb->isInactive()&&fb->getProvider()==pci){
  const OSSymbol*symbol=OSSymbol::withCString(N48_DP_CURSOR_PROBE_FUNCTION);
  if(symbol){
   n48cursor::Probe request{},reply{};
   const auto rc=fb->callPlatformFunction(symbol,false,gDcn.owner,&request,&reply,nullptr);
   ready=rc==kIOReturnSuccess&&reply.version==n48cursor::Version&&reply.size==sizeof(reply)&&
    reply.ready==1u&&!reply.reserved&&reply.sequence&&reply.imageSequence&&reply.imageSequence<=reply.sequence&&
    ((reply.source==n48cursor::LegacyHardware&&reply.ownership==n48cursor::PrivateHardware)||
     (reply.source==n48cursor::SoftwareIngress&&reply.ownership==n48cursor::Software))&&
    !fb->isInactive()&&fb->getProvider()==pci;
   symbol->release();
  }
 }
 if(fb)fb->release();
 return ready;
}
// `off` is in the engine's frame (pipe 0, connector 1): with the engine view on (option 4) the register and word are the 4K's
// (n48view, gDpView); off, the identity. Never on together with the connector exchange (gPortSwap): then the read refuses.
uint32_t dplt_rd2(uint32_t off) {
 if (!gDcn.dev || gDcn.seg[2] + off >= gDcn.dev->rmmioSize / 4) return 0xffffffffu;
 if (gDpView.on && amdgpu::gPortSwap.on) return 0xffffffffu;
 const uint32_t h = n48view::hw_addr(gDpView, gDcn.seg[2] + off);
 if (h >= gDcn.dev->rmmioSize / 4) return 0xffffffffu;
 return n48view::engine_word(gDpView, gDcn.seg[2] + off, dcn_rreg(&gDcn, h));
}
bool dplt_profile_read(void *, uint32_t off, uint32_t *v) { *v = dplt_rd2(off); return *v != 0xffffffffu; }
// DIG1 the DP SST path of OTG0 (the dp60-kayit.py dig1_ok rule).
bool dplt_dig1() {
 const uint32_t fe = dplt_rd2(0x21b7), fec = dplt_rd2(0x21b8), fee = dplt_rd2(0x21b9), bec = dplt_rd2(0x21df), be = dplt_rd2(0x21e0), bee = dplt_rd2(0x21e1);
 if (fe==UINT32_MAX || fec==UINT32_MAX || fee==UINT32_MAX || bec==UINT32_MAX || be==UINT32_MAX || bee==UINT32_MAX) return false;
 return (fe & 7u) == 0 && (fec >> 4 & 1u) && (fee & 1u) && (be >> 8 & 2u) && (bec & 7u) == 0 && (bec >> 4 & 1u) && (bee & 1u);
}
n48dplt::Live dplt_live(dcn41_dp_profile60 *profile) {
 n48dplt::Live l{};
 l.hardwareQualified = kDpLinkTestQualified;
 l.armed = dplt_armed(); l.ran = __atomic_load_n(&gDpLtRan, __ATOMIC_ACQUIRE) != 0u; l.closing = dplt_closing();
 l.display = gDcn.dev && gDcn.armed;
 l.cursorReady = dplt_cursor_ready();
 l.dmub = dm_latched_on() && !gHdmiDmState.poisoned;
 if (l.display) {
  l.otg0H = dplt_rd2(0x1b2a) & 0x7fffu; l.otg0V = dplt_rd2(0x1b2f) & 0x7fffu;
  l.otg2H = dplt_rd2(0x1c2a) & 0x7fffu; l.otg2V = dplt_rd2(0x1c2f) & 0x7fffu;
  uint32_t now = 0, flags = 0; hdmiTrial144State(&now, &flags); l.hdmiMode = flags ? 0u : now;
  if (dpOneDisplay()) { l.otg2H = n48dplt::kHdmiH; l.otg2V = n48dplt::kHdmiV; l.hdmiMode = n48dplt::kHdmiMode165; }   // 852 (H2): no second display, its rows are vacuous
  l.dig1DpSst = dplt_dig1();
  if (dp4kActive()) {
   l.expectedOtg0H = dp4kBootHtotal() - 1u; l.expectedOtg0V = dp4kBootVtotal() - 1u;
   if (profile) { profile->expected_pixel_khz = dp4kBootPixKhz(); profile->expected_htotal = static_cast<uint16_t>(dp4kBootHtotal()); profile->expected_vtotal = static_cast<uint16_t>(dp4kBootVtotal()); }
  }
  l.profile60Valid = dcn41_dp_profile60_capture(profile, nullptr, dplt_profile_read);
  if (IOLock *lk = gScan.lock) { IOLockLock(lk); l.scanAcquired = gScan.acquired && !gScan.restoring && !gScan.wantRestore; IOLockUnlock(lk); }
 }
 l.busy = __atomic_load_n(&gMt.busy, __ATOMIC_ACQUIRE) != 0u || __atomic_load_n(&gDmBusy, __ATOMIC_ACQUIRE) != 0u || (gTrialGate.phase() == n48rates::Gate::Busy || gTrialGate.phase() == n48rates::Gate::Failed);
 return l;
}

static void*gDp160ForwardOwner;
struct DpLinkTest {
 uint32_t targetHz=120; // only the separate private160 coordinator selects160
 // roadmap-4k160 827 (D1b-2): set only by the 160 owner's round re-arm (Dp160Trial::rearm_round_state). A round takes the scan
 // hold again from the completed return, begins the retained framebuffer owner again, and tolerates the two "pipe 3 never used"
 // preflight rows (n48rounds::tolerated_row). Everything else in this class is unchanged.
 bool roundMode=false;
 bool source_precheck(){auto l=dplt_live(&queryProfile);
  if(targetHz==160&&gDp160ForwardOwner==this){l.armed=true;l.ran=false;}
  return n48dplt::pre_check(l)==n48dplt::PreOk;
 }
 bool clock_admission(){if(!gDcn.dev)return false;return targetHz==160?amdgpu::dal_dp_fixed_policy_held(*gDcn.dev,lease):clock_held();}

 amdgpu::N1cRef producerRef{}; n48dp_msg producerToken{};
 amdgpu::N1cDpSnapshot privateFrame{};
 amdgpu::N1cDpFramePool framePool{};
 bool movingActive=false;
 n48dpclock::Qualification clockPolicy=n48dpclock::NoOwner;
 n48dpmem::State memory{};
 dcn41_dp_profile60 queryProfile{};
 Navi48DpSnapshotCopyReport copyReport{};
 bool snapshotPrepared=false,snapshotActive=false;
 bool pauseRequested=false,mutationMarked=false;
 uint32_t quiesceStep=0,quiesceRc=0,quiescePolls=0;
 uint64_t quiesceStart=0;
 DpFramebufferOwner framebuffer;
 uint32_t lease = 0, gen = 0;
 bool leaseTaken = false, holdTaken = false, begun = false, clockPhase = false, live = false;
 uint64_t mc = 0, bytes = 0;
 dcn41_dp_modeset_snapshot snapshot{};   // persistent; never on a kernel stack
 n48dpclock::Report clock{};
 n48dplt::Waits waits{};
 uint8_t base[16]{}, ext[16]{}, dsc[16]{}, fec[1]{};
 bool haveExt = false, measured = false;
 uint32_t sink = 0xffffffffu, dscCheck = 0xffffffffu, mainBefore = 0, mainAfter = 0, hdmiBefore = 0, hdmiAfter = 0;
 uint64_t windowUs = 0, measuredAtNs = 0;

 // After an UNTOUCHED refusal only (no AUX / MMIO / firmware attempt): back to a fresh owner so the user may try again this boot.
 void reset_untouched() {
  producerRef={};producerToken={};pauseRequested=mutationMarked=false;
  quiesceStep=quiesceRc=quiescePolls=0;quiesceStart=0;
  memory={};clockPolicy=n48dpclock::NoOwner;
  privateFrame={};framePool={};copyReport={};snapshotPrepared=snapshotActive=movingActive=false;
  lease = gen = 0; leaseTaken = holdTaken = begun = clockPhase = live = haveExt = measured = false; mc = bytes = 0;
  bzero(&snapshot, sizeof(snapshot)); bzero(&clock, sizeof(clock)); waits = n48dplt::Waits{};
  bzero(base, sizeof(base)); bzero(ext, sizeof(ext)); bzero(dsc, sizeof(dsc)); bzero(fec, sizeof(fec));
  sink = dscCheck = 0xffffffffu; mainBefore = mainAfter = hdmiBefore = hdmiAfter = 0; windowUs = measuredAtNs = 0;
 }
 static bool owned(void *p) { auto &t = *static_cast<DpLinkTest *>(p); return !dplt_closing() && amdgpu::dal_hdmi_owned(t.lease) &&
   dpprod::n1c_dp_pause_drained(t.producerRef,t.producerToken) && t.framebuffer.healthy() &&
   t.snapshotPrepared && dpprod::n1c_dp_snapshot_healthy(t.producerRef,t.producerToken,t.privateFrame); }
 static bool stageOk(void *p, dcn41_dp_modeset_stage st) {
  auto &t = *static_cast<DpLinkTest *>(p);
  return (st == DCN41_DP_MS_BLANK && !t.clockPhase) || amdgpu::dal_dp_clock_held(t.lease);
 }
 bool dpcd(uint32_t a, uint8_t *b, unsigned n) {
  return dcn41_aux1_transfer(&gDpTransport.link.aux_io, &gDpTransport.link.aux, true, false, a, b, n) == DCN41_AUX_OK && gDpTransport.guard();
 }
 // The scanned main allocation: HUBP0's settled address and its known size (console or a registered slot), under the scan lock.
 bool surface() {
  // Stage 5: the second display's engine scans instance 1's surface A, judged by the take-back (sxEngineTakeBack, n48eprod::surface).
  if (dpprod::second()) { mc = dpprod::surfaceA(); bytes = dpprod::allocA(); return mc != 0u && bytes >= 3840ull * 2160ull * 4ull; }
  IOLock *lk = gScan.lock; if (!lk) return false;
  IOLockLock(lk);
  uint64_t cur=0,early=0;bool pending=true;
  ScanGeom geom{};ScanExact exact{};scan_read_geom(&geom);scan_read_exact(&exact);
  // Validate the actual full-frame source before the trusted SDMA copy, not
  // after it in the modeset preflight. No tiled/compressed/VM-translated input.
  bool ok=geom.w==3840u&&geom.h==2160u&&geom.pitchPx==3840u&&
   (geom.fmt==8u||geom.fmt==10u)&&geom.sw==0u&&!geom.dcc&&exact.vmid==0u&&!exact.tmz&&exact.vpStart==0u&&   /* 0.0.997: a 10-bit plane is the same 32 bpp source for the raw copy */
   !gDcn.d.hubp_power_gated[0]&&
   dcn41_hubp_read_primary_addr(&gDcn.d,0,&cur)==DCN41_OK&&cur!=0&&
   dcn41_hubp_is_flip_pending(&gDcn.d,0,&pending,&early)==DCN41_OK&&!pending&&cur==early;
  const uint64_t need = (uint64_t)gScan.pitchPx * 4ull * gScan.height;
  uint64_t size = 0;
  // Never freeze the externally CPU-mapped console as the protected surface.
  if (cur == gScan.consoleMc) ok = false;
  for (uint32_t i = 0; ok && i < n48scan::kMaxSlots; ++i)
   if (gScan.tbl.s[i].used && gScan.tbl.s[i].mc == cur && gScan.tbl.s[i].bytes >= need) size = gScan.tbl.s[i].bytes;
  IOLockUnlock(lk);
  if (!ok || !size) return false;
  mc = cur; bytes = size; return true;
 }
 // ---- n48dpco::Coordinator Parts (forward only) ----
 bool qualified() { const bool ok=kDpLinkTestQualified && dplt_armed() && !dplt_closing(); if(!ok)N48LOG("DP120 qualification refused: enabled %u armed %u closing %u",kDpLinkTestQualified,dplt_armed(),dplt_closing()); return ok; }
 bool abort() { return dplt_closing(); }
 uint64_t now_us() { return ::now_ns() / 1000ull; }
 // No display gate, producer pause or scan hold is closed for this phase.
 // A failed query spends GO and retains the mailbox, not display admission.
 bool memory_query(uint64_t end,bool*attempted) {
  *attempted=memory.attempted;
  if(now_us()>=end||dplt_closing()||!source_precheck())return false;
  gen=scanGeneration();
  lease=hdmiLeaseReserve();if(!lease)return false;leaseTaken=true;
  if(now_us()>=end||dplt_closing()||gen!=scanGeneration())return false;
  const bool ok=amdgpu::dal_dp_memory_qualify(*gDcn.dev,lease,&memory,end);
  *attempted=memory.attempted;
  N48LOG("DP memory query before pause: phase %u first %u sent %u policy %u step %u receipt %llu; firmware %#x interface %#x header %#x U/F levels %u/%u capability-epoch %llu",
   (unsigned)memory.phase,(unsigned)memory.first,memory.attempted,memory.policyAttempted,memory.step,
   (unsigned long long)memory.receipt,memory.firmware,memory.driverIf,memory.header,memory.u.count,memory.f.count,
   (unsigned long long)memory.capabilityEpoch);
  return ok&&now_us()<end&&!dplt_closing()&&gen==scanGeneration()&&amdgpu::dal_dp_memory_ready(lease);
 }
 // 691: before the producer pause. Put pad 2 in AUX mode as Linux does, then
 // check every boot-proof register rule the transport will require after the
 // pause. A mismatch now stops GO with both displays still presenting.
 bool route_ready() {
  if(!gDcn.dev||!gDcn.armed)return false;
  const uint32_t mask=dplt_rd2(n48dpboot::kDdc2Mask),ctl=dplt_rd2(n48dpboot::kAuxCtrl5);
  uint32_t want=0;
  const auto step=n48dpboot::aux_pad_step(mask,ctl,want);
  if(step==n48dpboot::PadBad){N48LOG("DP120 route refused before pause: DDC2_MASK 0x%08x AUX_CTRL_5 0x%08x (pad 2 not in AUX mode)",mask,ctl);return false;}
  if(step==n48dpboot::PadClear){
   const uint32_t a=gDcn.seg[2]+n48dpboot::kAuxCtrl5;
   if(!dcn41_allow_write(&gDcn.allow,a,want,"dp120-aux-pad")){N48LOG("DP120 route refused before pause: allowlist denied AUX_CTRL_5 0x%x",a);return false;}
   if(!dpvWrite(a,want))return false;   // stage 5: through the view (the 4K's pad), as the read above
   const uint32_t back=dplt_rd2(n48dpboot::kAuxCtrl5);
   N48LOG("DP120 AUX pad 2: DDC_PAD2_I2CMODE 1 -> 0 (AUX_CTRL_5 0x%08x -> 0x%08x, read back 0x%08x)",ctl,want,back);
   if(back!=want)return false;
  }
  uint32_t off=0,val=0;
  const int bad=n48dpboot::first_failing_rule([](uint32_t o){return dplt_rd2(o);},off,val);
  if(bad>=0){N48LOG("DP120 route refused before pause: boot-proof rule %d seg2+0x%x = 0x%08x",bad,off,val);return false;}
  // 692: the executor's preflight words too (power, native profile, color
  // bypass, unused pipe 3, DET), read only; update-lock rows stay post-pause.
  dcn41_dp_ms_precheck pc{};
  const auto readSeg=[](void*,unsigned seg,uint32_t o,uint32_t*v){
   if(seg<1||seg>3||!gDcn.dev)return false;
   const uint64_t a=(uint64_t)gDcn.seg[seg]+o;if(a>=gDcn.dev->rmmioSize/4)return false;
   *v=dpvRead((uint32_t)a);return *v!=0xffffffffu;};   // stage 5: the profile's rows are the engine's
  if(roundMode&&targetHz==160){
   // 827: every failing row is looked at; only the two rows that say "pipe 3 was never used" may fail.
   dcn41_dp_ms_precheck rows[8]{};
   const unsigned failing=dcn41_dp160_modeset_precheck_all(nullptr,readSeg,rows,8);
   unsigned foreign=failing>8u?failing-8u:0u;
   for(unsigned i=0;i<failing&&i<8u;++i)if(!n48rounds::tolerated_row(rows[i].segment,rows[i].offset,rows[i].mask,rows[i].expected)){
    ++foreign;
    N48LOG("DP160 round route refused before pause: frontend preflight row %u reason %u seg%u+0x%x mask 0x%08x expected 0x%08x observed 0x%08x",
     rows[i].index,rows[i].reason,rows[i].segment,rows[i].offset,rows[i].mask,rows[i].expected,rows[i].observed);
   }
   {uint32_t fc3=0xffffffffu;   // 829: see n48rounds::pipe3_flip_idle
    if(!readSeg(nullptr,2,n48rounds::kPipe3FlipControl,&fc3)||!n48rounds::pipe3_flip_idle(fc3)){
     N48LOG("DP160 round route refused before pause: HUBPREQ3_DCSURF_FLIP_CONTROL 0x%08x (update lock or pending flip left on pipe 3)",fc3);return false;}}
   if(foreign)return false;
   if(!receiver_ready())return false;
   N48LOG("DP160 round route ready before pause: AUX pad 2 in AUX mode, boot-proof words match, frontend preflight %u tolerated row(s), receiver qualified",failing);
   return true;
  }
  const int row=(targetHz==160?dcn41_dp160_modeset_precheck:dcn41_dp_modeset_precheck)(nullptr,readSeg,&pc);
  if(row>=0){N48LOG("DP120 route refused before pause: frontend preflight row %d reason %u seg%u+0x%x mask 0x%08x expected 0x%08x observed 0x%08x",
   row,pc.reason,pc.segment,pc.offset,pc.mask,pc.expected,pc.observed);return false;}
  if(!receiver_ready())return false;
  N48LOG("DP120 route ready before pause: AUX pad 2 in AUX mode, boot-proof and frontend preflight words match, receiver qualified");
  return true;
 }
 // 693: the transport's receiver proof (five native DPCD reads), run while both
 // displays still present. Reads only; the AUX controller registers it writes are
 // the same AUX1 set the transport uses. A failed transfer releases the SW AUX
 // request as Linux release_engine does, then GO stops before the pause.
 struct AuxProbe {
  static bool rd(void*,uint32_t off,uint32_t*v){
   if(!(off==0x16ce||off==0x16cf||off==0x16d0||off==0x16d1||off==0x16d2||off==0x16d4))return false;
   *v=dplt_rd2(off);return *v!=0xffffffffu;
  }
  static bool wr(void*,uint32_t off,uint32_t v){
   if(!(off==0x16cf||off==0x16d0||off==0x16d1||off==0x16d4)||!gDcn.dev)return false;
   const uint32_t a=gDcn.seg[2]+off;
   if(!dcn41_allow_write(&gDcn.allow,a,v,"dp120-aux-probe"))return false;
   return dpvWrite(a,v);   // stage 5: the same AUX engine the reads above see
  }
  static bool ok(void*){return gDcn.dev&&gDcn.armed&&!dplt_closing();}
  static void wait(void*,uint32_t us){IODelay(us);}
 };
 // roadmap-4k160 790: the sink's own view of the live link (DPCD reads only), logged once after op 6 reached Live.
 // Uses the owned transport AUX while its guard still holds; otherwise the same raw AUX1 probe as receiver_ready
 // with a private engine state (a failed read then cannot poison the retained transport).
 void log_sink_status(const char*where){
  const bool owned=gDpTransport.guard();
  const dcn41_aux1_io probe{nullptr,AuxProbe::rd,AuxProbe::wr,AuxProbe::ok,AuxProbe::wait};
  dcn41_aux1_state own{};
  auto rd=[&](uint32_t a,uint8_t*p,unsigned n){
   return (owned?dcn41_aux1_transfer(&gDpTransport.link.aux_io,&gDpTransport.link.aux,true,false,a,p,n)
                :dcn41_aux1_transfer(&probe,&own,true,false,a,p,n))==DCN41_AUX_OK;};
  uint8_t cfg[9]{},lst[16]{},e1[8]{},e2[8]{},fecSt[3]{},fecReady=0,dscEn=0,sinkPower=0;
  const bool ok=rd(0x100,cfg,9)&&rd(0x120,&fecReady,1)&&rd(0x160,&dscEn,1)&&rd(0x200,lst,16)&&rd(0x210,e1,8)&&rd(0x280,fecSt,3)&&rd(0x600,&sinkPower,1);
  bool ok2=false;
  if(ok){IOSleep(100);ok2=rd(0x210,e2,8);}
  N48LOG("DP sink diag (%s): via %s ok %u/%u; 0x100 %02x %02x %02x %02x %02x %02x %02x %02x %02x; 0x120 %02x 0x160 %02x 0x600 %02x; 0x280 %02x %02x %02x",
   where,owned?"transport":"probe",(unsigned)ok,(unsigned)ok2,cfg[0],cfg[1],cfg[2],cfg[3],cfg[4],cfg[5],cfg[6],cfg[7],cfg[8],fecReady,dscEn,sinkPower,fecSt[0],fecSt[1],fecSt[2]);
  N48LOG("DP sink diag (%s): 0x200 %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x",
   where,lst[0],lst[1],lst[2],lst[3],lst[4],lst[5],lst[6],lst[7],lst[8],lst[9],lst[10],lst[11],lst[12],lst[13],lst[14],lst[15]);
  N48LOG("DP sink diag (%s): 0x210 first %02x %02x %02x %02x %02x %02x %02x %02x; after 100 ms %02x %02x %02x %02x %02x %02x %02x %02x",
   where,e1[0],e1[1],e1[2],e1[3],e1[4],e1[5],e1[6],e1[7],e2[0],e2[1],e2[2],e2[3],e2[4],e2[5],e2[6],e2[7]);
  if(!ok||!ok2){
   const auto&x=owned?gDpTransport.link.aux:own;
   N48LOG("DP sink diag (%s): AUX first %u fail_stage %u fail_status 0x%08x fail_reply %u; last 0x%05x len %u attempts %u class %u stage %u status 0x%08x; adapter reason %u",
    where,(unsigned)x.first_error,x.fail_stage,x.fail_status,(unsigned)x.fail_reply,x.last_address,x.last_size,x.last_attempts,(unsigned)x.last_class,x.stage,x.status,
    gDpTransport.stopAdapterReason);
  }
 }
 bool receiver_ready() {
  const dcn41_aux1_io io{nullptr,AuxProbe::rd,AuxProbe::wr,AuxProbe::ok,AuxProbe::wait};
  uint8_t b[16]{},e[16]{},mst=0,power=0,lttpr[4]{};
  struct Read{uint32_t addr;uint8_t*p;unsigned n;} reads[]={{0,b,16},{0x2200,e,16},{0x111,&mst,1},{0x600,&power,1},{0xf0000,lttpr,4}};
  for(const auto&r:reads){
   if(r.addr==0x2200&&dp4kActive()&&!(b[0x0e]&0x80u))continue;
   dcn41_aux1_state st{};
   const auto rc=dcn41_aux1_transfer(&io,&st,true,false,r.addr,r.p,r.n);
   if(rc!=DCN41_AUX_OK){
    bool released=false;
    if(st.engine_held){ // 786: the transfer releases the engine itself unless MMIO failed
     uint32_t arb=0;
     if(AuxProbe::rd(nullptr,0x16d0,&arb))released=AuxProbe::wr(nullptr,0x16d0,(arb&~0x30000u)|0x20000u);
    }
    N48LOG("DP120 receiver refused before pause: DPCD 0x%05x len %u rc %u first %u stage %u status 0x%08x reply %u; SW AUX released %u",
     r.addr,r.n,(unsigned)rc,(unsigned)st.first_error,st.stage,st.status,(unsigned)st.reply,(unsigned)released);
    return false;
   }
  }
  N48LOG("DP120 DPCD 0x000: %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x",
   b[0],b[1],b[2],b[3],b[4],b[5],b[6],b[7],b[8],b[9],b[10],b[11],b[12],b[13],b[14],b[15]);
  N48LOG("DP120 DPCD 0x2200: %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x",
   e[0],e[1],e[2],e[3],e[4],e[5],e[6],e[7],e[8],e[9],e[10],e[11],e[12],e[13],e[14],e[15]);
  N48LOG("DP120 DPCD 0x111 %02x 0x600 %02x 0xf0000: %02x %02x %02x %02x",mst,power,lttpr[0],lttpr[1],lttpr[2],lttpr[3]);
  if(dp4kActive()){
   uint8_t dscCap[16]{},fecCap[1]{};
   auto auxRd=[&](uint32_t addr,uint8_t*p,unsigned n){
    dcn41_aux1_state st{};
    const auto rc=dcn41_aux1_transfer(&io,&st,true,false,addr,p,n);
    if(rc!=DCN41_AUX_OK&&st.engine_held){uint32_t arb=0;if(AuxProbe::rd(nullptr,0x16d0,&arb))(void)AuxProbe::wr(nullptr,0x16d0,(arb&~0x30000u)|0x20000u);}
    return rc==DCN41_AUX_OK;
   };
   if(!auxRd(0x060,dscCap,16)||!auxRd(0x090,fecCap,1)){N48LOG("DP4K receiver refused before pause: DPCD DSC/FEC unreadable");return false;}
   n48dplt::Waits w{};
   const auto chk=n48dp4k::qualify_sink(b,(b[0x0e]&0x80u)?e:nullptr,dscCap,fecCap,mst,power,lttpr,dpPairPixelKhz(),w);
   if(chk!=n48dp4k::RxCheck::Ok){N48LOG("DP4K receiver refused before pause: qualify_sink rc %u for %u kHz",(unsigned)chk,dpPairPixelKhz());return false;}
   return true;
  }
  const auto check=n48dpboot::receiver_check(b,e,mst,power,lttpr);
  if(check!=n48dpboot::RxOk){
   N48LOG("DP120 receiver refused before pause: check %u (1 base caps, 2 extended caps, 3 MST, 4 power, 5 LTTPR)",(unsigned)check);
   return false;
  }
  return true;
 }
 bool preflight(uint64_t end) {
  // Queries ran with both displays live. Recheck the current mode/provider
  // and same scan generation before closing the already-reserved token.
  if(!leaseTaken||!clock_admission()||!amdgpu::dal_dp_memory_held_ready(lease)||clockPolicy!=n48dpclock::Ready||gen!=scanGeneration()||
     !source_precheck())return false;
  if(!route_ready())return false;
  // Reject a known missing cursor before the mutation mark or producer pause.
  // The plan can be stale, so query the actual provider again for GO.
  if(!dplt_cursor_ready()){N48LOG("DP120 preflight refused: cursor image ingress unavailable; producer not paused");return false;}
  const IOReturn ownerRc=dpprod::n1c_dp_pause_owner(gen,&producerRef,&producerToken);
  if(ownerRc!=kIOReturnSuccess){N48LOG("DP120 preflight refused: producer-owner rc 0x%x generation %u",(unsigned)ownerRc,gen);return false;}
  if(!hdmiLeaseClose(lease)){N48LOG("DP120 preflight refused: HDMI reservation close generation %u",gen);return false;}
  const uint64_t drain = now_us() + 200000ull;
  while (!hdmiLeaseReady(lease) && now_us() < drain && now_us() < end && !dplt_closing()) IOSleep(1);
  if (!hdmiLeaseReady(lease)){N48LOG("DP120 preflight refused: HDMI drain lease %u",lease);return false;}
  const auto captureEnd=now_us()+100000ull;
  if(now_us()>=end||!hdmiBuffersCapture(lease,captureEnd<end?captureEnd:end)){N48LOG("DP120 preflight refused: HDMI buffer capture lease %u",lease);return false;}
  if(gen!=scanGeneration()){N48LOG("DP120 preflight refused: producer generation changed");return false;}
  if(!dplt_cursor_ready()){N48LOG("DP120 preflight refused: cursor readiness changed; producer not paused");return false;}
  N48LOG("DP120 preflight ready: generation %u lease %u; main presentation remains open until producer ACK/drain; now %llu deadline %llu closing %u",gen,lease,(unsigned long long)now_us(),(unsigned long long)end,dplt_closing());
  return now_us()<end&&!dplt_closing();
 }
 bool mark_mutation() {
  if(!clock_admission()||!amdgpu::dal_dp_memory_held_ready(lease)||gen!=scanGeneration()||dplt_closing())return false;
  // Sticky before either mark: a partial software handoff cannot be cancelled
  // as untouched and must not reopen native writers or the shared mailbox.
  mutationMarked=true;
  // Reserve teardown/restore protection without blocking normal main status
  // or already-planned presentation. REQUESTED and ACK must precede the hold.
  return hdmiLeaseMutating(lease)&&dpprod::scanDpPauseReserve(gen,lease);
 }
 bool quiesceFail(n48dplt::QuiesceStep step,uint64_t end,uint32_t detail=0) {
  if(!quiesceStep){
   quiesceStep=(uint32_t)step;quiesceRc=detail;
   const uint64_t now=now_us();
   N48LOG("DP120 quiesce refused: step %u detail 0x%x polls %u elapsed_us %llu remaining_us %llu closing %u pause-requested %u mutation-marked %u",
    quiesceStep,quiesceRc,quiescePolls,(unsigned long long)(now-quiesceStart),
    (unsigned long long)(now<end?end-now:0),dplt_closing(),pauseRequested,mutationMarked);
   // Snapshot CPU-owned protocol state once after failure. No gate mutation,
   // firmware query, MMIO access, retry or change to drain admission.
   amdgpu::N1cDpPauseDiag d{};
   const bool captured=dpprod::n1c_dp_pause_diagnose(producerRef,producerToken,&d);
   N48LOG("DP120 quiesce producer: captured %u phase %u fault %u mask 0x%x generation %llu live %u request %llu drain-request %llu drain-seq %llu emitted %llu retired %llu",
    captured,d.phase,d.fault,d.mask,(unsigned long long)d.generation,d.liveGeneration,
    (unsigned long long)d.request,(unsigned long long)d.drainRequest,
    (unsigned long long)d.drainSeq,(unsigned long long)d.emitted,(unsigned long long)d.retired);
  }
  return false;
 }
 bool quiesce(uint64_t end) {
  // Publish pause before holding main presentation. ACK and the native WB
  // fence prove that already-planned producer work retired before the hold.
  // Once requested, an error retains ownership: no automatic producer resume.
  quiesceStart=now_us();
  if(!mutationMarked||now_us()>=end||dplt_closing())return quiesceFail(n48dplt::QuiesceEntry,end);
  pauseRequested=true;
  n48dp_msg requested{};
  IOReturn rc=dpprod::n1c_dp_pause_request(producerRef,&producerToken,end*1000ull,&requested);
  if(rc!=kIOReturnSuccess)return quiesceFail(n48dplt::QuiescePauseRequest,end,(uint32_t)rc);
  producerToken=requested;
  bool drained=false;
  for(unsigned n=0;n<500&&now_us()<end&&!dplt_closing();++n){
   ++quiescePolls;
   if(dpprod::n1c_dp_pause_drained(producerRef,producerToken)){drained=true;break;}
   IOSleep(1); // no native/scan/producer lock held while waiting for completion
  }
  if(!drained)return quiesceFail(n48dplt::QuiescePauseDrain,end);
  // The last pre-pause Present may still await a hardware latch. Observe only
  // this explicit pending condition, with no retry writes or extra GO attempt.
  const uint64_t settleStart=now_us();
  if(settleStart>=end||dplt_closing())return quiesceFail(n48dplt::QuiesceHoldBegin,end);
  const uint64_t settleEnd=end-settleStart>100000ull?settleStart+100000ull:end;
  while(now_us()<settleEnd&&!dplt_closing()){
   bool pendingOnly=false;
   if(!dpprod::n1c_dp_pause_drained(producerRef,producerToken))return quiesceFail(n48dplt::QuiescePauseDrain,end);
   if(dpprod::scanDpHoldBegin(gen,lease,&pendingOnly,roundMode)){holdTaken=true;break;}   // 827: a round re-takes the returned hold
   if(!pendingOnly)return quiesceFail(n48dplt::QuiesceHoldBegin,end);
   IOSleep(1);
  }
  if(!holdTaken)return quiesceFail(n48dplt::QuiesceHoldBegin,end);
  if(!dpprod::scanDpHoldMarkMutation(gen))return quiesceFail(n48dplt::QuiesceHoldMark,end);
  if(navi48_legacy_scanout_mapping_issued())return quiesceFail(n48dplt::QuiesceLegacyMapping,end);
  if(!surface())return quiesceFail(n48dplt::QuiesceSurface,end);
  rc=dpprod::n1c_dp_snapshot_prepare(producerRef,producerToken,mc,15360,3840,2160,&privateFrame);
  if(rc!=kIOReturnSuccess)return quiesceFail(n48dplt::QuiesceSnapshot,end,(uint32_t)rc);
  snapshotPrepared=true;
  rc=dpprod::n1c_dp_frame_prepare(producerRef,producerToken,privateFrame,&framePool);
  if(rc!=kIOReturnSuccess)return quiesceFail(n48dplt::QuiesceFramePool,end,(uint32_t)rc);
  if(!(roundMode?framebuffer.beginRound(framePool.range,3,gen,lease,end):framebuffer.beginRanges(framePool.range,3,gen,lease,end)))
   return quiesceFail(n48dplt::QuiesceFramebufferBegin,end);
  if(!(targetHz==160?framebuffer.mode160Ready():framebuffer.modeReady()))return quiesceFail(n48dplt::QuiesceFramebufferMode,end);
  for(unsigned i=0;i<3;++i)if(!framebuffer.contains(framePool.range[i].mc,framePool.range[i].bytes))return quiesceFail(n48dplt::QuiesceFrameRange,end,i);
  if(!framebuffer.contains(privateFrame.range.mc,privateFrame.range.bytes))return quiesceFail(n48dplt::QuiesceSnapshotRange,end);
  if(now_us()>=end)return quiesceFail(n48dplt::QuiesceCursorDeadline,end);
  if(!dpprod::second()&&!gDpCursor.prepare(framebuffer,producerRef,producerToken,lease,gen))return quiesceFail(n48dplt::QuiesceCursorPrepare,end);
  if(now_us()>=end||dplt_closing())return quiesceFail(n48dplt::QuiesceCompletion,end);
  return true;
 }
 bool memory_acquire(uint64_t end,bool*attempted) {
  // 689: before preflight, with both displays still presenting. Nothing is
  // paused or held yet, so a failure here keeps the desktop running.
  *attempted=memory.attempted;
  if(!leaseTaken||now_us()>=end||dplt_closing()||gen!=scanGeneration()||
     !amdgpu::dal_hdmi_owned(lease)||!amdgpu::dal_dp_memory_ready(lease))return false;
  const bool ok=amdgpu::dal_dp_memory_acquire(*gDcn.dev,lease,&memory,end);
  *attempted=memory.attempted;
  N48LOG("DP memory owner (before pause): phase %u first %u query/policy attempts %u/%u step %u receipt %llu",
   (unsigned)memory.phase,(unsigned)memory.first,memory.attempted,memory.policyAttempted,memory.step,(unsigned long long)memory.receipt);
  N48LOG("DP memory identity: firmware 0x%08x interface 0x%08x header 0x%08x; UCLK/FCLK levels %u/%u",
   memory.firmware,memory.driverIf,memory.header,memory.u.count,memory.f.count);
  if(!ok||now_us()>=end||dplt_closing()||gen!=scanGeneration())return false;
  clockPolicy=targetHz==160?n48dpclock::Ready:amdgpu::dal_dp_clock_preflight(*gDcn.dev,lease);
  N48LOG("DP clock preflight (before pause): %u",(unsigned)clockPolicy);
  return clockPolicy==n48dpclock::Ready&&now_us()<end;
 }
 bool capture(uint64_t end) {
  // roadmap-4k160 E12b: every refusal below names its step (log only; no behaviour change).
  auto refuse=[&](const char*why,uint32_t detail){N48LOG("DP capture refused: step %s detail 0x%x now %llu deadline %llu",why,detail,
   (unsigned long long)now_us(),(unsigned long long)end);return false;};
  if(!clock_admission()||clockPolicy!=n48dpclock::Ready||now_us()>=end||dplt_closing())return refuse("admission",(uint32_t)clockPolicy);
  // The source remains fenced and native Submit remains held until activation.
  // The destination has no client handle, GPU mapping or CPU descriptor.
  {const IOReturn rc=dpprod::n1c_dp_snapshot_mark_copy(producerRef,producerToken,privateFrame);
   if(rc!=kIOReturnSuccess)return refuse("mark-copy",(uint32_t)rc);}
  // 4c: the second display's engine scans instance 1's surface A itself: no private copy (the producer's snapshot IS A).
  if(!dpprod::second()){const uint64_t t0=now_us();
   const bool copied=navi48_dp_snapshot_copy(privateFrame.sourceMC,privateFrame.range.mc,privateFrame.imageBytes,
                             privateFrame.copyNonce,end*1000ull,&copyReport);
   N48LOG("DP capture copy: ok %u status %u attempted %u completed %u fence %u bytes %llu src %#llx dst %#llx elapsed_us %llu nonce %llu",
    (unsigned)copied,copyReport.status,copyReport.attempted,copyReport.completed,copyReport.fence,
    (unsigned long long)copyReport.bytes,(unsigned long long)copyReport.sourceMc,(unsigned long long)copyReport.destMc,
    (unsigned long long)(now_us()-t0),(unsigned long long)copyReport.nonce);
   if(!copied)return refuse("sdma-copy",copyReport.status);}
  {const IOReturn rc=dpprod::n1c_dp_snapshot_seal(producerRef,producerToken,privateFrame,copyReport);
   if(rc!=kIOReturnSuccess)return refuse("seal",(uint32_t)rc);}
  mc=privateFrame.range.mc;bytes=privateFrame.range.bytes;
  if(!framebuffer.contains(mc,bytes))return refuse("range",0);
  DpTransportProof p{};
  p.owner = this; p.stillOwned = owned; p.modeStage = stageOk;
  gDpTransport.targetHz=targetHz;gDpTransport.roundReuse=roundMode;
  if (!gDpTransport.begin(lease, gen, end, p)) return refuse("transport-begin",0);
  begun = true;
  // The executor's register preflight and the configuration snapshot BEFORE any AUX: the transport refuses both once touched.
  // Only actual owner/range facts are supplied. Frontend qualification is
  // earned by executor reads. The separate clock controller preserved its
  // 600 MHz baseline separately. The160 path captures before its raise;
  // only the legacy120 path arrives with DISPCLK already raised.
  gDpTransport.modes.qualifications = DCN41_DP_MS_Q_OWNER|DCN41_DP_MS_Q_BUFFERS|
   (targetHz==160?0u:DCN41_DP_MS_Q_CLOCKS);
  gDpTransport.modes.surface_mc = mc; gDpTransport.modes.allocation_bytes = bytes;
  if (!gDpTransport.preflight()) return refuse("executor-preflight",0);
  if (!gDpTransport.capture(&snapshot) || !snapshot.valid) return refuse("config-snapshot",0);
  if(!gDpTransport.qualifyReceiver())return refuse("receiver",0);
  // Sink capabilities over the owned AUX engine.
  if (!dpcd(0x000, base, 16)) return refuse("dpcd-000",0);
  if (base[0x0e] & 0x80) { if (!dpcd(0x2200, ext, 16)) return refuse("dpcd-2200",0); haveExt = true; }
  sink = n48dplt::sink_check(base, haveExt ? ext : nullptr, waits);
  if (sink != n48dplt::SinkOk) return refuse("sink",(uint32_t)sink);
  if (!dpcd(0x060, dsc, 16) || !dpcd(0x090, fec, 1)) return refuse("dpcd-dsc-fec",0);
  n48dp120::Caps caps{};
  dscCheck = (uint32_t)(dp4kActive()
   ? n48dp120::parse_caps_for_rate(dsc, 16, fec, 1, caps, dpPairPixelKhz())
   : n48dp120::parse_caps_for(dsc, 16, fec, 1, caps,targetHz==160?dpPairPixelKhz():1097750u));   // 835: the 120 pair has the legacy 120 pixel clock
  if (dscCheck != (uint32_t)n48dp120::Check::Ok) return refuse("dsc-caps",dscCheck);
  if (!gDpTransport.guard()) return refuse("transport-guard",0);
  return true;
 }
 bool clock_raise(uint64_t end, bool *attempted) {
  *attempted=false;
  // Before preflight closes admission or any producer/scan hold is taken.
  if(!leaseTaken||mutationMarked||pauseRequested||holdTaken||begun||
     gen!=scanGeneration()||now_us()>=end||dplt_closing())return false;
  clockPhase = true;
  const uint32_t rc = amdgpu::dal_dp_clock_raise(*gDcn.dev, lease, clockPolicy==n48dpclock::Ready, &clock,end);
  *attempted = clock.attempted;
  N48LOG("DP clock raise before pause: result %u attempted %u messages %u measured_khz %u; producer pause requested %u mutation marked %u",
   rc,clock.attempted,clock.messages,clock.khz,pauseRequested,mutationMarked);
  return rc == n48dpclock::Ok&&now_us()<end&&!dplt_closing()&&gen==scanGeneration()&&clock_held();
 }
 bool clock_held() { return amdgpu::dal_dp_clock_held(lease); }
 bool blank(uint64_t end) {
  // The full original register snapshot was captured before this cursor write.
  // Its old image must retire before BLANK/ODM changes pipe0's topology.
  if(now_us()>=end||!clock_held()||(targetHz!=160&&!dpprod::second()&&!gDpCursor.disable())||now_us()>=end||abort())return false;
  return gDpTransport.runMode(DCN41_DP_MS_BLANK);
 }
 bool link_stop(uint64_t) { return gDpTransport.stopMain(); }
 bool stage(n48dpco::Stage s, uint64_t) { return gDpTransport.runMode((dcn41_dp_modeset_stage)(DCN41_DP_MS_STOP + (unsigned)s)); }
 bool source(uint64_t) { return gDpTransport.prepareSource(); }
 bool stream(uint64_t) { return gDpTransport.startStream(); }
 bool unblank(uint64_t) { return gDpTransport.runMode(DCN41_DP_MS_UNBLANK); }
 bool measure(uint32_t mainHz, uint32_t hdmiHz, uint64_t end) {
  mainBefore = dplt_rd2(0x1b4d); hdmiBefore = dpSecondaryFrames(dplt_rd2(0x1c4d));   // 852 (H2)
  const uint64_t t0 = now_us();
  const uint64_t window=targetHz==160?1000000ull:200000ull;
  if (mainBefore == 0xffffffffu || hdmiBefore == 0xffffffffu || t0>=end || end-t0<=window+50000ull) return false;
  for (unsigned n = 0; n < (targetHz==160?1101u:300u) && now_us() - t0 < window; ++n) { if (dplt_closing()) return false; IOSleep(1); }
  mainAfter = dplt_rd2(0x1b4d); hdmiAfter = dpSecondaryFrames(dplt_rd2(0x1c4d));   // 852 (H2)
  measuredAtNs=::now_ns();windowUs = measuredAtNs/1000ull - t0; measured = true;
  N48LOG("DP 4K120 link test: measure main %u -> %u HDMI %u -> %u over %llu us; ODM0 %#x ODM2 %#x HUBP0 %#x HUBP2 %#x",
         mainBefore, mainAfter, hdmiBefore, hdmiAfter, (unsigned long long)windowUs, dcn_rreg(&gDcn, 0x4f8a), dcn_rreg(&gDcn, 0x4faa),
         dcn_rreg(&gDcn, 0x3ab4), dcn_rreg(&gDcn, 0x3c6c));
  if(targetHz==160&&(mainAfter==UINT32_MAX||hdmiAfter==UINT32_MAX))return false;
  if(targetHz==160)return n48dp160::rate(mainBefore,mainAfter,windowUs,gDpPairHz)&&n48dp160::rate(hdmiBefore,hdmiAfter,windowUs,165);   // 835: 160 or 120
  return n48dplt::rate_ok(mainBefore, mainAfter, windowUs, mainHz) && n48dplt::rate_ok(hdmiBefore, hdmiAfter, windowUs, hdmiHz);
 }
 // roadmap-4k160 787: pair_live records its first failing step and logs it once (read-only evidence).
 uint32_t pairStep=0,pairIter=0,pairLastState=0;int pairRc=0;uint64_t pairT0=0;bool pairLogged=false;
 bool pairFail(uint32_t step,int rc,uint64_t end){
  pairStep=step;pairRc=rc;
  if(pairLogged)return false;
  pairLogged=true;
  const uint64_t now=now_us();uint32_t sd[5];dpprod::scanDpPairDiag(gen,lease,sd);
  const auto&m=gDpTransport.modes;
  N48LOG("DP pair diag: step %u rc %d iter %u pairstate %u; t0 %llu now %llu end %llu measuredAgo_us %llu; closing %u abort %u",
   step,rc,pairIter,pairLastState,(unsigned long long)pairT0,(unsigned long long)now,(unsigned long long)end,
   (unsigned long long)(::now_ns()/1000ull-measuredAtNs/1000ull),(unsigned)dplt_closing(),(unsigned)abort());
  N48LOG("DP pair diag: measured %u snapshotPrepared %u fb poll 0x%x mode2 ok %u state %u milliHz %u; modes stage %u step %u first %u next %u faulted %u",
   (unsigned)measured,(unsigned)snapshotPrepared,framebuffer.pollBits(),framebuffer.lastMode2Ok,framebuffer.lastMode2State,framebuffer.lastMode2Hz,
   (unsigned)m.stage,(unsigned)m.step,(unsigned)m.first_error,(unsigned)m.next_stage,(unsigned)m.faulted);
  N48LOG("DP pair diag scan: flags 0x%x first %u stage %u q 0x%x vupdates %u; snapshotActive %u movingActive %u",
   sd[0],sd[1],sd[2],sd[3],sd[4],(unsigned)snapshotActive,(unsigned)movingActive);
  return false;
 }
 bool pair_live(uint64_t end) {
  pairT0=now_us();pairIter=0;pairLastState=0;
  if(!measured)return pairFail(1,0,end);
  if(!snapshotPrepared)return pairFail(2,0,end);
  if(!framebuffer.healthy())return pairFail(3,0,end);
  if(!gDpTransport.pairReady())return pairFail(4,0,end);
  {const IOReturn rc=dpprod::n1c_dp_snapshot_activate(producerRef,producerToken,privateFrame,lease);
   snapshotActive=rc==kIOReturnSuccess;
   if(!snapshotActive)return pairFail(5,(int)rc,end);}
  uint64_t privateMC[3];for(unsigned i=0;i<3;++i)privateMC[i]=framePool.range[i].mc;
  if(!dpprod::scanDpPrivatePrepare(gen,lease,privateMC,framePool.initialSlot))return pairFail(6,0,end);
  // 828: the pair activation below opens HDMI presentation again after several seconds behind the closed gate; the stamp is
  // refreshed before (see dp160DesktopHdmi) as well as in producer_resume.
  dpltHdmiTouch();
  bool pair=false;
  for(unsigned n=0;n<100&&now_us()<end&&!dplt_closing();++n){
   pairIter=n;
   if(dpprod::scanDpPrivateActivate(gen,lease)){pair=true;break;}
   pairLastState=dpprod::scanDpPairState(gen,lease);
   if(pairLastState!=2u)return pairFail(7,0,end);
   IOSleep(1);
  }
  if(!pair)return pairFail(8,0,end);
  // Publish the truthful mode and complete software cursor ownership handoff
  // before either private cursor engine is enabled. No automatic return.
  const uint32_t da=(mainAfter-mainBefore)&0xffffffu,db=(hdmiAfter-hdmiBefore)&0xffffffu;
  if(!(targetHz==160?framebuffer.publish160(measuredAtNs,windowUs,da,db):framebuffer.publish120(measuredAtNs,windowUs,da,db)))return pairFail(9,0,end);
  if(now_us()>=end)return pairFail(10,0,end);
  if(!dpprod::second()&&!gDpCursor.activate())return pairFail(11,0,end);   // 4c: no engine cursor on the second display yet (4d)
  if(now_us()>=end||abort())return pairFail(12,0,end);
  {const IOReturn rc=dpprod::n1c_dp_frame_activate(producerRef,producerToken,framePool,lease);
   movingActive=rc==kIOReturnSuccess;
   if(!movingActive)return pairFail(13,(int)rc,end);}
  if(now_us()>=end)return pairFail(14,0,end);
  return true;
 }
 bool producer_resume(uint64_t) {
  // Kernel ACK remains held. Typed STATUS activates only the new staging-copy
  // producer; the old ScanPresent path never regains private-buffer authority.
  // roadmap-4k160 788: same checks and order as before; the first failing one is logged (read-only evidence).
  const bool frameOk=movingActive&&dpprod::n1c_dp_frame_healthy(producerRef,producerToken,framePool);
  // scanDpPrivateActivate already opened presentation admission while
  // retaining the same lease. Reopening would reject an otherwise valid pair.
  const bool owner=frameOk&&gHdmiLease.presentation_owner(lease);
  if(!frameOk||!owner){
   uint32_t sd[5];dpprod::scanDpPairDiag(gen,lease,sd);
   N48LOG("DP producer diag: moving %u frame healthy %u presentation owner %u; scan flags 0x%x first %u stage %u q 0x%x; fb poll 0x%x",
    (unsigned)movingActive,(unsigned)frameOk,(unsigned)owner,sd[0],sd[1],sd[2],sd[3],framebuffer.pollBits());
   return false;
  }
  dpltHdmiTouch();live=true;return true;
 }
};
DpLinkTest gDpLt;
n48dpco::Coordinator<DpLinkTest> gDpLtCo{gDpLt};
n48dpclockprobe::State gDpClockProbe; // shares the GO one-shot and the existing owner


void dplt_fill(Navi48Dp120Report *r, uint32_t op, uint32_t rc, n48dplt::Pre pre, const n48dplt::Live &l, const dcn41_dp_profile60 &prof,
               uint32_t cleanup) {
 *r = Navi48Dp120Report{};
 r->version = 1; r->size = sizeof(*r); r->op = op; r->rc = rc; r->pre = pre; r->armed = l.armed; r->ran = l.ran;
 r->state = (uint32_t)gDpLtCo.state(); r->phase = (uint32_t)gDpLtCo.last_phase();
 const auto &f = gDpLtCo.recorded_fault();
 r->faultPhase = f.count ? (uint32_t)f.phase : 0u; r->faultStage = f.count ? (uint32_t)f.stage : 0u;
 if(f.count&&f.phase==n48dpco::Phase::Quiesce)r->faultStage=gDpLt.quiesceStep;
 r->displayWritten = f.display_written; r->clockAttempted = gDpLt.clock.attempted;
 r->touched = gDpTransport.touched||gDpLt.memory.attempted||gDpLt.copyReport.attempted||gDpCursor.hw.mutation_attempted; r->cleanup = cleanup;
 r->otg0H = l.otg0H; r->otg0V = l.otg0V; r->otg2H = l.otg2H; r->otg2V = l.otg2V; r->hdmiMode = l.hdmiMode; r->dig1 = l.dig1DpSst;
 r->profileKhz = prof.valid ? prof.link_khz : 0u;
 r->sink = gDpLt.sink; r->sinkRev = gDpLt.base[0]; r->sinkRate = gDpLt.haveExt ? gDpLt.ext[1] : gDpLt.base[1];
 r->sinkLanes = gDpLt.haveExt ? gDpLt.ext[2] : gDpLt.base[2]; r->sinkCaps3 = gDpLt.haveExt ? gDpLt.ext[3] : gDpLt.base[3];
 r->interval = gDpLt.base[0x0e]; r->ext = gDpLt.haveExt; r->crUs = gDpLt.waits.cr_us; r->eqUs = gDpLt.waits.eq_us; r->dsc = gDpLt.dscCheck;
 const auto &t = gDpTransport;
 r->msErr = t.modes.first_error; r->msStage = t.modes.stage; r->msStep = t.modes.step;
 r->stopErr = t.stop.first_error; r->stopStage = t.stop.stage; r->srcErr = t.source.first_error; r->srcStage = t.source.stage;
 r->pipeErr = t.pipeline.first_error; r->pipeStage = t.pipeline.stage;
 r->trainErr = (uint32_t)t.link.training.first_error; r->trainStage = t.link.training.stage; r->trainIter = t.link.training.iteration;
 r->streamErr = t.stream.first_error; r->streamStage = t.stream.stage; r->auxPoisoned = t.link.aux.poisoned; r->phyPoisoned = t.phy.poisoned;
 r->clockResult = gDpLt.clock.result; r->clockKhz = gDpLt.clock.khz; r->clockMessages = gDpLt.clock.messages;
 r->mainBefore = gDpLt.mainBefore; r->mainAfter = gDpLt.mainAfter; r->hdmiBefore = gDpLt.hdmiBefore; r->hdmiAfter = gDpLt.hdmiAfter;
 // Append-only diagnostic meanings within the existing reserved tail.
 r->reserved[0]=(uint32_t)gDpLt.clockPolicy;r->reserved[1]=t.bootProofFailure;
 r->reserved[2]=t.modes.reason;r->reserved[3]=t.modes.check_segment;
 r->reserved[4]=t.modes.check_offset;r->reserved[5]=t.modes.check_mask;
 r->reserved[6]=t.modes.check_expected;r->reserved[7]=t.modes.check_observed;
 r->windowUs = (uint32_t)gDpLt.windowUs; r->measured = gDpLt.measured; r->surfaceMc = gDpLt.mc; r->surfaceBytes = gDpLt.bytes;
 if(gDpClockProbe.spent){
  r->state=gDpClockProbe.success?n48dplt::kClockOnlyHeldState:
    (gDpClockProbe.rc==n48dpco::kFailed?(uint32_t)n48dpco::State::Faulted:(uint32_t)n48dpco::State::Mode60);
  r->phase=(uint32_t)gDpClockProbe.phase;r->faultPhase=(uint32_t)gDpClockProbe.faultPhase;r->faultStage=0;
  r->displayWritten=0;r->touched=gDpClockProbe.memoryAttempted||gDpClockProbe.clockAttempted;
 }
}
}  // namespace

bool dp120Attempted() {
 return __atomic_load_n(&gDpLtOperationSeen,__ATOMIC_SEQ_CST)!=0u;
}

uint32_t dp120LinkTest(uint32_t op, uint64_t magic, Navi48Dp120Report *out) {
// VCN48-BEGIN
 if(out&&n48vcnrt::powerReserved()){*out=Navi48Dp120Report{};out->version=1;out->size=sizeof(*out);out->op=op;out->rc=2;N48LOG("DP120 refused: VCN powered (or completion uncertain)");return 0;}
// VCN48-END
 if (!out || op > n48dplt::OpClockOnly) return 1;
 // roadmap-4k160 D4: the 120 Hz link test was never qualified on the DAL firmware; refuse any operation
 // other than status once the pre-OS DMCUB was replaced.
 // (C3 M-D) the read-only PLAN (op 1) is allowed on the DAL firmware too. The two-DisplayPort boot layout starts that firmware inside the
 // native boot, before the boot transition looks at the plan; the plan's rows are the ones op 6's own source pre-check reads on the DAL firmware anyway.
 if (op && op != n48dplt::OpPlan && dmubMode() != 0u) { *out = Navi48Dp120Report{}; out->version = 1; out->size = sizeof(*out); out->op = op; out->rc = 1; return 0; }
 static dcn41_dp_profile60 prof;   // only touched under gDpLtBusy
 if (!dpOperationAcquire()) { *out = Navi48Dp120Report{}; out->version = 1; out->size = sizeof(*out); out->op = op; out->rc = 2; return 0; }
 if ((op==n48dplt::OpGo&&magic==n48dplt::kGoMagic)||
     (op==n48dplt::OpClockOnly&&magic==n48dplt::kClockOnlyMagic))
  __atomic_store_n(&gDpLtOperationSeen,1u,__ATOMIC_SEQ_CST);
 n48dplt::Live l = dplt_live(&prof);
 n48dplt::Pre pre = n48dplt::pre_check(l);
 if(op==n48dplt::OpClockOnly&&pre==n48dplt::PreOk&&
    (!amdgpu::smu_boot_dpm_enabled()||!amdgpu::smu_early_uclk_attempted()||amdgpu::smu_early_dal_blocked()))
  pre=n48dplt::PreClockOnlyUnavailable;
 if(pre==n48dplt::PreCursorUnavailable&&(op==n48dplt::OpPlan||op==n48dplt::OpGo))
  N48LOG("DP120 refused before ownership: cursor unavailable (pre 14); no pause, firmware or mode change");
 uint32_t rc = pre == n48dplt::PreOk ? 0u : 1u, cleanup = 0;
 if (op == n48dplt::OpGo) {
  if (magic != n48dplt::kGoMagic) { rc = 1; }
  else if (pre == n48dplt::PreOk) {
   N48LOG("DP 4K120 link test: GO (profile60 %u kHz, main 4K60, HDMI 165); no 4K60 return in this build", prof.link_khz);
   const int r = gDpLtCo.enter120();
   if(r==n48dpco::kRefused)N48LOG("DP120 untouched refusal phase %u",(unsigned)gDpLtCo.last_refusal_phase());
   const bool touched = gDpTransport.touched || gDpLt.clock.attempted || gDpLt.memory.attempted || gDpLt.copyReport.attempted || gDpLt.pauseRequested || gDpLt.mutationMarked;
   // A failure can precede acquisition of the actual main hold. The sticky
   // reservation must then stop legacy restore/teardown and later presentation
   // too, including an outer coordinator deadline/abort before quiesce ran.
   if(r!=n48dpco::kOk&&gDpLt.mutationMarked)dpprod::scanDpHoldFault(gDpLt.gen);
   cleanup = n48dplt::cleanup_after(gDpLt.leaseTaken, touched, gDpLt.live);
   // The one shot is spent only once something was attempted (AUX / MMIO / firmware / SMU message); an untouched refusal can be retried.
   if (touched || gDpLt.clock.attempted) __atomic_store_n(&gDpLtRan, 1u, __ATOMIC_RELEASE);
   if(touched&&(gDpLt.memory.attempted||gDpLt.clock.attempted)&&
      !gDpLt.mutationMarked&&!gDpLt.pauseRequested&&!gDpLt.holdTaken&&!gDpLt.begun){
    // Firmware qualification/clock raise never pauses either producer. If a later
    // unmutated preflight closed admission, only undo that software barrier;
    // keep the failed/expired mailbox reservation and spent GO for this boot.
    // No open_present (paired mode), producer resume, mode restore or retry.
    const bool open=gDpLt.leaseTaken&&hdmiLeaseKeepOpen(gDpLt.lease);
    cleanup=n48dplt::CleanupNone;
    N48LOG("DP120 query/memory/clock/preflight stopped before pause: mailbox retained; existing display admission open %u; memory floor message sent %u clock attempted %u result %u measured_khz %u; no mode write or clock release",
     open,(unsigned)gDpLt.memory.policyAttempted,gDpLt.clock.attempted,(unsigned)gDpLt.clock.result,gDpLt.clock.khz);
   } else if (cleanup == n48dplt::CleanupCancel) {
    bool undone = true;
    if (gDpLt.begun) undone = gDpTransport.cancelUnwritten() && undone;
    if (gDpLt.holdTaken) undone = dpprod::scanDpHoldCancelUnwritten(gDpLt.gen) && undone;
    undone = hdmiLeaseCancel(gDpLt.lease) && undone;
    if (undone && !gDpLt.clock.attempted) {
     // Nothing reached the hardware: a fresh transport and owner (field by field - no multi-KiB temporary on the kernel stack).
     auto &t = gDpTransport;
     bzero(&t.proof, sizeof(t.proof)); t.token = t.generation = 0; t.start = t.deadline = t.fbBase = t.ringVram = 0;
     t.active = t.locked = t.touched = t.faulted = false; t.executingMode = t.capturing = false; t.executorStage = DCN41_DP_MS_STAGE_COUNT;
     bzero(&t.device, sizeof(t.device)); bzero(&t.observed, sizeof(t.observed)); bzero(&t.ring, sizeof(t.ring)); bzero(&t.phy, sizeof(t.phy));
     bzero(&t.link, sizeof(t.link)); bzero(&t.stop, sizeof(t.stop)); bzero(&t.source, sizeof(t.source)); bzero(&t.stream, sizeof(t.stream));
     bzero(&t.pipeline, sizeof(t.pipeline)); bzero(&t.modes, sizeof(t.modes));
     gDpLt.reset_untouched();
     N48LOG("DP 4K120 link test: refused before any hardware write (phase %u); everything released, may be retried", (unsigned)gDpLtCo.last_phase());
    } else __atomic_store_n(&gDpLtRan, 1u, __ATOMIC_RELEASE);
   } else if (cleanup == n48dplt::CleanupOpenHdmi && !gDpLt.live) {
    // Present alone cannot preserve HDMI if the native render barrier is still
    // held. An incomplete migration must never reopen raw writes to the old main.
    const bool safe=gDpLt.snapshotActive&&dpprod::n1c_dp_snapshot_healthy(gDpLt.producerRef,gDpLt.producerToken,gDpLt.privateFrame);
    const bool open=safe&&gHdmiLease.open_present(gDpLt.lease);
    if(open)dpltHdmiTouch();
    N48LOG("DP 4K120 link test: failure retained; private main active %u, HDMI rendering/presents admitted %u; no rollback",safe,open);
   }
   rc = r == n48dpco::kOk ? 0u : touched ? 3u : (uint32_t)r;
   l.ran = __atomic_load_n(&gDpLtRan, __ATOMIC_ACQUIRE) != 0u;
  } else rc = pre == n48dplt::PreOk ? 1u : rc;
 }
 // 699: no call into enter120, preflight, AUX, pause or display mutation.
 if(op==n48dplt::OpClockOnly){
  if(magic!=n48dplt::kClockOnlyMagic)rc=1;
  else if(pre==n48dplt::PreOk){
   N48LOG("DP CLOCK-ONLY begin: request620; keep main60/HDMI165; no pause, AUX, modeset, release or later GO");
   n48dpclockprobe::run(gDpLt,gDpClockProbe);
   // This distinct diagnostic consumes the shared attempt even on an unsent
   // refusal. No repeated probe or full GO can follow it during this boot.
   __atomic_store_n(&gDpLtRan,1u,__ATOMIC_RELEASE);l.ran=true;
   const bool attempted=gDpClockProbe.memoryAttempted||gDpClockProbe.clockAttempted||
                        gDpLt.memory.attempted||gDpLt.clock.attempted;
   bool open=!gDpLt.mutationMarked&&!gDpLt.pauseRequested&&!gDpLt.holdTaken&&!gDpLt.begun&&!gDpLt.live;
   if(open&&gDpLt.leaseTaken){
    if(attempted)open=hdmiLeaseKeepOpen(gDpLt.lease);
    else {open=hdmiLeaseCancel(gDpLt.lease);if(open){gDpLt.leaseTaken=false;cleanup=n48dplt::CleanupCancel;}}
   }
   open=open&&!gHdmiLease.blocked();
   if(!open)n48dpclockprobe::fail_cleanup(gDpClockProbe);
   rc=(uint32_t)gDpClockProbe.rc;
   N48LOG("DP CLOCK-ONLY result rc=%u phase=%u fault=%u clock_result=%u clock_khz=%u clock_attempted=%u memory_attempted=%u admission_open=%u measured=%u main=%u->%u hdmi=%u->%u window_us=%llu; expected-modes60/165 no-display-write no-release no-retry",
    rc,(unsigned)gDpClockProbe.phase,(unsigned)gDpClockProbe.faultPhase,gDpLt.clock.result,gDpLt.clock.khz,
    gDpLt.clock.attempted,gDpLt.memory.attempted,open,gDpLt.measured,gDpLt.mainBefore,gDpLt.mainAfter,
    gDpLt.hdmiBefore,gDpLt.hdmiAfter,(unsigned long long)gDpLt.windowUs);
  }
 }
 dplt_fill(out, op, rc, pre, l, prof, cleanup);
 if (op == n48dplt::OpGo)
  N48LOG("DP 4K120 link test: rc %u pre %u state %u phase %u fault %u/%u written %u touched %u sink %u dsc %u ms %u/%u/%u stop %u/%u src %u/%u pipe %u/%u train %u/%u/%u stream %u/%u clock %u %u kHz msgs %u measured %u",
         out->rc, out->pre, out->state, out->phase, out->faultPhase, out->faultStage, out->displayWritten, out->touched, out->sink, out->dsc,
         out->msErr, out->msStage, out->msStep, out->stopErr, out->stopStage, out->srcErr, out->srcStage, out->pipeErr, out->pipeStage,
         out->trainErr, out->trainStage, out->trainIter, out->streamErr, out->streamStage, out->clockResult, out->clockKhz, out->clockMessages,
         out->measured);
 __atomic_store_n(&gDpLtBusy, 0u, __ATOMIC_RELEASE);
 return 0;
}
