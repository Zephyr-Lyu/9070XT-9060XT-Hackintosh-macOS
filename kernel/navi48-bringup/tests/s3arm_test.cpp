// s3arm_test.cpp - host test of amd/n48_s3_arm_pure.h (kernel 0.1.119: no S3 resume on a foreign main display; 0.1.152: opt-in foreign
// resume, only when the foreign path is ready).
// Build: clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined -Isrc/amd tests/s3arm_test.cpp -o /tmp/s3arm_test && /tmp/s3arm_test
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "n48_s3_arm_pure.h"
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
    for (Arm a : { Arm::ForeignMain, Arm::ForeignNotReady }) {
        expect(std::strstr(why(a), "NOT armed") != nullptr, "the refusal names itself");
        expect(std::strlen(why(a)) < 240u, "the note fits a registry property line");
    }
    expect(std::strcmp(why(Arm::Yes), "armed") == 0, "the yes is plain");
    std::printf("s3arm: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
