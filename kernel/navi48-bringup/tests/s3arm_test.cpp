// s3arm_test.cpp - host test of amd/n48_s3_arm_pure.h (kernel 0.1.119: no S3 resume on a foreign main display).
// Build: clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined -Isrc/amd tests/s3arm_test.cpp -o /tmp/s3arm_test && /tmp/s3arm_test
#include <cstdio>
#include <cstring>
#include "n48_s3_arm_pure.h"
using namespace n48s3arm;
static int checks = 0, failed = 0;
static void expect(bool ok, const char *what) { checks++; if (!ok) { failed++; std::printf("FAIL: %s\n", what); } }
int main() {
    expect(decide(false, 0u) == Arm::Yes, "the reference monitor arms the resume");
    expect(decide(false, 1u) == Arm::Yes, "the trial switch changes nothing for the reference monitor");
    expect(decide(true, 0u) == Arm::ForeignMain, "a foreign main display does not arm the resume");
    expect(decide(true, 2u) == Arm::ForeignMain, "only the value 1 is the trial switch");
    expect(decide(true, 0xffffffffu) == Arm::ForeignMain, "an unreadable switch is not the trial switch");
    expect(decide(true, 1u) == Arm::Yes, "navi48-s3foreign=1 arms it on a foreign main display");
    expect(std::strstr(why(Arm::ForeignMain), "NOT armed") != nullptr, "the refusal names itself");
    expect(std::strlen(why(Arm::ForeignMain)) < 200u, "the note fits a registry property line");
    std::printf("s3arm: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
