// RDNA4FB 0.0.27 (HDR stage 1): what the monitor's EDID says about HDR, the EDID macOS gets when HDR is offered, the HDR10
// "twin" mode ids and the descriptive timings of the driver's modes. Pure; host-tested (tests/hdrcaps_test.cpp).
//
// Rule (user, 24 Nov 2026): HDR is keyed on the MONITOR, never on the card. It is offered only when an EDID CTA-861 extension
// carries an HDR Static Metadata Data Block (extended tag 6) whose EOTF byte has the SMPTE ST 2084 (PQ) bit.
//
// What macOS needs (CoreDisplay 26.7.3, read from its code): Display::SupportsHDRMode is true when
//   (a) the EDID parse (LookExtensions) found the HDR static metadata block with the ST 2084 bit,
//   (b) the framebuffer's IOFBTimingRange (IODisplayTimingRangeV2) has kIORangeDynamicRangeHDR10 in supportedDynamicRangeModes,
//   (c) FindIOModeIDForIODynamicRange finds, for the current mode, ANOTHER mode whose detailed timing (getTimingInfoForDisplayMode)
//       is equal and whose dynamicRange is HDR10.
// So every published driver mode gets an HDR10 twin: the same mode id with kHdrTwinBit set. Selecting a twin changes nothing on
// the link in stage 1; it is only recorded (the HDR signal itself is stage 3).
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace rdna4hdr {

// ---- the switch (NVRAM / boot-arg rdna4-hdr, a decimal bit mask; absent or 0 = everything off = 0.0.26 behaviour) ----------
constexpr uint32_t kSwEdid    = 1u;    // macOS gets base block + a CTA block holding ONLY the colorimetry + HDR static metadata blocks
constexpr uint32_t kSwRange   = 2u;    // IOFBTimingRange published (SDR + HDR10); OS-programmed detailed timings are refused
constexpr uint32_t kSwTiming  = 4u;    // getTimingInfoForDisplayMode answers with a detailed timing per driver mode
constexpr uint32_t kSwTwins   = 8u;    // an HDR10 twin of every driver mode (needs kSwTiming)
constexpr uint32_t kSwConnect = 16u;   // connection attributes ' bpc', '\0grd', 'colr' answered
constexpr uint32_t kSwSignal  = 32u;   // 0.0.28: the bring-up kext sends the HDR static metadata packet while macOS selects an HDR10 mode
constexpr uint32_t kSwVsc     = 64u;   // 0.0.29: with the signal, the VSC SDP (RGB, BT.2020) when the sink lists it (DPCD 0x2210 bit 3)
constexpr uint32_t kSw10Bit   = 128u;  // 0.0.30: the bring-up kext lists ARGB2101010 for the DP desktop (the 10-bit scanout path, kernel 0.0.996 + Metal 225)
constexpr uint32_t kSwAll     = 255u;
constexpr uint32_t kSwDefault = 127u;  // 0.0.31: what an absent switch means on the card the other defaults apply to (everything but the 10-bit desktop)

// ---- EDID ------------------------------------------------------------------------------------------------------------------
struct Sink {
	bool     hdr;            // HDR static metadata block present
	bool     pq;             // EOTF byte bit 2: SMPTE ST 2084
	bool     hlg;            // EOTF byte bit 3
	uint8_t  eotf;           // the EOTF byte
	uint8_t  metadata;       // the static metadata descriptor byte (bit 0 = type 1)
	uint8_t  maxLum, maxAvg, minLum;   // coded values (0 = not given)
	bool     colorimetry;    // colorimetry data block present
	uint8_t  colorimetry1, colorimetry2;
	bool     bt2020rgb;      // colorimetry byte 1 bit 7
	uint8_t  hdrBlock[32];   // the raw HDR static metadata data block (header byte included)
	uint8_t  hdrLen;
	uint8_t  colBlock[32];   // the raw colorimetry data block (header byte included)
	uint8_t  colLen;
};

inline bool block_ok(const uint8_t *b) {
	unsigned sum = 0;
	for (unsigned i = 0; i < 128; ++i) sum += b[i];
	return (sum & 0xffu) == 0;
}

// Walks every CTA-861 extension block (tag 0x02, revision >= 3) of a cached EDID. Bad checksums are skipped.
inline Sink parse(const uint8_t *e, size_t length) {
	Sink s{};
	if (!e || length < 256 || (length % 128)) return s;
	const size_t blocks = length / 128;
	for (size_t b = 1; b < blocks; ++b) {
		const uint8_t *x = e + b * 128;
		if (x[0] != 0x02 || x[1] < 3 || !block_ok(x)) continue;
		const unsigned end = x[2];
		if (end < 4 || end > 127) continue;
		unsigned i = 4;
		while (i < end) {
			const unsigned tag = x[i] >> 5, len = x[i] & 31u;
			if (i + 1 + len > end) break;
			if (tag == 7 && len >= 1) {
				const uint8_t ext = x[i + 1];
				if (ext == 6 && len >= 2 && !s.hdr) {
					s.hdr = true; s.eotf = x[i + 2]; s.pq = (s.eotf & 4u) != 0; s.hlg = (s.eotf & 8u) != 0;
					s.metadata = len >= 3 ? x[i + 3] : 0;
					s.maxLum = len >= 4 ? x[i + 4] : 0; s.maxAvg = len >= 5 ? x[i + 5] : 0; s.minLum = len >= 6 ? x[i + 6] : 0;
					s.hdrLen = static_cast<uint8_t>(len + 1);
					for (unsigned k = 0; k <= len; ++k) s.hdrBlock[k] = x[i + k];
				} else if (ext == 5 && len >= 3 && !s.colorimetry) {
					s.colorimetry = true; s.colorimetry1 = x[i + 2]; s.colorimetry2 = x[i + 3];
					s.bt2020rgb = (s.colorimetry1 & 0x80u) != 0;
					s.colLen = static_cast<uint8_t>(len + 1);
					for (unsigned k = 0; k <= len; ++k) s.colBlock[k] = x[i + k];
				}
			}
			i += 1 + len;
		}
	}
	return s;
}

// HDR is offered for this monitor.
inline bool offered(const Sink &s) { return s.hdr && s.pq; }

// The EDID macOS gets when HDR is offered: `base` (a valid 128-byte base block, normally rdna4_edid_base_only's output) with the
// extension count 1, followed by ONE CTA-861 block that holds only the colorimetry and HDR static metadata data blocks. No short
// video descriptors (they make macOS flag the monitor as a television, edidmonitor.hpp), no detailed timings, no audio/YCbCr flags.
// false = not offered (the caller serves the base block alone, as 0.0.26).
inline bool edid_view(const uint8_t base[128], const Sink &s, uint8_t out[256]) {
	if (!base || !out || !offered(s) || !block_ok(base)) return false;
	for (unsigned i = 0; i < 128; ++i) out[i] = base[i];
	out[126] = 1;
	unsigned sum = 0;
	for (unsigned i = 0; i < 127; ++i) sum += out[i];
	out[127] = static_cast<uint8_t>((0x100u - (sum & 0xffu)) & 0xffu);
	uint8_t *x = out + 128;
	for (unsigned i = 0; i < 128; ++i) x[i] = 0;
	x[0] = 0x02; x[1] = 0x03; x[3] = 0x00;
	unsigned p = 4;
	if (s.colorimetry) for (unsigned k = 0; k < s.colLen; ++k) x[p++] = s.colBlock[k];
	for (unsigned k = 0; k < s.hdrLen; ++k) x[p++] = s.hdrBlock[k];
	x[2] = static_cast<uint8_t>(p);   // no detailed timings follow
	sum = 0;
	for (unsigned i = 0; i < 127; ++i) sum += x[i];
	x[127] = static_cast<uint8_t>((0x100u - (sum & 0xffu)) & 0xffu);
	return true;
}

// Coded luminance -> cd/m2 (CTA-861.3): max = 50 * 2^(cv/32); min = max * (cv/255)^2 / 100. Integers, for the log only.
inline uint32_t max_nits(uint8_t cv) {
	if (!cv) return 0;
	// 2^(cv/32) = 2^(cv>>5) * 2^((cv&31)/32); the fractional table in 1/1000.
	static const uint16_t frac[32] = { 1000, 1022, 1044, 1067, 1091, 1114, 1139, 1164, 1189, 1215, 1242, 1269, 1297, 1325, 1354, 1384,
	                                   1414, 1445, 1477, 1509, 1542, 1576, 1610, 1646, 1682, 1719, 1756, 1795, 1834, 1874, 1915, 1957 };
	return static_cast<uint32_t>((50ull * (1ull << (cv >> 5)) * frac[cv & 31u]) / 1000ull);
}

// ---- modes -----------------------------------------------------------------------------------------------------------------
constexpr uint32_t kHdrTwinBit = 0x100u;   // above the rate (low 4 bits) and size (<< 4) fields of modelist.hpp
inline bool is_twin(uint32_t id) { return (id & kHdrTwinBit) != 0; }
inline uint32_t base_id(uint32_t id) { return id & ~kHdrTwinBit; }

// The wire timings of the driver's rates (rate id of modelist.hpp: 1 = 60, 2 = 160, 3 = 120, 4 = 144), from the kernel's stream
// targets (drv/kernel/dcn41/dcn41_dp*_stream_target.h; 60 Hz = the firmware's 4000 x 2222 at 533250 kHz). Descriptive only: the
// driver never programs a timing macOS hands back.
struct Timing { uint32_t khz; uint16_t hTotal, vTotal, hFront, hSync, vFront, vSync; };
inline bool timing(uint32_t rateId, Timing *t) {
	if (!t) return false;
	switch (rateId) {
		case 1u: *t = Timing{  533250u, 4000u, 2222u, 48u, 32u, 3u, 5u }; return true;
		case 3u: *t = Timing{ 1097750u, 4000u, 2287u, 48u, 32u, 3u, 5u }; return true;
		case 4u: *t = Timing{ 1277400u, 4000u, 2220u, 48u, 32u, 3u, 5u }; return true;
		case 2u: *t = Timing{ 1404370u, 3936u, 2230u,  8u, 32u, 3u, 5u }; return true;
		default: return false;
	}
}

} // namespace rdna4hdr
