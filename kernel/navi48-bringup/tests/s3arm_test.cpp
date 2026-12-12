// s3arm_test.cpp - host test of amd/n48_s3_arm_pure.h (kernel 0.1.119: no S3 resume on a foreign main display; 0.1.152: opt-in foreign
// resume, only when the foreign path is ready).
// Build: clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined -Isrc/amd tests/s3arm_test.cpp -o /tmp/s3arm_test && /tmp/s3arm_test
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "n48_s3_arm_pure.h"
#include "source_text.h"
#include <string>
using namespace n48s3arm;
static int checks = 0, failed = 0;
static void expect(bool ok, const char *what) { checks++; if (!ok) { failed++; std::printf("FAIL: %s\n", what); } }
int main() {
    for (int ready = 0; ready < 2; ready++) {
        expect(decide(false, 0u, ready) == Arm::Yes, "the reference monitor arms the resume");
        expect(decide(false, 1u, ready) == Arm::Yes, "the trial switch changes nothing for the reference monitor");
        expect(decide(true, 0u, ready) == Arm::ForeignMain, "a foreign main display does not arm the resume by default");
        expect(decide(true, 2u, ready) == Arm::ForeignMain, "only the value 1 is the trial switch");
        expect(decide(true, 0xffffffffu, ready) == Arm::ForeignMain, "an unreadable switch is not the trial switch");
    }
    expect(decide(true, 1u, true) == Arm::Yes, "navi48-s3foreign=1 arms it on a foreign main display whose path is ready");
    expect(decide(true, 1u, false) == Arm::ForeignNotReady, "navi48-s3foreign=1 does not arm a foreign main display without boot timing (HDMI, no rate engine)");
    // Generic 4K DP DSC (navi48-dp4k) S3 opt-in gate
    expect(decide_dp4k(false, false, 0u, false) == Arm::Yes, "dp4k inactive: gate passes");
    expect(decide_dp4k(true, false, 0u, true) == Arm::Dp4kOptIn, "dp4k active without navi48-s3dp4k=1 is vetoed");
    expect(decide_dp4k(true, true, 2u, true) == Arm::Dp4kOptIn, "dp4k requires exact value 1");
    expect(decide_dp4k(false, true, 0u, false) == Arm::Dp4kOptIn, "promoted without active dp4k is vetoed without opt-in");
    expect(decide_dp4k(false, true, 1u, true) == Arm::Dp4kNotReady, "promoted without active dp4k is not ready even with opt-in");
    expect(decide_dp4k(true, false, 1u, false) == Arm::Dp4kNotReady, "dp4k with opt-in but not ready is vetoed");
    expect(decide_dp4k(true, false, 1u, true) == Arm::Yes, "dp4k active + opt-in + ready arms S3");
    expect(decide_dp4k(true, true, 1u, true) == Arm::Yes, "dp4k promoted + active + opt-in + ready arms S3");
    for (Arm a : { Arm::ForeignMain, Arm::ForeignNotReady, Arm::Dp4kOptIn, Arm::Dp4kNotReady }) {
        expect(std::strstr(why(a), "NOT armed") != nullptr, "the refusal names itself");
        expect(std::strlen(why(a)) < 240u, "the note fits a registry property line");
    }
    expect(std::strcmp(why(Arm::Yes), "armed") == 0, "the yes is plain");
    // DarkWake deferral gate (CPU=1, GFX=2, 0x9=DarkWake, 0xf=FullWake, 0x0=Sleep)
    constexpr uint32_t CPU = 1u, GFX = 2u;
    expect(should_schedule_on_power_on(false, 0u, CPU, GFX), "no cap notice seen: fail-safe schedules on power on");
    expect(should_schedule_on_power_on(true, 0xfu, CPU, GFX), "full wake (0xf): schedules on power on");
    expect(should_schedule_on_power_on(true, 0x0u, CPU, GFX), "zero caps before wake cap notice: fail-safe schedules");
    expect(!should_schedule_on_power_on(true, 0x9u, CPU, GFX), "dark wake (0x9: CPU+NET, no GFX): defers GPU resume");
    expect(!should_schedule_on_power_on(true, 0x1u, CPU, GFX), "dark wake (0x1: CPU only, no GFX): defers GPU resume");
    expect(should_schedule_on_cap_change(true, false, 0xfu, GFX), "dark wake -> full wake (0xf): schedules GPU resume");
    expect(!should_schedule_on_cap_change(true, true, 0xfu, GFX), "already queued: does not double-schedule");
    expect(!should_schedule_on_cap_change(false, false, 0xfu, GFX), "not yet powered on: waits for HasPoweredOn");
    expect(!should_schedule_on_cap_change(true, false, 0x9u, GFX), "stays dark wake (0x9): does not schedule");
    expect(!should_schedule_on_cap_change(true, false, 0x0u, GFX), "dark wake -> sleep (0x0): does not schedule");
    // Maintainer fix to #11 (12 Dec 2026): the deferral is the dp4k path's only; every other armed boot schedules on power on as before
    expect(schedule_on_power_on(false, true, 0x9u, CPU, GFX), "not dp4k-armed: a dark wake still schedules the resume on power on (as before)");
    expect(schedule_on_power_on(false, false, 0u, CPU, GFX) && schedule_on_power_on(false, true, 0xfu, CPU, GFX), "not dp4k-armed: always schedules");
    expect(!schedule_on_power_on(true, true, 0x9u, CPU, GFX) && schedule_on_power_on(true, true, 0xfu, CPU, GFX), "dp4k-armed: the deferral as #11 wrote it");
    // WillNotSleep: before the wake a called-off sleep reopens the fence; after it the card is resumed, never reopened
    expect(will_not_sleep(1u, false) == NotSleep::Reopen, "phase 1, no wake yet: the sleep was called off after the save: reopen");
    expect(will_not_sleep(1u, true) == NotSleep::Resume, "phase 1 after HasPoweredOn (dark wake, re-sleep vetoed): resume, do not reopen");
    for (uint32_t ph : { 0u, 2u, 3u, 9u }) for (int on = 0; on < 2; on++) expect(will_not_sleep(ph, on != 0) == NotSleep::Nothing, "other phases: nothing");
    {   // wiring
        const std::string s = n48test::read_file("src/s3_resume.inc");
        expect(!s.empty(), "s3_resume.inc is readable (run from kernel/navi48-bringup)");
        const size_t wns = s.find("case kIOMessageSystemWillNotSleep: {"), ns = s.find("n48s3arm::will_not_sleep(self->s3Phase, __atomic_load_n(&self->s3PoweredOn, __ATOMIC_ACQUIRE) != 0u)", wns),
                     res = s.find("if (ns == n48s3arm::NotSleep::Resume) {", wns), clr = s.find("__atomic_store_n(&self->s3PoweredOn, 0u, __ATOMIC_RELEASE);", wns),
                     reo = s.find("if (ns == n48s3arm::NotSleep::Reopen) {", wns), hpo = s.find("case kIOMessageSystemHasPoweredOn:", wns);
        expect(wns != std::string::npos && ns < res && res < clr && clr < reo && reo < hpo, "WillNotSleep reads the wake flag before clearing it, resumes before it may reopen");
        expect(s.find("n48s3arm::schedule_on_power_on(gS3DarkDefer, capsSeen, capsNow,") != std::string::npos, "HasPoweredOn defers only when dp4k-armed");
        const size_t arm = s.find("void Navi48Bringup::s3ResumeArm() {"), dk = s.find("gS3DarkDefer = true;", arm), rsv = s.find("if (!s3_save_reserve(used))", arm),
                     dfr = s.find("if (gS3DarkDefer) amdgpu::smu_boot_dpm_set_s3_defer(true);", arm);
        expect(arm != std::string::npos && dk != std::string::npos && rsv < dfr && dfr != std::string::npos, "the boot-DPM deferral is set only when dp4k-armed, after the last veto");
        size_t n = 0; for (size_t at = s.find("smu_boot_dpm_set_s3_defer(true)"); at != std::string::npos; at = s.find("smu_boot_dpm_set_s3_defer(true)", at + 1)) n++;
        expect(n == 1u, "one place sets the boot-DPM deferral");
    }
    std::printf("s3arm: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
