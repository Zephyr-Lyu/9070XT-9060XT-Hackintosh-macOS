// roadmap-4k160 918: the decisions of the ARV watch (AppleHardwareHook.cpp hw_hook_arv_watch_*). Pure. No I/O.
// Why: the APFS boot panic "The global payload bytes pointer is NULL" (14 Nov: 19 reports, uptime 3.17..3.24 s) means the root hash / manifest
// that boot.efi forwards in physical memory were not authenticated on that boot. On a good boot they are authenticated at ~2.97 s and our start
// sees them intact (915). The watch samples the two blobs from our start until kUntilMs and leaves a breadcrumb in NVRAM that survives the panic:
//   * at the first sample: "run" (the watch is running; what the first sample saw) - written once;
//   * at the first change of either blob: "CHANGED" with the uptime, the blob, the first differing offset and the bytes there - written once;
//   * at kUntilMs without a change: the breadcrumb is deleted.
// The next boot publishes what it finds ("Navi48,ArvCrumbPrevious") before it writes its own. After a panic boot:
//   "run ... first sample pinned no"  -> the blobs were already different from the good boots' bytes BEFORE our start (firmware / boot.efi / stale DMA);
//   "CHANGED at N ms"                 -> they changed WHILE this driver started (N says when, the bytes say what wrote);
//   "run ... pinned yes" and no change-> intact until the panic: the authentication itself refused them.
#ifndef N48_ARV_WATCH_PURE_H
#define N48_ARV_WATCH_PURE_H
#include <stdint.h>
#include <stddef.h>
namespace n48arv {
constexpr uint32_t kUntilMs = 8000u, kPeriodMs = 10u, kMaxBlob = 8192u;
// the FNV-1a hashes of the two blobs on the good boots of 14 Nov (macOS 26.7.2 snapshot on this disk); a new OS build changes them: the
// breadcrumb then says "pinned no" on every boot, which is recognisable (and harmless: it is deleted at kUntilMs when nothing changes)
constexpr uint32_t kPinnedRoot = 0x9f47f88fu, kPinnedManifest = 0x97bbf16du;
constexpr const char *kCrumb = "navi48-arvcrumb";
inline uint32_t fnv(const uint8_t *p, uint32_t n) { uint32_t h = 0x811c9dc5u; for (uint32_t i = 0; i < n; ++i) h = (h ^ p[i]) * 0x01000193u; return h; }
// the first differing byte of two blobs of n bytes; n = none
inline uint32_t first_diff(const uint8_t *a, const uint8_t *b, uint32_t n) { for (uint32_t i = 0; i < n; ++i) if (a[i] != b[i]) return i; return n; }
// how many bytes differ (the extent of a write)
inline uint32_t diff_count(const uint8_t *a, const uint8_t *b, uint32_t n) { uint32_t c = 0; for (uint32_t i = 0; i < n; ++i) c += a[i] != b[i]; return c; }
// up to 8 bytes from offset `off` as hex into out (17 chars incl. NUL)
inline void hex8(const uint8_t *p, uint32_t n, uint32_t off, char out[17]) {
    static const char d[] = "0123456789abcdef";
    uint32_t k = 0;
    for (uint32_t i = off; i < n && i < off + 8u; ++i) { out[k++] = d[p[i] >> 4]; out[k++] = d[p[i] & 15u]; }
    out[k] = 0;
}
}   // namespace n48arv
#endif
