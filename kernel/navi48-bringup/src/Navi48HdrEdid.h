// 0.1.154: what a monitor's EDID says about HDR, for the second display's HDR10 rows (the nub) and its HDR static metadata packet.
// The parse is RDNA4FB's (hdrcaps.hpp rdna4hdr::parse / offered / max_nits, the rule of 24 Nov 2026: HDR is keyed on the MONITOR, never on
// the card): an EDID CTA-861 extension carrying an HDR Static Metadata Data Block (extended tag 6) whose EOTF byte has the SMPTE ST 2084 bit.
// Pure, no I/O.
#pragma once
#include <stdint.h>
#include <stddef.h>
namespace n48hdredid {
struct Sink { bool hdr, pq; uint8_t eotf, maxLum, maxAvg, minLum; };
inline bool block_ok(const uint8_t *b) { unsigned sum = 0; for (unsigned i = 0; i < 128; ++i) sum += b[i]; return (sum & 0xffu) == 0; }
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
			if (tag == 7 && len >= 2 && x[i + 1] == 6 && !s.hdr) {
				s.hdr = true; s.eotf = x[i + 2]; s.pq = (s.eotf & 4u) != 0;
				s.maxLum = len >= 4 ? x[i + 4] : 0; s.maxAvg = len >= 5 ? x[i + 5] : 0; s.minLum = len >= 6 ? x[i + 6] : 0;
			}
			i += 1 + len;
		}
	}
	return s;
}
// A DisplayPort monitor (EDID 1.4 video input: digital, interface 5) whose EDID offers HDR10.
inline bool dp_hdr10(const uint8_t *e, size_t length) {
	if (!e || length < 256 || e[0] != 0x00 || e[1] != 0xff || e[7] != 0x00 || !block_ok(e) || (e[20] & 0x8fu) != 0x85u) return false;
	const Sink s = parse(e, length);
	return s.hdr && s.pq;
}
inline uint32_t max_nits(uint8_t cv) {
	if (!cv) return 0;
	static const uint16_t frac[32] = { 1000, 1022, 1044, 1067, 1091, 1114, 1139, 1164, 1189, 1215, 1242, 1269, 1297, 1325, 1354, 1384,
	                                   1414, 1445, 1477, 1509, 1542, 1576, 1610, 1646, 1682, 1719, 1756, 1795, 1834, 1874, 1915, 1957 };
	return static_cast<uint32_t>((50ull * (1ull << (cv >> 5)) * frac[cv & 31u]) / 1000ull);
}
}
