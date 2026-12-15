//
//  native_g4_pure.h - the PURE half of GPU-apps stage G4 (kext 0.0.640): ordinary user applications as a third client role, APP (an internal design note section 4, G4,
//  and the G1 / G2 reviews). No kernel header is included: tests/appallow_test.cpp (0.1.92: the allow-list part) compiles this file and drives the very functions the kext calls
//  (amd/native_s1c.cpp, Navi48NativeClient.cpp, Navi48Bringup.cpp, Navi48UserClient.cpp).
//
//  DEFAULT OFF. Two boot-args, both latched once: navi48-multisession=1 (G2, the session array) AND navi48-apps=1 (this file). With either absent nothing here is reachable:
//  the open policy is today's (app_refine passes every caller through), accel action 104 is BadArgument, QueryInfo reports no budget, the close path frees every BO as 0.0.632 did
//  (close_vram_return_ok and the close-time unmap sweep are keyed on apps_on(), i.e. on BOTH latches - navi48-multisession=1 alone does not reach them), and the 0.0.641 rules below
//  (visible-pool cap, WindowServer slot reserve, strike count) are all gated the same way. The one 0.0.641 change that is NOT gated is the rate limit on the "open refused" log line
//  (log_gate_step): it only drops repeated lines of that one message.
//
//  With both ON:
//    * a process with uid >= 501 that is not root (euid != 0: kIOClientPrivilegeAdministrator is "root") is admitted as an APP when its name is on the kernel allow-list (default deny; kMaxEntries = 1024 entries since 0.1.92; empty at every boot;
//      managed only by accel 104 `appallow`, which the root-only legacy user client carries). See Navi48AppKey.h for what the name is worth.
//    * an APP session is an ordinary non-WindowServer session: the 25 % VRAM budget (G2), the system-memory cap (R4), poisoning and recovery (R2/R3) all apply unchanged. Besides
//      that it never reaches ReadRegs, the scanout set or selectors 15..20 (native_open_policy_pure.h selector_allowed_for_app), and the engine refuses them again by itself
//      (app_call_allowed: defence in depth, so a future dispatch mistake in the client class does not open them).
//    * QueryInfo reports the session's VRAM budget (ABI 1.10, reserved[3..7]): the cap for all non-WindowServer sessions together and what is still available.
//    * Close path of R6: before the session's BOs go, the client class removes every CPU mapping that is still held for the session's visible-VRAM BOs (IOUserClient::
//      removeMappingForDescriptor, unmap_attempts below), so a normal exit or a kill -9 no longer leaves a mapping that pins the range. A visible-VRAM BO whose CPU mapping STILL outlives
//      the closing session after that is NOT returned to the shared pool (close_vram_return_ok): its range is leaked until reboot and stays counted against the budget, so another
//      process can never be handed memory a client can still read and write.
//    * 0.0.641 (review): non-WindowServer sessions together hold at most a cap of the VISIBLE pool (navi48-appvis=<MiB> 16..512, default 64; 0.1.174: 256 on a visible pool of 512 MiB or more) and a NO_CPU_ACCESS BO is placed in the hi
//      pool first; one slot is reserved for WindowServer (open_pick); an executable name whose session was blamed for 3 automatic recoveries is refused (strike table).
//
#pragma once
#include <stdint.h>
#include <stddef.h>
#ifdef KERNEL
extern "C" int snprintf(char *, size_t, const char *, ...) __attribute__((format(printf, 3, 4)));
#else
#include <stdio.h>
#endif

#include "native_g2_pure.h"
#include "native_open_policy_pure.h"
#include "../Navi48AppKey.h"

namespace n48native {
namespace g4 {

// ---- the switch -----------------------------------------------------------------------------------------------------------------------------------------
constexpr uint32_t kLatchUnset = 0u, kLatchOff = 1u, kLatchOn = 2u;
constexpr uint32_t latch_value(bool present, uint32_t value) { return (present && value == 1u) ? kLatchOn : kLatchOff; }
constexpr bool latch_is_on(uint32_t latch) { return latch == kLatchOn; }
// The APP role exists only with BOTH latches: the G2 session array is what gives an app its own VMID.
constexpr bool apps_enabled(bool appsLatchOn, bool multiLatchOn) { return appsLatchOn && multiLatchOn; }

// ---- the allow-list (accel action 104 `appallow`) -------------------------------------------------------------------------------------------------------
// kMaxEntries slots of 60-bit keys (Navi48AppKey.h); 0 = an empty slot. The kernel's list is a static array (zero at every boot, never persisted). Lock-free: add claims an
// empty slot with a compare-and-swap, remove clears every slot holding the key (a racing double add is harmless), contains / list only load.
constexpr uint32_t kMaxEntries = 1024u;  // 15 Nov 2026: 32 -> 128 (apps2's automatic discovery found 36 names); 0.1.92 (2 Dec 2026): 128 -> 1024 = 8 KiB of kext data (a tester
                                         // Mac with 250+ applications filled 128 slots alphabetically and left browsers' GPU helpers out). contains() is a linear scan of
                                         // 1024 loads per IOServiceOpen (microseconds). The early NVRAM list stays 128 keys (n48applist::kMaxKeys: NVRAM space)
constexpr uint32_t kListPerPage = 9u;    // outputs o[4..12]
constexpr uint32_t kListPages = (kMaxEntries + kListPerPage - 1u) / kListPerPage;   // 114 (0.1.92; 15 for 128 entries)
static_assert(kListPages == 114u && kListPages * kListPerPage >= kMaxEntries && (kListPages - 1u) * kListPerPage < kMaxEntries,
              "114 pages of nine hold the 1024 entries, and the last page is not empty");

inline bool al_contains(const uint64_t *l, uint64_t key) {
    if (key == 0ull) return false;
    for (uint32_t i = 0; i < kMaxEntries; i++) if (__atomic_load_n(&l[i], __ATOMIC_ACQUIRE) == key) return true;
    return false;
}
inline uint32_t al_count(const uint64_t *l) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < kMaxEntries; i++) if (__atomic_load_n(&l[i], __ATOMIC_ACQUIRE) != 0ull) n++;
    return n;
}
enum AllowCode : uint32_t { kAllowOk = 0u, kAllowOff = 1u, kAllowBadArg = 2u, kAllowFull = 3u, kAllowExists = 4u, kAllowNotFound = 5u };
// The two hooks (test seams, a no-op in the kernel) run where a second adder can interleave: hook(0) after the contains check and before the claim, hook(1) after the claim and before the settle.
template <class Hook>
inline uint32_t al_add_h(uint64_t *l, uint64_t key, Hook &&hook) {
    if (key == 0ull || (key & ~N48A_KEY_MASK) != 0ull) return kAllowBadArg;
    if (al_contains(l, key)) return kAllowExists;
    // A slot is claimed with ONE compare-and-swap 0 -> key, so two adders can never write the same slot; a slot that another adder just filled with the SAME key means the key
    // is present (success). Two adders of the same key may still claim two different slots (both passed the contains check): the LOWEST slot wins, every adder settles it after its
    // claim (it retreats from its own slot when a lower slot holds the key, and clears any higher duplicate), so a duplicate never keeps a spare slot and never starves a distinct key.
    // A full scan is retried a few times: the duplicates it saw may be about to retreat.
    hook(0u);
    for (uint32_t attempt = 0; attempt < 4u; attempt++) {
        for (uint32_t i = 0; i < kMaxEntries; i++) {
            uint64_t e = 0ull;
            if (!__atomic_compare_exchange_n(&l[i], &e, key, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                if (e == key) return kAllowExists;   // another adder of the same key got this slot: the key is present
                continue;
            }
            hook(1u);
            for (uint32_t j = 0; j < kMaxEntries; j++) {
                if (j == i || __atomic_load_n(&l[j], __ATOMIC_ACQUIRE) != key) continue;
                if (j < i) { uint64_t k2 = key; __atomic_compare_exchange_n(&l[i], &k2, 0ull, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE); return kAllowExists; }
                uint64_t k3 = key; __atomic_compare_exchange_n(&l[j], &k3, 0ull, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
            }
            return kAllowOk;
        }
        if (al_contains(l, key)) return kAllowExists;
    }
    return kAllowFull;
}
inline uint32_t al_add(uint64_t *l, uint64_t key) { return al_add_h(l, key, [](uint32_t) {}); }
inline uint32_t al_remove(uint64_t *l, uint64_t key) {
    if (key == 0ull || (key & ~N48A_KEY_MASK) != 0ull) return kAllowBadArg;
    bool hit = false;
    for (uint32_t i = 0; i < kMaxEntries; i++) {
        uint64_t e = key;
        if (__atomic_compare_exchange_n(&l[i], &e, 0ull, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) hit = true;
    }
    return hit ? kAllowOk : kAllowNotFound;
}

// ---- 0.0.641: the strike table --------------------------------------------------------------------------------------------------------------------------
// Per executable name (the allow-list key): how many automatic recoveries (G2) were blamed on an APP session of that name this boot. At kStrikeLimit the name is refused at open
// (kReasonAppNotAllowed). kStrikeSlots > kMaxAutoRecoveries: the kernel never runs more than g2::kMaxAutoRecoveries recoveries per boot, so the table cannot fill; if it somehow did,
// strike_add answers kStrikeLimit (fail closed). Lock-free (CAS claim of an empty slot, atomic add), zero at every boot, never persisted.
constexpr uint32_t kStrikeSlots = 4u, kStrikeLimit = 3u;
static_assert(kStrikeSlots > g2::kMaxAutoRecoveries && kStrikeLimit == g2::kMaxAutoRecoveries, "the table holds a slot for every possible recovery; the limit is the per-boot budget");
struct StrikeTab { uint64_t key[kStrikeSlots]; uint32_t n[kStrikeSlots]; };
inline uint32_t strike_count(const StrikeTab &t, uint64_t key) {
    if (key == 0ull) return 0u;
    for (uint32_t i = 0; i < kStrikeSlots; i++) if (__atomic_load_n(&t.key[i], __ATOMIC_ACQUIRE) == key) return __atomic_load_n(&t.n[i], __ATOMIC_ACQUIRE);
    return 0u;
}
// One strike for `key`; returns the count after it.
inline uint32_t strike_add(StrikeTab &t, uint64_t key) {
    if (key == 0ull) return kStrikeLimit;
    for (uint32_t i = 0; i < kStrikeSlots; i++) {
        uint64_t e = 0ull;
        if (__atomic_load_n(&t.key[i], __ATOMIC_ACQUIRE) == key || __atomic_compare_exchange_n(&t.key[i], &e, key, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE) || e == key)
            return __atomic_add_fetch(&t.n[i], 1u, __ATOMIC_ACQ_REL);
    }
    return kStrikeLimit;
}
constexpr bool strike_refused(uint32_t count) { return count >= kStrikeLimit; }
// A name is admitted as an APP only when it is on the allow-list AND not struck out.
constexpr bool app_admit(bool onAllowList, uint32_t strikes) { return onAllowList && !strike_refused(strikes); }

// ---- the verb ---------------------------------------------------------------------------------------------------------------------------------------------
constexpr uint32_t kActAppAllow = 104u;
constexpr bool is_g4_action(uint32_t a) { return a == kActAppAllow; }
constexpr bool action_admitted(bool appsEnabled, uint32_t a) { return appsEnabled && is_g4_action(a); }
constexpr uint32_t arg_op(uint64_t arg) { return (uint32_t)(arg >> N48A_OP_SHIFT); }
constexpr uint64_t arg_payload(uint64_t arg) { return arg & N48A_KEY_MASK; }
constexpr bool args_ok(uint32_t a, uint64_t arg) {
    return a == kActAppAllow && ((arg_op(arg) == N48A_OP_ADD || arg_op(arg) == N48A_OP_REMOVE) ? arg_payload(arg) != 0ull
                                                                                                 : arg_op(arg) == N48A_OP_STRIKES ? arg_payload(arg) == 0ull   // 0.0.641
                                                                                                 : (arg_op(arg) == N48A_OP_LIST && arg_payload(arg) < (uint64_t)kListPages));
}
constexpr bool native_exempt(bool appsEnabled, uint32_t a, uint64_t arg) { return action_admitted(appsEnabled, a) && args_ok(a, arg); }
// roadmap-4k160 803: the legacy user client admits every selector through one writer gate (LegacyWriterAdmission, n48dcn::hdmiWriterEnter), and that gate
// stays closed while a display owner is retained (live 4K160 after op 6). `appallow` (104: a 1024-slot table in the kext's data, 128 before 0.1.92) and `sessstat` (103: read-only)
// touch no scanout, no register and no firmware, so the gate has nothing to protect there; without this exemption the allow-list could only be filled
// at 60 Hz (live 2026-11-10: `appallow add` returned kIOReturnBusy on a boot that was live at 160). The FULL 64-bit scalar must equal the action: a value
// whose low 32 bits alone are 103 / 104 keeps the gate (the dispatcher truncates to 32 bits, and a truncated match must never widen the exemption).
constexpr bool writer_gate_exempt(bool accelSelector, bool hasAction, uint64_t action) {
    return accelSelector && hasAction && (action == (uint64_t)kActAppAllow || action == (uint64_t)g2::kActSessStat);
}
constexpr uint32_t kOutN = 13u;
// Runs one `appallow` call against list l and fills o[0..12]: o[0] = AllowCode, o[1] = entries after the call, o[2] = the operation, o[3] = max entries (kMaxEntries: 1024 since 0.1.92; apps2.py reads its limit from here).
// add / remove: o[4] = the key. list: o[4..12] = the entries of that page (the slot order; 0 = empty slot). strikes: o[4 + 2i] / o[5 + 2i] = key / strikes of table slot i, o[12] = the limit.
inline uint32_t verb_run(bool appsEnabled, uint64_t *l, uint64_t arg, uint64_t *o, const StrikeTab *st = nullptr) {
    for (uint32_t i = 0; i < kOutN; i++) o[i] = 0ull;
    o[3] = kMaxEntries;
    if (!appsEnabled) { o[0] = kAllowOff; return kAllowOff; }
    if (!args_ok(kActAppAllow, arg)) { o[0] = kAllowBadArg; return kAllowBadArg; }
    const uint32_t op = arg_op(arg);
    const uint64_t pl = arg_payload(arg);
    uint32_t rc = kAllowOk;
    o[2] = op;
    if (op == N48A_OP_ADD) { rc = al_add(l, pl); o[4] = pl; }
    else if (op == N48A_OP_REMOVE) { rc = al_remove(l, pl); o[4] = pl; }
    else if (op == N48A_OP_STRIKES) {   // O[4 + 2i] = the key, o[5 + 2i] = its strikes (slot order, 0 = empty slot); o[12] = the limit
        for (uint32_t i = 0; i < kStrikeSlots && st != nullptr; i++) { o[4 + 2 * i] = __atomic_load_n(&st->key[i], __ATOMIC_ACQUIRE); o[5 + 2 * i] = st->key[i] != 0ull ? __atomic_load_n(&st->n[i], __ATOMIC_ACQUIRE) : 0ull; }
        o[12] = kStrikeLimit;
    } else {
        for (uint32_t i = 0; i < kListPerPage; i++) {
            const uint32_t idx = (uint32_t)pl * kListPerPage + i;
            o[4 + i] = idx < kMaxEntries ? __atomic_load_n(&l[idx], __ATOMIC_ACQUIRE) : 0ull;
        }
    }
    o[0] = rc; o[1] = al_count(l);
    return rc;
}

// ---- the budget report (QueryInfo, ABI 1.10) ----------------------------------------------------------------------------------------------------------------
struct BudgetReport { uint32_t flags; uint64_t cap, avail; };
// OFF (not multi-session) or WindowServer's session: no budget applies, everything 0. Otherwise (818, C4b): the SESSION's cap (3/8 of the pools; it was the group's
// cap, 25 %, until 817), and what is available to this session now = min(session cap - held by this session, group cap - held by all non-WindowServer sessions,
// free bytes of the VRAM pools). The Metal bundle (43) reports `cap` as -[MTLDevice recommendedMaxWorkingSetSize].
// `pct` = navi48-appvram (g2::appvram_pct): the session's cap is that share of the pools (default: all of them).
inline BudgetReport budget_report(bool multi, bool isWs, bool isApp, uint64_t othersHeld, uint64_t sessHeld, uint64_t vramTotal, uint64_t poolFree, uint32_t pct) {
    BudgetReport r { 0u, 0ull, 0ull };
    if (!multi || isWs) return r;
    const uint64_t gcap = g2::others_vram_cap(vramTotal, pct), scap = g2::session_vram_cap(vramTotal, pct);
    const uint64_t groom = othersHeld >= gcap ? 0ull : gcap - othersHeld, sroom = sessHeld >= scap ? 0ull : scap - sessHeld;
    const uint64_t room = groom < sroom ? groom : sroom;
    r.flags = (uint32_t)N48N_BUDGET_VALID | (isApp ? (uint32_t)N48N_BUDGET_APP : 0u);
    r.cap = scap; r.avail = room < poolFree ? room : poolFree;
    return r;
}
inline void budget_pack(const BudgetReport &b, uint32_t *reserved) {
    reserved[N48N_INFO_R_BUDGET_FLAGS] = b.flags;
    reserved[N48N_INFO_R_BUDGET_CAP_LO] = (uint32_t)(b.cap & 0xFFFFFFFFull);   reserved[N48N_INFO_R_BUDGET_CAP_HI] = (uint32_t)(b.cap >> 32);
    reserved[N48N_INFO_R_BUDGET_AVAIL_LO] = (uint32_t)(b.avail & 0xFFFFFFFFull); reserved[N48N_INFO_R_BUDGET_AVAIL_HI] = (uint32_t)(b.avail >> 32);
}

// ---- defence in depth: what an APP session's engine calls refuse by themselves ------------------------------------------------------------------------------
enum AppCall : uint32_t { kCallReadRegs = 0u, kCallScanout = 1u, kCallOther = 2u };
constexpr bool app_call_allowed(bool isApp, uint32_t call) { return !isApp || call == (uint32_t)kCallOther; }

// ---- R6 on the CLOSE path -----------------------------------------------------------------------------------------------------------------------------------
// Called with the descriptor's retain count read BEFORE the closing session drops its own reference. A visible-VRAM BO whose descriptor has a reference beyond the BO record's
// own is still CPU-mapped by some process: with the switch ON its range must not go back to the pool (the mapping can read and write whoever is handed that range next).
// OFF: as 0.0.629 (always returned). Everything that is not visible VRAM (GTT pages belong to the descriptor, host imports to the caller, the hi pool is not CPU-mappable) returns.
// (G4 review HIGH 1a) `appsOn` is apps_on() (navi48-apps AND navi48-multisession), NOT multi_on(): with navi48-apps absent the close path frees every BO exactly as 0.0.632 did.
constexpr bool close_vram_return_ok(bool appsOn, bool isVisVram, bool hasDescriptor, uint32_t descriptorRefs) {
    return !(appsOn && isVisVram && hasDescriptor && descriptorRefs > 1u);
}
// (G4 review HIGH 1b) how many IOUserClient::removeMappingForDescriptor calls the close-time sweep makes for one BO. descriptorRefs = the descriptor's retain count read BEFORE the
// sweep takes its own reference: 1 (the BO record's, IODeviceMemory::withRange) + one per live IOMemoryMap made from it (each map retains its descriptor; clientMemoryForType's own +1 is
// released by XNU's mapClientMemory64 right after createMappingInTask). So refs - 1 maps exist at most, each removal returns one retained map, releasing it drops that map's reference
// (and unmaps it from the task if the task is alive). 0 = nothing to do: apps OFF, not visible VRAM, no descriptor, or no mapping. Bounded so a corrupt count cannot loop.
constexpr uint32_t kUnmapMaxPerBo = 256u;
constexpr uint32_t unmap_attempts(bool appsOn, bool isVisVram, bool hasDescriptor, uint32_t descriptorRefs) {
    return (appsOn && isVisVram && hasDescriptor && descriptorRefs > 1u) ? (descriptorRefs - 1u < kUnmapMaxPerBo ? descriptorRefs - 1u : kUnmapMaxPerBo) : 0u;
}

// ---- 0.0.641 (G4 review): the visible-VRAM pool -------------------------------------------------------------------------------------------------------------
// The visible pool (BAR0, about 217 MiB after the carve-outs) is what WindowServer's scanout and CPU-mapped BOs need. With apps ON a non-WindowServer session (an APP, a root tool) may hold at
// most kAppVis*MiB of it TOGETHER (a cap on top of the 25 % budget, which is measured against visible + hi VRAM), and a NO_CPU_ACCESS BO (place_decide's hiOk) is tried in the hi pool first.
constexpr uint32_t kAppVisDefaultMiB = 64u, kAppVisMinMiB = 16u, kAppVisMaxMiB = 512u;
// 0.1.174: the default follows the visible pool. A 256 MiB BAR leaves ~217 MiB visible: 64 MiB as before. A 1 GiB ReBAR leaves ~968 MiB visible: 256 MiB
// (apps no longer spill to GTT at 64 MiB on a card with room). An explicit boot-arg above the old 128 MiB maximum still leaves WindowServer kAppVisWsKeepBytes
// of the pool (never less than 128 MiB of cap): on a ~217 MiB pool the reachable maximum stays 128 MiB, exactly as before. visTotal 0 = unknown: the old rule.
constexpr uint32_t kAppVisLegacyMaxMiB = 128u, kAppVisLargeDefaultMiB = 256u;
constexpr uint64_t kAppVisLargePoolBytes = 512ull << 20, kAppVisWsKeepBytes = 256ull << 20;
constexpr uint32_t appvis_default_mib(uint64_t visTotal) { return visTotal >= kAppVisLargePoolBytes ? kAppVisLargeDefaultMiB : kAppVisDefaultMiB; }
constexpr uint64_t appvis_ceiling_bytes(uint64_t visTotal) {
    return visTotal > kAppVisWsKeepBytes + ((uint64_t)kAppVisLegacyMaxMiB << 20) ? visTotal - kAppVisWsKeepBytes : (uint64_t)kAppVisLegacyMaxMiB << 20;
}
constexpr bool appvis_arg_in_range(bool present, uint32_t mib) { return present && mib >= kAppVisMinMiB && mib <= kAppVisMaxMiB; }
// boot-arg navi48-appvis=<MiB>: in range 16..512 it is the cap (at most appvis_ceiling_bytes); absent or out of range, appvis_default_mib(visTotal).
constexpr uint64_t appvis_cap_bytes(bool present, uint32_t mib, uint64_t visTotal = 0ull) {
    return !appvis_arg_in_range(present, mib) ? (uint64_t)appvis_default_mib(visTotal) << 20
         : ((uint64_t)mib << 20) <= appvis_ceiling_bytes(visTotal) ? (uint64_t)mib << 20 : appvis_ceiling_bytes(visTotal);
}
static_assert(appvis_cap_bytes(false, 0u) == (64ull << 20) && appvis_cap_bytes(true, 128u) == (128ull << 20) && appvis_cap_bytes(true, 129u) == (128ull << 20),
              "pool unknown: the 0.0.641 rule (default 64, at most 128)");
static_assert(appvis_cap_bytes(false, 0u, 217ull << 20) == (64ull << 20) && appvis_cap_bytes(true, 512u, 217ull << 20) == (128ull << 20), "256 MiB BAR: as before");
static_assert(appvis_cap_bytes(false, 0u, 968ull << 20) == (256ull << 20) && appvis_cap_bytes(true, 512u, 968ull << 20) == (512ull << 20) &&
              appvis_cap_bytes(true, 513u, 968ull << 20) == (256ull << 20), "1 GiB ReBAR: default 256, boot-arg up to 512");
static_assert(appvis_cap_bytes(false, 0u, 512ull << 20) <= (512ull << 20) - kAppVisWsKeepBytes, "the large default always leaves WindowServer its share");
constexpr bool appvis_ok(bool appsOn, bool isWs, uint64_t held, uint64_t add, uint64_t cap) { return !appsOn || isWs || !s1c::would_exceed(held, add, cap); }
// (card) WindowServer's LARGE device-only BOs go to the hi pool first too. Since the IOSurface shadows (0.0.963 / Metal 132)
// WindowServer makes one fresh device-only VRAM BO of the surface's size (60 - 77 MiB) for every big window surface an application shows it. With the
// visible pool tried first, each one that fitted there was zeroed through BAR0 under gCliLock + the session lock: 55 - 84 ms a call (about 1.2 MiB a
// millisecond), 129 such calls in the first 4 minutes of a boot with Edge open, and WindowServer's frame calls and every other session waited behind
// them (the user: freezes in the browser's tabs; WindowServer's own events of 105 - 166 ms in the frame log). A device-only BO needs no CPU mapping,
// the hi pool is not written through BAR0, and applications' device-only BOs have always gone there first. Small ones (below kWsHiFirstBytes) and
// everything that may be CPU-mapped stay as they were: the visible pool first.
constexpr uint64_t kWsHiFirstLegacyBytes = 16ull << 20;   // 0.0.976..0.1.177 threshold (N48SH_MIN_BYTES)
constexpr uint64_t kWsHiFirstBytes = 4ull << 20;          // 0.1.178 (3B1): 4 MiB -> hi pool first for WindowServer device-only BOs (kAppVisLargeDefaultMiB stays 256u)
constexpr bool hi_first(bool appsOn, bool isWs, bool hiOk, uint64_t size) { return appsOn && hiOk && (!isWs || size >= kWsHiFirstBytes); }
static_assert(kAppVisLargeDefaultMiB == 256u && kWsHiFirstBytes == (4ull << 20) && kWsHiFirstLegacyBytes == (16ull << 20), "3B1 split invariants");
static_assert(hi_first(true, false, true, 4096ull) && hi_first(true, false, true, 80ull << 20), "an application's device-only BO: hi pool first at any size (as 0.0.641)");
static_assert(!hi_first(true, true, true, 4096ull) && !hi_first(true, true, true, kWsHiFirstBytes - 1ull), "WindowServer's small (< 4 MiB) device-only BOs: visible pool first");
static_assert(hi_first(true, true, true, kWsHiFirstBytes) && hi_first(true, true, true, kWsHiFirstLegacyBytes - 1ull) && hi_first(true, true, true, kWsHiFirstLegacyBytes) && hi_first(true, true, true, 77ull << 20),
              "WindowServer's >= 4 MiB device-only BOs: hi pool first (0.1.178)");
static_assert(!hi_first(true, true, false, 77ull << 20) && !hi_first(true, false, false, 77ull << 20), "a BO that may be CPU-mapped never starts in the hi pool");
static_assert(!hi_first(false, true, true, 77ull << 20) && !hi_first(false, false, true, 77ull << 20), "apps OFF: exactly 0.0.640 (visible first for everyone)");

// ---- 0.1.178 (Batch 3B1, v3 review Section 五 line 107): WindowServer [4 MiB, 16 MiB) hi_first telemetry -------------------------------------------------------
// Tracks WindowServer device-only allocations in [kWsHiFirstBytes, kWsHiFirstLegacyBytes) ([4 MiB, 16 MiB)) that are newly routed hi_first by 3B1:
//   - eligibleCount / eligibleBytes: WindowServer requests in [4 MiB, 16 MiB) with appsOn && hiOk
//   - hiHitCount / hiHitBytes: satisfied in vram_alloc_hi (saving BAR0 zeroing + visible-pool space)
//   - visFallbackCount / visFallbackBytes: vram_alloc_hi missed/uninited -> fell back and placed in visible pool (vram_alloc)
//   - unplacedCount: neither VRAM pool satisfied the request (both pools full/fragmented)
//   - visLargestFreeBytes / hiLargestFreeBytes (+ min watermarks): largest contiguous free block in each VRAM pool
//   - totalAllocNs / maxAllocNs: allocation + placement latency for eligible [4 MiB, 16 MiB) requests
//   - ws_mid_hi_triggered(): false when eligibleCount == 0 (explicitly formatted as "not_triggered" per v3 review line 107)
constexpr const char *kWsMidHiPropKey = "Navi48,WsHiFirst4to16M";

enum WsMidHiOutcome : uint32_t {
    kWsMidHiNotEligible = 0u,
    kWsMidHiHitHi       = 1u,
    kWsMidHiVisFallback = 2u,
    kWsMidHiUnplaced    = 3u
};

struct WsMidHiTelemetry {
    uint64_t eligibleCount;
    uint64_t eligibleBytes;
    uint64_t hiHitCount;
    uint64_t hiHitBytes;
    uint64_t visFallbackCount;
    uint64_t visFallbackBytes;
    uint64_t unplacedCount;
    uint64_t visLargestFreeBytes;
    uint64_t hiLargestFreeBytes;
    uint64_t minVisLargestFreeBytes;
    uint64_t minHiLargestFreeBytes;
    uint64_t totalAllocNs;
    uint64_t maxAllocNs;
    uint32_t poolSamples;
};

constexpr bool ws_mid_hi_eligible(bool appsOn, bool isWs, bool hiOk, uint64_t size) {
    return appsOn && isWs && hiOk && size >= kWsHiFirstBytes && size < kWsHiFirstLegacyBytes;
}
static_assert(!ws_mid_hi_eligible(true, true, true, (4ull << 20) - 1ull), "< 4 MiB is not in [4 MiB, 16 MiB)");
static_assert(ws_mid_hi_eligible(true, true, true, 4ull << 20) && ws_mid_hi_eligible(true, true, true, (16ull << 20) - 1ull), "[4 MiB, 16 MiB) WS device-only is eligible");
static_assert(!ws_mid_hi_eligible(true, true, true, 16ull << 20), ">= 16 MiB was already hi_first pre-3B1");
static_assert(!ws_mid_hi_eligible(true, false, true, 8ull << 20) && !ws_mid_hi_eligible(true, true, false, 8ull << 20) && !ws_mid_hi_eligible(false, true, true, 8ull << 20),
              "non-WS, CPU-mappable, and apps-OFF requests are excluded");

constexpr bool ws_mid_hi_triggered(const WsMidHiTelemetry &t) { return t.eligibleCount != 0ull; }

inline void ws_mid_hi_sample_pools(WsMidHiTelemetry &t, uint64_t visLargestFree, uint64_t hiLargestFree) {
    t.visLargestFreeBytes = visLargestFree;
    t.hiLargestFreeBytes  = hiLargestFree;
    if (t.poolSamples == 0u || visLargestFree < t.minVisLargestFreeBytes) t.minVisLargestFreeBytes = visLargestFree;
    if (t.poolSamples == 0u || hiLargestFree  < t.minHiLargestFreeBytes)  t.minHiLargestFreeBytes  = hiLargestFree;
    if (t.poolSamples != ~0u) t.poolSamples++;
}

inline WsMidHiOutcome ws_mid_hi_record(WsMidHiTelemetry &t,
                                       bool appsOn,
                                       bool isWs,
                                       bool hiOk,
                                       uint64_t size,
                                       bool placedHi,
                                       bool placedVis,
                                       uint64_t allocNs = 0ull,
                                       uint64_t visLargestFree = 0ull,
                                       uint64_t hiLargestFree = 0ull) {
    if (!ws_mid_hi_eligible(appsOn, isWs, hiOk, size)) return kWsMidHiNotEligible;
    t.eligibleCount++;
    t.eligibleBytes += size;
    t.totalAllocNs  += allocNs;
    if (allocNs > t.maxAllocNs) t.maxAllocNs = allocNs;
    ws_mid_hi_sample_pools(t, visLargestFree, hiLargestFree);
    if (placedHi) {
        t.hiHitCount++;
        t.hiHitBytes += size;
        return kWsMidHiHitHi;
    }
    if (placedVis) {
        t.visFallbackCount++;
        t.visFallbackBytes += size;
        return kWsMidHiVisFallback;
    }
    t.unplacedCount++;
    return kWsMidHiUnplaced;
}

constexpr bool ws_mid_hi_should_publish(const WsMidHiTelemetry &t, WsMidHiOutcome out, uint64_t sinceLastPublishNs) {
    return (out != kWsMidHiHitHi && (t.visFallbackCount + t.unplacedCount) <= 16ull) ||
           t.eligibleCount <= 16ull || (t.eligibleCount & 63ull) == 0ull ||
           sinceLastPublishNs >= 1000000000ull;
}

inline size_t ws_mid_hi_format(const WsMidHiTelemetry &t, char *buf, size_t cap) {
    if (buf == nullptr || cap == 0u) return 0u;
    const uint64_t avgUs = t.eligibleCount != 0ull ? (t.totalAllocNs / t.eligibleCount) / 1000ull : 0ull;
    const uint64_t totUs = t.totalAllocNs / 1000ull;
    const uint64_t maxUs = t.maxAllocNs / 1000ull;
    const int n = snprintf(
        buf, cap,
        "status=%s note=%s band=[4MiB,16MiB) threshold_kib=%llu appvis_large_mib=%u "
        "eligible=%llu(%lluKiB) hi_hit=%llu(%lluKiB) vis_fallback=%llu(%lluKiB) unplaced=%llu "
        "vis_max_contig_kib=%llu(min=%llu) hi_max_contig_kib=%llu(min=%llu) "
        "alloc_us_total=%llu alloc_us_avg=%llu alloc_us_max=%llu",
        ws_mid_hi_triggered(t) ? "triggered" : "not_triggered",
        ws_mid_hi_triggered(t) ? "active_4_to_16_mib_diversion" : "未触发优化(0_eligible_4_to_16_mib_ws_hi_allocs)",
        static_cast<unsigned long long>(kWsHiFirstBytes >> 10),
        static_cast<unsigned>(kAppVisLargeDefaultMiB),
        static_cast<unsigned long long>(t.eligibleCount),
        static_cast<unsigned long long>(t.eligibleBytes >> 10),
        static_cast<unsigned long long>(t.hiHitCount),
        static_cast<unsigned long long>(t.hiHitBytes >> 10),
        static_cast<unsigned long long>(t.visFallbackCount),
        static_cast<unsigned long long>(t.visFallbackBytes >> 10),
        static_cast<unsigned long long>(t.unplacedCount),
        static_cast<unsigned long long>(t.visLargestFreeBytes >> 10),
        static_cast<unsigned long long>(t.minVisLargestFreeBytes >> 10),
        static_cast<unsigned long long>(t.hiLargestFreeBytes >> 10),
        static_cast<unsigned long long>(t.minHiLargestFreeBytes >> 10),
        static_cast<unsigned long long>(totUs),
        static_cast<unsigned long long>(avgUs),
        static_cast<unsigned long long>(maxUs));
    if (n < 0) { buf[0] = '\0'; return 0u; }
    return static_cast<size_t>(n) >= cap ? cap - 1u : static_cast<size_t>(n);
}
// ---- roadmap-4k160 804 (A1/K2): WindowServer's own VRAM ceiling ----------------------------------------------------------------------------------------------
// Every budget above exempts WindowServer. At 11:25 (and 08:31, 10:31) a DP fail-closed was followed within seconds by WindowServer taking 340 MiB -> 15.2 GB
// of VRAM (visible + hi, both pools empty) without submitting GPU work, and the machine reset about a minute later. Normal use is 0.3-0.5 GB. The ceiling turns
// that runaway into ordinary BoCreate NoMemory answers in WindowServer instead of an exhausted card. boot-arg navi48-wsvram=<MiB>: in range 2048..14336 it is
// the ceiling; absent or out of range, the default 8192 MiB. It counts the session's VRAM BOs (vis + hi); GTT and host imports keep their own caps.
constexpr uint32_t kWsVramDefaultMiB = 8192u, kWsVramMinMiB = 2048u, kWsVramMaxMiB = 14336u;
constexpr uint64_t wsvram_cap_bytes(bool present, uint32_t mib) { return (uint64_t)((present && mib >= kWsVramMinMiB && mib <= kWsVramMaxMiB) ? mib : kWsVramDefaultMiB) << 20; }
constexpr bool wsvram_ok(bool isWs, uint64_t held, uint64_t add, uint64_t cap) { return !isWs || !s1c::would_exceed(held, add, cap); }
// Bounded refusal log: the first 8, then every 1024th.
constexpr bool wsvram_log(uint64_t refusalsBefore) { return refusalsBefore < 8u || (refusalsBefore & 1023u) == 0u; }

// Does a non-WindowServer BO count against the visible cap? Yes when it was placed in the visible pool (not hi, not GTT) with apps ON.
constexpr bool appvis_counts(bool appsOn, bool isWs, bool placedVisible) { return appsOn && !isWs && placedVisible; }

// ---- 0.0.641: the "open refused" log line --------------------------------------------------------------------------------------------------------------------
// Every Metal-enumerating process of a user session probes the N48N open (the bundle's gate), so with the switches off the kernel logged one line per process. At most kLogPerSec lines
// per second; a window that dropped lines reports "N suppressed" once, at the start of the next window. One 64-bit word (second | lines used << 32 | suppressed << 48) so a CAS loop can
// advance it without a lock. A log-only rate limiter: nothing else reads it.
constexpr uint32_t kLogPerSec = 5u;
inline uint64_t log_gate_step(uint64_t w, uint64_t nowSec, bool *admit, uint32_t *suppressedBefore) {
    const uint64_t sec = w & 0xFFFFFFFFull; const uint32_t used = (uint32_t)((w >> 32) & 0xFFFFu), supp = (uint32_t)((w >> 48) & 0xFFFFu);
    *suppressedBefore = 0u;
    if ((nowSec & 0xFFFFFFFFull) != sec) { *suppressedBefore = supp; *admit = true; return (nowSec & 0xFFFFFFFFull) | (1ull << 32); }
    if (used < kLogPerSec) { *admit = true; return w + (1ull << 32); }
    *admit = false; return supp < 0xFFFFu ? w + (1ull << 48) : w;
}

} // namespace g4
} // namespace n48native
