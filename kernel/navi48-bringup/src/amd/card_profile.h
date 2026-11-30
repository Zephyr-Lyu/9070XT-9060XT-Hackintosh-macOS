//
//  card_profile.h — which RDNA4 card this kext is driving (one kext, a table of cards).
//
//  The PCI device ID chooses the profile in probe(); the IP discovery table confirms it in start()
//  (GC / PSP / SMU / SDMA versions). A profile names the firmware set the bring-up ladder loads.
//
//  Navi 48 (RX 9070 XT / 9070 / 9070 GRE / AI PRO R9700) is the proven card: its profile reproduces
//  exactly what 0.0.969 did. Navi 44 (RX 9060 XT) is NOT proven: by default the kext only surveys it
//  (read-only) and goes no further; boot-arg navi48-n44=<stage> lets a tester allow one more step.
//
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace amdgpu {

enum class CardKind : uint8_t { Unknown = 0, Navi48 = 1, Navi44 = 2 };

struct CardVer { uint8_t major, minor, rev; };

struct CardProfile {
    CardKind    kind;
    const char *chip;        // "Navi 48"
    const char *gfx;         // "gfx1201"
    CardVer     gc, psp, smu, sdma;
    bool        proven;      // full bring-up allowed without a tester boot-arg
};

// Profile for a PCI device ID (0x1002 vendor assumed); nullptr = not an RDNA4 card we know.
const CardProfile *card_profile_for_device(uint16_t device);
// The profile chosen for this boot (Navi 48 until card_profile_select runs: the 0.0.969 behaviour).
const CardProfile &card();
void card_profile_select(const CardProfile *p);
// Graphics layout from the discovery binary's GC table (Linux amdgpu_discovery_get_gfx_info, gc_info v1.x):
// what gfx_gpu_early_init needs. Navi 48 keeps its hard-coded layout (0.0.969) and only cross-checks this.
struct CardGcInfo {
    bool     valid;
    uint32_t se, sa_per_se, rb_per_se, cu_per_sa;   // cu_per_sa = 2 * (wgp0 + wgp1) per SA
};
// Parses `bin` = the discovery binary itself (starting at its 0x28211407 signature), `size` bytes.
bool card_parse_gc_info(const uint8_t *bin, size_t size, CardGcInfo &out);
void card_set_gc_info(const CardGcInfo &gi);   // once, from start() after the discovery table validated
const CardGcInfo &card_gc_info();

// 0.0.994 (re-created from 0.0.981 = rc4k, the build that brought the tester's RX 9060 XT to its desktop): tester step 4. Set ONCE in
// cardConfirmed() on an unproven card whose step is 17 (engines) AND whose NVRAM navi48-nativeboot=1 (RDNA4 Settings "Step 4: desktop";
// the boot guard writes it back to 0): for THIS boot the native / Metal switches count as present and =1 (navi48-native, -metal, -metal-ws,
// -metal-disp, -m6, -m6flip, -multisession, -apps, the DP producer) and the native boot waits until RDNA4FB has matched. Never set on a proven card.
extern volatile uint32_t gN48TesterDesktop;
inline bool tester_desktop() { return __atomic_load_n(&gN48TesterDesktop, __ATOMIC_ACQUIRE) != 0u; }

// Does a discovered version triple match the profile's? (used to confirm the PCI ID in start())
inline bool card_ver_is(const CardVer &v, uint8_t ma, uint8_t mi, uint8_t re) { return v.major == ma && v.minor == mi && v.rev == re; }

} // namespace amdgpu
