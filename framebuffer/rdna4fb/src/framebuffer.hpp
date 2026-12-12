//
//  framebuffer.hpp
//  RDNA4FB
//
//  A non-accelerated IOFramebuffer driver for the AMD Radeon RX 9070 XT
//  (Navi 48 / RDNA 4, PCI 0x1002:0x7550).
//
//  This driver does NOT talk to the GPU's command processor or display
//  controller directly. Instead it adopts the linear framebuffer that the
//  firmware / bootloader (OpenCore GOP) has already programmed and that XNU
//  exposes through PE_state.video (IOPlatformExpert::getConsoleInfo).
//
//  It presents that buffer to WindowServer as a single fixed display mode so
//  the OS can composite the desktop in software. There is no Metal, no 2D/3D
//  acceleration and no mode switching — the point is simply to reach a usable
//  desktop on hardware macOS otherwise has no driver for.
//

#ifndef RDNA4FB_hpp
#define RDNA4FB_hpp

#include <IOKit/graphics/IOFramebuffer.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include "cursorscale.hpp"
#include "modelist.hpp"                        // Rdna4modes::Size in the class
#include "hidpigen.hpp"                        // Drawing sizes of any panel
#include "Navi48MainRates.h"                   // The foreign main monitor's own rates (the bring-up kext's table)
#include "hdrcaps.hpp"                         // HDR stage 1
#include "Navi48DpHdr.h"                       // (HDR stage 2) the private HDR answer to the bring-up kext
#include "Navi48DpVrr.h"                       // The private Variable-mode answer to the bring-up kext
#include "vrrmodes.hpp"                        // Variable modes
#include "Navi48FbWriters.h"
#include "Navi48DpCursor.h"
#include "Navi48DpMode.h"
#include "Navi48DpMode2.h"
#include "Navi48DpWant.h"   // A1b
#include "dpms.hpp"
#include "dcn41_dp_cursor.h"
#include <pexpert/pexpert.h>

#include "atombios.hpp"
#include "edidaux.hpp"
#include "ipdiscovery.hpp"

// Single, driver-defined display mode id. Must be in 0x1..0x7fffffff.
#define kRDNA4DisplayModeID  ((IODisplayModeID)1)

namespace I2cAux { struct Request; struct Counts; }

class RDNA4FB : public IOFramebuffer {
	OSDeclareDefaultStructors(RDNA4FB)

	using super = IOFramebuffer;

	// PCI provider (kept for register access / property injection later).
	IOPCIDevice *pciDevice { nullptr };
	// Same-PCI kernel sibling handoff. Cursor ingress is CPU-only while held.
	IOLock *dpProtocolLock { nullptr };
	n48fbw::Gate dpWriters;
	n48fbw::Message dpOwner {};
	IOService *dpSibling { nullptr }; // retained for the complete transaction
	n48cursor::Store *dpCursorStore { nullptr }; // large image lives on heap
	n48dpmode2::Control dpMode;
	dcn41_dp_cursor_single dpCursorReturn {};
	uint32_t dpOldWidth {0}, dpOldHeight {0}, dpOldColor {0};
	uint32_t dpPublishedMilliHz {60000};
	// (roadmap-4k160) optional fixed refresh LABEL for the single display mode, 0 = off (the default: the
	// reported rate is dpPublishedMilliHz exactly as in 0.0.4). Set once in start() from NVRAM rdna4-label-hz=160.
	// It changes only IODisplayModeInformation.refreshRate (what System Settings shows); no timing, no protocol state.
	uint32_t dpLabelMilliHz {0};
	// (roadmap-4k160 B1) the base-only EDID handed to macOS (edidmonitor.hpp). Built once in start(); the raw cache
	// (edidData) stays for the kernel side. NVRAM rdna4-edid-full=1 keeps the 0.0.6 behaviour (raw EDID to macOS).
	// 0.0.7 built the block in start(), BEFORE the EDID was read (cache empty), so the raw EDID was still served. The
	// block is now built when macOS asks for the EDID (getDDCBlock), from the cache as it is then. start() only reads the switch.
	bool    edidFull {false};        // NVRAM / boot-arg rdna4-edid-full=1: raw EDID to macOS (0.0.6 behaviour)
	bool    edidMonitorLogged {false};
	bool    edidImageLogged {false};
	// (roadmap-4k160 A1a) the two-mode list (src/modelist.hpp). dpModesRequested = NVRAM / boot-arg rdna4-modes=1, read
	// once in start(). dpModesState is decided ONCE, at the first question about the mode list (0 undecided, 1 one mode,
	// 2 two modes), so the count and the list can never disagree. dpWantedMode = the mode macOS selected last (bookkeeping only
	// in A1a); dpModeSets / dpModeChanges count setDisplayMode calls.
	uint32_t dpModesRequested {0};   // the VALUE of rdna4-modes (0, 1 = 60 + 160, 2 = 60 + 120 + 160, 3 = 60 + 120 + 144 + 160: 0.0.13)
	uint32_t dpModesState {0};       // 0 undecided, else 1 + level (1 one mode ... 4 four modes)
	uint32_t dpWantedMode {1};
	// (HDR stage 1, src/hdrcaps.hpp) NVRAM / boot-arg rdna4-hdr (bit mask, 0 / absent = the 0.0.26 behaviour). hdrState
	// is decided ONCE (0 undecided, 1 not offered, 2 offered, 3 offered + the HDR EDID view is built); the mode-list paths force the
	// decision on their first call, like dpModesState, so the mode count and the list never disagree.
	// hdrWanted = macOS selected an HDR10 twin mode (recorded only; nothing on the link changes in stage 1).
	uint32_t hdrState {0};
	uint32_t hdrSwitch {0};
	uint32_t hdrWanted {0};
	uint32_t hdrChanges {0};       // Every HDR on / off selection
	// (10-bit desktop in SDR) NVRAM / boot-arg rdna4-10bit (absent = on where the Navi 48 defaults apply, 0 = off). fb30State
	// is decided ONCE at the first question after the EDID is cached (0 undecided, 1 no, 2 yes) so the depth list never changes under
	// macOS. fbDepthIndex = the depth index macOS selected (0 = 24-bit ARGB8888, 1 = 30-bit ARGB2101010).
	uint32_t fb30Gate {0};
	uint32_t fb30State {0};
	uint32_t fbDepthIndex {0};
	bool     allow30();
	// (Variable modes, src/vrrmodes.hpp) NVRAM / boot-arg rdna4-vrr (absent = on where the Navi 48 defaults apply, 0 = off).
	// vrrState is decided ONCE with the mode list (0 undecided, 1 not offered, 2 offered); vrrWanted = macOS selected a Variable copy.
	uint32_t vrrGate {0};
	uint32_t vrrState {0};
	rdna4vrr::Range vrrRange {};
	uint32_t vrrWanted {0}, vrrChanges {0};
	uint32_t vrrRangePublished {0};   // IOFBTimingRange is on the framebuffer (from the HDR decision or from vrrOffered)
	uint64_t vrrChangedAtNs {0};
	bool     vrrOffered();
	bool     vrrKnown(uint32_t id);
	uint32_t vrrCopyCount();
	void     vrrRecord(bool on, uint32_t id);
	bool     vrrMainRowOk(uint32_t rateId, const rdna4vrr::Range &r);   // A foreign monitor's row at the top of its range
	IOReturn setDisplayModeHdr(IODisplayModeID displayMode, IOIndex depth);
	uint64_t hdrChangedAtNs {0};
	uint8_t  hdrSdp[n48dphdr::SdpBytes] {};   // The packet, built with the decision (hdrState >= 2)
	bool     hdrSdpOk {false};
	bool     hdrVscSink {false};    // DPCD 0x2210 bit 3 of the main display
	uint8_t  hdrEdid[256] {};
	rdna4hdr::Sink hdrSink {};
	uint32_t hdrSeen[32] {};
	char     hdrSeenKind[32] {};
	uint32_t hdrSeenCount {0};
	uint32_t hdrDecide(bool force);
	bool     hdrOffered();
	bool     hdrOn(uint32_t bit);
	bool     twinsOn();   // The HDR10 twins are listed (a foreign monitor's own list: only on DisplayPort)
	IOReturn mainRowTiming(uint32_t id, bool variable, IOTimingInformation *info);   // A foreign monitor's mode, timing from its row
	void     hdrNote(char kind, IOSelect selector, uintptr_t value);
	void     hdrPublishRange();
	IOReturn setDisplayModeBase(IODisplayModeID displayMode, IOIndex depth);
	uint32_t dpModeSets {0}, dpModeChanges {0};
	uint64_t dpWantedAtNs {0};   // (A1b) uptime of the last change of dpWantedMode (dpProtocolLock)
	bool     twoModes();      // more than one mode published
	unsigned modeLevel();     // 0 one mode, 1 = 60 + 160, 2 = 60 + 120 + 160 (src/modelist.hpp)
	// (roadmap-4k160 B2a-0) the extra drawing size (5120 x 2880). dpHiDpiRequested = rdna4-hidpi=1, read once in
	// start(); drawAperture = the system-aperture memory of that size (the firmware framebuffer is only 3840 x 2160),
	// allocated once in start() when requested. modeSizes() = how many extra sizes are published (0 or 1).
	uint32_t dpHiDpiRequested {0};
	IOBufferMemoryDescriptor *drawAperture {nullptr};
	unsigned modeSizes();
	// drawSizeOf(index) = the drawing size of a size index for THIS monitor (index 0 = panel); genSizes: at the end of the class.
	rdna4modes::Size drawSizeOf(uint32_t index);
	// (Navi48MainRates.h) the unqualified monitor's own rates, as the bring-up kext hands them over. mainList() = they are what macOS
	// sees (level 0, at least two rows); mainRow(rate id) = that row or nullptr; mainCount()/mainIdAt() = the published ids (rate | size << 4).
	bool mainList();
	const n48mainrates::Row *mainRow(uint32_t rateId);
	uint32_t mainModeCount();
	uint32_t mainIdAt(uint32_t i);
	bool mainKnown(uint32_t id);
	IOReturn mainRatesCall(const void *p2, void *p3);
	uint32_t dpModeProtocol {0};
	bool dpSelfPinned {false};
	bool dpCursorIngress();
	bool dpCursorCapable() const;
	bool dpCursorRestore();
	static bool dpCursorGuard(void *);
	static bool dpCursorRead(void *, uint32_t, uint32_t, uint32_t *);
	static bool dpCursorWrite(void *, uint32_t, uint32_t, uint32_t);
	static void dpCursorDelay(void *, uint32_t);

	// Console framebuffer geometry taken from PE_state.video.
	IOPhysicalAddress64 fbPhysBase { 0 };
	uint64_t            fbLength   { 0 };
	uint32_t            fbWidth    { 0 };
	uint32_t            fbHeight   { 0 };
	uint32_t            fbRowBytes { 0 };
	uint32_t            fbDepth    { 32 };

	// Channel-order compensation. The Navi 48 DCN scanout maps framebuffer
	// bytes to panel guns in an order that does not match the ARGB layout we
	// advertise, so WindowServer's pixels come out channel-rotated. Since
	// WindowServer writes bytes per the masks we report, permuting those
	// masks pre-compensates. Selectable at runtime via boot-arg
	// "rdna4-cmap=N" (no leading dash) while we pin down the right order.
	//   0 = R:byte2 G:byte1 B:byte0  (standard ARGB, default)
	//   1 = R:byte1 G:byte0 B:byte2  (cancels observed (G,B,R) rotation)
	//   2 = R:byte0 G:byte1 B:byte2  (BGR swap)
	//   3 = R:byte2 G:byte0 B:byte1
	//   4 = R:byte1 G:byte2 B:byte0
	//   5 = R:byte0 G:byte2 B:byte1
	uint32_t channelMap { 0 };

	// VBIOS image (owned copy) and its parsed view. Populated by loadVBIOS();
	// absence is non-fatal — the framebuffer works without it, but connector
	// knowledge is needed for future native mode setting.
	uint8_t  *vbiosData { nullptr };
	size_t    vbiosSize { 0 };
	AtomBios  atomBios;

	// Register bases from the IP discovery binary (present when the full
	// 2 MiB flash dump is injected as ATY,bin_image; the PSP region holding
	// it is not visible through the expansion ROM).
	IpDiscovery ipDiscovery;

	// Register MMIO aperture (PCI BAR5). Mapped read-only usage for now:
	// the only access is the RCC_CONFIG_MEMSIZE smoke-test read.
	IOMemoryMap       *rmmioMap { nullptr };
	volatile uint32_t *rmmio    { nullptr };
	size_t             rmmioSize { 0 };

	bool captureConsoleInfo();
	bool loadVBIOS();
	// Fallback when no full flash dump is injected: read the PSP's on-die
	// IP discovery copy from the top-of-VRAM TMR via MM_INDEX/MM_DATA
	// (technique from lemonade-sdk/mac-amdgpu, MIT). Makes ATY,bin_image
	// optional.
	bool loadOnDieDiscovery();
	uint8_t *onDieDisc { nullptr };
	bool copyVBIOSFromProperty();
	bool copyVBIOSFromExpansionROM();
	void publishVBIOSInfo();
	void publishBootCardFacts();
	void freeVBIOS();

	bool mapRegisters();
	void unmapRegisters();
	// Bounds-checked 32-bit MMIO read; returns 0xFFFFFFFF (all-ones, the PCIe
	// master-abort pattern) when unmapped or out of range.
	uint32_t regRead32(uint32_t byteOffset) const;
	// Read a DCN/DMU register by IP base-segment index + dword offset, using
	// the segment bases from the IP discovery table. Returns 0xFFFFFFFF if
	// discovery is unavailable or the address is out of range.
	uint32_t regReadDmu(uint8_t baseIdx, uint32_t dwordOffset) const;
	// Write counterpart; returns false (and writes nothing) if discovery is
	// unavailable or the address is out of range.
	bool regWriteDmu(uint8_t baseIdx, uint32_t dwordOffset, uint32_t value);
	// Experiment (boot-arg "rdna4-8bpc=1"): switch the active DP stream
	// from 10 bpc to 8 bpc and update the MSA to match, testing whether the
	// monitor's colour processing misclassifies the GOP's 10 bpc SDR signal.
	// Bandwidth-reducing, so the link cannot overflow; a reboot restores the
	// firmware configuration.
	void tryForce8bpc();
	void probeMemSize();
	// Read-only: log the DCN output-pipe colour registers (surface format,
	// output CSC, output formatter) so the channel-rotation/blue-offset can
	// be located before any register is written. Writes nothing to hardware.
	void dumpDCN();

	// DP AUX software engine (BAR5 MMIO, one block per connector). This is the
	// path to reading a sink's EDID — and later link/mode setting — without an
	// accelerator. The register layout and programming sequence follow Navi 48's
	// dcn_4_1_0 headers and amdgpu's dce_aux.c, which are unchanged across DCE
	// and DCN generations.

	// dword offset (all AUX regs are IP base_idx 2) of AUX register `reg`
	// within engine instance `inst`.
	uint32_t auxDword(uint8_t inst, uint32_t reg) const;
	// Perform one AUX request on engine `inst`. `action` is an
	// I2CAUX_TRANSACTION_ACTION_* value; for writes `data`/`len` are the
	// payload, for reads `len` is the byte count requested and the reply lands
	// in `reply` (up to `replyCap`, actual count in `*replyBytes`). Returns the
	// AUX reply code (0 == ACK, 0x2/0x8 == AUX/I2C defer, else NACK) or -1 on
	// engine error / HPD-low / timeout. Application-only: -3 is an occupied
 // engine (no acquisition), -4 is uncertain release. Boot callers default
 // to the original recipe. Touches only the AUX engine registers.
	int auxTransaction(uint8_t inst, uint8_t action, uint32_t address,
	                   const uint8_t *data, uint8_t len,
	                   uint8_t *reply, uint8_t replyCap, uint8_t *replyBytes, bool application=false);
	// Bounded block-index E-DDC over AUX, including segment1 / DisplayID.
	// Only a fully read/checksummed block is copied to the caller.
	bool readEDID(uint8_t inst, uint8_t *edid, uint32_t block);
	bool cacheAuxEDID(uint8_t inst, const uint8_t *base);
	// Called only from boot-time probeEDID after a complete selected AUX cache.
	// Publishes raw read-only DPCD capabilities, not a mode qualification.
	void captureDpcdCapabilities(uint8_t inst, const uint8_t *base);
	// One bounded diagnostic after the boot capability property is published.
	void captureDpcdRecheck(uint8_t inst, const uint8_t *base);
	// Same, over the DDC hardware I2C engine (DC_I2C block) — the EDID path
	// for HDMI/DVI sinks, which have no AUX channel. `line` is the AtomBIOS
	// ddc-line (selects DC_I2C_DDC<line+1> and DDC_SELECT). Queues the
	// offset write and the block read as two transactions in one GO, per
	// amdgpu's dce_i2c_hw.c.
	bool readEDIDI2C(uint8_t line, uint8_t *edid, size_t count, uint8_t start);
	// Boot-arg "rdna4-dmubping=1": first contact with the DMUB display
	// firmware. Resolves the inbox1 ring's VRAM location through the DMCUB
	// region windows, submits one harmless QUERY_FEATURE_CAPS command and
	// watches RPTR advance. Success proves the mailbox route amdgpu uses
	// for transmitter control / pixel clock — the keystone of second-pipe
	// mode setting — is drivable from this kext.
	void dmubPing();
	// Boot-arg "rdna4-dmubhist=1": read-only decode of the GOP's recorded
	// DMUB command ring — the exact display-bring-up recipe the firmware
	// accepted on this silicon, to adapt for the HDMI pipe. Runs before
	// dmubPing so it captures the pristine GOP history.
	void dmubHistory();
	// Boot-arg "rdna4-dmubver=1": read-only fingerprint of the GOP-loaded
	// DMUB firmware (DMCUB_SCRATCH bank + boot/enable state) so its command
	// dialect can be matched against the amdgpu-loaded DMUB on the Debian
	// dual-boot. amdgpu's HDMI capture uses mainline VBIOS subtypes, but the
	// GOP's own DP bring-up used subtypes 6/10/12/16 — a different blob may
	// mean a different dialect. A matching version says the mainline recipe
	// is safe to replay; a mismatch says the GOP speaks its own. No writes.
	void dumpDmubVersion();
	// Boot-arg "rdna4-smuping=1": read-only SMU (PMFW) mailbox handshake —
	// TestMessage + firmware/interface version queries via the MP1 C2PMSG
	// registers. No DPM changes; prerequisite check for the clocks/power
	// roadmap item. Port informed by lemonade-sdk/mac-amdgpu (MIT).
	void smuPing();
	// Boot-arg "rdna4-ihdump=1": read-only survey of interrupt delivery —
	// OSSSYS IH ring state, per-OTG vertical-interrupt lines, PCI MSI/MSI-X
	// capabilities. Groundwork for replacing the timer VBL with real
	// vertical-blank interrupts.
	void dumpIH();
	// Boot-arg "rdna4-pspdump=1": read-only PSP (security processor) state —
	// bootloader/sOS/ring status from the MPASP scratch registers. Decides
	// whether a future LOAD_IP_FW (e.g. a current DMUB) is viable against
	// the GOP-posted PSP.
	void dumpPSP();
	// Boot-arg "rdna4-dmubcursor=1" (requires rdna4-hwcursor=1): send our
	// cursor register images to the firmware via DMUB_CMD__UPDATE_CURSOR_INFO
	// and let IT program the cursor plane — the flanking move after direct
	// register programming was exhausted.
	void dmubCursorTest();
	// Indirect VRAM dword access via MM_INDEX/MM_DATA (any VRAM address,
	// no ReBAR needed) — amdgpu_device_mm_access.
	uint32_t vramRead32(uint64_t pos);
	void     vramWrite32(uint64_t pos, uint32_t value);
	// Boot-arg "rdna4-modedump=1": read-only survey of the mode-setting
	// register landscape — every OTG's timing/enable state, every DIG
	// front/back-end, the HUBP surface addresses and the DCCG clock muxes.
	// The active DP pipe is the GOP-programmed reference template for
	// bringing up the HDMI pipe; the dump shows what "lit" looks like
	// versus dormant.
	void dumpModeState();
	// Probe each DisplayPort connector's AUX engine for an EDID, validate and
	// publish it, and cache the first hit for the DDC API below. Issues only
	// AUX transactions, never reprograms scanout. Runs by default (verified on
	// hardware 2026-07-11); "rdna4-noedid=1" skips it.
	void probeEDID();

	// EDID served to IODisplay via hasDDCConnect()/getDDCBlock(): base block
	// plus all reported AUX extensions (bounded by MaxBlocks). No partial cache.
	// HDMI uses the existing base + one-extension transport. 0 = unavailable.
	uint8_t edidData[EdidAux::CacheBytes] {};
	size_t  edidLen { 0 };
	// AUX engine of the sink whose EDID we cached (the boot display) — the
	// target for DPCD power writes.
	uint8_t sinkAuxInst  { 0 };
	bool    sinkAuxValid { false };
	// One I2C bus for this framebuffer's selected DP sink.
	bool i2cOwnerEnabled { true };
 IOService *i2cLocalSibling { nullptr }; // retained only for the active request
 bool i2cLegacyLogged { false };
 IOReturn i2cLocalRequest(const I2cAux::Request &, I2cAux::Counts &);
 bool i2cLocalReady(uint64_t epoch) const;
	IOReturn i2cOwnerRequest(const I2cAux::Request &, I2cAux::Counts &);
	IOReturn i2cOwnerCheck(void *, void *, void *);
	bool i2cEnabled { true }, i2cPublished { false }, i2cBusy { false };
	uint32_t i2cPowerChanging { 0 };
	uint64_t i2cPowerEpoch { 0 }; // protected by dpProtocolLock
	void configureI2C();
	void publishI2C();

	// Display power (DPMS). Off = disable the DP video stream (DP0, the boot
	// pipe) and put the sink in D3 via a native-AUX DPCD SET_POWER write; on
	// reverses both. Restores exactly the bits it cleared — DCN state, clocks
	// and the timing generator are untouched, so this cannot lose the desktop
	// short of full GPU power loss. "rdna4-nosleep=1" reverts to the old
	// always-on behaviour.
	bool displayPowerOn      { true };
	bool displaySleepEnabled { true };
	uint32_t displayPowerStreamReg { 0 };
	void setDisplayPower(bool on, bool allowAux = true);
	// Register this framebuffer's power states (sleep/doze/wake) with power
	// management. IOFramebuffer::start only does PMinit + joinPMtree — the
	// subclass must call registerPowerDriver itself (IONDRVFramebuffer does
	// this in its initForPM), otherwise PM has no states to change and
	// setPowerState / kIOPowerAttribute are never delivered. This was why
	// display sleep did nothing. Must run from enableController() — the
	// framebuffer must be open before PM starts delivering state changes.
	void initForPM();
	bool pmRegistered { false };

	// Hardware cursor (the DCN cursor plane on the boot pipe). The sprite is
	// overlaid during scanout, so cursor moves cost two register writes and
	// stay smooth regardless of compositing load — the fix for the laggy
	// software cursor under heavy repaint (Chrome). The sprite lives in VRAM
	// directly after the GOP framebuffer; its GPU address comes from the
	// scanout address in HUBPREQ0 plus the same delta applied to the CPU
	// aperture. Opt-in via rdna4-hwcursor=1 until hardware-verified.
	bool initHWCursor();
	bool hwCursorRequested { false };
	bool hwCursorReady     { false };
	bool hwCursorVisible   { false };
	// (roadmap-4k160 H2) false = the cursor plane is armed for the 160 Hz transition engine (its store, its sprite slot,
	// its registers) but NOT offered to macOS, which then draws the pointer itself (one display, see initHWCursor).
	bool hwCursorOffered   { true };
	IOReturn loadCursorStage(uint32_t w, uint32_t h);   // the part of setCursorImage after the image conversion (locks held by the caller)
	void seedHiddenCursor();                            // one display: a blank, hidden image so the store and the registers are valid
	// CURSOR_MODE (dc_cursor_color_format): 2 = premultiplied ARGB
	// (default), 3 = straight alpha. If the pointer renders with dark or
	// bright fringes, flip with rdna4-curmode=3. (0/1 are mono formats and
	// never correct for a converted macOS cursor.)
	uint32_t hwCursorMode  { 2 };
	IOMemoryMap       *cursorMap  { nullptr };
	volatile uint32_t *cursorVram { nullptr };
	uint32_t *cursorStage { nullptr };  // convertCursorImage staging buffer
	uint32_t *cursorScaled { nullptr }; // The image scaled to panel pixels (drawing size above the panel)
	uint32_t  cursorScaleLogs { 0 };
	rdna4cursor::Ratio cursorDrawRatio();
	uint64_t  cursorMcAddr { 0 };       // GPU (MC) address of the sprite
	uint64_t  scanoutMcAddr { 0 };      // GPU (MC) address of the framebuffer
	// rdna4-curtest=1: fetch the cursor sprite from the scanout base instead
	// of the private slot. The scanout is proven-fetchable memory with 0xFF
	// alpha, so a visible floating square = cursor engine works and the bug
	// is sprite addressing; still invisible = composition-stage problem.
	bool      hwCursorTest { false };
	// CURSOR_CONTROL image built by setCursorImage (mode/pitch/lines-per-
	// chunk); setCursorState ORs the enable bit in.
	uint32_t  cursorCtlBase { 0 };
	// Bounded diagnostics for cursor bring-up: log the first few calls and
	// register readbacks so an invisible pointer is debuggable from dmesg.
	uint8_t   cursorImgLogs { 0 };
	uint8_t   cursorPosLogs { 0 };
	uint32_t  cursorPosCalls { 0 };
	// Verify-and-repair of the cursor registers + a debug property (IOLog does not reach any log on this system)
	uint32_t  curLastW { 0 }, curLastH { 0 };     // the image size last written to the cursor registers
	uint32_t  curRepairs { 0 }, curBusy { 0 }, curNotReady { 0 }, curHeldCalls { 0 };
	uint64_t  curRepairAbs { 0 }, curDbgAbs { 0 };

	// Emulated vertical-blank "interrupt" (rdna4-vbl=1). IOFramebuffer
	// only engages its frame-pacing machinery (CVDisplayLink timestamps,
	// deferred cursor moves, vbl throttling) if the subclass provides VBL
	// service via registerForInterruptType — which we cannot do from real
	// hardware without an IH-ring interrupt handler. A workloop timer at the
	// EDID refresh period is the standard substitute for a scanout-less
	// driver and gives WindowServer a steady heartbeat to pace against.
	bool               vblRequested { false };
	IOFBInterruptProc  vblProc   { nullptr };
	OSObject          *vblTarget { nullptr };
	void              *vblRef    { nullptr };
	IOTimerEventSource *vblTimer { nullptr };
	uint32_t           vblPeriodUS { 16667 };  // refined from the sink's EDID
	uint32_t           vblPeriodNs { 16666667 };  // 0.0.65: the exact period the absolute schedule advances by (same EDID refinement)
	uint64_t           vblNextAbs { 0 };       // 0.0.65: the Mach-time deadline of the next tick (armVBL)
	bool               vblEnabled { false };
	void fireVBL(IOTimerEventSource *sender);
	void armVBL(IOTimerEventSource *t, bool restart);
	void setVblMilliHz(uint32_t mhz);
	// Hardware-cursor diagnosis (NVRAM rdna4-hwcur2=1 only): IOFramebuffer's shared cursor state every 250 ms
	IOTimerEventSource *shmDbgTimer { nullptr };
	uint32_t shmDbgTicks { 0 }, curImgCalls { 0 }, curImgLastRc { 0 }, curStateAll { 0 }, curStateLastVis { 0 };
	void fireShmDbg(IOTimerEventSource *sender);
	// CM_BYPASS on pipe 0 (the GOP leaves 1; on DCN 4.01 the cursor blend sits inside the CM, so the sprite never shows)
	uint64_t curCmAbs { 0 }; uint32_t curCmFixes { 0 }, curCmRefused { 0 }, curCmHeld { 0 };
	void cursorCmFix();
	// 0.0.52b: the kernel driver may register after this driver's initHWCursor; the offer is then decided when macOS first asks
	bool hwCursorAutoPending { false };
	void cursorAutoOffer();

public:
	IOReturn doI2CRequest(UInt32 bus, IOI2CBusTiming *timing, IOI2CRequest *request) override;
	// IOService
	IOService *probe(IOService *provider, SInt32 *score) override;
	bool       start(IOService *provider) override;
	void       stop(IOService *provider) override;
	void       free() override;
	IOReturn callPlatformFunction(const OSSymbol *, bool, void *, void *, void *, void *) override;

	// IOFramebuffer — hardware bring-up
	IOReturn enableController() override;

	// IOFramebuffer — memory
	IODeviceMemory *getApertureRange(IOPixelAperture aperture) override;
	IODeviceMemory *getVRAMRange() override;

	// IOFramebuffer — pixel / mode description
	const char *getPixelFormats() override;
	IOItemCount getDisplayModeCount() override;
	IOReturn    getDisplayModes(IODisplayModeID *allDisplayModes) override;
	IOReturn    getInformationForDisplayMode(IODisplayModeID displayMode,
	                                          IODisplayModeInformation *info) override;
	UInt64      getPixelFormatsForDisplayMode(IODisplayModeID displayMode,
	                                          IOIndex depth) override;
	IOReturn    getPixelInformation(IODisplayModeID displayMode, IOIndex depth,
	                                IOPixelAperture aperture,
	                                IOPixelInformation *pixelInfo) override;

	// IOFramebuffer — current mode
	IOReturn getCurrentDisplayMode(IODisplayModeID *displayMode, IOIndex *depth) override;
	IOReturn setDisplayMode(IODisplayModeID displayMode, IOIndex depth) override;
	// HDR stage 1
	IOReturn getTimingInfoForDisplayMode(IODisplayModeID displayMode, IOTimingInformation *info) override;
	IOReturn validateDetailedTiming(void *description, IOByteCount descripSize) override;
	IOReturn setDetailedTimings(OSArray *array) override;

	// IOFramebuffer — attributes / connection
	IOReturn    getAttribute(IOSelect attribute, uintptr_t *value) override;
	// Receives kIOPowerAttribute — IOFramebuffer's mechanism for asking the
	// subclass to carry out a power state change (0 off, 1 doze, 2 on).
	IOReturn    setAttribute(IOSelect attribute, uintptr_t value) override;
	IOItemCount getConnectionCount() override;
	IOReturn    getAttributeForConnection(IOIndex connectIndex, IOSelect attribute,
	                                      uintptr_t *value) override;
	IOReturn    setAttributeForConnection(IOIndex connectIndex, IOSelect attribute,
	                                      uintptr_t value) override;

	// Display rotation. IOFBScalerInfo says kIOScaleCanRotate, so System Settings offers the rotation menu; WindowServer draws the
	// rotated desktop itself into the panel-sized surface. IOFramebuffer records the choice in the IOFBTransform property (kIOFBSwapAxes 1,
	// kIOFBInvertX 2, kIOFBInvertY 4), caught here in setProperty. While rotated the hardware pointer is refused (macOS draws the pointer).
	// Gate: NVRAM / boot-arg rdna4-rotate (absent = on where the Navi 48 defaults apply, 0 = off).
	using IOFramebuffer::setProperty;
	bool setProperty(const OSSymbol *aKey, OSObject *anObject) override;
	// How CoreDisplay rotates (learned from Vermilion's notes, no code taken): it asks only when IOFBProbeOptions has kIOFBSetTransform
	// (0x400) and no IOFBScalerInfo is published; after the connect change it turns every driver mode that has a detailed timing into a
	// rotated one (same raster, desktop size swapped at 90 / 270, rotate bits in scalerFlags), passes each through validateDetailedTiming,
	// then setDetailedTimings with its own ids (0x80000000 | seed). A validated description that carries kDisplayModeAcceleratorBackedFlag
	// makes WindowServer turn the desktop on the GPU itself and hand raster-sized frames: the scanout copy stays as it is.
	void rotPublishProbe();
	struct RotMode { uint32_t coreId, baseId, flags, dw, dh; };
	static constexpr unsigned kRotMax = 96;
	RotMode rotTab[kRotMax] {};
	uint32_t rotCount {0}, rotCurrent {0};
	uint32_t rotValidOk {0}, rotValidNo {0}, rotSets {0}, rotLogs {0};
	bool rotMatch(const IODetailedTimingInformationV2 &d, uint32_t *baseOut);
	int rotFind(uint32_t id) const;
	void rotPublishState(const char *why);
	uint32_t rotGate {0};
	uint32_t fbTransform {0};   // kIOScaleRotateFlags form (0x10 swap, 0x20 invert x, 0x40 invert y)
	uint32_t rotChanges {0};

	// IOFramebuffer — DDC/EDID (serves the block cached by probeEDID so the
	// OS sees the real display identity instead of a generic panel)
	bool     hasDDCConnect(IOIndex connectIndex) override;
	IOReturn getDDCBlock(IOIndex connectIndex, UInt32 blockNumber,
	                     IOSelect blockType, IOOptionBits options,
	                     UInt8 *data, IOByteCount *length) override;

	// IOFramebuffer — hardware cursor
	IOReturn setCursorImage(void *cursorImage) override;
	IOReturn setCursorImageBody(void *cursorImage);
	IOReturn setCursorState(SInt32 x, SInt32 y, bool visible) override;

	// IOFramebuffer — interrupts (timer-emulated VBL)
	IOReturn registerForInterruptType(IOSelect interruptType,
	                                  IOFBInterruptProc proc, OSObject *target,
	                                  void *ref, void **interruptRef) override;
	IOReturn unregisterInterrupt(void *interruptRef) override;
	IOReturn setInterruptState(void *interruptRef, UInt32 state) override;

	// Report that this framebuffer's console is already usable so IOGraphics
	// does not attempt to reprogram hardware we cannot drive.
	bool isConsoleDevice() override;
	// The drawing sizes of ANY panel (src/hidpigen.hpp), used when the monitor is not the qualified one (mode level 0); computed
	// once in start() from the panel size. Kept LAST so that no member of 0.0.32 moves.
	rdna4hidpi::Sizes genSizes {};
	// (Navi48MainRates.h) the table (taken once, only before macOS has asked for the mode list), the switch, what the pipe scans.
	n48mainrates::Row mainRows[n48mainrates::kMaxRows] {};
	volatile uint32_t mainRowCount {0};
	volatile uint32_t listServed {0};      // macOS asked for the mode list: from now on the list never changes
	uint32_t mainSwitch {0};               // NVRAM navi48-mainrates=1, or an RX 9060 XT without navi48-nomainrates=1 (0.0.45; read in start())
	volatile uint32_t mainNowId {0}, mainNowMilliHz {0};
	// (S3 resume) this boot is armed for the kernel driver's S3 resume (initForPM); the last power request was "system sleep" (0)
	bool s3ResumeBoot {false}, s3WasAsleep {false};
	// The kernel assertion that keeps macOS from starting an idle sleep (initForPM); 0 = none. Kept last.
	uint64_t idleSleepAssertion {0};
};

#endif /* RDNA4FB_hpp */
