// 0.0.950: the turn queue of the kernel decoder service (pure rules; host test tests/fairq_test.cpp).
//
// Until 0.0.949 the service took one call at a time and answered every other caller Busy at once; the bridge then
// polled (200 us / 1 ms retries). Two players decoding side by side therefore raced for the service after every
// picture, and whichever polled at the right instant won: no order, thousands of wasted calls.
//
// Now a caller takes a ticket and sleeps until the turn reaches it: first come, first served. A waiter that has waited
// kTurnWaitNs gives its ticket up (the caller gets Busy as before and the bridge's own retry rule applies); given-up
// tickets are skipped when the turn passes them. At most kRing tickets are outstanding (one caller per native session
// can be inside the service at a time and there are 24 of those); beyond that a caller gets Busy immediately.
#pragma once
#include <stdint.h>
namespace n48vcnfq {
constexpr uint32_t kRing = 64u;
constexpr uint64_t kNoTicket = ~0ull;
constexpr uint64_t kTurnWaitNs = 2000000000ull;   // longest wait for a turn (a decode job is bounded by 2 s itself)
constexpr uint32_t kSliceMs = 20u;                // one timed sleep: a lost wake-up costs at most this
// With the turn in hand the runtime's busy flag may still be held by the idle timer or a power step (short).
constexpr uint32_t kEnterTries = 400u;
constexpr uint32_t kEnterNapUs = 250u;            // 400 x 250 us = 100 ms, then Busy as before
struct Queue { uint64_t head, tail, skipped; };   // tickets [head, tail) are outstanding; skipped: bit (ticket % kRing)
inline uint64_t bit(uint64_t t) { return 1ull << (t % kRing); }
inline uint64_t take(Queue &q) { return q.tail - q.head >= kRing ? kNoTicket : q.tail++; }
inline bool my_turn(const Queue &q, uint64_t t) { return q.head == t; }
// The holder of the turn is done: the turn goes to the next ticket that was not given up.
inline void done(Queue &q) {
    if (q.head == q.tail) return;
    ++q.head;
    while (q.head != q.tail && (q.skipped & bit(q.head))) { q.skipped &= ~bit(q.head); ++q.head; }
}
// A waiter stops waiting. When the turn had just reached it, the turn is passed on instead.
inline void give_up(Queue &q, uint64_t t) {
    if (q.head == t) { done(q); return; }
    q.skipped |= bit(t);
}
inline uint64_t waiting(const Queue &q) { return q.tail - q.head; }
}
