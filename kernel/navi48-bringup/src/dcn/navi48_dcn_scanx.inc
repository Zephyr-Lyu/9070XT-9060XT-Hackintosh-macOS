// navi48_dcn_scanx.inc — part of navi48_dcn.cpp: the scan owner of the further pipes (sx_*, scanX*), the HDMI buffers, lease and prehold, and the engine freeze (sxEngine*).
namespace {
IOLock *sx_lock(uint32_t inst) {
	if (inst != 1u && inst != 2u) return nullptr;
	if (gSXLock[inst] == nullptr) {
		IOLock *l = IOLockAlloc();
		if (l != nullptr && !OSCompareAndSwapPtr(nullptr, l, (void *volatile *)&gSXLock[inst])) IOLockFree(l);
	}
	return gSXLock[inst];
}
// the latches of an instance: 2 needs navi48-m6 + navi48-m6flip, 1 additionally navi48-m6flip1; any other number has none
static inline bool sx_latched() { return n48m6_latched_on() && n48m6flip_latched_on(); }
static inline bool sx_latched_inst(uint32_t inst) { return inst == 2u ? sx_latched() : inst == 1u ? (sx_latched() && n48m6flip1_latched_on()) : false; }
void sx_watchdog(void *arg, wait_result_t);
// Option 4 (4c): while the 160 Hz engine changes instance 1's plane (the 4K as the second display) the bundle may not acquire it (gate: busy).
volatile uint32_t gSxEngineHold = 0;
struct SXEnv {
	const n48scanx::XDesc &d;
	explicit SXEnv(const n48scanx::XDesc &dd) : d(dd) {}
    void observe(n48scanx::ScanX&x,n48scanx::Observation event){
        if(event==n48scanx::Observation::Prepared){
            x.observationScope={reinterpret_cast<uintptr_t>(gDcn.dev),__atomic_load_n(&gDcn.dev->smuMetrics.generation,__ATOMIC_ACQUIRE)};
            n48dm::observe_prepare(x.observationScope,d.inst,x.gen,1u<<d.inst);
        }else if(event==n48scanx::Observation::Latched){
            n48dm::observe_latch(x.observationScope,d.inst,x.gen,1u<<d.inst);
        }else n48dm::observe_suspend(x.observationScope,d.inst,x.gen,true);
    }
	uint32_t gate() {
		if (!sx_latched_inst(d.inst)) return n48scan::kUnsupported;
		if (!gDcn.dev || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE)) return n48scan::kNotReady;
		if (amdgpu::native_s1b_state().gate != n48native::kGateOn) return n48scan::kNotReady;      // native boots only
		if (amdgpu::n1c_hung()) return n48scan::kNotReady;
		if (__atomic_load_n(&gMt.busy, __ATOMIC_SEQ_CST) != 0u) return n48scan::kBusy;             // a mode trial / hold is running
		// Option 4 (4c): the 160 Hz engine's hold is NOT a busy answer here. Third hardware trial (10 Dec 2026): the bundle's Status got kBusy during
		// the hold, which it reads as an error on this instance ("FAIL CLOSED / OFF"), and never drew on the 4K again (the plane stayed on A: the boot's
		// colour bars at 160 Hz). Status and Present answer what the take-back marked (REVOKED: "a size change", the bundle frees its slots and asks
		// again); only Acquire and Register are busy while the engine holds the plane (scanXAcquire / scanXRegister), which the bundle retries.
		if (sx_lock(d.inst) == nullptr) return n48scan::kNoResources;
		return 0u;
	}
	uint32_t rd(uint32_t abs) { return (abs >= gDcn.d.mmio_dwords) ? 0xFFFFFFFFu : gDcn.d.rreg(gDcn.d.cookie, abs); }
	bool wr(uint32_t abs, uint32_t v) {        // THE register write of this instance: only ITS two address registers, and the DCN allowlist again
		if (!n48scanx::write_reg_ok(d, abs)) { N48LOG("scanx: write of %#06x REFUSED (instance %u): not this HUBP's primary address HIGH / LOW", abs, d.inst); return false; }
		if (!dcn41_allow_write(&gDcn.allow, abs, v, "scanx")) { N48LOG("scanx: the DCN allowlist REFUSED write %#010x = %#010x (instance %u)", abs, v, d.inst); return false; }
		amdgpu::WREG32(*gDcn.dev, abs, v);
		return true;
	}
	// Option 4, stage 3: the paired descriptor's group update lock (OTG<otg> over both HUBPs). Only a paired descriptor, only its own OTG.
	bool group_lock(uint32_t otg) { return d.paired && otg == d.otgInst && dcn41_otg_lock(&gDcn.d, otg) == DCN41_OK; }
	bool group_unlock(uint32_t otg) { return d.paired && otg == d.otgInst && dcn41_otg_unlock(&gDcn.d, otg) == DCN41_OK; }
// VCN55-BEGIN
 bool retained_clock(){
  if(d.inst!=1u||!vcn55Pipe1Retained())return true;
  if(!n48vcn50::window())return true; // acquisition/strict-close: no SMU can move DCF
// VCN60-BEGIN
  if(amdgpu::vcn60Active()){
   const uint32_t raw=(__atomic_load_n(&gSX[1].wantRestore,__ATOMIC_ACQUIRE)?1u:0u)|
    (__atomic_load_n(&gSX[1].restoreFailed,__ATOMIC_ACQUIRE)?2u:0u);
   if(raw)amdgpu::vcn60Defer(n48vcn60::Pipe1Restore,raw);
   return amdgpu::vcn50ClockHeld(n48vcn50::token());
  }
// VCN60-END
  const bool ok=!__atomic_load_n(&gSX[1].wantRestore,__ATOMIC_ACQUIRE)&&
   !__atomic_load_n(&gSX[1].restoreFailed,__ATOMIC_ACQUIRE)&&amdgpu::vcn50ClockHeld(n48vcn50::token());
  if(!ok)n48vcn50::requestFault(uint32_t(n48vcnrt::Code::Divider));
  return ok;
 }
// VCN55-END
	uint64_t now_ns() { return ::now_ns(); }
	void sleep_ms(uint32_t ms) { IOSleep(ms); }   // never called with this instance's lock held (the flows drop it first)
	void lock() { IOLockLock(gSXLock[d.inst]); }
	void unlock() { IOLockUnlock(gSXLock[d.inst]); }
	uint32_t d2_stage() { return __atomic_load_n(&gD2Pl[d.d2idx].stage, __ATOMIC_ACQUIRE); }
	uint32_t d2_cur() { return gD2Pl[d.d2idx].cur; }
	uint64_t d2_mc(uint32_t i) { return gD2Pl[d.d2idx].mc[i & 1u]; }
	void d2_set_cur_a() { gD2Pl[d.d2idx].cur = 0u; }
	bool window(uint64_t *lo, uint64_t *hi) { *lo = gDcn.d.scanout_lo; *hi = gDcn.d.scanout_hi; return *hi != 0u; }   // the flip layer's window, unknown when hi is 0
	bool start_watchdog(uint32_t gen) {
		thread_t th = nullptr;
		__atomic_fetch_add(&gSX[d.inst].watchdogAlive, 1u, __ATOMIC_ACQ_REL);
		const kern_return_t kr = kernel_thread_start(&sx_watchdog, (void *)(((uintptr_t)d.inst << 32) | (uintptr_t)gen), &th);     // the thread's argument carries the INSTANCE as well as the generation
		if (kr != KERN_SUCCESS) { __atomic_fetch_sub(&gSX[d.inst].watchdogAlive, 1u, __ATOMIC_ACQ_REL); N48LOG("scanx: Acquire(%s) refused: the watchdog thread did not start (kr %#x)", d.name, kr); return false; }
		thread_deallocate(th);
		return true;
	}
	void note(const char *f) { ::amdgpu::n48_logf("%s", f); }
	template <class T, class... A> void note(const char *f, T t, A... a) { ::amdgpu::n48_logf(f, t, a...); }
};
void sx_watchdog(void *arg, wait_result_t) {
	const uint32_t inst = (uint32_t)((uintptr_t)arg >> 32);
	const n48scanx::XDesc *d = sx_desc(inst);
	if (d == nullptr) return;                                    // cannot happen: the thread is only started by SXEnv::start_watchdog with a valid instance
	SXEnv env(*d);
	// Admit each complete poll/restore, never reserve admission while sleeping
	// for the lifetime of the watchdog. Closing admission drains in-flight restores.
	for (;;) {
		env.sleep_ms(n48scanx::kWatchMs);
		if (__atomic_load_n(&gScanS3Hold, __ATOMIC_ACQUIRE)) continue;
		n48topology::Admission topologyAdmission(gDisplayTopology);
		if(!topologyAdmission)continue;
		if(inst==2){ firstFaultSample(n48firstfault::Watch,2,0,0,0); firstFaultDump(); }
// VCN55-BEGIN
        const bool retained55=inst==1u&&vcn55Pipe1Retained();
        n48hdmilease::Admission vcn55Admission(gV55Pipe1Mutators,n48vcn50::mode2()&&inst==1u&&!retained55);
        if(!vcn55Admission)continue;
        if(retained55){
            env.lock();auto&x=gSX[inst];
// VCN60-BEGIN
            // A watchdog from an older acquisition can wake after the new
            // owner was captured. Retire that stale worker, not the display.
            if(amdgpu::vcn60Active()&&n48vcn50::window()&&x.acquired&&
               x.gen!=(uint32_t)(uintptr_t)arg&&vcn60Pipe1Generation(x.gen)){env.unlock();break;}
            if(amdgpu::vcn60Active()&&n48vcn50::window()&&(!x.acquired||x.gen!=(uint32_t)(uintptr_t)arg)){
                env.unlock();amdgpu::vcn60Defer(n48vcn60::WatchdogIdentity,x.gen);continue;
            }
// VCN60-END
            if(!x.acquired||x.gen!=(uint32_t)(uintptr_t)arg){env.unlock();n48vcn50::requestFault(uint32_t(n48vcnrt::Code::Owner));break;}
            (void)n48scanx::poll_locked(env,*d,x);
            env.unlock();continue;
        }
// VCN55-END
		n48hdmilease::Admission hdmiAdmission(gHdmiLease, inst == 2u, true);
		if (!hdmiAdmission) continue;
        if(inst==2u && gHdmiLease.presentation_only()) {
            // Paired LIVE owns clocks/buffers: no legacy HDMI restore, even on
            // idle or geometry failure. Poll only; unknown state retains pins.
            env.lock();auto&x=gSX[inst];
            if(!x.acquired || x.gen!=(uint32_t)(uintptr_t)arg){env.unlock();break;}
            if(x.wantRestore || x.restoreFailed){env.unlock();break;}
            (void)n48scanx::poll_locked(env,*d,x);
            n48scanx::Geom gm{};n48scanx::read_geom(env,*d,&gm);
            const uint32_t vm=env.rd(d->regVmid),fl=env.rd(d->regFlipControl),ct=env.rd(d->regSurfControl),vs=env.rd(d->regViewStart);
            const bool bad=!n48scanx::geom_good(x,gm) || vm==0xffffffffu || fl==0xffffffffu ||
                !n48scan::restore_exact(vm&0xfu,(ct&1u)!=0,(fl&n48scanx::kFlipTypeMask)>>1,vs) ||
                n48scan::idle_expired(env.now_ns(),x.lastActivityNs);
            if(bad){x.wantRestore=true;x.restoreFailed=true;x.wantWhy="DP owner retained HDMI; no automatic restore";}
            env.unlock();if(bad)break;continue;
        }
		if (n48scanx::watchdog_step(env, *d, gSX[inst], (uint32_t)((uintptr_t)arg & 0xFFFFFFFFu))) break;
	}
	__atomic_fetch_sub(&gSX[inst].watchdogAlive, 1u, __ATOMIC_RELEASE);   // the thread touches nothing of ours after this
}
// disp2's per-buffer allocation size of an HDMI instance (the pair's exclusion size): the descriptor's constant is checked against it by the host test
static inline uint64_t sx_pair_bytes(uint32_t inst) { const n48d2_surf *sf = n48d2_surf_g(&gD1Geom, inst); return sf != nullptr ? sf->buf_bytes : 0ull; }
// The ranges instance `inst`'s Register must not overlap: the DP console and its slots (gScan, under its lock, released before this instance's lock is taken), the OTHER HDMI display's pair (disp2's plane buffers, ALLOCATION size) and
// its registered slots (read under THAT instance's leaf lock, taken and released here: never together with this instance's lock - the caller takes its own only afterwards, under the native client lock).
void sx_excl_snapshot(uint32_t inst, n48scanx::Excl *ex) {
	ex->n = 0u;
	auto add = [&](uint64_t lo, uint64_t bytes) { if (lo != 0ull && bytes != 0ull && ex->n < n48scanx::kMaxExcl) { ex->lo[ex->n] = lo; ex->bytes[ex->n] = bytes; ex->n++; } };
	IOLock *l = scan_lock();
	if (l != nullptr) {
		IOLockLock(l);
		if (gScan.haveConsole) add(gScan.consoleMc, gScan.consoleBytes);
		else {
			uint64_t cur = 0;
			if (gDcn.armed && dcn41_hubp_read_primary_addr(&gDcn.d, 0u, &cur) == DCN41_OK) { ScanGeom g {}; scan_read_geom(&g); add(cur, (uint64_t)g.pitchPx * 4ull * g.h); }
		}
		for (uint32_t i = 0; i < n48scan::kMaxSlots; i++) if (gScan.tbl.s[i].used) add(gScan.tbl.s[i].mc, gScan.tbl.s[i].bytes);
		IOLockUnlock(l);
	}
	const uint32_t other = inst == 2u ? 1u : 2u;                     // the other HDMI display (instance 1's other is the monitor B, instance 2's is the monitor A)
	const n48scanx::XDesc *od = sx_desc(other);
	if (od != nullptr && __atomic_load_n(&gD2Pl[od->d2idx].stage, __ATOMIC_ACQUIRE) != N48D2_PL_NONE) { add(gD2Pl[od->d2idx].mc[0], sx_pair_bytes(other)); add(gD2Pl[od->d2idx].mc[1], sx_pair_bytes(other)); }
	IOLock *ol = gSXLock[other];                                     // And the other display's registered scanout slots (nothing when it never acquired: no lock yet)
	if (ol != nullptr) {
		IOLockLock(ol);
		for (uint32_t i = 0; i < n48scan::kMaxSlots; i++) if (gSX[other].tbl.s[i].used) add(gSX[other].tbl.s[i].mc, gSX[other].tbl.s[i].bytes);
		IOLockUnlock(ol);
	}
}
}  // namespace

namespace {
n48hdmibuffers::Snapshot gHdmiBuffers;
uint32_t gHdmiBuffersToken=0;
struct HdmiBufferReader {
 uint32_t token;
 // roadmap-4k160 800: open = the owner's presentation may be open and flipping (live 160 Hz desktop before the manual
 // return pauses it); only pin / metadata facts are meaningful then. Closed (default) = the drained gate, as before.
 bool open=false;
 bool guard(){return (open?gHdmiLease.presentation_owner(token):gHdmiLease.ready(token))&&gDcn.dev&&gDcn.armed&&gSXLock[2];}
 uint64_t now_us(){return ::now_ns()/1000ull;}
 void sleep_ms(unsigned ms){IOSleep(ms);}
 bool read(n48hdmibuffers::View&v){
  if(!guard())return false;
  IOLockLock(gSXLock[2]);
  auto&x=gSX[2];const auto&d=n48scanx::kDescMonB;SXEnv e(d);
  // Advance software latch bookkeeping from hardware status without presenting
  // or restoring anything. Gate is already closed and drained for this owner.
  n48scanx::poll_locked(e,d,x);
  const uint32_t lo=e.rd(d.regAddr),hi=e.rd(d.regAddrHigh),
   el=e.rd(d.regEarlyLo),eh=e.rd(d.regEarlyHi),fc=e.rd(d.regFlipControl);
  bool ok=lo!=0xffffffffu&&hi!=0xffffffffu&&el!=0xffffffffu&&eh!=0xffffffffu&&fc!=0xffffffffu;
  v.primary=(uint64_t(hi&0xffffu)<<32)|lo;v.early=(uint64_t(eh&0xffffu)<<32)|el;
  v.pending=(fc&(n48scanx::kFlipPendingMask|n48scanx::kFlipUpdLockMask))||x.tbl.pendActive;
  v.generation=x.gen;v.pair[0]=x.bufA;v.pair[1]=x.bufB;
  v.acquired=x.acquired&&x.descInst==2;v.restoring=x.restoring;v.failed=x.restoreFailed;v.want_restore=x.wantRestore;
  v.held=gD2Pl[d.d2idx].stage==N48D2_PL_HELD;
  v.pinned=amdgpu::n1c_d2_pinned(2)&&x.bufA==gD2Pl[d.d2idx].mc[0]&&x.bufB==gD2Pl[d.d2idx].mc[1];
  n48scanx::Geom geometry{};n48scanx::read_geom(e,d,&geometry);
  v.geometry=n48scanx::geom_good(x,geometry)&&geometry.w==1920&&geometry.h==1080&&geometry.pitchPx==1920;
  static_assert(n48scan::kMaxSlots==3,"snapshot slot count");
  for(unsigned i=0;i<3;++i){v.used[i]=x.tbl.s[i].used;v.mc[i]=x.tbl.s[i].mc;v.bytes[i]=x.tbl.s[i].bytes;}
  IOLockUnlock(gSXLock[2]);return ok;
 }
};
}
// Owner serialized, no caller yet. Gate refuses client cleanup; existing
// pinLeak/session retention preserves its allocations and VM context.
bool hdmiBuffersCapture(uint32_t token,uint64_t deadline_us){
 if(dpOneDisplay()){if(!gHdmiLease.ready(token))return false;gHdmiBuffersToken=token;return true;}   // 852 (H2): no second display, nothing to snapshot
 HdmiBufferReader reader{token};if(!reader.guard())return false;
 if(gHdmiBuffersToken==token&&gHdmiBuffers.valid)return n48hdmibuffers::validate(reader,gHdmiBuffers);
 gHdmiBuffersToken=token;
 return n48hdmibuffers::capture(reader,gHdmiBuffers,deadline_us);
}
// roadmap-4k160 Option A: the single owner keeps its token for the boot, so a
// reopened presentation must not leave a stale snapshot for the next user.
void hdmiBuffersForget(uint32_t token){if(gHdmiBuffersToken==token)gHdmiBuffers.valid=false;}
bool hdmiBuffersValidate(uint32_t token){
 if(gHdmiBuffersToken!=token)return false;
 if(dpOneDisplay())return true;   // 852 (H2)
 HdmiBufferReader reader{token};return n48hdmibuffers::validate(reader,gHdmiBuffers);
}
// roadmap-4k160 800 (live 799: return readiness facts 0xfdf, "all pins held" false). The preflight snapshot is only valid
// while the gate stays closed: after the forward the same owner reopens its presentation and HDMI flips again, so
// hdmiBuffersValidate can never hold on a live 160 Hz desktop. Before the return pauses presentation, check what can
// be true then: the same owner, both pair buffers pinned and held, sane slot table and geometry (no settle, no
// "same primary"). Reads only (the same latch bookkeeping poll as the closed reader).
bool hdmiBuffersPinnedOpen(uint32_t token){
 if(gHdmiBuffersToken!=token)return false;
 if(dpOneDisplay())return gHdmiLease.presentation_owner(token);   // 852 (H2)
 HdmiBufferReader reader{token};reader.open=true;
 n48hdmibuffers::View v{};return reader.guard()&&reader.read(v)&&reader.guard()&&n48hdmibuffers::metadata(v);
}
// roadmap-4k160 828: the same view as hdmiBuffersPinnedOpen, one bit per field (log only; reads and the latch bookkeeping poll).
// 1 token 2 owner + device 4 read 8 acquired 16 not restoring 32 not failed 64 no want-restore 128 pinned 256 held 512 geometry
// 1024 pair + slot table sane. All good = 0x7ff.
uint32_t hdmiBuffersPinnedOpenBits(uint32_t token){
 uint32_t b=gHdmiBuffersToken==token?1u:0u;
 if(dpOneDisplay())return b?0x7ffu:0u;   // 852 (H2)
 HdmiBufferReader reader{token};reader.open=true;
 if(!reader.guard())return b;
 b|=2u;n48hdmibuffers::View v{};
 if(!reader.read(v))return b;
 b|=4u|(v.acquired?8u:0u)|(!v.restoring?16u:0u)|(!v.failed?32u:0u)|(!v.want_restore?64u:0u)|(v.pinned?128u:0u)|(v.held?256u:0u)|(v.geometry?512u:0u);
 n48hdmibuffers::View w=v;w.acquired=w.pinned=w.held=w.geometry=true;w.restoring=w.failed=w.want_restore=false;
 return b|(n48hdmibuffers::metadata(w)?1024u:0u);
}
// roadmap-4k160 800: once the return has closed and drained the presentation again, take a FRESH settled snapshot for
// the same owner; the rest of the return validates against it exactly as the forward validated against the first one.
bool hdmiBuffersRecapture(uint32_t token,uint64_t deadline_us){
 if(gHdmiBuffersToken!=token)return false;
 if(dpOneDisplay())return gHdmiLease.ready(token);   // 852 (H2)
 HdmiBufferReader reader{token};if(!reader.guard())return false;
 return n48hdmibuffers::capture(reader,gHdmiBuffers,deadline_us);
}

// Internal mode coordinator hooks; no user-client selector exposes these.
// Caller serializes owner/recovery and waits for ready OUTSIDE other locks.
bool hdmiWriterEnter() { return gHdmiLease.enter(); }
void hdmiWriterLeave() { gHdmiLease.leave(); }
// Reserve the SAME token/mailbox without blocking any presentation. Only the
// DP query phase uses this; ordinary HDMI modesets still reserve+close below.
uint32_t hdmiLeaseReserve() {
 const uint32_t token=gHdmiLease.reserve();
 if(!token){N48LOG("HDMI lease refused: admission reservation");return 0;}
 if(!amdgpu::dal_hdmi_acquire(token)){N48LOG("HDMI lease refused: DAL ownership token %u",token);gHdmiLease.cancel_before_mutation(token);return 0;}
 return token;
}
bool hdmiLeaseClose(uint32_t token) {
 return amdgpu::dal_hdmi_owned(token)&&gHdmiLease.close_reserved(token);
}
bool hdmiLeaseKeepOpen(uint32_t token) {
 // Only an unmutated reservation can reach this path. It retains mailbox
 // quarantine; it does not resume a paused producer or restore any mode.
 return amdgpu::dal_hdmi_owned(token)&&gHdmiLease.keep_open_before_mutation(token);
}
uint32_t hdmiLeaseBegin() {
 const uint32_t token=hdmiLeaseReserve();
 if(!token)return 0;
 if(!hdmiLeaseClose(token)){hdmiLeaseCancel(token);return 0;}
 return token;
}
bool hdmiLeaseReady(uint32_t token) {
 return gHdmiLease.ready(token)&&amdgpu::dal_hdmi_owned(token)&&
  !__atomic_load_n(&gMt.busy,__ATOMIC_ACQUIRE)&&
  !__atomic_load_n(&gMtHoldAlive,__ATOMIC_ACQUIRE)&&
  !__atomic_load_n(&gMtWdAlive,__ATOMIC_ACQUIRE)&&!n48mt::ld(gMt.launching);
}
bool hdmiLeaseMutating(uint32_t token) { return hdmiLeaseReady(token) && hdmiBuffersValidate(token) && gHdmiLease.mark_mutating(token); }
bool hdmiLeaseCancel(uint32_t token) {
 if(!amdgpu::dal_hdmi_owned(token)||!gHdmiLease.cancel_before_mutation(token))return false;
 return amdgpu::dal_hdmi_release(token);
}
// roadmap-4k160 Option A: single HDMI/DAL owner for the boot. The token is
// published only by the pre-desktop DP160 hold after it retained the owner
// with presentation open; until then every helper below is inactive.
static uint32_t gPreholdToken, gPreholdPublished, gPreholdDead;
static n48preown::View preholdView() {
 n48preown::View v{};
 v.published=__atomic_load_n(&gPreholdPublished,__ATOMIC_ACQUIRE)!=0;
 v.dead=__atomic_load_n(&gPreholdDead,__ATOMIC_ACQUIRE)!=0;
 v.token=__atomic_load_n(&gPreholdToken,__ATOMIC_ACQUIRE);
 v.gateOwner=gHdmiLease.owns(v.token);v.gateOpen=!gHdmiLease.blocked();
 v.dalOwned=amdgpu::dal_hdmi_owned(v.token);
 return v;
}
bool hdmiPreholdPublish(uint32_t token) {
 if(!token||!gHdmiLease.owns(token)||gHdmiLease.blocked()||!amdgpu::dal_hdmi_owned(token))return false;
 uint32_t none=0;
 if(!__atomic_compare_exchange_n(&gPreholdToken,&none,token,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return false;
 __atomic_store_n(&gPreholdPublished,1u,__ATOMIC_RELEASE);
 N48LOG("prehold: owner token %u published; HDMI/DP160 trials adopt it (Option A)",token);
 return true;
}
namespace {
struct PreholdKextEnv {
 n48preown::View view(){return preholdView();}
 uint32_t beginNormal(){return hdmiLeaseBegin();}
 bool close(uint32_t t){return gHdmiLease.close_reserved(t);}
 bool ready(uint32_t t){return hdmiLeaseReady(t);}
 bool buffersOk(uint32_t t){return hdmiBuffersValidate(t);}
 void touch(){if(gSXLock[2]){IOLockLock(gSXLock[2]);gSX[2].lastActivityNs=::now_ns();IOLockUnlock(gSXLock[2]);}}
 bool handoff(uint32_t t){const bool ok=gHdmiLease.handoff_verified(t,true);if(ok)hdmiBuffersForget(t);return ok;}
 bool keepOpen(uint32_t t){const bool ok=gHdmiLease.keep_open_before_mutation(t);if(ok)hdmiBuffersForget(t);return ok;}
 bool dalOwned(uint32_t t){return amdgpu::dal_hdmi_owned(t);}
 uint32_t published(){return __atomic_load_n(&gPreholdPublished,__ATOMIC_ACQUIRE)?__atomic_load_n(&gPreholdToken,__ATOMIC_ACQUIRE):0u;}
 void markDead(){__atomic_store_n(&gPreholdDead,1u,__ATOMIC_RELEASE);N48LOG("prehold: owner retired; barrier retained, no later adoption");}
 void refused(const n48preown::View&v){N48LOG("HDMI lease refused: prehold owner %u published=%u dead=%u gate=%u/%u dal=%u",v.token,v.published,v.dead,v.gateOwner,v.gateOpen,v.dalOwned);}
};
}
uint32_t hdmiPreholdAdoptable() {
 // CPU-only: the published owner token when a trial may adopt it now, else 0.
 const auto v=preholdView();
 return n48preown::begin(v)==n48preown::Mode::Adopt?v.token:0u;
}
void hdmiPreholdRetire() {PreholdKextEnv e;e.markDead();}
uint32_t hdmiLeaseBeginForTrial(bool *adopted) {PreholdKextEnv e;return n48preown::beginForTrial(e,adopted);}
bool hdmiLeaseEndAdopted(uint32_t token, bool verified, bool mutationAttempted) {
 PreholdKextEnv e;return n48preown::endAdopted(e,token,verified,mutationAttempted);
}

bool hdmiLeaseFinish(uint32_t token, bool verified) {
	if (!verified || !hdmiLeaseReady(token) || !hdmiBuffersValidate(token)) return false;
	// Do not let the legacy idle timer immediately undo a verified mode handoff.
	if (gSXLock[2]) { IOLockLock(gSXLock[2]); gSX[2].lastActivityNs=::now_ns(); IOLockUnlock(gSXLock[2]); }
	if(!gHdmiLease.finish(token,true))return false;
	return amdgpu::dal_hdmi_release(token);
}

void dpltHdmiTouch() { if (gSXLock[2]) { IOLockLock(gSXLock[2]); gSX[2].lastActivityNs=::now_ns(); IOLockUnlock(gSXLock[2]); } }

uint32_t scanXGeneration(uint32_t inst) { return (inst == 1u || inst == 2u) ? gSX[inst].gen : 0u; }
uint32_t scanXGpuHeld(uint32_t inst) {
	const n48scanx::XDesc *d = sx_desc(inst);
	if (d == nullptr || !sx_latched_inst(inst) || gSXLock[inst] == nullptr) return 0u;
	IOLockLock(gSXLock[inst]);
	uint32_t code = 0u;
	if (gSX[inst].acquired) { SXEnv env(*d); uint64_t p = 0, e = 0; bool pend = false; (void)n48scanx::read_plane(env, *d, &p, &e, &pend); code = n48scanx::gpu_held_code(true, gSX[inst].tbl, e); }
	IOLockUnlock(gSXLock[inst]);
	return code;
}

// 881 (amd/n48_xreserve_pure.h): the slot size the bundle's scan-out of `inst` will allocate three times, while that instance's plane is HELD
// for a macOS display (fbhold done) and the instance's scan-out is latched on; 0 otherwise. CPU-only.
uint64_t scanXSlotBytes(uint32_t inst) {
	const n48scanx::XDesc *d = sx_desc(inst);
	if (d == nullptr || d->inst != inst || !sx_latched_inst(inst)) return 0ull;
	return __atomic_load_n(&gD2Pl[d2i(inst)].stage, __ATOMIC_ACQUIRE) == N48D2_PL_HELD ? d->allocBytes : 0ull;
}
// out: [0] A [1] extended OTG frame count [2] the M6 table generation [3] 0 (the native client fills the free visible-VRAM figure) [4] the instance's geometry: w | h << 16 | pitchPx << 32 (the bundle cross-checks it against its own constants)
extern volatile uint32_t gScanXRevokeLate;
uint32_t scanXAcquire(uint32_t inst, uint64_t out[5]) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){return n48scan::kBusy;}

	const n48scanx::XDesc *d = sx_desc(inst);
	if (d == nullptr || d->inst != inst) return n48scan::kBadArg;
	if (!sx_latched_inst(inst)) return n48scan::kUnsupported;
	if (inst == 1u && __atomic_load_n(&gDp2Resizing, __ATOMIC_ACQUIRE)) return n48scan::kBusy;      // 919: the plane is changing size: the bundle asks again shortly
	if (inst == 1u && __atomic_load_n(&gSxEngineHold, __ATOMIC_ACQUIRE) != 0u) return n48scan::kBusy;   // option 4 (4c): the 160 Hz engine holds the plane: asked again shortly, as above
// VCN55-BEGIN
 n48hdmilease::Admission vcn55Admission(gV55Pipe1Mutators,n48vcn50::mode2()&&inst==1u);
 if(!vcn55Admission){return n48scan::kBusy;}
// VCN55-END
	n48hdmilease::Admission hdmiAdmission(gHdmiLease, inst == 2u);
	if (!hdmiAdmission) return n48scan::kBusy;
	SXEnv env(*d);
	uint64_t o[2] = { 0, 0 };
	uint32_t rc = n48scanx::acquire(env, *d, gSX[inst], o);
	if (rc == n48scan::kOk && inst == 1u && __atomic_load_n(&gDp2Resizing, __ATOMIC_ACQUIRE) && !__atomic_load_n(&gScanXRevokeLate, __ATOMIC_ACQUIRE)) {
		// This Acquire passed the busy check above just before a size change began and took the plane inside it. It is given back at once (A again,
		// marked as taken back) and answered busy: the bundle asks again after the change, against the new geometry, instead of registering slots on a plane
		// that is being reprogrammed (the Register would fail and the bundle would switch the display OFF for good).
		uint64_t r[2] = { 0, 0 };
		(void)n48scanx::restore(env, *d, gSX[inst], "acquired while the plane changes size", 0u, r);
		if (gSXLock[inst]) { IOLockLock(gSXLock[inst]); if (!gSX[inst].acquired) gSX[inst].revoked = true; IOLockUnlock(gSXLock[inst]); }
		N48LOG("scanx: Acquire(instance 1) fell into a size change: given back (A verified %llu), answered busy", (unsigned long long)r[0]);
		rc = n48scan::kBusy;
	}
	// Option 4, stage 6 (fourth hardware trial, 10 Dec 2026): right after the 160 Hz engine paired the plane, the bundle's Acquire was refused on a
	// half's DCHUBP_CNTL (reason 11) and the bundle switched the 4K OFF for the session (the boot's colour bars stayed). A half that has just been
	// started can still carry its LATCHED underflow status (862), or be a frame away from unblanked: neither is "the plane is lost". The bundle is
	// answered busy (it asks again in 200 ms); a latched underflow is cleared once per ask (the 862 strobe). Bounded: after kSxPairRetries asks the
	// refusal stands.
	if (inst == 1u && d->paired) {
		static uint32_t tries = 0;
		if (rc == n48scan::kOk) tries = 0;
		else if (rc == n48scan::kNotReady && gSX[1].lastAcquireWhy == n48scanx::kWhyHubp && tries < 40u) {
			++tries;
			const uint32_t regs[2] = { d->regHubpCntl, d->pHubpCntl };
			uint32_t was[2] = { 0, 0 }, now[2] = { 0, 0 };
			for (unsigned i = 0; i < 2; ++i) {
				was[i] = now[i] = env.rd(regs[i]);
				if (was[i] == 0xFFFFFFFFu || (was[i] & N48D2_HUBP_UNDERFLOW_MASK) == 0u) continue;
				if (!dcn41_allow_write(&gDcn.allow, regs[i], was[i] | 0x80000000u, "sx-pair-ufclear")) continue;
				amdgpu::WREG32(*gDcn.dev, regs[i], was[i] | 0x80000000u);
				dcn_udelay(nullptr, 50);
				amdgpu::WREG32(*gDcn.dev, regs[i], env.rd(regs[i]) & ~0x80000000u);
				now[i] = env.rd(regs[i]);
			}
			if (tries <= 6u || !(tries & 7u))
				N48LOG("scanx: Acquire(instance 1, paired) not ready on a half's DCHUBP_CNTL (ask %u): HUBP%u %#x -> %#x, HUBP%u %#x -> %#x: answered busy", tries,
				       (unsigned)d->otgInst, was[0], now[0], (unsigned)d->pInst, was[1], now[1]);
			rc = n48scan::kBusy;
		}
	}
	if (rc == n48scan::kOk && inst == 2u) firstFaultArm(0,n48firstfault::FirstAcquire);
	if (rc == n48scan::kOk) { out[0] = o[0]; out[1] = o[1]; out[2] = (uint64_t)n48disp_m6_gen(); out[3] = 0ull; out[4] = (uint64_t)d->w | ((uint64_t)d->h << 16) | ((uint64_t)d->pitchPx << 32); }
	return rc;
}
uint32_t scanXRegister(uint32_t inst, bool boVis, uint64_t boMc, uint64_t boSize, uint64_t offset, uint32_t pitchBytes, uint32_t width, uint32_t height, uint32_t format, uint64_t out[2]) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){return n48scan::kBusy;}

	const n48scanx::XDesc *d = sx_desc(inst);
	if (d == nullptr || d->inst != inst) return n48scan::kBadArg;
	if (!sx_latched_inst(inst)) return n48scan::kUnsupported;
// VCN55-BEGIN
 n48hdmilease::Admission vcn55Admission(gV55Pipe1Mutators,n48vcn50::mode2()&&inst==1u);
 if(!vcn55Admission){return n48scan::kBusy;}
// VCN55-END
	n48hdmilease::Admission hdmiAdmission(gHdmiLease, inst == 2u);
	if (!hdmiAdmission) return n48scan::kBusy;
	if (inst == 1u && __atomic_load_n(&gSxEngineHold, __ATOMIC_ACQUIRE) != 0u) return n48scan::kBusy;   // option 4 (4c): no slot while the engine holds the plane
	SXEnv env(*d);
	n48scanx::Excl ex;
	sx_excl_snapshot(inst, &ex);
	const n48scanx::RegIn in { boVis, boMc, boSize, offset, pitchBytes, width, height, format };
	return n48scanx::register_slot(env, *d, gSX[inst], in, ex, out);
}
uint32_t scanXPresent(uint32_t inst, uint64_t slotId, uint64_t flags, uint64_t out[3]) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){return n48scan::kBusy;}

	const n48scanx::XDesc *d = sx_desc(inst);
	if (d == nullptr || d->inst != inst) return n48scan::kBadArg;
	if (!sx_latched_inst(inst)) return n48scan::kUnsupported;
	n48hdmilease::Admission hdmiAdmission(gHdmiLease, inst == 2u, true);
	if (!hdmiAdmission) return n48scan::kBusy;
	SXEnv env(*d);
	firstFaultSample(n48firstfault::BeforePresent,inst,slotId,0,0);
	const uint32_t rc=n48scanx::present(env, *d, gSX[inst], slotId, flags, out);
	if (rc == 0u && d->otgInst == 1u) vrr_frame(1u);   // The second DisplayPort display's variable range
	firstFaultSample(n48firstfault::AfterPresent,inst,slotId,rc==0?out[0]:0,rc);
	return rc;
}
uint32_t scanXStatus(uint32_t inst, struct n48n_scan_status *o, uint64_t out[4]) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){return n48scan::kBusy;}

	const n48scanx::XDesc *d = sx_desc(inst);
	if (d == nullptr || d->inst != inst) return n48scan::kBadArg;
	if (!sx_latched_inst(inst)) return n48scan::kUnsupported;
	n48hdmilease::Admission hdmiAdmission(gHdmiLease, inst == 2u, true);
	if (!hdmiAdmission) return n48scan::kBusy;
	SXEnv env(*d);
	n48scanx::StatusOut st;
	if (n48m6_latched_on() && n48m6flip_latched_on()) n48disp_m6_flush();   // (R5) the keep-alive flushes a deferred table publish
	const uint32_t rc = n48scanx::status(env, *d, gSX[inst], &st);
	if (rc != n48scan::kOk) return rc;
	bzero(o, sizeof(*o));
	o->acquired = st.acquired; o->flags = st.flags; o->front_slot = st.frontSlot; o->pending_slot = st.pendingSlot;
	o->frame_count = st.frameCount; o->console_mc = st.consoleMc; o->plane_mc = st.planeMc; o->earliest_mc = st.earliestMc;
	o->presents = st.presents; o->latched = st.latched; o->replaced = st.replaced; o->repeats = st.repeats;
	o->vupdates = 0; o->latch_irq = 0; o->latch_poll = st.latchPoll; o->refused = st.refused;          // the HDMI instances are poll-only: no VUPDATE source, no IRQ latches
	o->first_latch_ns = st.firstLatchNs; o->last_latch_ns = st.lastLatchNs;
	o->idle_ms = st.idleMs; o->watchdog_restores = st.wdRestores; o->storm_trips = 0; o->geom_refused = st.geomRefused;
	for (uint32_t i = 0; i < n48scan::kMaxSlots; i++) {
		n48n_scan_slot &sl = o->slot[i];
		sl.mc = st.slot[i].mc; sl.latched_frame = st.slot[i].latchedFrame; sl.used = st.slot[i].used; sl.flags = st.slot[i].flags; sl.presents = st.slot[i].presents; sl.latches = st.slot[i].latches;
	}
	out[0] = (uint64_t)n48disp_m6_gen(); out[1] = st.reuseInuseRefused; out[2] = st.restores | (st.restoreFailures << 32); out[3] = st.writeRefused | (st.writeFailed << 32);
	return n48scan::kOk;
}
uint32_t scanXRelease(uint32_t inst, const char *why, uint64_t out[2]) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){gDisplayTopology.invalidate(); if(out){out[0]=0;out[1]=0;} return n48scan::kBusy;}

	const n48scanx::XDesc *d = sx_desc(inst);
	if (d == nullptr || !sx_latched_inst(inst) || gSXLock[inst] == nullptr) { if (out) { out[0] = 1; out[1] = 0; } return 0u; }       // nothing was ever acquired (a latch is OFF, or no Acquire ran): no register, no lock
// VCN55-BEGIN
 n48hdmilease::Admission vcn55Admission(gV55Pipe1Mutators,n48vcn50::mode2()&&inst==1u);
 if(!vcn55Admission){if(out){out[0]=0;out[1]=0;} return n48scan::kBusy;}
// VCN55-END
	n48hdmilease::Admission hdmiAdmission(gHdmiLease, inst == 2u);
	if (!hdmiAdmission) { if(out) {out[0]=0;out[1]=0;} return n48scan::kBusy; } // unverified: caller retains/leaks pinned BOs
	SXEnv env(*d);
	return n48scanx::restore(env, *d, gSX[inst], why, 0u, out);
}
// 919 (resolution change): take instance `inst` back from the bundle before its plane changes size: the restore of A, then every later Present answers
// kRevoked until the bundle acquires again. Returns 1 when the plane is on A (or nothing was acquired), 0 when the restore did not verify.
volatile uint32_t gScanXRevokeLate = 0;   // NVRAM navi48-norevokemark=1 = the order before 0.1.124 (the mark after the restore, no give-back in Acquire)
void scanXSetRevokeLate(bool late) { __atomic_store_n(&gScanXRevokeLate, late ? 1u : 0u, __ATOMIC_RELEASE); }
uint32_t scanXRevoke(uint32_t inst) {
// VCN55-BEGIN
 if(inst==1u&&vcn55Pipe1Retained()){n48vcn50::requestFault(uint32_t(n48vcnrt::Code::Owner));return 0;}
// VCN55-END
	uint64_t o[2] = { 0, 0 };
	// The mark is set BEFORE the restore begins (under the instance's lock), so no Status or Present of the bundle can see the restore, or the moment after it,
	// without the mark (navi48_scanx_flow.h: status / present). An Acquire that was already past its busy check and took the plane meanwhile is marked after the release.
	bool was = false; uint64_t acq0 = 0;
	const bool have = inst <= 2u && gSXLock[inst] != nullptr;
	const bool late = __atomic_load_n(&gScanXRevokeLate, __ATOMIC_ACQUIRE) != 0u;
	if (have) { IOLockLock(gSXLock[inst]); was = gSX[inst].acquired; acq0 = gSX[inst].acquires; if (was && !late) gSX[inst].revoked = true; IOLockUnlock(gSXLock[inst]); }
	const uint32_t rc = scanXRelease(inst, "the plane changes size (resolution change)", o);
	if (have) { IOLockLock(gSXLock[inst]); if (!late && !was && gSX[inst].acquires != acq0 && !gSX[inst].acquired) was = true; if (was) gSX[inst].revoked = true; IOLockUnlock(gSXLock[inst]); }
	N48LOG("scanx: instance %u taken back for a size change (was acquired %u): rc %#x, A verified %llu, plane MC %#llx", inst, was ? 1u : 0u, rc, (unsigned long long)o[0], (unsigned long long)o[1]);
	return rc == 0u && o[0] == 1u ? 1u : 0u;
}
// ---- Option 4, stage 4c: instance 1 as the 160 Hz engine's producer (rules: navi48_dp2_engine_producer_pure.h) --------------------------------------
// ---- Stage 6 (10 Dec 2026, the owner: "the screen stays dark too long at a rate change") --------------------------------------------------------------
// While the engine holds the plane the display scans surface A, which is black: about 2.5 s for a round, 3.7 s for a return, both for a change
// between two high rates, and then until WindowServer draws its next frame (the bundle asks for the plane back only with a frame: 5 s more
// were measured on an idle desktop). The main display's engine shows a frozen copy of the desktop instead; the same here: right before a
// take-back the frame the plane shows is copied into A (one SDMA copy of the 3840x2160 slot), so the picture stays (frozen) through the
// round and until the first new frame. Only the link's own retraining is dark then.
// A must not keep that picture: a plane that goes back to A later (WindowServer gone, the login window) would show an old desktop. A watcher
// makes A black again once the bundle presents its own slots. Until then A is what the display shows, and it is the desktop as it was (an
// idle desktop draws no frame: blacking A on a timer would turn an idle screen black).
// Boot-arg navi48-d2freeze=0 turns the copy off (a black A through the round, as before).
static volatile uint32_t gSxFrozen = 0;          // A holds a desktop frame (1) / the watcher thread is running (bit 1)
constexpr uint32_t kFreezeStepMs = 500u;
constexpr uint64_t kSxFreezeBytes = (uint64_t)n48eprod::kW * 4u * n48eprod::kH;      // the copy operator's one image size (navi48_dp2_freeze_copy)
static bool sxFreezeOn() { static int k = -1; if (k < 0) { uint32_t v = 1; k = PE_parse_boot_argn("navi48-d2freeze", &v, sizeof(v)) && v == 0u ? 0 : 1; } return k == 1; }
// 0 = not yet (a round holds the plane, or the bundle does not show a slot of its own), 1 = written, 2 = cannot be written.
// The instance lock is held over the write (a few tens of milliseconds, once per round): the next round's copy into A waits for it.
static uint32_t sxFreezeBlackA() {
	if (!gSXLock[1] || !gDcn.dev) return 2u;
	uint32_t rc = 0u;
	IOLockLock(gSXLock[1]);
	const n48scanx::ScanX &x = gSX[1];
	if (__atomic_load_n(&gSxEngineHold, __ATOMIC_ACQUIRE) == 0u && x.acquired && !x.restoring && !x.wantRestore && x.tbl.front != n48scan::kNoSlot) {
		const uint64_t A = x.bufA, base = gDcn.dev->vramMcBase, bytes = kSxFreezeBytes;
		if (A < base || A - base > gDcn.dev->bar0Size || bytes > gDcn.dev->bar0Size - (A - base)) rc = 2u;
		else { amdgpu::bar0_memset_vram(*gDcn.dev, A - base, 0xFF000000u, bytes); amdgpu::amdgpu_hdp_flush(*gDcn.dev); rc = 1u; }
	}
	IOLockUnlock(gSXLock[1]);
	return rc;
}
static void sxFreezeWatch(void *, wait_result_t) {
	uint32_t rc = 0u;
	while (rc == 0u) { IOSleep(kFreezeStepMs); rc = sxFreezeBlackA(); }
	N48LOG("DP2 engine producer: surface A black again (the bundle presents its own frames): %s", rc == 1u ? "done" : "NOT written");
	__atomic_store_n(&gSxFrozen, 0u, __ATOMIC_RELEASE);
	thread_terminate(current_thread());
}
// Right before a take-back: the frame the bundle shows now -> A. Nothing happens when the plane is not the bundle's or does not show one of its slots.
static void sxEngineFreeze(const char *when) {
	if (!sxFreezeOn() || !gSXLock[1]) return;
	const n48scanx::XDesc d = gSXDescA;
	SXEnv env(d);
	uint64_t prog = 0, early = 0, A = 0, src = 0; bool pend = true;
	Navi48DpSnapshotCopyReport r{};
	bool ok = false;
	const uint64_t t0 = ::now_ns();
	IOLockLock(gSXLock[1]);      // held over the copy: no Present changes the shown slot meanwhile (a few milliseconds)
	const n48scanx::ScanX &x = gSX[1];
	A = x.bufA;
	if (x.acquired && !x.restoring && !x.wantRestore && x.width == n48eprod::kW && x.height == n48eprod::kH && x.pitchPx == n48eprod::kW &&
	    n48scanx::read_plane(env, d, &prog, &early, &pend))
		for (uint32_t i = 0; i < n48scan::kMaxSlots; ++i)
			if (x.tbl.s[i].used && x.tbl.s[i].mc == prog && x.tbl.s[i].bytes >= kSxFreezeBytes) src = prog;
	if (src != 0u && A != 0u && A != src) ok = navi48_dp2_freeze_copy(src, A, t0 + 200000000ull, &r);
	IOLockUnlock(gSXLock[1]);
	N48LOG("DP2 engine producer: frame for the %s: plane %#llx (pending %u) -> A %#llx: %s (status %u attempted %u completed %u, %llu us)", when,
	       (unsigned long long)prog, pend ? 1u : 0u, (unsigned long long)A, ok ? "copied" : src ? "NOT copied (A stays as it is)" : "no slot on the plane (nothing copied)",
	       (unsigned)r.status, (unsigned)r.attempted, (unsigned)r.completed, (unsigned long long)((::now_ns() - t0) / 1000ull));
	if (!r.attempted) return;      // nothing was written to A
	if (__atomic_exchange_n(&gSxFrozen, 1u, __ATOMIC_ACQ_REL) == 0u) {      // one watcher at a time; a running one sees the next round's hold
		thread_t th = nullptr;
		if (kernel_thread_start(&sxFreezeWatch, nullptr, &th) == KERN_SUCCESS) thread_deallocate(th);
		else { __atomic_store_n(&gSxFrozen, 0u, __ATOMIC_RELEASE); N48LOG("DP2 engine producer: no watcher thread: surface A keeps the frame until the next round"); }
	}
}
// Take instance 1 back for a round (the 919 take-back, then the hold that keeps the bundle out) and judge the surface the engine will scan:
// buffer A on HUBP1, the single 60 Hz plane. *a / *alloc = A and its allocation. false = no surface (the hold stays: the caller releases it).
bool sxEngineTakeBack(uint64_t *a, uint64_t *alloc, uint32_t *why) {
	if (!a || !alloc || !why) return false;
	*a = 0u; *alloc = 0u; *why = (uint32_t)n48eprod::Why::Dead;
	if (!gSXLock[1]) return false;
	__atomic_store_n(&gSxEngineHold, 1u, __ATOMIC_RELEASE);          // before the take-back: no Acquire slips in between
	sxEngineFreeze("round");
	if (scanXRevoke(1u) != 1u) { N48LOG("DP2 engine producer: instance 1 could not be taken back (A not verified)"); return false; }
	const n48scanx::XDesc &d = gSXDescA;
	IOLockLock(gSXLock[1]);
	const bool held = !d.paired && !gSX[1].acquired && !gSX[1].restoring;
	IOLockUnlock(gSXLock[1]);
	if (!held) { N48LOG("DP2 engine producer: instance 1 still held (paired %u)", d.paired ? 1u : 0u); return false; }
	SXEnv env(d);
	n48scanx::Geom g{}; n48scanx::read_geom(env, d, &g);
	uint64_t prog = 0, early = 0; bool pend = true;
	const bool rd = n48scanx::read_plane(env, d, &prog, &early, &pend);
	const uint32_t vmid = env.rd(d.regVmid), ctl = env.rd(d.regSurfControl), vps = env.rd(d.regViewStart);
	const n48eprod::Plane p{ g.w, g.h, g.pitchPx, g.fmt, g.sw, g.dcc, vmid & 0xFu, (ctl & 1u) != 0u, vps,
	                         gDcn.d.hubp_power_gated[1] != 0, pend, !rd || vmid == 0xFFFFFFFFu, prog, early };
	const uint64_t A = env.d2_mc(0);
	const n48eprod::Why w = n48eprod::surface(p, A, d.allocBytes);
	*why = (uint32_t)w;
	N48LOG("DP2 engine producer: instance 1 taken back; HUBP1 %ux%u pitch %u fmt %u, plane %#llx earliest %#llx pending %u, A %#llx (%llu bytes): %s",
	       g.w, g.h, g.pitchPx, g.fmt, (unsigned long long)prog, (unsigned long long)early, pend ? 1u : 0u, (unsigned long long)A,
	       (unsigned long long)d.allocBytes, w == n48eprod::Why::Ok ? "the engine's surface" : "REFUSED");
	if (w != n48eprod::Why::Ok) return false;
	*a = A; *alloc = d.allocBytes;
	return true;
}
// Instance 1's descriptor single <-> paired (HUBP1 + HUBP3 under OTG1's lock), only while the bundle does not hold the plane.
bool sxEnginePaired(bool on) {
	if (!gSXLock[1]) return false;
	if (__atomic_exchange_n(&gD2Busy, 1u, __ATOMIC_ACQ_REL) != 0u) return false;
	IOLockLock(gSXLock[1]);
	const bool ok = n48eprod::desc_change_ok(gSX[1].acquired, gSX[1].restoring);
	if (ok && on != gSXDescA.paired) {
		n48scanx::XDesc single = gSXDescA;
		single.paired = false; single.pInst = 0u;
		single.pSurfConfig = single.pTiling = single.pViewStart = single.pViewDim = single.pHubpCntl = single.pPitch = single.pVmid = 0u;
		single.pAddr = single.pAddrHigh = single.pSurfControl = single.pFlipControl = single.pEarlyLo = single.pEarlyHi = 0u;
		gSXDescA = on ? n48scanx::desc_paired(single, 3u) : single;
	}
	IOLockUnlock(gSXLock[1]);
	__atomic_store_n(&gD2Busy, 0u, __ATOMIC_RELEASE);
	N48LOG("DP2 engine producer: instance 1's descriptor %s: %s", on ? "PAIRED (HUBP1 + HUBP3, OTG1's lock)" : "single (HUBP1)", ok ? "done" : "REFUSED (the bundle holds the plane)");
	return ok;
}
// The bundle may acquire instance 1 again (through the descriptor in force).
void sxEngineRelease() { __atomic_store_n(&gSxEngineHold, 0u, __ATOMIC_RELEASE); }
bool sxEngineHeld() { return __atomic_load_n(&gSxEngineHold, __ATOMIC_ACQUIRE) != 0u; }
bool sxEngineAcquired() {
	if (!gSXLock[1]) return true;                                    // unknown = held by someone: never "free"
	IOLockLock(gSXLock[1]); const bool a = gSX[1].acquired || gSX[1].restoring; IOLockUnlock(gSXLock[1]);
	return a;
}
// The return: the hold again and the take-back of the PAIRED plane (the restore writes A into both halves under OTG1's lock).
bool sxEngineRetake() {
	if (!gSXLock[1]) return false;
	__atomic_store_n(&gSxEngineHold, 1u, __ATOMIC_RELEASE);
	sxEngineFreeze("return to 60 Hz");
	const bool ok = scanXRevoke(1u) == 1u && !sxEngineAcquired();
	N48LOG("DP2 engine producer: the paired plane taken back for the return to 60 Hz: %s", ok ? "on A" : "NOT verified (the hold stays)");
	return ok;
}
// After the engine's 60 Hz restore: HUBP1 ALONE scans `a` (read from the hardware, not from the descriptor), nothing pending, fetched.
bool sxEngineSingleOn(uint64_t a) {
	if (a == 0u || gDcn.d.hubp_power_gated[1]) return false;
	gDcn.d.hubp_request_addr[1] = a; gDcn.d.hubp_request_valid[1] = 1;   // the restore wrote HUBP1 with checked IO: associate the expected address (as resume_single does)
	bool pending = true; uint64_t early = 0, cur = 0;
	const bool ok = dcn41_hubp_is_flip_pending(&gDcn.d, 1u, &pending, &early) == DCN41_OK && dcn41_hubp_read_primary_addr(&gDcn.d, 1u, &cur) == DCN41_OK &&
	                !pending && cur == a && early == a;
	const uint32_t dim = gDcn.d.rreg(gDcn.d.cookie, gSXDescA.regViewDim);
	const bool whole = (dim & 0xFFFFu) == n48eprod::kW && ((dim >> 16) & 0xFFFFu) == n48eprod::kH;     // one pipe shows the whole 3840 again
	N48LOG("DP2 engine producer: HUBP1 alone after the return: plane %#llx earliest %#llx pending %u viewport %#x: %s", (unsigned long long)cur,
	       (unsigned long long)early, pending ? 1u : 0u, dim, ok && whole ? "on A" : "NOT the single plane");
	return ok && whole;
}
uint32_t scanXBoGone(uint32_t inst, uint32_t pinMask, uint32_t pinGen, bool alwaysFull, uint64_t *out) {
    n48topology::Admission topologyAdmission(gDisplayTopology);
    if(!topologyAdmission){gDisplayTopology.invalidate(); if(out){out[0]=0;out[1]=0;} return 2u;}

	const n48scanx::XDesc *d = sx_desc(inst);
	if (d == nullptr || !sx_latched_inst(inst) || gSXLock[inst] == nullptr) return 0u;
// VCN55-BEGIN
 n48hdmilease::Admission vcn55Admission(gV55Pipe1Mutators,n48vcn50::mode2()&&inst==1u);
 if(!vcn55Admission){if(out){out[0]=0;out[1]=0;} return 2u;}
// VCN55-END
	n48hdmilease::Admission hdmiAdmission(gHdmiLease, inst == 2u);
	if (!hdmiAdmission) { if(out) {out[0]=0;out[1]=0;} return 2u; } // unverified: caller retains/leaks pinned BOs
	SXEnv env(*d);
	return n48scanx::bo_gone(env, *d, gSX[inst], pinMask, pinGen, alwaysFull, out);
}
// instance 0's Register asks this under gScan.lock (latches m6 + m6flip ON): does [mc, mc + bytes) overlap an HDMI display's A, B or a registered slot? One display's lock at a time, never together.
bool scanXClash(uint64_t mc, uint64_t bytes) {
	if (!sx_latched() || bytes == 0ull) return false;
	bool clash = false;
	for (uint32_t inst = 1u; inst <= 2u; inst++) {
		const n48scanx::XDesc *d = sx_desc(inst);
		if (d == nullptr || !sx_latched_inst(inst)) continue;        // instance 1 only with navi48-m6flip1: with it OFF this is 0.0.661's check exactly
		if (__atomic_load_n(&gD2Pl[d->d2idx].stage, __ATOMIC_ACQUIRE) != N48D2_PL_NONE) {
			const uint64_t sb = sx_pair_bytes(inst);
			for (uint32_t i = 0; i < 2u; i++) if (gD2Pl[d->d2idx].mc[i] != 0ull && n48scan::ranges_overlap(mc, bytes, gD2Pl[d->d2idx].mc[i], sb)) clash = true;
		}
		IOLock *l = gSXLock[inst];
		if (l != nullptr) {
			IOLockLock(l);
			for (uint32_t i = 0; i < n48scan::kMaxSlots; i++) if (gSX[inst].tbl.s[i].used && n48scan::ranges_overlap(mc, bytes, gSX[inst].tbl.s[i].mc, gSX[inst].tbl.s[i].bytes)) clash = true;
			IOLockUnlock(l);
		}
	}
	return clash;
}
void scanXShutdown() {
	for (uint32_t inst = 1u; inst <= 2u; inst++) {
		if (gSXLock[inst] == nullptr) continue;
		uint64_t r[2] = { 1, 0 };
		(void)scanXRelease(inst, "kext stop", r);
		for (uint32_t i = 0; i < 2000u && __atomic_load_n(&gSX[inst].watchdogAlive, __ATOMIC_ACQUIRE) != 0u; i++) /*nolock*/ IOSleep(1);
		if (__atomic_load_n(&gSX[inst].watchdogAlive, __ATOMIC_ACQUIRE) != 0u) N48LOG("scanx: kext stop: the instance-%u watchdog thread is still alive after 2 s", inst);
	}
}

// accel `m6xstat [page]` (action 107): READ-ONLY. The argument is page | instance << 8 (instance 0 = the default, 2 = the monitor B; 1 = the monitor A). Page 0 the state and counters, page 1 the slots, the refusal counters and the writer's record, page 2 the live
// HUBPn / OTGn registers (the run kit's per-minute health read: underflow, ODMn bit 10, the VM fault, FLIP_PENDING, EARLIESTn). With a latch OFF only v[0] bits 0..1 / 11 (the latch words) are filled and NOTHING is read.
// v[0] bit 11: navi48-m6flip1 latched, bits 12..13: the instance reported.
uint32_t scanXReport(uint64_t arg, uint64_t *v, unsigned n) {
	if (!v || n < 13u) return n48scan::kBadArg;
	for (unsigned i = 0; i < 13u; i++) v[i] = 0ull;
	const uint64_t page = arg & 0xFFull;
	uint32_t inst = (uint32_t)((arg >> 8) & 0xFFull);
	if (inst == 0u) inst = 2u;
	const n48scanx::XDesc *d = sx_desc(inst);
	const bool l1 = n48m6_latched_on(), l2 = n48m6flip_latched_on(), l3 = n48m6flip1_latched_on();
	v[0] = (l1 ? 1ull : 0ull) | (l2 ? 2ull : 0ull) | (l3 ? (1ull << 11) : 0ull) | ((uint64_t)(inst & 3u) << 12);
	if (d == nullptr || (arg >> 16) != 0ull || page > 2ull) return n48scan::kBadArg;
	if (!l1 || !l2 || (inst == 1u && !l3)) return n48scan::kOk;
	SXEnv env(*d);
	if (page == 2ull) {
		if (!gDcn.dev || !__atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE)) return n48scan::kNotReady;
		v[0] |= 4ull;
		v[1] = (uint64_t)env.rd(d->regHubpCntl) | ((uint64_t)env.rd(d->regVmFault) << 32);
		v[2] = (uint64_t)env.rd(d->regOdmGlobal) | ((uint64_t)env.rd(d->regOtgFrame) << 32);
		v[3] = (uint64_t)env.rd(d->regFlipControl) | ((uint64_t)env.rd(d->regViewDim) << 32);
		v[4] = (uint64_t)env.rd(d->regAddr) | ((uint64_t)env.rd(d->regAddrHigh) << 32);
		v[5] = (uint64_t)env.rd(d->regEarlyLo) | ((uint64_t)env.rd(d->regEarlyHi) << 32);
		v[6] = (uint64_t)env.rd(d->regPitch) | ((uint64_t)env.rd(d->regSurfConfig) << 32);
		v[7] = (uint64_t)env.rd(d->regSurfControl) | ((uint64_t)env.rd(d->regVmid) << 32);
		v[8] = (uint64_t)env.rd(d->regOtgControl);
		v[9] = (uint64_t)gD2Pl[d->d2idx].stage | ((uint64_t)gD2Pl[d->d2idx].cur << 8) | ((uint64_t)(amdgpu::n1c_d2_pinned(inst) ? 1u : 0u) << 16);
		v[10] = gD2Pl[d->d2idx].mc[0]; v[11] = gD2Pl[d->d2idx].mc[1];
		return n48scan::kOk;
	}
	if (gSXLock[inst] == nullptr) return n48scan::kOk;     // nothing was ever acquired
	IOLockLock(gSXLock[inst]);
	const n48scanx::ScanX &x = gSX[inst];
	if (page == 0ull) {
		v[0] |= (x.acquired ? 4ull : 0ull) | (x.restoring ? 8ull : 0ull) | (x.wantRestore ? 16ull : 0ull) | (x.restoreFailed ? 32ull : 0ull) | (x.haveConsole ? 64ull : 0ull);
		if (x.acquired) { uint64_t pp = 0, ee = 0; bool pd = false; (void)n48scanx::read_plane(env, *d, &pp, &ee, &pd); v[0] |= (uint64_t)n48scanx::gpu_held_code(true, x.tbl, ee) << 8; }      // bits 8..10: GPU-held code (0 not, 1..3 slot k+1 is fetched, 4 not a slot)
		v[1] = (uint64_t)x.gen | (x.acquires << 32);
		v[2] = x.bufA; v[3] = x.bufB;
		v[4] = x.tbl.presents | (x.tbl.latched << 32);
		v[5] = x.tbl.replaced | (x.refused << 32);
		v[6] = x.latchPoll | (x.reuseInuseRefused << 32);
		v[7] = x.wdRestores | (x.restores << 32);
		v[8] = x.restoreFailures | (x.acquireRefused << 32);
		v[9] = (uint64_t)x.lastAcquireWhy | ((uint64_t)n48disp_m6_gen() << 32);
		v[10] = x.lastActivityNs ? (::now_ns() - x.lastActivityNs) / 1000000ull : 0ull;
		v[11] = x.lastRestoreUs; v[12] = x.lastWritten;
	} else {
		for (uint32_t i = 0; i < n48scan::kMaxSlots; i++) { v[1 + i] = x.tbl.s[i].used ? x.tbl.s[i].mc : 0ull; v[4 + i] = (uint64_t)x.tbl.s[i].presents | ((uint64_t)x.tbl.s[i].latches << 32); }
		v[7] = x.writeRefused | (x.writeFailed << 32);
		v[8] = x.untaggedRefused | (x.geomRefused << 32);
		v[9] = x.firstLatchNs; v[10] = x.lastLatchNs;
		v[11] = (uint64_t)(x.tbl.front == n48scan::kNoSlot ? 0xFFFFFFFFu : n48scanx::id_of(*d, x.tbl.front)) | ((uint64_t)(x.tbl.pendActive ? n48scanx::id_of(*d, x.tbl.pendSlot) : 0xFFFFFFFFu) << 32);
		v[12] = x.lastWritten;
	}
	IOLockUnlock(gSXLock[inst]);
	return n48scan::kOk;
}

// Verb 109 `ufclear <0|2|both> [dry]` (dcn/navi48_ufclear_pure.h, host test tests/native_ufclear_test.cpp). Clears the sticky OPTC underflow flag of ODM0 / ODM2
// ONCE so a read-only watch can time the next underflow. Single flight under gD2Busy (it excludes disp2, which clears ODM2 itself); refused while a mode trial is
// busy (gMt.busy: the trial owns ODM0's detector). Each write: n48uf::write_allowed (two addresses, bit 12 only) inside run(), then dcn_wreg (the DCN allowlist).
namespace {
struct UfKextEnv {
	bool device() { return __atomic_load_n(&gDcn.armed, __ATOMIC_ACQUIRE) && gDcn.dev; }
	bool d2_try_busy() { return __atomic_exchange_n(&gD2Busy, 1u, __ATOMIC_ACQ_REL) == 0u; }
	void d2_release() { __atomic_store_n(&gD2Busy, 0u, __ATOMIC_RELEASE); }
	bool trial_busy() { return __atomic_load_n(&gMt.busy, __ATOMIC_ACQUIRE) != 0u; }
	bool dp_busy() { return scanDpHoldBlocksStop() || __atomic_load_n(&gDpLtBusy, __ATOMIC_ACQUIRE) != 0u || gDpTransport.touched; }
	uint32_t rd(uint32_t abs) { return dcn_rreg(&gDcn, abs); }
	void wr(uint32_t abs, uint32_t v) { dcn_wreg(&gDcn, abs, v); }
};
}  // namespace
uint32_t ufClear(uint64_t arg, uint64_t *out, unsigned outCount) {
	n48hdmilease::Admission hdmiAdmission(gHdmiLease);
	if (!hdmiAdmission) { n48uf::Result r={}; r.status=n48uf::kBusy; n48uf::fill(r,out,outCount); return r.status; }

	UfKextEnv env;
	const n48uf::Result r = n48uf::run(env, arg);
	n48uf::fill(r, out, outCount);
	N48LOG("ufclear: arg %#llx -> status %u (%s); main %u/%u", (unsigned long long)arg, r.status, n48uf::status_name(r.status), r.mainH & 0x7FFFu, r.mainV & 0x7FFFu);
	for (unsigned i = 0; i < r.nTargets; i++)
		N48LOG("ufclear: %#06x before %#010x written %#010x after %#010x (wrote %u, strobe written back %u)", r.t[i].abs, r.t[i].before, r.t[i].written, r.t[i].after,
		       r.t[i].wrote ? 1u : 0u, r.t[i].rewrote ? 1u : 0u);
	return r.status;
}

// Login-window HDMI trial only (navi48_hdmi_trial144.inc, stage "boot-latch"). The caller holds the
// drained HDMI lease and a captured buffer snapshot. Clean HUBP0: no write. Exactly the known sticky
// boot underflow: ONE ufclear hubp0 (n48uf::run, its own guards + the DCN allowlist), at most once
// per boot, then HUBP0 must read clean. Anything else: refuse with no write. The strict hdmiMeasure
// health rule runs afterwards unchanged, so a recurring underflow still refuses the trial.
bool hdmiTrialBootLatch(uint32_t token) {
	if (!hdmiLeaseReady(token) || !hdmiBuffersValidate(token)) return false;
	const uint32_t v = dcn_rreg(&gDcn, n48uf::kHubp0);
	const auto verdict = n48hdmilatch::classify(v);
	if (verdict == n48hdmilatch::Verdict::Clean) return true;
	static uint32_t spent = 0;
	if (verdict != n48hdmilatch::Verdict::KnownLatch || __atomic_exchange_n(&spent, 1u, __ATOMIC_ACQ_REL)) {
		N48LOG("HDMI trial boot-latch refused: HUBP0 %#010x verdict %u spent %u", v, (unsigned)verdict, (unsigned)__atomic_load_n(&spent, __ATOMIC_ACQUIRE));
		return false;
	}
	UfKextEnv env;
	const n48uf::Result r = n48uf::run(env, n48uf::kArgHubp0);
	const uint32_t after = dcn_rreg(&gDcn, n48uf::kHubp0);
	N48LOG("HDMI trial boot-latch: HUBP0 before %#010x -> ufclear status %u (%s) after %#010x", v, r.status, n48uf::status_name(r.status), after);
	return r.status == n48uf::kOk && n48hdmilatch::classify(after) == n48hdmilatch::Verdict::Clean &&
	       hdmiLeaseReady(token) && hdmiBuffersValidate(token);
}
