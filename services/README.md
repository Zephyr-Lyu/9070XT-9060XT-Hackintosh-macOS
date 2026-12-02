# Generic services for the release (18 Nov 2026)

Copied from the reference machine's /usr/local/navi48 and made machine-independent. The installed copies there are untouched.

| Service | Release | What changed |
|---|---|---|
| nbguard (`nb/nbguard.sh`, sh) | yes | none (already generic); its `always-*` flags come from `installer/defaults/<card>.always` |
| gpubundle-links (`nb/gpubundle-links.sh`, sh, run by nbguard at every start) | yes | new 2 Dec 2026: makes / takes back the `/Library/GPUBundles/Navi48Metal.bundle` and `Navi48VADriver.bundle` links to the system copies of the installer's optional system-video step (see `installer/INSTALLER_DESIGN.md`) |
| desktop-startup (`desktop/startup.py`) | yes | driver versions + UUIDs, the aux kext path + hash and the macOS build come from `manifest.json`, which the installer writes from the files IT installed (`gen_desktop_manifest`, Mach-O UUIDs read in shell); release = native boot only (the old user-space activation for one machine's monitors never runs: no receipt, so the guard re-arms nothing) |
| desktop-watch (`desktop/watcher.py`) | yes | none (checks the manifest by hash) |
| gva (`gva/`) | yes | none |
| apps (`apps/apps2.py`) | yes | generic `plan.json` (no EFI identity, no config pair; PLAN_SHA updated); never writes config.plist (the installer owns it); a bad boot disables the allow-list service only; `--apply/--rollback` refused; allow list seeded with macOS's own apps, empty exclude list, the reference machine's games volume removed from the discovery roots; the installer writes `apps-state/installed.json` |
| translate (`pc-translate.*`, `n48-translate-one`, `libn48xlate.dylib`, `spirv-val`) | yes | none (`N48_PYTHON` selects the interpreter) |
| dp160, hdmi165 workers | no | the kernel does 160 Hz and live HDMI itself (their logs on the reference machine: idle / no_hdmi); they pin one machine's monitors |
| blackbox, smu-timeseries, userq2 / userq3 guards | no | diagnostics / not loaded |
| desktop `native_counter_reader.py` | yes | the native verification reads the display counters with it (pinned in the manifest) |
| desktop `fan_*` | no | diagnostics, only with a marker file |

Tested (fake root, nothing installed): the installer writes a valid manifest (drivers read from the real kexts: Navi48Bringup 0.0.972
1D608622..., RDNA4FB 0.0.24, Navi48Accel 0.0.13 8D7A3413... = the loaded one, aux hash = the reference machine's pin), the guard flags,
the apps state; the generic startup.py reads its identities from the manifest (and refuses with none); apps2.py loads the release plan.
NOT done: the Python interpreter (every service but nbguard needs python3; a clean macOS has only Apple's stub) - owner's decision.
Licences to check before publishing: libn48xlate.dylib (translator), spirv-val (Khronos SPIRV-Tools, Apache-2.0).
