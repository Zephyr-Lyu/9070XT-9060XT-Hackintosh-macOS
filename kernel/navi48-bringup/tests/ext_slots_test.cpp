// 0.0.944 host test: the extended session slots (native_g2_pure.h open_pick, VMIDs, sessstat pages; n48_userq_sess_pure.h doorbells).
#include "native_g2_pure.h"
#include "n48_vmfault_pure.h"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace n48native::g2;
static int fails;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
// The rule before 944, copied verbatim with 8 slots: the static slots must behave exactly like it.
static OpenPick old_pick(bool multi, const uint8_t *state, uint32_t openCount, bool ws, bool g1Holds, bool apps, bool wsOpen) {
    auto freeN = [&]{ uint32_t n = 0; for (uint32_t i = 0; i < 8u; i++) if (state[i] == kSlotFree) n++; return n; };
    if (!multi) return (openCount == 0u && state[0] == kSlotFree) ? OpenPick{ kOk, 0u } : OpenPick{ kExclusive, kNoSlot };
    if (g1Holds) return OpenPick{ kExclusive, kNoSlot };
    if (apps) { if (ws ? wsOpen : (!wsOpen && freeN() <= 1u)) return OpenPick{ kExclusive, kNoSlot }; }
    else if (ws && openCount != 0u) return OpenPick{ kExclusive, kNoSlot };
    for (uint32_t i = 0; i < 8u; i++) if (state[i] == kSlotFree) return OpenPick{ kOk, i };
    return OpenPick{ kExclusive, kNoSlot };
}
int main() {
    CHECK(kStaticSlots == 8u && kMaxSessions == 24u);
    // 1. Exhaustive over the static slots' states (3^8) x every flag: without queueApp the pick is the old pick, whatever the extended slots hold.
    unsigned long cases = 0;
    for (uint32_t code = 0; code < 6561u; code++) {
        uint8_t st[kMaxSessions]; uint32_t c = code, open = 0;
        for (uint32_t i = 0; i < 8u; i++) { st[i] = (uint8_t)(c % 3u); c /= 3u; if (st[i] == kSlotOpen) open++; }
        for (uint32_t extFill = 0; extFill < 3u; extFill++) {
            for (uint32_t i = 8u; i < kMaxSessions; i++) st[i] = extFill == 0u ? kSlotFree : extFill == 1u ? kSlotOpen : kSlotDead;
            for (uint32_t f = 0; f < 32u; f++) {
                const bool multi = f & 1u, ws = f & 2u, g1 = f & 4u, apps = f & 8u, wsOpen = f & 16u;
                const OpenPick o = old_pick(multi, st, open, ws, g1, apps, wsOpen), n = open_pick(multi, st, open, ws, g1, apps, wsOpen, false);
                CHECK(o.rc == n.rc && o.slot == n.slot);
                // 946, with queueApp (a budget place reserved): an application gets the lowest free extended slot FIRST; with none free, or for anyone else, the old pick
                const OpenPick q = open_pick(multi, st, open, ws, g1, apps, wsOpen, true);
                if (multi && !g1 && apps && !ws && extFill == 0u) CHECK(q.rc == kOk && q.slot == kStaticSlots);
                else CHECK(q.rc == o.rc && q.slot == o.slot);
                cases++;
            }
        }
    }
    // 2. Extended slots are handed out lowest first, never a DEAD or OPEN one, never slot >= kMaxSessions.
    {
        uint8_t st[kMaxSessions]; std::memset(st, kSlotOpen, sizeof st);
        for (uint32_t k = kStaticSlots; k < kMaxSessions; k++) {
            st[k] = kSlotFree; if (k + 1u < kMaxSessions) st[k + 1u] = kSlotFree;
            const OpenPick p = open_pick(true, st, 8u, false, false, true, true, true);
            CHECK(p.rc == kOk && p.slot == k);
            st[k] = (k & 1u) ? kSlotDead : kSlotOpen;
        }
        CHECK(open_pick(true, st, 24u, false, false, true, true, true).rc == kExclusive);
        // WindowServer never gets an extended slot, nor does anyone with the role off or a G1 test holding
        std::memset(st, kSlotOpen, sizeof st); st[9] = kSlotFree;
        CHECK(open_pick(true, st, 8u, true, false, true, false, true).rc == kExclusive);
        CHECK(open_pick(true, st, 8u, false, false, false, false, true).rc == kExclusive);
        CHECK(open_pick(true, st, 8u, false, true, true, true, true).rc == kExclusive);
        CHECK(open_pick(false, st, 8u, false, false, true, true, true).rc == kExclusive);
        // the last free static slot stays WindowServer's: an application goes to an extended slot instead, WindowServer still gets the static one
        std::memset(st, kSlotOpen, sizeof st); st[0] = kSlotFree; for (uint32_t k = 8; k < kMaxSessions; k++) st[k] = kSlotFree;
        const OpenPick a = open_pick(true, st, 7u, false, false, true, false, true), w = open_pick(true, st, 7u, true, false, true, false, false);
        CHECK(a.rc == kOk && a.slot == 8u && w.rc == kOk && w.slot == 0u);
        // 946: extended first even while static slots are free; the static ones go to the openers without a budget place
        std::memset(st, kSlotFree, sizeof st); st[0] = kSlotOpen;
        CHECK(open_pick(true, st, 1u, false, false, true, true, true).slot == 8u && open_pick(true, st, 1u, false, false, true, true, false).slot == 1u);
        for (uint32_t k = 8; k < kMaxSessions; k++) st[k] = kSlotOpen;
        CHECK(open_pick(true, st, 17u, false, false, true, true, true).slot == 1u);   // every extended slot taken: a static one
        std::memset(st, kSlotOpen, sizeof st); st[0] = kSlotFree; for (uint32_t k = 8; k < kMaxSessions; k++) st[k] = kSlotFree;
        CHECK(open_pick(true, st, 7u, false, false, true, false, false).rc == kExclusive);   // not a queue application: refused as before
    }
    // 3. VMIDs: static 8..15, extended none; only 8..15 may ever be programmed.
    for (uint32_t s = 0; s < kMaxSessions; s++) {
        CHECK(vmid_of_slot(s) == (s < 8u ? 8u + s : kNoVmid));
        CHECK(vmid_programmable(vmid_of_slot(s)) == slot_static(s));
    }
    for (uint32_t v = 0; v < 64u; v++) CHECK(vmid_programmable(v) == (v >= 8u && v <= 15u));
    // 4. fault attribution: a hardware VMID names a static slot only.
    for (uint32_t v = 0; v < 32u; v++) CHECK(n48vmf::slot_of_vmid(v, kStaticSlots) == ((v >= 8u && v <= 15u) ? (int)(v - 8u) : -1));
    // 5. sessstat pages: a bijection slot <-> page, pages 0..9 unchanged, 4 and 5 never a slot.
    for (uint32_t s = 0; s < kMaxSessions; s++) { const uint64_t p = stat_page_of_slot(s); CHECK(stat_page_is_slot(p) && stat_slot_of_page(p) == s && p != kStatGlobal && p != 5u); }
    { uint32_t n = 0; for (uint64_t p = 0; p < 256u; p++) if (stat_page_is_slot(p)) n++; CHECK(n == kMaxSessions); }
    CHECK(stat_page_of_slot(3) == 3u && stat_page_of_slot(4) == 6u && stat_page_of_slot(7) == 9u);
    CHECK(args_ok(kActSessStat, 16u) && args_ok(kActSessStat, 31u) && !args_ok(kActSessStat, 32u) && !args_ok(kActSessStat, 10u));
    // 6. doorbells: distinct, inside (gfx_ring0, gfx_userqueue_end], never the K1 probe's, slots 1..7 as before.
    {
        const uint32_t r0 = 0x8bu, end = 0xffu; uint32_t seen[kMaxSessions] = {};
        for (uint32_t s = 1; s < kMaxSessions; s++) {
            const uint32_t d = n48uqs::doorbell_dw(r0, end, s);
            CHECK(d != 0u && (d & 1u) == 0u && (d >> 1) > r0 && (d >> 1) <= end && d != n48userq::doorbell_dw(r0, end));
            for (uint32_t k = 1; k < s; k++) CHECK(seen[k] != d);
            seen[s] = d;
            if (s <= 7u) CHECK(d == (r0 + 5u + s) << 1);
        }
        CHECK(n48uqs::doorbell_dw(r0, end, 0) == 0u && n48uqs::doorbell_dw(r0, end, kMaxSessions) == 0u);
        CHECK(n48uqs::doorbell_dw(r0, r0 + 5u + 10u, 10) != 0u && n48uqs::doorbell_dw(r0, r0 + 5u + 10u, 11) == 0u);   // a short range refuses the slots beyond it
    }
    // 7. 0.0.945: the queue budget (a model of the kernel's take / give around opens, queue creation and closes).
    {
        using namespace n48uqs;
        CHECK(queue_budget(false) == 7u && queue_budget(true) == kLastQueueSlot);
        for (int wide = 0; wide < 2; wide++) {
            const uint32_t budget = queue_budget(wide != 0); uint32_t used = 0, granted = 0;
            for (uint32_t i = 0; i < 40u; i++) { const uint32_t n = budget_take(used, budget); if (n != 0u) { CHECK(n == used + 1u); used = n; granted++; } else CHECK(used == budget); }
            CHECK(granted == budget && used == budget);
            for (uint32_t i = 0; i < 50u; i++) used = budget_give(used);
            CHECK(used == 0u);
        }
        // a place returns unless the MES may still hold the queue
        CHECK(budget_returns(kNone, false) && budget_returns(kFallback, false) && budget_returns(kRemoved, false) && budget_returns(kActive, false));
        CHECK(!budget_returns(kStuck, false) && !budget_returns(kFallback, true) && !budget_returns(kRemoved, true));
    }
    // 8. 0.0.945 wide doorbells: every queue alone in its 8 KiB group, none in the kernel's doorbell page, 64-bit aligned, inside 2 MiB.
    {
        bool group[256] = {};
        for (uint32_t sl = 1; sl < kMaxSessions; sl++) {
            const uint32_t d = n48uqs::doorbell_dw_wide(sl), byte = d * 4u;
            CHECK(d != 0u && (byte & 7u) == 0u && byte >= 0x2000u && byte + 8u <= 0x200000u && (byte & 0xFFFu) == 32u);
            CHECK(!group[byte >> 13]); group[byte >> 13] = true;
            CHECK(n48uqs::doorbell_dw_for(true, 0x8b, 0xff, sl) == d && n48uqs::doorbell_dw_for(false, 0x8b, 0xff, sl) == n48uqs::doorbell_dw(0x8b, 0xff, sl));
        }
        CHECK(!group[0] && n48uqs::doorbell_dw_wide(0) == 0u && n48uqs::doorbell_dw_wide(kMaxSessions) == 0u);
    }
    std::printf("%lu pick cases; %s\n", cases, fails ? "FAILED" : "ALL PASSED");
    return fails ? 1 : 0;
}
