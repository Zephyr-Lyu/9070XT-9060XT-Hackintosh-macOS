// host test: the kernel's (0.0.997) format decisions, the source text itself (fmt_snippet.inc is cut from navi48_dcn.cpp) with the register
// layer replaced: a present is never refused for the format; a plane that will not take 10 latches the path off and goes back to 8.
#include <cstdint>
#include <cstdio>
#include <cstdarg>
static uint32_t gScanFmtHold = 0, gScanFmtBootHold = 0;
static uint8_t gScanSlotFmt[3] = { 8, 8, 8 };
static uint32_t gScanFmtDead = 0, gScanFmtMiss = 0, gScanFmtEver10 = 0;
static int logs = 0; static void N48LOG(const char *, ...) { ++logs; }
static uint32_t plane = 8; static bool take10 = true, readOk = true; static int writes = 0;
static int forced = 0;
static bool scan_fmt_sync_locked(uint32_t want, bool, const char *, bool force = false) {
 if (!readOk) return false;
 if (force) ++forced;
 if (plane == want) return true;
 ++writes;
 if (want == 10 && !take10) { plane = 9; return false; }   // a half-taken write
 plane = want; return true;
}
#include "fmt_snippet.inc"
static int fails = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL %d: %s\n", __LINE__, #x); fails++; } } while (0)
int main() {
 // nothing noted: every present is 8, as 0.0.993
 CHECK(scan_slot_fmt_locked(0, false) == 8); CHECK(scan_slot_fmt_locked(2, false) == 8); CHECK(scan_slot_fmt_locked(7, false) == 8);
 // a noted slot, and the flag of a root tool
 gScanSlotFmt[1] = 10; CHECK(scan_slot_fmt_locked(1, false) == 10); CHECK(scan_slot_fmt_locked(0, false) == 8); CHECK(scan_slot_fmt_locked(0, true) == 10);
 // a hold: accepted, scanned as 8
 gScanFmtHold = 1; CHECK(scan_fmt_effective_locked(10) == 8); gScanFmtHold = 0; gScanFmtBootHold = 1; CHECK(scan_fmt_effective_locked(10) == 8); gScanFmtBootHold = 0;
 CHECK(scan_fmt_effective_locked(10) == 10); CHECK(scan_fmt_effective_locked(8) == 8);
 // the plane takes 10 and 8
 scan_fmt_apply_locked(10, false, "t"); CHECK(plane == 10 && !gScanFmtDead);
 scan_fmt_apply_locked(8, true, "t"); CHECK(plane == 8 && !gScanFmtDead);
 // an unreadable register on an 8-bit present changes nothing and latches nothing (0.0.993 behaviour)
 readOk = false; scan_fmt_apply_locked(8, false, "t"); CHECK(!gScanFmtDead && plane == 8); readOk = true;
 // a read-back that lags one Present (registers showing the value in use): not a verdict
 take10 = false; scan_fmt_apply_locked(10, true, "t"); CHECK(!gScanFmtDead && gScanFmtMiss == 1 && gScanFmtEver10 == 1);
 take10 = true; scan_fmt_apply_locked(10, true, "t"); CHECK(!gScanFmtDead && gScanFmtMiss == 0 && plane == 10);
 // the plane refuses 10 for 8 Presents in a row: latched off, forced back to 8, one log line, and from then on every answer is 8
 take10 = false; plane = 8; logs = 0; forced = 0;
 for (int i = 0; i < 7; i++) { plane = 8; scan_fmt_apply_locked(10, true, "t"); CHECK(!gScanFmtDead); }
 plane = 8; scan_fmt_apply_locked(10, true, "t"); CHECK(gScanFmtDead == 1 && plane == 8 && logs == 1 && forced == 1);
 scan_fmt_apply_locked(10, true, "t"); CHECK(plane == 8 && logs == 1);
 CHECK(scan_slot_fmt_locked(1, false) == 8); CHECK(scan_slot_fmt_locked(1, true) == 8); CHECK(scan_fmt_effective_locked(10) == 8);
 std::puts(fails ? "FAIL" : "PASS: format decisions (never a refusal, latch-off to 8)");
 return fails;
}
