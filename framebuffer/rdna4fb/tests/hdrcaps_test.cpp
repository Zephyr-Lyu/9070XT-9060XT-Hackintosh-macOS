// host test: c++ -std=c++17 -I src tests/hdrcaps_test.cpp && ./a.out
#include "hdrcaps.hpp"
#include "edidmonitor.hpp"
#include <cstdio>
#include <cstring>
#include <cstdlib>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)
static size_t hex(const char *h, uint8_t *o) { size_t n = std::strlen(h) / 2; for (size_t i = 0; i < n; ++i) { unsigned v; std::sscanf(h + 2*i, "%2x", &v); o[i] = (uint8_t)v; } return n; }
int main() {
	// second monitor (GB-2717FF): full 256-byte EDID with colorimetry + HDR static metadata (as macOS gets it today)
	uint8_t g[256]; size_t gn = hex("00ffffffffffff0034817002010000000b210104b53c2278bb7a01b34a35b8250e5054a5cb008180818f9500a9c0b300010101010101023a801871382d40582c450055502100001a000000ff000a202020202020202020202020000000fd0c30a5f5f53c010a202020202020000000fc0047422d3237313746460a202020018e020330f14a010312130414051f904023090707830100006d1a0000020b30a5000460005900e305e000e6060701606000cf7080a070384d403020350055502100001e4b808078703826401820350055502100001e4c9880a070383840302c350055502100001a0000000000000000000000000000000000000000000000000047", g); CHECK(gn == 256);
	rdna4hdr::Sink s = rdna4hdr::parse(g, gn);
	CHECK(s.hdr && s.pq && !s.hlg && s.eotf == 0x07 && s.metadata == 0x01 && s.maxLum == 0x60 && s.maxAvg == 0x60);
	CHECK(s.colorimetry && s.colorimetry1 == 0xe0 && s.bt2020rgb);
	CHECK(rdna4hdr::offered(s));
	CHECK(rdna4hdr::max_nits(0x60) == 400);
	uint8_t base[128]; CHECK(rdna4_edid_base_only(g, gn, base));
	uint8_t v[256]; CHECK(rdna4hdr::edid_view(base, s, v));
	CHECK(rdna4hdr::block_ok(v) && rdna4hdr::block_ok(v + 128) && v[126] == 1);
	CHECK(v[128] == 2 && v[129] == 3 && v[131] == 0 && v[130] == 4 + 4 + 7);
	CHECK(std::memcmp(v + 132, "\xe3\x05\xe0\x00", 4) == 0 && std::memcmp(v + 136, "\xe6\x06\x07\x01\x60\x60\x00", 7) == 0);
	for (unsigned i = 143; i < 255; ++i) CHECK(v[i] == 0);
	for (unsigned i = 0; i < 126; ++i) CHECK(v[i] == g[i]);      // identity, size, timings of the base block untouched
	// the view parses back to the same HDR facts, and has no short video descriptors
	rdna4hdr::Sink s2 = rdna4hdr::parse(v, 256); CHECK(s2.hdr && s2.pq && s2.colorimetry && s2.maxLum == 0x60);
	{ unsigned blocks = 0; for (unsigned i = 4; i < v[130]; ) { CHECK((v[128 + i] >> 5) == 7); i += 1 + (v[128 + i] & 31); ++blocks; } CHECK(blocks == 2); }
	// main monitor (XG27UCS) base block alone: no extension in the cache given -> not offered, view refused
	uint8_t xg[128]; size_t xn = hex("00ffffffffffff0006b354270101010128210104b53c22783baea0ac5240b1240e5054254a0081c081408180a940d1c00101010101014dd000a0f0703e803020350055502100001a000000fd0c30a07d7da0010a202020202020000000fc00584732375543530a2020202020000000ff0053354c4d54463139393831300a029c", xg); CHECK(xn == 128);
	rdna4hdr::Sink sx = rdna4hdr::parse(xg, xn); CHECK(!sx.hdr && !rdna4hdr::offered(sx));
	uint8_t vx[256]; CHECK(!rdna4hdr::edid_view(xg, sx, vx));
	// HDR block without PQ -> not offered
	uint8_t n[256]; std::memcpy(n, g, 256); n[128 + 4 + 4 + 6 - 4] = 0x03;  // EOTF byte: SDR + HDR gamma only
	unsigned sum = 0; for (int i = 0; i < 127; ++i) sum += n[128 + i]; n[255] = (uint8_t)(0x100 - (sum & 0xff));
	rdna4hdr::Sink sn = rdna4hdr::parse(n, 256);
	// (the HDR block's position in the original EDID differs from the view; find the EOTF byte properly)
	{
		uint8_t m[256]; std::memcpy(m, g, 256); uint8_t *x = m + 128; unsigned i = 4;
		while (i < x[2]) { unsigned t = x[i] >> 5, l = x[i] & 31; if (t == 7 && x[i+1] == 6) { x[i+2] = 0x03; break; } i += 1 + l; }
		sum = 0; for (int k = 0; k < 127; ++k) sum += x[k]; x[127] = (uint8_t)(0x100 - (sum & 0xff));
		rdna4hdr::Sink sm = rdna4hdr::parse(m, 256); CHECK(sm.hdr && !sm.pq && !rdna4hdr::offered(sm));
	}
	(void)sn;
	// bad checksum in the extension -> ignored
	{ uint8_t m[256]; std::memcpy(m, g, 256); m[255] ^= 1; CHECK(!rdna4hdr::parse(m, 256).hdr); }
	// short / odd lengths
	CHECK(!rdna4hdr::parse(g, 128).hdr && !rdna4hdr::parse(g, 200).hdr && !rdna4hdr::parse(nullptr, 256).hdr);
	// twins and timings
	CHECK(rdna4hdr::is_twin(0x121) && rdna4hdr::base_id(0x121) == 0x21 && !rdna4hdr::is_twin(0x31));
	rdna4hdr::Timing t{};
	CHECK(rdna4hdr::timing(1, &t) && t.khz == 533250 && t.hTotal == 4000 && t.vTotal == 2222);
	CHECK(rdna4hdr::timing(2, &t) && t.khz == 1404370 && t.hTotal == 3936);
	CHECK(rdna4hdr::timing(3, &t) && rdna4hdr::timing(4, &t) && !rdna4hdr::timing(5, &t) && !rdna4hdr::timing(0, &t));
	// refresh from the timings: 60.000, 120.0, 143.85, 160.0 Hz
	const unsigned ids[4] = {1, 3, 4, 2}; const unsigned want[4] = {59996, 120004, 143851, 160000};
	for (int k = 0; k < 4; ++k) { rdna4hdr::timing(ids[k], &t); unsigned mhz = (unsigned)((uint64_t)t.khz * 1000000ull / ((uint64_t)t.hTotal * t.vTotal)); CHECK(mhz + 60 >= want[k] && mhz <= want[k] + 60); }
	std::printf(fails ? "hdrcaps: %d FAILED\n" : "hdrcaps: all passed%.0d\n", fails);
	return fails != 0;
}
