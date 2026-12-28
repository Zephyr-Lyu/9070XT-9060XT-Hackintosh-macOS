# Known issues

[← Back to the README](../README.md)

## 1.0.1

- **Not run on an RX 9060 XT yet:** the new doorbell layout (#37). If the desktop hangs or the driver does not start after the update,
  `sudo nvram navi48-dbalign=2` and a restart bring the old layout back.
- **Black 4K after a wake:** seen once, on one RX 9070 XT with a test build between 1.0 and 1.0.1. Wakes were fine since, but a fault seen
  once is not proven fixed by a few good wakes. If it comes back: shut the Mac down, wait ten seconds, start it, and send an RDNA4 Report.
- **Apple Photos** draws on the card only when RDNA4 Install installed the driver. A Metal bundle copied by hand is not signed for macOS's own
  applications.

## 0.10.10

- **Overclocking and undervolting can freeze the Mac.** One freeze was seen while this was tested on an RX 9070 XT: after about 18 minutes in
  Euro Truck Simulator 2 with -60 mV, -70 MHz and VRAM at 2650 MHz. Which of the values caused it is not known. The next start was at
  stock values, as intended. Go in small steps and play for a while before the next one.
- **Not run on an RX 9060 XT:** the Overclocking page and the profiles. Without the card's own limits the settings stay off.
- **Main monitor at 60 Hz:** a profile change can wait for a playing video, and clocks, voltage and watts are not read during it.
- The watt box of the power limit moves in steps of about 3 W: the driver takes whole percents.

## 0.10.0

The release notes describe the validation scope and the packaged component versions.
[0.10.0 release notes](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases/tag/v0.10.0)

- **RX 9060 XT remains experimental.** The 0.10.0 hardware checks ran on an RX 9070 XT. Earlier reports of working
  Sapphire PULSE cards do not establish the behavior of every board and display layout. In [issue #15](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/issues/15),
  a Sapphire Nitro+ user reported HDMI dark while DisplayPort was on and a 240 Hz ceiling on a 310 Hz monitor. The separate
  HDMI-B trial is outside 0.10.0; its result has not been confirmed on that user's hardware.
- **The Navi44 RADV identification patch (#16).** Since 0.10.8 it is compiled into the Vulkan driver of RDNA4 Vulkan Games, together with the
  Euro Truck Simulator 2 fix (#14). The RADV inside the Metal driver is still the older, tested binary without it.
- **GPU-written indirect dispatch arguments have a ThreadsDynamic limitation.** This case reproduced with Metal 295 and
  297. The 85/85 Metal GPU suite passed, including CPU-filled indirect arguments; the GPU-filled case has its own limit.
- **Video and sleep/wake validation is incomplete for this release.** A standalone H.264 test decoded 60 frames without
  reporting hardware acceleration. New video-session paths, RX 9060 XT and sleep/wake require further hardware checks.
- **Two IRQ fault entries remain in the boot log.** Matching entries were observed before the update.

## Earlier releases and hardware-specific reports

The entries below retain their original release and hardware context. Read the current release notes before applying an
older workaround.

- **0.1.6: `navi48-dp4k` (120 Hz and more on other 4K DisplayPort monitors) has not run on the project's test Mac.** It is off by
  default. Its author ran it on one monitor (a P275MV MAX, 4K at 170 Hz); the test Mac's monitor is the reference kind, where the
  switch does nothing. While it is active there is no system sleep (the display's own sleep works). When the monitor starts below
  4K, the driver switches it to 4K at 60 Hz during the start-up, and if that step fails nothing puts the firmware's picture back:
  the screen can stay black at every start until the switch is off. Way out: "Reset NVRAM" in the OpenCore boot menu, or safe mode
  (it ignores the switch), then `sudo nvram -d navi48-dp4k`. The 165 / 170 Hz rates of `=2` use a display clock above the one every
  other path uses and were run on one card.
- **0.1.6: not run yet with this package** on the test Mac: a long sleep, and variable refresh itself (a "Variable" mode was tried: it can be
  selected and the desktop stays up at 160 Hz, but variable refresh did not start, because the monitor's own Adaptive-Sync option
  was off). With the switch above not set, these
  were run on 11 December 2026: start-ups (160 Hz and 165 Hz); the 4K monitor at 120 Hz and at 144 Hz, and back to 160 Hz; two
  short sleeps in one start-up (15 to 20 seconds asleep each, woken with the power button), the first at 160 Hz, the second at
  144 Hz. Both monitors came back each time, with no fault in the driver's log.
- **0.1.4 only: no desktop after a wake from sleep.** With package 0.1.4 (kernel 0.1.159) the desktop did not come back after a
  wake on the test Mac (RX 9070 XT, two DisplayPort monitors) until a restart. Fixed in 0.1.5 (kernel 0.1.160): update. 0.1.3 and
  earlier do not have the fault. With 0.1.5 one sleep and wake was run on that Mac; a long sleep, more than one sleep in one boot,
  a single monitor and an RX 9060 XT were not tried with it.
- A part of a newly opened app can be missing for a moment: a shader is translated the first time it is needed and what it draws is
  left out until then (up to 0.10.5 it was drawn pink); the result is saved, so it does not come back. See [Settings guide](SETTINGS.md).
- HDR together with a variable refresh rate (0.10.6, RX 9070 XT, ASUS XG27UCS, 23 Dec 2026): slight flicker while macOS runs the monitor between 48 and
  160 Hz. On 0.10.6 choose a fixed rate: System Settings > Displays > Refresh Rate. Since 0.10.7 (kernel 0.1.188) the driver keeps the range off while macOS shows HDR on
  that display: "Variable" then runs at its fixed top rate, and the range comes back with HDR off. Both together: boot-arg `navi48-vrrhdr=1`. When HDR is turned
  on the screen can go black for a moment: the log shows the monitor dropping its hot-plug line and the driver training the link again (160 -> 60 -> 160 Hz).
- HDR stutter (up to 0.10.6; fixed in 0.10.7, Metal 302): with HDR on, the desktop and videos stuttered. macOS composites an HDR desktop into a half-float surface
  (112.5 MiB on a 4K HiDPI desktop) and tone-maps HDR video into another; both stayed in system memory, so every frame crossed PCIe and WindowServer alone took
  88 - 98 % of the GPU. They are now kept in VRAM. Off: `/private/tmp/n48m-nohdr302`. Small texture uploads of WindowServer are no longer waited for (Metal 301);
  off: `/private/tmp/n48m-wssyncup301`.
- Hardware video with ONE DisplayPort monitor that is not the reference 4K one (0.10.8, kernel 0.1.191 and 0.1.192; 60 Hz confirmed by a tester, 2560x1440 on an RX 9070 XT):
  the clock floor for the monitor's own refresh rates kept the clock owner for the whole boot, so the video engine was refused at every rate (`owner-unavailable`, reported
  with 2560x1440 at 60 Hz). It now borrows that owner, as beside a second 4K display. RX 9070 family only. The limit for such a monitor is a pixel clock of 610 MHz (2560x1440
  at 144 Hz: 604 MHz); above it video is refused (`main-not-60Hz`). 144 Hz with the video engine on has not been seen in a report yet: if the picture is disturbed while a
  video plays, boot-arg `navi48-vcnpix=533` brings the old limit back (120 Hz). Before 0.10.8: `sudo nvram navi48-foreign-clk=0`, restart, at most 120 Hz.
- Window resizing and desktop switching (0.10.0 to 0.10.7; fixed in 0.10.8, Metal 306 and 308): a window's big surface got its place in VRAM only at its second import, and
  "flattened-surface", CoreAnimation's picture of a whole desktop, was copied back to system memory about 55 times a second (5.8 GB/s at 5120x2718 half-float). Off:
  `/private/tmp/n48m-noshadow306`, `/private/tmp/n48m-noflat308`. More pictures stay in VRAM now, 3.4 GB at the peak of a long switching test; all of them together are capped at 4 GB.
- HDR video load (0.10.7, Metal 303): macOS tone-maps an HDR video layer at every composite, 160 times a second for a 60 fps video on a 160 Hz monitor. When the same
  picture is asked for again, its last result is copied in VRAM (0.24 instead of 1.34 ms at 4K). WindowServer still composites the whole desktop at the display's rate
  while an HDR video plays (SDR: at the video's rate), which is where its processor time goes; a lower refresh rate lowers both. Off: `/private/tmp/n48m-noreuse303`.
- Login screen with HDR on (up to 0.10.6; fixed in 0.10.7, Metal 304 and kernel 0.1.190): the first frames were sent as ARGB2101010 while the plane still scanned
  ARGB8888, and one of them stayed on the screen through the first rate round. A rate round with HDR on now shows black (about 2 s), as the second display does.
- HDR (0.1.1): DisplayPort monitors only; a monitor on HDMI gets no HDR switch. The second display's HDR is sent as 8 bit.
- Three displays are supported (0.1.2, RX 9070 / 9070 XT with the reference 4K monitor as the main display). The HDMI monitor is
  driven at 1920 x 1080, 60 Hz. With three displays the main display keeps its boot mode (its 120 / 144 / 160 Hz round is not run);
  pulling the HDMI cable while macOS runs is not handled (macOS keeps the display in its list), and an HDMI monitor that is off or not plugged in
  at start-up stays black when it is switched on later, until the next restart (the third display is prepared at start-up only); sleep with three displays
  works on the reference 4K main monitor since 0.10.6 (several sleeps in a row and log-outs on 22 and 23 Dec 2026). Another monitor plugged into HDMI during the
  sleep is not lit until the next restart. Old behaviour: `sudo nvram navi48-nohdmi3=1`, then restart.
- Which monitor is the main display (RX 9070 / 9070 XT): the card's firmware lights the monitor on the first occupied DisplayPort
  output at start-up, and that one is the main display. Swapping the two cables and restarting swaps the roles.
- 4K monitor as the second display at 120 / 144 / 160 Hz (0.1.4; kernel 0.1.159; one RX 9070 XT, ASUS XG27UCS beside a 1080p 165 Hz
  main monitor): only a 4K monitor whose preferred timing is 3840 x 2160 at 533.25 MHz gets these rows; any other 4K monitor stays a
  plain second display at 60 Hz. 160 and 144 Hz were run, also at a scaled drawing size and twice in one boot; 120 Hz was not tried
  in this layout. Not in this layout: real sleep (Apple menu > Sleep turns the displays off, the Mac stays awake), a main monitor on
  HDMI, a third display. Off: `sudo nvram navi48-4k2=0`, restart.
- A second DisplayPort monitor beside a main monitor other than the reference one (0.1.4): on by itself now (0.1.3: trial switches).
  At start-up the driver first raises the display clock floor (only with the power firmware version it was written for, the RX 9070 XT's 0x685000; refused elsewhere, the boot goes on),
  then lights the second monitor at its EDID preferred timing, or at 1920 x 1080, 60 Hz when the clock step was refused. Tried with ONE
  pair of monitors (1080p 165 Hz main + the 4K). Not run on an RX 9060 XT. Off: `sudo nvram navi48-foreign2=0` (main monitor alone),
  `navi48-foreign-clk=0` (no clock step), `navi48-foreign-pref=0` (1920 x 1080, 60 Hz only), restart.
- Moving the 4K main monitor to another DisplayPort output while macOS runs (0.1.4; **optional, off by default**:
  `sudo nvram navi48-mainmove=1`, restart): run on one RX 9070 XT in two directions, once with a video playing. The move needs the
  4K as the main display at 120 / 144 / 160 Hz (at 60 Hz it is refused: restart with the cable in the new output instead) and is off
  while the 4K is the second display. A video that was playing goes on in software after the move; reload the page for the card's
  decoder. Not tried: a second move in one boot, the way back to the first output, sleep after a move. A move after a wake from sleep works
  from 0.1.5 (kernel 0.1.160; with 0.1.4 the monitor stayed black on the new output until a restart): run once, in one direction. Moving BOTH monitors' cables
  one after the other failed in one try (the rate engine stopped for that boot: restart). While this work was developed the Mac froze four times when the
  cable sat in the new output and the move did not start; one cause was found and fixed (a wrong order of the clock switches), the
  move now starts half a second after the plug and did not freeze in its two last runs, but a remaining cause is not ruled out. If
  the picture does not come back within 30 seconds: restart with the cable where it is. `sudo nvram navi48-mainmove=2` also writes a
  diagnostic record (`/Library/Logs/RDNA4/n48-mainmove-box.txt`, it grows at every boot): for bug reports only.
- Role swap at start-up (NVRAM `navi48-roleswap=1`): written, never run on a card; leave it unset.
- Start-up picture of 1280 x 1024 or 1024 x 768 (up to 0.10.8; fixed in 0.10.9, kernel 0.1.194): a console that fills whole MiB put the driver's memory region on the
  firmware's cursor, the check of that layout refused, and the driver did not start (`Navi48,ApertureCheck` = mismatch, `overlaps the console` in the log). From one
  report (XFX RX 9070 XT, one start of six). The new start of the region is computed and tested for 795,000 console sizes; a start in that size has not been seen yet.
- Other makers' RX 9070 / 9070 XT boards: supported since rc5e / rc5f (power management on every board; the monitor's AUX line taken
  from the card's own route table). On a board whose AUX lines differ from its DisplayPort outputs (seen on an XFX RX 9070 XT) only
  ONE DisplayPort monitor (plus HDMI) is brought up for now. Up to 0.10.8 the HDMI monitor stayed dark there unless the DisplayPort
  monitor was the reference 4K one; 0.10.9 lights it (kernel 0.1.194; 1920 x 1080, 60 Hz; not run on such a board yet, off:
  `sudo nvram navi48-noforeignhdmi=1`). Reports from other boards are welcome (RDNA4 Report).
- RX 9060 XT (Navi 44; 0.1.9 reported without problems by a tester on 13 Dec 2026, Sapphire PULSE 16 GB): desktop with Metal, two monitors (DisplayPort + HDMI), hardware video,
  every app on its own GPU queue. The monitor's own refresh rates and hardware video at them are automatic since rc6t (75 Hz was
  proven on the tester's card with rc6q-test switches; the automatic choice has not run on an RX 9060 XT yet). Open: single frames where
  the menu bar / browser tab strip goes dark. The first time a new kind of window opened it could show a pink square for 1-1.5 s (up to 0.10.5)
  while its shader is translated (the public package ships no ready-made shader cache).
- Monitors the driver was not developed on (rc6t): the refresh rate menu lists the monitor's own rates from its EDID, and "Show all
  resolutions" lists smaller resolutions on monitors below 4K. Tested on ONE such monitor (1920 x 1080, DisplayPort, 60-165 Hz).
  A rate is listed only when the card's display clocks and the link the firmware trained carry it; rates a monitor describes only
  in a DisplayID block are read since rc6u; video at those rates is not tested. Still one rate only? Send RDNA4 Report.
  Off: `sudo nvram navi48-nomainrates=1`, restart.
- Second monitor (rc6u): "Show all resolutions" also lists smaller resolutions there (1600 x 900 and 1280 x 720 on a 1080p monitor,
  at every refresh rate; drawn smaller and scaled up by the card, the monitor's signal does not change). Tested on a 1080p
  DisplayPort monitor. On the RX 9070 XT's HDMI second output the monitor's own smaller EDID resolutions (1600 x 900, 1440 x 900,
  1280 x 1024, 1024 x 768, 800 x 600) are listed as real modes; not yet tried on screen. Off: `sudo nvram navi48-dp2nodown=1`.
- RX 9060 XT HDMI monitor refresh rates (rc6u, trial, untested on a card): `sudo nvram navi48-n44hdmirates=1`, restart; the HDMI
  monitor should then list its own rates. Remove with `sudo nvram -d navi48-n44hdmirates`. Results via RDNA4 Report, please.
- Only an HDMI monitor, no DisplayPort monitor (rc6v; confirmed by a user on a Sapphire RX 9060 XT, with one and with two HDMI
  monitors): on a card whose HDMI connector is on one of the first
  three transmitters (for example a Sapphire RX 9060 XT: DP, HDMI, HDMI) the HDMI monitor the firmware lit is the main display,
  so the desktop should have acceleration. It keeps the firmware's mode (no rate list, no smaller resolutions, HDR not tried);
  sleep and replugging it are not handled.
  Off: `sudo nvram navi48-nohdmimain=1`.
- Only an HDMI monitor on the reference RX 9070 XT (rc7h; kernel 0.1.130 + RDNA4FB 0.0.49): its HDMI is on the fourth transmitter
  (PHY D), which had no EDID line, so there was no picture and no Metal. Now, with exactly one back end lit and only that HDMI
  connector plugged, that monitor is the main display with Metal, and macOS draws the pointer (one display, no hardware cursor).
  Tested on this RX 9070 XT. Off: `sudo nvram navi48-nohdmid=1`.
- Sleep with a main monitor other than the reference monitor (rc6z, kernel 0.1.119; not run on such a monitor yet): no real sleep
  there, the displays turn off instead of a black screen after the wake (see point 3 above). `sudo nvram navi48-s3foreign=1` arms the
  old behaviour for development.
- A new multisample render target starts empty (rc6z, Metal 250): its first pass that loads or does not care read whatever its
  memory held before. Reported as faint shapes inside empty slots of the Logic Pro mixer; whether that is this fault is not
  confirmed. Off: `/private/tmp/n48m-nofreshmsaa`.
- RX 9060 XT, second monitor on HDMI: its own resolutions (rc6z; kernel 0.1.118 + Metal 249).
  On a user's card with rc6x-test the list and every size change worked; going from 3840 x 2160 straight to 3840 x 2400 left a
  broken picture, which Metal 249 is written to fix (not run on a card yet). With `sudo nvram navi48-n44hdmirates=1` the monitor that
  offered 1920 x 1080 only also lists what its EDID offers up to 3840 x 2400 at 60 Hz (for example 3840 x 2400, 2560 x 1600, 1920 x 1200) and the smaller sizes 1600 x 900 /
  1280 x 720. It starts at 1920 x 1080; choosing another size re-programs the HDMI output. Limit: sleep not handled.
  If the picture is lost: `sudo nvram navi48-nohdmisizes=1`, restart.
- RX 9060 XT, second monitor on HDMI: resolution changes that stay (rc7e; kernel 0.1.124 + Metal 252). Four faults from one
  user's reports, the first three confirmed fixed on that card:
  - the 25th change of a boot left the monitor without a signal: the firmware's command ring of the pre-OS stage was full. The
    driver now carries the ring over its end (42 changes in one boot worked). Off: `sudo nvram navi48-noringcarry=1`.
  - a scrambled picture for a second or two after a change: the start buffer is cleared to black before the size changes.
  - HiDPI sizes stayed black (backlight on), then every size: the Metal driver noticed the size change up to a second late and
    did not take the monitor again, and one answer of the kernel in that window switched the monitor off until the next login.
    In the user's log 23 of 23 changes came back within 0.3 to 2 seconds. Off: `sudo nvram navi48-norevokemark=1` (kernel),
    `/private/tmp/n48m-nomissask251` (Metal).
  - 800 x 600 and 640 x 480 stayed black: the Metal driver ignored picture surfaces below 1024 x 600. NOT run on a card yet.
    Off: `/private/tmp/n48m-nosmall252`.
- Applications refused by the driver ("declined ... not allow-listed" in the log; rc7e): the allow-list service switched itself
  off for good after one boot that went down before its desktop was confirmed, and an update did not switch it on again. From
  then on only the applications known at that time kept the card. Now such a boot is only noted, the list is applied as usual,
  and an old switch-off is lifted at the next boot and by every install. Applications in `/Volumes/<disk>/Applications` are
  found too. Reported with Logic Pro (missing playhead); whether this was the cause on that Mac is not confirmed.
- RDNA4 Report holds `windowserver/metal-scanout.txt` (rc7e): the display lines of the whole session, never cut.
- Update in place (rc7f): when the driver is already installed by RDNA4 Install, the new release's RDNA4 Install offers
  **Update**. You choose the EFI you start from (the one whose driver kext is running now is listed first and preselected), it
  shows the parts that differ, replaces only those, and asks for one restart. No RDNA4 Uninstall + second restart any more.
  Kept: the OpenCore backup of the first install, the signing key, Lilu, AMFIAnchor, RDNA4 Settings choices, application lists,
  driver NVRAM switches you set. Copies of replaced files: `/Library/Application Support/RDNA4/update-backup`. Details:
  [installer/README-INSTALL.md](../installer/README-INSTALL.md). Installs made from rc7f on also record the EFI's partition UUID
  (cloned EFIs share one volume UUID, and disk numbers change between starts).
- Metal 3 features that were still missing (rc7f; Metal 253-264, kernel 0.1.126-0.1.128): per-thread indexed resource arrays,
  barycentric coordinates, dynamic libraries, raster order groups, programmable sample positions, pull-model interpolation,
  sparse buffers and textures (residency, min-LOD clamp), primitive motion blur for ray queries, vertex amplification, buffers
  up to 2 GiB. Each has an off switch file listed in READ FIRST.
- Metal 4 machine learning and tensors (rc7f; Metal 265-268): the machine learning encoder (runs on MetalPerformanceShadersGraph),
  tensors in shaders and made inside shaders, MetalPerformancePrimitives matmul2d and convolution2d (correct, simple loops, not
  fast in rc7f; fast since rc7g). Not done: int4/fp8.
- Fast matmul2d / convolution2d (rc7g; Metal 270): vector kernels, several columns per thread. Measured on the RX 9070 XT:
  matmul2d about 500 -> 2950-3200 GFLOP/s, convolution2d about 365 -> 1640-2040 GFLOP/s (float / half). No hardware matrix path
  on macOS for this card; this is a better software kernel.
- Cooperative tensors (rc7g; Metal 270): matmul2d / convolution2d destinations (load, store, elements, coordinates, iterators),
  cooperative inputs and reduce_rows / reduce_columns (one SIMD group). Off: `/private/tmp/n48m-nocoop270`.
- Metal 4 tensors (rc7h; Metal 271): int4 / uint4 matmul2d operands and Int4 / UInt4 tensors, uint8 cooperative tensors, bfloat on
  the fast kernels (about 131 -> 1780 GFLOP/s), faster cooperative inputs and reductions. Off (4-bit tensors): `/private/tmp/n48m-noint4271`.
- Hardware video with the main monitor at 120 or 144 Hz (rc7h; kernel 0.1.129): was decoded in software at those rates; tested at
  3840 x 2160 @ 120 and @ 143.88 Hz. Still open: video after going from 160 Hz back to 60 Hz in the same boot.
- Hardware mouse pointer on both monitors (rc7i; kernel 0.1.133-0.1.137, RDNA4FB 0.0.50-0.0.54, Navi48Accel 0.0.20-0.0.22):
  WindowServer drew the pointer itself and recomposited the whole screen on every mouse move (Photoshop on a 4K HiDPI screen lagged).
  The GOP leaves CM_CONTROL.CM_BYPASS set, and on DCN 4.01 the cursor blend is inside the CM, so a hardware cursor was invisible.
  The kernel clears it on the cursor pipes (and sets it back during every 160 Hz / rate operation), the second monitor has its own
  pipe-1 cursor. Off: `sudo nvram navi48-nocmfix=1`, `sudo nvram rdna4-hwcur2=0` (main), `sudo nvram navi48-d2cur=0` (second).
- WindowServer (rc7i; Metal 273, 274): surfaces from 4 MiB are composited from their video-memory copy (opted out only while they
  change on most uses). Off: `/private/tmp/n48m-nows273`. The rc7i frame pacing (Metal 274, at most one frame per 6 ms per display)
  broke right-click menus on the desktop and in Finder and is off by default since rc7j (Metal 276); on: `/private/tmp/n48m-pace274`.
- Chrome / Edge 158 stale tiles (rc7i; Metal 275): doubled YouTube progress bar, hover previews left on screen, black page parts.
  GPU writes of applications to surfaces of 4-16 MiB did not bump the surface seed, so WindowServer's copies were never refreshed.
  Off: `/private/tmp/n48m-nobump275`.
- 10-bit desktop (rc7k; kernel 0.1.138, RDNA4FB 0.0.55, Metal 277): the RX 9070 / 9070 XT main DisplayPort monitor offers a 30-bit
  (ARGB2101010) SDR desktop. macOS does not switch to it by itself; since 0.10.6 a login agent does (`com.navi48.depth`), on every
  DisplayPort monitor that carries 10 bits, with or without HDR (`Tools/depth 24` = back and stay at 8 bit; source in `tools/depth10`). An HDMI
  monitor on its own or as the third display is driven at 8 bit; so is a second display while a Variable refresh rate is selected on it. Off: `sudo nvram rdna4-10bit=0`. The login screen also comes up in 10-bit / HDR,
  about 6 s after the login window (kernel 0.1.141; old timing: boot-arg `navi48-loginfast=0`).
- HDR picture strength (rc7k; kernel 0.1.139/0.1.140, Metal 278/279): optional file `/Users/Shared/RDNA4/hdr-vivid` holding
  "saturation gain" in percent (e.g. `110 108`; `100 100` = as macOS draws it, the default). Off: `/private/tmp/n48m-nohdrvivid278`.
- HDR on / off while a video plays (rc7k; kernel 0.1.143, 0.1.144): a powered video engine held the display, so HDR off left the
  monitor in PQ and HDR on gave a washed-out picture. The HDR packet and the colour matrix (register writes only, no link change)
  are now written while the engine holds the display. Off: boot-arg `navi48-hdryield=0` / `navi48-hdrpkt=0`.
- Photoshop at 4K (rc7k): a late pointer update froze the 4K picture (kernel 0.1.142; off: boot-arg `navi48-curgrace=0`); text
  vanished when moved on the canvas (Metal 280: aligned copies of misaligned compute buffers that the shader only reads are no longer
  written back over the dispatch's results; off: `/private/tmp/n48m-nowr280`).
- Display rotation 90 / 180 / 270 (rc7k; RDNA4FB 0.0.56, 0.0.57).
- Safari with `authenticated-root` ON (rc7l): drawing and H.264 / HEVC on the card through a second name of the drivers under the
  CoreTypes firmlink (hard links, no copy); installer + boot guard + RDNA4 Settings / Control switch + RDNA4 Report `safari.txt`.
- League of Legends picture (rc7m; Metal 285): the game builds each pipeline with reflection and keeps only the vertex attributes
  whose buffer appears as a `vertexBuffer.N` argument; ours listed none, so every attribute was dropped. Reflection now adds one
  read-only buffer argument per vertex-descriptor buffer the vertex function uses. Off: `/private/tmp/n48m-novbarg285`.
- VRR on DisplayPort (rc7n; kernel 0.1.145-0.1.150, RDNA4FB 0.0.58-0.0.59, Navi48Accel 0.0.23): DCN DRR range per OTG (main and
  second pipe), DPCD 0x107 MSA-ignore set while on, the monitor's range from its EDID / DisplayID; macOS sees "Variable" modes
  (main: RDNA4FB rows, second display: nub rows `id | 0x1000`). The 160 Hz boot proof ignores DPCD 0x007 bit 6 (it changes with the
  monitor's Adaptive-Sync option). `com.navi48.vrrrestore` (tools/vrr) puts a second display back on its saved Variable mode after
  login. Off: boot-args `navi48-vrr=0 rdna4-vrr=0`; helper off: `/private/tmp/n48-novrrrestore`.
- WindowServer queue priority (rc7n; kernel 0.1.151): NVRAM `navi48-wsprio` bit 0 = the kernel ring WindowServer uses gets
  `CP_GFX_HQD_QUEUE_PRIORITY` 15; bit 1 = application IBs marked preemptible (tested: no gain, off by default); 16 = keep every
  boot (without it the value is used once and deleted). Default 17 on RX 9070 / 9070 XT; from 0.10.8 also on
  RX 9060 XT, where its effect has not been measured yet. Off: `sudo nvram navi48-wsprio=0` and restart.
- AV1 intra block copy (0.1.0; plug-in 0.2.2): `allow_intrabc` frames were refused ("AV1 frame refused (4: intrabc)" in the
  `com.navi48.va` log), browsers then reopened the decoder and lowered the quality. The parser now passes them on (the wire flag
  and the kernel's intrabc CDFs were already there); `video/va-bridge/tests/av1_media_ibc.sh` makes the test clips.
- Card name (0.1.0; Metal 286): `-[MTLDevice name]` takes the product name from the kernel's `model` on `Navi48MetalNub`, fallback
  graphics core 12.0.0 = RX 9060 XT. Off: `/private/tmp/n48m-noname286`. Non-XT cards still show the XT name.
- Sleep on other setups (0.1.0; kernel 0.1.152 / 0.1.153), off by default: the resume can light a main monitor that is not the
  reference one in its own boot mode (`navi48-s3foreign=1`; DisplayPort, HBR2 x 4), addresses the connector the monitor is really
  on (port exchange), and asks a monitor still in standby again for up to 5 s. RX 9060 XT (tester, one DisplayPort monitor): one sleep
  per boot with `navi48-s3=1`, and three sleeps in a row in one boot with `navi48-s3=2` (each wake ~3.5 s); a second display and an
  HDMI main monitor are untested there.
- HDR on every DisplayPort monitor (0.1.1; kernel 0.1.154, RDNA4FB 0.0.60, Navi48Accel 0.0.24): CoreDisplay shows the switch when
  the EDID has an HDR static-metadata block with ST 2084, the framebuffer publishes an `IOFBTimingRange` with HDR10 and each mode
  has a twin with the same detailed timing and dynamic range HDR10. Main display: a monitor's own list gets a twin per row once
  its EDID came over AUX (RDNA4FB), and the kernel sends the HDR packet at the depth the link really runs. Second display: the
  kernel nub lists a twin per row (`N48_DM4_HDR`, id bit 0x2000) once the aux kext says it answers them (`N48_DTR_AUX_HDR`);
  Navi48Accel answers their timing and the range; the packet goes to the second link's own encoder (`dcn/navi48_dp2_hdr.inc`,
  state in the kernel property `Navi48,HDR2`), 8 bpc, and is taken down before every operation on that link. Off: `navi48-hdr2=0`.
- HDR off with an SDR notice (0.1.2; kernel 0.1.155): when macOS turns HDR off, the HDR static-metadata packet first carries
  EOTF 0 (SDR) for 2 s and only then stops, on the main display (SDP on the DisplayPort stream) and on the second display; a
  monitor that keeps its last HDR state when the packet just disappears goes back to SDR this way.
- Third display (0.1.2; kernel 0.1.156-0.1.158, desktop service): with the second DisplayPort display live, the boot HDMI stage
  (pipe 2 / OTG2 / PHY D, typed 1920 x 1080 at 60 Hz, display index 1) runs on top of it; its firmware command templates go
  through the second display engine's sender because the DAL firmware is already loaded. Three framebuffers are adopted; the
  main display's rate round is not armed in this layout (`Navi48,BootRates` says so), and the main display's HDR look is driven
  from the VRR tick then (0.1.158; not tried with three displays yet). `startup.py` accepts three displays for the boot receipt.
  Off: NVRAM `navi48-nohdmi3=1`.
- Rotation on the second display (0.1.2; Navi48Accel 0.0.25): the second display's framebuffer answers the rotation calls the
  way RDNA4FB does for the main display; while rotated the hardware pointer is off (macOS draws it). Off: NVRAM `navi48-rotate2=0`.
- A 4K monitor at "looks like 3008 x 1692" makes WindowServer draw 6016 x 3384 FP16 frames at 160 Hz (about 11 ms of GPU time per
  frame, more than the 6.25 ms a 160 Hz frame has): the desktop can stutter. The default 4K size is far lighter.
- Metal 4 queue `signalEvent` (rc7g; Metal 270): was dropped when the work took longer than 250 ms (a first pipeline compile), and the
  app waited forever; now it waits up to 30 s. Off: `/private/tmp/n48m-nosigwait270`.
- Electron / older Chromium apps: WebGL and OpenGL drew magenta (rc7f; Metal 269): their GPU process gets no user cache
  directory, and no OpenGL shader was translated. Now translated in memory. Checked with Electron 12. Off: `/private/tmp/n48m-nonoucd269`.
- Kernel 0.1.125: memory the card gave back is held 15 s and checked before macOS reuses it (up to 3 GiB for those 15 s), a check
  against a rare crash under heavy load on the test machine. Old behaviour: `sudo nvram navi48-quarnarrow=1`, restart.
- Updating keeps the choices made in RDNA4 Settings (installer from rc6z on): RDNA4 Uninstall saves the fan settings and, on
  the RX 9060 XT, the test step; the next RDNA4 Install on the same card puts them back. Before, every update set the RX 9060 XT
  back to step 4, which means software video and a 200 MHz graphics clock until the step was picked again. The first update from
  an older version still needs the step picked once (RDNA4 Settings > RX 9060 XT test step).
- Main DisplayPort monitor black at its top rate (rc6v, untested on that monitor): a rate is listed only if the link carries it at
  the firmware's colour depth or at 8 bits per colour; in the second case the stream is set to 8 bits for that rate (example: a
  2560 x 1440 144 Hz monitor the firmware started at 10 bits on HBR2 now gets 144 Hz at 8 bits). Such rates not listed:
  `sudo nvram navi48-mainnodepth=1`.
- Sleep: power-button wake only (mouse / keyboard do not wake it); RX 9060 XT: works since 0.1.0, off by default (point 3). With two monitors of the SAME size a
  wake can still leave the main monitor frozen (the frame filter cannot tell them apart yet): restart.
- AV1 is decoded on the card only with `authenticated-root` disabled (see [AV1 hardware decoding](SETTINGS.md#av1-hardware-decoding-youtube-safari-edge)); Safari's drawing, H.264 / HEVC and VP9 are on the card either way (VP9 measured on 22 Dec 2026, 4K 8-bit).
- Application allow-list: from kernel 0.1.92 it holds 1024 apps (128 before) and is filled by priority, not alphabetically:
  your own entries first, then GPU helpers, browsers, video services and RDNA4 apps, then everything else; uninstallers,
  licence tools, updaters and script applets are skipped. Your list survives RDNA4 Uninstall / Install. An app that still
  draws without the GPU (white windows, very slow UI) can be added by its process name (as in Activity Monitor):
  `sudo /usr/local/navi48/python/bin/python3 -I -B /usr/local/navi48/apps/apps2.py --allow "UAD Console"`
  (`--deny "Name"` removes one, `--status` shows what reached the driver and what was left out).
  From kernel 0.1.165 the name alone is not enough: the program must also be a system program, signed by the team of an
  installed application, or run from an installed application's folder. A program that lives somewhere the service does not
  scan needs its place as well: `... apps2.py --allow "/path/to/Folder or App.app"` (and `--allow "Name"` for its name).
  An application that is moved or renamed while it runs is refused until it is started again.
  Minecraft: the Java of Mojang's launcher (and of Legacy Launcher) is found by itself since 0.10.8; before, the
  game was drawn in software and froze unless `java` was added by hand.
  X-Plane 12 crashed at launch (`EXC_BAD_ACCESS`, address 0) when it stood in a folder the service did not search, such as
  `~/X-Plane 12`; that folder is searched now. On an older release: `... apps2.py --allow "X-Plane"`, then open it again.
- Card memory an application is told (from 0.1.7): the card's memory less the part kept for WindowServer. On a 16 GB card an
  application's GPU list shows about 13.2 GB (seen in DaVinci Resolve; 15.9 GB before). It is the amount the application can
  really take without stopping the desktop. The boot-arg `navi48-wsreserve=<MiB>` sets the part kept (1024 gives an application
  about 1 GB more), `navi48-wsreserve=0` switches the rule off; neither value was run on the test Mac.
  From 0.1.8 (kernel 0.1.167) the figure is about 13.0 GB: another 241 MiB stay for applications that hold
  little (`navi48-appkeep=0` gives them back to the largest one).
- Switching the driver off by hand (from 0.1.8, Metal 291): `sudo touch /private/tmp/n48m-off`. A file made without `sudo`
  is ignored. The same holds for `n48m-metal4`, `n48m-metal4-family`, `n48m-early`, `n48m-crc` and `n48m-hold`.
  From 0.1.4 the service gives the driver the previous boot's list as soon as it starts (`cached_list_applied` in
  `/var/log/navi48-apps.log`, 26 s after the start-up on the test Mac with 37 applications); before, an application opened in the
  first 2.5 minutes was declined and drew without the card (reported with Logic Pro: no playhead). An application opened in those
  first seconds, or one installed since the last boot, still waits for the full scan. The service asks for 4096 file descriptors and
  watches at most 1024 folders (0.1.3 could log `Too many open files` on a Mac with many applications; not reproduced on the test Mac).
- Video decoding needs the card's CPU window (BAR0) at 1 GiB: OpenCore `Booter -> Quirks -> ResizeAppleGpuBars = 10`. With `0`
  macOS gives the card only 256 MiB and AV1 / VP9 / 4K video falls back to software in every browser (a 9060 XT tester: fixed by
  0 -> 10). From rc6b RDNA4 Install sets it to 10 (shown in its plan; RDNA4 Uninstall puts the old value back). Keep
  `UEFI -> Quirks -> ResizeGpuBars = -1` and Above 4G Decoding / Resizable BAR on (or Auto) in the firmware.
- Releases so far are development builds (no project signature yet).
