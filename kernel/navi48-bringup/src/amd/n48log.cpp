#include "n48log.h"
#include "n48log_ring.h"   // roadmap-4k160 805 (A2)
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <stdarg.h>
#include <kern/clock.h>

// (apple/gfx_perf540.h) SWITCH 96, perf540. Defined in Navi48Bringup.cpp (declared for the kext
// in apple/Navi48Ttl.hpp): the switch, and the note of this function's three phases by thread class. OFF: one load, no clock.
extern volatile uint32_t gN48Pf540On;
void navi48_pf540_log_note(uint64_t t0, uint64_t t1, uint64_t t2, uint64_t t3);

namespace amdgpu {

namespace {
// Linear buffer plus a write cursor. Until 0.0.804 it stopped appending when full ("the FIRST failure matters"), which at
// live 160 Hz meant ~25 minutes of evidence per boot and nothing at all around the 08:31 / 10:31 resets.
// roadmap-4k160 805 (A2): the HEAD (first ~640 KiB: the boot ladder) is still kept for the whole boot, and when the buffer is
// full the OLDEST 128 KiB of the rest is dropped (whole lines) behind one marker line, so the newest lines are always there.
// Each trim is one memmove of < 1.4 MiB under the spin lock, once per 128 KiB logged. See n48log_ring.h.
constexpr uint32_t kHeadBytes = 640u * 1024u, kTrimChunk = 128u * 1024u;
static_assert(kHeadBytes + n48logring::kMarkW + kTrimChunk + 512u < kN48LogBytes, "head + marker + chunk must leave room");
char      g_buf[kN48LogBytes];
n48logring::State g_ring;
bool      g_overflow  = false;   // a line was refused (cannot happen with the ring; kept for the ABI's flag)
uint64_t  g_consumed  = 0;   // Bytes a streaming reader has taken out
uint64_t  g_dropped   = 0;   // Bytes refused while full
IOSimpleLock *g_lock  = nullptr;

char      g_tap[96u * 1024u];   // the black box's side buffer (n48_log_tap)
uint32_t  g_tapUsed = 0, g_tapLost = 0;
volatile uint32_t g_tapOn = 0;

IOSimpleLock *lock() {
    if (!g_lock) g_lock = IOSimpleLockAlloc();   // first call is single-threaded (kext start)
    return g_lock;
}
} // namespace

void n48_logf(const char *fmt, ...)
{
    char line[512];
    // (switch 96, T9) read ONCE; OFF no clock is read and nothing below changes.
    const uint32_t pf = __atomic_load_n(&gN48Pf540On, __ATOMIC_RELAXED);
    uint64_t pt0 = 0ull, pt1 = 0ull, pt2 = 0ull, pt3 = 0ull;
    if (pf) clock_get_uptime(&pt0);
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (n < 0) return;
    uint32_t len = (uint32_t)((size_t)n < sizeof(line) - 1 ? (size_t)n : sizeof(line) - 1);
    if (pf) clock_get_uptime(&pt1);

    // Keep IOLog too: when the unified log does work it is still the most
    // convenient place to watch a run live.
    IOLog("%s", line);
    if (pf) clock_get_uptime(&pt2);

    IOSimpleLock *l = lock();
    if (!l) return;
    // the black box: the stamp is formatted before the lock
    char stamp[24]; uint32_t sl = 0;
    const bool tap = __atomic_load_n(&g_tapOn, __ATOMIC_RELAXED) != 0u;
    if (tap) {
        uint64_t abs = 0, ns = 0; clock_get_uptime(&abs); absolutetime_to_nanoseconds(abs, &ns);
        const int k = snprintf(stamp, sizeof(stamp), "%llu.%03llu ", (unsigned long long)(ns / 1000000000ull), (unsigned long long)((ns / 1000000ull) % 1000ull));
        sl = k > 0 && k < (int)sizeof(stamp) ? (uint32_t)k : 0u;
    }
    IOInterruptState s = IOSimpleLockLockDisableInterrupt(l);
    if (!n48logring::append(g_buf, kN48LogBytes, g_ring, line, len, kHeadBytes, kTrimChunk)) {
        g_overflow = true;
        g_dropped += len + 1;
    }
    if (tap) {
        if (g_tapUsed + sl + len + 1u <= sizeof(g_tap)) { memcpy(g_tap + g_tapUsed, stamp, sl); memcpy(g_tap + g_tapUsed + sl, line, len); g_tap[g_tapUsed + sl + len] = '\n'; g_tapUsed += sl + len + 1u; }
        else ++g_tapLost;
    }
    IOSimpleLockUnlockEnableInterrupt(l, s);
    if (pf) { clock_get_uptime(&pt3); navi48_pf540_log_note(pt0, pt1, pt2, pt3); }
}

bool n48_log_overflowed(void) { return g_overflow; }

uint32_t n48_log_read(uint32_t offset, void *dst, uint32_t max, uint32_t *total)
{
    if (dst == nullptr || max == 0) { if (total) *total = g_ring.used; return 0; }
    IOSimpleLock *l = lock();
    uint32_t copied = 0;
    IOInterruptState s = IOSimpleLockLockDisableInterrupt(l);
    if (total) *total = g_ring.used;
    if (offset < g_ring.used) {
        copied = g_ring.used - offset;
        if (copied > max) copied = max;
        memcpy(dst, g_buf + offset, copied);
    }
    IOSimpleLockUnlockEnableInterrupt(l, s);
    return copied;
}

uint32_t n48_log_consume(uint32_t upTo, uint64_t *consumedTotal, uint64_t *droppedTotal)
{
    IOSimpleLock *l = lock();
    IOInterruptState s = IOSimpleLockLockDisableInterrupt(l);
    // Only what arrived after the reader's copy moves, which is small at a 1 s cadence.
    upTo = n48logring::consume(g_buf, g_ring, upTo);
    if (upTo) { g_consumed += upTo; g_overflow = false; }
    const uint32_t held = g_ring.used;
    if (consumedTotal) *consumedTotal = g_consumed;
    if (droppedTotal) *droppedTotal = g_dropped;
    IOSimpleLockUnlockEnableInterrupt(l, s);
    return held;
}

void n48_log_tap(bool on) { __atomic_store_n(&g_tapOn, on ? 1u : 0u, __ATOMIC_RELEASE); }

uint32_t n48_log_tap_take(void *dst, uint32_t max)
{
    if (dst == nullptr || max == 0) return 0;
    IOSimpleLock *l = lock();
    IOInterruptState s = IOSimpleLockLockDisableInterrupt(l);
    uint32_t n = g_tapUsed < max ? g_tapUsed : max;
    if (n) { memcpy(dst, g_tap, n); if (n < g_tapUsed) memmove(g_tap, g_tap + n, g_tapUsed - n); g_tapUsed -= n; }
    IOSimpleLockUnlockEnableInterrupt(l, s);
    return n;
}

void n48_log_reset(void)
{
    IOSimpleLock *l = lock();
    IOInterruptState s = IOSimpleLockLockDisableInterrupt(l);
    n48logring::reset(g_ring); g_overflow = false;
    IOSimpleLockUnlockEnableInterrupt(l, s);
}

} // namespace amdgpu
