#pragma once
// roadmap-4k160 D2 (kext 0.0.778): ONE manual PSP LOAD_IP_FW of the DAL DMCUB firmware
// (embedded firmware/dcn_4_0_1_dmcub.bin, GFX_FW_TYPE_DMUB = 51), exactly the image Linux hands PSP
// (inst_const incl. PSP header/footer). The running pre-OS DMCUB is NOT reset, started or written:
// this module only reads DMCUB registers before/after. No DCN write, no SMU/DAL message, no scanout.
// op 0 returns the cached report; op 1 + magic runs once per boot. Root only (user client policy).
#include <stdint.h>
#define NAVI48_DMUB_PSP_LOAD_MAGIC 0x4e3438444d425053ull   /* "N48DMBPS" */
struct Navi48DmubSnap {
 uint32_t cntl, cntl2, secCntl, scratch0, scratch7, inbox1Rptr, inbox1Wptr, cw3Offset;
 uint32_t region4Offset, cw0Offset, cw0Top, instFetchFault, undefinedFault, dataWriteFault, timer, valid;
};
static_assert(sizeof(Navi48DmubSnap) == 64, "dmub snap ABI");
struct Navi48DmubPspReport {
 uint32_t version, size, op, rc;   // rc 0 PSP accepted, 1 refused (args), 2 no context, 3 fw parse, 4 stage, 5 PSP refused, 6 cached/busy
 uint32_t stage, parseErr, ucodeVersion, imageSize;
 int32_t  stageRet, pspRet; uint32_t metaFwVersion, reserved0;
 uint64_t stagedMc, tmrAddr, loadNs, reserved1;
 Navi48DmubSnap before, after, later;   // later = 100 ms after the load
};
static_assert(sizeof(Navi48DmubPspReport) == 80 + 192, "dmub psp report ABI");
bool navi48_dmub_psp_load(uint32_t op, uint64_t magic, Navi48DmubPspReport *out);
