//
//  fw_table.cpp — implementation of ../fw/fw_table.h.
//
//  Lives in src/amd/ (not src/fw/, despite the header living there) on
//  purpose: the Makefile globs `src/fw/*.c` and `src/amd/*.cpp`, but NOT
//  `src/fw/*.cpp` (see the Makefile's CXX_SRCS/C_SRCS lines, and
//  PORTING.md rule 8 — the Makefile is not to be edited). A same-
//  directory src/fw/fw_table.cpp would therefore never be added to
//  CXX_SRCS and would silently never compile or link. Putting the C++
//  translation unit here, picked up by `$(wildcard src/amd/*.cpp)`,
//  keeps the build's existing glob untouched while still building this
//  file. fw_table.h itself is a header (not compiled directly), so its
//  location in src/fw/ has no effect on the build.
//
//  No allocation, no STL, no exceptions/RTTI. Table build strategy:
//
//  Each generated src/fw/fw_<blob>.c defines `fw_<blob>_size` as an
//  extern `const size_t` in ITS OWN translation unit — this TU only sees
//  its *declaration*, not its value, so `fw_<blob>_size` cannot be used
//  as a constant-expression initializer here (tried `constexpr FwBlob
//  kFwTable[] = { { fw_x, fw_x_size, ... }, ... };` first: clang rejects
//  it — "constexpr variable must be initialized by a constant
//  expression" / "initializer of 'fw_x_size' is unknown" — because
//  copying an extern object's *value* across translation units is not a
//  link-time-resolvable relocation the way taking its *address* is).
//  The general fix for a POD table like this is a C++ dynamic
//  initializer (global constructor), but that needs the kext's C++
//  runtime to run `__mod_init_func`-style initializers before anything
//  calls fw_get()/fw_find_by_name() — an ordering guarantee this file
//  shouldn't assume. Instead, g_table[]/g_built below are plain
//  zero-initialized globals (.bss, no initializer at all) and
//  build_table() fills them in with an ordinary function call the first
//  time either public entry point runs — ordinary runtime assignments,
//  no allocation, no static-initialization-order dependency.
//
#include "../fw/fw_table.h"
#include "card_profile.h"

namespace amdgpu {

// ---- extern "C" symbols from the generated src/fw/fw_*.c files --------
//
// Names/format match tools/embed-firmware.py's output and the existing
// hand-written src/fw/fw_psp_sos.c: `const uint8_t <sym>[]` (64-byte
// aligned) + `const size_t <sym>_size`.
extern "C" {

extern const uint8_t fw_psp_14_0_3_sos[];
extern const size_t  fw_psp_14_0_3_sos_size;

extern const uint8_t fw_psp_14_0_3_ta[];
extern const size_t  fw_psp_14_0_3_ta_size;

extern const uint8_t fw_gc_12_0_1_imu[];
extern const size_t  fw_gc_12_0_1_imu_size;

extern const uint8_t fw_gc_12_0_1_pfp[];
extern const size_t  fw_gc_12_0_1_pfp_size;

extern const uint8_t fw_gc_12_0_1_me[];
extern const size_t  fw_gc_12_0_1_me_size;

extern const uint8_t fw_gc_12_0_1_mec[];
extern const size_t  fw_gc_12_0_1_mec_size;

extern const uint8_t fw_gc_12_0_1_uni_mes[];
extern const size_t  fw_gc_12_0_1_uni_mes_size;

extern const uint8_t fw_gc_12_0_1_rlc[];
extern const size_t  fw_gc_12_0_1_rlc_size;

extern const uint8_t fw_smu_14_0_3[];
extern const size_t  fw_smu_14_0_3_size;

extern const uint8_t fw_sdma_7_0_1[];
extern const size_t  fw_sdma_7_0_1_size;

// Navi 44 (RX 9060 XT) set: OPTIONAL blobs (the Makefile embeds a zero-length array when firmware/<name>.bin is
// absent). fw_get() then hands back size 0 and every loader refuses: a Navi 44 card without its firmware stops
// before anything is sent to the PSP.
extern const uint8_t fw_psp_14_0_2_sos[];     extern const size_t fw_psp_14_0_2_sos_size;
extern const uint8_t fw_psp_14_0_2_ta[];      extern const size_t fw_psp_14_0_2_ta_size;
extern const uint8_t fw_gc_12_0_0_imu[];      extern const size_t fw_gc_12_0_0_imu_size;
extern const uint8_t fw_gc_12_0_0_pfp[];      extern const size_t fw_gc_12_0_0_pfp_size;
extern const uint8_t fw_gc_12_0_0_me[];       extern const size_t fw_gc_12_0_0_me_size;
extern const uint8_t fw_gc_12_0_0_mec[];      extern const size_t fw_gc_12_0_0_mec_size;
extern const uint8_t fw_gc_12_0_0_uni_mes[];  extern const size_t fw_gc_12_0_0_uni_mes_size;
extern const uint8_t fw_gc_12_0_0_rlc[];      extern const size_t fw_gc_12_0_0_rlc_size;
extern const uint8_t fw_smu_14_0_2[];         extern const size_t fw_smu_14_0_2_size;
extern const uint8_t fw_sdma_7_0_0[];         extern const size_t fw_sdma_7_0_0_size;

} // extern "C"

namespace {

constexpr uint32_t kCount = static_cast<uint32_t>(FwId::Count);

// Plain zero-initialized statics — no constructor, lands in .bss.
FwBlob g_table[kCount];
bool   g_built = false;
CardKind g_builtFor = CardKind::Unknown;   // the table follows the card chosen in probe()

// Fills g_table[] with ordinary runtime assignments (reads each extern
// fw_<blob>_size's actual value — valid the moment this kext's segments
// are mapped, well before any bring-up code could call fw_get()). Safe
// to call repeatedly; only the first call does anything. Bring-up is
// single-threaded through this point, so no guard/lock is used — see
// the file header.
//
// GC_MES, GC_MES1 and GC_TOC have no embedded blob on this card's
// non-kicker psp_14_0_3/gfx1201 bring-up ladder (uni_mes supersedes the
// legacy split MES pair; TOC is only loaded for psp_14_0_5), so those
// rows keep data=nullptr, size=0 — see fw_table.h.
void build_table_navi44();
void build_table() {
    if (g_built && g_builtFor == card().kind) return;
    if (card().kind == CardKind::Navi44) { build_table_navi44(); g_builtFor = CardKind::Navi44; g_built = true; return; }

    g_table[static_cast<uint32_t>(FwId::PSP_SOS)] =
        FwBlob{ fw_psp_14_0_3_sos, fw_psp_14_0_3_sos_size, "psp_14_0_3_sos", FwId::PSP_SOS };
    g_table[static_cast<uint32_t>(FwId::PSP_TA)] =
        FwBlob{ fw_psp_14_0_3_ta, fw_psp_14_0_3_ta_size, "psp_14_0_3_ta", FwId::PSP_TA };
    g_table[static_cast<uint32_t>(FwId::GC_IMU)] =
        FwBlob{ fw_gc_12_0_1_imu, fw_gc_12_0_1_imu_size, "gc_12_0_1_imu", FwId::GC_IMU };
    g_table[static_cast<uint32_t>(FwId::GC_PFP)] =
        FwBlob{ fw_gc_12_0_1_pfp, fw_gc_12_0_1_pfp_size, "gc_12_0_1_pfp", FwId::GC_PFP };
    g_table[static_cast<uint32_t>(FwId::GC_ME)] =
        FwBlob{ fw_gc_12_0_1_me, fw_gc_12_0_1_me_size, "gc_12_0_1_me", FwId::GC_ME };
    g_table[static_cast<uint32_t>(FwId::GC_MEC)] =
        FwBlob{ fw_gc_12_0_1_mec, fw_gc_12_0_1_mec_size, "gc_12_0_1_mec", FwId::GC_MEC };
    g_table[static_cast<uint32_t>(FwId::GC_MES)] =
        FwBlob{ nullptr, 0, "gc_12_0_1_mes", FwId::GC_MES };
    g_table[static_cast<uint32_t>(FwId::GC_MES1)] =
        FwBlob{ nullptr, 0, "gc_12_0_1_mes1", FwId::GC_MES1 };
    g_table[static_cast<uint32_t>(FwId::GC_UNI_MES)] =
        FwBlob{ fw_gc_12_0_1_uni_mes, fw_gc_12_0_1_uni_mes_size, "gc_12_0_1_uni_mes", FwId::GC_UNI_MES };
    g_table[static_cast<uint32_t>(FwId::GC_RLC)] =
        FwBlob{ fw_gc_12_0_1_rlc, fw_gc_12_0_1_rlc_size, "gc_12_0_1_rlc", FwId::GC_RLC };
    g_table[static_cast<uint32_t>(FwId::GC_TOC)] =
        FwBlob{ nullptr, 0, "gc_12_0_1_toc", FwId::GC_TOC };
    g_table[static_cast<uint32_t>(FwId::SMU)] =
        FwBlob{ fw_smu_14_0_3, fw_smu_14_0_3_size, "smu_14_0_3", FwId::SMU };
    g_table[static_cast<uint32_t>(FwId::SDMA)] =
        FwBlob{ fw_sdma_7_0_1, fw_sdma_7_0_1_size, "sdma_7_0_1", FwId::SDMA };

    g_builtFor = CardKind::Navi48;
    g_built = true;
}

// Navi 44: same rows, its own blobs (linux-firmware names for GC 12.0.0 / MP0 14.0.2 / MP1 14.0.2 / SDMA 7.0.0).
void build_table_navi44() {
#define N44ROW(id, sym, nm) g_table[static_cast<uint32_t>(FwId::id)] = FwBlob{ sym, sym##_size, nm, FwId::id }
    N44ROW(PSP_SOS, fw_psp_14_0_2_sos, "psp_14_0_2_sos");
    N44ROW(PSP_TA, fw_psp_14_0_2_ta, "psp_14_0_2_ta");
    N44ROW(GC_IMU, fw_gc_12_0_0_imu, "gc_12_0_0_imu");
    N44ROW(GC_PFP, fw_gc_12_0_0_pfp, "gc_12_0_0_pfp");
    N44ROW(GC_ME, fw_gc_12_0_0_me, "gc_12_0_0_me");
    N44ROW(GC_MEC, fw_gc_12_0_0_mec, "gc_12_0_0_mec");
    N44ROW(GC_UNI_MES, fw_gc_12_0_0_uni_mes, "gc_12_0_0_uni_mes");
    N44ROW(GC_RLC, fw_gc_12_0_0_rlc, "gc_12_0_0_rlc");
    N44ROW(SMU, fw_smu_14_0_2, "smu_14_0_2");
    N44ROW(SDMA, fw_sdma_7_0_0, "sdma_7_0_0");
#undef N44ROW
    g_table[static_cast<uint32_t>(FwId::GC_MES)]  = FwBlob{ nullptr, 0, "gc_12_0_0_mes", FwId::GC_MES };
    g_table[static_cast<uint32_t>(FwId::GC_MES1)] = FwBlob{ nullptr, 0, "gc_12_0_0_mes1", FwId::GC_MES1 };
    g_table[static_cast<uint32_t>(FwId::GC_TOC)]  = FwBlob{ nullptr, 0, "gc_12_0_0_toc", FwId::GC_TOC };
}

// Manual equality check — deliberately not strcmp/strncmp. PORTING.md /
// the task brief only guarantee memcpy/memset/strlen/strncmp out of
// <string.h> in this kernel; strcmp isn't in that guaranteed set, and a
// bounded strncmp would need an arbitrary length cap for what is really
// an unbounded exact-match. Blob names are short, static, NUL-terminated
// C strings on both sides, so a plain loop is simplest and dependency-free.
bool str_eq(const char *a, const char *b) {
    while (*a != '\0' && *b != '\0') {
        if (*a != *b) return false;
        ++a;
        ++b;
    }
    return *a == *b; // both must be at NUL simultaneously
}

} // anonymous namespace

const FwBlob *fw_get(FwId id) {
    build_table();
    uint32_t idx = static_cast<uint32_t>(id);
    if (idx >= kCount) return nullptr;
    return &g_table[idx];
}

const FwBlob *fw_find_by_name(const char *name) {
    if (name == nullptr) return nullptr;
    build_table();
    for (uint32_t i = 0; i < kCount; ++i) {
        if (str_eq(g_table[i].name, name)) return &g_table[i];
    }
    return nullptr;
}

} // namespace amdgpu
