//
//  native_appident_pure.h - 0.1.165: WHICH program an application session belongs to, beyond its name. Pure (no kernel headers;
//  host-tested by tests/appident_test.cpp). The kernel half is native_appident.cpp; the root service that fills the table is
//  services/navi48/apps/apps2.py.
//
//  Until 0.1.164 the allow-list (native_g4_pure.h) admitted a process by the first 16 characters of its executable NAME alone:
//  a program compiled or copied under the name "Chess" got a session on the card. The name list stays (it is the first filter,
//  the early NVRAM list and the strike table key on it), and a second table of IDENTITY PINS decides once the root service has
//  filled and armed it. A listed name is then admitted only if the opening process is one of:
//    S  a program of the sealed system volume or of a system cryptex whose FILE has the listed name (system_path and
//       file_is_name below; no pin needed),
//    T  signed with a pinned TEAM identifier, with a signature the kernel holds valid (the service pins the team of every
//       discovered application that has one; a copy with another signature, or none, does not carry that team),
//    P  running from a pinned PATH: the executable's own path or any folder above it (the service pins the bundle folder of a
//       discovered application without a team identifier, i.e. an ad-hoc signed or unsigned one),
//    N  pinned by NAME only: a hand-kept name for which the service found no place at all. This is the old rule, kept so that
//       such an entry still works; the service reports every one of them.
//  A pin is 120 bits of SHA-256 over (kind, text), sent as two 60-bit words through the existing `appallow` verb (accel action
//  104, root only): 60 bits of FNV-1a, the name key's hash, would let a chosen path collide with a pinned one.
//
//  Fail-safe: the table decides only while it is ARMED. Before the service's first commit of a boot, with an older service, or
//  when the kernel lacks the functions the check needs, the name alone decides exactly as in 0.1.164; a session admitted that
//  way is checked once when the table is armed and is refused from then on if it does not pass.
//
#ifndef NATIVE_APPIDENT_PURE_H
#define NATIVE_APPIDENT_PURE_H
#include <stdint.h>
#include <stddef.h>
#include "../Navi48AppKey.h"

namespace n48native {
namespace ident {

// ---- SHA-256 (FIPS 180-4), self-contained: the same bytes in the kernel, in the host test and in Python's hashlib ------------
struct Sha256 { uint32_t h[8]; uint8_t buf[64]; uint64_t len; uint32_t fill; };
inline uint32_t sha_rotr(uint32_t x, unsigned n) { return (x >> n) | (x << (32u - n)); }
inline void sha_block(uint32_t *h, const uint8_t *p) {
    static const uint32_t k[64] = {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
        0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
        0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
        0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
        0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
        0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u };
    uint32_t w[64];
    for (unsigned i = 0; i < 16; i++) w[i] = ((uint32_t)p[4 * i] << 24) | ((uint32_t)p[4 * i + 1] << 16) | ((uint32_t)p[4 * i + 2] << 8) | (uint32_t)p[4 * i + 3];
    for (unsigned i = 16; i < 64; i++) {
        const uint32_t s0 = sha_rotr(w[i - 15], 7) ^ sha_rotr(w[i - 15], 18) ^ (w[i - 15] >> 3), s1 = sha_rotr(w[i - 2], 17) ^ sha_rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
    for (unsigned i = 0; i < 64; i++) {
        const uint32_t t1 = hh + (sha_rotr(e, 6) ^ sha_rotr(e, 11) ^ sha_rotr(e, 25)) + ((e & f) ^ (~e & g)) + k[i] + w[i];
        const uint32_t t2 = (sha_rotr(a, 2) ^ sha_rotr(a, 13) ^ sha_rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}
inline void sha_init(Sha256 &c) {
    static const uint32_t iv[8] = { 0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au, 0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u };
    for (unsigned i = 0; i < 8; i++) c.h[i] = iv[i];
    c.len = 0; c.fill = 0;
}
inline void sha_update(Sha256 &c, const void *data, size_t n) {
    const uint8_t *p = static_cast<const uint8_t *>(data);
    c.len += n;
    while (n != 0) {
        c.buf[c.fill++] = *p++; n--;
        if (c.fill == 64u) { sha_block(c.h, c.buf); c.fill = 0; }
    }
}
inline void sha_final(Sha256 &c, uint8_t out[32]) {
    const uint64_t bits = c.len * 8ull;
    uint8_t pad = 0x80; sha_update(c, &pad, 1);
    pad = 0; while (c.fill != 56u) sha_update(c, &pad, 1);
    uint8_t l[8]; for (unsigned i = 0; i < 8; i++) l[i] = (uint8_t)(bits >> (56u - 8u * i));
    sha_update(c, l, 8);
    for (unsigned i = 0; i < 8; i++) { out[4 * i] = (uint8_t)(c.h[i] >> 24); out[4 * i + 1] = (uint8_t)(c.h[i] >> 16); out[4 * i + 2] = (uint8_t)(c.h[i] >> 8); out[4 * i + 3] = (uint8_t)c.h[i]; }
}

// ---- a pin ------------------------------------------------------------------------------------------------------------------
// 120 bits of SHA-256('navi48-appident-1' NUL, kind, text): lo = digest bytes 0..7, hi = bytes 8..15, both little-endian and cut
// to 60 bits (what one `appallow` argument carries). The all-zero pair marks nothing and is never a pin (lo becomes 1).
struct Key { uint64_t lo, hi; };
constexpr bool key_eq(const Key &a, const Key &b) { return a.lo == b.lo && a.hi == b.hi; }
constexpr bool key_none(const Key &a) { return a.lo == 0ull && a.hi == 0ull; }
enum Kind : uint8_t { kKindTeam = 'T', kKindPath = 'P', kKindName = 'N' };
constexpr size_t kTextMax = 1024;   // MAXPATHLEN
inline Key key_of(uint8_t kind, const char *text, size_t n) {
    // Hashed with its NUL. Written in two pieces because it is a hash domain, not a switch: tools/dev/list-boot-switches.py lists every
    // quoted navi48-* name in the driver sources as a boot switch.
    static const char dom[] = "navi48" "-appident-1";
    Sha256 c; sha_init(c);
    sha_update(c, dom, sizeof dom); sha_update(c, &kind, 1); sha_update(c, text, n < kTextMax ? n : kTextMax);
    uint8_t d[32]; sha_final(c, d);
    Key k { 0ull, 0ull };
    for (unsigned i = 0; i < 8; i++) { k.lo |= (uint64_t)d[i] << (8u * i); k.hi |= (uint64_t)d[8 + i] << (8u * i); }
    k.lo &= N48A_KEY_MASK; k.hi &= N48A_KEY_MASK;
    if (key_none(k)) k.lo = 1ull;
    return k;
}
inline size_t text_len(const char *s, size_t max) { size_t n = 0; while (n < max && s[n] != 0) n++; return n; }

// ---- paths ------------------------------------------------------------------------------------------------------------------
inline bool starts(const char *p, size_t n, const char *pre) { size_t i = 0; for (; pre[i] != 0; i++) if (i >= n || p[i] != pre[i]) return false; return true; }
// A program of the sealed system volume or of a system cryptex, by the path the KERNEL reports for the running executable
// (never by a path a process names). Nothing a user, or root with the system volume sealed, can write: /System without its
// /System/Volumes (the data volume and others are mounted there), the cryptexes below /System/Volumes/Preboot/Cryptexes,
// /usr without /usr/local, /bin, /sbin - and without the folders below /System and /usr that are FIRMLINKS into the data
// volume (/usr/share/firmlinks on 26.x; root-owned there, but not sealed).
inline bool system_path(const char *p, size_t n) {
    if (starts(p, n, "/System/Volumes/")) return starts(p, n, "/System/Volumes/Preboot/Cryptexes/");
    static const char *const data[] = { "/usr/local/", "/usr/libexec/cups/", "/usr/share/snmp/", "/System/Library/Caches/", "/System/Library/Assets/",
                                        "/System/Library/AssetsV2/", "/System/Library/PreinstalledAssets/", "/System/Library/PreinstalledAssetsV2/",
                                        "/System/Library/Speech/", "/System/Library/CoreServices/CoreTypes.bundle/Contents/Library/" };
    for (const char *d : data) if (starts(p, n, d)) return false;
    return starts(p, n, "/System/") || starts(p, n, "/usr/") || starts(p, n, "/bin/") || starts(p, n, "/sbin/");
}
// Is the executable FILE's own name (the last part of the kernel-reported path, cut to the 16 bytes the allow-list keeps) the name
// the process was looked up under? For a program of the system volume the two are the same today: the name the driver reads
// (proc_name) is set from the file at exec, and sysctl kern.procname does not change it (tried on the card, 11 Dec 2026, kernel
// 25.6.0: /usr/bin/osascript renamed itself to "Chess" from a script, libproc showed the new name, and the driver still saw
// "osascript" and refused it as not listed). The rule is kept so that "a program of the system volume with a listed name" means
// the FILE whatever a later kernel lets a process call itself: a script host of the system volume (osascript can call IOKit from
// a script) must never be admitted as a listed name it took.
inline bool file_is_name(const char *path, size_t n, const char *comm) {
    if (path == nullptr || comm == nullptr) return false;
    size_t b = n; while (b > 0 && path[b - 1] != '/') b--;
    const size_t fl = (n - b) < (size_t)N48A_COMM_MAX ? (n - b) : (size_t)N48A_COMM_MAX, cl = text_len(comm, N48A_COMM_MAX);
    if (fl == 0 || fl != cl) return false;
    for (size_t i = 0; i < fl; i++) if (path[b + i] != comm[i]) return false;
    return true;
}
// The data volume is also reachable as /System/Volumes/Data/...; pins are made from the short form. Returns the offset to skip.
inline size_t data_prefix(const char *p, size_t n) {
    static const char pre[] = "/System/Volumes/Data";
    const size_t l = sizeof pre - 1;
    return (starts(p, n, pre) && n > l && p[l] == '/') ? l : 0;
}
// The pins a path can match: the path itself and every folder above it except "/" (so one pin on an application's bundle
// folder covers its helpers). Shortest first; at most `max` keys: when the path is deeper, the deepest folders are left out
// but never the full path. Returns the number written; 0 for a path that is not absolute.
constexpr uint32_t kMaxPathKeys = 40u;
inline uint32_t path_keys(const char *path, size_t n, Key *out, uint32_t max) {
    if (path == nullptr || max == 0u) return 0u;
    if (n > kTextMax) return 0u;
    const size_t skip = data_prefix(path, n);
    const char *p = path + skip; n -= skip;
    while (n > 1 && p[n - 1] == '/') n--;
    if (n < 2 || p[0] != '/') return 0u;
    uint32_t k = 0;
    for (size_t i = 1; i < n && k + 1u < max; i++)
        if (p[i] == '/') out[k++] = key_of(kKindPath, p, i);
    out[k++] = key_of(kKindPath, p, n);
    return k;
}

// ---- the table and the verb ---------------------------------------------------------------------------------------------------
// accel action 104 (`appallow`), new operations in the same argument (bits 60..63 = operation, 0..59 = payload). An older kernel
// answers BadArgument to all three (native_g4_pure.h args_ok knows operations 1..4 only), which the service reads as "no
// identity check in this driver"; an older service never sends them, so the table is never armed and the name decides.
constexpr uint64_t kOpLo = 5ull;    // payload = the low word of a pin; kept until the ADD that follows
constexpr uint64_t kOpAdd = 6ull;   // payload = the high word: (low, high) goes into the table being FILLED (not the live one)
constexpr uint64_t kOpCtl = 7ull;   // payload = sub-operation (bits 0..7) | value << 8
enum Ctl : uint64_t { kCtlBegin = 1ull, kCtlCommit = 2ull, kCtlDisarm = 3ull, kCtlStat = 4ull };
constexpr uint32_t kMaxPins = 4096u;
constexpr uint64_t op_of(uint64_t arg) { return arg >> N48A_OP_SHIFT; }
constexpr uint64_t payload_of(uint64_t arg) { return arg & N48A_KEY_MASK; }
constexpr uint64_t ctl_arg(uint64_t sub, uint64_t value) { return (kOpCtl << N48A_OP_SHIFT) | ((value << 8) & N48A_KEY_MASK) | (sub & 0xFFull); }
constexpr bool is_ident_op(uint64_t arg) { return op_of(arg) >= kOpLo && op_of(arg) <= kOpCtl; }
constexpr bool args_ok(uint64_t arg) {
    return op_of(arg) == kOpLo || op_of(arg) == kOpAdd ||
           (op_of(arg) == kOpCtl && ((payload_of(arg) & 0xFFull) == kCtlCommit ? (payload_of(arg) >> 8) <= (uint64_t)kMaxPins
                                     : ((payload_of(arg) & 0xFFull) >= kCtlBegin && (payload_of(arg) & 0xFFull) <= kCtlStat && (payload_of(arg) >> 8) == 0ull)));
}
static_assert(!is_ident_op(((uint64_t)N48A_OP_ADD << N48A_OP_SHIFT) | 5ull) && !is_ident_op(((uint64_t)N48A_OP_REMOVE << N48A_OP_SHIFT) | 5ull) &&
              !is_ident_op((uint64_t)N48A_OP_LIST << N48A_OP_SHIFT) && !is_ident_op((uint64_t)N48A_OP_STRIKES << N48A_OP_SHIFT),
              "the four operations of 0.1.164 keep their path");
static_assert(is_ident_op(ctl_arg(kCtlStat, 0)) && args_ok(ctl_arg(kCtlCommit, kMaxPins)) && !args_ok(ctl_arg(kCtlCommit, kMaxPins + 1ull)) && !args_ok(ctl_arg(0, 0)) &&
              !args_ok(ctl_arg(5, 0)) && !args_ok(ctl_arg(kCtlBegin, 1)) && !is_ident_op(8ull << N48A_OP_SHIFT), "the control word");

// The verb's codes (o[0]). 0..5 are native_g4_pure.h's AllowCode numbers with the same meaning.
enum Code : uint32_t { kOk = 0u, kOff = 1u, kBadArg = 2u, kFull = 3u, kExists = 4u, kSequence = 6u, kUnsupported = 7u };
// o[4]: what the kernel can do and what it is doing.
enum Flag : uint64_t { kFlagArmed = 1ull, kFlagFilling = 2ull, kFlagSwitchOn = 0x100ull, kFlagCanPath = 0x200ull, kFlagCanTeam = 0x400ull };

struct Table { Key e[kMaxPins]; uint32_t n; };
inline bool tab_contains(const Table &t, const Key &k) {
    for (uint32_t i = 0; i < t.n && i < kMaxPins; i++) if (key_eq(t.e[i], k)) return true;
    return false;
}
// tab[live] is what opens are checked against; tab[live ^ 1] is the one being filled. COMMIT swaps them in one step, so an open
// sees the old table or the new one, never a half-filled one, and a fill that breaks off changes nothing.
struct State { Table tab[2]; uint32_t live; bool armed, filling, haveLo; uint64_t lo, commits; };
constexpr uint32_t kOutN = 13u;   // = Navi48Bringup::kAccelExtraScalars
// switchOn: boot-arg navi48-appident is not 0. canPath / canTeam: the kernel functions the check needs are present.
// Without canPath nothing can be armed (every application without a team identifier would be refused).
inline uint32_t verb(State &st, bool switchOn, bool canPath, bool canTeam, uint64_t arg, uint64_t *o) {
    for (uint32_t i = 0; i < kOutN; i++) o[i] = 0ull;
    const uint64_t op = op_of(arg), pay = payload_of(arg), sub = pay & 0xFFull, val = pay >> 8;
    uint32_t rc = kOk;
    Table &fill = st.tab[st.live ^ 1u];
    if (!is_ident_op(arg) || !args_ok(arg)) rc = kBadArg;
    else if (op == kOpCtl && sub == kCtlStat) rc = kOk;
    else if (!switchOn) rc = kOff;
    else if (op == kOpLo) {
        if (!st.filling) rc = kSequence; else { st.lo = pay; st.haveLo = true; }
    } else if (op == kOpAdd) {
        const Key k { st.lo, pay };
        if (!st.filling || !st.haveLo) rc = kSequence;
        else {
            st.haveLo = false;
            if (key_none(k)) rc = kBadArg;
            else if (tab_contains(fill, k)) rc = kExists;
            else if (fill.n >= kMaxPins) rc = kFull;
            else fill.e[fill.n++] = k;
        }
    } else if (sub == kCtlBegin) { fill.n = 0u; st.filling = true; st.haveLo = false; }
    else if (sub == kCtlCommit) {
        if (!canPath) rc = kUnsupported;
        else if (!st.filling || st.haveLo || (uint64_t)fill.n != val) rc = kSequence;   // the count is the service's own: a fill that lost a word, or two writers, do not commit
        else { st.live ^= 1u; st.armed = true; st.filling = false; st.commits++; }
    } else { st.armed = false; st.filling = false; st.haveLo = false; }   // kCtlDisarm: the name decides again (the table is kept, unused)
    o[0] = rc; o[1] = st.tab[st.live].n; o[2] = op; o[3] = kMaxPins;
    o[4] = (st.armed ? kFlagArmed : 0ull) | (st.filling ? kFlagFilling : 0ull) | (switchOn ? kFlagSwitchOn : 0ull) | (canPath ? kFlagCanPath : 0ull) | (canTeam ? kFlagCanTeam : 0ull);
    o[5] = st.tab[st.live ^ 1u].n; o[6] = st.commits;
    return rc;
}

// ---- the decision -------------------------------------------------------------------------------------------------------------
// What the kernel found out about the opening process, by itself (native_appident.cpp): nothing here is a claim of the process.
struct Facts {
    bool system;                // the executable's path is system_path()
    bool fileIsName;            // the executable file's own name is the name the process was looked up under (file_is_name)
    bool teamValid; Key team;   // a team identifier AND a signature the kernel holds valid right now
    uint32_t nPath; Key path[kMaxPathKeys];
    Key name;                   // the 16-character executable name (the old identity)
};
enum Verdict : uint32_t { kUnarmed = 0u, kBySystem = 1u, kByTeam = 2u, kByPath = 3u, kByName = 4u, kRefused = 5u, kVerdictCount = 6u };
inline uint32_t decide(bool armed, const Table &t, const Facts &f) {
    if (!armed) return kUnarmed;
    if (f.system && f.fileIsName) return kBySystem;   // the system's own program of that name, not a system program that took the name
    if (f.teamValid && tab_contains(t, f.team)) return kByTeam;
    for (uint32_t i = 0; i < f.nPath && i < kMaxPathKeys; i++) if (tab_contains(t, f.path[i])) return kByPath;
    if (tab_contains(t, f.name)) return kByName;
    return kRefused;
}
constexpr bool admitted(uint32_t verdict) { return verdict != (uint32_t)kRefused; }
constexpr const char *verdict_text(uint32_t v) {
    return v == kUnarmed ? "by name only (the identity table is not armed)" : v == kBySystem ? "a program of the system volume" : v == kByTeam ? "its signature's team is pinned" :
           v == kByPath ? "its place on disk is pinned" : v == kByName ? "pinned by name only" : "REFUSED: the name is listed, this program is not the one the list means";
}
// macOS's own video services are admitted without a list entry (0.1.72). When the kernel can tell where the executable runs
// from, that holds for the system's own copy only (`system` = system_path AND file_is_name); when it cannot, as before.
constexpr bool builtin_ok(bool canPath, bool system) { return !canPath || system; }
// A session that was admitted by name before the table was armed is checked once, at its first call after the arming.
constexpr bool late_check_due(bool pending, bool armed) { return pending && armed; }
// A session admitted by its team stays only while the process's signature stays valid (a signed program whose pages were
// changed on disk loses the valid bit when the changed page is first used, which can be after the open).
constexpr bool sig_recheck_due(uint32_t verdict) { return verdict == (uint32_t)kByTeam; }

}  // namespace ident
}  // namespace n48native
#endif
