//
//  Navi48Bringup.hpp — Phase 3 GPU bring-up service for Navi 48 (gfx1201)
//  on x86 macOS (Hackintosh).
//
//  A plain IOService on the GPU's IOPCIDevice, opt-in via boot-arg
//  "navi48bringup=1". With both this and RDNA4FB installed, RDNA4FB owns the
//  display unless disabled with "rdna4-off=1".
//
//  Stages (each gated; later ones only run when explicitly requested):
//    survey (default)      read-only: BAR5, on-die IP discovery, IP/PSP/SMU state
//    navi48-smu=1          read-only SMU TestMessage + version (benign mailbox)
//    navi48-psp=1          FIRST WRITING STAGE: PSP bootloader chain -> SOS alive
//
//  VRAM use: everything this kext puts in VRAM lives at `vramBase`, chosen at
//  runtime to sit above the UEFI boot framebuffer (which the video console and
//  IONDRVFramebuffer keep drawing into) and inside the BAR0 CPU aperture.
//
//  Register harness ported from RDNA4FB (BSD-3); PSP sequence from
//  lemonade-sdk/mac-amdgpu (MIT); semantics cross-checked with Linux amdgpu.
//
#ifndef Navi48Bringup_hpp
#define Navi48Bringup_hpp

#include <IOKit/IOService.h>
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOInterruptEventSource.h>
#include <pexpert/pexpert.h>

#include "dcn/navi48_hdmi_worker.hpp"
#include "ipdiscovery.hpp"
#include "psp.hpp"
#include "amd/amdgpu_regs.h"
#include "amd/n48log.h"
#include "amd/n48_xhci_quiesce_pure.h"
#include "amd/rebar_pure.h"   // Resizable BAR planning (pure)
#include "amd/amdgpu_init.h"
#include "Navi48DpSnapshotCopy.h"
#include "Navi48BootCaptureGate.h"
#include "Navi48LiveTelemetryABI.h"
struct Navi48Counters;

#define N48LOG(fmt, ...) ::amdgpu::n48_logf("Navi48Bringup: " fmt "\n", ##__VA_ARGS__)

class Navi48Bringup : public IOService {
	OSDeclareDefaultStructors(Navi48Bringup)
	using super = IOService;

public:
	IOReturn callPlatformFunction(const OSSymbol *, bool, void *, void *, void *, void *) override;
	IOService *probe(IOService *provider, SInt32 *score) override;
	bool       start(IOService *provider) override;
	void       stop(IOService *provider) override;
	void       free() override;
	bool willTerminate(IOService *provider, IOOptionBits options) override;
	bool didTerminate(IOService *provider, IOOptionBits options, bool *defer) override;
	// Startup-only, before publication. No caller until the hardware backend is
	// qualified. Context must belong to this retained service for its lifetime.
	bool configureHdmiWorker(void *context, const n48hdmiworker::Ops &ops);

	// --- userspace access (Navi48UserClient, Stage A6) ---
	IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type,
	                       OSDictionary *properties, IOUserClient **handler) override;
// VCN48-BEGIN
	const uint8_t *vcnRuntimeDiscovery() const { return onDieDisc; }
// VCN48-END
	amdgpu::BringupContext *bringupContext();
	amdgpu::DeviceContext  *deviceContext() { return &dev; }
	bool displayClockResourcesCurrent(const amdgpu::DeviceContext *d) const {
		return d==&dev&&clockCaptureGate.pinnedReadCurrent(d)&&rmmioMap&&
		    dev.rmmio==rmmio&&dev.rmmioSize==rmmioSize;
	}
	void sampleLiveTelemetry(Navi48LiveTelemetry &out);
	// Navi48Ttl answers Apple's queryHwBlockRegisterBase straight out of this.
	const IpDiscovery      &ipDisc() const { return ipDiscovery; }
	bool interruptsArmed() const { return intArmed; }
	// Phase 4: install the TTL hook and let Apple's accelerator match. Called
	// from the user client, never from start() — see kNavi48SelAccelExperiment.
	// outExtra, when non-null, is an array of kAccelExtraScalars verb-specific
	// u64s handed straight back to userspace as scalarOutput[3..]. Rule 14: a
	// verb whose result matters must not depend on the shared log buffer.
	// 13 is the CEILING, not a preference: IOConnectCallScalarMethod's
	// io_scalar_inband64_t is uint64_t[16] (device_types.h:105) and the extras
	// start at scalarOutput[3], so 3 + 13 = 16 uses every slot there is. A 14th
	// extra would be dropped silently on the way out, which is exactly the kind
	// of quiet loss rule 14 exists to prevent.
	static constexpr unsigned kAccelExtraScalars = 13;
	// `argScalar` is scalarInput[1] — a verb-specific argument, 0 when
	// userspace sent only the action. `vmib` (42) reads it as the VA to walk.
	IOReturn accelExperiment(uint32_t action, uint64_t *outInstalled,
	                         uint64_t *outTtlCalls, uint64_t *outFirstUnsupported,
	                         uint64_t *outExtra = nullptr, uint64_t argScalar = 0);
	void noteSubmit() { submits++; }
	void noteFence(bool ok) { if (ok) fencesCompleted++; else fenceTimeouts++; }
	void fillCounters(struct Navi48Counters *out);

	// --- hardware access used by the stage modules (via n48::HwAccess bridge) ---
	uint32_t regReadIp (uint16_t hwId, uint8_t inst, uint8_t seg, uint32_t dword);
	bool     regWriteIp(uint16_t hwId, uint8_t inst, uint8_t seg, uint32_t dword, uint32_t value);
	bool     vramWrite (uint64_t vramOffset, const void *src, size_t len);   // via BAR0, fenced
	bool     vramMemset(uint64_t vramOffset, uint8_t value, size_t len);     // via BAR0, fenced
	// (the display pipe's v1 present) the console buffer (the GOP / RDNA4FB scanout) inside BAR0. consoleGeometry is false until the boot capture found it inside BAR0 and its
	// length equals rowBytes * height; consoleWrite is bounds-checked against the console's length (overflow-safe) before the fenced BAR0 write.
	bool     consoleGeometry(uint64_t *off, uint64_t *len, uint32_t *w, uint32_t *h, uint32_t *rowBytes) const;
	bool     consoleWrite(uint64_t consoleOff, const void *src, size_t len);
	bool     bar0WriteCombined() const { return bar0Map && (bar0Map->getMapOptions() & kIOMapWriteCombineCache) != 0; }   // (W1) the option the BAR0 map was made with (the same test mapVramAperture logs)

private:
	n48captureboot::Gate clockCaptureGate;
	IONotifier *clockCapturePowerNotifier = nullptr;
	// (re-created in 0.0.982 from the 0.0.981 binary) the card is put back into its power-on state when macOS shuts
	// down or restarts (SMU debug mailbox, mode-1 reset: what Linux amdgpu does), so the next start without a power cycle
	// finds a fresh card. Off: boot-arg navi48-final-reset=0 (an unproven card: off unless navi48-final-reset=1).
	IONotifier *finalResetNotifier = nullptr;
	thread_call_t finalResetTestCall = nullptr;
	volatile uint32_t finalResetDone = 0;      // 0 -> 1 once: the reset runs at most once per boot
	uint32_t finalResetOn = 0;
	void armFinalReset();
	void finalReset(const char *why);
	static IOReturn finalResetPowerNotice(void *,void *,UInt32,IOService *,void *,vm_size_t);
	static void finalResetTestFire(void *, void *);
	// (rc4k; re-created from its binary) on a tester card's "Step 4: desktop" the native boot waits until RDNA4FB has MATCHED
	// (it is in the auxiliary collection, loaded from user space: rc4j asked for the display one moment too early = "failed:foreign-adopt").
	// nbFbDefer: 0 = not deferred, 1 = waiting, 2 = matched (the activation runs), 3 = given up (timeout / no notification).
	// (its three members are the LAST ones of the class, so no existing member moves and the Navi 48 code is unchanged)
	static bool nativeBootFbPublished(void *target, void *refCon, IOService *newService, IONotifier *notifier);
	static void nativeBootFbTimeoutFire(void *, void *);
	// At POWER OFF the card is quiesced the way Linux amdgpu does it (amdgpu_pci_shutdown: suspend with mp1_state UNLOAD):
	// wake signalling (PME) off on the card's functions and the ports above it, SMU features off, PrepareMp1ForUnload. Before this a
	// "Shut Down" left the card fully running and the board came straight back on (4 of 4 desktop Shut Downs, 20 - 23 Nov 2026).
	// Boot-arg navi48-poweroff: 0 = nothing, 1 = PME + SMU (default), 2 = PME only.
	volatile uint32_t powerOffDone = 0;
	void powerOffQuiesce();
	void shutdownBlank(const char *why, bool powerOff);   // Displays to solid black / link-off before SMU unload or final reset
	uint32_t shutdownBlankDone = 0u;
	// Any PCI class 0x0C0330 xHCI controller (AMD AM5 CPU/chipset, Intel chipset/Thunderbolt xHCI, discrete PCIe xHCI) can wake
	// the board right after S5 when AppleUSBXHCIPCI leaves PORTSC wake bits or PCI PMCSR.PME_En armed across Shut Down.
	// N48ShutdownTail joins directly under IOPMrootDomain (shallowest depth = notified last) so usbQuiesce runs after
	// AppleUSBXHCIPCI finishes, clears PORTSC wake/change bits, halts USBCMD.RS, and disarms PME on the controller and parent port.
	// Boot-arg navi48-usbquiesce=0 turns it off.
	static constexpr unsigned kMaxUsbHc = n48xhci::kMaxUsbHc;
	IOService *usbTail = nullptr;      // N48ShutdownTail: joins the power tree right under the root domain (shallowest = notified last)
	IOPCIDevice *usbHc[kMaxUsbHc] = {};
	IOMemoryMap *usbMap[kMaxUsbHc] = {};
	unsigned usbCount = 0;
	void armUsbQuiesce();
	void disarmUsbQuiesce();
	void publishBootSwitches();            // 0.0.991
	static bool bootArgsLineHas(const char *name);
public:
	void usbQuiesce(uint32_t peType);
private:
	void captureBootClocks();
	void capturePostEngineTelemetry();
	bool pinBootSmuResources(bool requireBar0);
	bool prepareBootSmuCompatibility();
	static IOReturn clockCapturePowerNotice(void *,void *,UInt32,IOService *,void *,vm_size_t);
	n48hdmiworker::Worker hdmiWorker;
	thread_call_t hdmiTerminationCall = nullptr;
	IOService *hdmiProvider = nullptr;
	IOOptionBits hdmiTerminationOptions = 0;
	uint32_t hdmiTerminationQueued = 0;
	bool hdmiLifetimeHeld = false;
	static void finishHdmiTermination(void *, void *);
	// --- register harness (BAR5) ---
	bool     mapRegisters();
	void     unmapRegisters();
	uint32_t regRead32 (uint32_t byteOffset) const;
	void     resolvePortSwap();   // 841: the DisplayPort connector the firmware lit (amd/n48_portswap_pure.h)
	void     nativeBoot();        // 844 (N1): the display / Metal activation done here, before start() returns (NVRAM navi48-nativeboot=1)
	bool     regWrite32(uint32_t byteOffset, uint32_t value);
	uint32_t vramRead32(uint64_t pos) const;           // MM_INDEX/MM_DATA indirect

	// --- VRAM aperture (BAR0, CPU-visible window onto the start of VRAM) ---
	bool mapVramAperture();
	void unmapVramAperture();
	uint32_t bar0Read32(uint64_t vramOffset) const;
	bool captureBootFramebuffer();      // where the UEFI/GOP console lives in VRAM
	bool refreshResizedConsole();       // refresh cached console geometry after RDNA4FB 4K resize
	bool chooseVramBase();              // pick vramBase clear of it
	void writeCombineSetup();   // PAT entry 6 = WC on every CPU (amd/n48_wc.inc), with a store timing before and after
	bool writeCombineOn = false;
	bool apertureCheck(uint64_t off);   // BAR0 write == MM-window read at the same offset? (0.0.663: the original bytes are saved and RESTORED)
	bool finishVramPlan();              // (ReBAR item 2/3) re-plan with the console located; sets bar0Limit or refuses
	void dropBar0();                    // (F4) unmap BAR0 and clear every BAR0 field: exactly the 'no BAR0' state
	bool apertureCheckWindow();         // (ReBAR item 4) apertureCheck at vramBase, the middle and vramLimit - 64 KiB, before the allocator exists

	// --- stages ---
	bool probeMemSize();
	bool loadOnDieDiscovery();
	bool cardConfirmed();   // UNI: discovery confirms the card profile; an unproven card needs navi48-n44=<stage>
	void surveyIPs();
	void surveyPSP();
	void surveySMU();
	void stagePSP();       // navi48-psp=1 (== navi48-stage=5)
	bool buildDeviceContext();   // fills `dev` for the ported amdgpu modules
	bool mapDoorbells();         // BAR2 -> dev.bar2 (CP/MES/SDMA stages)
	void runStages(uint32_t target);   // navi48-stage=N: mac-amdgpu BringupStage ladder beyond SOS

	// --- interrupts (navi48-interrupts=1) ---
	// The GPU signals the host with a PCI message-signalled interrupt when the
	// IH ring goes non-empty. Until 0.0.18 the ring was brought up with
	// IH_RB_CNTL.ENABLE_INTR = 0 and drained by polling; this arms the real
	// path: MSI index -> IOInterruptEventSource on our own work loop -> drain
	// and classify. Gated because an interrupt we fail to ack is a live-lock,
	// and the ladder's polled path is the known-good fallback.
	bool armInterrupts();
	void disarmInterrupts();
	static void interruptTrampoline(OSObject *owner, IOInterruptEventSource *src, int count);
	void handleInterrupt(int count);
	void publishInterruptCounters();

	IOWorkLoop             *workLoop  { nullptr };
	IOInterruptEventSource *intSource { nullptr };
	bool     intArmed     { false };
	uint64_t irqCount     { 0 };   // times the handler ran
	uint64_t irqEntries   { 0 };   // IH entries drained
	uint64_t irqEop       { 0 };   // src 181 CP end-of-pipe
	uint64_t irqFaults    { 0 };   // src 0 UTCL2/VM fault
	uint64_t irqCpError   { 0 };   // src 183/184/185 command-stream errors
	uint64_t irqOther     { 0 };
	uint32_t irqLogBudget { 0 };
	// Class A's walk is 43 src-0 entries on three boots and 102 on a fourth, and the
	// shared 32-line budget above could not print even one whole walk. src-0 entries now draw on their OWN
	// budget and print dw1-3 and src_data[2..3] (the element count and the timing) instead of the two-dword
	// line. Read-only, unconditional, and BOUNDED: at most kIrqSrc0LogLines lines per boot however many faults
	// arrive. On a boot with no VM fault it prints nothing and the log is byte-identical to 0.0.384's.
	// 128 = the widest walk we have measured (arm6's 102) plus room for a second burst and the class-B
	// NACK entries that precede it (arm10's ordering: 8 PA writes, then the read-NACKs). WORST CASE IS
	// 128 LINES FOR THE WHOLE BOOT.
	static constexpr uint32_t kIrqSrc0LogLines = 128u;
	uint32_t irqSrc0LogBudget { 0 };
	uint64_t submits         { 0 };
	uint64_t fencesCompleted { 0 };
	uint64_t fenceTimeouts   { 0 };

	IOPCIDevice       *pciDevice  { nullptr };
	IOMemoryMap       *rmmioMap   { nullptr };
	volatile uint32_t *rmmio      { nullptr };
	size_t             rmmioSize  { 0 };
	IOMemoryMap       *bar2Map    { nullptr };
	IOMemoryMap       *bar0Map    { nullptr };
	volatile uint8_t  *bar0       { nullptr };
	size_t             bar0Size   { 0 };
	uint64_t           bar0Phys   { 0 };
	bool               rebarFound { false };  // The census result for BAR0 (vramstat reports it)
	uint32_t           rebarMask  { 0 };      // BAR0's supported-sizes mask (bit k = 1 MiB << k)
	uint64_t           rebarCurMB { 0 };      // BAR0's current size in MiB
	uint64_t           bar0Limit  { 0 };      // vramLimit planned by n48rebar::plan_bar0 (== bar0Size at a 256 MiB BAR0); 0 until finishVramPlan succeeds
	n48rebar::PlanIn   bar0Plan   {};         // The plan's inputs, kept so finishVramPlan can add the console
	uint64_t           bootFbPhys { 0 };      // console framebuffer, physical
	uint64_t           bootFbLen  { 0 };
	uint64_t           bootFbRow  { 0 };      // Its rowBytes (getConsoleInfo v_rowBytes)
	uint64_t           bootFbOff  { ~0ULL };  // its VRAM offset, or ~0 if not in BAR0
	uint64_t           vramBase   { 0 };      // our bring-up region (VRAM byte offset)
	uint8_t           *onDieDisc  { nullptr };
	uint32_t           vramMB     { 0 };
	IpDiscovery        ipDiscovery;
	amdgpu::DeviceContext dev;          // compat layer for src/amd/* modules
	uint32_t           targetStage { 0 };
	uint32_t           vcnStage { 0 }; // boot-only, 0 off; 1 report; 2 PSP; 3 DPG start + ring test inside the SMU boot sequence (913); 4 = 3 + decoder IB test (914)
	bool               accelExperimentArmed { false };
	bool               accelExperimentFired { false };
	// 981 (rc4k) deferred native boot, tester step 4 only (see nativeBootFbPublished above). Kept last: nothing before them moves.
	IONotifier        *nbFbNotifier { nullptr };
	thread_call_t      nbFbTimer { nullptr };
	volatile UInt32    nbFbDefer { 0 };
	// (S3 resume, NVRAM navi48-s3=1 boots only) s3_resume.inc. Kept last.
	IONotifier        *s3SleepNotifier { nullptr };
	IONotifier        *s3PciNotifier { nullptr };
	thread_call_t      s3ResumeCall { nullptr };
	volatile UInt32    s3Phase { 0 };      // 0 armed, 1 saved (asleep), 2 resuming, 3 resumed, 9 failed
	void s3ResumeArm();
	bool s3Save();
	void s3Resume();
	bool s3RunPspChain();
	thread_call_t      s3WatchCall { nullptr };
	bool               s3Vetoed { false };
	uint64_t           s3IdleHold { 0 };   // kIOPMDriverAssertionPreventSystemIdleSleepBit when sleep is vetoed
	void s3VetoSleep(const char *why);
	void s3Teardown();
	static void s3WatchFire(thread_call_param_t p0, thread_call_param_t p1);
	static IOReturn s3SleepNotice(void *target, void *refCon, UInt32 message, IOService *provider, void *argument, vm_size_t argSize);
	static void s3ResumeFire(thread_call_param_t p0, thread_call_param_t p1);
	// DarkWake capability tracking (kept last so nothing before them moves).
	volatile UInt32    s3CapsNow { 0 };
	volatile UInt32    s3CapsSeen { 0 };
	volatile UInt32    s3PoweredOn { 0 };
	volatile UInt32    s3ResumeQueued { 0 };
	volatile uint32_t  usbQuiesceDone { 0 };
	thread_call_t sensorCall { nullptr };
	bool sensorClosing { false };
	uint64_t sensorGeneration { 0 }, sensorLastUs { 0 }, vramLastUs { 0 };
	void startSensors();
	void refreshSensors(IOService *accelerator);
	static void sensorTick(thread_call_param_t, thread_call_param_t);
};


// A power-tree node directly under IOPMrootDomain, so it gets systemWillShutdown after every PCI driver (see armUsbQuiesce)
class N48ShutdownTail : public IOService {
	OSDeclareDefaultStructors(N48ShutdownTail)
public:
	Navi48Bringup *owner = nullptr;
	IOReturn setPowerState(unsigned long, IOService *) override;
	void systemWillShutdown(IOOptionBits specifier) override;
};
#endif /* Navi48Bringup_hpp */
