// 0.1.105: an HDMI second monitor gets the second DisplayPort display's DRAWING SIZES (884, n48dp2m::draw_size: 5120x2880, 6016x3384,
// 6720x3780 over a 3840x2160 plane; 4480x2520 over 2560x1440). Garnet (InSnh-Gd/Garnet, MIT) lists HiDPI sizes on an HDMI 4K60 monitor; before
// this such a nub answered only the old ABI-1 table (mode 1: the plane's own size).
// Which nubs: slot 1 (display index 2: the RX 9060 XT's HDMI monitor on PHY C, DDC 2) while no DisplayPort link owns it, and slot 0 (display index 1:
// the RX 9070 XT's HDMI monitor B) outside an HDMI 144 trial boot; both only when the plane has at least one drawing size (width >= 2560: a
// 1080p monitor keeps the old table unchanged, and the HDMI EDID table (1080p rows only) never meets a plane with drawing sizes).
// The table: row 0 = the snapshot (id 1, what the plane scans), then the same mode at every drawing size the plane has. A drawing size changes
// nothing on the hardware (the step is only recorded): macOS draws that many pixels and the Metal bundle brings them down to the plane, as on
// the second DisplayPort display; the aux framebuffer (Navi48Accel >= 0.0.11) takes rows larger than the snapshot's aperture (fb4_row_ok).
// NVRAM navi48-nohdmihidpi=1 = off (the old tables). Included in the nub's private namespace, after gDp2Ops4.
volatile uint32_t gHdmicDraw[2] = { 0u, 0u };   // per nub slot: the drawing-size step macOS selected (0 = the plane's size)
volatile uint32_t gHdmicHidpiOff = 2u;            // 2 unread, 1 off, 0 on
int hdmic_slot(void *nub) {
    if (nub == nullptr) return -1;
    int slot = -1;
    // slot 1 only on the RX 9060 XT with the HDMI monitor on PHY C (DDC line 2): on the RX 9070 XT slot 1 is the second DisplayPort display, also while
    // it waits idle for a hot-plug without a link (navi48-dp2idle), and that slot keeps its own table
    if (nub == (void *)gNub[1] && !n48dcn::dp2SlotNub() && amdgpu::tester_desktop() && gSnap[1].ddcLine == 2u) slot = 1;      // 0.1.111: an adopted HdmiC display has the rate table
    else if (nub == (void *)gNub[0] && !gTrialLifetimeHeld) slot = 0;
    if (slot < 0 || !__atomic_load_n(&gHaveSnap[slot], __ATOMIC_ACQUIRE)) return -1;
    uint32_t off = __atomic_load_n(&gHdmicHidpiOff, __ATOMIC_ACQUIRE);
    if (off == 2u) { off = ::navi48_nvram_u32("navi48-nohdmihidpi") == 1u ? 1u : 0u; __atomic_store_n(&gHdmicHidpiOff, off, __ATOMIC_RELEASE); }
    if (off != 0u) return -1;
    for (uint32_t k = 1u; k <= n48dp2m::kDrawSteps; ++k) if (n48dp2m::draw_size(gSnap[slot].w, gSnap[slot].h, k).w != 0u) return slot;   // 2560x1440 has step 3 only
    return -1;
}
bool hdmic_hidpi_nub(void *nub) { return hdmic_slot(nub) >= 0; }
int hdmic_row(void *nub, uint32_t ordinal, N48DispMode4 *out) {
    const int slot = hdmic_slot(nub);
    if (!out || slot < 0) return -1;
    const N48DispSnap &s = gSnap[slot];
    N48DispMode4 b{};
    b.id = 1u; b.w = s.w; b.h = s.h; b.pitchBytes = s.pitchBytes; b.refresh1616 = s.refresh1616; b.pixHz = s.pixHz;
    b.flags = N48_DM4_VALID | N48_DM4_SAFE | N48_DM4_DEFAULT;
    if (ordinal == 0u) { *out = b; return 0; }
    uint32_t o = ordinal;
    for (uint32_t k = 1u; k <= n48dp2m::kDrawSteps; ++k) {
        const n48dp2m::DrawSize d = n48dp2m::draw_size(s.w, s.h, k);
        if (d.w == 0u) continue;
        if (--o == 0u) {
            *out = b; out->id = n48dp2m::mode_id(1u, k); out->w = d.w; out->h = d.h; out->pitchBytes = d.w * 4u; out->flags = N48_DM4_VALID;   // never Safe / Default
            return 0;
        }
    }
    return 1;
}
int hdmic_set(void *nub, uint32_t mode, uint32_t *now) {
    if (!now) return N48_SMR_REFUSED;
    const int slot = hdmic_slot(nub);
    *now = n48dp2m::mode_id(1u, slot >= 0 ? __atomic_load_n(&gHdmicDraw[slot], __ATOMIC_ACQUIRE) : 0u);
    const uint32_t step = n48dp2m::size_of(mode);
    if (slot < 0 || n48dp2m::rate_of(mode) != 1u || !n48dp2m::step_ok(gSnap[slot].w, gSnap[slot].h, step)) {
        FBLOG("HDMI second display: set_mode %#x REFUSED (only the plane's own mode, at its size or a drawing size)", mode);
        return N48_SMR_REFUSED;
    }
    __atomic_store_n(&gHdmicDraw[slot], step, __ATOMIC_RELEASE); *now = mode;
    FBLOG("HDMI second display (index %d): set_mode %#x -> drawing-size step %u recorded (nothing programmed)", slot + 1, mode, step);
    return N48_SMR_OK;
}
int hdmic_state(void *nub, uint32_t *now, uint32_t *flags) {
    const int slot = hdmic_slot(nub);
    if (!now || !flags || slot < 0) return -1;
    *now = n48dp2m::mode_id(1u, __atomic_load_n(&gHdmicDraw[slot], __ATOMIC_ACQUIRE)); *flags = 0u;
    return 0;
}
const N48DispOps4 gHdmicOps4 = {
    N48_DISP_OPS4_MAGIC, N48_DISP_ABI4, (uint32_t)sizeof(N48DispOps4), 1105u, 0u, 0u,
    op_snapshot, op_power, op_trace, hdmic_row, hdmic_set, hdmic_state, nullptr, nullptr, nullptr, { nullptr }
};
