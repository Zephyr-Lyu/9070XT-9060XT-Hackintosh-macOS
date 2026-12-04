// s3_witness.inc - S3 step 1 (0.1.12), the EVIDENCE of a real system sleep; 0.1.15 adds the card's own state. Included by Navi48Bringup.cpp.
//
// Why a separate object: while RDNA4FB / Navi48Accel veto system sleep the machine never reaches S3, so the full driver can never
// see the S3 messages; and without the vetoes the full driver would wake up on a card it cannot set up again. So the evidence is
// taken in the identify-only boot of step 0 (NVRAM navi48-s3probe, one boot, disarmed before anything runs): Navi48Bringup does not
// attach, RDNA4FB 0.0.37 holds no veto, and with the value 2 this small object is attached to the card's PCI device instead.
//
// It records, in arrival order and with two clocks (uptime, which stops during sleep, and calendar time, which does not):
//   - every message of a priority sleep / wake client (CanSystemSleep, SystemWillSleep, SystemWillNotSleep, SystemWillPowerOn,
//     SystemHasPoweredOn, PagingOff, ...) and every SystemCapabilityChange with its flags and both capability sets;
//   - every setPowerState of a power-tree node directly under IOPMrootDomain (the same position as N48ShutdownTail).
// It reads two PCI CONFIGURATION words of the card with each message (vendor / device and the power management control / status
// register); it maps no BAR, reads no MMIO register and writes NOTHING to the card. It never delays or vetoes a power change.
// The list is published as "Navi48,S3Evidence" on this object; the events that say how far a sleep or a wake got are also written
// to NVRAM navi48-s3log with a forced sync (n48s3ev::persist_worthy), so a wake that ends in a reset leaves them behind.
#include "amd/n48_s3ev_pure.h"
#include "amd/n48_s3_arm_pure.h"      // 0.1.119
static_assert(n48s3ev::kMsgWillPowerOff == kIOMessageSystemWillPowerOff && n48s3ev::kMsgPagingOff == kIOMessageSystemPagingOff &&
              n48s3ev::kMsgCanSleep == kIOMessageCanSystemSleep && n48s3ev::kMsgWillSleep == kIOMessageSystemWillSleep &&
              n48s3ev::kMsgWillNotSleep == kIOMessageSystemWillNotSleep && n48s3ev::kMsgHasPoweredOn == kIOMessageSystemHasPoweredOn &&
              n48s3ev::kMsgWillRestart == kIOMessageSystemWillRestart && n48s3ev::kMsgWillPowerOn == kIOMessageSystemWillPowerOn &&
              n48s3ev::kMsgCapabilityChange == kIOMessageSystemCapabilityChange, "n48_s3ev_pure.h message numbers differ from IOMessage.h");

class N48S3Witness : public IOService {
	OSDeclareDefaultStructors(N48S3Witness)
public:
	IOPCIDevice *card = nullptr;
	UInt8 pmOffset = 0;            // the card's PCI power management capability (0 = none found)
	IOLock *lock = nullptr;
	IONotifier *notifier = nullptr;
	uint64_t bootSec = 0;
	bool sawDown = false;          // a power state 0 was recorded
	uint32_t nvramWrites = 0, nvramRefused = 0, nvramUnsynced = 0;
	n48s3ev::Ring ring {};
	char text[6144];               // the published list (64 events of at most ~95 characters)
	char nv[n48s3ev::kNvramMax];
	// 0.1.15: the card's own state around the sleep (see cardSnap)
	IOMemoryMap *regMap = nullptr; volatile uint32_t *reg = nullptr; uint32_t regBytes = 0;
	IOMemoryMap *vramMap = nullptr; volatile uint32_t *vram = nullptr;
	uint32_t armId = 0, armBar5 = 0, armBar0 = 0, cardLines = 0;
	uint32_t vramSeed = 0;         // the pattern last written to the VRAM test page (0 = none)
	thread_call_t afterWake = nullptr;
	bool late = false;             // 0.1.17: navi48-s3probe=3: have the driver matched once the after-wake looks are done
	bool lateNative = false;       // 0.1.19: navi48-s3probe=4: that late start may run the native desktop activation
	bool cold = false;             // 0.1.20: navi48-s3probe=5: the boot capture (VBIOS window, register census) and the cold light
	// review 0.1.20: the after-wake sequence belongs to ONE wake: a new sleep makes it stale (sleepGen), it needs a full wake
	// (capsNow has the graphics capability), and once the driver is started this object holds the sleep veto RDNA4FB dropped.
	volatile uint32_t sleepGen = 0, capsNow = 0;
	uint64_t lateHold = 0;         // idle sleep assertion taken at the late start (never released: the object lives for the boot)
	void census(n48bootcap::Column c, const char *why);
	bool vbiosCapture();
	// 0.1.18: the Resizable BAR state as the firmware left it at boot (S3 loses it and macOS does not put it back)
	n48rebar::Census rebarAtArm {};
	uint32_t armBarReg[4] = {};    // config 0x10, 0x14 (BAR0 low / high) and 0x18, 0x1c (BAR2 low / high) at boot
	bool rebarRestore();
	char cardText[8192];
	bool cardReachable(uint32_t *id, uint32_t *cmd, uint32_t *bar5);
	uint32_t vramMatch(uint32_t seed);
	void vramWrite(uint32_t seed);
	void cardSnap(const char *tag, uint32_t seq);
	static void afterWakeFire(thread_call_param_t self, thread_call_param_t);
	bool arm(IOPCIDevice *pci);
	void note(uint32_t kind, uint32_t message, uint32_t flags, uint32_t from, uint32_t to, bool readCard);
	IOReturn setPowerState(unsigned long ordinal, IOService *) override;
	static IOReturn notice(void *target, void *, UInt32 message, IOService *, void *argument, vm_size_t size);
};
OSDefineMetaClassAndStructors(N48S3Witness, IOService)

// ---- 0.1.15: what state does the CARD come back in? ---------------------------------------------------------------------------
// Every sleep / wake document so far rests on an unmeasured assumption (the card loses power in S3 and returns as after a cold power
// on). This reads, at each event and at four moments after the wake, a short list of registers through BAR5 - READ ONLY - and one
// 4 KiB test page of VRAM through BAR0 at 192 MiB (far above the console, nothing uses it in the identify-only boot): a pattern is
// written there when the sleep starts and looked for after the wake; then a second pattern is written and read back, which says
// whether video memory works at all on a card nobody initialised (at a cold boot the firmware's display driver ran first; at a
// wake from S3 it does not). No register of the card is written. RX 9070 XT only (the addresses are this card's): any other
// PCI id, a cleared memory-enable bit or a moved BAR5 skips the reads.
namespace {
constexpr uint32_t kS3CardId = 0x75501002u;
constexpr uint64_t kS3VramTestOffset = 192ull << 20;
constexpr uint32_t kS3VramWords = 16u;
const struct { const char *name; uint32_t byte; } kS3Regs[] = {
	{ "memsize", 0x0378cu },    // RCC_CONFIG_MEMSIZE (MiB; 16304 when the card is initialised)
	{ "psp35",   0x5818cu },    // MP0 C2PMSG_35: bit 31 = PSP bootloader ready (cold card: 0x80000000)
	{ "psp64",   0x58200u },    // MP0 C2PMSG_64: ring command / response
	{ "psp81",   0x58244u },    // MP0 C2PMSG_81: secure OS sign of life (cold card: 0)
	{ "smu66",   0x58a08u },    // MP1 C2PMSG_66 / 82 / 90: the power firmware's mailbox
	{ "smu82",   0x58a48u },
	{ "smu90",   0x58a68u },
	{ "thm",     0x59800u },    // THM_TCON_CUR_TMP (temperature in bits 31:21)
	{ "tach",    0x59854u },    // CG_TACH_STATUS
	{ "grbm",    0x08010u },    // GRBM_STATUS
	{ "cpstat",  0x08680u },    // CP_STAT
	{ "rlcboot", 0x3b9f0u },    // RLC_RLCS_BOOTLOAD_STATUS
	{ "dbaper",  0x03780u },    // RCC_DOORBELL_APER_EN
};
}
bool N48S3Witness::cardReachable(uint32_t *id, uint32_t *cmd, uint32_t *bar5) {
	if (!card) return false;
	*id = card->configRead32(kIOPCIConfigVendorID);
	*cmd = card->configRead16(kIOPCIConfigCommand);
	*bar5 = card->configRead32(kIOPCIConfigBaseAddress5);
	return *id == kS3CardId && armId == kS3CardId && (*cmd & kIOPCICommandMemorySpace) && *bar5 == armBar5 && armBar5 != 0u && armBar5 != 0xFFFFFFFFu;
}
void N48S3Witness::vramWrite(uint32_t seed) {
	// review 0.1.20: once the late start has been requested the driver owns VRAM (its visible pool contains this page): never write again
	if (!vram || __atomic_load_n(&gS3LateStart, __ATOMIC_ACQUIRE) != 0u) return;
	for (uint32_t i = 0; i < kS3VramWords; i++) vram[i] = seed ^ (i * 0x01010101u);
	vramSeed = seed;
}
uint32_t N48S3Witness::vramMatch(uint32_t seed) {
	if (!vram) return 0u;
	uint32_t ok = 0;
	for (uint32_t i = 0; i < kS3VramWords; i++) if (vram[i] == (seed ^ (i * 0x01010101u))) ok++;
	return ok;
}
void N48S3Witness::cardSnap(const char *tag, uint32_t seq) {
	if (!lock) return;
	uint32_t id = 0, cmd = 0, bar5 = 0;
	const bool ok = cardReachable(&id, &cmd, &bar5);
	char line[420]; size_t n = 0;
	// every piece is clamped: a piece that does not fit ends the line, never runs past it
	#define N48_S3_ADD(...) do { if (n < sizeof line - 1u) { const int w_ = snprintf(line + n, sizeof line - n, __VA_ARGS__); if (w_ > 0) n = (static_cast<size_t>(w_) >= sizeof line - n) ? sizeof line - 1u : n + static_cast<size_t>(w_); } } while (0)
	N48_S3_ADD("%s%s#%u id=%#x cmd=%#x bar5=%#x", cardLines ? "; " : "", tag, seq, id, cmd, bar5);
	if (!ok || !reg) N48_S3_ADD(" MMIO NOT READ (%s)", !reg ? "no map" : "card not reachable by its PCI configuration");
	else {
		for (size_t i = 0; i < sizeof kS3Regs / sizeof kS3Regs[0]; i++)
			N48_S3_ADD(" %s=%#x", kS3Regs[i].name, kS3Regs[i].byte + 4u <= regBytes ? reg[kS3Regs[i].byte / 4u] : 0xdeadbeefu);
		if (vram) N48_S3_ADD(" vram=%#x,%#x match=%u/%u", vram[0], vram[1], vramSeed ? vramMatch(vramSeed) : 0u, kS3VramWords);
	}
	#undef N48_S3_ADD
	IOLockLock(lock);
	const size_t used = strlen(cardText);
	if (n > 0 && used + n + 1u < sizeof cardText) { memcpy(cardText + used, line, n + 1u); cardLines++; }
	IOLockUnlock(lock);
	setProperty("Navi48,S3Card", cardText);
	N48LOG("s3-witness: card %s", line + (line[0] == ';' ? 2 : 0));
}
// 0.1.20: the read-only register census of the boot capture (dcn/navi48_s3census_table.h: the registers Linux's display init and our
// own engines read or write). Three columns exist: firmware-lit at boot (here, at arm), reset after S3 (here, after the wake and
// before anything of ours writes), after our DAL firmware start (the driver). Raw BAR5 reads, nothing is written.
void N48S3Witness::census(n48bootcap::Column c, const char *why) {
	uint32_t id = 0, cmd = 0, bar5 = 0;
	if (!reg || !cardReachable(&id, &cmd, &bar5)) { N48LOG("s3-witness: census (%s) not taken: card not reachable", why); return; }
	auto &st = n48bootcap::gStore;
	for (uint32_t i = 0; i < n48bootcap::kCensusRows; i++) {
		const uint32_t dw = n48bootcap::census_dword(i);
		st.col[c][i] = (dw * 4u + 4u <= regBytes) ? reg[dw] : 0xdeadbeefu;
	}
	st.colValid |= 1u << c;
	if (OSData *d = OSData::withBytes(st.col[c], sizeof st.col[c])) { setProperty(c == n48bootcap::ColArm ? "Navi48,S3DcnArm" : "Navi48,S3DcnWake", d); d->release(); }
	if (c == n48bootcap::ColWake && (st.colValid & 1u)) {
		const uint32_t n = n48bootcap::census_differ(st, n48bootcap::ColArm, n48bootcap::ColWake);
		char s[120]; snprintf(s, sizeof s, "%u of %u census rows differ between the firmware-lit card and the card after S3", n, n48bootcap::kCensusRows);
		setProperty("Navi48,S3DcnDiffer", s); N48LOG("s3-witness: bootcap: %s", s);
	} else N48LOG("s3-witness: bootcap: census column %u (%s): %u rows", (unsigned)c, why, n48bootcap::kCensusRows);
}
// 0.1.20: the VBIOS window the firmware's DMUB serves (CW3), read like the driver's boot op reads it at a cold boot (MM_INDEX /
// MM_DATA, absolute dwords of the DMCUB block) but with this object's own BAR5 map: the driver is not attached in this boot and the
// window is gone after S3. Two passes that must be identical (another MM_INDEX user would corrupt one of them), then the boot op's
// own validity test. The MM_INDEX pair is the only thing written; the VRAM base comes from the hub's FB location register.
bool N48S3Witness::vbiosCapture() {
	auto &st = n48bootcap::gStore;
	char why[200]; why[0] = 0;
	uint8_t *a = nullptr, *b = nullptr; uint32_t size = 0;
	do {
		uint32_t id = 0, cmd = 0, bar5 = 0;
		if (!reg || !cardReachable(&id, &cmd, &bar5) || regBytes < 0x3940u * 4u) { snprintf(why, sizeof why, "card not reachable"); break; }
		const uint64_t mc = ((uint64_t)reg[0x367cu] << 32) | reg[0x367bu];
		const uint32_t base = reg[0x3668u], top = reg[0x3670u];
		if (!(top & 0x80000000u) || (top & 0x1fffffffu) < base) { snprintf(why, sizeof why, "CW3 not enabled (top %#x base %#x)", top, base); break; }
		size = (top & 0x1fffffffu) - base + 1u;
		const uint64_t vramStart = (uint64_t)(reg[0x34c0u + 0x475u] & 0xFFFFFFu) << 24, vramBytes = (uint64_t)reg[0x378cu / 4u] << 20;
		if (size < 0x1000u || size > n48bootcap::kVbiosMax || (size & 3u) || vramStart == 0ull || mc < vramStart || mc - vramStart > vramBytes || vramBytes - (mc - vramStart) < size) {
			snprintf(why, sizeof why, "window refused: mc %#llx size %u, VRAM [%#llx, +%llu MiB)", (unsigned long long)mc, size, (unsigned long long)vramStart, (unsigned long long)(vramBytes >> 20)); break;
		}
		a = static_cast<uint8_t *>(IOMalloc(size)); b = static_cast<uint8_t *>(IOMalloc(size));
		if (!a || !b) { snprintf(why, sizeof why, "no memory"); break; }
		const uint64_t off = mc - vramStart;
		for (unsigned pass = 0; pass < 2u; pass++) {
			uint8_t *o = pass ? b : a;
			for (uint32_t i = 0; i < size / 4u; i++) {
				const uint64_t pos = off + (uint64_t)i * 4ull;
				reg[6] = (uint32_t)(pos >> 31); reg[0] = ((uint32_t)pos & 0x7ffffffcu) | 0x80000000u;      // MM_INDEX_HI, MM_INDEX
				const uint32_t v = reg[1];                                                                // MM_DATA
				memcpy(o + (size_t)i * 4u, &v, 4);
			}
		}
		if (memcmp(a, b, size) != 0) { snprintf(why, sizeof why, "the two passes differ (another MM_INDEX user)"); break; }
		uint32_t len = 0;
		if (!n48bootcap::vbios_valid(a, size, &len)) { snprintf(why, sizeof why, "not a VBIOS image (%02x %02x, length %u of %u)", a[0], a[1], len, size); break; }
		st.vbiosSize = size; st.vbiosLen = len; st.vbiosFnv = n48bootcap::fnv1a(a, size); st.vbiosSrc = 1u; st.vbios = a; a = nullptr;
		snprintf(why, sizeof why, "kept: CW3 window at mc %#llx, %u bytes, image %u, fnv %#x (two equal passes)", (unsigned long long)mc, size, len, st.vbiosFnv);
	} while (false);
	if (a) IOFree(a, size);
	if (b) IOFree(b, size);
	setProperty("Navi48,S3Vbios", why);
	N48LOG("s3-witness: vbios: %s", why);
	return st.vbios != nullptr;
}

// 0.1.18: the first late start (26 Nov 2026 04:50) stopped before the ladder: after S3 the Resizable BAR control registers are back at
// their power-on sizes (BAR0 256 MiB instead of the firmware's 1024 MiB, BAR2 2 MiB instead of 256 MiB) while IOPCIFamily still
// describes the boot-time lengths; macOS restores the ordinary configuration space only (Linux: pci_restore_rebar_state). Put the
// boot-time sizes back: memory decoding off, the control registers, the BAR registers themselves (their content is undefined after
// a size change), decoding on again. Only in the late-start mode; the plain witness modes still write nothing to the card.
bool N48S3Witness::rebarRestore() {
	char st[300];
	const n48rebar::Census now = readRebarCensus(card);
	if (!rebarAtArm.found || !now.found || now.capOff != rebarAtArm.capOff || now.n != rebarAtArm.n || now.n == 0u) {
		snprintf(st, sizeof st, "NOT restored: capability at boot %s / now %s, offset %#x / %#x, entries %u / %u", rebarAtArm.found ? "found" : "absent", now.found ? "found" : "absent",
		         rebarAtArm.capOff, now.capOff, rebarAtArm.n, now.n);
		setProperty("Navi48,S3Rebar", st); N48LOG("s3-late: rebar: %s", st);
		return false;
	}
	uint32_t differ = 0;
	for (uint32_t i = 0; i < now.n; i++) if (now.e[i].ctrlReg != rebarAtArm.e[i].ctrlReg) differ |= 1u << i;
	if (differ == 0u) {
		snprintf(st, sizeof st, "nothing to do: the control registers are as at boot (%#x, %#x)", now.e[0].ctrlReg, now.n > 1u ? now.e[1].ctrlReg : 0u);
		setProperty("Navi48,S3Rebar", st); N48LOG("s3-late: rebar: %s", st);
		return true;
	}
	const UInt16 cmd = card->configRead16(kIOPCIConfigCommand);
	card->configWrite16(kIOPCIConfigCommand, static_cast<UInt16>(cmd & ~kIOPCICommandMemorySpace));
	for (uint32_t i = 0; i < now.n; i++) if (differ & (1u << i)) card->extendedConfigWrite32(now.capOff + 8u + 8u * i, rebarAtArm.e[i].ctrlReg);
	card->configWrite32(kIOPCIConfigBaseAddress0, armBarReg[0]); card->configWrite32(kIOPCIConfigBaseAddress1, armBarReg[1]);
	card->configWrite32(kIOPCIConfigBaseAddress2, armBarReg[2]); card->configWrite32(kIOPCIConfigBaseAddress3, armBarReg[3]);
	card->configWrite16(kIOPCIConfigCommand, cmd);
	const n48rebar::Census after = readRebarCensus(card);
	bool ok = after.found && after.n == rebarAtArm.n;
	for (uint32_t i = 0; ok && i < after.n; i++) if (after.e[i].ctrlReg != rebarAtArm.e[i].ctrlReg) ok = false;
	const uint32_t b0 = card->configRead32(kIOPCIConfigBaseAddress0), b1 = card->configRead32(kIOPCIConfigBaseAddress1),
	               b2 = card->configRead32(kIOPCIConfigBaseAddress2), b3 = card->configRead32(kIOPCIConfigBaseAddress3);
	if (b0 != armBarReg[0] || b1 != armBarReg[1] || b2 != armBarReg[2] || b3 != armBarReg[3]) ok = false;
	snprintf(st, sizeof st, "%s: control BAR0 %#x -> %#x (boot %#x), BAR2 %#x -> %#x (boot %#x); BAR0 %#x:%08x BAR2 %#x:%08x (boot %#x:%08x, %#x:%08x)", ok ? "restored" : "NOT as at boot after the write",
	         now.e[0].ctrlReg, after.e[0].ctrlReg, rebarAtArm.e[0].ctrlReg, now.n > 1u ? now.e[1].ctrlReg : 0u, after.n > 1u ? after.e[1].ctrlReg : 0u, rebarAtArm.n > 1u ? rebarAtArm.e[1].ctrlReg : 0u,
	         b1, b0, b3, b2, armBarReg[1], armBarReg[0], armBarReg[3], armBarReg[2]);
	setProperty("Navi48,S3Rebar", st); N48LOG("s3-late: rebar: %s", st);
	return ok;
}

// After SystemHasPoweredOn: the PCI tree is back by then. Four looks (0.5, 1.5, 3 and 6 s), then the video memory test.
void N48S3Witness::afterWakeFire(thread_call_param_t param, thread_call_param_t param1) {
	auto *self = static_cast<N48S3Witness *>(param);
	if (!self) return;
	const uint32_t gen = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(param1));
	auto stale = [&]() -> bool { return gen != __atomic_load_n(&self->sleepGen, __ATOMIC_ACQUIRE); };   // a new sleep began: this wake's work is over
	static const uint32_t kWaitMs[4] = { 500u, 1000u, 1500u, 3000u };
	static const char *const kTag[4] = { "wake+0.5s", "wake+1.5s", "wake+3s", "wake+6s" };
	for (int i = 0; i < 4; i++) { IOSleep(kWaitMs[i]); if (stale()) { N48LOG("s3-witness: after-wake looks stopped: a new sleep began"); return; } self->cardSnap(kTag[i], 0u); }
	const bool handedOver = __atomic_load_n(&gS3LateStart, __ATOMIC_ACQUIRE) != 0u;
	uint32_t id = 0, cmd = 0, bar5 = 0;
	if (!handedOver && !stale() && self->vram && self->cardReachable(&id, &cmd, &bar5) && self->card->configRead32(kIOPCIConfigBaseAddress0) == self->armBar0) {
		const uint32_t kept = self->vramSeed ? self->vramMatch(self->vramSeed) : 0u;
		self->vramWrite(0x5A3C0F17u);
		const uint32_t fresh = self->vramMatch(0x5A3C0F17u);
		char st[160];
		snprintf(st, sizeof st, "sleep pattern kept %u/%u words; fresh pattern after the wake reads back %u/%u words", kept, kS3VramWords, fresh, kS3VramWords);
		self->setProperty("Navi48,S3VramTest", st);
		N48LOG("s3-witness: vram test: %s", st);
		self->cardSnap("wake+6s-after-write", 0u);
	} else {
		self->setProperty("Navi48,S3VramTest", handedOver ? "not run (the late start has handed the card to the driver: VRAM is no longer written)" : "not run (no VRAM map, card not reachable, BAR0 moved or a new sleep began)");
		N48LOG("s3-witness: vram test not run%s", handedOver ? " (late start done)" : "");
	}
	if (!self->late || !self->card || handedOver) return;
	IOSleep(2000);      // 8 s after SystemHasPoweredOn
	if (stale()) { N48LOG("s3-late: not requested: a new sleep began within 8 s of the wake"); return; }
	if (!(__atomic_load_n(&self->capsNow, __ATOMIC_ACQUIRE) & kIOPMSystemCapabilityGraphics)) {      // SystemHasPoweredOn also comes with a dark wake
		self->setProperty("Navi48,S3LateStart", "NOT requested: not a full wake (no graphics capability); the next full wake may try again");
		N48LOG("s3-late: not requested: not a full wake (capabilities %#x)", __atomic_load_n(&self->capsNow, __ATOMIC_ACQUIRE));
		return;
	}
	uint32_t id2 = 0, cmd2 = 0, bar52 = 0;
	if (!self->cardReachable(&id2, &cmd2, &bar52)) {
		self->setProperty("Navi48,S3LateStart", "NOT requested: the card is not reachable by its PCI configuration");
		N48LOG("s3-late: not requested: card not reachable (id %#x cmd %#x bar5 %#x)", id2, cmd2, bar52);
		return;
	}
	if (self->cold) self->census(n48bootcap::ColWake, "after the wake, before any write of ours");      // 0.1.20: the reset column
	if (self->cold && n48bootcap::gStore.vbios == nullptr) {
		self->setProperty("Navi48,S3LateStart", "NOT requested: the boot capture holds no VBIOS window (Navi48,S3Vbios): the cold light could not start the DAL firmware");
		N48LOG("s3-late: not requested: no VBIOS in the boot capture");
		return;
	}
	// One claim for the whole boot, taken before anything is written (probe keeps refusing until the store below is visible; a
	// failure gives the claim back so that a later full wake can try again).
	const uint32_t mode = self->cold ? 3u : self->lateNative ? 2u : 1u;
	uint32_t expected = 0u;
	if (stale() || !__atomic_compare_exchange_n(&gS3LateStart, &expected, mode, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
	auto giveBack = [&](const char *why) { __atomic_store_n(&gS3LateStart, 0u, __ATOMIC_RELEASE); self->setProperty("Navi48,S3LateStart", why); N48LOG("s3-late: %s", why); };
	if (!self->rebarRestore()) { giveBack("NOT requested: the Resizable BAR sizes could not be put back (Navi48,S3Rebar)"); return; }
	self->cardSnap("rebar-restored", 0u);
	if (stale()) { giveBack("NOT requested: a new sleep began while the Resizable BAR sizes were put back"); return; }
	// From here the full driver runs in a boot in which RDNA4FB holds no sleep veto (it dropped it for the probe): this object takes
	// both protections over, so the machine cannot go to S3 a second time under an attached driver that has no resume path.
	self->changePowerStateTo(2);
	if (IOPMrootDomain *root = self->getPMRootDomain())
		self->lateHold = root->createPMAssertion(kIOPMDriverAssertionPreventSystemIdleSleepBit, kIOPMDriverAssertionLevelOn, self, "N48S3Witness: the driver was started after S3; no second sleep in this boot");
	N48LOG("s3-late: sleep veto requested (power state 2), idle sleep assertion %s", self->lateHold ? "held" : "NOT created");
	self->setProperty("Navi48,S3LateStart", self->cold ? "requested: the card's PCI device is matched again; Navi48Bringup attaches now, on the card as the wake left it (cold light)"
	                                    : self->lateNative ? "requested: the card's PCI device is matched again; Navi48Bringup attaches now, on the card as the wake left it (native desktop activation ALLOWED)"
	                                                       : "requested: the card's PCI device is matched again; Navi48Bringup attaches now, on the card as the wake left it (native desktop off)");
	N48LOG("s3-late: 8 s after the wake: matching the card's PCI device again so that the driver attaches and runs its start on this card");
	self->card->registerService(kIOServiceAsynchronous);
}

void N48S3Witness::note(uint32_t kind, uint32_t message, uint32_t flags, uint32_t from, uint32_t to, bool readCard) {
	if (!lock) return;
	uint64_t abs = 0, ns = 0; clock_get_uptime(&abs); absolutetime_to_nanoseconds(abs, &ns);
	clock_sec_t sec = 0; clock_usec_t usec = 0; clock_get_calendar_microtime(&sec, &usec);
	uint32_t pmcsr = n48s3ev::kUnread, id = n48s3ev::kUnread;
	if (readCard && card) {      // configuration space only; never while a power state of the tree is changing under us (setPowerState passes false)
		id = card->configRead32(kIOPCIConfigVendorID);
		if (pmOffset) pmcsr = card->configRead16(static_cast<UInt8>(pmOffset + 4));
	}
	IOLockLock(lock);
	n48s3ev::Event &ev = n48s3ev::add(ring);
	ev.kind = kind; ev.message = message; ev.flags = flags; ev.from = from; ev.to = to; ev.pmcsr = pmcsr; ev.id = id;
	ev.upNs = ns; ev.utcSec = static_cast<uint64_t>(sec); ev.utcUsec = static_cast<uint32_t>(usec);
	const bool persist = n48s3ev::persist_worthy(kind, message, from, to, kIOPMSystemCapabilityCPU, sawDown);
	if (kind == n48s3ev::PowerState && to == 0u) sawDown = true;
	char one[160]; one[0] = 0; n48s3ev::format_event(ev, one, sizeof one, false);
	n48s3ev::format_all(ring, text, sizeof text);
	bool wrote = false, synced = false;
	if (persist && n48s3ev::format_nvram(ring, bootSec, nv, sizeof nv) > 0) {
		if (IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane)) {
			if (OSData *data = OSData::withBytes(nv, static_cast<unsigned int>(strlen(nv)))) {
				// 0.1.14: the write and its forced sync are counted apart (step 0, 25 Nov 2026: the sync answered false in probe()
				// while the write itself had worked).
				wrote = options->setProperty("navi48-s3log", data);
				synced = wrote && options->setProperty("IONVRAM-FORCESYNCNOW-PROPERTY", "navi48-s3log");
				data->release();
			}
			options->release();
		}
		if (wrote) nvramWrites++; else nvramRefused++;
		if (wrote && !synced) nvramUnsynced++;
	}
	const uint32_t count = ring.count, writes = nvramWrites, refused = nvramRefused, unsynced = nvramUnsynced;
	IOLockUnlock(lock);
	setProperty("Navi48,S3Evidence", text);
	setProperty("Navi48,S3EvidenceCount", static_cast<unsigned long long>(count), 32);
	setProperty("Navi48,S3EvidenceNvramWrites", static_cast<unsigned long long>(writes), 32);
	setProperty("Navi48,S3EvidenceNvramRefused", static_cast<unsigned long long>(refused), 32);
	setProperty("Navi48,S3EvidenceNvramUnsynced", static_cast<unsigned long long>(unsynced), 32);
	N48LOG("s3-witness: %s%s", one, !persist ? "" : !wrote ? " [NVRAM write REFUSED]" : synced ? " [NVRAM]" : " [NVRAM, sync refused]");
	if (readCard && kind != n48s3ev::Arm) {
		// the sleep starts with "graphics capability goes" (full -> dark): put the test pattern into video memory then
		if (kind == n48s3ev::Capability && flags == 1u && (from & kIOPMSystemCapabilityGraphics) && !(to & kIOPMSystemCapabilityGraphics)) {
			uint32_t cid = 0, ccmd = 0, cbar5 = 0;
			if (vram && cardReachable(&cid, &ccmd, &cbar5)) vramWrite(0x4E343853u);
		}
		cardSnap(kind == n48s3ev::Capability ? "cap" : "msg", count);
		if (kind == n48s3ev::Message && message == kIOMessageSystemHasPoweredOn && afterWake)
			thread_call_enter1(afterWake, reinterpret_cast<thread_call_param_t>(static_cast<uintptr_t>(__atomic_load_n(&sleepGen, __ATOMIC_ACQUIRE))));
	}
}

IOReturn N48S3Witness::setPowerState(unsigned long ordinal, IOService *) {
	note(n48s3ev::PowerState, 0u, 0u, 0u, static_cast<uint32_t>(ordinal), false);
	return kIOPMAckImplied;      // done at once: never a delay for the power change
}

IOReturn N48S3Witness::notice(void *target, void *, UInt32 message, IOService *, void *argument, vm_size_t size) {
	auto *self = static_cast<N48S3Witness *>(target);
	if (!self) return kIOReturnSuccess;
	if (message == kIOMessageSystemCapabilityChange) {
		uint32_t flags = 0xFFFFFFFFu, from = 0u, to = 0u;
		if (argument && size >= sizeof(IOPMSystemCapabilityChangeParameters)) {
			auto *p = static_cast<IOPMSystemCapabilityChangeParameters *>(argument);
			flags = p->changeFlags; from = p->fromCapabilities; to = p->toCapabilities;
			p->maxWaitForReply = 0;      // synchronous, like the driver's three other clients
			// review 0.1.20: what the system has now, and "a sleep began" for the after-wake sequence of the previous wake
			__atomic_store_n(&self->capsNow, to, __ATOMIC_RELEASE);
			if ((from & ~to) & (kIOPMSystemCapabilityCPU | kIOPMSystemCapabilityGraphics)) __atomic_add_fetch(&self->sleepGen, 1u, __ATOMIC_ACQ_REL);
		}
		self->note(n48s3ev::Capability, message, flags, from, to, true);
		return kIOReturnSuccess;
	}
	if (message == kIOMessageSystemWillSleep) {      // review 0.1.20: the previous wake's after-wake sequence must not run into this sleep
		__atomic_add_fetch(&self->sleepGen, 1u, __ATOMIC_ACQ_REL);
		if (self->afterWake) (void)thread_call_cancel(self->afterWake);
	}
	self->note(n48s3ev::Message, message, 0u, 0u, 0u, true);
	switch (message) {      // the messages that carry an IOPowerStateChangeNotification: answer at once, no veto, no wait
	case kIOMessageCanSystemSleep: case kIOMessageSystemWillSleep: case kIOMessageSystemWillNotSleep:
	case kIOMessageSystemWillPowerOn: case kIOMessageSystemHasPoweredOn:
	case kIOMessageSystemWillPowerOff: case kIOMessageSystemWillRestart: case kIOMessageSystemPagingOff:
		if (argument && size >= sizeof(IOPowerStateChangeNotification)) static_cast<IOPowerStateChangeNotification *>(argument)->returnValue = 0;
		break;
	default: break;
	}
	return kIOReturnSuccess;
}

bool N48S3Witness::arm(IOPCIDevice *pci) {
	card = pci;
	lock = IOLockAlloc();
	if (!lock) return false;
	clock_sec_t sec = 0; clock_usec_t usec = 0; clock_get_calendar_microtime(&sec, &usec);
	uint64_t abs = 0, ns = 0; clock_get_uptime(&abs); absolutetime_to_nanoseconds(abs, &ns);
	bootSec = static_cast<uint64_t>(sec) - ns / 1000000000ull;      // approximate start of this boot: ties an NVRAM record to its boot
	UInt8 off = 0;
	if (pci->findPCICapability(kIOPCIPowerManagementCapability, &off) && off >= 0x40) pmOffset = off;
	note(n48s3ev::Arm, 0u, 0u, 0u, 0u, true);
	// 0.1.15: maps for the card-state reads (nothing is written here; the PCI command register is left as the firmware set it)
	armId = pci->configRead32(kIOPCIConfigVendorID);
	armBar5 = pci->configRead32(kIOPCIConfigBaseAddress5);
	armBar0 = pci->configRead32(kIOPCIConfigBaseAddress0);
	rebarAtArm = readRebarCensus(pci);
	armBarReg[0] = armBar0; armBarReg[1] = pci->configRead32(kIOPCIConfigBaseAddress1);
	armBarReg[2] = pci->configRead32(kIOPCIConfigBaseAddress2); armBarReg[3] = pci->configRead32(kIOPCIConfigBaseAddress3);
	cardText[0] = 0;
	if (armId == kS3CardId) {
		if (IODeviceMemory *b5 = pci->getDeviceMemoryWithRegister(kIOPCIConfigBaseAddress5)) {
			regMap = b5->map();
			if (regMap) { reg = reinterpret_cast<volatile uint32_t *>(regMap->getVirtualAddress()); regBytes = static_cast<uint32_t>(regMap->getLength()); }
		}
		if (IODeviceMemory *b0 = pci->getDeviceMemoryWithRegister(kIOPCIConfigBaseAddress0)) {
			if (b0->getLength() >= kS3VramTestOffset + 4096u) {
				vramMap = b0->createMappingInTask(kernel_task, 0, kIOMapAnywhere, kS3VramTestOffset, 4096u);
				if (vramMap) vram = reinterpret_cast<volatile uint32_t *>(vramMap->getVirtualAddress());
			}
		}
		afterWake = thread_call_allocate_with_options(afterWakeFire, this, THREAD_CALL_PRIORITY_KERNEL, THREAD_CALL_OPTIONS_ONCE);   // review 0.1.20: never two at once
	}
	cardSnap("arm", 1u);
	if (cold && armId == kS3CardId) {      // 0.1.20: the firmware-lit column and the VBIOS window, while both still exist
		census(n48bootcap::ColArm, "at arm: the state the firmware left");
		(void)vbiosCapture();
	}
	PMinit();
	IOPMrootDomain *root = getPMRootDomain();
	if (root) root->joinPMtree(this);
	// review 0.1.20: a third state that carries the system sleep veto; it is asked for only at the late start (afterWakeFire), so the
	// evidence sleep itself is not prevented. States 0 and 1 are the two of 0.1.12.
	static IOPMPowerState states[3] = {
		{ kIOPMPowerStateVersion1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
		{ kIOPMPowerStateVersion1, kIOPMPowerOn, kIOPMPowerOn, kIOPMPowerOn, 0, 0, 0, 0, 0, 0, 0, 0 },
		{ kIOPMPowerStateVersion1, kIOPMPowerOn | kIOPMPreventSystemSleep, kIOPMPowerOn, kIOPMPowerOn, 0, 0, 0, 0, 0, 0, 0, 0 } };
	const IOReturn pr = root ? registerPowerDriver(this, states, 3) : kIOReturnNotReady;
	// 0.1.14: ask for state 1 ourselves. Without a desire the node may rest in state 0 and then no setPowerState(0) / (1) would be
	// recorded around the sleep. A plain "on" request: the state carries no sleep-preventing capability flag, it follows the root.
	if (pr == kIOPMNoErr) changePowerStateTo(1);
	notifier = registerPrioritySleepWakeInterest(notice, this, nullptr);
	char st[256];
	snprintf(st, sizeof st, "armed: power node %s, priority client %s, PCI PM capability at %#x; card reads: registers %s, VRAM test page %s (no register write)",
	         pr == kIOPMNoErr ? "registered" : "NOT registered", notifier ? "registered" : "NOT registered", pmOffset, reg ? "mapped" : "NOT mapped", vram ? "mapped" : "NOT mapped");
	setProperty("Navi48,S3Witness", st);
	N48LOG("s3-witness: %s", st);
	return notifier != nullptr;
}

// Once per boot, from Navi48Bringup::probe in the identify-only boot with NVRAM navi48-s3probe=2. The object is never released.
static void n48_s3_witness_start(IOService *provider, bool late, bool lateNative, bool cold) {
	static bool started = false;
	if (started) return;
	started = true;
	IOPCIDevice *pci = OSDynamicCast(IOPCIDevice, provider);
	if (!pci) { N48LOG("s3-witness: no PCI provider: not armed"); return; }
	N48S3Witness *w = OSTypeAlloc(N48S3Witness);
	if (!w || !w->init()) { if (w) w->release(); N48LOG("s3-witness: allocation failed: not armed"); return; }
	if (!w->attach(pci)) { w->release(); N48LOG("s3-witness: attach refused: not armed"); return; }
	w->late = late; w->lateNative = lateNative; w->cold = cold;
	if (!w->arm(pci)) N48LOG("s3-witness: NOT fully armed (see Navi48,S3Witness)");
}
