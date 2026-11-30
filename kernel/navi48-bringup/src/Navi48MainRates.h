#pragma once
#include <stdint.h>
// 0.1.5 / RDNA4FB 0.0.33 (global monitor modes, step 2b): the refresh rates of the MAIN display when its monitor is NOT the qualified one
// (any monitor, any RDNA4 card). Off unless NVRAM navi48-mainrates=1.
//
// The bring-up kext owns the link and the pipe; RDNA4FB owns the list macOS sees. The kext builds the monitor's mode table from ITS OWN EDID
// (the second display's builder, n48dp2m, run for pipe 0) and hands RDNA4FB the rows (op Table, once, before WindowServer asks for modes).
// RDNA4FB lists them (with its drawing sizes) and RECORDS macOS's selection; the kext asks for it (op Want) twice a second and, when it
// differs from what pipe 0 scans, runs the rate change (the second display's proven step list on OTG0 / HUBP0 / DP DTO0), measures it and
// reports what the pipe really scans (op Now). Same private-call pattern as Navi48DpWant.h: the kext calls RDNA4FB::callPlatformFunction.
// This header is copied byte for byte into RDNA4FB's src (the static_asserts pin the ABI).
#define N48_MAIN_RATES_FUNCTION "Navi48MainRatesV1"
namespace n48mainrates {
constexpr uint32_t kVersion = 1u;
constexpr uint32_t kMaxRows = 15u;          // rate ids 1..15 (RDNA4FB keeps a drawing-size index in bits 4..7 of a mode id)
enum : uint32_t { OpTable = 1u, OpWant = 2u, OpNow = 3u };
struct Row {
    uint32_t id;                            // 1..15; id 1 = the mode the pipe scans at boot
    uint32_t milliHz;                       // the row's refresh rate
    uint32_t pixKhz, hTotal, vTotal;        // its raster (for RDNA4FB's timing answers)
    uint32_t width, height;                 // its active size (all rows have the boot mode's size in this version)
};
struct Msg {
    uint32_t version = kVersion, size = sizeof(Msg), op = 0;
    uint32_t count = 0;                     // OpTable: rows used
    Row rows[kMaxRows] = {};
    uint32_t wanted = 0;                    // OpWant answer: the rate id macOS selected last (0 = no list published)
    uint32_t changes = 0;                   // OpWant answer: a new number = a new request
    uint32_t pad = 0;                       // keeps changedAtNs 8-byte aligned (explicit: no hidden padding in the ABI)
    uint64_t changedAtNs = 0;               // OpWant answer: uptime of the last change
    uint32_t now = 0, nowMilliHz = 0;       // OpNow: the rate id the pipe scans and its MEASURED rate
    uint32_t reserved = 0, accepted = 0;    // accepted: RDNA4FB's answer to OpTable (1 = the list is published)
};
static_assert(sizeof(Row) == 28, "main rates row ABI");
static_assert(sizeof(Msg) == 16 + 15 * 28 + 4 + 4 + 4 + 8 + 4 + 4 + 4 + 4 && sizeof(Msg) == 472, "main rates ABI");
inline bool row_ok(const Row &r) {
    return r.id >= 1u && r.id <= kMaxRows && r.milliHz >= 23000u && r.milliHz <= 500000u && r.pixKhz && r.hTotal > r.width && r.vTotal > r.height &&
           r.width >= 640u && r.height >= 480u;
}
inline bool table_ok(const Msg &m) {
    if (m.version != kVersion || m.size != sizeof(Msg) || m.op != OpTable || m.count < 1u || m.count > kMaxRows || m.reserved || m.pad) return false;
    for (uint32_t i = 0; i < m.count; ++i) {
        if (!row_ok(m.rows[i]) || m.rows[i].width != m.rows[0].width || m.rows[i].height != m.rows[0].height) return false;
        for (uint32_t j = 0; j < i; ++j) if (m.rows[j].id == m.rows[i].id) return false;
    }
    return m.rows[0].id == 1u;
}
// Settle time after a selection (WindowServer finishes its own mode change first), retry pacing, as the DP want rules.
constexpr uint64_t SettleNs = 1500000000ull, RetryNs = 1000000000ull;
constexpr uint32_t MaxTries = 3u;           // per request; a failed change that was undone is not tried again for the same request
}  // namespace n48mainrates
