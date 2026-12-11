# Roadmap

> **Historical (written 25 - 26 November 2026, kernel 0.1.9).** Much of what is listed as open here has since shipped (system
> sleep, AV1 hardware decode, three displays). For the present state read the [README](../README.md), the
> [Changelog](../CHANGELOG.md) and [Known issues](KNOWN_ISSUES.md); this page is kept as the record of how the work was planned.

Open work, newest decision first. Each item says what exists today, what "done" means and what is known about the way there.

## Status, 25 Nov 2026 (kernel 0.1.9, RDNA4FB 0.0.34, Navi48Accel 0.0.17, Navi48Metal 227, Navi48VADriver 0.5.11)

- **RX 9070 XT (reference card):** the daily setup. Kernel 0.1.9 + RDNA4FB 0.0.34 run on it (verified 25 Nov: live 160 Hz, HiDPI,
  second display at 165 Hz, hardware video).
- **RX 9060 XT (Navi 44), tester package rc4r:** accelerated desktop that stays on after a verified boot, no 200 MHz cap, idle fix and
  clock gating, HiDPI sizes on any panel, hardware video in QuickTime / Safari on a foreign main display (first run on a card: OK).
  Geekbench 7 Metal 89 469 and 97 573 on two machines with the same board model (Sapphire, 1da2:a493). Notes: `NAVI44_NOTES.md`.
- **Done 25 - 26 Nov:** idle sleep and Apple menu > Sleep no longer leave the main display dark (RDNA4FB 0.0.36, kernel 0.1.10);
  the platform's S3, the sleep / wake messages and the card's state after S3 are measured (`docs/SLEEP_S3.md`): the card returns
  cold-boot-like and usable, so a resume is the boot ladder again; the per-session BO table is 16384 (Edge fell back to software
  on a heavy page; kernel 0.1.16, Navi48Metal 228).
- **Next:** real S3 (display bring-up from a reset DCN, a re-runnable boot ladder, the suspend order); Chromium browsers decode
  4K60 VP9 in software on the tester's RX 9060 XT; the sleep fixes and the BO table into a tester package.

## RX 9060 XT: install, restart, every monitor works (owner, 2 Dec 2026)

*Wanted:* on an RX 9060 XT the user runs RDNA4 Install, restarts once and gets the accelerated desktop with **every connected
monitor** (DisplayPort and HDMI, any port, any board make), at its own resolution and refresh rate, without choosing a test step.

*Today (rc6c):* after the install an RX 9060 XT stays in "identify only" (`Navi48,CardProfile` = unproven, read-only) until the user
picks RDNA4 Settings -> "RX 9060 XT test step" -> Step 4..7. A tester who misses that step gets the firmware picture only: one monitor,
no Metal, "14 MB" VRAM, lag (report 2 Dec, XFX 1eae:6801, Dell 1440p on DP + second monitor on HDMI: `navi48-n44` empty). Step 7 has
run on two machines with the same Sapphire board (1da2:a493); the HDMI second monitor works since kernel 0.1.76 (rc4x), only on the
test-step path.

*Done means:*
1. **No test step:** Navi 44 gets the Step 7 set (desktop, full clock, idle fix, clock gating, hardware video) as its built-in default,
   like the RX 9070 XT; RDNA4 Settings keeps the steps only as a way back. Needs a run on a second board make (XFX tester) first.
2. **Every monitor at boot:** all connectors from the card's VBIOS object table (RDNA4FB already reads it: e.g. 2 DP + 1 HDMI on the
   XFX), DP + DP, DP + HDMI and HDMI alone; the second display brought up by default, not by a switch.
3. **Each monitor's own modes and rates:** the main display's EDID rates on any panel (`navi48-mainrates`, written 25 Nov, never run on
   a card), HiDPI sizes (done), the 180 Hz-class panels within the trained DP link.
4. **Open faults on Navi 44 first:** sleep never tested on this card. (Flicker in the top strip on the DP monitor: DONE 3 Dec,
   kernel 0.1.96, memory clock held at its maximum, confirmed on the tester's RX 9060 XT. Chromium 4K VP9 in software: DONE 2 Dec,
   rc6b `ResizeAppleGpuBars=10`. 75 Hz on the main monitor with hardware video: works on the tester's card behind NVRAM switches,
   rc6q-test; to be made automatic. See docs/NAVI44_NOTES.md.)
5. **Proof:** reports from at least two board makes (Sapphire, XFX) with two monitors, no step chosen, after a plain install.

## One install, nothing to set up: "like a native card" (owner, 25 Nov 2026)

*Wanted:* the user runs one installer, restarts once and never touches a setting; macOS treats the card like one of its own (as the
RX 6900 XT is treated). What cannot change: one install is always needed (the driver is not part of macOS), the Metal bundle is signed
with a key made on that Mac (AMFIAnchor), and a major macOS update may need a driver update.

*What stands between today and that, each a piece of scaffolding from the bring-up:*
1. **The application allow-list.** Every application session already has its own VMID and fault handling; make "every application"
   the default and keep a small deny-list. Run it on the reference machine for a while first.
2. **Video capabilities published by a service** (`gva-boot.py` after the boot). Apple's accelerator declares them in the driver;
   move ours into the kernel / accelerator personality so the service and the NVRAM switches go.
3. **Ports.** The connector map is the reference board's (3 DisplayPort + 1 HDMI). Read it from the card's own VBIOS object table
   (RDNA4FB already parses it) so 1 DP + 2 HDMI boards and a second display work on any board.
4. **Fan policy.** Built-in default = the card's own curve (the installer writes `navi48-fan-zero=1` today).
5. **The boot guard and the one-boot switches.** Become permanent defaults as each path is proven; the guard stays as a silent net.
6. **RX 9060 XT test steps.** Step 7 becomes the default once a second board model has run it.
7. **The kexts in /Library/Extensions** (RDNA4FB, Navi48Accel) need the user's Allow and load late. Try injecting them from the EFI
   like the bring-up kext: no approval, one restart.
8. **Sleep.** RDNA4FB vetoes system sleep today; idle sleep and Apple menu > Sleep are harmless since 0.0.36 / 0.1.10. Real S3: measured, not built (`docs/SLEEP_S3.md`).

## The main display's refresh rates on any monitor (25 Nov 2026: written, never run)

Kernel 0.1.5+ and RDNA4FB 0.0.33+ carry the rate list of an unqualified main monitor (`dcn/navi48_main_rate.inc`, `Navi48MainRates.h`,
NVRAM `navi48-mainrates=1`, default off). Test plan in `NAVI44_NOTES.md` (the 1080p165 monitor alone on the lowest DisplayPort
connector of the reference card).

## Video playback in a browser as cheap as on a real Mac (owner, 24 Nov 2026: next job)

**Today (kernel 0.1.2, Navi48VADriver 0.5.11, Navi48Metal 227; Edge 158 playing a YouTube video, Activity Monitor and `ps`).** The
decoder service is no longer the cost: VTDecoderXPCService ~3 %. What is left is around it: the page's renderer process 21 - 57 % of a
core (bursty), Edge's GPU process 5 - 7 %, and WindowServer ~55 % while the video plays (one sample each, not yet broken down).
At 4K HDR the decoder service is at 5 % (owner's Activity Monitor) and the owner sees the browser load the GPU heavily: the GPU side
(busy %, HDR on against off) is part of the measurement.

**Done means.** The whole chain for a playing video (renderer + GPU process + decoder service + WindowServer) is in the range of a real
Mac with an AMD card: every process in the single digits for 1080p60 and 4K60, 8-bit and HDR, windowed and full screen, in Edge /
Chrome and in Safari. The exact target numbers come from the first measurement below.

**The way there (in this order; nothing here is proven yet).**
1. *Measure before changing anything.* For each of the three processes: `sample` during playback, with the same video paused as the
   baseline, windowed and full screen, Edge and Safari, 1080p60 / 4K60 / 4K HDR. Chromium's `edge://gpu` and `edge://media-internals`
   say which path a frame takes (hardware decode yes / no, "direct IOSurface" video layer or drawn through the page's compositor,
   overlay candidate or not, raster mode).
2. *The renderer.* Suspects: the page drawn by the CPU (software raster of a 4K HiDPI page; `--num-raster-threads=4` is on the command
   line, GPU raster may be off for this device), video frames taking the canvas / compositor path instead of a CoreAnimation video
   layer, YouTube's own script work (the same in every browser: Safari gives the comparison).
3. *Edge's GPU process.* Suspects: per-frame texture work on the decoded surface (the plane textures cannot bind the surface's pages:
   path (b) upload in `metal/navi48metal/Navi48TextureClass.m`), ANGLE-on-Metal features this device reports as missing.
4. *WindowServer.* Suspects: the GPU upload of every video picture (the consumer-side item of the section below), compositing the
   whole screen for every video frame at 160 Hz instead of only the video layer, HDR / EDR passes when HDR is on, no hardware overlay
   plane (a real Mac hands a full-screen or eligible video layer to the display pipe; here every frame goes through the compositor).
5. *Then the consumer-side copy* (step 3 of the section below): the decoded picture stays in VRAM and the plane textures bind it.

## The desktop in HDR mode is heavy (owner, 25 Nov 2026: "HDR'de iken masaüstü çok ağır")

**Today.** With HDR switched on (kernel 0.1.2, RDNA4FB 0.0.31, Navi48Metal 227, NVRAM `rdna4-hdr=255`) the ordinary desktop, with no
HDR content on screen, feels heavy to the owner. Not measured yet.

**Done means.** Moving windows, scrolling and Mission Control feel the same with HDR on as with HDR off, at 3840x2160 160 Hz.

**The way there (nothing proven yet).**
1. *Measure HDR on against off* on the same desktop: WindowServer CPU, GPU busy %, frame pacing (`cblog` S lines, present rate per
   display), which surfaces are presented and at which format (`Navi48,ScanFmt`, 'l10r' / RGhA / BGRA).
2. *Suspects.* In HDR mode CoreDisplay composites into a working surface and runs an extra final GPU pass (PQ encode) for every frame
   (the pumping work of Metal 227 found it); that pass may run at 160 Hz on the whole 4K screen even when nothing changes; 10-bit /
   half-float surfaces double the bytes per frame; Metal 227's "final pass since HDR came on" bookkeeping, or the 300 ms registry
   poll, may cost more than expected; a pass taking a slow path in the Metal bundle (format conversion, path (b) uploads).
3. *Compare* with `rdna4-hdr=127` (8-bit desktop) to separate the 10-bit part from the HDR part.

## Hardware video on every monitor, at every refresh rate and resolution (owner, 24 Nov 2026)

*25 Nov 2026, first step done (kernel 0.1.9):* a FOREIGN main display (the driver runs it in its firmware mode) with a pixel clock of at
most 533.25 MHz is admitted at any steady rate when the DCF divider is the idle one (25), as on the reference card at 3840 x 2160 @ 60.
Run on an RX 9060 XT at 2560 x 1440 @ 60: power-up OK, divider 0x19 -> 0xa while powered, display kept counting, 16 decode sessions.
Measured dividers on testers' cards: 1080p144 and 1440p60 both idle at 25. Still open: the qualified monitor at 120 / 144 Hz, a second
display in other modes, HDMI, three displays.

**Today.** With the main monitor at 160 Hz the video decoder (VCN) is powered inside a display bracket that was proven for exactly three
layouts (`kernel/navi48-bringup/src/amd/vcn55_pure.h`): one display; a second monitor on HDMI at 1920x1080 @ 165 Hz; a second
DisplayPort monitor on pipe 1. Kernel 0.0.998 (untested on the card at 60 Hz so far) widens the last one from "1920x1080 @ 165 Hz only" to "any mode of the second-display
engine with a pixel clock up to the proven 389.88 MHz, plane still 1920x1080". Everything else is refused ("160Hz-state-held") and video
falls back to software decode (seen as a browser tab at 60-400 % CPU).

**Done means.** Hardware decode is admitted whatever is connected: any refresh rate and resolution on the second output, HDMI as well
as DisplayPort, three displays, a main monitor that is not the ASUS XG27UCS, and the main monitor at 60 / 120 / 144 Hz as well as 160.

**What it takes (known so far).**
- The second display at another plane size (`navi48-dp2sizes`): the bracket's plane checks (1920 / 1080 / pitch 1920, viewport
  `0x04380780`) must follow the engine's geometry (`gD1Geom`), and a faster pixel clock than 389.88 MHz needs its own proof that the
  DCFCLK excursion of the VCN power-up (DID window 0x0a..0x16) does not underflow that pipe (DML prefetch / DLG at the low DCFCLK).
- HDMI on the second output: only 2080 x 1136 (`Hdmi165`) is qualified; `Hdmi60` is classified and closed, the dp2 engine's own HDMI row
  on pipe 1 is refused. The HDMI rules (`requiredKHz`, PLL3) need the same "relative to the current mode" treatment.
- The main monitor: the bracket checks its raster as 3936 x 2230 @ 160 Hz (VSTARTUP 69, DET 7 / 7) and the DP160 clock connection is
  the owner of the shared clocks. 120 / 144 Hz and other monitors need those values from the rate engine's profile instead of constants.
- Three displays: no layout exists; enable mask and DET allocation are fixed for two.
- A proof per case on the card (frame counters of every pipe across power-up, decode, power-down; no underflow, no DTO change), and
  host tests for `layout()` and the capture / held predicates (none exist for vcn55 / vcn60 except `layout_test.cpp`).

## Video decode without the CPU copies (owner, 24 Nov 2026: "VTDecoder çok işlemci yiyor")

**Done (kernel 0.0.999 - 0.1.2, Navi48VADriver 0.5.8 - 0.5.11; `archive/port-0.0.982/install/25-video-copy-free/NOTES.md`).** The decoder
writes the picture straight into AppleGVA's IOSurface: the plug-in's copy (the only CPU copy there was) is gone. VTDecoderXPCService on a
YouTube VP9 stream at 60 fps: 4K 12.5 % -> 2.9 %, 1080p 3.1 % -> 2.1 %; decode-only speed 4K H.264 192 -> 208 fps.

**Open.**
1. *The arena is small for big pools.* A cached surface has its own GART range (256 MiB arena, 1 MiB granules). A 4K 10-bit surface
   takes 26 MiB, so 9 fit; a client that cycles more surfaces sends the rest through the slot's window (page-table writes per picture,
   the 0.1.1 cost). Options: a larger GART (the page table has room up to +0xE00000 = 3.5 GiB of aperture), tighter ranges (the dummy
   tail is 2 of the 26 MiB), an LRU that keeps the hottest surfaces mapped. 4K HDR playback CPU on 0.1.2 is not measured yet.
2. *Pitches that are not a multiple of 128 samples* (960, 1080-wide VP9 with pitch 1088, ...) still take the copy: the decoder writes
   wrong pictures at such a pitch. They are small pictures; a decoder target with its own pitch plus an SDMA sub-window copy would cover them.
3. *The consumer side.* WindowServer's Metal texture of a video plane cannot bind the surface's pages linearly (the luma plane starts
   32 bytes into its page, the image alignment is 256), so every picture is uploaded into VRAM by the GPU (path (b) in
   `metal/navi48metal/Navi48TextureClass.m`). No CPU work, but a PCIe round trip per picture. Removing it means the decoder's target is VRAM
   and the plane textures bind that picture (the shadow record, `N48N_SEL_SHADOW_BIND` / `SHADOW_SEED`), with a write-back to the
   surface's pages only for CPU readers.

## Related, smaller
- **HDR video in hardware.** VP9 profile 2 (10-bit) is in kernel 0.0.998 + Navi48VADriver 0.5.7; AV1 (also used by YouTube) has no
  hardware path on macOS x86 through AppleGVA and stays software; pictures larger than 4096 x 2304 (8K) stay software.
- **10-bit HDR without NVRAM.** `rdna4-hdr` defaults to 127 (no 10-bit desktop); 255 is set by NVRAM on the owner's machine. After a
  period of use make 255 the built-in default.
- **RX 9060 XT (Navi 44)**, then the first beta: see the status above, `NAVI44_PLAN.md` and `NAVI44_NOTES.md`. Open for the card: a second
  display (1 DP + 2 HDMI boards), the busy boost, a different board model, hardware video at 4K60 in Chromium browsers.
