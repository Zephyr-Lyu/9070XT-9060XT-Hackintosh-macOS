// native_shadow_pure.h — who may attach to a shared VRAM shadow of an IOSurface (selector 48). No kernel headers: host-tested by
// tests/shadow_token_test.cpp.
//
// Until kernel 0.1.164 a session attached to a shadow by the surface's NUMBER and geometry alone. IOSurface numbers are small and reused
// (255, 257, ... on the test Mac), so any process with access to the card could attach to the shadow of a surface it does not hold and read
// or change another application's window pixels through its own GPU work.
//
// From 0.1.164 every record carries a random 64-bit TOKEN made by the kernel. The process that creates the record reads the token (selector
// 49 op 4, through its own bound BO) and stores it ON THE IOSURFACE (IOSurfaceSetValue). A process that really holds the surface reads it
// there (IOSurfaceCopyValue) and passes it to the bind; macOS refuses IOSurfaceLookup of a surface the process was not given (measured: a
// sweep of ids 1..2999 from an ordinary process opened none), so a process that does not hold the surface cannot learn the token. The token
// is therefore exactly as secret as the surface's own pixels.
//
// Rules (all under gCliLock in the caller):
//   - a bind attaches ONLY to the record with the same geometry AND the same non-zero token;
//   - with no such record the caller creates a NEW record (when it may create), also when an older record has the same number and
//     geometry: that one belongs to a surface that had this number before, or to a process that guessed it. Two records of one key can
//     coexist; a record is reached only through a BO bound to it;
//   - a call without the token flag (a bundle older than Metal 289) neither attaches nor creates: it gets "none" and draws without
//     a shadow, as it does for a surface below the size limit.
//
// How the token travels: the shipped RADV library passes selector 48 only with exactly SEVEN input words (ac_darwin_kext.c,
// acd_kext_call), so the token cannot be an eighth word. The words bytesPerRow [3] and pixel format [4] are 32-bit values; with
// flags bit 2 (kFlagToken) their upper halves carry the token: [3] = bpr | token_lo << 32, [4] = pf | token_hi << 32.
#pragma once
#include <stdint.h>

namespace n48native { namespace shadow {

constexpr uint64_t kProtoTokens = 1ull;   // selector 49 op 2, out[2]: this kernel wants the token word (a kernel before 0.1.164 leaves 0)

constexpr uint64_t kFlagToken = 4ull;     // selector 48 flags: the upper halves of words [3] and [4] carry the token
constexpr uint64_t kFlagsAll = 7ull;      // 1 may create, 2 test, 4 token

struct Key { uint32_t sid, w, h, bpr, pf; uint64_t alloc; };

// The token out of the two words, which are cut back to their 32-bit values. Without the flag the words stay as they are (the caller's
// 32-bit check then refuses a word with upper bits, as every kernel before did).
inline uint64_t take_token(uint64_t flags, uint64_t &bprWord, uint64_t &pfWord) {
    if ((flags & kFlagToken) == 0ull) return 0ull;
    const uint64_t t = (bprWord >> 32) | ((pfWord >> 32) << 32);
    bprWord &= 0xFFFFFFFFull; pfWord &= 0xFFFFFFFFull;
    return t;
}
inline void put_token(uint64_t token, uint64_t &bprWord, uint64_t &pfWord) {   // what the bundle does (metal/navi48metal/n48_shadowtoken.h)
    bprWord = (bprWord & 0xFFFFFFFFull) | ((token & 0xFFFFFFFFull) << 32);
    pfWord = (pfWord & 0xFFFFFFFFull) | ((token >> 32) << 32);
}

// Rec needs: rid (0 = free), sid, w, h, bpr, pf, alloc, token.
template <class Rec> inline int attach_index(const Rec *t, uint32_t n, const Key &k, uint64_t token) {
    if (token == 0ull) return -1;
    for (uint32_t i = 0; i < n; i++) {
        const Rec &x = t[i];
        if (x.rid != 0u && x.token == token && x.sid == k.sid && x.w == k.w && x.h == k.h && x.bpr == k.bpr && x.pf == k.pf && x.alloc == k.alloc) return (int)i;
    }
    return -1;
}

enum Verdict : uint32_t { kAttach = 0u, kCreate = 1u, kNone = 2u };
inline Verdict verdict(bool tokenForm, int attachIdx, bool mayCreate) {
    if (!tokenForm) return kNone;
    if (attachIdx >= 0) return kAttach;
    return mayCreate ? kCreate : kNone;
}

// A token for a new record from 64 random bits: never 0, never one a live record already has. `bump` only matters for a repeated draw.
template <class Rec> inline bool token_usable(const Rec *t, uint32_t n, uint64_t tok) {
    if (tok == 0ull) return false;
    for (uint32_t i = 0; i < n; i++) if (t[i].rid != 0u && t[i].token == tok) return false;
    return true;
}

} }
