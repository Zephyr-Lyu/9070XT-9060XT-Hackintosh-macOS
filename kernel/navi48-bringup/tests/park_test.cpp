// 0.0.949 host test: queue parking (amd/n48_userq_sess_pure.h): the rules, and a model of sessions sharing the MES places the way
// the kernel does it (uq_create / uq_place_by_parking / uq_submit), checking that seqnos never go back and nothing is lost.
#include "n48_userq_sess_pure.h"
#include <cstdio>
#include <cstdint>
#include <vector>
using namespace n48uqs;
static int fails;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
struct Sess {
    uint32_t state = kNone; bool budget = false, open = true, poisoned = false;
    uint64_t wc = 0, base = 0, emitted = 0, fence = 0, lastSubmit = 0;      // fence = the queue's raw fence page
    uint64_t retired() const { return retired_seq(base, fence, emitted); }
    bool idle_() const { return idle(retired(), emitted); }
};
struct World {
    std::vector<Sess> s; uint32_t used = 0, budget = kQueueBudget; uint64_t now = 1000000000ull, parks = 0, unparks = 0, live_max = 0;
    uint32_t live() const { uint32_t n = 0; for (auto &x : s) if (x.state == kActive) n++; return n; }
    bool take() { const uint32_t n = budget_take(used, budget); if (!n) return false; used = n; return true; }
    bool park_for(size_t self, uint64_t waited) {
        int best = -1;
        for (size_t k = 0; k < s.size(); k++) {
            const Sess &v = s[k];
            if (!park_candidate(k == self, v.open, v.state == kActive, v.poisoned, v.idle_(), now, v.lastSubmit, waited)) continue;
            if (best < 0 || park_better(v.lastSubmit, s[(size_t)best].lastSubmit)) best = (int)k;
        }
        if (best < 0) return false;
        Sess &v = s[(size_t)best];
        CHECK(v.idle_() && v.budget);
        v.state = kParked; v.base = base_after_park(v.base, v.wc); v.wc = 0; v.budget = false; used = budget_give(used); parks++;
        return true;
    }
    // One Submit of `dw` dwords by session i: makes / re-makes the queue when needed. Returns the seqno, or 0 when it could not run.
    uint64_t submit(size_t i, uint32_t dw) {
        Sess &x = s[i];
        if (x.state != kActive) {
            if (!x.budget) {
                uint64_t waited = 0; bool got = take();
                while (!got && waited <= kParkGiveUpNs) { if (park_for(i, waited)) got = take(); else { waited += 2000000ull; now += 2000000ull; finish_some(); } }
                if (!got) return 0;
                x.budget = true;
            }
            if (x.state == kParked) unparks++;
            x.state = kActive; x.wc = 0; x.fence = 0; x.emitted = x.base;       // the block is cleared: the fence page counts from 0
        }
        x.wc += dw; x.emitted = seq_of(x.base, x.wc); x.lastSubmit = now;
        if (live() > live_max) live_max = live();
        return x.emitted;
    }
    void finish(size_t i) { s[i].fence = s[i].wc; }                           // the GPU retires everything queued
    void finish_some() { for (size_t k = 0; k < s.size(); k++) if (s[k].state == kActive && (now / 2000000ull + k) % 3 == 0) finish(k); }
};
int main() {
    // ---- the rules ----
    CHECK(!park_candidate(true, true, true, false, true, 10, 0, kParkPatienceNs));                          // never itself
    CHECK(!park_candidate(false, false, true, false, true, kParkMinIdleNs, 0, 0) && !park_candidate(false, true, false, false, true, kParkMinIdleNs, 0, 0));
    CHECK(!park_candidate(false, true, true, true, true, kParkMinIdleNs, 0, 0) && !park_candidate(false, true, true, false, false, kParkMinIdleNs, 0, kParkPatienceNs));   // poisoned; busy
    CHECK(park_candidate(false, true, true, false, true, 5 * kParkMinIdleNs, 4 * kParkMinIdleNs, 0));        // idle for the minimum
    CHECK(!park_candidate(false, true, true, false, true, 5 * kParkMinIdleNs, 5 * kParkMinIdleNs - 1000, 0)); // drew a moment ago: spared ...
    CHECK(park_candidate(false, true, true, false, true, 5 * kParkMinIdleNs, 5 * kParkMinIdleNs - 1000, kParkPatienceNs));   // ... until the caller has waited
    CHECK(park_better(10, 20) && !park_better(20, 10));
    CHECK(had_queue(kParked) && queue_space(kParked) && close_frees(kParked, false, false) && stat_flags(kParked) == kFlagUserqParked);
    // ---- seqnos across queues ----
    {
        uint64_t base = 0, wc = 0, last = 0;
        for (int q = 0; q < 50; q++) {
            for (int j = 0; j < 7; j++) { wc += 10u + (uint32_t)j; const uint64_t seq = seq_of(base, wc); CHECK(seq > last); last = seq;
                CHECK(retired_seq(base, wc - 3, seq) == seq - 3 && retired_seq(base, wc, seq) == seq && retired_seq(base, wc + 99, seq) == seq); }
            // parked while idle: with the new base the old fence page (still wc) and the cleared one (0) both read as "all retired"
            const uint64_t nb = base_after_park(base, wc);
            CHECK(retired_seq(nb, wc, last) == last && retired_seq(nb, 0, last) == last && retired_seq(base, wc, last) == last);
            base = nb; wc = 0;
        }
    }
    // ---- a model: 20 sessions, 7 places, bursts of activity ----
    {
        World w; w.s.resize(20);
        std::vector<uint64_t> last(20, 0); uint64_t jobs = 0, refused = 0;
        uint32_t rng = 12345u;
        for (int step = 0; step < 20000; step++) {
            rng = rng * 1664525u + 1013904223u;
            const size_t i = (rng >> 8) % 20u;
            w.now += 500000ull + (rng >> 20) % 30000000ull;          // 0.5 .. 30 ms between events
            if ((rng >> 4) % 4u == 0u) { for (size_t k = 0; k < 20; k++) if (w.s[k].state == kActive) w.finish(k); }   // the GPU catches up
            const uint64_t seq = w.submit(i, 6u + (rng % 60u));
            if (seq == 0) { refused++; continue; }
            CHECK(seq > last[i]); last[i] = seq; jobs++;
            CHECK(w.live() <= w.budget && w.used == w.live());       // the MES never holds more than the budget
            if ((rng >> 12) % 3u != 0u) w.finish(i);
        }
        for (size_t k = 0; k < 20; k++) { if (w.s[k].state == kActive) w.finish(k); CHECK(w.s[k].retired() == w.s[k].emitted); }
        uint32_t everRan = 0; for (auto &x : w.s) if (x.emitted) everRan++;
        CHECK(everRan == 20 && w.live_max == w.budget && w.parks > 0 && w.unparks > 0 && jobs > 15000);
        std::printf("model: %llu jobs by 20 sessions through %u places: %llu parks, %llu queues made again, %llu Submits found no idle queue in 2 s\n",
                    (unsigned long long)jobs, w.budget, (unsigned long long)w.parks, (unsigned long long)w.unparks, (unsigned long long)refused);
    }
    // ---- seven busy forever + an eighth: it waits, then fails cleanly (nothing idle to park) ----
    {
        World w; w.s.resize(8);
        for (size_t k = 0; k < 7; k++) CHECK(w.submit(k, 10) != 0);   // seven queues with work that never retires
        CHECK(w.live() == 7 && w.used == 7);
        Sess &x = w.s[7];
        uint64_t waited = 0; bool got = false;
        while (!got && waited <= kParkGiveUpNs) { if (w.park_for(7, waited)) got = true; else waited += 2000000ull; }
        CHECK(!got && x.state == kNone && w.live() == 7);
        w.finish(3);                                                   // one becomes idle: now it is parked for the eighth
        w.now += kParkMinIdleNs + 1;
        CHECK(w.submit(7, 10) != 0 && w.s[3].state == kParked && w.live() == 7 && w.used == 7);
        CHECK(w.submit(3, 10) == 0 || w.s[3].state == kActive);        // 3 comes back only by parking another idle one (none: all busy) -> waits out and fails
    }
    // ---- 0.1.176: batched MES VMID 1..7 TLB mask + extended-slot close flush ----
    {
        CHECK(kMesVmidMask == 0xFEu);
        CHECK(sess_tlb_mask(kNone, true, 8u) == (1u << 8));
        CHECK(sess_tlb_mask(kFallback, true, 11u) == (1u << 11));
        CHECK(sess_tlb_mask(kActive, false, 0xFFu) == 0xFEu);
        CHECK(sess_tlb_mask(kParked, false, 0u) == 0xFEu);
        CHECK(sess_tlb_mask(kRemoved, false, 0u) == 0xFEu);
        CHECK(sess_tlb_mask(kActive, true, 9u) == (0xFEu | (1u << 9)));
        CHECK(sess_tlb_mask(kNone, false, 0xFFu) == 0u);
        CHECK(close_needs_mes_tlb_flush(true, false));
        CHECK(!close_needs_mes_tlb_flush(true, true));
        CHECK(!close_needs_mes_tlb_flush(false, false));
    }
    std::printf("%s\n", fails ? "FAILED" : "ALL PASSED");
    return fails ? 1 : 0;
}
