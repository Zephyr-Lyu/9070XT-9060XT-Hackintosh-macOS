// Navi48BringupAccelExperiment.inc — part of Navi48Bringup.cpp: accelExperiment(), the user client's verb dispatcher (accelerator hook, display, video and diagnostic verbs).
// Phase 4 accelerator experiment, fired on demand from the user client.
//
// Two steps, in this order and only in this order:
//   1. Redirect HWServices::getTtl() to our Navi48Ttl.
//   2. Publish LoadAccelerator so Apple's accelerator personality can match.
// If step 1 fails we must not do step 2. Apple's accelerator running against
// Apple's own TTL cannot initialise on gfx1201; it hangs inside start(), the
// graphics node never goes quiet, and the machine sits at the verbose console
// instead of reaching a login window. Measured.
IOReturn Navi48Bringup::accelExperiment(uint32_t action, uint64_t *outInstalled,
                                        uint64_t *outTtlCalls, uint64_t *outFirstUnsupported,
                                        uint64_t *outExtra, uint64_t argScalar) {
	if (outExtra)
		for (unsigned i = 0; i < kAccelExtraScalars; i++) outExtra[i] = 0;
	if (outInstalled)       *outInstalled = accelExperimentFired ? 1 : 0;
	if (outTtlCalls)        *outTtlCalls = gNavi48Ttl.totalCalls();
	if (outFirstUnsupported) *outFirstUnsupported = (uint64_t)(int64_t)gNavi48Ttl.firstUnsupported();

// VCN43-BEGIN
	if (action==n48vcnrt::Action) {
		n48vcnrt::control(*this,gBringup,onDieDisc,n48::kDiscTmrSize,argScalar,outExtra);
		return kIOReturnSuccess;
	}
// VCN43-END
// VTGVA-BEGIN
	if (action==n48gva::Action) {
		const uint32_t op=(uint32_t)argScalar;
		uint32_t rc=n48gva::decide(gGvaLatched,op), present=0;
		IOService *acc=nullptr;
		if (rc==n48gva::RcOk) {
			OSDictionary *m=IOService::serviceMatching("Navi48Accelerator");
			if (m) { acc=IOService::copyMatchingService(m); m->release(); }
			if (!acc) rc=n48gva::RcNoService;
		}
		if (acc) {
			if (op==n48gva::OpPublish) {
				acc->setProperty("IOGVACodec","AMDVCN2");
				acc->setProperty("IODVDBundleName","Navi48VADriver");
				acc->setProperty("IOVARendererID",(unsigned long long)n48gva::kRendererId,32);
				{ char pl[320]; n48_pcie_describe(OSDynamicCast(IOPCIDevice, gBringupPci), pl, sizeof(pl)); acc->setProperty("Navi48,PcieLinkAtPublish", pl); }   // REVIEW 959: read-only, later in the boot
			} else if (op==n48gva::OpRemove) {
				acc->removeProperty("IOGVACodec"); acc->removeProperty("IODVDBundleName"); acc->removeProperty("IOVARendererID");
				acc->removeProperty("IOGVAHEVCDecode"); acc->removeProperty("IOGVAHEVCDecodeCapabilities");   // VTGVA2
				acc->removeProperty("IOGVAVP9Decode"); acc->removeProperty("IOGVAVP9DecodeCapabilities");
				acc->removeProperty("IOGVAXDecode"); acc->removeProperty("IOGVAXDecodeCapabilities"); acc->removeProperty("IOGVAScaler");
				acc->removeProperty("IOGVAHEVCEncode"); acc->removeProperty("IOGVAHEVCEncodeCapabilities"); acc->removeProperty("IOGVAH264EncodeCapabilities");   // REVIEW 956
				navi48_gva_alias_withdraw();   // REVIEW 957
			}
			present=(acc->getProperty("IODVDBundleName")?1u:0u)|(acc->getProperty("IOGVACodec")?2u:0u)|(acc->getProperty("IOVARendererID")?4u:0u)|
			        (acc->getProperty("IOGVAHEVCDecode")?8u:0u)|(acc->getProperty("IOGVAVP9Decode")?16u:0u);   // VTGVA2
			acc->release();
		}
		if (outExtra) outExtra[0]=rc|((uint64_t)present<<16)|((uint64_t)(gGvaLatched?1u:0u)<<32);
		char line[96]; snprintf(line,sizeof line,"gva op=%u rc=%u present=0x%x latched=%u",op,rc,present,gGvaLatched?1u:0u);
		setProperty("Navi48,GVA",line);
		return kIOReturnSuccess;
	}
// VTGVA-END
// HDMI47-BEGIN
	if (action==n48dcn::kHdmiRetimeAction) {
		n48hrt::Report rep{};
		const uint32_t rc=n48dcn::hdmiRetime((uint32_t)argScalar,rep);
		if (outExtra) {
			outExtra[0]=rc|((uint64_t)rep.step<<16)|((uint64_t)(n48dcn::hdmiRetimeOn()?1u:0u)<<32);
			outExtra[1]=rep.from.hTotal|((uint64_t)rep.from.refcyc<<32); outExtra[2]=rep.to.hTotal|((uint64_t)rep.to.refcyc<<32);
			outExtra[3]=rep.back.hTotal|((uint64_t)rep.back.refcyc<<32);
			outExtra[4]=rep.m0.mhz|((uint64_t)rep.m0.frames<<32); outExtra[5]=rep.m1.mhz|((uint64_t)rep.m1.frames<<32); outExtra[6]=rep.m2.mhz|((uint64_t)rep.m2.frames<<32);
			outExtra[7]=rep.m0.us|((uint64_t)rep.m1.us<<32); outExtra[8]=rep.m2.us|((uint64_t)rep.lockUs<<32); outExtra[9]=rep.pendUs|((uint64_t)rep.db0<<32);
			outExtra[10]=rep.sel0|((uint64_t)rep.uf0<<32); outExtra[11]=rep.uf1|((uint64_t)rep.uf2<<32);
		}
		if (n48dcn::hdmiRetimeOn()) {
			char line[256];
			snprintf(line,sizeof line,"hdmiretime op=%u rc=%u(%s) step=%u H %u->%u->%u rate %u->%u->%u mHz uf %x/%x/%x",(unsigned)argScalar,rc,n48hrt::rc_name(rc),rep.step,
			         rep.from.hTotal,rep.to.hTotal,rep.back.hTotal,rep.m0.mhz,rep.m1.mhz,rep.m2.mhz,rep.uf0,rep.uf1,rep.uf2);
			setProperty("Navi48,HdmiRetime",line);
		}
		return kIOReturnSuccess;
	}
// HDMI47-END
	// NATIVE S1b: after the native VM self-test ran on this boot every accel verb but the read-only action 0 refuses
	// (the self-test left a user VMID and live page tables behind; Apple's driver must not run on top of them).
	// NATIVE S2a (0.0.603, decision D-S2-2): EXACTLY three (action, arg) pairs are exempt, placed BEFORE that refusal - dcnstate 0 (read-only),
	// dcnflip 0 (the console restore), dcnmode 0 (read-only, restores the boot capture). They touch DCN only, never GFX/VM, which is what
	// the refusal protects. The table is n48scan::accel_exempt (host-tested, incl. that dcnflip 1002 and dcnmode 1 stay refused).
	// (#11 11h.2, B5) with boot-arg navi48-metal-disp=1 latched, fbname 0|1 and the five display verbs (83..87, each with its legal argument) are ALSO exempt: they touch no GFX/VM
	// state and no register (n48disp::native_exempt, host-tested: with the latch OFF it is false for everything, so this line is 0.0.612's).
	// action 100..102 (0.0.623, GPU-apps G1): `hangtest 1` / `hangrecover <0..4>` / `hangstat [0..8]`.
	// Dispatched BEFORE the native-boot refusal below, as its own exemption: with the latch ON exactly n48native::g1::native_exempt's (action, argument) pairs run,
	// and they act only on the native kernel GFX queue and a kernel-owned native test context (amdgpu::n1c_g1_verb, amd/native_s1c.cpp), never on Apple's driver
	// state. With the latch OFF (the default) 100..102 are BadArgument here and in the user client, as before 0.0.623. o[0] is the verdict code.
	if (n48native::g1::is_g1_action(action)) {
		if (!n48native::g1::native_exempt(amdgpu::n1c_g1_latched_on(), action, argScalar)) return kIOReturnBadArgument;
		uint64_t v[n48native::g1::kOutN] = { 0 };
		const IOReturn kr = amdgpu::n1c_g1_verb(action, argScalar, gBringup, v);
		N48LOG("accel-experiment: %s %llu -> kr %#x code %llu", action == n48native::g1::kActHangTest ? "hangtest" : action == n48native::g1::kActHangRecover ? "hangrecover" : "hangstat",
		       (unsigned long long)argScalar, kr, (unsigned long long)v[0]);
		if (outExtra)
			for (unsigned i = 0; i < n48native::g1::kOutN && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kr;
	}
	// action 103 (0.0.627, GPU-apps G2; boot-arg navi48-multisession=1 only): `sessstat <0..4>`, READ-ONLY: page 0..3 one native session slot (VMID 8..11), page 4 the
	// global page (open sessions, DEAD slots, seqnos, the shared VRAM budget, automatic recoveries). Like G1, dispatched before the native-boot refusal as its own
	// exemption (n48native::g2::native_exempt); with the latch OFF (the default) 103 is BadArgument here and in the user client, as before 0.0.627.
	// (G5 Stage 1) page 5 is the application-credit page; it exists only with boot-arg navi48-g5=1 (and multisession) latched, else BadArgument as before.
	if (n48native::g2::is_g2_action(action)) {
		const bool g5page = n48native::g5::args_ok(amdgpu::n1c_g5_latched_on(), action, argScalar);
		if (!g5page && !n48native::g2::native_exempt(amdgpu::n1c_multi_latched_on(), action, argScalar)) return kIOReturnBadArgument;
		uint64_t v[n48native::g2::kOutN] = { 0 };
		const IOReturn kr = g5page ? amdgpu::n1c_g5_stat(v) : amdgpu::n1c_g2_stat(argScalar, v);
		if (kr != kIOReturnSuccess)   // roadmap-4k160 804 (A1): a successful read-only poll is no longer logged (it flooded the RAM log)
			N48LOG("accel-experiment: sessstat %llu -> kr %#x code %llu", (unsigned long long)argScalar, kr, (unsigned long long)v[0]);
		if (outExtra)
			for (unsigned i = 0; i < n48native::g2::kOutN && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kr;
	}
	// action 104 (0.0.640, GPU-apps G4; boot-args navi48-apps=1 AND navi48-multisession=1 only): `appallow add|remove <name>` / `appallow list [page]`, the kernel's APP allow-list
	// (n48native::g4::kMaxEntries = 1024 entries since 0.1.92, empty at every boot). Reachable only through the admin-only legacy user client. It touches no hardware and no register: a table in the kext's
	// data. Like G1 / G2, dispatched before the native-boot refusal as its own exemption (n48native::g4::native_exempt); with the role disabled (the default) 104 is BadArgument here
	// and in the user client, as before 0.0.640. o[0] is the code (n48native::g4::AllowCode).
	if (n48native::g4::is_g4_action(action)) {
		// 0.1.165: operations 5..7 of the same action are the identity pins (amd/native_appident_pure.h). A fill is two calls per pin, so
		// nothing is logged per call here; a commit and a disarm log themselves. With the application role off: BadArgument, like the others.
		if (amdgpu::n1c_ident_is_verb(argScalar)) {
			if (!n48native::g4::action_admitted(amdgpu::n1c_apps_enabled(), action)) return kIOReturnBadArgument;
			uint64_t v[n48native::ident::kOutN] = { 0 };
			const IOReturn kr = amdgpu::n1c_ident_verb(argScalar, v);
			if (outExtra)
				for (unsigned i = 0; i < n48native::ident::kOutN && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
			return kr;
		}
		if (!n48native::g4::native_exempt(amdgpu::n1c_apps_enabled(), action, argScalar)) return kIOReturnBadArgument;
		uint64_t v[n48native::g4::kOutN] = { 0 };
		const IOReturn kr = amdgpu::n1c_app_verb(argScalar, v);
		N48LOG("accel-experiment: appallow op %llu -> kr %#x code %llu entries %llu", (unsigned long long)v[2], kr, (unsigned long long)v[0], (unsigned long long)v[1]);
		if (outExtra)
			for (unsigned i = 0; i < n48native::g4::kOutN && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kr;
	}
	if (!n48scan::accel_exempt(action, argScalar) && !n48disp::native_exempt(n48disp_latched_on(), action, argScalar)) {
	if (action != 0 && amdgpu::native_s1b_refuse(0)) return kIOReturnNotPermitted;
	}
	// The action bound again, here (the user client checks it first): 83..87 exist only with the latch ON.
	if (action > n48disp::kLastOldAction && !n48disp::action_admitted(n48disp_latched_on(), action)) return kIOReturnBadArgument;
	if (action == 0) {
		// - THE COMPLETION BLIND SPOT. `Navi48,IRQEop` / `Navi48,IRQFaults`
		// (publishInterruptCounters, :3624-3625) were published exactly ONCE, from
		// start() at :3684, so every ioreg read of them - including accel-run.sh's
		// post-run health.txt - returned the BOOT-TIME snapshot. That is why arm5
		// could not answer "did the committed IB complete": the irq: log budget was
		// spent by the fault burst and the counters never moved in ioreg.
		// Re-publishing here makes `accel status` a sampling point, so a pre/post
		// pair of reads gives a real delta. The call is idempotent, returns at once
		// when interrupts were never armed, and touches no hardware - it only calls
		// setProperty on values the IH handler already maintains.
		publishInterruptCounters();
		return kIOReturnSuccess;              // status only
	}

	// action 2 — re-drive AMDHardware::setMemoryAllocationsEnabled(true).
	//
	// Measured with DTrace on an earlier run, not inferred: that cascade is what
	// builds AMDHWVMM's page-table block allocators at vmm->0x78 and ->0x80.
	// On this card it returns early and leaves both NULL, because the 68 MiB
	// (0x4400000) VRAM allocation it makes first — stored at vmm->0x58 — comes
	// back NULL. Everything downstream follows mechanically:
	//
	//   allocVMBlock()            false   (its first test is `if (!this->0x78)`)
	//   mapVA()                   false
	//   commitIntoGPUPageTable()  false
	//   BatchPrepare / SegmentResourceList::prepare()   false, three times
	//   IOAccelCommandQueue::coalesceSegment   movl $0xe00002bd, 0x610(queue)
	//
	// and submitCommands() then finds no channel and returns having called
	// nothing. That is why every "Commands Submitted" counter reads zero: not a
	// submit bug at all, but a virtual-memory system that was never armed.
	//
	// The cascade normally runs exactly once, deep inside Apple's accelerator
	// start(), which is far too early to have a tracer attached — the kext is
	// not even loaded when the trace would have to begin. This makes it callable
	// on demand so the failing allocation can be watched directly.
	// action 4 — enable Apple's SDMA rings.
	//
	// traced the complete reason nothing the accelerator builds ever
	// executes, and it is one flag. AMDGFX10SDMARing::enable() is never called,
	// so ring->0xa8 stays 0, so the gate at the top of every
	// AMDHWChannel::submitCommandBuffer (`ring->vtbl[0x140]()`, which is just
	// `return ring->0xa8 & 1`) is false and all 17 submits bail before writing a
	// single dword. The ring stays 64 KiB of zeros and the GPU has nothing to
	// fetch. enable()'s only caller is AMDGFX10SDMAEngine::start(), which is
	// reached solely through a vtable and demonstrably never runs.
	//
	// enable() is idempotent and, with the register shadow armed, reaches no
	// hardware — see hw_hook_enable_sdma_rings for the safety gate it applies
	// before calling anything.
	// action 5 — run Apple's own startHWEngines.
	//
	// 0.0.91 showed that enabling the ring makes Apple's entire submit path
	// execute: submitCommandBuffer stopped bailing and ran through
	// commitIndirectCommandBuffer -> RTRing::submit -> RTRing::writeTail, the
	// three functions measured at 0 calls. It panicked in writeTail on a NULL
	// ring->0xc0 (the doorbell), which SDMAEngine::start() is what fills.
	// startHWEngines is the caller of that, so run it rather than reimplement it.
	// action 19 —: probe the completion slot, then supply the fence value.
	// action 28 —: translate Apple's GCVM register operands by +0x28.
	// action 29 —: does SDMA's SRBM_WRITE write a register at all?
	// action 30 —: un-pause the SW scheduler (Apple's own resume()).
	// action 32 —: install the virtual-space descriptor (sets mem+0x98 bit 0).
	// action 50 — `bootchain` (0.0.237, MILESTONE 3 step 3).
	//   Read-only: what the in-kext boot chain did this boot. State 0 idle (not
	//   armed), 1 running, 2 done, 3 failed; plus the per-step results and the
	//   step it failed at, so a refusal is diagnosable without the driver log.
	//   The boot-arg navi48-boot-chain is the PRODUCTION mechanism and sets the
	//   mode at start(). argScalar is the TEST lever, and it exists for the same
	//   reason `fire 1|2` does: the mode must be set before `fire`, because the
	//   chain arms from Apple's accelerator-started callback, which `fire` is what
	//   triggers. Setting it here is only writing our own mode word — it starts
	//   nothing by itself. Sent with no argument (or 0) this verb is read-only.
	// action 57 — `pairing [1|2]`. The display-pairing stamp
	//   (IOAccelTypes/IOAccelIndex/IOAccelRevision on RDNA4FB, 0.0.241) is now OPT-IN:
	//   found WindowServer uses that lookup only when a WindowServer process
	//   initialises its displays, and P1 measured that login and logout never restart it,
	//   so the stamp is inert normally and hazardous exactly when WindowServer crashes on an
	//   armed boot. 0 reads; 1 enables for this boot and must precede `fire` (refused after
	//   the accelerator-started decision); 2 disables or withdraws our stamped keys. Every
	//   verdict except a bad argument returns SUCCESS with the scalars, so a refusal is
	//   readable from the return path (rule 27); navi48test exits non-zero on a refusal.
	//   Registry edits only: no hardware register, no Apple object.
	// action 58 — `drain`. READ-ONLY: the drain's state and counters. The drain itself is
	//   armed by boot-chain bit 2 at the end of phase A (navi48-boot-chain); this verb never arms, maps or writes.
	// action 59 — `flushhook [1|2|3]`: the per-surface externalMethod hook of route c' wall 3.
	//   0 reads, 1 log-only, 3 log + copy into the scanout, 2 pass-through. Defined in Navi48AccelPeer.cpp.
	// action 60 — `scanout [0|1|2]`: 0 geometry read, 1 the positive-control copy with BAR0 readback,
	//   2 restore the rectangle it overwrote. Defined above.
	// action 82 — `sdmadcc [0|1|2]`: SDMA0_DCC_CNTL's no-PTE read
	//   decompression / write compression. 0 reads SDMA0+SDMA1 raw and decoded, 1 captures-then-clears only the
	//   eight *_COMP_EN_n bits on SDMA0, 2 restores the captured value; other arguments (and 2 before a capture)
	//   are REFUSED. SDMA1 is never written. Defined above.
	// action 61 — `gfxcensus [1|2]`: READ-ONLY census of Apple's GFX frames and their IBs at the GFX-ring
	//   writeTail, plus the 2D-context observe hook (new2DContext, blitCopy, blitFill). 1 arms both, 2 disarms the logs, 0 reads.
	//   out[0..6] the census (armed, frames, detailed, IBs, short reads, IB dwords, program heads), out[7..12] the 2D hook
	//   (installed, mode, minted, patched, blitCopy calls, blitFill calls).
	if (action == 61) {
		uint64_t c[7] = { 0 }, d[7] = { 0 };
		(void)n48::hw_hook_gfx_census(argScalar, c, 7);
		(void)navi48_ctx2d_control(argScalar, d, 7);
		N48LOG("accel-experiment: gfxcensus %llu -> census armed %llu frames %llu; 2D hook installed %llu minted %llu patched %llu copies %llu fills %llu",
		       (unsigned long long)argScalar, (unsigned long long)c[0], (unsigned long long)c[1], (unsigned long long)d[0],
		       (unsigned long long)d[2], (unsigned long long)d[3], (unsigned long long)d[4], (unsigned long long)d[5]);
		if (outExtra) {
			for (unsigned i = 0; i < 7 && i < kAccelExtraScalars; i++) outExtra[i] = c[i];
			for (unsigned i = 0; i < 6 && 7 + i < kAccelExtraScalars; i++) outExtra[7 + i] = d[i];
		}
		return kIOReturnSuccess;
	}
	// action 62 — `gfxneuter [1|2]`: while armed, every VMID-2 INDIRECT_BUFFER packet in a new frame on
	//   Apple's GFX ring is rewritten in the ring into a same-length NOP before Apple's doorbell, so the frame's wrapper and its
	//   own RELEASE_MEM stamp run and the client's stream is dropped. 1 arms (refused unless the render drain holds the ring),
	//   2 disarms, 0 reads. out[0..12] as hw_hook_gfx_neuter.
	// action 63 — `finishread`: READ-ONLY counters of the 2D context's user-client methods (selector 0x100
	//   set_surface, 0x101 finish = CoreDisplay's MPHWSync through IOAccelerator2D.plugin's WaitComplete, 0x102 blit), per process.
	// 0.0.286, DisplayPipeGuard.cpp. out[i] = v[i] of each control function (13 at most).
	// action 66 — `pipeguard [1]`: the display-pipe safety core (1 arms on the adopted pipes, 0 reads).
	// action 67 — `agdc [1]`: the AppleGraphicsDeviceControl nub (1 publishes; needs boot-arg navi48-agdc=1 and pipeguard), 0 reads.
	// action 68 — `fbbench [rows]`: in-kernel write throughput into RDNA4FB's scanout per cache mode (writes back what it read).
	// action 69 — `fbwc [1]`: write-combining for RDNA4FB's VRAM mappings (1 arms now; boot-arg navi48-fbwc=1 arms at publish), 0 reads.
	// action 70 — `pipeshim [0|1|2]`: the vendor-slot shim on the safety core's own vtable copy. 0 refuses as
	//   before, 1 participates in the transaction lifecycle and censuses every plane, 2 additionally presents plane 0 into
	//   RDNA4FB's scanout on SDMA0 QUEUE0. The flip (display slot 51) stays false in every mode.
	// action 71 — `pipemode [0|1]`: route B readiness. 0 reads back every field, 1 writes the fields
	//   init_framebuffer_resource would and sets pipe+0x298, without running AMD's initFramebufferResource, the event
	//   machine's slot 41 or resource slot 46.
	// action 72 — `emcensus [0|1|2]`: the event-machine census policy toggle (1 arm, 2 disarm,
	//   0/none read). Disarming leaves the whole safety core armed and drops only the accel+0x380 pass-through counters,
	//   to isolate cause 2 of (whether the census interfered with the Metal present fence).
	// action 73 — `routea [0|1]` (0.0.295, an internal review note): corrected route A, DEFAULT OFF.
	//   1 arms on the safety core's guarded pipes - slot 267 returns a kext-owned object and sets pipe+0x298, and slot 46
	//   (AMDAccelResource::prepare) is neutralised on the framebuffer resource only; 0 sets the runtime mode off and reads.
	// action 74 — `dcnstate [1]` (0.0.300, Track D stage 1): READ-ONLY DCN 4.1 display state.
	//   Reports which OTG is master-enabled (read, never assumed), its frame count, position and
	//   OTG_GLOBAL_SYNC_STATUS, the classified DCN interrupt counters, and the write allowlist's counters
	//   and its kept samples. Argument 1 additionally runs the allowlist's self-test inside the kernel
	//   against this card's own addresses (a legal display register, the SMU mailbox, an SMN indirect
	//   window and a stray address) on a SEPARATE allowlist state, so the live counters stay clean.
	// action 75 — `dcnvbl [0|1|2]` (0.0.300, T2-VBL): 0 disables whatever we enabled, 1 enables
	//   VUPDATE_NO_LOCK on the lit OTG, 2 enables VSTARTUP. One source at a time by construction: an
	//   enable disables the previous one first, and 0 is the unconditional escape hatch. The ONLY writes
	//   on this path are that source's own interrupt enable and acknowledge bits in one register, and
	//   every one of them passes the allowlist before it reaches the card.
	// action 76 — `dcnflip [0|1|2..30]` (0.0.301, T3-FLIP): 0 restores the console plane
	//   unconditionally (the emergency command, idempotent, allocates nothing), 1 is the
	//   machine-verified single-frame flip with an OTG CRC witness, 2..30 hold the test pattern for
	//   that many seconds so a person can see it. The hold runs inside the kernel call, so a dropped
	//   caller cannot strand the display, and an interrupt watchdog restores the plane from the work
	//   loop if it ever overruns. Geometry is read from HUBP0's own viewport/pitch/format registers.
	// action 77 — `dcnmode [0|1|2..30]`: the first mode-set, a SAME-MODE RE-TIMING of the
	//   lit output. 0 is read-only plus the emergency restore of the boot-time capture; 1 writes the
	//   identical timing set back and verifies every dword; 2..30 add that many seconds of dwell with
	//   a frame-counter stall watchdog. Nothing is computed, so nothing can be computed wrongly.
	// action 78 — `fbname [0|1]`: the RUNTIME class rename. 1 replaces the
	//   framebuffer's OSMetaClass className pointer with an interned symbol containing "AMD" so
	//   CoreDisplay resolves vendor bit 0x4 instead of the uncoverable 0x1; 0 restores it and verifies
	//   the restore. DEFAULT OFF. The offset is SEARCHED and must match exactly once, the superclass is
	//   checked to be IOFramebuffer, and a failed read-back restores immediately — a wrong offset is a
	//   refusal, never a write. NOT TO BE RUN without an adversarial review.
	// actions 83..87 (0.0.613, #11 11h.2; boot-arg navi48-metal-disp=1 only): the display pipe. All served by the legacy accel user client (Navi48UserClient), which is administrator-only and NOT
	// exclusive, so `pipe arm 0` and `fbname 0` stay reachable while WindowServer holds the exclusive N48N connection.
	//   83 pipeadopt            : turn the resource facts on, ask the accelerator for its probe (requestProbe(1)), verify the pipe is a Navi48DisplayPipe of ours on RDNA4FB, publish the capabilities.
	//   84 pipearm [0|1]        : 1 writes accel+0xccf (the type-4 user-client gate) once a verified pipe exists; 0 is ALWAYS allowed.
	//   85 pipestat [0|1|2|3|4] : the counters, in five pages (3: scan-owned + submit interval, 4: the vblank timestamps, 0.0.618).
	//   86 pipestamps           : READ-ONLY dump of the event machine's stamp words (SUSPECTED layout).
	//   87 pipeshortcut [0|1]   : the slot-62 'already prepared' shortcut switch (default ON; guarded by the SysMemory flag bit 4 either way).
	//   89 pipevbl [0|1]        : the vblank-timestamp switch: 1 (the default with the latch ON) writes the transaction's +0x178 / +0x188 (next vblank time, next + one period; mach_absolute_time units) in the perform hook, 0 = 0.0.617 behaviour. `pipestat 4` shows the counts.
	//   90 pipereload [0|1]     : the operator restart window: 0 (the default) opens a one-shot 15 s window in which the next uid-88 WindowServer client close while armed does not auto-disarm and slot-267 calls are not counted by the restart guard; 1 only reads it. Then `killall -9 WindowServer`.
	// action 106 (0.0.659, M6 Stage 1a; the same latch as 83..90): `m6stat [0|1|2|3]` - READ-ONLY report of the multi-display routing: per pipe instance the submits, the surface IDs (3 expected per display), the ambiguous ones, the refused presents and
	// their reasons, the performs completed without a copy, the vblank stamps per OTG and the AGDC answers. Writes nothing, reads no register. Served by n48disp_verb.
	// action 108 (0.0.663, ReBAR + Stage 2 review S3; the same latch as 83..90): `vramstat` - READ-ONLY report of the kernel allocator's visible-VRAM state: the pools' totals and free bytes, vramLimit, the mapped BAR0 bytes and BAR0's physical
	// address. Writes nothing and reads no register; the pool figures are plain loads of the allocator's counters (a diagnostic, like QueryInfo's). v[0] status (0 ok, 1 the ladder / allocator is not up: the BAR0 fields are still filled),
	// v[1] visible total, v[2] visible free, v[3] hi total, v[4] hi free, v[5] vramLimit, v[6] mapped BAR0 bytes, v[7] BAR0 phys, v[8] VRAM bytes, v[9] vramBase, v[10] gmc visible size, v[11] bit0 = hi pool exists, v[12] hi pool base.
	if (action == n48disp::kActVramStat) {
		uint64_t v[13] = { 0 };
		const uint32_t st = n48disp::verb_args_ok(action, argScalar) ? 0u : n48disp::kBadArg;
		if (st == 0u) {
			v[5] = bar0Limit; v[6] = bar0Size; v[7] = bar0Phys; v[8] = static_cast<uint64_t>(vramMB) << 20; v[9] = vramBase;
			if (gBringup.dev && gBringup.gmc.vram_alloc.is_inited()) {
				const amdgpu::GMCContext &g = gBringup.gmc;
				v[1] = g.vram_alloc.size(); v[2] = g.vram_alloc.bytes_free();
				if (g.vram_alloc_hi.is_inited()) { v[3] = g.vram_alloc_hi.size(); v[4] = g.vram_alloc_hi.bytes_free(); v[11] = 1ull; v[12] = g.vram_hi_base; }
				v[10] = g.visible_vram_size;
			} else v[0] = 1ull;
			// The census for the step-B3 choice of ResizeAppleGpuBars: bit1 = the capability was found for BAR0, bits 8..31 = its current size in MiB, bits 32..63 = its supported-sizes mask (bit k = 1 MiB << k)
			v[11] |= (rebarFound ? 2ull : 0ull) | ((rebarCurMB & 0xFFFFFFull) << 8) | ((uint64_t)rebarMask << 32);
		}
		N48LOG("accel-experiment: vramstat -> status %u: visible %llu / %llu KiB free, hi %llu / %llu KiB free, vramLimit %#llx, BAR0 mapped %#llx at %#llx", st == n48disp::kBadArg ? 2u : (uint32_t)v[0],
		       (unsigned long long)(v[2] >> 10), (unsigned long long)(v[1] >> 10), (unsigned long long)(v[4] >> 10), (unsigned long long)(v[3] >> 10), (unsigned long long)v[5], (unsigned long long)v[6], (unsigned long long)v[7]);
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return st == n48disp::kBadArg ? kIOReturnBadArgument : kIOReturnSuccess;
	}
	if (action == 83 || action == 84 || action == 85 || action == 86 || action == 87 || action == 89 || action == 90 || action == n48disp::kActM6Stat) {
		uint64_t v[13] = { 0 };
		const uint32_t st = n48disp_verb(action, argScalar, v, 13);
		N48LOG("accel-experiment: pipe verb %u arg %llu -> status %u", action, (unsigned long long)argScalar, st);
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return st == n48disp::kBadArg ? kIOReturnBadArgument : kIOReturnSuccess;
	}
	// action 88 (0.0.614, #11 11h.3; boot-arg navi48-metal-disp=1 only): `pipeagdc [0|1]` - the NATIVE AGDC service (amd/native_agdc_pure.h). 1 builds Apple's AppleGraphicsDeviceControl object on a vtable copy
	// whose slots 0 / 1 / 266 are ours (IOPresentment's "Unable to get AGDC information" goes away); 0 only reads the state. Refused with the boot-arg OFF, while a row-120 hold is up, and on any failed check.
	// Served by DisplayPipeGuard.cpp (the AGDC state and the reply fillers live there); the admission and the exemption above are the generic n48disp ones.
	// actions 91..93 (0.0.622, multi-monitor stage M1; boot-arg navi48-metal-disp=1 only, like 83..90): the display instruments `ddcread <line> <block>`, `dmubring [page]`, `dispcensus [page]` (dcn/navi48_dispread.h).
	// dmubring and dispcensus only READ registers (through the read-only device attach() built); ddcread writes ONLY the DC_I2C engine's registers, through the DCN write allowlist, after the arbitration read says the engine is
	// free (dcn/navi48_dispread_flow.h). No command is ever sent to the DMUB and 91..93 read no VRAM through MM_INDEX (94, below, does: READ-ONLY). Served by n48dcn (dcn/navi48_dcn.cpp).
	// action 94 (0.0.624, stage M1.5; same latch): `region4read <off> [n]` - READ-ONLY dump of the DMUB REGION4 window in VRAM (the first 64 KiB, 64 dwords a call), the window base computed live from the DMCUB registers, the
	// memory read through navi48_vram_read_mm (the existing MM_INDEX reader). No register and no VRAM byte is written. Served by n48dcn::region4Read (dcn/navi48_dcn.cpp).
	// action 107 (0.0.661, M6 Stage 1b; the same latch as 83..90): `m6xstat [0|1|2]` - READ-ONLY report of instance 2's scanout (the monitor B: acquired, slots, EARLIEST2, FLIP_PENDING, the counters, the watchdog restores, the live HUBP2 health registers).
	// Writes nothing; with navi48-m6 / navi48-m6flip OFF it reads nothing either (v[0] bits 0..1 name the latches). Served by n48dcn::scanXReport (dcn/navi48_dcn.cpp).
	if (action == n48disp::kActM6XStat) {
		uint64_t v[13] = { 0 };
		if (n48m6_latched_on() && n48m6flip_latched_on()) (void)n48dcn::bind(this);
		const uint32_t st = n48disp::verb_args_ok(action, argScalar) ? n48dcn::scanXReport(argScalar, v, 13) : n48disp::kBadArg;
		N48LOG("accel-experiment: m6xstat page %llu -> status %u (latch words %#llx)", (unsigned long long)argScalar, st, (unsigned long long)v[0]);
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return st == n48disp::kBadArg ? kIOReturnBadArgument : kIOReturnSuccess;
	}
	if (action == N48DR_ACT_DDCREAD || action == N48DR_ACT_DMUBRING || action == N48DR_ACT_DISPCENSUS || action == N48DR_ACT_REGION4READ) {
		uint64_t v[13] = { 0 };
		uint32_t st;
		if (!n48disp::verb_args_ok(action, argScalar)) {
			st = N48DR_BAD_ARG;
			v[0] = st;
		} else if (action == N48DR_ACT_DDCREAD) {
			(void)n48dcn::bind(this);
			st = n48dcn::ddcRead(argScalar, v, 13);
		} else if (action == N48DR_ACT_DMUBRING) {
			st = n48dcn::dmubRing(argScalar, v, 13);
		} else if (action == N48DR_ACT_REGION4READ) {
			st = n48dcn::region4Read(argScalar, v, 13);
		} else {
			st = n48dcn::dispCensus(argScalar, v, 13);
		}
		N48LOG("accel-experiment: %s %llu -> status %u (%s)", action == N48DR_ACT_DDCREAD ? "ddcread" : action == N48DR_ACT_DMUBRING ? "dmubring" : action == N48DR_ACT_REGION4READ ? "region4read" : "dispcensus",
		       (unsigned long long)argScalar, st, n48dr_status_name(st));
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	// actions 95..97 (0.0.625, stages M2 / M3; boot-arg navi48-metal-disp=1 for the admission AND boot-arg navi48-dmubcmd=1 inside the verb): `dmubsend <slotspec>`, `dmubmode <op>`, `dmubctx <ctx> status <v>` (dcn/navi48_dmubcmd.h) - the FIRST
	// verbs that send to the display firmware. With navi48-dmubcmd absent each returns N48DR_CMD_OFF and touches nothing. dmubsend needs bind() (only with the latch ON; its one register write, DMCUB_INBOX1_WPTR, goes through the DCN write allowlist).
	if (action == N48DM_ACT_SEND || action == N48DM_ACT_MODE || action == N48DM_ACT_CTX) {
		uint64_t v[13] = { 0 };
		if (action == N48DM_ACT_SEND && n48dcn::dmubCmdLatchedOn()) (void)n48dcn::bind(this);   // (F4) the latch FIRST - OFF must touch nothing (bind() allocates a lock, reads registers, sets gDcn.armed)
		const uint32_t st = action == N48DM_ACT_SEND ? n48dcn::dmubSend(argScalar, v, 13) : action == N48DM_ACT_MODE ? n48dcn::dmubMode(argScalar, v, 13) : n48dcn::dmubCtx(argScalar, v, 13);
		N48LOG("accel-experiment: %s %#llx -> status %u (%s)", action == N48DM_ACT_SEND ? "dmubsend" : action == N48DM_ACT_MODE ? "dmubmode" : "dmubctx", (unsigned long long)argScalar, st, n48dr_status_name(st));
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	if (action == 88) {
		uint64_t v[13] = { 0 };
		const uint32_t st = n48disp::verb_args_ok(action, argScalar) ? navi48_agdc_native_control(argScalar, v, 13) : (uint32_t)n48agdc::kBadArg;
		N48LOG("accel-experiment: pipeagdc %llu -> status %u (%s)", (unsigned long long)argScalar, st, n48agdc::status_name(st));
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return st == n48agdc::kBadArg ? kIOReturnBadArgument : kIOReturnSuccess;
	}
	// action 99 (0.0.633; boot-arg navi48-metal-disp=1 only, like 91): `scdcread <line> <off> [len]` - READ-ONLY SCDC status read from the HDMI sink over the DC_I2C engine, the same engine sequence and containment as ddcread
	// (dcn/navi48_dispread_flow.h i2c_xfer; the only bus write is the 1-byte register offset). Served by n48dcn::scdcRead (dcn/navi48_dcn.cpp).
	// action 109 (0.0.665; the same latch as 83..90): `ufclear <0|2|both> [dry]` - the ODM0 / ODM2 sticky OPTC underflow flag cleared ONCE (dcn/navi48_ufclear_pure.h), so a read-only watch can time
	// the next underflow. Writes only OPTC_UNDERFLOW_CLEAR, through the verb's guard and then the DCN allowlist; refused while disp2 or a mode trial runs, and unless the main is the saved 4K60. v[] = n48uf::fill.
	if (action == n48disp::kActUfClear) {
		uint64_t v[13] = { 0 };
		uint32_t st;
		if (!n48disp::verb_args_ok(action, argScalar)) {
			st = n48uf::kBadArg;
			v[0] = st;
		} else {
			(void)n48dcn::bind(this);
			st = n48dcn::ufClear(argScalar, v, 13);
		}
		N48LOG("accel-experiment: ufclear %#llx -> status %u (%s)", (unsigned long long)argScalar, st, n48uf::status_name(st));
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return st == n48uf::kBadArg ? kIOReturnBadArgument : kIOReturnSuccess;
	}
	if (action == N48DR_ACT_SCDCREAD) {
		uint64_t v[13] = { 0 };
		uint32_t st;
		if (!n48disp::verb_args_ok(action, argScalar)) {
			st = N48DR_BAD_ARG;
			v[0] = st;
		} else {
			(void)n48dcn::bind(this);
			st = n48dcn::scdcRead(argScalar, v, 13);
		}
		N48LOG("accel-experiment: scdcread %#llx -> status %u (%s)", (unsigned long long)argScalar, st, n48dr_status_name(st));
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	// action 98 (0.0.631, stage M4d; boot-arg navi48-metal-disp=1 for the admission AND boot-arg navi48-disp2=1 inside the verb): `disp2 timing|connect|off|status` (dcn/navi48_disp2.h) - OTG1 / ODM1 / OPP1 / DPG1 and DIG2's
	// front end for a test pattern on the HDMI display PHY C drives (the DMUB's `pclk otg1-on` / `phyc enable` first). With navi48-disp2 absent it returns N48D2_OFF and touches nothing (no bind, no read).
	if (action == N48D2_ACT) {
		uint64_t v[13] = { 0 };
		if (n48dcn::disp2LatchedOn()) (void)n48dcn::bind(this);   // the latch FIRST - OFF must touch nothing (bind() allocates a lock, reads registers, sets gDcn.armed)
		const uint32_t st = n48dcn::disp2(argScalar, v, 13, &gBringup);   // &gBringup = the VRAM allocator the monitor B plane's two buffers come from (amdgpu::n1c_d2_alloc)
		N48LOG("accel-experiment: disp2 %#llx -> status %u (%s)", (unsigned long long)argScalar, st, n48d2_status_name(st));
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	// action 105 (0.0.652, multi-monitor stage M5; boot-arg navi48-metal-disp=1 for the admission AND boot-arg navi48-fb2=1 inside the verb): `fbpublish 2` (the monitor B) / `fbpublish 1` (the monitor A, 0.0.658) - after `disp2 plane N` / `show N` / `fbhold N` (the plane HELD, the pair pinned), build the
	// IMMUTABLE snapshot (the live gates re-read, the monitor B's EDID over DDC line 3, the aperture) and publish Navi48DisplayNub (Navi48DisplayIndex 1) under the GPU's PCI device: the aux kext's Navi48Framebuffer matches it. Refuses with a named status
	// (n48fb::Status) and no register read when the plane is not held, a pipe is adopted, a WindowServer native session is open, or a nub already exists; WRITES NO REGISTER but the DC_I2C engine's (the EDID read, as `accel ddcread`).
	// There is NO withdraw in M5: a reboot is the only way back. Served by Navi48DisplayNub.cpp (decisions: amd/native_fb_pure.h).
	if (action == n48disp::kActFbPublish) {
		uint64_t v[13] = { 0 };
		const uint32_t st = Navi48DisplayNub::publishVerb(this, argScalar, v, 13);
		N48LOG("accel-experiment: fbpublish %llu -> status %u (%s)", (unsigned long long)argScalar, st, n48fb::status_name(st));
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	if (action == 78) {
		uint64_t v[13] = { 0 };
		const uint32_t st = n48fbname::control(argScalar, v, 13);
		N48LOG("accel-experiment: fbname %llu -> status %u", (unsigned long long)argScalar, st);
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	// `dcnflip 1002..1240` is flip mode's UNARMED A/B test of N = arg - 1000 flips
	// (navi48_fm_test; PC T-F1), and dcnflip's own pattern flip (1..30) is REFUSED while flip mode (switch 74) is ON: both would
	// program HUBP0. `dcnflip 0` (the restore of dcnflip's own pattern) is unchanged.
	if (action == 76 && n48_fm_test_n(argScalar) != 0u) {
		uint64_t v[13] = { 0 };
		const uint32_t st = navi48_fm_test(n48_fm_test_n(argScalar), v, 13);
		N48LOG("accel-experiment: dcnflip %llu (flip mode's A/B test) -> status %u", (unsigned long long)argScalar, st);
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	if (action == 76 && argScalar != 0u && navi48_fm_on()) {
		N48LOG("accel-experiment: dcnflip %llu REFUSED - flip mode (switch 74) is ON and owns HUBP0's address; `gfxneuter 586` "
		       "turns it OFF (restoring A)", (unsigned long long)argScalar);
		if (outExtra) { outExtra[0] = 0; outExtra[1] = 0x70u; }
		return kIOReturnSuccess;
	}
	if (action == 74 || action == 75 || action == 76 || action == 77) {
		(void)n48dcn::bind(this);
		uint64_t v[13] = { 0 };
		const uint32_t st = action == 74 ? n48dcn::state(argScalar, v, 13)
		                  : action == 75 ? n48dcn::vbl(argScalar, v, 13)
		                  : action == 76 ? n48dcn::flip(argScalar, v, 13)
		                                 : n48dcn::mode(argScalar, v, 13);
		N48LOG("accel-experiment: %s %llu -> status %u",
		       action == 74 ? "dcnstate" : action == 75 ? "dcnvbl"
		       : action == 76 ? "dcnflip" : "dcnmode",
		       (unsigned long long)argScalar, st);
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	if (action == 81) {
		uint64_t v[13] = { 0 };
		const uint32_t st = navi48_ucprobe_control(argScalar, v, 13);
		N48LOG("accel-experiment: ucprobe %llu -> status %u (0 ok, 1 no accelerator vtable, 2 slide, "
		       "3 slot 239 is not newUserClient, 5 bad argument); clients minted %llu, display-pipe clients "
		       "seen %llu patched %llu, externalMethod calls %llu, sel4 %llu sel8 %llu, selector bitmask %#llx",
		       (unsigned long long)argScalar, st, (unsigned long long)(v[3] & 0xffffffffull),
		       (unsigned long long)(v[5] & 0xffffffffull), (unsigned long long)(v[5] >> 32),
		       (unsigned long long)v[7], (unsigned long long)(v[8] & 0xffffffffull),
		       (unsigned long long)(v[8] >> 32), (unsigned long long)v[9]);
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	if (action == 80) {
		uint64_t v[13] = { 0 };
		const uint32_t st = navi48_cqprobe_control(argScalar, v, 13);
		N48LOG("accel-experiment: cqprobe -> status %u (0 ok, 1 no accelerator)", st);
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	if (action == 79) {
		uint64_t v[13] = { 0 };
		const uint32_t st = navi48_agdc_hold_control(argScalar, v, 13);
		N48LOG("accel-experiment: agdchold %llu -> status %u (0 ok, 13 above the ceiling)",
		       (unsigned long long)argScalar, st);
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	if (action >= 66 && action <= 73) {
		uint64_t v[13] = { 0 };
		const uint32_t st = action == 66 ? navi48_pipeguard_control(argScalar, v, 13)
		                  : action == 67 ? navi48_agdc_control(argScalar, v, 13)
		                  : action == 68 ? navi48_fbbench(argScalar, v, 13)
		                  : action == 69 ? navi48_fbwc_control(argScalar, v, 13)
		                  : action == 70 ? navi48_pipeshim_control(argScalar, v, 13)
		                  : action == 71 ? navi48_pipemode_control(argScalar, v, 13)
		                  : action == 72 ? navi48_emcensus_control(argScalar, v, 13)
		                                 : navi48_routea_control(argScalar, v, 13);
		N48LOG("accel-experiment: %s %llu -> status %u", action == 66 ? "pipeguard" : action == 67 ? "agdc" : action == 68 ? "fbbench"
		       : action == 69 ? "fbwc" : action == 70 ? "pipeshim" : action == 71 ? "pipemode" : action == 72 ? "emcensus" : "routea",
		       (unsigned long long)argScalar, st);
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	if (action == 63) {
		uint64_t v[13] = { 0 };
		const uint32_t st = navi48_ctx2d_calls(v, 13);
		N48LOG("accel-experiment: finishread -> hook %u; finish %llu returned %llu; WindowServer finish %llu returned %llu",
		       st, (unsigned long long)v[2], (unsigned long long)v[3], (unsigned long long)v[6], (unsigned long long)v[7]);
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	// action 65 — `gfxprobe [1|2]`: the copy-back probe - fills SecurityAgent's last VRAM drawable of each
	//   captured submission with magenta (needs `gfxcapture 1`). 1 arms, 2 disarms, 0 reads. out[0..12] as hw_hook_gfx_probe.
	if (action == 65) {
		uint64_t v[13] = { 0 };
		const uint32_t st = n48::hw_hook_gfx_probe(argScalar, v, 13);
		N48LOG("accel-experiment: gfxprobe %llu -> status %u armed %llu considered %llu filled %llu refused plan %llu page %llu window %llu",
		       (unsigned long long)argScalar, st, (unsigned long long)v[0], (unsigned long long)v[1], (unsigned long long)v[2],
		       (unsigned long long)v[3], (unsigned long long)v[4], (unsigned long long)v[5]);
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return st ? kIOReturnNotReady : kIOReturnSuccess;
	}
	// action 64 — `gfxcapture [1|2]`: READ-ONLY capture of every submission at the source hook (needs the
	//   neuter's hook installed: `gfxneuter 1` first) into the binary capture ring, streamed by `navi48test capstream`. 1 arms,
	//   2 disarms, 0 reads. out[0..12] as hw_hook_gfx_capture.
	if (action == 64) {
		uint64_t v[13] = { 0 };
		const uint32_t st = n48::hw_hook_gfx_capture(argScalar, v, 13);
		N48LOG("accel-experiment: gfxcapture %llu -> status %u armed %llu seen %llu full %llu IBs %llu regions %llu programs %llu dropped %llu",
		       (unsigned long long)argScalar, st, (unsigned long long)v[0], (unsigned long long)v[1], (unsigned long long)v[2],
		       (unsigned long long)v[3], (unsigned long long)v[4], (unsigned long long)v[6], (unsigned long long)v[11]);
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return st ? kIOReturnNoMemory : kIOReturnSuccess;
	}
	if (action == 62) {
		uint64_t v[13] = { 0 };
		const uint32_t st = n48::hw_hook_gfx_neuter(argScalar, v, 13);
		N48LOG("accel-experiment: gfxneuter %llu -> status %u (0 ok, 1 arming refused); armed %llu, frames %llu, IBs NOPed %llu, "
		       "mismatches %llu", (unsigned long long)argScalar, st, (unsigned long long)v[0], (unsigned long long)v[1],
		       (unsigned long long)v[2], (unsigned long long)v[3]);
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	if (action == 59) {
		uint64_t v[13] = { 0 };
		const uint32_t st = navi48_flushhook_control(argScalar, v, 13);
		N48LOG("accel-experiment: flushhook %llu -> status %u, mode %llu", (unsigned long long)argScalar, st,
		       (unsigned long long)v[1]);
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	if (action == 60) {
		uint64_t v[13] = { 0 };
		const uint32_t st = navi48_scanout_control(argScalar, v, 13);
		N48LOG("accel-experiment: scanout %llu -> status %u", (unsigned long long)argScalar, st);
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	// action 82 — `sdmadcc [0|1|2]`: the SDMA0_DCC_CNTL
	// no-PTE read-decompression / write-compression set and restore. 0 reads SDMA0 and SDMA1 raw and decoded,
	// 1 captures-then-clears the eight *_COMP_EN_n bits on SDMA0 only, 2 restores the captured value; any other
	// argument, and 2 before a capture, is REFUSED. SDMA1 is never written. Defined above.
	if (action == 82) {
		uint64_t v[13] = { 0 };
		const uint32_t st = navi48_sdmadcc_control(argScalar, v, 13);
		N48LOG("accel-experiment: sdmadcc %llu -> status %u (0 ok, 1 bad argument, 2 no context, 3 no GC base, "
		       "4 read-back mismatch)", (unsigned long long)argScalar, st);
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	if (action == 58) {
		uint64_t v[13] = { 0 };
		const uint32_t st = n48::hw_hook_drain_state(v, 13);
		N48LOG("accel-experiment: drain — state %u, submissions %llu, IBs %llu (translated %llu, refused %llu), "
		       "polls neutered %llu, max latency %llu us", st, (unsigned long long)v[1], (unsigned long long)v[2],
		       (unsigned long long)v[3], (unsigned long long)v[4], (unsigned long long)v[7],
		       (unsigned long long)v[11]);
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	if (action == 57) {
		uint64_t v[10] = { 0 };
		const uint32_t verdict = navi48_pairing_control(argScalar, v, 10);
		N48LOG("accel-experiment: pairing %llu — verdict %u (%s); decided %llu, source %llu (%s), "
		       "stamped %llu, withdrawn %llu, withdraw reason %llu",
		       (unsigned long long)argScalar, verdict, n48_pairing_verdict_name(verdict),
		       (unsigned long long)v[4], (unsigned long long)v[5],
		       v[4] ? n48_pairing_source_name((uint32_t)v[5]) : "not decided yet",
		       (unsigned long long)v[6], (unsigned long long)v[7], (unsigned long long)v[8]);
		if (outExtra)
			for (unsigned i = 0; i < 10 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return verdict == kPairingVerdictBadArg ? kIOReturnBadArgument : kIOReturnSuccess;
	}
	if (action == 50) {
		if (argScalar) {
			if (accelExperimentFired) {
				N48LOG("accel-experiment: bootchain mode %#llx REFUSED — the accelerator has "
				       "already fired this boot, so the chain's arming point is past. Set the "
				       "mode BEFORE `fire`, or use the boot-arg navi48-boot-chain.",
				       (unsigned long long)argScalar);
				return kIOReturnNotReady;
			}
			n48::hw_hook_boot_chain_configure((uint32_t)argScalar);
			N48LOG("accel-experiment: bootchain mode set to %#llx by verb (bit0 accelerator-start "
			       "chain, bit1 submission takeover); it arms at the accelerator-started callback",
			       (unsigned long long)argScalar);
			setProperty("Navi48,BootChainMode", static_cast<uint64_t>(argScalar), 32);
		}
		uint64_t v[13] = { 0 };
		const uint32_t st = n48::hw_hook_boot_chain_state(v, 13);
		static const char *sn[] = { "idle (not armed)", "RUNNING", "DONE", "FAILED" };
		N48LOG("accel-experiment: bootchain — state %u (%s), mode %#llx, failedAt %llu, %llu ms",
		       st, sn[st <= 3 ? st : 0], (unsigned long long)v[1],
		       (unsigned long long)v[2], (unsigned long long)v[8]);
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	// action 49 — `eopbridge [1|2]` (0.0.235, MILESTONE 3 step 1).
	//   Arms the IH -> Apple completion bridge for this boot: an end-of-pipe IH
	//   entry (src 181) then calls Apple's OWN AMDSWScheduler::checkTimestamps
	//   for every channel with work outstanding, so a command buffer retires
	//   with no client blocked in waitUntilCompleted and no forced `runcheckts`.
	//   This is the gap addendum 2 measured: Apple's traffic raises no
	//   interrupts on our stack because we own the MSI and the IH ring, so
	//   Apple's own timeStampInterruptCallback is never reached.
	//   Nothing is fabricated — it is the identical call action 26 makes.
	//   1 arms, 2 disarms, anything else reads the counters. Needs `fire`,
	//   because the scheduler is resolved through Apple's live objects.
	if (action == 49) {
		if (!accelExperimentFired) {
			N48LOG("accel-experiment: eopbridge refused — fire the experiment first");
			return kIOReturnNotReady;
		}
		uint64_t v[13] = { 0 };
		const uint32_t n = n48::hw_hook_eop_bridge_control((uint32_t)argScalar, v, 13);
		N48LOG("accel-experiment: eopbridge — %s (entries %llu, calls %llu, retired %llu, "
		       "skipped %llu, refused %llu)", n ? "ARMED" : "not armed",
		       (unsigned long long)v[1], (unsigned long long)v[2], (unsigned long long)v[4],
		       (unsigned long long)v[3], (unsigned long long)v[5]);
		if (outExtra)
			for (unsigned i = 0; i < 13 && i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	if (action == 32) {
		const uint32_t n = n48::hw_hook_set_virtual_space();
		N48LOG("accel-experiment: setvspace — %s",
		       n ? "descriptor INSTALLED, mem+0x98 set" : "refused, or still clear");
		if (outInstalled) *outInstalled = n;
		return kIOReturnSuccess;
	}
	// action 31 —: run GFX10PM4Engine::powerUp so doStart fills engine+0x340.
	// action 33 —: enable the KIQ ring (GFX10ComputeRing::enable).
	// action 34 — route 1: arm the KIQ stamp poller. submitKIQFrame passes
	//   the POST-INCREMENT value of chan+0x80 to waitForHwStamp (0xbe18970 incl,
	//   0xbe18991 reload), which returns true once stamp - chan+0x84 <= 0
	//   (0xbe08852 / 0xbe088e0). 0.0.176 does NOT write chan+0x84 to get there:
	//   Apple's checkForTimestampUpdate -> timestampUpdated PATH B (0xbe08551)
	//   overwrites +0x84 from the write-back dword, which is what erased 0.0.175's
	//   store. It writes *[chan+0xc0] instead — the dword the GPU would have
	//   written — against a BASELINE taken at arm time, and only falls back to a
	//   direct +0x84 write, logged as such, after 300 ms without propagation.
	//   It runs on its own kernel thread because action 31 blocks for 5 s.
	// action 35 — read-only: the same channel state, the poller's full record
	//   (baseline, fires, fallbacks, propagation time) and a dump of the KIQ ring,
	//   which is how the result is read AFTER pm4powerup returns.
	if (action == 34 || action == 35) {
		n48::KiqStampInfo info {};
		const uint32_t n = (action == 34) ? n48::hw_hook_kiq_stamp(&info)
		                                  : n48::hw_hook_kiq_chan_state(&info);
		N48LOG("accel-experiment: %s — %s", action == 34 ? "kiqstamp" : "kiqchan",
		       n ? (action == 34 ? "poller ARMED" : "channel dumped")
		         : "refused (identity check failed, or already armed)");
		// Deliberately NOT overwriting outInstalled: navi48test prints it as
		// "hook installed", and a refusal here says nothing about the TTL hook.
		// Rule 5 — never print a label the run's own output could contradict.
		// The armed/refused answer rides in outExtra[0].
		// 13 extras, which is every scalar slot the ABI has
		// (scalarOutput[3..15]). Keep this list and navi48test's out[] indices in
		// lockstep — they are numbered by position, with nothing checking them.
		if (outExtra) {
			outExtra[0]  = n;
			outExtra[1]  = info.chan;
			outExtra[2]  = info.id;
			outExtra[3]  = info.submitted;
			outExtra[4]  = info.completed;
			outExtra[5]  = info.pollState;    // low byte state, bit 8 = PATH B
			outExtra[6]  = info.baseline;
			outExtra[7]  = info.fires;
			outExtra[8]  = info.fallbacks;
			outExtra[9]  = info.lastWritten;
			outExtra[10] = info.lastPropMs;   // 0xFFFFFFFF = never propagated
			outExtra[11] = info.wbPtr;
			outExtra[12] = info.wbValue;
		}
		return kIOReturnSuccess;
	}
	// action 36 — `gfxmap`, the first increment of route 2. It SUPERSEDES
	//   kiqstamp for a boot (they share the arm-once CAS, so the second one
	//   refuses): the same 32-dword KIQ frames, but decoded rather than merely
	//   counted. On MAP_QUEUES with engine_sel 4 it PTE-checks Apple's ring,
	//   HDP-flushes, MES REMOVE_QUEUEs our kernel GFX queue off GFX pipe0/queue0,
	//   builds a v12_gfx_mqd for APPLE'S ring in our MQD buffer, MES ADD_QUEUEs
	//   it with map_legacy_kq, and only then reads CP_GFX_HQD_ACTIVE / CP_RB0_RPTR
	//   / CP_RB0_WPTR back to decide whether doStart's 0xbe24357 gate may see the
	//   truth. Until it does, hook_regRead answers a live-zero CP_RB0_RPTR with 1
	//   so the gate FAILS and doStart unwinds through the bounded doStop path.
	// action 37 — `gfxstate`, read-only: the emulator's record, the live gate
	//   registers read through our own MMIO path, Apple's GFX ring header and
	//   content, and the wptr/rptr write-backs whose ADVANCE is the proof the CP
	//   consumed Apple's ring.
	if (action == 36 || action == 37) {
		n48::GfxMapInfo g {};
		const uint32_t n = (action == 36) ? n48::hw_hook_gfx_map(&g)
		                                  : n48::hw_hook_gfx_state(&g);
		N48LOG("accel-experiment: %s — %s", action == 36 ? "gfxmap" : "gfxstate",
		       n ? (action == 36 ? "emulator ARMED (gate shadow ON)" : "state read")
		         : "refused (identity check failed, or an emulator is already live)");
		// Same discipline as 34/35: outInstalled means "the TTL hook is
		// installed" and a refusal here says nothing about that, so it is left
		// alone. 13 extras is the whole ABI budget (scalarOutput[3..15]); keep
		// this list and navi48test's out[] indices in lockstep.
		if (outExtra) {
			outExtra[0]  = n;
			outExtra[1]  = (uint64_t)g.armed | ((uint64_t)g.proceed << 1) |
			               ((uint64_t)g.gateShadows << 8);
			outExtra[2]  = g.frames;
			outExtra[3]  = g.stamps;
			outExtra[4]  = g.refusals;
			outExtra[5]  = g.mapResult;
			outExtra[6]  = g.failStep;
			outExtra[7]  = ((uint64_t)g.addKr << 32) | (uint32_t)g.removeKr;
			outExtra[8]  = g.mqdGpu;
			outExtra[9]  = g.doorbell;
			outExtra[10] = ((uint64_t)g.regWptrHi << 32) | g.regWptr;
			outExtra[11] = ((uint64_t)g.regActive << 32) | g.regRptr;
			outExtra[12] = ((uint64_t)g.appleRingWptr << 32) | g.regCntl;
		}
		return kIOReturnSuccess;
	}
	// action 38 — `sdmamap`, the SDMA counterpart of `gfxmap` (design memo
	//   notes/re/sdma-takeover-design.md). It reads Apple's chan-14 SDMA ring,
	//   PTE-checks every page of it and of its write-back frame, HDP-flushes,
	//   programs SDMA0 QUEUE1 (RB_ENABLE=0 -> verify the read-back -> RB_ENABLE=1)
	//   with APPLE'S write-back addresses and doorbell dword 0x202, and rewrites
	//   ring->0xc0 to the real BAR2 doorbell — only if that pointer is still
	//   exactly the private word our own TTL slot 36 handed out for (10,1).
	//   Our SDMA0 QUEUE0 is NOT torn down: it stays live as the control.
	// action 39 — `sdmastate`, read-only: the QUEUE1 register block, Apple's ring
	//   header, the wptr write-back / rptr report / FENCE dwords, and a decode of
	//   the ring's first min(wptr, 128) dwords.
	if (action == 38 || action == 39) {
		if (!accelExperimentFired) {
			N48LOG("accel-experiment: %s refused — fire the experiment first",
			       action == 38 ? "sdmamap" : "sdmastate");
			return kIOReturnNotReady;
		}
		n48::SdmaMapInfo s {};
		const uint32_t n = (action == 38) ? n48::hw_hook_sdma_map(&s)
		                                  : n48::hw_hook_sdma_state(&s);
		N48LOG("accel-experiment: %s — %s", action == 38 ? "sdmamap" : "sdmastate",
		       n ? (action == 38 ? "SDMA0 QUEUE1 ARMED on Apple's ring" : "state read")
		         : "refused (see the REFUSING line above for which step)");
		// Same discipline as 34/35 and 36/37: outInstalled means "the TTL hook is
		// installed" and is left alone. 13 extras is the whole ABI budget
		// (scalarOutput[3..15]); keep this list and navi48test's out[] in lockstep.
		if (outExtra) {
			outExtra[0]  = n;
			outExtra[1]  = (uint64_t)s.armed | ((uint64_t)s.q1TestResult << 8) |
			               ((uint64_t)s.mappedCount << 16) |
			               ((uint64_t)s.unmappedCount << 24);
			outExtra[2]  = s.mapResult;
			outExtra[3]  = s.failStep;
			outExtra[4]  = s.doorbell;
			outExtra[5]  = s.ringGpu;
			outExtra[6]  = ((uint64_t)s.ringWptr << 32) | s.ringDwords;
			outExtra[7]  = s.rptrReport;
			outExtra[8]  = s.wptrWb;
			outExtra[9]  = ((uint64_t)s.regWptr << 32) | s.regRptr;
			outExtra[10] = ((uint64_t)s.regDoorbell << 32) | s.regCntl;
			outExtra[11] = ((uint64_t)s.regDoorbellOff << 32) | s.fenceValue;
			outExtra[12] = s.newDoorbellPtr ? s.newDoorbellPtr : s.oldDoorbellPtr;
		}
		return kIOReturnSuccess;
	}
	// action 40 — `faultclear`: pulse GCVM_L2_PROTECTION_FAULT_CNTL
	//   bit 0 so the first-fault-latched status belongs to the NEXT dispatch,
	//   printing the word it discards. Run it immediately before the measurement.
	// action 41 — `vmstate`, read-only: GCVM_CONTEXT2 (Apple's VMID 2)
	//   CNTL/BASE/START/END, the latched fault status decoded field by field, and
	//   four entries of Apple's page-table arena read through MM_INDEX.
	// Neither needs `fire`: they read hardware registers and VRAM, not Apple's
	// objects, so they are useful on a boot where the experiment never ran.
	if (action == 40 || action == 41) {
		const uint32_t n = (action == 40) ? n48::hw_hook_vm_fault_clear()
		                                  : n48::hw_hook_vm_arena_state();
		N48LOG("accel-experiment: %s — %s", action == 40 ? "faultclear" : "vmstate",
		       n ? (action == 40 ? (n == 1 ? "fault status CLEARED (reads 0)"
		                                   : "cleared, but a fault re-latched at once")
		                         : "state read")
		         : "refused (see the REFUSING line above)");
		if (outExtra) outExtra[0] = n;
		return kIOReturnSuccess;
	}
	// action 42 — `vmib`, read-only and writes nothing anywhere.
	//   Software-walks Apple's VMID-2 page table for argScalar (0 = the blit
	//   IB at VA 0x4000a0000), prints every entry decoded, then reads 0x80 dwords
	//   of the page it lands on — through an IOMemoryDescriptor when the leaf has
	//   SYSTEM set, through MM_INDEX when it is VRAM — and decodes them as TYPE3
	//   PM4. Also logs CP_STAT/GRBM_STATUS/CP_RB0_RPTR and the CP IB registers.
	//   Like 40/41 it needs no `fire`: it touches registers and memory, not
	//   Apple's objects.
	if (action == 42) {
		uint64_t phys = 0;
		uint32_t first = 0, cpStat = 0;
		const uint32_t n = n48::hw_hook_vm_ib_dump(argScalar, &phys, &first, &cpStat);
		static const char *why[] = { "refused (see the REFUSING line above)",
		                             "root PDE not valid", "L1 entry not valid",
		                             "leaf entry not valid", "the page could not be read",
		                             "dumped from VRAM", "dumped from a HOST page" };
		N48LOG("accel-experiment: vmib — %s", why[n <= 6 ? n : 0]);
		if (outExtra) {
			outExtra[0] = n;
			outExtra[1] = phys;
			outExtra[2] = first;
			outExtra[3] = cpStat;
		}
		return kIOReturnSuccess;
	}
	// action 43 — `ringib [chan]`, read-only and writes nothing
	//   anywhere. Decodes ONE Apple channel's SDMA ring packet by packet
	//   (COND_EXE / INDIRECT_BUFFER / FENCE / TRAP / COPY / WRITE / CONST_FILL /
	//   PTEPDE / POLL_REGMEM / REG_WRITE) and then dumps and decodes every
	//   INDIRECT_BUFFER it references, read through our GART.'s open
	//   question: what is in chan 13's three frames, and is the blit's shader
	//   upload a COPY_LINEAR in one of them? argScalar 0 means chan 14.
	if (action == 43) {
		if (!accelExperimentFired) {
			N48LOG("accel-experiment: ringib refused — fire the experiment first");
			return kIOReturnNotReady;
		}
		const uint32_t n = n48::hw_hook_ring_ib_dump(argScalar);
		N48LOG("accel-experiment: ringib — %s (%u indirect buffer(s) decoded)",
		       n ? "ring decoded" : "refused (see the REFUSING line above)",
		       n ? n - 1u : 0u);
		if (outExtra) {
			outExtra[0] = n;
			outExtra[1] = argScalar;
		}
		return kIOReturnSuccess;
	}
	// action 44 — `pagecopy [1]`. argScalar 1 ARMS the residency copy for
	//   this boot: Navi48AccelPeer's pageTexture hook then copies a sysmem ->
	//   AMDAccelVidMemory page-on into VRAM through the MM window and reads every
	//   dword back, instead of reporting success without copying (the skip, which
	//   stays in force for every other shape and for page-out). Any other argument
	//   only reads the counters. Needs navi48-skip-pagecopy=1 and `fire` (the hook is
	//   installed when Apple's accelerator starts). Results ride the out-scalars.
	if (action == 44) {
		uint64_t v[kAccelExtraScalars] = { 0 };
		const uint32_t st = navi48_pagecopy_control2((argScalar == 1 || argScalar == 2) ? (uint32_t)argScalar : 0u, v, kAccelExtraScalars);   // 2 also arms page-out
		N48LOG("accel-experiment: pagecopy — %s; %llu copied, %llu read-back mismatch(es), "
		       "%llu unhandled, %llu page-out(s)",
		       (st & 1) ? "residency copy ARMED"
		                : ((st & 2) ? "not armed" : "no skip-pagecopy hook (boot-arg off or refused)"),
		       (unsigned long long)v[1], (unsigned long long)v[4],
		       (unsigned long long)v[5], (unsigned long long)v[7]);
		if (outExtra)
			for (unsigned i = 0; i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	// action 45 — `flushdrop`. AN INSTRUMENT, never a fix: after
	//   xlatregs and before sdmamap it rewrites the EVENT_WRITE CS_PARTIAL_FLUSH that
	//   follows the compute DISPATCH_DIRECT in Apple's VMID-2 blit IB into two one-dword
	//   NOPs, so the ME can finish the IB while the waves stay stuck. The IB's host
	//   page comes from the PTEPDE entries still pending in Apple's SDMA IBs; the IB's
	//   identity is checked before the write. Results ride the out-scalars.
	if (action == 45) {
		if (!accelExperimentFired) {
			N48LOG("accel-experiment: flushdrop refused — fire the experiment first");
			return kIOReturnNotReady;
		}
		uint64_t v[kAccelExtraScalars] = { 0 };
		const uint32_t st = n48::hw_hook_blit_flush_drop(v, kAccelExtraScalars);
		static const char *why[] = { "refused (see the REFUSING line above), nothing written",
		                             "partial flush after the dispatch REWRITTEN to two NOPs, read back",
		                             "already rewritten, nothing to do",
		                             "written but the read-back MISMATCHED" };
		N48LOG("accel-experiment: flushdrop — %s", why[st <= 3 ? st : 0]);
		if (outExtra)
			for (unsigned i = 0; i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	// action 46 — `kernsub`. Substitute a gfx1201 blit kernel for
	//   Apple's Navi21 one at the residency copy's shader region (VRAM lastDst +
	//   0xfb00), guarded by an exact match on Apple's original bytes. argScalar 1
	//   arms it (and substitutes now if a copy has already run this boot); any
	//   other argument only reads the counters. Results ride the out-scalars.
	// argScalar selects the kernel — 1 blit_copy_gfx1201 (the copy),
	//   2 blit_diag_gfx1201 and 3 blit_diagmin_gfx1201 (INSTRUMENTS, section 328);
	// 4 blit_copy_offen_gfx1201 (the copy by byte offset, section 329);
	//   one mode per boot; 0 or anything else only reads the counters.
	if (action == 46) {
		uint64_t v[kAccelExtraScalars] = { 0 };
		const uint32_t mode = (argScalar >= 1 && argScalar <= 4) ? (uint32_t)argScalar : 0u;
		const uint32_t st = navi48_kernelsub_control(mode, v, kAccelExtraScalars);
		static const char *why[] = { "refused or read-only (see the log), nothing written",
		                             "gfx1201 kernel SUBSTITUTED, read back",
		                             "already substituted, nothing to do",
		                             "written but the read-back MISMATCHED" };
		N48LOG("accel-experiment: kernsub mode %u (armed mode %llu) — %s", mode,
		       (unsigned long long)v[8], why[st <= 3 ? st : 0]);
		if (outExtra)
			for (unsigned i = 0; i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	// action 51 — `shadercache [1|2]` (0.0.239, MILESTONE 3 step 2).
	//   Arms the hash-keyed substitution at the residency copy: every 0x100-grid slot of
	//   every copied resource is looked up in the embedded cache blob and, on a verified
	//   full-byte match, Apple's GFX10 code is replaced by our gfx1201 code. This is
	//   kernsub's seam with kernsub's exact-byte guard generalised to a keyed lookup, so
	//   it needs no hard-coded offset and no hard-coded shader. ORDERING IS NOT kernsub's:
	//   kernsub may be armed after the client has paged, because it re-substitutes at the
	//   copy's recorded destination; this path retains no Apple pointer and can only act
	//   while a copy runs, so it must be armed BEFORE the client pages its shaders —
	//   right after copyarm. Arming late is logged as such rather than silently doing
	//   nothing. 1 arms, 2 disarms, no argument reads the counters.
	// action 52 — `vmroots` (0.0.242, MILESTONE 3 step 4). READ-ONLY: it
	//   writes nothing into Apple's page tables or anywhere else, and reserves no VRAM.
	//   It is the boot asked for — which root indices are valid, whether the set
	//   moves across a client's life, whether a SECOND client gets a SECOND root table,
	//   and where a VRAM-backed ring region could be carved. argScalar non-zero also
	//   dumps the root page at that address, so a table seen in an earlier read can be
	//   re-read later in the same boot.
	if (action == 52) {
		uint64_t v[kAccelExtraScalars] = { 0 };
		const uint32_t st = n48::hw_hook_vm_root_dump(argScalar, v, kAccelExtraScalars);
		N48LOG("accel-experiment: vmroots — %s; live CONTEXT2 root %#llx; %llu valid root "
		       "entr(y/ies) in the first table (highest all-zero index %llu); %llu distinct "
		       "(context, root) pair(s); Apple arena [%#llx..%#llx); free tail %#llx + %#llx",
		       st ? "read" : "REFUSED (see the REFUSING line above)",
		       (unsigned long long)v[1], (unsigned long long)v[2], (unsigned long long)v[4],
		       (unsigned long long)v[5], (unsigned long long)v[8], (unsigned long long)v[9],
		       (unsigned long long)v[10], (unsigned long long)v[11]);
		if (outExtra)
			for (unsigned i = 0; i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	// action 53 — `ringmap [0|1]` (0.0.244, milestone 3 step 4, an earlier analysis
	//   increments (i) and (ii)). Reserve the VRAM tail region r80 measured free, build
	//   the kext-owned page-directory block and its 64 KiB leaves over the GE ring region,
	//   and verify the mapping with OUR OWN walker. It writes ONLY our own block, in VRAM
	//   outside vram_alloc_hi and below Apple's arena; Apple's root page is READ-ONLY here.
	//   The single root PDE write that would make the mapping live is increment (iii), held
	//   behind the adversarial review section 397 asks for, because r80 found Apple recycles
	//   a dead client's root page as an ordinary PTE page. 0 reserves and reports; 1 builds.
	if (action == 53) {
		uint64_t v[kAccelExtraScalars] = { 0 };
		const uint32_t st = n48::hw_hook_ring_map(argScalar, v, kAccelExtraScalars);
		N48LOG("accel-experiment: ringmap — %s; ring region vram+%#llx + %#llx; L1 block "
		       "vram+%#llx; %llu leaf entr(y/ies); %llu L1 entr(y/ies) written, %llu read-back "
		       "mismatch(es); %llu walk probe(s), %llu mismatch(es); ring VA %#llx; Apple's root "
		       "slot %llu reads %#llx and was NOT written",
		       st == 0 ? "REFUSED (see the REFUSING line above)"
		               : st == 1 ? "reserved, read-only (the L1 block was not written)"
		               : st == 2 ? "BUILT and VERIFIED" : "built, but a check MISMATCHED",
		       (unsigned long long)v[2], (unsigned long long)v[3], (unsigned long long)v[4],
		       (unsigned long long)v[5], (unsigned long long)v[6], (unsigned long long)v[7],
		       (unsigned long long)(v[8] >> 32), (unsigned long long)(v[8] & 0xFFFFFFFFull),
		       (unsigned long long)v[9], (unsigned long long)v[10], (unsigned long long)v[11]);
		if (outExtra)
			for (unsigned i = 0; i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	// action 54 — `vmctx` (0.0.247, milestone 3 step 4, the OBSERVE BOOT that
	//   notes/an internal review note section 7.1 requires before increment (iii)).
	//   READ-ONLY: neither this verb nor the VMM slot-40/41 hooks it reports on write
	//   anything - not Apple's page tables, not Apple's objects, not a register, not
	//   VRAM. Run it while a Metal client is alive: it reports the root page-table
	//   address read out of each context object that owns it, cross-checks the live
	//   value against the root Apple's CONTEXT2 register names, reads root[0] and
	//   root[511] of each live root, and reads GFXHUB engine 17's invalidation range.
	if (action == 54) {
		uint64_t v[kAccelExtraScalars] = { 0 };
		const uint32_t st = n48::hw_hook_vm_context_observe(argScalar, v, kAccelExtraScalars);
		N48LOG("accel-experiment: vmctx — %s; observe pair %s; %llu create(s), %llu release(s), "
		       "%llu live; root now %#llx / %#llx; Apple's CONTEXT2 root %#llx; %llu agree; "
		       "ENG17 range %08llx/%08llx; root[511] %#llx; %llu context(s) had a NON-ZERO root at "
		       "create. NOTHING was written.",
		       st ? "read" : "REFUSED (see the REFUSING line above)",
		       (v[0] & 1) ? "installed" : ((v[0] & 2) ? "REFUSED by the geometry check"
		                                             : "not installed"),
		       (unsigned long long)v[1], (unsigned long long)v[2], (unsigned long long)v[3],
		       (unsigned long long)v[4], (unsigned long long)v[5], (unsigned long long)v[6],
		       (unsigned long long)v[7],
		       (unsigned long long)(v[8] >> 32), (unsigned long long)(v[8] & 0xFFFFFFFFull),
		       (unsigned long long)v[9], (unsigned long long)(v[10] >> 32));
		if (outExtra)
			for (unsigned i = 0; i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	// action 55 — `rootwrite [0|1]` (0.0.250, milestone 3 step 4 increment (iii)).
	//   THE SINGLE 8-BYTE ROOT PDE WRITE: the first write this project has ever made
	//   into a live Apple VM page table. It points Apple's VMID-2 root slot 511
	//   (VA 0x23F0000000) at the kext-owned L1 block `ringmap` built, which is what
	//   finally makes our GE ring mapping live after six boots of it being inert.
	//   NO ARGUMENT REPORTS ONLY - it evaluates guards G1..G6 against the live state
	//   and says what would happen, writing nothing. 1 performs the write, and only
	//   if all six guards pass. Each guard refuses rather than proceeds, and the
	//   guard predicate is the same code the host test drives through every refusal
	//   path (src/navi48-bringup/tests/rootwrite_guards_test.cpp), because G1, G2 and
	//   G3 fail SILENTLY and OFF-TARGET and a passing hardware run cannot prove them.
	//   The withdrawal is not here: it runs on Apple's own teardown path, in the
	//   AMDHWVMContext::pageOffPD hook, at the last instant the page is still ours.
	// 56 = rearmdrain (0.0.261,). The trace in
	//   notes/re/review-vmid2-teardown.md found that NOTHING tears VMID 2 down:
	//   prepareVmBlockForUpdate queues a clearWithDMA of the freshly allocated root block
	//   inside the very mapVA call our arm writes in, and OUR sdmamap drain is what
	//   executes it. So the entry is wiped by a packet Apple queued before we armed, and
	//   the fix is to re-assert it AFTER the drain. It reuses rootwrite_arm_context - the
	//   one write path, all six guards - and adds no write machinery. It also runs
	//   instrument D: an UNFILTERED dump of every pending packet touching the root page,
	//   with a positive control. Argument 0 REPORTS ONLY; 1 performs the re-arm.
	if (action == 56) {
		uint64_t v[kAccelExtraScalars] = { 0 };
		const uint32_t st = n48::hw_hook_rearm_after_drain(argScalar, v, kAccelExtraScalars);
		N48LOG("accel-experiment: rearmdrain — %s; refusal reason %llu; root[511] after the "
		       "drain %#llx; armed root %#llx; CONTEXT2 root %#llx; packets touching the root "
		       "page %llu (positive control: %llu PTEPDE at root[0]); %llu packet(s) walked, "
		       "%llu IB(s) stopped on an unknown stride; %llu with no memory destination, %llu "
		       "addressed elsewhere; read back %#llx; fault status %#llx",
		       st == 0 ? "REFUSED (nothing was written)"
		               : st == 1 ? "REPORT ONLY (nothing was written)"
		               : st == 2 ? "RE-ARMED and verified"
		                         : "RE-ARMED but a read-back MISMATCHED",
		       (unsigned long long)v[1], (unsigned long long)v[2],
		       (unsigned long long)v[3], (unsigned long long)v[4],
		       (unsigned long long)(v[5] >> 32), (unsigned long long)(v[5] & 0xFFFFFFFFull),
		       (unsigned long long)(v[6] >> 32), (unsigned long long)(v[6] & 0xFFFFFFFFull),
		       (unsigned long long)(v[7] >> 32), (unsigned long long)(v[7] & 0xFFFFFFFFull),
		       (unsigned long long)v[8], (unsigned long long)v[9]);
		if (outExtra)
			for (unsigned i = 0; i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	if (action == 55) {
		uint64_t v[kAccelExtraScalars] = { 0 };
		const uint32_t st = n48::hw_hook_root_write(argScalar, v, kAccelExtraScalars);
		N48LOG("accel-experiment: rootwrite — %s; guard refused %llu; root %#llx; wrote "
		       "%#llx, read back %#llx; slot 511 before %#llx; L1 block vram+%#llx; ring VA "
		       "%#llx; hdp/tlb %llu; fault status after %#llx; withdrawals %llu; pageOffPD "
		       "hooks %llu; fires %llu over %llu patched context(s)",
		       st == 0 ? "REFUSED (nothing was written)"
		               : st == 1 ? "REPORT ONLY (nothing was written)"
		               : st == 2 ? "WRITTEN and verified"
		                         : "WRITTEN but a read-back MISMATCHED",
		       (unsigned long long)v[1], (unsigned long long)v[2],
		       (unsigned long long)v[3], (unsigned long long)v[4],
		       (unsigned long long)v[5], (unsigned long long)v[6],
		       (unsigned long long)v[7], (unsigned long long)v[8],
		       (unsigned long long)v[9], (unsigned long long)v[10],
		       (unsigned long long)v[11], (unsigned long long)(v[12] >> 32),
		       (unsigned long long)(v[12] & 0xFFFFFFFFull));
		if (outExtra)
			for (unsigned i = 0; i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	if (action == 51) {
		uint64_t v[kAccelExtraScalars] = { 0 };
		// Mode 3 (arm + accept register adjustments) was added in 0.0.265 at
		// five of rule 10's six sites and MISSED HERE, so `accel shadercache 3` was clamped to 0 —
		// the read-only query — and r100 ran with the cache never armed, blob never opened, and
		// reported "0 resource(s) scanned" as though that were a measurement. This clamp is exactly
		// the "appears to run but does nothing" failure rule 10 names.
		const uint32_t mode = (argScalar >= 1 && argScalar <= 3) ? (uint32_t)argScalar : 0u;
		const uint32_t st = navi48_shadercache_control(mode, v, kAccelExtraScalars);
		N48LOG("accel-experiment: shadercache mode %u — state %#x (1 armed, 2 blob open, 4 residency "
		       "hook live, 8 adjustments accepted); %llu entr(y/ies), %llu resource(s) scanned, %llu "
		       "substituted, %llu read-back mismatch(es), %llu refused", mode, st,
		       (unsigned long long)v[1], (unsigned long long)v[2],
		       (unsigned long long)v[6], (unsigned long long)v[7],
		       (unsigned long long)(v[8] & 0xFFFFFFFFull));
		if (outExtra)
			for (unsigned i = 0; i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	// action 47 — `vmpage [va]`, read-only and writes nothing anywhere.
	//   vmib's walk of Apple's VMID-2 table for argScalar (0 = blit2's destination V#
	//   base 0x400004000), then the WHOLE 4 KiB page from offset 0: its nonzero lines
	//   logged, the blit_diag_gfx1201 records decoded (sentinels 0x600d600d /
	//   0x600d0b0b), with a planted-buffer self-test of the decoder as the positive
	//   control. Every result rides the out-scalars (rule 27: never only the log).
	if (action == 47) {
		uint64_t v[kAccelExtraScalars] = { 0 };
		const uint32_t n = n48::hw_hook_vm_page_scan(argScalar, v, kAccelExtraScalars);
		static const char *why[] = { "refused (see the REFUSING line above)",
		                             "root PDE not valid", "L1 entry not valid",
		                             "leaf entry not valid", "the page could not be read",
		                             "scanned a VRAM page", "scanned a HOST page" };
		N48LOG("accel-experiment: vmpage — %s; self-test %s; %llu nonzero dwords; "
		       "sentinel hits A %llu B %llu", why[n <= 6 ? n : 0], v[2] ? "ok" : "FAILED",
		       (unsigned long long)v[3], (unsigned long long)v[4], (unsigned long long)v[5]);
		if (outExtra)
			for (unsigned i = 0; i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	// action 48 — `renderxlat`: after xlatregs and BEFORE sdmamap, find Apple's render IB by content
	//   among the page-table leaves pending in its SDMA IBs (rule 65). argScalar low byte 0 = census + dump,
	//   3 = BLANK (instrument), 1 = translate in place; 0x100 seeds NGG; 2 is refused. Default: nothing runs.
	if (action == 48) {
		uint64_t v[kAccelExtraScalars] = { 0 };
		const uint32_t st = n48::hw_hook_render_xlat(argScalar, v, kAccelExtraScalars);
		N48LOG("accel-experiment: renderxlat arg %#llx — %s (self-test %llu, candidate VA %#llx, write status %llu, "
		       "out %llu dw, candidates %llu)", (unsigned long long)argScalar,
		       st == 5 ? "census" : st == 1 ? "WRITTEN" : st == 2 ? "already written" : st == 3 ? "read-back MISMATCH" : "REFUSED",
		       (unsigned long long)((v[1] >> 8) & 1), (unsigned long long)v[2], (unsigned long long)v[11] & 0xFFFF,
		       (unsigned long long)(v[11] >> 16) & 0xFFFF, (unsigned long long)v[5] & 0xFF);
		if (outExtra)
			for (unsigned i = 0; i < kAccelExtraScalars; i++) outExtra[i] = v[i];
		return kIOReturnSuccess;
	}
	if (action == 33) {
		const uint32_t n = n48::hw_hook_kiq_enable();
		N48LOG("accel-experiment: kiq-enable — %s",
		       n ? "KIQ ring ENABLED" : "refused, or still disabled");
		if (outInstalled) *outInstalled = n;
		return kIOReturnSuccess;
	}
	if (action == 31) {
		const uint32_t n = n48::hw_hook_pm4_power_up();
		N48LOG("accel-experiment: pm4-powerup — %s",
		       n ? "engine+0x340 POPULATED" : "refused, or still NULL");
		if (outInstalled) *outInstalled = n;
		//: the driver log hits capacity during powerUp (Apple's isDeviceValid
		// storm) and drops the closing lines, so carry the result back through an
		// out-scalar where no flood can erase it. navi48test prints out[2] as
		// "first unsupported slot" whenever it is >= 0.
		if (outFirstUnsupported) *outFirstUnsupported = (uint64_t)n;
		return kIOReturnSuccess;
	}
	if (action == 30) {
		const uint32_t n = n48::hw_hook_resume_scheduler();
		N48LOG("accel-experiment: resume — %s", n ? "scheduler RUNNING" : "refused or still paused");
		if (outInstalled) *outInstalled = n;
		return kIOReturnSuccess;
	}
	if (action == 29) {
		const bool ranP = navi48_sdma_srbm_probe(0x2046, 0xA5A50001u, 0x5A5A0002u, 0x5A5A0003u);
		N48LOG("accel-experiment: srbm-probe — %s", ranP ? "ran" : "refused");
		return ranP ? kIOReturnSuccess : kIOReturnNotReady;
	}
	if (action == 28) {
		if (!accelExperimentFired) {
			N48LOG("accel-experiment: xlat-regs refused — fire the experiment first");
			return kIOReturnNotReady;
		}
		const uint32_t n = n48::hw_hook_translate_gcvm_regs();
		N48LOG("accel-experiment: xlat-regs — %u operand(s) translated", n);
		if (outInstalled) *outInstalled = n;
		return kIOReturnSuccess;
	}
	if (action == 27) {
		// — run Apple's own retry pass (what timerCallback calls).
		const uint32_t n = n48::hw_hook_run_advance();
		N48LOG("accel-experiment: run-advance — %s", n ? "called" : "refused");
		if (outInstalled) *outInstalled = n;
		return kIOReturnSuccess;
	}
	if (action == 26) {
		// — run Apple's own retire pass once (nothing fabricated).
		const uint32_t n = n48::hw_hook_run_checktimestamps();
		N48LOG("accel-experiment: run-checkts — %s", n ? "called" : "refused");
		if (outInstalled) *outInstalled = n;
		return kIOReturnSuccess;
	}
	if (action == 25) {
		// — read-only: Apple's stamp TARGET vs the HARDWARE stamp.
		const uint32_t n = n48::hw_hook_stamp_gap();
		N48LOG("accel-experiment: stamp-gap — %s", n ? "measured" : "refused");
		if (outInstalled) *outInstalled = n;
		return kIOReturnSuccess;
	}
	if (action == 24) {
		// — call the sole writer of the stamp array (identity-checked).
		const uint32_t n = n48::hw_hook_signal_stamp();
		N48LOG("accel-experiment: signal-stamp — %s", n ? "called" : "refused");
		if (outInstalled) *outInstalled = n;
		return kIOReturnSuccess;
	}
	if (action == 23) {
		// — read-only dump of the stamp array waitForStamp resolves against.
		const uint32_t n = n48::hw_hook_stamp_state();
		N48LOG("accel-experiment: stamp-state — %s", n ? "dumped" : "refused");
		if (outInstalled) *outInstalled = n;
		return kIOReturnSuccess;
	}
	if (action == 22) {
		// — read-only dump of the scheduler's HW-channel slot for chan 14.
		const uint32_t n = n48::hw_hook_sched_state();
		N48LOG("accel-experiment: sched-state — %s", n ? "dumped" : "refused");
		if (outInstalled) *outInstalled = n;
		return kIOReturnSuccess;
	}
	if (action == 21) {
		// — register chan 14 so timestampUpdated reaches the retire loop.
		const uint32_t n = n48::hw_hook_bind_channel();
		N48LOG("accel-experiment: bind-channel — %s", n ? "bound" : "refused");
		if (outInstalled) *outInstalled = n;
		return kIOReturnSuccess;
	}
	if (action == 20) {
		// — call the reader Apple never calls. See hw_hook_signal_completion.
		const uint32_t n = n48::hw_hook_signal_completion();
		N48LOG("accel-experiment: signal-completion — %s",
		       n ? "timestampUpdated invoked" : "refused");
		if (outInstalled) *outInstalled = n;
		return kIOReturnSuccess;
	}
	if (action == 19) {
		if (!accelExperimentFired) {
			N48LOG("accel-experiment: poke-completion refused — fire first");
			return kIOReturnNotReady;
		}
		const uint32_t n = n48::hw_hook_poke_completion();
		N48LOG("accel-experiment: poke-completion — %s", n ? "done" : "refused");
		return n ? kIOReturnSuccess : kIOReturnNotReady;
	}
	// action 18 —: dump the completion dword Apple's scheduler polls.
	if (action == 18) {
		if (!accelExperimentFired) {
			N48LOG("accel-experiment: chan-state refused — fire the experiment first");
			return kIOReturnNotReady;
		}
		const uint32_t n = n48::hw_hook_dump_channel_completion();
		N48LOG("accel-experiment: chan-state — %u channel(s)", n);
		return n ? kIOReturnSuccess : kIOReturnNotReady;
	}
	// action 17 —: neuter the VM-flush ack poll that can never satisfy.
	if (action == 17) {
		if (!accelExperimentFired) {
			N48LOG("accel-experiment: poll-neuter refused — fire the experiment first");
			return kIOReturnNotReady;
		}
		const uint32_t n = n48::hw_hook_neuter_register_polls();
		N48LOG("accel-experiment: poll-neuter — %u poll(s) made always-true", n);
		return n ? kIOReturnSuccess : kIOReturnNotReady;
	}
	// action 16 —: open the COND_EXE gate Apple left clear.
	if (action == 16) {
		if (!accelExperimentFired) {
			N48LOG("accel-experiment: open-gate refused — fire the experiment first");
			return kIOReturnNotReady;
		}
		const uint32_t n = n48::hw_hook_open_cond_exec_gate();
		N48LOG("accel-experiment: open-gate — %s", n ? "gate open" : "refused");
		return n ? kIOReturnSuccess : kIOReturnNotReady;
	}
	// action 15 — read-only QUEUE1 register dump (does NOT reset the pointers).
	if (action == 15) {
		const bool ok = navi48_sdma_log_external_queue("peek");
		N48LOG("accel-experiment: queue-state — %s", ok ? "dumped" : "unavailable");
		return ok ? kIOReturnSuccess : kIOReturnNotReady;
	}
	// action 14 — read the COND_EXE gate and FENCE target. Read-only.
	if (action == 14) {
		if (!accelExperimentFired) {
			N48LOG("accel-experiment: ring-refs refused — fire the experiment first");
			return kIOReturnNotReady;
		}
		const uint32_t n = n48::hw_hook_dump_ring_refs();
		N48LOG("accel-experiment: ring-refs — %u reference(s) read", n);
		return n ? kIOReturnSuccess : kIOReturnNotReady;
	}
	// action 13 — THE LAST STEP: ring the doorbell. The engine fetches.
	if (action == 13) {
		if (!accelExperimentFired) {
			N48LOG("accel-experiment: ext-kick refused — fire the experiment first");
			return kIOReturnNotReady;
		}
		const uint32_t n = n48::hw_hook_kick_apple_queue();
		N48LOG("accel-experiment: ext-kick — %s", n ? "doorbell rung" : "refused");
		return n ? kIOReturnSuccess : kIOReturnNotReady;
	}
	// action 12 — step 3 FINAL: program the queue with RB_ENABLE=1.
	// This is the step where the GPU actually fetches and executes Apple's work.
	// Deliberately separate from action 8 so enabling is always an explicit act.
	if (action == 12) {
		if (!accelExperimentFired) {
			N48LOG("accel-experiment: program-queue(enabled) refused — fire first");
			return kIOReturnNotReady;
		}
		const uint32_t n = n48::hw_hook_program_apple_queue(/*enableRing=*/true);
		N48LOG("accel-experiment: program-queue ENABLED — %s",
		       n ? "RB_ENABLE=1" : "refused");
		return n ? kIOReturnSuccess : kIOReturnNotReady;
	}
	// action 11 —: rebase Apple's IB CONST_FILL destinations by fb_start.
	if (action == 11) {
		if (!accelExperimentFired) {
			N48LOG("accel-experiment: ib-rebase refused — fire the experiment first");
			return kIOReturnNotReady;
		}
		const uint32_t n = n48::hw_hook_rebase_ib_fills();
		N48LOG("accel-experiment: ib-rebase — %u packet(s) rebased", n);
		return n ? kIOReturnSuccess : kIOReturnNotReady;
	}
	// action 10 —: dump the indirect buffers the ring points at.
	if (action == 10) {
		if (!accelExperimentFired) {
			N48LOG("accel-experiment: ib-dump refused — fire the experiment first");
			return kIOReturnNotReady;
		}
		const uint32_t n = n48::hw_hook_dump_indirect_buffers();
		N48LOG("accel-experiment: ib-dump — %u indirect buffer(s)", n);
		return kIOReturnSuccess;
	}
	// action 9 — install observation-only ring hooks.
	if (action == 9) {
		if (!accelExperimentFired) {
			N48LOG("accel-experiment: ring-hooks refused — fire the experiment first");
			return kIOReturnNotReady;
		}
		const uint32_t n = n48::hw_hook_install_ring_hooks();
		N48LOG("accel-experiment: ring-hooks — %s", n ? "installed (observation only)" : "failed");
		return n ? kIOReturnSuccess : kIOReturnNotReady;
	}
	// action 8 — step 3 (SAFE): program SDMA1 QUEUE1 at Apple's ring,
	// RB_ENABLE=0, no doorbell. Refuses unless the ring page is RESIDENT.
	if (action == 8) {
		if (!accelExperimentFired) {
			N48LOG("accel-experiment: program-queue refused — fire the experiment first");
			return kIOReturnNotReady;
		}
		const uint32_t n = n48::hw_hook_program_apple_queue();
		N48LOG("accel-experiment: program-queue — %s", n ? "programmed (inert)" : "refused");
		return n ? kIOReturnSuccess : kIOReturnNotReady;
	}
	// action 7 — read-only: dump what Apple wrote into the rings.
	if (action == 7) {
		if (!accelExperimentFired) {
			N48LOG("accel-experiment: ring-dump refused — fire the experiment first");
			return kIOReturnNotReady;
		}
		const uint32_t n = n48::hw_hook_dump_rings();
		N48LOG("accel-experiment: ring-dump — %u ring(s) had content", n);
		return kIOReturnSuccess;
	}
	// action 6 — read-only ring state. Is Apple filling the rings?
	if (action == 6) {
		if (!accelExperimentFired) {
			N48LOG("accel-experiment: ring-state refused — fire the experiment first");
			return kIOReturnNotReady;
		}
		const uint32_t n = n48::hw_hook_report_ring_state();
		N48LOG("accel-experiment: ring-state — %u ring(s) show activity", n);
		return kIOReturnSuccess;
	}
	if (action == 5) {
		if (!accelExperimentFired) {
			N48LOG("accel-experiment: start-engines refused — fire the experiment first");
			return kIOReturnNotReady;
		}
		const uint32_t n = n48::hw_hook_start_hw_engines();
		N48LOG("accel-experiment: start-engines left %u ring(s) with a doorbell", n);
		return n ? kIOReturnSuccess : kIOReturnNotReady;
	}
	if (action == 4) {
		if (!accelExperimentFired) {
			N48LOG("accel-experiment: enable-rings refused — fire the experiment first");
			return kIOReturnNotReady;
		}
		const uint32_t enabled = n48::hw_hook_enable_sdma_rings();
		N48LOG("accel-experiment: enable-rings enabled %u SDMA ring(s)", enabled);
		return enabled ? kIOReturnSuccess : kIOReturnNotReady;
	}
	if (action == 3) {
		if (!accelExperimentFired) {
			N48LOG("accel-experiment: gart-sync refused — fire the experiment first");
			return kIOReturnNotReady;
		}
		const uint32_t synced = n48::hw_hook_sync_apple_gart();
		N48LOG("accel-experiment: gart-sync reformatted %u Apple GART pages into "
		       "our GFX12 table", synced);
		return synced ? kIOReturnSuccess : kIOReturnNotReady;
	}
	if (action == 2) {
		if (!accelExperimentFired) {
			N48LOG("accel-experiment: re-drive refused — fire the experiment first");
			return kIOReturnNotReady;
		}
		N48LOG("accel-experiment: re-driving setVirtualSpaceReady(true) then "
		       "setMemoryAllocationsEnabled(true)");
		n48::hw_hook_enable_vram_allocations();
		n48::hw_hook_set_virtual_space_ready(false);   // seeds the VRAM watermarks
		const bool a = n48::hw_hook_set_virtual_space_ready(true);
		const bool b = n48::hw_hook_enable_memory_allocations(true);
		return (a && b) ? kIOReturnSuccess : kIOReturnNotReady;
	}

	if (!accelExperimentArmed) {
		N48LOG("accel-experiment: refused — boot without navi48-accel-experiment=1 is not armed");
		return kIOReturnNotPermitted;
	}
	if (accelExperimentFired) return kIOReturnSuccess;     // idempotent

	gNavi48Ttl.bind(this);
	n48::TtlHookResult hook = n48::install_ttl_hook(pciDevice, &gNavi48Ttl);
	setProperty("Navi48,TtlHook", hook.why);
	if (!hook.installed) {
		N48LOG("accel-experiment: TTL hook FAILED (%s) — NOT publishing LoadAccelerator.", hook.why);
		setProperty("Navi48,AccelExperiment", "fire aborted: TTL hook failed");
		return kIOReturnNotReady;
	}

	// ---- MILESTONE 3 step 2: THE EXPOSURE GATE ----
	//
	// Publishing LoadAccelerator is the single switch that hands this card to
	// every waiting Metal client. Apple's accelerator personalities all carry
	// IOPropertyMatch { LoadAccelerator }, so nothing matches until we publish;
	// the moment we do, WindowServer, loginwindow and SecurityAgent each open an
	// AMDAccelDevice and an AMDAccelSharedUserClient (run disp1). That makes this
	// property, and not any hardware register, the thing that decides whether a
	// half-working driver freezes the machine.
	//
	// CONFIRMED what happens when it is published too early: on an armed
	// boot with no takeover, Apple's own hang detection fires during the cycle
	// itself and every Metal client then blocks in uninterruptible wait — Safari,
	// WebKit's GPU process, NotificationCenter, bluetoothd, system_profiler. The
	// control run on the same boot image with the accelerator NOT armed works
	// fine on software rendering. So the safe posture is not "publish and hope",
	// it is "publish only after something has actually completed end to end".
	//
	// The self-test is the stage-17 compute dispatch the ladder already runs on
	// every boot, long before this point: a real dispatch on this silicon whose
	// lanes are checked (Navi48,ComputeDispatch / Navi48,ComputeLanesCorrect). It
	// costs nothing extra, it is already proven on this hardware, and if it did
	// not pass then nothing else on this card is going to work either.
	//
	// navi48-accel-gate:
	//   0  FORCED CLOSED — never publish. The control: no accelerator nub,
	//      no Metal device, the desktop stays on software rendering. This is the
	//      escape hatch that does not need a config swap or the rescue stick.
	//   1  DEFAULT — publish only if the self-test passed. Since the dispatch
	//      passes on every boot, this is behaviourally identical to 0.0.235.
	//   2  FORCED OPEN — publish unconditionally, exactly as 0.0.234 and earlier
	//      did. Kept for diagnosis of a boot where the ladder itself failed.
	// The boot-arg is the production mechanism. `fire <mode>` is the TEST lever, so
	// the gate can be proven BOTH ways without swapping the boot config: argScalar
	// 1 forces it closed for this fire, 2 forces it open, 0 (an older navi48test
	// sends nothing, which lands here as 0) defers to the boot-arg.
	uint32_t gate = 1;
	PE_parse_boot_argn("navi48-accel-gate", &gate, sizeof(gate));
	if (argScalar == 1) { gate = 0; N48LOG("accel-gate: forced CLOSED by `fire 1`"); }
	else if (argScalar == 2) { gate = 2; N48LOG("accel-gate: forced OPEN by `fire 2`"); }
	const bool selfTestPassed = gBringup.computePassed &&
	                            gBringup.reached >= amdgpu::BringupStage::ComputeDispatch;
	N48LOG("accel-gate: mode %u (0 closed, 1 self-test, 2 forced open); in-kext self-test "
	       "(stage-17 compute dispatch) %s, stage reached %u",
	       gate, selfTestPassed ? "PASSED" : "did NOT pass", (unsigned)gBringup.reached);

	if (gate == 0) {
		N48LOG("accel-gate: CLOSED by navi48-accel-gate=0 — NOT publishing LoadAccelerator. "
		       "Apple's accelerator cannot match, no Metal device is exposed, and the desktop "
		       "keeps software rendering. The TTL hook stays installed.");
		setProperty("Navi48,AccelGate", "closed: navi48-accel-gate=0, LoadAccelerator withheld");
		setProperty("Navi48,AccelExperiment", "fire refused: exposure gate closed");
		return kIOReturnNotPermitted;
	}
	if (gate != 2 && !selfTestPassed) {
		N48LOG("accel-gate: CLOSED — the in-kext self-test did not pass, so LoadAccelerator is "
		       "WITHHELD. Exposing the accelerator now would hand the GPU to every Metal client "
		       "on a card that cannot complete work. Boot navi48-accel-gate=2 to override "
		       "for diagnosis.");
		setProperty("Navi48,AccelGate", "closed: self-test did not pass, LoadAccelerator withheld");
		setProperty("Navi48,AccelExperiment", "fire refused: self-test did not pass");
		return kIOReturnNotReady;
	}

	N48LOG("accel-experiment: TTL hooked and the exposure gate is OPEN (%s); publishing "
	       "LoadAccelerator. Apple's AMDRadeonX6000 may now match this card and will reach "
	       "hardware through Navi48Ttl.",
	       gate == 2 ? "FORCED OPEN by navi48-accel-gate=2, self-test NOT required"
	                 : "in-kext self-test passed");
	n48dcn::FmAdmission exposureAdmission;
	if (!exposureAdmission) return kIOReturnBusy;
	// Apple can submit asynchronously after this method returns. There is no
	// universal drain for that producer, so subsequent DP qualification refuses.
	navi48_note_external_vram_mapping();
	pciDevice->setProperty("LoadAccelerator", kOSBooleanTrue);
	setProperty("Navi48,AccelGate", gate == 2
	            ? "open: forced by navi48-accel-gate=2 (self-test not required)"
	            : "open: in-kext self-test passed, LoadAccelerator published");
	setProperty("Navi48,AccelExperiment", "fired: LoadAccelerator published (TTL hooked)");
	pciDevice->registerService();
	accelExperimentFired = true;
	if (outInstalled) *outInstalled = 1;
	return kIOReturnSuccess;
}
