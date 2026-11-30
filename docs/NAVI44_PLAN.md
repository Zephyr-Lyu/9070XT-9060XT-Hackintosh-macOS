# RX 9060 XT (Navi 44) port plan: desktop (WindowServer) on the card, then hardware video

18 Nov 2026. Goal from the user: on the RX 9060 XT, WindowServer runs on the card, then hardware video (decode + encode),
as on the RX 9070 XT. Nothing here runs on the RX 9070 XT machine. Every card step is one boot on the **tester's** machine,
with a report sent back.

## What carries over from Navi 48, and what does not

| Part | Navi 48 (RX 9070 XT) | Navi 44 (RX 9060 XT) | Work |
|---|---|---|---|
| PCI ID | 0x7550 / 0x7551 | 0x7590 | Bringup, RDNA4FB, probe: add the ID |
| Graphics (GC) | 12.0.1, gfx1201, 4 SE x 2 SA x 4 WGP = 64 CU | 12.0.0, gfx1200, about 32 CU (from the probe) | firmware, expected versions, geometry from discovery instead of constants |
| PSP / SMU | 14.0.3 | 14.0.2 (Linux names) | firmware; Linux uses one code file for both, so the code mostly carries over; the power tables and the board limits differ |
| SDMA | 7.0.1 | 7.0.0 | firmware |
| Display (DCN) | 4.0.1 (discovery reads 4.1.0) | the same family | the board's ports are different (connector, PHY and PLL map); the probe or the VBIOS gives them |
| Video (VCN) | 5.0.0 | 5.0.0 | the same firmware; probably the same code |
| Memory | 256-bit GDDR6, 16 GB | 128-bit GDDR6, 8 or 16 GB | VRAM plan already reads the size; ReBAR window to be checked |
| RADV (Vulkan) | canned gfx1201 / 7550 profile, GB_ADDR_CONFIG check | needs its own canned gfx1200 profile | Mesa Darwin patch |
| Metal bundle | gfx1201 limits | gfx1200 limits | small: limits come from RADV |
| Services / installers | pinned to this machine (EFI UUID, config hash, monitor manifests, signing CA) | must be generic | same work as the GitHub release |

Firmware for Navi 44, from linux-firmware (AMD licence, redistributable; NOT in the repository, fetched at build):
`gc_12_0_0_{imu,me,mec,pfp,rlc,uni_mes}.bin`, `psp_14_0_2_{sos,ta}.bin`, `smu_14_0_2.bin`, `sdma_7_0_0.bin`;
`dcn_4_0_1_dmcub.bin` and `vcn_5_0_0.bin` are shared with Navi 48. The probe report confirms the IP versions before any
of these is loaded.

## One kext for both cards (user's decision, 18 Nov: "tek kext ile", like NullMoth's single package)

Tree `faz1-uni` (= 0.0.969 + a card table, not installed anywhere):
- `src/amd/card_profile.{h,cpp}`: device ID -> profile (Navi 48: 0x7550 / 0x7551, proven; Navi 44: 0x7590, not proven),
  expected GC / PSP / SMU / SDMA versions, gfx target.
- `probe()` picks the profile (one card kind per boot); `start()` checks it against the card's discovery table
  (`Navi48,CardProfile`); a mismatch or an unproven card without `navi48-n44=<stage>` = read-only survey, nothing else.
- `fw_table.cpp` hands out the card's own firmware set; Navi 44 blobs are optional (empty = stops before the PSP).
- `navi48-stage` / `navi48-psp` are capped at the `navi48-n44` value on an unproven card.
- Only the `Navi48Bringup` personality gets 0x7590; the Apple-accelerator personalities stay Navi 48 only.
- Navi 44 firmware EMBEDDED (18 Nov 02:37, user approved the download): linux-firmware commit 7f7e8052 (the same pin as
  vcn_5_0_0.bin), 10 files, 2.3 MB, headers checked (size_bytes = file size, same header versions as the Navi 48 set),
  `firmware/MANIFEST-navi44.txt` + `LICENSE.amdgpu`. Kext 9.0 -> 11.4 MB.
- Graphics layout from the card's own discovery GC table (`card_parse_gc_info`, property `Navi48,GcLayout`): Navi 44 uses
  it (refused without a valid table), Navi 48 keeps the hard-coded 4 x 2 x 8 and only cross-checks.
- Checks: `nm -u` identical to 969 (445), `__mod_init_func` 0x40, host test `tests/uni/card_profile_test.cpp` 35 / 0
  (incl. the parser on a real 9070 XT discovery table = 4 SE x 2 SA x 8 CU/SA, 4 RB/SE), hp1 observe 1091 / 0, hp2 422 / 0.
- Gates that still say "Navi 48 only" and therefore switch a feature OFF on Navi 44 (safe, to port in N2 / N3): GFX clock
  gating (GC 12.0.1), fixed-memory boot, SMU observe / DP thermal (MP1 14.0.3), DAL table probes (PMFW 0x00685000; the Navi 44
  file is 0x00664700), zero-RPM fan switch (via the same DAL path).

## Steps (each = one tester boot unless said otherwise)

- **N0 identify** (READY: `n4xprobe/dist/Navi4xProbe-0.1.0.zip`): IP versions, CU layout, VRAM, PSP state.
- **N1 kernel variant, PSP only**: `make ASIC=navi44` builds `Navi48Bringup` with ID 0x7590, the Navi 44 firmware
  set, the versions from N0, and GC geometry read from discovery. Boot ladder stops at PSP (stage 5): the PSP security
  OS loads its firmware. Picture stays on the firmware console. Risk: low (worst case the boot stops; back with the USB EFI).
- **N2 engines**: SMU, GFX, SDMA, MES up to the stage-17 compute self-test. Starts with a clock cap and the
  thermal clamp; fans stay with the card's own firmware. Risk: medium (a hang needs a reset button).
- **Fan (user, 18 Nov: "fan ayarlarını da yap 9060'ın")**: in N2, once its SMU answers. Default = the card's own PMFW fan
  curve (safe, nothing to do). Then the same controls as on the 9070 XT: zero-RPM off / fan curve through the SMU overdrive
  table (Linux smu_v14_0_2 serves both cards), the board's fan limits read from its own power table, a fan speed readout.
- **N3 display**: native display on the tester's monitor (modes from its EDID), the RDNA4FB console for 0x7590.
  Needs the port map from N0 / the VBIOS.
- **N4 desktop**: Metal bundle + RADV gfx1200 profile, Navi48Accel, the desktop services in a GENERIC form
  (no EFI UUID, config hash or monitor pins) -> **WindowServer on the card**.
- **N5 video**: VCN 5.0.0 decode (H.264 / HEVC / VP9) then encode, as on Navi 48.

## What the tester needs to decide (only for N4)

Our Metal bundle is loaded into every app that uses Metal. With AMFI on, macOS accepts it only if it is signed by a
certificate the machine trusts. On the RX 9070 XT machine the owner signs it with their own CA, and
AMFIAnchor (a published Lilu plugin) makes macOS accept that CA. For a tester, the existing options are:
(a) the same setup with **their own** CA (we ship the signing script, never a key);
(b) the boot-arg `amfi=0x80` (simpler, but lowers system security).
It is their machine and their choice. We do not write AMFI bypass code.

## What we need from the tester at each step

The `n4x_collect.sh` archive (N0), later the kernel log lines `Navi48Bringup:` of that boot
(a collect script per step), a photo if the screen stays black.
