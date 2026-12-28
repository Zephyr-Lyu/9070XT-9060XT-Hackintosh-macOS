# Sleep: what works, and what was measured for a real S3 (25 - 26 Nov 2026)

Reference machine: RX 9070 XT (Navi 48), AM5 board, macOS 26, `hibernatemode 0`.

## What works today (kernel 0.1.10+, RDNA4FB 0.0.36+)

- RDNA4FB and Navi48Accel still veto system sleep: the machine never enters S3 in normal use.
- **Idle sleep** no longer leaves the main display dark: RDNA4FB holds a kernel assertion
  (`kIOPMDriverAssertionPreventSystemIdleSleepBit`). `kIOPMPreventIdleSleep` in a third-party driver's power states is ignored
  by xnu (`IOPMrootDomain::updatePreventIdleSleepListInternal`).
- **Apple menu > Sleep** ends in the dark state (capabilities 0xf -> 0x9 -> 0xf) and both monitors come back with 160 Hz and
  hardware decode: the capability notice is ignored for the boot DPM tables when the CPU capability is on both sides.

## The S3 probe (no GPU driver attached)

NVRAM `navi48-s3probe` selects ONE boot in which Navi48Bringup does not attach to the card and RDNA4FB holds no veto
(1 = identify only, 2 = + the witness). The switch is written back to 0 at the start of that boot.

### The platform (step 0)

The machine enters S3 and wakes (power button, or a scheduled wake: `pmset relative wake N`, wake reason RTC0). User space runs
on after the wake (97 s until the script's own restart), every USB device re-enumerates, the network interface is back.

### The messages (step 1; three runs, identical order)

What a priority sleep / wake client and a power node under the root domain see for `pmset sleepnow`:

| # | Since the request | Event |
|---|---|---|
| 4 | 0 s | CapabilityChange will 0xf -> 0x9 (full -> dark: graphics and audio go, CPU and network stay) |
| 5 | +1.0 s | CapabilityChange did 0xf -> 0x9 |
| 6 | +14.3 s | SystemWillSleep |
| 7 | +1 ms | CapabilityChange will 0x9 -> 0 |
| 8 | +10..20 ms | setPowerState(0) |
| 9 | +70 ms | CapabilityChange did 0x9 -> 0 = `kern.sleeptime` |
| 10 | 74 us after `kern.waketime` | SystemWillPowerOn |
| 11 | +1 ms | CapabilityChange will 0 -> 0xf |
| 12 | +1 ms | setPowerState(1) |
| 13 | +2.1 s | CapabilityChange did 0 -> 0xf |
| 14 | +2.1 s | SystemHasPoweredOn |

- No CanSystemSleep (a demand sleep does not ask kernel clients; priority clients are never asked).
- Without asking for time there are 14 s between the dark transition and the sleep, but only ~77 ms after SystemWillSleep:
  suspend work belongs at event 4.
- A forced NVRAM sync (`IONVRAM-FORCESYNCNOW-PROPERTY`) is refused on this machine at every one of these moments; the
  writes themselves are taken and reach the flash later.

### The card (kernel 0.1.15: registers through BAR5, read only, and one VRAM test page)

| When | PCI command / BAR5 | memsize | psp35 | psp81 | VRAM test page |
|---|---|---|---|---|---|
| boot (firmware's display driver has run) | 0x6 / 0xdfa00000 | 0x3fb0 | 0x80000000 | 0 | console pixels |
| dark transition .. sleep | same | same | same | same | pattern written at event 4: 16 / 16 |
| events 10, 11 (< 2 ms after wake) | **0 / 0** | not read | | | |
| event 13 and later | 0x6 / 0xdfa00000 (restored by macOS) | 0x3fb0 | 0x80000000 | 0 | other data: 0 / 16 |
| wake + 6 s, fresh pattern | | | | | **16 / 16** |

- **Power is cut in S3**: the card's PCI configuration is at its reset values at the first wake message.
- **The card comes back exactly as at a cold boot, with no firmware help**: memory size valid, PSP bootloader ready, secure OS
  not loaded, thermal sensor alive; SMU / GRBM / CP / RLC registers as at boot. By Linux's own test
  (`amdgpu_device_need_post`: CONFIG_MEMSIZE) no POST is needed.
- **Video memory works at once** after the wake; its old content is lost. No memory training is needed from the driver.

So a resume is the boot ladder a second time, on a card in the state the ladder already knows; no ATOM interpreter. What is
left is driver work: the ladder's "once per boot" assumptions (the `ProvisionedThisBoot` mark, the `inited` flags, the
single-use teardown, the gates the sleep notice cancels, the SMU boot scope), the suspend order at the dark transition
(displays, user queues, VCN, SDMA, kernel queues, MES, CP, GART, PSP ring, IH; Linux sends no feature-disable to the SMU for
MP1 14.0.2 / 14.0.3), then displays, VRAM content and queues on the way back.

**Not measured yet:** the display side. At a cold boot the firmware has lit the panels before the driver; after S3 nothing has.

Scripts: `archive/port-0.0.982/install/27-sleep-probe-bo-table/`.

## Real S3 resume in the driver (kernel 0.1.17 - 0.1.68, RX 9070 XT, proven 28 Nov 2026)

Apple menu -> Sleep, wake with the power button: both displays come back, the main display returns to 160 Hz, also when a video
plays during the sleep. Still behind the one-boot NVRAM switch `navi48-s3=1` (off in the installer); USB wake, repeated sleeps in one
boot and the RX 9060 XT are open.

Save (`src/s3_resume.inc`): video engine yields the display (`vcnDisplayYield`, waits until VCN is powered down, 0.1.68), the main
display returns to 60 Hz (op 7), VRAM that must survive is saved. Resume: PSP chain, SMU ladder, SDMA restore, DAL firmware, cold
light of the displays (`dcn/navi48_coldlight.inc`), second display, then `s3RoundPrep` / `s3PolicyReacquire` and the 160 Hz round.

What made the 160 Hz round work after S3:
- PMFW starts cold with no DPPCLK request; the first DISP floor dropped DPPCLK to 125 MHz (blue screen). The resume now sends rest
  floors DISP 600 / DPP 600 first (`dal_dp_s3_rest_floors`, 0.1.64); DENTIST keeps its reset dividers, PMFW writes only the changed
  domain.
- 0.1.218: these floors are sent before the cold light (`s3RestFloorsFirst`), as Linux raises the clocks before it enables a stream.
  Until 0.1.217 they came after both displays were lit and the applications were let in. On 28 Dec 2026 PMFW did not answer the DPP
  floor (2 s): DPPCLK stayed at 125 MHz, the policy was not held, the 4K blinked 30 times and stayed black. Seen once; why PMFW
  stopped is not known. The floors now wait 10 s for an answer (never sent again), and a wake without the policy starts no round.
- The shared clock controller is rebased on the measured rest clocks after the floors and again after the DCF policy (0.1.67);
  the VCN DCF record follows the pinned DCF.
- A clock pre-check runs before the round's mark (0.1.61): a failure after the mark froze the desktop, a refusal before it changes
  nothing.
- The legacy cursor registers (seg2 0x679-0x682, CNVC 0xcf0-0xcff) are restored from the boot snapshot before the framebuffer
  re-Begin; the return transport flag is given back after the takeover.
- Thermal policy reacquire retries up to 8 times, 1 s apart (fresh baseline after the wake).

Measured on the last run (0.1.68, video playing): video engine down after 230 ms, return to 60 Hz rc 0 in 4.5 s, resumed in 11 s,
160 Hz round rc 0, 160 / 165 frames in 1 s.

Scripts: `archive/port-0.0.982/install/28-s3-resume-ports/` (`evidence-s3r.sh --sleep-in 99999` = manual sleep from the Apple menu).

## Kernel 0.1.119 (4 Dec 2026): no resume on a foreign main display
A user's report (XFX RX 9070 XT, 2560 x 1440 144 Hz monitor on DisplayPort, rc6v): black screen after the wake, forced power-off;
the next boot kept the sleep veto (`navi48-s3=3 -> 2`), as designed.
- Cause, read in the source (the resume's own log was lost with the power-off): `navi48-s3=2`, the installer's default on the
  RX 9070 / 9070 XT, armed the resume on every main display, but the resume re-creates one layout only. `coldLightRun` lights pipe 0
  with the typed plan 3840x2160 at 533.25 MHz (`dcn/navi48_coldlight.inc`, `kPlanPixKhz`), `dpS3Return60` and the rate reconciler
  know only the reference monitor's rate pair, and the foreign display's rate engine (`dcn/navi48_main_rate.inc`) has no sleep code.
  A 1440p monitor was given a 4K raster.
- 0.1.119: `s3ResumeArm` asks `n48s3arm::decide(dpMainForeign, NVRAM navi48-s3foreign)` (`amd/n48_s3_arm_pure.h`, host test
  `tests/s3arm_test.cpp`). With a foreign main display (any other monitor, an HDMI main display, every RX 9060 XT) the resume is not
  armed and the driver vetoes the system sleep itself (`s3VetoSleep`, the path of `navi48-s3one`): the displays turn off, the system
  stays awake. `navi48-s3foreign=1` arms it all the same, for the work below.
- Not run on a foreign monitor yet. On the reference layout (4K 160 Hz + 1080p 165 Hz) the state stays "armed", as before.
- Not written: the resume of a foreign display. Plan: cold light from this boot's captured firmware mode (`n48bootcap`) instead of
  the typed plan, then the main-rate engine back to the mode macOS holds (with its 8-bpc step). The same work gives the RX 9060 XT
  its sleep.
