/* roadmap-4k160 852 (H2, "160 Hz with ONE display"): the DisplayPort mode-switch profiles (160 / 120 / 144 Hz and their 60 Hz
 * restore) were captured with a second display running on pipe 2 (HDMI). A few of their rows belong to THAT pipe:
 *   pre-check   MPCC2_MPCC_OPP_ID (pipe 2 routed to OPP 2), DCHUBBUB_DET2_CTRL (its buffer size), OTG2's update lock initially free
 *   DET stage   DCHUBBUB_DET2_CTRL (the new size request for pipe 2)
 *   SECONDARY_SYNC stage: every row (OTG2 VSTARTUP / VUPDATE / VREADY, HUBP2 / HUBPREQ2 / HUBPRET2 / CURSOR0_2) under OTG2's
 *                 MASTER_UPDATE_LOCK, whose status never rises on an OTG that is not running
 *   UNBLANK     the poll of DET2's current size
 * Measured 11 Nov 2026 against a register capture of the one-display boot (c0/obs/H1-171358): of the 104 pre-check rows exactly the
 * pipe-2 rows differ, every other row holds. With no second display these rows are neither read, written nor waited for; nothing
 * else changes. With a second display (the default, dcn41_dp_no_secondary == 0) every executor is byte for byte what it was.
 * The flag is one plain C variable (defined once in dcn41_dp_secondary.c); the owner sets it before a transaction starts. */
#ifndef DCN41_DP_SECONDARY_H
#define DCN41_DP_SECONDARY_H
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
extern uint32_t dcn41_dp_no_secondary;
void dcn41_dp_set_no_secondary(bool none);
/* A profile row of the secondary pipe: segment 3 MPCC2_MPCC_OPP_ID; segment 2 DCHUBBUB_DET2_CTRL, the HUBP2 / HUBPREQ2 / HUBPRET2 /
 * CURSOR0_2 block rows the profiles use (0x7aa .. 0x845) and OTG2's sync / lock words (0x1c85 .. 0x1c90). */
static inline bool dcn41_dp_secondary_row(uint32_t segment, uint32_t offset) {
    if (segment == 3u) return offset == 0x2cu;
    if (segment != 2u) return false;
    return offset == 0x4bdu || (offset >= 0x7aau && offset <= 0x845u) || (offset >= 0x1c85u && offset <= 0x1c90u);
}
/* roadmap-4k160 859 (C3 M-D, "the 4K at a high rate WITH a second display on DisplayPort"): the second display may run on PIPE 1 (the second
 * DisplayPort link, navi48_dp2.inc) instead of pipe 2. The profiles treat pipe 1 as UNUSED in exactly these rows:
 *   pre-check   MPCC1_MPCC_OPP_ID (segment 3 + 0x17: expected 0xf = no OPP), DCHUBBUB_DET1_CTRL current size (expected 0),
 *               HUBP1_HUBP_CLK_CNTL (segment 2 + 0x6d1: clock expected off)
 *   DET stage   DCHUBBUB_DET1_CTRL request -> 0 ("Linux zeroes unused pipes"); the restore's snapshot row of the same register
 * Measured 12 Nov 2026 on the live two-DisplayPort layout (c3/md/cap-064338): of the 104 pre-check rows exactly these three and the
 * two pipe-2 rows differ. Budget: DET0 7 + DET3 7 + DET1 3 = 17 units, below the 19 the HDMI pair uses. The model (c3/md/model:
 * {4K160, 1080p60 on a second DisplayPort stream}) changes nothing else of that pipe but three small margins.
 * With the flag set these rows are neither read, written nor waited for: pipe 1 keeps its detile buffer and its plane through
 * every transition. Default 0: every executor is byte for byte what it was. */
extern uint32_t dcn41_dp_pipe1_secondary;
void dcn41_dp_set_pipe1_secondary(bool on);
static inline bool dcn41_dp_pipe1_row(uint32_t segment, uint32_t offset) {
    if (segment == 3u) return offset == 0x17u;
    return segment == 2u && (offset == 0x4bcu || offset == 0x6d1u);
}
static inline bool dcn41_dp_skip_row(uint32_t segment, uint32_t offset) {
    return (dcn41_dp_no_secondary != 0u && dcn41_dp_secondary_row(segment, offset)) || (dcn41_dp_pipe1_secondary != 0u && dcn41_dp_pipe1_row(segment, offset));
}
/* Non-reference 4K60 boot raster totals (htotal - 1, vtotal - 1) for OTG0 precheck/preflight.
 * Zero preserves the legacy 4000 x 2222 (0x0f9f / 0x08ad) defaults verbatim. */
extern uint32_t dcn41_dp_boot_htotal_m1;
extern uint32_t dcn41_dp_boot_vtotal_m1;
void dcn41_dp_set_boot_timing(uint32_t htotal_m1, uint32_t vtotal_m1);
#ifdef __cplusplus
}
#endif
#endif
