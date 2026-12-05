# RX 9060 XT (Navi 44) support on the current drivers - working tree (24 Nov 2026)

NOT installed on this Mac, NOT pushed. Versions: kernel 0.1.4 (UUID 1F7D3B5A-E125-3F73-A20F-021FA81770BA), RDNA4FB 0.0.32 (UUID 0A41EFA8-F86B-3B00-97D8-46C2A25930FD);
the HDR session was told on 24 Nov that these two numbers are taken.

Base: kernel 0.1.3 (copy of hdr/k103/kernel), RDNA4FB 0.0.31 (copy of hdr/fb031/rdna4fb). Patches against those bases:
- kernel-0.1.3-to-navi44.patch   (12 source files)
- rdna4fb-0.0.31-to-navi44.patch (probe() accepts 0x7590 by name)

Build: cd kernel/navi48-bringup && make -j12 BUILD=build-n44 all ; cd fb/rdna4fb && make -j12 all (fb/source-tree -> hdr/fb031/source-tree)

What the kernel patch contains (all re-created from rc4k = 0.0.981's binary, vram/k981.asm, except the last item):
1. tester step 4 latch: cardConfirmed() sets amdgpu::gN48TesterDesktop when navi48-n44=17 and NVRAM navi48-nativeboot=1.
2. nine switch overrides while it is set: navi48-native, -metal, -metal-ws, -metal-disp, -m6, -m6flip, -multisession, -apps, DP producer.
3. deferred native boot: waits for RDNA4FB's matched notification (300 s timeout), boot-arg navi48-test-defer, "ladder" precondition,
   "no RDNA4FB with ..." diagnostic. Members added at the END of class Navi48Bringup (no existing offset moves).
4. SMU: prepareBootSmuCompatibility arms the private sequence on a tester step >= 9 without the boot-arg; smu_704_setup accepts the
   Navi 44 identity (PMFW 0x664700, driver-IF 0x33, GC 12.0.0, SCPM 0x40000000) and always sends the 200 MHz GFX maximum on it.
5. Metal nub name "AMD Radeon RX 9060 XT" on Navi 44.
6. From Garnet (MIT) / RX4Darwin PR #17 (BSD-3): never READ ODM_MEM_PWR_CTRL2 (DCN seg 2 + 0x1e2f, absolute 0x52ef) - it freezes
   a Navi 44. Guard in the display census and in the register tool (doRegRead, Navi 44 only).
Not taken from 981: boot-arg navi48-as-tester (a test hook for a 9070 XT; the user tests on testers only).

Checks done: 8 of 136 objects differ from the installed 0.1.3 build (the 8 edited translation units); inside them only the intended
functions changed (the rest is label / register-allocation noise from static callees now taking pmfw as a real argument).
Functions referencing card() / gUnprovenStageCap / gN48TesterDesktop: same set as 0.0.981. All 26 Navi 44 strings of 0.0.981 present
except the two navi48-as-tester ones. tools/: fncmp.py, fndiff.py, callers.py.
NOT checked: nothing ran on a card. Post-981 code (0.0.982 .. 0.1.3) never ran on a Navi 44: first tester boots step by step (1,2,3,4).

## Tester package rc4m (24 Nov 2026): ~/rdna4-build/rc4m/RDNA4-9060XT-test-rc4m.zip (sha256 d24f582e...)
= rc4l's installer + kernel 0.1.4 + RDNA4FB 0.0.32 + Navi48Accel 0.0.17 (installed copy) + Navi48Metal 227 (metal-build/in227, unsigned) +
Navi48VADriver 511 (video10/out511 WITHOUT its .dSYM: rcodesign refuses a bundle with one) + this Mac's generic service changes
(startup.py with BootSwitches + distinct registry IDs + the TesterDesktop fix, apps2.py, nb/applist.py, gva-boot.py, gva/vp9_10.plist).
Not taken from this Mac: apps/allow.txt, exclude.txt, roots.txt (the user's own app lists), local/applist_sync.py, nb/always* (written by the
installer from defaults/). SHA256SUMS regenerated over ALL installer files (656). Simulated install: N48_ROOT=rc4m/sim/root N48_FAKE=1
N48_CARD=navi44 N48_EFI=rc4m/sim/efi sh n48-install-root.sh install ... -> exit 0, both bundles signed + verified, manifest 0 mismatches.
Not sent to anyone yet. Testers must go Step 1 -> 2 -> 3 -> 4 with a report after each.

## Regression test on the user's own RX 9070 XT (prepared 24 Nov, NOT run): navi44/stage104
install-k104.sh = kernel 0.1.3 -> 0.1.4 on the WD EFI + the one manifest line (same script as browser/stage103/install-k103.sh, new
hashes; backup in backup/preK104); rollback-k104.sh puts 0.1.3 back. Kernel only: RDNA4FB stays 0.0.31 (0.0.32 differs only in
probe() accepting 0x7590, and a changed /Library/Extensions kext needs the user's Allow + another restart). Needs the user's yes
(EFI change + restart). NEVER run RDNA4 Uninstall / rc4m's installer on this Mac: it would remove the hand-made setup.

## RDNA4FB 0.0.33 (24 Nov, late): HiDPI for ANY monitor on ANY card (step 1 of "global monitor modes")
- src/hidpigen.hpp (new, pure) + tests/hidpigen_test.cpp: drawing sizes for any panel = 2 x "looks like" sizes near 2/3, 3/4, 5/6, 7/8 of
  the panel width, round numbers (looks-like width /16, even height), exact aspect, strictly larger, <= 2x wide, <= 7680x4320, <= 128 MiB
  (= the Metal bundle's n48x_dp_scaled_ok rule, so no Metal change). 1920x1080 -> looks like 1280x720 / 1440x810 / 1600x900 / 1696x954;
  2560x1440 -> 1696x954 / 1920x1080 / 2144x1206 / 2240x1260; 3840x2160 -> 2560x1440 / 2880x1620 / 3200x1800 / 3360x1890.
- framebuffer.cpp: unqualified monitor (mode level 0) gets the single rate + these sizes; HiDPI default also on 0x7590 (rdna4_hidpi_default);
  aperture sized for the larger of the fixed / generic table; default flag only on the panel-size mode; selection recording + current mode
  for "single rate with sizes"; drawSizeOf() replaces the fixed table everywhere the monitor matters. genSizes is the LAST class member.
- modelist.hpp: size index up to 4 on the level-0 list only. tests/modelist_compat_test.cpp proves the qualified list (levels 1-3, extra 0-3,
  every id, known_x, set_verdict_x) is IDENTICAL to 0.0.32 -> the user's ASUS XG27UCS is unaffected.
- Built (UUID in build log), not installed, not in rc4m yet. Patch: rdna4fb-0.0.31-to-0.0.33.patch (includes the 0x7590 probe of 0.0.32).
- NEXT (step 2): Hz for an unqualified MAIN display = the second display's proven engine (n48dp2m list + dp2e DTO rate change) made
  pipe-aware (kOtg constexpr 1 -> run-time; ~40 places) and driven from RDNA4FB for level 0. See modes/PLAN.md.

## Kernel 0.1.5 (25 Nov ~00:30): step 2a of "Hz on any main monitor" - the rate plan builder takes the PIPE as a parameter
- dcn/navi48_dp2_rate_pure.h: twin_p / field_p / owned_p / vtg(pipe), build(..., pipe = 1, lanes = 4), base_ok / top_ok /
  image_from_model take the pipe clock limit (default = pipe 1's 600 MHz). Every old name is the pipe-1 wrapper.
- tests/g1/pipe_param_test.cpp (host): 13538 checks: pipe 1 = the 0.1.3 header bit for bit (fields, owned, twins over 0x3000-0x6000,
  9 fixed-table plans step by step); 9 pipe-0 plans built, none names a pipe-1 OTG / HUBP / VTG register, all 40 model fields
  moved by one stride. hp3 (69 checks) still passes. Build: clang++ -std=c++17 -Isrc -Isrc/dcn -Isrc/amd -Isrc/vendor/rx4darwin
  -I../dcn41 -I../dml tests/g1/pipe_param_test.cpp src/vendor/rx4darwin/{modeset,otgtiming,edid}.cpp
- Kext builds; same 8 objects differ from 0.1.3; in navi48_dcn.o the dp2 functions differ only by inlining (behaviour proven above).
- Kernel version 0.1.5 (rc4m holds the OLD 0.1.4 build 1F7D3B5A..., without this). Patch: kernel-0.1.3-to-0.1.5.patch.
- NEXT (2b, kext, needs hardware): pipe-0 instance of the engine for an UNQUALIFIED main display: its mode table from the main
  EDID (n48dp2m builder + model with pipe 0's clock / DET), 60 Hz image capture of pipe 0, dp2RateSet's flow on OTG0 / HUBP0 /
  DP DTO0 with the main link's rate + lanes, the 4K transition lock, measure + way back; RDNA4FB level-0 list + setDisplayMode
  through a new platform function. Test: the user's 1080p165 monitor on the lowest DisplayPort connector (becomes the foreign main).

## Step 2b (25 Nov ~01:30): Hz on an UNQUALIFIED main monitor - written, builds, NOT run on any card (switch NVRAM navi48-mainrates=1, default OFF)
Kernel 0.1.5 (UUID 4458276B...), RDNA4FB 0.0.33 (UUID 0A3518A5...). Patches: kernel-0.1.3-to-0.1.5.patch, rdna4fb-0.0.31-to-0.0.33.patch.
- Navi48MainRates.h (new private ABI, identical copy in fb/rdna4fb/src): kext -> RDNA4FB::callPlatformFunction("Navi48MainRatesV1"):
  OpTable (rows id 1..15: rate, raster), OpWant (rate id macOS selected, changes, changedAt), OpNow (what OTG0 scans, measured).
  tests/g1/main_rates_abi_test.cpp (11 checks).
- dcn/navi48_main_rate.inc (new): mainRatesInit(edid) from the native boot after ACTIVE on a FOREIGN main display with the switch:
  boot mode = EDID preferred timing, must equal OTG0's live size + totals; link = pix * VID_N / VID_M snapped to 162/270/540/810 MHz,
  lanes = DP_CONFIG & 3; clocks = n48shared snapshot (DFS/DENTIST); table = n48dp2m::build_modes_base(edid, base, link, main_plan)
  (model: main alone, or beside the second display's current mode; image from stream 0 with the live DPP clock; support run with
  192 KiB DET); rows the link x lanes carries; handed to RDNA4FB (accepted only before macOS asked for the list).
  mainRateSet(mode): dp2e's executor / allow-list with n48dp2r::build(..., pipe 0, lanes), dig = virtual connector 1, DTO0 modulo,
  boot image captured from pipe 0 (field_p(0)), measured on OTG0's frame counter, stream check on the main connector, way back once on
  failure (then unknown = refused); main scan frame counter rebased, gVbl dropped; vblSample refuses while gMainBusy.
  mainRatesTick (thread_call, 500 ms): OpWant -> settle 1.5 s -> mainRateSet -> OpNow; 3 tries per request, an undone change is not retried.
- RDNA4FB: rdna4_nvram_decimal("navi48-mainrates") -> mainSwitch; mainList() (switch, >= 2 rows, mode level 0) = rates x drawing sizes,
  boot mode default, row's own refresh, no HDR twins / timing answers on this list; setDisplayMode records; dp_provider handles the ABI.
- Unchanged paths: qualified ASUS (mainList() false; dpMainForeign() false), second display (pipe-1 plans proven identical).
- TEST PLAN (needs the user's yes: kernel + RDNA4FB install, NVRAM navi48-mainrates=1, restarts): the user's 1080p165 (GB-2717FF) alone
  on the lowest DisplayPort connector -> it is the foreign main display: expect "main rates: ready: N modes", the list 60/120/144/165 in
  System Settings, a change measured in the log ("OTG0 scans mode k ... mHz"). Undo: NVRAM navi48-mainrates=0 (or delete) + restart.

## 25 Nov 00:15 tester package rc4n: ~/rdna4-build/rc4n/RDNA4-9060XT-test-rc4n.zip (sha256 c15dcdb5...), NOT sent, NOT installed here
- LG tester (Sapphire 9060 XT, report 20261124-210408, still rc4k drivers): WindowServer abort = CoreDisplay Display.cpp:3228
  "Failed to create MetalDevice for accelerator" because dlopen of Navi48Metal was refused: "mapping process is a platform binary,
  but mapped file is not" = AMFI does not trust the bundle's local chain on that machine (anchor missing / other chain / other EFI).
  The working tester (report 100217, 2560x1440 monitor) loads the same bundle. Not the monitor, not the kernel.
- rc4n = rc4m + kernel 0.1.5 + RDNA4FB 0.0.33 + installer: Metal 4 markers, AMDRadeonVADriver2 link (only if absent), anchor rebuilt
  when its tag != this Mac's Signing root (tested in sim-anchor), defaults navi48.always + always-applist, navi48.nvram + navi48-fan-zero=1
  (known fan policy -> 160 Hz round + HW video) + navi48-boost=2, allow.txt + VT services / Geekbench / Heaven helpers, roots.txt
  (+Riot, Downloads/*), local/applist_sync.py + com.navi48.local.applist-sync.plist; report: trust.txt (anchors, bundle authority, VERDICT,
  receipt EFI, EFI partition count). Sims: sim-navi48 / sim-navi44 exit 0. repo/installer is OLDER than rc4m's installer (not synced).
- 25 Nov ~00:25 INSTALLED on this Mac (user: "Bende deniyelim"): navi44/stage105/install-105.sh -> kernel 0.1.5 in WD EFI, RDNA4FB 0.0.33,
  manifest updated (check ok). Backup backup/pre105; undo stage105/rollback-105.sh. RDNA4FB needs Allow in Privacy & Security, then restart.
  After boot: guard verified, Navi48,BootRates live160, HDR, second display, video, Metal; rc4n carries the same two builds.
- 25 Nov 00:16 boot on 0.1.5 + 0.0.33: guard verified, live160, BUT no HiDPI on the qualified 4K (only 1920x1080@2x and 3840x2160):
  0.0.33 computed genSizes / the drawing aperture in start() BEFORE captureConsoleInfo() -> fbWidth 0 -> "drawing sizes up to 0 x 0 ...
  NOT allocated". Fixed in RDNA4FB 0.0.34 (block moved right after captureConsoleInfo; no allocation for 0 bytes), UUID BA9BD078...,
  sha d40282c4...; installed ~00:30 via stage106/install-fb34.sh (backup stage106/pre). rc4n re-zipped with 0.0.34 (sha a7d689b8...).
  Second display came up at 60 Hz (its list still has 165, id 0x4): macOS reset the saved arrangement when the main mode vanished;
  set back with hdr/tools/setrate2 165 after the next boot.
- 25 Nov 00:25 boot on 0.1.5 + 0.0.34: HiDPI back (3008x1692 @160, mode 0x22; aperture 6720x3780 allocated; generic sizes logged),
  live160, monitor 2 back at 165 Hz by itself. Guard NOT verified: desktop service logged "00:25:08 STOP: kernel native boot not active
  (off)" (same line on 24 Nov 04:16-04:26 with older kernels = pre-existing race, not 0.1.5). Re-armed with r982/rearm-native.sh (NVRAM only).

## 25 Nov ~01:10 LG tester on rc4n (report 20261124-215130): signature OK (trust.txt VERDICT match a70843a8, 2 EFI partitions), kernel 0.1.5 FAILED at SMUInit
- Log: "smu: Navi 44 tester step 17: SMU boot sequence refused before the mailbox (resources / board identity)" -> smc_hw_setup 0xe00002d8,
  ladder stopped at stage 9, NativeBoot off = desktop without acceleration ("not smooth"). His earlier working desktop was rc4k + amfi=0x80.
- Cause: n48captureboot::Board::valid() (Navi48BootCaptureGate.h) accepted only the reference 9070 XT (1002:7550 c0 148c:2435). rc4k's binary
  (pinBootSmuResources @0x21efd) = that OR (vendor 1002 && device 0x7590). Missed in the 0.1.4 port. Fixed in kernel 0.1.6.
- Second gap found by comparing callers of gUnprovenStageCap: rc4k runStages forces smuFullSetup when target >= 9 on an unproven card unless
  navi48-smu-basic; added (matters for Step 2 / stage 9-10). Callers of gUnprovenStageCap / gN48TesterDesktop / card() now equal rc4k's
  (extra: doRegRead = the 0x52ef guard; n48disp_latched_on difference = otool label artifact, code checked).
- Kernel 0.1.6 sha a923bdd9...; tester package rc4o = rc4n + 0.1.6: ~/rdna4-build/rc4o/RDNA4-9060XT-test-rc4o.zip (sha 345c4044...), sim navi44 exit 0.
  This Mac stays on 0.1.5 + 0.0.34 (0.1.6 differs only for 0x7590 / unproven cards). kernel-0.1.3-to-0.1.5.patch is now behind the tree.

## 25 Nov ~01:40 rc4o on the LG tester's Sapphire 9060 XT (report 20261124-221251): WORKS
Kernel 0.1.6 reached stage 17, SMU tester sequence done, NativeBoot active after 7 s, Navi48Accel 0.0.17 loaded, WindowServer started ONCE
(no crash report), Navi48Metal 227 loaded in WindowServer ("radv open: OK"), trust VERDICT match, desktop service PASS (1044 presents /
984 latched), allow-list applied (32 names) at +2 min, vblank period 6.945 ms = the LG's 144 Hz. RDNA4FB 0.0.34 generic HiDPI on a 1080p
panel: 2560x1440, 2880x1620, 3200x1800, 3392x1908, aperture allocated (first hardware run of hidpigen). 4 VM faults at MES init (kernel
VMID 0, page 0; also in rc4k). Not known from the report: whether amfi=0x80 was still set; Metal Support line; whether macOS lists the scaled sizes.

## 25 Nov ~02:20 rc4p: permanent desktop + the way out of the 200 MHz cap on the RX 9060 XT (NOT sent yet, never run on a card)
- Kernel 0.1.7 (sha a222b665...): kernel_smu_704_boot.inc: `if (g704ClampWaive) idleClamp=0; else if (n44) idleClamp=1;` = NVRAM navi48-gfxmax=1
  (one boot per arming, latched in start() for every confirmed card) waives the 200 MHz SetSoftMaxByFreq on Navi 44 too. Nothing else differs;
  on Navi 48 the line means what it meant. idlex / gfxcg were never card-gated.
- nb/nbguard.sh: a card with "unproven profile" in Navi48,CardProfile is not tagged "(foreign main)" and "failed:foreign-" becomes
  "failed:tester-": its foreign-display native boot is verified by the receipt like the qualified one (active + receipt -> verified, all
  always-* flags armed; no receipt / failed -> switch stays 0). Simulated with fake ioreg / nvram (scratchpad gsim-run.sh): 7 cases, Navi 48 unchanged.
- defaults/navi44.always: always, always-applist. RDNA4 Settings: Step 4 stays on; new Step 5 (gfxmax=1 + nb/always-gfxmax) and Step 6
  (+ gfxcg=1, idlex=680, nb/always-gfxcg, nb/always-idlex=680); every other choice clears the clock switches, the flag files and (steps < 4) nb/state.
- Report: switches.txt + gfxmax / gfxcg / idlex / gfxmin / fan-zero / boost, guard record + flags, amfi boot-args, csr; driver.txt + GfxClockPolicy,
  GfxClockGating, GfxClockMinimum, IdleX, BusyBoost, MainDisplay. Uninstall also deletes nativeboot / gfxmax / gfxcg / idlex.
- Package ~/rdna4-build/rc4p/RDNA4-9060XT-test-rc4p.zip; sims navi44 + navi48 exit 0.
- KNOWN RISKS: Step 5 without the idle fix = on Navi 48 the desktop sat at 3350 MHz / 130 W (13 Nov); Step 6 = idlex bits never run on Navi 44
  (GC 12.0.0). A fan choice in RDNA4 Settings on a 9060 XT writes a generic fan request -> OD probe on an unknown board table (could quarantine
  the SMU): hide the fan choices on unproven cards (follow-up). No GFX clock / temperature reading in the report yet for Navi 44.

## 25 Nov ~03:10 rc4p results on the LG tester's Sapphire 9060 XT (reports 230529 = Step 5, 232204 = Step 6)
- Permanent desktop works (verified after 37-40 s; restarting sooner = not verified, as designed). Step 5: "idle clamp: WAIVED", Geekbench 7.1.0
  Metal 89469. Step 6: IdleX "armed 680, applied 680", idle poke stats idle 4999/5000 ticks, guard re-armed gfxcg / gfxmax / idlex / applist, PASS.
- Step 6 gap: "gfx clock gating: not run" = gfx_clock_gating_boot() required GC 12.0.1. Linux soc24.c (fetched 25 Nov) gives GC 12.0.0 and
  12.0.1 the SAME cg_flags (pg_flags differ: no JPEG_DPG on 12.0.0), gfx_v12_0 sequence shared -> gate widened in kernel 0.1.8
  (sha 2e4c3c38...), built, in NO package yet.

## 25 Nov ~03:40 hardware video on Navi 44: NOT a switch (investigation, nothing changed)
- The VCN power window is admitted only in two display states of the reference machine: (a) base path vcn_runtime_pure.h displayReason():
  main display 59..61 Hz, DCF DFS divider == 25 before/after ("main-not-60Hz", "DCF-DID-not-25"); (b) vcn50 / vcn55 / vcn60: the qualified
  live-160 Hz DP state (gDpLiveHz == 160, layout Hdmi165 / Pipe1Dp165 / OneDisplay, DP160 trial lease, DID 0x18 -> 0xa, 750 -> 1800 MHz).
  A foreign main display (every tester: 1080p144, 1440p60 ...) falls in neither -> gva / vcnrt on Navi 44 would only refuse.
  = the open roadmap item "hardware video at every monitor / rate / size". Needs: what PMFW does to DCFCLK on PowerUpVcn in a foreign mode
  (read-only Status snapshot first: dfsF / dfsD / PLL / mainMilliHz), then a general bracket (required DCFCLK of the lit pipes from n48dml vs
  the divider after power-up, frame-counter continuity). Linux pg_flags: Navi 44 has no JPEG_DPG.
- Chinese tester (second card, SANC 2560x1440, Ryzen 5900X): rc4p Step 4 persists after the second restart, System Information "Metal: supported",
  going on to Step 5 (25 Nov).

## 25 Nov ~04:10 rc4q (NOT sent yet): ~/rdna4-build/rc4q/RDNA4-9060XT-test-rc4q.zip (sha d9f3c18e...)
= rc4p + kernel 0.1.8 (GFX clock gating on GC 12.0.0) + /usr/local/navi48/n48probe (navi44/probe/n48probe.c: read-only, selector 7:
THM temperature 0x16600, fan tach 0x16615, CLK0 PLL 0x16e37, DFS 0x16e69/6c/6f/72/75, DENTIST 0x124; verified on this Mac as root:
50-52 C, 1003 rpm, PLL 0x2d, DFS 0x18/0x18/0x19/0x0b/0x19, DENTIST 0x18791818) + report: probe.txt from the same admin dialog
(N48R_PROBE overrides the path; end-to-end test here OK) + RDNA4 Settings: no fan choices on an unproven card. Sims navi44 / navi48 exit 0,
660 files verified. Purpose for video: probe.txt of a tester = the clock state on a foreign 1080p144 / 1440p60 display.

## 25 Nov ~05:00 rc4q on the LG tester's Sapphire 9060 XT (report 20261124-235129): Step 6 COMPLETE
- Kernel 0.1.8: "GfxClockGating applied (safe mode entered, 14 write(s); CGCG_CGLS_CTRL 0x1003c -> 0x363f, MGCG_OVERRIDE 0x7ff -> 0x40)" = the
  same values as on the 9070 XT. IdleX applied 680, guard verified (41 s) and re-armed gfxcg / gfxmax / idlex / applist, PASS, no WS crash.
- probe.txt: 42.4 - 43.4 C at the desktop, fan tach 0 (Zero RPM: fans stopped). Display clock at 1920x1080 @ 144 (346.5 MHz), foreign main:
  CLK0_PLL_REQ 0x2d, DFS 0x16e69 / 6c = 0x2e, 0x16e6f = 0x19, 0x16e72 (DCF DID) = 0x19 = 25, 0x16e75 = 0x19, DENTIST 0x2e192e2e.
  (Reference 9070 XT at live 160: 0x18 / 0x18 / 0x19 / 0x0b / 0x19, DENTIST 0x18791818.)
- For video: the base VCN path's divider precondition (dfsD == 25) HOLDS on his card; the only refusing check would be displayReason()'s
  59..61 Hz window ("main-not-60Hz"). Candidate rule for a foreign main display: any steady rate with dfsD == 25 before, lit set unchanged
  and frames counting after. Unknown on Navi 44: DAL mailbox response word (vcnrtSend needs OK), VCN discovery / PSP firmware load /
  ring test, the gva userland service. vcn_5_0_0.bin is shared by both chips.

## 25 Nov ~06:00 hardware video on a foreign main display: kernel 0.1.9 (sha ec02e149...), package rc4r, NOTHING installed / sent yet
- vcn_runtime_pure.h displayReason(): activity bit 2 (value 4, set in vcn_runtime_dcn.inc when dpMainForeign() and pixel clock <= 533.25 MHz)
  admits 23..250 Hz instead of 59..61; execute() unchanged (dfsD == 25 before an up / after a down, lit set unchanged, frames counting).
  tests/vcn_foreign_test.cpp 11 checks; vcn_idle_test 22 ok.
- vcn_runtime_smu.inc vcnrtSend(): DAL mailbox idle = response OK, or all three words zero (never used since reset: Navi 44 has no early DAL).
- rc4r (~/rdna4-build/rc4r/RDNA4-9060XT-test-rc4r.zip, sha 75672f81...): Settings Step 7 = Step 6 + navi48-gva=1 + navi48-vcnrt=2 (every
  other step writes both to 0); report: VCN50 / VCNService / VCNServiceLastReply / VCNRuntime / History in driver.txt, gva / vcnrt / vcnhint in
  switches.txt, probe + DAL / PPSMC mailbox words; uninstall deletes gva / vcnrt. Sims exit 0.
- Unknown on Navi 44 (the report will name the refusing step): PSP load of vcn_5_0_0 into the TMR, ring / IB test, decode service, userland gva.
- This Mac: stage109/install-k109.sh (0.1.5 -> 0.1.9, kernel only; backup/preK109; rollback-k109.sh), NOT run. A real test of the foreign rule
  here = the GB-2717FF alone on the lowest DisplayPort connector (foreign main), then a video; expect either OK or "DCF-DID-not-25".

## 25 Nov ~08:50 (tester time) HARDWARE VIDEO WORKS on Navi 44, first try: Chinese tester, rc4r / kernel 0.1.9, Step 7 (report 20261125-084814)
- gva service: "published OK, latched true", vp9_10 / hevc10 / enc published on kernel 0.1.9.
- "VCNRT up seq=1 result=0(OK) ... main_mHz=59950 activity=4 DFS=19/19->19/a PLL=2d->2d discovery=1050000 fw=1 lit=1->1 OTGdelta=6->6" =
  the foreign rule (activity bit 2) admitted the window at 2560x1440@60, PowerUpVcn answered, the DCF divider went 0x19 -> 0xa while powered
  and the display kept counting. "VCNRT idle-down seq=2 result=0(OK) ... DFS=19/17->19/19 ... fw=3" (firmware in the TMR, divider back to 25).
- "VCNServiceLastReply selector=42 rc=0 flags=483 session=16 (OK)": 16 decode sessions; VTDecoderXPCService admitted 20 times, QuickTime
  Player, Safari, Microsoft Edge on the allow-list. No quarantine, no ring error, no WS crash, PASS, 38 C, fans stopped.
- So on Navi 44 the PSP load of vcn_5_0_0, the ring and the decode service all work unchanged; the DAL mailbox relaxation was either
  not needed or sufficient (not distinguishable from this report). Still to see: the LG tester at 1080p144, 4K60 clips, HEVC 10-bit, encode.

## Kernel 0.1.93 (3 Dec 2026): desktop step from the boot-args, the main monitor's own rates
- Boot-arg `navi48-n44=18` = the desktop step (Step 4) without NVRAM: `nb_nvram_on()` also reads it. For boards whose NVRAM loses
  what macOS writes at the restart (XFX RX 9060 XT tester, 2 Dec: `navi48-n44` and `navi48-nativeboot` gone after every restart;
  with the boot-arg `navi48-n44=17` the card came up: PMFW 0x664700 accepted, stage 17, 16 GB VRAM). The boot guard cannot switch
  a boot-arg off: the way back is removing it from config.plist (keep a USB copy of the EFI).
- The main monitor's own refresh rates (`Navi48MainRates.h`, written for 0.1.5, never run on a card) are on by default on the
  desktop step; NVRAM `navi48-nomainrates=1` = off. Nothing changes at boot: a rate changes only when macOS selects it, within the
  link the firmware trained, and a failed change is undone. The model now counts the HDMI monitor on PHY C (pipe 1, 1080p60).
- No effect on the RX 9070 XT (proven profile, tester step never latched); verified on one here (guard receipt, 160 Hz, 2 displays).

## Kernels 0.1.94 .. 0.1.104 (3 Dec 2026): top-of-screen flicker fixed, 75 Hz on the main monitor, hardware video at 75 Hz
All on one tester's RX 9060 XT (PMFW 0x664700, interface 0x33; 2560 x 1440 DisplayPort main + 1080p HDMI). Nothing changes on
the RX 9070 / 9070 XT (0.1.104 verified on one: guard receipt, 4K 160 Hz + 165 Hz, Metal, H.264 and AV1 on the card).
- **Flicker in the top strip of the DisplayPort monitor: FIXED.** The frames were intact; the firmware switched the memory clock
  (UCLK) by load, inside the vertical blank. A hard minimum at the table maximum (PPSMC SetHardMinByFreq, 1258 MHz acknowledged)
  ends it. NVRAM `navi48-n44mem` (0.1.95): bit 0 UCLK, bit 1 FCLK; since 0.1.96 absent = UCLK floor on (4 = no request).
- **Display clocks.** The boot leaves DISPCLK / DPPCLK at 272 MHz, too low for 2560 x 1440 @ 75 Hz (302 MHz). PPSMC answers the
  range queries (147 .. 2000 MHz) but refuses a DISPCLK hard minimum (0xff). The DAL mailbox (C2PMSG_52/51/74) accepts it:
  SetHardMinByFreq 600 MHz for clocks 6 and 7, acknowledged, clocks 272727 -> 620689 kHz (0.1.99, `Navi48,N44DisplayClockDAL`).
  NVRAM `navi48-n44disp`: 2 = one boot, 3 = every boot (0.1.101).
- **75 Hz.** With `navi48-mainrates=1` the monitor's own rates are listed. The first switch on a card (0.1.100): the firmware's
  pipe-0 image differs from the model only in V_TOTAL_MIN / V_TOTAL_MAX (both 0), so the capture accepts that and fills them in
  (`Navi48,MainRatesBoot`). 75 Hz selected, measured (TestUFO 75 fps), kept across restarts, no flicker.
- **Hardware video at 75 Hz.** At 60 Hz with the raised clocks the card decodes (4K60 AV1). At 75 Hz the firmware did not answer
  PowerUpVcn (session quarantined, everything in software). The vertical blank at 75 Hz is 369 us, the UCLK p-state watermark the
  firmware left is 404 us (ARB_UCLK_PSTATE_WM_A 0x4ee8): the hardware never reports "memory clock change allowed".
  Tried: a 6 s bound (0.1.102) and the FCLK floor (`navi48-n44mem=3`): no; DAL SetUclkPstateAllow 0 (0.1.103): acknowledged, not
  enough alone. 0.1.104, NVRAM `navi48-n44vcn`: 1 = DCHUBBUB_ARB_DRAM_STATE_CNTL bits 5|4 (p-state change forced "allowed", as
  Linux dcn401_hardware_release does when p-state is unsupported) for the power request only: PowerUpVcn answered, session
  quarantined afterwards; **3 = kept forced: 4K60 AV1 decoded by the card at 75 Hz** (Chrome ~13 % CPU, was ~296 %). Only with
  the UCLK floor held, so the firmware has no switch to make in the forced window.
- **Tested so far: one extra rate (75 Hz) on one monitor.** Other rates, other monitors and the HDMI monitor's own rates: not tried.
  Open: which of the two power paths ran on that card (`vcnrtSend`, hooked, or `vcn50Transport`, not hooked) is not proven;
  `vbl_raster` reports 59.95 Hz at 75 Hz (the EDID row is matched by its totals); the trial is not automatic yet.
- Installer: keeps the boot-arg `navi48-n44=18` on an RX 9060 XT (it removed every `navi48*` boot-arg at each install).
- Settings to reproduce: `sudo nvram navi48-mainrates=1 navi48-n44disp=3 navi48-n44vcn=3`, restart, pick 75 Hz.

## Kernel 0.1.105 + RDNA4FB 0.0.45 (4 Dec 2026, released inside rc6t): the three 75 Hz switches are defaults on Navi 44
Built, not yet run on an RX 9060 XT. Compared with Garnet (InSnh-Gd/Garnet v0.2.5, MIT): its mode list adds DisplayID timings and
CVT-RB2 steps inside the EDID range descriptor; its UCLK policy pins UCLK at the top and unpins only with a long enough blank /
DET buffer (FAMS2 / SubVP is opt-in there, stage 0 by default); its `garnet_vcn_pstate_guard_pure.h` measures every lit OTG's
blank against ARB_UCLK_PSTATE_WM_A before PowerUpVcn (it forces "disallow"; we keep the value proven here, "allow").
- `navi48-n44vcn` absent / 0 = automatic: before each VCN power request every lit OTG's blank = (V_TOTAL - V_ACTIVE) x H_TOTAL /
  pixel clock (DP_DTO phase/modulo, else HUBPREQ REF_FREQ_TO_PIX_FREQ) is compared with the watermark (>= 350 us). Shorter = bits
  5|4 of DCHUBBUB_ARB_DRAM_STATE_CNTL forced and kept (= value 3); not shorter = nothing written, an earlier forcing put back.
  Only with the UCLK floor acknowledged. 1 / 3 as before, 4 = off. Report `Navi48,N44VcnPstate` ("auto: ...").
  Check against the tester's numbers: 60 Hz 2720 x 1481 at 241.5 MHz = 462 us, watermark 0x4ee8 = 404 us -> not short.
- `navi48-n44disp` absent / 0 = 3 (600 MHz DISPCLK / DPPCLK floors on every boot, DAL mailbox; Navi 44 only); 4 = nothing.
- RDNA4FB 0.0.45: the main-rate list is on by default on 1002:7590 (`navi48-nomainrates=1` = off), as the kext's half since 0.1.93.

## Kernel 0.1.108 / 0.1.109 + RDNA4FB 0.0.46-0.0.48 + Metal 247 (4 Dec 2026, rc6t): the main monitor's own rates on every card
- 0.1.108 / 0.0.46: the main-rate list (`navi48_main_rate.inc`, `Navi48MainRates.h`) is on by default on every RDNA4 card, not only
  1002:7590 (`navi48-nomainrates=1` = off). Its base mode is the EDID timing OTG0 really scans (`n48dp2m::scanned_base`: active size,
  totals, a standard link clock from M/N, and the measured frame rate as the decider), not always the preferred timing.
- 0.1.109 / 0.0.48: the list is built from the COMPLETE EDID. RDNA4FB published only the base block ("EDID,AUX<n>"); a monitor whose
  high rates are detailed timings of the CTA extension listed 60 Hz only. RDNA4FB now also publishes "EDID,<bus><n>-Full".
  Proven on an RX 9070 XT with a 1920 x 1080 monitor alone on DisplayPort: 60 / 120 / 144 / 165 / 50 / 100 Hz, 165 Hz selected.
- 0.0.47 + Metal 247: plain resolutions smaller than the panel on panels below 3840 wide (`hidpigen.hpp down_sizes_for`); the Metal
  bundle scales the drawing to the panel (`n48x_down_ok`); the hardware cursor image is enlarged up to 3x.
- Limits: the first CTA block only, no DisplayID, no link retrain; hardware video next to such a monitor up to a 533.25 MHz pixel clock.


## Kernel 0.1.110 - 0.1.112 (4 Dec 2026, rc6u)
- 0.1.110: the main-rate list also reads DisplayID extension blocks (Type I / Type VII detailed timings) and CTA blocks after the
  first (`navi48_edid_wide_pure.h`). A main rate is listed only when one pipe carries it at the clocks running now
  (`one_pipe_base`). NVRAM `navi48-n44dispmhz=<600..750>` asks the RX 9060 XT's display clock floor higher (600 default; 720 lets
  a 2560 x 1440 165 Hz monitor be listed). The HDMI back end is a route (`n48dp2h::Route`): `kRouteD` = the RX 9070 XT's UNIPHY_D /
  DIG3 / DDC3 as before, `kRouteC` = the RX 9060 XT's UNIPHY_C / DIG2 / DDC2.
- 0.1.111 (trial, `navi48-n44hdmirates=1`, untested on a card): on the RX 9060 XT the HDMI monitor the firmware lit on PHY C at
  1080p60 is adopted by the second-display engine on route C (`n48dcn::hdmicAdopt`, `navi48_dp2_hdmic.inc`): its EDID over DDC2,
  a mode table from the display model beside the main stream, rate changes through the HDMI rate path. Result in
  `Navi48,HdmiCRates`. Checked on the RX 9070 XT: its HDMI row (route D) still comes up and switches to 165 Hz (SCDC) as before.
- 0.1.112: the second display lists smaller resolutions. Drawing sizes below the plane (steps 4..7, `n48dp2m::down_size`, the
  Metal bundle 247 rule) on the DisplayPort and HDMI rows: 1600 x 900 and 1280 x 720 on a 1080p plane at every rate, verified on
  screen; `navi48-dp2nodown=1` = off. A table of other sizes (the HDMI row) also takes the EDID's established / standard timings
  (VESA DMT, one per size nearest 60 Hz, `navi48_edid_dmt_pure.h`); 1680 x 1050 is refused by the display model for the second stream.
- Known: an HDMI monitor plugged after a DisplayPort second monitor at 165 Hz is not driven (the HDMI row starts from the 60 Hz
  raster only); a video playing while the second display changes can leave the video engine quarantined until a restart.

## Kernel 0.1.113 - 0.1.116 (4 Dec 2026, rc6v)
- 0.1.113: an HDMI monitor plugged after a DisplayPort second monitor that ran at 165 Hz comes up: the unlinked slot is taken
  back to mode 1 with the DP rate plan minus its encoder steps (`dp2e::run_idle_base`, `n48dp2r::idle_plan`).
- 0.1.114: an HDMI monitor connected at start-up is lit on the second display's slot with its own rates (RX 9070 XT, 165 Hz seen).
- 0.1.115 (untested on a card): HDMI as the main display, step 1. When the only back end the firmware lit belongs to an HDMI
  connector on transmitters 0..2, its EDID is looked for under `EDID,DDC<line>` and the display is a foreign one (firmware mode,
  no rate engine). `n48_mainhdmi_pure.h`, test `tests/mainhdmi`. `navi48-nohdmimain=1` = off.
- 0.1.116 (untested on that monitor): main display rates count the firmware stream's depth (DP_PIXEL_FORMAT / MSA MISC0).
  A rate is listed when the link carries it at that depth, or at 8 bpc; then the plan writes the depth while the stream is off
  and the way back writes the firmware's depth again. `navi48_main_depth_pure.h`, test `tests/g3/main_depth_test.cpp`.
  `navi48-mainnodepth=1` = 8-bpc-only rates not listed.
- Desktop start-up service: the Navi48Bringup object without its `Navi48,NativeBoot` property counts as "pending" (was "off",
  which stopped the check on some boots and left them unconfirmed). Test `services/navi48/desktop/test_native_state.py`.

## Kernel 0.1.117 / 0.1.118 + Metal 248 (4 Dec 2026, rc6x-test; not run on a card)
User reports on rc6v (Sapphire RX 9060 XT): HDMI as the main display (0.1.115) works with one and with two HDMI monitors; the second
HDMI monitor (PHY C) had 1920 x 1080 only. In the one-monitor report that connector carries a 3840 x 2400 panel (592.5 MHz).
- 0.1.117: the HDMI monitor on PHY C is adopted by the HDMI row with ONE rate too when the smaller drawing sizes are listed
  (`n48hdmic::table_ok`): 1600 x 900 and 1280 x 720 over the 1080p plane. Before, a monitor with 1920 x 1080 at 60 Hz only was
  left on the fixed one-mode table.
- 0.1.118: the adopted display lists the monitor's OWN sizes.
  - `n48dcn::hdmicBigPlane` (before `disp2c-plane`): the plane's two buffers are sized for 3840 x 2400 (0x2330000 bytes each); the
    bring-up stays the typed 1920x1080@60. `hdmicAdopt` builds the table with those buffers as the cap, so the EDID's timings of
    other sizes enter it, and switches on the HDMI row's size change (written for the RX 9070 XT's HDMI row in 0.1.105) on route C.
    Off: `navi48-nohdmisizes=1`. Property `Navi48,HdmiCSizes`.
  - The aperture length the display nub tells the aux framebuffer is the plane's buffer when rows of other sizes are listed and it
    lies in BAR0 (`n48hdmic::aper_len`, `n48dcn::dp2AperBytes`). The aux framebuffer takes a row as an ordinary one only when its
    frame fits that length; with one frame of the plane's size every larger row was dropped (seen on the RX 9070 XT's HDMI row:
    the kernel listed 3840x2160, macOS did not).
  - Plane height up to 2400 lines (`N48D1_MAX_H`, `n48dp2m::kMaxPlaneH`; 2160 before). Metal 248 takes the same bound
    (`N48X_GEOM_MAX_H`): with 247 a 2400-line geometry was refused by the bundle, so 0.1.118 and Metal 248 belong together.
  - Display clock rule: a mode needs DISPCLK >= 1.015 x its pixel clock (`n48dp2hr::disp_need_khz`, `disp_carries`). 0.1.105 typed
    x 1.045, which is the clock divider's next step, not the need, and refused 594 MHz at the RX 9060 XT's 620689 kHz. The display
    model does not judge a clock it is given, so the adoption leaves out timings the running clock does not carry.
- Tests (host, real display model): `tests/hp2/hdmic_sizes_test.cpp` (a 3840x2400 monitor beside a 2560x1440 main at 620689 kHz:
  rows 3840x2400, 1920x1200, 2560x1600, 3840x2160 at 60 Hz, each with a plane geometry, a route-C plan both ways and a row the aux
  framebuffer takes); `metal/navi48metal/test-geom248.c`.
- Not proven on hardware: a size change on the HDMI row (any card), TMDS at 592.5 MHz on PHY C, a 2400-line plane. Known gaps:
  hardware video while the second plane is not 1920x1080 (the VCN power bracket checks that plane), HiDPI sizes on the adopted
  display, sleep.
- On the RX 9070 XT with two DisplayPort monitors 0.1.118 + Metal 248 run unchanged (4K 160 Hz + 1080p 165 Hz); none of the new
  paths runs in that layout.

## Metal 249 + installer keeps the Settings choices (4 Dec 2026, rc6y-test; first card report on rc6x-test)
A user's report with rc6x-test (Sapphire RX 9060 XT, 2560 x 1440 main on DisplayPort, a 3840 x 2400 monitor on HDMI, PHY C):
- Proven on the card: the adopted display lists the monitor's own modes (15), and every size change the kernel was asked for
  returned 0, among them 3840 x 2400 at 592.5 MHz and 3840 x 2160 at 594 MHz on PHY C with SCDC.
- Fault 1, broken picture (colour bars and stale frames) after 3840 x 2160 -> 3840 x 2400, four times out of four; 2560 x 1440 ->
  3840 x 2400 was fine. Cause, in the Metal bundle: the size change takes the scan-out back first (`scanXRevoke`), does the link
  steps (about 0.4 s) and publishes the new geometry last. The bundle saw the revoke, read the table while it still held the old
  size, and that read started the 500 ms pause between re-reads (`N48X_GEOM_REFRESH_NS`). The window server's new 3840 x 2400
  display surfaces arrived inside the pause, matched no display size and were created as ordinary surfaces, so nothing was
  scanned out and the display stayed on the console buffer.
  - Metal 249: after a revoke whose re-read shows no change, the table is pending for at most 3 s; while pending a surface of no
    known display size re-reads it after 20 ms instead of 500 ms. The first read that shows a change ends the pending state
    (`n48x_geom_pending`, `n48x_geom_refresh_due_p`, `n48x_geom_pend_next` in `n48_m6x.h`; `n48x_revoke_finish_locked` and
    `n48x_geom_refresh_locked` in `Navi48Device.m`). Test `metal/navi48metal/test-geom249.c`.
  - With Metal 248 the way round is 2560 x 1440 first, then 3840 x 2400.
- Fault 2, AV1 and the other codecs decoded in software, graphics slow. NOT the size of the second plane: the 1080p plane check
  named as a known gap above belongs to the RX 9070 XT's 160 Hz power bracket (`amd/vcn55_dcn.inc`, `amd/vcn60_dcn.inc`). A card
  with a foreign main display, which is every RX 9060 XT, uses the plain path (`amd/vcn_runtime_dcn.inc`, `displayReason` in
  `amd/vcn_runtime_pure.h`), and that judges the main display only. The report showed the cause: the test step of RDNA4 Settings
  was back at step 4 (hardware video switch off, graphics clock clamped at 200 MHz), because RDNA4 Uninstall removed the step's
  NVRAM switches and flags at every update.
  - Installer: `settings_save` (in the uninstall) writes the fan curve, the zero-rpm choice and, on the RX 9060 XT, the test
    step's switches and flags to the state directory; `settings_restore` (in the install) puts them back when the card is the
    same kind. Every value is checked against a fixed list both times, and nothing else is ever written from that file.
    Sub-commands `settings-save` / `settings-restore <card>`, test `installer/tests/settings_keep_test.sh`.
  - An uninstall made by a version before rc6y-test saves nothing, so the step has to be picked once more after the first update.
- Not proven on a card: Metal 249's path (it does not run with two DisplayPort monitors; on the RX 9070 XT that layout runs
  unchanged with 249), the save and restore on a real update, hardware video beside the HDMI monitor at a size other than
  1920 x 1080 at step 7. Still open: HiDPI sizes on the adopted display, sleep, the RX 9070 XT bracket beside an HDMI plane of
  another size. An idea not written: the kernel publishing the geometry before it takes the scan-out back.

## Metal 250 (4 Dec 2026, rc6z): a new multisample render target starts from zeros
Not a Navi 44 matter; noted here with the other Metal steps of this week. A user's Logic Pro mixer (RX 9070 XT) showed faint shapes of
other controls inside empty Audio FX / Sends slots; clean on a Mac.
- The macOS drivers hand out zero-filled memory for a new texture. Here image memory comes from a recycling pool, and Metal 45 / 123 /
  124 made the first use of a texture start from zeros for single-sample colour and for depth / stencil. The multisample colour
  attachment was left out ("cleared by its pass", true only for a pass that clears).
- Metal 250 (`metal/navi48metal/n48_fresh.h`, `n48_fresh_att_ok`): the first pass of a never-written multisample colour attachment
  that loads or does not care clears it to zero (the pass's own clear). `n48_fresh_missed` logs, eight lines per process, what still
  starts from old memory (heap alias, compressed, multisample outside a pass): `log show --predicate 'eventMessage CONTAINS
  "fresh-texture"'`. Off: `/private/tmp/n48m-nofreshmsaa`. Host test `metal/navi48metal/test-fresh250.c`.
- Measured: suite test `msaa_fresh` (`port-0.0.982/tests/suite/t_render.h`) fails 24 of 24 on Metal 249 (round 0 reads 0 0 0 255) and
  passes on 250; the suite's other tests pass unchanged.
- NOT confirmed as the cause of the Logic Pro picture (no Logic Pro on the development machine).

## rc7e (5 Dec 2026): the RX 9060 XT's HDMI second monitor through many resolution changes; the allow-list service
From one user's reports (RX 9060 XT, main DisplayPort 2560 x 1440, second monitor on HDMI, a 3840 x 2400 panel; test builds
rc7a .. rc7d). Kernel 0.1.120 .. 0.1.124, Metal 251 / 252.
- Kernel 0.1.120 / 0.1.121: the addresses of Apple's AppleGraphicsDeviceControl and IOAccelDisplayPipe code are picked per macOS at run
  time (`amd/n48_kc_profile_pure.h`, test `tests/kcprofile_test.cpp`); the macOS 26 values are the ones used before. An unknown build
  is refused as before (class size, code bytes, vtable slots). Nothing changes on macOS 26.
- Kernel 0.1.122: the pre-OS DMUB command ring holds 128 commands a boot and is never rewound by the firmware. Each HDMI size change
  costs five; the 25th left the display without a signal. The driver carries the ring over its end before a transaction that would
  not fit (`dcn/navi48_dmub_mode.h`). Confirmed: 42 changes in one boot, one carry. Off: NVRAM `navi48-noringcarry=1`.
- Kernel 0.1.123: the console buffer is cleared before the plane changes size (it was scanned for up to two seconds with a picture
  laid out for the old size).
- Kernel 0.1.124 + Metal 251: "black with the backlight on" after choosing a HiDPI size. (a) The bundle learnt of the kernel's
  take-back only at its one-second tick; surfaces of the new size made before it were judged "no display" and never looked at again.
  Metal 251 asks the kernel at the first surface of no known display size. (b) `scanXRevoke` marked the instance as taken back only
  after its restore; a Status / Present inside that window read "plane lost" and the bundle switched the instance off for the session
  (seen in a log: "FAIL CLOSED / OFF (plane-lost) ... flags 0x1"). The mark is now set first, and an acquire that falls into a size
  change is given back and answered busy. In the user's log: 23 size changes, 23 re-acquires after 0.25 .. 1.9 s, 9 of them by the new
  path. Off: NVRAM `navi48-norevokemark=1`, `/private/tmp/n48m-nomissask251`.
- Metal 252: the classifier's prefilter took nothing below 1024 x 600, so the real modes 800 x 600 and 640 x 480 never got a display
  surface. In WindowServer the floor is now 640 x 480 (the kernel's, `n48d1_geom_make`). NOT run on a card. Open: 800 is the first
  width whose plane pitch (832 pixels) is above the width; if WindowServer's surface has another row length a log line says so.
  Off: `/private/tmp/n48m-nosmall252`.
- Still open: Status / Present answering busy at the topology gate switches instance 1 off for good; a take-back while a slot copy is
  in flight; sleep on that monitor.
- Allow-list service (`services/navi48/apps/apps2.py`, apps8; not a Navi 44 matter): in a release the safety net reverted nothing, so
  its "disabled" only meant that applications installed later, or past the early NVRAM list, were refused until someone ran the
  re-enable step; the installer did not clear it. A failed boot is now closed and noted, an old `disabled.json` is lifted at the next
  boot and by the installer, and a WindowServer change right after the desktop was confirmed costs that boot's list only.
  `services/tests/apps2_test.py` (21 tests). Found on the development Mac (off for a day) while reading a Logic Pro report; that it
  was the cause on the reporter's Mac is NOT confirmed.
