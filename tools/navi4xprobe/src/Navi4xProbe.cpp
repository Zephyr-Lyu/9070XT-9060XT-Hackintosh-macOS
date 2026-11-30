//
//  Navi4xProbe.cpp
//
//  A READ-ONLY identification kext for AMD RDNA4 cards (Navi 48 / Navi 44, PCI 1002:75xx).
//  It tells a porting effort what a card is, without driving it:
//    - PCI identity (device, revision, subsystem), BAR sizes, PCIe link capability / status
//    - VRAM size (NBIF RCC_CONFIG_MEMSIZE)
//    - the IP discovery binary the PSP leaves 64 KiB below the top of VRAM: every IP block with its
//      version and register bases, plus the GC / harvest tables (parsed in user space by
//      tools/n4x_report.py from the raw copy published here)
//    - PSP bootloader / sOS sign of life (two status registers)
//
//  What it does NOT do: no firmware load, no PSP / SMU message, no clock, power, display or engine
//  register write, no interrupt, no user client. The ONLY register writes are the indirect VRAM
//  window (MM_INDEX / MM_INDEX_HI) used to read the discovery copy; both are restored afterwards.
//  That read is skipped when another RDNA4 bring-up driver is attached (it could be using the same
//  window), when VRAM size looks wrong, or with boot-arg n4xprobe-vram=0.
//
//  Active only with boot-arg n4xprobe=1. Results: kernel log lines "Navi4xProbe:" and registry
//  properties on the Navi4xProbe node (ioreg -r -c Navi4xProbe -l).
//
//  SPDX-License-Identifier: see LICENSE (to be chosen with the project owner before publication)
//

#include <IOKit/IOService.h>
#include <IOKit/IOLib.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <libkern/c++/OSArray.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSString.h>
#include <pexpert/pexpert.h>
#include "ipdiscovery.hpp"

#define N4LOG(fmt, ...) IOLog("Navi4xProbe: " fmt "\n", ##__VA_ARGS__)

namespace {
constexpr uint32_t kMMIndex = 0x00 / 4, kMMData = 0x04 / 4, kMMIndexHi = 0x18 / 4;   // BIF indirect window (all AMD dGPUs)
constexpr uint32_t kMemsizeFallbackByte = 0x378c;    // RCC_CONFIG_MEMSIZE (NBIF 6.3.1) when discovery is not yet known
constexpr uint8_t  kMemsizeSeg = 2;  constexpr uint32_t kMemsizeDword = 0x00c3;
constexpr uint32_t kPspC2PMsg35 = 0x0063, kPspC2PMsg81 = 0x0091;   // MP0 seg 0: bootloader ready (bit 31) / sOS alive
constexpr uint32_t kDiscOffsetFromTop = 64u << 10;   // Linux DISCOVERY_TMR_OFFSET
constexpr uint32_t kDiscRead = 16u << 10;            // read a little more than Linux's 10 KiB TMR size

struct Known { uint16_t dev; const char *name; };
// Device IDs as listed by Linux amdgpu / pci.ids; anything else 0x75xx is reported as "unknown RDNA4".
const Known kKnown[] = {
	{ 0x7550, "Navi 48 (RX 9070 XT / RX 9070 / RX 9070 GRE)" },
	{ 0x7551, "Navi 48 (Radeon AI PRO R9700)" },
	{ 0x7590, "Navi 44 (RX 9060 XT)" },
};

struct HwName { uint16_t id; const char *name; };
const HwName kHw[] = {
	{ 1, "MP1/SMU" }, { 11, "GC" }, { 12, "VCN" }, { 34, "MMHUB" }, { 40, "OSSSYS/IH" }, { 41, "HDP" },
	{ 42, "SDMA0" }, { 43, "SDMA1" }, { 108, "NBIF" }, { 150, "UMC" }, { 255, "MP0/PSP" }, { 271, "DMU/DCN" },
};
const char *hwName(uint16_t id) { for (auto &h : kHw) if (h.id == id) return h.name; return nullptr; }

const char *speedName(unsigned s) {
	static const char *n[] = { "?", "2.5 GT/s", "5 GT/s", "8 GT/s", "16 GT/s", "32 GT/s", "64 GT/s" };
	return s < 7 ? n[s] : "?";
}
}

class Navi4xProbe : public IOService {
	OSDeclareDefaultStructors(Navi4xProbe)
public:
	IOService *probe(IOService *provider, SInt32 *score) override;
	bool start(IOService *provider) override;
private:
	void reportPci(IOPCIDevice *pci);
	void reportDiscovery(IOPCIDevice *pci);
	IpDiscovery disc;
};

OSDefineMetaClassAndStructors(Navi4xProbe, IOService)

IOService *Navi4xProbe::probe(IOService *provider, SInt32 *score) {
	uint32_t on = 0;
	if (!PE_parse_boot_argn("n4xprobe", &on, sizeof(on)) || on == 0) return nullptr;
	if (!IOService::probe(provider, score)) return nullptr;
	auto *pci = OSDynamicCast(IOPCIDevice, provider);
	if (!pci) return nullptr;
	const uint32_t vd = pci->configRead32(kIOPCIConfigVendorID);
	if ((vd & 0xffff) != 0x1002 || ((vd >> 16) & 0xff00) != 0x7500) return nullptr;
	return this;
}

void Navi4xProbe::reportPci(IOPCIDevice *pci) {
	const uint32_t vd = pci->configRead32(kIOPCIConfigVendorID);
	const uint32_t rc = pci->configRead32(kIOPCIConfigRevisionID);
	const uint32_t ss = pci->configRead32(kIOPCIConfigSubSystemVendorID);
	const uint16_t dev = (uint16_t)(vd >> 16);
	const char *name = "unknown RDNA4 (1002:75xx) - please report";
	for (auto &k : kKnown) if (k.dev == dev) name = k.name;
	char s[160];
	snprintf(s, sizeof(s), "%04x:%04x rev %02x subsystem %04x:%04x class %06x", vd & 0xffff, dev, rc & 0xff, ss & 0xffff, ss >> 16, rc >> 8);
	N4LOG("pci: %s = %s", s, name);
	setProperty("N4X,PCI", s);
	setProperty("N4X,Card", name);
	setProperty("N4X,DeviceID", (uint64_t)dev, 16);
	setProperty("N4X,Revision", (uint64_t)(rc & 0xff), 8);
	setProperty("N4X,SubsystemVendor", (uint64_t)(ss & 0xffff), 16);
	setProperty("N4X,Subsystem", (uint64_t)(ss >> 16), 16);

	static const UInt8 bars[] = { kIOPCIConfigBaseAddress0, kIOPCIConfigBaseAddress2, kIOPCIConfigBaseAddress5 };
	static const char *barKey[] = { "N4X,BAR0Bytes", "N4X,BAR2Bytes", "N4X,BAR5Bytes" };
	for (int i = 0; i < 3; i++) {
		IODeviceMemory *m = pci->getDeviceMemoryWithRegister(bars[i]);
		const uint64_t len = m ? m->getLength() : 0;
		setProperty(barKey[i], len, 64);
		N4LOG("pci: %s = %llu MiB", barKey[i] + 4, (unsigned long long)(len >> 20));
	}

	UInt8 cap = 0;
	if (pci->findPCICapability(kIOPCICapabilityIDPCIExpress, &cap) && cap) {
		const uint32_t lcap = pci->configRead32((UInt8)(cap + 0x0c));
		const uint16_t lsta = pci->configRead16((UInt8)(cap + 0x12));
		snprintf(s, sizeof(s), "capable %s x%u, running %s x%u", speedName(lcap & 0xf), (lcap >> 4) & 0x3f, speedName(lsta & 0xf), (lsta >> 4) & 0x3f);
		N4LOG("pcie (card endpoint, behind the card's own switch): %s", s);
		setProperty("N4X,PCIeLink", s);
	}
}

void Navi4xProbe::reportDiscovery(IOPCIDevice *pci) {
	IODeviceMemory *bar = pci->getDeviceMemoryWithRegister(kIOPCIConfigBaseAddress5);
	if (!bar) { N4LOG("mmio: BAR5 not assigned - nothing more to read"); setProperty("N4X,Stopped", "BAR5 not assigned"); return; }
	IOMemoryMap *map = bar->map();
	if (!map) { N4LOG("mmio: BAR5 map failed"); setProperty("N4X,Stopped", "BAR5 map failed"); return; }
	volatile uint32_t *mmio = reinterpret_cast<volatile uint32_t *>(map->getVirtualAddress());
	const size_t len = map->getLength();
	auto rd = [&](uint32_t byteOff) -> uint32_t { return (mmio && byteOff + 4 <= len) ? mmio[byteOff / 4] : 0xffffffffu; };

	const uint32_t memMB = rd(kMemsizeFallbackByte);
	N4LOG("mmio: BAR5 %zu KiB, RCC_CONFIG_MEMSIZE = %u MiB", len / 1024, memMB);
	setProperty("N4X,VRAM_MB_Register", (uint64_t)memMB, 32);
	const bool memOk = memMB >= 2048 && memMB <= 65536;   // not a multiple of 1024: the RX 9070 XT reads 16304

	uint32_t vramOk = 1;
	PE_parse_boot_argn("n4xprobe-vram", &vramOk, sizeof(vramOk));
	OSDictionary *other = IOService::serviceMatching("Navi48Bringup");
	IOService *busy = other ? IOService::copyMatchingService(other) : nullptr;
	if (other) other->release();
	const char *skip = !memOk ? "VRAM size register looks wrong" : !vramOk ? "boot-arg n4xprobe-vram=0"
	                 : busy ? "another RDNA4 bring-up driver (Navi48Bringup) is attached" : nullptr;
	if (busy) busy->release();
	if (skip) {
		N4LOG("discovery: NOT read (%s)", skip);
		setProperty("N4X,Discovery", skip);
		map->release();
		return;
	}

	uint8_t *buf = static_cast<uint8_t *>(IOMalloc(kDiscRead));
	if (!buf) { map->release(); return; }
	const uint64_t pos = (static_cast<uint64_t>(memMB) << 20) - kDiscOffsetFromTop;
	const uint32_t saveIdx = mmio[kMMIndex], saveHi = mmio[kMMIndexHi];
	uint32_t *dw = reinterpret_cast<uint32_t *>(buf);
	for (uint32_t i = 0; i < kDiscRead / 4; i++) {
		const uint64_t a = pos + 4ull * i;
		mmio[kMMIndexHi] = static_cast<uint32_t>(a >> 31);
		mmio[kMMIndex]   = (static_cast<uint32_t>(a) & 0x7ffffffcu) | 0x80000000u;
		dw[i] = mmio[kMMData];
	}
	mmio[kMMIndexHi] = saveHi;
	mmio[kMMIndex] = saveIdx;

	const bool ok = disc.init(buf, kDiscRead);
	N4LOG("discovery: vram+0x%llx first dwords %08x %08x -> %s", (unsigned long long)pos, dw[0], dw[1], ok ? "VALID" : "did not validate");
	if (dw[0] == 0x28211407u) {
		uint16_t binSize = (uint16_t)(buf[10] | (buf[11] << 8));
		if (binSize == 0 || binSize > kDiscRead) binSize = kDiscRead;
		if (OSData *d = OSData::withBytes(buf, binSize)) { setProperty("N4X,DiscoveryBinary", d); d->release(); }
	}
	if (ok) {
		setProperty("N4X,Discovery", "valid");
		setProperty("N4X,IPCount", (uint64_t)disc.ipCount(), 16);
		OSArray *list = OSArray::withCapacity(disc.ipCount());
		for (uint16_t i = 0; i < disc.ipCount(); i++) {
			IpDiscovery::IpEntry ip;
			if (!disc.ipAt(i, ip)) break;
			char line[96];
			const char *n = hwName(ip.hwId);
			snprintf(line, sizeof(line), "hw %u%s%s%s inst %u v%u.%u.%u bases %u", ip.hwId, n ? " (" : "", n ? n : "", n ? ")" : "",
			         ip.instance, ip.major, ip.minor, ip.revision, ip.numBases);
			if (n && ip.instance == 0) {
				N4LOG("ip: %-10s v%u.%u.%u", n, ip.major, ip.minor, ip.revision);
				char key[32], ver[16];
				snprintf(key, sizeof(key), "N4X,IP,%s", n);
				snprintf(ver, sizeof(ver), "%u.%u.%u", ip.major, ip.minor, ip.revision);
				setProperty(key, ver);
			}
			if (list) if (OSString *str = OSString::withCString(line)) { list->setObject(str); str->release(); }
		}
		if (list) { setProperty("N4X,IPs", list); list->release(); }
		uint32_t off;
		if (disc.regByteOffset(IpDiscovery::HwNbif, 0, kMemsizeSeg, kMemsizeDword, off) && off != kMemsizeFallbackByte)
			N4LOG("note: RCC_CONFIG_MEMSIZE is at 0x%x on this card, not 0x%x (value there: %u MiB)", off, kMemsizeFallbackByte, rd(off));
		uint32_t a35, a81;
		if (disc.regByteOffset(IpDiscovery::HwMp0, 0, 0, kPspC2PMsg35, a35) && disc.regByteOffset(IpDiscovery::HwMp0, 0, 0, kPspC2PMsg81, a81)) {
			const uint32_t v35 = rd(a35), v81 = rd(a81);
			char s[96];
			snprintf(s, sizeof(s), "C2PMSG_35=0x%08x (bootloader %s) C2PMSG_81=0x%08x (sOS %s)", v35, (v35 & 0x80000000u) ? "ready" : "not ready",
			         v81, (v81 && v81 != 0xffffffffu) ? "alive" : "down");
			N4LOG("psp: %s", s);
			setProperty("N4X,PSP", s);
		}
	} else setProperty("N4X,Discovery", "did not validate");
	IOFree(buf, kDiscRead);
	map->release();
}

bool Navi4xProbe::start(IOService *provider) {
	if (!IOService::start(provider)) return false;
	auto *pci = OSDynamicCast(IOPCIDevice, provider);
	if (!pci) return false;
	N4LOG("0.1.0 read-only identification (boot-arg n4xprobe=1)");
	reportPci(pci);
	pci->setMemoryEnable(true);   // normally already on (firmware console); needed to read BAR5
	reportDiscovery(pci);
	setProperty("N4X,Done", true);
	N4LOG("done - collect with: ./n4x_collect.sh (no sudo needed)");
	registerService();
	return true;
}
