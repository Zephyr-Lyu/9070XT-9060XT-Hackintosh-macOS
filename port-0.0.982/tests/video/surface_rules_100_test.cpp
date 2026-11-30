// host test (kernel 0.1.0): which N48V_OUT_SURFACE requests the kernel accepts, and the bytes it wires (amd/vcn_service_pure.h).
#include <cstdio>
#include <cstring>
#include "vcn_service_pure.h"
using namespace n48vcn48;
static int fails;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL %d: %s\n", __LINE__, #x); fails++; } } while (0)
static n48v_create cfg(uint32_t codec, uint32_t w, uint32_t h, uint32_t profile) { n48v_create c{}; c.version = 1; c.codec = codec; c.width = w; c.height = h; c.profile = profile; c.max_dpb = codec == N48V_CODEC_VP9 ? N48V_VP9_SLOTS : 6; return c; }
static n48v_decode dec(uint64_t va, uint32_t pitch, uint32_t chroma, uint32_t r) { n48v_decode d{}; d.output_offset = va; d.output_pitch = pitch; d.output_chroma_offset = chroma; d.reserved = r; return d; }
int main() {
 const auto c4k = cfg(N48V_CODEC_VP9, 3840, 2160, 0), c4k10 = cfg(N48V_CODEC_VP9, 3840, 2160, 2), c1080 = cfg(N48V_CODEC_HEVC, 1920, 1080, 1), c1080x = cfg(N48V_CODEC_HEVC, 1920, 1080, 2);
 const auto c1440x = cfg(N48V_CODEC_VP9, 2560, 1440, 2), h264 = cfg(1, 1920, 1080, 100);
 const uint64_t B = 0x111800000ull;   // an IOSurface base as seen on the card; the luma plane starts 32 bytes in
 // reserved bits: surface only with the view, plane offsets only with surface
 CHECK(reservedValid(0) && reservedValid(1) && reservedValid(3) && reservedValid(5) && reservedValid(7) && reservedValid(13) && reservedValid(15));
 CHECK(!reservedValid(4) && !reservedValid(6) && !reservedValid(8) && !reservedValid(9) && !reservedValid(12) && !reservedValid(16));
 // the surfaces measured on the card (24 Nov 2026): 1080p 8-bit, 1080p 10-bit, 1440p 10-bit, and the 4K ones by the same rule
 { auto d = dec(B + 32, 1920, 1920 * 1088, 5); CHECK(surfaceValid(c1080, d)); CHECK(surfaceValid(h264, d)); CHECK(surfaceLumaOff(d) == 32);
   CHECK(surfaceBytes(c1080, d) == ((32ull + 1920ull * 1088 + 1920ull * 544 + 4095) & ~4095ull)); CHECK(surfaceBytes(c1080, d) <= ((3136352ull + 4095) & ~4095ull)); }
 { auto d = dec(B + 32, 3840, 3840 * 1088, 5); CHECK(surfaceValid(c1080x, d)); CHECK(surfaceBytes(c1080x, d) <= ((6268352ull + 4095) & ~4095ull)); }
 { auto d = dec(B + 32, 5120, 5120 * 1440, 13); CHECK(surfaceValid(c1440x, d)); CHECK(surfaceBytes(c1440x, d) <= ((11064992ull + 4095) & ~4095ull)); }
 { auto d = dec(B + 32, 3840, 3840 * 2160, 5); CHECK(surfaceValid(c4k, d)); CHECK(!surfaceValid(c4k10, d)); }   // P010 needs two bytes per sample
 { auto d = dec(B + 32, 7680, 7680 * 2160, 5); CHECK(surfaceValid(c4k10, d)); CHECK(surfaceReach(c4k10, d) <= kSurfaceMaxBytes); }
 // a page-aligned luma address is still fine (0.0.999 callers)
 CHECK(surfaceValid(c4k, dec(0x7f0000000000ull, 3840, 3840 * 2160, 5))); CHECK(surfaceLumaOff(dec(0x7f0000000000ull, 3840, 3840 * 2160, 5)) == 0);
 // refused: no view bit, address not a multiple of 16 / null page / kernel half, pitch or plane distance not multiples of 16, pitch too small or too large
 CHECK(!surfaceValid(c1080, dec(B + 32, 1920, 1920 * 1088, 4)));
 CHECK(!surfaceValid(c1080, dec(B + 33, 1920, 1920 * 1088, 5))); CHECK(!surfaceValid(c1080, dec(B + 40, 1920, 1920 * 1088, 5)));
 CHECK(!surfaceValid(c1080, dec(32, 1920, 1920 * 1088, 5))); CHECK(!surfaceValid(c1080, dec(0xffff800000000020ull, 1920, 1920 * 1088, 5)));
 CHECK(!surfaceValid(c1080, dec(B + 32, 1928, 1928 * 1088, 5))); CHECK(!surfaceValid(c1080, dec(B + 32, 1920, 1920 * 1088 + 8, 5)));
 CHECK(!surfaceValid(c1080, dec(B + 32, 1904, 1904 * 1088, 5))); CHECK(!surfaceValid(c4k, dec(B + 32, 16640, 16640 * 2160, 5)));
 // the second plane must start after align(height, 16) rows of the first
 CHECK(!surfaceValid(c1080, dec(B + 32, 1920, 1920 * 1080, 5))); CHECK(surfaceValid(c1080, dec(B + 32, 1920, 1920 * 1088 + 16, 5)));
 // the reach: pitch rounded to 512 (1920 -> 2048), rows to 64 (1080 -> 1088), 96 rows and a page more, from the luma's place in its page
 { auto d = dec(B + 32, 1920, 1920 * 1088, 5); CHECK(surfaceReach(c1080, d) == 32ull + 2048ull * 1088 + 2048ull * 544 + 2048ull * 96 + 4096); }
 { auto d = dec(B + 32, 1088, 1088 * 1920, 5); CHECK(surfaceReach(cfg(N48V_CODEC_VP9, 1080, 1920, 0), d) == 32ull + 1536ull * 1920 + 1536ull * 960 + 1536ull * 96 + 4096); }
 // review 0.1.0 L1: a 10-bit pitch is counted in samples: 640 samples could become 768 = 1536 bytes; the request that fitted a 256-byte rounding exactly is refused
 { auto narrow = cfg(N48V_CODEC_VP9, 640, 2304, 2); CHECK(!surfaceValid(narrow, dec(B, 1280, 31952896u, 5))); CHECK(surfaceValid(narrow, dec(B + 32, 1280, 1280 * 2304, 5))); }
 // the largest picture still fits the 32 MiB window; a plane distance that pushes the reach past it does not
 { auto big = cfg(N48V_CODEC_VP9, 4096, 2304, 2); CHECK(surfaceValid(big, dec(B + 32, 8192, 8192 * 2304, 5)));
   CHECK(!surfaceValid(big, dec(B + 32, 8192, 24u << 20, 5))); CHECK(!surfaceValid(big, dec(B + 32, 16384, 16384u * 2304u, 5))); }
 // native()'s check needs the height only and agrees with the full rule on shape
 { auto d = dec(B + 32, 1920, 1920 * 1088, 5); CHECK(surfaceShape(1080, d)); CHECK(!surfaceShape(0, d)); CHECK(!surfaceShape(1104, d)); }
 // the old output check is untouched without bit 4, and is not used with it
 { auto d = dec(B + 32, 1920, 1920 * 1088, 5); CHECK(outputOrSurfaceValid(c1080, d, 0) == surfaceValid(c1080, d)); }
 std::puts(fails ? "FAIL" : "PASS: surface output rules 0.1.0");
 return fails;
}
