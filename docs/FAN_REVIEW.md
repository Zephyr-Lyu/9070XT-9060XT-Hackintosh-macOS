# Fan / thermal code review (18 Nov 2026, tree faz1-uni = 0.0.969 + card table)

Asked by the owner: review the fan settings in detail, several passes, look for bugs, so users have no problems.

## What the driver does with fans today

| Piece | File | What it does |
|---|---|---|
| Zero RPM probe | `amd/smu_zero_rpm_probe.h`, `kernel_smu_zero_rpm_probe.inc` | at boot, READS table 1 (combo PPTable) once and table 8 (OverDrive) twice, 200 ms apart |
| Zero RPM off | `amd/smu_zero_rpm_apply.h`, `kernel_smu_zero_rpm_apply.inc` | ONE upload of table 8 with only `FeatureCtrlMask = bit 11 (ZERO_FAN)` and `FanZeroRpmEnable = 0`, then two readbacks |
| Switches | boot-arg `navi48-zero-rpm-off=1` (owner: set) / NVRAM `navi48-zero-rpm=1` keeps the firmware's Zero RPM | |
| Reading | `amd/n48_thermal_monitor_pure.h` | temperatures, fan RPM / PWM, power: at most once a second, 3 messages, never feeds a decision |
| DP 160 Hz admission | `amd/smu_dp_thermal.h` | refuses a display clock operation when the card is warm (edge >= 70, hotspot / memory >= 85 C), over 120 W, throttling, or a fan that should turn but does not |

Everything else stays with the card's firmware: the automatic fan curve, the thermal limits (this board: 110 / 110 / 108 C),
throttling. No message in the tree sets a fan speed, a fan mode, a power limit or a temperature limit
(checked: the only `TransferTableDram2Smu` users are this upload and the display watermarks; the generic
`smu_transfer_table_dram_to_smu()` has no caller).

## Pass 1: the code path, line by line

- Probe gate (`capture`): firmware `0x685000`, interface `0x33`, SCPM `0x40000000`, the firmware's own fan control
  (feature bit 29 = `FEATURE_FAN_CONTROL_BIT`) running. Anything else: `Unavailable`, **no message sent**.
- Every step re-checks owner, time budget (1 s total, 100 ms per message) and the traffic serial (no foreign message
  in between); the VRAM window is poisoned before each read, so a stale or short table is detected.
- Upload gate (`apply`): the capture must be complete and recent (< 100 ms), the combo table must equal the known board's
  byte for byte, both OverDrive reads must agree, the HDP flush remap must be the one Linux sets (`0x7f000`).
- The payload is the board's own fresh readback with two changes: mask = bit 11, byte 60 = 0. Nothing else moves
  (fan curve points, target temperature, PPT, clocks, voltages: identical).
- After the upload, two readbacks must show byte 60 = 0 and every other byte unchanged, else `Fault`.
- A fault quarantines the private SMU path for that boot (fail-closed): the boot continues, the 160 Hz trial is then refused.

## Pass 2: against Linux (smu14_driver_if_v14_0.h, v6.16)

`OverDriveTable_t` offsets recomputed from the Linux header: 0 `FeatureCtrlMask`, 58 `FanTargetTemperature`,
**60 `FanZeroRpmEnable`**, 61 `FanZeroRpmStopTemp`, 63 `MaxOpTemp`, 72 `GfxclkFullCtrlMode`, 84 `GfxclkFmaxVmax`,
86 `GfxclkFmaxVmaxTemperature`, total **156 bytes** = `OdBytes`. `PP_OD_FEATURE_ZERO_FAN_BIT = 11` = `ZeroMask`.
`TABLE_OVERDRIVE = 8`. The pinned board table decodes to sane values (fan target 85 C, minimum PWM 30, Zero RPM stop
50 C, MaxOpTemp 110 C). This matches how Linux switches Zero RPM off.

## Pass 3: failure paths, races, other cards

New host test `faz1-uni/work/navi48-bringup/tests/uni/fan_test.cpp` (mock firmware, ASan + UBSan): **43 checks, 0 failed**:
the known board (exactly one upload, only the two fields change, traffic order), other firmware (Navi 44 `0x664700`,
a newer Navi 48 one, none) = no traffic, interface 0x2e, firmware fan control off, another board with the same firmware
(reads only, no upload), fan already turning, `UnknownCmd`, a truncated table, no answer, owner lost, foreign traffic,
HDP remap missing, upload rejected, upload acknowledged but not applied (caught by the readback), a stale capture, a
used capture re-applied, the dynamic-field bounds.

## Findings

No correctness bug found in the fan code. One wrong expectation in my own test was corrected (a re-apply is refused by
the time check before the serial check; both refuse).

Limits that matter for other users (not bugs, by design "exact board only"):

1. **Zero RPM off works only on the owner's exact board** (subsystem 148c:2435, firmware 0x685000 / IF 0x33, combo and
   OverDrive tables byte-identical to the captured ones). Every other card, other RX 9070 XT brands, a newer VBIOS, the
   RX 9060 XT, gets the firmware default: fans stand still while cool and start by temperature (safe, AMD's default).
   The boot-arg then does nothing; the registry says `Navi48,FanPolicy = unknown`.
2. The DP thermal rule "a standing fan is fine under 60 C hotspot / 80 C memory" uses this board's start temperatures
   (constants). It is behind the same exact-board gate, so it cannot misjudge another card today; for other cards it
   must read `FanZeroRpmStopTemp` and the start temperatures from the card's own tables.
3. There is no runtime fan control (curve, manual speed) and no fan readout for an unknown board layout.
4. A fault in the optional fan reads makes that boot's private SMU setup "not ready" (fail-closed). Correct for safety;
   the README should say what the user sees then (60 Hz-class display path instead of the 160 Hz trial).

## Proposal for other cards (RX 9070 / 9070 XT of any brand, RX 9060 XT) - N2

1. Replace the byte-identical board check by a **structural** check: Linux layout, per-firmware table (known
   PMFW versions per card), value ranges (target 40..100 C, minimum PWM 0..100 %, stop temp < start temp, MaxOpTemp
   <= the board's own thermal limit). Keep the read-modify-write of only the field being changed.
2. **Fan readout** for every card: RPM, PWM %, edge / hotspot / memory temperature, policy (Zero RPM on / off).
3. **Zero RPM on / off** for every qualified card (same upload, same readbacks).
4. **Fan curve** (`PP_OD_FEATURE_FAN_CURVE_BIT = 4`, 6 points): only monotonic curves, never below the board's minimum
   PWM, never a temperature point above `MaxOpTemp`; one switch back to the automatic curve; a curve that fails the
   readback is not kept.
5. Never: a fixed fan speed without temperature, a change to thermal limits, power limits or throttling.
6. Test on the owner's 9070 XT first (behaviour must equal 0.0.969), then the tester's 9060 XT after N2's engine step.

## Generic fan settings: IMPLEMENTED in faz1-uni (18 Nov 03:2x), not installed

Files: `src/amd/n48_fan_pure.h` (limits located by structure, curve text, validation, payload), `src/amd/n48_fan_apply.h`
(the protocol, same guards as the exact-board switch), `src/amd/kernel_smu_fan_generic.inc` (kernel IO + NVRAM request),
wiring in `kernel_smu_zero_rpm_probe.inc`, registry `Navi48,FanSettings` / `Navi48,FanSettingsRecord`.

Finding on the way: the IF 0x33 firmware this driver loads on every Navi 48 card puts the board's OverDrive limits at combo bytes
4092 / 4188 (Linux v6.16's IF 0x2e layout says 2748 / 2844: wrong for this firmware). The owner's board allows: curve 25..100 C,
fan 30..100 %, target 25..105 C, Zero RPM 0..1, MaxOpTemp 50..110 C; feature mask 0x1b39 (fan curve + zero RPM supported).
Because the driver loads that firmware itself, EVERY RX 9070 / 9070 XT running it has the same firmware: other brands only differ
in their board tables, which the generic path reads instead of comparing byte for byte.

How a user sets it (then restart; the settings persist until removed):

```
sudo nvram navi48-fan-zero=0                                  # fans always turn
sudo nvram navi48-fan-zero=1                                  # Zero RPM (fans stop while cool): the firmware default
sudo nvram navi48-fan-curve=40:30,55:40,65:55,75:75,85:100    # 5 points, hotspot C : fan %
sudo nvram -d navi48-fan-curve                                # back to the automatic curve
ioreg -r -c Navi48Bringup -l | grep FanSettings              # what is in force, and the board's limits
```

Rules: points inside the board's own limits, temperatures strictly rising, speeds never falling, last point >= 50 % and <= 95 C
and below the board's MaxOpTemp. Anything else: nothing is uploaded, the reason is in `Navi48,FanSettings`.

Behaviour kept: with only `navi48-zero-rpm-off=1` on the owner's board the 0.0.969 exact-board path runs and the generic code
is never entered. On another board the same switch now takes the generic path (before: nothing happened).
Not yet on Navi 44: its SMU setup (smu_704_setup is pinned to PMFW 0x685000 / IF 0x33 / GC 12.0.1) comes with N2.

Checks: host tests `tests/uni/fan_test.cpp` 43 / 0 and `tests/uni/fan_generic_test.cpp` 52 / 0 (limits at 4092 on the real
table and at 2748 in an IF 0x2e layout, ambiguous / missing / broken limits refused, 9 malformed curve texts refused, range /
order / safety rules, payload changes only the requested fields, generic Zero RPM payload == 0.0.969's byte for byte, other
brand applied with its own fan target kept, curve applied and read back, ignored curve caught, no upload when already as
requested, broken capture skipped, owner lost / foreign traffic refused); kext builds, `nm -u` identical to 969 (445),
`__mod_init_func` 0x40; card table 35 / 0, hp1 1091 / 0, hp2 422 / 0.
Card test still to do (owner's 9070 XT): boot 1 without the new switches (FanPolicy and the 160 Hz trial as on 969), boot 2 with
`navi48-fan-curve` (FanSettings IN FORCE, fan speed follows the curve in the reading).
