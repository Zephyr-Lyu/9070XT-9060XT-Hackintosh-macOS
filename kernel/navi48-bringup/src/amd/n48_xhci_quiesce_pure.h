#pragma once
#include <stdint.h>

// Pure PCI xHCI matching and PORTSC / PMCSR quiesce helpers for
// Navi48Bringup::armUsbQuiesce() / usbQuiesce() (S5 power-off only).
namespace n48xhci {

// Maximum xHCI host controllers tracked for S5 quiesce (covers multi-controller
// AMD AM5 and Intel Z890/Arrow Lake platforms, including chipset XHCI, CPU TXHC,
// and discrete PCIe xHCI add-in cards).
constexpr unsigned kMaxUsbHc = 8u;

// PCI Class Code 0x0C (Serial Bus), Subclass 0x03 (USB), Prog IF 0x30 (xHCI).
constexpr uint32_t kPciClassXhci = 0x0C0330u;

// Given the 32-bit PCI config dword at offset 0x08 (kIOPCIConfigRevisionID:
// [31:24]=Base Class, [23:16]=Subclass, [15:8]=Prog IF, [7:0]=Revision ID),
// returns true iff the device has PCI class 0x0C0330 (xHCI).
constexpr bool is_xhci_class_rev(uint32_t classRev) {
	return classRev != 0xFFFFFFFFu && ((classRev >> 8) == kPciClassXhci);
}

// Combined check using PCI offset 0x00 (vendor:device) and 0x08 (class:rev).
// Rejects unreadable/unplugged slots (vendor 0xFFFF or 0x0000) and non-xHCI
// classes (EHCI 0x0C0320, USB4 NHI 0x0C0340, etc.).
constexpr bool is_xhci_pci(uint32_t vidDid, uint32_t classRev) {
	const uint16_t vid = static_cast<uint16_t>(vidDid & 0xFFFFu);
	return vidDid != 0xFFFFFFFFu && vid != 0xFFFFu && vid != 0x0000u && is_xhci_class_rev(classRev);
}

// xHCI 1.2 Table 5-27 PORTSC wake enable bits (WCE=25, WDE=26, WOE=27) and
// RW1CS status-change bits (CSC=17, PEC=18, WRC=19, OCC=20, PRC=21, PLC=22, CEC=23).
constexpr uint32_t kPortscWakeMask   = 0x0E000000u;
constexpr uint32_t kPortscChangeMask = 0x00FE0000u;
constexpr uint32_t kUsbcmdIntMask    = 0x0000000Cu; // USBCMD.INTE (2) | HSEE (3)
constexpr uint32_t kUsbstsClearMask  = 0x0000001Cu; // USBSTS.HSE (2) | EINT (3) | PCD (4) RW1C

constexpr bool portsc_has_wake(uint32_t v) {
	return v != 0xFFFFFFFFu && (v & kPortscWakeMask) != 0u;
}

constexpr bool portsc_needs_quiesce(uint32_t v) {
	return v != 0xFFFFFFFFu && (v & (kPortscWakeMask | kPortscChangeMask)) != 0u;
}

// Compute the neutral PORTSC write value (xhci_port_state_to_neutral) that
// clears WCE/WDE/WOE (bits 25..27) while preserving RWS state (PP=9, PIC=15:14,
// PLS=8:5) and RO bits (CCS=0, OCA=3, Speed=13:10), and writing 0 to every
// RW1CS/RW1S/strobe bit (PED=1, PR=4, LWS=16, CSC..CEC=17..23, WPR=31).
constexpr uint32_t portsc_clear_wake(uint32_t v) {
	constexpr uint32_t kRoMask  = 0x1u | 0x8u | 0x3C00u;
	constexpr uint32_t kRwsMask = 0x1E0u | 0x200u | 0xC000u;
	return v & (kRoMask | kRwsMask);
}

// S5 shutdown PORTSC quiesce write value: clears WCE/WDE/WOE (25..27 -> 0) AND
// W1C-clears any latched status-change bits (CSC..CEC 17..23 -> write 1 if set),
// while preserving RO/RWS state and writing 0 to PED(1), PR(4), LWS(16), WPR(31).
constexpr uint32_t portsc_quiesce_value(uint32_t v) {
	return portsc_clear_wake(v) | (v & kPortscChangeMask);
}

// PCI PMCSR (PM capability + 4): [1:0]=PowerState, bit 3=No_Soft_Reset,
// bit 8=PME_En, bit 15=PME_Status (RW1C).
constexpr uint16_t kPmcsrPowerStateMask = 0x0003u;
constexpr uint16_t kPmcsrD3Hot          = 0x0003u;
constexpr uint16_t kPmcsrNoSoftReset    = 0x0008u;
constexpr uint16_t kPmcsrPmeEn          = 0x0100u;
constexpr uint16_t kPmcsrPmeStatus      = 0x8000u;

// PCI Command register bits (offset 0x04).
constexpr uint16_t kPciCmdMem           = 0x0002u;
constexpr uint16_t kPciCmdBme           = 0x0004u;

// PCI PM capability offset guard so static_cast<uint8_t>(off + 4) never wraps.
constexpr bool pm_cap_off_valid(uint8_t off) {
	return off >= 0x40u && off <= 0xF8u;
}

// True iff PMCSR is readable and the PCI function is in D0 (bits [1:0] == 0).
// xHCI BAR0 MMIO must only be accessed in D0; config-space PME clear still runs in D3hot.
constexpr bool pmcsr_is_d0(uint16_t cs) {
	return cs != 0xFFFFu && (cs & kPmcsrPowerStateMask) == 0u;
}

// PCI PM 1.2 §3.2.4: when No_Soft_Reset (bit 3) is 0, transitioning D3hot -> D0 performs
// an internal function soft-reset that clears operational registers and may reset BAR0/BAR1
// to 0. Enabling PCI_COMMAND.MEM without verifying No_Soft_Reset == 1 and an intact BAR0
// can cause the controller to decode MMIO at physical address 0x0.
constexpr bool pmcsr_has_no_soft_reset(uint16_t cs) {
	return cs != 0xFFFFu && (cs & kPmcsrNoSoftReset) != 0u;
}

constexpr bool bar0_is_64bit(uint32_t bar0) {
	return bar0 != 0xFFFFFFFFu && (bar0 & 0x1u) == 0u && ((bar0 >> 1) & 0x3u) == 0x2u;
}

// Decode 32-bit or 64-bit memory BAR0 physical base; returns 0 for I/O, reserved,
// unreadable (0xFFFFFFFF), or unprogrammed (0) BARs.
constexpr uint64_t bar0_phys_base(uint32_t bar0, uint32_t bar1) {
	if (bar0 == 0xFFFFFFFFu || (bar0 & 0x1u) != 0u) return 0ull;
	const uint32_t kind = (bar0 >> 1) & 0x3u;
	if (kind == 0u) return static_cast<uint64_t>(bar0 & ~0xFu);
	if (kind == 2u) {
		if (bar1 == 0xFFFFFFFFu) return 0ull;
		return (static_cast<uint64_t>(bar1) << 32) | static_cast<uint64_t>(bar0 & ~0xFu);
	}
	return 0ull;
}

// MMIO admission when the controller was already in D0 (no D3hot -> D0 transition):
// BAR0 must be non-zero and match the boot-mapped physical address.
constexpr bool d0_direct_mmio_ok(bool hasPm, uint16_t pmcsr, uint32_t bar0, uint32_t bar1, uint64_t mapPhys) {
	return (!hasPm || pmcsr_is_d0(pmcsr)) && mapPhys != 0ull && bar0_phys_base(bar0, bar1) == mapPhys;
}

// MMIO admission after waking D3hot -> D0 + 10 ms recovery: requires No_Soft_Reset == 1
// prior to wake, D0 reached after wake, and pre/post BAR0 matching the mapped physical base.
constexpr bool d0_wake_mmio_ok(uint16_t pmcsrBefore, uint16_t pmcsrAfter,
                               uint32_t preBar0, uint32_t preBar1,
                               uint32_t postBar0, uint32_t postBar1,
                               uint64_t mapPhys) {
	if (!pmcsr_has_no_soft_reset(pmcsrBefore) || !pmcsr_is_d0(pmcsrAfter) || mapPhys == 0ull)
		return false;
	const uint64_t prePhys  = bar0_phys_base(preBar0, preBar1);
	const uint64_t postPhys = bar0_phys_base(postBar0, postBar1);
	return prePhys == mapPhys && postPhys == mapPhys;
}

// True iff pre-wake BAR0 matched mapPhys and D3hot -> D0 reset/corrupted BAR0/BAR1,
// so BAR0/BAR1 should be restored while MSE=0 and BME=0 before returning to D3hot.
constexpr bool bar0_needs_restore(uint32_t preBar0, uint32_t preBar1,
                                  uint32_t postBar0, uint32_t postBar1,
                                  uint64_t mapPhys) {
	return mapPhys != 0ull &&
	       bar0_phys_base(preBar0, preBar1) == mapPhys &&
	       bar0_phys_base(postBar0, postBar1) != mapPhys;
}

// Final PCI_COMMAND before entering D3hot (or leaving a non-PM device halted):
// disable both Bus Master and Memory Space decoding when placing into D3hot.
constexpr uint16_t cmd_quiesced_for_d3(uint16_t origCmd, bool enteringD3) {
	return enteringD3 ? static_cast<uint16_t>(origCmd & ~(kPciCmdBme | kPciCmdMem))
	                  : static_cast<uint16_t>(origCmd & ~kPciCmdBme);
}

constexpr bool pmcsr_needs_clear(uint16_t cs) {
	return cs != 0xFFFFu && (cs & (kPmcsrPmeEn | kPmcsrPmeStatus)) != 0u;
}

constexpr bool pmcsr_needs_d3hot_or_clear(uint16_t cs) {
	return cs != 0xFFFFu && (((cs & kPmcsrPowerStateMask) != kPmcsrD3Hot) || pmcsr_needs_clear(cs));
}

// Clear PME_En (write 0) and clear PME_Status (write 1 to RW1C), leaving D-state
// and all other PMCSR bits intact.
constexpr uint16_t pmcsr_clear_pme(uint16_t cs) {
	return static_cast<uint16_t>((cs & ~kPmcsrPmeEn) | kPmcsrPmeStatus);
}

// Transition a D3hot xHCI controller temporarily back to D0 with PME disarmed so
// S5 usbQuiesce() can clear PORTSC wake/change bits and halt USBCMD.RS.
constexpr uint16_t pmcsr_to_d0_clear_pme(uint16_t cs) {
	return static_cast<uint16_t>((cs & ~(kPmcsrPmeEn | kPmcsrPowerStateMask)) | kPmcsrPmeStatus);
}

// Place a quiesced xHCI controller into D3hot with PME_En=0 and PME_Status cleared (RW1C).
constexpr uint16_t pmcsr_to_d3hot_clear_pme(uint16_t cs) {
	return static_cast<uint16_t>((cs & ~(kPmcsrPmeEn | kPmcsrPowerStateMask)) | kPmcsrPmeStatus | kPmcsrD3Hot);
}

} // namespace n48xhci
