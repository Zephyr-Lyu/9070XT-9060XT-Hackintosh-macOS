// Option 4, stage 4d: the second display's hardware cursor on BOTH halves of the paired 4K (HUBP1 left, HUBP3 right, ODM 2:1 under OTG1).
// Pure: no hardware, no kernel headers (tests/pipeswap/d2cursor_pair_test.cpp).
//
// Each pipe blends the cursor into its own pixels (the cursor sits in the pipe's DPP/CM), so each half gets its own position in its
// OWN coordinates (amdgpu hubp401_cursor_set_position: x_pos = x - the slice start; a negative x_pos moves into HOT_SPOT and x_pos
// becomes 0; a pipe the cursor does not reach has the cursor off). The image, size and settings are the same on both pipes.
// The 4K engine's own cursor (dcn41_dp_cursor.c) uses the same split: each half's x lies in [0, 1920).
#pragma once
#include <stdint.h>

namespace n48d2c {

// The cursor registers of pipe p (DCN 4.1, segment 2): HUBP stride 0xdc, DPP/CM stride 0x16b.
// Pipe 1 = 0x755 / 0x72f / 0x6d3 / 0xe5c (navi48_dp2_cursor.inc kRegs), pipe 3 = 0x90d / 0x8e7 / 0x88b / 0x1132 (dcn41_dp_cursor.c).
struct Regs { uint32_t ctl, addr, addrHi, size, pos, hot, dst, set, mall, cm, fpG, fpRB, mat; };
constexpr Regs regs(uint32_t p) {
    return Regs{ 0x679u + p * 0xdcu, 0x67au + p * 0xdcu, 0x67bu + p * 0xdcu, 0x67cu + p * 0xdcu, 0x67du + p * 0xdcu, 0x67eu + p * 0xdcu,
                 0x680u + p * 0xdcu, 0x653u + p * 0xdcu, 0x5f7u + p * 0xdcu, 0xcf1u + p * 0x16bu, 0xcf4u + p * 0x16bu, 0xcf5u + p * 0x16bu,
                 0xcf6u + p * 0x16bu };
}
constexpr bool has(const Regs &r, uint32_t off) {
    return off == r.ctl || off == r.addr || off == r.addrHi || off == r.size || off == r.pos || off == r.hot || off == r.dst ||
           off == r.set || off == r.mall || off == r.cm || off == r.fpG || off == r.fpRB || off == r.mat;
}

// The placement of one pipe's cursor.
struct Place {
    bool visible;
    uint32_t pos;   // CURSOR_POSITION: y in [14:0], x in [29:15]
    uint32_t hot;   // CURSOR_HOT_SPOT: x in [23:16], y in [7:0]
    uint32_t dst;   // CURSOR_DST_OFFSET: DST_X_OFFSET (x * refclk / pixel clock)
};
// x, y: the cursor's top-left on the plane (panel pixels; may be negative). w, h: the image (1..128). planeH: the plane's height.
// The pipe shows plane columns [start, start + width). want: macOS asked for it visible and an image exists.
constexpr Place place(int32_t x, int32_t y, uint32_t w, uint32_t h, uint32_t planeH, uint32_t start, uint32_t width, bool want, uint32_t pixKhz) {
    const int64_t lx = (int64_t)x - (int64_t)start;
    bool vis = want && w != 0u && h != 0u && width != 0u && pixKhz != 0u;
    uint32_t hx = 0u, hy = 0u, px = 0u, py = 0u;
    if (lx < 0) { if (-lx >= (int64_t)w) vis = false; else hx = (uint32_t)-lx; }
    else px = (uint32_t)lx;
    if (y < 0) { if (-(int64_t)y >= (int64_t)h) vis = false; else hy = (uint32_t)-y; }
    else py = (uint32_t)y;
    if (px >= width || py >= planeH) vis = false;
    if (!vis) return Place{ false, 0u, 0u, 0u };
    return Place{ true, (py & 0x7fffu) | (px << 15), (hx << 16) | hy, (uint32_t)((uint64_t)px * 100000u / pixKhz) & 0x3fffu };
}

// The two pipes of the second display: one (pipe 1, the whole plane) or two (pipe 1 the left half, pipe 3 the right).
struct Layout { uint32_t count; uint32_t pipe[2]; uint32_t start[2]; uint32_t width[2]; };
constexpr Layout layout(bool paired, uint32_t planeW) {
    if (!paired || planeW < 2u || (planeW & 1u)) return Layout{ 1u, { 1u, 0u }, { 0u, 0u }, { planeW, 0u } };
    return Layout{ 2u, { 1u, 3u }, { 0u, planeW / 2u }, { planeW / 2u, planeW / 2u } };
}

// What the cursor has to do when the descriptor's pairing differs from what was programmed last.
//   Reprogram   the image registers again on every pipe of the layout (pipe 3 never had them, or the engine's modeset ran)
//   OffRight    pipe 3 is no longer the display's: its cursor off (only while its HUBP is powered), then pipe 1 alone
enum class Change : uint32_t { None = 0, Reprogram, OffRight };
constexpr Change change(bool hwPaired, bool paired) { return hwPaired == paired ? Change::None : paired ? Change::Reprogram : Change::OffRight; }

}  // namespace n48d2c
