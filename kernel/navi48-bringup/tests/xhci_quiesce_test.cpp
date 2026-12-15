// Host unit tests for kernel/navi48-bringup/src/amd/n48_xhci_quiesce_pure.h
// (generic PCI class 0x0C0330 xHCI detection and PORTSC/PMCSR S5 quiesce masks).
#include "../src/amd/n48_xhci_quiesce_pure.h"
#include "source_text.h"
#include <cstdio>

static int gFails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++gFails; } } while (0)

static constexpr uint32_t mk_vid_did(uint16_t vid, uint16_t did) {
	return static_cast<uint32_t>(vid) | (static_cast<uint32_t>(did) << 16);
}
static constexpr uint32_t mk_class_rev(uint32_t cls, uint8_t rev) {
	return (cls << 8) | rev;
}

int main() {
	using namespace n48xhci;

	static_assert(kMaxUsbHc == 8u, "capacity raised to 8 xHCI controllers");

	// Intel Z890 chipset XHCI (PC02.XHCI 8086:7F6E) and CPU Thunderbolt xHCI (PC00.TXHC 8086:7EC0).
	CHECK(is_xhci_class_rev(mk_class_rev(0x0C0330u, 0x10u)));
	CHECK(is_xhci_pci(mk_vid_did(0x8086u, 0x7F6Eu), mk_class_rev(0x0C0330u, 0x10u)));
	CHECK(is_xhci_pci(mk_vid_did(0x8086u, 0x7EC0u), mk_class_rev(0x0C0330u, 0x01u)));

	// AMD AM5 CPU xHCI (1022:15b6/15b7/15b8) and chipset xHCI (1022:43ef).
	CHECK(is_xhci_pci(mk_vid_did(0x1022u, 0x15b6u), mk_class_rev(0x0C0330u, 0x00u)));
	CHECK(is_xhci_pci(mk_vid_did(0x1022u, 0x15b7u), mk_class_rev(0x0C0330u, 0x00u)));
	CHECK(is_xhci_pci(mk_vid_did(0x1022u, 0x15b8u), mk_class_rev(0x0C0330u, 0x00u)));
	CHECK(is_xhci_pci(mk_vid_did(0x1022u, 0x43efu), mk_class_rev(0x0C0330u, 0x01u)));

	// Discrete third-party xHCI controller (e.g. ASMedia).
	CHECK(is_xhci_pci(mk_vid_did(0x1B21u, 0x2142u), mk_class_rev(0x0C0330u, 0x00u)));

	// Non-xHCI USB controllers MUST be rejected.
	CHECK(!is_xhci_class_rev(mk_class_rev(0x0C0300u, 0x00u))); // UHCI
	CHECK(!is_xhci_class_rev(mk_class_rev(0x0C0310u, 0x00u))); // OHCI
	CHECK(!is_xhci_class_rev(mk_class_rev(0x0C0320u, 0x05u))); // EHCI
	CHECK(!is_xhci_pci(mk_vid_did(0x8086u, 0x7EC2u), mk_class_rev(0x0C0340u, 0x01u))); // USB4 NHI
	CHECK(!is_xhci_class_rev(mk_class_rev(0x0C0380u, 0x00u))); // Unspecified USB
	CHECK(!is_xhci_class_rev(mk_class_rev(0x0C03FEu, 0x00u))); // USB device

	// Non-USB devices and invalid/unreadable PCI slots MUST be rejected.
	CHECK(!is_xhci_pci(mk_vid_did(0x1002u, 0x7550u), mk_class_rev(0x030000u, 0xC0u))); // GPU
	CHECK(!is_xhci_pci(mk_vid_did(0x8086u, 0x7F30u), mk_class_rev(0x060400u, 0x10u))); // PCIe root port
	CHECK(!is_xhci_pci(mk_vid_did(0x8086u, 0xAE00u), mk_class_rev(0x060000u, 0x01u))); // Host bridge
	CHECK(!is_xhci_class_rev(0xFFFFFFFFu));
	CHECK(!is_xhci_pci(0xFFFFFFFFu, mk_class_rev(0x0C0330u, 0x00u)));
	CHECK(!is_xhci_pci(0x1234FFFFu, mk_class_rev(0x0C0330u, 0x00u)));
	CHECK(!is_xhci_pci(0x12340000u, mk_class_rev(0x0C0330u, 0x00u)));
	CHECK(!is_xhci_pci(mk_vid_did(0x8086u, 0x7F6Eu), 0xFFFFFFFFu));

	// PORTSC wake clear: clears WCE/WDE/WOE (25..27), preserves PP (9)/PIC (15:14)/PLS (8:5)/RO,
	// and writes 0 to PED (1), PR (4), LWS (16), RW1CS (17..23), and WPR (31).
	{
		const uint32_t armed = (1u << 0) | (1u << 1) | (1u << 4) | (3u << 5) | (1u << 9) |
		                       (4u << 10) | (2u << 14) | (1u << 16) | (0x7Fu << 17) |
		                       kPortscWakeMask | (1u << 31);
		CHECK(portsc_has_wake(armed));
		const uint32_t wr = portsc_clear_wake(armed);
		CHECK((wr & kPortscWakeMask) == 0u);  // WCE/WDE/WOE cleared
		CHECK((wr & (1u << 1)) == 0u);        // PED not written 1
		CHECK((wr & (1u << 4)) == 0u);        // PR not written 1
		CHECK((wr & (1u << 16)) == 0u);       // LWS not written 1
		CHECK((wr & (0x7Fu << 17)) == 0u);    // RW1CS change bits not written 1
		CHECK((wr & (1u << 31)) == 0u);       // WPR not written 1
		CHECK((wr & (1u << 9)) != 0u);        // PP preserved
		CHECK(((wr >> 14) & 3u) == 2u);       // PIC preserved
		CHECK(((wr >> 5) & 0xFu) == 3u);      // PLS preserved (inactive since LWS=0)
		CHECK((wr & (1u << 0)) != 0u);        // CCS RO bit preserved
		CHECK(((wr >> 10) & 0xFu) == 4u);     // Speed RO bits preserved
	}
	CHECK(!portsc_has_wake(0x00000203u));     // No wake bits set
	CHECK(!portsc_has_wake(0xFFFFFFFFu));     // Unreadable / D3hot register

	// PM capability offset guard (no UInt8 overflow on off + 4) and D0 state check.
	CHECK(!pm_cap_off_valid(0x00u));
	CHECK(!pm_cap_off_valid(0x3Fu));
	CHECK(pm_cap_off_valid(0x40u));
	CHECK(pm_cap_off_valid(0x70u));
	CHECK(pm_cap_off_valid(0xF8u));
	CHECK(!pm_cap_off_valid(0xF9u));
	CHECK(!pm_cap_off_valid(0xFCu));
	CHECK(!pm_cap_off_valid(0xFFu));

	CHECK(pmcsr_is_d0(0x0000u));
	CHECK(pmcsr_is_d0(0x0008u));
	CHECK(pmcsr_is_d0(0x0108u));
	CHECK(!pmcsr_is_d0(0x0001u));             // D1
	CHECK(!pmcsr_is_d0(0x0002u));             // D2
	CHECK(!pmcsr_is_d0(0x0003u));             // D3hot
	CHECK(!pmcsr_is_d0(0x810Bu));             // D3hot + PME_En + PME_Status
	CHECK(!pmcsr_is_d0(0xFFFFu));             // Unreadable

	// PORTSC S5 quiesce: clears WCE/WDE/WOE (25..27 -> 0), W1C-clears latched
	// RW1CS change bits (17..23 -> write 1 only if set), preserves PP/PIC/PLS/RO,
	// and writes 0 to PED (1), PR (4), LWS (16), and WPR (31).
	{
		const uint32_t armed = (1u << 0) | (1u << 1) | (1u << 4) | (3u << 5) | (1u << 9) |
		                       (4u << 10) | (2u << 14) | (1u << 16) | (0x55u << 17) |
		                       kPortscWakeMask | (1u << 31);
		CHECK(portsc_needs_quiesce(armed));
		const uint32_t qv = portsc_quiesce_value(armed);
		CHECK((qv & kPortscWakeMask) == 0u);              // WCE/WDE/WOE cleared
		CHECK((qv & kPortscChangeMask) == (0x55u << 17)); // Only set change bits W1C-cleared
		CHECK((qv & (1u << 1)) == 0u);                    // PED not written 1
		CHECK((qv & (1u << 4)) == 0u);                    // PR not written 1
		CHECK((qv & (1u << 16)) == 0u);                   // LWS not written 1
		CHECK((qv & (1u << 31)) == 0u);                   // WPR not written 1
		CHECK((qv & (1u << 9)) != 0u);                    // PP preserved
		CHECK(portsc_needs_quiesce((1u << 9) | (1u << 17))); // CSC alone triggers quiesce
		CHECK(!portsc_needs_quiesce(0x00000203u));        // Clean port
		CHECK(!portsc_needs_quiesce(0xFFFFFFFFu));        // Unreadable
	}

	// PMCSR PME_En / PME_Status clear and D3hot <-> D0 transitions.
	CHECK(!pmcsr_needs_clear(0x0008u));       // D0, No_Soft_Reset, PME off
	CHECK(!pmcsr_needs_clear(0xFFFFu));       // Unreadable
	CHECK(pmcsr_needs_clear(0x0108u));        // PME_En set in D0
	CHECK(pmcsr_clear_pme(0x0108u) == 0x8008u);
	CHECK(pmcsr_needs_clear(0x810Bu));        // PME_En + PME_Status set in D3hot
	CHECK(pmcsr_clear_pme(0x810Bu) == 0x800Bu); // Preserves D3hot (bits 1:0) + No_Soft_Reset (bit 3)
	CHECK(pmcsr_needs_clear(0x8003u));        // PME_Status only
	CHECK(pmcsr_clear_pme(0x8003u) == 0x8003u); // Writes 1 to RW1C PME_Status

	CHECK(pmcsr_to_d0_clear_pme(0x810Bu) == 0x8008u);    // D3hot+PME -> D0, PME off, W1C PME_Status, keep NSR
	CHECK(pmcsr_to_d3hot_clear_pme(0x0108u) == 0x800Bu); // D0+PME -> D3hot, PME off, W1C PME_Status, keep NSR
	CHECK(pmcsr_to_d3hot_clear_pme(0x0008u) == 0x800Bu); // D0 clean -> D3hot, W1C PME_Status, keep NSR
	CHECK(pmcsr_needs_d3hot_or_clear(0x0008u));          // In D0 -> needs D3hot
	CHECK(pmcsr_needs_d3hot_or_clear(0x010Bu));          // In D3hot with PME_En -> needs clear
	CHECK(pmcsr_needs_d3hot_or_clear(0x800Bu));          // In D3hot with PME_Status -> needs clear
	CHECK(!pmcsr_needs_d3hot_or_clear(0x000Bu));         // Already D3hot with PME off and clear
	CHECK(!pmcsr_needs_d3hot_or_clear(0xFFFFu));         // Unreadable

	// PCI PM 1.2 §3.2.4 No_Soft_Reset & BAR0 validation across D3hot -> D0:
	// Never enable PCI_COMMAND.MEM or access MMIO if No_Soft_Reset == 0 or BAR0 was lost/mismatched.
	CHECK(pmcsr_has_no_soft_reset(0x0008u));
	CHECK(pmcsr_has_no_soft_reset(0x810Bu));             // D3hot + NSR=1 + PME_En + PME_Status
	CHECK(!pmcsr_has_no_soft_reset(0x0003u));            // D3hot + NSR=0 (internal soft-reset on D0!)
	CHECK(!pmcsr_has_no_soft_reset(0x8103u));            // D3hot + NSR=0 + PME_En + PME_Status
	CHECK(!pmcsr_has_no_soft_reset(0xFFFFu));

	// BAR0 32-bit, 64-bit, I/O, unprogrammed, and unreadable decoding.
	CHECK(!bar0_is_64bit(0xFE400000u));
	CHECK(bar0_is_64bit(0x82000004u));
	CHECK(!bar0_is_64bit(0x0000E001u));                  // I/O BAR
	CHECK(!bar0_is_64bit(0xFFFFFFFFu));
	CHECK(bar0_phys_base(0xFE400000u, 0x00000000u) == 0xFE400000ull);
	CHECK(bar0_phys_base(0x82000004u, 0x00000060u) == 0x0000006082000000ull);
	CHECK(bar0_phys_base(0x00000004u, 0x00000000u) == 0ull); // Zeroed 64-bit BAR0
	CHECK(bar0_phys_base(0x00000000u, 0x00000000u) == 0ull); // Zeroed 32-bit BAR0
	CHECK(bar0_phys_base(0x0000E001u, 0x00000000u) == 0ull); // I/O BAR rejected
	CHECK(bar0_phys_base(0xFE400002u, 0x00000000u) == 0ull); // Reserved type 01b rejected
	CHECK(bar0_phys_base(0xFFFFFFFFu, 0xFFFFFFFFu) == 0ull); // Unreadable config rejected
	CHECK(bar0_phys_base(0x82000004u, 0xFFFFFFFFu) == 0ull); // Unreadable upper 64-bit BAR1 rejected

	// Valid D3hot -> D0 wake with No_Soft_Reset == 1 and intact 64-bit BAR0 allows MMIO quiesce.
	constexpr uint64_t kZ890XhciPhys = 0x0000006082000000ull;
	CHECK(d0_wake_mmio_ok(0x810Bu, 0x0008u, 0x82000004u, 0x00000060u, 0x82000004u, 0x00000060u, kZ890XhciPhys));
	// No_Soft_Reset == 0 MUST skip MMIO even if BAR0 happens to match, and especially if BAR0 zeroed!
	CHECK(!d0_wake_mmio_ok(0x8103u, 0x0000u, 0x82000004u, 0x00000060u, 0x82000004u, 0x00000060u, kZ890XhciPhys));
	CHECK(!d0_wake_mmio_ok(0x8103u, 0x0000u, 0x82000004u, 0x00000060u, 0x00000004u, 0x00000000u, kZ890XhciPhys));
	// Even if No_Soft_Reset == 1, a zeroed or drifted post-wake BAR0 MUST refuse MMIO and flag restore.
	CHECK(!d0_wake_mmio_ok(0x810Bu, 0x0008u, 0x82000004u, 0x00000060u, 0x00000004u, 0x00000000u, kZ890XhciPhys));
	CHECK(bar0_needs_restore(0x82000004u, 0x00000060u, 0x00000004u, 0x00000000u, kZ890XhciPhys));
	CHECK(!bar0_needs_restore(0x82000004u, 0x00000060u, 0x82000004u, 0x00000060u, kZ890XhciPhys));
	// Failed D0 transition (still D3hot) MUST refuse MMIO.
	CHECK(!d0_wake_mmio_ok(0x810Bu, 0x000Bu, 0x82000004u, 0x00000060u, 0x82000004u, 0x00000060u, kZ890XhciPhys));
	// Direct D0 check rejects zero or mismatched BAR0.
	CHECK(d0_direct_mmio_ok(true, 0x0008u, 0x82000004u, 0x00000060u, kZ890XhciPhys));
	CHECK(!d0_direct_mmio_ok(true, 0x0008u, 0x00000004u, 0x00000000u, kZ890XhciPhys));
	CHECK(!d0_direct_mmio_ok(true, 0x000Bu, 0x82000004u, 0x00000060u, kZ890XhciPhys));

	// Entering D3hot clears both BME and MSE; non-PM device clears BME only.
	CHECK(cmd_quiesced_for_d3(0x0146u, true) == 0x0140u);
	CHECK(cmd_quiesced_for_d3(0x0146u, false) == 0x0142u);
	CHECK(pmcsr_to_d3hot_clear_pme(0x0000u) == 0x8003u); // NSR=0 controller returns to D3hot with PME_En=0 & PME_Status W1C

	// Source wiring: Navi48Bringup.cpp (including Navi48BringupUsbQuiesce.inc) uses generic PCI class
	// 0x0C0330 matching and PORTSC/PMCSR/No_Soft_Reset BAR0 helpers instead of the old AMD-only 0x1022 whitelist.
	const std::string src = n48test::source_with_parts("src/Navi48Bringup.cpp");
	CHECK(!src.empty());
	CHECK(src.find("n48xhci::is_xhci_pci(") != std::string::npos);
	CHECK(src.find("n48xhci::portsc_quiesce_value(") != std::string::npos);
	CHECK(src.find("n48xhci::pmcsr_to_d3hot_clear_pme(") != std::string::npos);
	CHECK(src.find("n48xhci::d0_wake_mmio_ok(") != std::string::npos);
	CHECK(src.find("n48xhci::bar0_needs_restore(") != std::string::npos);
	CHECK(src.find("n48_is_cpu_xhci") == std::string::npos);

	std::printf(gFails ? "xhci_quiesce_test: %d FAILED\n" : "xhci_quiesce_test: all passed\n", gFails);
	return gFails ? 1 : 0;
}
