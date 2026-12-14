# SMCNavi48GPU

SMCNavi48GPU 1.2.0 reads `Navi48Accelerator` → `PerformanceStatistics` once a second and publishes six `sp78`
temperature keys for SMC readers such as iStat Menus. RX 9060 XT uses the temperatures from Navi48Bringup 0.1.172.
The plugin reads an atomic snapshot for each SMC request. Missing readings clear at the next refresh and cached
readings expire if the timer stops for four seconds.

| SMC key | Value | Source |
|---|---|---|
| `TG0d`, `TG0D` | hot spot | `Hot Spot Temperature(C)`, falling back to `Temperature(C)` |
| `TG0p`, `TG0P` | edge | `Edge Temperature(C)` |
| `TG0M` | memory | `Memory Temperature(C)` |
| `TG1d` | memory on RX 9060 XT | `Memory Temperature(C)` |

iStat Menus on MacPro7,1 uses `TG0d` and `TG1d` for the two GPU temperature slots. Both show readings for the same
RX 9060 XT. Older RX 9070 XT installations use the `local.n48smu` service for the edge and memory readings and
retain the original edge alias on `TG1d`.

- `src/` contains the kext. Set `MKSDK` to MacKernelSDK and `SMC_DEPS` to the directory containing the `Lilu`
  and `VirtualSMC` source trees (default `tools/smcnavi48gpu/deps`). Run `sh tools/smcnavi48gpu/src/build.sh`.
  The RX 9060 XT package uses Lilu 1.7.2 and VirtualSMC 1.3.7 headers. `need-symbols.txt` lists the plugin imports.
  The OpenCore boot argument `n48smcgpu=0` disables the plugin.
- `svc/` — `n48smu` (LaunchDaemon `local.n48smu`, root): the driver's full reading about once a second, handed to the kext
  with `IORegistryEntrySetCFProperties` (`N48EdgeC`, `N48MemC`; the kext accepts it from an administrator task only). A
  value older than 12 s reads as 0 in the kext; the service keeps a value for at most 3 s across refusals.

For an RX 9060 XT sensor package, supply both `--swap EFI-Kexts/SMCNavi48GPU.kext=tools/smcnavi48gpu/build/SMCNavi48GPU.kext`
and `--installer-file n48-install-root.sh=installer/n48-install-root.sh` to `installer/build-release.sh` with a base
containing the sensor-enabled Navi48Bringup driver. The installer places the plugin after an enabled VirtualSMC
entry in OpenCore and records the plugin in the uninstall receipt. See [Settings](../../docs/SETTINGS.md#rx-9060-xt-sensors).
