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

// PCI PMCSR (PM capability + 4): [1:0]=PowerState, bit 8=PME_En, bit 15=PME_Status (RW1C).
constexpr uint16_t kPmcsrPowerStateMask = 0x0003u;
constexpr uint16_t kPmcsrD3Hot          = 0x0003u;
constexpr uint16_t kPmcsrPmeEn          = 0x0100u;
constexpr uint16_t kPmcsrPmeStatus      = 0x8000u;

// PCI PM capability offset guard so static_cast<uint8_t>(off + 4) never wraps.
constexpr bool pm_cap_off_valid(uint8_t off) {
	return off >= 0x40u && off <= 0xF8u;
}

// True iff PMCSR is readable and the PCI function is in D0 (bits [1:0] == 0).
// xHCI BAR0 MMIO must only be accessed in D0; config-space PME clear still runs in D3hot.
constexpr bool pmcsr_is_d0(uint16_t cs) {
	return cs != 0xFFFFu && (cs & kPmcsrPowerStateMask) == 0u;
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
