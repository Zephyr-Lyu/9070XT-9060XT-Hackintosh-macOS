//
//  framebuffer.cpp
//  RDNA4FB
//

#include <IOKit/pwr_mgt/RootDomain.h>   // createPMAssertion
#include "framebuffer.hpp"
#include "edid.hpp"
#include "dpcdaux.hpp"
#include "dp4k_promote.hpp"
#include "dpcdrecheck.hpp"
#include "dmub.hpp"
#include "cardfacts.hpp"
#include "labelhz.hpp"
#include "edidmonitor.hpp"
#include "modelist.hpp"   // 0.0.7 (B1)   // 0.0.5
#include "Navi48DpCoord.h"
#include <kern/clock.h>
#include <IOKit/IOLib.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IODeviceTreeSupport.h>   // gIODTPlane (NVRAM /options)
#include <IOKit/pwr_mgt/IOPM.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSArray.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSString.h>

#define FBLOG(fmt, ...)  IOLog("RDNA4FB: " fmt "\n", ## __VA_ARGS__)

OSDefineMetaClassAndStructors(RDNA4FB, IOFramebuffer)

#include "dp_provider.inc"
#include "i2c_provider.inc"

// ---------------------------------------------------------------------------
// Console framebuffer discovery
// ---------------------------------------------------------------------------

bool RDNA4FB::captureConsoleInfo() {
	IOPlatformExpert *platform = getPlatform();
	if (!platform) {
		FBLOG("no platform expert");
		return false;
	}

	PE_Video video {};
	IOReturn ret = platform->getConsoleInfo(&video);
	if (ret != kIOReturnSuccess) {
		FBLOG("getConsoleInfo failed 0x%x", ret);
		return false;
	}

	// v_baseAddr carries flag bits in its low bits (observed 0x840000001 on
	// this machine); the scanout base itself is page-aligned. Apple's own
	// framebuffer code masks these off — failing to do so hands WindowServer
	// an aperture shifted one byte from the real scanout, which recolours
	// every pixel (B'=prev alpha, G'=B, R'=G).
	fbPhysBase = static_cast<IOPhysicalAddress64>(video.v_baseAddr) & ~0xFFFULL;
	if (video.v_baseAddr & 0xFFF)
		FBLOG("console base 0x%lx carries flag bits, using 0x%llx",
		      video.v_baseAddr, fbPhysBase);
	fbWidth    = static_cast<uint32_t>(video.v_width);
	fbHeight   = static_cast<uint32_t>(video.v_height);
	fbRowBytes = static_cast<uint32_t>(video.v_rowBytes);
	fbDepth    = static_cast<uint32_t>(video.v_depth);

	// v_length may be 0, in which case it is rowBytes * height.
	fbLength = video.v_length ? static_cast<uint64_t>(video.v_length)
	                          : static_cast<uint64_t>(fbRowBytes) * fbHeight;

	if (fbPhysBase == 0 || fbWidth == 0 || fbHeight == 0 || fbRowBytes == 0) {
		FBLOG("console framebuffer looks invalid: base=0x%llx %ux%u stride=%u depth=%u",
		      fbPhysBase, fbWidth, fbHeight, fbRowBytes, fbDepth);
		return false;
	}

	// We only support a 32bpp linear framebuffer.
	if (fbDepth != 32 && fbDepth != 30 && fbDepth != 24) {
		FBLOG("unsupported console depth %u", fbDepth);
		return false;
	}
	fbDepth = 32;

	FBLOG("console framebuffer: base=0x%llx %ux%u stride=%u depth=%u len=%llu",
	      fbPhysBase, fbWidth, fbHeight, fbRowBytes, fbDepth, fbLength);

	// Publish what we adopted so `ioreg -lw0` on the target shows the
	// geometry without needing the kernel log.
	setProperty("Console,BaseAddress", fbPhysBase, 64);
	setProperty("Console,Width", static_cast<uint64_t>(fbWidth), 32);
	setProperty("Console,Height", static_cast<uint64_t>(fbHeight), 32);
	setProperty("Console,RowBytes", static_cast<uint64_t>(fbRowBytes), 32);
	setProperty("Console,Depth", static_cast<uint64_t>(fbDepth), 32);
	setProperty("Console,Length", fbLength, 64);
	return true;
}

// ---------------------------------------------------------------------------
// VBIOS acquisition and parsing
// ---------------------------------------------------------------------------

// Cap on how much ROM we are willing to copy. The full Navi 48 flash is 2 MiB;
// the legacy image within it is ~58 KiB.
static constexpr size_t kMaxVBIOSSize = 2 * 1024 * 1024;

bool RDNA4FB::copyVBIOSFromProperty() {
	// OpenCore DeviceProperties (or WhateverGreen) can inject the VBIOS as
	// ATY,bin_image on the GPU's PCI node. Preferred: no hardware access.
	auto *rom = OSDynamicCast(OSData, pciDevice->getProperty("ATY,bin_image"));
	if (!rom || rom->getLength() < 512 || rom->getLength() > kMaxVBIOSSize)
		return false;

	vbiosSize = rom->getLength();
	vbiosData = static_cast<uint8_t *>(IOMalloc(vbiosSize));
	if (!vbiosData) {
		vbiosSize = 0;
		return false;
	}
	memcpy(vbiosData, rom->getBytesNoCopy(), vbiosSize);
	FBLOG("VBIOS: %zu bytes from ATY,bin_image", vbiosSize);
	return true;
}

bool RDNA4FB::copyVBIOSFromExpansionROM() {
	// Size the expansion ROM BAR, then map and copy it with decode enabled.
	uint32_t saved = pciDevice->configRead32(kIOPCIConfigExpansionROMBase);
	pciDevice->configWrite32(kIOPCIConfigExpansionROMBase, 0xFFFFF800);
	uint32_t sizing = pciDevice->configRead32(kIOPCIConfigExpansionROMBase);
	pciDevice->configWrite32(kIOPCIConfigExpansionROMBase, saved);

	uint32_t addr = saved & 0xFFFFF800;
	size_t romLen = sizing ? static_cast<size_t>(~(sizing & 0xFFFFF800)) + 1 : 0;
	if (!addr || !romLen || romLen > kMaxVBIOSSize) {
		FBLOG("VBIOS: expansion ROM unavailable (bar=0x%08x size=%zu)", saved, romLen);
		return false;
	}

	auto *desc = IOMemoryDescriptor::withPhysicalAddress(addr, romLen, kIODirectionIn);
	if (!desc)
		return false;

	bool ok = false;
	// Enable ROM decode only for the duration of the copy.
	pciDevice->configWrite32(kIOPCIConfigExpansionROMBase, addr | 1);
	auto *map = desc->map();
	if (map) {
		vbiosData = static_cast<uint8_t *>(IOMalloc(romLen));
		if (vbiosData) {
			memcpy(vbiosData, reinterpret_cast<const void *>(map->getVirtualAddress()), romLen);
			vbiosSize = romLen;
			ok = true;
		}
		map->release();
	}
	pciDevice->configWrite32(kIOPCIConfigExpansionROMBase, saved);
	desc->release();

	if (ok)
		FBLOG("VBIOS: %zu bytes from expansion ROM at 0x%08x", vbiosSize, addr);
	return ok;
}

void RDNA4FB::freeVBIOS() {
	if (vbiosData) {
		IOFree(vbiosData, vbiosSize);
		vbiosData = nullptr;
		vbiosSize = 0;
	}
}

void RDNA4FB::publishVBIOSInfo() {
	char name[64];
	if (atomBios.configName(name, sizeof(name)))
		setProperty("AtomBIOS,ImageName", name);

	AtomBios::FirmwareInfo3 fw;
	if (atomBios.getFirmwareInfo(fw)) {
		setProperty("AtomBIOS,FirmwareRevision", fw.firmwareRevision, 32);
		setProperty("AtomBIOS,FirmwareCapability", fw.firmwareCapability, 32);
	}

	AtomBios::DisplayPath paths[AtomBios::MaxDisplayPaths];
	size_t n = atomBios.getDisplayPaths(paths, AtomBios::MaxDisplayPaths);
	if (n) {
		// e.g. "DisplayPort/ddc0/hpd1,DisplayPort/ddc1/hpd2,..."
		char list[192] {};
		// (ports) the same table with the object ids, for the kernel's route table (every port on any card). The old
		// "AtomBIOS,Connectors" string stays byte for byte (the kernel's 9070 XT board proof compares it).
		// e.g. "DisplayPort/3113/211e/0/1,HDMI-A/320c/221e/1/2": connector type / connector objid / encoder objid / ddc line / hpd pin
		char routes[256] {};
		for (size_t i = 0; i < n; i++) {
			const char *conn =
			    AtomBios::connectorName(AtomBios::connectorType(paths[i].connectorObjId));

			AtomBios::PathRecords rec {};
			atomBios.getPathRecords(paths[i], rec);

			char entry[48];
			snprintf(entry, sizeof(entry), "%s%s/ddc%u/hpd%u",
			         i ? "," : "", conn, rec.ddcLine, rec.hpdPin);
			strlcat(list, entry, sizeof(list));
			char route[64];
			snprintf(route, sizeof(route), "%s%s/%04x/%04x/%u/%u", i ? "," : "", conn,
			         paths[i].connectorObjId, paths[i].encoderObjId, rec.ddcLine, rec.hpdPin);
			strlcat(routes, route, sizeof(routes));

			FBLOG("connector %zu: %s objid=0x%04x encoder=0x%04x ddc-line=%u hpd-pin=%u", i,
			      conn, paths[i].connectorObjId, paths[i].encoderObjId, rec.ddcLine, rec.hpdPin);
		}
		setProperty("AtomBIOS,Connectors", list);
		setProperty("AtomBIOS,ConnectorRoutes", routes);
		setProperty("AtomBIOS,ConnectorCount", static_cast<uint64_t>(n), 32);
	}
}

bool RDNA4FB::loadVBIOS() {
	const bool fromProperty = copyVBIOSFromProperty();
	if (!fromProperty && !copyVBIOSFromExpansionROM()) {
		FBLOG("VBIOS: no image available (inject ATY,bin_image via DeviceProperties)");
		return false;
	}

	if (!atomBios.init(vbiosData, vbiosSize)) {
		FBLOG("VBIOS: image failed AtomBIOS validation");
		freeVBIOS();
		return false;
	}

	FBLOG("VBIOS: valid AtomBIOS image at +0x%zx, %zu bytes",
	      atomBios.imageOffset(), atomBios.imageLength());
	publishVBIOSInfo();
	setProperty("AtomBIOS,AcquisitionSource", fromProperty ? "ATY,bin_image" : "PCI-expansion-ROM");

	// IP discovery only exists in a full flash dump; a bare legacy VBIOS
	// (typical expansion ROM contents) won't have it. Non-fatal.
	if (ipDiscovery.init(vbiosData, vbiosSize)) {
		FBLOG("discovery: binary at +0x%zx, %u IPs", ipDiscovery.binaryOffset(),
		      ipDiscovery.ipCount());
		setProperty("Discovery,Source", "VBIOS image");
		IpDiscovery::IpEntry gc, dmu;
		if (ipDiscovery.findIp(IpDiscovery::HwGc, 0, gc)) {
			char ver[16];
			snprintf(ver, sizeof(ver), "%u.%u.%u", gc.major, gc.minor, gc.revision);
			setProperty("Discovery,GCVersion", ver);
		}
		if (ipDiscovery.findIp(IpDiscovery::HwDmu, 0, dmu)) {
			char ver[16];
			snprintf(ver, sizeof(ver), "%u.%u.%u", dmu.major, dmu.minor, dmu.revision);
			setProperty("Discovery,DCNVersion", ver);
		}
	} else {
		FBLOG("discovery: not present in image (inject the full 2MiB flash dump to enable)");
	}

	// Command-function inventory for the mode-setting plan: amdgpu drives the
	// PHY/PLL through these bytecode routines rather than raw registers.
	static const struct { uint8_t idx; const char *name; } cmds[] = {
		{ AtomBios::CmdSetPixelClock,          "setpixelclock" },
		{ AtomBios::CmdDig1TransmitterControl, "dig1transmittercontrol" },
		{ AtomBios::CmdDigEncoderControl,      "digxencodercontrol" },
		{ AtomBios::CmdEnableCrtc,             "enablecrtc" },
		{ AtomBios::CmdSetCrtcUsingDtdTiming,  "setcrtc_usingdtdtiming" },
		{ AtomBios::CmdEnableDispPowerGating,  "enabledisppowergating" },
	};
	for (auto &c : cmds) {
		AtomBios::CmdTableInfo info;
		if (atomBios.getCommandTable(c.idx, info))
			FBLOG("cmd: %s v%u.%u %u bytes at +0x%zx", c.name,
			      info.formatRev, info.contentRev, info.size,
			      info.offset - atomBios.imageOffset());
		else
			FBLOG("cmd: %s absent", c.name);
	}
	return true;
}

bool RDNA4FB::loadOnDieDiscovery() {
	// The PSP keeps a copy of the IP discovery binary in a reserved region
	// at the top of VRAM (upstream: DISCOVERY_TMR_OFFSET = 64 KiB below the
	// end, DISCOVERY_TMR_SIZE = 10 KiB) — present on every powered-on card,
	// no ROM dump needed. It sits far outside the CPU aperture, so read it
	// through MM_INDEX/MM_DATA. Technique per lemonade-sdk/mac-amdgpu
	// (MIT) amdgpu_discovery.cpp and upstream amdgpu_discovery.c.
	constexpr uint32_t kTmrSize   = 10 << 10;
	constexpr uint32_t kTmrOffset = 64 << 10;
	constexpr uint32_t kMemsizeFallback = 0x378c; // NBIF RCC_CONFIG_MEMSIZE

	if (!rmmio)
		return false;
	uint32_t vramMB = regRead32(kMemsizeFallback);
	if (vramMB == 0 || vramMB == 0xFFFFFFFF) {
		FBLOG("discovery: on-die: VRAM size unreadable (0x%08x)", vramMB);
		return false;
	}

	onDieDisc = static_cast<uint8_t *>(IOMalloc(kTmrSize));
	if (!onDieDisc)
		return false;

	uint64_t pos = (static_cast<uint64_t>(vramMB) << 20) - kTmrOffset;
	uint32_t *dw = reinterpret_cast<uint32_t *>(onDieDisc);
	for (uint32_t i = 0; i < kTmrSize / 4; i++)
		dw[i] = vramRead32(pos + 4ULL * i);

	FBLOG("discovery: on-die TMR at vram+0x%llx, first dwords %08x %08x",
	      pos, dw[0], dw[1]);
	if (!ipDiscovery.init(onDieDisc, kTmrSize)) {
		FBLOG("discovery: on-die TMR did not validate");
		IOFree(onDieDisc, kTmrSize);
		onDieDisc = nullptr;
		return false;
	}

	FBLOG("discovery: on-die binary valid, %u IPs (no ROM injection needed)",
	      ipDiscovery.ipCount());
	IpDiscovery::IpEntry gc, dmu;
	char ver[16];
	if (ipDiscovery.findIp(IpDiscovery::HwGc, 0, gc)) {
		snprintf(ver, sizeof(ver), "%u.%u.%u", gc.major, gc.minor, gc.revision);
		setProperty("Discovery,GCVersion", ver);
	}
	if (ipDiscovery.findIp(IpDiscovery::HwDmu, 0, dmu)) {
		snprintf(ver, sizeof(ver), "%u.%u.%u", dmu.major, dmu.minor, dmu.revision);
		setProperty("Discovery,DCNVersion", ver);
	}
	setProperty("Discovery,Source", "on-die TMR");
	return true;
}

// ---------------------------------------------------------------------------
// Register MMIO (BAR5)
// ---------------------------------------------------------------------------

bool RDNA4FB::mapRegisters() {
	// On AMD dGPUs since Bonaire the register aperture is BAR5 (BAR0/1 is the
	// VRAM aperture, BAR2/3 doorbells) — amdgpu_device.c does the same.
	IODeviceMemory *bar = pciDevice->getDeviceMemoryWithRegister(kIOPCIConfigBaseAddress5);
	if (!bar) {
		FBLOG("mmio: BAR5 not present/assigned");
		return false;
	}

	rmmioMap = bar->map();
	if (!rmmioMap) {
		FBLOG("mmio: failed to map BAR5");
		return false;
	}

	rmmio = reinterpret_cast<volatile uint32_t *>(rmmioMap->getVirtualAddress());
	rmmioSize = rmmioMap->getLength();
	FBLOG("mmio: BAR5 mapped, %zu KiB", rmmioSize / 1024);
	return true;
}

void RDNA4FB::unmapRegisters() {
	rmmio = nullptr;
	rmmioSize = 0;
	if (rmmioMap) {
		rmmioMap->release();
		rmmioMap = nullptr;
	}
}

uint32_t RDNA4FB::regRead32(uint32_t byteOffset) const {
	if (!rmmio || byteOffset + 4 > rmmioSize)
		return 0xFFFFFFFF;
	return rmmio[byteOffset / 4];
}

uint32_t RDNA4FB::regReadDmu(uint8_t baseIdx, uint32_t dwordOffset) const {
	uint32_t byteOffset;
	if (!ipDiscovery.isValid() ||
	    !ipDiscovery.regByteOffset(IpDiscovery::HwDmu, 0, baseIdx, dwordOffset, byteOffset))
		return 0xFFFFFFFF;
	return regRead32(byteOffset);
}

void RDNA4FB::dumpDCN() {
	if (!ipDiscovery.isValid()) {
		FBLOG("dcn: no discovery bases, skipping register dump");
		return;
	}

	// DCN 4.1.0 (Navi 48) output-pipe registers, pipe/instance 0.
	// {name, base_idx, dword offset} — offsets from Linux dcn_4_1_0_offset.h.
	// This is the console pipe the firmware lit up; if these read as identity
	// we will widen to pipes 1-3.
	// All pipe color blocks read identity, so the (G,B,R) rotation is not in
	// the DCN color pipe. Prime suspect now: the DP stream encoder emitting
	// YCbCr while the sink assumes RGB. Dump each DP encoder's pixel format
	// (DP_PIXEL_ENCODING: 0=RGB, 1=YCbCr422, 2=YCbCr444) and MSA colorimetry,
	// plus each HUBP surface config to identify the active pipe.
	struct DpEnc { uint32_t pixFmt, colorimetry; };
	static const DpEnc dp[4] = {
		{ 0x211f, 0x2120 }, { 0x2243, 0x2244 }, { 0x2367, 0x2368 }, { 0x248b, 0x248c },
	};
	static const uint32_t hubpCfg[4] = { 0x05e5, 0x06c1, 0x079d, 0x0879 };
	static const uint32_t digFeCntl[4] = { 0x2093, 0x21b7 /*+0x124*/, 0x22db, 0x23ff };

	FBLOG("dcn: register dump (encoders, read-only) ---");
	FBLOG("dcn:   OTG0_OTG_CONTROL = 0x%08x", regReadDmu(2, 0x1b43));
	for (int i = 0; i < 4; i++)
		FBLOG("dcn:   [%d] HUBP_surf=0x%08x DP_PIXEL_FORMAT=0x%08x DP_MSA_COLORIMETRY=0x%08x DIG_FE_CNTL=0x%08x",
		      i, regReadDmu(2, hubpCfg[i]), regReadDmu(2, dp[i].pixFmt),
		      regReadDmu(2, dp[i].colorimetry), regReadDmu(2, digFeCntl[i]));
	// MSA reads consistent (RGB 10bpc, MISC0=0x40 in COLORIMETRY[31:24]).
	// Remaining GPU-side suspect: secondary data packets (VSC/GSP) that DP1.3+
	// sinks may honor over the MSA. Dump the SDP enables and stream control.
	FBLOG("dcn:   DP0_DP_MSA_MISC = 0x%08x (MISC1..4)", regReadDmu(2, 0x2124));
	FBLOG("dcn:   DP0_DP_VID_STREAM_CNTL = 0x%08x", regReadDmu(2, 0x2122));
	FBLOG("dcn:   DP0_DP_SEC_CNTL  = 0x%08x (GSP/VSC/ASP enables)", regReadDmu(2, 0x2141));
	FBLOG("dcn:   DP0_DP_SEC_CNTL1 = 0x%08x", regReadDmu(2, 0x2142));
	FBLOG("dcn:   DP0_DP_SEC_CNTL2 = 0x%08x", regReadDmu(2, 0x2169));
	FBLOG("dcn:   DP0_DP_SEC_CNTL7 = 0x%08x", regReadDmu(2, 0x216e));
	FBLOG("dcn:   DP0_DP_MSA_VBID_MISC = 0x%08x", regReadDmu(2, 0x2170));

	// MPC MCM blocks (shaper -> 3DLUT -> 1DLUT), the post-CSC colour stages
	// not covered by earlier dumps. An enabled 3DLUT with unloaded RAM would
	// produce exactly the observed spatially-perfect arbitrary recolouring.
	static const uint32_t mcm[4][3] = {  // {SHAPER_CONTROL, 3DLUT_MODE, 1DLUT_CONTROL}, base 3
		{ 0x0453, 0x048a, 0x0493 },
		{ 0x0503, 0x053a, 0x0543 },
		{ 0x05b3, 0x05ea, 0x05f3 },
		{ 0x0663, 0x069a, 0x06a3 },
	};
	for (int i = 0; i < 4; i++)
		FBLOG("dcn:   MCM%d shaper=0x%08x 3dlut_mode=0x%08x 1dlut=0x%08x",
		      i, regReadDmu(3, mcm[i][0]), regReadDmu(3, mcm[i][1]),
		      regReadDmu(3, mcm[i][2]));
	FBLOG("dcn: --- end register dump ---");

	// Boot-arg "rdna4-lutbypass=1": force all MCM stages to bypass.
	// Bypass is the hardware's pass-through state, so this cannot make the
	// image worse than a wrong LUT; a reboot restores firmware state.
	uint32_t fix = 0;
	if (PE_parse_boot_argn("rdna4-lutbypass", &fix, sizeof(fix)) && fix != 0) {
		for (int i = 0; i < 4; i++) {
			regWriteDmu(3, mcm[i][0], 0);  // shaper: bypass
			regWriteDmu(3, mcm[i][1], 0);  // 3DLUT: bypass
			regWriteDmu(3, mcm[i][2], 0);  // 1DLUT: bypass
		}
		FBLOG("dcn: MCM shaper/3DLUT/1DLUT forced to bypass on all pipes");
	}
}

// ---------------------------------------------------------------------------
// DP AUX software engine (EDID / DDC over the AUX channel)
// ---------------------------------------------------------------------------

namespace {
// All AUX registers live in the DMU IP at base_idx 2. Engine `n` sits at
// kAuxBase0 + n*kAuxStride; the members below are dword offsets within one
// engine's block (regDP_AUXn_* from dcn_4_1_0_offset.h).
constexpr uint32_t kAuxBase0      = 0x16b2;  // regDP_AUX0_AUX_CONTROL
constexpr uint32_t kAuxStride     = 0x1c;    // dwords between DP_AUXn blocks
constexpr uint32_t kAuxControl    = 0x0;
constexpr uint32_t kAuxSwControl  = 0x1;
constexpr uint32_t kAuxArbControl = 0x2;
constexpr uint32_t kAuxIntControl = 0x3;
constexpr uint32_t kAuxSwStatus   = 0x4;
constexpr uint32_t kAuxSwData     = 0x6;

// Field masks/shifts (dcn_3_2_0_sh_mask.h; identical layout on dcn_4_1_0).
constexpr uint32_t kAuxEn                = 1u << 0;   // AUX_CONTROL.AUX_EN
constexpr uint32_t kAuxSwGo              = 1u << 0;   // AUX_SW_CONTROL.AUX_SW_GO
constexpr uint32_t kAuxWrBytesShift      = 16;        // AUX_SW_WR_BYTES [20:16]
constexpr uint32_t kAuxWrBytesMask       = 0x1fu << 16;
constexpr uint32_t kAuxRwStatShift       = 2;         // AUX_REG_RW_CNTL_STATUS [3:2]
constexpr uint32_t kAuxRwStatMask        = 0x3u << 2;
constexpr uint32_t kAuxUseReq            = 1u << 16;  // AUX_SW_USE_AUX_REG_REQ
constexpr uint32_t kAuxDoneUsingReg      = 1u << 17;  // AUX_SW_DONE_USING_AUX_REG
constexpr uint32_t kAuxDoneAck           = 1u << 1;   // INTERRUPT_CONTROL.AUX_SW_DONE_ACK
constexpr uint32_t kAuxSwDone            = 1u << 0;   // AUX_SW_STATUS.AUX_SW_DONE
constexpr uint32_t kAuxRxTimeoutState    = 0x7u << 4; // [6:4]
constexpr uint32_t kAuxRxTimeout         = 1u << 7;
constexpr uint32_t kAuxHpdDiscon         = 1u << 9;
constexpr uint32_t kAuxReplyCountShift   = 24;        // AUX_SW_REPLY_BYTE_COUNT [28:24]
constexpr uint32_t kAuxReplyCountMask    = 0x1fu << 24;
constexpr uint32_t kAuxDataRw            = 1u << 0;   // AUX_SW_DATA.AUX_SW_DATA_RW (1=read)
constexpr uint32_t kAuxDataShift         = 8;         // AUX_SW_DATA.AUX_SW_DATA [15:8]
constexpr uint32_t kAuxDataMask          = 0xffu << 8;
constexpr uint32_t kAuxAutoincDisable    = 1u << 31;  // AUX_SW_AUTOINCREMENT_DISABLE

// enum aux_transaction_action — already aligned into the command high nibble.
constexpr uint8_t kActDpWrite     = 0x80;  // native AUX (DPCD) write

// AUX_REG_RW_CNTL_STATUS grant codes.
constexpr uint32_t kSwCanAccess   = 1;
constexpr uint32_t kDmcuCanAccess = 2;

// AUX reply nibble (first reply byte >> 4).
constexpr int kReplyAck      = 0x0;  // AUX ACK + I2C ACK
} // namespace

uint32_t RDNA4FB::auxDword(uint8_t inst, uint32_t reg) const {
	return kAuxBase0 + static_cast<uint32_t>(inst) * kAuxStride + reg;
}

int RDNA4FB::auxTransaction(uint8_t inst, uint8_t action, uint32_t address,
                               const uint8_t *data, uint8_t len,
                               uint8_t *reply, uint8_t replyCap,
                               uint8_t *replyBytes, bool application) {
	if (replyBytes) *replyBytes = 0;
	uint8_t wire[20] {}; size_t wireLength=0;
	if (replyCap > 16 || !EdidAux::encodeRequest(action, address, data, len, wire, wireLength))
		return -1;
	if (!ipDiscovery.isValid() || !rmmio)
		return -1;

	const uint32_t rCtl = auxDword(inst, kAuxControl);
	const uint32_t rArb = auxDword(inst, kAuxArbControl);
	const uint32_t rInt = auxDword(inst, kAuxIntControl);
	const uint32_t rSwc = auxDword(inst, kAuxSwControl);
	const uint32_t rSts = auxDword(inst, kAuxSwStatus);
	const uint32_t rDat = auxDword(inst, kAuxSwData);

	// Release helper: hand the engine back (mirrors dce_aux release_engine).
	auto release = [&]() {
		regWriteDmu(2, rArb,
		            (regReadDmu(2, rArb) & ~kAuxUseReq) | kAuxDoneUsingReg);
	};

	// Application callers must not barge into the arbiter's shared SW identity.
 // Boot EDID/DPCD callers deliberately keep their original recipe.
 if(application&&!n48auxowner::applicationEngineFree(regReadDmu(2,rArb),
     regReadDmu(2,rCtl),regReadDmu(2,rSwc)))return -3;
 auto releaseChecked = [&]() -> bool {
  release();
  return !application||n48auxowner::applicationEngineFree(regReadDmu(2,rArb),
   regReadDmu(2,rCtl),regReadDmu(2,rSwc));
 };
 // --- acquire software access (dce_aux acquire_engine) ---
	uint32_t arb = regReadDmu(2, rArb);
	if (arb == 0xFFFFFFFF)
		return -1;
	if (((arb & kAuxRwStatMask) >> kAuxRwStatShift) == kDmcuCanAccess)
		return -1;  // the firmware microcontroller owns this engine
	uint32_t ctl = regReadDmu(2, rCtl);
	if (!(ctl & kAuxEn))                       // GOP normally leaves AUX enabled
		regWriteDmu(2, rCtl, ctl | kAuxEn);
	regWriteDmu(2, rArb, regReadDmu(2, rArb) | kAuxUseReq);
	arb = regReadDmu(2, rArb);
	if (((arb & kAuxRwStatMask) >> kAuxRwStatShift) != kSwCanAccess) {
		if(!releaseChecked())return -4;
		return -1;
	}

	// --- clear any stale completion, wait for the engine to be idle ---
	regWriteDmu(2, rInt, kAuxDoneAck);
	for (int i = 0; i < 100 && (regReadDmu(2, rSts) & kAuxSwDone); i++)
		IODelay(10);

	// --- build the request buffer (submit_channel_request) ---
	// header = 3 bytes (action+addr[19:0]); a data phase adds a length byte,
	// and writes append the payload. AUX_SW_WR_BYTES counts them all.
	// The shared pure serializer omits payload for WRITE_STATUS_UPDATE.
	const uint32_t length = static_cast<uint32_t>(wireLength);
	regWriteDmu(2, rSwc,
	            (regReadDmu(2, rSwc) & ~kAuxWrBytesMask) |
	            ((length << kAuxWrBytesShift) & kAuxWrBytesMask));

	// FIFO writes: INDEX=0, RW=0. The first byte latches index 0 with
	// autoincrement disabled; clearing it for the rest advances the pointer.
	uint32_t v = 0;
	auto push = [&](bool first, uint8_t b) {
		v &= ~(kAuxDataMask | kAuxAutoincDisable | kAuxDataRw);
		v |= (static_cast<uint32_t>(b) << kAuxDataShift) & kAuxDataMask;
		if (first) v |= kAuxAutoincDisable;
		regWriteDmu(2, rDat, v);
	};
	for (size_t i=0; i<wireLength; ++i) push(i==0, wire[i]);

	// --- go ---
	regWriteDmu(2, rSwc, regReadDmu(2, rSwc) | kAuxSwGo);

	// --- wait for completion (get_channel_status) ---
	uint32_t sts = 0;
	bool done = false;
	for (int i = 0; i < 2000; i++) {   // ~20 ms ceiling; typically microseconds
		sts = regReadDmu(2, rSts);
		if (sts & kAuxSwDone) { done = true; break; }
		IODelay(10);
	}
	if (!done || (sts & kAuxHpdDiscon) ||
	    (sts & kAuxRxTimeout) || (sts & kAuxRxTimeoutState)) {
		if(!releaseChecked())return -4;
		return -1;
	}

	uint32_t nbytes = (sts & kAuxReplyCountMask) >> kAuxReplyCountShift;

	// --- read the reply (read_channel_reply) ---
	int replyCode = -1;
	if (nbytes >= 1) {
		// point the read cursor at byte 0; reads auto-advance from there
		regWriteDmu(2, rDat, kAuxAutoincDisable | kAuxDataRw);  // INDEX=0, RW=1
		uint32_t hdr = (regReadDmu(2, rDat) & kAuxDataMask) >> kAuxDataShift;
		replyCode = (hdr >> 4) & 0x0f;           // first byte is the reply header
		uint32_t dataBytes = nbytes - 1;
		for (uint32_t i = 0; i < dataBytes; i++) {
			uint32_t d = (regReadDmu(2, rDat) & kAuxDataMask) >> kAuxDataShift;
			if (reply && i < replyCap) reply[i] = static_cast<uint8_t>(d);
		}
		if (replyBytes)
			*replyBytes = static_cast<uint8_t>(dataBytes); // report excess; never hide it
	}

	if(!releaseChecked())return -4;
	return replyCode;
}

bool RDNA4FB::readEDID(uint8_t inst, uint8_t *edid, uint32_t block) {
	struct Context { RDNA4FB *owner; uint8_t instance; } context {this, inst};
	EdidAux::Transport io {&context,
		[](void *opaque, uint8_t action, uint32_t address, const uint8_t *data,
		   uint8_t size, uint8_t *reply, uint8_t capacity, uint8_t *actual) -> int {
			auto *c=static_cast<Context *>(opaque);
			return c->owner->auxTransaction(c->instance, action, address, data,
			                                 size, reply, capacity, actual);
		}, [](void *, unsigned us) { IODelay(us); }};
	return EdidAux::readBlock(io, block, edid)==EdidAux::Status::Ok;
}

bool RDNA4FB::cacheAuxEDID(uint8_t inst, const uint8_t *base) {
	struct Context { RDNA4FB *owner; uint8_t instance; } context {this, inst};
	EdidAux::Transport io {&context,
		[](void *opaque, uint8_t action, uint32_t address, const uint8_t *data,
		   uint8_t size, uint8_t *reply, uint8_t capacity, uint8_t *actual) -> int {
			auto *c=static_cast<Context *>(opaque);
			return c->owner->auxTransaction(c->instance, action, address, data,
			                                 size, reply, capacity, actual);
		}, [](void *, unsigned us) { IODelay(us); }};
	uint32_t failedBlock=0;
	auto result=EdidAux::readComplete(io, base, edidData, sizeof(edidData),
	                                  edidLen, failedBlock);
	if(result!=EdidAux::Status::Ok) {
		FBLOG("edid: AUX%u complete cache refused: block %u status %u", inst,
		      failedBlock, static_cast<unsigned>(result));
		return false;
	}
	FBLOG("edid: AUX%u complete cache: %zu blocks, %zu bytes", inst,
	      edidLen / EdidAux::BlockBytes, edidLen);
	return true;
}

void RDNA4FB::captureDpcdCapabilities(uint8_t inst, const uint8_t *base) {
	// There is no runtime caller: probeEDID selects one sink during startup.
	// Failure is diagnostic only; the already validated EDID remains available.
	removeProperty("DPCD,Snapshot");
	struct Context { RDNA4FB *owner; uint8_t instance; } context {this, inst};
	EdidAux::Transport io {&context,
		[](void *opaque, uint8_t action, uint32_t address, const uint8_t *data,
		   uint8_t size, uint8_t *reply, uint8_t capacity, uint8_t *actual) -> int {
			auto *c=static_cast<Context *>(opaque);
			return c->owner->auxTransaction(c->instance, action, address, data,
			                                 size, reply, capacity, actual);
		}, [](void *, unsigned us) { IODelay(us); }};
	DpcdAux::Snapshot raw{};
	uint32_t failedAddress=0;
	auto result=DpcdAux::collect(io,base,raw,failedAddress);
	if(result!=DpcdAux::Status::Ok) {
		setProperty("DPCD,Status",DpcdAux::statusName(result));
		FBLOG("dpcd: AUX%u snapshot refused: address 0x%x status %s",inst,
		      failedAddress,DpcdAux::statusName(result));
		return;
	}
	OSDictionary *snapshot=OSDictionary::withCapacity(8);
	if(!snapshot) {
		setProperty("DPCD,Status","allocation-failed");
		return;
	}
	// Build privately and publish once. Each factory's reference is released
	// after insertion; the dictionary retains inserted objects until released.
	auto add = [&](const char *key,OSObject *object) {
		if(!object) return false;
		const bool ok=snapshot->setObject(key,object);
		object->release();
		return ok;
	};
	bool ok=add("SchemaVersion",OSNumber::withNumber(1,32)) &&
	        add("AUXInstance",OSNumber::withNumber(inst,32)) &&
	        add("EDIDBase",OSData::withBytes(raw.edidBase,sizeof(raw.edidBase))) &&
	        add("ReceiverCaps",OSData::withBytes(raw.receiver,sizeof(raw.receiver))) &&
	        (!raw.hasExtended || add("ExtendedReceiverCaps",
	                                  OSData::withBytes(raw.extendedReceiver,sizeof(raw.extendedReceiver)))) &&
	        add("DSCCaps",OSData::withBytes(raw.dsc,sizeof(raw.dsc))) &&
	        add("FECCaps",OSData::withBytes(raw.fec,sizeof(raw.fec))) &&
	        (!raw.hasDprx || add("DprxFeatures",OSData::withBytes(&raw.dprxFeatures,1))) &&
	        add("CapturePhase",OSString::withCString("boot-after-edid"));
	// (HDR) the sink takes the colorimetry from a VSC SDP (DPCD 0x2210 bit 3) -> the bring-up kext may send BT.2020 there
	hdrVscSink = raw.hasDprx && (raw.dprxFeatures & 0x08u);
	FBLOG("dpcd: AUX%u DPRX features %s0x%02x: VSC SDP colorimetry %s", inst, raw.hasDprx ? "" : "(not read) ", raw.dprxFeatures,
	      hdrVscSink ? "supported" : "not listed");
	if(ok) ok=setProperty("DPCD,Snapshot",snapshot);
	snapshot->release();
	setProperty("DPCD,Status",ok?"complete":"publication-failed");
	FBLOG("dpcd: AUX%u boot snapshot %s (extended=%u); no link/mode changes",inst,
	      ok?"complete":"publication-failed",unsigned(raw.hasExtended));
	if(ok) captureDpcdRecheck(inst,base);
}

void RDNA4FB::captureDpcdRecheck(uint8_t inst, const uint8_t *base) {
	// Called once by the successful boot-only capability capture. Never on
	// runtime mode queries, hotplug, wake, or a user-client request.
	removeProperty("DPCD,Recheck");
	struct Context { RDNA4FB *owner; uint8_t instance; } context {this,inst};
	EdidAux::Transport io {&context,
		[](void *opaque,uint8_t action,uint32_t address,const uint8_t *data,
		   uint8_t size,uint8_t *reply,uint8_t capacity,uint8_t *actual) -> int {
			auto *c=static_cast<Context *>(opaque);
			return c->owner->auxTransaction(c->instance,action,address,data,
			                                size,reply,capacity,actual);
		}, [](void *,unsigned us) { IODelay(us); }};
	DpcdRecheck::Snapshot raw{};
	if(!DpcdRecheck::collect(io,base,raw)) {
		setProperty("DPCD,RecheckStatus","invalid-base");
		return;
	}
	// All objects are built off-registry. A failed read is evidence, while an
	// allocation failure prevents publication of a partial diagnostic schema.
	OSDictionary *snapshot=OSDictionary::withCapacity(7);
	OSArray *reads=OSArray::withCapacity(DpcdRecheck::ReadCount);
	auto add = [](OSDictionary *dict,const char *key,OSObject *object) {
		if(!object) return false;
		const bool ok=dict->setObject(key,object);
		object->release();
		return ok;
	};
	bool ok=snapshot && reads;
	for(unsigned r=0;ok && r<raw.readCount;++r) {
		const auto &record=raw.reads[r];
		OSDictionary *read=OSDictionary::withCapacity(4);
		OSArray *attempts=OSArray::withCapacity(record.attemptCount);
		ok=read && attempts;
		for(unsigned a=0;ok && a<record.attemptCount;++a) {
			const auto &trace=record.attempts[a];
			OSDictionary *attempt=OSDictionary::withCapacity(3);
			ok=attempt &&
			   add(attempt,"ReplyCode",OSNumber::withNumber(static_cast<uint32_t>(trace.replyCode),32)) &&
			   add(attempt,"Actual",OSNumber::withNumber(trace.actual,32)) &&
			   add(attempt,"Data",OSData::withBytes(trace.data,trace.dataBytes));
			if(ok) ok=attempts->setObject(attempt);
			if(attempt) attempt->release();
		}
		if(ok) ok=add(read,"Address",OSNumber::withNumber(record.address,32)) &&
		          add(read,"Requested",OSNumber::withNumber(record.requested,32)) &&
		          add(read,"Status",OSString::withCString(DpcdAux::statusName(record.status))) &&
		          read->setObject("Attempts",attempts) && reads->setObject(read);
		if(attempts) attempts->release();
		if(read) read->release();
	}
	if(ok) ok=add(snapshot,"SchemaVersion",OSNumber::withNumber(1,32)) &&
	          add(snapshot,"AUXInstance",OSNumber::withNumber(inst,32)) &&
	          add(snapshot,"CapturePhase",OSString::withCString("boot-after-capabilities")) &&
	          add(snapshot,"EDIDBase",OSData::withBytes(raw.edidBase,sizeof(raw.edidBase))) &&
	          add(snapshot,"EDIDAfter",OSData::withBytes(raw.edidAfter,sizeof(raw.edidAfter))) &&
	          add(snapshot,"IdentityStatus",OSString::withCString(DpcdRecheck::identityName(raw.identity))) &&
	          snapshot->setObject("Reads",reads);
	const char *status="allocation-failed";
	if(ok) status=setProperty("DPCD,Recheck",snapshot)?"recorded":"publication-failed";
	if(reads) reads->release();
	if(snapshot) snapshot->release();
	setProperty("DPCD,RecheckStatus",status);
	FBLOG("dpcd: AUX%u boot recheck %s (identity=%s, reads=%u); diagnostic only",inst,
	      status,DpcdRecheck::identityName(raw.identity),raw.readCount);
}

void RDNA4FB::probeEDID() {
	// Default-on since the AUX path was verified on hardware (2026-07-11);
	// "rdna4-noedid=1" opts out if a sink misbehaves.
	uint32_t noedid = 0;
	if (PE_parse_boot_argn("rdna4-noedid", &noedid, sizeof(noedid)) && noedid != 0) {
		FBLOG("edid: probing disabled by rdna4-noedid");
		return;
	}
	if (!ipDiscovery.isValid() || !rmmio) {
		FBLOG("edid: MMIO/discovery unavailable, skipping");
		return;
	}

	// Hot-plug detect pin states (DC_GPIO_HPD_Y, hpd1-4 at bits 0/8/16/24):
	// distinguishes "no monitor asserting presence" from engine failures.
	uint32_t hpdY = regReadDmu(2, 0x28f7);
	FBLOG("edid: HPD_Y=0x%08x (hpd1=%u hpd2=%u hpd3=%u hpd4=%u)", hpdY,
	      (hpdY >> 0) & 1, (hpdY >> 8) & 1, (hpdY >> 16) & 1, (hpdY >> 24) & 1);

	AtomBios::DisplayPath paths[AtomBios::MaxDisplayPaths];
	size_t n = atomBios.getDisplayPaths(paths, AtomBios::MaxDisplayPaths);
	bool any = false;
	bool cacheChosen = edidLen != 0;
	bool cacheFitsFb = true, cacheRetaken = false;      // the role swap's retake (below)
	// Role swap (Navi48Bringup, NVRAM navi48-roleswap=1, one boot): the kernel driver lights the 4K on pipe 0 although the firmware lit
	// another display. This driver usually starts before it, so the switch is still 1 here (the kernel driver writes it back to 0).
	bool swapArmed = false;
	if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
		if (OSData *v = OSDynamicCast(OSData, options->getProperty("navi48-roleswap")))
			swapArmed = v->getLength() >= 1 && static_cast<const char *>(v->getBytesNoCopy())[0] == '1';
		options->release();
	}
	if (swapArmed) FBLOG("edid: NVRAM navi48-roleswap=1: a later DisplayPort 4K sink may become the main display");
	bool dp4kArmed = false;
	{
		uint32_t safe = 0, dv = 0;
		if (!PE_parse_boot_argn("-x", &safe, sizeof(safe)) && pciDevice &&
		    pciDevice->configRead32(kIOPCIConfigVendorID) == ((0x7550u << 16) | 0x1002u)) {
			if (PE_parse_boot_argn("navi48-dp4k", &dv, sizeof(dv))) dp4kArmed = (dv == 1u || dv == 2u);
			else if (IORegistryEntry *opt = IORegistryEntry::fromPath("/options", gIODTPlane)) {
				if (OSData *v = OSDynamicCast(OSData, opt->getProperty("navi48-dp4k")))
					dp4kArmed = v->getLength() >= 1 && (static_cast<const char *>(v->getBytesNoCopy())[0] == '1' || static_cast<const char *>(v->getBytesNoCopy())[0] == '2');
				opt->release();
			}
		}
	}
	for (size_t i = 0; i < n; i++) {
		AtomBios::ConnectorType ct =
		    AtomBios::connectorType(paths[i].connectorObjId);
		// DisplayPort/USB-C sinks carry DDC on the AUX channel; HDMI/DVI
		// EDID travels over the DC_I2C hardware engine.
		bool viaAux = (ct == AtomBios::ConnectorDP || ct == AtomBios::ConnectorUSBC);
		bool viaI2c = (ct == AtomBios::ConnectorHDMIA || ct == AtomBios::ConnectorDVID);
		if (!viaAux && !viaI2c)
			continue;

		AtomBios::PathRecords rec {};
		atomBios.getPathRecords(paths[i], rec);
		uint8_t inst = rec.ddcLine;  // AUX engine / DDC line index
		const char *bus = viaAux ? "AUX" : "DDC";

		uint8_t edid[128] {};
		bool got = viaAux ? readEDID(inst, edid, 0)
		                  : readEDIDI2C(inst, edid, sizeof(edid), 0);
		if (!got) {
			FBLOG("edid: connector %zu (%s%u): no reply", i, bus, inst);
			continue;
		}

		static const uint8_t sig[8] = { 0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0 };
		if (memcmp(edid, sig, sizeof(sig)) != 0) {
			FBLOG("edid: connector %zu (%s%u): data but bad header "
			      "%02x %02x %02x %02x", i, bus, inst, edid[0], edid[1], edid[2], edid[3]);
			continue;
		}
		any = true;

		// Manufacturer id: bytes 8-9 big-endian, three 5-bit letters (1=A).
		uint16_t m = static_cast<uint16_t>((edid[8] << 8) | edid[9]);
		char mfg[4] = {
			static_cast<char>('@' + ((m >> 10) & 0x1f)),
			static_cast<char>('@' + ((m >> 5) & 0x1f)),
			static_cast<char>('@' + (m & 0x1f)), 0 };
		uint16_t product = static_cast<uint16_t>(edid[10] | (edid[11] << 8));
		FBLOG("edid: connector %zu (%s%u): %s product 0x%04x EDID %u.%u",
		      i, bus, inst, mfg, product, edid[18], edid[19]);

		// Preferred timing, fully decoded: these are the raster numbers an
		// OTG would be programmed with to drive this sink.
		Edid::DetailedTiming t {};
		if (Edid::parseDetailedTiming(edid + 54, t)) {
			FBLOG("edid: connector %zu (%s%u): preferred %ux%u@%u.%03uHz "
			      "pclk=%ukHz h(blank=%u fp=%u sw=%u %c) v(blank=%u fp=%u sw=%u %c)%s",
			      i, bus, inst, t.hActive, t.vActive,
			      t.refreshMilliHz() / 1000, t.refreshMilliHz() % 1000,
			      t.pixelClockKHz,
			      t.hBlank, t.hSyncOffset, t.hSyncWidth, t.hSyncPositive ? '+' : '-',
			      t.vBlank, t.vSyncOffset, t.vSyncWidth, t.vSyncPositive ? '+' : '-',
			      t.interlaced ? " interlaced" : "");
		}

		// Choose the first valid base only once. An incomplete primary AUX
		// cache must not silently substitute a later HDMI connector's EDID.
		// Role swap (the kernel's NVRAM navi48-roleswap=1, stage 2): the kernel driver sized the console for the display it lights
		// as the main one. When the first EDID's preferred size is not the console's and a LATER DisplayPort sink's is, that sink is the
		// main display: its EDID replaces the first choice (once). Any other layout keeps the first valid EDID, as before.
		const bool is4k = t.hActive == 3840u && t.vActive == 2160u;
		const bool roleSwapResize = swapArmed && cacheChosen && viaAux && is4k && !cacheRetaken && cacheFitsFb && fbDepth == 32u && (fbWidth != 3840u || fbHeight != 2160u);
		bool dp4kPromoteResize = false;
		if (!roleSwapResize && dp4kArmed && viaAux && is4k && !cacheRetaken && inst < 3u && fbDepth == 32u && (fbWidth != 3840u || fbHeight != 2160u)) {
			const uint32_t beEn = regReadDmu(2, rdna4dp4k::kBeEnCntl[inst]);
			const uint32_t hpd = regReadDmu(2, rdna4dp4k::kHpdStatus[inst]);
			const bool lit = rdna4dp4k::boot_connector_lit(inst, beEn, hpd);
			bool fitsBar0 = false, vramOk = false, dpcdOk = false;
			if (lit) {
				IODeviceMemory *bar0 = pciDevice ? pciDevice->getDeviceMemoryWithRegister(kIOPCIConfigBaseAddress0) : nullptr;
				IOByteCount segLen = 0;
				const uint64_t bar0Base = bar0 ? static_cast<uint64_t>(bar0->getPhysicalSegment(0, &segLen, 0)) : 0ull;
				const uint64_t bar0Len = bar0 ? static_cast<uint64_t>(bar0->getLength()) : 0ull;
				fitsBar0 = bar0 && bar0Base != 0ull && fbPhysBase >= bar0Base && rdna4dp4k::vram_base_safe(fbPhysBase - bar0Base, bar0Len, false, 0ull);
				if (fitsBar0) {
					bool haveVb = false; uint64_t vb = 0ull;
					if (OSNumber *vbNum = pciDevice ? OSDynamicCast(OSNumber, pciDevice->getProperty("Navi48,VramBaseOffset")) : nullptr) {
						haveVb = true; vb = vbNum->unsigned64BitValue();
					} else if (OSIterator *it = pciDevice ? pciDevice->getChildIterator(gIOServicePlane) : nullptr) {
						while (OSObject *o = it->getNextObject()) {
							if (IOService *s = OSDynamicCast(IOService, o)) if (s->metaCast("Navi48Bringup")) {
								if (OSNumber *vbNum2 = OSDynamicCast(OSNumber, s->getProperty("Navi48,VramBaseOffset"))) { haveVb = true; vb = vbNum2->unsigned64BitValue(); }
								break;
							}
						}
						it->release();
					}
					vramOk = rdna4dp4k::vram_base_safe(fbPhysBase - bar0Base, bar0Len, haveVb, vb);
					if (vramOk) {
						struct Dp4kCtx { RDNA4FB *o; uint8_t i; } ctx { this, inst };
						EdidAux::Transport io { &ctx, [](void *p, uint8_t a, uint32_t ad, const uint8_t *d, uint8_t sz, uint8_t *r, uint8_t cap, uint8_t *act) -> int {
							auto *c = static_cast<Dp4kCtx *>(p); return c->o->auxTransaction(c->i, a, ad, d, sz, r, cap, act); }, [](void *, unsigned us) { IODelay(us); } };
						dpcdOk = rdna4dp4k::probe_dpcd_4k_dsc(io, edid);
						dp4kPromoteResize = dpcdOk;
					}
				}
			}
			FBLOG("edid: dp4k: AUX%u beEn=0x%x hpd=0x%x lit=%u fitsBar0=%u vramOk=%u dpcdOk=%u -> resize=%u",
			      (unsigned)inst, beEn, hpd, (unsigned)lit, (unsigned)fitsBar0, (unsigned)vramOk, (unsigned)dpcdOk, (unsigned)dp4kPromoteResize);
		}
		if (roleSwapResize || dp4kPromoteResize) {
			// The console becomes 3840 x 2160 at the same base before macOS or the kernel driver use its size: the 4K scans it on pipe 0.
			PE_Video video {};
			IOPlatformExpert *platform = getPlatform();
			if (platform && platform->getConsoleInfo(&video) == kIOReturnSuccess && video.v_width == fbWidth && video.v_height == fbHeight) {
				PE_Video big = video;
				big.v_width = 3840u; big.v_height = 2160u; big.v_rowBytes = 3840u * 4u; big.v_length = 3840u * 4u * 2160u;
				// Until the kernel driver lights the 4K, the firmware's display (pipe 0) still scans this memory with ITS stride. The
				// console drawn at the 4K stride read with the old one is the garbled picture of the first ~20 s. So the boot picture is
				// first copied to the centre of the 4K layout (below the rows the firmware shows: no visible change), then pipe 0 reads
				// the 4K stride from the centre (pitch 3840, viewport start (960,540)): the same picture, whole, and what the console
				// draws later (centred) shows there too. The margins are filled with the background afterwards. The light reprograms
				// pipe 0 entirely (viewport start 0, pitch 3840), so nothing of this outlives it.
				const uint32_t oldW = (uint32_t)video.v_width, oldH = (uint32_t)video.v_height, oldRow = (uint32_t)video.v_rowBytes;
				// A verbose boot (-v) is a TEXT console: after the size change the kernel starts its text again at the top left of the 4K
				// frame, without clearing. There the firmware's display reads the top left quarter and the whole frame is cleared to black
				// (the old text is not kept: mixed with the new lines it was the unreadable picture). A graphic boot keeps its picture, centred.
				uint32_t verboseArg = 0;
				const bool textBoot = PE_parse_boot_argn("-v", &verboseArg, sizeof(verboseArg));
				const uint32_t ox = textBoot ? 0u : (3840u - oldW) / 2u, oy = textBoot ? 0u : (2160u - oldH) / 2u;
				const uint32_t pitch0 = regReadDmu(2, 0x0607), vst0 = regReadDmu(2, 0x05e9), dim0 = regReadDmu(2, 0x05eb);
				const bool pipeMatches = pitch0 != 0xFFFFFFFFu && vst0 == 0u && oldW <= 3840u && oldH <= 2160u && oldRow == oldW * 4u &&
				                         (pitch0 & 0x3fffu) + 1u == oldW && dim0 == ((oldH << 16) | oldW);
				IOMemoryMap *cmap = nullptr;
				// The console base carries flag bits in its low bits (0x...001 here): the frame starts at the page, as captureConsoleInfo takes it.
				const uint64_t cpage = static_cast<uint64_t>(video.v_baseAddr) & ~0xFFFULL, cdelta = 0;
				if (pipeMatches) {
					IODeviceMemory *cmem = IODeviceMemory::withRange(cpage, cdelta + static_cast<uint64_t>(big.v_length));
					if (cmem) { cmap = cmem->map(kIOMapWriteCombineCache); cmem->release(); }
				}
				bool recentred = false;
				uint32_t bg = 0;
				if (cmap) {
					uint8_t *b = reinterpret_cast<uint8_t *>(cmap->getVirtualAddress()) + cdelta;
					const uint64_t oldBytes = static_cast<uint64_t>(oldH) * oldRow, allBytes = static_cast<uint64_t>(big.v_length);
					auto black = [&](uint64_t off, uint64_t bytes) {
						volatile uint32_t *q = reinterpret_cast<volatile uint32_t *>(b + off);
						for (uint64_t k = 0; k < bytes / 4u; ++k) q[k] = 0u;
					};
					if (textBoot) black(oldBytes, allBytes - oldBytes);       // everything the firmware's display does not show yet
					else {
						bg = *reinterpret_cast<volatile uint32_t *>(b);
						// Bottom-up: every destination row lies at or above its source (larger stride, positive offsets).
						for (uint32_t y = oldH; y-- > 0;)
							memmove(b + (static_cast<uint64_t>(y + oy) * 15360u) + ox * 4u, b + static_cast<uint64_t>(y) * oldRow, oldW * 4u);
					}
					// HUBP latches its double-buffered surface registers (pitch, viewport) with a flip: the new values are written, then the
					// SAME surface address (high, then low: the low write arms it) makes the flip at the next vertical blank.
					const uint32_t flip0 = regReadDmu(2, 0x0613), lock0 = regReadDmu(2, 0x1b89);
					const uint32_t ahi = regReadDmu(2, 0x060b), alo = regReadDmu(2, 0x060a);
					regWriteDmu(2, 0x0607, (pitch0 & ~0x3fffu) | 0x0effu);
					regWriteDmu(2, 0x05e9, (oy << 16) | ox);
					regWriteDmu(2, 0x060b, ahi);
					regWriteDmu(2, 0x060a, alo);
					uint32_t flip1 = 0, waited = 0;
					for (; waited < 100u; ++waited) {
						flip1 = regReadDmu(2, 0x0613);
						if (flip1 == 0xFFFFFFFFu || !(flip1 & 0x100u)) break;
						IOSleep(1);
					}
					FBLOG("edid: role swap: pipe 0 flip at the 4K stride: flip control 0x%08x -> 0x%08x after %u ms (update lock 0x%08x), pitch 0x%08x start 0x%08x, in use 0x%08x%08x (address 0x%08x%08x)",
					      flip0, flip1, waited, lock0, regReadDmu(2, 0x0607), regReadDmu(2, 0x05e9), regReadDmu(2, 0x061d), regReadDmu(2, 0x061c), ahi, alo);
					if (textBoot) black(0, oldBytes);                         // the old text, now read at the 4K stride: black before the kernel writes again
					recentred = true;
				} else FBLOG("edid: role swap: pipe 0 is not the console's plain scan-out (pitch 0x%08x start 0x%08x size 0x%08x, console %ux%u row %u): not re-centred",
				             pitch0, vst0, dim0, oldW, oldH, oldRow);
				const IOReturn rc = platform->setConsoleInfo(&big, kPEBaseAddressChange);
				PE_Video now {};
				const bool resized = rc == kIOReturnSuccess && platform->getConsoleInfo(&now) == kIOReturnSuccess && now.v_width == 3840u && now.v_height == 2160u;
				if (cmap) {
					uint8_t *b = reinterpret_cast<uint8_t *>(cmap->getVirtualAddress()) + cdelta;
					if (resized && textBoot) {
						FBLOG("edid: role swap: verbose boot: the 4K console is cleared and the firmware's display reads its top left %ux%u (pitch 3840; was pitch %u) until the light",
						      oldW, oldH, (pitch0 & 0x3fffu) + 1u);
						const uint32_t one = 1u;
						setProperty("RDNA4,ConsoleRecentred", const_cast<uint32_t *>(&one), sizeof(one));
					} else if (resized) {
						auto fill = [&](uint64_t off, uint64_t bytes) {
							volatile uint32_t *q = reinterpret_cast<volatile uint32_t *>(b + off);
							for (uint64_t k = 0; k < bytes / 4u; ++k) q[k] = bg;
						};
						fill(0, static_cast<uint64_t>(oy) * 15360u);
						for (uint32_t y = oy; y < oy + oldH; ++y) {
							fill(static_cast<uint64_t>(y) * 15360u, ox * 4u);
							fill(static_cast<uint64_t>(y) * 15360u + (ox + oldW) * 4u, (3840u - ox - oldW) * 4u);
						}
						fill(static_cast<uint64_t>(oy + oldH) * 15360u, static_cast<uint64_t>(2160u - oy - oldH) * 15360u);
						FBLOG("edid: role swap: the firmware's display reads the 4K console from its centre (pitch 3840, start %u,%u; was pitch %u): the boot picture stays whole until the light",
						      ox, oy, (pitch0 & 0x3fffu) + 1u);
						const uint32_t one = 1u;
						setProperty("RDNA4,ConsoleRecentred", const_cast<uint32_t *>(&one), sizeof(one));
					} else if (recentred) {
						// The console keeps its size: pipe 0 back to it (the original rows were not touched).
						regWriteDmu(2, 0x05e9, vst0);
						regWriteDmu(2, 0x0607, pitch0);
						regWriteDmu(2, 0x060b, regReadDmu(2, 0x060b));
						regWriteDmu(2, 0x060a, regReadDmu(2, 0x060a));
					}
					cmap->release();
				}
				if (resized) {
					FBLOG("edid: role swap: the console %ux%u is now 3840x2160 (stride 15360) at the same base", (unsigned)fbWidth, (unsigned)fbHeight);
					fbWidth = 3840u; fbHeight = 2160u; fbRowBytes = 3840u * 4u; fbLength = static_cast<uint64_t>(fbRowBytes) * fbHeight;
					if (roleSwapResize || (dp4kPromoteResize && cacheChosen)) cacheFitsFb = false;      // the first choice (the firmware's / unlit display) no longer fits the console
					setProperty("Console,Width", static_cast<uint64_t>(fbWidth), 32);
					setProperty("Console,Height", static_cast<uint64_t>(fbHeight), 32);
					setProperty("Console,RowBytes", static_cast<uint64_t>(fbRowBytes), 32);
					setProperty("Console,Length", fbLength, 64);
					const uint32_t one = 1u;
					setProperty("RDNA4,ConsoleResized", const_cast<uint32_t *>(&one), sizeof(one));
				} else FBLOG("edid: role swap: the console could not be resized (rc 0x%x): the first choice stays", rc);
			}
		}
		char key[40];
		const bool fitsFb = t.hActive == fbWidth && t.vActive == fbHeight && fbWidth != 0;
		const bool retake = cacheChosen && viaAux && fitsFb && !cacheFitsFb && !cacheRetaken;
		if (retake) {
			cacheRetaken = true;
			FBLOG("edid: connector %zu (%s%u) is the console's size %ux%u and the first choice (AUX%u) is not: it becomes the main display's EDID",
			      i, bus, inst, (unsigned)fbWidth, (unsigned)fbHeight, (unsigned)sinkAuxInst);
			setProperty("RDNA4,MainEdidRetaken", static_cast<unsigned long long>(inst), 32);
			edidLen = 0;
		}
		if (!cacheChosen || retake) {
			cacheChosen = true;
			cacheFitsFb = fitsFb;
			if (viaAux) {
				// Power targets the selected sink even if extension acquisition fails.
				sinkAuxInst = inst;
				sinkAuxValid = true;
				if(cacheAuxEDID(inst, edid)) {
					// The COMPLETE EDID next to the base block ("EDID,AUX<n>" stays 128 bytes: every reader of it expects that).
					// The kernel driver builds the main monitor's own rate list from it (Navi48MainRates.h): with the base block alone a
					// monitor whose high rates are in the extension listed 60 Hz only (GB-2717FF alone on DisplayPort, 4 Dec 2026).
					snprintf(key, sizeof(key), "EDID,%s%u-Full", bus, inst);
					setProperty(key, edidData, static_cast<unsigned int>(edidLen));
					captureDpcdCapabilities(inst, edid);
				}
			} else {
				// Preserve the HDMI/DVI hardware-I2C path and its existing scope.
				memcpy(edidData, edid, 128);
				edidLen = 128;
				if (edid[126] > 0 && readEDIDI2C(inst, edidData + 128, 128, 128))
					edidLen = 256;
			}
		}
		// Publish EDID,%s%u AFTER resize, Console,* update, EDID-Full, and DPCD reads finish so
		// waking Navi48Bringup::nativeBoot() sees settled geometry and never races AUX hardware.
		snprintf(key, sizeof(key), "EDID,%s%u", bus, inst);
		setProperty(key, edid, sizeof(edid));
		snprintf(key, sizeof(key), "EDID,%s%u-Vendor", bus, inst);
		setProperty(key, mfg);
	}
	if (!any)
		FBLOG("edid: no sink EDID read on any connector");
}

namespace {
// DC_I2C hardware engine (dcn_4_1_0_offset.h, all base_idx 2). One shared
// engine; per-DDC-line SETUP/SPEED registers plus a DDC_SELECT mux.
constexpr uint32_t kI2cControl     = 0x1e98;
constexpr uint32_t kI2cArbitration = 0x1e99;
constexpr uint32_t kI2cSwStatus    = 0x1e9b;
constexpr uint32_t kI2cSpeedBase   = 0x1ea2;  // + 2*line
constexpr uint32_t kI2cSetupBase   = 0x1ea3;  // + 2*line
constexpr uint32_t kI2cTxn0        = 0x1eae;  // txn N at +N
constexpr uint32_t kI2cDataReg     = 0x1eb2;

// DC_I2C_CONTROL fields.
constexpr uint32_t kI2cGo             = 1u << 0;
constexpr uint32_t kI2cSoftReset      = 1u << 1;
constexpr uint32_t kI2cSwStatusReset  = 1u << 3;
constexpr uint32_t kI2cDdcSelectShift = 8;       // [10:8]
constexpr uint32_t kI2cTxnCountShift  = 20;      // [21:20]
// DC_I2C_ARBITRATION fields.
constexpr uint32_t kI2cRwStatusShift  = 2;       // [3:2]: 0 idle, 1 SW, 2 HW
constexpr uint32_t kI2cRwStatusMask   = 0x3u << 2;
constexpr uint32_t kI2cNoQueuedSwGo   = 1u << 4;
constexpr uint32_t kI2cSwUseReq       = 1u << 20;
constexpr uint32_t kI2cSwDoneUsing    = 1u << 21;
// DC_I2C_SW_STATUS fields.
constexpr uint32_t kI2cSwDone         = 1u << 2;
constexpr uint32_t kI2cSwAborted      = 1u << 4;
constexpr uint32_t kI2cSwTimeout      = 1u << 5;
constexpr uint32_t kI2cSwOverflow     = 1u << 7;
constexpr uint32_t kI2cStoppedOnNack  = 1u << 8;
// DC_I2C_DDCx_SETUP fields (DCN values: TIME_LIMIT 3, 9-bit send-reset).
constexpr uint32_t kI2cSetupClkEn     = 1u << 3;   // dcn4.1: engine clock gate
constexpr uint32_t kI2cSetupEnable    = 1u << 6;
constexpr uint32_t kI2cSetupValue     = kI2cSetupEnable | kI2cSetupClkEn |
                                        (1u << 2) | (3u << 24);
// DIO memory low-power control: I2C engine RAM must be out of light sleep
// before the engine responds (DIO_MEM_PWR_CTRL/STATUS bit 0).
constexpr uint32_t kDioMemPwrStatus   = 0x1edd;
constexpr uint32_t kDioMemPwrCtrl     = 0x1ede;
// DC_I2C_DDCx_SPEED fields.
constexpr uint32_t kI2cSpeed100kHz    = 100;     // kHz, amdgpu's DCN default
// DC_I2C_TRANSACTIONx fields.
constexpr uint32_t kTxnRead           = 1u << 0;
constexpr uint32_t kTxnStopOnNack     = 1u << 8;
constexpr uint32_t kTxnStart          = 1u << 12;
constexpr uint32_t kTxnStop           = 1u << 13;
constexpr uint32_t kTxnCountShift     = 16;      // [25:16]
// DC_I2C_DATA fields.
constexpr uint32_t kI2cDataRead       = 1u << 0;
constexpr uint32_t kI2cDataShiftI2C   = 8;       // [15:8]
constexpr uint32_t kI2cIndexShift     = 16;      // [25:16]
constexpr uint32_t kI2cIndexWrite     = 1u << 31;

// MICROSECOND_TIME_BASE_DIV (DMU base_idx 1): reference for SCL prescale.
constexpr uint32_t kMicrosecondTimeBaseDiv = 0x007b;
} // namespace

bool RDNA4FB::readEDIDI2C(uint8_t line, uint8_t *edid, size_t count,
                             uint8_t start) {
	if (!ipDiscovery.isValid() || !rmmio || count == 0 || count > 256)
		return false;

	const uint32_t rSetup = kI2cSetupBase + 2u * line;
	const uint32_t rSpeed = kI2cSpeedBase + 2u * line;

	// --- wake the engine BEFORE acquiring (dce_i2c_hw setup_engine order).
	// A never-used engine sits in soft reset with its registers write-blocked
	// (arbitration reads 0 and ignores requests — observed on hardware), and
	// its RAM may be in light sleep.
	regWriteDmu(2, kI2cControl, 0);                 // deassert DC_I2C_SOFT_RESET
	uint32_t memPwr = regReadDmu(2, kDioMemPwrCtrl);
	if (memPwr != 0xFFFFFFFF && (memPwr & 1)) {
		regWriteDmu(2, kDioMemPwrCtrl, memPwr & ~1u);  // unforce light sleep
		for (int i = 0; i < 10 && (regReadDmu(2, kDioMemPwrStatus) & 1); i++)
			IODelay(1);
	}
	regWriteDmu(2, rSetup, regReadDmu(2, rSetup) | kI2cSetupClkEn);

	// --- acquire (dce_i2c_hw acquire_engine) ---
	uint32_t arb = regReadDmu(2, kI2cArbitration);
	if (arb == 0xFFFFFFFF)
		return false;
	uint32_t owner = (arb & kI2cRwStatusMask) >> kI2cRwStatusShift;
	if (owner == 2) {        // hardware/DMCU owns the engine
		FBLOG("i2c: line %u: engine owned by HW/DMCU (arb=0x%08x)", line, arb);
		return false;
	}
	if (owner != 1) {
		regWriteDmu(2, kI2cArbitration, arb | kI2cSwUseReq);
		arb = regReadDmu(2, kI2cArbitration);
		if (((arb & kI2cRwStatusMask) >> kI2cRwStatusShift) != 1) {
			FBLOG("i2c: line %u: SW acquire not granted (arb=0x%08x)", line, arb);
			return false;
		}
	}
	auto release = [&]() {
		// Soft reset is safe while SW owns the engine; DONE_USING clears
		// the SW request and hands the engine back.
		regWriteDmu(2, kI2cControl, kI2cSoftReset | kI2cSwStatusReset);
		regWriteDmu(2, rSetup, 0);
		regWriteDmu(2, kI2cArbitration,
		            regReadDmu(2, kI2cArbitration) | kI2cSwDoneUsing);
	};

	// --- engine setup (setup_engine) ---
	regWriteDmu(2, rSetup, kI2cSetupValue);
	regWriteDmu(2, kI2cControl,
	            kI2cSwStatusReset | (static_cast<uint32_t>(line) << kI2cDdcSelectShift));
	regWriteDmu(2, kI2cArbitration,
	            (regReadDmu(2, kI2cArbitration) | kI2cSwUseReq) & ~kI2cNoQueuedSwGo);

	// SCL speed: prescale from the microsecond time base (set_speed). If the
	// time base is unprogrammed, keep whatever speed the firmware left.
	uint32_t mtb = regReadDmu(1, kMicrosecondTimeBaseDiv);
	uint32_t refBase = mtb & 0x7f, xtalDiv = (mtb >> 8) & 0x7f;
	if (mtb != 0xFFFFFFFF && refBase != 0) {
		if (xtalDiv == 0)
			xtalDiv = 2;
		uint32_t prescale = (refBase * 1000 / xtalDiv) / kI2cSpeed100kHz;
		regWriteDmu(2, rSpeed, (prescale << 16) | (2u << 8) | 2u);
	}

	// --- queue both transactions, then a single GO (process_transaction /
	// execute_transaction): [START 0xA0 <start>] [START 0xA1 read*count STOP]
	regWriteDmu(2, kI2cTxn0,
	            kTxnStopOnNack | kTxnStart | (1u << kTxnCountShift));
	regWriteDmu(2, kI2cTxn0 + 1,
	            kTxnStopOnNack | kTxnStart | kTxnRead | kTxnStop |
	            (static_cast<uint32_t>(count) << kTxnCountShift));
	// Data FIFO: address bytes carry the R/W bit in bit 0.
	regWriteDmu(2, kI2cDataReg, kI2cIndexWrite | (0xA0u << kI2cDataShiftI2C));
	regWriteDmu(2, kI2cDataReg, static_cast<uint32_t>(start) << kI2cDataShiftI2C);
	regWriteDmu(2, kI2cDataReg, 0xA1u << kI2cDataShiftI2C);

	uint32_t ctl = (static_cast<uint32_t>(line) << kI2cDdcSelectShift) |
	               (1u << kI2cTxnCountShift);  // TRANSACTION_COUNT = 2-1
	regWriteDmu(2, kI2cControl, ctl);
	regWriteDmu(2, kI2cControl, ctl | kI2cGo);

	// --- poll for completion. 129 bytes at 100 kHz is ~12 ms; allow 100 ms.
	uint32_t sts = 0;
	bool done = false;
	for (int i = 0; i < 10000; i++) {
		sts = regReadDmu(2, kI2cSwStatus);
		if (sts & (kI2cStoppedOnNack | kI2cSwTimeout | kI2cSwAborted | kI2cSwOverflow))
			break;
		if (sts & kI2cSwDone) { done = true; break; }
		IODelay(10);
	}
	if (!done || (sts & (kI2cStoppedOnNack | kI2cSwTimeout | kI2cSwAborted | kI2cSwOverflow))) {
		FBLOG("i2c: line %u: transaction failed (sw_status=0x%08x%s)", line, sts,
		      (sts & kI2cStoppedOnNack) ? ", NACK" : !done ? ", poll timeout" : "");
		release();
		return false;
	}

	// --- read the reply FIFO (process_channel_reply): the read data starts
	// after the 3 bytes we wrote (0xA0, start, 0xA1).
	regWriteDmu(2, kI2cDataReg,
	            kI2cIndexWrite | kI2cDataRead | (3u << kI2cIndexShift));
	for (size_t i = 0; i < count; i++)
		edid[i] = static_cast<uint8_t>(
		    (regReadDmu(2, kI2cDataReg) >> kI2cDataShiftI2C) & 0xff);

	release();
	return true;
}

void RDNA4FB::dumpModeState() {
	uint32_t on = 0;
	if (!PE_parse_boot_argn("rdna4-modedump", &on, sizeof(on)) || on == 0)
		return;
	if (!ipDiscovery.isValid() || !rmmio)
		return;

	// dcn_4_1_0_offset.h. OTG stride 0x80, DIG stride 0x124, HUBPREQ stride
	// 0xdc, all base_idx 2; DCCG per-OTG pixel-rate regs are base_idx 1.
	FBLOG("mode: --- mode-setting register survey (read-only) ---");
	for (uint32_t i = 0; i < 4; i++) {
		uint32_t o = i * 0x80;
		FBLOG("mode: OTG%u ctl=0x%08x master_en=0x%08x h_total=0x%08x "
		      "h_blank=0x%08x h_sync=0x%08x v_total=0x%08x v_blank=0x%08x "
		      "v_sync=0x%08x", i,
		      regReadDmu(2, 0x1b43 + o), regReadDmu(2, 0x1b5d + o),
		      regReadDmu(2, 0x1b2a + o), regReadDmu(2, 0x1b2b + o),
		      regReadDmu(2, 0x1b2c + o), regReadDmu(2, 0x1b2f + o),
		      regReadDmu(2, 0x1b38 + o), regReadDmu(2, 0x1b39 + o));
	}
	for (uint32_t i = 0; i < 4; i++) {
		uint32_t d = i * 0x124;
		FBLOG("mode: DIG%u fe_cntl=0x%08x fe_clk=0x%08x fe_en=0x%08x "
		      "hdmi_ctl=0x%08x be_cntl=0x%08x be_clk=0x%08x be_en=0x%08x "
		      "tmds=0x%08x", i,
		      regReadDmu(2, 0x2093 + d), regReadDmu(2, 0x2094 + d),
		      regReadDmu(2, 0x2095 + d), regReadDmu(2, 0x209e + d),
		      regReadDmu(2, 0x20bc + d), regReadDmu(2, 0x20bb + d),
		      regReadDmu(2, 0x20bd + d), regReadDmu(2, 0x20e4 + d));
	}
	FBLOG("mode: DCCG dp_dto phase/modulo = [0x%08x/0x%08x 0x%08x/0x%08x "
	      "0x%08x/0x%08x 0x%08x/0x%08x]",
	      regReadDmu(1, 0x0081), regReadDmu(1, 0x0082),
	      regReadDmu(1, 0x0085), regReadDmu(1, 0x0086),
	      regReadDmu(1, 0x0089), regReadDmu(1, 0x008a),
	      regReadDmu(1, 0x008d), regReadDmu(1, 0x008e));
	for (uint32_t i = 0; i < 4; i++) {
		uint32_t h = i * 0xdc;
		FBLOG("mode: HUBP%u pitch=0x%08x addr=0x%08x addr_hi=0x%08x", i,
		      regReadDmu(2, 0x0607 + h), regReadDmu(2, 0x060a + h),
		      regReadDmu(2, 0x060b + h));
	}
	FBLOG("mode: DCCG otg_pixel_rate=[0x%08x 0x%08x 0x%08x 0x%08x]",
	      regReadDmu(1, 0x0080), regReadDmu(1, 0x0084),
	      regReadDmu(1, 0x0088), regReadDmu(1, 0x008c));
	FBLOG("mode: DCCG dtbclk_p=0x%08x symclk32_se=0x%08x dpstreamclk=0x%08x "
	      "phyasymclk=0x%08x gate_disable=0x%08x",
	      regReadDmu(1, 0x0068), regReadDmu(1, 0x0065),
	      regReadDmu(1, 0x004a), regReadDmu(1, 0x0052),
	      regReadDmu(1, 0x0074));
	FBLOG("mode: hdmicharclk=[0x%08x 0x%08x 0x%08x 0x%08x]",
	      regReadDmu(2, 0x004a), regReadDmu(2, 0x004b),
	      regReadDmu(2, 0x004c), regReadDmu(2, 0x004d));
	// DMUB display microcontroller: the VBIOS ships no display command
	// tables (verified via make test), so PHY/PLL work on DCN4 goes through
	// DMUB mailbox commands — IF a firmware is loaded and running. Nonzero
	// CNTL enable / inbox base+pointers / scratch means the GOP left DMUB
	// alive and route (a) is viable; all-zero means route (b) (register-level
	// PHY bring-up from lit-pipe diffs).
	FBLOG("mode: DMCUB cntl=0x%08x cntl2=0x%08x inbox1 base=0x%08x size=0x%08x "
	      "wptr=0x%08x rptr=0x%08x scratch0=0x%08x",
	      regReadDmu(2, 0x01f6), regReadDmu(2, 0x0200),
	      regReadDmu(2, 0x01d4), regReadDmu(2, 0x01d5),
	      regReadDmu(2, 0x01d6), regReadDmu(2, 0x01d7),
	      regReadDmu(2, 0x01e3));
	FBLOG("mode: --- end survey ---");
}

// ---------------------------------------------------------------------------
// DMUB mailbox (display firmware)
// ---------------------------------------------------------------------------

// Indirect VRAM access through MM_INDEX/MM_DATA (BIF_BX_PF0, BAR5 bytes
// 0x0 / 0x4 / 0x18) — amdgpu_device_mm_access. Reaches any VRAM byte
// through the register BAR; the way to touch the DMUB ring in top-of-VRAM
// firmware memory that the 256 MiB CPU aperture cannot map.
uint32_t RDNA4FB::vramRead32(uint64_t pos) {
	rmmio[0x18 / 4] = static_cast<uint32_t>(pos >> 31);
	rmmio[0]        = (static_cast<uint32_t>(pos) & 0x7ffffffc) | 0x80000000u;
	return rmmio[1];
}

void RDNA4FB::vramWrite32(uint64_t pos, uint32_t value) {
	rmmio[0x18 / 4] = static_cast<uint32_t>(pos >> 31);
	rmmio[0]        = (static_cast<uint32_t>(pos) & 0x7ffffffc) | 0x80000000u;
	rmmio[1]        = value;
}

// rdna4-smuping=1: first contact with the SMU power-management firmware
// (MP1 mailbox, smu_v14_0_send_msg_with_param protocol; offsets from
// mp_14_0_2_offset.h, port informed by lemonade-sdk/mac-amdgpu, MIT).
// Read-only: TestMessage plus two version queries — no DPM state is
// touched, so the live display is unaffected. A responding SMU is the
// prerequisite for the clocks/power roadmap item.
// rdna4-ihdump=1: read-only survey of the interrupt delivery landscape —
// the prerequisite map for replacing the timer-emulated VBL with real
// vertical-blank interrupts (IH v7 ring + MSI, as brought up on this die
// by lemonade-sdk/mac-amdgpu). Dumps the OSSSYS IH ring state (did the
// GOP leave an interrupt ring configured? — usually not), the per-OTG
// vertical-interrupt line config on the DCN side, and the PCI MSI/MSI-X
// capability state. Writes nothing.
// rdna4-pspdump=1: read-only survey of the PSP (security processor) —
// the gatekeeper for loading fresh firmware (a current dmub_dcn401.bin
// would replace the limited GOP DMUB). Registers are the MPASP scratch
// block (mp_14_0_2_offset.h, MP0 base_idx 0), semantics per upstream
// psp_v14_0.c and lemonade-sdk/mac-amdgpu (MIT), which drove the full
// LOAD_IP_FW chain on this die from macOS. Nothing is written: this only
// answers "is the GOP-posted PSP alive and command-able?".
void RDNA4FB::dumpPSP() {
	uint32_t on = 0;
	if (!PE_parse_boot_argn("rdna4-pspdump", &on, sizeof(on)) || on == 0)
		return;
	if (!ipDiscovery.isValid() || !rmmio)
		return;

	auto psp = [&](uint32_t dword) -> uint32_t {
		uint32_t off;
		if (!ipDiscovery.regByteOffset(IpDiscovery::HwMp0, 0, 0, dword, off) ||
		    off + 4 > rmmioSize)
			return 0xFFFFFFFF;
		return rmmio[off / 4];
	};

	uint32_t boot = psp(0x0063);   // C2PMSG_35: bit31 = bootloader ready
	uint32_t sol  = psp(0x0091);   // C2PMSG_81: nonzero = sOS alive (build stamp)
	uint32_t ring = psp(0x0080);   // C2PMSG_64: GPCOM ring status
	FBLOG("psp: boot(C2PMSG_35)=0x%08x sos(C2PMSG_81)=0x%08x ring(C2PMSG_64)=0x%08x",
	      boot, sol, ring);
	FBLOG("psp: ring regs 69/70/71 = 0x%08x 0x%08x 0x%08x, fw ver 58/59 = "
	      "0x%08x 0x%08x",
	      psp(0x0085), psp(0x0086), psp(0x0087), psp(0x007a), psp(0x007b));
	FBLOG("psp: verdict: bootloader %s, sOS %s, GPCOM ring %s",
	      (boot & 0x80000000u) ? "READY" : "not ready",
	      sol ? "ALIVE" : "not running",
	      (ring & 0x80000000u) ? "configured" : "not configured");
	if (sol) {
		setProperty("PSP,SOSVersion", static_cast<uint64_t>(sol), 32);
		setProperty("PSP,Alive", true);
	}
}

void RDNA4FB::dumpIH() {
	uint32_t on = 0;
	if (!PE_parse_boot_argn("rdna4-ihdump", &on, sizeof(on)) || on == 0)
		return;
	if (!ipDiscovery.isValid() || !rmmio)
		return;

	// OSSSYS IH ring registers (osssys_7_0_0_offset.h, base_idx 0).
	auto ihRead = [&](uint32_t dword) -> uint32_t {
		uint32_t off;
		if (!ipDiscovery.regByteOffset(IpDiscovery::HwOsssys, 0, 0, dword, off) ||
		    off + 4 > rmmioSize)
			return 0xFFFFFFFF;
		return rmmio[off / 4];
	};
	FBLOG("ih: RB cntl=0x%08x base=0x%08x/%08x rptr=0x%08x wptr=0x%08x "
	      "doorbell=0x%08x cntl2=0x%08x status=0x%08x",
	      ihRead(0x0080), ihRead(0x0083), ihRead(0x0084),
	      ihRead(0x0081), ihRead(0x0082), ihRead(0x0087),
	      ihRead(0x00a8), ihRead(0x00c2));

	// DCN-side vertical interrupt lines for the live OTG: three independent
	// lines, each with a raster position trigger and an enable. amdgpu uses
	// line 0 for VUPDATE-ish events, line 2 for the VBLANK the DRM core
	// consumes. All-zero controls mean the GOP never enabled any of them.
	FBLOG("ih: OTG0 vline0 pos=0x%08x ctl=0x%08x  vline1 pos=0x%08x ctl=0x%08x  "
	      "vline2 pos=0x%08x ctl=0x%08x",
	      regReadDmu(2, 0x1b5f), regReadDmu(2, 0x1b60),
	      regReadDmu(2, 0x1b61), regReadDmu(2, 0x1b62),
	      regReadDmu(2, 0x1b63), regReadDmu(2, 0x1b64));

	// PCI interrupt capability state: MSI (cap 0x05) and MSI-X (cap 0x11).
	// A kext receives these via IOInterruptEventSource once enabled; this
	// records what the config space offers before we ever touch it.
	if (pciDevice) {
		IOByteCount capMsi = 0, capMsix = 0;
		uint32_t msiCtl = 0, msixCtl = 0;
		if (pciDevice->extendedFindPCICapability(0x05, &capMsi) && capMsi)
			msiCtl = pciDevice->configRead32(static_cast<uint8_t>(capMsi));
		if (pciDevice->extendedFindPCICapability(0x11, &capMsix) && capMsix)
			msixCtl = pciDevice->configRead32(static_cast<uint8_t>(capMsix));
		FBLOG("ih: pci msi cap@0x%x ctl=0x%08x, msi-x cap@0x%x ctl=0x%08x",
		      (uint32_t)capMsi, msiCtl, (uint32_t)capMsix, msixCtl);
	}
}

void RDNA4FB::smuPing() {
	uint32_t on = 0;
	if (!PE_parse_boot_argn("rdna4-smuping", &on, sizeof(on)) || on == 0)
		return;
	if (!ipDiscovery.isValid() || !rmmio) {
		FBLOG("smu: MMIO/discovery unavailable, skipping ping");
		return;
	}

	// regMP1_SMN_C2PMSG_66/82/90, all BASE_IDX 1 (base 0 routes the writes
	// to a different physical register and the SMU never answers).
	uint32_t regMsg, regParam, regResp;
	if (!ipDiscovery.regByteOffset(IpDiscovery::HwMp1, 0, 1, 0x0082, regMsg) ||
	    !ipDiscovery.regByteOffset(IpDiscovery::HwMp1, 0, 1, 0x0092, regParam) ||
	    !ipDiscovery.regByteOffset(IpDiscovery::HwMp1, 0, 1, 0x009a, regResp)) {
		FBLOG("smu: MP1 base_idx 1 not in discovery table");
		return;
	}
	FBLOG("smu: mailbox msg@0x%x param@0x%x resp@0x%x", regMsg, regParam, regResp);
	if (regMsg + 4 > rmmioSize || regParam + 4 > rmmioSize || regResp + 4 > rmmioSize) {
		FBLOG("smu: mailbox outside BAR5 aperture");
		return;
	}

	// One message exchange: clear resp, stage param, kick, poll resp.
	// Response codes: 1 OK, 0xFF failed, 0xFE unknown cmd, 0xFD prereq,
	// 0xFC busy.
	auto send = [&](uint32_t msgId, uint32_t param, uint32_t *ret) -> uint32_t {
		rmmio[regResp / 4]  = 0;
		rmmio[regParam / 4] = param;
		rmmio[regMsg / 4]   = msgId;
		uint32_t resp = 0;
		for (int i = 0; i < 500; i++) {         // 500 ms budget
			resp = rmmio[regResp / 4];
			if (resp != 0)
				break;
			IOSleep(1);
		}
		if (ret)
			*ret = rmmio[regParam / 4];
		return resp;
	};

	// PPSMC message ids (smu_v14_0_2_ppsmc.h): TestMessage=1,
	// GetSmuVersion=2, GetDriverIfVersion=3.
	uint32_t ret = 0;
	uint32_t resp = send(0x1, 0xC0FFEE, &ret);
	if (resp != 1) {
		FBLOG("smu: TestMessage resp=0x%02x — PMFW not answering (ret=0x%08x)",
		      resp, ret);
		return;
	}
	FBLOG("smu: PING OK — TestMessage acked (ret=0x%08x)", ret);

	if (send(0x2, 0, &ret) == 1) {
		FBLOG("smu: PMFW version 0x%08x (%u.%u.%u)", ret,
		      (ret >> 16) & 0xff, (ret >> 8) & 0xff, ret & 0xff);
		setProperty("SMU,FirmwareVersion", static_cast<uint64_t>(ret), 32);
	}
	if (send(0x3, 0, &ret) == 1) {
		FBLOG("smu: driver interface version 0x%08x", ret);
		setProperty("SMU,DriverIfVersion", static_cast<uint64_t>(ret), 32);
	}
	setProperty("SMU,Verified", true);
}

// rdna4-dmubhist=1: read-only decode of the GOP's own DMUB command history.
// The inbox1 ring still holds every command the GOP issued to bring up the
// DP0 display (wptr bytes worth, 64 each), and the GOP does display bring-up
// entirely through this ring (VBIOS-family commands). Decoding them yields
// the exact, firmware-accepted mode-set recipe for THIS silicon — the
// template to adapt for the HDMI pipe. Pure MM_INDEX reads; writes nothing.
void RDNA4FB::dmubHistory() {
	uint32_t on = 0;
	if (!PE_parse_boot_argn("rdna4-dmubhist", &on, sizeof(on)) || on == 0)
		return;
	if (!ipDiscovery.isValid() || !rmmio)
		return;

	uint32_t wptr = regReadDmu(2, 0x01d6);
	if (wptr == 0 || wptr > 0x2000 || (wptr % Dmub::kCmdSize) != 0) {
		FBLOG("dmub-hist: wptr 0x%x not a sane command count", wptr);
		return;
	}
	uint64_t region4Mc = regReadDmu(2, 0x0196) |
	    (static_cast<uint64_t>(regReadDmu(2, 0x0197)) << 32);
	uint64_t vramMcBase =
	    static_cast<uint64_t>(regReadDmu(2, 0x0475) & 0xffffff) << 24;
	if (region4Mc <= vramMcBase) {
		FBLOG("dmub-hist: region4 mc below vram base");
		return;
	}
	uint64_t ringBase = region4Mc - vramMcBase;
	uint32_t count = wptr / Dmub::kCmdSize;
	FBLOG("dmub-hist: decoding %u GOP commands from vram+0x%llx", count, ringBase);

	for (uint32_t c = 0; c < count && c < 40; c++) {
		uint64_t slot = ringBase + static_cast<uint64_t>(c) * Dmub::kCmdSize;
		uint32_t hdr = vramRead32(slot);
		uint8_t  type    = hdr & 0xff;
		uint8_t  subType = (hdr >> 8) & 0xff;
		uint8_t  payload = (hdr >> 24) & 0x3f;
		uint32_t d1 = vramRead32(slot + 4),  d2 = vramRead32(slot + 8);
		uint32_t d3 = vramRead32(slot + 12), d4 = vramRead32(slot + 16);
		uint32_t d5 = vramRead32(slot + 20), d6 = vramRead32(slot + 24);
		FBLOG("dmub-hist: [%02u] hdr=0x%08x %-30s pl=%u  %08x %08x %08x %08x %08x %08x",
		      c, hdr, Dmub::cmdLabel(type, subType), payload,
		      d1, d2, d3, d4, d5, d6);
	}
	FBLOG("dmub-hist: --- end (this is the DP0 bring-up recipe to adapt for HDMI) ---");
}

// rdna4-dmubver=1: read-only fingerprint of the GOP-loaded DMUB firmware so
// its command dialect can be matched against the amdgpu-loaded DMUB on the
// Debian dual-boot. amdgpu's captured HDMI modeset uses mainline VBIOS
// subtypes (0 encoder / 1 transmitter / 2 pixel-clock), but that is a
// different firmware blob than the GOP's — whose own DP0 bring-up spoke
// subtypes 6/10/12/16. If the two firmware versions match, the mainline
// recipe is safe to replay against this DMUB; if not, the GOP has its own
// dialect and the capture is reference-only. DMUB surfaces build/version/
// boot state in the DMCUB_SCRATCH bank (SCRATCH0 = boot status; higher
// slots carry version/build markers on most builds). Pure register reads —
// no ring traffic, no state change, safe alongside the live DP0 console.
void RDNA4FB::dumpDmubVersion() {
	uint32_t on = 0;
	if (!PE_parse_boot_argn("rdna4-dmubver", &on, sizeof(on)) || on == 0)
		return;
	if (!rmmio)
		return;

	// DMCUB_SCRATCH0 is DMU dword 0x01e3; the bank runs consecutively up to
	// DMCUB_CNTL at 0x01f6 (SCRATCH0..SCRATCH18).
	constexpr uint32_t kScratch0 = 0x01e3;
	for (uint32_t i = 0; i < 18; i += 6) {
		FBLOG("dmubver: SCRATCH%02u-%02u = 0x%08x 0x%08x 0x%08x 0x%08x 0x%08x 0x%08x",
		      i, i + 5,
		      regReadDmu(2, kScratch0 + i + 0), regReadDmu(2, kScratch0 + i + 1),
		      regReadDmu(2, kScratch0 + i + 2), regReadDmu(2, kScratch0 + i + 3),
		      regReadDmu(2, kScratch0 + i + 4), regReadDmu(2, kScratch0 + i + 5));
	}
	// Enable/boot context plus region4 mc (the ring lives here) — the anchor
	// for the fw-meta read we escalate to if the scratch bank is inconclusive.
	uint64_t region4Mc = regReadDmu(2, 0x0196) |
	    (static_cast<uint64_t>(regReadDmu(2, 0x0197)) << 32);
	FBLOG("dmubver: cntl=0x%08x cntl2=0x%08x region4 mc=0x%llx",
	      regReadDmu(2, 0x01f6), regReadDmu(2, 0x0200), region4Mc);

	// The scratch bank carries boot status, not the firmware version, so it
	// can't answer the dialect question on its own. Escalate: dmub_fw_meta_info
	// is embedded at the tail of the loaded firmware image (magic 0x444D5542
	// "DMUB", then fw_region_size, trace_buffer_size, fw_version). Scan VRAM
	// downward from the region4 (mailbox) anchor for the magic and decode the
	// real fw_version — the apples-to-apples value to diff against Debian's
	// `version=0x...`. Pure MM_INDEX reads, bounded, writes nothing.
	uint64_t vramMcBase =
	    static_cast<uint64_t>(regReadDmu(2, 0x0475) & 0xffffff) << 24;
	if (region4Mc <= vramMcBase) {
		FBLOG("dmubver: region4 mc below vram base — skipping fw-meta scan");
		return;
	}
	uint64_t region4Off = region4Mc - vramMcBase;
	constexpr uint32_t kMetaMagic = 0x444d5542;   // "DMUB"
	constexpr uint64_t kScanBytes = 0x100000;     // 1 MiB below the mailbox
	uint64_t found = 0;
	for (uint64_t off = 4; off <= kScanBytes && off <= region4Off; off += 4) {
		if (vramRead32(region4Off - off) == kMetaMagic) {
			found = region4Off - off;
			break;
		}
	}
	if (!found) {
		FBLOG("dmubver: fw-meta magic not found in 1MiB below region4 "
		      "(widen scan or dump the CW region map)");
		return;
	}
	uint32_t fwRegion = vramRead32(found + 4);
	uint32_t traceBuf = vramRead32(found + 8);
	uint32_t fwVersion = vramRead32(found + 12);
	FBLOG("dmubver: fw-meta @ vram+0x%llx fw_version=0x%08x "
	      "region_size=0x%x trace_buf=0x%x",
	      found, fwVersion, fwRegion, traceBuf);
	FBLOG("dmubver: fw_version 0x%08x %s Debian 0x00010300 — match => same "
	      "blob, mainline VBIOS subtypes 0/1/2 safe to replay",
	      fwVersion, fwVersion == 0x00010300 ? "==" : "!=");
}

void RDNA4FB::dmubPing() {
	uint32_t on = 0;
	if (!PE_parse_boot_argn("rdna4-dmubping", &on, sizeof(on)) || on == 0)
		return;
	if (!ipDiscovery.isValid() || !rmmio) {
		FBLOG("dmub: MMIO unavailable, skipping ping");
		return;
	}

	// The GOP firmware demonstrably services the inbox1 RING (it consumed
	// 0x4c0 bytes of GOP commands) but ignored the register inbox0 on
	// hardware. The ring lives in top-of-VRAM firmware memory (REGION4);
	// reach it via MM_INDEX/MM_DATA indirect VRAM access.
	constexpr uint32_t kInbox1Size = 0x01d5;
	constexpr uint32_t kInbox1Wptr = 0x01d6, kInbox1Rptr = 0x01d7;

	uint32_t inboxSize = regReadDmu(2, kInbox1Size);
	uint32_t wptr = regReadDmu(2, kInbox1Wptr);
	uint32_t rptr = regReadDmu(2, kInbox1Rptr);
	if (inboxSize == 0 || inboxSize > 0x100000 || wptr != rptr ||
	    (wptr % Dmub::kCmdSize) != 0) {
		FBLOG("dmub: inbox not idle/sane (size=0x%x wptr=0x%x rptr=0x%x)",
		      inboxSize, wptr, rptr);
		return;
	}

	// Ring VRAM position: REGION4 (mailbox) MC address minus the VRAM MC
	// base from DCN_VM_FB_LOCATION_BASE (16 MiB units).
	uint64_t region4Mc = regReadDmu(2, 0x0196) |
	    (static_cast<uint64_t>(regReadDmu(2, 0x0197)) << 32);
	uint64_t vramMcBase =
	    static_cast<uint64_t>(regReadDmu(2, 0x0475) & 0xffffff) << 24;
	if (region4Mc <= vramMcBase) {
		FBLOG("dmub: region4 mc 0x%llx below vram base 0x%llx", region4Mc, vramMcBase);
		return;
	}
	uint64_t ringPos = (region4Mc - vramMcBase) + wptr;
	FBLOG("dmub: inbox1 ring at vram+0x%llx (region4 mc 0x%llx), wptr=0x%x",
	      region4Mc - vramMcBase, region4Mc, wptr);

	// Sanity: the entry at rptr-64 was written by the GOP; read it back as
	// proof the MM window reads the same memory the firmware reads.
	if (wptr >= Dmub::kCmdSize)
		FBLOG("dmub: previous GOP command header via MM: 0x%08x",
		      vramRead32(ringPos - Dmub::kCmdSize));

	// Compose QUERY_FEATURE_CAPS at wptr and submit.
	vramWrite32(ringPos, Dmub::headerWord(Dmub::CmdQueryFeatureCaps, 0,
	                                      Dmub::kCmdSize - 4));
	for (uint32_t i = 1; i < Dmub::kCmdSize / 4; i++)
		vramWrite32(ringPos + 4 * i, 0);
	uint32_t rb0 = vramRead32(ringPos);
	if (rb0 != Dmub::headerWord(Dmub::CmdQueryFeatureCaps, 0, Dmub::kCmdSize - 4)) {
		FBLOG("dmub: ring write readback mismatch (0x%08x), aborting", rb0);
		return;
	}

	uint32_t newWptr = (wptr + Dmub::kCmdSize) % inboxSize;
	regWriteDmu(2, kInbox1Wptr, newWptr);

	uint32_t nrptr = rptr;
	for (int i = 0; i < 20000; i++) {
		nrptr = regReadDmu(2, kInbox1Rptr);
		if (nrptr == newWptr)
			break;
		IODelay(10);
	}
	if (nrptr == newWptr)
		FBLOG("dmub: PING OK — rptr advanced 0x%x -> 0x%x; reply: %08x %08x %08x",
		      rptr, nrptr, vramRead32(ringPos), vramRead32(ringPos + 4),
		      vramRead32(ringPos + 8));
	else
		FBLOG("dmub: ping NOT consumed (wptr=0x%x rptr stuck at 0x%x)",
		      newWptr, nrptr);
}

// rdna4-dmubcursor=1: the flanking move for the invisible-cursor saga —
// hand the firmware our cursor register images via DMUB_CMD__UPDATE_CURSOR_
// INFO (two chained ring entries, dc_send_update_cursor_info_to_dmu) and let
// IT program the hardware. A white 64x64 square appearing at (100,100)
// means AMD's own code can light the cursor plane where nine rounds of
// direct programming could not; nothing appearing is decisive the other way.
// Note: the DMUB position layout is x[15:0], y[31:16] — the OPPOSITE of the
// dcn_4_1_0_sh_mask claim; whichever the FW writes is the silicon truth.
void RDNA4FB::dmubCursorTest() {
	uint32_t on = 0;
	if (!PE_parse_boot_argn("rdna4-dmubcursor", &on, sizeof(on)) || on == 0)
		return;
	if (!hwCursorReady || !cursorVram) {
		FBLOG("dmub: cursor test needs rdna4-hwcursor=1 (sprite slot)");
		return;
	}

	// Opaque white 64x64 sprite in the (128-pixel-pitch) slot.
	for (uint32_t i = 0; i < 128 * 128; i++)
		cursorVram[i] = 0;
	for (uint32_t r = 0; r < 64; r++)
		for (uint32_t c = 0; c < 64; c++)
			cursorVram[r * 128 + c] = 0xFFFFFFFFu;

	constexpr uint32_t kInbox1Size = 0x01d5;
	constexpr uint32_t kInbox1Wptr = 0x01d6, kInbox1Rptr = 0x01d7;
	uint32_t inboxSize = regReadDmu(2, kInbox1Size);
	uint32_t wptr = regReadDmu(2, kInbox1Wptr);
	uint32_t rptr = regReadDmu(2, kInbox1Rptr);
	if (inboxSize == 0 || inboxSize > 0x100000 || wptr != rptr) {
		FBLOG("dmub: inbox busy, skipping cursor test");
		return;
	}
	uint64_t region4Mc = regReadDmu(2, 0x0196) |
	    (static_cast<uint64_t>(regReadDmu(2, 0x0197)) << 32);
	uint64_t vramMcBase =
	    static_cast<uint64_t>(regReadDmu(2, 0x0475) & 0xffffff) << 24;
	uint64_t ringBase = region4Mc - vramMcBase;

	// HUBP cursor control image in the DMUB union layout (enable, mode[10:8],
	// pitch[17:16], lines_per_chunk[28:24]; REQ_MODE is not ours to set here).
	const uint32_t hubpCtl = 1u | (hwCursorMode << 8) |
	                         (1u << 16) /*pitch 128px*/ | (3u << 24);
	const uint32_t dppCtl  = 1u | (hwCursorMode << 4);

	uint32_t cmd0[16] = {
		Dmub::headerWord(Dmub::CmdUpdateCursorInfo, 0, 52, false, /*multi=*/true),
		100, 100, 64, 64,          // cursor_rect x,y,w,h
		0,                         // debug flags
		0x00020001,                // enable=1, pipe 0, VERSION_2 (external
		                           // monitor support — v0 makes the FW park
		                           // the cursor, observed on hardware), panel 0
		hubpCtl,
		100u | (100u << 16),       // position: x [15:0], y [31:16] per DMUB
		0,                         // hot spot
		0,                         // dst offset
		dppCtl,
		0,                         // position pipe_idx + padding
		0,                         // otg_inst + padding
		0, 0,
	};
	uint32_t cmd1[16] = {
		Dmub::headerWord(Dmub::CmdUpdateCursorInfo, 0, 24),
		static_cast<uint32_t>(cursorMcAddr >> 32) & 0xffff,   // SURFACE_ADDR_HIGH
		static_cast<uint32_t>(cursorMcAddr),                  // SURFACE_ADDR
		hubpCtl,
		64u | (64u << 16),         // size: width, height
		3u << 8,                   // settings: chunk_hdl_adjust
		dppCtl,
		0, 0, 0, 0, 0, 0, 0, 0, 0,
	};

	for (uint32_t i = 0; i < 16; i++)
		vramWrite32(ringBase + wptr + 4 * i, cmd0[i]);
	uint32_t slot1 = (wptr + Dmub::kCmdSize) % inboxSize;
	for (uint32_t i = 0; i < 16; i++)
		vramWrite32(ringBase + slot1 + 4 * i, cmd1[i]);

	uint32_t newWptr = (wptr + 2 * Dmub::kCmdSize) % inboxSize;
	regWriteDmu(2, kInbox1Wptr, newWptr);

	uint32_t nrptr = rptr;
	for (int i = 0; i < 20000; i++) {
		nrptr = regReadDmu(2, kInbox1Rptr);
		if (nrptr == newWptr)
			break;
		IODelay(10);
	}
	FBLOG("dmub: cursor-info %s (rptr 0x%x -> 0x%x); look for a white 64x64 "
	      "square at (100,100); hubp ctl rb=0x%08x pos rb=0x%08x cm rb=0x%08x",
	      nrptr == newWptr ? "CONSUMED" : "NOT consumed", rptr, nrptr,
	      regReadDmu(2, 0x0679), regReadDmu(2, 0x067d),
	      regReadDmu(2, 0x0cf1));
}

void RDNA4FB::setDisplayPower(bool on, bool allowAux) {
	// Invalidate an I2C request parked after STOP; never lock across IOSleep.
	I2cPowerGuard powerGuard(dpProtocolLock, i2cPowerChanging, i2cPowerEpoch);
	if (!displaySleepEnabled || on == displayPowerOn || !ipDiscovery.isValid() || !rmmio)
		return;
	uint32_t streamReg = (on && displayPowerStreamReg) ? displayPowerStreamReg : 0u;
	if (!streamReg) {
		uint32_t beEn[rdna4dpms::kDpConnectors], beCntl[rdna4dpms::kDpConnectors];
		for (uint32_t i = 0; i < rdna4dpms::kDpConnectors; ++i) {
			beEn[i] = regReadDmu(2, rdna4dpms::kDigBeEn0 + i * rdna4dpms::kEncStride);
			beCntl[i] = regReadDmu(2, rdna4dpms::kDigBeCntl0 + i * rdna4dpms::kEncStride);
		}
		streamReg = rdna4dpms::resolve_vid_stream_cntl(sinkAuxInst, sinkAuxValid, beEn, beCntl);
	}
	constexpr uint32_t kVidStreamEnable = rdna4dpms::kVidStreamEnable, kDpcdSetPower = 0x600;
	auto sinkPower = [&](uint8_t state) -> bool {
		if (!allowAux || !sinkAuxValid) return false;
		for (int t = 0; t < 10; t++) {
			uint8_t rb = 0;
			if (auxTransaction(sinkAuxInst, kActDpWrite, kDpcdSetPower, &state, 1, nullptr, 0, &rb) == kReplyAck) return true;
			IOSleep(1);
		}
		return false;
	};
	uint32_t v = regReadDmu(2, streamReg);
	if (v == 0xFFFFFFFF) { FBLOG("power: stream register 0x%04x unreadable, leaving display alone", streamReg); return; }
	if (on) {
		bool acked = sinkPower(0x1);
		regWriteDmu(2, streamReg, v | kVidStreamEnable);
		displayPowerStreamReg = 0;
		FBLOG("power: display on (reg 0x%04x, sink D0 %s, stream 0x%08x -> 0x%08x)",
		      streamReg, acked ? "acked" : (allowAux ? "no ack" : "skipped"), v, regReadDmu(2, streamReg));
	} else {
		regWriteDmu(2, streamReg, v & ~kVidStreamEnable);
		displayPowerStreamReg = streamReg;
		bool acked = sinkPower(0x2);
		FBLOG("power: display off (reg 0x%04x, stream 0x%08x -> 0x%08x, sink D3 %s)",
		      streamReg, v, regReadDmu(2, streamReg), acked ? "acked" : (allowAux ? "no ack" : "skipped"));
	}
	displayPowerOn = on;
}

IOReturn RDNA4FB::setDisplayPowerHeld(bool on, bool notifyEvents, bool *handled) {
	if (handled) *handled = false;
	if (!dpProtocolLock) {
		if (handled) *handled = true;
		return kIOReturnBusy;
	}
	IOService *sib = nullptr;
	{
		IOLockLock(dpProtocolLock);
		if (!rdna4dpms::held_power_claims_request(dpWriters.held(), dpWriters.closing())) {
			IOLockUnlock(dpProtocolLock);
			return kIOReturnNotReady; // Return60 released dpWriters -> fall through to 60 Hz Admission
		}
		if (rdna4dpms::held_power_allowed(dpWriters.held(), dpWriters.closing(), dpMode.phase() == n48dpmode2::Live160) &&
		    dpSibling && !dpSibling->isInactive()) {
			sib = dpSibling;
			sib->retain();
		}
		IOLockUnlock(dpProtocolLock);
	}
	if (!sib) {
		if (handled) *handled = true;
		return kIOReturnBusy;
	}

	// Global lock order: Navi48Bringup gDpLtBusy -> RDNA4FB dpProtocolLock.
	n48dpcoord::Message acqReq{}, acqRep{};
	acqReq.op = n48dpcoord::OpDpmsAcquire;
	const IOReturn acqRc = sib->callPlatformFunction(N48_DP_COORD_FUNCTION, false, this, &acqReq, &acqRep, nullptr);
	if (acqRc != kIOReturnSuccess || !n48dpcoord::valid_reply(acqRep) ||
	    acqRep.status != n48dpcoord::StatusOk || acqRep.token == 0ull) {
		sib->release();
		bool stillClaimed = true;
		IOLockLock(dpProtocolLock);
		stillClaimed = rdna4dpms::held_power_claims_request(dpWriters.held(), dpWriters.closing());
		IOLockUnlock(dpProtocolLock);
		if (!stillClaimed) return kIOReturnNotReady; // Return60 finished concurrently -> fall through to 60 Hz Admission
		if (handled) *handled = true;
		return kIOReturnBusy;
	}
	if (handled) *handled = true;
	struct ReleaseCoord {
		RDNA4FB *self;
		IOService *sib;
		uint64_t token;
		void releaseNow() {
			if (!sib) return;
			if (token) {
				n48dpcoord::Message relReq{}, relRep{};
				relReq.op = n48dpcoord::OpDpmsRelease;
				relReq.token = token;
				(void)sib->callPlatformFunction(N48_DP_COORD_FUNCTION, false, self, &relReq, &relRep, nullptr);
				token = 0ull;
			}
			sib->release();
			sib = nullptr;
		}
		~ReleaseCoord() { releaseNow(); }
	} coordGuard{ this, sib, acqRep.token };

	if (!on && notifyEvents) {
		bool ok = false;
		IOLockLock(dpProtocolLock);
		ok = rdna4dpms::held_power_confirmed(dpWriters.held(), dpWriters.closing(),
		                                     dpMode.phase() == n48dpmode2::Live160, true);
		IOLockUnlock(dpProtocolLock);
		if (!ok) return kIOReturnBusy;
		handleEvent(kIOFBNotifyWillPowerOff);
	}
	{
		I2cPowerGuard powerGuard(dpProtocolLock, i2cPowerChanging, i2cPowerEpoch);
		if (!rdna4dpms::held_power_confirmed(dpWriters.held(), dpWriters.closing(),
		                                     dpMode.phase() == n48dpmode2::Live160, true)) {
			return kIOReturnBusy;
		}
		if (displaySleepEnabled && on != displayPowerOn && ipDiscovery.isValid() && rmmio) {
			uint32_t streamReg = (on && displayPowerStreamReg) ? displayPowerStreamReg : 0u;
			if (!streamReg) {
				uint32_t beEn[rdna4dpms::kDpConnectors], beCntl[rdna4dpms::kDpConnectors];
				for (uint32_t i = 0; i < rdna4dpms::kDpConnectors; ++i) {
					beEn[i] = regReadDmu(2, rdna4dpms::kDigBeEn0 + i * rdna4dpms::kEncStride);
					beCntl[i] = regReadDmu(2, rdna4dpms::kDigBeCntl0 + i * rdna4dpms::kEncStride);
				}
				streamReg = rdna4dpms::resolve_vid_stream_cntl(sinkAuxInst, sinkAuxValid, beEn, beCntl);
			}
			const uint32_t v = regReadDmu(2, streamReg);
			if (v == 0xFFFFFFFFu) {
				FBLOG("power: held stream register 0x%04x unreadable, leaving display alone", streamReg);
			} else if (on) {
				regWriteDmu(2, streamReg, v | rdna4dpms::kVidStreamEnable);
				displayPowerStreamReg = 0;
				displayPowerOn = true;
				FBLOG("power: held display on (reg 0x%04x, sink D0 skipped, stream 0x%08x -> 0x%08x)",
				      streamReg, v, regReadDmu(2, streamReg));
			} else {
				regWriteDmu(2, streamReg, v & ~rdna4dpms::kVidStreamEnable);
				displayPowerStreamReg = streamReg;
				displayPowerOn = false;
				FBLOG("power: held display off (reg 0x%04x, stream 0x%08x -> 0x%08x, sink D3 skipped)",
				      streamReg, v, regReadDmu(2, streamReg));
			}
		}
	}
	coordGuard.releaseNow();
	if (on && notifyEvents) handleEvent(kIOFBNotifyDidPowerOn);
	return kIOReturnSuccess;
}

void RDNA4FB::notifyDpWantWake() {
	IOService *sib = nullptr;
	if (dpProtocolLock) {
		IOLockLock(dpProtocolLock);
		if (dpSibling && !dpSibling->isInactive()) { sib = dpSibling; sib->retain(); }
		IOLockUnlock(dpProtocolLock);
	}
	if (!sib && pciDevice) {
		unsigned found = 0;
		if (auto *it = pciDevice->getClientIterator()) {
			while (auto *obj = it->getNextObject()) {
				auto *s = OSDynamicCast(IOService, obj);
				if (s && s->metaCast("Navi48Bringup") && !s->isInactive()) {
					++found;
					if (!sib) { sib = s; sib->retain(); }
				}
			}
			it->release();
		}
		if (found != 1u && sib) { sib->release(); sib = nullptr; }
	}
	if (!sib) return;
	n48dpcoord::Message req{}, rep{};
	req.op = n48dpcoord::OpWantWake;
	(void)sib->callPlatformFunction(N48_DP_COORD_FUNCTION, false, this, &req, &rep, nullptr);
	sib->release();
}

// ---------------------------------------------------------------------------
// Emulated VBL interrupt
// ---------------------------------------------------------------------------

void RDNA4FB::fireVBL(IOTimerEventSource *sender) {
	if (vblProc && vblEnabled)
		vblProc(vblTarget, vblRef);
	if (sender && vblEnabled)
		sender->setTimeoutUS(__atomic_load_n(&vblPeriodUS, __ATOMIC_ACQUIRE));
}

static uint32_t rdna4_nvram_decimal(const char *name);   // Used by the diagnosis timer
void RDNA4FB::fireShmDbg(IOTimerEventSource *sender) {
	shmDbgTicks++;
	const StdFBShmem_t *sh = priv;
	char d[400];
	if (sh) {
		snprintf(d, sizeof d, "tick %u: hwActive %u show %d obscured %d frame %d loc %d,%d bounds %d,%d-%d,%d size0 %dx%d hot %d,%d; "
		         "fb: cursorEnable %u haveHW %u max %dx%d; driver: state calls %u (last vis %u) image calls %u (last rc 0x%x) offered %u ready %u",
		         shmDbgTicks, (unsigned)sh->hardwareCursorActive, (int)sh->cursorShow, (int)sh->cursorObscured, sh->frame,
		         sh->cursorLoc.x, sh->cursorLoc.y, sh->screenBounds.minx, sh->screenBounds.miny, sh->screenBounds.maxx, sh->screenBounds.maxy,
		         sh->cursorSize[0].width, sh->cursorSize[0].height, sh->hotSpot[0].x, sh->hotSpot[0].y,
		         (unsigned)cursorEnable, (unsigned)haveHWCursor, maxCursorSize.width, maxCursorSize.height,
		         curStateAll, curStateLastVis, curImgCalls, curImgLastRc, (unsigned)hwCursorOffered, (unsigned)hwCursorReady);
	} else {
		snprintf(d, sizeof d, "tick %u: no shared cursor memory yet; driver: state calls %u image calls %u", shmDbgTicks, curStateAll, curImgCalls);
	}
	setProperty("RDNA4,CursorShmem", d);
	if (shmDbgTicks <= 240 && (shmDbgTicks % 8) == 0) FBLOG("cursor-shm: %s", d);
	if (sender) sender->setTimeoutMS(250);
}

IOReturn RDNA4FB::registerForInterruptType(IOSelect interruptType,
                                              IOFBInterruptProc proc,
                                              OSObject *target, void *ref,
                                              void **interruptRef) {
	if (interruptType != kIOFBVBLInterruptType || !vblRequested || !proc)
		return super::registerForInterruptType(interruptType, proc, target,
		                                       ref, interruptRef);

	// Refine the tick period from the sink's EDID (59.996 Hz on the boot
	// display reads as 16668 us; default stays 60 Hz).
	Edid::DetailedTiming t {};
	if (edidLen && Edid::preferredTiming(edidData, edidLen, t) &&
	    t.refreshMilliHz() >= 30000 && t.refreshMilliHz() <= 240000)
		vblPeriodUS = 1000000000u / t.refreshMilliHz();

	vblProc = proc;
	vblTarget = target;
	vblRef = ref;

	if (!vblTimer) {
		vblTimer = IOTimerEventSource::timerEventSource(this,
		    OSMemberFunctionCast(IOTimerEventSource::Action, this,
		                         &RDNA4FB::fireVBL));
		if (!vblTimer || !getWorkLoop() ||
		    getWorkLoop()->addEventSource(vblTimer) != kIOReturnSuccess) {
			if (vblTimer) {
				vblTimer->release();
				vblTimer = nullptr;
			}
			vblProc = nullptr;
			return kIOReturnUnsupported;
		}
	}

	vblEnabled = true;
	vblTimer->setTimeoutUS(vblPeriodUS);
	FBLOG("vbl: emulated VBL armed, period %u us", vblPeriodUS);
	if (!shmDbgTimer && rdna4_nvram_decimal("rdna4-curdiag") == 1u && getWorkLoop()) {   // 0.0.51 diagnosis; 0.0.52: own switch NVRAM rdna4-curdiag=1
		shmDbgTimer = IOTimerEventSource::timerEventSource(this,
		    OSMemberFunctionCast(IOTimerEventSource::Action, this, &RDNA4FB::fireShmDbg));
		if (shmDbgTimer && getWorkLoop()->addEventSource(shmDbgTimer) == kIOReturnSuccess) {
			shmDbgTimer->setTimeoutMS(250);
			FBLOG("cursor-shm: 0.0.51 diagnosis timer armed");
		} else if (shmDbgTimer) { shmDbgTimer->release(); shmDbgTimer = nullptr; }
	}
	if (interruptRef)
		*interruptRef = &vblProc;   // opaque token identifying our VBL slot
	return kIOReturnSuccess;
}

IOReturn RDNA4FB::unregisterInterrupt(void *interruptRef) {
	if (interruptRef != &vblProc)
		return super::unregisterInterrupt(interruptRef);
	vblEnabled = false;
	if (vblTimer)
		vblTimer->cancelTimeout();
	vblProc = nullptr;
	return kIOReturnSuccess;
}

IOReturn RDNA4FB::setInterruptState(void *interruptRef, UInt32 state) {
	if (interruptRef != &vblProc)
		return super::setInterruptState(interruptRef, state);
	// IOFramebuffer throttles VBL when idle (vblThrottle) and re-enables it
	// on demand; honoring the state keeps the timer from ticking pointlessly.
	bool enable = (state == kEnabledInterruptState);
	if (enable && !vblEnabled && vblTimer)
		vblTimer->setTimeoutUS(vblPeriodUS);
	if (!enable && vblTimer)
		vblTimer->cancelTimeout();
	vblEnabled = enable;
	return kIOReturnSuccess;
}

// ---------------------------------------------------------------------------
// Hardware cursor (DCN cursor plane, pipe 0)
// ---------------------------------------------------------------------------

namespace {
// dcn_4_1_0_offset.h, all base_idx 2. HUBP-side CURSOR0_0 block plus the
// DPP-side CM_CUR0 enable.
constexpr uint32_t kCurControl  = 0x0679;
constexpr uint32_t kCurAddr     = 0x067a;
constexpr uint32_t kCurAddrHigh = 0x067b;
constexpr uint32_t kCurSize     = 0x067c;
constexpr uint32_t kCurPosition = 0x067d;
constexpr uint32_t kCurHotSpot  = 0x067e;
constexpr uint32_t kCurDstOffset = 0x0680;
constexpr uint32_t kCmCur0Control = 0x0cf1;
// DCN 4.01 cursor FP pipeline (new on this generation): cursor pixels are
// multiplied by an FP16 scale before blending. The GOP never uses a cursor
// and leaves scale at 0.0 — every register and the sprite data verify
// perfectly while the cursor renders as nothing. 0x3c00 is FP16 1.0, the
// default from dcn10_set_cursor_sdr_white_level; bias 0; matrix bypass (0).
constexpr uint32_t kCmCur0FpScaleBiasGY = 0x0cf4;  // SCALE [15:0], BIAS [31:16]
constexpr uint32_t kCmCur0FpScaleBiasRB = 0x0cf5;
constexpr uint32_t kCmCur0MatrixMode    = 0x0cf6;
constexpr uint32_t kCurFpScaleOne       = 0x3c00;  // FP16 1.0
// Pipe update latching. Cursor/CM registers are double-buffered: writes go
// to a pending copy that latches into live hardware at the frame boundary —
// but only while OTG_MASTER_UPDATE_LOCK is released. The GOP programs its
// pipe under the lock and has no reason to ever release it, which freezes
// every later pipe update in pending space (reads return the pending values,
// so all writes "verify" while the hardware never changes). LOCK bit 0 is
// the request; UPDATE_LOCK_STATUS bit 8 and OTG_UPDATE_PENDING bit 0 of
// DOUBLE_BUFFER_CONTROL are true status bits.
constexpr uint32_t kOtgMasterUpdateLock  = 0x1b89;
constexpr uint32_t kOtgDoubleBufferCtl   = 0x1b5c;
constexpr uint32_t kDppTopControl        = 0x0cc5;
// Global sync: pipe updates latch on the VUPDATE pulse, which is a
// PROGRAMMABLE event (offset/width lines, positioned via VSTARTUP). amdgpu
// programs it at every modeset; a GOP that never updates its pipe again has
// no reason to program a pulse at all — width 0 means the latch event never
// fires and every double-buffered write stays pending forever. This also
// retroactively explains the earlier 8bpc/MCM writes that read back changed
// but never altered the picture. GLOBAL_SYNC_STATUS bit 8
// (VUPDATE_EVENT_OCCURRED) is the ground truth.
constexpr uint32_t kOtgVStartupParam     = 0x1b85;
constexpr uint32_t kOtgVUpdateParam      = 0x1b86;
constexpr uint32_t kOtgVReadyParam       = 0x1b87;
constexpr uint32_t kOtgGlobalSyncStatus  = 0x1b88;
// HUBPREQ0_CURSOR_SETTINGS — cursor fetch scheduling. amdgpu always programs
// CHUNK_HDL_ADJUST=3 ([9:8]); without it and a correct LINES_PER_CHUNK the
// cursor request pipeline can fetch nothing (sprite armed but invisible).
constexpr uint32_t kCurSettings = 0x0653;
constexpr uint32_t kCurChunkHdlAdjust = 3u << 8;

// Field layout (dcn_4_1_0_sh_mask.h): CURSOR_CONTROL enable bit0, REQ_MODE
// bit2, MODE [9:8], PITCH [17:16], LINES_PER_CHUNK [25:24]; SIZE height
// [15:0] width [31:16]; POSITION y [14:0], x starts at bit 15 (NOT 16 on
// this generation).
// CURSOR_REQ_MODE=1 (fetch during display prefetch) is MANDATORY on DCN4x:
// per dcn401_hubp.c, mode 0 (legacy fetch-just-in-time) "is no longer
// supported" — with it the cursor simply never fetches (hardware-confirmed:
// three rounds of perfect registers + verified sprite data, no pixels).
constexpr uint32_t kCurReqMode    = 1u << 2;
constexpr uint32_t kCurModeShift  = 8;
constexpr uint32_t kCurPitchShift = 16;
constexpr uint32_t kCurLpcShift   = 24;
constexpr uint32_t kCurXShift     = 15;
// CM_CUR0_CURSOR0_CONTROL: CUR0_ENABLE bit0, CUR0_MODE [6:4], plus two bits
// captured from a WORKING amdgpu cursor on this exact GPU (register diff,
// Debian, 2026-07-12: working value 0x000000a5 vs our 0x21): bit 7
// (CUR0_PIXEL_ALPHA_MOD_EN) and bit 2 (CUR0_PIX_INV_MODE per the sh_mask).
// Neither is set by dpp401_set_cursor_attributes — amdgpu programs them in
// a layer we had not ported. Mirror the proven-working value.
constexpr uint32_t kCur0ModeShift   = 4;
constexpr uint32_t kCur0WorkingBits = (1u << 7) | (1u << 2);

// hubp1_get_lines_per_chunk for color cursors: enum {1,2,4,8,16} lines
// encodes as 0..4.
static uint32_t cursorLinesPerChunk(uint32_t width) {
	if (width <= 32)  return 4;  // 16 lines
	if (width <= 64)  return 3;  // 8 lines
	if (width <= 128) return 2;  // 4 lines
	return 1;                    // 2 lines
}

// HUBPREQ0 scanout address registers — anchor for the sprite's GPU address.
constexpr uint32_t kHubpPrimaryAddr     = 0x060a;
constexpr uint32_t kHubpPrimaryAddrHigh = 0x060b;

constexpr uint32_t kCursorPixels = 128;               // fixed 128x128 slot
constexpr uint32_t kCursorPitchCode = 1;              // 0=64,1=128,2=256 px
constexpr uint32_t kCursorBytes  = kCursorPixels * kCursorPixels * 4;
} // namespace

static uint32_t rdna4_nvram_decimal(const char *name);   // Defined with the boot switches below
// Whether an NVRAM variable exists at all (rdna4_nvram_decimal answers 0 for both "0" and absent)
static bool rdna4_nvram_present(const char *name) {
	bool present = false;
	if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
		if (OSObject *value = options->copyProperty(name)) { present = true; value->release(); }
		options->release();
	}
	return present;
}
// The kernel driver clears CM_BYPASS on the cursor pipes (Navi48Bringup 0.1.136 publishes "Navi48,CursorCm" = 1)
static bool rdna4_kernel_cursor_cm() {
	OSDictionary *match = IOService::serviceMatching("Navi48Bringup");
	if (!match) return false;
	IOService *k = IOService::copyMatchingService(match);
	match->release();
	if (!k) return false;
	const OSNumber *n = OSDynamicCast(OSNumber, k->getProperty("Navi48,CursorCm"));
	const bool ok = n && n->unsigned32BitValue() == 1u;
	k->release();
	return ok;
}
// The kernel driver's rate rounds compare the 4K front end with the GOP profile (CM_CONTROL = 1) before they pause this driver;
// with 0.0.52/0.0.53 the boot's 160 Hz round was refused (6 Dec 2026 14:13). Kernel 0.1.137 publishes Navi48,CursorCmHold (1 while a
// rate operation runs). CM_BYPASS is cleared here only when the kernel driver is found and its hold is 0, or when that kernel has no such
// property (older kernel: as 0.0.53). Kernel not registered yet (early boot) = not cleared.
static IOService *gRdna4KernelSvc = nullptr;
static bool rdna4_kernel_cm_may_clear() {
	IOService *k = gRdna4KernelSvc;
	if (!k) {
		OSDictionary *match = IOService::serviceMatching("Navi48Bringup");
		if (!match) return false;
		k = IOService::copyMatchingService(match);
		match->release();
		if (!k) return false;
		if (!OSCompareAndSwapPtr(nullptr, k, (void * volatile *)&gRdna4KernelSvc)) { k->release(); k = gRdna4KernelSvc; }
	}
	const OSNumber *n = OSDynamicCast(OSNumber, k->getProperty("Navi48,CursorCmHold"));
	return !n || n->unsigned32BitValue() == 0u;
}
void RDNA4FB::cursorAutoOffer() {
	if (!hwCursorAutoPending || hwCursorOffered) return;
	if (!rdna4_kernel_cursor_cm()) return;
	hwCursorAutoPending = false; hwCursorOffered = true;
	FBLOG("cursor: 0.0.52 offer rule (asked again when macOS opened the display): kernel CM fix 1 -> offered");
}
void RDNA4FB::cursorCmFix() {
	// CM0: CM_CONTROL 0x0d67 (bit 0 CM_BYPASS), POST_CSC 0x0d68, BIAS 0x0d75/0x0d76, GAMCOR 0x0d77, HDR_MULT 0x0dc1, DEALPHA 0x0dc5 (base idx 2).
	// Cleared only while the rest of the CM is the identity amdgpu leaves for an SDR RGB plane; amdgpu always runs with CM_BYPASS = 0.
	const uint32_t ctl = regReadDmu(2, 0x0d67);
	if (ctl == 0xFFFFFFFF || !(ctl & 1u)) return;
	if (!rdna4_kernel_cm_may_clear()) {
		if (++curCmHeld <= 3u) FBLOG("cursor: CM_BYPASS kept on pipe 0: the kernel driver is not up yet or a rate operation is running");
		return;
	}
	if (regReadDmu(2, 0x0d68) || regReadDmu(2, 0x0d75) || regReadDmu(2, 0x0d76) || regReadDmu(2, 0x0d77) || regReadDmu(2, 0x0dc5) ||
	    (regReadDmu(2, 0x0dc1) & 0x7ffffu) != 0x1f000u) {
		if (++curCmRefused <= 3u) FBLOG("cursor: CM_BYPASS left on pipe 0: the CM is not the identity");
		return;
	}
	regWriteDmu(2, 0x0d67, ctl & ~1u);
	if (++curCmFixes <= 5u) FBLOG("cursor: CM_BYPASS cleared on pipe 0 (CM_CONTROL 0x%08x -> 0x%08x): the cursor blend sits inside the CM", ctl, regReadDmu(2, 0x0d67));
}
bool RDNA4FB::initHWCursor() {
	if (!hwCursorRequested || !ipDiscovery.isValid() || !rmmio ||
	    fbPhysBase == 0 || fbLength == 0)
		return false;

	// (roadmap-4k160 H1, "no HDMI dependency") with ONE display the hardware cursor is NOT offered to macOS.
	// Measured 11 Nov 2026: with the second (HDMI) display present WindowServer hides this hardware cursor and draws the
	// pointer into the frame itself (CURSOR0_0 control reads 0x..04 while the pointer is visible on this display). With this
	// display ALONE it keeps the hardware cursor (thousands of setCursorState calls, visible = 1, registers correct), and under
	// the GPU-composited scanout that sprite never appears: the desktop had no pointer. So with no second display the cursor
	// stays unarmed: setCursorImage answers "unsupported" (kIOHardwareCursorAttribute 0) and macOS draws the pointer itself,
	// the way it already does for the display without a hardware cursor. The second display is the HDMI connector's hot-plug
	// pin (DC_GPIO_HPD_Y byte 3), the same word the EDID code logs. The 160 Hz round still needs the hardware cursor store, so
	// with two displays nothing changes.
	{
		const uint32_t hpdY = regReadDmu(2, 0x28f7);
		// The HDMI monitor ALONE (its pin high, no DisplayPort pin 1..3 high: kernel 0.1.130 boots it as the main display) is
		// one display too. 0.0.48 offered the hardware cursor there and the desktop had no pointer (6 Dec 2026, XG27UCS on HDMI only).
		const bool hdmiOnly = hpdY != 0xFFFFFFFF && ((hpdY >> 24) & 1u) != 0u && (hpdY & 0x00010101u) == 0u;
		// (TRIAL, NVRAM rdna4-hwcur2=1, default off) offer the hardware cursor here too. Without it WindowServer draws
		// the pointer into every frame: with Photoshop full screen on the 4K each pointer move re-composited the whole 6016x3384 window with
		// its glass rim (400+ composites a second, the GPU 50-70 % busy, Photoshop felt laggy). Whether the sprite shows under the
		// GPU-composited scanout with two DisplayPort monitors is what the trial finds out (11 Nov 2026 it did not, before the 160 Hz engine).
		// Offered by default when the kernel driver clears CM_BYPASS on the cursor pipes (Navi48Bringup >= 0.1.136 publishes
		// "Navi48,CursorCm" = 1): verified on two DisplayPort monitors at 160 Hz, pointer on both, Photoshop on the 4K smooth. The HDMI monitor
		// alone is still excluded (not verified). NVRAM rdna4-hwcur2=1 = offer anyway (the old trial), rdna4-hwcur2=0 = never (0.0.51 behaviour).
		const uint32_t hwcur2 = rdna4_nvram_present("rdna4-hwcur2") ? rdna4_nvram_decimal("rdna4-hwcur2") : 2u;
		const bool kernelCm = rdna4_kernel_cursor_cm();
		const bool trialOffer = hwcur2 == 1u || (hwcur2 == 2u && kernelCm && !hdmiOnly);
		FBLOG("cursor: 0.0.52 offer rule: hot-plug pins 0x%08x, kernel CM fix %u, NVRAM rdna4-hwcur2 %s -> %s", hpdY, (unsigned)kernelCm,
		      hwcur2 == 2u ? "absent" : hwcur2 == 1u ? "1" : "0", trialOffer ? "offered" : "by the old rule");
		if (trialOffer && hpdY != 0xFFFFFFFF && (((hpdY >> 24) & 1u) == 0u || hdmiOnly))
			FBLOG("cursor: one display by the old rule (hot-plug pins 0x%08x) but the hardware cursor IS offered to macOS (0.0.52)", hpdY);
		if (!trialOffer && hpdY != 0xFFFFFFFF && (((hpdY >> 24) & 1u) == 0u || hdmiOnly)) {
			hwCursorAutoPending = hwcur2 == 2u && !hdmiOnly && !kernelCm;   // 0.0.52b: asked again when macOS opens the display
			// (H2) still not offered to macOS, but the plane is armed all the same. The 160 Hz transition engine in the sibling
			// driver takes this driver's cursor over for the transition (provider protocol: dpCursorCapable, the Begin check of the
			// cursor registers); 0.0.18 left the plane unarmed here and the engine could never start with one display.
			hwCursorOffered = false;
			FBLOG("cursor: one display (hot-plug pins 0x%08x, %s): the hardware cursor is not offered, macOS draws the pointer itself; the plane is armed (hidden) for the rate transition", hpdY, hdmiOnly ? "the HDMI display alone" : "no HDMI display");
		}
	}

	uint32_t lo = regReadDmu(2, kHubpPrimaryAddr);
	uint32_t hi = regReadDmu(2, kHubpPrimaryAddrHigh);
	if (lo == 0xFFFFFFFF || (lo == 0 && hi == 0)) {
		FBLOG("cursor: scanout MC address unreadable, staying with software cursor");
		return false;
	}
	uint64_t scanoutMc = (static_cast<uint64_t>(hi & 0xffff) << 32) | lo;
	scanoutMcAddr = scanoutMc;

	uint32_t ctest = 0;
	if (PE_parse_boot_argn("rdna4-curtest", &ctest, sizeof(ctest)) && ctest != 0) {
		hwCursorTest = true;
		FBLOG("cursor: TEST MODE: sprite will fetch from the scanout base");
	}

	// Address-routing state (read-only): the DCHUBBUB FB/AGP windows and the
	// per-HUBP system aperture decide where cursor memory requests actually
	// go. Out-of-window requests return zeros without latching any error.
	FBLOG("cursor: vm: fb_loc base=0x%08x top=0x%08x agp base=0x%08x "
	      "bot=0x%08x top=0x%08x sys_ap=0x%08x/0x%08x l1_tlb=0x%08x",
	      regReadDmu(2, 0x0475), regReadDmu(2, 0x0476),
	      regReadDmu(2, 0x047a), regReadDmu(2, 0x0478), regReadDmu(2, 0x0479),
	      regReadDmu(2, 0x062c), regReadDmu(2, 0x062d), regReadDmu(2, 0x063a));

	// Sprite right after the framebuffer, 8 KiB aligned. The CPU sees VRAM
	// through the BAR at the same linear offsets as the MC addresses, so the
	// CPU-visible sprite address is fbPhysBase plus the identical delta.
	cursorMcAddr = (scanoutMc + fbLength + 0x1FFFULL) & ~0x1FFFULL;
	uint64_t delta = cursorMcAddr - scanoutMc;
	// Stay well inside the 256 MiB non-ReBAR VRAM window.
	if (delta + kCursorBytes > 192ULL * 1024 * 1024) {
		FBLOG("cursor: sprite offset 0x%llx outside safe aperture window", delta);
		return false;
	}

	IODeviceMemory *mem = IODeviceMemory::withRange(fbPhysBase + delta, kCursorBytes);
	if (!mem)
		return false;
	cursorMap = mem->map();
	mem->release();
	if (!cursorMap) {
		FBLOG("cursor: failed to map sprite VRAM");
		return false;
	}
	cursorVram = reinterpret_cast<volatile uint32_t *>(cursorMap->getVirtualAddress());

	cursorStage = static_cast<uint32_t *>(IOMalloc(kCursorBytes));
	cursorScaled = static_cast<uint32_t *>(IOMalloc(kCursorBytes));
	if (!cursorStage || !cursorScaled) {
		if (cursorStage) { IOFree(cursorStage, kCursorBytes); cursorStage = nullptr; }
		if (cursorScaled) { IOFree(cursorScaled, kCursorBytes); cursorScaled = nullptr; }
		cursorMap->release();
		cursorMap = nullptr;
		cursorVram = nullptr;
		return false;
	}

	// Release the OTG master update lock if the GOP left it held: with the
	// lock asserted, every double-buffered cursor/CM write stays pending
	// forever (writes read back fine, hardware never changes).
	uint32_t lock = regReadDmu(2, kOtgMasterUpdateLock);
	uint32_t dbc  = regReadDmu(2, kOtgDoubleBufferCtl);
	FBLOG("cursor: OTG lock=0x%08x (status=%u) dbufctl=0x%08x dppctl=0x%08x",
	      lock, (lock >> 8) & 1, dbc, regReadDmu(2, kDppTopControl));
	if (lock & 1) {
		regWriteDmu(2, kOtgMasterUpdateLock, 0);
		FBLOG("cursor: released OTG master update lock (was 0x%08x, now 0x%08x)",
		      lock, regReadDmu(2, kOtgMasterUpdateLock));
	}

	// Ensure the VUPDATE latch pulse exists. Without it, no pipe update we
	// ever queue becomes live.
	uint32_t vstartup = regReadDmu(2, kOtgVStartupParam);
	uint32_t vupdate  = regReadDmu(2, kOtgVUpdateParam);
	uint32_t sync     = regReadDmu(2, kOtgGlobalSyncStatus);
	FBLOG("cursor: global sync: vstartup=0x%08x vupdate=0x%08x vready=0x%08x "
	      "status=0x%08x (vupdate_occurred=%u)",
	      vstartup, vupdate, regReadDmu(2, kOtgVReadyParam), sync,
	      (sync >> 8) & 1);
	if (((vupdate >> 16) & 0x3ff) == 0) {
		// Pulse of 2 lines right at VSTARTUP. If VSTARTUP is also
		// unprogrammed, place it inside the vertical blank (the Samsung
		// timing has 62 blank lines; 40 is safely within any mode's blank).
		if ((vstartup & 0x3ff) == 0)
			regWriteDmu(2, kOtgVStartupParam, 40);
		regWriteDmu(2, kOtgVUpdateParam, (2u << 16));
		FBLOG("cursor: programmed VUPDATE pulse (vstartup=0x%08x vupdate=0x%08x)",
		      regReadDmu(2, kOtgVStartupParam), regReadDmu(2, kOtgVUpdateParam));
	}

	FBLOG("cursor: HW cursor armed: scanout MC 0x%llx, sprite MC 0x%llx "
	      "(cpu 0x%llx), mode %u", scanoutMc, cursorMcAddr,
	      fbPhysBase + delta, hwCursorMode);
	hwCursorReady = true;
	return true;
}

static IOReturn rdna4_setCursorImageRc(IOReturn rc, uint32_t &last) { last = (uint32_t)rc; return rc; }
IOReturn RDNA4FB::setCursorImage(void *cursorImage) {
	curImgCalls++;
	return rdna4_setCursorImageRc(setCursorImageBody(cursorImage), curImgLastRc);
}
IOReturn RDNA4FB::setCursorImageBody(void *cursorImage) {
	cursorAutoOffer();   // 0.0.52b
	if (!hwCursorOffered) return kIOReturnUnsupported;   // One display, macOS draws the pointer itself
	if (__atomic_load_n(&fbTransform, __ATOMIC_ACQUIRE) & kIOScaleRotateFlags) return kIOReturnUnsupported;   // Rotated: macOS draws the pointer
	if (!dpProtocolLock || !dpCursorStore) return kIOReturnNotReady;
	DpProviderLock locked(dpProtocolLock);
	n48fbw::Admission admission(dpWriters);
	if ((!admission && !dpWriters.held()) || !dpCursorIngress()) return kIOReturnBusy;
	if (!hwCursorReady)
		return kIOReturnUnsupported;

	IOHardwareCursorDescriptor desc {};
	desc.majorVersion = kHardwareCursorDescriptorMajorVersion;
	desc.minorVersion = kHardwareCursorDescriptorMinorVersion;
	desc.height   = kCursorPixels;
	desc.width    = kCursorPixels;
	desc.bitDepth = 32;   // direct ARGB

	IOHardwareCursorInfo info {};
	info.majorVersion = kHardwareCursorInfoMajorVersion;
	info.minorVersion = kHardwareCursorInfoMinorVersion;
	info.hardwareCursorData = reinterpret_cast<UInt8 *>(cursorStage);

	if (!convertCursorImage(cursorImage, &desc, &info))
		return kIOReturnUnsupported;
	uint32_t w = info.cursorWidth, h = info.cursorHeight;
	if (w == 0 || h == 0 || w > kCursorPixels || h > kCursorPixels)
		return kIOReturnUnsupported;
	return loadCursorStage(w, h);
}

// The image in cursorStage (w x h, tightly packed) into the store, the sprite slot and the cursor registers. The caller holds
// the provider lock and a writer admission (setCursorImage, seedHiddenCursor). The body is setCursorImage's, unchanged.
IOReturn RDNA4FB::loadCursorStage(uint32_t w, uint32_t h) {
	// (roadmap-4k160 B2a) macOS draws larger than the panel -> the image arrives in drawing pixels; the cursor
	// plane works in panel pixels. Scale it here, before it is stored or written (cursorscale.hpp). `pixels` is what the
	// rest of this function uses.
	const uint32_t *pixels = cursorStage;
	const rdna4cursor::Ratio cursorRatio = cursorDrawRatio();
	if (rdna4cursor::scaling(cursorRatio)) {
		uint32_t sw = 0, sh = 0;
		if (!cursorScaled || !rdna4cursor::image(cursorStage, w, h, cursorRatio, cursorScaled, kCursorPixels, &sw, &sh))
			return kIOReturnUnsupported;
		if (cursorScaleLogs < 3) {
			cursorScaleLogs++;
			FBLOG("cursor: image %ux%u scaled %u/%u -> %ux%u (the drawing size is not the panel's)", w, h, cursorRatio.num, cursorRatio.den, sw, sh);
		}
		pixels = cursorScaled; w = sw; h = sh;
	}

	if (!dpCursorStore->image(pixels, w, h)) return kIOReturnError;
	if (dpWriters.held()) return kIOReturnSuccess; // CPU ingress, no MMIO/VRAM

	// Staging buffer is tightly packed (w*4); the VRAM slot has a fixed
	// 128-pixel pitch. Clear the slot so stale pixels never show at edges.
	for (uint32_t i = 0; i < kCursorPixels * kCursorPixels; i++)
		cursorVram[i] = 0;
	for (uint32_t row = 0; row < h; row++)
		for (uint32_t col = 0; col < w; col++)
			cursorVram[row * kCursorPixels + col] = pixels[row * w + col];

	// Data-integrity check for the first images: find an opaque staging
	// pixel and read the same location back from VRAM. Registers verifying
	// while the pointer stays invisible means either the conversion made a
	// fully transparent sprite (staging max-alpha 0) or the CPU->VRAM window
	// is not where we think (VRAM readback mismatch).
	if (cursorImgLogs < 3) {
		uint32_t opaqueIdx = 0, opaqueVal = 0;
		for (uint32_t i = 0; i < w * h; i++) {
			if ((pixels[i] >> 24) > (opaqueVal >> 24)) {
				opaqueVal = pixels[i];
				opaqueIdx = i;
			}
			if ((opaqueVal >> 24) == 0xff)
				break;
		}
		uint32_t row = opaqueIdx / w, col = opaqueIdx % w;
		uint32_t vramVal = cursorVram[row * kCursorPixels + col];
		FBLOG("cursor: pixel check: stage[%u,%u]=0x%08x vram=0x%08x %s",
		      col, row, opaqueVal, vramVal,
		      opaqueVal == vramVal ? "(match)" : "(MISMATCH - aperture wrong)");
	}

	cursorCmFix();
	uint64_t spriteAddr = hwCursorTest ? scanoutMcAddr : cursorMcAddr;
	regWriteDmu(2, kCurAddrHigh, static_cast<uint32_t>(spriteAddr >> 32) & 0xffff);
	regWriteDmu(2, kCurAddr, static_cast<uint32_t>(spriteAddr));
	regWriteDmu(2, kCurSize, h | (w << 16));
	curLastW = w; curLastH = h;
	// setCursorState receives hotspot-adjusted top-left coords, so the
	// hardware hotspot stays zero.
	regWriteDmu(2, kCurHotSpot, 0);
	// Fetch scheduling (missing on first hardware try — sprite armed but
	// invisible): chunk handle deadline adjust + lines per fetch chunk.
	regWriteDmu(2, kCurSettings, kCurChunkHdlAdjust);
	cursorCtlBase = (cursorLinesPerChunk(w) << kCurLpcShift) |
	                (kCursorPitchCode << kCurPitchShift) |
	                (hwCursorMode << kCurModeShift) |
	                kCurReqMode;
	regWriteDmu(2, kCurControl, cursorCtlBase | (hwCursorVisible ? 1u : 0u));
	// The FP scale stage: without FP16 1.0 here the sprite is multiplied
	// to invisibility (found on hardware 2026-07-12).
	regWriteDmu(2, kCmCur0FpScaleBiasGY, kCurFpScaleOne);
	regWriteDmu(2, kCmCur0FpScaleBiasRB, kCurFpScaleOne);
	regWriteDmu(2, kCmCur0MatrixMode, 0);   // matrix bypass
	regWriteDmu(2, kCmCur0Control,
	            (hwCursorMode << kCur0ModeShift) | kCur0WorkingBits |
	            (hwCursorVisible ? 1u : 0u));

	if (cursorImgLogs < 3) {
		cursorImgLogs++;
		FBLOG("cursor: image %ux%u px0=0x%08x rb: ctl=0x%08x size=0x%08x "
		      "addr=0x%08x/%04x set=0x%08x cm=0x%08x fp=0x%08x/0x%08x "
		      "hubp_cntl=0x%08x cnvc=0x%08x/0x%08x",
		      w, h, pixels[0],
		      regReadDmu(2, kCurControl), regReadDmu(2, kCurSize),
		      regReadDmu(2, kCurAddr), regReadDmu(2, kCurAddrHigh) & 0xffff,
		      regReadDmu(2, kCurSettings), regReadDmu(2, kCmCur0Control),
		      regReadDmu(2, kCmCur0FpScaleBiasGY),
		      regReadDmu(2, kCmCur0FpScaleBiasRB),
		      regReadDmu(2, 0x05f4),           // HUBP0_DCHUBP_CNTL
		      regReadDmu(2, 0x0ccf),           // CNVC surface pixel format
		      regReadDmu(2, 0x0cd0));          // CNVC format control
	}
	return kIOReturnSuccess;
}

// (H2) one display. macOS is not offered the hardware cursor, so nobody ever loads an image; the transition engine's
// admission needs a valid cursor store and matching registers all the same. One blank 64 x 64 image, hidden, at (0, 0).
void RDNA4FB::seedHiddenCursor() {
	if (!dpProtocolLock || !dpCursorStore || !hwCursorReady || !cursorStage) return;
	IOReturn rc = kIOReturnBusy; bool positioned = false;
	{
		DpProviderLock locked(dpProtocolLock);
		n48fbw::Admission admission(dpWriters);
		if (admission && dpCursorIngress()) {
			for (uint32_t i = 0; i < 64u * 64u; i++) cursorStage[i] = 0;
			rc = loadCursorStage(64u, 64u);
			if (rc == kIOReturnSuccess) positioned = dpCursorStore->position(0, 0, false);
		}
	}
	FBLOG("cursor: one display: hidden blank image loaded for the rate transition: rc 0x%x, position %u, capable %u", (unsigned)rc, (unsigned)positioned, (unsigned)dpCursorCapable());
}

IOReturn RDNA4FB::setCursorState(SInt32 x, SInt32 y, bool visible) {
	curStateAll++; curStateLastVis = visible ? 1u : 0u;
	if (!hwCursorOffered) return kIOReturnUnsupported;   // One display, macOS draws the pointer itself
	if (!dpProtocolLock || !dpCursorStore) return kIOReturnNotReady;
	DpProviderLock locked(dpProtocolLock);
	n48fbw::Admission admission(dpWriters);
	if ((!admission && !dpWriters.held()) || !dpCursorIngress()) { curBusy++; return kIOReturnBusy; }
	if (!hwCursorReady) { curNotReady++;
		return kIOReturnUnsupported; }
	// Rotated: the hardware pointer goes off once (macOS draws its own pointer); the position is not used
	if (__atomic_load_n(&fbTransform, __ATOMIC_ACQUIRE) & kIOScaleRotateFlags) {
		(void)dpCursorStore->position(x, y, false);   // the 160 Hz engine (sibling) reads the store: hidden there too
		if (!dpWriters.held() && (hwCursorVisible || (regReadDmu(2, kCmCur0Control) & 1u))) {
			if (cursorCtlBase) regWriteDmu(2, kCurControl, cursorCtlBase);
			regWriteDmu(2, kCmCur0Control, (hwCursorMode << kCur0ModeShift) | kCur0WorkingBits);
		}
		hwCursorVisible = false;
		return kIOReturnUnsupported;
	}

	// The position arrives in drawing pixels; everything below works in panel pixels (cursorscale.hpp)
	{
		const rdna4cursor::Ratio cursorRatio = cursorDrawRatio();
		if (rdna4cursor::scaling(cursorRatio)) {
			x = rdna4cursor::position(x, cursorRatio);
			y = rdna4cursor::position(y, cursorRatio);
		}
	}

	if (!dpCursorStore->position(x, y, visible)) return kIOReturnError;
	// The visibility macOS asked for is remembered also while the sibling's 160 Hz engine holds the writers. Until 0.0.42 it was
	// not, so after a handback or a system wake this driver believed an old value, never wrote the enable again (visibility "unchanged")
	// and wrote a stale enable bit with each new cursor image: no pointer on the 4K after a wake (30 Nov 2026).
	if (dpWriters.held()) { hwCursorVisible = visible; curHeldCalls++; return kIOReturnSuccess; } // immutable image copied by sibling

	// VERIFY AND REPAIR. After a system wake the kernel driver puts back only part of this plane (address, size, the two
	// controls); twice the pointer was gone on the second wake of a boot although those read as written (30 Nov 2026). Whatever this
	// driver programmed with the last image is compared with the hardware, at most twice a second, and written again when it differs.
	{
		uint64_t nowAbs = 0; clock_get_uptime(&nowAbs);
		uint64_t nowNs = 0; absolutetime_to_nanoseconds(nowAbs, &nowNs);
		if (nowNs - curCmAbs > 500000000ull) { curCmAbs = nowNs; cursorCmFix(); }
		if (cursorCtlBase && curLastW && curLastH && nowNs - curRepairAbs > 500000000ull) {
			const uint64_t spriteAddr = hwCursorTest ? scanoutMcAddr : cursorMcAddr;
			const uint32_t aLo = regReadDmu(2, kCurAddr), aHi = regReadDmu(2, kCurAddrHigh), sz = regReadDmu(2, kCurSize);
			const uint32_t st = regReadDmu(2, kCurSettings), fpG = regReadDmu(2, kCmCur0FpScaleBiasGY), fpR = regReadDmu(2, kCmCur0FpScaleBiasRB);
			const uint32_t ctl = regReadDmu(2, kCurControl);
			const bool bad = aLo != static_cast<uint32_t>(spriteAddr) || (aHi & 0xffffu) != (static_cast<uint32_t>(spriteAddr >> 32) & 0xffffu) ||
			                 sz != (curLastH | (curLastW << 16)) || (st & (3u << 8)) != kCurChunkHdlAdjust ||
			                 (fpG & 0xffffu) != kCurFpScaleOne || (fpR & 0xffffu) != kCurFpScaleOne || (ctl & ~1u) != cursorCtlBase;
			if (bad) {
				curRepairAbs = nowNs; curRepairs++;
				regWriteDmu(2, kCurAddrHigh, static_cast<uint32_t>(spriteAddr >> 32) & 0xffff);
				regWriteDmu(2, kCurAddr, static_cast<uint32_t>(spriteAddr));
				regWriteDmu(2, kCurSize, curLastH | (curLastW << 16));
				regWriteDmu(2, kCurHotSpot, 0);
				regWriteDmu(2, kCurSettings, kCurChunkHdlAdjust);
				regWriteDmu(2, kCurControl, cursorCtlBase | (visible ? 1u : 0u));
				regWriteDmu(2, kCmCur0FpScaleBiasGY, kCurFpScaleOne);
				regWriteDmu(2, kCmCur0FpScaleBiasRB, kCurFpScaleOne);
				regWriteDmu(2, kCmCur0MatrixMode, 0);
				regWriteDmu(2, kCmCur0Control, (hwCursorMode << kCur0ModeShift) | kCur0WorkingBits | (visible ? 1u : 0u));
				hwCursorVisible = visible;
				char why[200];
				snprintf(why, sizeof why, "repair %u: addr %x:%08x size %08x settings %08x fp %08x/%08x ctl %08x (want addr %llx size %08x ctl %08x)",
				         curRepairs, aHi, aLo, sz, st, fpG, fpR, ctl, (unsigned long long)spriteAddr, curLastH | (curLastW << 16), cursorCtlBase);
				setProperty("RDNA4,CursorRepair", why);
			}
		}
		if (nowNs - curDbgAbs > 1000000000ull) {
			curDbgAbs = nowNs;
			char dbg[320];
			snprintf(dbg, sizeof dbg, "calls %u held %u busy %u notready %u repairs %u; want visible %u at %d,%d; ctl %08x cm %08x addr %x:%08x size %08x settings %08x pos %08x; otg lock %08x vupdate %08x sync %08x",
			         cursorPosCalls, curHeldCalls, curBusy, curNotReady, curRepairs, visible ? 1u : 0u, (int)x, (int)y,
			         regReadDmu(2, kCurControl), regReadDmu(2, kCmCur0Control), regReadDmu(2, kCurAddrHigh), regReadDmu(2, kCurAddr), regReadDmu(2, kCurSize),
			         regReadDmu(2, kCurSettings), regReadDmu(2, kCurPosition), regReadDmu(2, kOtgMasterUpdateLock), regReadDmu(2, kOtgVUpdateParam), regReadDmu(2, kOtgGlobalSyncStatus));
			setProperty("RDNA4,Cursor", dbg);
		}
	}

	// Signed coords can go negative when the pointer overlaps the top/left
	// edge; clamp (v1 accepts the sprite pinning at the edge there).
	if (x < 0) x = 0;
	if (y < 0) y = 0;
	regWriteDmu(2, kCurPosition,
	            (static_cast<uint32_t>(y) & 0x7fff) |
	            (static_cast<uint32_t>(x) << kCurXShift));
	// Cursor fetch deadline (hubp2_cursor_set_position): the source x offset
	// scaled from pixel time to refclk time. 100 MHz refclk over the 533.25
	// MHz boot pixel clock; precision is uncritical (it is a deadline hint).
	regWriteDmu(2, kCurDstOffset,
	            (static_cast<uint32_t>(x) * 100000u) / 533250u);
	// Only touch the double-buffered control registers on visibility
	// changes — rewriting them every move re-arms UPDATE_PENDING and hides
	// whether latching ever completes.
	// Also when the hardware disagrees with the request (a wake restores the registers of the working state before the sleep,
	// a 160 Hz handback leaves the old engine's state): one read of each enable bit per call.
	const bool hwOn = ((regReadDmu(2, kCurControl) & 1u) != 0u) && ((regReadDmu(2, kCmCur0Control) & 1u) != 0u);
	if (visible != hwCursorVisible || visible != hwOn) {
		if (cursorCtlBase)   // 0 until the first setCursorImage
			regWriteDmu(2, kCurControl, cursorCtlBase | (visible ? 1u : 0u));
		regWriteDmu(2, kCmCur0Control,
		            (hwCursorMode << kCur0ModeShift) | kCur0WorkingBits |
		            (visible ? 1u : 0u));
	}
	hwCursorVisible = visible;

	// Log the first few calls, then a sparse sample of later ones — the
	// later samples show whether CUR0_UPDATE_PENDING (cm bit 16) ever
	// clears and whether VUPDATE events occur (sync bit 8) once the
	// control registers are left alone between visibility changes.
	cursorPosCalls++;
	if (cursorPosLogs < 6 ||
	    (cursorPosLogs < 14 && (cursorPosCalls & 0x1ff) == 0)) {
		cursorPosLogs++;
		FBLOG("cursor: state#%u x=%d y=%d vis=%d rb: pos=0x%08x ctl=0x%08x "
		      "cm=0x%08x sync=0x%08x",
		      cursorPosCalls, (int)x, (int)y, visible,
		      regReadDmu(2, kCurPosition), regReadDmu(2, kCurControl),
		      regReadDmu(2, kCmCur0Control),
		      regReadDmu(2, kOtgGlobalSyncStatus));
	}
	return kIOReturnSuccess;
}

void RDNA4FB::initForPM() {
	if (pmRegistered)
		return;
	pmRegistered = true;

	// States and flags mirror IONDRVFramebuffer::initForPM: 0 = sleep,
	// 1 = doze (display blanked, framebuffer preserved), 2 = wake.
	static IOPMPowerState powerStates[3] = {
		{ 1, 0,                0,            0,            0, 0, 0, 0, 0, 0, 0, 0 },
		{ 1, 0,                0,            kIOPMPowerOn, 0, 0, 0, 0, 0, 0, 0, 0 },
		{ 1, kIOPMDeviceUsable, kIOPMPowerOn, kIOPMPowerOn, 0, 0, 0, 0, 0, 0, 0, 0 },
	};

	// Like Apple's IOBootNDRV (the EFI fallback framebuffer): we cannot
	// reprogram the display pipe after the GPU loses power, so a wake from
	// system sleep would come back to a black screen. Veto system sleep from
	// every state until native mode setting exists. Display sleep (doze) is
	// unaffected.
	// (S3 step 0, platform check) the kernel driver 0.1.11 publishes "Navi48,S3Probe" on the PCI device in the ONE boot in
	// which it does not attach (NVRAM navi48-s3probe=1, disarmed by that driver before it publishes). Only then: no system sleep
	// veto, no idle sleep assertion, and the display power path does nothing (after S3 the card is not set up again by anybody, so
	// nothing is written to it on the way back; a black screen after the wake is EXPECTED in that boot). NVRAM is deliberately not
	// read here: without that property (every normal boot, any older kernel driver) this is exactly 0.0.36.
	const bool s3probe = pciDevice && pciDevice->getProperty("Navi48,S3Probe") != nullptr;
	// (S3 resume, R2) "Navi48,S3Resume" = the kernel driver brings the card back after a system sleep itself in this boot
	// (NVRAM navi48-s3=1, one boot). Then: no system sleep veto and no idle sleep assertion, the display power path stays as it is.
	const bool s3resume = !s3probe && pciDevice && pciDevice->getProperty("Navi48,S3Resume") != nullptr;
	if (!s3probe && !s3resume)
		for (auto &state : powerStates)
			state.capabilityFlags |= kIOPMPreventSystemSleep;

	// Register with the policy maker (IOFramebuffer::start already did
	// PMinit + joinPMtree). Without this no power states exist for this
	// device and setPowerState is never called.
	registerPowerDriver(this, powerStates, 3);
	// No sleep until children (the displays) allow it.
	temporaryPowerClampOn();
	// Do not drop below doze until system sleep.
	changePowerStateTo(1);
	if (pciDevice)
		pciDevice->setProperty("IOPMIsPowerManaged", true);  // key is SDK-private
	if (s3probe) {
		displaySleepEnabled = false;
		setProperty("RDNA4,S3Probe", "no system sleep veto, no idle sleep assertion, display power path off (this boot only)");
		FBLOG("power: S3 PROBE boot: registered power states WITHOUT the system sleep veto; no idle sleep assertion");
		return;
	}
	if (s3resume) {
		s3ResumeBoot = true;
		setProperty("RDNA4,S3Resume", "no system sleep veto, no idle sleep assertion: the kernel driver brings the card back after the wake (this boot only)");
		FBLOG("power: S3 RESUME boot: registered power states WITHOUT the system sleep veto; no idle sleep assertion");
		return;
	}
	FBLOG("power: registered power states (doze-only, system sleep vetoed)");
	// No IDLE sleep either. With only the veto above macOS still STARTS an idle sleep when the sleep timer fires (pmset sleep,
	// 10 min): the machine stays on, but in the reduced state without the graphics capability ("PMRD: sleep reason Idle Sleep ...
	// ON_STATE->ON_STATE, f->9"), and the way back ("9->f") left the main display without a picture and the second one crawling -
	// twice on the reference machine (24 Nov 07:57, 25 Nov 04:16), both ended in a reset. A display sleep alone comes back fine.
	// 0.0.35 tried kIOPMPreventIdleSleep in the power states: macOS ignores that flag from every driver but its own display wrangler
	// (xnu IOPMrootDomain::updatePreventIdleSleepListInternal). What it does honour is a kernel assertion of this type: the root domain
	// then lists itself as an idle sleep preventer and cancels an idle sleep in progress (evaluateAssertions). Released in stop().
	// A sleep the user asks for (Apple menu) is still not supported.
	if (!idleSleepAssertion) {
		if (IOPMrootDomain *root = getPMRootDomain())
			idleSleepAssertion = root->createPMAssertion(kIOPMDriverAssertionPreventSystemIdleSleepBit, kIOPMDriverAssertionLevelOn, this,
			                                             "RDNA4FB: no idle sleep (the card cannot be brought back from it yet)");
		FBLOG("power: idle sleep assertion %s", idleSleepAssertion ? "held (macOS will not start an idle sleep)" : "NOT created");
	}
}

bool RDNA4FB::regWriteDmu(uint8_t baseIdx, uint32_t dwordOffset, uint32_t value) {
	uint32_t byteOffset;
	if (!ipDiscovery.isValid() ||
	    !ipDiscovery.regByteOffset(IpDiscovery::HwDmu, 0, baseIdx, dwordOffset, byteOffset))
		return false;
	if (!rmmio || byteOffset + 4 > rmmioSize)
		return false;
	rmmio[byteOffset / 4] = value;
	return true;
}

void RDNA4FB::tryForce8bpc() {
	uint32_t v = 0;
	if (!PE_parse_boot_argn("rdna4-8bpc", &v, sizeof(v)) || v == 0)
		return;

	// DP0 stream encoder (the active one on this machine).
	constexpr uint32_t kDpPixelFormat   = 0x211f; // base 2
	constexpr uint32_t kDpMsaColorimetry= 0x2120; // base 2
	constexpr uint32_t kDepthMask       = 0x00000700; // UNCOMPRESSED_COMPONENT_DEPTH
	constexpr uint32_t kDepth8bpc       = 1u << 8;
	constexpr uint32_t kMisc0Mask       = 0xFF000000; // MISC0 in [31:24]
	constexpr uint32_t kMisc0Rgb8bpc    = 0x20u << 24; // bits[7:5]=001 -> 8 bpc, RGB

	uint32_t pf  = regReadDmu(2, kDpPixelFormat);
	uint32_t col = regReadDmu(2, kDpMsaColorimetry);
	if (pf == 0xFFFFFFFF || col == 0xFFFFFFFF) {
		FBLOG("8bpc: register read failed, aborting");
		return;
	}

	uint32_t pfNew  = (pf  & ~kDepthMask) | kDepth8bpc;
	uint32_t colNew = (col & ~kMisc0Mask) | kMisc0Rgb8bpc;
	FBLOG("8bpc: DP_PIXEL_FORMAT 0x%08x -> 0x%08x, MSA_COLORIMETRY 0x%08x -> 0x%08x",
	      pf, pfNew, col, colNew);
	regWriteDmu(2, kDpPixelFormat, pfNew);
	regWriteDmu(2, kDpMsaColorimetry, colNew);
	FBLOG("8bpc: readback DP_PIXEL_FORMAT=0x%08x MSA_COLORIMETRY=0x%08x",
	      regReadDmu(2, kDpPixelFormat), regReadDmu(2, kDpMsaColorimetry));
}

void RDNA4FB::probeMemSize() {
	// RCC_DEV0_EPF0_RCC_CONFIG_MEMSIZE (NBIF 6.3.1 seg 2, dword 0x00c3):
	// VRAM size in MiB — amdgpu's nbif_v6_3_1_get_memsize. The byte offset
	// below was derived from this card's IP discovery table (base 0xd20)
	// and is used as the fallback when discovery isn't available at runtime.
	uint32_t off = 0x378c;
	uint32_t discOff;
	if (ipDiscovery.isValid() &&
	    ipDiscovery.regByteOffset(IpDiscovery::HwNbif, 0, 2, 0x00c3, discOff)) {
		if (discOff != off)
			FBLOG("mmio: discovery moved RCC_CONFIG_MEMSIZE to 0x%x", discOff);
		off = discOff;
	}

	uint32_t memsizeMB = regRead32(off);
	if (memsizeMB == 0 || memsizeMB == 0xFFFFFFFF) {
		FBLOG("mmio: RCC_CONFIG_MEMSIZE read failed (0x%08x) — MMIO not usable", memsizeMB);
		return;
	}

	FBLOG("mmio: VRAM size %u MiB (RCC_CONFIG_MEMSIZE @ 0x%x)", memsizeMB, off);
	setProperty("VRAM,TotalMB", static_cast<uint64_t>(memsizeMB), 32);
	// Independent confirmation that register MMIO works — the gate for all
	// future DCN (AUX/EDID, mode setting) work. The register reports usable
	// VRAM (nominal size minus firmware reservations: 16304 on this 16 GiB
	// card), so accept any plausible value rather than an exact match.
	setProperty("MMIO,Verified", memsizeMB >= 1024 && memsizeMB <= 65536);
}

// ---------------------------------------------------------------------------
// IOService
// ---------------------------------------------------------------------------

// The boot-args of the RX 9070 XT's proven set that this driver reads are built in, like the kernel driver's:
// an absent rdna4-vbl / rdna4-hwcursor / rdna4-curmode takes the proven value when the card is a Navi 48 (1002:7550 / 7551) and
// boot-arg navi48-nodefaults is not set. A boot-arg that is present always wins. (rdna4-off's proven value is 0 = absent.)
static bool rdna4_navi48_defaults(IOService *provider) {
	uint32_t off = 0;
	if (PE_parse_boot_argn("navi48-nodefaults", &off, sizeof(off)) && off != 0) return false;
	IOPCIDevice *pci = OSDynamicCast(IOPCIDevice, provider);
	if (!pci) return false;
	const uint32_t id = pci->configRead32(kIOPCIConfigVendorID);
	return (id & 0xFFFFu) == 0x1002u && ((id >> 16) == 0x7550u || (id >> 16) == 0x7551u);
}
// A small decimal from NVRAM (absent / not a number = 0)
static uint32_t rdna4_nvram_decimal(const char *name) {
	uint32_t v = 0; bool ok = false;
	if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
		if (OSObject *value = options->copyProperty(name)) {
			const char *text = nullptr; unsigned length = 0;
			if (OSData *data = OSDynamicCast(OSData, value)) { text = static_cast<const char *>(data->getBytesNoCopy()); length = data->getLength(); }
			else if (OSString *s = OSDynamicCast(OSString, value)) { text = s->getCStringNoCopy(); length = s->getLength(); }
			while (text && length && text[length - 1] == 0) --length;
			ok = text && length >= 1 && length <= 4;
			for (unsigned i = 0; ok && i < length; ++i) { if (text[i] < '0' || text[i] > '9') ok = false; else v = v * 10u + (uint32_t)(text[i] - '0'); }
			value->release();
		}
		options->release();
	}
	return ok ? v : 0u;
}
// HiDPI (drawing sizes) is offered by default on every RDNA4 card this driver drives (0x7590 = RX 9060 XT too) and for any monitor;
// unlike the other defaults it changes nothing on the link or the timing. navi48-nodefaults=1 or rdna4-hidpi=0 still turn it off.
static bool rdna4_hidpi_default(IOService *provider) {
	uint32_t off = 0;
	if (PE_parse_boot_argn("navi48-nodefaults", &off, sizeof(off)) && off != 0) return false;
	IOPCIDevice *pci = OSDynamicCast(IOPCIDevice, provider);
	if (!pci) return false;
	const uint32_t id = pci->configRead32(kIOPCIConfigVendorID);
	return (id & 0xFFFFu) == 0x1002u && ((id >> 16) == 0x7550u || (id >> 16) == 0x7551u || (id >> 16) == 0x7590u);
}
// HDR is keyed on the MONITOR, never on the card (hdrcaps.hpp): the built-in HDR default (everything but the 10-bit desktop, whose own
// gate stays with the Navi 48 defaults) also on the RX 9060 XT. A monitor without an HDR block gets exactly what it got before.
static bool rdna4_hdr_default(IOService *provider) { return rdna4_navi48_defaults(provider) || rdna4_hidpi_default(provider); }
static bool rdna4_arg(IOService *provider, const char *name, uint32_t *value, uint32_t proven) {
	if (PE_parse_boot_argn(name, value, sizeof(*value))) return true;
	if (!rdna4_navi48_defaults(provider)) return false;
	*value = proven;
	return true;
}

IOService *RDNA4FB::probe(IOService *provider, SInt32 *score) {
	// Kill switch: boot-arg "rdna4-off=1" (no leading dash) disables the
	// driver without removing it, so a bad build can be recovered from the
	// OpenCore boot-args instead of Safe Mode / filesystem surgery.
	uint32_t off = 0;
	if (PE_parse_boot_argn("rdna4-off", &off, sizeof(off)) && off != 0) {
		FBLOG("disabled by rdna4-off boot-arg");
		return nullptr;
	}

	if (!super::probe(provider, score))
		return nullptr;

	auto *pci = OSDynamicCast(IOPCIDevice, provider);
	if (!pci) {
		FBLOG("provider is not an IOPCIDevice");
		return nullptr;
	}

	uint32_t vendorDevice = pci->configRead32(kIOPCIConfigVendorID);
	uint16_t device = static_cast<uint16_t>(vendorDevice >> 16);
	FBLOG("probe on PCI device 0x%08x", vendorDevice);

	// Vendor 0x1002 (AMD), Navi 48 family: 0x7550 (RX 9070 / 9070 XT),
	// 0x7551 (Radeon AI PRO R9700 — same die, compute bring-up proven on
	// macOS by lemonade-sdk/mac-amdgpu). Same DCN 4.1.0 display core.
	// 0x7590 (RX 9060 XT, Navi 44): rc4k's 0.0.23 reached the testers' desktop with this check byte-patched away (0xb9ed ja -> jmp:
	// every 1002 device); here the ID is named instead. The Navi 48 built-in defaults stay Navi 48 only.
	if ((vendorDevice & 0xffff) != 0x1002 ||
	    (device != 0x7550 && device != 0x7551 && device != 0x7590)) {
		FBLOG("device id mismatch, not matching");
		return nullptr;
	}
	if (device == 0x7590)
		FBLOG("Navi 44 variant: RX 9060 XT");
	else
		FBLOG("Navi 48 variant: %s",
		      device == 0x7550 ? "RX 9070 / 9070 XT" : "R9700");

	if (score) *score += 20000;
	return this;
}

#include "cardfacts_publish.inc"

bool RDNA4FB::start(IOService *provider) {
	dpProtocolLock = IOLockAlloc();
	dpCursorStore = new n48cursor::Store;
	if (!dpProtocolLock || !dpCursorStore) return false;
	configureI2C();
	pciDevice = OSDynamicCast(IOPCIDevice, provider);
	if (!pciDevice) {
		FBLOG("start: no PCI provider");
		return false;
	}

	uint32_t cmap = 0;
	if (PE_parse_boot_argn("rdna4-cmap", &cmap, sizeof(cmap)) && cmap <= 5) {
		channelMap = cmap;
		FBLOG("start: using channel map %u", channelMap);
	}

	uint32_t nosleep = 0;
	if (PE_parse_boot_argn("rdna4-nosleep", &nosleep, sizeof(nosleep)) && nosleep != 0) {
		displaySleepEnabled = false;
		FBLOG("start: display sleep disabled by rdna4-nosleep");
	}

	uint32_t vbl = 0;
	if (rdna4_arg(provider, "rdna4-vbl", &vbl, 1u) && vbl != 0)   // Built-in default
		vblRequested = true;

	// (roadmap-4k160) the refresh label. macOS reads the mode information once, when WindowServer opens the
	// framebuffer, and never again without a connection change; so after the later 60 -> 160 transition System
	// Settings kept saying 60 Hz although the frame clock applications see is 160. With NVRAM rdna4-label-hz=160 the
	// one mode is labelled 160 Hz from the start. Absent / any other value: exactly the 0.0.4 behaviour.
	// Boot-arg rdna4-nolabel=1 ignores the NVRAM value.
	{
		uint32_t nolabel = 0;
		const bool blocked = PE_parse_boot_argn("rdna4-nolabel", &nolabel, sizeof(nolabel)) && nolabel != 0;
		uint32_t hz = 0;
		if (!blocked) {
			if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
				if (OSObject *value = options->copyProperty("rdna4-label-hz")) {
					const char *text = nullptr; unsigned length = 0;
					if (OSData *data = OSDynamicCast(OSData, value)) {
						text = static_cast<const char *>(data->getBytesNoCopy()); length = data->getLength();
					} else if (OSString *string = OSDynamicCast(OSString, value)) {
						text = string->getCStringNoCopy(); length = string->getLength();
					}
					hz = rdna4_label_hz(text, length);
					value->release();
				}
				options->release();
			}
		}
		dpLabelMilliHz = hz == 160 ? 160000u : 0u;
		if (dpLabelMilliHz)
			FBLOG("start: refresh label fixed at 160 Hz (NVRAM rdna4-label-hz); timing unchanged");
	}
	// (roadmap-4k160 B1) macOS gets the EDID's base block only, so the display is a monitor (physical size known, no
	// "television" flag). NVRAM rdna4-edid-full=1 (or boot-arg rdna4-edid-full=1) keeps the raw EDID as in 0.0.6.
	{
		uint32_t full = 0;
		(void)PE_parse_boot_argn("rdna4-edid-full", &full, sizeof(full));
		if (!full) {
			if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
				if (OSObject *value = options->copyProperty("rdna4-edid-full")) {
					const char *text = nullptr; unsigned length = 0;
					if (OSData *data = OSDynamicCast(OSData, value)) {
						text = static_cast<const char *>(data->getBytesNoCopy()); length = data->getLength();
					} else if (OSString *string = OSDynamicCast(OSString, value)) {
						text = string->getCStringNoCopy(); length = string->getLength();
					}
					full = rdna4_label_hz(text, length);
					value->release();
				}
				options->release();
			}
		}
		edidFull = full == 1;
		FBLOG("start: EDID for macOS: %s", edidFull ? "raw (rdna4-edid-full=1)" : "base block only, built when the display asks for it");
	}

	// (HDR stage 1) NVRAM / boot-arg rdna4-hdr = a decimal bit mask (hdrcaps.hpp kSw*). 0: nothing of the HDR code runs (the
	// 0.0.26 behaviour). HDR is offered only for a monitor whose EDID has the ST 2084 HDR block.
	// Absent everywhere = 127 (HDR offered, HDR + VSC packets sent; no 10-bit desktop), so HDR needs no boot-arg and no NVRAM
	// variable and survives a Reset NVRAM; an explicit rdna4-hdr=0 still turns it off, 255 adds the 10-bit desktop.
	{
		uint32_t hdr = 0; bool hdrSet = PE_parse_boot_argn("rdna4-hdr", &hdr, sizeof(hdr));
		if (!hdr) {
			if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
				if (OSObject *value = options->copyProperty("rdna4-hdr")) {
					hdrSet = true;
					const char *text = nullptr; unsigned length = 0;
					if (OSData *data = OSDynamicCast(OSData, value)) {
						text = static_cast<const char *>(data->getBytesNoCopy()); length = data->getLength();
					} else if (OSString *string = OSDynamicCast(OSString, value)) {
						text = string->getCStringNoCopy(); length = string->getLength();
					}
					hdr = rdna4_label_hz(text, length);
					value->release();
				}
				options->release();
			}
		}
		const bool hdrDefault = !hdrSet && rdna4_hdr_default(provider);   // Every RDNA4 card (before: only where the other defaults apply)
		if (hdrDefault) hdr = rdna4hdr::kSwDefault;
		// The 10-bit desktop gate. NVRAM / boot-arg rdna4-10bit: absent = on where the Navi 48 defaults apply, 0 = off, else on.
		{
			uint32_t b10 = 0; bool b10Set = PE_parse_boot_argn("rdna4-10bit", &b10, sizeof(b10));
			if (!b10Set) {
				if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
					if (OSObject *value = options->copyProperty("rdna4-10bit")) {
						b10Set = true;
						const char *text = nullptr; unsigned length = 0;
						if (OSData *data = OSDynamicCast(OSData, value)) { text = static_cast<const char *>(data->getBytesNoCopy()); length = data->getLength(); }
						else if (OSString *string = OSDynamicCast(OSString, value)) { text = string->getCStringNoCopy(); length = string->getLength(); }
						b10 = rdna4_label_hz(text, length);
						value->release();
					}
					options->release();
				}
			}
			fb30Gate = b10Set ? (b10 != 0u ? 1u : 0u) : (rdna4_navi48_defaults(provider) ? 1u : 0u);
			// the 30-bit desktop needs the kernel's ARGB2101010 listing (switch bit 128): added to the built-in default only
			if (fb30Gate && hdrDefault) hdr |= rdna4hdr::kSw10Bit;
			setProperty("RDNA4,10BitGate", fb30Gate ? (b10Set ? "on (rdna4-10bit)" : "on (built-in default)") : (b10Set ? "off (rdna4-10bit=0)" : "off (not a Navi 48 default card)"));
		}
		// The rotation gate. NVRAM / boot-arg rdna4-rotate: absent = on where the Navi 48 defaults apply, 0 = off, else on.
		{
			uint32_t rv = 0; bool rSet = PE_parse_boot_argn("rdna4-rotate", &rv, sizeof(rv));
			if (!rSet) {
				if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
					if (OSObject *value = options->copyProperty("rdna4-rotate")) {
						rSet = true;
						const char *text = nullptr; unsigned length = 0;
						if (OSData *data = OSDynamicCast(OSData, value)) { text = static_cast<const char *>(data->getBytesNoCopy()); length = data->getLength(); }
						else if (OSString *string = OSDynamicCast(OSString, value)) { text = string->getCStringNoCopy(); length = string->getLength(); }
						rv = rdna4_label_hz(text, length);
						value->release();
					}
					options->release();
				}
			}
			rotGate = rSet ? (rv != 0u ? 1u : 0u) : (rdna4_navi48_defaults(provider) ? 1u : 0u);
			setProperty("RDNA4,RotateGate", rotGate ? (rSet ? "on (rdna4-rotate)" : "on (built-in default)") : (rSet ? "off (rdna4-rotate=0)" : "off (not a Navi 48 default card)"));
			if (rotGate) rotPublishProbe();
			// Variable modes, same rule as the rotation gate (rdna4-vrr=0 turns them off)
			uint32_t vv = 0; bool vSet = PE_parse_boot_argn("rdna4-vrr", &vv, sizeof(vv));
			if (!vSet) {
				if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
					if (OSObject *value = options->copyProperty("rdna4-vrr")) {
						vSet = true;
						const char *text = nullptr; unsigned length = 0;
						if (OSData *data = OSDynamicCast(OSData, value)) { text = static_cast<const char *>(data->getBytesNoCopy()); length = data->getLength(); }
						else if (OSString *string = OSDynamicCast(OSString, value)) { text = string->getCStringNoCopy(); length = string->getLength(); }
						vv = rdna4_label_hz(text, length);
						value->release();
					}
					options->release();
				}
			}
			vrrGate = vSet ? (vv != 0u ? 1u : 0u) : (rdna4_navi48_defaults(provider) ? 1u : 0u);
			setProperty("RDNA4,VrrGate", vrrGate ? (vSet ? "on (rdna4-vrr)" : "on (built-in default)") : (vSet ? "off (rdna4-vrr=0)" : "off (not a Navi 48 default card)"));
		}
		hdrSwitch = hdr & rdna4hdr::kSwAll;
		setProperty("RDNA4,HDRSwitchSource", hdrDefault ? "built-in default" : hdrSet ? "boot-arg / NVRAM" : "absent (off)");
		FBLOG("start: HDR switch rdna4-hdr=%u (edid %u, range %u, timing %u, twins %u, connect %u, signal %u); decided with the mode list",
		      (unsigned)hdrSwitch, (unsigned)!!(hdrSwitch & rdna4hdr::kSwEdid), (unsigned)!!(hdrSwitch & rdna4hdr::kSwRange),
		      (unsigned)!!(hdrSwitch & rdna4hdr::kSwTiming), (unsigned)!!(hdrSwitch & rdna4hdr::kSwTwins), (unsigned)!!(hdrSwitch & rdna4hdr::kSwConnect),
		      (unsigned)!!(hdrSwitch & rdna4hdr::kSwSignal));
		char text[8]; snprintf(text, sizeof(text), "%u", (unsigned)hdrSwitch);
		setProperty("RDNA4,HDRSwitch", text);
	}

	// (roadmap-4k160 A1a) the two-mode list, opt-in (NVRAM or boot-arg rdna4-modes=1). Absent: one mode, as in 0.0.9.
	{
		// Absent everywhere = 3 (four modes), so a Reset NVRAM no longer takes the 120 / 144 / 160 Hz modes away; an explicit
		// rdna4-modes=0 (NVRAM or boot-arg) still asks for the single mode.
		uint32_t modes = 0; bool modesSet = PE_parse_boot_argn("rdna4-modes", &modes, sizeof(modes));
		if (!modes) {
			if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
				if (OSObject *value = options->copyProperty("rdna4-modes")) {
					modesSet = true;
					const char *text = nullptr; unsigned length = 0;
					if (OSData *data = OSDynamicCast(OSData, value)) {
						text = static_cast<const char *>(data->getBytesNoCopy()); length = data->getLength();
					} else if (OSString *string = OSDynamicCast(OSString, value)) {
						text = string->getCStringNoCopy(); length = string->getLength();
					}
					modes = rdna4_label_hz(text, length);
					value->release();
				}
				options->release();
			}
		}
		if (!modesSet && rdna4_navi48_defaults(provider)) modes = 3u;   // The default only on the proven Navi 48
		dpModesRequested = (modes >= 1 && modes <= 3) ? modes : 0;   // 2 = with the 120 Hz mode; 0.0.13: 3 = with 120 and 144
		FBLOG("start: mode list: %s", dpModesRequested == 3 ? "four modes requested (rdna4-modes=3); decided when macOS first asks" :
		      dpModesRequested == 2 ? "three modes requested (rdna4-modes=2); decided when macOS first asks" :
		      dpModesRequested ? "two modes requested (rdna4-modes=1); decided when macOS first asks" : "one mode (as before)");
	}

	// (roadmap-4k160 B2a-0) the extra drawing size, opt-in (NVRAM or boot-arg rdna4-hidpi=1). Its aperture memory is
	// allocated here, once; without it the size is never published.
	{
		// Absent everywhere = 2 (all three drawing sizes = the scaled HiDPI list); an explicit rdna4-hidpi=0 still turns it off.
		uint32_t hidpi = 0; bool hidpiSet = PE_parse_boot_argn("rdna4-hidpi", &hidpi, sizeof(hidpi));
		if (!hidpi) {
			if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
				if (OSObject *value = options->copyProperty("rdna4-hidpi")) {
					hidpiSet = true;
					const char *text = nullptr; unsigned length = 0;
					if (OSData *data = OSDynamicCast(OSData, value)) {
						text = static_cast<const char *>(data->getBytesNoCopy()); length = data->getLength();
					} else if (OSString *string = OSDynamicCast(OSString, value)) {
						text = string->getCStringNoCopy(); length = string->getLength();
					}
					hidpi = rdna4_label_hz(text, length);
					value->release();
				}
				options->release();
			}
		}
		if (!hidpiSet && rdna4_navi48_defaults(provider)) hidpi = 2u;   // The default only on the proven Navi 48
		if (!hidpiSet && rdna4_hidpi_default(provider)) hidpi = 2u;     // And on every other RDNA4 card we drive (RX 9060 XT), for any monitor
		dpHiDpiRequested = (hidpi == 1 || hidpi == 2) ? hidpi : 0u;   // 1 = 5120 x 2880 only, 2 = all three sizes
		mainSwitch = rdna4_nvram_decimal("navi48-mainrates") == 1u ? 1u : 0u;
		// On by default on the RX 9060 XT (1002:7590), as the bring-up kext's half has been since kernel 0.1.93; the list appears
		// only when the kext hands over a table of >= 2 rates. NVRAM navi48-nomainrates=1 = off (the kext's own switch-off name).
		// ... and on every other RDNA4 card: an unqualified monitor on an RX 9070 XT listed ONE mode and no refresh rate
		// menu (XFX RX 9070 XT + LG 2560 x 1440 144 Hz, 4 Dec 2026). The qualified monitor is not touched (OpTable is refused for it below).
		if (!mainSwitch && rdna4_nvram_decimal("navi48-nomainrates") != 1u) mainSwitch = 1u;   // The unqualified monitor's own rates (the bring-up kext's table)
	}

	uint32_t hwcur = 0;
	if (rdna4_arg(provider, "rdna4-hwcursor", &hwcur, 1u) && hwcur != 0) {   // Built-in default
		hwCursorRequested = true;
		uint32_t cmode = 0;
		if (rdna4_arg(provider, "rdna4-curmode", &cmode, 2u) &&
		    (cmode == 2 || cmode == 3))   // 2 premult, 3 straight alpha
			hwCursorMode = cmode;
	}

	// Grab the bootloader-provided framebuffer before anything else touches it.
	if (!captureConsoleInfo()) {
		FBLOG("start: could not capture console framebuffer, aborting");
		return false;
	}

	// The drawing sizes and their aperture need the PANEL size, known only from here on (0.0.33 sized them before
	// captureConsoleInfo(): fbWidth was 0, so no aperture and no HiDPI sizes at all, also on the qualified 4K monitor).
	// (role swap) run again after the EDID probe when it resized the console for the 4K
	auto sizeDrawing = [&]() {
		genSizes = rdna4hidpi::sizes_for(fbWidth, fbHeight);          // The steps of THIS panel (used when the monitor is not the qualified one); 0.0.47: below 3840 wide the plain smaller resolutions
		if (genSizes.count) {
			char t[160]; size_t at = 0; t[0] = 0;
			for (unsigned i = 0; i < genSizes.count && at < sizeof(t); ++i)
				at += (size_t)snprintf(t + at, sizeof(t) - at, "%s%ux%u", i ? ", " : "", (unsigned)genSizes.size[i].width, (unsigned)genSizes.size[i].height);
			FBLOG("start: drawing sizes of this %u x %u panel (any monitor): %s", (unsigned)fbWidth, (unsigned)fbHeight, t);
		}
		if (dpHiDpiRequested) {
			rdna4modes::Size big = rdna4modes::draw_size(rdna4modes::wanted_sizes(dpHiDpiRequested));   // One aperture, sized for the largest PUBLISHED drawing size
			if (fbWidth != 3840u || fbHeight != 2160u) big = rdna4modes::Size{0u, 0u};   // The fixed table is only ever published for a 3840 x 2160 panel
			const rdna4hidpi::Size gen = dpHiDpiRequested == 1u && genSizes.count ? genSizes.size[0] : rdna4hidpi::largest(genSizes);
			if ((uint64_t)gen.width * gen.height > (uint64_t)big.width * big.height) big = rdna4modes::Size{gen.width, gen.height};
			const vm_size_t bytes = static_cast<vm_size_t>(big.width) * big.height * 4u;
			if (bytes) drawAperture = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task, kIOMemoryKernelUserShared | kIODirectionInOut, bytes, page_size);
			if (drawAperture) bzero(drawAperture->getBytesNoCopy(), bytes);
			FBLOG("start: drawing sizes up to %u x %u requested (rdna4-hidpi=%u): aperture %s (%lu bytes)", (unsigned)big.width, (unsigned)big.height, (unsigned)dpHiDpiRequested,
			      drawAperture ? "allocated" : "NOT allocated, size not published", (unsigned long)bytes);
		}
	};
	sizeDrawing();

	// Enable memory space so the aperture is reachable; do NOT enable bus
	// mastering — we never issue DMA.
	pciDevice->setMemoryEnable(true);

	// Precise model on the PCI nub (System Report / ioreg diagnostics).
	uint32_t vd = pciDevice->configRead32(kIOPCIConfigVendorID);
	static const char kModelPro[] = "AMD Radeon AI PRO R9700", kModelXT[] = "AMD Radeon RX 9070 XT", kModel9060[] = "AMD Radeon RX 9060 XT";
	const bool proCard = (vd >> 16) == 0x7551, n44Card = (vd >> 16) == 0x7590;   // UNI: 0x7590 = Navi 44
	const char *model = proCard ? kModelPro : n44Card ? kModel9060 : kModelXT;
	const unsigned int modelLen = (unsigned int)(proCard ? sizeof kModelPro : n44Card ? sizeof kModel9060 : sizeof kModelXT);
	// "model" on the PCI device is DATA on a Mac (<"AMD Radeon ...">, NUL-terminated), not a string. Applications read it with
	// CFData calls: Geekbench 7 threw "-[__NSCFString bytes]: unrecognized selector" in OSXSystem::gpu_models() before showing a window.
	if (OSData *md = OSData::withBytes(model, modelLen)) { pciDevice->setProperty("model", md); md->release(); }
	setProperty("GPU,Variant", model);
	// This node's own "model" came from the personality in Info.plist ("AMD Radeon RX 9070 Series", one string for both device
	// IDs). System Information builds its GPU entry's model from it and looks for the Metal device BY THAT NAME (SPDisplaysReporter
	// compares -[MTLDevice name] with it before it asks supportsFamily:), so "Metal Support" never appeared: the Metal device is named
	// after the precise card. Same call and same string as the line above: no new import.
	setProperty("model", model);

	// Registers first: the on-die discovery fallback needs MMIO.
	bool haveMmio = mapRegisters();

	// Best effort: connector layout and firmware info for later native
	// mode-setting work. The framebuffer itself does not depend on this.
	loadVBIOS();

	// If the VBIOS route did not yield IP discovery (no full flash dump
	// injected), read the PSP's on-die copy from top-of-VRAM — makes the
	// ATY,bin_image injection optional.
	if (haveMmio && !ipDiscovery.isValid())
		loadOnDieDiscovery();
	publishBootCardFacts();

	// Best effort: prove register MMIO works with one safe read (VRAM size),
	// then dump the DCN output-colour registers (read-only) for diagnosis.
	if (haveMmio) {
		probeMemSize();
		dumpDCN();
		tryForce8bpc();
		probeEDID();
		if (getProperty("RDNA4,ConsoleResized")) {      // role swap: the panel is now 3840 x 2160; the drawing sizes and the console facts follow
			if (drawAperture) { drawAperture->release(); drawAperture = nullptr; }
			sizeDrawing();
			setProperty("Console,Width", static_cast<uint64_t>(fbWidth), 32);
			setProperty("Console,Height", static_cast<uint64_t>(fbHeight), 32);
			setProperty("Console,RowBytes", static_cast<uint64_t>(fbRowBytes), 32);
			setProperty("Console,Length", fbLength, 64);
		}
		dumpModeState();
		initHWCursor();
		dmubHistory();
		dumpDmubVersion();
		dmubPing();
		dmubCursorTest();
		smuPing();
		dumpIH();
		dumpPSP();
	}
	publishI2C();

	if (!super::start(provider)) {
		FBLOG("start: super::start failed");
		return false;
	}

	dpWriters.ready();
	if (hwCursorReady && !hwCursorOffered) seedHiddenCursor();   // H2
	FBLOG("started");
	return true;
}

void RDNA4FB::stop(IOService *provider) {
	FBLOG("stop");
	if (idleSleepAssertion) {
		if (IOPMrootDomain *root = getPMRootDomain()) (void)root->releasePMAssertion(idleSleepAssertion);
		idleSleepAssertion = 0;
	}
	bool drained = false;
	{
		DpProviderLock locked(dpProtocolLock);
		// A local lease drops writer admission before sibling calls / delay.
        // Keep its buffers and protocol lock alive if stop races that gap.
        drained = dpWriters.close() && !i2cBusy;
		if (!drained && !dpSelfPinned) { retain(); dpSelfPinned = true; }
	}
	vblEnabled = false;
	vblProc = nullptr;
	if (vblTimer) {
		vblTimer->cancelTimeout();
		if (getWorkLoop())
			getWorkLoop()->removeEventSource(vblTimer);
		vblTimer->release();
		vblTimer = nullptr;
	}
	if (shmDbgTimer) {
		shmDbgTimer->cancelTimeout();
		if (getWorkLoop())
			getWorkLoop()->removeEventSource(shmDbgTimer);
		shmDbgTimer->release();
		shmDbgTimer = nullptr;
	}
	// No allocation is released while a retained owner or admitted callback
	// can reference it. Forced stop closes all guards; resources stay pinned.
	if (!drained) { super::stop(provider); return; }
	hwCursorReady = false;
	if (cursorScaled) {
		IOFree(cursorScaled, kCursorBytes);
		cursorScaled = nullptr;
	}
	if (cursorStage) {
		IOFree(cursorStage, kCursorBytes);
		cursorStage = nullptr;
	}
	if (cursorMap) {
		cursorMap->release();
		cursorMap = nullptr;
		cursorVram = nullptr;
	}
	if (onDieDisc) {
		IOFree(onDieDisc, 10 << 10);
		onDieDisc = nullptr;
	}
	unmapRegisters();
	freeVBIOS();
	super::stop(provider);
}

void RDNA4FB::free() {
	// A held/closing transaction has an explicit self-retain in stop/Begin.
	if (dpCursorStore) { delete dpCursorStore; dpCursorStore = nullptr; }
	if (drawAperture) { drawAperture->release(); drawAperture = nullptr; }
	if (dpProtocolLock) { IOLockFree(dpProtocolLock); dpProtocolLock = nullptr; }
	super::free();
}

// ---------------------------------------------------------------------------
// IOFramebuffer — bring-up
// ---------------------------------------------------------------------------

IOReturn RDNA4FB::enableController() {
	// The controller is already "enabled": the firmware programmed the display
	// pipe and scanout address. We just re-validate the console geometry.
	if (fbPhysBase == 0 && !captureConsoleInfo())
		return kIOReturnNoResources;

	// Register power states here, not in start(): IOFramebuffer's power
	// machinery is only ready once the framebuffer is opened (this is where
	// IONDRVFramebuffer::enableController calls its initForPM too).
	// Registering from start() hung boot: registerPowerDriver kicks off an
	// immediate power change into IOFramebuffer::setPowerState before the
	// controller/workloop state it needs exists.
	initForPM();

	FBLOG("enableController: adopting firmware scanout %ux%u", fbWidth, fbHeight);
	return kIOReturnSuccess;
}

bool RDNA4FB::isConsoleDevice() {
	return true;
}

// ---------------------------------------------------------------------------
// IOFramebuffer — memory
// ---------------------------------------------------------------------------

IODeviceMemory *RDNA4FB::getApertureRange(IOPixelAperture aperture) {
	if (aperture != kIOFBSystemAperture)
		return nullptr;
	// (roadmap-4k160 B2a-0) the extra drawing size is larger than the firmware framebuffer; its aperture is our own
	// buffer (an IOMemoryDescriptor like IODeviceMemory, which adds no members; the caller only maps it).
	if (drawAperture && modeSizes() && rdna4modes::size_index(__atomic_load_n(&dpWantedMode, __ATOMIC_ACQUIRE)) >= 1u) {   // Any extra size
		drawAperture->retain();
		return reinterpret_cast<IODeviceMemory *>(drawAperture);
	}
	if (fbPhysBase == 0 || fbLength == 0)
		return nullptr;

	// A fresh instance (retain) per contract with the caller.
	return IODeviceMemory::withRange(fbPhysBase, fbLength);
}

IODeviceMemory *RDNA4FB::getVRAMRange() {
	// We expose only the scanout region as "VRAM"; we do not manage the card's
	// full VRAM because we have no memory controller driver.
	if (fbPhysBase == 0 || fbLength == 0)
		return nullptr;
	return IODeviceMemory::withRange(fbPhysBase, fbLength);
}

// ---------------------------------------------------------------------------
// IOFramebuffer — pixel / mode description
// ---------------------------------------------------------------------------

const char *RDNA4FB::getPixelFormats() {
	// NUL-separated, double-NUL terminated list. IO32BitDirectPixels is a
	// string literal macro from IOGraphicsTypes.h.
	static const char formats[] = IO32BitDirectPixels "\0";
	static const char formats30[] = IO32BitDirectPixels "\0" kIO30BitDirectPixels "\0";   // Depth index 1 = ARGB2101010
	return allow30() ? formats30 : formats;
}

// (roadmap-4k160 A1a) decided once, at the first question about the mode list (the EDID has long been read by then;
// start() cannot decide it, the cache is still empty there). Never changes afterwards.
unsigned RDNA4FB::modeLevel() {
	uint32_t state = __atomic_load_n(&dpModesState, __ATOMIC_ACQUIRE);
	if (!state) {
		const bool qualified = rdna4modes::monitor_qualified(edidData, edidLen);
		uint32_t decided = 1u + rdna4modes::level(dpModesRequested, qualified, fbWidth, fbHeight), expected = 0;
		if (__atomic_compare_exchange_n(&dpModesState, &expected, decided, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
			state = decided;
			FBLOG("mode list: %s (requested %u, monitor qualified %u, %u x %u)",
			      state == 4u ? "FOUR modes: id 1 = 60 Hz, id 3 = 120 Hz, id 4 = 144 Hz, id 2 = 160 Hz" :
			      state == 3u ? "THREE modes: id 1 = 60 Hz, id 3 = 120 Hz, id 2 = 160 Hz" : state == 2u ? "TWO modes: id 1 = 60 Hz, id 2 = 160 Hz" : "one mode",
			      (unsigned)dpModesRequested, (unsigned)qualified, (unsigned)fbWidth, (unsigned)fbHeight);
			setProperty("RDNA4,ModeList", state == 4u ? "60,120,144,160" : state == 3u ? "60,120,160" : state == 2u ? "60,160" : "single");
		} else state = expected;
	}
	return state - 1u;
}
bool RDNA4FB::twoModes() { return modeLevel() != 0u; }
// Panel / drawing ratio of the mode macOS selected (1/1 for the panel's own size and whenever sizes are not published)
rdna4cursor::Ratio RDNA4FB::cursorDrawRatio() {
	if (!drawAperture || !modeSizes()) return rdna4cursor::Ratio{1, 1};
	const uint32_t index = rdna4modes::size_index(__atomic_load_n(&dpWantedMode, __ATOMIC_ACQUIRE));
	if (index == 0) return rdna4cursor::Ratio{1, 1};
	return rdna4cursor::ratio(fbWidth, drawSizeOf(index).width);
}

unsigned RDNA4FB::modeSizes() {
	const unsigned level = modeLevel();
	if (level) return rdna4modes::sizes(dpHiDpiRequested, level, drawAperture != nullptr);   // the qualified monitor: exactly 0.0.32
	// Any other monitor: the steps of its panel (src/hidpigen.hpp), one with rdna4-hidpi=1, all with 2 (the default)
	if (!drawAperture || !dpHiDpiRequested || !genSizes.count) return 0u;
	return dpHiDpiRequested == 1u ? 1u : genSizes.count;
}
// The drawing size of a size index for THIS monitor (index 0 = the panel)
rdna4modes::Size RDNA4FB::drawSizeOf(uint32_t index) {
	if (modeLevel()) return rdna4modes::draw_size(index);   // the qualified 3840 x 2160 monitor: the fixed table, exactly 0.0.32
	const rdna4hidpi::Size s = rdna4hidpi::at(genSizes, fbWidth, fbHeight, index);
	return rdna4modes::Size{s.width, s.height};
}
// (Navi48MainRates.h) the unqualified monitor's own rates. Never for the qualified monitor (its fixed list stays exactly 0.0.32's).
bool RDNA4FB::mainList() { return mainSwitch && __atomic_load_n(&mainRowCount, __ATOMIC_ACQUIRE) >= 2u && modeLevel() == 0u; }
const n48mainrates::Row *RDNA4FB::mainRow(uint32_t rateId) {
	const uint32_t n = __atomic_load_n(&mainRowCount, __ATOMIC_ACQUIRE);
	for (uint32_t i = 0; i < n && i < n48mainrates::kMaxRows; ++i) if (mainRows[i].id == rateId) return &mainRows[i];
	return nullptr;
}
// the ids, rates first in the kext's order, then the same rates at every drawing size
uint32_t RDNA4FB::mainModeCount() { return __atomic_load_n(&mainRowCount, __ATOMIC_ACQUIRE) * (1u + modeSizes()); }
uint32_t RDNA4FB::mainIdAt(uint32_t i) {
	const uint32_t n = __atomic_load_n(&mainRowCount, __ATOMIC_ACQUIRE);
	if (!n) return 0u;
	const uint32_t size = i / n, row = i % n;
	return size <= modeSizes() ? (mainRows[row].id | (size << rdna4modes::kSizeShift)) : 0u;
}
bool RDNA4FB::mainKnown(uint32_t id) {
	return rdna4modes::size_index(id) <= modeSizes() && rdna4modes::size_index(id) <= rdna4modes::kMaxIndex && mainRow(rdna4modes::rate_id(id)) != nullptr;
}

// ---------------------------------------------------------------------------
// HDR stage 1 (src/hdrcaps.hpp): capability only, nothing on the link changes
// ---------------------------------------------------------------------------

// force = a mode-list path (decide now, whatever the cache holds); otherwise the decision waits for a COMPLETE EDID cache.
uint32_t RDNA4FB::hdrDecide(bool force) {
	uint32_t state = __atomic_load_n(&hdrState, __ATOMIC_ACQUIRE);
	if (state || !hdrSwitch) return state;
	const bool complete = edidLen >= 128 && edidLen >= 128u * (1u + edidData[126]);
	if (!force && !complete) return 0;
	uint32_t decided = 1u;
	rdna4hdr::Sink sink{};
	if (complete) sink = rdna4hdr::parse(edidData, edidLen);
	if (rdna4hdr::offered(sink)) {
		decided = 2u;
		uint8_t base[128], view[256];
		if (rdna4_edid_base_only(edidData, edidLen, base) && rdna4hdr::edid_view(base, sink, view)) {
			memcpy(hdrEdid, view, sizeof(hdrEdid));   // identical bytes from any racer; written before the state is published
			decided = 3u;
		}
		// The HDR static metadata packet, from this monitor's own EDID (chromaticity + the HDR block's luminance)
		n48dphdr::Meta meta{};
		if (n48dphdr::meta_from_edid(edidData, rdna4hdr::max_nits(sink.maxLum), rdna4hdr::max_nits(sink.maxAvg), sink.minLum, &meta)) {
			n48dphdr::build(meta, hdrSdp);
			hdrSdpOk = n48dphdr::sdp_ok(hdrSdp);
		}
	}
	hdrSink = sink;
	uint32_t expected = 0;
	if (!__atomic_compare_exchange_n(&hdrState, &expected, decided, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
		return expected;
	char text[200];
	snprintf(text, sizeof(text), "%s; EDID %u bytes; HDR block %u (EOTF 0x%02x: PQ %u, HLG %u; max %u / avg %u cd/m2); colorimetry %u (BT.2020 RGB %u); switch %u",
	         decided >= 2u ? "offered" : "not offered", (unsigned)edidLen, (unsigned)sink.hdr, (unsigned)sink.eotf, (unsigned)sink.pq,
	         (unsigned)sink.hlg, (unsigned)rdna4hdr::max_nits(sink.maxLum), (unsigned)rdna4hdr::max_nits(sink.maxAvg),
	         (unsigned)sink.colorimetry, (unsigned)sink.bt2020rgb, (unsigned)hdrSwitch);
	FBLOG("hdr: %s", text);
	setProperty("RDNA4,HDR", text);
	if (hdrSdpOk) setProperty("RDNA4,HDRPacket", hdrSdp, static_cast<unsigned>(sizeof(hdrSdp)));
	if (edidLen >= 128 && edidLen <= 1024) setProperty("RDNA4,EDIDRaw", edidData, static_cast<unsigned>(edidLen));
	if (decided >= 2u && (hdrSwitch & rdna4hdr::kSwRange)) hdrPublishRange();
	return decided;
}

bool RDNA4FB::hdrOffered() { return hdrSwitch && hdrDecide(true) >= 2u; }

// The 30-bit desktop (depth index 1, ARGB2101010) is offered when the gate is on, the HDR switch lists the kernel's ARGB2101010
// (bit 128, which the kernel gets only with HDR offered: dp_provider.inc Flag10Bit), the channel map is the standard one, and the monitor's
// EDID (1.4, digital) says 10 or more bits per colour. Decided once, after the HDR decision (the mode list forces that one first), so the
// depth list does not change under macOS afterwards.
bool RDNA4FB::allow30() {
	uint32_t st = __atomic_load_n(&fb30State, __ATOMIC_ACQUIRE);
	if (st) return st == 2u;
	// the HDR decision is never FORCED here (an early question must not decide HDR before the EDID is cached): undecided = no, not latched
	const uint32_t hs = __atomic_load_n(&hdrState, __ATOMIC_ACQUIRE);
	if (fb30Gate && (hdrSwitch & rdna4hdr::kSw10Bit) && channelMap == 0 && hs == 0u) return false;
	if (!fb30Gate || !(hdrSwitch & rdna4hdr::kSw10Bit) || channelMap != 0 || hs < 2u || edidLen < 128) {
		st = 1u;
	} else {
		const uint8_t in = edidData[20];
		const unsigned bits = (in >> 4) & 7u;   // EDID 1.4 digital: 1 = 6, 2 = 8, 3 = 10, 4 = 12, 5 = 14, 6 = 16 bits per colour
		st = ((in & 0x80u) && edidData[18] == 1 && edidData[19] >= 4 && bits >= 3u && bits <= 6u) ? 2u : 1u;
	}
	uint32_t expected = 0;
	if (__atomic_compare_exchange_n(&fb30State, &expected, st, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
		FBLOG("depth: 30-bit desktop %s (gate %u, switch %u, channel map %u, EDID input 0x%02x)", st == 2u ? "OFFERED (depth 1 = ARGB2101010)" : "not offered",
		      (unsigned)fb30Gate, (unsigned)hdrSwitch, (unsigned)channelMap, edidLen >= 128 ? (unsigned)edidData[20] : 0u);
		setProperty("RDNA4,10Bit", st == 2u ? "offered" : "not offered");
		return st == 2u;
	}
	return expected == 2u;
}

// Variable modes. Decided once, with the mode list (the HDR decision is forced first there): the gate, the qualified monitor's
// fixed list with its 160 Hz modes, the timing answers (HDR switch timing bit), and an EDID CoreDisplay counts Adaptive-Sync capable whose
// range reaches 160 Hz.
// ANY DisplayPort monitor: a foreign monitor's own list (mainList) gets Variable copies of its rows at the top of its EDID range
// (each drawing size), with timing answers built from the row; the range is published for it too (SDR only when HDR is not offered).
// Undecided (not latched) while a foreign monitor's rows have not arrived: the list is not served before they do or the switch is off.
bool RDNA4FB::vrrMainRowOk(uint32_t rateId, const rdna4vrr::Range &r) {
	const n48mainrates::Row *row = mainRow(rateId);
	return row && row->pixKhz && row->hTotal > row->width && row->vTotal > row->height && rdna4vrr::copy_rate((row->milliHz + 500u) / 1000u, r) &&
	       rdna4vrr::extension(static_cast<uint64_t>(row->pixKhz) * 1000ull, row->hTotal, row->vTotal, r.minHz) != 0u;
}
bool RDNA4FB::vrrOffered() {
	uint32_t st = __atomic_load_n(&vrrState, __ATOMIC_ACQUIRE);
	if (st) return st == 2u;
	rdna4vrr::Range r{};
	const bool edid = rdna4vrr::edid_range(edidData, edidLen, &r);
	const bool mainL = mainList();
	if (vrrGate && edid && !modeLevel() && !mainL && mainSwitch && !__atomic_load_n(&listServed, __ATOMIC_ACQUIRE)) return false;   // Rows still to come
	uint32_t rows = 0;
	if (mainL && edid) { const uint32_t n = __atomic_load_n(&mainRowCount, __ATOMIC_ACQUIRE); for (uint32_t i = 0; i < n && i < n48mainrates::kMaxRows; ++i) if (vrrMainRowOk(mainRows[i].id, r)) ++rows; }
	const bool qual = modeLevel() >= 1u && !mainL && hdrOn(rdna4hdr::kSwTiming) && rdna4vrr::copy_rate(160u, r);
	const bool ok = vrrGate && edid && (qual || rows != 0u);
	if (ok) vrrRange = r;   // written before the state is published
	uint32_t expected = 0;
	if (!__atomic_compare_exchange_n(&vrrState, &expected, ok ? 2u : 1u, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return expected == 2u;
	char text[200];
	snprintf(text, sizeof(text), "%s; EDID range %s %u..%u Hz; gate %u, mode level %u, monitor list %u (%u row(s) at the range's top), timing answers %u",
	         ok ? (qual ? "offered (Variable copies of the 160 Hz modes)" : "offered (Variable copies of the monitor's top-rate rows)") : "not offered",
	         edid ? "ok" : "absent / not DisplayPort continuous", (unsigned)r.minHz, (unsigned)r.maxHz, (unsigned)vrrGate, (unsigned)modeLevel(),
	         mainL ? 1u : 0u, (unsigned)rows, hdrOn(rdna4hdr::kSwTiming) ? 1u : 0u);
	FBLOG("vrr: %s", text);
	setProperty("RDNA4,Vrr", text);
	if (ok) hdrPublishRange();   // With the VRR flag (again, if the HDR decision published it first)
	return ok;
}
uint32_t RDNA4FB::vrrCopyCount() {
	if (!vrrOffered()) return 0u;
	if (mainList()) {
		const uint32_t n = __atomic_load_n(&mainRowCount, __ATOMIC_ACQUIRE);
		uint32_t k = 0;
		for (uint32_t i = 0; i < n && i < n48mainrates::kMaxRows; ++i) if (vrrMainRowOk(mainRows[i].id, vrrRange)) ++k;
		return k * (1u + modeSizes());
	}
	const rdna4modes::ListX l = rdna4modes::list_x(modeLevel(), modeSizes());
	uint32_t n = 0;
	for (uint32_t i = 0; i < l.count; ++i) if (rdna4modes::rate_id(l.ids[i]) == rdna4modes::kId160) ++n;
	return n;
}
bool RDNA4FB::vrrKnown(uint32_t id) {
	if (!rdna4vrr::is_vrr(id) || !vrrOffered()) return false;
	if (mainList()) {   // 0.0.59; 0.0.60: and the HDR10 twin of a copy
		const uint32_t b = rdna4vrr::strip(id), bb = rdna4hdr::base_id(b);
		return (!rdna4hdr::is_twin(b) || twinsOn()) && mainKnown(bb) && vrrMainRowOk(rdna4modes::rate_id(bb), vrrRange);
	}
	const uint32_t base = rdna4hdr::base_id(rdna4vrr::strip(id));
	if (rdna4hdr::is_twin(rdna4vrr::strip(id)) && !twinsOn()) return false;
	return rdna4modes::rate_id(base) == rdna4modes::kId160 && rdna4modes::known_x(modeLevel(), modeSizes(), base);
}
void RDNA4FB::vrrRecord(bool on, uint32_t id) {
	const uint32_t v = on ? 1u : 0u, was = __atomic_exchange_n(&vrrWanted, v, __ATOMIC_ACQ_REL);
	if (was == v) return;
	if (dpProtocolLock) IOLockLock(dpProtocolLock);
	vrrChangedAtNs = dpProviderNow();
	__atomic_add_fetch(&vrrChanges, 1u, __ATOMIC_ACQ_REL);
	if (dpProtocolLock) IOLockUnlock(dpProtocolLock);
	FBLOG("vrr: macOS selected %s mode 0x%x (range bottom %u Hz); the bring-up kext follows at its next look", v ? "a VARIABLE" : "a fixed", (unsigned)id,
	      (unsigned)vrrRange.minHz);
	setProperty("RDNA4,VrrWanted", v ? "on" : "off");
}

// The HDR10 twins. The qualified monitor's fixed list: as before. A foreign monitor's own list (mainList): when its EDID came over
// AUX (a DisplayPort monitor: the HDR packet is a DisplayPort SDP; an HDMI main monitor gets no twins, so no HDR switch without a signal).
bool RDNA4FB::twinsOn() { return hdrOn(rdna4hdr::kSwTwins) && (!mainList() || sinkAuxValid); }
bool RDNA4FB::hdrOn(uint32_t bit) {
	if (!hdrOffered() || !(hdrSwitch & bit)) return false;
	if (bit == rdna4hdr::kSwTwins) return (hdrSwitch & rdna4hdr::kSwTiming) != 0;   // a twin is found through its timing
	return true;
}

// Every selector macOS asks about that the driver does not answer, once each (RDNA4,HDRQueries); the HDR metadata attribute
// ('hdrm') is logged every time with its value.
void RDNA4FB::hdrNote(char kind, IOSelect selector, uintptr_t value) {
	if (!hdrSwitch) return;
	if (selector == kIOFBHDRMetaDataAttribute) {
		FBLOG("hdr: macOS sent the HDR metadata attribute 'hdrm' (%c) value 0x%llx", kind, (unsigned long long)value);
		char text[40]; snprintf(text, sizeof(text), "%c 0x%llx", kind, (unsigned long long)value);
		setProperty("RDNA4,HDRMetaDataCall", text);
		notifyDpWantWake();
	}
	const uint32_t n = __atomic_load_n(&hdrSeenCount, __ATOMIC_ACQUIRE);
	for (uint32_t i = 0; i < n && i < 32u; ++i) if (hdrSeen[i] == selector && hdrSeenKind[i] == kind) return;
	if (n >= 32u) return;
	hdrSeen[n] = selector; hdrSeenKind[n] = kind;
	__atomic_store_n(&hdrSeenCount, n + 1u, __ATOMIC_RELEASE);
	auto ch = [](uint32_t v) -> char { const char c = static_cast<char>(v & 0xffu); return (c >= 0x20 && c < 0x7f) ? c : '.'; };
	FBLOG("hdr: unanswered %c selector '%c%c%c%c' (0x%08x)", kind, ch(selector >> 24), ch(selector >> 16), ch(selector >> 8), ch(selector), (unsigned)selector);
	char list[32 * 8 + 1]; size_t at = 0; list[0] = 0;
	for (uint32_t i = 0; i <= n && at + 8 < sizeof(list); ++i) {
		const uint32_t v = hdrSeen[i];
		list[at++] = i ? ' ' : hdrSeenKind[i]; if (i) list[at++] = hdrSeenKind[i];
		list[at++] = ':'; list[at++] = ch(v >> 24); list[at++] = ch(v >> 16); list[at++] = ch(v >> 8); list[at++] = ch(v);
		list[at] = 0;
	}
	setProperty("RDNA4,HDRQueries", list);
}

// IOFBTimingRange (IODisplayTimingRangeV2): CoreDisplay's SupportsHDRMode reads supportedDynamicRangeModes (offset 0xea) from it.
// It also lets the OS describe EDID timings to the driver; validateDetailedTiming refuses every one of them, so the mode list
// stays the driver's own.
void RDNA4FB::hdrPublishRange() {
	static_assert(offsetof(IODisplayTimingRangeV2, supportedDynamicRangeModes) == 0xea, "CoreDisplay reads the dynamic range at 0xea");
	IODisplayTimingRangeV2 r;
	bzero(&r, sizeof(r));
	r.version = kIOTimingRangeV2;
	r.minPixelClock = 25000000ull;   r.maxPixelClock = 1600000000ull;   // the base block's range limit is 1600 MHz
	const bool vrr = vrrOffered();
	const bool hdr = __atomic_load_n(&hdrState, __ATOMIC_ACQUIRE) >= 2u && (hdrSwitch & rdna4hdr::kSwRange);   // The range may be published for VRR alone
	r.supportedSyncFlags = kIORangeSupportsSeparateSyncs | (vrr ? rdna4vrr::kRangeSupportsVRR : 0u);
	r.minFrameRate = 24;   r.maxFrameRate = (vrr && vrrRange.maxHz > 165u) ? vrrRange.maxHz + 1u : 165;
	r.minLineRate = 15000; r.maxLineRate = 400000;
	r.maxHorizontalTotal = 8192; r.maxVerticalTotal = 8192;
	r.charSizeHorizontalActive = r.charSizeHorizontalBlanking = r.charSizeHorizontalSyncOffset = r.charSizeHorizontalSyncPulse = 1;
	r.charSizeVerticalActive = r.charSizeVerticalBlanking = r.charSizeVerticalSyncOffset = r.charSizeVerticalSyncPulse = 1;
	r.charSizeHorizontalBorderLeft = r.charSizeHorizontalBorderRight = r.charSizeVerticalBorderTop = r.charSizeVerticalBorderBottom = 1;
	r.charSizeHorizontalTotal = r.charSizeVerticalTotal = 1;
	r.minHorizontalActiveClocks = 640;  r.maxHorizontalActiveClocks = 7680;
	r.minHorizontalBlankingClocks = 32; r.maxHorizontalBlankingClocks = 4096;
	r.minHorizontalSyncOffsetClocks = 1; r.maxHorizontalSyncOffsetClocks = 4096;
	r.minHorizontalPulseWidthClocks = 1; r.maxHorizontalPulseWidthClocks = 4096;
	r.minVerticalActiveClocks = 480;    r.maxVerticalActiveClocks = 4320;
	r.minVerticalBlankingClocks = 2;    r.maxVerticalBlankingClocks = 4096;
	r.minVerticalSyncOffsetClocks = 1;  r.maxVerticalSyncOffsetClocks = 4096;
	r.minVerticalPulseWidthClocks = 1;  r.maxVerticalPulseWidthClocks = 4096;
	r.maxNumLinks = 1; r.minLink0PixelClock = 25000; r.maxLink0PixelClock = 1600000;
	r.supportedPixelEncoding = kIORangePixelEncodingRGB444;
	r.supportedBitsPerColorComponent = kIORangeBitsPerColorComponent8 | (hdr ? kIORangeBitsPerColorComponent10 : 0u);
	r.supportedColorimetryModes = kIORangeColorimetryNativeRGB | kIORangeColorimetrysRGB | kIORangeColorimetryBT709 | (hdr ? kIORangeColorimetryBT2020 : 0u);
	r.supportedDynamicRangeModes = kIORangeDynamicRangeSDR | (hdr ? kIORangeDynamicRangeHDR10 : 0u);
	r.maxBandwidth = 25920000000ull;   // DP HBR3 x4 payload
	setProperty(kIOFBTimingRangeKey, &r, sizeof(r));
	__atomic_store_n(&vrrRangePublished, 1u, __ATOMIC_RELEASE);
	FBLOG("hdr: IOFBTimingRange published (%s, VRR %s, max %u Hz); OS-programmed timings are refused", hdr ? "SDR + HDR10, RGB 8/10 bpc, BT.2020" : "SDR only, RGB 8 bpc",
	      vrr ? "on" : "off", (unsigned)r.maxFrameRate);
}

IOReturn RDNA4FB::getTimingInfoForDisplayMode(IODisplayModeID displayMode, IOTimingInformation *info) {
	if (rdna4vrr::is_vrr(static_cast<uint32_t>(displayMode))) {   // A Variable copy = its fixed timing + the blanking extension
		if (!info || !vrrKnown(static_cast<uint32_t>(displayMode))) return kIOReturnBadArgument;
		if (mainList()) return mainRowTiming(static_cast<uint32_t>(displayMode), true, info);
		const IOReturn rc = getTimingInfoForDisplayMode(static_cast<IODisplayModeID>(rdna4vrr::strip(static_cast<uint32_t>(displayMode))), info);
		if (rc != kIOReturnSuccess || !(info->flags & kIODetailedTimingValid)) return rc == kIOReturnSuccess ? kIOReturnBadArgument : rc;
		IODetailedTimingInformationV2 &d = info->detailedInfo.v2;
		d.verticalBlankingExtension = rdna4vrr::extension(d.pixelClock, d.horizontalActive + d.horizontalBlanking, d.verticalActive + d.verticalBlanking, vrrRange.minHz);
		return d.verticalBlankingExtension ? kIOReturnSuccess : kIOReturnBadArgument;
	}
	if (rotGate && info) {   // A rotated mode = its base mode's timing with CoreDisplay's rotation and desktop
		const int r = rotFind(static_cast<uint32_t>(displayMode));
		if (r >= 0) {
			const RotMode m = rotTab[r];
			const IOReturn rc = getTimingInfoForDisplayMode(static_cast<IODisplayModeID>(m.baseId), info);
			if (rc != kIOReturnSuccess) return rc;
			IODetailedTimingInformationV2 &d = info->detailedInfo.v2;
			d.scalerFlags = (d.scalerFlags & ~static_cast<UInt32>(kIOScaleRotateFlags)) | m.flags; d.horizontalScaled = m.dw; d.verticalScaled = m.dh;
			d.__reservedA[0] = m.coreId; info->flags |= kIODetailedTimingValid | kIOScalingInfoValid;
			return kIOReturnSuccess;
		}
	}
	// A foreign DisplayPort monitor with HDR: every mode of its own list answers with its row's timing, so CoreDisplay finds the HDR10
	// twin of the current mode (the equal timing with dynamicRange HDR10). Without the twins: as before (no fixed timing answers, 0.0.33).
	if (info && mainList() && twinsOn()) {   // an id that is not of the list (CoreDisplay's own): the old answer below
		const uint32_t mid = static_cast<uint32_t>(displayMode);
		if (!(mid & 0x80000000u) && mainKnown(rdna4hdr::base_id(mid))) return mainRowTiming(mid, false, info);
	}
	if (!info || !hdrOn(rdna4hdr::kSwTiming) || mainList())   // The monitor's own list has no fixed timing answers
		return super::getTimingInfoForDisplayMode(displayMode, info);
	const uint32_t id = static_cast<uint32_t>(displayMode);
	const bool twin = rdna4hdr::is_twin(id);
	const uint32_t base = rdna4hdr::base_id(id);
	if ((twin && !twinsOn()) || !rdna4modes::known_x(modeLevel(), modeSizes(), base))
		return kIOReturnBadArgument;
	rdna4hdr::Timing w{};
	if (!rdna4hdr::timing(rdna4modes::rate_id(base), &w)) return kIOReturnBadArgument;
	const rdna4modes::Size draw = drawSizeOf(rdna4modes::size_index(base));
	bzero(&info->detailedInfo, sizeof(info->detailedInfo));
	info->appleTimingID = kIOTimingIDInvalid;
	info->flags = kIODetailedTimingValid | kIOScalingInfoValid;
	IODetailedTimingInformationV2 &d = info->detailedInfo.v2;
	d.horizontalScaled = draw.width; d.verticalScaled = draw.height;   // the drawing size (3840 x 2160 for size index 0)
	d.signalConfig = kIODigitalSignal;
	d.pixelClock = d.minPixelClock = d.maxPixelClock = static_cast<UInt64>(w.khz) * 1000ull;
	d.horizontalActive = fbWidth ? fbWidth : 3840u;  d.horizontalBlanking = w.hTotal - d.horizontalActive;
	d.horizontalSyncOffset = w.hFront;               d.horizontalSyncPulseWidth = w.hSync;
	d.verticalActive = fbHeight ? fbHeight : 2160u;  d.verticalBlanking = w.vTotal - d.verticalActive;
	d.verticalSyncOffset = w.vFront;                 d.verticalSyncPulseWidth = w.vSync;
	d.horizontalSyncConfig = kIOSyncPositivePolarity; d.verticalSyncConfig = 0;
	d.pixelEncoding = kIOPixelEncodingRGB444;
	d.bitsPerColorComponent = twin ? kIOBitsPerColorComponent10 : kIOBitsPerColorComponent8;
	d.colorimetry = twin ? kIOColorimetryBT2020 : kIOColorimetrysRGB;
	d.dynamicRange = twin ? kIODynamicRangeHDR10 : kIODynamicRangeSDR;
	return kIOReturnSuccess;
}

// A foreign monitor's Variable copy. The row carries the raster (pixel clock, totals, active size), not the sync placement:
// a reduced-blanking placement inside the row's blanking (front porch, pulse), which nothing programs (the OTG keeps the row's timing).
// The same answer for every mode of a foreign monitor's list: variable = a Variable copy (with the blanking extension), and an
// HDR10 twin (kHdrTwinBit) says 10 bpc / BT.2020 / HDR10 on the same raster.
IOReturn RDNA4FB::mainRowTiming(uint32_t id, bool variable, IOTimingInformation *info) {
	const bool twin = rdna4hdr::is_twin(rdna4vrr::strip(id));
	const uint32_t base = rdna4hdr::base_id(rdna4vrr::strip(id));
	const n48mainrates::Row *row = mainRow(rdna4modes::rate_id(base));
	if (!info || !row || row->hTotal <= row->width || row->vTotal <= row->height) return kIOReturnBadArgument;
	const rdna4modes::Size draw = drawSizeOf(rdna4modes::size_index(base));
	bzero(&info->detailedInfo, sizeof(info->detailedInfo));
	info->appleTimingID = kIOTimingIDInvalid;
	info->flags = kIODetailedTimingValid | kIOScalingInfoValid;
	IODetailedTimingInformationV2 &d = info->detailedInfo.v2;
	d.horizontalScaled = draw.width ? draw.width : row->width; d.verticalScaled = draw.height ? draw.height : row->height;
	d.signalConfig = kIODigitalSignal;
	d.pixelClock = d.minPixelClock = d.maxPixelClock = static_cast<UInt64>(row->pixKhz) * 1000ull;
	const uint32_t hb = row->hTotal - row->width, vb = row->vTotal - row->height;
	d.horizontalActive = row->width;  d.horizontalBlanking = hb;
	d.horizontalSyncOffset = hb >= 80u ? 48u : hb / 4u + 1u;   d.horizontalSyncPulseWidth = hb >= 80u ? 32u : hb / 4u + 1u;
	d.verticalActive = row->height;   d.verticalBlanking = vb;
	d.verticalSyncOffset = vb >= 12u ? 3u : 1u;                d.verticalSyncPulseWidth = vb >= 12u ? 5u : 1u;
	d.horizontalSyncConfig = kIOSyncPositivePolarity; d.verticalSyncConfig = 0;
	d.pixelEncoding = kIOPixelEncodingRGB444;
	d.bitsPerColorComponent = twin ? kIOBitsPerColorComponent10 : kIOBitsPerColorComponent8;
	d.colorimetry = twin ? kIOColorimetryBT2020 : kIOColorimetrysRGB;
	d.dynamicRange = twin ? kIODynamicRangeHDR10 : kIODynamicRangeSDR;
	if (!variable) return kIOReturnSuccess;
	d.verticalBlankingExtension = rdna4vrr::extension(d.pixelClock, row->hTotal, row->vTotal, vrrRange.minHz);
	return d.verticalBlankingExtension ? kIOReturnSuccess : kIOReturnBadArgument;
}

// Rotation (see framebuffer.hpp).
void RDNA4FB::rotPublishProbe() {
	setProperty(kIOFBProbeOptionsKey, static_cast<unsigned long long>(0x400u), 32);   // kIOFBSetTransform only (no user probe-all)
	FBLOG("rotate: IOFBProbeOptions 0x400 published (kIOFBSetTransform): System Settings may offer the rotation");
}

int RDNA4FB::rotFind(uint32_t id) const {
	if (!(id & 0x80000000u)) return -1;
	const uint32_t n = rotCount < kRotMax ? rotCount : kRotMax;
	for (uint32_t i = 0; i < n; ++i) if (rotTab[i].coreId == id) return static_cast<int>(i);
	return -1;
}

void RDNA4FB::rotPublishState(const char *why) {
	char t[200];
	snprintf(t, sizeof(t), "%s; transform 0x%x, %u rotated mode(s), current 0x%x; validate ok %u / refused %u; sets %u",
	         why, (unsigned)__atomic_load_n(&fbTransform, __ATOMIC_ACQUIRE), (unsigned)rotCount, (unsigned)rotCurrent,
	         (unsigned)rotValidOk, (unsigned)rotValidNo, (unsigned)rotSets);
	IOFramebuffer::setProperty("RDNA4,RotateState", t);
}

// A rotated description CoreDisplay made from one of this driver's modes: the same raster, pixel clock and dynamic range, and its
// desktop the mode's drawing size (swapped at 90 / 270). Only the three real rotations (no mirrors).
bool RDNA4FB::rotMatch(const IODetailedTimingInformationV2 &d, uint32_t *baseOut) {
	const uint32_t f = d.scalerFlags & kIOScaleRotateFlags;
	if (f != kIOScaleRotate90 && f != kIOScaleRotate180 && f != kIOScaleRotate270) return false;
	if (!d.horizontalScaled || !d.verticalScaled || d.horizontalScaledInset || d.verticalScaledInset) return false;
	const bool swap = (f & kIOScaleSwapAxes) != 0;
	const IOItemCount n = getDisplayModeCount();
	if (!n || n > 512) return false;
	IODisplayModeID *ids = static_cast<IODisplayModeID *>(IOMalloc(n * sizeof(IODisplayModeID)));
	if (!ids) return false;
	bool found = false;
	if (getDisplayModes(ids) == kIOReturnSuccess) {
		for (IOItemCount i = 0; i < n && !found; ++i) {
			if (static_cast<uint32_t>(ids[i]) & 0x80000000u) continue;   // only the driver's own modes
			if (rdna4vrr::is_vrr(static_cast<uint32_t>(ids[i]))) continue;   // Fixed modes only
			IOTimingInformation ti; bzero(&ti, sizeof(ti));
			if (getTimingInfoForDisplayMode(ids[i], &ti) != kIOReturnSuccess || !(ti.flags & kIODetailedTimingValid)) continue;
			const IODetailedTimingInformationV2 &o = ti.detailedInfo.v2;
			if (o.horizontalActive != d.horizontalActive || o.verticalActive != d.verticalActive || o.pixelClock != d.pixelClock) continue;
			if ((o.dynamicRange == kIODynamicRangeHDR10) != (d.dynamicRange == kIODynamicRangeHDR10)) continue;
			const uint32_t ow = o.horizontalScaled ? o.horizontalScaled : o.horizontalActive, oh = o.verticalScaled ? o.verticalScaled : o.verticalActive;
			if (d.horizontalScaled != (swap ? oh : ow) || d.verticalScaled != (swap ? ow : oh)) continue;
			*baseOut = static_cast<uint32_t>(ids[i]); found = true;
		}
	}
	IOFree(ids, n * sizeof(IODisplayModeID));
	return found;
}

bool RDNA4FB::setProperty(const OSSymbol *aKey, OSObject *anObject) {
	if (rotGate && aKey && aKey->isEqualTo("IOFBTransform")) {
		const OSNumber *n = OSDynamicCast(OSNumber, anObject);
		const uint32_t v = n ? static_cast<uint32_t>(n->unsigned64BitValue()) : 0u;
		const uint32_t t = (v & kIOScaleRotateFlags) | ((v & 0xfu) << 4);
		const uint32_t was = __atomic_exchange_n(&fbTransform, t, __ATOMIC_ACQ_REL);
		if (was != t) {
			const uint32_t k = __atomic_add_fetch(&rotChanges, 1u, __ATOMIC_ACQ_REL);
			const char *deg = t == 0u ? "0" : t == kIOScaleRotate90 ? "90" : t == kIOScaleRotate180 ? "180" : t == kIOScaleRotate270 ? "270" : "mirrored";
			char text[96];
			snprintf(text, sizeof(text), "%s degrees (transform 0x%llx, scaler 0x%x); change %u", deg, (unsigned long long)(n ? n->unsigned64BitValue() : 0ull), (unsigned)t, (unsigned)k);
			FBLOG("rotate: %s%s", text, t ? "; the hardware pointer is refused while rotated" : "");
			IOFramebuffer::setProperty("RDNA4,Rotation", text);
			if (!t) { rotCount = 0; rotCurrent = 0; }
			rotPublishState(t ? "rotated" : "standard");
		}
	}
	return IOFramebuffer::setProperty(aKey, anObject);
}

IOReturn RDNA4FB::validateDetailedTiming(void *description, IOByteCount descripSize) {
	if (rotGate && description) {   // Rotated descriptions of the driver's own modes
		IODetailedTimingInformationV2 *d = nullptr; IODisplayModeInformation *mi = nullptr;
		if (descripSize == sizeof(IOFBDisplayModeDescription)) {
			IOFBDisplayModeDescription *m = static_cast<IOFBDisplayModeDescription *>(description);
			d = &m->timingInfo.detailedInfo.v2; mi = &m->info;
		} else if (descripSize == sizeof(IODetailedTimingInformationV2)) d = static_cast<IODetailedTimingInformationV2 *>(description);
		if (d && (d->scalerFlags & kIOScaleRotateFlags)) {
			uint32_t base = 0; const bool ok = rotMatch(*d, &base);
			if (ok) { ++rotValidOk; if (mi) { mi->flags |= kDisplayModeAcceleratorBackedFlag; mi->nominalWidth = d->horizontalScaled; mi->nominalHeight = d->verticalScaled; } }
			else ++rotValidNo;
			if (++rotLogs <= 40u)
				FBLOG("rotate: validate id 0x%x raster %ux%u desktop %ux%u rotation 0x%x pclk %llu hdr %u (%u bytes) -> %s base 0x%x",
				      (unsigned)d->__reservedA[0], (unsigned)d->horizontalActive, (unsigned)d->verticalActive, (unsigned)d->horizontalScaled,
				      (unsigned)d->verticalScaled, (unsigned)(d->scalerFlags & kIOScaleRotateFlags), (unsigned long long)d->pixelClock,
				      d->dynamicRange == kIODynamicRangeHDR10 ? 1u : 0u, (unsigned)descripSize, ok ? "OK" : "refused", (unsigned)base);
			rotPublishState("validate");
			return ok ? kIOReturnSuccess : kIOReturnUnsupportedMode;
		}
	}
	if (!hdrOn(rdna4hdr::kSwRange)) return super::validateDetailedTiming(description, descripSize);
	static uint32_t logged = 0;
	if (__atomic_add_fetch(&logged, 1u, __ATOMIC_ACQ_REL) <= 4u)
		FBLOG("hdr: macOS offered an OS-programmed timing (%u bytes); refused, the mode list stays the driver's", (unsigned)descripSize);
	return kIOReturnUnsupported;
}

IOReturn RDNA4FB::setDetailedTimings(OSArray *array) {
	if (rotGate && array) {   // Keep CoreDisplay's rotated modes (mapped to the driver's own); the rest stays refused
		RotMode tmp[kRotMax]; uint32_t kept = 0, other = 0;
		for (unsigned i = 0; i < array->getCount(); ++i) {
			OSData *data = OSDynamicCast(OSData, array->getObject(i));
			const IODetailedTimingInformationV2 *d = nullptr;
			if (data && data->getLength() == sizeof(IODetailedTimingInformationV2)) d = static_cast<const IODetailedTimingInformationV2 *>(data->getBytesNoCopy());
			else if (data && data->getLength() == sizeof(IOFBDisplayModeDescription)) d = &static_cast<const IOFBDisplayModeDescription *>(data->getBytesNoCopy())->timingInfo.detailedInfo.v2;
			uint32_t base = 0;
			if (d && (d->scalerFlags & kIOScaleRotateFlags) && kept < kRotMax && rotMatch(*d, &base))
				tmp[kept++] = RotMode{ d->__reservedA[0], base, d->scalerFlags & kIOScaleRotateFlags, d->horizontalScaled, d->verticalScaled };
			else ++other;
		}
		++rotSets;
		FBLOG("rotate: macOS sent %u detailed timing(s): %u rotated kept, %u other refused", array->getCount(), (unsigned)kept, (unsigned)other);
		if (kept) {
			memcpy(rotTab, tmp, kept * sizeof(RotMode)); rotCount = kept;
			rotPublishState("detailed timings set");
			return kIOReturnSuccess;
		}
		rotPublishState("detailed timings refused");
	}
	if (!hdrOn(rdna4hdr::kSwRange)) return super::setDetailedTimings(array);
	FBLOG("hdr: macOS sent %u detailed timing(s); refused", array ? (unsigned)array->getCount() : 0u);
	return kIOReturnUnsupported;
}

IOItemCount RDNA4FB::getDisplayModeCount() {
	__atomic_store_n(&listServed, 1u, __ATOMIC_RELEASE);   // From now on the list never changes
	const uint32_t extra = (rotGate && (__atomic_load_n(&fbTransform, __ATOMIC_ACQUIRE) & kIOScaleRotateFlags)) ? rotCount : 0u;
	if (mainList()) return (mainModeCount() + vrrCopyCount()) * (twinsOn() ? 2u : 1u) + extra;   // + the Variable copies; 0.0.60: + an HDR10 twin of each
	const uint32_t count = rdna4modes::list_x(modeLevel(), modeSizes()).count + vrrCopyCount();   // + the Variable copies
	return (twinsOn() ? count * 2u : count) + extra;   // An HDR10 twin of every mode
}

IOReturn RDNA4FB::getDisplayModes(IODisplayModeID *allDisplayModes) {
	if (!allDisplayModes)
		return kIOReturnBadArgument;
	__atomic_store_n(&listServed, 1u, __ATOMIC_RELEASE);
	if (mainList()) {   // The unqualified monitor's own rates x the drawing sizes (no HDR twins on this list)
		const uint32_t n = mainModeCount();
		for (uint32_t i = 0; i < n; ++i) allDisplayModes[i] = static_cast<IODisplayModeID>(mainIdAt(i));
		uint32_t k = n;
		if (vrrCopyCount()) for (uint32_t i = 0; i < n; ++i) {   // Then the Variable copies of the top-rate rows (each drawing size)
			const uint32_t id = mainIdAt(i);
			if (id && vrrMainRowOk(rdna4modes::rate_id(id), vrrRange)) allDisplayModes[k++] = static_cast<IODisplayModeID>(id | rdna4vrr::kVrrBit);
		}
		if (twinsOn()) {   // The HDR10 twins follow in the same order (count: getDisplayModeCount)
			const uint32_t plain = k;
			for (uint32_t i = 0; i < plain; ++i) allDisplayModes[k++] = static_cast<IODisplayModeID>(static_cast<uint32_t>(allDisplayModes[i]) | rdna4hdr::kHdrTwinBit);
		}
		if (rotGate && (__atomic_load_n(&fbTransform, __ATOMIC_ACQUIRE) & kIOScaleRotateFlags))
			for (uint32_t i = 0; i < rotCount; ++i) allDisplayModes[k + i] = static_cast<IODisplayModeID>(rotTab[i].coreId);
		return kIOReturnSuccess;
	}
	const rdna4modes::ListX l = rdna4modes::list_x(modeLevel(), modeSizes());
	const bool vrr = vrrCopyCount() != 0u;   // The Variable copies first (CoreDisplay restores a saved mode by its look)
	uint32_t k = 0;
	if (vrr) for (uint32_t i = 0; i < l.count; ++i) if (rdna4modes::rate_id(l.ids[i]) == rdna4modes::kId160) allDisplayModes[k++] = static_cast<IODisplayModeID>(l.ids[i] | rdna4vrr::kVrrBit);
	for (uint32_t i = 0; i < l.count; ++i) allDisplayModes[k++] = static_cast<IODisplayModeID>(l.ids[i]);
	if (twinsOn()) {   // The twins follow, in the same order
		if (vrr) for (uint32_t i = 0; i < l.count; ++i) if (rdna4modes::rate_id(l.ids[i]) == rdna4modes::kId160)
			allDisplayModes[k++] = static_cast<IODisplayModeID>(l.ids[i] | rdna4vrr::kVrrBit | rdna4hdr::kHdrTwinBit);
		for (uint32_t i = 0; i < l.count; ++i) allDisplayModes[k++] = static_cast<IODisplayModeID>(l.ids[i] | rdna4hdr::kHdrTwinBit);
	}
	if (rotGate && (__atomic_load_n(&fbTransform, __ATOMIC_ACQUIRE) & kIOScaleRotateFlags))   // CoreDisplay's rotated modes
		for (uint32_t i = 0; i < rotCount; ++i) allDisplayModes[k + i] = static_cast<IODisplayModeID>(rotTab[i].coreId);
	return kIOReturnSuccess;
}

IOReturn RDNA4FB::getInformationForDisplayMode(IODisplayModeID displayMode,
                                                  IODisplayModeInformation *info) {
	if (rotGate && info) {   // The base mode's answer with the rotated desktop size
		const int r = rotFind(static_cast<uint32_t>(displayMode));
		if (r >= 0) {
			const RotMode m = rotTab[r];
			const IOReturn rc = getInformationForDisplayMode(static_cast<IODisplayModeID>(m.baseId), info);
			if (rc != kIOReturnSuccess) return rc;
			info->nominalWidth = m.dw; info->nominalHeight = m.dh;
			// Never Default (nor AcceleratorBacked) on a rotated id. CoreDisplay's commit hands the rotation to the hardware (it only
			// centres the unturned portrait desktop) when any mode answers Default without AcceleratorBacked: 90 / 270 were black in 0.0.56.
			info->flags &= ~static_cast<IOOptionBits>(kDisplayModeAcceleratorBackedFlag | kDisplayModeDefaultFlag);
			return kIOReturnSuccess;
		}
	}
	if (rdna4vrr::is_vrr(static_cast<uint32_t>(displayMode))) {   // A Variable copy describes itself like its fixed mode (never the default)
		if (!info || !vrrKnown(static_cast<uint32_t>(displayMode))) return kIOReturnBadArgument;
		const IOReturn rc = getInformationForDisplayMode(static_cast<IODisplayModeID>(rdna4vrr::strip(static_cast<uint32_t>(displayMode))), info);
		if (rc == kIOReturnSuccess) info->flags &= ~static_cast<IOOptionBits>(kDisplayModeDefaultFlag);
		return rc;
	}
	// An HDR10 twin describes itself exactly like its SDR mode (never the default)
	const bool twin = rdna4hdr::is_twin(static_cast<uint32_t>(displayMode)) && twinsOn();
	if (twin) displayMode = static_cast<IODisplayModeID>(rdna4hdr::base_id(static_cast<uint32_t>(displayMode)));
	const unsigned two = modeLevel();   // The level (0 one mode, 1, 2)
	const bool mainL = mainList();
	if (!info || !(mainL ? mainKnown(static_cast<uint32_t>(displayMode)) : rdna4modes::known_x(two, modeSizes(), static_cast<uint32_t>(displayMode))))
		return kIOReturnBadArgument;

	bzero(info, sizeof(*info));
	// The mode's drawing size (size index 0 = the panel, exactly fbWidth x fbHeight as before)
	const uint32_t sizeIndex = rdna4modes::size_index(static_cast<uint32_t>(displayMode));
	info->nominalWidth  = sizeIndex ? drawSizeOf(sizeIndex).width : fbWidth;
	info->nominalHeight = sizeIndex ? drawSizeOf(sizeIndex).height : fbHeight;
	// The optional fixed label replaces only this reported number.
	// With two modes each mode reports its own fixed rate (src/modelist.hpp); one mode: the 0.0.9 rule.
	uint32_t reportedMilliHz = rdna4modes::milli_hz(two, rdna4modes::rate_id(static_cast<uint32_t>(displayMode)), dpLabelMilliHz,
	                                               __atomic_load_n(&dpPublishedMilliHz, __ATOMIC_ACQUIRE));
	if (mainL) { const n48mainrates::Row *row = mainRow(rdna4modes::rate_id(static_cast<uint32_t>(displayMode))); reportedMilliHz = row ? row->milliHz : 0u; }   // The row's own rate
	info->refreshRate   = static_cast<IOFixed1616>((uint64_t(reportedMilliHz) << 16) / 1000u);
	info->maxDepthIndex = allow30() ? 1 : 0;
	info->flags = kDisplayModeValidFlag | kDisplayModeSafeFlag |
	              (!twin && (mainL ? rdna4modes::rate_id(static_cast<uint32_t>(displayMode)) == 1u : rdna4modes::is_default(two, static_cast<uint32_t>(displayMode))) && !sizeIndex ?
	               kDisplayModeDefaultFlag : 0u);   // Never a drawing size; on the monitor's own list: the boot mode
	// (roadmap-4k160 B1) the physical image size in millimetres, from the EDID as cached NOW (this call comes long after
	// the EDID read). Unknown -> zero, as before. Not reported with the raw-EDID switch (0.0.6 behaviour in full).
	uint16_t mmW = 0, mmH = 0;
	if (!edidFull && rdna4_edid_image_mm(edidData, edidLen, &mmW, &mmH)) {
		info->imageWidth = mmW; info->imageHeight = mmH;
		if (!edidImageLogged) { edidImageLogged = true; FBLOG("mode: physical image size %u x %u mm (from the EDID)", (unsigned)mmW, (unsigned)mmH); }
	}
	return kIOReturnSuccess;
}

UInt64 RDNA4FB::getPixelFormatsForDisplayMode(IODisplayModeID, IOIndex) {
	// Obsolete: must return 0.
	return 0;
}

IOReturn RDNA4FB::getPixelInformation(IODisplayModeID displayMode, IOIndex depth,
                                         IOPixelAperture aperture,
                                         IOPixelInformation *pixelInfo) {
	if (rotGate) { const int r = rotFind(static_cast<uint32_t>(displayMode)); if (r >= 0) displayMode = static_cast<IODisplayModeID>(rotTab[r].baseId); }   // Raster-sized frames
	if (rdna4vrr::is_vrr(static_cast<uint32_t>(displayMode))) {   // The same pixels as its fixed mode
		if (!vrrKnown(static_cast<uint32_t>(displayMode))) return kIOReturnBadArgument;
		displayMode = static_cast<IODisplayModeID>(rdna4vrr::strip(static_cast<uint32_t>(displayMode)));
	}
	if (rdna4hdr::is_twin(static_cast<uint32_t>(displayMode)) && twinsOn())   // Same pixels as its SDR mode
		displayMode = static_cast<IODisplayModeID>(rdna4hdr::base_id(static_cast<uint32_t>(displayMode)));
	if (!(mainList() ? mainKnown(static_cast<uint32_t>(displayMode)) : rdna4modes::known_x(modeLevel(), modeSizes(), static_cast<uint32_t>(displayMode))) ||
	    !(depth == 0 || (depth == 1 && allow30())) || aperture != kIOFBSystemAperture || !pixelInfo)
		return kIOReturnBadArgument;
	// The extra drawing size has its own geometry (its aperture is drawAperture, full pitch)
	const uint32_t pixSize = rdna4modes::size_index(static_cast<uint32_t>(displayMode));
	const rdna4modes::Size drawSize = drawSizeOf(pixSize);

	bzero(pixelInfo, sizeof(*pixelInfo));
	pixelInfo->bytesPerRow      = pixSize ? drawSize.width * 4u : fbRowBytes;
	pixelInfo->bitsPerPixel     = 32;
	pixelInfo->pixelType        = kIORGBDirectPixels;
	pixelInfo->componentCount   = 3;
	pixelInfo->bitsPerComponent = 8;

	// Which memory byte (0=LSB..2) each colour component occupies, per the
	// active channel map. Index [channelMap] -> {byteForR, byteForG, byteForB}.
	static const uint8_t kMaps[6][3] = {
		{2, 1, 0},  // 0: standard ARGB (RGB in bytes 2,1,0)
		{1, 0, 2},  // 1: cancels observed (G,B,R) rotation
		{0, 1, 2},  // 2: BGR swap
		{2, 0, 1},  // 3
		{1, 2, 0},  // 4
		{0, 2, 1},  // 5
	};
	uint32_t idx = channelMap <= 5 ? channelMap : 0;
	uint8_t byteR = kMaps[idx][0], byteG = kMaps[idx][1], byteB = kMaps[idx][2];

	pixelInfo->componentMasks[0] = 0xFFu << (byteR * 8); // R
	pixelInfo->componentMasks[1] = 0xFFu << (byteG * 8); // G
	pixelInfo->componentMasks[2] = 0xFFu << (byteB * 8); // B

	// Build a matching IOPixelEncoding string (MSB byte first). Some
	// CoreGraphics paths key off this rather than the masks, so keep both
	// consistent. Byte 3 is unused (X).
	char letters[4] = { '-', '-', '-', '-' };  // index = byte number (0..3)
	letters[byteR] = 'R';
	letters[byteG] = 'G';
	letters[byteB] = 'B';
	char *p = pixelInfo->pixelFormat;
	for (int b = 3; b >= 0; b--)
		for (int i = 0; i < 8; i++)
			*p++ = letters[b];
	*p = '\0';

	pixelInfo->activeWidth  = pixSize ? drawSize.width : fbWidth;
	pixelInfo->activeHeight = pixSize ? drawSize.height : fbHeight;
	if (depth == 1) {   // ARGB2101010 (allow30() holds only with the standard channel map)
		pixelInfo->bitsPerComponent = 10;
		pixelInfo->componentMasks[0] = 0x3FF00000u; pixelInfo->componentMasks[1] = 0x000FFC00u; pixelInfo->componentMasks[2] = 0x000003FFu;
		strlcpy(pixelInfo->pixelFormat, kIO30BitDirectPixels, sizeof(pixelInfo->pixelFormat));
	}
	return kIOReturnSuccess;
}

// ---------------------------------------------------------------------------
// IOFramebuffer — current mode
// ---------------------------------------------------------------------------

IOReturn RDNA4FB::getCurrentDisplayMode(IODisplayModeID *displayMode, IOIndex *depth) {
	// The mode macOS selected last (always id 1 with one mode).
	if (displayMode) *displayMode = static_cast<IODisplayModeID>(((twoModes() || modeSizes() || mainList()) ? __atomic_load_n(&dpWantedMode, __ATOMIC_ACQUIRE) : rdna4modes::kId60) |
	                                                             (__atomic_load_n(&hdrWanted, __ATOMIC_ACQUIRE) ? rdna4hdr::kHdrTwinBit : 0u));
	if (depth)       *depth       = static_cast<IOIndex>(__atomic_load_n(&fbDepthIndex, __ATOMIC_ACQUIRE));
	if (rotGate && rotCurrent && displayMode) {   // The rotated mode while its base is the one running
		const int r = rotFind(rotCurrent);
		if (r >= 0 && rotTab[r].baseId == static_cast<uint32_t>(*displayMode)) *displayMode = static_cast<IODisplayModeID>(rotCurrent);
	}
	if (displayMode && __atomic_load_n(&vrrWanted, __ATOMIC_ACQUIRE) && !(static_cast<uint32_t>(*displayMode) & 0x80000000u))
		*displayMode = static_cast<IODisplayModeID>(static_cast<uint32_t>(*displayMode) | rdna4vrr::kVrrBit);
	return kIOReturnSuccess;
}

// A Variable copy selects its fixed mode (every record the bring-up kext reads stays the fixed id) and records that macOS
// wants variable refresh (Navi48DpVrr.h); the kext turns the range on while the link is live at the mode's rate.
IOReturn RDNA4FB::setDisplayMode(IODisplayModeID displayMode, IOIndex depth) {
	const uint32_t id = static_cast<uint32_t>(displayMode);
	const bool vrr = rdna4vrr::is_vrr(id);
	if (vrr && !vrrKnown(id)) { FBLOG("vrr: macOS selected unknown Variable mode 0x%x: refused", (unsigned)id); return kIOReturnBadArgument; }
	const IOReturn rc = setDisplayModeHdr(static_cast<IODisplayModeID>(rdna4vrr::strip(id)), depth);
	if (rc == kIOReturnSuccess) vrrRecord(vrr, id);
	return rc;
}

// An HDR10 twin selects its SDR mode (the record the bring-up kext reads stays an SDR id) and records that macOS wants
// HDR. Nothing on the link changes in stage 1.
IOReturn RDNA4FB::setDisplayModeHdr(IODisplayModeID displayMode, IOIndex depth) {
	if (rotGate) {   // A rotated mode selects its base mode; the rotated id is what macOS reads back
		const int r = rotFind(static_cast<uint32_t>(displayMode));
		if (r >= 0) {
			const RotMode m = rotTab[r];
			const IOReturn rc = setDisplayMode(static_cast<IODisplayModeID>(m.baseId), depth);
			if (rc == kIOReturnSuccess) rotCurrent = m.coreId;
			FBLOG("rotate: macOS selected rotated mode 0x%x (base 0x%x, rotation 0x%x, desktop %ux%u) depth %d -> 0x%x", (unsigned)m.coreId,
			      (unsigned)m.baseId, (unsigned)m.flags, (unsigned)m.dw, (unsigned)m.dh, (int)depth, (unsigned)rc);
			rotPublishState("rotated mode selected");
			return rc;
		}
		if (static_cast<uint32_t>(displayMode) & 0x80000000u) { FBLOG("rotate: macOS selected unknown mode 0x%x: refused", (unsigned)displayMode); return kIOReturnBadArgument; }
		if (rotCurrent) { rotCurrent = 0; rotPublishState("driver mode selected"); }
	}
	const uint32_t id = static_cast<uint32_t>(displayMode);
	const bool twin = rdna4hdr::is_twin(id);
	if (twin && !twinsOn()) return kIOReturnUnsupported;
	if (!(depth == 0 || (depth == 1 && allow30()))) return kIOReturnUnsupported;
	// A change of the depth alone (same mode, same HDR choice) touches nothing the bring-up kext reads: recorded here even while a rate
	// transition is in flight (the base would answer busy then)
	const bool depthOnly = (twoModes() || modeSizes() || mainList()) && rdna4hdr::base_id(id) == __atomic_load_n(&dpWantedMode, __ATOMIC_ACQUIRE) &&
	                       (twin ? 1u : 0u) == __atomic_load_n(&hdrWanted, __ATOMIC_ACQUIRE) && (depth == 1 ? 1u : 0u) != __atomic_load_n(&fbDepthIndex, __ATOMIC_ACQUIRE);
	const IOReturn result = depthOnly ? kIOReturnSuccess : setDisplayModeBase(static_cast<IODisplayModeID>(rdna4hdr::base_id(id)), 0);   // The depth is recorded here
	if (result == kIOReturnSuccess) {
		const uint32_t d = depth == 1 ? 1u : 0u, dwas = __atomic_exchange_n(&fbDepthIndex, d, __ATOMIC_ACQ_REL);
		if (dwas != d) {
			FBLOG("mode: macOS selected depth %u (%s) with mode 0x%x", (unsigned)d, d ? "30-bit ARGB2101010" : "24-bit ARGB8888", (unsigned)id);
			setProperty("RDNA4,Depth", d ? "30-bit ARGB2101010" : "24-bit ARGB8888");
		}
		const uint32_t was = __atomic_exchange_n(&hdrWanted, twin ? 1u : 0u, __ATOMIC_ACQ_REL);
		if (was != (twin ? 1u : 0u)) {
			if (dpProtocolLock) IOLockLock(dpProtocolLock);
			hdrChangedAtNs = dpProviderNow();
			__atomic_add_fetch(&hdrChanges, 1u, __ATOMIC_ACQ_REL);
			if (dpProtocolLock) IOLockUnlock(dpProtocolLock);
			const bool signal = (hdrSwitch & rdna4hdr::kSwSignal) && hdrSdpOk;
			FBLOG("hdr: macOS %s HDR (mode 0x%x); %s", twin ? "turned ON" : "turned off", (unsigned)id,
			      signal ? "the bring-up kext sends / stops the HDR packet at its next look" : "recorded only (no HDR signal: switch bit 32 off or no packet)");
			setProperty("RDNA4,HDRWanted", twin ? "on" : "off");
			notifyDpWantWake();
		} else if (dwas != d) {
			notifyDpWantWake();
		}
	}
	return result;
}

IOReturn RDNA4FB::setDisplayModeBase(IODisplayModeID displayMode, IOIndex depth) {
	// (roadmap-4k160 A1b) with two modes the selection is RECORDED; the link is not touched here. The bring-up kext
	// reads the record (N48_DP_WANT_FUNCTION, dp_provider.inc) and runs the return / round engine when the link differs.
	if (twoModes() || modeSizes() || mainList()) {   // A single rate with drawing sizes, or the monitor's own rates: recorded the same way
		const uint32_t current = __atomic_load_n(&dpWantedMode, __ATOMIC_ACQUIRE);
		const uint32_t verdict = mainList() ? ((depth != 0 || !mainKnown(static_cast<uint32_t>(displayMode))) ? 2u : static_cast<uint32_t>(displayMode) == current ? 0u : 1u)
		                                    : rdna4modes::set_verdict_x(modeLevel(), modeSizes(), current, static_cast<uint32_t>(displayMode), depth);
		if (verdict == 2u)
			return kIOReturnUnsupported;
		if (!rdna4modes::set_admitted(dpWriters.held(), dpWriters.closing(), dpMode.phase() == n48dpmode2::Live160)) {
			FBLOG("mode: macOS asked for mode %u while a transition is in flight: busy", (unsigned)displayMode);
			return kIOReturnBusy;
		}
		const uint32_t sets = __atomic_add_fetch(&dpModeSets, 1u, __ATOMIC_ACQ_REL);
		if (verdict == 1u) {
			uint32_t changes = 0;
			{
				if (dpProtocolLock) IOLockLock(dpProtocolLock);
				dpWantedAtNs = dpProviderNow();
				__atomic_store_n(&dpWantedMode, static_cast<uint32_t>(displayMode), __ATOMIC_RELEASE);
				changes = __atomic_add_fetch(&dpModeChanges, 1u, __ATOMIC_ACQ_REL);
				if (dpProtocolLock) IOLockUnlock(dpProtocolLock);
			}
			FBLOG("mode: macOS selected mode %u (was %u); recorded, the link reports %u mHz (set call %u, change %u)",
			      (unsigned)displayMode, (unsigned)current, (unsigned)__atomic_load_n(&dpPublishedMilliHz, __ATOMIC_ACQUIRE), (unsigned)sets, (unsigned)changes);
			setProperty("RDNA4,WantedMode", static_cast<unsigned long long>(displayMode), 32);
			{
				// Which size macOS draws now (bookkeeping; nothing scales it yet)
				const rdna4modes::Size ds = drawSizeOf(rdna4modes::size_index(static_cast<uint32_t>(displayMode)));
				char text[24]; snprintf(text, sizeof(text), "%ux%u", (unsigned)ds.width, (unsigned)ds.height);
				setProperty("RDNA4,DrawSize", text);
				if (rdna4modes::size_index(static_cast<uint32_t>(displayMode)) != rdna4modes::size_index(current))
					FBLOG("mode: drawing size is now %s (the panel stays %u x %u)", text, (unsigned)fbWidth, (unsigned)fbHeight);
			}
			setProperty("RDNA4,ModeChanges", static_cast<unsigned long long>(changes), 32);
			notifyDpWantWake();
		} else if (sets <= 8u) {
			FBLOG("mode: macOS set the current mode %u again (set call %u)", (unsigned)displayMode, (unsigned)sets);
		}
		return kIOReturnSuccess;
	}
	n48fbw::Admission admission(dpWriters);
	if (!admission) return kIOReturnBusy;
	// Only one mode/depth exists; accept it, reject anything else.
	if (displayMode != kRDNA4DisplayModeID || depth != 0)
		return kIOReturnUnsupported;
	return kIOReturnSuccess;
}

// ---------------------------------------------------------------------------
// IOFramebuffer — attributes / connection
// ---------------------------------------------------------------------------

IOReturn RDNA4FB::getAttribute(IOSelect attribute, uintptr_t *value) {
	switch (attribute) {
		case kIOHardwareCursorAttribute:
			// Report the DCN cursor plane when armed; otherwise force the
			// software cursor.
			cursorAutoOffer();   // 0.0.52b
			if (value) *value = (hwCursorReady && hwCursorOffered) ? 1 : 0;   // Armed but not offered with one display
			return kIOReturnSuccess;
		default: {
			const IOReturn r = super::getAttribute(attribute, value);
			if (r != kIOReturnSuccess) hdrNote('g', attribute, 0);
			return r;
		}
	}
}

IOReturn RDNA4FB::setAttribute(IOSelect attribute, uintptr_t value) {
	// (S3 resume) in a boot armed for the kernel driver's S3 resume, the SYSTEM sleep request (0) and the wake that follows it touch
	// no hardware here: the kernel driver saves the card before the sleep and re-creates the display after it (this path's AUX and stream
	// writes would run on a card that is not set up yet, next to that driver's own link training). IOFramebuffer still gets its events:
	// without kIOFBNotifyDidPowerOn its paging state stays false after a system sleep and every WindowServer call into this frame buffer
	// waits forever (IOFramebuffer::_extEntry). No writer admission either: nothing is written. Display sleep (doze, 1 <-> 2) is unchanged.
	// IOFramebuffer sends the request as kIOPowerStateAttribute ('pwrs'; its own setAttribute turns that into kIOPowerAttribute and
	// calls back). 0.0.39 looked only at kIOPowerAttribute, AFTER the first call had already met the writer admission below - which is
	// refused while the kernel driver owns the display (live 160 Hz pair): the request ended there as Busy, no event was reported, and
	// WindowServer waited in IOFramebuffer::_extEntry again (28 Nov 03:54, watchdog after 120 s). Both forms are answered here now.
	if ((attribute == kIOPowerAttribute || attribute == kIOPowerStateAttribute) && s3ResumeBoot && (value == 0 || s3WasAsleep)) {
		if (value == 0) {
			if (!s3WasAsleep) handleEvent(kIOFBNotifyWillPowerOff);
			s3WasAsleep = true;
			FBLOG("power: S3 RESUME boot: system sleep request: no hardware action here");
		} else if (value >= 2) {
			s3WasAsleep = false;
			displayPowerOn = true; displayPowerStreamReg = 0;
			handleEvent(kIOFBNotifyDidPowerOn);
			FBLOG("power: S3 RESUME boot: power-on after the system sleep: no hardware action here (the kernel driver lit the display); frame buffer marked powered");
		}
		return kIOReturnSuccess;
	}
	if ((attribute == kIOPowerAttribute || attribute == kIOPowerStateAttribute) &&
	    rdna4dpms::held_power_allowed(dpWriters.held(), dpWriters.closing(), dpMode.phase() == n48dpmode2::Live160)) {
		if (attribute == kIOPowerStateAttribute) return super::setAttribute(attribute, value);
		bool handled = false;
		const IOReturn hr = setDisplayPowerHeld(value >= 2, true, &handled);
		if (handled) return hr;
	}
	n48fbw::Admission admission(dpWriters);
	if (!admission) return kIOReturnBusy;
	switch (attribute) {
		case kIOPowerAttribute:
			// IOFramebuffer asks the subclass to carry out its power state
			// change here: 0 = off, 1 = doze, 2 = on. Doze and off both mean
			// "stop showing pixels"; the framebuffer contents survive either
			// way since we never power gate anything.
			if (value >= 2) {
				setDisplayPower(true);
				handleEvent(kIOFBNotifyDidPowerOn);
			} else {
				handleEvent(kIOFBNotifyWillPowerOff);
				setDisplayPower(false);
			}
			return kIOReturnSuccess;
		default: {
			const IOReturn r = super::setAttribute(attribute, value);
			if (r != kIOReturnSuccess || attribute == kIOFBHDRMetaDataAttribute) hdrNote('s', attribute, value);
			return r;
		}
	}
}

IOItemCount RDNA4FB::getConnectionCount() {
	return 1;
}

IOReturn RDNA4FB::getAttributeForConnection(IOIndex connectIndex, IOSelect attribute,
                                               uintptr_t *value) {
	switch (attribute) {
		case kConnectionEnable:
			if (value) *value = 1;
			return kIOReturnSuccess;
		case kConnectionCheckEnable:
			if (value) *value = 1;
			return kIOReturnSuccess;
		case kConnectionFlags:
			if (value) *value = 0;
			return kIOReturnSuccess;
		case kConnectionSupportsHLDDCSense:
			// Success (no value) tells IODisplay it may call hasDDCConnect()
			// and getDDCBlock() for the real EDID.
			return edidLen ? kIOReturnSuccess : kIOReturnUnsupported;
		// (HDR stage 1, switch bit kSwConnect) the colour depths and modes of the connection. The framebuffer is still 8 bpc.
		case kConnectionColorDepthsSupported:
		case kConnectionControllerDepthsSupported:
			if (!hdrOn(rdna4hdr::kSwConnect)) break;
			if (value) *value = kIODisplayRGBColorComponentBits8 | kIODisplayRGBColorComponentBits10;
			return kIOReturnSuccess;
		case kConnectionControllerColorDepth:
			if (!hdrOn(rdna4hdr::kSwConnect)) break;
			if (value) *value = __atomic_load_n(&fbDepthIndex, __ATOMIC_ACQUIRE) ? kIODisplayRGBColorComponentBits10 : kIODisplayRGBColorComponentBits8;
			return kIOReturnSuccess;
		case kConnectionColorModesSupported:
		case kConnectionColorMode:
			if (!hdrOn(rdna4hdr::kSwConnect)) break;
			if (value) *value = 0x00000001;   // kIODisplayColorModeRGB
			return kIOReturnSuccess;
		default:
			break;
	}
	{
		const IOReturn r = super::getAttributeForConnection(connectIndex, attribute, value);
		if (r != kIOReturnSuccess) hdrNote('c', attribute, 0);
		return r;
	}
}

IOReturn RDNA4FB::setAttributeForConnection(IOIndex connectIndex, IOSelect attribute,
                                               uintptr_t value) {
	if (attribute == kConnectionPower && s3ResumeBoot && s3WasAsleep) return kIOReturnSuccess;
	if (attribute == kConnectionPower &&
	    rdna4dpms::held_power_allowed(dpWriters.held(), dpWriters.closing(), dpMode.phase() == n48dpmode2::Live160)) {
		bool handled = false;
		const IOReturn hr = setDisplayPowerHeld(value != 0, false, &handled);
		if (handled) return hr;
	}
	n48fbw::Admission admission(dpWriters);
	if (!admission) return kIOReturnBusy;
	switch (attribute) {
		case kConnectionPower:
			// Display-off path used by IODisplay (Energy Saver display
			// sleep): 0 = off, nonzero = on.
			setDisplayPower(value != 0);
			return kIOReturnSuccess;
		default: {
			const IOReturn r = super::setAttributeForConnection(connectIndex, attribute, value);
			if (r != kIOReturnSuccess || attribute == kIOFBHDRMetaDataAttribute) hdrNote('t', attribute, value);
			return r;
		}
	}
}

// ---------------------------------------------------------------------------
// IOFramebuffer — DDC/EDID
// ---------------------------------------------------------------------------

bool RDNA4FB::hasDDCConnect(IOIndex connectIndex) {
	return connectIndex == 0 && edidLen != 0;
}

IOReturn RDNA4FB::getDDCBlock(IOIndex connectIndex, UInt32 blockNumber,
                                 IOSelect blockType, IOOptionBits options,
                                 UInt8 *data, IOByteCount *length) {
	if (connectIndex != 0 || blockType != kIODDCBlockTypeEDID || !data || !length)
		return kIOReturnUnsupported;

	// One-based block number: divide the validated cache before multiplying.
	size_t offset=0, n=0;
	// macOS sees the base block alone (no extension blocks exist for it). Built here, from the cache as it is NOW.
	// (HDR stage 1, switch bit kSwEdid) a monitor with the ST 2084 HDR block gets base + one CTA block that holds only the
	// colorimetry and HDR static metadata blocks (hdrcaps.hpp edid_view). Not before the EDID cache is complete.
	if (!edidFull && edidLen >= 128 && (hdrSwitch & rdna4hdr::kSwEdid) && hdrDecide(false) == 3u) {
		static uint32_t logged = 0;
		if (!__atomic_exchange_n(&logged, 1u, __ATOMIC_ACQ_REL))
			FBLOG("edid: macOS gets the base block + the HDR block view (256 bytes; cached %u bytes)", (unsigned)edidLen);
		if (!EdidAux::cachedBlockRange(blockNumber, sizeof(hdrEdid), *length, offset, n))
			return kIOReturnNotFound;
		memcpy(data, hdrEdid + offset, n);
		*length = n;
		return kIOReturnSuccess;
	}
	uint8_t monitor[128];
	if (!edidFull && edidLen >= 128 && rdna4_edid_base_only(edidData, edidLen, monitor)) {
		if (!edidMonitorLogged) {
			edidMonitorLogged = true;
			FBLOG("edid: macOS gets the base block only (cached %u bytes, %u extension block(s) withheld; physical size %u x %u cm)",
			      (unsigned)edidLen, (unsigned)edidData[126], (unsigned)edidData[21], (unsigned)edidData[22]);
		}
		if (!EdidAux::cachedBlockRange(blockNumber, sizeof(monitor), *length, offset, n))
			return kIOReturnNotFound;
		memcpy(data, monitor + offset, n);
		*length = n;
		return kIOReturnSuccess;
	}
	if (!EdidAux::cachedBlockRange(blockNumber, edidLen, *length, offset, n))
		return kIOReturnNotFound;
	memcpy(data, edidData + offset, n);
	*length = n;
	return kIOReturnSuccess;
}
