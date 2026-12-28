// (S3 resume, steps R3 + R4a) a real system sleep in a NORMAL boot, with the card brought back by the running driver itself.
// Only in a boot with NVRAM navi48-s3=1 (one boot, see n48_s3resume_latched): then RDNA4FB >= 0.0.38 and Navi48Framebuffer
// (Navi48Accel >= 0.0.18) drop their system-sleep veto, and this file:
//   SLEEP  (kIOMessageSystemWillSleep, priority client): the idle poke and the second link's hot-plug watcher are paused; every
//          range of video memory that holds something the ladder does not rebuild (the console below the driver's base, the GART
//          page table / PDB0 / SMU table block, every USED range of both allocators) is copied by SDMA through a 16 MiB GART-bound
//          system-memory window into one pageable host buffer; then the interrupt source is disabled and the register fence
//          (amdgpu::gN48NoHwAccess) closes every register and BAR0 access of this driver.
//   WAKE   (kIOMessageSystemHasPoweredOn + 1 s, on a thread call): the Resizable BAR sizes as at boot (S3 resets them), the fence
//          opened, the BAR0-visible ranges written back by the CPU (write-combined), the ladder's one-shot latches back to their boot
//          values (run-once marker, doorbell / GFXHUB / queue / CSB flags, PSP state, SMU start latches, the SMU capture gate), the
//          kernel rings and their write-back pages emptied, the PSP bootloader chain, the ladder again, the device-only ranges back
//          by SDMA, the DAL firmware loaded and started again, pipe 0 re-created (dcn/navi48_coldlight.inc, level 6 = with the idle
//          pipes), interrupts and the hot-plug watcher on again.
// NOT YET (later steps): the display engines' software state (scan owner caches, the 160 Hz pair, the second display's pipe),
// native sessions' MES user queues, VCN. Every step logs ("s3resume: ...") and the first failure stops the resume where it is.
#include "amd/amdgpu_sysmem.h"
namespace {
constexpr uint64_t kS3BounceBytes = 16ull << 20;
constexpr uint64_t kS3ChunkBytes = 4ull << 20;       // one COPY_LINEAR packet per submission
constexpr uint32_t kS3MaxRuns = 2u * amdgpu::VRAMBumpAllocator::node_capacity() + 4u;
struct S3Run { uint64_t mc, bytes, at; bool cpu; };   // cpu = inside the BAR0 window: written back by the CPU before the ladder
amdgpu::SysMem gS3Bounce {};
uint64_t gS3BounceMc = 0;
S3Run *gS3Runs = nullptr;
uint32_t gS3RunN = 0;
// The host copy in 32 MiB pageable pieces (0.1.29 asked for ONE 999 MiB pageable buffer at the first real sleep and got none:
// "s3resume: save: no host memory for 999 MiB in 33 ranges"). Kept between sleeps, grown when needed.
constexpr uint64_t kS3SavePiece = 32ull << 20;
constexpr uint32_t kS3MaxSavePieces = 1024u;      // 32 GiB
IOBufferMemoryDescriptor *gS3SaveMd[kS3MaxSavePieces] = {};
uint8_t *gS3SaveVa[kS3MaxSavePieces] = {};
uint32_t gS3SavePieces = 0;
bool gS3Saved = false;
uint32_t gS3Return60Rc = 0;      // What the return to 60 Hz before the save answered (0 = returned or nothing to return)
bool s3_save_reserve(uint64_t total) {
	const uint64_t need = (total + kS3SavePiece - 1) / kS3SavePiece;
	if (need > kS3MaxSavePieces) return false;
	for (; gS3SavePieces < need; gS3SavePieces++) {
		IOBufferMemoryDescriptor *md = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task, kIODirectionInOut | kIOMemoryPageable, kS3SavePiece, page_size);
		uint8_t *va = md ? static_cast<uint8_t *>(md->getBytesNoCopy()) : nullptr;
		if (!va) { if (md) md->release(); return false; }
		gS3SaveMd[gS3SavePieces] = md; gS3SaveVa[gS3SavePieces] = va;
	}
	return true;
}
// the host copy at byte `at`, in the pieces' address order (a range may cross a piece boundary)
template <class F> void s3_save_walk(uint64_t at, uint64_t len, F f) {
	while (len) {
		const uint64_t i = at / kS3SavePiece, o = at % kS3SavePiece, n = (kS3SavePiece - o) < len ? (kS3SavePiece - o) : len;
		f(gS3SaveVa[i] + o, n);
		at += n; len -= n;
	}
}
n48rebar::Census gS3RebarArm {};
uint32_t gS3BarArm[4] = {};
uint32_t gS3Fence = 0x53330000u;
uint64_t s3_ms(uint64_t t0) { return (dp_snapshot_now_ns() - t0) / 1000000ull; }
// the USED ranges of an allocator: the gaps of its sorted free list (offsets are the allocator's own MC space)
uint32_t s3_used_ranges(const amdgpu::VRAMBumpAllocator &a, S3Run *out, uint32_t cap, uint32_t n) {
	if (!a.is_inited() || !a.size()) return n;
	uint64_t prevEnd = 0;
	a.for_each_free([&](uint64_t off, uint64_t len) {
		if (off > prevEnd && n < cap) out[n++] = S3Run{ a.base() + prevEnd, off - prevEnd, 0, false };
		prevEnd = off + len;
	});
	if (prevEnd < a.size() && n < cap) out[n++] = S3Run{ a.base() + prevEnd, a.size() - prevEnd, 0, false };
	return n;
}
// Which graphics-core registers differ between "the boot ladder just ended" and "the resume ladder just ended"? At a cold boot the
// firmware posted the card before this driver ran; after S3 nobody did. 0.1.33..38: the ladder, the memory restore and the display come
// back, a carried-over session's first draw reads a surface 8 bits off (0x800105a000 for 0xffff800105a00000) and the processor stops.
// Two windows of absolute dword offsets: the core's system registers (GC base 0, 0x1260..0x4260: GRBM, CP, RLC, the hub, PA / SQ / TA
// configuration, cache routing, clock gating) and the UCONFIG block (0xc000..0xd000). Read-only, armed boots only.
constexpr uint32_t kS3RegA0 = 0x1260u, kS3RegA1 = 0x4260u, kS3RegB0 = 0xc000u, kS3RegB1 = 0xd000u;
constexpr uint32_t kS3RegN = (kS3RegA1 - kS3RegA0) + (kS3RegB1 - kS3RegB0);
uint32_t gS3RegBoot[kS3RegN], gS3RegNow[kS3RegN];
bool gS3RegHave = false;
inline uint32_t s3_reg_abs(uint32_t i) { return i < (kS3RegA1 - kS3RegA0) ? kS3RegA0 + i : kS3RegB0 + (i - (kS3RegA1 - kS3RegA0)); }
uint64_t s3_reg_snapshot(const amdgpu::DeviceContext &dev, uint32_t *out) {
	const uint64_t t0 = dp_snapshot_now_ns();
	if (!dev.rmmio || dev.rmmioSize < (uint64_t)kS3RegB1 * 4u) { bzero(out, sizeof(uint32_t) * kS3RegN); return 0; }
	for (uint32_t i = 0; i < kS3RegN; i++) out[i] = amdgpu::RREG32(dev, s3_reg_abs(i));
	return (dp_snapshot_now_ns() - t0) / 1000ull;
}
void s3_reg_diff() {
	uint32_t n = 0;
	for (uint32_t i = 0; i < kS3RegN; i++) if (gS3RegBoot[i] != gS3RegNow[i]) n++;
	N48LOG("s3resume: registers: %u of %u differ between the end of the boot ladder and the end of the resume ladder (absolute dword offset: boot > now)", n, kS3RegN);
	char line[240]; uint32_t used = 0, shown = 0, col = 0;
	for (uint32_t i = 0; i < kS3RegN && shown < 900u; i++) {
		if (gS3RegBoot[i] == gS3RegNow[i]) continue;
		used += (uint32_t)snprintf(line + used, sizeof line - used, " %04x:%08x>%08x", s3_reg_abs(i), gS3RegBoot[i], gS3RegNow[i]);
		shown++;
		if (++col == 8u) { N48LOG("s3resume: regdiff:%s", line); used = 0; col = 0; }
	}
	if (col) N48LOG("s3resume: regdiff:%s", line);
}
// Does the card hold what was saved? 256 bytes at `rel` of a BAR0-visible run, read through BAR0 and compared with the copy.
bool s3_sample_same(const amdgpu::DeviceContext &dev, const S3Run &r, uint64_t rel) {
	uint32_t saved[64];
	if (rel >= r.bytes) return true;
	uint64_t n = (r.bytes - rel < sizeof saved ? r.bytes - rel : sizeof saved) & ~3ull;
	uint8_t *d = reinterpret_cast<uint8_t *>(saved);
	s3_save_walk(r.at + rel, n, [&](uint8_t *p, uint64_t k) { memcpy(d, p, (size_t)k); d += k; });
	const uint64_t off = r.mc - dev.vramMcBase + rel;
	for (uint64_t i = 0; i < n / 4u; i++) if (amdgpu::RBAR0_32(dev, off + 4u * i) != saved[i]) return false;
	return true;
}
// the BAR0-visible runs whose samples (start and middle) both read as saved; *of = how many such runs there are
uint32_t s3_cpu_intact(const amdgpu::DeviceContext &dev, uint32_t *of, uint64_t *firstBadMc) {
	uint32_t ok = 0, n = 0;
	for (uint32_t i = 0; i < gS3RunN; i++) if (gS3Runs[i].cpu) {
		const S3Run &r = gS3Runs[i]; n++;
		if (s3_sample_same(dev, r, 0) && s3_sample_same(dev, r, (r.bytes / 2u) & ~0xfffull)) ok++;
		else if (firstBadMc && !*firstBadMc) *firstBadMc = r.mc;
	}
	if (of) *of = n;
	return ok;
}
uint64_t s3_cpu_write_all(const amdgpu::DeviceContext &dev) {
	uint64_t cpu = 0;
	for (uint32_t i = 0; i < gS3RunN; i++) if (gS3Runs[i].cpu) {
		uint64_t off = gS3Runs[i].mc - dev.vramMcBase;
		s3_save_walk(gS3Runs[i].at, gS3Runs[i].bytes, [&](uint8_t *p, uint64_t k) { amdgpu::bar0_memcpy_to_vram(dev, off, p, k); off += k; });
		cpu += gS3Runs[i].bytes;
	}
	return cpu;
}
// the session-owned visible memory again, after the ladder (callback of amdgpu::n1c_s3_owned_ranges)
struct S3Owned { const amdgpu::DeviceContext *dev; uint32_t n[2], differed[2], missing; uint64_t bytes; uint64_t firstBadMc; };
void s3_owned_rewrite(void *ctx, uint64_t mc, uint64_t bytes, uint32_t kind) {
	S3Owned &o = *static_cast<S3Owned *>(ctx);
	kind = kind ? 1u : 0u;
	for (uint32_t i = 0; i < gS3RunN; i++) {
		const S3Run &r = gS3Runs[i];
		if (!r.cpu || mc < r.mc || mc + bytes > r.mc + r.bytes) continue;
		const uint64_t rel = mc - r.mc;
		o.n[kind]++;
		if (!s3_sample_same(*o.dev, r, rel) || !s3_sample_same(*o.dev, r, rel + ((bytes / 2u) & ~0xfffull))) { o.differed[kind]++; if (!o.firstBadMc) o.firstBadMc = mc; }
		uint64_t off = mc - o.dev->vramMcBase;
		s3_save_walk(r.at + rel, bytes, [&](uint8_t *p, uint64_t k) { amdgpu::bar0_memcpy_to_vram(*o.dev, off, p, k); off += k; });
		o.bytes += bytes;
		return;
	}
	o.missing++;      // device-only (restored by SDMA in step 6) or not in the copy
}
}

// The other two drivers dropped their system-sleep veto and idle-sleep assertion in this boot on the strength of "Navi48,S3Resume".
// When this driver cannot keep that promise (arming failed, or it never got that far) it vetoes both system sleep and idle sleep itself.
void Navi48Bringup::s3VetoSleep(const char *why) {
	if (s3Vetoed && s3IdleHold) return;
	if (!s3Vetoed) {
		static IOPMPowerState st[2] = {
			{ 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
			{ 1, kIOPMPreventSystemSleep, kIOPMPowerOn, kIOPMPowerOn, 0, 0, 0, 0, 0, 0, 0, 0 },
		};
		PMinit();
		if (pciDevice) pciDevice->joinPMtree(this);
		if (registerPowerDriver(this, st, 2) == kIOReturnSuccess) { changePowerStateTo(1); s3Vetoed = true; }
	}
	if (!s3IdleHold) {
		if (IOPMrootDomain *root = getPMRootDomain())
			s3IdleHold = root->createPMAssertion(kIOPMDriverAssertionPreventSystemIdleSleepBit,
			                                     kIOPMDriverAssertionLevelOn, this,
			                                     "Navi48Bringup: S3 resume vetoed; prevent idle sleep");
	}
	setProperty("Navi48,S3ResumeState", why);
	N48LOG("s3resume: %s: %s (idle sleep assertion %s)", why,
	       s3Vetoed ? "this driver now vetoes the system sleep itself" : "the sleep veto could NOT be registered",
	       s3IdleHold ? "held" : "NOT created");
}
void Navi48Bringup::s3WatchFire(thread_call_param_t p0, thread_call_param_t) {
	auto *self = static_cast<Navi48Bringup *>(p0);
	if (self && gS3Resume && !self->s3SleepNotifier) self->s3VetoSleep("not armed 5 minutes after start (the native activation did not get that far)");
}
void Navi48Bringup::s3Teardown() {
	amdgpu::smu_boot_dpm_set_s3_defer(false);
	if (s3WatchCall) { thread_call_cancel_wait(s3WatchCall); thread_call_free(s3WatchCall); s3WatchCall = nullptr; }
	if (s3SleepNotifier) { s3SleepNotifier->remove(); s3SleepNotifier = nullptr; }
	if (s3PciNotifier) { s3PciNotifier->remove(); s3PciNotifier = nullptr; }
	if (s3ResumeCall) { thread_call_cancel_wait(s3ResumeCall); thread_call_free(s3ResumeCall); s3ResumeCall = nullptr; }
	if (s3IdleHold) {
		if (IOPMrootDomain *root = getPMRootDomain()) root->releasePMAssertion(s3IdleHold);
		s3IdleHold = 0;
	}
	if (s3Vetoed) { PMstop(); s3Vetoed = false; }
}

// Armed through the 4K DP DSC branch (NVRAM navi48-s3dp4k=1): only then the GPU resume waits out a dark wake and the boot-DPM cache is
// invalidated in s3Save (amd/n48_s3_arm_pure.h schedule_on_power_on). Set once, at arming.
static bool gS3DarkDefer, gS3Second4K;
void Navi48Bringup::s3ResumeArm() {
	if (!gS3Resume || s3SleepNotifier) return;
	if (n48_roleswap_active()) { s3VetoSleep("NOT armed: role swap boot (the resume would relight the firmware's layout)"); return; }
	const bool dp4k = n48dcn::dp4kActive(), dp4kProm = n48dcn::dp4kPromoted();
	gS3Second4K = n48dcn::dp2EngineTarget();
	if (gS3Second4K) {
		const auto kind=amdgpu::card().kind;
		if (!n48s3arm::second_layout(kind == amdgpu::CardKind::Navi48 || kind == amdgpu::CardKind::Navi44,
		        n48dcn::dpMainForeign(), amdgpu::main_aux_real(), n48dcn::dp2Connector(),
		        n48dcn::s3SecondReady(), dp4k || dp4kProm, nb_nvram_u32("navi48-nos34k2") == 1u)) {
			s3VetoSleep("NOT armed: second 4K requires distinct mapped DP links, both live and a valid clock hold");
			return;
		}
		gS3DarkDefer = true;
	}
	if (dp4k || dp4kProm) {
		const uint32_t nvDp4k = nb_nvram_u32("navi48-s3dp4k");
		const bool dp4kReady = dp4k && nvDp4k == 1u && !amdgpu::gPortsIrregular &&
		                       n48dcn::dp4kS3Ready() && n48_bootcap_keep_vbios();
		if (const n48s3arm::Arm arm = n48s3arm::decide_dp4k(dp4k, dp4kProm, nvDp4k, dp4kReady); arm != n48s3arm::Arm::Yes) {
			s3VetoSleep(n48s3arm::why(arm));
			return;
		}
		N48LOG("s3resume: generic 4K DP DSC mode (navi48-dp4k): armed via NVRAM navi48-s3dp4k=1");
		gS3DarkDefer = true;
	} else {
		// The resume lights the reference monitor's mode only (amd/n48_s3_arm_pure.h). On any other main display: no resume, the sleep is vetoed.
		// A foreign DisplayPort main display in its own boot mode, opt-in (NVRAM navi48-s3foreign=1) and only when its rate engine runs.
		const bool foreign = n48dcn::dpMainForeign();
		// Ready = the display side can do it (mainS3Ready) AND the VBIOS window is kept: with one monitor this driver's DAL firmware never
		// started in this boot, so nobody kept the copy its start after the wake needs (the firmware's own window is gone after S3).
		const bool mixed = n48dcn::s3MixedReady();
		const bool dpPair = !gS3Second4K && !amdgpu::gPortsIrregular && n48dcn::dp2LinkLive() &&
			n48dcn::dp2PlaneActive() && !n48dcn::disp2Held() &&
			n48s3arm::dp_pair(amdgpu::main_aux_real(),n48dcn::dp2Connector());
		const bool foreignOn = foreign && (gS3Second4K || mixed || dpPair || nb_nvram_u32("navi48-s3foreign") == 1u);
		const bool foreignReady = foreignOn && n48dcn::mainS3Ready() && n48_bootcap_keep_vbios();
		if (const n48s3arm::Arm arm = n48s3arm::decide(foreign, foreignOn ? 1u : 0u, foreignReady); arm != n48s3arm::Arm::Yes) { s3VetoSleep(n48s3arm::why(arm)); return; }
		if (mixed || dpPair) gS3DarkDefer=true;
		if (gS3Second4K) {
			char desc[96];
			snprintf(desc,sizeof desc,"AUX%u main, AUX%u 4K, translated resume",amdgpu::main_aux_real(),n48dcn::dp2Connector());
			setProperty("Navi48,S3Second4K",desc);
		}
		else if (foreign) N48LOG("s3resume: foreign main display: the resume lights it in its own boot mode (NVRAM navi48-s3foreign=1, 0.1.152)");
	}
	auto &ctx = gBringup;
	if (!pciDevice || !ctx.dev || !ctx.gmc.inited || !ctx.sdma.instance_present[0]) { s3VetoSleep("NOT armed: the ladder did not reach SDMA"); return; }
	gS3RebarArm = readRebarCensus(pciDevice);
	gS3BarArm[0] = pciDevice->configRead32(kIOPCIConfigBaseAddress0); gS3BarArm[1] = pciDevice->configRead32(kIOPCIConfigBaseAddress1);
	gS3BarArm[2] = pciDevice->configRead32(kIOPCIConfigBaseAddress2); gS3BarArm[3] = pciDevice->configRead32(kIOPCIConfigBaseAddress3);
	if (amdgpu::sysmem_alloc(gS3Bounce, kS3BounceBytes, 4096) != KERN_SUCCESS || !gS3Bounce.valid() ||
	    amdgpu::gmc_bind_existing(*ctx.dev, ctx.gmc, gS3Bounce.bus, kS3BounceBytes, &gS3BounceMc) != KERN_SUCCESS || !gS3BounceMc) {
		s3VetoSleep("NOT armed: no GART-bound copy window");
		return;
	}
	gS3Runs = static_cast<S3Run *>(IOMalloc(kS3MaxRuns * sizeof(S3Run)));
	s3ResumeCall = thread_call_allocate(s3ResumeFire, this);
	if (!gS3Runs || !s3ResumeCall) { s3VetoSleep("NOT armed: no memory / thread call"); return; }
	s3SleepNotifier = registerPrioritySleepWakeInterest(s3SleepNotice, this, nullptr);
	if (!s3SleepNotifier) { s3VetoSleep("NOT armed: no sleep notifier"); return; }
	s3PciNotifier = pciDevice->registerInterest(gIOGeneralInterest, s3SleepNotice, this, nullptr);
	{   // The host copy reserved now (used video memory + 25 %, pageable: no RAM is taken before it is written); if this fails, veto now
		uint64_t used = ctx.dev->vramBase + 0x900000ull + ctx.gmc.vram_alloc.bytes_used() + ctx.gmc.vram_alloc_hi.bytes_used();
		used += used / 4u;
		if (!s3_save_reserve(used)) { s3VetoSleep("NOT armed: no host memory for the sleep copy"); return; }
		N48LOG("s3resume: host copy reserved: %u pieces of 32 MiB (%llu MiB used in video memory now)", gS3SavePieces, (unsigned long long)((used * 4u / 5u) >> 20));
	}
	if (gS3DarkDefer) amdgpu::smu_boot_dpm_set_s3_defer(true);   // after the last veto: a refused arm leaves the boot-DPM notice as it was
	s3Phase = 0;
	setProperty("Navi48,S3ResumeState", "armed: a system sleep is allowed in this boot; the driver saves video memory and brings the card back itself");
	N48LOG("s3resume: ARMED: copy window %llu MiB at GART %#llx; ReBAR at boot: %s, %u entries (BAR0 control %#x); BAR0 %#x:%08x BAR2 %#x:%08x",
	       (unsigned long long)(kS3BounceBytes >> 20), (unsigned long long)gS3BounceMc, gS3RebarArm.found ? "found" : "absent", gS3RebarArm.n,
	       gS3RebarArm.n ? gS3RebarArm.e[0].ctrlReg : 0u, gS3BarArm[1], gS3BarArm[0], gS3BarArm[3], gS3BarArm[2]);
}

IOReturn Navi48Bringup::s3SleepNotice(void *target, void *, UInt32 message, IOService *, void *argument, vm_size_t argSize) {
	auto *self = static_cast<Navi48Bringup *>(target);
	if (!self || !gS3Resume) return kIOReturnSuccess;
	switch (message) {
	case kIOMessageSystemCapabilityChange:
		if (argument && argSize >= sizeof(IOPMSystemCapabilityChangeParameters)) {
			auto *p = static_cast<IOPMSystemCapabilityChangeParameters *>(argument);
			p->maxWaitForReply = 0;
			const uint32_t to = p->toCapabilities;
			__atomic_store_n(&self->s3CapsNow, to, __ATOMIC_RELEASE);
			__atomic_store_n(&self->s3CapsSeen, 1u, __ATOMIC_RELEASE);
			if (self->s3Phase == 1u && self->s3ResumeCall &&
			    n48s3arm::should_schedule_on_cap_change(__atomic_load_n(&self->s3PoweredOn, __ATOMIC_ACQUIRE) != 0u,
			                                            __atomic_load_n(&self->s3ResumeQueued, __ATOMIC_ACQUIRE) != 0u,
			                                            to, kIOPMSystemCapabilityGraphics)) {
				uint32_t expected = 0u;
				if (__atomic_compare_exchange_n(&self->s3ResumeQueued, &expected, 1u, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
					uint64_t deadline = 0; clock_interval_to_deadline(1000, kMillisecondScale, &deadline);
					thread_call_enter_delayed(self->s3ResumeCall, deadline);
					N48LOG("s3resume: graphics capability restored after dark wake (caps 0x%x -> 0x%x): scheduling resume in 1 s",
					       p->fromCapabilities, to);
				}
			}
		}
		break;
	case kIOMessageSystemWillSleep:
		self->liveHold(true);      // 0.1.199: no change of the settings while the card is saved and off
		__atomic_store_n(&self->s3PoweredOn, 0u, __ATOMIC_RELEASE);
		__atomic_store_n(&self->s3ResumeQueued, 0u, __ATOMIC_RELEASE);
		if (self->s3Phase == 1u && self->s3ResumeCall) {      // a dark wake and a new sleep before the resume ran: the saved copy is still the one
			thread_call_cancel(self->s3ResumeCall);
			amdgpu::smu_boot_dpm_s3_sleep_invalidate(kIOMessageSystemWillSleep);
			N48LOG("s3resume: a new sleep before the resume ran: the resume waits for the next wake (the saved memory still holds)");
			break;
		}
		if (self->s3Phase == 2u) {      // the resume is running: let it finish (it has its own bounds), then save again
			for (unsigned k = 0; k < 600u && self->s3Phase == 2u; k++) IOSleep(50);
			N48LOG("s3resume: a new sleep during the resume: waited for it (phase now %u)", self->s3Phase);
		}
		if (self->s3Phase == 0u || self->s3Phase == 3u) {
			n48_s3_mark(true);      // 0.1.80
			const bool ok = self->s3Save();
			if (!ok) {
				n48dcn::scanS3Hold(false);
				(void)amdgpu::n1c_s3_redirect(false);
				(void)amdgpu::n1c_s3_hold(false, 0u);
				if (n48dcn::dpMainForeign() && !n48dcn::dp4kActive()) n48dcn::mainS3Hold(false, false, 0u, 0u);
			}
			self->s3Phase = ok ? 1u : 9u;
			self->setProperty("Navi48,S3ResumeState", ok ? "asleep: video memory saved, registers fenced" : "asleep: the save FAILED (see the log)");
		} else {
			amdgpu::smu_boot_dpm_s3_sleep_invalidate(kIOMessageSystemWillSleep);
		}
		break;
	case kIOMessageSystemWillNotSleep: {
		const n48s3arm::NotSleep ns = n48s3arm::will_not_sleep(self->s3Phase, __atomic_load_n(&self->s3PoweredOn, __ATOMIC_ACQUIRE) != 0u);
		if (ns == n48s3arm::NotSleep::Resume) {   // the card went through S3 and is still fenced: never open the fence on it, resume it
			uint32_t expected = 0u;
			if (self->s3ResumeCall && __atomic_compare_exchange_n(&self->s3ResumeQueued, &expected, 1u, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
				uint64_t deadline = 0; clock_interval_to_deadline(1000, kMillisecondScale, &deadline);
				thread_call_enter_delayed(self->s3ResumeCall, deadline);
			}
			N48LOG("s3resume: a re-sleep after the wake was called off before the card was resumed: the resume runs now (in 1 s), the fence stays shut until then");
			break;
		}
		__atomic_store_n(&self->s3PoweredOn, 0u, __ATOMIC_RELEASE);
		__atomic_store_n(&self->s3ResumeQueued, 0u, __ATOMIC_RELEASE);
		if (ns == n48s3arm::NotSleep::Reopen) {      // a sleep called off after the save: nothing was lost, open the fence again
			amdgpu::gN48NoHwAccess = 0u;
			if (self->intSource) self->intSource->enable();
			if (gBringup.dev) amdgpu::idle_poke_start(*gBringup.dev, gBringup.mes);
			n48dcn::dp2HotplugPause(false);
			n48dcn::scanS3Hold(false);
			n48dcn::dpWantS3Hold(false);      // macOS still wants its rate: the reconciler starts the next round itself
			if (n48dcn::dpMainForeign() && !n48dcn::dp4kActive()) n48dcn::mainS3Hold(false, false, 0u, 0u);
			n48dcn::vcnDisplayYield(false);   // 0.1.68
			(void)amdgpu::n1c_s3_redirect(false);
			(void)amdgpu::n1c_s3_hold(false, 0u);
			self->s3Phase = 3u;
			n48_s3_mark(false);      // 0.1.80
			N48LOG("s3resume: the sleep was called off: fence opened, interrupts and the idle poke back");
		}
		if (self->s3Phase == 0u || self->s3Phase == 3u) self->liveHold(false);
		break;
	}
	case kIOMessageSystemHasPoweredOn:
		if (self->s3Phase == 1u && self->s3ResumeCall) {
			__atomic_store_n(&self->s3PoweredOn, 1u, __ATOMIC_RELEASE);
			const bool capsSeen = __atomic_load_n(&self->s3CapsSeen, __ATOMIC_ACQUIRE) != 0u;
			const uint32_t capsNow = __atomic_load_n(&self->s3CapsNow, __ATOMIC_ACQUIRE);
			if (n48s3arm::schedule_on_power_on(gS3DarkDefer, capsSeen, capsNow, kIOPMSystemCapabilityCPU, kIOPMSystemCapabilityGraphics)) {
				uint32_t expected = 0u;
				if (__atomic_compare_exchange_n(&self->s3ResumeQueued, &expected, 1u, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
					uint64_t deadline = 0; clock_interval_to_deadline(1000, kMillisecondScale, &deadline);
					thread_call_enter_delayed(self->s3ResumeCall, deadline);
					N48LOG("s3resume: system powered on (caps 0x%x, seen %u): the resume starts in 1 s", capsNow, (unsigned)capsSeen);
				}
			} else {
				N48LOG("s3resume: dark wake (caps 0x%x, no graphics): deferring GPU resume until graphics capability is requested", capsNow);
			}
		}
		break;
	case kIOMessageDeviceHasPoweredOn:
		N48LOG("s3resume: the card's PCI device reports power on (phase %u)", self->s3Phase);
		break;
	default: break;
	}
	return kIOReturnSuccess;
}

void Navi48Bringup::s3ResumeFire(thread_call_param_t p0, thread_call_param_t) {
	auto *self = static_cast<Navi48Bringup *>(p0);
	if (!self) return;
	UInt32 expected = 1u;
	if (!__atomic_compare_exchange_n(&self->s3Phase, &expected, 2u, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
		__atomic_store_n(&self->s3ResumeQueued, 0u, __ATOMIC_RELEASE);
		return;
	}
	__atomic_store_n(&self->s3ResumeQueued, 0u, __ATOMIC_RELEASE);
	self->s3Resume();
}

bool Navi48Bringup::s3Save() {
	const uint64_t t0 = dp_snapshot_now_ns();
	auto &ctx = gBringup;
	if (!ctx.dev || !gS3Bounce.valid() || !gS3Runs || !gScanoutLock) { amdgpu::smu_boot_dpm_s3_sleep_invalidate(kIOMessageSystemWillSleep); N48LOG("s3resume: save: not armed"); return false; }
	if (ctx.dev != &dev) { amdgpu::smu_boot_dpm_s3_sleep_invalidate(kIOMessageSystemWillSleep); N48LOG("s3resume: the bring-up context is not this driver's device"); return false; }
	// The rate reconciler stands still. 0.1.32: NO return to 60 Hz here any more: at the sleep notice the monitor already sleeps and
	// does not answer AUX (0.1.31, first try: DPCD 0x102 write failed, return rc 3 after 508 ms, the engines left "not actionable").
	n48dcn::dpWantS3Hold(true);
	if (n48dcn::dpMainForeign() && !n48dcn::dp4kActive()) n48dcn::mainS3Hold(true, false, 0u, 0u);      // No rate change of the foreign main display until the resume ends
	if (gS3Second4K || n48dcn::s3MixedReady()) n48dcn::dp2HotplugPause(true);
	gS3Return60Rc = 0xffffu;      // not tried
	// The video engine goes down FIRST. With a video playing the return to 60 Hz below was refused ("DP160 refused: VCN powered",
	// rc 2) and the link stayed at 160 Hz through the sleep; the resume then stopped at the DAL firmware load (black screen, manual run
	// 28 Nov 10:43). The engine's own yield ends its bracket through the ordinary power-down even with sessions open; released at the end
	// of the resume (or when the sleep is called off), so a video can start the engine again.
	{
		n48dcn::vcnDisplayYield(true);
		unsigned waited = 0u;
		while (n48vcnrt::powerReserved() && waited < 3000u) { IOSleep(10); waited += 10u; }
		N48LOG("s3resume: save: video engine %s after %u ms (display yield requested)", n48vcnrt::powerReserved() ? "STILL POWERED" : "down", waited);
	}
	// The REAL return to 60 Hz, now with the monitor woken first (dpS3Return60 -> coldSinkWake). It runs BEFORE the door closes: the
	// desktop's hand-back needs WindowServer answering. After it software and hardware agree on what the resume lights: one 60 Hz pipe.
	{
		static char rnote[320];
		gS3Return60Rc = n48dcn::dpS3Return60(rnote, sizeof rnote);
		setProperty("Navi48,S3ResumeReturn60", rnote);
		N48LOG("s3resume: save: return to 60 Hz before the sleep: rc %u (%s)", gS3Return60Rc, rnote);
		if (gS3Return60Rc == 0u) n48dcn::s3DcnSnapshot(0u);      // The display registers of a working 60 Hz desktop
		if (gS3Return60Rc == 0u) n48dcn::s3RoundCapture();      // 0.1.52
	}
	n48dcn::scanS3Hold(true);      // No watchdog poll from here to the end of the resume
	// The session door closes before anything is copied: no Submit, allocation or present runs from here to the end of the resume.
	(void)amdgpu::n1c_s3_hold(true, 3000u);
	(void)amdgpu::n1c_s3_wait_idle(1000u);      // What is already queued finishes first
	amdgpu::smu_boot_dpm_s3_sleep_invalidate(kIOMessageSystemWillSleep);   // Now that dpS3Return60 and session close completed, invalidate the pre-sleep SMU boot DPM snapshot
	(void)amdgpu::n1c_s3_redirect(true);        // From here no application writes into its mapped video memory until it is back
	amdgpu::n1c_s3_probe_all("before the sleep");
	if (intSource) intSource->disable();      // first: an end-of-pipe kick must not reach the idle poke's thread calls while they are freed
	amdgpu::idle_poke_stop_restartable();
	n48dcn::dp2HotplugPause(true);
	// the ranges: the console (below the driver's base), the GART page table / PDB0 / SMU table block, both allocators' used ranges
	uint32_t n = 0;
	if (dev.vramBase) gS3Runs[n++] = S3Run{ dev.vramMcBase, dev.vramBase, 0, true };
	gS3Runs[n++] = S3Run{ dev.vramMcBase + dev.vramBase + 0x700000ull, 0x900000ull, 0, true };
	n = s3_used_ranges(ctx.gmc.vram_alloc, gS3Runs, kS3MaxRuns, n);
	n = s3_used_ranges(ctx.gmc.vram_alloc_hi, gS3Runs, kS3MaxRuns, n);
	uint64_t total = 0, cpuBytes = 0;
	for (uint32_t i = 0; i < n; i++) {
		S3Run &r = gS3Runs[i];
		r.at = total; total += r.bytes;
		const uint64_t off = r.mc - dev.vramMcBase;
		r.cpu = r.mc >= dev.vramMcBase && off + r.bytes <= dev.bar0Size;
		if (r.cpu) cpuBytes += r.bytes;
	}
	gS3RunN = n;
	gS3Saved = false;
	if (!s3_save_reserve(total)) { N48LOG("s3resume: save: no host memory for %llu MiB in %u ranges (%u pieces of 32 MiB held)", (unsigned long long)(total >> 20), n, gS3SavePieces); return false; }
	bool locked = false;
	for (unsigned k = 0; k < 40000u; k++) { if (IOLockTryLock(gScanoutLock)) { locked = true; break; } IODelay(50); }
	if (!locked) { N48LOG("s3resume: save: the copy engine lock is busy"); return false; }
	bool ok = true; uint32_t chunks = 0;
	auto &inst = ctx.sdma.instance[0];
	for (uint32_t i = 0; ok && i < n; i++) {
		const S3Run &r = gS3Runs[i];
		for (uint64_t done = 0; ok && done < r.bytes; done += kS3ChunkBytes) {
			const uint32_t len = (uint32_t)((r.bytes - done) < kS3ChunkBytes ? (r.bytes - done) : kS3ChunkBytes);
			uint64_t src = r.mc + done, dst = gS3BounceMc, us = 0; uint32_t bytes = len, last = 0;
			const uint32_t st = scanout_sdma_copies(dev, inst, &src, &dst, &bytes, 1u, ++gS3Fence, 500u, &us, &last);
			if (st != kScanStOk) { N48LOG("s3resume: save: copy of MC %#llx (%u bytes) failed: status %u, fence %#x", (unsigned long long)src, len, st, last); ok = false; break; }
			const uint8_t *b = static_cast<const uint8_t *>(gS3Bounce.cpu);
			s3_save_walk(r.at + done, len, [&](uint8_t *p, uint64_t k) { memcpy(p, b, (size_t)k); b += k; });
			chunks++;
		}
	}
	IOLockUnlock(gScanoutLock);
	if (!ok) return false;
	gS3Saved = true;
	amdgpu::gN48NoHwAccess = 1u;
	N48LOG("s3resume: SAVED %u ranges, %llu MiB (%llu MiB inside BAR0) in %u copies, %llu ms; interrupts off, registers fenced",
	       n, (unsigned long long)(total >> 20), (unsigned long long)(cpuBytes >> 20), chunks, (unsigned long long)s3_ms(t0));
	return true;
}

// the PSP bootloader chain up to a live secure OS, as stagePSP runs it (the BAR0 plan and mappings of this boot are kept)
bool Navi48Bringup::s3RunPspChain() {
	HwBridge hw(this);
	n48::PspLoader psp(hw);
	const amdgpu::FwBlob *sosBlob = amdgpu::fw_get(amdgpu::FwId::PSP_SOS);
	if (!sosBlob || !sosBlob->data || !sosBlob->size || !psp.parseContainer(sosBlob->data, sosBlob->size) || !psp.setFwPriOffset(vramBase) || !psp.preflight()) {
		N48LOG("s3resume: PSP chain: container / preflight refused"); return false;
	}
	bool ok = false;
	{ n48psp::Guard pspOwner;
	  if (!pspOwner.held) { N48LOG("s3resume: PSP chain: the PSP owner is not available"); return false; }
	  ok = psp.runChain();
	  if (!ok) n48psp::poison();
	}
	N48LOG("s3resume: PSP chain %s at step %s, bootloader status %#x", ok ? "DONE: secure OS alive" : "FAILED", psp.lastStep(), psp.lastBootloaderStatus());
	return ok;
}

void Navi48Bringup::s3Resume() {
	const uint64_t t0 = dp_snapshot_now_ns();
	s3Phase = 2u;
	auto &ctx = gBringup;
	const uintptr_t thread = reinterpret_cast<uintptr_t>(current_thread());
	char why[160] = "";
	bool copyLock = false;      // review 0.1.29: the copy engine's other users stay out from the fence opening to the last restore copy
	auto stopAt = [&](const char *step) {
		if (copyLock) { IOLockUnlock(gScanoutLock); copyLock = false; }
		snprintf(why, sizeof why, "resume STOPPED at %s after %llu ms", step, (unsigned long long)s3_ms(t0));
		N48LOG("s3resume: %s", why); setProperty("Navi48,S3ResumeState", why); s3Phase = 9u;
		if (pciDevice) pciDevice->setProperty("Navi48,ProvisionedThisBoot", true);      // a later reload must still refuse to run the ladder on this card
		amdgpu::smu_resume_done();
		n48dcn::scanS3Hold(false);
		(void)amdgpu::n1c_s3_redirect(false);      // Never leave a task waiting in a page fault
		(void)amdgpu::n1c_s3_hold(false, 0u);      // The sessions meet a card that is not back; their own stall handling takes over
		if (n48dcn::dpMainForeign() && !n48dcn::dp4kActive()) n48dcn::mainS3Hold(false, false, 0u, 0u);   // 0.1.152
	};
	if (!ctx.dev || !pciDevice || !gS3Saved) { stopAt("start (no device or no saved memory)"); return; }
	if (ctx.dev != &dev) { stopAt("start (the bring-up context is not this driver's device)"); return; }
	// 1. the Resizable BAR sizes (S3 resets them to the smallest; macOS does not put them back)
	{
		const n48rebar::Census now = readRebarCensus(pciDevice);
		uint32_t differ = 0;
		if (gS3RebarArm.found && now.found && now.n == gS3RebarArm.n && now.capOff == gS3RebarArm.capOff)
			for (uint32_t i = 0; i < now.n; i++) if (now.e[i].ctrlReg != gS3RebarArm.e[i].ctrlReg) differ |= 1u << i;
		if (differ) {
			const UInt16 cmd = pciDevice->configRead16(kIOPCIConfigCommand);
			pciDevice->configWrite16(kIOPCIConfigCommand, static_cast<UInt16>(cmd & ~kIOPCICommandMemorySpace));
			for (uint32_t i = 0; i < now.n; i++) if (differ & (1u << i)) pciDevice->extendedConfigWrite32(now.capOff + 8u + 8u * i, gS3RebarArm.e[i].ctrlReg);
			pciDevice->configWrite32(kIOPCIConfigBaseAddress0, gS3BarArm[0]); pciDevice->configWrite32(kIOPCIConfigBaseAddress1, gS3BarArm[1]);
			pciDevice->configWrite32(kIOPCIConfigBaseAddress2, gS3BarArm[2]); pciDevice->configWrite32(kIOPCIConfigBaseAddress3, gS3BarArm[3]);
			pciDevice->configWrite16(kIOPCIConfigCommand, cmd);
		}
		N48LOG("s3resume: ReBAR: %s (BAR0 control %#x -> %#x, boot %#x)", differ ? "restored" : "as at boot", now.n ? now.e[0].ctrlReg : 0u,
		       readRebarCensus(pciDevice).n ? readRebarCensus(pciDevice).e[0].ctrlReg : 0u, gS3RebarArm.n ? gS3RebarArm.e[0].ctrlReg : 0u);
	}
	// 2. the fence open (the copy engine lock taken first: nobody else submits copies while the ladder resets the SDMA ring); the card answers?
	for (unsigned k = 0; gScanoutLock && k < 40000u; k++) { if (IOLockTryLock(gScanoutLock)) { copyLock = true; break; } IODelay(50); }
	if (!copyLock) { stopAt("the copy engine lock (before the fence opens)"); return; }
	amdgpu::gN48NoHwAccess = 0u;
	uint32_t memsize = 0;
	for (unsigned k = 0; k < 200u; k++) { memsize = rmmio ? rmmio[0x378cu / 4u] : 0xffffffffu; if (memsize != 0xffffffffu && memsize != 0u) break; IOSleep(10); }
	N48LOG("s3resume: card answers: RCC_CONFIG_MEMSIZE %u MiB, PSP sign of life %#x", memsize, rmmio ? rmmio[0x58244u / 4u] : 0u);
	if (memsize == 0xffffffffu || memsize == 0u) { stopAt("the card's registers (no answer)"); return; }
	// 3. the BAR0-visible ranges back, by the CPU. 0.1.34: with a look before and after: did the card keep its memory over the sleep, and
	//    does the write hold?
	{
		uint32_t of = 0; uint64_t bad = 0;
		const uint32_t before = s3_cpu_intact(dev, &of, &bad);
		const uint64_t cpu = s3_cpu_write_all(dev);
		amdgpu::amdgpu_hdp_flush(dev);
		uint64_t bad2 = 0;
		const uint32_t after = s3_cpu_intact(dev, nullptr, &bad2);
		N48LOG("s3resume: %llu MiB written back through BAR0 after %llu ms; visible ranges reading as saved: %u of %u BEFORE the write (first other %#llx), %u of %u after it (first other %#llx)",
		       (unsigned long long)(cpu >> 20), (unsigned long long)s3_ms(t0), before, of, (unsigned long long)bad, after, of, (unsigned long long)bad2);
	}
	// 4. the one-shot latches of the start back to their boot values; the kernel rings emptied
	pciDevice->removeProperty("Navi48,ProvisionedThisBoot");
	removeProperty("Navi48,LadderSkipped");
	ctx.adoptProvisioned = false; ctx.doorbellPathReady = false; ctx.gfxhubReady = false; ctx.kgqMapped = false; ctx.kcqMapped = false;
	ctx.cp.kgq_mapped = false; ctx.cp.gfx_mqd_inited = false; ctx.rlc.csb_populated = false;
	auto zero = [](amdgpu::SysMem &m) { if (m.valid()) bzero(m.cpu, (size_t)m.size); };
	zero(ctx.cp.ring_sys); zero(ctx.cp.wb_sys); ctx.cp.wptr = 0;
	zero(ctx.kcq.ring_sys); zero(ctx.kcq.wb_sys); ctx.kcq.wptr = 0;
	for (auto &p : ctx.mes.pipe) { zero(p.ring_mem); zero(p.wb_mem); zero(p.mqd_mem); zero(p.eop_mem); p.enabled = false; }      // MQD / EOP as at the first start; no scheduler call before stage 13
	ctx.gmc.gfxhub.gart_enabled = false;      // No TLB flush on the graphics hub before the SMU powered it (as at the first start)
	for (uint32_t i = 0; i < amdgpu::kSDMAInstanceCount; i++) if (ctx.sdma.instance_present[i]) {      // No stale write-pointer shadow for the page-queue poll
		amdgpu::sdma_wb_write32(dev, ctx.sdma.instance[i], amdgpu::kSDMAWBWptrOffset, 0u);
		amdgpu::sdma_wb_write32(dev, ctx.sdma.instance[i], amdgpu::kSDMAWBWptrOffset + 4u, 0u);
	}
	amdgpu::sysmem_wmb();
	amdgpu::n1c_s3_pre_ladder();      // The native retired-seqno slot (zeroed just above) and the session queues the old scheduler knew
	amdgpu::mes_timeout_reset();
	amdgpu::psp_release(ctx.psp);
	bzero(ctx.psp.tmr_fw_addr_by_type, sizeof(ctx.psp.tmr_fw_addr_by_type));
	gSdmaDccDefaultDone = false;
	dev.smuOnline = false; dev.psoCAlive = false;
	amdgpu::smu_resume_rearm();
	if (!clockCaptureGate.rearmForResume(thread)) { stopAt("the SMU capture gate (closing or unsafe)"); return; }
	// 5. the PSP bootloader chain, then the ladder
	if (!s3RunPspChain()) { stopAt("the PSP bootloader chain"); return; }
	dev.psoCAlive = true;
	{      // Did the bootloader chain (memory start) keep the visible memory? If not, it is written again before the ladder.
		uint32_t of = 0; uint64_t bad = 0;
		const uint32_t ok = s3_cpu_intact(dev, &of, &bad);
		if (ok != of) { (void)s3_cpu_write_all(dev); amdgpu::amdgpu_hdp_flush(dev); }
		uint64_t bad2 = 0;
		const uint32_t again = ok != of ? s3_cpu_intact(dev, nullptr, &bad2) : ok;
		N48LOG("s3resume: after the PSP chain: visible ranges reading as saved %u of %u (first other %#llx)%s; after %llu ms", ok, of, (unsigned long long)bad,
		       ok != of ? (again == of ? "; written again, now all" : "; written again, STILL not all") : "", (unsigned long long)s3_ms(t0));
	}
	// gmc_mc_init (stage 3) puts the GART bump offset back to its start: every later bind would land on the first binds of this boot
	// (the kernel rings). The offset of this boot is kept; a ladder that bound anything itself is reported.
	const uint64_t gartBump = ctx.gmc.gart_bump_offset;
	runStages(targetStage);
	{
		const uint64_t now = ctx.gmc.gart_bump_offset;
		N48LOG("s3resume: GART bump offset %#llx before the ladder, %#llx after it (start %#llx)%s", (unsigned long long)gartBump, (unsigned long long)now, (unsigned long long)ctx.gmc.gart_bump_start,
		       now < gartBump ? ": the ladder put it BACK (restored now)" : now > gartBump ? ": the ladder bound more" : "; unchanged");
		if (now < gartBump) ctx.gmc.gart_bump_offset = gartBump;
	}
	(void)clockCaptureGate.publish(thread);
	amdgpu::smu_resume_done();
	N48LOG("s3resume: ladder reached stage %u (%s) of %u after %llu ms (last result %#x)", (unsigned)ctx.reached, amdgpu::stage_name(ctx.reached), targetStage, (unsigned long long)s3_ms(t0), (unsigned)ctx.lastResult);
	if ((uint32_t)ctx.reached < targetStage || !ctx.sdma.instance_present[0]) {
		// One test, two answers. The display core needs only the PSP (DAL firmware) and the registers: with the firmware loaded
		// (stage 8) the main display is still lit from the saved console, so the display half of the resume is seen even when the engine
		// half stopped. Interrupts stay off; the state stays "STOPPED at the ladder".
		static char dnote[520]; dnote[0] = 0;
		if (copyLock) { IOLockUnlock(gScanoutLock); copyLock = false; }
		if ((uint32_t)ctx.reached >= static_cast<uint32_t>(amdgpu::BringupStage::PSPFwLoad)) {
			gDmubPspRan = 0u; gDmubBootRan = 0u;
			(void)n48dcn::bind(this);
			(void)n48dcn::dmubS3Takeover();
			Navi48DmubPspReport d2r {}; Navi48DmubBootReport d3r {};
			const bool l2 = navi48_dmub_psp_load(1u, NAVI48_DMUB_PSP_LOAD_MAGIC, &d2r) && d2r.rc == 0u;
			const bool l3 = l2 && navi48_dmub_boot(1u, NAVI48_DMUB_BOOT_MAGIC, &d3r) && d3r.rc == 0u;
			uint32_t crc = 999u;
			if (l3) crc = n48dcn::dp4kActive() ? n48dcn::dp4kS3ColdLight(dnote, sizeof dnote) : n48dcn::coldLightRun(6u, dnote, sizeof dnote);
			N48LOG("s3resume: display without the engine: DAL firmware load %u (rc %u stage %u), start %u (rc %u), cold light rc %u", l2 ? 1u : 0u, d2r.rc, d2r.stage, l3 ? 1u : 0u, d3r.rc, crc);
			setProperty("Navi48,S3ResumeDisplay", dnote);
		}
		stopAt("the ladder");
		return;
	}
	{      // What did the ladder leave of the visible memory, and the session-owned part of it written again (page tables, buffers)
		uint32_t of = 0; uint64_t bad = 0;
		const uint32_t ok = s3_cpu_intact(dev, &of, &bad);
		S3Owned o {}; o.dev = &dev;
		amdgpu::n1c_s3_owned_ranges(s3_owned_rewrite, &o);
		amdgpu::amdgpu_hdp_flush(dev);
		N48LOG("s3resume: after the ladder: visible ranges reading as saved %u of %u (first other %#llx); session memory written again: %u page-table blocks (%u had changed), %u buffers (%u had changed), %llu MiB, first changed %#llx; %u not in the visible copy",
		       ok, of, (unsigned long long)bad, o.n[0], o.differed[0], o.n[1], o.differed[1], (unsigned long long)(o.bytes >> 20), (unsigned long long)o.firstBadMc, o.missing);
	}
	{      // For this resume the command processor is NOT halted by a translation error (Linux's default, gfx_v12_0_gfxhub_enable ->
		// set_fault_enable_default; this driver leaves the halt on at boot). 0.1.33..35: WindowServer's first Submit after the wake read
		// address 0, the processor stopped inside that frame, and every queue behind it stalled. With the halt off the frame runs on
		// (the read returns the dummy page) and the following ones show whether only the first is affected.
		const uint32_t dbgReg = SOC15_REG_OFFSET_BIDX(dev, amdgpu::IPBlock::GC, 0, n48idlex::kRegCpDebug);
		const uint32_t before = amdgpu::RREG32(dev, dbgReg);
		amdgpu::WREG32(dev, dbgReg, n48idlex::cp_debug_word(before));
		N48LOG("s3resume: CP_DEBUG %#010x -> %#010x (readback %#010x): no halt on a translation error after this resume", before, n48idlex::cp_debug_word(before), amdgpu::RREG32(dev, dbgReg));
	}
	if (gS3RegHave) { const uint64_t us = s3_reg_snapshot(dev, gS3RegNow); N48LOG("s3resume: registers: snapshot after the resume ladder in %llu us", (unsigned long long)us); s3_reg_diff(); }
	amdgpu::n1c_s3_post_ladder();      // The sessions' address spaces and the native ring counter
	amdgpu::n1c_s3_probe_all("after the ladder");
	// 6. the device-only ranges back, by SDMA through the copy window
	{
		bool ok = true; uint64_t moved = 0;
		auto &inst = ctx.sdma.instance[0];
		for (uint32_t i = 0; ok && i < gS3RunN; i++) {
			const S3Run &r = gS3Runs[i];
			if (r.cpu) continue;
			for (uint64_t done = 0; ok && done < r.bytes; done += kS3ChunkBytes) {
				const uint32_t len = (uint32_t)((r.bytes - done) < kS3ChunkBytes ? (r.bytes - done) : kS3ChunkBytes);
				{ uint8_t *b = static_cast<uint8_t *>(gS3Bounce.cpu); s3_save_walk(r.at + done, len, [&](uint8_t *p, uint64_t k) { memcpy(b, p, (size_t)k); b += k; }); }
				amdgpu::sysmem_wmb();
				uint64_t src = gS3BounceMc, dst = r.mc + done, us = 0; uint32_t bytes = len, last = 0;
				const uint32_t st = scanout_sdma_copies(dev, inst, &src, &dst, &bytes, 1u, ++gS3Fence, 500u, &us, &last);
				if (st != kScanStOk) { N48LOG("s3resume: restore copy to MC %#llx failed: status %u", (unsigned long long)dst, st); ok = false; }
				moved += len;
			}
		}
		IOLockUnlock(gScanoutLock); copyLock = false;
		N48LOG("s3resume: %llu MiB written back by SDMA after %llu ms", (unsigned long long)(moved >> 20), (unsigned long long)s3_ms(t0));
		{      // 16 dwords at the start and in the middle of every device-only range, read back through MM_INDEX
			uint32_t of = 0, same = 0; uint64_t bad = 0;
			for (uint32_t i = 0; i < gS3RunN; i++) if (!gS3Runs[i].cpu) {
				const S3Run &r = gS3Runs[i]; of++; bool eq = true;
				for (uint32_t w = 0; eq && w < 2u; w++) {
					const uint64_t rel = w ? ((r.bytes / 2u) & ~0xfffull) : 0ull;
					uint32_t sv[16]; uint8_t *d = reinterpret_cast<uint8_t *>(sv);
					s3_save_walk(r.at + rel, sizeof sv, [&](uint8_t *p, uint64_t k) { memcpy(d, p, (size_t)k); d += k; });
					for (uint32_t j = 0; eq && j < 16u; j++) if (amdgpu::RVRAM32_via_mm(dev, r.mc - dev.vramMcBase + rel + 4u * j) != sv[j]) eq = false;
				}
				if (eq) same++; else if (!bad) bad = r.mc;
			}
			N48LOG("s3resume: device-only ranges reading as saved after the SDMA restore: %u of %u (first other %#llx)", same, of, (unsigned long long)bad);
		}
		if (!ok) { stopAt("the device-only memory copy"); return; }
	}
	// 7. the DAL firmware again, then pipe 0 as the firmware lit it (+ the idle pipes and the hub arbiter)
	gDmubPspRan = 0u; gDmubBootRan = 0u;
	(void)n48dcn::bind(this);
	(void)n48dcn::dmubS3Takeover();
	{
		Navi48DmubPspReport d2r {};
		if (!navi48_dmub_psp_load(1u, NAVI48_DMUB_PSP_LOAD_MAGIC, &d2r) || d2r.rc != 0u) { stopAt("the DAL firmware load"); return; }
		Navi48DmubBootReport d3r {};
		if (!navi48_dmub_boot(1u, NAVI48_DMUB_BOOT_MAGIC, &d3r) || d3r.rc != 0u) { stopAt("the DAL firmware start"); return; }
	}
	bool secondOK = !gS3Second4K, secondaryFailed=false, thirdFailed=false;
	bool dp4kPrePolicyDone = false, dp4kPreRestDone = false;
	if (n48dcn::dp4kActive()) {
		static char epnote[256]; epnote[0] = 0;
		const uint32_t prc = n48dcn::dp4kS3PreLightClocks(dp4kPreRestDone, dp4kPrePolicyDone, epnote, sizeof epnote);
		if (epnote[0]) setProperty("Navi48,S3ResumePolicy", epnote);
		if (prc != 0u) { stopAt("dp4k pre-light clock policy"); return; }
	}
	// 0.1.218: a DP main display without a 4K on the second port: the display clocks' rest floors NOW, while nothing scans and every
	// application still waits (s3RestFloorsFirstImpl)
	static char pnote[256];
	const bool floorsFirst = !gS3Second4K && !n48dcn::dp4kActive();
	const uint32_t floorsRc = floorsFirst ? n48dcn::s3RestFloorsFirst(pnote, sizeof pnote) : 1u;
	{
		static char note[420];
		const uint32_t crc = n48dcn::dp4kActive()
			? n48dcn::dp4kS3ColdLight(note, sizeof note)
			: n48dcn::coldLightRun(6u, note, sizeof note);
		setProperty("Navi48,S3ResumeDisplay", note);
		if (crc) { stopAt("the main display (cold light)"); return; }
		static char snote[360];
		(void)n48dcn::s3ScanReplay(snote, sizeof snote, gS3Return60Rc == 0u);   // The stale surface only after a real return
		{   // The second display (pipe 1 + its link) by the boot's own `up` / `plane` / `show`, before the watchdogs and the door open
			static char s2note[256];
			// The DSC pair must restart as a single 4K60 pipe, with the external clock floors held.
			if (gS3Second4K) {
				static char clocks[256];
				dp4kPrePolicyDone = n48dcn::s3PolicyReacquire(clocks, sizeof clocks, false) == 0;
				setProperty("Navi48,S3ResumePolicy", clocks);
			}
			const bool mixed=n48dcn::s3MixedReady();
			// For a reference DP main there is no external clock hold to rebase before HDMI.
			// Only use a pending validated early-DAL ticket; Navi44 keeps its own 704 policy.
			const bool regularPair=!gS3Second4K && !n48dcn::dp4kActive() && n48dcn::dp2LinkLive() &&
			                 n48s3arm::dp_pair(amdgpu::main_aux_real(),n48dcn::dp2Connector());
			const bool notice=(!mixed && !regularPair) || amdgpu::card().kind!=amdgpu::CardKind::Navi48 ||
			                  amdgpu::smu_s3_finish_display_notice(dev);
			const bool allow = notice && (!gS3Second4K || (dp4kPrePolicyDone && !gS3Return60Rc && n48dcn::s3SecondReady()));
			const uint32_t s2 = allow ? n48dcn::s3SecondRelight(&gBringup, s2note, sizeof s2note) : 99u;
			secondaryFailed=(mixed || regularPair) && s2!=0;
			if(mixed) setProperty("Navi48,S3Mixed",s2==0?"DP + HDMI restored":"HDMI restore incomplete");
			if (!allow) snprintf(s2note, sizeof s2note, "second output skipped: return, connector or clock policy failed");
			if (gS3Second4K) secondOK = n48s3arm::second_replay(dp4kPrePolicyDone, n48dcn::dp2EngineTarget(), !gS3Return60Rc, s2 == 0);
			setProperty("Navi48,S3ResumeSecond", s2note);
			if (n48dcn::s3ThirdReady()) {      // after the second display, as at boot
				static char s3note[200];
				if (s2 == 0u) thirdFailed = n48dcn::s3ThirdRelight(&gBringup, s3note, sizeof s3note) != 0u;
				else { thirdFailed = true; snprintf(s3note, sizeof s3note, "NOT lit: the second display did not come back"); }
				setProperty("Navi48,S3ResumeThird", s3note);
			}
		}
		setProperty("Navi48,S3ResumeScan", snote);
	}
	// Load the VCN image after DMUB and both links, before rate ticks and
	// the first user CREATE. Runtime prepare() reuses the validated TMR.
	if (gS3Second4K && secondOK && n48dcn::dp2EngineTarget() &&
	    n48vcnrt::enabled() && n48vcn50::mode2() && !n48vcnrt::powerReserved() &&
	    amdgpu::vcn50ResumeDualProfile()) {
		const bool staged = n48vcn::preloadS3(*this,onDieDisc,n48::kDiscTmrSize,ctx);
		setProperty("Navi48,S3VCNFirmware", staged ? "staged before power" : "not staged");
		N48LOG("s3resume: VCN firmware before rate restore: %s", staged ? "ready" : "not staged");
	}
	// 8. interrupts and the hot-plug watcher back (the ladder started the idle poke again)
	if (intSource) { intSource->enable(); intSource->interruptOccurred(nullptr, nullptr, 0); }      // One pass over the IH ring: an interrupt raised while masked is not raised again
	n48dcn::dp2HotplugPause(false);
	amdgpu::n1c_s3_probe_all("before the door opens");
	n48dcn::scanS3Hold(false);                 // The watchdogs again, clocks stamped: WindowServer has 5 s for its first scanout call
	(void)amdgpu::n1c_s3_redirect(false);      // The video memory is back: the applications' own mappings run again
	(void)amdgpu::n1c_s3_hold(false, 0u);      // Every session again (the 0.1.38 experiment answered: a fresh session draws after a resume)
	s3Phase = 3u;
	liveHold(false);           // 0.1.199: a change that was waiting goes on 5 s from now
	// The rate reconciler runs again: whatever rate macOS selected for the main display (60 / 120 / 144 / 160 Hz) is brought back
	// by the ordinary round, as after a mode change at run time (the main display came back at the firmware's 60 Hz; the second display
	// already got its own rate back in s3SecondRelight). Until 0.1.50 the hold stayed on after the wake: 60 Hz on the main display while
	// macOS paced it at 160 Hz.
	{	// What the 160 Hz round needs, back to the state before the sleep, before the reconciler may start it
		static char rnote[192];
		if (secondOK) {
			const uint32_t prep = n48dcn::s3RoundPrep(rnote, sizeof rnote);
			if (gS3Second4K && prep) secondOK = false;
		} else snprintf(rnote, sizeof rnote, "skipped: second display unavailable");
		setProperty("Navi48,S3ResumeRound", rnote);
		bool held = true;
		if (!dp4kPrePolicyDone && !gS3Second4K) {
			// 0.1.55. 1 = no DP owner: nothing to hold. 2 = not held: the rounds of this wake could only blink (dpWantTick)
			const uint32_t prc = floorsRc == 2u ? 2u : n48dcn::s3PolicyReacquire(pnote, sizeof pnote, dp4kPreRestDone || floorsRc == 0u);
			setProperty("Navi48,S3ResumePolicy", pnote);
			held = !floorsFirst || prc != 2u;
		}
		n48dcn::dpWantS3Policy(held);
	}
	// BEFORE the VRR / rate ticks run again: the foreign rate engine learns that the boot mode scans (the tick then brings macOS's rate back)
	if (n48dcn::dpMainForeign() && !n48dcn::dp4kActive()) n48dcn::mainS3Hold(false, true, n48dcn::coldLinkKhz(), 4u);
	if (n48dcn::dp4kActive()) n48dcn::dp4kS3ResetWake();
	if (secondOK) n48dcn::dpWantS3Hold(false);
	// Publish before releasing VCN. A cancelled sleep never enters this path.
	if (gS3Second4K && secondOK && n48dcn::dp2EngineTarget()) {
		const bool managed = amdgpu::vcn50ResumeDualProfile();
		setProperty("Navi48,S3VideoPolicy", managed ? "second DP: configured DCLK and DF with late replies" : "configured hints");
	}
	n48dcn::vcnDisplayYield(false);      // The video engine may start again
	if (secondaryFailed) snprintf(why,sizeof why,"partial resume: second output not restored, check S3ResumeSecond");
	else if (!secondOK) snprintf(why, sizeof why, "partial resume: 4K rate held, check S3ResumeSecond and S3ResumeRound");
	else if (thirdFailed) snprintf(why, sizeof why, "partial resume: the third display was not restored, check S3ResumeThird");
	else snprintf(why, sizeof why, "resumed after %llu ms: card, memory and both displays back (return before the sleep rc %u); the main display's rate follows macOS again", (unsigned long long)s3_ms(t0), gS3Return60Rc);
	setProperty("Navi48,S3ResumeState", why);
	N48LOG("s3resume: %s", why);
	n48_s3_mark(false);      // 0.1.80
	// ONE system sleep per boot for now. After a SECOND resume in one boot the 160 Hz round comes up without the main display's
	// cursor and the next return to 60 Hz fails at AUX (DMUB inbox wrapped; 30 Nov 11:20, kernel 0.1.80). Until that is fixed this driver
	// vetoes every further system sleep of this boot: Apple menu > Sleep then only turns the displays off. The next boot sleeps again.
	// Every resume allows the next sleep (0.1.83: three sleeps in one boot + a 60 -> 160 Hz switch verified, 30 Nov 14:30).
	// The one-sleep-per-boot veto of 0.1.81 stays as an OPT-IN: NVRAM navi48-s3one=1.
	{
		static uint32_t resumes = 0;
		++resumes;
		if (!secondOK) s3VetoSleep("Partial 4K resume: restart required before another sleep");
		else if (nb_nvram_u32("navi48-s3one") == 1u)
			s3VetoSleep("resumed once: further system sleeps of this boot are vetoed (NVRAM navi48-s3one=1; the displays still turn off)");
		else {
			static char mnote[120];
			snprintf(mnote, sizeof mnote, "%u resume(s) in this boot; the next sleep is allowed", resumes);
			setProperty("Navi48,S3Multi", mnote);
			N48LOG("s3resume: %s", mnote);
		}
	}
	// The first minute of the desktop after the resume, in numbers (this thread has nothing else to do)
	{
		static const struct { uint32_t waitMs; const char *when; } kTrace[] = { { 0u, "at the end of the resume" }, { 2000u, "+2 s" }, { 3000u, "+5 s" }, { 5000u, "+10 s" }, { 10000u, "+20 s" }, { 20000u, "+40 s" } };
		uint32_t step = 0;
		for (const auto &t : kTrace) {
			if (t.waitMs) IOSleep(t.waitMs);
			n48dcn::s3ScanTrace(t.when);
			if (++step == 3u) { n48dcn::s3DcnSnapshot(1u); n48dcn::s3DcnDiff(); }      // At +5 s, WindowServer presents by then
		}
	}
}

// Called once by the boot, right after its ladder completed, in a boot armed for the S3 resume
void n48_s3_reg_boot_snapshot(const amdgpu::DeviceContext &dev) {
	if (gS3RegHave) return;
	// OFF unless NVRAM navi48-s3regdiff=1. This read of 16384 graphics-core registers right after the ladder leaves the core in a
	// state the idle fix never sees as idle (GRBM GUI_ACTIVE with none of its patterns: "other" 4900 of 5000 ticks instead of idle
	// 4400, first seen with 0.1.39 on 27 Nov): the firmware reads 100 % GFX activity and holds the full clock at the desktop (3364 MHz,
	// 112 W, hot spot 62 C at rest instead of ~46 C). It only ran in boots armed for the sleep, which is every boot since navi48-s3=2.
	if (nb_nvram_u32("navi48-s3regdiff") != 1u) return;
	const uint64_t us = s3_reg_snapshot(dev, gS3RegBoot);
	gS3RegHave = us != 0;
	N48LOG("s3resume: registers: boot snapshot of %u graphics-core registers in %llu us%s", kS3RegN, (unsigned long long)us, gS3RegHave ? "" : " (NOT taken: register window too small)");
}
