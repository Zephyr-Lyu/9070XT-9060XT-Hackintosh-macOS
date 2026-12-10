// VCN50-BEGIN
#include "amd/vcn50.h"
// VCN50-END
// VCN45-BEGIN
#include "amd/psp_owner.h"
// VCN45-END
//
//  Navi48Bringup.cpp — bring-up service: read-only survey by default, PSP
//  bootloader chain when navi48-psp=1.
//
// VCN43-BEGIN
#include "amd/vcn_runtime.h"
// VCN43-END
// HDMI47-BEGIN
#include "dcn/navi48_hdmiretime.h"
// VTGVA-BEGIN
#include "Navi48GvaABI.h"
static bool gGvaLatched = false;   // NVRAM navi48-gva=1, latched once in start
bool navi48_gva_latched() { return gGvaLatched; }   // VTGVA2
void navi48_gva_alias_withdraw();   // REVIEW 957: Navi48UserClient.cpp
// VTGVA-END
// HDMI47-END
#include "Navi48Bringup.hpp"
#include "apple/Navi48Ttl.hpp"
#include "apple/AppleTtlHook.hpp"
#include "apple/AppleHardwareHook.hpp"
#include "apple/pairing_policy.h"
#include "regs.hpp"
#include "amd/amdgpu_discovery.h"
#include "amd/vcn_stage.h"
#include "amd/amdgpu_init.h"
#include "amd/n48_vmfault_pure.h"   // roadmap-4k160 0.0.817 (C3d)
#include "amd/amdgpu_regs.h"
#include "amd/n48_ports_pure.h"
#include "amd/n48_role_pure.h"   // 878: which display the firmware lit
#include "amd/n48_mainhdmi_pure.h"   // An HDMI monitor as the main display
#include "amd/amdgpu_sdma.h"
#include "amd/card_profile.h"   // UNI: one kext for Navi 48 + Navi 44
#include "fw/fw_table.h"
#include "Navi48MetalNub.hpp"   // Terminate a published Metal nub at stop
#include "Navi48DisplayNub.hpp"       // Fbpublish 2
#include "Navi48DmubPsp.h"            // (C3 M-B2) the native boot starts the DAL firmware itself before the second DisplayPort link
#include "Navi48DmubBoot.h"
#include "Navi48Dp2ABI.h"
#include "amd/display_memory_observer.h"
#include <libkern/c++/OSData.h>
#include "amd/native_s1b.h"   // (native S1b) navi48-native=1, default OFF
#include "amd/native_s1c.h"   // N1c_latch_pci_bars
#include "Navi48NativeClient.hpp"   // (native S1c) the N48N user client
#include "Navi48UserClient.hpp"
#include "dcn/navi48_dcn.hpp"
#include "dcn/navi48_dp2_engine_rows_pure.h"   // option 4, stage 5: n48e2r::boot (the 4K as the second display)
#include "dcn/navi48_hdmic_why.h"   // The HdmiC adoption (NVRAM navi48-n44hdmirates)
// HDMI40-BEGIN
#include "dcn/navi48_hdmiedid.hpp"
// HDMI40-END
#include "dcn/navi48_scanout_pure.h"   // (native S2a) n48scan::accel_exempt
#include "amd/native_disp.h"            // (#11 11h.2) the display pipe glue (boot-arg navi48-metal-disp=1)
#include "amd/native_disp_pure.h"
#include "amd/n48_kc_profile_pure.h"     // macOS 26 / macOS 27 profile
#include <libkern/version.h>
#include "amd/native_agdc_pure.h"      // (#11 11h.3) the native AGDC service (verb 88)
#include "amd/native_g1_pure.h"        // (GPU-apps G1) hangtest / hangrecover / hangstat (verbs 100..102, boot-arg navi48-g1=1)
#include "amd/native_g5_pure.h"        // (GPU-apps G5 Stage 1) sessstat page 5 (boot-arg navi48-g5=1)
#include "amd/native_g2_pure.h"        // (GPU-apps G2) sessstat (verb 103, boot-arg navi48-multisession=1)
#include "amd/native_g4_pure.h"        // (GPU-apps G4) appallow (verb 104, boot-args navi48-apps=1 + navi48-multisession=1)
#include "dcn/navi48_fbname.hpp"
#include <IOKit/IOLib.h>
#include "amd/amdgpu_smu.h"
#include <IOKit/IOMessage.h>
#include <IOKit/pwr_mgt/RootDomain.h>
#include <kern/thread.h>            // current_thread() - the MM-window priority owner identity
#include <sys/proc.h>               // build 0.0.512 Part B: proc_selfpid/proc_name on the clock88w watch lines
#include <sys/vnode.h>              // 844 (N1): the "not headless" marker file is created from the kernel
#include <sys/fcntl.h>
#include <libkern/OSKextLib.h>       // 844 (N1): OSKextLoadKextWithIdentifier for the accelerator kext
#include <IOKit/IODeviceTreeSupport.h>   // 844 (N1): gIODTPlane, the /options (NVRAM) node
#include "apple/gfx_clock88.h"      // build 0.0.512 Part B: the clock88 watch (pure)
#include "apple/gfx_ks81.h"         // The marker-holder gate in switch 37's yield (pure)
#include "apple/gfx_sk82.h"         // Switch 82, the byte-identical re-copy skip (pure)
#include <IOKit/IOMemoryDescriptor.h> // The source re-read under gSk82Lock (readBytes)
#include <kern/clock.h>             // clock_get_uptime/absolutetime_to_nanoseconds - the owner's wait and non-owner
#include "apple/scanout_copy.h"
#include "apple/gfx_flipmode.h"
#include "apple/scanout_full.h"
#include "apple/display_pipe_guard.h"
#include "apple/sdma_gcr.h"
#include "apple/sdma_dcc.h"
#include "Navi48BringupInternal.hpp"
                                     // yields are both timed (mirrors AppleHardwareHook.cpp's n48_pol_ns)

extern "C" {
extern const uint8_t fw_psp_14_0_3_sos[];
extern const size_t  fw_psp_14_0_3_sos_size;
}

OSDefineMetaClassAndStructors(Navi48Bringup, IOService)

namespace {
// Everything the kext puts in VRAM fits in this span above vramBase:
//   +0x000000 fw_pri (1 MiB)   +0x100000 PSP ring/cmd/fence   +0x200000 TMR (4 MiB)
//   +0x1000000 fw_buf (8 MiB)  — mirrors mac-amdgpu's layout, relocated.
constexpr uint64_t kBringupSpan   = 32ULL << 20;
constexpr uint64_t kOneMiB        = 1ULL << 20;
constexpr uint64_t kFallbackBase  = 64ULL << 20;   // if the console FB can't be located
constexpr uint64_t kMaxBar0Map    = n48rebar::kMaxBar0Map;   // (ReBAR item 1) 1 GiB, what Tahoe's IOPCIFamily can size; never map more aperture than this (was 256 MiB)

// Drain write-combining buffers so BAR0 writes are visible to the GPU before
// we ring its doorbell registers.
inline void storeFence() { __asm__ __volatile__("sfence" ::: "memory"); }

// n48::HwAccess adapter: keeps the IOKit class single-inheritance.
struct HwBridge final : n48::HwAccess {
	Navi48Bringup *o;
	explicit HwBridge(Navi48Bringup *owner) : o(owner) {}
	uint32_t regReadIp (uint16_t h, uint8_t i, uint8_t s, uint32_t d) override { return o->regReadIp(h, i, s, d); }
	bool     regWriteIp(uint16_t h, uint8_t i, uint8_t s, uint32_t d, uint32_t v) override { return o->regWriteIp(h, i, s, d, v); }
	bool     vramWrite (uint64_t off, const void *src, size_t len) override { return o->vramWrite(off, src, len); }
	bool     vramMemset(uint64_t off, uint8_t v, size_t len) override { return o->vramMemset(off, v, len); }
};
} // namespace

// ---------------------------------------------------------------------------
// BAR5 register harness
// ---------------------------------------------------------------------------

// (review item A) read every PCI BAR of this GPU ONCE, at start, from the IOPCIDevice: the six BAR registers and the expansion ROM, each through getDeviceMemoryWithRegister (the
// FULL assigned range: BAR0 is 16 GiB on a ReBAR boot, not the 256 MiB window bar0Size maps; a 64-bit BAR is one range, its upper-half register yields none). Hands the list to
// native_s1c.cpp, which keeps it (first writer wins) and refuses any BoImportHost page inside one. Read-only: config-space reads and registry data, no register write.
// (ReBAR item 5) the BAR0 range is the UNION of IOPCIFamily's and our own config-space one (base from the BAR0/BAR1 dwords, size from the ReBAR capability, read-only). A BAR0 that IOPCIFamily dropped
// (it publishes length 0 for a BAR it cannot size) is therefore still guarded, and a disagreement refuses the native client open (n1c_latch_bar0_conflict).
static n48rebar::Census readRebarCensus(IOPCIDevice *pci) {
	return n48rebar::census_read([pci](uint32_t o) -> uint32_t { return pci->configRead32(o); });
}
static uint64_t readCfgBar0(IOPCIDevice *pci) {
	const uint32_t lo = pci->configRead32(kIOPCIConfigBaseAddress0);
	const uint32_t hi = ((lo & 0x6) == 0x4) ? pci->configRead32(kIOPCIConfigBaseAddress1) : 0;
	return n48rebar::cfg_bar_addr(lo, hi);
}
static void latchPciBars(IOPCIDevice *pci) {
	static const UInt8 kRegs[] = { kIOPCIConfigBaseAddress0, kIOPCIConfigBaseAddress1, kIOPCIConfigBaseAddress2, kIOPCIConfigBaseAddress3,
	                                  kIOPCIConfigBaseAddress4, kIOPCIConfigBaseAddress5, kIOPCIConfigExpansionROMBase };
	uint64_t base[7] = {}, size[7] = {};
	uint32_t n = 0;
	uint64_t io0Base = 0, io0Len = 0;
	for (uint32_t i = 0; i < 7u; i++) {
		// An I/O-space BAR (config-space bit 0 = 1, e.g. Navi 44's BAR4 at port 0xe000) is a PORT range, not physical memory.
		// Latching it refused every host import that held the RAM page at the same number (tester: 4781 refusals of pa 0xe000).
		if (kRegs[i] != kIOPCIConfigExpansionROMBase && (pci->configRead32(kRegs[i]) & 1u)) {
			N48LOG("pci bars: register %#x is an I/O-port BAR: not a memory range, skipped", kRegs[i]);
			continue;
		}
		IODeviceMemory *m = pci->getDeviceMemoryWithRegister(kRegs[i]);
		if (!m) continue;
		const uint64_t len = m->getLength();
		if (len == 0) continue;
		base[n] = (uint64_t)m->getPhysicalAddress(); size[n] = len; n++;
		if (i == 0) { io0Base = base[n - 1]; io0Len = len; }
		N48LOG("pci bars: register %#x -> [%#llx, +%#llx)", kRegs[i], (unsigned long long)base[n - 1], (unsigned long long)len);
	}
	// The config-space BAR0 and the ReBAR capability's current size, then the union.
	const n48rebar::Census cen = readRebarCensus(pci);
	const int e0 = n48rebar::census_entry(cen, 0u);
	const uint64_t cfgLen = (cen.found && e0 >= 0) ? n48rebar::entry_bytes(cen.e[e0].ctrlReg) : 0ull;
	const uint64_t cfgBase = readCfgBar0(pci);
	const n48rebar::LatchOut u = n48rebar::bar0_latch(io0Base, io0Len, cfgBase, cfgLen);
	if (u.have) {
		if (io0Len != 0 && n > 0 && base[0] == io0Base) { base[0] = u.base; size[0] = u.len; }              // BAR0 is entry 0 when IOPCIFamily published it
		else if (n < 7u) { for (uint32_t k = n; k > 0; k--) { base[k] = base[k - 1]; size[k] = size[k - 1]; } base[0] = u.base; size[0] = u.len; n++; }   // a dropped BAR0 is added
		N48LOG("pci bars: BAR0 union [%#llx, +%#llx) (IOPCIFamily [%#llx, +%#llx), config space %#llx, ReBAR size %#llx)%s", (unsigned long long)u.base, (unsigned long long)u.len,
		       (unsigned long long)io0Base, (unsigned long long)io0Len, (unsigned long long)cfgBase, (unsigned long long)cfgLen, u.conflict ? " - DISAGREE" : "");
	}
	amdgpu::n1c_latch_bar0_conflict(u.conflict);
	amdgpu::n1c_latch_pci_bars(base, size, n);
}

bool Navi48Bringup::mapRegisters() {
	IODeviceMemory *bar = pciDevice->getDeviceMemoryWithRegister(kIOPCIConfigBaseAddress5);
	if (!bar) { N48LOG("mmio: BAR5 not present/assigned"); return false; }
	rmmioMap = bar->map();
	if (!rmmioMap) { N48LOG("mmio: failed to map BAR5"); return false; }
	rmmio     = reinterpret_cast<volatile uint32_t *>(rmmioMap->getVirtualAddress());
	rmmioSize = rmmioMap->getLength();
	N48LOG("mmio: BAR5 mapped, %zu KiB", rmmioSize / 1024);
	return rmmio != nullptr;
}

void Navi48Bringup::unmapRegisters() {
	rmmio = nullptr; rmmioSize = 0;
	if (rmmioMap) { rmmioMap->release(); rmmioMap = nullptr; }
}

uint32_t Navi48Bringup::regRead32(uint32_t byteOffset) const {
	if (!rmmio || byteOffset + 4 > rmmioSize) return 0xFFFFFFFF;
	return rmmio[byteOffset / 4];
}

bool Navi48Bringup::regWrite32(uint32_t byteOffset, uint32_t value) {
	if (!rmmio || byteOffset + 4 > rmmioSize) return false;
	rmmio[byteOffset / 4] = value;
	return true;
}

uint32_t Navi48Bringup::regReadIp(uint16_t hwId, uint8_t inst, uint8_t seg, uint32_t dword) {
	uint32_t off;
	if (!ipDiscovery.isValid() || !ipDiscovery.regByteOffset(hwId, inst, seg, dword, off)) return 0xFFFFFFFF;
	return regRead32(off);
}

bool Navi48Bringup::regWriteIp(uint16_t hwId, uint8_t inst, uint8_t seg, uint32_t dword, uint32_t value) {
	const bool display=hwId==IpDiscovery::HwDmu;
	if(display&&!n48dcn::displayTopologyWriterEnter())return false;
	struct Release {bool display;~Release(){if(display)n48dcn::displayTopologyWriterLeave();}} release{display};
	uint32_t off;
	if (!ipDiscovery.isValid() || !ipDiscovery.regByteOffset(hwId, inst, seg, dword, off)) return false;
	return regWrite32(off, value);
}

uint32_t Navi48Bringup::vramRead32(uint64_t pos) const {
	if (!rmmio) return 0xFFFFFFFF;
	rmmio[n48::kMMIndexHiDword] = static_cast<uint32_t>(pos >> 31);
	rmmio[n48::kMMIndexDword]   = (static_cast<uint32_t>(pos) & 0x7ffffffc) | 0x80000000u;
	return rmmio[n48::kMMDataDword];
}

// ---------------------------------------------------------------------------
// BAR0 VRAM aperture
// ---------------------------------------------------------------------------

// (ReBAR items 2, 3, 6) plan BEFORE mapping. The inputs: IOPCIFamily's BAR0 range, config space's BAR0 address, the ReBAR capability's current BAR0 size (READ-ONLY; the capability is never written),
// the VRAM size and the hi-pool reserve. A refusal maps nothing: the ladder stops at "no-bar0" and the machine keeps its CPU desktop (RDNA4FB), exactly as with no BAR0. The census is published as registry
// properties and logged either way. The console is added by finishVramPlan once it has been located.
bool Navi48Bringup::mapVramAperture() {
	IODeviceMemory *bar = pciDevice->getDeviceMemoryWithRegister(kIOPCIConfigBaseAddress0);
	if (!bar) { N48LOG("vram: BAR0 not present/assigned"); return false; }
	const uint64_t fullLen = bar->getLength();
	const n48rebar::Census cen = readRebarCensus(pciDevice);
	{
		const int e0 = n48rebar::census_entry(cen, 0u), e2 = n48rebar::census_entry(cen, 2u);
		N48LOG("rebar census: extended config %s; Resizable BAR capability %s at %#x, %u entr%s", cen.extReadable ? "readable" : "UNREADABLE (all ones)", cen.found ? "found" : "NOT found", cen.capOff, cen.n, cen.n == 1 ? "y" : "ies");
		setProperty("ReBAR,Found", cen.found);
		setProperty("ReBAR,ExtConfigReadable", cen.extReadable);
		if (cen.found) setProperty("ReBAR,CapOffset", (uint64_t)cen.capOff, 32);
		for (uint32_t k = 0; k < 2u; k++) {
			const int e = k == 0 ? e0 : e2;
			const char *nm = k == 0 ? "BAR0" : "BAR2";
			if (e < 0) { N48LOG("rebar census: %s has no resizable entry", nm); continue; }
			const uint32_t cap = cen.e[e].capReg, ctl = cen.e[e].ctrlReg;
			N48LOG("rebar census: %s capability dword %#010x (supported sizes mask %#x, bit k = 1 MiB << k), control dword %#010x -> current size code %u = %llu MiB", nm, cap, n48rebar::entry_supported_mask(cap), ctl,
			       n48rebar::entry_code(ctl), (unsigned long long)(n48rebar::entry_bytes(ctl) >> 20));
			char key[40];
			snprintf(key, sizeof(key), "ReBAR,%s,SupportedMask", nm); setProperty(key, (uint64_t)n48rebar::entry_supported_mask(cap), 32);
			snprintf(key, sizeof(key), "ReBAR,%s,CurrentMB", nm);     setProperty(key, (uint64_t)(n48rebar::entry_bytes(ctl) >> 20), 64);
		}
	}
	const uint64_t cfgAddr = readCfgBar0(pciDevice);
	const int e0 = n48rebar::census_entry(cen, 0u);
	rebarFound = cen.found && e0 >= 0;
	rebarMask = rebarFound ? n48rebar::entry_supported_mask(cen.e[e0].capReg) : 0u;
	rebarCurMB = rebarFound ? (n48rebar::entry_bytes(cen.e[e0].ctrlReg) >> 20) : 0ull;
	if (rebarFound) N48LOG("rebar census: BAR0 offers sizes mask %#x, smallest %llu MiB, current %llu MiB (ResizeAppleGpuBars code for 'smallest' = the lowest set bit)", rebarMask, (unsigned long long)(n48rebar::entry_min_bytes(rebarMask) >> 20), (unsigned long long)rebarCurMB);
	n48rebar::PlanIn pin {};
	pin.ioLen = fullLen; pin.ioAddr = (uint64_t)bar->getPhysicalAddress(); pin.cfgAddr = cfgAddr;
	pin.rebarPresent = cen.found && e0 >= 0; pin.rebarBytes = pin.rebarPresent ? n48rebar::entry_bytes(cen.e[e0].ctrlReg) : 0ull;
	pin.vramBytes = static_cast<uint64_t>(vramMB) << 20; pin.hiReserve = amdgpu::kVramHiTotalReserve;
	pin.consoleOff = n48rebar::kNoConsole; pin.consoleLen = 0; pin.mapCap = kMaxBar0Map;
	const n48rebar::PlanOut pl = n48rebar::plan_bar0(pin);
	N48LOG("vram: BAR0 plan: IOPCIFamily [%#llx, +%llu MiB), config space %#llx, ReBAR %s %llu MiB, VRAM %llu MiB -> %s%s (map %llu MiB, vramLimit %llu MiB)", (unsigned long long)pin.ioAddr, (unsigned long long)(pin.ioLen >> 20),
	       (unsigned long long)pin.cfgAddr, pin.rebarPresent ? "current" : "absent", (unsigned long long)(pin.rebarBytes >> 20), (unsigned long long)(pin.vramBytes >> 20),
	       pl.ok ? "OK" : "REFUSED: ", pl.ok ? "" : n48rebar::reason_name(pl.reason), (unsigned long long)(pl.mapLen >> 20), (unsigned long long)(pl.vramLimit >> 20));
	setProperty("BAR0,PlanReason", n48rebar::reason_name(pl.reason));
	if (!pl.ok) { N48LOG("vram: BAR0 refused (%s): nothing is mapped, the native ladder will not run", n48rebar::reason_name(pl.reason)); return false; }
	bar0Plan = pin;
	// Map the planned length: all of a BAR up to 1 GiB; anything larger is capped by kMaxBar0Map.
	const uint64_t winLen  = pl.mapLen;
	IODeviceMemory *win = IODeviceMemory::withSubRange(bar, 0, winLen);
	if (!win) { N48LOG("vram: BAR0 sub-range failed"); return false; }
	bar0Map = win->map(kIOMapWriteCombineCache);
	if (!bar0Map) bar0Map = win->map();
	win->release();                              // the map holds its own reference
	if (!bar0Map) { N48LOG("vram: failed to map BAR0"); return false; }
	bar0     = reinterpret_cast<volatile uint8_t *>(bar0Map->getVirtualAddress());
	bar0Size = bar0Map->getLength();             // item 3: bar0Size is the bytes ACTUALLY mapped
	if (bar0Size != winLen) {
		N48LOG("vram: BAR0 mapped %zu MiB but %llu MiB was planned; refusing", bar0Size >> 20, (unsigned long long)(winLen >> 20));
		unmapVramAperture();
		return false;
	}
	if (fullLen != bar0Size) N48LOG("vram: BAR0 is %llu MiB; mapped the first %zu MiB", fullLen >> 20, bar0Size >> 20);

	bar0Phys = cfgAddr;                          // planned equal to IOPCIFamily's address (plan_bar0 refuses a difference)
	N48LOG("vram: BAR0 aperture phys 0x%llx, %zu MiB, mapped %s", bar0Phys, bar0Size >> 20,
	       (bar0Map->getMapOptions() & kIOMapWriteCombineCache) ? "write-combining" : "uncached");
	setProperty("BAR0,Phys", bar0Phys, 64);
	setProperty("BAR0,SizeMB", static_cast<uint64_t>(bar0Size >> 20), 32);
	return bar0 != nullptr && bar0Size >= 2 * kOneMiB;
}

// The plan again, now that the console is located: judges the console against vramLimit and fixes bar0Limit (what buildDeviceContext hands the allocator as dev.vramLimit).
bool Navi48Bringup::finishVramPlan() {
	n48rebar::PlanIn pin = bar0Plan;
	if (bootFbOff != ~0ULL) { pin.consoleOff = bootFbOff; pin.consoleLen = bootFbLen; }
	const n48rebar::PlanOut pl = n48rebar::plan_bar0(pin);
	if (!pl.ok || pl.mapLen != bar0Size) {
		N48LOG("vram: BAR0 plan with the console: REFUSED (%s; planned map %llu MiB, mapped %zu MiB)", n48rebar::reason_name(pl.reason), (unsigned long long)(pl.mapLen >> 20), bar0Size >> 20);
		return false;
	}
	bar0Limit = pl.vramLimit;
	N48LOG("vram: vramLimit %llu MiB (mapped %zu MiB, VRAM %u MiB, hi reserve %llu MiB)", (unsigned long long)(bar0Limit >> 20), bar0Size >> 20, vramMB, (unsigned long long)(amdgpu::kVramHiTotalReserve >> 20));
	setProperty("BAR0,VramLimitMB", static_cast<uint64_t>(bar0Limit >> 20), 32);
	return true;
}

bool Navi48Bringup::mapDoorbells() {
	if (bar2Map) return true;
	IODeviceMemory *bar = pciDevice->getDeviceMemoryWithRegister(kIOPCIConfigBaseAddress2);
	if (!bar) { N48LOG("doorbell: BAR2 not present/assigned"); return false; }
	{   // (F2) IOPCIFamily's BAR2 address must be config space's (the self-ring aperture is pointed at the config-space one): same equality rule as BAR0
		const uint32_t clo = pciDevice->configRead32(kIOPCIConfigBaseAddress2);
		const uint32_t chi = ((clo & 0x6) == 0x4) ? pciDevice->configRead32(kIOPCIConfigBaseAddress3) : 0;
		if (!n48rebar::bar_addr_agree((uint64_t)bar->getPhysicalAddress(), n48rebar::cfg_bar_addr(clo, chi))) {
			N48LOG("doorbell: BAR2 refused: IOPCIFamily address %#llx != config space %#llx", (unsigned long long)bar->getPhysicalAddress(), (unsigned long long)n48rebar::cfg_bar_addr(clo, chi));
			return false;
		}
	}
	bar2Map = bar->map();                     // uncached: doorbells are MMIO
	if (!bar2Map) { N48LOG("doorbell: failed to map BAR2"); return false; }
	dev.bar2     = reinterpret_cast<volatile uint8_t *>(bar2Map->getVirtualAddress());
	dev.bar2Size = bar2Map->getLength();
	{
		uint32_t lo = pciDevice->configRead32(kIOPCIConfigBaseAddress2);
		uint32_t hi = ((lo & 0x6) == 0x4) ? pciDevice->configRead32(kIOPCIConfigBaseAddress3) : 0;
		dev.bar2Phys = (static_cast<uint64_t>(hi) << 32) | (lo & ~0xFULL);
	}
	N48LOG("doorbell: BAR2 mapped, %zu KiB at phys 0x%llx", dev.bar2Size >> 10, dev.bar2Phys);
	setProperty("BAR2,SizeKB", static_cast<uint64_t>(dev.bar2Size >> 10), 32);
	return dev.bar2 != nullptr;
}

// (F4) after a refusal past the map the machine must be exactly the 'no BAR0' state: the map released, bar0 / bar0Size / bar0Phys / bar0Limit / vramBase all zero (nothing later may use a window the checks refused).
void Navi48Bringup::dropBar0() {
	unmapVramAperture();
	bar0Phys = 0; bar0Limit = 0; vramBase = 0;
}

void Navi48Bringup::unmapVramAperture() {
	bar0 = nullptr; bar0Size = 0;
	if (bar0Map) { bar0Map->release(); bar0Map = nullptr; }
}

uint32_t Navi48Bringup::bar0Read32(uint64_t vramOffset) const {
	if (!bar0 || vramOffset + 4 > bar0Size) return 0xFFFFFFFF;
	return *reinterpret_cast<const volatile uint32_t *>(bar0 + vramOffset);
}

bool Navi48Bringup::vramWrite(uint64_t vramOffset, const void *src, size_t len) {
	if (!bar0 || vramOffset + len > bar0Size) return false;
	const uint8_t *s = static_cast<const uint8_t *>(src);
	volatile uint8_t *d = bar0 + vramOffset;
	size_t i = 0;
	for (; i + 4 <= len; i += 4) {
		uint32_t w; __builtin_memcpy(&w, s + i, 4);
		*reinterpret_cast<volatile uint32_t *>(d + i) = w;
	}
	for (; i < len; i++) d[i] = s[i];
	storeFence();
	return true;
}

bool Navi48Bringup::vramMemset(uint64_t vramOffset, uint8_t value, size_t len) {
	if (!bar0 || vramOffset + len > bar0Size) return false;
	volatile uint8_t *d = bar0 + vramOffset;
	const uint32_t w = static_cast<uint32_t>(value) * 0x01010101u;
	size_t i = 0;
	for (; i + 4 <= len; i += 4) *reinterpret_cast<volatile uint32_t *>(d + i) = w;
	for (; i < len; i++) d[i] = value;
	storeFence();
	return true;
}

// The UEFI GOP framebuffer the kernel console (and IONDRVFramebuffer) draw
// into is VRAM behind BAR0 — Linux reserves it as "stolen VGA memory" at VRAM
// offset 0. Find it so nothing we stage lands on it.
// build 0.0.544 item 4b/4c: the console's size as getConsoleInfo reported it at start (0 until then), for the
// consumers that must follow the resolution (the fill set's members, gfx_fillset.h N48_FS_GEO_*). Written once, here; read-only after.
static uint32_t gN48ConsoleW { 0u }, gN48ConsoleH { 0u };
bool navi48_console_size(uint32_t &w, uint32_t &h) {
	if (!gN48ConsoleW || !gN48ConsoleH) return false;
	w = gN48ConsoleW; h = gN48ConsoleH;
	return true;
}

// The console region for the display pipe's present. Known only when the boot capture located it inside BAR0 and rowBytes * height is its length.
bool Navi48Bringup::consoleGeometry(uint64_t *off, uint64_t *len, uint32_t *w, uint32_t *h, uint32_t *rowBytes) const {
	if (bootFbOff == ~0ULL || bootFbLen == 0 || bootFbRow == 0 || !gN48ConsoleW || !gN48ConsoleH) return false;
	if (bootFbRow * gN48ConsoleH != bootFbLen || bootFbOff + bootFbLen > bar0Size) return false;
	if (off) *off = bootFbOff;
	if (len) *len = bootFbLen;
	if (w) *w = gN48ConsoleW;
	if (h) *h = gN48ConsoleH;
	if (rowBytes) *rowBytes = static_cast<uint32_t>(bootFbRow);
	return true;
}
bool Navi48Bringup::consoleWrite(uint64_t consoleOff, const void *src, size_t len) {
	uint64_t off = 0, clen = 0;
	if (!consoleGeometry(&off, &clen, nullptr, nullptr, nullptr)) return false;
	if (len == 0 || consoleOff > clen || len > clen - consoleOff) return false;              // the write stays inside the console, overflow-safe
	return vramWrite(off + consoleOff, src, len);
}


// Role swap (dcn/navi48_roleswap_pure.h; NVRAM navi48-roleswap=1, a ONE-boot switch written back to 0 when it is read, so a boot that
// goes wrong is followed by an ordinary one). Stage 2: the firmware lit another display on the lowest connector; this driver lights the 4K
// on pipe 0 and the boot goes on as in the qualified layout. Read in captureBootFramebuffer (the console must be sized for the 4K
// before RDNA4FB and this driver's own VRAM plan use it), decided in nativeBoot from the EDIDs, lit after the DAL firmware start.
static bool gRoleSwapArmed = false, gRoleSwapConsole = false;
static uint32_t gRoleSwapFrom = 0xffu, gRoleSwapTo = 0xffu;
namespace { uint32_t nb_nvram_u32(const char *name); }
static bool nb_roleswap_take() { return gRoleSwapArmed; }
bool n48_roleswap_active() { return gRoleSwapTo < n48port::kDpConnectors; }      // the S3 arming refuses a swapped boot
static bool nb_roleswap_disarm() {
	if (nb_nvram_u32("navi48-roleswap") != 1u) return false;
	bool wr = false;
	if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
		if (OSData *zero = OSData::withBytes("0", 1)) {
			wr = options->setProperty("navi48-roleswap", zero);
			(void)options->setProperty("IONVRAM-FORCESYNCNOW-PROPERTY", "navi48-roleswap");
			zero->release();
		}
		options->release();
	}
	const bool ok = wr && nb_nvram_u32("navi48-roleswap") == 0u;
	N48LOG("roleswap: NVRAM navi48-roleswap=1 read and %s", ok ? "written back to 0 (one boot)" : "NOT written back: ignored");
	return ok;
}

bool Navi48Bringup::captureBootFramebuffer() {
	PE_Video video {};
	IOPlatformExpert *platform = getPlatform();
	if (!platform || platform->getConsoleInfo(&video) != kIOReturnSuccess) {
		N48LOG("vram: getConsoleInfo failed — boot framebuffer location unknown");
		return false;
	}
	// Role swap: the firmware lit a display on the lowest connector and another DisplayPort connector has a sink. The console becomes
	// 3840 x 2160 (same base, 32 bpp) BEFORE RDNA4FB reads it and before this driver places its own VRAM above it: the 4K that the
	// native boot lights on pipe 0 scans that size. The EDIDs are checked later (nativeBoot); a mismatch there stops the activation.
	if (!gRoleSwapArmed && nb_roleswap_disarm()) {
		gRoleSwapArmed = true;
		uint32_t be[n48port::kDpConnectors] = {}, hpd[n48port::kDpConnectors] = {}; uint32_t others = 0u;
		IpDiscovery::IpEntry e {};
		const bool regs = ipDiscovery.findIp(IpDiscovery::HwDmu, 0, e) && e.numBases >= 3;
		for (uint32_t i = 0; regs && i < n48port::kDpConnectors; ++i) {
			be[i] = regRead32((e.bases[2] + n48port::kDigBeEn0 + n48port::kEncStride * i) * 4u);
			hpd[i] = regRead32((e.bases[2] + n48port::kHpdStatus0 + 8u * i) * 4u);
		}
		const uint32_t lit = regs ? n48port::discover(be, hpd) : 0xffu;
		for (uint32_t i = 0; regs && i < n48port::kDpConnectors; ++i) if (i != lit && hpd[i] != 0xffffffffu && (hpd[i] & 2u)) ++others;
		const bool small = video.v_width != 3840u || video.v_height != 2160u;
		if (regs && lit < n48port::kDpConnectors && others >= 1u && small && video.v_depth == 32u) {
			PE_Video big = video;
			big.v_width = 3840u; big.v_height = 2160u; big.v_rowBytes = 3840u * 4u; big.v_length = 3840u * 4u * 2160u;
			const IOReturn rc = platform->setConsoleInfo(&big, kPEBaseAddressChange);
			PE_Video now {};
			if (rc == kIOReturnSuccess && platform->getConsoleInfo(&now) == kIOReturnSuccess && now.v_width == 3840u && now.v_height == 2160u) {
				N48LOG("roleswap: the console %lux%lu (rowBytes %lu) is now 3840x2160 (rowBytes 15360) at the same base: the 4K is lit on pipe 0 later in this boot", video.v_width, video.v_height, video.v_rowBytes);
				video = now; gRoleSwapConsole = true;
			} else N48LOG("roleswap: the console could not be resized (rc %#x): the swap is off for this boot", rc);
		} else N48LOG("roleswap: the console is not resized here (lit connector %u, other sinks %u, console %lux%lu depth %lu; RDNA4FB, which starts first, may have done it)", lit, others, video.v_width, video.v_height, video.v_depth);
	}
	// v_baseAddr carries flag bits in its low bits on this platform (RDNA4FB
	// observed 0x840000001); the base itself is page aligned.
	bootFbPhys = static_cast<uint64_t>(video.v_baseAddr) & ~0xFFFULL;
	bootFbLen  = static_cast<uint64_t>(video.v_rowBytes) * video.v_height;
	bootFbRow  = static_cast<uint64_t>(video.v_rowBytes);
	gN48ConsoleW = static_cast<uint32_t>(video.v_width); gN48ConsoleH = static_cast<uint32_t>(video.v_height);   // build 0.0.544 4b
	if (bootFbPhys == 0 || bootFbLen == 0) {
		N48LOG("vram: console info empty (base 0x%llx len 0x%llx)", bootFbPhys, bootFbLen);
		return false;
	}
	const bool inBar0 = bootFbPhys >= bar0Phys && bootFbPhys + bootFbLen <= bar0Phys + bar0Size;
	bootFbOff = inBar0 ? bootFbPhys - bar0Phys : ~0ULL;
	N48LOG("vram: console framebuffer phys 0x%llx %lux%lu rowBytes %lu depth %lu (%llu KiB) -> %s",
	       bootFbPhys, video.v_width, video.v_height, video.v_rowBytes, video.v_depth, bootFbLen >> 10,
	       inBar0 ? "inside BAR0" : "NOT inside BAR0");
	if (inBar0) {
		N48LOG("vram: console framebuffer occupies vram+[0x%llx, 0x%llx)", bootFbOff, bootFbOff + bootFbLen);
		setProperty("BootFB,VramOffset", bootFbOff, 64);
		setProperty("BootFB,Length", bootFbLen, 64);
	}
	return true;
}

bool Navi48Bringup::chooseVramBase() {
	uint64_t base;
	if (bootFbOff != ~0ULL) {
		// First choice: just above the console FB (1 MiB aligned). If that does
		// not fit in the aperture (FB parked at the top), fall back to offset 0
		// provided the whole span ends below the FB.
		base = (bootFbOff + bootFbLen + kOneMiB - 1) & ~(kOneMiB - 1);
		if (base + kBringupSpan > bar0Size) {
			if (kBringupSpan <= bootFbOff) {
				N48LOG("vram: no room above the console FB; using vram+0 (FB starts at 0x%llx)", bootFbOff);
				base = 0;
			} else {
				N48LOG("vram: console FB at vram+0x%llx (%llu KiB) leaves no %llu MiB window in a %zu MiB BAR0; refusing",
				       bootFbOff, bootFbLen >> 10, kBringupSpan >> 20, bar0Size >> 20);
				return false;
			}
		}
	} else {
		base = kFallbackBase;                                             // unknown: assume it is low
		N48LOG("vram: console FB not located in BAR0; using fallback base %llu MiB", base >> 20);
		if (base + kBringupSpan > bar0Size) {
			N48LOG("vram: fallback base does not fit in a %zu MiB BAR0; refusing", bar0Size >> 20);
			return false;
		}
	}
	// Belt and braces: never overlap the console FB whatever the arithmetic said.
	if (bootFbOff != ~0ULL && base < bootFbOff + bootFbLen && base + kBringupSpan > bootFbOff) {
		N48LOG("vram: chosen base overlaps console FB; refusing");
		return false;
	}
	vramBase = base;
	N48LOG("vram: bring-up region vram+[0x%llx, 0x%llx) (%llu MiB in)", vramBase, vramBase + kBringupSpan, vramBase >> 20);
	setProperty("Navi48,VramBaseOffset", vramBase, 64);
	return true;
}

// Write a pattern through BAR0 and read it back through the MM_INDEX/MM_DATA
// indirect window (the path that already read the on-die discovery table).
// Both address VRAM by byte offset; if they agree, BAR0 offset == VRAM offset
// and our MC arithmetic (FB_LOCATION_BASE + offset) stands. Touches only the
// first 16 bytes of our own region.
#include "amd/n48_wc.inc"
// Called once BAR0 is mapped and proven (apertureCheckWindow): times stores into our own first megabyte before and after.
void Navi48Bringup::writeCombineSetup() {
	if (!bar0 || bar0Size < vramBase + 65536u) return;
	static uint64_t save[2048];
	volatile uint8_t *scratch = bar0 + vramBase + 4096u;
	const uint64_t before = n48wc::store_ns(scratch, 2048u, save);
	if (!n48wc::wanted()) {
		N48LOG("write-combine: OFF (boot-arg navi48-wc=0): a store into VRAM through BAR0 takes %llu ns", (unsigned long long)before);
		setProperty("Navi48,WriteCombine", "off (boot-arg)");
		return;
	}
	const uint32_t changed = n48wc::apply();
	const uint64_t after = n48wc::store_ns(scratch, 2048u, save);
	if (changed + n48wc::gAlready != n48wc::gRuns) N48LOG("write-combine: %u CPU(s) ran the change but %u report entry 6 = WC", n48wc::gRuns, changed + n48wc::gAlready);
	N48LOG("write-combine: PAT entry 6 set to WC on %u CPU(s) (%u had it; PAT %#llx -> %#llx): a store into VRAM through BAR0 took %llu ns, now %llu ns",
	       changed, n48wc::gAlready, (unsigned long long)n48wc::gPatBefore, (unsigned long long)(changed ? n48wc::gPatAfter : n48wc::gPatBefore), (unsigned long long)before, (unsigned long long)after);
	char txt[96]; snprintf(txt, sizeof(txt), "PA6=WC on %u CPUs; store %llu ns -> %llu ns", changed + n48wc::gAlready, (unsigned long long)before, (unsigned long long)after);
	setProperty("Navi48,WriteCombine", txt);
	writeCombineOn = true;
}
bool Navi48Bringup::apertureCheck(uint64_t off) {
	const uint32_t pat[4] = { 0x4E343821u, 0xA5C3F00Du, static_cast<uint32_t>(off), static_cast<uint32_t>(~off) };
	uint32_t before[4], mm[4], bar[4];
	for (uint64_t i = 0; i < 4; i++) before[i] = vramRead32(off + 4 * i);
	if (!vramWrite(off, pat, sizeof(pat))) return false;
	for (uint64_t i = 0; i < 4; i++) { mm[i] = vramRead32(off + 4 * i); bar[i] = bar0Read32(off + 4 * i); }
	bool ok = true;
	for (int i = 0; i < 4; i++) ok = ok && mm[i] == pat[i] && bar[i] == pat[i];
	N48LOG("vram: aperture check at vram+0x%llx: wrote %08x %08x %08x %08x; MM window read %08x %08x %08x %08x; "
	       "BAR0 read %08x %08x %08x %08x -> %s (was %08x %08x %08x %08x)",
	       off, pat[0], pat[1], pat[2], pat[3], mm[0], mm[1], mm[2], mm[3], bar[0], bar[1], bar[2], bar[3],
	       ok ? "MATCH" : "MISMATCH", before[0], before[1], before[2], before[3]);
	// (ReBAR item 4) put back the bytes that were there (0.0.662 zeroed them). The restore is read back through the MM window; a byte that does not come back refuses like a mismatch.
	if (!vramWrite(off, before, sizeof(before))) ok = false;
	for (uint64_t i = 0; i < 4; i++) {
		const uint32_t back = vramRead32(off + 4 * i);
		if (back != before[i]) { N48LOG("vram: aperture check at vram+0x%llx: RESTORE FAILED at dword %llu (wanted %08x, read %08x)", off, i, before[i], back); ok = false; }
	}
	return ok;
}

// (ReBAR item 4) three points across the window (n48rebar::aperture_points): proves BAR0 offset == VRAM offset at the bottom, the middle and the top of the planned window, BEFORE the allocator exists
// (stagePSP calls this ahead of buildDeviceContext; the visible pool never starts until all three MATCH). Any mismatch, or a degenerate window, refuses.
bool Navi48Bringup::apertureCheckWindow() {
	uint64_t pt[3] = {};
	if (bar0Limit == 0 || !n48rebar::aperture_points(vramBase, bar0Limit, bar0Size, pt)) {
		N48LOG("vram: aperture check: no valid check points for vramBase %#llx vramLimit %#llx mapped %zu; refusing", (unsigned long long)vramBase, (unsigned long long)bar0Limit, bar0Size);
		setProperty("Navi48,ApertureCheck", "mismatch");
		return false;
	}
	if (!n48rebar::layout_ok(bootFbOff == ~0ULL ? n48rebar::kNoConsole : bootFbOff, bootFbLen, vramBase, pt, vramBase + n48rebar::kVisAllocOffset, bar0Limit)) {
		N48LOG("vram: aperture check: vramBase %#llx, a check point or the visible pool overlaps the console [%#llx, +%#llx) or its 64 KiB cursor; refusing before any write", (unsigned long long)vramBase, (unsigned long long)bootFbOff, (unsigned long long)bootFbLen);
		setProperty("Navi48,ApertureCheck", "mismatch");
		return false;
	}
	bool all = true;
	for (int i = 0; i < 3; i++) all = apertureCheck(pt[i]) && all;     // every point is tried and logged even after a mismatch
	N48LOG("vram: aperture checks at vram+[%#llx, %#llx, %#llx] -> %s", (unsigned long long)pt[0], (unsigned long long)pt[1], (unsigned long long)pt[2], all ? "ALL MATCH" : "MISMATCH");
	setProperty("Navi48,ApertureCheck", all ? "match" : "mismatch");
	return all;
}

// ---------------------------------------------------------------------------
// Read-only survey stages
// ---------------------------------------------------------------------------

bool Navi48Bringup::probeMemSize() {
	uint32_t off = n48::kNbifMemsizeByteFallback, discOff;
	if (ipDiscovery.isValid() &&
	    ipDiscovery.regByteOffset(IpDiscovery::HwNbif, 0, n48::kNbifMemsizeSeg, n48::kNbifMemsizeDword, discOff))
		off = discOff;
	vramMB = regRead32(off);
	if (vramMB == 0 || vramMB == 0xFFFFFFFF) {
		N48LOG("mmio: RCC_CONFIG_MEMSIZE read failed (0x%08x) — MMIO not usable", vramMB);
		return false;
	}
	N48LOG("mmio: VRAM size %u MiB (RCC_CONFIG_MEMSIZE @ 0x%x)", vramMB, off);
	setProperty("VRAM,TotalMB", static_cast<uint64_t>(vramMB), 32);
	setProperty("MMIO,Verified", vramMB >= 1024 && vramMB <= 65536);
	return true;
}

// UNI: the card profile the PCI ID chose (probe) must match what the card's own discovery table says, or the driver stays
// read-only. A proven profile (Navi 48) then continues exactly as 0.0.969; an unproven one (Navi 44) continues only up to the
// stage the tester allows with boot-arg navi48-n44=<stage> (1..17, the navi48-stage numbering; 5 = PSP SOS).
namespace { uint32_t gUnprovenStageCap = ~0u; }   // ~0 = no cap (proven card)
namespace { bool nb_nvram_on(); }   // Defined with nativeBoot() below (the latched NVRAM navi48-nativeboot)
bool Navi48Bringup::cardConfirmed() {
	const amdgpu::CardProfile &c = amdgpu::card();
	IpDiscovery::IpEntry gc = {}, mp0 = {}, mp1 = {}, sd = {};
	const bool hGc = ipDiscovery.findIp(IpDiscovery::HwGc, 0, gc), hP = ipDiscovery.findIp(IpDiscovery::HwMp0, 0, mp0);
	const bool hS = ipDiscovery.findIp(IpDiscovery::HwMp1, 0, mp1), hD = ipDiscovery.findIp(IpDiscovery::HwSdma0, 0, sd);
	const bool match = hGc && hP && hS && hD && amdgpu::card_ver_is(c.gc, gc.major, gc.minor, gc.revision) &&
	                   amdgpu::card_ver_is(c.psp, mp0.major, mp0.minor, mp0.revision) && amdgpu::card_ver_is(c.smu, mp1.major, mp1.minor, mp1.revision) &&
	                   amdgpu::card_ver_is(c.sdma, sd.major, sd.minor, sd.revision);
	uint32_t allow = 0;
	const char *allowFrom = "";
	if (!c.proven) {   // 974: the tester's step comes from the boot-arg, else from NVRAM navi48-n44 (written by RDNA4 Settings; OpenCore's
	                   // "Reset NVRAM" clears it = back to the read-only survey, the way out of a step that hangs)
		if (PE_parse_boot_argn("navi48-n44", &allow, sizeof(allow))) allowFrom = " (boot-arg)";
		else {
			char t[8] = {};
			const size_t l = navi48_nvram_text("navi48-n44", t, sizeof(t) - 1);
			uint32_t v = 0; bool ok = l > 0 && l <= 2;
			for (size_t i = 0; ok && i < l; i++) { if (t[i] < '0' || t[i] > '9') ok = false; else v = v * 10u + static_cast<uint32_t>(t[i] - '0'); }
			if (ok) { allow = v; allowFrom = " (NVRAM)"; }
			else if (l) N48LOG("card: NVRAM navi48-n44 is not a step number 0..99: ignored");
		}
	}
	char s[240];
	snprintf(s, sizeof(s), "%s (%s): discovery GC %u.%u.%u PSP %u.%u.%u SMU %u.%u.%u SDMA %u.%u.%u -> %s%s", c.chip, c.gfx,
	         gc.major, gc.minor, gc.revision, mp0.major, mp0.minor, mp0.revision, mp1.major, mp1.minor, mp1.revision, sd.major, sd.minor, sd.revision,
	         !match ? "MISMATCH, read-only" : c.proven ? "proven profile" : allow ? "unproven profile, tester step allowed" : "unproven profile, read-only (navi48-n44 not set)",
	         allow ? allowFrom : "");
	N48LOG("card: %s", s);
	setProperty("Navi48,CardProfile", s);
	{   // UNI: the graphics layout from the card's own GC table (gfx_gpu_early_init uses it off Navi 48; Navi 48 only cross-checks)
		amdgpu::CardGcInfo gi = {};
		const size_t at = ipDiscovery.binaryOffset();
		if (onDieDisc && at < n48::kDiscTmrSize) amdgpu::card_parse_gc_info(onDieDisc + at, n48::kDiscTmrSize - at, gi);
		amdgpu::card_set_gc_info(gi);
		char g[96];
		if (gi.valid) snprintf(g, sizeof(g), "%u SE x %u SA x %u CU/SA = %u CU, %u RB/SE", gi.se, gi.sa_per_se, gi.cu_per_sa, gi.se * gi.sa_per_se * gi.cu_per_sa, gi.rb_per_se);
		else snprintf(g, sizeof(g), "no valid GC table");
		N48LOG("card: graphics layout from discovery: %s", g);
		setProperty("Navi48,GcLayout", g);
	}
	if (!match) return false;
	if (c.proven) return true;
	if (!allow) return false;
	gUnprovenStageCap = allow > 17u ? 17u : allow;
	setProperty("Navi48,UnprovenStageCap", static_cast<uint64_t>(gUnprovenStageCap), 32);
	// (981, rc4k) tester step 4 (desktop) = step 17 + the one-boot native-boot switch. Latched here, once, before any switch is read.
	if (gUnprovenStageCap == 17u && nb_nvram_on()) {
		__atomic_store_n(&amdgpu::gN48TesterDesktop, 1u, __ATOMIC_RELEASE);
		N48LOG("card: %s tester step 4 (desktop): NVRAM navi48-nativeboot=1 with navi48-n44=17: the native / Metal switches count as set for THIS boot only", c.chip);
		setProperty("Navi48,TesterDesktop", "armed for this boot");
	}
	return true;
}

bool Navi48Bringup::loadOnDieDiscovery() {
	if (!rmmio || vramMB == 0) return false;
	onDieDisc = static_cast<uint8_t *>(IOMalloc(n48::kDiscTmrSize));
	if (!onDieDisc) return false;
	uint64_t pos = (static_cast<uint64_t>(vramMB) << 20) - n48::kDiscTmrOffset;
	uint32_t *dw = reinterpret_cast<uint32_t *>(onDieDisc);
	for (uint32_t i = 0; i < n48::kDiscTmrSize / 4; i++) dw[i] = vramRead32(pos + 4ULL * i);
	N48LOG("discovery: on-die TMR at vram+0x%llx, first dwords %08x %08x", pos, dw[0], dw[1]);
	if (!ipDiscovery.init(onDieDisc, n48::kDiscTmrSize)) {
		N48LOG("discovery: on-die TMR did not validate");
		IOFree(onDieDisc, n48::kDiscTmrSize); onDieDisc = nullptr;
		return false;
	}
	N48LOG("discovery: on-die binary valid, %u IPs", ipDiscovery.ipCount());
	setProperty("Discovery,Source", "on-die TMR");
	setProperty("Discovery,IPCount", static_cast<uint64_t>(ipDiscovery.ipCount()), 16);
	return true;
}

void Navi48Bringup::surveyIPs() {
	struct { uint16_t id; const char *name; } kWanted[] = {
		{ IpDiscovery::HwGc, "GC" }, { IpDiscovery::HwMmhub, "MMHUB" }, { IpDiscovery::HwMp0, "PSP" },
		{ IpDiscovery::HwMp1, "SMU" }, { IpDiscovery::HwSdma0, "SDMA" }, { IpDiscovery::HwOsssys, "IH" },
		{ IpDiscovery::HwNbif, "NBIF" }, { IpDiscovery::HwDmu, "DCN" }, { IpDiscovery::HwHdp, "HDP" },
		{ IpDiscovery::HwUmc, "UMC" },
	};
	for (auto &w : kWanted) {
		IpDiscovery::IpEntry ip;
		if (!ipDiscovery.findIp(w.id, 0, ip)) continue;
		N48LOG("ip: %-5s v%u.%u.%u  (%u segment base%s)", w.name, ip.major, ip.minor, ip.revision,
		       ip.numBases, ip.numBases == 1 ? "" : "s");
		char key[32], ver[16];
		snprintf(key, sizeof(key), "IP,%s", w.name);
		snprintf(ver, sizeof(ver), "%u.%u.%u", ip.major, ip.minor, ip.revision);
		setProperty(key, ver);
	}
}

void Navi48Bringup::surveyPSP() {
	uint32_t boot = regReadIp(IpDiscovery::HwMp0, 0, 0, n48::kPspC2PMsg35);
	uint32_t sol  = regReadIp(IpDiscovery::HwMp0, 0, 0, n48::kPspC2PMsg81);
	uint32_t ring = regReadIp(IpDiscovery::HwMp0, 0, 0, n48::kPspC2PMsg64);
	N48LOG("psp: boot=0x%08x sos=0x%08x ring64=0x%08x  [bootloader %s, sOS %s, C2PMSG_64 resp-flag %s]",
	       boot, sol, ring, (boot & n48::kPspBootReadyBit) ? "READY" : "not-ready",
	       sol ? "ALIVE" : "down", (ring & n48::kPspRespFlagBit) ? "set" : "clear");
	if (sol && sol != 0xFFFFFFFF) {
		uint32_t v58 = regReadIp(IpDiscovery::HwMp0, 0, 0, n48::kPspFwVer58);
		uint32_t v59 = regReadIp(IpDiscovery::HwMp0, 0, 0, n48::kPspFwVer59);
		N48LOG("psp: sOS alive: C2PMSG_81=0x%08x C2PMSG_58=0x%08x C2PMSG_59=0x%08x", sol, v58, v59);
		setProperty("PSP,SOSSignOfLife", static_cast<uint64_t>(sol), 32);
		setProperty("PSP,Alive", true);
	}
}

void Navi48Bringup::surveySMU() {
	uint32_t on = 0;
	if (!PE_parse_boot_argn("navi48-smu", &on, sizeof(on)) || on == 0) return;
	uint32_t regMsg, regParam, regResp;
	if (!ipDiscovery.regByteOffset(IpDiscovery::HwMp1, 0, n48::kSmuSeg, n48::kSmuMsgDword,   regMsg)   ||
	    !ipDiscovery.regByteOffset(IpDiscovery::HwMp1, 0, n48::kSmuSeg, n48::kSmuParamDword, regParam) ||
	    !ipDiscovery.regByteOffset(IpDiscovery::HwMp1, 0, n48::kSmuSeg, n48::kSmuRespDword,  regResp)) {
		N48LOG("smu: MP1 mailbox not in discovery table"); return;
	}
	if (regMsg + 4 > rmmioSize || regParam + 4 > rmmioSize || regResp + 4 > rmmioSize) return;
	auto send = [&](uint32_t msgId, uint32_t param, uint32_t *ret) -> uint32_t {
		rmmio[regResp / 4] = 0; rmmio[regParam / 4] = param; rmmio[regMsg / 4] = msgId;
		uint32_t resp = 0;
		for (int i = 0; i < 500; i++) { resp = rmmio[regResp / 4]; if (resp) break; IOSleep(1); }
		if (ret) *ret = rmmio[regParam / 4];
		return resp;
	};
	uint32_t ret = 0;
	if (send(n48::kSmuMsgTestMessage, 0xC0FFEE, &ret) != n48::kSmuRespOK) { N48LOG("smu: TestMessage not acked"); return; }
	N48LOG("smu: PING OK (ret=0x%08x)", ret);
	if (send(n48::kSmuMsgGetSmuVersion, 0, &ret) == n48::kSmuRespOK) {
		N48LOG("smu: PMFW version %u.%u.%u", (ret >> 16) & 0xff, (ret >> 8) & 0xff, ret & 0xff);
		setProperty("SMU,FirmwareVersion", static_cast<uint64_t>(ret), 32);
	}
	setProperty("SMU,Verified", true);
}

// ---------------------------------------------------------------------------
// navi48-psp=1 — FIRST WRITING STAGE: PSP bootloader chain -> SOS alive
// ---------------------------------------------------------------------------

void Navi48Bringup::stagePSP() {
	uint32_t on = 0;
	if (!PE_parse_boot_argn("navi48-psp", &on, sizeof(on)) || on == 0) on = targetStage >= 5;
	if (on && gUnprovenStageCap < 5u) { N48LOG("psp-stage: navi48-psp ignored: navi48-n44=%u stops before the PSP on %s", gUnprovenStageCap, amdgpu::card().chip); on = 0; }
	if (!on) return;
	N48LOG("psp-stage: requested (navi48-psp=1) — this stage WRITES to VRAM and the PSP mailbox");
	setProperty("PSP,Stage", "requested");

	if (!mapVramAperture())        { N48LOG("psp-stage: no usable BAR0 aperture; aborting"); setProperty("PSP,Stage", "no-bar0"); return; }
	captureBootFramebuffer();      // best effort; chooseVramBase() copes if unknown
	if (!chooseVramBase())         { dropBar0(); setProperty("PSP,Stage", "no-vram-region"); return; }
	if (!finishVramPlan())         { dropBar0(); N48LOG("psp-stage: BAR0 plan refused with the console located; aborting (BAR0 unmapped: the no-BAR0 state)"); setProperty("PSP,Stage", "no-bar0"); return; }
	if (!apertureCheckWindow())    { dropBar0(); N48LOG("psp-stage: aperture check failed — BAR0 offsets are not VRAM offsets here; refusing (BAR0 unmapped: the no-BAR0 state)"); setProperty("PSP,Stage", "aperture-mismatch"); return; }
	writeCombineSetup();

	HwBridge hw(this);
	n48::PspLoader psp(hw);
	const amdgpu::FwBlob *sosBlob = amdgpu::fw_get(amdgpu::FwId::PSP_SOS);   // UNI: the card's own set (Navi 48 = fw_psp_14_0_3_sos, as before)
	if (!sosBlob || !sosBlob->data || !sosBlob->size) {
		N48LOG("psp-stage: no PSP firmware for %s in this build (firmware/%s.bin absent); aborting", amdgpu::card().chip, sosBlob ? sosBlob->name : "?");
		setProperty("PSP,Stage", "no-firmware"); return;
	}
	if (!psp.parseContainer(sosBlob->data, sosBlob->size)) {
		N48LOG("psp-stage: embedded container failed to parse; aborting"); setProperty("PSP,Stage", "bad-container"); return;
	}
	setProperty("PSP,ContainerSOSVersion", static_cast<uint64_t>(psp.sosVersion()), 32);
	if (!psp.setFwPriOffset(vramBase)) { setProperty("PSP,Stage", "bad-fwpri"); return; }
	if (!psp.preflight()) { N48LOG("psp-stage: preflight refused; nothing sent to the PSP"); setProperty("PSP,Stage", "preflight-refused"); return; }
	setProperty("PSP,VramMCBase", psp.mcBase(), 64);
	setProperty("PSP,FwPriMC", psp.fwPriMC(), 64);

// VCN45-BEGIN
	bool ok=false;
	{ n48psp::Guard pspOwner;
	  if(!pspOwner.held)return;
	  ok=psp.runChain();
	  if(!ok)n48psp::poison();
	}
#if 0
// VCN45-END
	const bool ok = psp.runChain();
// VCN45-BEGIN
#endif
// VCN45-END
	setProperty("PSP,Stage", ok ? "sos-alive" : "chain-failed");
	setProperty("PSP,LastStep", psp.lastStep());
	setProperty("PSP,LastStatus", static_cast<uint64_t>(psp.lastBootloaderStatus()), 32);
	if (ok) N48LOG("psp-stage: SUCCESS — SOS alive (sign-of-life 0x%08x)", psp.lastBootloaderStatus());
	else    N48LOG("psp-stage: FAILED at step %s, bootloader status 0x%08x", psp.lastStep(), psp.lastBootloaderStatus());
	surveyPSP();   // record the live state either way
	if (ok && targetStage > 5) {
		if (buildDeviceContext()) { dev.psoCAlive = true; runStages(targetStage); }
	}
}

// roadmap-4k160 841 (C2, "virtual port"; amd/n48_portswap_pure.h): which DisplayPort connector did the firmware light? Read ONCE
// here, with the raw accessor, from the boot state: the enabled DisplayPort back ends (DIG0..2) and their hot-plug lines. Connector 1
// (the layout every engine was qualified on) or anything unclear (none / two lit, hot-plug low, no DMU entry) leaves the exchange OFF.
// Off as well with boot-arg navi48-port=1 (any other value is ignored: the connector is measured, never taken from an argument) and in
// a safe boot. Reads only.
extern "C" void dcn41_dmub_set_port(uint32_t connector);
namespace amdgpu { PortSwapState gPortSwap { 0u, n48port::kHome, 0u, 0u, 0u, 0u, n48port::kHome, n48port::kHome }; uint32_t gPortsIrregular = 0u; }
namespace amdgpu { uint32_t gMainHdmiDdc = 0xffffffffu; }      // The single definition (see amd/amdgpu_regs.h)
static uint32_t gBootBeLit = 0u;      // Bit i = DIGi's back end was enabled when this driver started (i = 0..2; 0.1.130: and 3); read once in resolvePortSwap
static bool gPortExchangeForcedOff = false;      // Boot-arg navi48-port=1 or a safe boot: no exchange of any kind   // the single definition (see amd/amdgpu_regs.h)
namespace amdgpu { volatile uint32_t gN48NoHwAccess = 0u; }
namespace amdgpu { volatile uint32_t gN48MmioWatch = 0u; volatile uint64_t gN48MmioSlot[64] = {}; }      // 10 Dec 2026: the register-access watch of the black box (amd/amdgpu_regs.h)
namespace amdgpu { volatile uint32_t gN48TesterDesktop = 0u; }   // (981) see amd/card_profile.h   // 0.0.977 / 0.0.982: the single definition (see amd/amdgpu_regs.h)

void Navi48Bringup::resolvePortSwap() {
	IpDiscovery::IpEntry e {};
	if (!ipDiscovery.findIp(IpDiscovery::HwDmu, 0, e) || e.numBases < 3) { N48LOG("port: no DMU entry in discovery; the connector exchange stays OFF"); return; }
	const uint32_t seg1 = e.bases[1], seg2 = e.bases[2];
	uint32_t be[n48port::kDpConnectors], hpd[n48port::kDpConnectors], cntl[n48port::kDpConnectors];
	for (uint32_t i = 0; i < n48port::kDpConnectors; ++i) {
		be[i]   = regRead32((seg2 + n48port::kDigBeEn0 + n48port::kEncStride * i) * 4u);
		cntl[i] = regRead32((seg2 + n48port::kDigBeCntl0 + n48port::kEncStride * i) * 4u);
		hpd[i]  = regRead32((seg2 + n48port::kHpdStatus0 + 8u * i) * 4u);
	}
	const uint32_t found = n48port::discover(be, hpd);
	// DIG3's back end too (the fourth transmitter, PHY D: the reference card's HDMI connector), read only; not part of the exchange
	const uint32_t be3 = regRead32((seg2 + n48port::kDigBeEn0 + n48port::kEncStride * 3u) * 4u);
	for (uint32_t i = 0; i < 4u; ++i) { const uint32_t v = i < n48port::kDpConnectors ? be[i] : be3; if (v != 0xffffffffu && (v & 1u)) gBootBeLit |= 1u << i; }
	uint32_t arg = 0u, safe = 0u;
	const bool forcedHome = PE_parse_boot_argn("navi48-port", &arg, sizeof(arg)) && arg == n48port::kHome;
	const bool safeBoot = PE_parse_boot_argn("-x", &safe, sizeof(safe));
	const bool on = n48port::active(found) && !forcedHome && !safeBoot;
	N48LOG("port: DisplayPort back ends enabled %u/%u/%u (BE_CNTL %08x %08x %08x; DIG3 %08x), hot-plug %08x %08x %08x -> monitor on connector %u; exchange 1<->%u %s%s%s",
	       be[0] & 1u, be[1] & 1u, be[2] & 1u, cntl[0], cntl[1], cntl[2], be3, hpd[0], hpd[1], hpd[2], found, found,
	       on ? "ON" : "off", forcedHome ? " (boot-arg navi48-port=1)" : "", safeBoot ? " (safe boot)" : "");
	setProperty("Navi48,DpConnector", static_cast<uint64_t>(found), 32);
	setProperty("Navi48,DpConnectorExchange", on ? kOSBooleanTrue : kOSBooleanFalse);
	gPortExchangeForcedOff = forcedHome || safeBoot;
	// 10 Dec 2026 (877 again, proven on the card 07:54): the live move of the main display needs the card's segments ALSO in a boot whose monitor
	// sits on the home connector (exchange off): 08:00 the move 1 -> 2 was refused as "layout" for exactly that (the segments were 0). The
	// accessors read these four words only while the exchange is on, so setting them changes nothing until a move flips it. Not when the
	// exchange is forced off (boot-arg navi48-port=1, safe boot): then the move stays refused.
	if (!on) {
		if (!gPortExchangeForcedOff) { amdgpu::gPortSwap.seg1 = seg1; amdgpu::gPortSwap.seg2 = seg2; amdgpu::gPortSwap.lo = seg1 + n48port::kWindowLo1; amdgpu::gPortSwap.hi = seg2 + n48port::kWindowHi2; }
		return;
	}
	amdgpu::gPortSwap.port = found; amdgpu::gPortSwap.edidPort = found; amdgpu::gPortSwap.aux = found; amdgpu::gPortSwap.seg1 = seg1; amdgpu::gPortSwap.seg2 = seg2;
	amdgpu::gPortSwap.lo = seg1 + n48port::kWindowLo1; amdgpu::gPortSwap.hi = seg2 + n48port::kWindowHi2;
	dcn41_dmub_set_port(found);
	__atomic_store_n(&amdgpu::gPortSwap.on, 1u, __ATOMIC_RELEASE);
}

// ---------------------------------------------------------------------------
// Compat layer for the ported mac-amdgpu modules (src/amd/*)
// ---------------------------------------------------------------------------

// REVIEW 959-BEGIN: PCIe link power management (ASPM) of the card and of the bridges above it (the switch's two ports and the
// root port). WHY (17 Nov 2026): VCN work on ~4K pictures (12 MB read from system memory per frame) runs 2 - 6 times slower
// whenever the card had a few milliseconds without graphics traffic; FCLK, UCLK and the link SPEED are not it (boot records).
// n48_pcie_describe: read-only (Link Control / Link Status of each hop). n48_pcie_aspm_off: clears the two ASPM enable bits of
// Link Control on each hop, endpoint first (NVRAM navi48-noaspm=1, one boot per arming). Only virtual IOPCIDevice calls.
static unsigned n48_pcie_hops(IOPCIDevice *pci, IOPCIDevice *out[4], UInt8 cap[4]) {
	unsigned n = 0;
	IORegistryEntry *e = pci;
	for (unsigned depth = 0; e && n < 4 && depth < 12; depth++) {
		if (IOPCIDevice *d = OSDynamicCast(IOPCIDevice, e)) {
			UInt8 off = 0;
			if (d->findPCICapability(kIOPCIPCIExpressCapability, &off) && off >= 0x40) { out[n] = d; cap[n] = off; n++; }
		}
		e = e->getParentEntry(gIOServicePlane);
	}
	return n;
}
static void n48_pcie_describe(IOPCIDevice *pci, char *text, size_t bytes) {
	IOPCIDevice *hop[4] = {}; UInt8 cap[4] = {};
	const unsigned n = pci ? n48_pcie_hops(pci, hop, cap) : 0;
	size_t used = 0;
	if (bytes) text[0] = 0;
	for (unsigned i = 0; i < n && used + 48 < bytes; i++) {
		const unsigned ctl = hop[i]->configRead16(static_cast<UInt8>(cap[i] + 0x10)), sta = hop[i]->configRead16(static_cast<UInt8>(cap[i] + 0x12));
		used += static_cast<size_t>(snprintf(text + used, bytes - used, "%s%s ctl %#06x (ASPM %s) sta %#06x", i ? "; " : "", hop[i]->getName(), ctl,
		                                     (ctl & 3u) == 0u ? "off" : (ctl & 3u) == 1u ? "L0s" : (ctl & 3u) == 2u ? "L1" : "L0s+L1", sta));
	}
	if (!n && bytes) snprintf(text, bytes, "no PCI Express capability found");
}
static unsigned n48_pcie_aspm_off(IOPCIDevice *pci) {
	IOPCIDevice *hop[4] = {}; UInt8 cap[4] = {};
	const unsigned n = pci ? n48_pcie_hops(pci, hop, cap) : 0;
	unsigned changed = 0;
	for (unsigned i = 0; i < n; i++) {      // endpoint first, then each port above it
		const UInt16 ctl = hop[i]->configRead16(static_cast<UInt8>(cap[i] + 0x10));
		// the VIRTUAL write (address space + offset): the short form is an inline over extendedConfigWrite16, a symbol this driver does not import
		if (ctl & 3u) { hop[i]->configWrite16(hop[i]->space, static_cast<UInt8>(cap[i] + 0x10), static_cast<UInt16>(ctl & ~3u)); changed++; }
	}
	return changed;
}
// REVIEW 959-END

bool Navi48Bringup::buildDeviceContext() {
	// Stages >= 6 DMA into system memory (IH ring, GART-mapped buffers, MES
	// queues): the PCI nub must be a bus master. Memory space is already on.
	pciDevice->setBusMasterEnable(true);
	N48LOG("dev: PCI command 0x%04x (bus master %s)", pciDevice->configRead16(kIOPCIConfigCommand),
	       (pciDevice->configRead16(kIOPCIConfigCommand) & 0x4) ? "ON" : "off");
	dev.rmmio = rmmio; dev.rmmioSize = rmmioSize;
	dev.bar0 = bar0; dev.bar0Size = bar0Size; dev.bar0Phys = bar0Phys;
	dev.vramSizeBytes = static_cast<uint64_t>(vramMB) << 20;
	dev.vramBase  = vramBase;
	dev.vramLimit = bar0Limit;   // (ReBAR item 3) n48rebar::plan_bar0's clamp (== bar0Size at a 256 MiB BAR0); finishVramPlan has run (stagePSP)
	uint32_t fbBase = regReadIp(IpDiscovery::HwMmhub, 0, 0, 0x0554);
	if (fbBase == 0xFFFFFFFF) { N48LOG("dev: cannot read FB_LOCATION_BASE"); return false; }
	dev.vramMcBase = static_cast<uint64_t>(fbBase & 0x00FFFFFF) << 24;
	if (!amdgpu::fill_ip_base_table(ipDiscovery, dev.ip)) { N48LOG("dev: IP base table incomplete"); return false; }
	N48LOG("dev: context ready — MC base 0x%llx, region vram+[0x%llx, 0x%llx), GC base 0x%x MP0 base 0x%x MMHUB base 0x%x",
	       dev.vramMcBase, dev.vramBase, dev.vramLimit, dev.ip.get(amdgpu::IPBlock::GC),
	       dev.ip.get(amdgpu::IPBlock::MP0), dev.ip.get(amdgpu::IPBlock::MMHUB));
	return true;
}

amdgpu::BringupContext gBringup;   // one ladder per boot; constructed at kext load

// ---- 0.0.977 (re-created in 0.0.982 from the 0.0.981 binary): the final reset ----------------------------------------------------
// macOS never resets a PCI card at restart. A second start without a power cycle then finds the card as this driver left it
// (security OS alive, engines running) and the screen stays black. Linux amdgpu resets the card when it shuts down; this does the
// same reset (SMU debug mailbox: parameter 0, message 2 = Mode1Reset, response 0) from the system's power-off / restart notice.
// Order, as in 0.0.981: once per boot; only when the ladder went past the PSP (stage > 4: otherwise this driver changed nothing);
// the five registers must be inside the mapping; the security OS must be alive (C2PMSG_81); interrupts off; the PCI header is saved,
// bus mastering is switched off, the reset is sent and every later register access of the driver is fenced (gN48NoHwAccess); one
// second later the BARs and the interrupt line are written back (the reset clears them) with bus mastering still off.
namespace {
constexpr uint32_t kMp1DebugParam = 0x0075u;   // regMP1_SMN_C2PMSG_53, BASE_IDX 1
constexpr uint32_t kMp1DebugMsg   = 0x008bu;   // regMP1_SMN_C2PMSG_75, BASE_IDX 1
constexpr uint32_t kMp1DebugResp  = 0x0076u;   // regMP1_SMN_C2PMSG_54, BASE_IDX 1
constexpr uint32_t kDebugMsgMode1Reset = 2u;   // DEBUGSMC_MSG_Mode1Reset
constexpr uint32_t kFinalResetWaitMs = 1000u;
}
void Navi48Bringup::finalReset(const char *why) {
	uint32_t expected = 0u;
	if (!__atomic_compare_exchange_n(&finalResetDone, &expected, 1u, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) return;
	if (!finalResetOn) return;
	const uint32_t reached = static_cast<uint32_t>(gBringup.reached);
	if (reached <= static_cast<uint32_t>(amdgpu::BringupStage::PSPInit)) {
		N48LOG("final-reset: skipped (%s): the ladder stopped at stage %u, this driver did not change the card", why, reached);
		return;
	}
	volatile uint32_t *mm = dev.rmmio;
	const uint32_t mp1 = dev.ip.getBase(amdgpu::IPBlock::MP1, 1), mp0 = dev.ip.get(amdgpu::IPBlock::MP0);
	if (!pciDevice || !mm || mp1 == 0u || mp1 == 0xFFFFFFFFu || mp0 == 0u || mp0 == 0xFFFFFFFFu) {
		N48LOG("final-reset: skipped (%s): registers not mapped or MP0 / MP1 not resolved", why);
		return;
	}
	const uint32_t regs[5] = { mp1 + kMp1DebugParam, mp1 + kMp1DebugMsg, mp1 + kMp1DebugResp,
	                           mp0 + amdgpu::MP0Regs::C2PMSG_35, mp0 + amdgpu::MP0Regs::C2PMSG_81 };
	for (uint32_t i = 0; i < 5u; i++) {
		if (static_cast<size_t>(regs[i]) * 4 + 4 > dev.rmmioSize) {
			N48LOG("final-reset: skipped (%s): register %#x is outside the mapping", why, regs[i]);
			return;
		}
	}
	const uint32_t c35 = mm[regs[3]], c81 = mm[regs[4]];
	if (c81 == 0u || c81 == 0xFFFFFFFFu) {
		N48LOG("final-reset: skipped (%s): the security OS is not running (C2PMSG_81 %#x, C2PMSG_35 %#x): nothing to reset", why, c81, c35);
		return;
	}
	if (intSource) intSource->disable();
	uint32_t cfg[16];
	for (uint32_t i = 0; i < 16u; i++) cfg[i] = pciDevice->extendedConfigRead32(i * 4u);
	const uint16_t cmd = static_cast<uint16_t>(cfg[1] & 0xFFFBu);        // command register with bus mastering off
	pciDevice->extendedConfigWrite16(kIOPCIConfigCommand, cmd);
	mm[regs[0]] = 0u;
	mm[regs[1]] = kDebugMsgMode1Reset;
	mm[regs[2]] = 0u;
	(void)__atomic_exchange_n(&amdgpu::gN48NoHwAccess, 1u, __ATOMIC_SEQ_CST);
	for (uint32_t i = 0; i < kFinalResetWaitMs; i++) IODelay(1000);
	for (uint32_t off = kIOPCIConfigBaseAddress0; off < 0x28u; off += 4u) pciDevice->extendedConfigWrite32(off, cfg[off / 4u]);
	pciDevice->extendedConfigWrite32(kIOPCIConfigInterruptLine, cfg[15]);
	pciDevice->extendedConfigWrite16(kIOPCIConfigCommand, cmd);
	const uint32_t a35 = mm[regs[3]], a81 = mm[regs[4]];
	const char *verdict =
	    (a35 == 0xFFFFFFFFu && a81 == 0xFFFFFFFFu) ? "registers unreadable after the reset (expected in a VM: the host owns the real BARs)" :
	    a81 != 0u ? "NOT RESET: the security OS still reports in" :
	    (a35 & 0x80000000u) ? "POWER-ON STATE: bootloader ready, security OS down" : "security OS down, bootloader not ready yet";
	N48LOG("final-reset: (%s) mode-1 reset sent. before: C2PMSG_35 %#x C2PMSG_81 %#x; after %u ms: C2PMSG_35 %#x C2PMSG_81 %#x -> %s",
	       why, c35, c81, kFinalResetWaitMs, a35, a81, verdict);
}
// ---- 0.0.989: power-off quiesce -------------------------------------------------------------------------------------------------
// The functions whose PME could wake the board from S5: every IOPCIDevice under the card's switch downstream port (VGA + HDMI audio)
// and each port above the card (SWDS, SWUS, the root port). PMCSR = PM capability + 4: bit 8 PME_En, bit 15 PME_Status (write 1 clears).
static unsigned n48_pme_targets(IOPCIDevice *pci, IOPCIDevice *out[8]) {
	unsigned n = 0;
	if (!pci) return 0;
	IORegistryEntry *parent = pci->getParentEntry(gIOServicePlane);
	if (parent) {      // the card's functions: siblings under the same bridge
		if (OSIterator *it = parent->getChildIterator(gIOServicePlane)) {
			while (OSObject *o = it->getNextObject()) if (IOPCIDevice *d = OSDynamicCast(IOPCIDevice, o)) if (n < 4) out[n++] = d;
			it->release();
		}
	}
	bool self = false; for (unsigned i = 0; i < n; i++) if (out[i] == pci) self = true;
	if (!self && n < 8) out[n++] = pci;
	unsigned ports = 0;
	for (IORegistryEntry *e = parent; e && n < 8 && ports < 3; e = e->getParentEntry(gIOServicePlane))
		if (IOPCIDevice *d = OSDynamicCast(IOPCIDevice, e)) { out[n++] = d; ports++; }
	return n;
}
static void n48_pme_describe(IOPCIDevice *pci, char *text, size_t bytes) {
	IOPCIDevice *t[8] = {}; const unsigned n = n48_pme_targets(pci, t); size_t used = 0;
	if (bytes) text[0] = 0;
	for (unsigned i = 0; i < n && used + 40 < bytes; i++) {
		UInt8 off = 0;
		if (!t[i]->findPCICapability(kIOPCIPowerManagementCapability, &off) || off < 0x40) {
			used += static_cast<size_t>(snprintf(text + used, bytes - used, "%s%s no-PM", i ? "; " : "", t[i]->getName())); continue;
		}
		const unsigned cs = t[i]->configRead16(static_cast<UInt8>(off + 4));
		used += static_cast<size_t>(snprintf(text + used, bytes - used, "%s%s %#06x%s%s", i ? "; " : "", t[i]->getName(), cs,
		                                     (cs & 0x0100u) ? " EN" : "", (cs & 0x8000u) ? " ST" : ""));
	}
	if (!n && bytes) snprintf(text, bytes, "no PCI device");
}
static unsigned n48_pme_off(IOPCIDevice *pci) {
	IOPCIDevice *t[8] = {}; const unsigned n = n48_pme_targets(pci, t); unsigned changed = 0;
	for (unsigned i = 0; i < n; i++) {
		UInt8 off = 0;
		if (!t[i]->findPCICapability(kIOPCIPowerManagementCapability, &off) || off < 0x40) continue;
		const UInt16 cs = t[i]->configRead16(static_cast<UInt8>(off + 4));
		if (cs == 0xFFFFu || !(cs & 0x8100u)) continue;
		// PME_En off, PME_Status cleared (RW1C), power state and the rest unchanged; the VIRTUAL write (see n48_pcie_aspm_off)
		t[i]->configWrite16(t[i]->space, static_cast<UInt8>(off + 4), static_cast<UInt16>((cs & ~0x0100u) | 0x8000u));
		changed++;
	}
	return changed;
}
// At power off / restart the SMU unload (DisableAllSmuFeatures + PrepareMp1ForUnload) or the final reset ran while the
// displays still scanned out video memory: memory refresh / clocks went away under a live scanout and the monitor showed decaying
// garbage (white with dots, blue blocks) until the power went. Now every pipe's pattern generator shows solid black first (the
// same DPG writes the cold light uses: colours 0, DPG_CONTROL DPG_EN=1 + DPG_MODE 4), waited for at most 50 ms (DPG_STATUS pending
// clears at the next frame). Nothing else of the display is changed. navi48-offblank=0 turns it off.
void Navi48Bringup::shutdownBlank(const char *why) {
	uint32_t expected = 0u;
	if (!__atomic_compare_exchange_n(&shutdownBlankDone, &expected, 1u, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) return;
	uint32_t on = 1u; PE_parse_boot_argn("navi48-offblank", &on, sizeof on);
	if (!on) { N48LOG("shutdown-blank (%s): off (navi48-offblank=0)", why); return; }
	if (!dev.rmmio || amdgpu::gN48NoHwAccess || static_cast<size_t>(0x34c0u + 0x1854u + 0x5au * 3u + 7u) * 4u + 4u > dev.rmmioSize) {
		N48LOG("shutdown-blank (%s): skipped (registers not mapped or fenced)", why);
		return;
	}
	constexpr uint32_t kSeg2 = 0x34c0u, kDpg0 = 0x1854u, kDpgStride = 0x5au;   // DPGn_DPG_CONTROL; COLOUR_R/G/B +3/+4/+5, STATUS +7
	uint32_t ctlBefore[4] = {}, live = 0u;
	for (uint32_t n = 0; n < 4u; n++) {
		const uint32_t b = kSeg2 + kDpg0 + kDpgStride * n;
		ctlBefore[n] = amdgpu::RREG32(dev, b);
		if (ctlBefore[n] == 0xFFFFFFFFu) continue;
		amdgpu::WREG32(dev, b + 5u, 0u); amdgpu::WREG32(dev, b + 4u, 0u); amdgpu::WREG32(dev, b + 3u, 0u);
		amdgpu::WREG32(dev, b, (ctlBefore[n] & ~0x71u) | 0x41u);
		if (amdgpu::RREG32(dev, kSeg2 + 0x1b43u + 0x80u * n) & 0x1u) live |= 1u << n;   // OTGn running (information only)
	}
	unsigned waited = 0u;
	for (; waited < 50u; waited++) {
		bool pending = false;
		for (uint32_t n = 0; n < 4u; n++) if (amdgpu::RREG32(dev, kSeg2 + kDpg0 + kDpgStride * n + 7u) & 0x1u) pending = true;
		if (!pending) break;
		IODelay(1000);
	}
	N48LOG("shutdown-blank (%s): pattern generators 0-3 solid black (DPG_CONTROL before %#x %#x %#x %#x; OTG running mask %#x), %u ms",
	       why, ctlBefore[0], ctlBefore[1], ctlBefore[2], ctlBefore[3], live, waited);
}
void Navi48Bringup::powerOffQuiesce() {
	uint32_t expected = 0u;
	if (!__atomic_compare_exchange_n(&powerOffDone, &expected, 1u, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) return;
	uint32_t mode = 1u; PE_parse_boot_argn("navi48-poweroff", &mode, sizeof mode);
	if (!mode) { N48LOG("power-off: quiesce off (navi48-poweroff=0)"); return; }
	char before[256]; n48_pme_describe(pciDevice, before, sizeof before);
	const unsigned pme = n48_pme_off(pciDevice);
	kern_return_t k1 = kIOReturnUnsupported, k2 = kIOReturnUnsupported;
	const char *smu = "not asked (navi48-poweroff=2)";
	if (mode != 2u) {
		if (static_cast<uint32_t>(gBringup.reached) <= static_cast<uint32_t>(amdgpu::BringupStage::PSPInit) || !dev.smuOnline) smu = "skipped (SMU not online)";
		else if (amdgpu::gN48NoHwAccess) smu = "skipped (register access fenced)";
		else {
			amdgpu::SmuTrySeq seq;      // never wait at power off for a sender that holds the mailbox
			if (!seq.held) smu = "skipped (SMU mailbox busy)";
			else {
				if (intSource) intSource->disable();
				// Linux order: smu_smc_hw_cleanup (features off), then the SMC block's mp1 state (smu_v14_0_2_set_mp1_state: UNLOAD)
				k1 = amdgpu::smu_send_msg(dev, amdgpu::PPSMC::DisableAllSmuFeatures);
				k2 = amdgpu::smu_send_msg_with_param(dev, amdgpu::PPSMC::PrepareMp1ForUnload, 0u, nullptr);
				(void)__atomic_exchange_n(&amdgpu::gN48NoHwAccess, 1u, __ATOMIC_SEQ_CST);   // nothing of this driver touches the card after the unload
				smu = "sent";
			}
		}
	}
	N48LOG("power-off: PME before [%s], %u cleared; SMU %s (DisableAllSmuFeatures kr %#x, PrepareMp1ForUnload kr %#x)",
	       before, pme, smu, (unsigned)k1, (unsigned)k2);
}
// ---- 0.0.991: built-in boot-argument defaults ----------------------------------------------------------------------------------
// "Navi48,BootSwitches" = every switch of amd/n48_bootarg_defaults.h with the value this boot uses (from boot-args, else the default),
// "Navi48,BootDefaults" = whether the defaults are active. The desktop service checks its required switches against this list.
#include "amd/n48_bootarg_defaults.h"
bool n48_bootarg_defaults_on();
void Navi48Bringup::publishBootSwitches() {
	char text[1400]; size_t used = 0; text[0] = 0; unsigned fromDefault = 0;
	for (unsigned i = 0; i < n48bootarg::kNavi48DefaultCount && used + 48 < sizeof text; i++) {
		uint32_t v = 0;
		if (!PE_parse_boot_argn(n48bootarg::kNavi48Defaults[i].name, &v, sizeof(v))) continue;
		used += static_cast<size_t>(snprintf(text + used, sizeof text - used, "%s%s=%u", used ? " " : "", n48bootarg::kNavi48Defaults[i].name, v));
	}
	for (unsigned i = 0; i < n48bootarg::kNavi48DefaultCount; i++) {
		uint32_t v = 0;
		// count the switches whose value came from the table: the kernel's own boot-args line does not name them
		const char *n = n48bootarg::kNavi48Defaults[i].name;
		if (PE_parse_boot_argn(n, &v, sizeof(v)) && !bootArgsLineHas(n)) fromDefault++;
	}
	setProperty("Navi48,BootSwitches", text);
	char st[96]; snprintf(st, sizeof st, "%s (%u of %u switches from the built-in table)", n48_bootarg_defaults_on() ? "on" : "off", fromDefault, n48bootarg::kNavi48DefaultCount);
	setProperty("Navi48,BootDefaults", st);
	N48LOG("boot-switch defaults: %s; switches: %s", st, text);
}
bool n48_boot_argn_real(const char *name, void *value, int size);
bool Navi48Bringup::bootArgsLineHas(const char *name) {
	uint64_t v = 0;      // the kernel's own parser on the real line: true only when the user / OpenCore wrote the switch
	return n48_boot_argn_real(name, &v, sizeof(v));
}

// ---- 0.0.990: the CPU xHCI controllers at power off -----------------------------------------------------------------------------
OSDefineMetaClassAndStructors(N48ShutdownTail, IOService)
IOReturn N48ShutdownTail::setPowerState(unsigned long, IOService *) { return kIOPMAckImplied; }
void N48ShutdownTail::systemWillShutdown(IOOptionBits specifier) {
	if (specifier == kIOMessageSystemWillPowerOff && owner) owner->usbQuiesce(0u);
	IOService::systemWillShutdown(specifier);      // acknowledges
}
static bool n48_is_cpu_xhci(IOPCIDevice *d) {
	const uint32_t id = d->configRead32(0);
	// + the chipset's controller 1022:43ef (XH00, the front panel ports). Since the system sleep is on, macOS arms it as a wake source
	// for every sleep (the S3 wakes report "DriverReason:XH00"); after a sleep its port wake bits stayed armed into a Shut Down and the
	// board powered straight back on (30 Nov 2026 16:37 -> OpenCore 16:38). The same neutral stop as the CPU controllers'.
	return (id & 0xFFFFu) == 0x1022u && ((id >> 16) == 0x15b6u || (id >> 16) == 0x15b7u || (id >> 16) == 0x15b8u || (id >> 16) == 0x43efu);
}
static unsigned n48_pme_clear_one(IOPCIDevice *d) {
	UInt8 off = 0;
	if (!d || !d->findPCICapability(kIOPCIPowerManagementCapability, &off) || off < 0x40) return 0;
	const UInt16 cs = d->configRead16(static_cast<UInt8>(off + 4));
	if (cs == 0xFFFFu || !(cs & 0x8100u)) return 0;
	d->configWrite16(d->space, static_cast<UInt8>(off + 4), static_cast<UInt16>((cs & ~0x0100u) | 0x8000u));
	return 1;
}
void Navi48Bringup::armUsbQuiesce() {
	uint32_t on = 1u; PE_parse_boot_argn("navi48-usbquiesce", &on, sizeof on);
	if (!on) { setProperty("Navi48,UsbQuiesce", "off (navi48-usbquiesce=0)"); return; }
	if (OSIterator *it = IOService::getMatchingServices(IOService::serviceMatching("IOPCIDevice"))) {
		while (OSObject *o = it->getNextObject()) {
			IOPCIDevice *d = OSDynamicCast(IOPCIDevice, o);
			if (!d || usbCount >= 4u || !n48_is_cpu_xhci(d)) continue;
			d->retain(); usbHc[usbCount] = d;
			usbMap[usbCount] = d->mapDeviceMemoryWithIndex(0);      // BAR0: the xHCI registers (nullptr: only PME is handled)
			usbCount++;
		}
		it->release();
	}
	char text[256]; size_t used = 0; text[0] = 0;
	for (unsigned i = 0; i < usbCount && used + 48 < sizeof text; i++) {
		UInt8 off = 0; unsigned cs = 0xFFFFu;
		if (usbHc[i]->findPCICapability(kIOPCIPowerManagementCapability, &off) && off >= 0x40) cs = usbHc[i]->configRead16(static_cast<UInt8>(off + 4));
		used += static_cast<size_t>(snprintf(text + used, sizeof text - used, "%s%s %04x PMCSR %#06x%s", i ? "; " : "", usbHc[i]->getName(),
		                                     usbHc[i]->configRead32(0) >> 16, cs, usbMap[i] ? "" : " (no BAR map)"));
	}
	// The tail: IOPMrootDomain::notifySystemShutdown notifies the power tree one depth at a time, DEEPEST first. AppleUSBXHCIPCI sits
	// under PCI0 / GP17 / GP19; a node joined directly under the root domain (depth 1) is told after it. (x86: the platform halt
	// actions, IOCPURunPlatformHaltRestartActions, are never run - checked in this kernel: no caller.)
	if (usbCount) {
		N48ShutdownTail *t = OSTypeAlloc(N48ShutdownTail);
		if (t && t->init()) {
			t->owner = this;
			if (t->attach(this)) {
				t->PMinit();
				getPMRootDomain()->joinPMtree(t);
				static IOPMPowerState states[2] = {
					{ kIOPMPowerStateVersion1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
					{ kIOPMPowerStateVersion1, kIOPMPowerOn, kIOPMPowerOn, kIOPMPowerOn, 0, 0, 0, 0, 0, 0, 0, 0 } };
				t->registerPowerDriver(t, states, 2);
				usbTail = t;
			} else t->release();
		} else if (t) t->release();
	}
	setProperty("Navi48,UsbQuiesce", usbCount ? text : "no CPU xHCI controller found");
	N48LOG("usb-quiesce: armed for %u CPU xHCI controller(s)%s: %s", usbCount, usbTail ? "" : " - NO shutdown tail", usbCount ? text : "-");
	if (usbCount && !usbTail) setProperty("Navi48,UsbQuiesce", "NOT armed: the shutdown tail could not join the power tree");
}
void Navi48Bringup::usbQuiesce(uint32_t peType) {
	if (peType != 0u && peType != 3u) return;      // kPEHaltCPU / kPEUPSDelayHaltCPU only: a restart is left as it was
	unsigned ports = 0, halted = 0, pme = 0;
	for (unsigned i = 0; i < usbCount; i++) {
		IOPCIDevice *d = usbHc[i];
		if (!d) continue;
		volatile uint8_t *base = usbMap[i] ? reinterpret_cast<volatile uint8_t *>(usbMap[i]->getVirtualAddress()) : nullptr;
		const IOByteCount len = usbMap[i] ? usbMap[i]->getLength() : 0;
		const uint16_t cmdReg = d->configRead16(kIOPCIConfigCommand);
		if (base && len >= 0x100 && (cmdReg & 0x2u)) {      // memory space on
			const uint32_t cap0 = *reinterpret_cast<volatile uint32_t *>(base);
			const uint32_t hcs1 = *reinterpret_cast<volatile uint32_t *>(base + 4);
			const uint32_t capLen = cap0 & 0xFFu, maxPorts = hcs1 >> 24;
			if (cap0 != 0xFFFFFFFFu && capLen >= 0x20u && capLen + 0x400u + 0x10u * maxPorts <= len) {
				volatile uint32_t *op = reinterpret_cast<volatile uint32_t *>(base + capLen);
				for (uint32_t p = 0; p < maxPorts; p++) {      // PORTSC: wake on connect / disconnect / over-current off (sticky bits)
					volatile uint32_t *portsc = op + (0x400u + 0x10u * p) / 4u;
					const uint32_t v = *portsc;
					if (v == 0xFFFFFFFFu) continue;
					// xhci_port_state_to_neutral: read-only + RWS bits only (no RW1C / PED write-1), then WCE/WDE/WOE (25..27) cleared
					const uint32_t neutral = (v & (0x1u | 0x8u | 0x3C00u)) | (v & (0x1E0u | 0x200u | 0xC000u | 0x0E000000u));
					if (v & 0x0E000000u) { *portsc = neutral & ~0x0E000000u; ports++; }
				}
				uint32_t cmd = op[0];
				if (cmd & 0x1u) {      // USBCMD.RS: stop the controller, wait for USBSTS.HCH (<= 32 ms)
					op[0] = cmd & ~0x1u;
					for (unsigned t = 0; t < 320u && !(op[1] & 0x1u); t++) IODelay(100);
					halted++;
				}
				op[0] = op[0] & ~0x4u;      // USBCMD.INTE off
			}
		}
		pme += n48_pme_clear_one(d);
		for (IORegistryEntry *e = d->getParentEntry(gIOServicePlane); e; e = e->getParentEntry(gIOServicePlane))
			if (IOPCIDevice *rp = OSDynamicCast(IOPCIDevice, e)) { pme += n48_pme_clear_one(rp); break; }      // its root port (GP17 / GP19)
	}
	N48LOG("usb-quiesce: power off: %u controller(s), %u port(s) had wake bits, %u halted, %u PME enable(s) cleared", usbCount, ports, halted, pme);
}
IOReturn Navi48Bringup::finalResetPowerNotice(void *target, void *, UInt32 message, IOService *, void *, vm_size_t) {
	auto *self = static_cast<Navi48Bringup *>(target);
	// At POWER OFF the reset is not sent any more (unless navi48-final-reset=2). The card loses its power there, so the
	// next start finds it in its power-on state anyway; and on the RX 9070 XT of 20 Nov 2026 a "Shut Down" from the desktop ended in
	// the machine switching off and coming straight back on (the reset makes the card leave and re-enter the bus one second before
	// the platform goes to S5: a wake event for the board). A restart keeps the reset: without it the next start is black.
	if (message == kIOMessageSystemWillPowerOff || message == kIOMessageSystemWillRestart) self->shutdownBlank(message == kIOMessageSystemWillPowerOff ? "power off" : "restart");
	if (message == kIOMessageSystemWillPowerOff) {
		self->powerOffQuiesce();
		if (self->finalResetOn >= 2u) self->finalReset("power off");
		else N48LOG("final-reset: not sent at power off (the card loses its power; navi48-final-reset=2 sends it there too)");
	} else if (message == kIOMessageSystemWillRestart) self->finalReset("restart");
	else if (message == kIOMessageSystemHasPoweredOn && self->writeCombineOn) {   // XNU rewrote the PAT when the CPUs came back
		const uint32_t changed = n48wc::apply();
		N48LOG("write-combine: after wake: PAT entry 6 set to WC again on %u CPU(s) (%u still had it)", changed, n48wc::gAlready);
	}
	return kIOReturnSuccess;
}
void Navi48Bringup::finalResetTestFire(void *owner, void *) {
	static_cast<Navi48Bringup *>(owner)->finalReset("self-test (navi48-final-reset-test)");
}
void Navi48Bringup::armFinalReset() {
	uint32_t on = amdgpu::card().proven ? 1u : 0u, test = 0u;
	PE_parse_boot_argn("navi48-final-reset", &on, sizeof on);
	PE_parse_boot_argn("navi48-final-reset-test", &test, sizeof test);
	finalResetOn = on;
	// The notifier is registered in every case: the power-off quiesce needs it even when the final reset is off
	finalResetNotifier = registerPrioritySleepWakeInterest(finalResetPowerNotice, this, nullptr);
	{
		char pm[256]; n48_pme_describe(pciDevice, pm, sizeof pm);
		uint32_t mode = 1u; PE_parse_boot_argn("navi48-poweroff", &mode, sizeof mode);
		N48LOG("power-off: quiesce %s (navi48-poweroff=%u)%s; PME now: %s", mode == 0u ? "OFF" : mode == 2u ? "PME only" : "PME + SMU unload",
		       mode, finalResetNotifier ? "" : " - NO power notifier", pm);
		setProperty("Navi48,PowerOffPME", pm);
		setProperty("Navi48,PowerOff", !finalResetNotifier ? "not-armed" : mode == 0u ? "off" : mode == 2u ? "armed (PME only)" : "armed (PME + SMU unload)");
	}
	if (!on) {
		N48LOG("final-reset: off (%s): the card stays as it is at shutdown / restart",
		       amdgpu::card().proven ? "navi48-final-reset=0" : "unproven card; navi48-final-reset=1 turns it on");
		setProperty("Navi48,FinalReset", "off");
		return;
	}
	N48LOG("final-reset: %s for %s (SMU debug mailbox, mode-1 reset; ladder reached stage %u)",
	       finalResetNotifier ? "armed" : "NOT armed (no power notifier)", on >= 2u ? "restart and power off" : "restart only",
	       static_cast<uint32_t>(gBringup.reached));
	setProperty("Navi48,FinalReset", !finalResetNotifier ? "not-armed" : on >= 2u ? "armed (restart and power off)" : "armed (restart only)");
	if (test >= 1u && test <= 3600u) {      // seconds: the reset fires while the system keeps running (a test of the reset itself)
		finalResetTestCall = thread_call_allocate(finalResetTestFire, this);
		if (finalResetTestCall) {
			uint64_t deadline = 0;
			clock_interval_to_deadline(test, kSecondScale, &deadline);
			thread_call_enter_delayed(finalResetTestCall, deadline);
			N48LOG("final-reset: SELF-TEST in %u s (navi48-final-reset-test): the card is reset while the system keeps running", test);
		}
	}
}
// roadmap-4k160 856 (C3 M-B1): selector 34 with the allocator context of the plane's two buffers (Navi48UserClient.cpp).
struct Navi48Dp2Report;
uint32_t navi48_dp2_call(uint32_t op, uint64_t magic, struct Navi48Dp2Report *out) { return n48dcn::dp2(op, magic, out, &gBringup); }


IOService *gBringupPci { nullptr };      // our IOPCIDevice, for finding RDNA4FB under it
IOService *gBringupSelf { nullptr };     // Our Navi48Bringup service, the AGDC nub's provider
IOService *navi48_bringup_pci(void) { return gBringupPci; }
IOService *navi48_bringup_service(void) { return gBringupSelf; }
// (amd/native_disp.h) the display pipe's window onto the console buffer. No-ops (false) before start() published the service.
bool navi48_console_region(uint64_t *off, uint64_t *len, uint32_t *w, uint32_t *h, uint32_t *rowBytes) {
	return gBringupSelf && static_cast<Navi48Bringup *>(gBringupSelf)->consoleGeometry(off, len, w, h, rowBytes);
}
bool navi48_bar0_write_combined(void) {   // (W1) `pipe stat` flag bit 32; false before start() published the service
	return gBringupSelf && static_cast<Navi48Bringup *>(gBringupSelf)->bar0WriteCombined();
}
bool navi48_console_write(uint64_t consoleOff, const void *src, size_t len) {
	return gBringupSelf && static_cast<Navi48Bringup *>(gBringupSelf)->consoleWrite(consoleOff, src, len);
}

// Publish the option-B' (navi48-pdb0=1) result. `Navi48,PDB0` is a single
// sentence so `ioreg` alone answers "did the alias work"; `Navi48,PDB0Regs`
// carries the seven GFXHUB CONTEXT0 registers the design turns on. Both are
// absent entirely when the boot-arg is off, which is itself the answer.
static void publishPDB0On(IOService *svc, const amdgpu::BringupContext &ctx) {
	const amdgpu::PDB0SelfTest &t = ctx.pdb0Test;
	if (!ctx.gmc.pdb0_want) return;
	char s[192];
	if (!t.ran) {
		snprintf(s, sizeof(s), "off: navi48-pdb0=1 but the PDB0 was not enabled "
		         "(build refused or SDMA not up)");
	} else {
		snprintf(s, sizeof(s),
		         "%s: alias %s, identity %s, gart %s%s",
		         ctx.gmc.pdb0_active ? "on" : "off",
		         t.alias_ok    ? "ok" : "FAILED",
		         t.identity_ok ? "ok" : "FAILED",
		         t.gart_ok     ? "ok" : "FAILED",
		         t.reverted ? " (CONTEXT0 REVERTED to the flat table)" : "");
	}
	svc->setProperty("Navi48,PDB0", s);
	char r[256];
	snprintf(r, sizeof(r),
	         "CNTL(0x1624)=%#010x BASE(0x168f/0x1690)=%#010x:%#010x "
	         "START(0x16af/0x16b0)=%#010x:%#010x END(0x16cf/0x16d0)=%#010x:%#010x "
	         "depth=%u block_size=%u",
	         t.regs[0], t.regs[2], t.regs[1], t.regs[4], t.regs[3],
	         t.regs[6], t.regs[5],
	         (unsigned)((t.regs[0] >> 1) & 0x3u),
	         (unsigned)((t.regs[0] >> 4) & 0xFu));
	svc->setProperty("Navi48,PDB0Regs", r);
	if (t.ran) {
		svc->setProperty("Navi48,PDB0Addr", ctx.gmc.pdb0_mc, 64);
		svc->setProperty("Navi48,PDB0AliasAddr", t.alias_addr, 64);
		svc->setProperty("Navi48,PDB0BadDwords",
		                 static_cast<uint64_t>(t.alias_bad + t.identity_bad + t.gart_bad), 32);
	}
}

// `Navi48,SDMAQ1Test` answers ONE question in one sentence, so `ioreg`
// alone settles whether `sdmamap` may be run on this boot: does BAR2 doorbell
// dword 0x202 reach SDMA0 QUEUE1? "MMIO only" means the queue works and the
// doorbell does not route — then the S2A window has to be widened before
// Apple's ring is handed over, and `sdmamap` will refuse.
static void publishSDMAQ1On(IOService *svc, const amdgpu::BringupContext &ctx) {
	if (!ctx.sdmaQ1TestWant) return;
	const amdgpu::SDMAQ1TestResult &t = ctx.sdmaQ1Test;
	char s[224];
	if (!t.ran) {
		snprintf(s, sizeof(s), "skipped: navi48-sdma-q1-test=1 but SDMA0 QUEUE0 was "
		         "not running (or no VRAM for the scratch ring)");
	} else if (t.doorbell_ok) {
		snprintf(s, sizeof(s), "doorbell dword %#x ROUTES to SDMA0 QUEUE1 — fence in "
		         "%llu us (ring %#llx, %u dwords)", t.doorbell_index,
		         (unsigned long long)t.doorbell_us,
		         (unsigned long long)t.ring_gpu_va, t.ring_dwords);
	} else if (t.mmio_ok) {
		snprintf(s, sizeof(s), "MMIO ONLY: QUEUE1 executes (fence in %llu us via "
		         "RB_WPTR) but doorbell dword %#x does NOT route — widen the S2A "
		         "window before sdmamap", (unsigned long long)t.mmio_us,
		         t.doorbell_index);
	} else {
		snprintf(s, sizeof(s), "FAILED: neither the doorbell nor MMIO fenced "
		         "(fence slot read %#010x) — QUEUE1 is not executing; do NOT run "
		         "sdmamap", t.fence_last);
	}
	svc->setProperty("Navi48,SDMAQ1Test", s);
	if (t.ran) {
		char r[192];
		snprintf(r, sizeof(r), "RB_CNTL=%#010x RPTR=%#010x WPTR=%#010x "
		         "doorbell=%#x fence_gpu=%#llx last=%#010x",
		         t.rb_cntl, t.rb_rptr, t.rb_wptr, t.doorbell_index,
		         (unsigned long long)t.fence_gpu, t.fence_last);
		svc->setProperty("Navi48,SDMAQ1TestRegs", r);
	}
}

// `Navi48,SRBMTest` answers's open question in one sentence:
// does an SDMA SRBM_WRITE packet change a register on this card, from the ring
// and from an IB, for a harmless scratch register and for the VM-context
// register Apple programs? "ok(apple)" means the form Apple emits (header
// 0xf000000e + the register's DWORD index) worked; "ok(linux)" means only the
// form sdma_v7_0_ring_emit_wreg emits (header 0x0000000e + reg<<2) worked —
// which would mean our `xlatregs` hook has been writing a well-formed packet
// with the wrong operand all along.
static const char *srbmLegWord(const amdgpu::SDMASRBMTargetResult &r,
                               bool ib)
{
	const uint32_t a = ib ? 2u : 0u;
	const uint32_t l = ib ? 3u : 1u;
	if (r.landed[a]) return "ok(apple)";
	if (r.landed[l]) return "ok(linux)";
	if (ib && r.landed[4]) return "ok(plain-hdr)";
	if (!r.mmio_ok)  return "VOID(reg not MMIO-writable)";
	// Distinguish "the engine never ran the packet" from "it ran and the
	// register did not move" — they have completely different causes.
	const bool fenced = r.fenced[a] || r.fenced[l] || (ib && r.fenced[4]);
	return fenced ? "FAILED(fenced, reg unchanged)" : "FAILED(no fence)";
}

static void publishSRBMOn(IOService *svc, const amdgpu::BringupContext &ctx) {
	if (!ctx.srbmTestWant) return;
	const amdgpu::SDMASRBMTestResult &t = ctx.srbmTest;
	char s[320];
	if (!t.ran) {
		snprintf(s, sizeof(s), "skipped: navi48-srbm-test=1 but SDMA0 QUEUE0 was "
		         "not running (or no VRAM for the IB page)");
	} else {
		snprintf(s, sizeof(s),
		         "ring-scratch %s, ib-scratch %s, ring-ctx2 %s, ib-ctx2 %s",
		         srbmLegWord(t.scratch, false), srbmLegWord(t.scratch, true),
		         srbmLegWord(t.ctx2, false),    srbmLegWord(t.ctx2, true));
	}
	svc->setProperty("Navi48,SRBMTest", s);
	if (t.ran) {
		char r[352];
		snprintf(r, sizeof(r),
		         "scratch dw %#x before %#010x want %#010x read ring %#010x/%#010x "
		         "ib %#010x/%#010x/%#010x | ctx2 dw %#x before %#010x want %#010x "
		         "read ring %#010x/%#010x ib %#010x/%#010x/%#010x | IB mc %#llx",
		         t.scratch.reg_dw, t.scratch.before, t.scratch.value,
		         t.scratch.readback[0], t.scratch.readback[1],
		         t.scratch.readback[2], t.scratch.readback[3], t.scratch.readback[4],
		         t.ctx2.reg_dw, t.ctx2.before, t.ctx2.value,
		         t.ctx2.readback[0], t.ctx2.readback[1],
		         t.ctx2.readback[2], t.ctx2.readback[3], t.ctx2.readback[4],
		         (unsigned long long)t.ib_gpu_va);
		svc->setProperty("Navi48,SRBMTestRegs", r);
	}
}

// Navi48,VMFragTest. One line that answers INCREMENT 1's question:
// does gfx12's walker accept an Apple-SHAPED tree (DEPTH 1 / BLOCK_SIZE 7,
// 64 KiB L1 entries, 16-entry sub-tables) written in gfx12 ENCODING?
static void publishVMFragOn(IOService *svc, const amdgpu::BringupContext &ctx) {
	if (!ctx.vmfragTestWant) return;
	const amdgpu::VMFragTestResult &t = ctx.vmfragTest;
	char s[320];
	if (!t.ran) {
		snprintf(s, sizeof(s), "skipped: navi48-vmfrag-test=1 but GFXHUB or SDMA0 "
		         "QUEUE0 was not ready (or no VRAM for the table)");
	} else {
		snprintf(s, sizeof(s),
		         "sub-table %s%s (%u dw wrong), 64K leaf %s (%u dw wrong); "
		         "CONTEXT1_CNTL %#010x; last STATUS_LO32 %#010x walker %u",
		         t.sub_ok ? "ok" : "FAILED",
		         t.inverted ? "(inverse-P)" : "", t.sub_bad,
		         t.leaf_ok ? "ok" : "FAILED", t.leaf_bad,
		         t.ctx1_cntl, t.fault_lo, t.fault_walker);
	}
	svc->setProperty("Navi48,VMFragTest", s);
	if (ctx.vmfragNoValidWant) {   // M4-WS-VMID-VALID: leg (c), only with navi48-vmfrag-novalid=1
		char nv[256];
		if (!t.nv_ran)
			snprintf(nv, sizeof(nv), "not run: leg (b) did not pass with VALID, so a bare-base result would mean nothing");
		else
			snprintf(nv, sizeof(nv), "base LO %#010x (bit 0 %s): copy %s (%u dw wrong); STATUS_LO32 %#010x walker %u vmid %u "
			         "ADDR_LO %#010x -> %s", t.nv_base_lo, (t.nv_base_lo & 1u) ? "SET, leg void" : "clear",
			         t.nv_ok ? "ok" : "FAILED", t.nv_bad, t.nv_fault_lo, (t.nv_fault_lo >> 1) & 7u,
			         (t.nv_fault_lo >> 20) & 0xfu, t.nv_fault_addr_lo,
			         t.nv_ok ? "gfx12 IGNORED bit 0" : "gfx12 CHECKS bit 0 (or the leg failed otherwise)");
		svc->setProperty("Navi48,VMFragNoValid", nv);
	}
	if (t.ran) {
		char r[256];
		snprintf(r, sizeof(r), "table mc %#llx, data mc %#llx, VA start %#llx, "
		         "sub-table VA %#llx, 64K leaf VA %#llx",
		         (unsigned long long)t.table_mc, (unsigned long long)t.data_mc,
		         (unsigned long long)t.va_start, (unsigned long long)t.sub_va,
		         (unsigned long long)t.leaf_va);
		svc->setProperty("Navi48,VMFragTestGeom", r);
	}
}

// NATIVE S1b: navi48-native=1 asks for the reserved-VMID VM
// self-test at the END of the ladder. It is REFUSED (logged, nothing native runs) when the Apple accelerator experiment, the boot
// chain, any of the four self-tests (they rewrite CONTEXT1 with RETRY = 1) or the two Apple-only hooks are also armed. Absent (every
// current config) it reads one boot-arg, finds it 0 and does nothing else: no log line, no property, no register. noinline and
// file-static so runStages' frame does not grow.
static __attribute__((noinline)) uint32_t nativeS1bGate(IOService *svc) {
	auto bootArgU32 = [](const char *name) -> uint32_t {
		uint32_t v = 0;
		return PE_parse_boot_argn(name, &v, sizeof(v)) ? v : 0u;
	};
	n48native::GateArgs ga {};
	ga.native = bootArgU32("navi48-native");
	if (amdgpu::tester_desktop()) ga.native = 1u;   // (981) tester step 4
	if (ga.native == 0u) return (uint32_t)n48native::kGateOff;
	ga.accelExperiment = bootArgU32("navi48-accel-experiment");
	ga.bootChain       = bootArgU32("navi48-boot-chain");
	ga.sdmaQ1Test      = bootArgU32("navi48-sdma-q1-test");
	ga.sdmaQnTest      = bootArgU32("navi48-sdma-qn-test");
	ga.srbmTest        = bootArgU32("navi48-srbm-test");
	ga.vmfragTest      = bootArgU32("navi48-vmfrag-test");
	ga.eopBridge       = bootArgU32("navi48-eop-bridge");
	ga.shaderCache     = bootArgU32("navi48-shader-cache");
	const uint32_t gate = (uint32_t)n48native::gate_decide(ga);
	amdgpu::native_s1b_set_gate(gate, n48native::gate_conflicts(ga));
	if (gate == n48native::kGateRefused) {
		N48LOG("native-s1b: REFUSED navi48-native=%u: conflicting boot-args armed (mask %#x: 1 accel-experiment, 2 boot-chain, 4 sdma-q1-test, "
		       "8 sdma-qn-test, 0x10 srbm-test, 0x20 vmfrag-test, 0x40 eop-bridge, 0x80 shader-cache). Nothing native runs on this boot.",
		       ga.native, n48native::gate_conflicts(ga));
	} else {
		N48LOG("native-s1b: navi48-native=%u accepted (no Apple-path or self-test boot-arg armed); the VM self-test runs after stage 17", ga.native);
	}
	char nb[384];
	amdgpu::native_s1b_format(nb, sizeof(nb));
	svc->setProperty("Navi48,NativeS1b", nb);
	return gate;
}
static __attribute__((noinline)) void publishNativeS1bOn(IOService *svc) {
	char nb[384];
	amdgpu::native_s1b_format(nb, sizeof(nb));
	svc->setProperty("Navi48,NativeS1b", nb);
}

// (K5, cosmetic) About This Mac / system_profiler fall back to RDNA4FB's IOFBMemorySize ("VRAM (Total): 14 MB") because Apple's drivers publish "VRAM,totalMB" (32-bit) and "VRAM,totalsize" (8-byte
// OSData, bytes) on the GPU's IOPCIDevice and ours only had "VRAM,TotalMB" (capital T, on the service). Native boots only (called inside the native latch); the old key stays. No register is touched.
static __attribute__((noinline)) void publishNativeVramOn(IOService *pci, uint32_t vramMB) {
	if (!pci || vramMB == 0u || vramMB == 0xFFFFFFFFu) return;
	pci->setProperty("VRAM,totalMB", static_cast<uint64_t>(vramMB), 32);
	const uint64_t bytes = static_cast<uint64_t>(vramMB) << 20;
	OSData *d = OSData::withBytes(&bytes, sizeof(bytes));
	if (d) { pci->setProperty("VRAM,totalsize", d); d->release(); }
	N48LOG("native: published VRAM,totalMB = %u and VRAM,totalsize = %llu on the IOPCIDevice (About This Mac)", vramMB, (unsigned long long)bytes);
}

// roadmap-4k160 888: NVRAM navi48-gfxcg latched at the start of start(): 0 = not read, 1 = off, 2 = on (start() is single-threaded).
static uint32_t gGfxCgSwitch = 0;
// 890: NVRAM navi48-surfalign as latched at the start of start() (0 = not read, 1 = off, 2 = on); read by the accelerator config hook
// (Navi48MetalNub.cpp), which runs when the auxiliary accelerator kext probes, long after the guard has cleared the switch.
uint32_t gNavi48SurfAlignSwitch = 0;
// 891: NVRAM navi48-gfxmax as latched at the start of start() (0 = not read, 1 = off, 2 = on): the boot's GFX 200 MHz maximum is waived.
static uint32_t gGfxMaxSwitch = 0;
namespace { size_t nb_nvram_text(const char *name, char *out, size_t cap); }   // 895: defined with nb_nvram_read in the unnamed namespace below. (895 first shipped with a file-scope "static" declaration here: a DIFFERENT function that was never defined -> an undefined symbol, and OpenCore refused to inject the kext.)

void n48_bootcap_normal_boot(Navi48Bringup *drv);      // Below, beside the other boot-capture code
bool n48_s3_armed();   // Defined next to gS3Resume
void Navi48Bringup::runStages(uint32_t target) {
	if (target > (uint32_t)amdgpu::BringupStage::Max) target = (uint32_t)amdgpu::BringupStage::Max;
	amdgpu::BringupContext &ctx = gBringup;
	ctx.dev = &dev;
	n48_bootcap_normal_boot(this);      // The firmware-lit display state, read before the ladder writes anything (normal boots only)
	ctx.reached = amdgpu::BringupStage::IPDiscovery;     // discovery done by the survey; SOS by stagePSP
	uint32_t full = 0;
	// SMU feature enable is REQUIRED for the GFX core to power up (stage 11+ hardware finding,
	//: default it on for targets >= RLCInit; navi48-smu-basic=1 forces it off.
	uint32_t basic = 0;
	ctx.smuFullSetup = (PE_parse_boot_argn("navi48-smu-full", &full, sizeof(full)) && full != 0) ||
	                   (target >= (uint32_t)amdgpu::BringupStage::RLCInit &&
	                    !(PE_parse_boot_argn("navi48-smu-basic", &basic, sizeof(basic)) && basic != 0));
	// (0.0.981, read from the rc4k binary) a tester step that reaches the SMU (target >= 9 on an unproven card) always runs the FULL
	// SMU setup unless navi48-smu-basic says otherwise; without this "Step 2: SMU" (stage 9 / 10) ran the basic setup only.
	if (target >= 9u && gUnprovenStageCap != ~0u && basic == 0u) ctx.smuFullSetup = true;
	uint32_t mnf = 0;
	ctx.mesNonFatal = PE_parse_boot_argn("navi48-mes-nonfatal", &mnf, sizeof(mnf)) && mnf != 0;
	uint32_t legacyRb = 0;
	ctx.cpLegacyRb = PE_parse_boot_argn("navi48-cp-legacy-rb", &legacyRb, sizeof(legacyRb)) && legacyRb != 0;
	// The kernel compute queue is proven as of 0.0.29 (MES maps it, the MEC
	// executes indirect buffers on it, fences land in ~78 us), so it is on by
	// default; navi48-kcq=0 turns it off.
	uint32_t clamp = 1;
	PE_parse_boot_argn("navi48-idle-clamp", &clamp, sizeof(clamp));
	ctx.idleClamp = (clamp != 0) && gGfxMaxSwitch != 2u;   // 891: waived with NVRAM navi48-gfxmax=1
	uint32_t kcq = 1;
	PE_parse_boot_argn("navi48-kcq", &kcq, sizeof(kcq));
	ctx.wantKcq = (kcq != 0);
	uint32_t hsa = 0;
	ctx.hsaAbi = PE_parse_boot_argn("navi48-hsa-abi", &hsa, sizeof(hsa)) && hsa != 0;
	uint32_t legacyDb = 0;
	ctx.doorbellLegacy = PE_parse_boot_argn("navi48-doorbell-legacy", &legacyDb, sizeof(legacyDb)) && legacyDb != 0;
	dev.doorbell.index.legacy_map = ctx.doorbellLegacy;
	//: move our GART bump region to the top of the aperture so it stops
	// contending with Apple's page 0 (its completion frame). MUST be set before
	// the ladder reaches GMCInit, which is where gmc_mc_init reads it. Off by
	// default — this relocates the CP ring, MQD, WB and MES buffers.
	uint32_t gartHigh = 0;
	ctx.gmc.gart_high_bump =
	    PE_parse_boot_argn("navi48-gart-high", &gartHigh, sizeof(gartHigh)) && gartHigh != 0;
	// navi48-pdb0=1 (0.0.183, option B'): give GFXHUB VMID-0 a two-level page
	// table whose PDB0 aliases MC [0, 16 GiB) onto VRAM physical [0, 16 GiB),
	// so Apple's 0-based VRAM addresses (MQDs at 0x0fffd000, CONST_FILLs at
	// 0x3d6c00000, IB bases) become valid GPU addresses without rewriting
	// them. MMHUB is never touched — the VBIOS scanout goes through it.
	// MUST be set before the ladder reaches CPInit, which is where
	// ensure_gfxhub_gart -> gmc_gfxhub_gart_enable programs CONTEXT0.
	// Default OFF: with this clear, not one byte of behaviour changes.
	uint32_t pdb0 = 0;
	ctx.gmc.pdb0_want =
	    PE_parse_boot_argn("navi48-pdb0", &pdb0, sizeof(pdb0)) && pdb0 != 0;
	if (ctx.gmc.pdb0_want)
		N48LOG("stages: navi48-pdb0=1 — GFXHUB VMID-0 will use the two-level PDB0 "
		       "(option B'); MMHUB stays on the flat table");
	// navi48-sdma-q1-test=1: at the END of stage 15, prove whether BAR2
	// doorbell dword 0x202 reaches SDMA0 QUEUE1, using OUR OWN 4 KiB ring and one
	// FENCE packet. Open question 1 of notes/re/sdma-takeover-design.md; it must
	// be answered before `sdmamap` points the engine at Apple's ring, because a
	// silent takeover failure and a doorbell that does not route look identical.
	// QUEUE1 is left DISABLED and the scratch ring freed, so this changes nothing
	// a later boot depends on. Default OFF.
	uint32_t q1t = 0;
	ctx.sdmaQ1TestWant =
	    PE_parse_boot_argn("navi48-sdma-q1-test", &q1t, sizeof(q1t)) && q1t != 0;
	if (ctx.sdmaQ1TestWant)
		N48LOG("stages: navi48-sdma-q1-test=1 — the SDMA0 QUEUE1 doorbell-routing "
		       "self-test will run at the end of SDMAInit (doorbell dword 0x%x)",
		       navi48_sdma_q1_doorbell_index());
	// navi48-sdma-qn-test=1: the same FENCE self-test, once per entry
	// of amdgpu::kSDMAExtSlots — every (instance, queue, doorbell) triple the
	// generalised `sdmamap` may hand Apple. Each leg leaves its queue DISABLED
	// and frees its scratch ring, so a test boot still ends inert. It answers the
	// one thing no amount of reading settles: whether the single routed S2A
	// window (RANGE_OFFSET 0x200, RANGE_SIZE 0x14) reaches SDMA1 as well as
	// SDMA0. Default OFF.
	uint32_t qnt = 0;
	ctx.sdmaQnTestWant =
	    PE_parse_boot_argn("navi48-sdma-qn-test", &qnt, sizeof(qnt)) && qnt != 0;
	if (ctx.sdmaQnTestWant)
		N48LOG("stages: navi48-sdma-qn-test=1 — %u (instance, queue, doorbell) "
		       "triples will be fence-tested at the end of SDMAInit",
		       navi48_sdma_slot_count());
	// navi48-srbm-test=1: at the very END of stage 15, ask whether an
	// SDMA_OP_SRBM_WRITE packet from OUR SDMA0 QUEUE0 changes a register at all —
	// in the ring and from an INDIRECT_BUFFER, to a free scratch register and to
	// GCVM_CONTEXT2_PAGE_TABLE_BASE_ADDR_LO32. measured Apple's SDMA IB
	// fencing while those very registers stayed zero; until this is settled every
	// VMID-2 theory rests on a packet nobody has seen work on this silicon.
	// Both registers are restored through MMIO afterwards. Default OFF.
	uint32_t srbmt = 0;
	ctx.srbmTestWant =
	    PE_parse_boot_argn("navi48-srbm-test", &srbmt, sizeof(srbmt)) && srbmt != 0;
	if (ctx.srbmTestWant)
		N48LOG("stages: navi48-srbm-test=1 — the SDMA SRBM_WRITE self-test will run "
		       "at the end of SDMAInit (SCRATCH_REG7 and GCVM_CONTEXT2 PT base LO, "
		       "ring and IB, both operand encodings; every leg restores the register)");
	// navi48-vmfrag-test=1: INCREMENT 1 of the Apple page-table
	// encoding fix. At the very end of stage 15, build an APPLE-SHAPED
	// tree (DEPTH 1 / BLOCK_SIZE 7, a 256 MiB root entry, 64 KiB L1 entries,
	// 16-entry sub-tables) in OUR VRAM using GFX12 ENTRY ENCODING, put it on
	// GFXHUB CONTEXT1 (VMID 1 — nothing else on this machine uses it), and copy
	// through it with SDMA IBs submitted under VMID 1. CONTEXT1's six registers
	// are saved and restored; Apple's arena is never read or written. Default
	// OFF: with this clear the self-test does not run at all.
	uint32_t vmfragt = 0;
	ctx.vmfragTestWant =
	    PE_parse_boot_argn("navi48-vmfrag-test", &vmfragt, sizeof(vmfragt)) && vmfragt != 0;
	if (ctx.vmfragTestWant)
		N48LOG("stages: navi48-vmfrag-test=1 — the Apple-shaped-page-table self-test "
		       "will run at the end of SDMAInit on GFXHUB CONTEXT1/VMID 1 "
		       "(saved and restored); Apple's arena is not touched");
	// M4-WS-VMID-VALID: leg (c) of that self-test - the leaf copy again on a base WITHOUT the VALID bit. A SEPARATE boot-arg, honoured
	// only together with navi48-vmfrag-test; absent (every variant) it is false and the self-test is exactly 0.0.193's.
	uint32_t vmfragnv = 0;
	ctx.vmfragNoValidWant = ctx.vmfragTestWant &&
	    PE_parse_boot_argn("navi48-vmfrag-novalid", &vmfragnv, sizeof(vmfragnv)) && vmfragnv == 1;
	if (ctx.vmfragNoValidWant)
		N48LOG("stages: navi48-vmfrag-novalid=1 — vmfrag leg (c) will copy through CONTEXT1 with its base WITHOUT the "
		       "VALID bit (retry off for that leg; CONTEXT1 restored after)");
	// NATIVE S1b: the gate for navi48-native=1 (default OFF; see nativeS1bGate above). Absent, it reads one boot-arg and returns.
	const uint32_t nativeGate = nativeS1bGate(this);
	IOAccelNavi48NativeClient::latchBootArgs();   // Boot-arg navi48-metal-ws is read ONCE here (default absent = OFF); the N48N open policy uses the latched value
	mapDoorbells();   // NBIO doorbell path init (stage 2) needs the BAR2 physical base
	N48LOG("stages: running ladder to %u (%s); smu-full=%d", target,
	       amdgpu::stage_name((amdgpu::BringupStage)target), ctx.smuFullSetup);
	setProperty("Navi48,StageTarget", static_cast<uint64_t>(target), 32);
	// A previous load of this kext this boot already took the GPU through
	// PSPFwLoad? The marker lives on the IOPCIDevice, which outlives our
	// unload, so a kmutil reload adopts the provisioned GPU instead of asking
	// the PSP to load firmware it already holds (which never fences).
	// Has an earlier load of this kext already run the ladder this boot? The
	// marker lives on the IOPCIDevice, which outlives our unload.
	//
	// REFUSE to run again. Measured: unloading is clean (MES
	// REMOVE_QUEUE, engines halted, buffers freed — the machine carries on),
	// but `kmutil load` afterwards restarts the box every time. Not a panic:
	// the SMC reports shutdown cause 5, a clean OS-initiated restart, with no
	// panic report and nothing in our log past stage 2.
	//
	// What it looks like on the monitor says where it happens: the desktop
	// turns green and purple while staying recognisably the same image, then
	// goes black, then the link drops. That is the display engine scanning the
	// same framebuffer bytes through a changed translation — MMHUB — so the
	// culprit is stage 3 (GMCInit) re-programming the page-table base, system
	// aperture and L2/TLB config of the hub the console is scanning through.
	// Skipping the PSP stages (0.0.20's adopt path) could never have helped.
	// Reproduced at the login window and with a user logged in.
	//
	// The honest fix is a GPU reset before re-initialising, which we cannot do
	// while the display lives on this card. So: one ladder per boot. Iteration
	// happens through the user client, which needs no reload.
	ctx.adoptProvisioned = pciDevice && pciDevice->getProperty("Navi48,ProvisionedThisBoot") != nullptr;
	if (ctx.adoptProvisioned) {
		N48LOG("stages: REFUSING to re-run — this boot already took the GPU through the ladder. "
		       "Re-initialising a live GPU (SMU/IMU/RLC) restarts the machine. Reboot to test a "
		       "new build; use the user client to iterate without one.");
		setProperty("Navi48,LadderSkipped", "already-run-this-boot");
		setProperty("Navi48,StageReached", static_cast<uint64_t>(ctx.reached), 32);
		return;
	}

	kern_return_t r;
	{
		const bool compat = ctx.smuFullSetup && target >= static_cast<uint32_t>(amdgpu::BringupStage::SMUInit) && prepareBootSmuCompatibility();
		n48captureboot::Ticket ticket(clockCaptureGate,&dev,reinterpret_cast<uintptr_t>(current_thread()));
		amdgpu::Smu704BootScope boot(dev,ticket,compat);
		r = amdgpu::bringup_to(ctx, (amdgpu::BringupStage)target);
	}
	if (amdgpu::smu_704_boot_blocked()) clockCaptureGate.quarantine();
	const auto idleClampMhz=amdgpu::smu_boot_idle_clamp_mhz(dev);
	setProperty("Navi48,BootIdleClampRequestMHz",static_cast<uint64_t>(idleClampMhz),32);
	setProperty("Navi48,BootIdleClampAcknowledged",idleClampMhz==200u);
	setProperty("Navi48,GfxClockPolicy", amdgpu::smu_boot_idle_clamp_waived(dev) ? "firmware (no maximum requested: the clock follows the load)" : idleClampMhz==200u ? "clamped (200 MHz maximum requested at boot)" : "unknown");   // 891
	{   // 906: the GFX soft minimum of this boot (NVRAM navi48-gfxmin)
		char gm[96]; const uint32_t rq = amdgpu::smu_boot_gfx_min_requested(), ak = amdgpu::smu_boot_gfx_min_acked();
		if (rq == 0u) snprintf(gm, sizeof(gm), "none requested");
		else if (ak != 0u) snprintf(gm, sizeof(gm), "%u MHz acknowledged", ak);
		else snprintf(gm, sizeof(gm), "%u MHz requested, NOT acknowledged (response %#x)", rq, amdgpu::smu_boot_gfx_min_response());
		setProperty("Navi48,GfxClockMinimum", gm);
		{   // REVIEW 958: the FCLK soft minimum of this boot (NVRAM navi48-fclkmin)
			const uint32_t frq = amdgpu::smu_boot_fclk_min_requested(), fak = amdgpu::smu_boot_fclk_min_acked();
			if (frq == 0u) snprintf(gm, sizeof(gm), "none requested");
			else if (fak != 0u) snprintf(gm, sizeof(gm), "%u MHz acknowledged", fak);
			else snprintf(gm, sizeof(gm), "%u MHz requested, NOT acknowledged (response %#x)", frq, amdgpu::smu_boot_fclk_min_response());
			setProperty("Navi48,FclkMinimum", gm);
			if (amdgpu::smu_boot_n44_mem_floor_requested()) {   // The RX 9060 XT memory floor of this boot (NVRAM navi48-n44mem)
				char mf[160];
				snprintf(mf, sizeof(mf), "requested %u: UCLK max %u MHz, held %u MHz (response %#x); FCLK max %u MHz, held %u MHz (response %#x)",
				         amdgpu::smu_boot_n44_mem_floor_requested(),
				         amdgpu::smu_boot_n44_mem_floor_max(0u), amdgpu::smu_boot_n44_mem_floor_mhz(0u), amdgpu::smu_boot_n44_mem_floor_response(0u),
				         amdgpu::smu_boot_n44_mem_floor_max(1u), amdgpu::smu_boot_n44_mem_floor_mhz(1u), amdgpu::smu_boot_n44_mem_floor_response(1u));
				setProperty("Navi48,N44MemoryFloor", mf);
			}
			if (amdgpu::smu_boot_n44_disp_trial_requested()) {   // The RX 9060 XT display clock trial of this boot (NVRAM navi48-n44disp)
				char df[200];
				snprintf(df, sizeof(df), "trial %u: DISPCLK %u .. %u MHz, held %u MHz (response %#x); DPPCLK %u .. %u MHz, held %u MHz (response %#x)",
				         amdgpu::smu_boot_n44_disp_trial_requested(),
				         amdgpu::smu_boot_n44_disp_min(0u), amdgpu::smu_boot_n44_disp_max(0u), amdgpu::smu_boot_n44_disp_held(0u), amdgpu::smu_boot_n44_disp_response(0u),
				         amdgpu::smu_boot_n44_disp_min(1u), amdgpu::smu_boot_n44_disp_max(1u), amdgpu::smu_boot_n44_disp_held(1u), amdgpu::smu_boot_n44_disp_response(1u));
				setProperty("Navi48,N44DisplayClock", df);
				if (amdgpu::smu_boot_n44_disp_trial_requested() == 2u) {   // The DAL mailbox half
					char dl[720]; amdgpu::smu_boot_n44_dal_report(dl, sizeof(dl));
					setProperty("Navi48,N44DisplayClockDAL", dl);
				}
			}
		}
		// 908: the media blocks
		const uint32_t mm = amdgpu::smu_boot_mm_off_acked();
		if (!amdgpu::smu_boot_mm_off_requested()) snprintf(gm, sizeof(gm), "left as the firmware started them (no request)");
		else snprintf(gm, sizeof(gm), "JPEG %s, VCN %s (responses %#x)", (mm & 1u) ? "powered down" : "NOT acknowledged", (mm & 2u) ? "powered down" : "NOT acknowledged", amdgpu::smu_boot_mm_off_responses());
		setProperty("Navi48,MediaPower", gm);
	}
	setProperty("Navi48,BoardBootMeasurementsLive",false);
	if (const auto *od = amdgpu::smu_zero_rpm_probe_record()) {
		auto *data = OSData::withBytes(od, sizeof(*od));
		if (data) { setProperty("Navi48,ZeroRpmProbeRecord",data);data->release(); }
		setProperty("Navi48,ZeroRpmOverrideApplied",false);
	}
	{   // roadmap-4k160 886: what the fan policy of this boot is
		bool zeroOn = false; uint64_t fanEpoch = 0;
		const bool known = amdgpu::smu_zero_rpm_policy(&zeroOn, &fanEpoch);
		setProperty("Navi48,ZeroRpmKept", amdgpu::smu_zero_rpm_kept());
		setProperty("Navi48,FanPolicy", !known ? "unknown" : zeroOn ? "zero-rpm on (firmware default: fans stand still while cool)" : "zero-rpm off (fans always turn)");
		char fg[320];   // UNI: the generic fan settings (NVRAM navi48-fan-zero / navi48-fan-curve) and the board's own limits
		amdgpu::smu_fan_generic_describe(fg, sizeof(fg));
		setProperty("Navi48,FanSettings", fg);
		if (const auto *g = amdgpu::smu_fan_generic_record()) {
			if (auto *data = OSData::withBytes(g, sizeof(*g))) { setProperty("Navi48,FanSettingsRecord", data); data->release(); }
		}
	}
	if (const auto *off = amdgpu::smu_zero_rpm_override_record()) {
		auto *data = OSData::withBytes(off, sizeof(*off));
		if (data) { setProperty("Navi48,ZeroRpmOverrideRecord",data);data->release(); }
		setProperty("Navi48,ZeroRpmOverrideApplied",off->state==n48zero::State::Applied);
		setProperty("Navi48,ZeroRpmDisabledAtBoot",dev.smuOnline && n48zero::confirmedOff(*off));
		setProperty("Navi48,ZeroRpmOverrideState",static_cast<uint64_t>(off->state),32);
	}
	if (const auto *board = amdgpu::smu_board_boot_record()) {
		auto *data = OSData::withBytes(board, sizeof(*board));
		if (data) { setProperty("Navi48,BoardBootRecord", data); data->release(); }
		setProperty("Navi48,BoardBootExport", data ? "copied-to-registry" : "allocation-failed");
		setProperty("Navi48,BoardBootState", static_cast<uint64_t>(board->state), 32);
		setProperty("Navi48,BoardBootObservation", static_cast<uint64_t>(board->observation), 32);
		setProperty("Navi48,BoardBootThermalReady", false);
	} else if (const auto *seriesBoard = amdgpu::smu_board_boot_series_record()) {
		auto *data = OSData::withBytes(seriesBoard, sizeof(*seriesBoard));
		if (data) { setProperty("Navi48,BoardBootRecord", data); data->release(); }
		setProperty("Navi48,BoardBootExport", data ? "copied-to-registry" : "allocation-failed");
		setProperty("Navi48,BoardBootState", static_cast<uint64_t>(seriesBoard->state), 32);
		setProperty("Navi48,BoardBootObservation", static_cast<uint64_t>(seriesBoard->observation), 32);
		setProperty("Navi48,BoardBootThermalReady", false);
	}
	setProperty("Navi48,SMU704CompatibilityResult",dev.smuOnline ? "mailbox-online-see-stage-result" : "offline-see-stage-result");
	if (pciDevice && ctx.reached >= amdgpu::BringupStage::PSPFwLoad)
		pciDevice->setProperty("Navi48,ProvisionedThisBoot", true);
	setProperty("Navi48,StageReached", static_cast<uint64_t>(ctx.reached), 32);
	setProperty("Navi48,StageReachedName", amdgpu::stage_name(ctx.reached));
	setProperty("Navi48,StageResult", static_cast<uint64_t>(r), 32);
	if (r != kIOReturnSuccess) setProperty("Navi48,StageFailed", amdgpu::stage_name(ctx.failedAt));
	if (ctx.smuOnline) setProperty("SMU,FirmwareVersion", static_cast<uint64_t>(ctx.smuVersion), 32);
	if (ctx.mesFailed) setProperty("Navi48,MESFailed", true);
	if (ctx.reached >= amdgpu::BringupStage::ComputeDispatch || ctx.failedAt == amdgpu::BringupStage::ComputeDispatch) {
		setProperty("Navi48,ComputeDispatch", ctx.computePassed ? "passed" : "failed");
		setProperty("Navi48,IBTest", ctx.computeResult.ib_test_passed ? "passed" : "failed");
		setProperty("Navi48,ComputeLanesCorrect", static_cast<uint64_t>(ctx.computeResult.lanes_checked - ctx.computeResult.lanes_mismatched), 32);
		setProperty("Navi48,ComputeObserved0", static_cast<uint64_t>(ctx.computeResult.observed[0]), 32);
	}
	if (ctx.reached >= amdgpu::BringupStage::PM4Test || ctx.failedAt == amdgpu::BringupStage::PM4Test) {
		setProperty("Navi48,GFXQueueMappedByMES", ctx.cpLegacyRb ? "legacy-rb" : (ctx.kgqMapped ? "yes" : "no"));
		setProperty("Navi48,CPRingTest", ctx.cpRingTestPassed ? "passed" : "failed");
		setProperty("Navi48,ComputeQueueMapped", ctx.kcqMapped ? "yes" : "no");
		setProperty("Navi48,ComputeQueueTest", ctx.kcqTestPassed ? "passed" : "failed");
		setProperty("Navi48,CPEopTest", ctx.cpEopPassed ? "passed" : "failed");
		setProperty("Navi48,CPWriteDataTest", ctx.cpWriteDataPassed ? "passed" : "failed");
	}
	if (ctx.reached >= amdgpu::BringupStage::SDMAInit) {
		setProperty("Navi48,SDMACopyTest", ctx.sdmaCopyPassed ? "passed" : "failed");
		setProperty("Navi48,SDMACopyMismatched", static_cast<uint64_t>(ctx.sdmaCopy.mismatched), 32);
		// E1: the SDMA0_DCC_CNTL no-PTE compression clear is the DEFAULT.
		// The SDMAInit stage already applied it right after `sdma_init_full` (before its own copy test and
		// sweep), so this call is then a logged no-op (gSdmaDccDefaultDone). `navi48-sdmadcc=0` skips it.
		navi48_sdmadcc_default();
	}
	publishPDB0On(this, ctx);
	publishSDMAQ1On(this, ctx);
	publishSRBMOn(this, ctx);
	publishVMFragOn(this, ctx);
	// roadmap-4k160 887: GFX clock gating, opt-in (NVRAM navi48-gfxcg=1), right after the ladder and BEFORE the native self-test, which then
	// runs on the gated core (a second proof besides the ring test inside).
	if (r == kIOReturnSuccess && gGfxCgSwitch == 2u) {   // 888: the value latched at the start of start() (before the guard clears the switch)
		n48gfxcg::Report cg{};
		const kern_return_t cr = amdgpu::gfx_clock_gating_boot(ctx, cg);
		char text[160];
		snprintf(text, sizeof(text), "%s%s (safe mode %s, %u write(s); CGCG_CGLS_CTRL %#x -> %#x, MGCG_OVERRIDE %#x -> %#x)",
		         n48gfxcg::result_name(cg.result), cg.rolledBack ? ", put back" : "", cg.entered ? "entered" : "not entered", cg.writes,
		         cg.before[n48gfxcg::CgcgCtrl], cg.after[n48gfxcg::CgcgCtrl], cg.before[n48gfxcg::MgcgOverride], cg.after[n48gfxcg::MgcgOverride]);
		setProperty("Navi48,GfxClockGating", cr == kIOReturnNotReady ? "not run" : text);
	} else setProperty("Navi48,GfxClockGating", gGfxCgSwitch == 2u ? "armed, ladder incomplete" : gGfxCgSwitch == 1u ? "off" : "off (switch not read)");
	{   // roadmap-4k160 893: the busy state after the whole bring-up (read-only), and what the idle experiment switch did this boot
		if (ctx.dev) amdgpu::idle_trace(*ctx.dev, "after the ladder and clock gating");
		// 900 (experiment bit 7): the idle poke starts here, once the whole bring-up has passed
		if (r == kIOReturnSuccess && ctx.dev && n48idlex::idle_poke(amdgpu::idlex_bits())) amdgpu::idle_poke_start(*ctx.dev, ctx.mes);
		char ix[400];
		snprintf(ix, sizeof(ix), "armed %u, applied %u (bit 0 = scheduler named on pipe 0, bit 1 = scheduler pipe 1 started, bit 2 = GC hub fault defaults, bit 3 = first GC flush after the core setup, bit 5 = kernel graphics queue marked KMD_QUEUE, bit 6 = IB test packets one at a time, bit 7 = idle poke, bit 8 = poke the CPF_BUSY-alone state)", amdgpu::idlex_bits(), amdgpu::idlex_applied());
		setProperty("Navi48,IdleX", ix);
	}
	// NATIVE S1b: once, after the ladder, only when the gate accepted navi48-native=1. Every wait inside is bounded at 2 s.
	if (nativeGate == n48native::kGateOn && r == kIOReturnSuccess) {
		(void)amdgpu::native_s1b_run(ctx);
		publishNativeS1bOn(this);
		if (amdgpu::native_s1b_latched()) publishNativeVramOn(pciDevice, vramMB);   // (K5) only on a native boot whose self-test latched
	}
	// (S3 resume diagnosis) in a boot armed for the resume, the graphics-core registers as the boot's ladder leaves them (once)
	if (n48_s3_armed() && r == kIOReturnSuccess && ctx.dev) { extern void n48_s3_reg_boot_snapshot(const amdgpu::DeviceContext &); n48_s3_reg_boot_snapshot(*ctx.dev); }
	N48LOG("stages: ladder %s — reached %u (%s), result 0x%x", r == kIOReturnSuccess ? "complete" : "stopped",
	       (unsigned)ctx.reached, amdgpu::stage_name(ctx.reached), r);
}

// ---------------------------------------------------------------------------
// Userspace access
// ---------------------------------------------------------------------------

amdgpu::BringupContext *Navi48Bringup::bringupContext() { return &gBringup; }

void Navi48Bringup::fillCounters(Navi48Counters *out) {
	if (!out) return;
	out->irq_count        = irqCount;
	out->irq_entries      = irqEntries;
	out->irq_eop          = irqEop;
	out->irq_faults       = irqFaults;
	out->irq_cp_errors    = irqCpError;
	out->irq_other        = irqOther;
	out->submits          = submits;
	out->fences_completed = fencesCompleted;
	out->fence_timeouts   = fenceTimeouts;
}

IOReturn Navi48Bringup::newUserClient(task_t owningTask, void *securityID, UInt32 type,
                                      OSDictionary *properties, IOUserClient **handler) {
	if (!handler) return kIOReturnBadArgument;
	*handler = nullptr;
	if (!clockCaptureGate.publicAccess()) return kIOReturnNotReady;
	// NATIVE S1c: type 'N48N' is the native user client; every other type is the legacy Navi48UserClient, exactly as before.
	if (type == N48N_UC_TYPE) return IOAccelNavi48NativeClient::create(this, this, n48native::policy::kRouteBringup, owningTask, securityID, type, properties, handler);   // (G6) the Navi48Bringup route (WindowServer, root tools); the accelerator route is Navi48MetalNub's native_open
	auto *uc = OSTypeAlloc(Navi48UserClient);
	if (!uc) return kIOReturnNoMemory;
	if (!uc->initWithTask(owningTask, securityID, type, properties)) {
		uc->release(); return kIOReturnNotPermitted;
	}
	if (!uc->attach(this)) { uc->release(); return kIOReturnInternalError; }
	if (!uc->start(this))  { uc->detach(this); uc->release(); return kIOReturnInternalError; }
	*handler = uc;
	return kIOReturnSuccess;
}

// ---------------------------------------------------------------------------
// Interrupts
// ---------------------------------------------------------------------------
//
// The card is a PCIe device with MSI capability; macOS exposes each interrupt
// the device can raise as a numbered source on the IOPCIDevice, and
// getInterruptType() says which of them is message-signalled. We take the
// first messaged source — INTx on a modern Radeon is shared and level
// triggered, and acking it needs register knowledge we would rather not
// depend on during bring-up.
//
// The handler runs on our own work loop (IOInterruptEventSource dispatches
// there, not in primary interrupt context), so draining the ring, reading
// registers and logging are all legal.
//
// Acking: IH v7 rearms through IH_RB_RPTR, which ih_process() already writes
// at the end of every drain (RPTR_REARM is set when enable_cpu_intr is on).
// So "handle" == "drain the ring", and an empty drain is harmless.

void Navi48Bringup::interruptTrampoline(OSObject *owner, IOInterruptEventSource *src, int count) {
	// Static per-ring admission precedes even the owner cast. Late/stale source
	// callbacks cannot dereference a detached service or act on a new epoch.
	amdgpu::IHLease callback(gBringup.ih, owner, src);
	if (!callback) return;
	auto *self = OSDynamicCast(Navi48Bringup, owner);
	if (self) self->handleInterrupt(count);
}

void Navi48Bringup::handleInterrupt(int count) {
	amdgpu::BringupContext &ctx = gBringup;
	amdgpu::IHLease callback(ctx.ih, dev);
	if (!callback || ctx.dev != &dev || !ctx.ih.inited) return;
	irqCount++;

	amdgpu::IHEntry e[32];
	uint32_t total = 0;
	// MILESTONE 3 step 1: did this drain see an end-of-pipe entry? If so, and if
	// the bridge is armed, Apple's own retire runs once after the drain (not once
	// per entry — checkTimestamps walks every channel, so one call covers them
	// all). r38 measured EOP as client 0x14 / src 0xb5 (181); the client id is
	// recorded rather than used as a gate, so a different client still fires the
	// bridge and the log says which one it was.
	bool sawEop = false;
	uint32_t eopClient = 0;
	// The SDMA trap. live1 saw one `client 10 src 49 ring 1` entry per drained SDMA frame.
	bool sawTrap = false;
	uint32_t trapClient = 0;
	// Drain until the ring reports empty; a single MSI can cover many entries.
	for (int pass = 0; pass < 16; pass++) {
		uint32_t n = amdgpu::ih_poll(dev, ctx.ih, e, 32, 0);
		if (n == 0) break;
		total += n;
		for (uint32_t i = 0; i < n; i++) {
			// DCE (display) entries first, by CLIENT id: the DCN source ids overlap nothing in the
			// switch below, but a DCE entry must be recognised by client AND source together
			// (dcn41_ih_to_irq returns NONE for any other client). n48dcn classifies it, acknowledges
			// it the way amdgpu_dm_irq_handler does — ack before anything else — counts it by kind and
			// instance, and keeps its own small log budget, so these never land in irqOther.
			// Already latched by common drain, even beyond this diagnostic array.
			if (amdgpu::ih_thermal_kind(e[i]) != amdgpu::IHThermalKind::None) continue;
			if (n48dcn::ihEntry(e[i].client_id, e[i].src_id, e[i].src_data[0])) continue;
			switch (e[i].src_id) {
			case 181: irqEop++;
				sawEop = true; eopClient = e[i].client_id;
				amdgpu::n1c_userq_eop((uint8_t)e[i].ring_id, e[i].src_data[0]);   // roadmap-4k160 0.0.819 (C5 / K1): counted only while the user-queue experiment runs
				break;   // CP end-of-pipe
			case 49:  irqOther++;
				if (e[i].client_id == 0x0a) { sawTrap = true; trapClient = e[i].client_id; }
				break;   // SDMA trap (SUSPECTED id, ): counted as before, and bridged below
			case 0:   irqFaults++;  break;   // UTCL2 / VM fault
			case 183: case 184: case 185: irqCpError++; break;
			default:  irqOther++;   break;
			}
			// Src 0 (UTCL2 / VM fault) gets its OWN budget and its OWN line.
			// Class A's walk is 43 entries on arm5/7/8/9 and 102 on arm6; the shared 32 above could
			// not carry one whole walk, and the two-dword line dropped src_data[2..3] (the element
			// count) and the timestamp, which is how the stride and the interleave have to be read.
			// dw1-3 are RECONSTRUCTED from the decode (amdgpu_ih.h: DW1 = timestamp_lo, DW2 =
			// timestamp_hi in [15:0], DW3 = pasid | node_id << 16). ih_v7_0.cpp's decoder does not
			// keep DW2 bit 31 (timestamp_src) or DW2[30:16], so dw2 here is the timestamp's high
			// half only - stated rather than implied, because a reconstructed dword that silently
			// differs from the wire is exactly the class of instrument this project has been burned by.
			if (e[i].src_id == 0) {
				// roadmap-4k160 0.0.817 (C3d): decode the UTCL2 / VMC fault and charge it to the session that holds the VMID.
				if (n48vmf::is_fault(e[i].client_id, e[i].src_id))
					amdgpu::n1c_vm_fault(e[i].client_id, e[i].vmid, e[i].vmid_src, e[i].src_data[0], e[i].src_data[1]);
				if (irqSrc0LogBudget > 0) {
					irqSrc0LogBudget--;
					const uint32_t dw1 = (uint32_t)(e[i].timestamp & 0xFFFFFFFFull);
					const uint32_t dw2 = (uint32_t)((e[i].timestamp >> 32) & 0xFFFFull);
					const uint32_t dw3 = (uint32_t)e[i].pasid | ((uint32_t)e[i].node_id << 16);
					N48LOG("irq: src0 fault client %u ring %u vmid %u vmidsrc %u data %08x %08x %08x %08x; "
					       "dw1 %08x dw2 %08x dw3 %08x (ts %#llx, pasid %#x, node %u)",
					       e[i].client_id, e[i].ring_id, e[i].vmid, e[i].vmid_src,
					       e[i].src_data[0], e[i].src_data[1], e[i].src_data[2], e[i].src_data[3],
					       dw1, dw2, dw3, (unsigned long long)e[i].timestamp, e[i].pasid, e[i].node_id);
				}
			} else if (irqLogBudget > 0) {
				irqLogBudget--;
				N48LOG("irq: client %u src %u ring %u vmid %u data %08x %08x",
				       e[i].client_id, e[i].src_id, e[i].ring_id, e[i].vmid,
				       e[i].src_data[0], e[i].src_data[1]);
			}
		}
	}
	irqEntries += total;
	// The completion bridge. Inert unless armed; it refuses on its own
	// guards if Apple's objects are not there, and it is capped per boot. This
	// runs on our work loop, not in primary interrupt context, so calling into
	// Apple's scheduler here is legal.
	if (sawEop) amdgpu::n1c_fence_wake();   // roadmap-4k160 0.0.816 (C3c-2): a native fence wrote its seqno: wake the napping waits
	if (sawEop) amdgpu::idle_poke_kick();   // roadmap-4k160 902 (idlex bit 9): a frame has just finished: look at the core now, not at the next tick
	if (sawEop) n48::hw_hook_eop_bridge_fire(eopClient);
	else if (sawTrap) n48::hw_hook_sdma_trap_bridge_fire(trapClient);   // one checkTimestamps covers every channel
	(void)count;
}

bool Navi48Bringup::armInterrupts() {
	if (intArmed) return true;
	if (!pciDevice) return false;

	int msiIndex = -1;
	for (int i = 0; i < 8; i++) {
		int type = 0;
		if (pciDevice->getInterruptType(i, &type) != kIOReturnSuccess) break;
		N48LOG("irq: source %d type %#x%s", i, type,
		       (type & kIOInterruptTypePCIMessaged) ? " (message-signalled)" : " (level/INTx)");
		if (type & kIOInterruptTypePCIMessaged) { msiIndex = i; break; }
	}
	if (msiIndex < 0) {
		N48LOG("irq: no message-signalled interrupt source — staying on the polled path");
		return false;
	}

	workLoop = IOWorkLoop::workLoop();
	if (!workLoop) { N48LOG("irq: no work loop"); return false; }
	intSource = IOInterruptEventSource::interruptEventSource(
		this, &Navi48Bringup::interruptTrampoline, pciDevice, msiIndex);
	if (!intSource) {
		N48LOG("irq: interruptEventSource(index %d) failed", msiIndex);
		workLoop->release(); workLoop = nullptr; return false;
	}
	if (workLoop->addEventSource(intSource) != kIOReturnSuccess) {
		N48LOG("irq: addEventSource failed");
		intSource->release(); intSource = nullptr;
		workLoop->release(); workLoop = nullptr; return false;
	}
	if (!amdgpu::ih_bind_interrupt(gBringup.ih, this, intSource)) {
		workLoop->removeEventSource(intSource);
		intSource->release(); intSource = nullptr;
		workLoop->release(); workLoop = nullptr;
		N48LOG("irq: IH registration busy/closed lifecycle not joined");
		return false;
	}
	intSource->enable();
	intArmed = true;
	irqLogBudget = 32;
	irqSrc0LogBudget = kIrqSrc0LogLines;   // Src-0 entries get their own, wider budget
	N48LOG("irq: armed on MSI source %d — IH ring will run with ENABLE_INTR=1", msiIndex);
	// A SEPARATE line, deliberately: the line above is 0.0.384's verbatim, so nothing that reads it moves.
	N48LOG("irq: src-0 (UTCL2 / VM fault) entries have their OWN log budget of %u line(s) this boot and print "
	       "dw1-3 and src_data[2..3] (: class A's walk is 43-102 entries and the shared 32 could not "
	       "carry one). Worst case %u extra line(s) for the whole boot; a fault-free boot prints none of them.",
	       irqSrc0LogBudget, kIrqSrc0LogLines);
	return true;
}

void Navi48Bringup::disarmInterrupts() {
	// Do not assume disable/removeEventSource waits for callbacks. Admission
	// closes and joins first; self-close leaves every owner/source resource alive.
	if (!amdgpu::ih_close(gBringup.ih)) {
		N48LOG("irq: detach refused: IH callbacks active; resources retained");
		return;
	}
	if (intSource) {
		intSource->disable();
		if (workLoop) workLoop->removeEventSource(intSource);
		intSource->release(); intSource = nullptr;
	}
	if (workLoop) { workLoop->release(); workLoop = nullptr; }
	intArmed = false;
}

void Navi48Bringup::publishInterruptCounters() {
	if (!intArmed) return;
	setProperty("Navi48,IRQArmed", true);
	setProperty("Navi48,IRQCount", irqCount, 64);
	setProperty("Navi48,IRQEntries", irqEntries, 64);
	setProperty("Navi48,IRQEop", irqEop, 64);
	setProperty("Navi48,IRQFaults", irqFaults, 64);
	setProperty("Navi48,IRQCPErrors", irqCpError, 64);
	setProperty("Navi48,IRQOther", irqOther, 64);
	N48LOG("irq: %llu interrupts, %llu entries (eop %llu, faults %llu, cp-errors %llu, other %llu)",
	       irqCount, irqEntries, irqEop, irqFaults, irqCpError, irqOther);
}

// ---------------------------------------------------------------------------
// IOService lifecycle
// ---------------------------------------------------------------------------

// S3 step 0 (0.1.11, platform check): NVRAM navi48-s3probe=1 = ONE boot in which this driver does not attach to the card at all
// ("identify only"), so the machine's own S3 (AM5 board, USB, Wi-Fi / Bluetooth) can be measured without our GPU code in the way.
// The switch is latched once and DISARMED here (written to 0 + forced sync; on this machine a deleted variable comes back, a written
// one persists - nb/nbguard.sh), before anything it selects happens: the next boot is a normal one whatever this one ends in.
// A switch that cannot be disarmed is not run (916's rule). The latch is published on the PCI device ("Navi48,S3Probe"): RDNA4FB
// 0.0.37 drops its system sleep veto and its idle sleep assertion ONLY when it finds that property, never from NVRAM itself, so
// RDNA4FB can never be without its veto while this driver is running. Absent / 0 = exactly 0.1.10.
// (0.1.17+: in the late-start modes the driver DOES start in such a boot; the witness then takes the veto and an idle-sleep
// assertion over before it has the driver matched: s3_witness.inc afterWakeFire.)
// S3 step 1 (0.1.12, evidence): the value 2 is the same identify-only boot PLUS the witness of s3_witness.inc on the PCI device: it
// records the power messages of a real S3 in order and with their times, reads two PCI configuration words and writes nothing to
// the card. Any other value = no probe boot.
namespace { bool nb_nvram_read(const char *name); uint32_t nb_nvram_u32(const char *name); }
// (S3 experiment "late start") navi48-s3probe=3 = the identify-only boot with the witness, and 8 s after the wake the
// witness sets this and has the card's PCI device matched again: the driver then attaches for the FIRST time in this boot, on a
// card exactly as the wake from S3 left it, and runs its normal start: does the boot ladder work on such a card? No "second run"
// question is involved (nothing of the ladder ran before). The native desktop is forced off for that start (nb_nvram_on).
static volatile uint32_t gS3LateStart;
// (S3 step 2, increment 1) navi48-s3probe=5 = the late start with the COLD LIGHT. The witness keeps what the display code
// takes from the firmware-lit state (dcn/navi48_bootcap.h: the VBIOS window, a read-only register census) while that state still
// exists, and NVRAM navi48-s3light=<level> says how far the cold light may go in this one boot (1 = start our DAL firmware on the
// zeroed DMCUB and stop). Both switches are one-boot switches, written back to 0 when they are read.
#include "dcn/navi48_bootcap.h"
#include "dcn/navi48_roleswap_pure.h"
namespace n48bootcap { Store gStore; }
static uint32_t gS3LightLevel;          // 0 = no cold light (every other mode); set once, before the witness starts
void n48_coldlight_after_dal(Navi48Bringup *drv, uint32_t rc, uint32_t stage);   // defined next to the DMUB boot op
void n48_coldlight_before_dal(Navi48Bringup *drv);
void n48_coldlight_aux(Navi48Bringup *drv);
#include "s3_witness.inc"
static uint32_t n48_s3probe_latched() {      // 0 = normal boot, 1 = identify-only, 2 = identify-only + witness
	static uint32_t latched = 0;   // 0 = not read yet, 1 = off, 2 = mode 1, 3 = mode 2, 4 = mode 3
	if (__atomic_load_n(&gS3LateStart, __ATOMIC_ACQUIRE) != 0u) return 0u;   // The late start: this probe attaches
	if (latched == 0) {
		const uint32_t v = nb_nvram_u32("navi48-s3probe");
		const bool want = v >= 1u && v <= 5u;      // 4 = the late start WITH the native desktop activation; 0.1.20: 5 = the same with the boot capture and the cold light
		bool disarmed = false;
		if (want) {
			if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
				if (OSData *zero = OSData::withBytes("0", 1)) {
					const bool wr = options->setProperty("navi48-s3probe", zero);
					const bool syn = options->setProperty("IONVRAM-FORCESYNCNOW-PROPERTY", "navi48-s3probe");
					zero->release();
					// The force-sync answers false this early (first try, 25 Nov 2026 12:12: "NOT disarmed", yet the variable read 0
					// after the boot = the write itself had worked; xnu IODTNVRAM::syncInternal returns the backing store's sync() result).
					// Disarmed = the write was taken AND reads back as 0. An unsynced 0 reaches the flash at the boot guard's own sync
					// (~90 s in, nbguard nsync), at probe-run.sh's `nvram -s` or at a clean shutdown; a reset before that only gives one
					// more identify-only boot (the safe mode: nothing of ours touches the card), which then syncs it the same way.
					const bool back0 = nb_nvram_u32("navi48-s3probe") == 0u && !nb_nvram_read("navi48-s3probe");
					disarmed = wr && back0;
					N48LOG("s3probe: disarm write %s, read back %s, force-sync %s", wr ? "taken" : "REFUSED", back0 ? "0" : "STILL SET",
					       syn ? "done" : "refused (this early in the boot; the guard's sync or a clean shutdown commits it)");
				}
				options->release();
			}
			N48LOG("s3probe: NVRAM navi48-s3probe=%u read and %s", v, disarmed ? "written back to 0: this boot is identify-only" : "NOT disarmed (the write was refused): ignored, normal boot");
		}
		latched = want && disarmed ? v + 1u : 1u;
		if (latched == 6u) {      // The cold-light level of this one boot; disarmed like the switch itself
			gS3LightLevel = nb_nvram_u32("navi48-s3light");
			if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
				if (OSData *zero = OSData::withBytes("0", 1)) { (void)options->setProperty("navi48-s3light", zero); zero->release(); }
				options->release();
			}
			if (gS3LightLevel < 1u || gS3LightLevel > 7u) { N48LOG("s3probe: navi48-s3light=%u is not a level this build knows: level 1 is used", gS3LightLevel); gS3LightLevel = 1u; }
			N48LOG("s3probe: cold light level %u for this boot (navi48-s3light written back to 0)", gS3LightLevel);
		}
	}
	return latched - 1u;
}

// (S3 resume, R2) NVRAM navi48-s3=1 = in THIS boot the driver brings the card back after a system sleep itself. Read once,
// written back to 0 at once (one boot, like navi48-s3probe); the answer is published on the PCI device as "Navi48,S3Resume" so that
// RDNA4FB (>= 0.0.38) and Navi48Framebuffer (Navi48Accel >= 0.0.18) drop their system-sleep veto in this boot only.
static uint32_t gS3Resume;      // 1 = armed for this boot
bool n48_s3_armed() { return gS3Resume != 0u; }
// PERMANENT sleep. NVRAM navi48-s3=2 = every boot allows the system sleep (not written back). Safety net: the save writes 3
// ("asleep"), a finished resume writes 2 again. A boot that reads 3 = the last boot ended inside a sleep or a resume (black screen,
// forced restart): this boot keeps the sleep veto (safe), and 2 is written again so the next boot sleeps.
static uint32_t gS3Permanent;   // 1 = navi48-s3=2 in this boot
static bool n48_s3_nvram_put(const char *v) {
	bool ok = false;
	if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
		if (OSData *d = OSData::withBytes(v, (unsigned)strlen(v))) {
			ok = options->setProperty("navi48-s3", d);
			(void)options->setProperty("IONVRAM-FORCESYNCNOW-PROPERTY", "navi48-s3");
			d->release();
		}
		options->release();
	}
	return ok;
}
void n48_s3_mark(bool asleep) {
	if (!gS3Permanent) return;
	const bool ok = n48_s3_nvram_put(asleep ? "3" : "2");
	N48LOG("s3resume: permanent mode: navi48-s3=%s %s (%s)", asleep ? "3" : "2", ok ? "written" : "NOT written",
	       asleep ? "a forced restart before the resume ends gives one boot without sleep" : "the resume ended: every boot sleeps again");
}
static bool n48_s3resume_latched() {
	static uint32_t latched = 0;
	if (latched == 0) {
		const uint32_t sv = nb_nvram_u32("navi48-s3");
		if (sv == 2u) {
			gS3Permanent = 1u; latched = 2u;
			N48LOG("s3resume: NVRAM navi48-s3=2 (permanent): this boot allows the system sleep and resumes the card itself");
			gS3Resume = 1u;
			return true;
		}
		if (sv == 3u) {
			const bool ok = n48_s3_nvram_put("2");
			latched = 1u;
			N48LOG("s3resume: NVRAM navi48-s3=3: the last boot ended inside a sleep or a resume: THIS boot keeps the sleep veto; navi48-s3=2 %s for the next boot",
			       ok ? "written" : "NOT written");
			gS3Resume = 0u;
			return false;
		}
		bool want = sv == 1u, disarmed = false;
		if (want) if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
			if (OSData *zero = OSData::withBytes("0", 1)) {
				disarmed = options->setProperty("navi48-s3", zero) && nb_nvram_u32("navi48-s3") == 0u;
				zero->release();
			}
			options->release();
		}
		latched = want && disarmed ? 2u : 1u;
		if (want) N48LOG("s3resume: NVRAM navi48-s3=1 read and %s", disarmed ? "written back to 0: this boot allows the system sleep and resumes the card itself" : "NOT written back: ignored");
	}
	gS3Resume = latched == 2u ? 1u : 0u;
	return latched == 2u;
}
IOService *Navi48Bringup::probe(IOService *provider, SInt32 *score) {
	if (const uint32_t s3probe = n48_s3probe_latched()) {
		if (provider) provider->setProperty("Navi48,S3Probe", s3probe == 5u ? "identify-only + S3 witness + boot capture + late start with the COLD LIGHT after the wake: Navi48Bringup 0.1.104 did not attach (NVRAM navi48-s3probe=5, one boot)"
		                                                    : s3probe == 4u ? "identify-only + S3 witness + late start WITH the native desktop after the wake: Navi48Bringup 0.1.104 did not attach (NVRAM navi48-s3probe=4, one boot)"
		                                                    : s3probe == 3u ? "identify-only + S3 witness + late start after the wake: Navi48Bringup 0.1.104 did not attach (NVRAM navi48-s3probe=3, one boot)"
		                                                    : s3probe == 2u ? "identify-only + S3 witness: Navi48Bringup 0.1.104 did not attach (NVRAM navi48-s3probe=2, one boot)"
		                                                                    : "identify-only: Navi48Bringup 0.1.104 did not attach (NVRAM navi48-s3probe=1, one boot)");
		N48LOG("probe: identify-only boot (navi48-s3probe=%u): not attaching", s3probe);
		if (s3probe >= 2u) n48_s3_witness_start(provider, s3probe >= 3u, s3probe >= 4u, s3probe == 5u);
		return nullptr;
	}
	uint32_t on = 0;
	if (!PE_parse_boot_argn("navi48bringup", &on, sizeof(on)) || on == 0) return nullptr;
	if (!super::probe(provider, score)) return nullptr;
	if (n48_s3resume_latched() && provider)
		provider->setProperty("Navi48,S3Resume", gS3Permanent ? "the kernel driver brings the card back after a system sleep (NVRAM navi48-s3=2, every boot)" : "the kernel driver brings the card back after a system sleep in this boot (NVRAM navi48-s3=1, one boot)");
	auto *pci = OSDynamicCast(IOPCIDevice, provider);
	if (!pci) return nullptr;
	uint32_t vendorDevice = pci->configRead32(kIOPCIConfigVendorID);
	uint16_t device = static_cast<uint16_t>(vendorDevice >> 16);
	// UNI: one kext, a table of cards (amd/card_profile.h). Navi 48 = the 0.0.969 path unchanged; Navi 44 = survey only unless navi48-n44.
	const amdgpu::CardProfile *prof = (vendorDevice & 0xffff) == 0x1002 ? amdgpu::card_profile_for_device(device) : nullptr;
	if (!prof) {
		N48LOG("probe: 0x%08x not an RDNA4 card this driver knows, ignoring", vendorDevice); return nullptr;
	}
	static amdgpu::CardKind claimed = amdgpu::CardKind::Unknown;   // one card kind per boot: the profile is driver-wide
	if (claimed != amdgpu::CardKind::Unknown && claimed != prof->kind) {
		N48LOG("probe: %s (0x%04x) ignored: this boot already drives a %s", prof->chip, device, amdgpu::card().chip); return nullptr;
	}
	claimed = prof->kind;
	amdgpu::card_profile_select(prof);
	if (prof->kind == amdgpu::CardKind::Navi48)
		N48LOG("probe: Navi 48 %s (0x%04x) — bring-up enabled", device == 0x7550 ? "RX 9070/XT" : "R9700", device);
	else
		N48LOG("probe: %s (0x%04x, %s) — profile not yet proven on a card: survey only unless boot-arg navi48-n44=<stage>", prof->chip, device, prof->gfx);
	return this;
}

#include "service_boot_capture.inc"

namespace { bool nb_nvram_on(); bool nb_rates_on(); bool nb_dp2_on(); }   // 844 (N1) / 851 (N3) / 858 (C3 M-B2): defined with nativeBoot() below
// HDMI40-BEGIN
namespace { uint32_t nb_nvram_u32(const char *name); }
// HDMI40-END
bool Navi48Bringup::start(IOService *provider) {
	n48captureboot::StartScope startup(clockCaptureGate,reinterpret_cast<uintptr_t>(current_thread()));
	if (!startup) return false;
	if (!super::start(provider)) return false;
	if (gS3Resume && (s3WatchCall = thread_call_allocate(s3WatchFire, this))) {      // Not armed 5 minutes after start = this driver vetoes the sleep itself
		uint64_t deadline = 0; clock_interval_to_deadline(300, kSecondScale, &deadline); thread_call_enter_delayed(s3WatchCall, deadline);
	}
	publishBootSwitches();   // FIRST, before any nub exists: Navi48Accel reads "Navi48,BootDefaults" from here
	// RDNA4FB (>= 0.0.52) offers macOS the 4K's hardware cursor only when this kernel clears CM_BYPASS on the cursor pipes:
	// without it the sprite is programmed but never reaches the screen. 1 = cleared; absent / 0 = not (NVRAM navi48-nocmfix=1).
	setProperty("Navi48,CursorCm", ::navi48_nvram_u32("navi48-nocmfix") == 1u ? 0ull : 1ull, 32);
	if (!getProperty("Navi48,CursorCmHold")) setProperty("Navi48,CursorCmHold", 0ull, 32);   // RDNA4FB 0.0.54 reads it (present = obey)
// VTGVA-BEGIN
	gGvaLatched = ::navi48_nvram_u32("navi48-gva")==1u;
// VTGVA-END
// HDMI47-BEGIN
	n48dcn::hdmiRetimeLatch(::navi48_nvram_u32("navi48-hdmirate")==1u);   // same-clock HDMI rate trial: latched once, no IO here
// HDMI47-END
// VCN43-BEGIN
// VCN49-BEGIN
// VCN50-BEGIN
	// VCN power/clock window is admitted only by the retained-owner
	// runtime path. Startup latches policy; it performs no VCN operation.
	const uint32_t vcn49Mode = ::navi48_nvram_u32("navi48-vcnrt");
	if(vcn49Mode==2u){
		n48vcn50::latchMode(2u);
		setProperty("Navi48,VCN50", "enabled: retained 160Hz owner; baseline-relative DML; reviewer card validation required");
	}else n48vcnrt::latch(vcn49Mode==1u);
#if 0
// VCN50-END
	// Fail-closed checkpoint: the DID-only proof does not cover the retained
	// 313 MHz FCLK state (see VCN49_REPORT.md and the real-DML host regression).
	// Read once as before. Mode 1 keeps 927; mode 2 admits neither runtime nor
	// the legacy boot experiment, even if navi48-vcn was left set separately.
	const uint32_t vcn49Mode = ::navi48_nvram_u32("navi48-vcnrt");
	n48vcnrt::latch(vcn49Mode==1u);
	if(vcn49Mode==2u)setProperty("Navi48,VCN49", "closed: 313MHz FCLK watermark coverage and bounded recovery unqualified");
// VCN50-BEGIN
#endif
// VCN50-END
#if 0
// VCN49-END
	n48vcnrt::latch(::navi48_nvram_u32("navi48-vcnrt")==1u);
// VCN49-BEGIN
#endif
// VCN49-END
// VCN48-BEGIN
	if(n48vcnrt::enabled())setProperty("Navi48,VCNService",1u,32);
// VCN48-END
// VCN49-BEGIN
	if (vcn49Mode!=2u && !n48vcnrt::enabled()) {
#if 0
// VCN49-END
	if (!n48vcnrt::enabled()) {
// VCN49-BEGIN
#endif
// VCN49-END
// VCN43-END
	// 909: latched once. No VCN work (including reporting) on the default path.
	// 911: or the NVRAM variable navi48-vcn (set with `nvram navi48-vcn=N`, no EFI config change). A boot-arg, also navi48-vcn=0,
	// always wins (the escape hatch when the variable is set). Read once, here; user space clears the variable after its boot.
	if (!PE_parse_boot_argn("navi48-vcn", &vcnStage, sizeof(vcnStage))) {
		vcnStage = ::navi48_nvram_u32("navi48-vcn");
		// 916: a one-shot switch read from NVRAM DISARMS ITSELF here, before anything it selects can run: boot K (914, navi48-vcn=4)
		// panicked on every boot because the variable was still there on the next one. Delete + forced sync through the /options
		// properties `nvram -d` / `nvram -s` use (IONVRAM-DELETE-PROPERTY, IONVRAM-FORCESYNCNOW-PROPERTY). A boot-arg is not touched.
		if (vcnStage) {
			bool gone = false;
			if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
				const bool del = options->setProperty("IONVRAM-DELETE-PROPERTY", "navi48-vcn");
				const bool syn = options->setProperty("IONVRAM-FORCESYNCNOW-PROPERTY", "navi48-vcn");
				gone = del && syn && options->getProperty("navi48-vcn") == nullptr;
				options->release();
			}
			N48LOG("vcn: NVRAM navi48-vcn=%u read and %s for the next boot", vcnStage, gone ? "DELETED" : "NOT deleted (the delete was refused)");
			setProperty("Navi48,VCNSwitchDisarmed", gone ? "yes" : "no");
			if (!gone) vcnStage = 0;   // a switch that cannot be disarmed is not run
		}
	}
// VCN43-BEGIN
	} // runtime mode never runs the legacy boot VCN stages
// VCN43-END
	// Candidate identity only; no startup probe or clock mutation. A one-shot
	// userspace clock tool must see this exact marker before opening a client.
	setProperty("Navi48,ClockRecoveryCandidate", "773-clock-recovery-v1");
	if (!gVramMmLock) gVramMmLock = IOLockAlloc();   // never freed: a verb may hold it at stop
	if (!gScanoutLock) gScanoutLock = IOLockAlloc(); // Never freed, same reason
	if (!gFmLock) gFmLock = IOLockAlloc();           // (switch 74, flip mode) never freed, same reason
	if (!gSfLock) gSfLock = IOLockAlloc();           // (`scanout full`'s published capture) never freed, same reason
	if (!amdgpu::gTlb83Lock) amdgpu::gTlb83Lock = IOLockAlloc();   // (switch 83's leaf lock) never freed, same reason
	pciDevice = OSDynamicCast(IOPCIDevice, provider);
	gBringupPci = pciDevice;
	gBringupSelf = this;
	navi48_fbwc_boot();   // Boot-arg navi48-fbwc=1 only; otherwise returns at once
	// The host-page range guard's RAM top, derived once from the EFI memory map. HERE because it
	// must run exactly once, single-threaded, before any hook exists and therefore long before gfxc_read can be called; it
	// reads boot_args only, touches no register, and on every failure path leaves the guard at 0.0.385's constant.
	n48::hw_hook_ramtop_init();
	{   // 915: evidence only (see hw_hook_arv_probe): what boot.efi forwarded for the authenticated root, before this driver touches anything
		static char arv[400];
		n48::hw_hook_arv_probe(arv, sizeof arv);
		N48LOG("arv at start: %s", arv);
		setProperty("Navi48,ArvAtStart", arv);
	}
	n48::hw_hook_arv_watch_start();      // 918: the ARV watch (its own thread); what the previous boot left is published now
	N48LOG("arv watch: breadcrumb of the previous boot: %s", n48::hw_hook_arv_prev());
	setProperty("Navi48,ArvCrumbPrevious", n48::hw_hook_arv_prev());
	if (!pciDevice) { N48LOG("start: no PCI provider"); return false; }
	pciDevice->setMemoryEnable(true);
	latchPciBars(pciDevice);   // (review item A) every BAR's FULL base and size, once, for BoImportHost's device-page refusal

	if (!mapRegisters()) { N48LOG("start: BAR5 unavailable — aborting"); return false; }
	if (!probeMemSize())  { N48LOG("start: MMIO not usable — aborting"); unmapRegisters(); return false; }
	if (!loadOnDieDiscovery()) {
		N48LOG("start: IP discovery unavailable — MMIO works, but no register map");
	} else if (!cardConfirmed()) {
		// UNI: the discovery table does not confirm the PCI ID's profile, or the card is a not-yet-proven one (Navi 44) and the
		// tester did not allow a step: read-only survey, then stay attached with the registry properties and nothing else.
		surveyIPs();
		surveyPSP();
		N48LOG("start: %s survey done — no engine, display or firmware step on this boot", amdgpu::card().chip);
		return true;
	} else {
		resolvePortSwap();   // 841: BEFORE the first display register read (the surveys, the DCN bind, every engine)
		{   // 844 (N1): say EARLY that the kernel will activate the displays itself, so the userland service waits instead of starting its own activation
			uint32_t safeX = 0;
			(void)nb_rates_on();   // 851: latch the boot-rates switch before the guard can clear it
			(void)nb_dp2_on();     // 858: ... and the second-DisplayPort-display switch
// HDMI40-BEGIN
			n48dcn::hdmiEdidLatch(nb_nvram_u32("navi48-hdmiedid"));
// HDMI40-END
			// 888: ... and the GFX clock gating switch. 887 read it after the ladder, seconds after "pending" below: the guard had
			// already written it back to 0 and the step never ran.
			gGfxCgSwitch = ::navi48_nvram_u32("navi48-gfxcg") == 1u ? 2u : 1u;
			// 890: ... and the IOSurface row-alignment switch (one boot per arming, like clock gating)
			gNavi48SurfAlignSwitch = ::navi48_nvram_u32("navi48-surfalign") == 1u ? 2u : 1u;
			// 891: ... and the GFX clock switch (one boot per arming): told to the SMU setup before the ladder runs
			gGfxMaxSwitch = ::navi48_nvram_u32("navi48-gfxmax") == 1u ? 2u : 1u;
			amdgpu::smu_boot_clamp_waive(gGfxMaxSwitch == 2u);
			// 906: ... and the GFX soft minimum (one boot per arming; only together with the waived maximum)
			amdgpu::smu_boot_gfx_min(gGfxMaxSwitch == 2u ? n48idlex::gfx_min_mhz(::navi48_nvram_u32("navi48-gfxmin")) : 0u);
			// REVIEW 958: ... and the FCLK soft minimum (NVRAM navi48-fclkmin in MHz; absent = no request, the firmware scales FCLK by activity)
			amdgpu::smu_boot_fclk_min(n48idlex::fclk_min_mhz(::navi48_nvram_u32("navi48-fclkmin")));
			// ... and the RX 9060 XT memory floor (NVRAM navi48-n44mem: bit 0 UCLK, bit 1 FCLK). The SMU setup sends it only on a
			// Navi 44 card. 0.1.96: absent / 0 = UCLK (the default: 3 Dec 2026 the tester's card acknowledged the 1258 MHz hard minimum and
			// the top-of-screen flicker was gone); 1..3 as before; 4 = no request (the firmware switches the memory clock by load again).
			{ const uint32_t nm = ::navi48_nvram_u32("navi48-n44mem"); amdgpu::smu_boot_n44_mem_floor(nm == 0u ? 1u : nm <= 3u ? nm : 0u); }
			// ... and the RX 9060 XT p-state trial for VCN power requests (NVRAM navi48-n44vcn: 1 = allow forced for the request,
			// 3 = and kept; 0.1.105: absent / 0 = automatic (forced and kept only while a lit display's blank is shorter than the UCLK
			// p-state watermark), 4 = off). amd/vcn_runtime_dcn.inc.
			n48dcn::vcnrtPstateTrial(::navi48_nvram_u32("navi48-n44vcn"));
			{   // ... and the RX 9060 XT display clock trial (NVRAM navi48-n44disp: 1 = ranges asked, 2 = and the 600 MHz floors).
				// Value 2 changes a clock under a lit display and nothing in this driver has seen that on this card: like navi48-vcn (916)
				// it DISARMS ITSELF here, before anything it selects runs, and is not run when it cannot be deleted.
				uint32_t nd = ::navi48_nvram_u32("navi48-n44disp");
				// Absent / 0 = value 3 (every boot) by default: the setting the tester's RX 9060 XT ran with since 0.1.101 (75 Hz kept
				// across restarts, no flicker, hardware video with the p-state guard). The SMU setup sends it on a Navi 44 card only; 4 = nothing.
				const bool dispDefault = nd == 0u;
				if (dispDefault) nd = 3u;
				// Value 3 = the same request on EVERY boot (no disarm). The request ran on a tester's RX 9060 XT with value 2 (3 Dec 2026, kernel
				// DAL hard minimum 600 MHz acknowledged for both clocks, 272727 -> 620689 kHz, 75 Hz selected and measured).
				const bool everyBoot = nd == 3u;
				if (everyBoot) { nd = 2u; if (!dispDefault) { setProperty("Navi48,N44DisplayClockDisarmed", "not asked (navi48-n44disp=3: every boot)"); N48LOG("display clock: NVRAM navi48-n44disp=3: the 600 MHz floors are asked on every boot"); } }
				if (nd > 2u) nd = 0u;
				if (nd == 2u && !everyBoot) {
					// Written back to 0 and judged by the read-back, as navi48-s3probe is since 0.1.13. 0.1.97 deleted it and wanted the
					// forced sync to succeed too: this early the sync answers false, so on the tester's card (3 Dec 2026) the trial was
					// taken for not disarmed and only the ranges were asked (DISPCLK / DPPCLK 147 .. 2000 MHz, answered).
					bool wr = false, syn = false;
					if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
						if (OSData *zero = OSData::withBytes("0", 1)) {
							wr = options->setProperty("navi48-n44disp", zero);
							syn = options->setProperty("IONVRAM-FORCESYNCNOW-PROPERTY", "navi48-n44disp");
							zero->release();
						}
						options->release();
					}
					const bool gone = wr && ::navi48_nvram_u32("navi48-n44disp") == 0u;
					N48LOG("display clock trial: NVRAM navi48-n44disp=2 read; disarm write %s, read back %s, force-sync %s: %s", wr ? "taken" : "REFUSED",
					       gone ? "0" : "STILL SET", syn ? "done" : "refused (this early; the guard's sync or a clean shutdown commits it)",
					       gone ? "the floors are asked in this boot only" : "NOT disarmed: only the ranges are asked");
					setProperty("Navi48,N44DisplayClockDisarmed", gone ? (syn ? "yes (synced)" : "yes (sync later)") : "no");
					if (!gone) nd = 1u;
				}
				amdgpu::smu_boot_n44_disp_trial(nd);
				{   // The floor asked (NVRAM navi48-n44dispmhz 600 .. 750, absent = 600): 165 Hz of a 2560x1440 monitor needs 666.667 MHz of display clock
					const uint32_t wantMhz = ::navi48_nvram_u32("navi48-n44dispmhz");
					if (wantMhz) { amdgpu::smu_boot_n44_disp_want(wantMhz); N48LOG("display clock: NVRAM navi48-n44dispmhz=%u: the floors asked on a Navi 44 card are %u MHz", wantMhz, amdgpu::smu_boot_n44_disp_want_mhz()); setProperty("Navi48,N44DisplayClockWanted", (unsigned long long)amdgpu::smu_boot_n44_disp_want_mhz(), 32); }
				}
			}
			// 908: ... and the media power-down (one boot per arming)
			amdgpu::smu_boot_mm_off(::navi48_nvram_u32("navi48-mmoff") == 1u);
			{   // REVIEW 959: the PCIe links' ASPM state as found, and NVRAM navi48-noaspm=1 (one boot per arming) switches it off
				char pl[320];
				n48_pcie_describe(pciDevice, pl, sizeof(pl));
				setProperty("Navi48,PcieLinkAtStart", pl);
				N48LOG("pcie: links at start: %s", pl);
				if (::navi48_nvram_u32("navi48-noaspm") == 1u) {
					const unsigned changed = n48_pcie_aspm_off(pciDevice);
					n48_pcie_describe(pciDevice, pl, sizeof(pl));
					setProperty("Navi48,PcieAspmPolicy", changed ? "switched off (navi48-noaspm)" : "switch on, nothing was enabled");
					setProperty("Navi48,PcieLinkAfterSwitch", pl);
					N48LOG("pcie: ASPM switched off on %u hop(s): %s", changed, pl);
				} else setProperty("Navi48,PcieAspmPolicy", "left as found (no request)");
			}
			{   // REVIEW 960: what the SMU is told for the time the VCN is powered (amd/vcn_hint_pure.h): NVRAM navi48-vcnhint = up to
				// four "0x" + hexadecimal words separated by commas (the registry key's form; 0.0.961: a list); absent / "0" / any other
				// shape = no hint (the behaviour up to 0.0.959). The root-only registry key Navi48VcnPowerHint replaces it for the boot.
				char hw[64];
				uint32_t words[n48vhint::kMaxHints] = {};
				const size_t hl = nb_nvram_text("navi48-vcnhint", hw, sizeof(hw));
				const int count = hl ? n48vhint::parse_list(hw, (unsigned)hl, words) : -1;
				if (count > 0) amdgpu::vcn50HintSet(words, (unsigned)count);
				char ht[960];
				amdgpu::vcn50HintDescribe(ht, sizeof(ht));
				setProperty("Navi48,VcnPowerHintAtStart", ht);
				N48LOG("vcn power hint at start: %s", ht);
			}
			// 912: ... and, for VCN stage 3 only, one PowerUpVcn of instance 0 in the same place of the SMU boot sequence
			amdgpu::smu_boot_vcn_on(vcnStage >= 3u && vcnStage <= 4u);   // 914: stage 4 = stage 3 + the IB test, same bracket
			// 913: ... and stage 3 itself (firmware LOAD, DPG start through PSP, ring test, DPG stop) runs INSIDE that sequence,
			// between its PowerUpVcn and its PowerDownVcn: the block is off again before any display work. No user client, no
			// round and no other PSP user exists at that point, which is what `established` stood for at the late call site.
			if (vcnStage >= 3u && vcnStage <= 4u) amdgpu::smu_boot_vcn_hook([](void *p) {
				auto *self = static_cast<Navi48Bringup *>(p);
				n48vcn::runStages(*self, self->vcnStage, self->onDieDisc, n48::kDiscTmrSize, &self->dev, &gBringup.psp, true, &gBringup);
			}, this);
			// 893: ... and the idle experiment bits (one boot per arming; amd/n48_idlex_pure.h), before the ladder reaches the scheduler
			amdgpu::idlex_set(n48idlex::bits_from_nvram(::navi48_nvram_u32("navi48-idlex")));
			// 903: ... and the user-queue off switch (one boot per arming): application sessions stay on the shared kernel ring
			if (::navi48_nvram_u32("navi48-nouserq") == 1u) amdgpu::mes_userq_force_off();
			setProperty("Navi48,UserQ", amdgpu::mes_userq_forced_off() ? "off for this boot (NVRAM navi48-nouserq=1): the boot-arg navi48-userq is ignored" :
			            amdgpu::tester_desktop() ? "tester desktop step: every application session on its own queue (mode 3) unless the boot-arg navi48-userq says otherwise" : "as the boot-arg navi48-userq says");
			{   // WindowServer first (amd/mes_v12_1.cpp mes_ws_prio). NVRAM navi48-wsprio: 1 = top priority for the kernel ring,
				// 3 = also preemptible application IBs; THIS boot only (deleted here before anything it selects runs). +16 = every boot.
				const uint32_t wp = ::navi48_nvram_u32("navi48-wsprio");
				uint32_t bits = wp & 3u;
				if (bits && !(wp & 16u)) {
					bool gone = false;
					if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
						const bool del = options->setProperty("IONVRAM-DELETE-PROPERTY", "navi48-wsprio");
						const bool syn = options->setProperty("IONVRAM-FORCESYNCNOW-PROPERTY", "navi48-wsprio");
						gone = del && syn && options->getProperty("navi48-wsprio") == nullptr;
						options->release();
					}
					N48LOG("wsprio: NVRAM navi48-wsprio=%u read and %s for the next boot", wp, gone ? "DELETED" : "NOT deleted (the experiment does not run)");
					if (!gone) bits = 0u;
				}
				amdgpu::mes_ws_prio_set(bits);
				setProperty("Navi48,WsPrio", bits == 0u ? "off" : bits == 1u ? ((wp & 16u) ? "on: WindowServer's ring at the top queue priority (every boot)" : "on for this boot: WindowServer's ring at the top queue priority")
				            : ((wp & 16u) ? "on: WindowServer's ring at the top queue priority + preemptible application IBs (every boot)" : "on for this boot: WindowServer's ring at the top queue priority + preemptible application IBs"));
			}
			{   // 945: the "wide" user-queue experiment. 1 = THIS boot only: the variable is deleted here, before anything it selects can run
				// (916's rule: a one-shot switch that cannot be disarmed is not run). 2 = every boot, until the variable is removed.
				const uint32_t uqw = ::navi48_nvram_u32("navi48-uqwide");
				bool wide = uqw == 2u;
				if (uqw == 1u) {
					if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
						const bool del = options->setProperty("IONVRAM-DELETE-PROPERTY", "navi48-uqwide");
						const bool syn = options->setProperty("IONVRAM-FORCESYNCNOW-PROPERTY", "navi48-uqwide");
						wide = del && syn && options->getProperty("navi48-uqwide") == nullptr;
						options->release();
					}
					N48LOG("userq: NVRAM navi48-uqwide=1 read and %s for the next boot", wide ? "DELETED" : "NOT deleted (the experiment does not run)");
				}
				if (wide) amdgpu::mes_userq_set_wide();
				setProperty("Navi48,UserQWide", wide ? (uqw == 2u ? "on (NVRAM navi48-uqwide=2)" : "on for this boot (NVRAM navi48-uqwide=1)") : "off");
			}
			{   // The busy boost (amd/n48_boost_pure.h). 1 = THIS boot only: the variable is deleted here before it can act, so a boot
				// that turns out bad is followed by one without it (945's rule). 2 = every boot until the variable is removed.
				const uint32_t bst = ::navi48_nvram_u32("navi48-boost");
				bool boost = n48boost::nvram_always(bst);
				if (n48boost::nvram_once(bst)) {
					if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
						const bool del = options->setProperty("IONVRAM-DELETE-PROPERTY", "navi48-boost");
						const bool syn = options->setProperty("IONVRAM-FORCESYNCNOW-PROPERTY", "navi48-boost");
						boost = del && syn && options->getProperty("navi48-boost") == nullptr;
						options->release();
					}
					N48LOG("boost: NVRAM navi48-boost=1 read and %s for the next boot", boost ? "DELETED" : "NOT deleted (the boost does not run)");
				}
				amdgpu::idle_boost_set(boost);
				{ const uint32_t wsp = ::navi48_nvram_u32("navi48-wspoke"); const bool wsOn = wsp != 2u; amdgpu::idle_boost_wspoke_set(wsOn);
				  setProperty("Navi48,BoostWsPoke", wsOn ? "on: a stuck core is poked while WindowServer's ring has work, boost or not (NVRAM navi48-wspoke=2 turns it off)" : "off (NVRAM navi48-wspoke=2)"); }
				setProperty("Navi48,BusyBoost", boost ? (bst == 2u ? "on (NVRAM navi48-boost=2): no idle poke while application queues keep the GPU busy (12 ms in 100 ms, held 250 ms)"
				                                                   : "on for this boot (NVRAM navi48-boost=1): no idle poke while application queues keep the GPU busy (12 ms in 100 ms, held 250 ms)") : "off");
			}
			{   // 895: the application allow-list of the last verified boot (NVRAM navi48-applist; the guard clears it now and writes it again
				// after this boot is verified), so a program that opens the driver during login is not refused
				static char listText[n48applist::kMaxText]; static uint64_t listKeys[n48applist::kMaxKeys];
				const size_t len = nb_nvram_text("navi48-applist", listText, sizeof(listText));
				const uint32_t nKeys = len ? n48applist::parse(listText, len, listKeys) : 0u;
				const uint32_t onList = nKeys ? amdgpu::n1c_app_allow_preload(listKeys, nKeys) : 0u;
				char al[96];
				snprintf(al, sizeof(al), "%u key(s) read from NVRAM (%u bytes), %u on the allow-list at the start of the boot", nKeys, (unsigned)len, onList);
				setProperty("Navi48,AppListEarly", al);
				setProperty("Navi48,AppListEarlyMax", static_cast<unsigned long long>(n48applist::kMaxKeys), 32);   // Nb/applist.py writes this many keys
			}
			setProperty("Navi48,SurfaceRowAlign", gNavi48SurfAlignSwitch == 2u ? "armed (published when the accelerator config is filled)" : "off");
			if (nb_nvram_on() && !PE_parse_boot_argn("-x", &safeX, sizeof(safeX))) setProperty("Navi48,NativeBoot", "pending");
		}
		surveyIPs();
		surveyPSP();
		surveySMU();
		if (!PE_parse_boot_argn("navi48-stage", &targetStage, sizeof(targetStage)))   // 974: an unproven card climbs to its tester step by itself
			targetStage = gUnprovenStageCap != ~0u ? gUnprovenStageCap : 0;
		if (targetStage > gUnprovenStageCap) {   // UNI: an unproven card never climbs past the step its tester allowed
			N48LOG("stages: navi48-stage=%u capped to %u (navi48-n44) on %s", targetStage, gUnprovenStageCap, amdgpu::card().chip);
			targetStage = gUnprovenStageCap;
		}
		if (targetStage) N48LOG("stages: navi48-stage=%u (mac-amdgpu BringupStage numbering; 5 = PSP SOS)", targetStage);
		// Arm the host side before the ladder so stage 2 (IHInit) can bring the
		// ring up with ENABLE_INTR=1. The GPU cannot assert until then.
		// On by default as of 0.0.35: proven on hardware — the MSI
		// source arms, the IH ring runs with ENABLE_INTR=1, and the handler
		// drains and classifies (6 interrupts / 7 entries / 4 EOP / 3 faults on
		// a stage-17 run) with no storm. navi48-interrupts=0 falls back to the
		// polled path, which is unchanged.
		uint32_t wantIrq = 1;
		PE_parse_boot_argn("navi48-interrupts", &wantIrq, sizeof(wantIrq));
		if (wantIrq != 0) gBringup.wantInterrupts = armInterrupts();
		stagePSP();        // no-op unless navi48-psp=1 or navi48-stage>=5
		publishInterruptCounters();
	}
	captureBootClocks(); // sole callsite, still in the private start window
	capturePostEngineTelemetry(); // opt-in, bounded, after all engines/clock queries and before public clients
	// The read-only raster device the AGDC LINKCFG reply reads through
	// (n48dcn::liveRaster), built here - after stagePSP built the device context, before the Phase 4 block below can install
	// any hook that calls it. No register is read or written by attach; it arms nothing (bind() still does that, on verbs 74-77).
	n48dcn::attach(this);
	// ---- Phase 4 route experiment (navi48-accel-experiment=1) ----
	// Apple's accelerator personalities all carry IOPropertyMatch
	// { LoadAccelerator }, so the accelerator only attaches once something
	// declares the card ready — normally Apple's own framebuffer/wrangler,
	// which cannot drive DCN 4.0.1. Publishing the property ourselves is the
	// entire entry condition, and our Info.plist carries a second personality
	// offering AMDRadeonX6000_AMDNavi21GraphicsAccelerator our device ID.
	//
	// What this is for: measuring how far Apple's generation-agnostic
	// accelerator code (92 of its 131 classes) gets on GFX12 hardware before it
	// touches something GFX10-specific. See notes/PHASE4-ROUTES.md. It is
	// expected to fail — the question is WHERE.
	//
	// Off by default: Apple's driver will program this card believing it is a
	// Navi 21, and the display is on the same card.
	{
		uint32_t accelExp = 0;
		accelExperimentArmed = PE_parse_boot_argn("navi48-accel-experiment", &accelExp,
		                                          sizeof(accelExp)) && accelExp != 0;
		if (accelExperimentArmed) {
			// ARMED, NOT FIRED. Everything this experiment does now happens on
			// demand through the user client (`navi48test accel fire`).
			//
			// Firing at boot was the original design and it is unsafe unattended:
			// Apple's accelerator drives real hardware through our TTL, and if that
			// panics, a boot-time trigger panics again on every subsequent boot.
			// Recovery needs someone at the OpenCore picker. Fired from userspace
			// instead, the worst case is one reboot back to a clean machine.
			N48LOG("accel-experiment: ARMED (not fired). Run `navi48test accel fire` "
			       "to install the TTL hook and let Apple's accelerator match.");
			setProperty("Navi48,AccelExperiment", "armed — fire with navi48test accel fire");
		}
		// MILESTONE 3 step 1: the IH -> Apple completion bridge can be
		// armed at boot instead of by a verb, which is what makes it part of a
		// self-driving driver rather than an instrument. Arming is only a flag —
		// the bridge resolves Apple's scheduler at fire time and refuses on its
		// own guards until the accelerator exists — so this is safe at start().
		// Default OFF: a boot without the arg behaves exactly as 0.0.234.
		// MILESTONE 3 step 2: announce the exposure gate at start(), so a
		// boot log says what `fire` will decide before anything fires. The decision
		// itself is made in the fire path, where the self-test result is final.
		{
			uint32_t gate = 1;
			PE_parse_boot_argn("navi48-accel-gate", &gate, sizeof(gate));
			static const char *gateWhy[] = {
				"closed: LoadAccelerator will NEVER be published",
				"self-test: LoadAccelerator only after the stage-17 compute dispatch passes",
				"forced open: LoadAccelerator published without requiring the self-test",
			};
			N48LOG("accel-gate: navi48-accel-gate=%u — %s", gate,
			       gate <= 2 ? gateWhy[gate] : "unknown mode, treated as self-test");
			setProperty("Navi48,AccelGateMode", static_cast<uint64_t>(gate), 32);
		}
		// MILESTONE 3 step 3: the boot chain. A bitmask, default 0 = OFF,
		// so a boot that does not ask for it behaves exactly as 0.0.236 did and
		// every verb keeps working for diagnosis.
		{
			uint32_t chain = 0;
			PE_parse_boot_argn("navi48-boot-chain", &chain, sizeof(chain));
			n48::hw_hook_boot_chain_configure(chain);
			if (chain) {
				const uint64_t upUs = n48::hw_hook_uptime_us();
				N48LOG("boot-chain: [up %llu.%06llu s] navi48-boot-chain=%#x — %s%s%s%s%s. The accelerator-start "
				       "sequence will run in-kext with no ssh verb.", (unsigned long long)(upUs / 1000000ull),
				       (unsigned long long)(upUs % 1000000ull), chain,
				       (chain & 1) ? "phase A (accelerator-start chain)" : "phase A OFF",
				       (chain & 2) ? " + phase B (submission takeover)" : "",
				       (chain & 8) ? " + ringmap at arming (0.0.269)" : "",
				       (chain & 4) ? " + THE DRAIN (0.0.269: every SDMA submission translated before its doorbell)" : "",
				       (chain & 0x20) ? " + THE CONTEXT LATCH (no client VM context until every protection is live)" : "");
				setProperty("Navi48,BootChainMode", static_cast<uint64_t>(chain), 32);
			}
		}
		// MILESTONE 3 step 2: the shader cache. Arming is only a flag — the
		// blob is opened and validated on the first arm, and the substitution itself
		// cannot run until a residency copy happens — so this is safe at start().
		// Default OFF: a boot without the arg behaves exactly as 0.0.238.
		uint32_t shaderCache = 0;
		if (PE_parse_boot_argn("navi48-shader-cache", &shaderCache, sizeof(shaderCache)) && shaderCache) {
			navi48_shadercache_control(1, nullptr, 0);
			N48LOG("accel-experiment: navi48-shader-cache=1 — the hash-keyed shader cache is ARMED "
			       "from start(); every residency copy will be scanned and substituted.");
			setProperty("Navi48,ShaderCache", "armed-at-boot");
		}
		uint32_t eopBridge = 0;
		if (PE_parse_boot_argn("navi48-eop-bridge", &eopBridge, sizeof(eopBridge)) && eopBridge) {
			n48::hw_hook_eop_bridge_control(1, nullptr, 0);
			N48LOG("accel-experiment: navi48-eop-bridge=1 — the completion bridge is ARMED "
			       "from start(); end-of-pipe interrupts will drive Apple's own retire.");
			setProperty("Navi48,EopBridge", "armed-at-boot");
		}
	}

	N48LOG("start: done (VRAM %u MiB, %u IPs)", vramMB, ipDiscovery.isValid() ? ipDiscovery.ipCount() : 0);
	if (!getProperty("PSP,Stage")) setProperty("Navi48,Stage", "survey-readonly");
	if (!startup.publish()) return false;
	nativeBoot();   // 844 (N1): while this start() has not returned the PCI device stays busy and WindowServer configures no display
	uint32_t liveMetrics=0;
	setProperty("Navi48,LiveTelemetryVersion",static_cast<uint64_t>(NAVI48_LIVE_TELEMETRY_VERSION),32);
	setProperty("Navi48,LiveTelemetryArmed",PE_parse_boot_argn("navi48-live-metrics",&liveMetrics,sizeof(liveMetrics)) &&
	    liveMetrics==1 && clockCaptureGate.pinnedReadCurrent(&dev));
	// 909: AFTER the entire ladder and nativeBoot(), including adoption/arm
	// and boot-rate setup; BEFORE publishing this service. No earlier work moves.
	{   // 915: the same reading at the end of start: a different hash = the forwarded bytes changed while this driver started
		static char arv[400];
		n48::hw_hook_arv_probe(arv, sizeof arv);
		N48LOG("arv at end of start: %s", arv);
		setProperty("Navi48,ArvAtEnd", arv);
	}
	N48LOG("arv watch: %s", n48::hw_hook_arv_summary());      // 918
	setProperty("Navi48,ArvWatch", n48::hw_hook_arv_summary());
	if (vcnStage >= 3u && vcnStage <= 4u) {   // 913: ran inside the SMU boot sequence (or did not: say so); here only the power evidence
		char s[160];
		snprintf(s, sizeof s, "PowerUpVcn acked %u (response %#x), PowerDownVcn acked %u", amdgpu::smu_boot_vcn_on_acked(),
		         amdgpu::smu_boot_vcn_on_response(), amdgpu::smu_boot_vcn_off_acked());
		setProperty("Navi48,VCNBootPower", s);
		if (!getProperty("Navi48,VCNStatus")) setProperty("Navi48,VCNStatus", "VCN_STAGE=3 STOP reason=the-boot-sequence-hook-did-not-run (stage 3 / 4)");
	} else if (vcnStage) {
		auto *nativeState=OSDynamicCast(OSString,getProperty("Navi48,NativeBoot"));
		const bool established=nativeState && nativeState->isEqualTo("active") &&
		    gBringup.dev==&dev && gBringup.reached==amdgpu::BringupStage::ComputeDispatch;
		n48vcn::runStages(*this,vcnStage,onDieDisc,n48::kDiscTmrSize,&dev,&gBringup.psp,established,&gBringup);
	}
	armFinalReset();      // After the ladder, so the stage it reached is known
	armUsbQuiesce();      // Before registerService (the platform halt action is installed by it)
	registerService();
	return true;
}


// roadmap-4k160 844 (N1, "native boot"): the activation that the userland service com.navi48.desktop-startup performs ~25 s after
// boot (and that needs a WindowServer restart, so the user has to wait at the login window) is done HERE, at the end of start().
// Measured on 0.0.843: WindowServer starts 7 s after boot but configures NO display until this start() returns (the PCI device is
// busy), which happens ~20 s after boot; macOS configures the DisplayPort display 0.3 s later. So everything published before the
// return is in place when WindowServer looks for the first time: no restart, the login window comes up on the GPU.
// The sequence is exactly the service's (recorded from its log, n1/startup-boot-150129.txt), through the same verb dispatcher:
//   the second display from scratch (firmware commands 8 / 10 / 12, disp2 timing / connect / plane / show / crc / fbhold on instance 2,
//   fbpublish 2) -> the Metal nub -> adopt -> AGDC -> framebuffer name -> arm -> the "not headless" marker the Metal bundle reads.
// Switch: NVRAM navi48-nativeboot=1 (set with `nvram`; absent = this function does nothing and the service works as before). Never
// in a safe boot. Every wait is bounded. A failed step stops the sequence and leaves what was already published (there is no
// withdraw); the property Navi48,NativeBoot tells the service which case it is ("active" = verify only; "failed:<step>" = nothing
// more can be done on this boot).
namespace {
// 845: read ONCE and kept (the one-trial guard removes the NVRAM variable while this start() is still running: 844's second read
// found it gone and skipped the activation).
bool nb_nvram_read(const char *name);
uint32_t nb_nvram_u32(const char *name);
bool nb_switch_on(const char *name);
bool nb_nvram_on() {
	static uint32_t latched = 0;      // 0 = not read yet, 1 = off, 2 = on (start() is single-threaded for these two callers)
	if (latched == 0) {
		const uint32_t lateMode = __atomic_load_n(&gS3LateStart, __ATOMIC_ACQUIRE);   // 1 = the late start after S3 never takes the desktop; 0.1.19: 2 = it tries to
		// Boot-arg navi48-n44=18 = the RX 9060 XT desktop step from the boot-args alone (a board whose NVRAM loses what macOS
		// writes: XFX tester 2 Dec). The boot guard cannot switch a boot-arg off: the way back is removing it from config.plist.
		uint32_t n44 = 0;
		const bool n44Desk = PE_parse_boot_argn("navi48-n44", &n44, sizeof(n44)) && n44 == 18u;
		// (from the k27 test build, liberator-kit step 20) on macOS 27 the NVRAM variable reads as absent (29 Nov: "switch 0"), so there
		// the boot-arg navi48-nativeboot=1 also switches the desktop on. macOS 26 keeps NVRAM only (the boot guard's way back).
		uint32_t nbArg = 0;
		const bool os27Arg = n48kc::is_macos27(version_major) && PE_parse_boot_argn("navi48-nativeboot", &nbArg, sizeof(nbArg)) && nbArg == 1u;
		latched = (lateMode != 1u && (n44Desk || os27Arg || nb_nvram_read("navi48-nativeboot"))) ? 2u : 1u;
		if (n44Desk && lateMode != 1u) N48LOG("native-boot: boot-arg navi48-n44=18: the desktop step is on from the boot-args (NVRAM navi48-nativeboot not needed)");
		if (os27Arg && lateMode != 1u) N48LOG("native-boot: macOS 27 (Darwin %d): boot-arg navi48-nativeboot=1 switches the desktop on", version_major);
		if (lateMode == 1u) N48LOG("s3-late: this start is the late start after a wake from S3: the native desktop is off whatever NVRAM says");
		if (lateMode >= 2u) N48LOG("s3-late: this start is the late start after a wake from S3 WITH the native desktop activation (navi48-s3probe=%u, cold light level %u): NVRAM navi48-nativeboot reads %u; no firmware lit a display",
		                           lateMode == 3u ? 5u : 4u, gS3LightLevel, latched == 2u ? 1u : 0u);
	}
	return latched == 2u;
}
// 851 (N3): NVRAM navi48-bootrates=1: after a native boot the driver starts the first rate transition itself (n48dcn::dpWantBootArm).
// Latched at the same early point as the native-boot switch, for the same reason: the guard writes both back to 0 as soon as the
// driver shows a state, and writes each to 1 again only after a boot in which it worked.
bool nb_rates_on() {
	static uint32_t latched = 0;
	if (latched == 0) latched = nb_nvram_read("navi48-bootrates") ? 2u : 1u;
	return latched == 2u;
}
// 858 (C3 M-B2): NVRAM navi48-dp2boot=1: with no HDMI display and a DisplayPort sink on connector 2, the native boot builds the second
// DisplayPort link, its plane and its macOS display (instance 1 = display index 2). One-shot like the others (the guard writes it to 0).
bool nb_dp2_on() {
	static uint32_t latched = 0;
	if (latched == 0) latched = nb_nvram_read("navi48-dp2boot") ? 2u : 1u;
	return latched == 2u;
}
// 873: a small decimal number from NVRAM (at most four digits since 907: navi48-gfxmin is in MHz; anything else = 0)
// macOS 27 (Liberator's NVRAM service) has no /options entries for our variables while this driver starts (29 Nov and 4 Dec boots:
// navi48-nativeboot, -dp2boot, -bootrates, -vcnhint all absent in the kernel, present for `nvram` in user space later). There a numeric switch
// that /options does not hold is taken from the boot-args line under the same name (navi48-dp2boot=1, ...). macOS 26 reads NVRAM only.
static bool nb_os27_arg(const char *name, uint32_t &v) {
	if (!n48kc::is_macos27(version_major)) return false;
	uint32_t a = 0;
	if (!PE_parse_boot_argn(name, &a, sizeof(a))) return false;
	v = a; return true;
}
uint32_t nb_nvram_u32(const char *name) {
	uint32_t v = 0; bool ok = false;
	if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
		if (OSObject *value = options->copyProperty(name)) {
			const char *text = nullptr; unsigned length = 0;
			if (OSData *data = OSDynamicCast(OSData, value)) { text = static_cast<const char *>(data->getBytesNoCopy()); length = data->getLength(); }
			else if (OSString *s = OSDynamicCast(OSString, value)) { text = s->getCStringNoCopy(); length = s->getLength(); }
			while (text && length > 0 && text[length - 1] == 0) --length;
			ok = text && length >= 1 && length <= 4;
			for (unsigned i = 0; ok && i < length; ++i) { if (text[i] < '0' || text[i] > '9') ok = false; else v = v * 10u + (uint32_t)(text[i] - '0'); }
			value->release();
		}
		options->release();
	}
	if (!ok) { uint32_t a = 0; if (nb_os27_arg(name, a) && a <= 9999u) return a; }
	return ok ? v : 0u;
}
// 10 Dec 2026: a layout switch that is ON when nobody set it (n48e2r::switch_on): the driver reads the monitors and decides by itself.
// Set in NVRAM (or, when NVRAM does not hold it, on the boot-args line) it says what it says: 1 = on, 0 = off.
bool nb_switch_on(const char *name) {
	bool present = false;
	if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
		if (OSObject *value = options->copyProperty(name)) { present = true; value->release(); }
		options->release();
	}
	uint32_t v = present ? nb_nvram_u32(name) : 0u;
	if (!present && (nb_os27_arg(name, v) || PE_parse_boot_argn(name, &v, sizeof(v)))) present = true;
	const bool on = n48e2r::switch_on(present, v);
	if (present) N48LOG("native-boot: switch %s is set to %u: %s", name, v, on ? "on" : "OFF");
	return on;
}
// 895: a short text from NVRAM (returns its length, 0 = absent / too long); same two value types as nb_nvram_read
size_t nb_nvram_text(const char *name, char *out, size_t cap) {
	size_t got = 0;
	if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
		if (OSObject *value = options->copyProperty(name)) {
			const char *text = nullptr; unsigned length = 0;
			if (OSData *data = OSDynamicCast(OSData, value)) { text = static_cast<const char *>(data->getBytesNoCopy()); length = data->getLength(); }
			else if (OSString *s = OSDynamicCast(OSString, value)) { text = s->getCStringNoCopy(); length = s->getLength(); }
			if (text && length >= 1 && length <= cap) { memcpy(out, text, length); got = length; }
			value->release();
		}
		options->release();
	}
	return got;
}
bool nb_nvram_read(const char *name) {
	bool on = false;
	bool found = false;
	if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
		if (OSObject *value = options->copyProperty(name)) {
			const char *text = nullptr; unsigned length = 0;
			if (OSData *data = OSDynamicCast(OSData, value)) { text = static_cast<const char *>(data->getBytesNoCopy()); length = data->getLength(); }
			else if (OSString *s = OSDynamicCast(OSString, value)) { text = s->getCStringNoCopy(); length = s->getLength(); }
			on = text && length >= 1 && text[0] == '1' && (length == 1 || text[1] == 0);
			found = true;
			value->release();
		}
		options->release();
	}
	if (!found) { uint32_t a = 0; if (nb_os27_arg(name, a)) on = a == 1u; }
	return on;
}
// The framebuffer driver of the DisplayPort display, a sibling under the same PCI device, with the EDID property `key` published
// (850: the DisplayPort monitor's own EDID is the requirement; the HDMI display's "EDID,DDC3" only says that a second display exists).
bool nb_framebuffer_ready(IOService *pci, const char *key) {
	bool ready = false;
	if (OSIterator *it = pci->getChildIterator(gIOServicePlane)) {
		while (OSObject *o = it->getNextObject())
			if (IOService *s = OSDynamicCast(IOService, o))
				if (s->metaCast("RDNA4FB") && s->getProperty(key)) ready = true;
		it->release();
	}
	return ready;
}
// (ports step 1) a string property of the framebuffer driver (RDNA4FB) on the PCI device; false when absent / not a string
static bool nb_framebuffer_string(IOService *pci, const char *key, char *out, size_t cap) {
	bool found = false;
	if (out && cap) out[0] = 0;
	if (!pci || !out || cap < 2) return false;
	if (OSIterator *it = pci->getChildIterator(gIOServicePlane)) {
		while (OSObject *o = it->getNextObject())
			if (IOService *s = OSDynamicCast(IOService, o))
				if (!found && s->metaCast("RDNA4FB"))
					if (OSString *str = OSDynamicCast(OSString, s->getProperty(key))) { strlcpy(out, str->getCStringNoCopy(), cap); found = true; }
		it->release();
	}
	return found;
}
// 981: the class names of the drivers on the PCI device, for the deferral's log lines (buf holds 240 bytes)
void nb_children(IOService *pci, char *buf) {
	const size_t cap = 240;
	buf[0] = 0;
	if (!pci) { snprintf(buf, cap, "no PCI device"); return; }
	size_t at = 0;
	if (OSIterator *it = pci->getChildIterator(gIOServicePlane)) {
		while (OSObject *o = it->getNextObject()) {
			IOService *s = OSDynamicCast(IOService, o);
			if (!s) continue;
			const OSMetaClass *mc = s->getMetaClass();
			const char *name = mc ? mc->getClassName() : "?";
			if (at < cap - 1) { const int n = snprintf(buf + at, cap - at, "%s%s", at ? ", " : "", name); if (n > 0) at += static_cast<size_t>(n); }
			if (at >= cap) break;
		}
		it->release();
	}
	if (!buf[0]) snprintf(buf, cap, "none");
}
// 878: the bytes of that EDID property (at most `cap`); 0 = none
uint32_t nb_framebuffer_edid(IOService *pci, const char *key, uint8_t *buf, uint32_t cap) {
	uint32_t n = 0;
	if (OSIterator *it = pci->getChildIterator(gIOServicePlane)) {
		while (OSObject *o = it->getNextObject())
			if (IOService *s = OSDynamicCast(IOService, o))
				if (s->metaCast("RDNA4FB"))
					if (OSObject *p = s->copyProperty(key)) {
						if (OSData *d = OSDynamicCast(OSData, p)) { n = d->getLength() < cap ? d->getLength() : cap; if (n) memcpy(buf, d->getBytesNoCopy(), n); }
						p->release();
					}
		it->release();
	}
	return n;
}
bool nb_marker_create() {
	vfs_context_t ctx = vfs_context_create(nullptr);
	if (!ctx) return false;
	vnode_t vp = NULLVP;
	// 848: vnode_open takes the KERNEL's open flags (FREAD = 1, FWRITE = 2), not open(2)'s access mode. 847 passed O_WRONLY (= 1 = FREAD),
	// so the file was opened for reading, and the FWRITE close took the vnode's write count below zero: panic "vnode_rele_ext: writecount -ve"
	// (16:37 boot, after every activation step before the marker had passed). Open and close with the same flag.
	const int rc = vnode_open("/private/tmp/n48m-headless-no", FWRITE | O_CREAT | O_EXCL | O_NOFOLLOW, 0644, 0, &vp, ctx);
	if (rc == 0 && vp != NULLVP) (void)vnode_close(vp, FWRITE, ctx);
	vfs_context_rele(ctx);
	if (rc != 0) N48LOG("native-boot: marker file: vnode_open = %d", rc);
	return rc == 0;
}
}   // namespace

// 858: instance 1's GPU-composited scanout latch (amd/native_disp.cpp n48m6flip1_latched_on) is ON for a boot with the switch (the boot-arg is not set).
bool navi48_dp2boot_on(void) { return nb_dp2_on(); }

// 981 (rc4k): RDNA4FB has matched on OUR PCI device: the deferred activation runs once, on the notification's thread.
bool Navi48Bringup::nativeBootFbPublished(void *target, void *, IOService *newService, IONotifier *) {
	Navi48Bringup *self = static_cast<Navi48Bringup *>(target);
	if (!self || !newService) return true;
	if (newService->getProvider() != self->getProvider()) return true;
	if (!OSCompareAndSwap(1, 2, &self->nbFbDefer)) return true;
	N48LOG("native-boot: RDNA4FB has matched (uptime %llu ms): the deferred activation runs now", (unsigned long long)(n48::hw_hook_uptime_us() / 1000ull));
	self->nativeBoot();
	return true;
}
// 981 (rc4k): 300 s without RDNA4FB: nothing was changed, the firmware picture stays (no acceleration on this boot).
void Navi48Bringup::nativeBootFbTimeoutFire(void *p0, void *) {
	Navi48Bringup *self = static_cast<Navi48Bringup *>(p0);
	if (!self || !OSCompareAndSwap(1, 3, &self->nbFbDefer)) return;
	char kids[240];
	nb_children(self->getProvider(), kids);
	self->setProperty("Navi48,NativeBootNote", "skipped:framebuffer-timeout");
	self->setProperty("Navi48,NativeBoot", "off");
	N48LOG("native-boot: RDNA4FB did not match within 300 s (drivers on the PCI device: %s): skipped, nothing was changed", kids);
}

void Navi48Bringup::nativeBoot() {
	uint32_t safe = 0;
	const bool safeBoot = PE_parse_boot_argn("-x", &safe, sizeof(safe));
	if (safeBoot) { setProperty("Navi48,NativeBoot", "off"); return; }
	const bool switchOn = nb_nvram_on();
	const uint64_t t0 = n48::hw_hook_uptime_us();
	auto ms = [&]() { return (unsigned long long)((n48::hw_hook_uptime_us() - t0) / 1000ull); };
	char why[96], bootNote[160];
	bool mutated = false;      // 845: set right before the first verb that changes anything
	bool foreign = false;      // 879: the native boot of a display that is not the qualified one (set by the role check below)
	auto fail = [&](const char *step, unsigned a, unsigned long long v0, unsigned long long v1) {
		snprintf(bootNote, sizeof(bootNote), "%s:%s a=%u v0=%#llx v1=%#llx ms=%llu", mutated ? "failed" : "skipped", step, a, v0, v1, ms());
		setProperty("Navi48,NativeBootNote", bootNote);
		// 879: with a foreign display a stop is never "off" (the old userland activation knows nothing of it) and never a step the service resumes
		if (foreign) { snprintf(why, sizeof(why), "%s%s", n48role::kForeignStop, step); setProperty("Navi48,NativeBoot", why); }
		else if (mutated) { snprintf(why, sizeof(why), "failed:%s", step); setProperty("Navi48,NativeBoot", why); }
		else setProperty("Navi48,NativeBoot", "off");      // nothing was changed: the userland service activates the old way
		N48LOG("native-boot: %s at %s (%u: %#llx %#llx) after %llu ms%s", mutated ? "STOPPED" : "skipped", step, a, v0, v1, ms(), mutated ? "; nothing is withdrawn" : "; nothing was changed, the service takes over");
	};
	if (switchOn) {
		setProperty("Navi48,NativeBoot", "running");
		N48LOG("native-boot: NVRAM navi48-nativeboot=1: the activation runs inside start()");
		if (amdgpu::tester_desktop() && static_cast<uint32_t>(gBringup.reached) != 17u) { fail("ladder", static_cast<uint32_t>(gBringup.reached), 0, 0); return; }   // 981
		if (targetStage < 17) { fail("preconditions", targetStage, 0, 0); return; }   // 845: no accel-experiment requirement (a legacy boot-arg; the native setup does not use it)
	}

	// 878 (amd/n48_role_pure.h): WHICH display did the firmware light? Reads only, before anything is asked for or changed, and whatever
	// the switch says: a display that is not the one the main display's engines are qualified on gets none of them, and two DisplayPort
	// displays are never handed to the old userland activation.
	IOService *pci = getProvider();
	uint32_t hpdY = 0xffffffffu;
	{
		IpDiscovery::IpEntry dmu {};
		if (ipDiscovery.findIp(IpDiscovery::HwDmu, 0, dmu) && dmu.numBases >= 3) hpdY = regRead32((dmu.bases[2] + n48port::kHpdY) * 4u);
	}
	// The AUX line of the main display from the card's own route table (RDNA4FB "AtomBIOS,ConnectorRoutes", published before it
	// reads any EDID). On the reference board the DisplayPort connector on transmitter i uses AUX line i; an XFX RX 9070 XT (1 Dec 2026)
	// has line 0 on transmitter C and line 2 on transmitter A: RDNA4FB read the monitor's EDID over AUX0 ("EDID,AUX0") while this driver
	// waited for "EDID,AUX2" and would have addressed AUX2 for every transfer. Resolved ONCE, before the EDID is looked for and before
	// any engine of the native boot runs; a regular table changes nothing.
	bool auxResolved = false;
	auto resolveAux = [&]() {
		if (auxResolved || !pci) return;
		char routes[256];
		if (!nb_framebuffer_string(pci, "AtomBIOS,ConnectorRoutes", routes, sizeof(routes))) return;
		auxResolved = true;
		const n48ports::Table t = n48ports::parse(routes);
		if (!t.ok) return;
		uint32_t ddc[n48port::kDpConnectors] = { 0u, 1u, 2u }; bool seen[n48port::kDpConnectors] = { false, false, false }, odd = false;
		for (unsigned i = 0; i < t.count; ++i) {
			const auto &q = t.port[i];
			if (q.kind != n48ports::Kind::DP || q.link < 0 || q.link >= (int)n48port::kDpConnectors) continue;
			if (q.ddc >= n48port::kDpConnectors) { odd = true; continue; }      // a line the exchange does not know: leave everything as it is
			ddc[q.link] = q.ddc; seen[q.link] = true;
			if (q.ddc != (uint32_t)q.link) amdgpu::gPortsIrregular = 1u;
		}
		if (!amdgpu::gPortsIrregular) return;
		const uint32_t real = amdgpu::gPortSwap.on ? amdgpu::gPortSwap.port : n48port::kHome, aux = ddc[real];
		if (odd || !seen[real] || gPortExchangeForcedOff) {
			N48LOG("port: irregular route table (\"%s\") but the AUX line of transmitter %u is not taken from it (%s): nothing changed", routes, real,
			       gPortExchangeForcedOff ? "the exchange is switched off for this boot" : odd ? "a DisplayPort route names a line above 2" : "no DisplayPort route on that transmitter");
			return;
		}
		if (!amdgpu::gPortSwap.on) {      // the monitor sits on the home transmitter: only the AUX / DDC blocks are exchanged
			IpDiscovery::IpEntry e {};
			if (aux == n48port::kHome || !ipDiscovery.findIp(IpDiscovery::HwDmu, 0, e) || e.numBases < 3) { amdgpu::gPortSwap.edidPort = aux; return; }
			amdgpu::gPortSwap.port = n48port::kHome; amdgpu::gPortSwap.seg1 = e.bases[1]; amdgpu::gPortSwap.seg2 = e.bases[2];
			amdgpu::gPortSwap.lo = e.bases[1] + n48port::kWindowLo1; amdgpu::gPortSwap.hi = e.bases[2] + n48port::kWindowHi2;
		}
		amdgpu::gPortSwap.aux = aux; amdgpu::gPortSwap.edidPort = aux;
		__atomic_store_n(&amdgpu::gPortSwap.on, 1u, __ATOMIC_RELEASE);
		setProperty("Navi48,DpAuxLine", static_cast<uint64_t>(aux), 32);
		N48LOG("port: this board's AUX lines differ from its transmitters (lines %u/%u/%u for PHY A/B/C): the monitor on transmitter %u uses AUX line %u; "
		       "AUX / DDC registers exchanged 1<->%u, EDID looked for under %s; second DisplayPort display and main-display move are refused on this board",
		       ddc[0], ddc[1], ddc[2], real, aux, aux, amdgpu::dp_edid_key());
	};
	// (amd/n48_mainhdmi_pure.h) the transmitter the firmware lit is an HDMI connector (a card whose HDMI connectors sit on PHY A..C,
	// booted with no DisplayPort monitor): the main display's EDID is the one RDNA4FB read over that connector's DDC line ("EDID,DDC<line>"),
	// not "EDID,AUX<n>". From the card's own route table and the boot state, ONCE, before the EDID is looked for; reads only. The display is
	// then a FOREIGN one (its firmware mode stays; no rate engine, no rate list). NVRAM navi48-nohdmimain=1 = as before 0.1.115.
	bool hdmiMainResolved = false;
	auto resolveMainHdmi = [&]() {
		if (hdmiMainResolved || amdgpu::main_hdmi() || !pci) return;
		char routes[256];
		if (!nb_framebuffer_string(pci, "AtomBIOS,ConnectorRoutes", routes, sizeof(routes))) return;
		hdmiMainResolved = true;
		const uint32_t real = amdgpu::gPortSwap.on ? amdgpu::gPortSwap.port : n48port::kHome;
		const n48ports::Table table = n48ports::parse(routes);
		uint32_t line = n48mainhdmi::ddc_line(table, real, gBootBeLit, hpdY), phy = real;
		// The HDMI connector on PHY D (the reference RX 9070 XT) with no other monitor plugged; before 0.1.130 that boot found no
		// main display at all (no EDID under "EDID,AUX1"), the native boot stopped and macOS drew the login window without the GPU.
		// NVRAM navi48-nohdmid=1 = as before 0.1.130 (navi48-nohdmimain=1 below turns off both rules).
		if (line == n48mainhdmi::kNone && nb_nvram_u32("navi48-nohdmid") != 1u) {
			line = n48mainhdmi::ddc_line_fourth(table, gBootBeLit, hpdY);
			if (line != n48mainhdmi::kNone) phy = n48mainhdmi::kFourth;
		}
		if (line == n48mainhdmi::kNone) return;
		if (nb_nvram_u32("navi48-nohdmimain") == 1u) {
			setProperty("Navi48,MainHdmi", "off (NVRAM navi48-nohdmimain=1)");
			N48LOG("native-boot: the transmitter the firmware lit (PHY %c) is an HDMI connector, DDC line %u, but NVRAM navi48-nohdmimain=1: as before 0.1.115", n48ports::link_letter((int)phy), line);
			return;
		}
		amdgpu::gMainHdmiDdc = line;
		char mh[96];
		snprintf(mh, sizeof(mh), "HDMI on PHY %c, EDID over DDC line %u (%s); firmware mode, no rate list", n48ports::link_letter((int)phy), line, amdgpu::dp_edid_key());
		setProperty("Navi48,MainHdmi", mh);
		N48LOG("native-boot: the main display is an HDMI monitor: the firmware lit PHY %c (back ends lit %#x, hot-plug pins %#x), its EDID is looked for under %s; "
		       "a foreign display in its firmware mode, no rate engine and no rate list (NVRAM navi48-nohdmimain=1 = off)", n48ports::link_letter((int)phy), gBootBeLit, hpdY, amdgpu::dp_edid_key());
	};
	// 981 (rc4k): tester step 4 only. RDNA4FB not there yet (or boot-arg navi48-test-defer=1) = nothing is asked for and nothing is
	// changed now; this function runs again from RDNA4FB's matched notification, or gives up after 300 s.
	// (from the k27 test build) also on macOS 27 for every card: there RDNA4FB attaches only after this start() has returned
	// (29 Nov: "no RDNA4FB with EDID,AUX1 after 8032 ms"), so the activation has to wait for it.
	if (switchOn && (amdgpu::tester_desktop() || n48kc::is_macos27(version_major)) && pci && nbFbDefer == 0) {
		bool ready = false;
		for (unsigned i = 0; i < 10 && !ready; ++i) { resolveAux(); resolveMainHdmi(); if (!(ready = nb_framebuffer_ready(pci, amdgpu::dp_edid_key()))) IOSleep(100); }
		uint32_t testDefer = 0;
		if (!ready || (PE_parse_boot_argn("navi48-test-defer", &testDefer, sizeof(testDefer)) && testDefer == 1u)) {
			char kids[240];
			nb_children(pci, kids);
			nbFbDefer = 1;
			setProperty("Navi48,NativeBoot", "pending");
			N48LOG("native-boot: RDNA4FB has not published %s (uptime %llu ms; drivers on the PCI device: %s): the activation is DEFERRED until RDNA4FB has matched (at most 300 s)",
			       amdgpu::dp_edid_key(), (unsigned long long)(n48::hw_hook_uptime_us() / 1000ull), kids);
			nbFbTimer = thread_call_allocate(nativeBootFbTimeoutFire, this);
			if (nbFbTimer) { uint64_t deadline = 0; clock_interval_to_deadline(300, NSEC_PER_SEC, &deadline); thread_call_enter_delayed(nbFbTimer, deadline); }
			if (OSDictionary *match = IOService::serviceMatching("RDNA4FB")) {
				nbFbNotifier = IOService::addMatchingNotification(gIOMatchedNotification, match, nativeBootFbPublished, this, nullptr, 100000);
				match->release();
			} else nbFbNotifier = nullptr;
			if (nbFbNotifier) return;
			if (OSCompareAndSwap(1, 3, &nbFbDefer)) {
				setProperty("Navi48,NativeBoot", "off");
				setProperty("Navi48,NativeBootNote", "skipped:no-notification");
				N48LOG("native-boot: no matched notification for RDNA4FB: skipped, nothing was changed");
			}
			return;
		}
	}
	const uint32_t dpSinks = n48role::dp_sinks(hpdY);
	const bool hdmiPlug = n48role::hdmi_plug(hpdY);
	// the DisplayPort framebuffer driver must be attached: it publishes the lit display's EDID (with the switch off and no DisplayPort sink there is nothing to wait for)
	bool fb = false;
	for (unsigned i = 0; i < 80 && pci && (switchOn || dpSinks != 0u); ++i) { resolveAux(); resolveMainHdmi(); if ((fb = nb_framebuffer_ready(pci, amdgpu::dp_edid_key()))) break; IOSleep(100); }
	if (!fb && (switchOn || dpSinks != 0u)) {   // 981 (rc4k): say which drivers ARE on the PCI device when RDNA4FB is not
		char kids[240];
		nb_children(pci, kids);
		N48LOG("native-boot: no RDNA4FB with %s after %llu ms (uptime %llu ms); drivers on the PCI device: %s", amdgpu::dp_edid_key(), ms(),
		       (unsigned long long)(n48::hw_hook_uptime_us() / 1000ull), kids);
	}
	n48role::Info mainInfo { 0u, 0u, 0u, 0u, 0u };
	n48role::Main mainKind = n48role::Main::Unknown;
	if (fb) {
		uint8_t *ed = (uint8_t *)IOMalloc(256);
		if (ed) { const uint32_t n = nb_framebuffer_edid(pci, amdgpu::dp_edid_key(), ed, 256u); mainKind = n48role::classify(ed, n, mainInfo); IOFree(ed, 256); }
	}
	const bool mainHdmi = amdgpu::main_hdmi();
	mainKind = n48mainhdmi::kind(mainKind, mainHdmi);      // an HDMI main display is never the qualified one
	uint32_t foreignArg = 1u;
	const bool foreignOk = !(PE_parse_boot_argn("navi48-foreign", &foreignArg, sizeof(foreignArg)) && foreignArg == 0u);      // boot-arg navi48-foreign=0: 878's refusal
	const n48role::Boot role = n48role::decide(switchOn, mainKind, dpSinks, hdmiPlug, foreignOk);
	foreign = role == n48role::Boot::NativeForeign;
	{
		char md[160];
		snprintf(md, sizeof(md), "%s: %ux%u (%ux%u total, %u kHz) on %s%s; %u DisplayPort sink(s), HDMI %s; switch %u", n48role::main_name(mainKind), mainInfo.w, mainInfo.h, mainInfo.htotal, mainInfo.vtotal,
		         mainInfo.khz, amdgpu::dp_edid_key(), mainHdmi ? " (HDMI main display)" : "", dpSinks, hdmiPlug ? "plugged" : "empty", switchOn ? 1u : 0u);
		setProperty("Navi48,MainDisplay", md);
		N48LOG("native-boot: the display the firmware lit is %s -> %s", md, role == n48role::Boot::Native ? "the native boot" : foreign ? "the native boot of the FOREIGN display (its firmware mode, no rate engines)" : role == n48role::Boot::Off ? "off (the old path)" : n48role::refusal(role));
	}
	if (const char *refused = n48role::refusal(role)) {      // nothing was asked for, nothing was changed: macOS keeps the firmware's picture through the framebuffer driver
		snprintf(bootNote, sizeof(bootNote), "%s: %s display %ux%u %u kHz, %u DisplayPort sink(s); nothing changed", refused, n48role::main_name(mainKind), mainInfo.w, mainInfo.h, mainInfo.khz, dpSinks);
		setProperty("Navi48,NativeBootNote", bootNote);
		setProperty("Navi48,NativeBoot", refused);
		return;
	}
	if (!switchOn) { setProperty("Navi48,NativeBoot", "off"); return; }
	// 879: from here on the rate engines know whose pipe 0 this is (before anything can ask them)
	n48dcn::dpSetMainForeign(foreign);
	if (nb_roleswap_take()) {      // Role swap: which connector carries the qualified 4K, from the EDIDs RDNA4FB read and the hot-plug pins
		bool typed[n48port::kDpConnectors] = {}, sensed[n48port::kDpConnectors] = {};
		uint8_t *ed = (uint8_t *)IOMalloc(256);
		for (uint32_t i = 0; i < n48port::kDpConnectors; ++i) {
			sensed[i] = hpdY != 0xffffffffu && ((hpdY >> (8u * i)) & 1u) != 0u;
			if (!ed || !fb) continue;
			char key[16]; snprintf(key, sizeof(key), "EDID,AUX%u", i);
			n48role::Info inf {};
			typed[i] = n48role::classify(ed, nb_framebuffer_edid(pci, key, ed, 256u), inf) == n48role::Main::Typed;
		}
		if (ed) IOFree(ed, 256);
		const uint32_t lit = amdgpu::gPortSwap.on ? amdgpu::gPortSwap.port : n48port::kHome;
		const n48swap::Decision d = n48swap::decide(true, switchOn, mainHdmi, amdgpu::gPortsIrregular != 0u, lit, mainKind == n48role::Main::Foreign, typed, sensed);
		// The console must already be the 4K's size (this driver at its start, or RDNA4FB, which usually starts first and reads the console then)
		if (!gRoleSwapConsole && nb_framebuffer_ready(pci, "RDNA4,ConsoleResized")) gRoleSwapConsole = true;
		const bool go = d.why == n48swap::Why::Go && gRoleSwapConsole;
		char rs[220];
		snprintf(rs, sizeof(rs), "%s (lit connector %u; qualified EDID on 0/1/2: %u/%u/%u; hot-plug %u/%u/%u; console resized %u)%s", n48swap::why_name(d.why), lit,
		         typed[0], typed[1], typed[2], sensed[0], sensed[1], sensed[2], gRoleSwapConsole, go ? "; waiting for the DAL firmware start" :
		         d.why == n48swap::Why::Go ? "; the console is still the firmware's size: nothing changed" : "; nothing changed");
		setProperty("Navi48,RoleSwap", rs);
		N48LOG("roleswap: %s", rs);
		if (go) {
			gRoleSwapFrom = d.from; gRoleSwapTo = d.to;
			// From here on the boot is the qualified layout: the exchange names the 4K's connector (every engine's "connector 1"), its EDID
			// is the main display's, the 1080p is a second DisplayPort display. The hardware still shows the firmware's display until the
			// light after the DAL firmware start; until then nothing writes a display register.
			IpDiscovery::IpEntry e {};
			if (ipDiscovery.findIp(IpDiscovery::HwDmu, 0, e) && e.numBases >= 3) { amdgpu::gPortSwap.seg1 = e.bases[1]; amdgpu::gPortSwap.seg2 = e.bases[2];
				amdgpu::gPortSwap.lo = e.bases[1] + n48port::kWindowLo1; amdgpu::gPortSwap.hi = e.bases[2] + n48port::kWindowHi2; }
			amdgpu::gPortSwap.port = d.to; amdgpu::gPortSwap.aux = d.to; amdgpu::gPortSwap.edidPort = d.to;
			dcn41_dmub_set_port(d.to);
			__atomic_store_n(&amdgpu::gPortSwap.on, n48port::active(d.to) ? 1u : 0u, __ATOMIC_RELEASE);
			setProperty("Navi48,DpConnector", static_cast<uint64_t>(d.to), 32);
			setProperty("Navi48,DpConnectorExchange", n48port::active(d.to) ? kOSBooleanTrue : kOSBooleanFalse);
			uint8_t *e4 = (uint8_t *)IOMalloc(256);
			if (e4) { mainKind = n48role::classify(e4, nb_framebuffer_edid(pci, amdgpu::dp_edid_key(), e4, 256u), mainInfo); IOFree(e4, 256); }
			foreign = false;
			n48dcn::dpSetMainForeign(false);
			setProperty("Navi48,NativeBootMain", "qualified (role swap)");
			N48LOG("roleswap: the boot goes on as the qualified layout: main display %s %ux%u on connector %u (EDID %s), second display on connector %u",
			       n48role::main_name(mainKind), mainInfo.w, mainInfo.h, d.to, amdgpu::dp_edid_key(), d.from);
		}
	} else if (gRoleSwapConsole) {      // the console was sized for a swap that is not happening: stop cleanly (restart: the switch is 0)
		setProperty("Navi48,RoleSwap", "stage 2: the console was sized for the 4K but the EDIDs do not show the swap layout: activation stopped");
	}
	if (gRoleSwapConsole && gRoleSwapTo >= n48port::kDpConnectors) { fail("roleswap-layout", 0, 0, 0); return; }
	// stage 1b: a second DisplayPort display beside the foreign one. A tester switch until 10 Dec 2026 (NVRAM navi48-foreign2=1); now on unless it is set to 0 (the foreign display alone)
	const bool foreignSecond = foreign && nb_switch_on("navi48-foreign2");
	setProperty("Navi48,NativeBootMain", foreign ? (foreignSecond ? "foreign + second" : "foreign") : "qualified");

	// 0. the accelerator kext (auxiliary collection). The service loads it with kmutil; here the kernel asks for it. Asynchronous.
	const OSReturn kl = OSKextLoadKextWithIdentifier("com.navi48.accelprobe");
	N48LOG("native-boot: accelerator kext load request -> %#x", (unsigned)kl);

	// 0b (845): the accelerator kext must really be loaded BEFORE anything is changed (its classes are registered then); if the load
	// request is not honoured in time the whole activation is skipped and the userland service works as before.
	bool accelLoaded = false;
	for (unsigned i = 0; i < 100; ++i) {
		const OSSymbol *fbName = OSSymbol::withCString("Navi48Framebuffer"), *acName = OSSymbol::withCString("Navi48Accelerator");
		accelLoaded = fbName && acName && OSMetaClass::getMetaClassWithName(fbName) != nullptr && OSMetaClass::getMetaClassWithName(acName) != nullptr;
		if (fbName) fbName->release();
		if (acName) acName->release();
		if (accelLoaded) break;
		IOSleep(100);
	}
	if (!accelLoaded) { fail("accelerator-kext", (unsigned)kl, 0, 0); return; }
	N48LOG("native-boot: accelerator kext classes present after %llu ms", ms());

	// 1. the DisplayPort framebuffer driver must be attached (it publishes the second display's EDID the publication compares with)
	// 850 (H1, "no HDMI dependency"): the second (HDMI) display is OPTIONAL. Whatever is connected decides:
	//   * the DisplayPort monitor's EDID from the framebuffer driver is required (as before, the pipe that is adopted is its pipe);
	//   * a second display exists when the HDMI connector's hot-plug pin is high (DC_GPIO_HPD_Y, byte 3: connector 3) AND the framebuffer
	//     driver read an EDID from it. Then the second-display stage runs and two pipes are adopted, exactly as in 849.
	//   * otherwise the second-display stage is skipped entirely and ONE pipe is adopted. The display machine's own rule already allows
	//     that (n48m6::expect_mask: "exactly the instances that have a published framebuffer, the DP always").
	if (!fb) { fail("framebuffer", 0, 0, 0); return; }      // 878: the wait (and the hot-plug word) moved up to the role check
	// (ports step 1, navi44/ports/PLAN.md) the card's route table from its VBIOS (RDNA4FB "AtomBIOS,ConnectorRoutes"), READ ONLY: per
	// connector its kind, transmitter (PHY A..F), DDC / AUX line, hot-plug pin, whether a monitor is plugged (DC_GPIO_HPD_Y) and whether the
	// framebuffer driver read its EDID. Nothing below decides with it yet: the paths are still the reference card's.
	n48ports::Table portTable{};
	{
		char routes[256], ports[400];
		ports[0] = 0;
		if (nb_framebuffer_string(pci, "AtomBIOS,ConnectorRoutes", routes, sizeof(routes))) {
			const n48ports::Table t = n48ports::parse(routes);
			portTable = t;
			for (unsigned i = 0; t.ok && i < t.count; ++i) {
				const auto &q = t.port[i];
				char key[16]; n48ports::edid_key(q, key, sizeof(key));
				const bool plug = hpdY != 0xffffffffu && n48ports::plugged(q, hpdY), edid = nb_framebuffer_ready(pci, key);
				char one[72];
				snprintf(one, sizeof(one), "%s%u:%s/PHY%c/%s/hpd%u/%s%s", i ? "," : "", i, n48ports::kind_name(q.kind), n48ports::link_letter(q.link),
				         key + 5, q.hpdPin, plug ? "plugged" : "empty", edid ? "+edid" : "");
				strlcat(ports, one, sizeof(ports));
				N48LOG("ports: connector %u %s on PHY %c (conn 0x%04x enc 0x%04x), %s, hot-plug pin %u (HPD_Y byte %u) %s, EDID %s",
				       i, n48ports::kind_name(q.kind), n48ports::link_letter(q.link), q.connObj, q.encObj, key + 5, q.hpdPin, q.hpdByte,
				       plug ? "HIGH" : "low", edid ? "read" : "none");
			}
			if (!t.ok) N48LOG("ports: route table not understood: \"%s\"", routes);
		} else N48LOG("ports: the framebuffer driver publishes no route table (RDNA4FB older than 0.0.41)");
		setProperty("Navi48,Ports", ports[0] ? ports : "unknown (no route table)");
	}
	bool hdmi = false;
	for (unsigned i = 0; i < 80 && hdmiPlug && !foreign; ++i) { if ((hdmi = nb_framebuffer_ready(pci, "EDID,DDC3"))) break; IOSleep(100); }      // 879: no HDMI stage beside a foreign display
// HDMI40-BEGIN
	if (n48dcn::hdmiEdidOn()) n48dcn::hdmiEdidBoot(this, hdmiPlug);
	if (n48dcn::hdmiEdidOn() && hdmi) {
		uint8_t base[128];
		const uint32_t length = nb_framebuffer_edid(pci, "EDID,DDC3", base, sizeof(base));
		if (length != sizeof(base) || !n48dcn::hdmiEdidMatchesBase(base)) {
			hdmi = false;
			N48LOG("HDMI EDID: acquisition/identity refused before the HDMI stage; no retry this boot");
		}
	}
// HDMI40-END
	// 858 (C3 M-B2): no HDMI display, the switch, and the framebuffer driver read an EDID over AUX channel 2 while the 4K is on another
	// connector: the second display is the DisplayPort sink on connector 2 (instance 1, pipe 1).
	bool dp2 = false;
	// 866: the second sink may be on ANY DisplayPort connector that is not the main display's: the first one whose EDID the framebuffer driver read.
	static const char *const kAuxKey[3] = { "EDID,AUX0", "EDID,AUX1", "EDID,AUX2" };
	uint32_t dp2Conn = 2u;
	const bool dp2Allowed = nb_dp2_on() && (!foreign || foreignSecond) && !amdgpu::gPortsIrregular;
	if (amdgpu::gPortsIrregular && nb_dp2_on()) N48LOG("native-boot: a second DisplayPort display is not brought up on this board yet (its AUX lines differ from its transmitters, 0.1.90)");
	auto findDp2 = [&]() {
		for (unsigned i = 0; i < 30 && !dp2; ++i) {
			for (uint32_t k = 0; k < 3u && !dp2; ++k)
				if (strcmp(amdgpu::dp_edid_key(), kAuxKey[k]) != 0 && nb_framebuffer_ready(pci, kAuxKey[k])) { dp2 = true; dp2Conn = k; }
			if (!dp2) IOSleep(100);
		}
	};
	// 920 (HDMI stage H0, amd/n48_role_pure.h n48role::second): with an HDMI display AND a second DisplayPort sink the DisplayPort display keeps the
	// second display; the HDMI display is recorded only (NVRAM navi48-hdmi2nd=1 = the rule before 920: HDMI wins).
	bool hdmiParked = false, hdmiSearched = false;
	if (hdmi && dp2Allowed && nb_nvram_u32("navi48-hdmi2nd") != 1u) {
		findDp2(); hdmiSearched = true;
		if (n48role::second(true, dp2, false) == n48role::Second::Dp2) { hdmi = false; hdmiParked = true; }
	}
	// An HDMI display at boot and no second DisplayPort sink: not the boot HDMI stage (pipe 2 at 1920x1080@60 only, the main display held at
	// 60 Hz) but the second display's slot, idle, which the hot-plug watcher lights over its HDMI row - the display then has the rates and sizes of its
	// EDID (165 Hz) as after a hot-plug. NVRAM navi48-hdmiboot=1 = the boot HDMI stage of before.
	bool hdmiSlot = false;
	if (n48dcn::dp2HdmiOnSlot(hdmi, hdmiSearched, dp2, nb_nvram_u32("navi48-dp2idle"), dp2Allowed, foreign, nb_nvram_u32("navi48-dp2hdmi") == 1u,
	                          amdgpu::card_profile_for_device(0x7550) == &amdgpu::card(), nb_nvram_u32("navi48-hdmiboot") == 1u)) {
		hdmi = false; hdmiSlot = true;
		N48LOG("native-boot: HDMI display plugged (EDID read), no second DisplayPort display: the second display's slot comes up idle and its HDMI row lights it (NVRAM navi48-hdmiboot=1 = the boot HDMI stage)");
	}
	setProperty("Navi48,HdmiAtBoot", !hdmiPlug ? "empty" : hdmiParked ? "plugged, EDID read: recorded only, the second display is the DisplayPort one (navi48-hdmi2nd=1 = HDMI first)" :
	                                 hdmiSlot ? "plugged, EDID read: lit on the second display's slot by the watcher, with its EDID's rates and sizes (navi48-hdmiboot=1 = the boot HDMI stage)" :
	                                 hdmi ? "plugged, EDID read: the second display" : foreign ? "plugged: not used beside a foreign main display" : "plugged, no EDID");
	// (third display, stage 1) the parked HDMI display is no longer recorded only. After the second DisplayPort display is up and published,
	// the boot HDMI stage (pipe 2 / OTG2 / PHY D at the typed 1920x1080@60, display index 1) runs on top of it: three framebuffers are adopted.
	// The main display's rate round is not armed in this layout yet (no three-pipe profile): it stays at its firmware mode. RX 9070 / 9070 XT only,
	// never beside a foreign main display (hdmi is false there). NVRAM navi48-nohdmi3=1 = as before (recorded only); unplugging the HDMI monitor is the same.
	bool hdmi3 = hdmiParked && dp2 && amdgpu::card_profile_for_device(0x7550) == &amdgpu::card() && nb_nvram_u32("navi48-nohdmi3") != 1u;
	uint32_t third = 0u;      // 0 = none, 1 = lit and published, 2 = stopped after a change (pipe 2 touched, no framebuffer)
	if (hdmiParked) N48LOG("native-boot: HDMI display plugged (EDID read) and a second DisplayPort display found: the DisplayPort display keeps the second display, %s", hdmi3 ? "the HDMI display becomes the THIRD display (pipe 2, 1920x1080@60)" : "HDMI recorded only");
	if (!hdmi && dp2Allowed) findDp2();
	// hp1 (live hot-plug, stage P1; dcn/navi48_dp2_idle_pure.h): NO second display at boot and the trial switch NVRAM navi48-dp2idle=1: the second display's slot
	// comes up anyway - pipe 1 without a link, its plane, the nub published OFFLINE - so that a monitor plugged into a free DisplayPort connector later is lit and
	// adopted by the hot-plug watcher (866 / 917). Absent / 0 = as before: one display, no slot, a later monitor needs a restart.
	bool dp2Idle = false;
	if (n48dcn::dp2IdleWanted(nb_nvram_u32("navi48-dp2idle"), dp2Allowed, foreign, hdmi, dp2)) {
		const uint32_t k = n48dcn::dp2IdleConnector();
		if (k != n48dcn::kDp2NoConnector) { dp2 = true; dp2Idle = true; dp2Conn = k; }
		N48LOG("native-boot: no second display and navi48-dp2idle=1: the second display's slot comes up idle (parked on connector %u)%s", k, dp2Idle ? "" : " - REFUSED: no connector may carry a second link");
	}
	// (ports step 3a, navi44/ports/PLAN.md) an HDMI monitor on the connector that is the upstream "monitor A" route - HDMI on UNIPHY C,
	// DDC line 2, hot-plug pin 3 (the RX 9060 XT's third connector) - is driven as the second display through instance 1 (OTG1 / DIG2 / PHY C),
	// whose firmware command templates (3 / 5 / 7) and display ops exist unchanged. Only with the tester switch NVRAM navi48-hdmic=1, only when no
	// other second display was chosen, never when the main display is on that link; 1920x1080@60 (the instance's typed timing).
	bool hdmic = false;
	// Option 4, stage 5: decided ONCE, right after the second link is up and BEFORE its framebuffer is published: the aux framebuffer reads its
	// mode list when it attaches, and the 120 / 144 / 160 Hz rows exist only while the view is on (first hardware boot, 9 Dec 2026: decided
	// after the publish, the view was on but macOS listed 60 Hz only).
	bool second4k = false, decided4k = false;
	uint32_t max4k = 0u;
	auto decide4k = [&]() {
		decided4k = true;
		n48e2r::BootFacts f {};
		f.route = nb_switch_on("navi48-4k2");      // on unless set to 0: the facts below decide
		f.foreign = foreign; f.mainHdmi = mainHdmi; f.portSwap = amdgpu::gPortSwap.on != 0u; f.irregular = amdgpu::gPortsIrregular != 0u;
		f.second = dp2; f.secondIdle = dp2Idle; f.secondHdmi = hdmi || hdmic || hdmiSlot; f.third = third != 0u || hdmi3; f.rates = nb_rates_on() && gS3LightLevel != 6u;
		f.secondConnector = dp2Conn;
		if (f.route && dp2 && !dp2Idle && pci) {
			uint8_t *e2 = (uint8_t *)IOMalloc(256);
			if (e2) {
				n48role::Info inf {};
				const uint32_t el = nb_framebuffer_edid(pci, kAuxKey[dp2Conn < 3u ? dp2Conn : 2u], e2, 256u);
				f.secondQualified = n48role::classify(e2, el, inf) == n48role::Main::Typed;
				max4k = n48e2r::max_hz(e2, el);      // this monitor's own top rate: the rows above it are not listed
				IOFree(e2, 256);
			}
			uint32_t bi[6] = { 0, 0, 0, 0, 0, 0 };
			n48dcn::dp2BaseInfo(bi);
			f.secondW = bi[0]; f.secondH = bi[1]; f.secondKhz = bi[2];
		}
		const n48e2r::Boot b4k = n48e2r::boot(f);
		uint32_t vrc = 0u;
		if (b4k == n48e2r::Boot::On) { n48dcn::dp2EngineSetMaxHz(max4k); vrc = n48dcn::dp2EngineViewBoot(dp2Conn); second4k = vrc == 0u; }
		char s4[200];
		if (b4k == n48e2r::Boot::On && !second4k) snprintf(s4, sizeof(s4), "off: the engine's view could not be set up (rc %u)", vrc);
		else if (second4k) snprintf(s4, sizeof(s4), "on: the 4K on the second display's connector lists the engine's rates up to its own top rate, %u Hz (120 / 144 / 160 Hz, the DSC pair engine on pipes 1 + 3)", max4k);
		else snprintf(s4, sizeof(s4), "%s", n48e2r::boot_name(b4k));
		setProperty("Navi48,Second4K", s4);
		if (f.route || second4k) N48LOG("native-boot: 4K as the second display (navi48-4k2): %s (second connector %u, EDID qualified %u, top rate %u Hz, timing %ux%u %u kHz)", s4, dp2Conn, f.secondQualified, max4k, f.secondW, f.secondH, f.secondKhz);
	};
	{
		// ON by default on the RX 9060 XT desktop step (tester report 28 Nov: the HDMI monitor on PHY C stayed dark); NVRAM navi48-nohdmic=1 turns it off
		const bool want = nb_nvram_u32("navi48-hdmic") == 1u || (amdgpu::tester_desktop() && nb_nvram_u32("navi48-nohdmic") != 1u);
		const n48ports::Port *c = nullptr;
		for (unsigned i = 0; portTable.ok && i < portTable.count; ++i) {
			const auto &q = portTable.port[i];
			if (q.kind == n48ports::Kind::HDMI && q.link == 2 && q.hpdPin == 3u && q.ddc == 2u) c = &portTable.port[i];
		}
		const bool plug = c && hpdY != 0xffffffffu && n48ports::plugged(*c, hpdY);
		const bool mainOnC = (amdgpu::gPortSwap.on ? amdgpu::gPortSwap.port : n48port::kHome) == 2u;      // By transmitter, not by the EDID key (the AUX line)
		bool edid = false;
		if (want && c && plug && !hdmi && !dp2 && !mainOnC)
			for (unsigned i = 0; i < 30 && !edid; ++i) { if ((edid = nb_framebuffer_ready(pci, "EDID,DDC2"))) break; IOSleep(100); }
		hdmic = want && c && plug && edid && !hdmi && !dp2 && !mainOnC;
		const char *hdmicWhy = !c ? "no HDMI connector on PHY C / ddc 2 / hpd 3 in the route table" : !plug ? "the connector is empty" :
		                  mainOnC ? "the main display is on that link" : (hdmi || dp2) ? "another second display was chosen" :
		                  !want ? "off (NVRAM navi48-hdmic=1 turns it on; on by default with the RX 9060 XT desktop step unless navi48-nohdmic=1)" : !edid ? "plugged, but no EDID read over DDC2" : "the second display";
		setProperty("Navi48,HdmiC", hdmicWhy);
		if (c) N48LOG("native-boot: HDMI on PHY C (ddc 2, hpd 3): %s", hdmicWhy);
	}
	setProperty("Navi48,SecondSlot", dp2Idle ? "idle at boot: no display; published offline, lit at the first hot-plug (navi48-dp2idle=1)" : dp2 ? "a display at boot" : "none");
	if (dp2) {      // 873 / 874 (S3c step 3): the base-timing switch (NVRAM navi48-dp2base = a CTA video code, e.g. 4 = 1280x720@60; 254 = the typed 1080p60 bring-up; absent / 0 = the EDID's preferred timing)
		const uint32_t vic = foreign ? n48role::kForeignSecondBase : nb_nvram_u32("navi48-dp2base");      // 879: beside a foreign display only the typed 1080p60 bring-up
		n48dcn::dp2SetBaseVic(vic);
		n48dcn::dp2SetBaseOnly(foreign);
		setProperty("Navi48,NativeBootSecondBase", (uint64_t)vic, 32);
		if (vic) N48LOG("native-boot: the second display's base timing is FORCED to CTA video code %u (NVRAM navi48-dp2base) when its EDID lists it", vic);
	}
	// 884: list the second display's drawing sizes (HiDPI steps) with the trial switch NVRAM navi48-dp2hidpi=1; decided before the nub is published (the aux kext asks the list once)
	if (dp2) n48dcn::dp2SetDrawSizes(nb_switch_on("navi48-dp2hidpi"));      // on unless set to 0 (a trial switch until 10 Dec 2026)
	// And its SMALLER drawing sizes (1600x900, 1280x720 on a 1080p plane; the Metal bundle 247 scales them up). Built in; NVRAM navi48-dp2nodown=1 = off.
	if (dp2 || hdmic) { const bool down = nb_nvram_u32("navi48-dp2nodown") != 1u; n48dcn::dp2SetDownSizes(down); setProperty("Navi48,SecondDownSizes", down ? "on" : "off (NVRAM navi48-dp2nodown=1)"); }      // Also the HDMI monitor on PHY C
	// 917 (live swap, stage L2): the off switch of "macOS follows the display on the second link" (bit 0: never report offline; bit 1: no table change). Absent = everything on,
	// and nothing of it runs without an aux framebuffer that watches (aux >= 0.0.13).
	if (dp2) n48dcn::dp2SetLiveOff(nb_nvram_u32("navi48-dp2liveoff"));
	// The second display's hardware cursor (the aux framebuffer offers it only with its own switch); NVRAM navi48-nod2cur=1 = off
	if (dp2) n48dcn::dp2CursorSetOff(nb_nvram_u32("navi48-nod2cur") == 1u); n48dcn::cursorCmSetOff(nb_nvram_u32("navi48-nocmfix") == 1u);
	// 919 (resolution change): the second display's table also lists its timings of other sizes that fit the plane (trial switch; off = the table of 918)
	if (dp2) n48dcn::dp2SetSizes(nb_nvram_u32("navi48-dp2sizes") == 1u);
	// hp2 (live hot-plug, stage P3 / H1): the slot's HDMI row (an HDMI monitor plugged while the slot has no DisplayPort link is driven from pipe 1). Absent / 0 = off.
	{	// The pre-OS firmware ring is carried over its end before a second-display transaction that would not fit (128 commands a boot
		// before: the 25th HDMI resolution change of a boot left the display dark). Built in; NVRAM navi48-noringcarry=1 = off (refusal instead).
		const bool off = nb_nvram_u32("navi48-noringcarry") == 1u;
		n48dcn::dp2SetRingCarryOff(off);
		// A size change of the second display marks its scan-out instance as taken back BEFORE the restore of the console buffer begins, so the Metal
		// bundle never reads the restore as a lost plane (it switched the display off for the session: an HDMI display with backlight only). NVRAM navi48-norevokemark=1 = as before.
		const bool rlate = nb_nvram_u32("navi48-norevokemark") == 1u;
		n48dcn::scanXSetRevokeLate(rlate);
		// (diagnostic) the wide quarantine of given-back system memory (n48_quar_pure.h). NVRAM navi48-quarnarrow=1 = 0.1.124's.
		const bool qnarrow = nb_nvram_u32("navi48-quarnarrow") == 1u;
		amdgpu::n1c_set_quar_narrow(qnarrow);
		setProperty("Navi48,Quarantine", qnarrow ? "narrow (NVRAM navi48-quarnarrow=1): applications only, 5 s, 512 MiB, as 0.1.124" : "wide: applications and WindowServer, 15 s, 3 GiB / 4096 buffers, canary up to 32 MiB");
		setProperty("Navi48,RevokeMark", rlate ? "late (NVRAM navi48-norevokemark=1): marked after the restore, as before 0.1.124" : "early: a size change is marked as taken back before its restore begins");
		setProperty("Navi48,RingCarry", off ? "off (NVRAM navi48-noringcarry=1): a transaction that does not fit the firmware ring is refused" : "on: the firmware ring is carried over its end before a transaction that would not fit");
	}
	if (dp2) n48dcn::dp2SetHdmiAllowed(nb_nvram_u32("navi48-dp2hdmi") == 1u && !hdmi3);      // The slot's HDMI row and the third display share PHY D / DIG3 / PLL3
	if (dp2) n48dcn::dp2SetHdmiBootRelease(hdmiSlot);
	// HDMI 4K60 on the slot's HDMI row (RX 9070 / 9070 XT, with the HDMI row): its table lists the monitor's other sizes and the idle slot's
	// plane gets 4K buffers. Built in; NVRAM navi48-nohdmisizes=1 = off (the HDMI row of 0.1.104: the plane's own size only).
	if (dp2) {
		const bool n48 = amdgpu::card_profile_for_device(0x7550) == &amdgpu::card();
		const bool on = n48 && nb_nvram_u32("navi48-dp2hdmi") == 1u && nb_nvram_u32("navi48-nohdmisizes") != 1u;
		n48dcn::dp2SetHdmiSizes(on);
		setProperty("Navi48,HdmiSizes", !n48 ? "not this card" : on ? "on: the HDMI row lists other sizes (4K60), idle slot with 4K buffers" : "off");
	}
	if (dp2 && !n48dcn::dp2SetConnector(dp2Conn)) { N48LOG("native-boot: connector %u cannot carry the second DisplayPort link (the main display's, or a link exists already)", dp2Conn); dp2 = false; }
	if (dp2) setProperty("Navi48,NativeBootSecondConnector", (uint64_t)dp2Conn, 32);
	uint64_t displays = (hdmi || dp2 || hdmic) ? 2u : 1u;   // Not const (the HDMI-C fallback below)
	setProperty("Navi48,NativeBootDisplays", displays, 32);
	setProperty("Navi48,NativeBootSecond", hdmi ? "hdmi" : dp2 ? "dp2" : hdmic ? "hdmic" : "none");
	N48LOG("native-boot: hot-plug pins %#x: HDMI connector %s, HDMI EDID %s -> %llu display(s)", hpdY, hdmiPlug ? "plugged" : "empty", hdmi ? "read" : "none", (unsigned long long)displays);

	// 2. the second display from scratch + its publication: the verbs and arguments of the service's HDMI stage, in its order
	struct NbStep { uint32_t action; uint64_t arg; const char *name; };
	static const NbStep seq[] = {
		{ 95, 0x8314c5054ull, "pclk-otg2-on" }, { 98, 0x201, "disp2-timing" }, { 95, 0xa314c5054ull, "phyd-enable" }, { 95, 0xc314c5054ull, "digd-setup" },
		{ 98, 0x202, "disp2-connect" }, { 98, 0x208, "disp2-plane" }, { 98, 0x209, "disp2-show" }, { 98, 0x20b, "disp2-crc" }, { 98, 0x20e, "disp2-fbhold" },
		{ 105, 0x2, "fbpublish" } };
	// The same stage for the HDMI monitor on PHY C (instance 1, templates 3 / 5 / 7 = pclk-otg1-on, phyc-enable-dvi, digc-setup-dvi)
	static const NbStep seqC[] = {
		{ 95, 0x3314c5054ull, "pclk-otg1-on" }, { 98, 0x101, "disp2c-timing" }, { 95, 0x5314c5054ull, "phyc-enable" }, { 95, 0x7314c5054ull, "digc-setup" },
		{ 98, 0x102, "disp2c-connect" }, { 98, 0x108, "disp2c-plane" }, { 98, 0x109, "disp2c-show" }, { 98, 0x10b, "disp2c-crc" }, { 98, 0x10e, "disp2c-fbhold" },
		{ 105, 0x1, "fbpublish-c" } };
	uint64_t x[kAccelExtraScalars] = {};
	// 846: the result word of the firmware-command verb (95) and of disp2 (98) PACKS the status into its low 8 bits next to other
	// fields (n48dm_send_pack: status | sent << 8 | vars << 9 | polls << 32; n48d2_pack: status | op << 8 | done << 16 | ...).
	// 845 compared the whole word with 0 and so took a successful command (0x43700000300: status 0, sent, 1079 polls) for a refusal.
	auto verb_ok = [&](uint32_t action) {
		if (action == 95) return (x[0] & 0xffull) == 0 && ((x[0] >> 8) & 1ull) == 1;     // OK and really sent
		if (action == 98) return (x[0] & 0xffull) == 0;
		return x[0] == 0;                                                               // fbpublish: plain status
	};
	// review 0.1.20: the cold light's step under test (the DAL start and the stop after it) exists only on the second-DisplayPort path.
	// On any other path (an HDMI second display, no second display, the dp2 switch off) nothing is changed and nothing is published.
	if (gS3LightLevel != 0u && (hdmi || !dp2)) {
		setProperty("Navi48,ColdLightStop", "not run: the cold light needs the second-DisplayPort path (navi48-dp2boot=1 with a second DisplayPort sink, or navi48-dp2idle=1); nothing was changed");
		setProperty("Navi48,NativeBootNote", "skipped:coldlight-no-dp2-path");
		setProperty("Navi48,NativeBoot", "failed:coldlight-no-dp2-path");
		N48LOG("coldlight: NOT run (second display: %s): stopped before any change", hdmi ? "hdmi" : "none");
		return;
	}
	// The HDMI monitor on PHY C is optional. Its three status pages are read first (reads only); a refusal there means nothing
	// was changed, so the boot goes on with ONE display instead of stopping (a stopped native boot leaves the tester without the
	// accelerator: no Metal, no hardware video - RX 9060 XT reports of 28 Nov).
	if (hdmic) {
		static const uint64_t pagesC[3] = { 0x104ull, 0x105ull, 0x106ull };
		for (uint64_t page : pagesC) {
			const IOReturn kr = accelExperiment(98, nullptr, nullptr, nullptr, x, page);
			if (kr != kIOReturnSuccess || !verb_ok(98)) {
				N48LOG("native-boot: HDMI on PHY C: status page %#llx refused (%#x %#llx), nothing changed: the boot goes on with ONE display", (unsigned long long)page, (unsigned)kr, (unsigned long long)x[0]);
				hdmic = false; displays = 1u;
				setProperty("Navi48,NativeBootDisplays", displays, 32);
				setProperty("Navi48,NativeBootSecond", "none");
				setProperty("Navi48,HdmiC", "refused at its status read: the boot went on with one display");
				break;
			}
		}
	}
	if (hdmi || hdmic) {   // 850: steps 2 and 3 exist only with a second display (0.1.66: or the HDMI monitor on PHY C, instance 1)
	// the service reads the second display's three status pages first (reads only); a refusal here changes nothing
	static const uint64_t statusPages[3] = { 0x204ull, 0x205ull, 0x206ull };
	static const uint64_t statusPagesC[3] = { 0x104ull, 0x105ull, 0x106ull };
	for (uint64_t page : (hdmic ? statusPagesC : statusPages)) {
		const IOReturn kr = accelExperiment(98, nullptr, nullptr, nullptr, x, page);
		if (kr != kIOReturnSuccess || !verb_ok(98)) { fail(hdmic ? "disp2c-status" : "disp2-status", 98, (unsigned long long)kr, x[0]); return; }
	}
	// (tester report of : the monitor on PHY C is a 3840x2400 panel and had 1920x1080 only) the adopted display also lists the monitor's
	// OWN sizes. Decided here, before `disp2c-plane` allocates the plane's two buffers: with the rates switch they are sized for 3840 x 2400, the bring-up
	// stays the typed 1920x1080@60. NVRAM navi48-nohdmisizes=1 = off (0.1.117's table).
	if (hdmic) {
		const bool rates = nb_nvram_u32("navi48-n44hdmirates") == n48hdmic::kSwitchOn, off = nb_nvram_u32("navi48-nohdmisizes") == 1u;
		(void)n48dcn::bind(this);
		const bool big = n48dcn::hdmicBigPlane(rates && !off);
		setProperty("Navi48,HdmiCSizes", !rates ? "off (the rates switch NVRAM navi48-n44hdmirates=1 is off)" : off ? "off (NVRAM navi48-nohdmisizes=1)" :
		            big ? "on: buffers for 3840x2400, the monitor's other sizes are listed" : "off: the plane's geometry could not take larger buffers");
	}
	const size_t nSeq = hdmic ? sizeof(seqC) / sizeof(seqC[0]) : sizeof(seq) / sizeof(seq[0]);
	for (size_t i = 0; i < nSeq; ++i) {
		const auto &s = hdmic ? seqC[i] : seq[i];
		// the first verb (a firmware command) refuses before writing when its own gates are closed: then nothing has changed yet
		const bool first = i == 0;
		if (!first) mutated = true;
		if (hdmic && s.action == 105) {      // Before the nub exists (the aux asks its table once): the HDMI row may adopt the display (rates)
			if (nb_nvram_u32("navi48-n44hdmirates") == n48hdmic::kSwitchOn) {
				(void)n48dcn::bind(this);
				const uint32_t w = n48dcn::hdmicAdopt();
				setProperty("Navi48,HdmiCRates", n48hdmic::why_name(w));
				N48LOG("native-boot: HDMI on PHY C, rates (NVRAM navi48-n44hdmirates=1): %s (%u)", n48hdmic::why_name(w), w);
			} else setProperty("Navi48,HdmiCRates", n48hdmic::why_name(n48hdmic::kOff));
		}
		const IOReturn kr = accelExperiment(s.action, nullptr, nullptr, nullptr, x, s.arg);
		const bool ok = kr == kIOReturnSuccess && verb_ok(s.action);
		if (first && (ok || ((x[0] >> 8) & 1ull))) mutated = true;                       // sent = something changed, whatever the status
		if (!ok) { fail(s.name, s.action, (unsigned long long)kr, x[0]); return; }
		IOSleep(100);                                                                   // the service's steps are separate processes, ~0.3 s apart
	}
	N48LOG("native-boot: second display prepared and published after %llu ms", ms());

	// 3. the accelerator kext must have attached its framebuffer to the display nub (it is loaded and matching works)
	IOService *dnub = Navi48DisplayNub::published();
	bool dclient = false;
	for (unsigned i = 0; i < 80 && dnub; ++i) { if ((dclient = dnub->getClient() != nullptr)) break; IOSleep(100); }
	if (!dclient) { fail("display-nub-client", dnub != nullptr, 0, 0); return; }
	} else if (dp2) {
		// 858 (C3 M-B2): the second display over DisplayPort. The DAL firmware first (the link engine was proven with it; nothing has changed
		// before the load is accepted), then the link with OTG1's timing (n48dcn::dp2 `up`), the plane and its hold through verb 98 as for
		// HDMI (instance 1), and the publication of display index 2 (its EDID comes from the framebuffer driver's AUX read).
		(void)n48dcn::bind(this);   // the display layer (verb 98 binds it itself; the link engine is called directly)
		Navi48DmubPspReport d2r {};
		if (!navi48_dmub_psp_load(1u, NAVI48_DMUB_PSP_LOAD_MAGIC, &d2r) || d2r.rc != 0u) { fail("dp2-firmware-load", d2r.stage, d2r.rc, 0); return; }
		mutated = true;
		if (gS3LightLevel != 0u) n48_coldlight_before_dal(this);   // The census right before the start (what the ladder and the PSP load changed is before it)
		Navi48DmubBootReport d3r {};
		if (!navi48_dmub_boot(1u, NAVI48_DMUB_BOOT_MAGIC, &d3r) || d3r.rc != 0u) {
			if (gS3LightLevel != 0u) n48_coldlight_after_dal(this, d3r.rc, d3r.stage);   // The census column and the DMCUB samples also when the start failed
			fail("dp2-firmware-start", d3r.stage, d3r.rc, 0); return;
		}
		N48LOG("native-boot: DAL firmware loaded and started after %llu ms", ms());
		if (gRoleSwapTo < n48port::kDpConnectors) {      // Role swap: the display clock floor, the firmware's display off, the 4K on pipe 0, then the boot goes on
			// The firmware left 163.6 MHz for the 1080p; the 4K needs the 600 MHz it leaves when it lights the 4K itself. NOT the foreign
			// clock floor: that one keeps the HDMI lease / DP memory owner for the boot and pins DCF at 750, and the 160 Hz round needs both free.
			static char fc[600]; fc[0] = 0;
			const uint32_t frc = n48dcn::roleSwapClocks(fc, sizeof(fc));
			setProperty("Navi48,RoleSwapClocks", fc[0] ? fc : "not run");
			N48LOG("roleswap: display clocks to 600 MHz rc %u after %llu ms: %s", frc, ms(), fc);
			if (frc != 0u) {
				setProperty("Navi48,RoleSwap", "the display clocks were not raised: the 4K was not lit, nothing of the displays changed");
				fail("roleswap-clock", frc, gRoleSwapFrom, gRoleSwapTo); return;
			}
			static char rnote[600];
			const uint32_t rrc = n48dcn::roleSwapLight(gRoleSwapFrom, gRoleSwapTo, rnote, sizeof(rnote));
			char rs[640];
			snprintf(rs, sizeof(rs), "stage 2 %s after %llu ms (rc %u): %s", rrc == 0u ? "lit, the activation goes on" : "STOPPED", ms(), rrc, rnote);
			setProperty("Navi48,RoleSwap", rs);
			N48LOG("roleswap: %s", rs);
			if (rrc != 0u) { fail("roleswap-light", rrc, gRoleSwapFrom, gRoleSwapTo); return; }
			n48dcn::roleSwapRoundPrep();
			const uint32_t g = n48dcn::coldLightGoldenRetake();
			N48LOG("roleswap: pipe 0 re-created, golden copies again (%u): continuing into the native activation (second display on connector %u)", g, gRoleSwapFrom);
		}
		if (gS3LightLevel != 0u) {      // 0.1.20, the late start with the cold light only
			n48_coldlight_after_dal(this, 0u, d3r.stage);
			if (gS3LightLevel <= 1u) {
				setProperty("Navi48,ColdLightStop", "level 1: stopped after the DAL firmware start, as requested (after the ladder, the display code wrote only what the DMUB boot op writes: the DMCUB block, its reset release and our own VRAM block)");
				N48LOG("coldlight: STOPPED at level 1 as requested: the DAL firmware start was the step under test");
				fail("coldlight-level-1", 1u, 0, 0); return;
			}
			// 0.1.21, level 2: can we talk to the monitors on this DCN? (pads to AUX mode, AUX_CONTROL as the firmware had it, DPCD + EDID)
			n48_coldlight_aux(this);
			if (gS3LightLevel <= 2u) {
				setProperty("Navi48,ColdLightStop", "level 2: stopped after the AUX proof, as requested");
				N48LOG("coldlight: STOPPED at level 2 as requested: the AUX proof was the step under test");
				fail("coldlight-level-2", 2u, 0, 0); return;
			}
			// 0.1.24, levels 3..5: pipe 0 raster / the main link / the plane, lit by us (dcn/navi48_coldlight.inc). Always a stop:
			// the activation on top of the re-created state is the next increment.
			{
				static char note[420];      // single flight: the late start runs once
				const uint32_t crc = n48dcn::coldLightRun(gS3LightLevel, note, sizeof note);
				setProperty("Navi48,ColdLightPipe", note);
				setProperty("Navi48,ColdLightStop", crc ? "levels 3..5: the cold light stopped with an error (Navi48,ColdLightPipe)" : "levels 3..5: stopped after the requested level, as planned");
				if (crc != 0u || gS3LightLevel <= 5u) {
					N48LOG("coldlight: STOPPED after level %u (result %u)", gS3LightLevel, crc);
					fail("coldlight-level-3-5", gS3LightLevel, crc, 0); return;
				}
				// 0.1.24, levels 6 / 7: pipe 0 is the firmware's pipe again: the native activation below runs UNCHANGED on top of it
				// (second DisplayPort link, plane, publication, Metal nub, adoption). Level 6 keeps the boot-rate round off (60 Hz),
				// level 7 lets it take the main display to 160 Hz as at a cold boot.
				const uint32_t g = n48dcn::coldLightGoldenRetake();
				setProperty("Navi48,ColdLightStop", gS3LightLevel == 6u ? "level 6: the cold light lit pipe 0; the native activation continues on top of it, boot rates off"
				                                                         : "level 7: the cold light lit pipe 0; the native activation and the boot-rate round continue on top of it");
				N48LOG("coldlight: level %u: pipe 0 re-created, golden copies again (%u): continuing into the native activation%s", gS3LightLevel, g, gS3LightLevel == 6u ? " with the boot-rate round OFF" : " and the boot-rate round");
			}
		}
		// 882 (route J stage 2b): beside a foreign main display the clock floor comes BEFORE the second link (881 ran it after: T3, 12 Nov, held at
		// 750 MHz), so that the second display can come up at ITS preferred timing - with the trial switch NVRAM navi48-foreign-pref=1 and only
		// when the floor is really held. Otherwise the typed 1080p60 base of 879 stays. One mode either way.
		if (foreign && nb_switch_on("navi48-foreign-clk")) {      // on unless set to 0 (a trial switch until 10 Dec 2026)
			char fc[224];
			const uint32_t frc = n48dcn::foreignClockRun(false, fc, sizeof(fc));
			setProperty("Navi48,ForeignClock", fc[0] ? fc : "not run");
			N48LOG("native-boot: foreign clock floor (before the second link) rc %u after %llu ms: %s", frc, ms(), fc);
			if (frc == 0u && nb_switch_on("navi48-foreign-pref")) {
				n48dcn::dp2SetBaseVic(0u);
				setProperty("Navi48,NativeBootSecondBase", (uint64_t)0u, 32);
				setProperty("Navi48,NativeBootMain", "foreign + second (preferred timing)");
				N48LOG("native-boot: the clock floor is held: the second display comes up at its EDID preferred timing");
			}
		}
		Navi48Dp2Report *lr = IONew(Navi48Dp2Report, 1);
		if (!lr) { fail("dp2-link", 0, 0, 0); return; }
		// hp1: the idle slot has no link to train (op UPIDLE); with a display it is `up`, as before
		const uint32_t lbad = dp2Idle ? n48dcn::dp2(N48DP2_OP_UPIDLE, N48DP2_MAGIC, lr, bringupContext()) : n48dcn::dp2(N48DP2_OP_UP, N48DP2_MAGIC, lr, bringupContext());
		{   // 873 (S3c step 3): what `up` decided about the base timing, readable without the driver log: "<w>x<h> <kHz> kHz, source <0..3>, verdict <BaseWhy>, <n> model fields"
			uint32_t bi[6] = { 0, 0, 0, 0, 0, 0 }; char bs[96];
			n48dcn::dp2BaseInfo(bi);
			snprintf(bs, sizeof bs, "%ux%u %u kHz, source %u, verdict %u, %u model fields", bi[0], bi[1], bi[2], bi[3], bi[4], bi[5]);
			setProperty("Navi48,NativeBootSecondGeometry", bs);
		}
		const uint32_t lrc = lr->rc, lstage = lr->stage, lreason = lr->reason;
		IODelete(lr, Navi48Dp2Report, 1);
		if (lbad || lrc != 0u) { fail("dp2-link", lstage, lrc, lreason); return; }
		N48LOG("native-boot: second DisplayPort link up after %llu ms", ms());
		decide4k();
		static const struct { uint32_t action; uint64_t arg; const char *name; } seq2[] = {
			{ 98, 0x108, "dp2-plane" }, { 98, 0x109, "dp2-show" }, { 98, 0x10b, "dp2-crc" }, { 98, 0x10e, "dp2-fbhold" }, { 105, 0x1, "dp2-fbpublish" } };
		for (const auto &s : seq2) {
			const IOReturn kr = accelExperiment(s.action, nullptr, nullptr, nullptr, x, s.arg);
			if (kr != kIOReturnSuccess || !verb_ok(s.action)) {
				// 878: the register and value the verb stopped at (v[3]: precheck / gate register, its value) - "failed:dp2-show" alone did not say which gate (12 Nov)
				char det[128];
				snprintf(det, sizeof(det), "%s: v0=%#llx v1=%#llx v2=%#llx v3=%#llx", s.name, (unsigned long long)x[0], (unsigned long long)x[1], (unsigned long long)x[2], (unsigned long long)x[3]);
				setProperty("Navi48,NativeBootDetail", det);
				N48LOG("native-boot: %s", det);
				fail(s.name, s.action, (unsigned long long)kr, x[0]); return;
			}
			IOSleep(100);
		}
		N48LOG("native-boot: second DisplayPort display prepared and published after %llu ms", ms());
		IOService *dnub = Navi48DisplayNub::published();
		bool dclient = false;
		for (unsigned i = 0; i < 80 && dnub; ++i) { if ((dclient = dnub->getClient() != nullptr)) break; IOSleep(100); }
		if (!dclient) { fail("display-nub-client", dnub != nullptr, 0, 0); return; }
		// (third display, stage 1) the boot HDMI stage on top of the live second DisplayPort display. Its status pages are reads and its first
		// verb refuses before writing: a refusal there leaves two displays, unchanged. A stop after a change leaves pipe 2 without a framebuffer (two
		// displays adopted, the main rate round not armed). Once the nub exists there is no way back this boot: its framebuffer must attach.
		if (hdmi3 && dp2) {
			const char *stop = nullptr; uint64_t sv = 0; bool changed = false;
			static const uint64_t pages3[3] = { 0x204ull, 0x205ull, 0x206ull };
			for (uint64_t page : pages3) {
				const IOReturn kr = accelExperiment(98, nullptr, nullptr, nullptr, x, page);
				if (kr != kIOReturnSuccess || !verb_ok(98)) { stop = "status page"; sv = x[0]; break; }
			}
			bool published3 = false;
			for (size_t i = 0; !stop && i < sizeof(seq) / sizeof(seq[0]); ++i) {
				const auto &s = seq[i];
				if (i != 0) changed = true;
				bool ok = false;
				if (s.action == 95) {      // The firmware commands go through the second-display engine's sender (verb 95 is the pre-OS ring protocol only: status 22 under the loaded DAL firmware)
					Navi48Dp2Report *tr = IONew(Navi48Dp2Report, 1);
					if (!tr) { stop = s.name; sv = 0xffull; break; }
					const uint32_t bad = n48dcn::dp2ThirdTemplate((uint32_t)(s.arg >> 32), tr, bringupContext());
					ok = !bad && tr->rc == 0u;
					x[0] = (uint64_t)tr->rc | ((uint64_t)tr->reason << 8) | ((uint64_t)tr->stage << 16) | ((uint64_t)tr->value << 32);
					if (i == 0 && tr->commands != 0u) changed = true;
					IODelete(tr, Navi48Dp2Report, 1);
				} else {
					const IOReturn kr = accelExperiment(s.action, nullptr, nullptr, nullptr, x, s.arg);
					ok = kr == kIOReturnSuccess && verb_ok(s.action);
				}
				if (i == 0 && ok) changed = true;
				if (!ok) { stop = s.name; sv = x[0]; break; }
				if (s.action == 105) published3 = true;
				IOSleep(100);
			}
			char t3[200];
			if (!stop && published3) {
				IOService *n3 = Navi48DisplayNub::published();      // slot 0 first: display index 1, the HDMI display's nub
				bool c3 = false;
				for (unsigned i = 0; i < 80 && n3; ++i) { if ((c3 = n3->getClient() != nullptr)) break; IOSleep(100); }
				if (!c3) { setProperty("Navi48,ThirdDisplay", "published, but no framebuffer attached to its nub: the activation stops (unplug the HDMI monitor and restart)"); fail("display-nub-client-3", n3 != nullptr, 0, 0); return; }
				third = 1u; displays = 3u;
				setProperty("Navi48,NativeBootDisplays", displays, 32);
				snprintf(t3, sizeof t3, "lit: HDMI on pipe 2 at 1920x1080@60, display index 1, after %llu ms (the main display's rate round is not armed with three displays)", ms());
				N48LOG("native-boot: THIRD display (HDMI, pipe 2) prepared and published after %llu ms", ms());
			} else {
				third = changed ? 2u : 0u;
				snprintf(t3, sizeof t3, "not lit: stopped at %s (%#llx), %s", stop ? stop : "?", (unsigned long long)sv, changed ? "after a change to pipe 2: two displays, the main rate round is not armed this boot" : "nothing changed: two displays as before");
				N48LOG("native-boot: third display %s", t3);
			}
			setProperty("Navi48,ThirdDisplay", t3);
		}
	} else mutated = true;   // 850: with one display the first changing step is the Metal nub below; from here on a stop is a "failed", not a "skipped"

	// 880 (route J stage 2a, amd/n48_foreign_clock_pure.h): beside a foreign main display, the DISPCLK / DPPCLK floor of 720 MHz through the
	// owned pre-desktop chain. Here: before the Metal nub and the restart window (the firmware stops answering clock messages after the
	// native WindowServer start). Trial switch NVRAM navi48-foreign-clk=1. Whatever it ends in, the boot goes on (the displays keep their modes).
	if (foreign && !dp2 && nb_switch_on("navi48-foreign-clk")) {      // 882: with a second display it ran before the second link (above)
		(void)n48dcn::bind(this);
		char fc[224];
		const uint32_t frc = n48dcn::foreignClockRun(false, fc, sizeof(fc));
		setProperty("Navi48,ForeignClock", fc[0] ? fc : "not run");
		N48LOG("native-boot: foreign clock floor rc %u after %llu ms: %s", frc, ms(), fc);
	}

	// 4. the Metal nub; the accelerator must attach.
	// 847: the publication's gate wants a native session with its Hello done (n48metal::publish_verdict: hello, then the S1b result).
	// The service's helper opens the native user client, says Hello (selector 0), reads the info (selector 1), publishes (19) and
	// closes. 846 published without a session and was refused (kIOReturnNotReady). The same four steps, in the kernel:
	amdgpu::BringupContext *bctx = bringupContext();
	amdgpu::N1cRef nref {};
	const IOReturn orc = bctx ? amdgpu::n1c_open(*bctx, false, &nref) : kIOReturnNotReady;
	if (orc != kIOReturnSuccess) { fail("native-open", 0, (unsigned long long)orc, 0); return; }
	uint64_t hello[4] = {};
	const IOReturn hrc = amdgpu::n1c_hello(nref, N48N_ABI_VERSION, 0, hello);
	if (hrc != kIOReturnSuccess) { amdgpu::n1c_close(nref, "native-boot (hello refused)"); fail("native-hello", 0, (unsigned long long)hrc, hello[0]); return; }
	n48n_info ninfo;
	(void)amdgpu::n1c_query_info(nref, &ninfo);
	uint64_t pub[4] = {};
	const IOReturn pr = Navi48MetalNub::selectorPublish(this, 0, pub);
	amdgpu::n1c_close(nref, "native-boot");      // the helper closes right after the publication, too
	if (pr != kIOReturnSuccess || pub[0] != 1) { fail("metal-nub", 0, (unsigned long long)pr, pub[0]); return; }
	IOService *mnub = Navi48MetalNub::published();
	bool mclient = false;
	for (unsigned i = 0; i < 80 && mnub; ++i) { if ((mclient = mnub->getClient() != nullptr)) break; IOSleep(100); }
	if (!mclient) { fail("accelerator", mnub != nullptr, 0, 0); return; }
	(void)mnub->waitQuiet(5ull * 1000000000ull);
	N48LOG("native-boot: Metal nub published, accelerator attached after %llu ms", ms());

	// 5. adopt, AGDC, framebuffer name, arm: the same result checks as the service
	auto verb = [&](uint32_t action, uint64_t arg) { for (auto &v : x) v = 0; return accelExperiment(action, nullptr, nullptr, nullptr, x, arg) == kIOReturnSuccess; };
	bool adopted = false;
	for (unsigned i = 0; i < 20 && !adopted; ++i) {       // the accelerator's own start may still be finishing: "no accelerator / busy" is retried for 2 s
		if (verb(83, 0) && x[0] == 0 && (x[1] & 13) == 13 && x[2] != 0 && x[3] == displays && x[7] == displays && x[12] == displays && (x[9] & 15) == 11 && !(x[9] & 64)) adopted = true;
		else IOSleep(100);
	}
	if (!adopted) { fail("adopt", 83, x[0], x[3] | (x[9] << 16)); return; }
	if (!verb(88, 1) || !(x[0] == 0 || x[0] == 12) || (x[1] & 3) != 3 || x[2] == 0) { fail("agdc", 88, x[0], x[1]); return; }
	if (!verb(78, 1) || x[0] != 1 || !(x[1] == 0 || x[1] == 9) || x[2] < 1 || x[2] > 7 || x[6] != 0x34414e4452444d41ull) { fail("fbname", 78, x[0], x[6]); return; }
	if (!nb_marker_create()) { fail("marker", 0, 0, 0); return; }
	if (!verb(84, 1) || x[0] != 0 || (x[1] & 15) != 15 || (x[1] & 64) || x[2] != 1 || (x[5] & 13) != 13 || x[6] == 0) { fail("arm", 84, x[0], x[1]); return; }
	// 849: WindowServer's start opens a GPU client, closes it and opens the real one (848 trial boot: session 2 opened and closed, session 3
	// stayed). A WindowServer client close while armed is the auto-disarm rule (K1): the pipes were disarmed seconds after this activation,
	// the picture kept working through the GPU-composited scanout, but no vblank stamps were written any more ("pipe not armed") and macOS
	// paced both displays at its 30 Hz fallback. The service's flow has the same close inside its operator restart window (verb 90), which
	// tolerates every WindowServer client close for 15 s. The same window here, right after the arm (the service's result check). A refusal
	// is not fatal for the desktop (it is 848's state), so it is recorded and the activation still counts.
	if (!verb(90, 0) || x[0] != 0 || x[1] != 1 || x[2] == 0 || x[2] > 15000 || x[7] != 1 || x[8] != 0) {
		snprintf(bootNote, sizeof(bootNote), "restart-window refused v0=%#llx v1=%#llx v7=%#llx: the first WindowServer client close will disarm the pipes", (unsigned long long)x[0], (unsigned long long)x[1], (unsigned long long)x[7]);
		setProperty("Navi48,NativeBootNote", bootNote);
		N48LOG("native-boot: %s", bootNote);
	}
	setProperty("Navi48,NativeBoot", "active");
	setProperty("Navi48,NativeBootMs", static_cast<uint64_t>(ms()), 32);
	// 851 (N3): the rates come from the driver too. Nothing is started here: the reconciler's deferred call looks twice a second
	// and starts the first transition when macOS has selected a high rate and the engine's own plan shows the ready boot state.
	n48dcn::dpSetOneDisplay(!hdmi);   // 852 (H2); 0.1.156: unchanged with the third display (stage 1): no rate round is armed there, the second display's and the video paths keep today's layout: without the HDMI display the transition engines' second-display (pipe 2) parts are vacuous (858: also in the DisplayPort layout)
	// 858: with the second DisplayPort display the 4K stays at 60 Hz (pipe 1 holds detile buffer the high-rate profiles take; the rounds refuse)
	// 859 (C3 M-D): the rate engines know that pipe 1 is the second display (its three "unused pipe" rows are vacuous), so the 4K's rates work
	// in this layout too. For the engines this is the no-HDMI case: armed with 1 (the plan's HDMI rows do not exist).
	n48dcn::dpSetSecondPipe1(dp2 || hdmic);   // The HDMI monitor on PHY C also sits on pipe 1
	// Option 4, stage 5 (dcn/navi48_dp2_engine_rows_pure.h n48e2r::boot): a foreign DisplayPort main display on connector 1 and the qualified 4K
	// as the second DisplayPort display. With NVRAM / boot-arg navi48-4k2=1 the 4K engine is taken to the second display: its view goes on
	// (nothing is written), the second display lists 120 / 144 / 160 Hz, and the boot's first transition is armed below. Anything else: as before.
	if (!decided4k) decide4k();      // no second DisplayPort display was lit: the decision is still told (off, and why)
	if (foreign) setProperty("Navi48,BootRates", "unsupported: the main display is not the qualified one (its firmware mode stays)");
	// The main monitor's own rates are a trial switch again, NVRAM navi48-mainrates=1 (the same switch RDNA4FB reads: without it
	// the framebuffer driver refuses the list anyway). 0.1.93 turned the kernel half on by default on the RX 9060 XT desktop step and
	// panicked there with one monitor (register read before the display layer was bound, 3 Dec 2026).
	// ON by default on every RDNA4 card (RDNA4FB 0.0.46 the same): a monitor the rate engines are not qualified on listed ONE mode
	// (an XFX RX 9070 XT with an LG 2560 x 1440 144 Hz monitor, 4 Dec 2026: no refresh rate menu at all). The engine ran on a tester's RX 9060 XT
	// since 0.1.94 (60 <-> 75 Hz). NVRAM navi48-nomainrates=1 = off (the name RDNA4FB reads too); navi48-mainrates=1 still means on.
	const bool mainRates = nb_nvram_u32("navi48-nomainrates") != 1u || nb_nvram_u32("navi48-mainrates") == 1u;
	if (foreign && !mainRates) setProperty("Navi48,MainRates", "off (NVRAM navi48-nomainrates=1)");
	if (foreign && mainRates && mainHdmi) setProperty("Navi48,MainRates", "off: the main display is an HDMI monitor (its firmware mode stays; the rate list drives a DisplayPort link)");
	if (n48mainhdmi::main_rates(foreign, mainRates, mainHdmi) && pci) {      // (global monitor modes) the foreign monitor's own rates (Navi48MainRates.h)
		uint8_t *ed = (uint8_t *)IOMalloc(1024);
		if (ed) {
			// The COMPLETE EDID (RDNA4FB 0.0.48 "<key>-Full"). The base block alone has the monitor's first timings only: a monitor whose
			// high rates are detailed timings of the extension listed ONE mode (GB-2717FF alone on DisplayPort, 4 Dec 2026: "1 mode(s) ... from the EDID").
			// RDNA4FB publishes it right after the base block; an EDID with extensions is waited for briefly, an older RDNA4FB leaves the base block.
			uint32_t n = nb_framebuffer_edid(pci, amdgpu::dp_edid_key(), ed, 1024u);
			const uint32_t baseLen = n;
			if (n >= 128u && ed[126] != 0u) {
				char fullKey[48]; snprintf(fullKey, sizeof(fullKey), "%s-Full", amdgpu::dp_edid_key());
				uint8_t *full = (uint8_t *)IOMalloc(1024);
				if (full) {
					uint32_t fn = 0;
					for (unsigned i = 0; i < 10 && (fn = nb_framebuffer_edid(pci, fullKey, full, 1024u)) < 256u; ++i) IOSleep(100);
					if (fn >= 256u && (fn % 128u) == 0u && memcmp(full, ed, 128) == 0) { memcpy(ed, full, fn); n = fn; }
					IOFree(full, 1024);
				}
			}
			N48LOG("native-boot: main display EDID: %u byte(s) (%u extension block(s) announced, base block %u byte(s))%s", n, n >= 128u ? ed[126] : 0u, baseLen,
			       (n >= 128u && ed[126] != 0u && n < 256u) ? "; the extension was not published: only the base block's timings can be listed" : "");
			n48dcn::mainRatesSetLower(nb_nvram_u32("navi48-mainnodepth") != 1u);      // Rates the link carries only at 8 bpc (NVRAM navi48-mainnodepth=1 = not listed)
			(void)n48dcn::bind(this);   // The display layer first (with one monitor nothing had bound it here: null read = panic in 0.1.93)
			const uint32_t mr = n48dcn::mainRatesInit(ed, n);
			N48LOG("native-boot: main display rates (%s): %s (rc %u)", "default on", mr == 0u ? "the monitor's own modes are offered" : "not started", mr);
			IOFree(ed, 1024);
		}
	}      // 879: not "off": the rate service then stands down (worker.py kernel_rates) instead of trying its own transition
	else if (mainHdmi) { }      // An HDMI main display: nothing to arm (Navi48,BootRates says "unsupported", Navi48,MainRates says why)
	else if (third != 0u) setProperty("Navi48,BootRates", third == 1u ? "not armed: three displays (stage 1: no three-pipe rate profile yet; the main display keeps its firmware mode)" : "not armed: the third display's stage stopped after a change to pipe 2");
	else if (nb_rates_on() && gS3LightLevel != 6u) n48dcn::dpWantBootArm(hdmi ? 2u : 1u);      // Cold light level 6 = the activation at 60 Hz only
	else setProperty("Navi48,BootRates", gS3LightLevel == 6u ? "off (cold light level 6)" : "off");
	// Option 4, stage 5: the 4K engine serves the second display: the want tick reads the second display's selection and starts the boot's
	// first transition itself (one attempt per boot, only when the engine's read-only plan shows the ready boot state through the view).
	if (second4k) n48dcn::dpWantBootArm(1u);
	n48dcn::vrrArm();      // Variable refresh on every DisplayPort monitor that announces it (navi48_vrr_tick.inc)
	N48LOG("native-boot: ACTIVE after %llu ms: %llu display pipe(s) adopted and armed before WindowServer's first display configuration", ms(), (unsigned long long)displays);
	if (gS3Resume) s3ResumeArm();      // NVRAM navi48-s3=1: this boot may sleep; the driver brings the card back itself (s3_resume.inc)
}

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

// Normal IOService termination defers completion while the HDMI executor owns
// mappings. This is deliberately dormant: no qualified hardware Ops register.
bool Navi48Bringup::configureHdmiWorker(void *context, const n48hdmiworker::Ops &ops) {
	if (hdmiLifetimeHeld || hdmiTerminationCall || !getProvider()) return false;
	hdmiTerminationCall = thread_call_allocate_with_options(finishHdmiTermination,
	    this, THREAD_CALL_PRIORITY_KERNEL, THREAD_CALL_OPTIONS_ONCE);
	if (!hdmiTerminationCall) return false;
	if (!hdmiWorker.init(context, ops)) {
		thread_call_free(hdmiTerminationCall); hdmiTerminationCall = nullptr;
		return false;
	}
	// Prevent freeing service/provider/context while recovery is outstanding.
	// A failed recovery deliberately retains these until reboot.
	hdmiProvider = getProvider(); hdmiProvider->retain(); retain();
	hdmiLifetimeHeld = true;
	return true;
}

bool Navi48Bringup::willTerminate(IOService *provider, IOOptionBits options) {
// VCN43-BEGIN
	if(n48vcnrt::enabled()&&!n48vcnrt::close())return false;
// VCN43-END
    if(gBringup.dev)n48dm::observe_close({reinterpret_cast<uintptr_t>(gBringup.dev),__atomic_load_n(&gBringup.dev->smuMetrics.generation,__ATOMIC_ACQUIRE)});
	if (!clockCaptureGate.closeForTeardown()) return false;
	if (amdgpu::smu_early_uclk_attempted()) {
		N48LOG("EARLY-UCLK termination refused: diagnostic claim retained until reboot");
		return false;
	}
	n48dcn::scanDpHoldClose();
	if (n48dcn::scanDpHoldBlocksStop()) return false;
	n48dcn::hdmiTrialClose();
	if (n48dcn::hdmiTrialBlocksStop()) return false;
	hdmiWorker.request_shutdown();
	return super::willTerminate(provider, options);
}

bool Navi48Bringup::didTerminate(IOService *provider, IOOptionBits options, bool *defer) {
// VCN43-BEGIN
	if(n48vcnrt::enabled()&&!n48vcnrt::close()){if(defer)*defer=true;return true;}
// VCN43-END
	if (!clockCaptureGate.closeForTeardown()) { if (defer) *defer = true; return true; }
	if (!hdmiWorker.initialized()) return super::didTerminate(provider, options, defer);
	// Never wait for hardware under IOKit's termination/arbitration locks.
	// This service does not open its provider; use the documented defer path.
	*defer = true;
	hdmiWorker.request_shutdown();
	if (__sync_bool_compare_and_swap(&hdmiTerminationQueued, 0u, 1u)) {
		hdmiTerminationOptions = options;
		retain(); // callback may synchronously trigger stop and release lifetime hold
		thread_call_enter(hdmiTerminationCall);
	}
	return true;
}

void Navi48Bringup::finishHdmiTermination(void *p, void *) {
	auto *self = static_cast<Navi48Bringup *>(p);
	if (self->hdmiWorker.drain_shutdown(10000)) {
		bool deferred = false;
		self->super::didTerminate(self->hdmiProvider, self->hdmiTerminationOptions, &deferred);
	} else {
		N48LOG("HDMI termination deferred: verified 60 Hz recovery incomplete; resources retained");
	}
	self->release(); // last access; normal stop may already have run
}

void Navi48Bringup::stop(IOService *provider) {
	s3Teardown();               // No sleep / wake message may reach this object past this point
	amdgpu::idle_poke_stop();   // 900: no tick may touch the device past this point
// VCN43-BEGIN
	if(n48vcnrt::enabled()&&!n48vcnrt::close())return;
// VCN43-END
    if(gBringup.dev)n48dm::observe_close({reinterpret_cast<uintptr_t>(gBringup.dev),__atomic_load_n(&gBringup.dev->smuMetrics.generation,__ATOMIC_ACQUIRE)});
	if (!clockCaptureGate.closeForTeardown()) {
		N48LOG("clock capture: diagnostic lifetime retained until reboot"); return;
	}
	if (amdgpu::smu_early_uclk_attempted()) {
		N48LOG("EARLY-UCLK stop refused: diagnostic claim and mappings retained until reboot");
		return;
	}
	n48dcn::vrrClose();
	n48dcn::dpWantClose();   // (A1b) no reconciler tick may run past this point
	n48dcn::mainRatesClose();
	n48dcn::scanDpHoldClose();
	if (n48dcn::scanDpHoldBlocksStop()) { N48LOG("DP stop refused: transaction buffers and mappings retained"); return; }
	n48dcn::hdmiTrialClose();
	if (n48dcn::hdmiTrialBlocksStop()) { N48LOG("HDMI144: stop refused after no-restore trial; mappings retained"); return; }
	// Normal termination reaches here only after the deferred join. Refuse local
	// teardown on any bypass; this does not make forced provider removal safe.
	if (hdmiWorker.initialized() && !hdmiWorker.fini()) {
		N48LOG("HDMI stop refused: executor/recovery unresolved; mappings retained");
		return;
	}
	// Join all source-controlled callbacks before teardown or any mapping free.
	// Ordinary lifecycle close joins; recursive stop from a callback refuses.
	if (!amdgpu::ih_close(gBringup.ih)) {
		N48LOG("stop refused: IH callbacks active; resources retained");
		return;
	}
	disarmInterrupts();
	// : never leave a patched className behind in a kext that is going away.
	n48fbname::restore_on_unload();
	// (native S2a) the console plane back and every scanout watchdog thread finished BEFORE anything is unmapped (both need the registers).
	n48dcn::scanShutdown();
	// (milestone #9) a published Metal nub (and the aux accelerator under it) goes before the GPU state does. No-op unless the nub was published.
	Navi48DisplayNub::shutdown();      // The framebuffer's nub first (no-op when never published)
	Navi48MetalNub::shutdown();
	// Quiesce the GPU before any of its memory goes away: a mapped MES queue
	// or a running CP would keep fetching from buffers IOFree is about to
	// reclaim. No-op if the ladder never ran.
	amdgpu::bringup_teardown(gBringup);
	if (bar2Map) { bar2Map->release(); bar2Map = nullptr; dev.bar2 = nullptr; dev.bar2Size = 0; }
	unmapVramAperture();
	unmapRegisters();
	super::stop(provider);
	if (hdmiLifetimeHeld) {
		hdmiLifetimeHeld = false;
		IOService *heldProvider = hdmiProvider; hdmiProvider = nullptr;
		heldProvider->release();
		release(); // last access: drop the startup lifetime hold
	}
}

void Navi48Bringup::free() {
	// thread_call_free is documented safe from its own running callback.
	// Lifetime hold prevents free while the HDMI worker still needs recovery.
	if (hdmiTerminationCall) { thread_call_free(hdmiTerminationCall); hdmiTerminationCall = nullptr; }
	if (onDieDisc) { IOFree(onDieDisc, n48::kDiscTmrSize); onDieDisc = nullptr; }
	super::free();
}

// ---- roadmap-4k160 D2: manual PSP LOAD_IP_FW of the DAL DMCUB firmware (see Navi48DmubPsp.h) ----
#include "Navi48DmubPsp.h"
#include "dcn41_dmub_boot.h"
#include "dcn/navi48_dmub_mode.h"
extern "C" {
extern const uint8_t fw_dcn_4_0_1_dmcub[];
extern const size_t  fw_dcn_4_0_1_dmcub_size;
}
static uint32_t gDmubPspRan = 0;              // 0 fresh, 1 running, 2 cached
static Navi48DmubPspReport gDmubPspCached{};
static void dmub_psp_snap(Navi48DmubSnap &s){
 // Read-only, the same registers the D1 census read (absolute dwords, DCN BASE_IDX 2 = 0x34c0).
 static const uint32_t a[15]={0x36b6u,0x36c0u,0x368eu,0x36a3u,0x36aau,0x3697u,0x3696u,0x367bu,
                              0x3656u,0x3675u,0x366du,0x368cu,0x36bau,0x368du,0x36bdu};
 uint32_t *o=&s.cntl; s={};
 if(!gBringup.dev||!gBringup.dev->rmmio)return;
 for(unsigned i=0;i<15;i++)o[i]=amdgpu::RREG32(*gBringup.dev,a[i]);
 s.valid=1;
}
static void dmub_psp_log_snap(const char*tag,const Navi48DmubSnap&s){
 N48LOG("DMUB PSP %s: valid %u CNTL %#x CNTL2 %#x SEC_CNTL %#x SCRATCH0 %#x SCRATCH7 %#x INBOX1 r/w %#x/%#x CW3_OFF %#x REGION4_OFF %#x CW0 off/top %#x/%#x faults if/ua/dw %#x/%#x/%#x timer %#x",
  tag,s.valid,s.cntl,s.cntl2,s.secCntl,s.scratch0,s.scratch7,s.inbox1Rptr,s.inbox1Wptr,s.cw3Offset,s.region4Offset,
  s.cw0Offset,s.cw0Top,s.instFetchFault,s.undefinedFault,s.dataWriteFault,s.timer);
}
bool navi48_dmub_psp_load(uint32_t op,uint64_t magic,Navi48DmubPspReport*out){
 if(!out)return false;
 if(op==0){
  if(__atomic_load_n(&gDmubPspRan,__ATOMIC_ACQUIRE)==2u)*out=gDmubPspCached;
  else{*out={};out->version=1;out->size=sizeof(*out);out->rc=6;}
  out->op=0;return true;
 }
 *out={};out->version=1;out->size=sizeof(*out);out->op=op;
 if(op!=1||magic!=NAVI48_DMUB_PSP_LOAD_MAGIC){out->rc=1;return true;}
 uint32_t expected=0;
 if(!__atomic_compare_exchange_n(&gDmubPspRan,&expected,1u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)){
  if(expected==2u)*out=gDmubPspCached;else out->rc=6;
  out->op=1;return true;
 }
 auto&r=gDmubPspCached;r={};r.version=1;r.size=sizeof(r);r.op=1;
 auto finish=[&](uint32_t rc){r.rc=rc;
  N48LOG("DMUB PSP load: rc %u stage %u parse %u ucode %#x meta %#x image %u stage_ret %#x psp_ret %#x staged %#llx tmr %#llx load_us %llu",
   rc,r.stage,r.parseErr,r.ucodeVersion,r.metaFwVersion,r.imageSize,(unsigned)r.stageRet,(unsigned)r.pspRet,
   (unsigned long long)r.stagedMc,(unsigned long long)r.tmrAddr,(unsigned long long)(r.loadNs/1000u));
  dmub_psp_log_snap("before",r.before);dmub_psp_log_snap("after",r.after);dmub_psp_log_snap("later",r.later);
  *out=r;__atomic_store_n(&gDmubPspRan,2u,__ATOMIC_RELEASE);return true;};
 r.stage=1;
 if(!gBringup.dev||!gBringup.dev->rmmio||!gBringup.psp.sosAlive||!gBringup.psp.ringCreated||!gBringup.psp.tmrSetUp)return finish(2);
 // The PSP halts the pre-OS DMCUB (778 live). Hold the DMUB exclusively for the whole operation.
 if(!n48dcn::dmubExclusiveBegin())return finish(6);
 struct DmubRelease{~DmubRelease(){n48dcn::dmubExclusiveEnd();}}dmubRelease;
 r.stage=2;
// VCN45-BEGIN
 n48psp::Guard pspOwner(true);
 if(!pspOwner.held)return finish(6);
// VCN45-END
 dcn41_dmub_fw fw{};
 r.parseErr=(uint32_t)dcn41_dmub_fw_parse(fw_dcn_4_0_1_dmcub,fw_dcn_4_0_1_dmcub_size,&fw);
 if(r.parseErr!=DCN41_DMUB_BOOT_OK)return finish(3);
 r.ucodeVersion=fw.ucode_version;r.metaFwVersion=fw.meta_fw_version;r.imageSize=fw.psp_image_size;
 if(fw.ucode_version!=0x0a005000u||fw.psp_image_size!=368032u)return finish(3);
 dmub_psp_snap(r.before);
 r.stage=3;
 uint64_t mc=0;
 r.stageRet=(int32_t)amdgpu::psp_fw_buf_stage(*gBringup.dev,gBringup.psp,fw.psp_image,fw.psp_image_size,&mc);
 if(r.stageRet!=kIOReturnSuccess||!mc)return finish(4);
 r.stagedMc=mc;
 r.stage=4;
 // From here the pre-OS ring may be gone even if the PSP reports an error: no DMUB user until a proven D3.
 n48dcn::dmubSetMode(n48dmubmode::Replaced,0,0);
 const uint64_t t0=dp_snapshot_now_ns();
 r.pspRet=(int32_t)amdgpu::psp_load_ip_fw(*gBringup.dev,gBringup.psp,mc,fw.psp_image_size,51u /* GFX_FW_TYPE_DMUB */);
 r.loadNs=dp_snapshot_now_ns()-t0;
 r.tmrAddr=gBringup.psp.tmr_fw_addr_by_type[51];
 dmub_psp_snap(r.after);
 IOSleep(100);
 dmub_psp_snap(r.later);
 r.stage=5;
 return finish(r.pspRet==kIOReturnSuccess?0u:5u);
}

// ---- roadmap-4k160 D3: start the DAL DMCUB firmware (see Navi48DmubBoot.h) ----
#include "Navi48DmubBoot.h"
static uint32_t gDmubBootRan = 0;             // 0 fresh, 1 running, 2 cached
static Navi48DmubBootReport gDmubBootCached{};
static amdgpu::VRAMAllocation gDmubFb{};      // kept for the whole boot once allocated
namespace {
struct DmubIo { uint64_t barBase; };          // BAR0 byte offset of the FB region
bool dmubIoRead(void*,uint32_t a,uint32_t*v){ if(!gBringup.dev||!gBringup.dev->rmmio||(uint64_t)a*4u>=gBringup.dev->rmmioSize)return false;
 *v=amdgpu::RREG32(*gBringup.dev,a);return true;}
bool dmubIoWrite(void*,uint32_t a,uint32_t v){ if(!gBringup.dev||!gBringup.dev->rmmio||(uint64_t)a*4u>=gBringup.dev->rmmioSize)return false;
 amdgpu::WREG32(*gBringup.dev,a,v);return true;}
void dmubIoDelay(void*,uint32_t us){ IODelay(us); }
bool dmubIoGuard(void*){ return gBringup.dev&&gBringup.dev->rmmio; }
bool dmubIoCopy(void*c,uint32_t off,const void*src,uint32_t n){ auto*io=static_cast<DmubIo*>(c);
 if(!gBringup.dev||!gBringup.dev->bar0||io->barBase+off+n>gBringup.dev->bar0Size)return false;
 amdgpu::bar0_memcpy_to_vram(*gBringup.dev,io->barBase+off,src,n);amdgpu::amdgpu_hdp_flush(*gBringup.dev);return true;}
bool dmubIoZero(void*c,uint32_t off,uint32_t n){ auto*io=static_cast<DmubIo*>(c);
 if(!gBringup.dev||!gBringup.dev->bar0||io->barBase+off+n>gBringup.dev->bar0Size||(off|n)&3u)return false;
 volatile uint32_t*d=reinterpret_cast<volatile uint32_t*>(gBringup.dev->bar0+io->barBase+off);
 for(uint32_t i=0;i<n/4u;i++)d[i]=0;OSSynchronizeIO();amdgpu::storeFence();/* 0.1.3 review: OSSynchronizeIO is empty on x86 and the stores are write-combined now */amdgpu::amdgpu_hdp_flush(*gBringup.dev);return true;}
// Pre-OS VBIOS window (CW3): MC from OFFSET/OFFSET_HIGH, size TOP-BASE+1. Read through MM_INDEX (top-of-VRAM, not BAR0).
bool dmubReadVbios(Navi48DmubBootReport&r,uint8_t*buf,uint32_t cap){
 auto&d=*gBringup.dev;
 const uint64_t mc=((uint64_t)amdgpu::RREG32(d,0x367cu)<<32)|amdgpu::RREG32(d,0x367bu);
 const uint32_t base=amdgpu::RREG32(d,0x3668u),top=amdgpu::RREG32(d,0x3670u);
 if(!(top&0x80000000u)||(top&0x1fffffffu)<base)return false;
 const uint32_t size=(top&0x1fffffffu)-base+1u;
 r.vbiosSrcMc=mc;r.vbiosSize=size;
 if(size<0x1000u||size>cap||(size&3u)||mc<gBringup.gmc.vram_start||mc+size>gBringup.gmc.vram_start+d.vramSizeBytes)return false;
 const uint64_t off=mc-gBringup.gmc.vram_start;
 const uint64_t t0=dp_snapshot_now_ns();
 for(uint32_t i=0;i<size/4u;i++){uint32_t v=amdgpu::RVRAM32_via_mm(d,off+i*4ull);memcpy(buf+i*4u,&v,4);}
 r.readNs=dp_snapshot_now_ns()-t0;
 memcpy(&r.vbiosSig,buf,4);
 const uint32_t len=(uint32_t)buf[2]*512u;r.vbiosImageLen=len;
 const uint32_t atom=(uint32_t)buf[0x48]|((uint32_t)buf[0x49]<<8);r.vbiosAtomOff=atom;
 if(atom+8u<=size)memcpy(&r.vbiosAtomSig,buf+atom+4u,4);
 uint8_t sum=0;for(uint32_t i=0;i<len&&i<size;i++)sum=(uint8_t)(sum+buf[i]);r.vbiosSum=sum;
 // 0x55 0xAA, an image length inside the window, and the AtomBIOS ROM header signature "ATOM"
 return buf[0]==0x55u&&buf[1]==0xAAu&&len&&len<=size&&atom+8u<=size&&memcmp(buf+atom+4u,"ATOM",4)==0;
}
}
bool navi48_dmub_boot(uint32_t op,uint64_t magic,Navi48DmubBootReport*out){
 if(!out)return false;
 if(op==0){
  if(__atomic_load_n(&gDmubBootRan,__ATOMIC_ACQUIRE)==2u)*out=gDmubBootCached;
  else{*out={};out->version=1;out->size=sizeof(*out);out->rc=6;}
  out->op=0;return true;
 }
 *out={};out->version=1;out->size=sizeof(*out);out->op=op;
 if((op!=1&&op!=2)||magic!=NAVI48_DMUB_BOOT_MAGIC){out->rc=1;return true;}
 if(op==1){
  uint32_t expected=0;
  if(!__atomic_compare_exchange_n(&gDmubBootRan,&expected,1u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)){
   if(expected==2u)*out=gDmubBootCached;else out->rc=6;
   out->op=1;return true;
  }
 }
 static Navi48DmubBootReport plan;Navi48DmubBootReport&r=(op==1)?gDmubBootCached:plan;
 r={};r.version=1;r.size=sizeof(r);r.op=op;
 uint8_t*vb=nullptr;const uint32_t vbCap=1u<<20;
 auto finish=[&](uint32_t rc){r.rc=rc;
  N48LOG("DMUB boot op %u: rc %u stage %u parse %u layout %u boot %u step %u w/r %u/%u stop %u/%u running %u/%u autoload %u scratch0 %#x fb %#llx size %u vbios %#llx size %u len %u sig %#x atom %#x/%#x sum %u read_us %llu boot_us %llu caps rptr %#x hdr %#x polls %u",
   op,rc,r.stage,r.parseErr,r.layoutErr,r.bootErr,r.bootStep,r.bootWrites,r.bootReads,r.stopPolls0,r.stopPolls1,r.wasRunning0,r.wasRunning1,
   r.autoloadPolls,r.scratch0Final,(unsigned long long)r.fbMc,r.fbSize,(unsigned long long)r.vbiosSrcMc,r.vbiosSize,r.vbiosImageLen,r.vbiosSig,
   r.vbiosAtomOff,r.vbiosAtomSig,r.vbiosSum,(unsigned long long)(r.readNs/1000u),(unsigned long long)(r.bootNs/1000u),r.capsRptr,r.capsHeaderBack,r.capsPolls);
  dmub_psp_log_snap("boot-before",r.before);dmub_psp_log_snap("boot-after",r.after);
  if(vb)IOFree(vb,vbCap);
  *out=r;if(op==1)__atomic_store_n(&gDmubBootRan,2u,__ATOMIC_RELEASE);return true;};
 r.stage=1;
 if(!gBringup.dev||!gBringup.dev->rmmio||!gBringup.dev->bar0||!gBringup.gmc.inited||!gBringup.gmc.vram_alloc.is_inited())return finish(2);
 if(op==1&&!(__atomic_load_n(&gDmubPspRan,__ATOMIC_ACQUIRE)==2u&&gDmubPspCached.rc==0))return finish(3);
 r.stage=2;
 dcn41_dmub_fw fw{};dcn41_dmub_layout lay{};
 r.parseErr=(uint32_t)dcn41_dmub_fw_parse(fw_dcn_4_0_1_dmcub,fw_dcn_4_0_1_dmcub_size,&fw);
 if(r.parseErr)return finish(4);
 r.stage=3;
 vb=static_cast<uint8_t*>(IOMalloc(vbCap));if(!vb)return finish(2);
 dmub_psp_snap(r.before);
 {   // The VBIOS window from the boot capture when it holds one (after S3 the firmware's CW3 window is gone); else from CW3 as before, and that copy is kept
  auto&st=n48bootcap::gStore;
  if(st.vbios&&st.vbiosSize&&st.vbiosSize<=vbCap){
   memcpy(vb,st.vbios,st.vbiosSize);r.vbiosSrcMc=0;r.vbiosSize=st.vbiosSize;r.vbiosImageLen=st.vbiosLen;memcpy(&r.vbiosSig,vb,4);
   const uint32_t atom=(uint32_t)vb[0x48]|((uint32_t)vb[0x49]<<8);r.vbiosAtomOff=atom;if(atom+8u<=st.vbiosSize)memcpy(&r.vbiosAtomSig,vb+atom+4u,4);
   uint8_t sum=0;for(uint32_t i=0;i<st.vbiosLen&&i<st.vbiosSize;i++)sum=(uint8_t)(sum+vb[i]);r.vbiosSum=sum;
   N48LOG("DMUB boot op %u: VBIOS window from the boot capture (source %u, %u bytes, image %u, fnv %#x), not from the firmware's CW3 window",op,st.vbiosSrc,st.vbiosSize,st.vbiosLen,st.vbiosFnv);
   uint32_t len2=0;if(!n48bootcap::vbios_valid(vb,st.vbiosSize,&len2))return finish(5);
  }else{
   if(!dmubReadVbios(r,vb,vbCap))return finish(5);
   if(op==1&&!st.vbios&&r.vbiosSize&&r.vbiosSize<=vbCap){   // keep this boot's copy (op 1 only: it is the serialised one): a later wake from S3 has no CW3 window to read it from
    if(uint8_t*keep=static_cast<uint8_t*>(IOMalloc(r.vbiosSize))){memcpy(keep,vb,r.vbiosSize);st.vbiosSize=r.vbiosSize;st.vbiosLen=r.vbiosImageLen;st.vbiosFnv=n48bootcap::fnv1a(keep,r.vbiosSize);st.vbiosSrc=2u;st.vbios=keep;
     N48LOG("DMUB boot op %u: VBIOS window kept in the boot capture (%u bytes, image %u, fnv %#x)",op,st.vbiosSize,st.vbiosLen,st.vbiosFnv);}
   }
  }
 }
 r.layoutErr=(uint32_t)dcn41_dmub_layout_calc(&fw,r.vbiosSize,&lay);
 if(r.layoutErr)return finish(4);
 r.fbSize=lay.fb_size;for(unsigned i=0;i<9;i++){r.win[i][0]=lay.win[i].base;r.win[i][1]=lay.win[i].top;}
 if(op==2)return finish(0);   // plan: nothing written
 if(!n48dcn::dmubExclusiveBegin())return finish(6);
 struct DmubRelease{~DmubRelease(){n48dcn::dmubExclusiveEnd();}}dmubRelease;
 if(n48dcn::dmubMode()!=n48dmubmode::Replaced)return finish(3);   // D2 must have handed the image over in this boot
 r.stage=4;
 if(!gDmubFb.gpu_va&&!gBringup.gmc.vram_alloc.alloc(lay.fb_size,0x10000u,&gDmubFb))return finish(7);
 r.fbMc=gDmubFb.gpu_va;
 if(gDmubFb.gpu_va<gBringup.gmc.vram_start||gDmubFb.gpu_va-gBringup.gmc.vram_start+lay.fb_size>gBringup.dev->bar0Size)return finish(7);
 r.stage=5;
 DmubIo ctx{gDmubFb.gpu_va-gBringup.gmc.vram_start};
 const dcn41_dmub_io io{&ctx,dmubIoRead,dmubIoWrite,dmubIoDelay,dmubIoGuard,dmubIoCopy,dmubIoZero};
 dcn41_dmub_boot_params p{};p.fb_gpu_base=gDmubFb.gpu_va;p.vbios=vb;p.vbios_size=r.vbiosSize;p.psp_version=0;
 p.stop_timeout_us=1000000u;p.autoload_timeout_us=100000u;
 dcn41_dmub_boot_report rep{};
 const uint64_t t0=dp_snapshot_now_ns();
 r.bootErr=(uint32_t)dcn41_dmub_boot_run(&io,&fw,&lay,&p,&rep);
 r.bootNs=dp_snapshot_now_ns()-t0;
 r.bootStep=rep.step;r.bootWrites=rep.writes;r.bootReads=rep.reads;r.autoloadPolls=rep.autoload_polls;
 r.stopPolls0=rep.stop_polls[0];r.stopPolls1=rep.stop_polls[1];r.wasRunning0=rep.was_running[0];r.wasRunning1=rep.was_running[1];
 r.scratch0Final=rep.scratch0_final;
 dmub_psp_snap(r.after);
 if(r.bootErr)return finish(8);
 // ONE DMUB_CMD__QUERY_FEATURE_CAPS (type 6, ret_status 1, payload 13) at inbox1 offset 0 (CW4 window = mailbox).
 r.stage=6;
 uint32_t cmd[16]={};cmd[0]=6u|(0u<<8)|(1u<<16)|(13u<<24);
 const uint64_t mbOff=ctx.barBase+lay.win[DCN41_DMUB_WIN_MAILBOX].base;
 amdgpu::bar0_memcpy_to_vram(*gBringup.dev,mbOff,cmd,sizeof(cmd));amdgpu::amdgpu_hdp_flush(*gBringup.dev);
 amdgpu::WREG32(*gBringup.dev,0x3696u,64u);   // INBOX1_WPTR
 uint32_t rp=0;unsigned polls=0;
 for(;polls<10000u;polls++){rp=amdgpu::RREG32(*gBringup.dev,0x3697u);if(rp==64u||rp>0x2000u)break;IODelay(10);}
 r.capsRptr=rp;r.capsPolls=polls;
 if(rp!=64u)return finish(9);
 const uint64_t mbVram=gDmubFb.gpu_va-gBringup.gmc.vram_start+lay.win[DCN41_DMUB_WIN_MAILBOX].base;
 r.capsHeaderBack=amdgpu::RVRAM32_via_mm(*gBringup.dev,mbVram);
 for(unsigned i=0;i<4;i++){uint32_t v=amdgpu::RVRAM32_via_mm(*gBringup.dev,mbVram+4u+i*4u);memcpy(r.capsData+i*4u,&v,4);}
 r.stage=7;
 // D4: only now may DMUB users adopt the DAL inbox, and only this one.
 n48dcn::dmubSetMode(n48dmubmode::Dal,gDmubFb.gpu_va+lay.win[DCN41_DMUB_WIN_MAILBOX].base,n48dmubmode::DalRingSize);
 return finish(0);
}

// (S3 resume inside the running driver, step 1) a NORMAL boot fills the same boot capture the S3 witness fills in the
// identify-only boot: the firmware-lit display state (census column "arm"), read once, before the ladder or the display code writes
// anything. The resume after a real S3 re-creates the display from it (dcn/navi48_coldlight.inc); the VBIOS window is kept by the
// DAL start (navi48_dmub_boot, op 1). Read only. Not in the late start (the witness took it in that boot).
void n48_bootcap_normal_boot(Navi48Bringup *drv) {
	auto &st = n48bootcap::gStore;
	if (!drv || !gBringup.dev || !gBringup.dev->rmmio || (st.colValid & 1u) || __atomic_load_n(&gS3LateStart, __ATOMIC_ACQUIRE) != 0u) return;
	uint32_t bad = 0, fnv = 2166136261u;
	for (uint32_t i = 0; i < n48bootcap::kCensusRows; i++) {
		const uint32_t dw = n48bootcap::census_dword(i);
		const uint32_t v = ((size_t)dw * 4u + 4u <= gBringup.dev->rmmioSize) ? gBringup.dev->rmmio[dw] : 0xffffffffu;
		st.col[n48bootcap::ColArm][i] = v;
		if (v == 0xffffffffu) bad++;
		for (uint32_t b = 0; b < 4u; b++) fnv = (fnv ^ ((v >> (8u * b)) & 0xffu)) * 16777619u;
	}
	st.colValid |= 1u << n48bootcap::ColArm;
	if (OSData *d = OSData::withBytes(st.col[n48bootcap::ColArm], sizeof st.col[n48bootcap::ColArm])) { drv->setProperty("Navi48,S3DcnArm", d); d->release(); }
	N48LOG("bootcap: normal boot: firmware-lit display state captured before the ladder: %u rows, %u unreadable, fnv 0x%08x (OTG0 control 0x%08x)",
	       n48bootcap::kCensusRows, bad, fnv, gBringup.dev->rmmio[0x34c0u + 0x1b43u]);
}
// The VBIOS window for a DAL firmware start after S3, kept NOW when nobody kept it yet. A boot with one foreign monitor never
// starts this driver's DAL firmware (the firmware's own DMUB serves the display), so navi48_dmub_boot never kept its copy; after a wake
// the firmware's CW3 window is gone and the start would stop at "DAL firmware start". Read only (the same read the start does: CW3's
// base / top / offset registers, then the window through MM_INDEX), twice, compared, validated. true = the store holds a VBIOS.
bool n48_bootcap_keep_vbios() {
	auto &st = n48bootcap::gStore;
	if (st.vbios && st.vbiosSize) return true;
	if (!gBringup.dev || !gBringup.dev->rmmio || !gBringup.gmc.inited) { N48LOG("bootcap: VBIOS window NOT kept: no device / memory controller"); return false; }
	if (__atomic_load_n(&gDmubBootRan, __ATOMIC_ACQUIRE) != 0u) { N48LOG("bootcap: VBIOS window NOT kept: this driver's DAL firmware start ran without keeping one"); return false; }
	const uint32_t cap = n48bootcap::kVbiosMax;
	uint8_t *a = static_cast<uint8_t *>(IOMalloc(cap)), *b = static_cast<uint8_t *>(IOMalloc(cap));
	bool ok = false; uint32_t size = 0, len = 0; const char *why = "no memory";
	for (unsigned k = 0; a && b && k < 3u && !ok; k++) {
		Navi48DmubBootReport ra {}, rb {};
		if (!dmubReadVbios(ra, a, cap) || !dmubReadVbios(rb, b, cap)) { why = "the firmware's CW3 window is not a readable VBIOS image"; continue; }
		if (ra.vbiosSize != rb.vbiosSize || memcmp(a, b, ra.vbiosSize) != 0) { why = "two reads of the window differ"; continue; }
		size = ra.vbiosSize;
		if (!n48bootcap::vbios_valid(a, size, &len)) { why = "the window does not hold a valid VBIOS image"; continue; }
		ok = true;
	}
	if (ok) {
		if (uint8_t *keep = static_cast<uint8_t *>(IOMalloc(size))) {
			memcpy(keep, a, size);
			st.vbiosSize = size; st.vbiosLen = len; st.vbiosFnv = n48bootcap::fnv1a(keep, size); st.vbiosSrc = 3u; st.vbios = keep;
			N48LOG("bootcap: VBIOS window kept for a DAL firmware start after S3 (%u bytes, image %u, fnv %#x; read at the sleep arming)", size, len, st.vbiosFnv);
		} else { ok = false; why = "no memory"; }
	}
	if (!ok) N48LOG("bootcap: VBIOS window NOT kept: %s", why);
	if (a) IOFree(a, cap);
	if (b) IOFree(b, cap);
	return ok;
}
// The census column taken after our ladder and the PSP load, directly before the DAL firmware start: reset column -> this
// one = what the ladder (PSP, SMU, GMC, rings) changed; this one -> the next = the DAL start. Read only; late start only.
void n48_coldlight_before_dal(Navi48Bringup *drv) {
	if (!drv || !gBringup.dev || !gBringup.dev->rmmio) return;
	auto &st = n48bootcap::gStore;
	for (uint32_t i = 0; i < n48bootcap::kCensusRows; i++) {
		const uint32_t dw = n48bootcap::census_dword(i);
		st.col[n48bootcap::ColPre][i] = ((size_t)dw * 4u + 4u <= gBringup.dev->rmmioSize) ? gBringup.dev->rmmio[dw] : 0xdeadbeefu;
	}
	st.colValid |= 1u << n48bootcap::ColPre;
	if (OSData *d = OSData::withBytes(st.col[n48bootcap::ColPre], sizeof st.col[n48bootcap::ColPre])) { drv->setProperty("Navi48,S3DcnPre", d); d->release(); }
}
// (S3 step 2, increment 1) what the DMCUB and the display registers say after our DAL firmware start in the late start with
// the cold light, on a DCN no firmware set up in this power cycle. Read only. The DMCUB words at 0 / 10 / 100 / 500 ms (does the
// firmware set hw_power_init_done, SCRATCH0 0x80, by itself?), the hub address translation the command transports use to locate the
// ring, and the third census column (does the firmware's own power init change display registers?). Late start only: a normal boot
// never calls this.
void n48_coldlight_after_dal(Navi48Bringup *drv, uint32_t rc, uint32_t stage) {
	if (!drv || !gBringup.dev || !gBringup.dev->rmmio) return;
	static const uint32_t kWaitMs[4] = { 0u, 10u, 90u, 400u };
	static const char *const kTag[4] = { "cold +0 ms", "cold +10 ms", "cold +100 ms", "cold +500 ms" };
	uint32_t scratch0[4] = {};
	for (unsigned i = 0; i < 4u; i++) {
		if (kWaitMs[i]) IOSleep(kWaitMs[i]);
		Navi48DmubSnap s {}; dmub_psp_snap(s); dmub_psp_log_snap(kTag[i], s); scratch0[i] = s.scratch0;
	}
	auto raw = [](uint32_t dword) -> uint32_t { return ((size_t)dword * 4u + 4u <= gBringup.dev->rmmioSize) ? gBringup.dev->rmmio[dword] : 0xdeadbeefu; };
	const uint32_t fbBase = raw(0x34c0u + 0x475u), fbTop = raw(0x34c0u + 0x476u), fbOff = raw(0x34c0u + 0x477u);
	N48LOG("coldlight: hub address translation DCN_VM_FB_LOCATION_BASE %#x TOP %#x OFFSET %#x; the driver's VRAM base %#llx (base << 24 = %#llx: %s)", fbBase, fbTop, fbOff,
	       (unsigned long long)gBringup.gmc.vram_start, (unsigned long long)((uint64_t)(fbBase & 0xFFFFFFu) << 24), ((uint64_t)(fbBase & 0xFFFFFFu) << 24) == gBringup.gmc.vram_start ? "equal" : "DIFFERENT");
	auto &st = n48bootcap::gStore;
	for (uint32_t i = 0; i < n48bootcap::kCensusRows; i++) st.col[n48bootcap::ColDal][i] = raw(n48bootcap::census_dword(i));
	st.colValid |= 1u << n48bootcap::ColDal;
	const uint32_t dWake = (st.colValid & 2u) ? n48bootcap::census_differ(st, n48bootcap::ColWake, n48bootcap::ColDal) : 0xFFFFFFFFu;
	const uint32_t dArm = (st.colValid & 1u) ? n48bootcap::census_differ(st, n48bootcap::ColArm, n48bootcap::ColDal) : 0xFFFFFFFFu;
	if (OSData *d = OSData::withBytes(st.col[n48bootcap::ColDal], sizeof st.col[n48bootcap::ColDal])) { drv->setProperty("Navi48,S3DcnDal", d); d->release(); }
	uint32_t dPre = 0xFFFFFFFFu, dOwn = 0u;      // across the DAL start itself, the boot op's own CW3 rows kept apart
	if (st.colValid & (1u << n48bootcap::ColPre)) {
		dPre = 0u;
		for (uint32_t i = 0; i < n48bootcap::kCensusRows; i++) if (st.col[n48bootcap::ColPre][i] != st.col[n48bootcap::ColDal][i]) { if (n48bootcap::census_bootop_row(i)) dOwn++; else dPre++; }
	}
	char note[400];
	snprintf(note, sizeof note, "level %u: DAL start rc %u stage %u; SCRATCH0 at 0/10/100/500 ms %#x %#x %#x %#x; FB location base %#x top %#x; census of %u rows: across the DAL start %u changed (+ %u CW3 rows the boot op wrote); after it %u differ from the reset column, %u from the firmware-lit column",
	         gS3LightLevel, rc, stage, scratch0[0], scratch0[1], scratch0[2], scratch0[3], fbBase, fbTop, n48bootcap::kCensusRows, dPre, dOwn, dWake, dArm);
	drv->setProperty("Navi48,ColdLight", note);
	N48LOG("coldlight: %s", note);
}

// (S3 step 2, cold light level 2) AUX on a DCN no firmware set up in this power cycle. After a power loss the DDC pads are
// back in their reset mode and AUX_CONTROL has lost its enable (census of 26 Nov: 0x01040000 against the firmware's 0x01n40101);
// the DAL firmware start restores the AUX DPHY words but not these. For the main connector's AUX channel and the second one:
// pads to AUX mode (DC_GPIO_DDCn_MASK bit 16, DC_GPIO_AUX_CTRL_5 I2C bit off: the reference driver's ddcPadMode), AUX_CONTROL = the
// word captured at boot, then DPCD 0x000-0x00f and 0x200-0x205 and the EDID base block through the existing AUX engine, compared
// with the EDID the framebuffer driver read at the cold boot. Raw BAR5 access on purpose: the display layer's allowlist is bound
// to the second connector's engine. Late start with the cold light only.
#include "dcn41_aux1.h"
#include "dcn/edidaux.hpp"
namespace {
struct ColdAux { uint32_t delta; dcn41_aux1_io io; dcn41_aux1_state st; };
inline bool cold_dw_ok(uint32_t dw) { return gBringup.dev && gBringup.dev->rmmio && (size_t)dw * 4u + 4u <= gBringup.dev->rmmioSize; }
bool coldAuxRead(void *p, uint32_t off, uint32_t *v) { const uint32_t dw = 0x34c0u + off + static_cast<ColdAux *>(p)->delta; if (!cold_dw_ok(dw)) return false; *v = gBringup.dev->rmmio[dw]; return *v != 0xffffffffu; }
bool coldAuxWrite(void *p, uint32_t off, uint32_t v) { const uint32_t dw = 0x34c0u + off + static_cast<ColdAux *>(p)->delta; if (!cold_dw_ok(dw)) return false; gBringup.dev->rmmio[dw] = v; return true; }
bool coldAuxGuard(void *) { return true; }
void coldAuxDelay(void *, uint32_t us) { if (us >= 1000u) IOSleep((us + 999u) / 1000u); else IODelay(us); }
int coldEdidXfer(void *p, uint8_t action, uint32_t address, const uint8_t *data, uint8_t length, uint8_t *reply, uint8_t capacity, uint8_t *actual) {
	ColdAux &c = *static_cast<ColdAux *>(p); uint8_t wire[20] = {}; size_t bytes = 0; unsigned n = 0;
	if (actual) *actual = 0;
	if (!EdidAux::encodeRequest(action, address, data, length, wire, bytes)) return -1;
	const int code = dcn41_aux1_raw(&c.io, &c.st, wire, (unsigned)bytes, reply, capacity, &n);
	if (actual) *actual = (uint8_t)n;
	return code;
}
void coldEdidDelay(void *, unsigned us) { if (us >= 1000u) IOSleep((us + 999u) / 1000u); else IODelay(us); }
}
void n48_coldlight_aux(Navi48Bringup *drv) {
	if (!drv || !gBringup.dev || !gBringup.dev->rmmio) return;
	auto raw = [](uint32_t dw) -> uint32_t { return cold_dw_ok(dw) ? gBringup.dev->rmmio[dw] : 0xdeadbeefu; };
	auto put = [](uint32_t dw, uint32_t v) { if (cold_dw_ok(dw)) gBringup.dev->rmmio[dw] = v; };
	auto &store = n48bootcap::gStore;
	IOService *pci = drv->getProvider();
	static char all[900]; all[0] = 0; size_t used = 0;      // single flight: the late start runs once
	static const char *const kKey[3] = { "EDID,AUX0", "EDID,AUX1", "EDID,AUX2" };
	for (uint32_t n = 1u; n <= 2u; n++) {      // AUX1 = the main connector on this board, AUX2 = the second DisplayPort connector
		const uint32_t dMask = 0x34c0u + 0x28d0u + 4u * n, dCtrl5 = 0x34c0u + 0x291du, offCtl = 0x16ceu + 0x1cu * (n - 1u), dCtl = 0x34c0u + offCtl;
		const uint32_t mask0 = raw(dMask), ctrl50 = raw(dCtrl5), ctl0 = raw(dCtl);
		uint32_t fwCtl = 0u; bool haveFw = false;
		if (store.colValid & 1u) for (uint32_t i = 0; i < n48bootcap::kCensusRows; i++) if (n48bootcap::kCensus[i].seg == 2u && n48bootcap::kCensus[i].off == offCtl) { fwCtl = store.col[n48bootcap::ColArm][i]; haveFw = true; break; }
		if (mask0 != 0xffffffffu && !(mask0 & (1u << 16))) put(dMask, mask0 | (1u << 16));      // AUX pad mode
		if (ctrl50 != 0xffffffffu && (ctrl50 & (1u << (12u + n)))) put(dCtrl5, ctrl50 & ~(1u << (12u + n)));      // not I2C mode
		if (haveFw && fwCtl != 0xffffffffu && ctl0 != fwCtl) put(dCtl, fwCtl);
		IOSleep(2);
		ColdAux c {}; c.delta = 0x1cu * (n - 1u);
		c.io = dcn41_aux1_io{ &c, coldAuxRead, coldAuxWrite, coldAuxGuard, coldAuxDelay };
		uint8_t caps[16] = {}, lane[6] = {}, edid[EdidAux::BlockBytes] = {}, ref[256] = {};
		const int rcCaps = (int)dcn41_aux1_transfer(&c.io, &c.st, true, false, 0x000u, caps, 16u);
		const int rcLane = rcCaps == DCN41_AUX_OK ? (int)dcn41_aux1_transfer(&c.io, &c.st, true, false, 0x200u, lane, 6u) : -1;
		const EdidAux::Transport tio { &c, coldEdidXfer, coldEdidDelay };
		EdidAux::Status es = rcCaps == DCN41_AUX_OK ? EdidAux::readBlock(tio, 0, edid) : EdidAux::Status::Transport;
		if (es == EdidAux::Status::Ok && !EdidAux::baseValid(edid)) es = EdidAux::Status::Header;
		const uint32_t refLen = pci ? nb_framebuffer_edid(pci, kKey[n], ref, sizeof ref) : 0u;
		const bool same = es == EdidAux::Status::Ok && refLen >= EdidAux::BlockBytes && memcmp(edid, ref, EdidAux::BlockBytes) == 0;
		char line[420];
		snprintf(line, sizeof line, "AUX%u: pads DDC%u_MASK %#x -> %#x, AUX_CTRL_5 %#x -> %#x, AUX_CONTROL %#x -> %#x (firmware %#x%s); DPCD rc %d (first error %u, status %#x): rev %02x max rate %02x lanes %02x; 0x200 rc %d: %02x %02x %02x %02x; EDID status %u, %s the framebuffer driver's copy (%u bytes), transfers %u",
		         n, n + 1u, mask0, raw(dMask), ctrl50, raw(dCtrl5), ctl0, raw(dCtl), fwCtl, haveFw ? "" : ": not in the capture", rcCaps, (unsigned)c.st.first_error, c.st.fail_status, caps[0], caps[1], caps[2],
		         rcLane, lane[0], lane[1], lane[2], lane[3], (unsigned)es, same ? "EQUAL to" : refLen ? "DIFFERENT from" : "no reference:", refLen, c.st.transfers);
		N48LOG("coldlight: %s", line);
		if (used + strlen(line) + 3u < sizeof all) { if (used) { all[used++] = ';'; all[used++] = ' '; } memcpy(all + used, line, strlen(line) + 1u); used += strlen(line); }
	}
	drv->setProperty("Navi48,ColdLightAux", all);
}

// roadmap-4k160 886: the NVRAM number reader for code outside this file (amd/kernel_smu_zero_rpm_probe.inc: navi48-zero-rpm).
uint32_t navi48_nvram_u32(const char *name) { return nb_nvram_u32(name); }
// UNI: the NVRAM text reader for the same code (amd/kernel_smu_zero_rpm_probe.inc: navi48-fan-zero, navi48-fan-curve).
size_t navi48_nvram_text(const char *name, char *out, size_t cap) { return nb_nvram_text(name, out, cap); }

#include "Navi48AuxOwner.h"
IOReturn Navi48Bringup::callPlatformFunction(const OSSymbol*fn,bool wait,void*p1,void*p2,void*p3,void*p4){
 if(!fn||!fn->isEqualTo(N48_AUX_OWNER_FUNCTION))return super::callPlatformFunction(fn,wait,p1,p2,p3,p4);
 if(wait||p4||!p1||!p2||!p3)return kIOReturnBadArgument;
 auto*caller=OSDynamicCast(IOService,static_cast<OSObject*>(p1));
 if(!caller||!caller->metaCast("RDNA4FB")||caller->getProvider()!=getProvider()||caller->isInactive()||isInactive())return kIOReturnNotPermitted;
 return n48dcn::auxOwnerPhase(caller,p2,p3);
}

#include "s3_resume.inc"   // S3 resume, steps R3 + R4a
