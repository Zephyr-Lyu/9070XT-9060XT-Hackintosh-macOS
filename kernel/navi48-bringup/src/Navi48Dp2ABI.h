// roadmap-4k160 844 / 853 (C3, milestone M-A): a SECOND DisplayPort link, brought up from scratch on connector 2 (PHY C / DIG2 / DP2 / AUX2 / HPD2) with
// pipe 1 (OTG1 + the DPG test pattern of `disp2 timing`). Selector 34 of the legacy user client. Shared by the kext, the tool and the host test.
#ifndef NAVI48_DP2_ABI_H
#define NAVI48_DP2_ABI_H
#include <stdint.h>
#define N48DP2_MAGIC 0x4e34384450324c4bull   /* "N48DP2LK": required by every op that writes */
enum { N48DP2_OP_STATUS = 0, N48DP2_OP_PROBE = 1, N48DP2_OP_UP = 2, N48DP2_OP_DOWN = 3,
       N48DP2_OP_PLANE = 4, N48DP2_OP_SHOW = 5, N48DP2_OP_PLANEOFF = 6,
       N48DP2_OP_UFCLEAR = 7,    // 862 (diagnosis): clear the latched underflow status of pipes 0, 1, 3 (HUBPn_DCHUBP_CNTL bit 31 pulsed); d2[0..5] = before / after
       N48DP2_OP_EDID = 8,       // 863 (S2): read the sink's complete EDID over AUX2 (E-DDC, I2C-over-AUX); also done inside `up`
       N48DP2_OP_RATE60 = 9, N48DP2_OP_RATE120 = 10, N48DP2_OP_RATE144 = 11, N48DP2_OP_RATE165 = 12,   // 864 (S2b): the second display's refresh rate (mode = op - 8: 1..4); the link stays trained
       N48DP2_OP_UNLINK = 13,    // 866 (hot-plug): the sink left: video stream, encoder and transmitter of the link off; pipe 1, its plane and its rate stay as they are
       N48DP2_OP_RELINK0 = 14, N48DP2_OP_RELINK1 = 15, N48DP2_OP_RELINK2 = 16,   // 866: bring the link up again on connector (op - 14) for the pipe that is still running (no clock / timing / plane step)
       N48DP2_OP_HPOFF = 17, N48DP2_OP_HPON = 18,                                 // 866: pause / resume the hot-plug watcher
       N48DP2_OP_MODEL60 = 19, N48DP2_OP_MODEL120 = 20, N48DP2_OP_MODEL144 = 21, N48DP2_OP_MODEL165 = 22,   // 868 (S3a): run the display model in the kernel for the second display's mode (op - 18); NO hardware access
       N48DP2_OP_FAKEOFF = 23, N48DP2_OP_FAKEON = 24,   // 876 (live swap, test): the NEXT relinks treat the display as another one (its base block, another serial, no extension) / as itself again
       N48DP2_OP_MAINMOVE0 = 25, N48DP2_OP_MAINMOVE1 = 26, N48DP2_OP_MAINMOVE2 = 27,   // 877 (H-B): the MAIN display's cable is on connector (op - 25) now: its encoder moves there (no training: the return to 60 Hz follows)
       N48DP2_OP_MAINHPOFF = 28, N48DP2_OP_MAINHPON = 29,                             // 877: the watcher does / does not move the main display by itself
       N48DP2_OP_UPIDLE = 30,      // hp1 (live hot-plug, stage P1): `up` WITHOUT a sink: pipe 1 at the typed 1920x1080@60 raster, no link (the state an unplug leaves); the watcher relinks later
       N48DP2_OP_HDMIUP = 31,      // hp2 (live hot-plug, stage P3 / H1): the slot (pipe 1, no DisplayPort link) drives the HDMI connector (TMDS, DVI) at its base mode
       N48DP2_OP_MODE_BASE = 32,   // 869 (S3b): op 32 + id = change the second display to mode `id` of its run-time table (1..16)
       N48DP2_OP_HDMIDOWN = 49,    // hp2: back to the unlinked DisplayPort slot (DIG3 off, transmitter off, DP DTO on, PLL3 released)
       N48DP2_OP_HDMIRATE_BASE = 50,   // hp3 (stage P3 / H2): op 50 + id = change the HDMI row to mode `id` of the run-time table (1..16)
       N48DP2_OP_LAST = 66 };   // 856 (M-B1): a real plane from VRAM on pipe 1 (the `disp2` plane ops of instance 1)
// rc: 0 = done. Everything else names where it stopped (stage) and why (reason / reg / value / expect).
enum { N48DP2_OK = 0, N48DP2_BAD_ARG = 1, N48DP2_OFF = 2, N48DP2_NO_DEVICE = 3, N48DP2_BUSY = 4, N48DP2_LAYOUT = 5, N48DP2_NO_SINK = 6,
       N48DP2_NOT_IDLE = 7, N48DP2_PAD = 8, N48DP2_AUX = 9, N48DP2_CAPS = 10, N48DP2_CLOCK = 11, N48DP2_TIMING = 12, N48DP2_ROUTE = 13,
       N48DP2_FIRMWARE = 14, N48DP2_SINK_SETUP = 15, N48DP2_TRAINING = 16, N48DP2_STREAM = 17, N48DP2_ALLOW = 18, N48DP2_STATE = 19, N48DP2_PLANE = 20,
       N48DP2_RATE = 21 };       // 864: a rate change stopped (stage 50..59; rate_* say where and what the display scans now)
enum { N48DP2_WHY_ASLEEP = 190 };      // reason of rc N48DP2_AUX: the monitor did not answer within the time it is given to wake up (dcn/navi48_dp2_wake_pure.h)
// stage: 1 preconditions, 2 pad, 3 caps, 4 pixel clock, 5 timing (disp2), 6 route / encoder clocks, 7 transmitter enable, 8 sink setup,
//        9 training, 10 training exit, 11 stream attributes, 12 unblank, 13 verify, 20.. the same steps of `down` in reverse order
struct Navi48Dp2Report {
    uint32_t version, op, rc, stage, reason, connector;
    uint32_t reg, value, expect;                 // the register (absolute dword; bit 31 = DPCD address) of the failing check
    uint8_t  dpcd[16], ext[16], status[6], sink_power, have_ext;
    uint32_t link_khz, lanes, eq_pattern, cr_us, eq_us;
    uint32_t train_error, train_stage, train_iter, voltage, preemphasis, train_status_valid;
    uint32_t dto_modulo, dto_phase, vid_m, d2_status, dmub_mode, commands;
    uint32_t dto_status, symclk_after_enable;    // 854: DP DTO 1 enable status after the clock stage; SYMCLKC as the firmware's ENABLE left it
    uint32_t soft_count, soft_reg, soft_value, soft_expect;   // 855: read-backs / waits of the stream stages (11, 12) that did not match: counted and reported (the first one), not fatal
    uint32_t det1;                               // 856: DCHUBBUB_DET1_CTRL when a plane op was judged (request in bits 0..4: 0 = the 4K is at a high rate, no plane)
    uint64_t d2[13];                             // 856: the packed result of the `disp2` plane op (n48d2_pack_plane)
    uint32_t edid_len, edid_status, edid_block;  // 863: bytes cached (0 = none), EdidAux::Status of the last read, the block that failed
    uint8_t  edid[512];                          // 863: the first four blocks of the cached EDID
    uint32_t ring_mode;                          // 853: 1 = own firmware-command flag, 2 = ring borrowed from the live 4K transport, 3 = from its return transport; | 0x100 = not handed back
    uint32_t regs[24];                           // see n48dp2::kReportRegs (read at the end of every op)
    uint64_t us;
    // 864 (S2b), the rate ops. stage: 50 admission, 51 capture of the 60 Hz image, 52 plan, 53 allow-list preflight, 54 the steps, 55 measurement,
    // 56 stream / sink check, 57 the steps of the way back, 58 its measurement.
    uint32_t rate_want, rate_from, rate_now;     // modes 1..4 = 60 / 120 / 144 / 165 Hz; rate_now = what the display is VERIFIED to scan after the op (0 = unknown)
    uint32_t rate_steps, rate_step, rate_soft;   // steps of the plan, the step that stopped it (index), optional waits that timed out
    uint32_t rate_frames, rate_window_us, rate_mhz, rate_expect_mhz;   // the measurement: frames counted, over how long, the rate in millihertz, the plan's
    uint32_t rate_restored, rate_mutated;        // 1 = the way back ran and was verified; 1 = at least one register was written
    uint32_t rate_sink[4];                       // DPCD 0x202..0x205 after the change (0xff = not read)
    uint32_t rate_stream, rate_fifo, rate_hubp;  // DP_VID_STREAM_CNTL, DIG_FIFO_CTRL0, HUBP1_DCHUBP_CNTL after the change
    uint32_t rate_plan_us, rate_rsv;             // how long the steps took
    // 866 (hot-plug). Filled by every op.
    uint32_t conn_real, conn_virt;               // the connector that carries (or last carried) the link: the card's own number, and the number the register accessors take
    uint32_t link_live;                          // 1 = the link is trained and the stream is on; 0 = the sink left (pipe 1 keeps running)
    uint32_t hp_state, hp_events, hp_fails;      // watcher: 0 not started, 1 watching a live link, 2 waiting for a sink, 3 paused; unlinks + relinks done; relinks that failed
    uint32_t edid_same, hp_rsv;                  // after a relink: 1 = the sink's EDID base block is the one read at boot
                                                 // 876: hp_rsv = sink state (bits 0..3: 0 the boot display, 1 another display that lists the running mode, 2 another display on the base mode,
                                                 // 3 another display without the base timing) | fake switch << 4 | mode to restore << 8 | rows the display lists << 16
    // 868 (S3a), the model ops: inputs = main display 3840x2160 @ 60 (533.25 MHz, DP HBR2, 10 bpc) + the second display's mode on DP at 8 bpc,
    // real clocks 600 / 600 / 600 MHz (exactly the inputs of tests/dml_digests.json).
    uint32_t model_rc, model_digest, model_bytes, model_us;      // n48dml_run's answer, n48dml_digest of its output, working memory, time
    uint32_t model_vals[16];                     // second stream: vstartup, vupdate offset, vupdate width, vready offset, keepout, det, refcyc_per_htotal, refcyc_x_after_scaler,
                                                 // min_ttu_vblank, dst_y_prefetch, qos_level_high_wm, refcyc_per_req_delivery_l; global: dispclk, dcfclk, deep-sleep dcfclk, urgent watermark
    // 869 (S3b): the second display's mode table (filled by every op)
    uint32_t mode_n, mode_now, model_runs, model_fails;   // modes in the table; the mode scanning now; model runs done for the table; runs without a plan
    uint32_t mode_id[16], mode_mhz[16];          // id and refresh rate in millihertz
    uint32_t mode_info[16];                      // bits 0..3 source (0 boot, 1 EDID detailed timing, 2 CTA video code, 3 fixed table), 4..7 proven plan row, 8 model agrees with the row, 16..23 video code
};
#endif
