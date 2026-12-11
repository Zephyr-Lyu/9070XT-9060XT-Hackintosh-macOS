// appident_test.cpp (0.1.165): an application is admitted for the program the allow-list means, not for its name alone
// (amd/native_appident_pure.h). Build: c++ -std=c++17 -Isrc -Isrc/amd tests/appident_test.cpp -o /tmp/appident_test   (run from kernel/navi48-bringup)
#include "native_appident_pure.h"
#include "native_g4_pure.h"
#include "source_text.h"
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
using namespace n48native::ident;
static unsigned long checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static std::string hex(const uint8_t *d) { static const char *x = "0123456789abcdef"; std::string s; for (int i = 0; i < 32; i++) { s += x[d[i] >> 4]; s += x[d[i] & 15]; } return s; }
static std::string sha(const std::string &m) { Sha256 c; sha_init(c); sha_update(c, m.data(), m.size()); uint8_t d[32]; sha_final(c, d); return hex(d); }
static Key K(uint8_t kind, const char *t) { return key_of(kind, t, strlen(t)); }

// The kernel's side of one open, modelled with the pure rules: what the kernel knows of the process -> the verdict.
struct Proc { const char *name; const char *path; const char *team; bool sigValid; };
static Facts facts(const Proc &p) {
    Facts f; memset(&f, 0, sizeof f);
    f.name = key_of(kKindName, p.name, text_len(p.name, N48A_COMM_MAX));
    if (p.team && p.sigValid) { f.team = K(kKindTeam, p.team); f.teamValid = true; }
    if (p.path) { f.system = system_path(p.path, strlen(p.path)); f.fileIsName = file_is_name(p.path, strlen(p.path), p.name); f.nPath = path_keys(p.path, strlen(p.path), f.path, kMaxPathKeys); }
    return f;
}
// The service's side: fill and commit a table through the verb, exactly the calls apps2.py makes.
static uint32_t call(State &st, uint64_t arg, uint64_t *o = nullptr, bool on = true, bool canPath = true, bool canTeam = true) {
    uint64_t tmp[kOutN]; return verb(st, on, canPath, canTeam, arg, o ? o : tmp);
}
static uint64_t lo(const Key &k) { return (kOpLo << N48A_OP_SHIFT) | k.lo; }
static uint64_t add(const Key &k) { return (kOpAdd << N48A_OP_SHIFT) | k.hi; }
static bool fill(State &st, std::initializer_list<Key> pins) {
    if (call(st, ctl_arg(kCtlBegin, 0)) != kOk) return false;
    uint64_t n = 0;
    for (const Key &k : pins) { if (call(st, lo(k)) != kOk || call(st, add(k)) != kOk) return false; n++; }
    return call(st, ctl_arg(kCtlCommit, n)) == kOk;
}

int main() {
    // SHA-256: FIPS 180-4 vectors (one block, the 56-byte padding edge, many blocks) - the pins are only as good as the hash
    CHECK(sha("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(sha("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(sha("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK(sha(std::string(1000, 'a')) == "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3");

    // a pin: the numbers the service computes with hashlib (services/tests/apps2_test.py pins the same ones)
    CHECK(K(kKindTeam, "EQHXZ8M8AV").lo == 0xd2b3797cbd225caull && K(kKindTeam, "EQHXZ8M8AV").hi == 0x2ac411c599f0222ull);
    CHECK(K(kKindPath, "/Applications/RyzenStatus.app").lo == 0x812affe5cfd4cdaull && K(kKindPath, "/Applications/RyzenStatus.app").hi == 0x503b2cb875c5910ull);
    CHECK(K(kKindName, "heaven_x64.macos").lo == 0xca464c4ae169b88ull && K(kKindName, "heaven_x64.macos").hi == 0x1ea81d45bd59fcaull);
    CHECK(!key_eq(K(kKindPath, "EQHXZ8M8AV"), K(kKindTeam, "EQHXZ8M8AV")) && !key_eq(K(kKindName, "Chess"), K(kKindPath, "Chess")));   // the kind is part of the pin: a folder named like a team is not that team
    CHECK((K(kKindPath, "/a").lo & ~N48A_KEY_MASK) == 0ull && (K(kKindPath, "/a").hi & ~N48A_KEY_MASK) == 0ull && !key_none(K(kKindPath, "/a")));

    // paths: the executable itself and every folder above it; the data volume's long form is the short one
    {
        Key k[kMaxPathKeys];
        const char *p = "/Applications/Mac Download Manager.app/Contents/MacOS/linux-download-manager";
        const uint32_t n = path_keys(p, strlen(p), k, kMaxPathKeys);
        CHECK(n == 5u && key_eq(k[0], K(kKindPath, "/Applications")) && key_eq(k[1], K(kKindPath, "/Applications/Mac Download Manager.app")) &&
              key_eq(k[2], K(kKindPath, "/Applications/Mac Download Manager.app/Contents")) && key_eq(k[4], K(kKindPath, p)));
        CHECK(k[4].lo == 0xda466524ddeca57ull && k[4].hi == 0x5e0e1777dc0c6e9ull);
        const char *d = "/System/Volumes/Data/Users/x";
        CHECK(path_keys(d, strlen(d), k, kMaxPathKeys) == 2u && key_eq(k[1], K(kKindPath, "/Users/x")) && k[1].lo == 0xf648434378b0078ull);
        const char *dd = "/System/Volumes/Database/x";   // not the data volume: the prefix must end at a '/'
        CHECK(path_keys(dd, strlen(dd), k, kMaxPathKeys) == 4u && key_eq(k[3], K(kKindPath, dd)));
        CHECK(path_keys("/a", 2, k, kMaxPathKeys) == 1u && k[0].lo == 0x6567fac2bd0e91aull && k[0].hi == 0xf85a15d8c31a74full);
        CHECK(path_keys("/a/", 3, k, kMaxPathKeys) == 1u && key_eq(k[0], K(kKindPath, "/a")));
        CHECK(path_keys("/", 1, k, kMaxPathKeys) == 0u && path_keys("a/b", 3, k, kMaxPathKeys) == 0u && path_keys("", 0, k, kMaxPathKeys) == 0u && path_keys(nullptr, 0, k, kMaxPathKeys) == 0u);
        // a path deeper than the key budget keeps its top folders and ALWAYS the full path
        std::string deep; for (int i = 0; i < 60; i++) deep += "/d" + std::to_string(i);
        const uint32_t m = path_keys(deep.c_str(), deep.size(), k, kMaxPathKeys);
        CHECK(m == kMaxPathKeys && key_eq(k[0], K(kKindPath, "/d0")) && key_eq(k[m - 1], K(kKindPath, deep.c_str())));
        std::string huge(kTextMax + 1, 'x'); huge[0] = '/';
        CHECK(path_keys(huge.c_str(), huge.size(), k, kMaxPathKeys) == 0u);
    }
    // the system volume: sealed places only, by the kernel's own path of the running executable
    {
        auto sys = [](const char *p) { return system_path(p, strlen(p)); };
        CHECK(sys("/System/Applications/Chess.app/Contents/MacOS/Chess") && sys("/usr/sbin/system_profiler") && sys("/bin/sleep") && sys("/sbin/ping"));
        CHECK(sys("/System/Library/Frameworks/VideoToolbox.framework/Versions/A/XPCServices/VTDecoderXPCService.xpc/Contents/MacOS/VTDecoderXPCService"));
        CHECK(sys("/System/Volumes/Preboot/Cryptexes/OS/System/Library/Frameworks/WebKit.framework/Versions/A/XPCServices/com.apple.WebKit.GPU.xpc/Contents/MacOS/com.apple.WebKit.GPU"));
        CHECK(!sys("/System/Volumes/Data/Applications/Chess.app/Contents/MacOS/Chess") && !sys("/System/Volumes/Data/System/Applications/Chess.app/Contents/MacOS/Chess"));
        CHECK(!sys("/System/Volumes/Update/x") && !sys("/System/Volumes/Preboot/x") && !sys("/usr/local/bin/Chess") && !sys("/Applications/Chess.app/Contents/MacOS/Chess"));
        CHECK(!sys("/Users/x/System/Chess") && !sys("/private/tmp/Chess") && !sys("/Systemx/Chess") && !sys("/usr") && !sys("/binx/Chess") && !sys("") && !sys("System/Applications/Chess"));
        // the folders below /System and /usr that are firmlinks into the data volume (/usr/share/firmlinks) are not the sealed volume
        CHECK(!sys("/System/Library/Caches/Chess") && !sys("/System/Library/Assets/Chess") && !sys("/System/Library/AssetsV2/a/Chess") && !sys("/System/Library/Speech/Chess"));
        CHECK(!sys("/System/Library/PreinstalledAssets/Chess") && !sys("/System/Library/PreinstalledAssetsV2/Chess") && !sys("/usr/libexec/cups/backend/Chess") && !sys("/usr/share/snmp/Chess"));
        CHECK(!sys("/System/Library/CoreServices/CoreTypes.bundle/Contents/Library/Chess") && sys("/System/Library/CoreServices/Finder.app/Contents/MacOS/Finder") && sys("/usr/libexec/cupsd"));
        CHECK(sys("/System/Library/AssetsV3/x") && sys("/System/Library/CachesX/x"));   // whole folder names: a neighbour with a longer name is still the system volume
    }

    auto stp = std::make_unique<State>(); State &st = *stp; memset(&st, 0, sizeof st);
    const Proc chess{ "Chess", "/System/Applications/Chess.app/Contents/MacOS/Chess", nullptr, true };
    const Proc fakeChess{ "Chess", "/Users/x/Chess", nullptr, false };                                      // the reported case: a test program built under the name "Chess"
    const Proc fakeChessSigned{ "Chess", "/Users/x/Chess", "ATTACKER01", true };                            // ... signed with its author's own Developer ID
    const Proc chrome{ "Google Chrome He", "/Applications/Google Chrome.app/Contents/Frameworks/Google Chrome Framework.framework/Versions/1/Helpers/Google Chrome Helper (GPU).app/Contents/MacOS/Google Chrome Helper (GPU)", "EQHXZ8M8AV", true };
    const Proc chromeCopy{ "Google Chrome He", "/Users/x/Downloads/Google Chrome Helper (GPU)", nullptr, false };   // an unsigned program under the helper's name
    const Proc chromeMoved{ "Google Chrome He", "/Volumes/Backup/Google Chrome.app/Contents/MacOS/Google Chrome Helper", "EQHXZ8M8AV", true };   // the real one, run from another place
    const Proc chromePatched{ "Google Chrome He", chrome.path, "EQHXZ8M8AV", false };                         // the real bundle with changed code: the signature is not valid
    const Proc ryzen{ "RyzenStatus", "/Applications/RyzenStatus.app/Contents/MacOS/RyzenStatus", nullptr, true };   // ad-hoc signed: no team
    const Proc ryzenHelper{ "RyzenStatus Help", "/Applications/RyzenStatus.app/Contents/Frameworks/RyzenStatus Helper.app/Contents/MacOS/RyzenStatus Helper", nullptr, true };
    const Proc fakeRyzen{ "RyzenStatus", "/Users/x/RyzenStatus.app/Contents/MacOS/RyzenStatus", nullptr, true };
    const Proc heaven{ "heaven_x64.macos", "/Users/x/Games/Heaven/bin/heaven_x64.macos", nullptr, false };  // a hand-kept name the service found no place for
    auto verdict = [&](const Proc &p) { return decide(st.armed, st.tab[st.live], facts(p)); };

    // not armed (the boot before the service's first commit, an older service): the name decides, as in 0.1.164
    CHECK(verdict(chess) == kUnarmed && verdict(fakeChess) == kUnarmed && admitted(kUnarmed));
    CHECK(late_check_due(true, false) == false && late_check_due(true, true) && !late_check_due(false, true));

    // armed with what the service pins: Chrome's team, RyzenStatus's bundle folder, "heaven_x64.macos" by name
    CHECK(fill(st, { K(kKindTeam, "EQHXZ8M8AV"), K(kKindPath, "/Applications/RyzenStatus.app"), K(kKindName, "heaven_x64.macos") }));
    CHECK(st.armed && st.tab[st.live].n == 3u && st.commits == 1ull);
    CHECK(verdict(chess) == kBySystem);                                 // the system's own copy needs no pin
    CHECK(verdict(fakeChess) == kRefused && !admitted(kRefused));       // THE GAP: a program under a listed name is no longer admitted
    CHECK(verdict(fakeChessSigned) == kRefused);                        // nor with a valid signature of a team nobody pinned
    CHECK(verdict(chrome) == kByTeam && verdict(chromeMoved) == kByTeam);
    CHECK(verdict(chromeCopy) == kRefused);
    CHECK(verdict(chromePatched) == kRefused);                          // the team counts only with a valid signature; its place is not pinned (a team-signed bundle gets no path pin)
    CHECK(sig_recheck_due(kByTeam) && !sig_recheck_due(kByPath) && !sig_recheck_due(kBySystem) && !sig_recheck_due(kByName) && !sig_recheck_due(kUnarmed));
    CHECK(verdict(ryzen) == kByPath && verdict(ryzenHelper) == kByPath);   // one pin on the bundle folder covers its helpers
    CHECK(verdict(fakeRyzen) == kRefused);
    CHECK(verdict(heaven) == kByName);                                  // the old rule, for exactly the names the service could not place
    {   // a name pin is for that name only
        Proc other = heaven; other.name = "heaven_x64.maco"; CHECK(verdict(other) == kRefused);
        Proc longer = heaven; longer.name = "heaven_x64.macosX"; CHECK(verdict(longer) == kByName);   // the kernel sees 16 characters of a name
    }
    {   // a pin of one kind is not matched by a fact of another: a folder named like the pinned team, a team named like a pinned path
        const Proc teamNamedFolder{ "x", "/EQHXZ8M8AV/x", nullptr, false }; CHECK(verdict(teamNamedFolder) == kRefused);
        const Proc pathNamedTeam{ "x", "/tmp/x", "/Applications/RyzenStatus.app", true }; CHECK(verdict(pathNamedTeam) == kRefused);
        const Proc nameNamedPath{ "/Applications/Ry", "/tmp/x", nullptr, false }; CHECK(verdict(nameNamedPath) == kRefused);
    }
    {   // a process the kernel could find nothing out about (no executable vnode): only a name pin can admit it
        const Proc blind{ "RyzenStatus", nullptr, nullptr, false }; CHECK(verdict(blind) == kRefused);
        const Proc blindHeaven{ "heaven_x64.macos", nullptr, nullptr, false }; CHECK(verdict(blindHeaven) == kByName);
    }

    // a new fill does not disturb the live table until its commit; a broken fill never commits
    {
        uint64_t o[kOutN];
        CHECK(call(st, ctl_arg(kCtlBegin, 0), o) == kOk && (o[4] & kFlagArmed) && (o[4] & kFlagFilling) && o[1] == 3ull && o[5] == 0ull);
        CHECK(call(st, lo(K(kKindPath, "/Users/x"))) == kOk && call(st, add(K(kKindPath, "/Users/x")), o) == kOk && o[5] == 1ull && o[1] == 3ull);
        CHECK(verdict(fakeChess) == kRefused && verdict(ryzen) == kByPath);                          // still the old table
        CHECK(call(st, ctl_arg(kCtlCommit, 2), o) == kSequence && st.commits == 1ull);                // the count is wrong (a lost word): nothing changes
        CHECK(verdict(ryzen) == kByPath && verdict(fakeChess) == kRefused);
        CHECK(call(st, lo(K(kKindPath, "/Users/y"))) == kOk && call(st, ctl_arg(kCtlCommit, 1)) == kSequence);   // a low word without its high word: no commit
        CHECK(call(st, add(K(kKindPath, "/Users/y"))) == kOk && call(st, add(K(kKindPath, "/Users/y"))) == kSequence);   // a high word needs its low word each time
        CHECK(call(st, lo(K(kKindPath, "/Users/y"))) == kOk && call(st, add(K(kKindPath, "/Users/y")), o) == kExists && o[5] == 2ull);
        CHECK(call(st, ctl_arg(kCtlCommit, 2), o) == kOk && st.commits == 2ull && o[1] == 2ull && !(o[4] & kFlagFilling));
        CHECK(verdict(fakeChess) == kByPath && verdict(ryzen) == kRefused && verdict(chrome) == kRefused && verdict(chess) == kBySystem);   // the new table, whole
        CHECK(call(st, lo(K(kKindPath, "/z"))) == kSequence && call(st, add(K(kKindPath, "/z"))) == kSequence && call(st, ctl_arg(kCtlCommit, 0)) == kSequence);   // nothing without BEGIN
        CHECK(call(st, ctl_arg(kCtlBegin, 0)) == kOk && call(st, ctl_arg(kCtlCommit, 0), o) == kOk && o[1] == 0ull);   // an empty table can be committed: every non-system program is refused
        CHECK(verdict(fakeChess) == kRefused && verdict(chess) == kBySystem);
    }
    // disarm: the name decides again; the next commit arms again
    {
        uint64_t o[kOutN];
        CHECK(call(st, ctl_arg(kCtlDisarm, 0), o) == kOk && !(o[4] & kFlagArmed) && !st.armed);
        CHECK(verdict(fakeChess) == kUnarmed);
        CHECK(fill(st, { K(kKindPath, "/Applications/RyzenStatus.app") }) && st.armed && verdict(ryzen) == kByPath && verdict(fakeChess) == kRefused);
    }
    // the switch (boot-arg navi48-appident=0) and a kernel without the path function: nothing arms, STAT still answers
    {
        auto s2p = std::make_unique<State>(); State &s2 = *s2p; memset(&s2, 0, sizeof s2);
        uint64_t o[kOutN];
        CHECK(call(s2, ctl_arg(kCtlBegin, 0), o, false) == kOff && call(s2, lo(K(kKindPath, "/a")), o, false) == kOff && call(s2, ctl_arg(kCtlCommit, 0), o, false) == kOff && !s2.armed);
        CHECK(call(s2, ctl_arg(kCtlStat, 0), o, false) == kOk && !(o[4] & kFlagSwitchOn) && (o[4] & kFlagCanPath) && (o[4] & kFlagCanTeam) && o[3] == kMaxPins);
        CHECK(call(s2, ctl_arg(kCtlBegin, 0), o, true, false, false) == kOk && call(s2, ctl_arg(kCtlCommit, 0), o, true, false, false) == kUnsupported && !s2.armed);
        CHECK(call(s2, ctl_arg(kCtlStat, 0), o, true, false, true) == kOk && (o[4] & kFlagSwitchOn) && !(o[4] & kFlagCanPath) && (o[4] & kFlagCanTeam));
        CHECK(call(s2, ctl_arg(kCtlCommit, 0), o, true, true, false) == kOk && s2.armed);   // without the team function the service pins paths instead (it reads the flags)
        // the table's size
        CHECK(call(s2, ctl_arg(kCtlBegin, 0)) == kOk);
        uint32_t full = 0;
        for (uint32_t i = 0; i < kMaxPins + 2u; i++) { const Key k{ (uint64_t)i + 1ull, 7ull }; call(s2, lo(k)); const uint32_t rc = call(s2, add(k)); if (rc == kFull) full++; else CHECK(rc == kOk); }
        CHECK(full == 2u && s2.tab[s2.live ^ 1u].n == kMaxPins && call(s2, ctl_arg(kCtlCommit, kMaxPins)) == kOk);
        CHECK(call(s2, ctl_arg(kCtlBegin, 0)) == kOk && call(s2, lo(Key{ 0, 0 })) == kOk && call(s2, add(Key{ 0, 0 })) == kBadArg);   // the empty pair is never a pin
    }
    // the words: the four operations of 0.1.164 are not touched, and an older kernel refuses the new ones outright
    CHECK(!is_ident_op(n48a_arg(N48A_OP_ADD, 77)) && !is_ident_op(n48a_arg(N48A_OP_REMOVE, 77)) && !is_ident_op(n48a_arg(N48A_OP_LIST, 3)) && !is_ident_op(n48a_arg(N48A_OP_STRIKES, 0)));
    CHECK(!n48native::g4::args_ok(n48native::g4::kActAppAllow, lo(K(kKindPath, "/a"))) && !n48native::g4::args_ok(n48native::g4::kActAppAllow, add(K(kKindPath, "/a"))) &&
          !n48native::g4::args_ok(n48native::g4::kActAppAllow, ctl_arg(kCtlStat, 0)));   // = BadArgument from 0.1.164 and older: the service then leaves the identity check alone
    CHECK(kOutN == n48native::g4::kOutN && kOk == (uint32_t)n48native::g4::kAllowOk && kOff == (uint32_t)n48native::g4::kAllowOff && kBadArg == (uint32_t)n48native::g4::kAllowBadArg &&
          kFull == (uint32_t)n48native::g4::kAllowFull && kExists == (uint32_t)n48native::g4::kAllowExists);
    CHECK(builtin_ok(false, false) && builtin_ok(true, true) && !builtin_ok(true, false));

    // A system program that TOOK a listed name (kern.procname; a script host such as osascript can do it from a script) is not the
    // system's program of that name: the executable file's own name decides.
    {
        auto p = [](const char *path, const char *name) { return file_is_name(path, strlen(path), name); };
        CHECK(p("/System/Applications/Chess.app/Contents/MacOS/Chess", "Chess") && !p("/usr/bin/osascript", "Chess") && !p("/usr/bin/osascript", "") && !p("/usr/bin/", "Chess") && !p("", ""));
        CHECK(p("/System/Library/Frameworks/VideoToolbox.framework/Versions/A/XPCServices/VTDecoderXPCService.xpc/Contents/MacOS/VTDecoderXPCService", "VTDecoderXPCServ"));   // 19 characters on disk, 16 kept
        CHECK(p("/usr/libexec/VTDecoderXPCServ", "VTDecoderXPCServX") && !p("/usr/libexec/VTDecoderXPCSer", "VTDecoderXPCServ"));   // only the first 16 bytes of either count
        CHECK(!p("/System/Applications/Chess.app/Contents/MacOS/Chess", "Ches") && !p("/System/Applications/Chess.app/Contents/MacOS/Chess", "Chess2") && !p("/bin/chess", "Chess") && p("Chess", "Chess"));
        auto st = std::make_unique<State>(); memset(st.get(), 0, sizeof(State));
        CHECK(fill(*st, { K(kKindTeam, "EQHXZ8M8AV") }));
        const Table &t = st->tab[st->live];
        CHECK(decide(true, t, facts({ "Chess", "/System/Applications/Chess.app/Contents/MacOS/Chess", nullptr, false })) == kBySystem);
        CHECK(decide(true, t, facts({ "Chess", "/usr/bin/osascript", nullptr, false })) == kRefused);
        CHECK(decide(true, t, facts({ "VTDecoderXPCServ", "/usr/bin/osascript", nullptr, false })) == kRefused);
        CHECK(decide(true, t, facts({ "com.apple.WebKit", "/System/Volumes/Preboot/Cryptexes/Incoming/OS/System/Library/Frameworks/WebKit.framework/Versions/A/XPCServices/com.apple.WebKit.GPU.xpc/Contents/MacOS/com.apple.WebKit.GPU", nullptr, false })) == kBySystem);
        CHECK(decide(true, t, facts({ "Chess", "/Applications/Other.app/Contents/MacOS/Other", "EQHXZ8M8AV", true })) == kByTeam);   // the file-name rule is the system rule's only
        Facts f = facts({ "Chess", "/usr/bin/osascript", nullptr, false });
        CHECK(f.system && !f.fileIsName && !builtin_ok(true, f.system && f.fileIsName));
    }

    // The driver really uses these rules.
    const std::string c = n48test::read_file("src/Navi48NativeClient.cpp"), k = n48test::read_file("src/amd/native_appident.cpp"),
                      a = n48test::read_file("src/Navi48BringupAccelExperiment.inc"), g = n48test::read_file("src/amd/native_g4_pure.h");
    // the open: the name first (as before), then the identity of the CALLING process, and only for the task that opens for itself
    const size_t allow = c.find("onAllow = amdgpu::n1c_app_allowed(comm, &struckOut);"), chk = c.find("identVerdict = owningTask == current_task() ? amdgpu::n1c_ident_check(comm, false) : (uint32_t)n48native::ident::kRefused;"),
                 dec = c.find("n48native::policy::app_refine(");
    CHECK(allow != std::string::npos && chk != std::string::npos && dec != std::string::npos && allow < chk && chk < dec);
    CHECK(c.find("if (!n48native::ident::admitted(identVerdict)) { onAllow = false; identRefused = true; }") != std::string::npos);
    CHECK(c.find("&& amdgpu::n1c_ident_builtin_ok(comm)) {") != std::string::npos);
    CHECK(k.find("f->fileIsName = file_is_name(buf, n, comm);") != std::string::npos && k.find("const bool ok = builtin_ok(true, f->system && f->fileIsName);") != std::string::npos);
    // every call of an APP session: the opener's task only, the late check, the signature re-check - before anything else is looked at
    const size_t em = c.find("IOReturn IOAccelNavi48NativeClient::externalMethod("), gate = c.find("if (current_task() != task) {", em), door = c.find("struct S3Door", em);
    CHECK(em != std::string::npos && gate != std::string::npos && door != std::string::npos && gate < door);
    CHECK(c.find("if (identRevoked) return kIOReturnNotPermitted;", em) != std::string::npos);
    CHECK(c.find("if (n48native::ident::late_check_due(identPending, amdgpu::n1c_ident_armed())) {", em) != std::string::npos);
    CHECK(c.find("} else if (n48native::ident::sig_recheck_due(identVerdict) && !amdgpu::n1c_ident_sig_ok()) {", em) != std::string::npos);
    CHECK(c.find("if (appSession && (identRevoked || current_task() != task)) return kIOReturnNotPermitted;") != std::string::npos);   // the BO mappings too
    CHECK(c.find("if (appSession && owningTask != nullptr) { task_reference(owningTask); taskHeld = true; }") != std::string::npos &&
          c.find("if (taskHeld && task != nullptr) { task_deallocate(task); taskHeld = false; }") != std::string::npos);
    // the kernel asks about the calling process itself; the three private functions are weak imports and guarded
    CHECK(k.find("struct proc *p = current_proc();") != std::string::npos && k.find("proc_find(") == std::string::npos);
    for (const char *fn : { "cs_valid", "csproc_get_teamid", "proc_getexecutablevnode" }) {
        const size_t d = k.find(std::string(fn) + "(struct proc *p) __attribute__((weak_import));");
        CHECK(d != std::string::npos);
        CHECK(k.find(std::string("resolved(&") + fn + ")") != std::string::npos);
    }
    CHECK(k.find("if (can_team() && cs_valid(p) != 0) {") != std::string::npos && k.find("if (can_path()) {\n        struct vnode *vp = proc_getexecutablevnode(p);") != std::string::npos);
    CHECK(k.find("f != nullptr && reinterpret_cast<const void *>(f) != gOSKextUnresolved") != std::string::npos);
    CHECK(k.find("vnode_put(vp);") != std::string::npos && k.find("IOFree(buf, MAXPATHLEN);") != std::string::npos);
    CHECK(k.find("const uint32_t v = decide(gIdent.armed, gIdent.tab[gIdent.live], *f);") != std::string::npos);
    CHECK(k.find("const uint32_t rc = verb(gIdent, on, can_path(), can_team(), arg, o);") != std::string::npos);
    // the verb: reached through action 104 with the application role on, before the old argument check, and never logged per call
    const size_t iv = a.find("if (amdgpu::n1c_ident_is_verb(argScalar)) {"), old = a.find("if (!n48native::g4::native_exempt(amdgpu::n1c_apps_enabled(), action, argScalar)) return kIOReturnBadArgument;");
    CHECK(iv != std::string::npos && old != std::string::npos && iv < old);
    if (iv != std::string::npos && old != std::string::npos && iv < old) {
        const std::string blk = a.substr(iv, old - iv);
        CHECK(blk.find("if (!n48native::g4::action_admitted(amdgpu::n1c_apps_enabled(), action)) return kIOReturnBadArgument;") != std::string::npos && blk.find("N48LOG(") == std::string::npos);
    }
    CHECK(g.find("arg_op(arg) == N48A_OP_ADD || arg_op(arg) == N48A_OP_REMOVE") != std::string::npos);   // the old operations' check is as it was

    if (fails) { std::printf("appident_test: %lu of %lu checks FAILED\n", fails, checks); return 1; }
    std::printf("appident_test: %lu checks ok\n", checks); return 0;
}
