// roadmap-4k160 889: the QUARANTINE of system memory an application session gives back (pure: no kernel, no IO; host test tests/quar_test.cpp).
//
// 12 Nov 2026 20:58: with the application role on (Edge, then Safari on their own MES user queues) the kernel panicked in the CPU's own
// page bookkeeping (pmap_page_protect, a page of the shared cache, no driver frame). The audit of the application path found no proven
// cause; its strongest lead is that a live BoFree / unmap trusts the queue's fence as proof that the GPU has finished with the memory.
// Whatever the exact path, every candidate ends the same way: system memory (a GTT buffer, or user pages wired for a host import) is
// unwired while the GPU can still write to it, and the write lands in whatever the CPU put there next.
//
// So memory an APPLICATION session gives back is no longer unwired at once. It stays wired, owned by nobody, for kHoldNs, and is released
// by a later call. A late GPU write then lands in memory that is still ours. A GTT buffer nobody else references is filled with a canary
// first and checked when it leaves: a changed word is a write after the driver's own "idle" proof, which is the evidence the audit asked for.
// WindowServer's memory is released as before (days of uptime on that path).
#pragma once
#include <stdint.h>
#include <stddef.h>
namespace n48quar {
constexpr uint64_t kHoldNs = 5000000000ull;          // how long a returned buffer stays wired
constexpr uint32_t kMaxEnt = 1024;                    // buffers held at once
constexpr uint64_t kMaxBytes = 512ull << 20;          // bytes held at once (the oldest leave early beyond this)
constexpr uint64_t kCanaryMax = 16ull << 20;          // larger GTT buffers are held without a canary (bounded time under the lock)
constexpr uint64_t kCanary = 0x4E34385155415221ull;   // "N48QUAR!"
constexpr uint32_t kLateLogMax = 32;
constexpr uint64_t kSummaryNs = 60000000000ull;

// (diagnostic, pmap_page_protect panics of 28 Nov / 5 Dec) the WIDE quarantine, built in; NVRAM navi48-quarnarrow=1 = 0.1.124's.
// 0.1.124 saw 917 buffers (7.6 GB) in 200 s, checked 42 with a canary and released 257 at once (cap): the panics came with no LATE WRITE logged.
// Wide = WindowServer's buffers too, 15 s hold, 3 GiB / 4096 buffers before an early release, canary up to 32 MiB; what still escapes is counted.
constexpr uint64_t kHoldWideNs = 15000000000ull;
constexpr uint32_t kMaxEntWide = 4096;
constexpr uint64_t kMaxBytesWide = 3ull << 30;
constexpr uint64_t kCanaryMaxWide = 32ull << 20;
inline uint64_t hold_ns(bool wide) { return wide ? kHoldWideNs : kHoldNs; }
inline uint32_t max_ent(bool wide) { return wide ? kMaxEntWide : kMaxEnt; }
inline uint64_t max_bytes(bool wide) { return wide ? kMaxBytesWide : kMaxBytes; }
inline uint64_t canary_max(bool wide) { return wide ? kCanaryMaxWide : kCanaryMax; }
// Only application sessions of the application role; WindowServer only when wide.
inline bool wanted(bool appsOn, bool windowServer, bool wide = false) { return appsOn && (!windowServer || wide); }
inline bool due(uint64_t now, uint64_t since, uint64_t hold) { return now >= since && now - since >= hold; }
// Room for one more buffer of `add` bytes? false = the oldest has to leave first (early).
inline bool room(uint32_t n, uint64_t bytes, uint64_t add, uint32_t maxEnt = kMaxEnt, uint64_t maxBytes = kMaxBytes) {
    if (n >= maxEnt) return false;
    if (n == 0u) return true;                          // a single buffer is always taken, whatever its size
    return bytes <= maxBytes && add <= maxBytes - bytes;
}
// A canary only where nobody else can legitimately write: a GTT buffer with a kernel pointer and no reference beyond the record's own.
inline bool canary_wanted(bool gtt, bool hasCpu, uint32_t retainCount, uint64_t size, uint64_t canaryMax = kCanaryMax) {
    return gtt && hasCpu && retainCount == 1u && size >= 8u && size <= canaryMax;
}
// 0.1.174: plain (not volatile) accesses, so the sweep vectorizes. The buffer is ours alone while it is checked (canary_wanted: one reference) and every
// call reads memory afresh, so a GPU write that landed before the call is seen. The sweep itself is opt-in (canary_opted_in, boot-arg navi48-quarcanary=1).
inline bool canary_opted_in(bool present, uint32_t value) { return present && value == 1u; }
inline void canary_fill(void *p, uint64_t size) {
    uint64_t *w = static_cast<uint64_t *>(p);
    for (uint64_t i = 0; i < size / 8u; i++) w[i] = kCanary ^ i;
}
// Words that no longer hold the canary; *first = byte offset of the first one.
inline uint64_t canary_changed(const void *p, uint64_t size, uint64_t *first) {
    const uint64_t *w = static_cast<const uint64_t *>(p);
    uint64_t bad = 0;
    for (uint64_t i = 0; i < size / 8u; i++) if (w[i] != (kCanary ^ i)) { if (bad == 0u && first != nullptr) *first = i * 8u; bad++; }
    return bad;
}
// Audit F8: an own-queue wait that ran out while the queue is still Active and the GPU is not HUNG is unfinished work, not a failure:
// the BO is kept (as the kernel ring's no-blame timeout keeps it) so that the records of its still-live mappings are not forgotten.
inline bool queue_timeout_keeps_bo(bool waitOk, bool queueActive, bool hung) { return !waitOk && queueActive && !hung; }
// Audit F1 (fail-open check): a raw fence beyond what was emitted is impossible; it is reported (the wait itself is unchanged).
inline bool fence_ahead(uint64_t rawFence, uint64_t emitted) { return rawFence > emitted; }
// The ring of held buffers: `head` = oldest, `n` entries, capacity `cap`.
inline uint32_t ring_at(uint32_t head, uint32_t i, uint32_t cap) { return (head + i) % cap; }
inline uint32_t ring_tail(uint32_t head, uint32_t n, uint32_t cap) { return (head + n) % cap; }
} // namespace n48quar
