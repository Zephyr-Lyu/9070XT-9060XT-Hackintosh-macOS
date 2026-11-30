// n48_bootarg_defaults.h - 0.0.991: the proven boot-argument set of the RX 9070 XT (installer/defaults/navi48.bootargs, 18 Nov 2026) built
// into the driver, so OpenCore's boot-args can shrink to what is not ours. A boot-argument that IS present always wins; an absent one
// takes the value below, only when a Navi 48 card (1002:7550 / 1002:7551) is in the machine and boot-arg navi48-nodefaults is not set.
// Not here on the owner's decision (24 Nov 2026): the power-management / clock and the measurement switches, which stay boot-args
// (navi48-smu, -smu-704-compat, -smu-tools, -early-uclk, -idle-clamp, -ppsmc-uclk-probe, -ppsmc-table-probe, -clock-capture,
// -smu-board-capture, -live-metrics, -post-engine-metrics, rdna4-card-facts).
#ifndef N48_BOOTARG_DEFAULTS_H
#define N48_BOOTARG_DEFAULTS_H
#include <stdint.h>
namespace n48bootarg {
struct Default { const char *name; uint32_t value; };
static const Default kNavi48Defaults[] = {
    // bring-up
    { "navi48bringup", 1 }, { "navi48-stage", 17 }, { "navi48-psp", 1 }, { "navi48-interrupts", 1 }, { "navi48-userq", 3 },
    { "navi48-native", 1 }, { "navi48-aux", 1 }, { "rdna4-off", 0 },
    // Metal
    { "navi48-metal", 1 }, { "navi48-metal-ws", 1 }, { "navi48-metal-disp", 1 }, { "navi48-metal-fact", 0 }, { "navi48-accel-gate", 0 },
    // displays
    { "navi48-disp2", 1 }, { "navi48-fb2", 1 }, { "navi48-dmubcmd", 1 }, { "navi48-m6", 1 }, { "navi48-m6flip", 1 },
    { "navi48-dal-numdisplays", 1 }, { "navi48-dal-wmtable", 1 }, { "rdna4-vbl", 1 }, { "rdna4-hwcursor", 1 }, { "rdna4-curmode", 2 },
    // 120 / 160 Hz
    { "navi48-dp120-linktest", 1 }, { "navi48-dp160-trial", 1 }, { "navi48-dp160-dcf750", 1 }, { "navi48-hdmi-rates-norestore", 1 },
    { "navi48-early-dal", 1 }, { "navi48-dalsmc", 1 },
    // applications
    { "navi48-apps", 1 }, { "navi48-multisession", 1 },
};
constexpr unsigned kNavi48DefaultCount = sizeof(kNavi48Defaults) / sizeof(kNavi48Defaults[0]);
inline const Default *default_for(const char *name) {
    for (unsigned i = 0; i < kNavi48DefaultCount; i++) {
        const char *a = kNavi48Defaults[i].name, *b = name; while (*a && *a == *b) { a++; b++; }
        if (*a == 0 && *b == 0) return &kNavi48Defaults[i];
    }
    return nullptr;
}
// writes the default as PE_parse_boot_argn writes a number: little-endian, `size` bytes (1..8)
inline void write_value(void *out, int size, uint64_t v) { uint8_t *o = static_cast<uint8_t *>(out); for (int i = 0; i < size; i++) o[i] = (uint8_t)(v >> (8 * i)); }
}  // namespace n48bootarg
#endif
