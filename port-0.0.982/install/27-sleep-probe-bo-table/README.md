# 27: sleep (dark state, S3 probe, card state) and the BO table - install records of the reference machine

Scripts as they were run on the reference machine (RX 9070 XT, WD EFI), 25 - 26 Nov 2026. Paths are that machine's. Each
install script checks what is installed, keeps a backup and has its rollback next to it.

| Step | Folder | What |
|---|---|---|
| 1 | `fb36/` | RDNA4FB 0.0.36: a kernel power assertion against idle sleep (the driver's sleep veto alone let macOS start an idle sleep that left the main display dark). 0.0.35 (`kIOPMPreventIdleSleep` in the power states) did nothing: xnu ignores it from a third-party driver. |
| 2 | `k110-dark-state/` | Kernel 0.1.10: Apple menu > Sleep under the veto ends in the dark state (capabilities f -> 9 -> f); the capability notice no longer invalidates the boot DPM tables when the CPU capability is on both sides (`amd/smu_boot_dpm.h`, `tests/capnotice_test.cpp`). Both monitors come back at 160 Hz with hardware decode. |
| 3 | `step0-k111-fb37/` | Kernel 0.1.11 + RDNA4FB 0.0.37: NVRAM `navi48-s3probe=1` = ONE identify-only boot (the kernel driver does not attach and publishes `Navi48,S3Probe`; RDNA4FB then holds no veto and no assertion), to measure the platform's own S3. |
| 4 | `k113/` | Kernel 0.1.13: the one-boot switch is disarmed when the write is taken and reads back 0 (the forced NVRAM sync answers false that early; 0.1.11 therefore refused the probe boot). |
| 5 | `k114/` | Kernel 0.1.14: `navi48-s3probe=2` adds the S3 witness (`src/s3_witness.inc`, `amd/n48_s3ev_pure.h`, `tests/s3ev_test.cpp`): every sleep / wake message of a priority client and every setPowerState of a node under the root domain, with two clocks. `evidence-run-114*.sh` records it; `--restart-after` restarts by itself. |
| 6 | `k115-card-state/` | Kernel 0.1.15: the witness also reads 13 registers through BAR5 (read only) and tests one VRAM page around the sleep (`Navi48,S3Card`, `Navi48,S3VramTest`). `evidence-run-115.sh --sleep-in 30 --wake-in 75 --restart-after 90` needs no button (scheduled wake). `regcheck.c` checks the register addresses against the running driver. |
| 7 | `k116-metal228/` | Kernel 0.1.16 + Metal 228: BO table and VA map table 4096 -> 16384 entries per session (`../../radv-bo-table/`). |

Results: `docs/SLEEP_S3.md`.
