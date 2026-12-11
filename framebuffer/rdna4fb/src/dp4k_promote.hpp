#pragma once
#include <stdint.h>
#include <stddef.h>
#include "edidaux.hpp"
#include "dpcdaux.hpp"

// Pure DPCD and connector-lit qualification helpers for single-monitor 4K boot console promote
// in RDNA4FB (gated on opt-in boot-arg `navi48-dp4k >= 1`, never on safe boot).
// Keeping this logic outside framebuffer.cpp preserves its line ceiling and enables host testing.
namespace rdna4dp4k {

// DCN 4.1.0 segment 2 register offsets for DP connectors 0..2 (matching Navi48Bringup's n48port:
// kDigBeEn0 = 0x20bd, stride kEncStride = 0x124; kHpdStatus0 = 0x175a, stride 8).
constexpr uint32_t kBeEnCntl[3] = { 0x20bdu, 0x21e1u, 0x2305u };
constexpr uint32_t kHpdStatus[3] = { 0x175au, 0x1762u, 0x176au };
static_assert(kBeEnCntl[0] == 0x20bdu && kBeEnCntl[1] - kBeEnCntl[0] == 0x124u && kBeEnCntl[2] - kBeEnCntl[1] == 0x124u, "DCN 4.1.0 DIG BE enable stride");
static_assert(kHpdStatus[0] == 0x175au && kHpdStatus[1] - kHpdStatus[0] == 8u && kHpdStatus[2] - kHpdStatus[1] == 8u, "DCN 4.1.0 HPD status stride");

constexpr uint64_t kConsole4kBytes = 3840ull * 2160ull * 4ull;
constexpr uint64_t kCursorBytes = 64ull * 1024ull;
constexpr uint64_t kMinBar0Bytes = 512ull * 1024ull * 1024ull;

constexpr bool vram_base_safe(uint64_t fbOff, uint64_t bar0Len, bool haveVramBase, uint64_t vramBase) {
	if (bar0Len < kMinBar0Bytes || fbOff > bar0Len) return false;
	const uint64_t need = kConsole4kBytes + kCursorBytes;
	if (need > bar0Len - fbOff) return false;
	return !haveVramBase || vramBase >= fbOff + need;
}

inline bool boot_connector_lit(uint8_t inst, uint32_t beEn, uint32_t hpdStatus) {
	if (inst >= 3u) return false;
	if (beEn == 0xFFFFFFFFu || hpdStatus == 0xFFFFFFFFu) return false;
	return (beEn & 1u) != 0u && (hpdStatus & 2u) != 0u;
}

// Pure DPCD check matching Navi48Bringup's DP 1.4 HBR3 + FEC + DSC 1.2 8-slice requirement.
inline bool dpcd_4k_dsc_ok(const uint8_t base[16], const uint8_t ext[16], bool hasExt,
                           const uint8_t dsc[16], const uint8_t fec[1]) {
	if (!base || !dsc || !fec) return false;
	const bool extBit = (base[0x0e] & 0x80u) != 0u;
	if (extBit && (!hasExt || !ext)) return false;
	const uint8_t *c = (extBit && hasExt && ext) ? ext : base;
	// DP 1.4+, HBR3 (0x1e)+, 4 lanes, Enhanced Frame, TPS4, 0.5% downspread
	if (c[0] < 0x14u || c[1] < 0x1eu || (c[2] & 0x1fu) < 4u) return false;
	if ((c[2] & 0x80u) == 0u || (c[3] & 0x80u) == 0u || (c[3] & 0x01u) == 0u) return false;
	// FEC capable (DPCD 0x90 bit 0)
	if ((fec[0] & 0x01u) == 0u) return false;
	// DSC 1.2+, RGB + 8/10 bpc, 8 slices per line, slice width >= 480, linebuf depth >= 13
	if ((dsc[0] & 0x01u) == 0u) return false;
	const unsigned major = dsc[1] & 0x0fu, minor = dsc[1] >> 4;
	if (major != 1u || minor < 2u) return false;
	if ((dsc[4] & 0x20u) == 0u) return false; // 8 slices
	if ((dsc[9] & 0x01u) == 0u || (dsc[10] & 0x06u) == 0u) return false;
	if (unsigned(dsc[12]) * 320u < 480u) return false;
	const unsigned depthCode = dsc[5] & 0x0fu;
	if (depthCode > 8u) return false;
	const unsigned lineDepth = depthCode == 8u ? 8u : depthCode + 9u;
	if (lineDepth < 13u) return false;
	return true;
}

// Read DPCD 0x000, optional 0x2200, 0x060, 0x090 over EdidAux::Transport and check dpcd_4k_dsc_ok.
inline bool probe_dpcd_4k_dsc(const EdidAux::Transport &io, const uint8_t *edidBase) {
	DpcdAux::Snapshot raw{};
	uint32_t failedAddr = 0u;
	if (DpcdAux::collect(io, edidBase, raw, failedAddr) != DpcdAux::Status::Ok) return false;
	return dpcd_4k_dsc_ok(raw.receiver, raw.hasExtended ? raw.extendedReceiver : nullptr,
	                      raw.hasExtended, raw.dsc, raw.fec);
}

} // namespace rdna4dp4k
