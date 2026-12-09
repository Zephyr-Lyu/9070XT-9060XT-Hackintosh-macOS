# SMCNavi48GPU

A VirtualSMC plugin that publishes the RX 9070 XT's temperatures as SMC keys, so that SMC readers such as iStat Menus show
them, plus the root service that feeds it.

| SMC key | Value | Source |
|---|---|---|
| `TG0d`, `TG0D` | hot spot | `Temperature(C)` in the Navi48 accelerator's `PerformanceStatistics` (Navi48Accel 0.0.16, thermal controller register; always available) |
| `TG0p`, `TG0P`, `TG1d` | edge | the service below |
| `TG0M` | memory | the service below |

iStat Menus with the MacPro7,1 SMBIOS offers only `TC0P`, `TG0d` ("GPU 1 - Die") and `TG1d` ("GPU 2 - Die"); that is why the
edge is also published as `TG1d`. VirtualSMC looks a plugin's keys up by binary search: they are added in ascending order.

- `src/` — the kext (`build.sh` expects the Lilu and VirtualSMC sources in `../deps/Lilu` and `../deps/VirtualSMC`;
  acidanthera, built against Lilu 1.7.3 / VirtualSMC 1.3.9). Loaded by OpenCore after VirtualSMC; boot-arg `n48smcgpu=0`
  keeps it from starting. `need-symbols.txt` lists what it imports from Lilu / VirtualSMC.
- `svc/` — `n48smu` (LaunchDaemon `local.n48smu`, root): the driver's full reading about once a second, handed to the kext
  with `IORegistryEntrySetCFProperties` (`N48EdgeC`, `N48MemC`; the kext accepts it from an administrator task only). A
  value older than 12 s reads as 0 in the kext; the service keeps a value for at most 3 s across refusals.

Install scripts for one machine: `archive/port-0.0.982/install/10-smcgpu`.
