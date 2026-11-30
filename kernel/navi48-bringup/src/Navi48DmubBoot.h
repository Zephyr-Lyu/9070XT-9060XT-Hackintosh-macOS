#pragma once
// roadmap-4k160 D3 (kext 0.0.779), selector 32: start the DAL DMCUB firmware that D2 (selector 31) gave the PSP.
//   op 2 (plan, read-only): parse the embedded firmware, compute the Linux window layout, read and validate the
//        pre-OS VBIOS window (CW3) through MM_INDEX. No register or VRAM write.
//   op 1 + magic (once per boot, only after a successful D2 in this boot): allocate the 4 KiB-aligned FB region
//        (kept for the boot), copy the validated VBIOS image, run dcn41_dmub_boot_run (Linux dm_dmub_hw_init order:
//        reset, windows, mailboxes, boot options, reset_release, wait dal_fw + mailbox_rdy), then ONE
//        DMUB_CMD__QUERY_FEATURE_CAPS round trip on the new inbox1. No DCN display register, SMU/DAL or scanout write.
//   op 0: cached report.
#include <stdint.h>
#include "Navi48DmubPsp.h"
#define NAVI48_DMUB_BOOT_MAGIC 0x4e3438444d424254ull   /* "N48DMBBT" */
struct Navi48DmubBootReport {
 uint32_t version, size, op, rc;   // rc 0 ok, 1 args, 2 no context, 3 D2 not done, 4 fw/layout, 5 VBIOS invalid,
                                   //    6 cached/busy, 7 VRAM alloc, 8 boot failed, 9 caps failed
 uint32_t stage, parseErr, layoutErr, bootErr;
 uint32_t bootStep, bootWrites, bootReads, autoloadPolls;
 uint32_t stopPolls0, stopPolls1, wasRunning0, wasRunning1;
 uint32_t scratch0Final, fbSize, vbiosSize, vbiosImageLen;
 uint32_t vbiosSig, vbiosAtomOff, vbiosAtomSig, vbiosSum;
 uint64_t vbiosSrcMc, fbMc, readNs, bootNs;
 uint32_t win[9][2];               // window base/top byte offsets inside the FB region
 uint32_t capsRptr, capsHeaderBack, capsPolls, reserved0;
 uint8_t  capsData[16];
 Navi48DmubSnap before, after;
};
static_assert(sizeof(Navi48DmubBootReport) == 96 + 32 + 72 + 16 + 16 + 128, "dmub boot report ABI");
bool navi48_dmub_boot(uint32_t op, uint64_t magic, Navi48DmubBootReport *out);
