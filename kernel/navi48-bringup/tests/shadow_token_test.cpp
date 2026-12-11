// shadow_token_test.cpp (0.1.164): a shared VRAM shadow of an IOSurface is attached only with its token (amd/native_shadow_pure.h).
// Build: c++ -std=c++17 -Isrc -Isrc/amd tests/shadow_token_test.cpp -o /tmp/shadow_token_test   (run from kernel/navi48-bringup)
#include "native_shadow_pure.h"
#include "source_text.h"
#include <cstdio>
#include <cstring>
#include <string>
using namespace n48native::shadow;
static unsigned long checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

// The kernel's table and bind, modelled with the same pure rules (no GPU work): what a process gets back.
struct Rec { uint32_t rid, sid, w, h, bpr, pf, refs; uint64_t alloc, token; };
struct Model {
    Rec t[8]; uint32_t nextRid = 1; uint64_t rnd = 0x9E3779B97F4A7C15ull;
    Model() { memset(t, 0, sizeof t); }
    uint64_t draw() { rnd ^= rnd << 13; rnd ^= rnd >> 7; rnd ^= rnd << 17; return rnd; }
    // returns the status word; *rid = the record the caller's BO is bound to afterwards (0 = none)
    uint32_t bind(const Key &k, uint64_t token, bool tokenForm, bool mayCreate, uint32_t *rid) {
        *rid = 0;
        const int ai = attach_index(t, 8, k, token);
        switch (verdict(tokenForm, ai, mayCreate)) {
        case kAttach: t[ai].refs++; *rid = t[ai].rid; return 0;
        case kNone: return 2;
        case kCreate: break;
        }
        for (Rec &x : t) if (x.rid == 0) {
            uint64_t tk = 0; while (!token_usable(t, 8, tk)) tk = draw();
            x = Rec{ nextRid++, k.sid, k.w, k.h, k.bpr, k.pf, 1, k.alloc, tk }; *rid = x.rid; return 1;
        }
        return 3;
    }
    uint64_t token_of(uint32_t rid) { for (Rec &x : t) if (x.rid == rid) return x.token; return 0; }
    void put(uint32_t rid) { for (Rec &x : t) if (x.rid == rid && --x.refs == 0) memset(&x, 0, sizeof x); }
};

int main() {
    const Key win{ 255, 3840, 2160, 15360, 0x42475241, 33177600ull };   // a 4K BGRA window surface, number 255
    uint32_t rid = 0;

    {   // the honest path: the application creates, stores the token on the surface, WindowServer reads it there and attaches
        Model m; uint64_t onSurface = 0;
        CHECK(m.bind(win, onSurface, true, true, &rid) == 1); const uint32_t app = rid;
        onSurface = m.token_of(app); CHECK(onSurface != 0);
        CHECK(m.bind(win, onSurface, true, true, &rid) == 0 && rid == app);            // WindowServer: the SAME record
        CHECK(m.t[0].refs == 2);
    }
    {   // the attack this closes: a process that only GUESSED the number and geometry (it cannot read the surface, so it has no token)
        Model m; CHECK(m.bind(win, 0, true, true, &rid) == 1); const uint32_t victim = rid; const uint64_t secret = m.token_of(victim);
        CHECK(m.bind(win, 0, true, true, &rid) == 1 && rid != victim);                  // no token: its OWN new record, never the victim's
        CHECK(m.bind(win, 1, true, true, &rid) == 1 && rid != victim);                  // a wrong token: the same
        CHECK(m.bind(win, secret ^ 1ull, true, true, &rid) == 1 && rid != victim);
        CHECK(m.bind(win, secret, true, false, &rid) == 0 && rid == victim);            // only the real token reaches it
        CHECK(m.bind(win, 0, true, false, &rid) == 2 && rid == 0);                      // may not create, no token: nothing
        for (Rec &x : m.t) if (x.rid == victim) CHECK(x.refs == 2);                     // the victim's record got exactly one more holder: the real one
    }
    {   // the right token with ANOTHER geometry or number does not attach (a holder of surface A cannot reach surface B's record with A's token)
        Model m; CHECK(m.bind(win, 0, true, true, &rid) == 1); const uint32_t a = rid; const uint64_t ta = m.token_of(a);
        Key other = win; other.sid = 257; CHECK(m.bind(other, ta, true, false, &rid) == 2);
        other = win; other.w = 1920; CHECK(m.bind(other, ta, true, false, &rid) == 2);
        other = win; other.h = 1080; CHECK(m.bind(other, ta, true, false, &rid) == 2);
        other = win; other.bpr = 7680; CHECK(m.bind(other, ta, true, false, &rid) == 2);
        other = win; other.pf = 1; CHECK(m.bind(other, ta, true, false, &rid) == 2);
        other = win; other.alloc = 4096; CHECK(m.bind(other, ta, true, false, &rid) == 2);
    }
    {   // a reused surface number: the old surface's record is still held; the new surface (no token on it) gets a record of its own
        Model m; CHECK(m.bind(win, 0, true, true, &rid) == 1); const uint32_t old = rid;
        CHECK(m.bind(win, 0, true, true, &rid) == 1); const uint32_t fresh = rid; CHECK(fresh != old);
        CHECK(m.token_of(fresh) != m.token_of(old));
        CHECK(m.bind(win, m.token_of(fresh), true, false, &rid) == 0 && rid == fresh);
        CHECK(m.bind(win, m.token_of(old), true, false, &rid) == 0 && rid == old);
    }
    {   // a token left on the surface after its record was freed: the next binder creates again and gets a NEW token
        Model m; CHECK(m.bind(win, 0, true, true, &rid) == 1); const uint64_t stale = m.token_of(rid); m.put(rid);
        CHECK(m.bind(win, stale, true, true, &rid) == 1); CHECK(m.token_of(rid) != stale && m.token_of(rid) != 0);
    }
    {   // the seven-word call of an older bundle: nothing, whatever exists and whatever it may do
        Model m; CHECK(m.bind(win, 0, false, true, &rid) == 2 && rid == 0);
        CHECK(m.bind(win, 0, true, true, &rid) == 1); const uint64_t t0 = m.token_of(rid);
        CHECK(m.bind(win, t0, false, true, &rid) == 2 && rid == 0);
    }
    {   // token 0 never matches, also not a record whose own token is 0 (eight unusable draws: nobody can attach to it)
        Rec t[2] = { { 1, 255, 3840, 2160, 15360, 0x42475241, 1, 33177600ull, 0ull }, {} };
        CHECK(attach_index(t, 2, win, 0) == -1);
        CHECK(!token_usable(t, 2, 0));
        t[0].token = 77; CHECK(!token_usable(t, 2, 77) && token_usable(t, 2, 78));
        CHECK(attach_index(t, 2, win, 77) == 0);
        t[0].rid = 0; CHECK(attach_index(t, 2, win, 77) == -1 && token_usable(t, 2, 77));   // a free slot's leftovers do not count
    }
    CHECK(verdict(true, 3, false) == kAttach && verdict(true, -1, true) == kCreate && verdict(true, -1, false) == kNone);
    CHECK(verdict(false, 3, true) == kNone && verdict(false, -1, true) == kNone);
    CHECK(kProtoTokens == 1ull);

    {   // the token travels in the upper halves of the words bpr and pf (the shipped RADV library passes exactly seven words)
        CHECK(kFlagToken == 4ull && kFlagsAll == 7ull);
        const uint64_t toks[] = { 0ull, 1ull, 0x1122334455667788ull, 0xFFFFFFFFFFFFFFFFull, 0x8000000000000000ull, 0x00000000FFFFFFFFull, 0xFFFFFFFF00000000ull };
        for (uint64_t tk : toks) {
            uint64_t b = 15360ull, p = 0x42475241ull; put_token(tk, b, p);
            CHECK((b & 0xFFFFFFFFull) == 15360ull && (p & 0xFFFFFFFFull) == 0x42475241ull);
            uint64_t b2 = b, p2 = p; CHECK(take_token(5ull, b2, p2) == tk && b2 == 15360ull && p2 == 0x42475241ull);
            uint64_t b3 = b, p3 = p; CHECK(take_token(1ull, b3, p3) == 0ull && b3 == b && p3 == p);   // no flag: nothing is taken, the words keep their upper bits (and are refused as too large)
        }
        uint64_t b = 15360ull, p = 0x42475241ull; put_token(0x1122334455667788ull, b, p);
        CHECK(b == 0x5566778800003C00ull && p == 0x1122334442475241ull);                             // the same numbers the bundle's test pins (metal/navi48metal/test-shadowtoken.c)
    }
    {   // what the shipped RADV library lets through decides the call's shape: exactly 7 words in for selector 48, 3 for 49, 4 out
        const std::string rv = n48test::read_file("../../mesa/new-files/src/amd/common/darwin/ac_darwin_kext.c");
        CHECK(rv.find("nsin != (sel == 48u ? 7u : 3u) || !sout || !nsout || *nsout != 4u") != std::string::npos);
    }

    // The driver really uses these rules: the bind looks a record up through attach_index, the token comes from read_random, the
    // dispatch takes the eight-word form, and no log line prints a token.
    const std::string s = n48test::source_with_parts("src/amd/native_s1c.cpp"), c = n48test::read_file("src/Navi48NativeClient.cpp");
    const size_t fb = s.find("IOReturn n1c_shadow_bind("), fs = s.find("IOReturn n1c_shadow_seed(");
    CHECK(fb != std::string::npos && fs != std::string::npos && fs > fb);
    if (fb != std::string::npos && fs != std::string::npos && fs > fb) {
        const std::string bind = s.substr(fb, fs - fb);
        CHECK(bind.find("n48native::shadow::attach_index(gShadow, kShadowMax, key, token)") != std::string::npos);
        CHECK(bind.find("x.sid == (uint32_t)sid && x.w == w") == std::string::npos);             // the old lookup by number and geometry alone is gone
        CHECK(bind.find("read_random(&tk") != std::string::npos && bind.find("x.token = tk;") != std::string::npos);
        const size_t legacy = bind.find("if (!tokenForm)"), look = bind.find("attach_index(");
        CHECK(legacy != std::string::npos && look != std::string::npos && legacy < look);        // the old form leaves before any record is looked at
        for (size_t at = bind.find("N1C_LOG("); at != std::string::npos; at = bind.find("N1C_LOG(", at + 1)) {
            const std::string line = bind.substr(at, bind.find('\n', at) - at);
            CHECK(line.find("token)") == std::string::npos && line.find("tk)") == std::string::npos && line.find("->token") == std::string::npos && line.find(".token") == std::string::npos);
        }
    }
    CHECK(s.find("if (op == 4ull) { out[0] = r->token;") != std::string::npos);
    const size_t cb = c.find("case N48N_SEL_SHADOW_BIND:"), cs = c.find("case N48N_SEL_SHADOW_SEED:");
    CHECK(cb != std::string::npos && cs != std::string::npos && cs > cb);
    if (cb != std::string::npos && cs != std::string::npos && cs > cb) {
        const std::string d = c.substr(cb, cs - cb);
        CHECK(d.find("if (!shape(7, 4, 0, 0)) return kIOReturnBadArgument;") != std::string::npos && d.find("shape(8,") == std::string::npos);
    }
    if (fb != std::string::npos && fs != std::string::npos && fs > fb) {
        const std::string bind = s.substr(fb, fs - fb);
        const size_t tt = bind.find("n48native::shadow::take_token(flags, bpr, pf)"), chk = bind.find("bpr > 0xFFFFFFFFull");
        CHECK(tt != std::string::npos && chk != std::string::npos && tt < chk);                      // the token is taken off the words BEFORE their 32-bit check
        CHECK(bind.find("(flags & ~n48native::shadow::kFlagsAll) != 0ull") != std::string::npos);
    }

    if (fails) { std::printf("shadow_token_test: %lu of %lu checks FAILED\n", fails, checks); return 1; }
    std::printf("shadow_token_test: %lu checks ok\n", checks); return 0;
}
