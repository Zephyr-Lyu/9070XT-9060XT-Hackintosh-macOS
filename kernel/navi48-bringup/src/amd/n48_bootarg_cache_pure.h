//
//  n48_bootarg_cache_pure.h - roadmap-4k160 0.0.948: boot arguments are read ONCE. Pure (host-tested: tests/bootarg_cache_test.cpp).
//
//  Measured 17 Nov 2026 (spindump of WindowServer with kernel stacks while a video played): 419 of 935 on-CPU kernel samples of
//  WindowServer (0.84 s of 5 s; 98 % of the kernel time of the thread that presents frames to the 160 Hz display) were in
//  PE_parse_boot_argn / strncmp. Dozens of small switch readers in this driver ("is this trial armed?", "which DAL level?") call
//  PE_parse_boot_argn every time they are asked, and the display's health checks ask them many times per frame; the boot-args
//  line of this machine has about 45 entries, and every call walks all of it.
//
//  The boot arguments cannot change after boot, so the first answer for a (name, size) is kept and replayed: the same return
//  value and exactly the bytes the real call wrote (nothing is written for an absent argument, as the real call does). Every
//  PE_parse_boot_argn of the driver goes through this (src/n48_bootarg_cache.h is force-included); a name too long for the
//  table, a size over 8 bytes or a full table simply use the real call.
//
#ifndef N48_BOOTARG_CACHE_PURE_H
#define N48_BOOTARG_CACHE_PURE_H
#include <stdint.h>

namespace n48bootarg {

constexpr uint32_t kSlots = 256u;       // a power of two; the driver has about 120 distinct names
constexpr uint32_t kNameMax = 44u;      // longest name kept (the longest today is 31)
constexpr uint32_t kValueMax = 8u;
enum : uint32_t { kEmpty = 0u, kFilling = 1u, kReady = 2u };

struct Entry {
    volatile uint32_t state;            // kEmpty -> kFilling (one claimer, CAS) -> kReady (never changes again)
    uint32_t hash;
    uint8_t len, size, present, pad;
    char name[kNameMax];
    uint8_t bytes[kValueMax];
};
static_assert(sizeof(Entry) == 64u && (kSlots & (kSlots - 1u)) == 0u, "one cache line per entry, a power-of-two table");

// Length of the name, or kNameMax + 1 when it does not fit; and its hash (FNV-1a), in one walk.
inline uint32_t name_len_hash(const char *name, uint32_t *hash) {
    uint32_t h = 2166136261u, n = 0;
    while (name[n] != 0) {
        if (n == kNameMax) { *hash = 0u; return kNameMax + 1u; }
        h = (h ^ (uint8_t)name[n]) * 16777619u;
        n++;
    }
    *hash = h;
    return n;
}
inline bool name_is(const Entry &e, const char *name, uint32_t len) {
    if (e.len != len) return false;
    for (uint32_t i = 0; i < len; i++) if (e.name[i] != name[i]) return false;
    return true;
}

// The cached PE_parse_boot_argn. `real(name, value, size)` is the kernel's function; `claim(&state)` is an atomic compare-and-swap
// kEmpty -> kFilling; `publish(&state)` an atomic store of kReady; `load(&state)` an atomic load.
template <class Real, class Claim, class Publish, class Load>
inline bool parse(Entry *table, const char *name, void *value, int size, Real real, Claim claim, Publish publish, Load load) {
    if (name == nullptr || value == nullptr || size <= 0 || (uint32_t)size > kValueMax) return real(name, value, size);
    uint32_t hash = 0;
    const uint32_t len = name_len_hash(name, &hash);
    if (len == 0u || len > kNameMax) return real(name, value, size);
    uint8_t *const out = static_cast<uint8_t *>(value);
    for (uint32_t probe = 0; probe < kSlots; probe++) {
        Entry &e = table[(hash + probe) & (kSlots - 1u)];
        const uint32_t st = load(&e.state);
        if (st == kReady) {
            if (e.hash == hash && e.size == (uint8_t)size && name_is(e, name, len)) {
                if (e.present) for (int i = 0; i < size; i++) out[i] = e.bytes[i];
                return e.present != 0u;
            }
            continue;                    // another name (or the same name read with another size)
        }
        if (st == kFilling) continue;    // someone is writing this slot: it may be another name; a second entry of ours is harmless
        if (!claim(&e.state)) { probe--; continue; }   // lost the race for this empty slot: look at it again
        const bool present = real(name, value, size);
        e.hash = hash; e.len = (uint8_t)len; e.size = (uint8_t)size; e.present = present ? 1u : 0u; e.pad = 0u;
        for (uint32_t i = 0; i < len; i++) e.name[i] = name[i];
        if (present) for (int i = 0; i < size; i++) e.bytes[i] = out[i];
        publish(&e.state);
        return present;
    }
    return real(name, value, size);      // the table is full
}

}  // namespace n48bootarg
#endif
