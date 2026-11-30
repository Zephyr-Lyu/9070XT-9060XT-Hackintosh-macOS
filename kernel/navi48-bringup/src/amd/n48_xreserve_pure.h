// roadmap-4k160 881: the SECOND display's scan-out slots get their share of visible VRAM before WindowServer can take it. Pure: no I/O.
//
// 12 Nov 2026, 15:11 boot: the 1080p (instance 1) showed the bring-up fill image (colour bars) for the whole session. The Metal bundle
// acquires an instance's plane lazily, at the first frame that maps to it, and then allocates 3 slots of the instance's size in VISIBLE
// VRAM; it refuses ("FAIL CLOSED / OFF (slot-alloc)") unless the kernel's free figure covers 3 slots + a 32 MiB margin (55 MiB for
// 1920x1080). In every earlier boot of the day that figure was 661 MiB at the acquire; in this one WindowServer's own buffers (the 4K
// draws 6016x3384: 81.6 MB each) came first and 18 MiB were left. A race, whatever the cabling.
// The rule: while an instance's plane is HELD for a macOS display and its scan-out was never acquired, the kernel keeps exactly what
// the bundle will ask for (3 slots + the margin + 1 MiB of slack, 64 KiB multiples) out of the visible pool - taken at a client open,
// the first of which is the native boot's own (the pool holds no client buffer then) - and gives it back at that instance's acquire,
// before the free figure of that very call is computed. Nothing else changes: the bundle still allocates its own slots.
#ifndef N48_XRESERVE_PURE_H
#define N48_XRESERVE_PURE_H
#include <stdint.h>
namespace n48xres {
constexpr uint32_t kSlots = 3u;                                   // N48DF_MAX_SLOTS (the bundle)
constexpr uint64_t kMarginBytes = 32ull << 20;                    // N48X_MARGIN_BYTES (the bundle)
constexpr uint64_t kSlackBytes = 1ull << 20;
constexpr uint64_t kMinSlot = 1ull << 20, kMaxSlot = 128ull << 20;
constexpr uint64_t round64k(uint64_t b) { return (b + 0xFFFFull) & ~0xFFFFull; }
// What the bundle's verdict wants to see free for an instance whose slot is `slot` bytes; 0 = not a slot size this rule knows.
constexpr uint64_t need_bytes(uint64_t slot) { return (slot < kMinSlot || slot > kMaxSlot) ? 0ull : round64k(kSlots * slot + kMarginBytes + kSlackBytes); }
// Taken only when it is free now and at most a quarter of the pool (the pool is the 4K's too).
// 0.1.76: a 1080p-class reserve (<= 64 MiB) is always affordable when it is free: on a 224 MiB pool (BAR0 256 MiB) the quarter rule
// refused 56.8 MiB by 0.8 MiB and the second display never got its slots.
constexpr uint64_t kAlwaysBytes = 64ull << 20;
constexpr bool affordable(uint64_t need, uint64_t poolSize, uint64_t poolFree) { return need != 0ull && (need <= poolSize / 4ull || need <= kAlwaysBytes) && need <= poolFree; }
static_assert(affordable(need_bytes(1920ull * 1080ull * 4ull), 224ull << 20, 224ull << 20) && !affordable(need_bytes(1920ull * 1080ull * 4ull), 224ull << 20, 40ull << 20) &&
              affordable(129ull << 20, 968ull << 20, 900ull << 20) && !affordable(129ull << 20, 224ull << 20, 224ull << 20), "1080p reserve on a 224 MiB pool; a 4K one only within a quarter");
// After the release at the acquire the bundle's own rule passes whenever the reserve was the only thing missing.
constexpr bool verdict_ok(uint64_t freeBytes, uint64_t slot) { return freeBytes >= kSlots * slot + kMarginBytes; }
}   // namespace n48xres
#endif
