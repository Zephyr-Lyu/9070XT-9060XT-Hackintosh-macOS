// capnotice_test.cpp - host test of n48dpmem::capability_notice_ignorable (amd/smu_boot_dpm.h).
// Build: clang++ -std=c++17 -Wall -Wextra -Werror -Isrc/amd tests/capnotice_test.cpp -o /tmp/capnotice_test && /tmp/capnotice_test
#include "smu_boot_dpm.h"
#include <cstdio>

static int checks = 0, failed = 0;
static void expect(bool ok, const char *what) { checks++; if (!ok) { failed++; std::printf("FAIL: %s\n", what); } }

// IOPM.h: kIOPMSystemCapabilityCPU 1, Graphics 2, Audio 4, Network 8; change flags: WillChange 1, DidChange 2.
constexpr uint32_t CPU = 1u, GFX = 2u, AUD = 4u, NET = 8u, KNOWN = CPU | GFX | AUD | NET, WILL = 1u, DID = 2u;
static bool ign(uint32_t flags, uint32_t from, uint32_t to) { return n48dpmem::capability_notice_ignorable(flags, from, to, CPU, GFX, KNOWN); }

int main() {
    // The two transitions of the "sleep problem" (PMRD: ON_STATE->ON_STATE, f->9 and 9->f), both phases.
    expect(ign(WILL, 0xf, 0x9), "f->9 will: dark state, the machine stays on");
    expect(ign(DID,  0xf, 0x9), "f->9 did");
    expect(ign(WILL, 0x9, 0xf), "9->f will: back from the dark state");
    expect(ign(DID,  0x9, 0xf), "9->f did");

    // What was ignorable before stays ignorable.
    expect(ign(WILL, 0xf, 0xf), "ON->ON with everything kept (688)");
    expect(ign(DID,  0xf, 0xf), "ON->ON, did phase");
    expect(ign(0u, 0u, 0xf), "the initial snapshot of a new priority client (flags 0, from 0)");
    expect(ign(0u, 0u, 0x9), "the initial snapshot taken in the dark state");
    expect(ign(WILL, CPU | GFX, CPU | GFX), "CPU + graphics only, kept");

    // Other dark-state shapes with the CPU kept on both sides.
    expect(ign(WILL, 0xf, 0x1), "f->1: only the CPU left");
    expect(ign(WILL, 0x1, 0xf), "1->f");
    expect(ign(WILL, 0x9, 0x9), "9->9");
    expect(ign(WILL, 0xb, 0x9), "b->9: graphics and network to network");

    // A real sleep and the wake from it must still invalidate.
    expect(!ign(WILL, 0xf, 0x0), "f->0: system sleep");
    expect(!ign(DID,  0xf, 0x0), "f->0 did");
    expect(!ign(WILL, 0x9, 0x0), "9->0: sleep from the dark state");
    expect(!ign(WILL, 0x0, 0xf), "0->f: wake from sleep (the card may have lost its power)");
    expect(!ign(DID,  0x0, 0xf), "0->f did");
    expect(!ign(WILL, 0x0, 0x9), "0->9: dark wake from sleep");
    expect(!ign(WILL, 0xe, 0xf), "e->f: the CPU capability was away before");
    expect(!ign(WILL, 0xf, 0xe), "f->e: the CPU capability goes away");
    expect(!ign(0u, 0u, 0x0), "an initial snapshot without the CPU capability");
    expect(!ign(0u, 0u, 0xe), "an initial snapshot without the CPU capability, others set");

    // Unknown capability bits are never trusted.
    expect(!ign(WILL, 0xf, 0x1f), "an unknown bit after");
    expect(!ign(WILL, 0x1f, 0xf), "an unknown bit before");
    expect(!ign(0u, 0u, 0x19), "an unknown bit in the initial snapshot");
    expect(!ign(WILL, 0x80000001u, 0x9), "a high unknown bit before");

    // Degenerate arguments: no CPU mask means nothing can be proven.
    expect(!n48dpmem::capability_notice_ignorable(WILL, 0xf, 0x9, 0u, GFX, KNOWN), "cpu mask 0");
    expect(!n48dpmem::capability_notice_ignorable(0u, 0u, 0xf, 0u, GFX, KNOWN), "cpu mask 0, initial snapshot shape");
    // The graphics mask no longer decides anything.
    expect(n48dpmem::capability_notice_ignorable(WILL, 0xf, 0x9, CPU, 0u, KNOWN), "graphics mask 0: same answer");
    expect(n48dpmem::capability_notice_ignorable(WILL, 0xf, 0x9, CPU, AUD, KNOWN), "another graphics mask: same answer");

    // Every from / to pair of known bits with a nonzero change flag: ignorable exactly when the CPU bit is on both sides.
    for (uint32_t from = 0; from <= 0xf; from++)
        for (uint32_t to = 0; to <= 0xf; to++)
            for (uint32_t flags = WILL; flags <= DID; flags++)
                expect(ign(flags, from, to) == (((from & CPU) != 0u) && ((to & CPU) != 0u)), "exhaustive: CPU kept on both sides");

    // S3 sleep deferral: only CanSleep / WillSleep are deferred to s3Save(), and only when S3 resume is armed.
    constexpr uint32_t CAN_SLEEP = 0xe0000270u, WILL_SLEEP = 0xe0000280u, WILL_NOT_SLEEP = 0xe0000290u,
                       WILL_POWER_ON = 0xe0000320u, HAS_POWERED_ON = 0xe0000300u, CAP_CHANGE = 0xe0000340u,
                       POWER_OFF = 0xe0000250u, RESTART = 0xe0000310u;
    expect(!n48dpmem::sleep_notice_deferred_to_s3(false, CAN_SLEEP, CAN_SLEEP, WILL_SLEEP), "S3 unarmed: CanSleep not deferred");
    expect(!n48dpmem::sleep_notice_deferred_to_s3(false, WILL_SLEEP, CAN_SLEEP, WILL_SLEEP), "S3 unarmed: WillSleep not deferred");
    expect(n48dpmem::sleep_notice_deferred_to_s3(true, CAN_SLEEP, CAN_SLEEP, WILL_SLEEP), "S3 armed: CanSleep deferred");
    expect(n48dpmem::sleep_notice_deferred_to_s3(true, WILL_SLEEP, CAN_SLEEP, WILL_SLEEP), "S3 armed: WillSleep deferred");
    expect(!n48dpmem::sleep_notice_deferred_to_s3(true, WILL_NOT_SLEEP, CAN_SLEEP, WILL_SLEEP), "S3 armed: WillNotSleep still invalidates");
    expect(!n48dpmem::sleep_notice_deferred_to_s3(true, WILL_POWER_ON, CAN_SLEEP, WILL_SLEEP), "S3 armed: WillPowerOn still invalidates");
    expect(!n48dpmem::sleep_notice_deferred_to_s3(true, HAS_POWERED_ON, CAN_SLEEP, WILL_SLEEP), "S3 armed: HasPoweredOn still invalidates");
    expect(!n48dpmem::sleep_notice_deferred_to_s3(true, CAP_CHANGE, CAN_SLEEP, WILL_SLEEP), "S3 armed: CapChange (e.g. 9->0) still invalidates");
    expect(!n48dpmem::sleep_notice_deferred_to_s3(true, POWER_OFF, CAN_SLEEP, WILL_SLEEP), "S3 armed: PowerOff still invalidates");
    expect(!n48dpmem::sleep_notice_deferred_to_s3(true, RESTART, CAN_SLEEP, WILL_SLEEP), "S3 armed: Restart still invalidates");

    std::printf("capnotice_test: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
