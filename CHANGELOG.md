# Changelog

What changed for users in each release. Downloads and the full notes of every release (also the ones not listed
here) are on the [Releases](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/releases) page.

## 0.1.10 (2026-12-12)

Kernel 0.1.171, Metal 294 and the video decoder 0.5.13 changed; RDNA4FB 0.0.64 and everything else are the files of 0.1.9. The
package is 0.1.9 with those three components replaced; they are the files that ran on the test Mac.

- **DaVinci Resolve 21 effects no longer show a green / blue garbage frame (Metal 294).** Some of Resolve's GPU programs swap the
  two bytes of a 16-bit value (`llvm.bswap.i16`); the shader translator did not know that step, so those programs fell back to a
  placeholder that painted garbage. 760 of the 764 programs in Resolve's cache on the test Mac now translate; the 4 left store a
  float into integer-typed shared memory.
- **Hardware HEVC decode up to 8K (kernel 0.1.171, video decoder 0.5.13).** HEVC clips up to 8192 x 4352 (8-bit and 10-bit) are
  decoded on the card; until now everything over 4096 x 2304 (5K, 6K, 8K effect packs, 8K camera files) fell to the CPU. A picture
  that large goes into a buffer of the decoder's own and is copied into the application's picture in parallel bands. H.264, VP9
  and AV1 keep their limits.
- **More than four videos at once stay fast (kernel 0.1.171).** A video session beyond the fourth had no system-memory picture
  window: the CPU read each picture out of video memory (about 1 s for a 4K 10-bit picture), so an editor with more than four clips
  open could freeze. All 8 sessions now have the window; the GART space for cached pictures went from 256 MiB to what is left
  (158 MiB on the test card, one 8K picture at a time).
- **Video sessions can be seen.** When all 8 sessions are in use, a new one is refused (as before) and now logged; the live sessions
  are in the registry: `ioreg -r -c Navi48Bringup -d 1 | grep VCNSessions` (no administrator password).
- **Known limit:** DaVinci Resolve opens one decoder per clip of the timeline as soon as a project opens, more than 8 on a large
  project. The ones over 8 are decoded by the CPU; a 5K / 8K effect clip among them can stutter. See Known issues.
- **A fallback package on the same page:** `RDNA4-macOS-0.1.9-bswap.dmg` is 0.1.9 with only Metal 294 (the Resolve fix); the
  kernel driver 0.1.169 and the video decoder 0.5.12 of 0.1.9. For anyone with trouble on 0.1.10: its Update switches to it.

Run on the test Mac (RX 9070 XT 16 GB, 32 GB RAM, AMD B840 board, a 4K monitor at 160 Hz and a 1080p monitor at 165 Hz on DisplayPort) with exactly these files: a start-up with no new fault in the driver's log; hardware H.264 and HEVC encode and decode (3 x 2 x 120 frames, every frame right); hardware HEVC 10-bit decode of a 3840x1620, a 5120x2160 and a 7652x4304 clip, 60 frames each, every frame the same as the software decoder's (7652x4304: 26.8 frames per second); DaVinci Resolve 21 playback of a project with these clips. Not run: the package's own Update with the final package, sleep and wake, an RX 9060 XT.

## 0.1.9 (2026-12-12)

Kernel 0.1.169 and RDNA4FB 0.0.64 changed, pull request #13 by Zephyr-Lyu; Metal 293 and everything else are the files of 0.1.8
(as replaced on 12 Dec 2026). The package is 0.1.8 with those two components replaced; its files are byte for byte those of the
trial package that ran on the test Mac, and both drivers built from a clean copy of the release commit are the same machine code.

- **Power off and restart blank the displays cleanly (kernel 0.1.169).** Before the card is shut down, each DisplayPort stream is
  blanked at a frame boundary, its DSC / HDR packets are switched off while the monitor still listens, and the link is turned off
  (as Linux does); until now the pattern generator painted black over a live stream, and 4K DSC / HDR monitors showed two short
  flashes of garbage before going dark. When WindowServer closes, its last frames are cleared too. A setup the new sequence does
  not cover keeps the old black. Boot-arg `navi48-offblank=0` turns the new sequence off.
- **USB at Shut Down, on every board (kernel 0.1.169).** The stop of the USB controllers at power off (since 0.0.990: the four
  AMD AM5 controllers only) now covers every USB 3 (xHCI) controller: AMD, Intel chipset and Thunderbolt, add-in cards, up to 8.
  It waits up to 0.6 s for macOS to put them to sleep, wakes a sleeping one for 10 ms to clear its port wake bits, stops it and
  switches its wake signal off. For boards that power straight back on after Shut Down. On such a board a USB keyboard can no
  longer switch the PC on from Shut Down. Boot-arg `navi48-usbquiesce=0` = off.
- **Display sleep blanks the right output (RDNA4FB 0.0.64).** The display sleep blanked the first DisplayPort output's stream
  only; it now finds the output the main monitor is on. At 120 Hz and more it is no longer refused while the kernel driver holds
  the link: the stream is blanked without touching the monitor's own power state.
- **Video engine and sleep, sturdier (kernel 0.1.169).** After a failed video job whose engine stop is proven, the engine is
  recovered (at most 8 times per start-up) instead of switched off until the next restart; the other open video sessions end.
  The resume after a wake can no longer run twice; with `navi48-dp4k` the faster rates are not retried while the card draws
  more than its limit right after a wake, and HDR keeps working when such a retry ends at 60 Hz.

Run on the test Mac (RX 9070 XT 16 GB, 32 GB RAM, AMD B840 board, a 4K monitor at 160 Hz and a 1080p monitor at 165 Hz on DisplayPort, `navi48-s3=2`) with the trial package holding these files, installed by Update: a restart, start-ups with no new fault in the driver's log, hardware H.264 and HEVC encode and decode (3 x 2 x 120 frames, every frame right), WebGL 2 right, one sleep and wake (the card back after 11 s; the display was blanked on the right output going in), one Shut Down and a new start with no new fault. The author ran a 4K 170 Hz HDR DSC monitor and an Intel Z890 board.
Not run on the test Mac: a 4K DSC / HDR monitor, an Intel board, a video engine failure (the recovery path), the display's own
idle sleep, a dark wake, an RX 9060 XT.

## 0.1.8 (2026-12-12)

Kernel 0.1.168 and Metal 292 changed; RDNA4FB 0.0.63, the application service, Navi48Accel 0.0.25 and the AV1 / VP9 plug-in 0.2.2
are the files of 0.1.7. Four limits that 0.1.7's security notes listed as open, and pull requests #11 and #12 by Zephyr-Lyu with
a follow-up fix each. The package is 0.1.7 with those two components replaced; its files are byte for byte those of the trial
package that ran on the test Mac (an RX 9070 XT, 32 GB of RAM, 12 Dec 2026), and both drivers built from a clean copy of the
release commit are the same machine code. The package's own Update was not run. What was run on the card is written at each
entry. **Replaced the same day (12 Dec 2026) by a package with Metal 293**: the OpenGL fix below; nothing else in it changed.

- **OpenGL applications that crashed when they copied a frame (Metal 293).** Dubler2 crashed at launch
  (`doesNotRecognizeSelector:` in `n48b_flush_locked`). The wait OpenGL uses before it reads a frame back counted itself in a
  five-slot counter as slot 5, one past the end; the word after that counter is the queue the batch goes to, so each such
  wait moved that pointer by one byte and the next batch was sent to garbage. Present since the first release; the switch
  `n48m-nobatch` hid it because it turns that path off. The wait now counts as a wait, and no count can go past the
  counter again. On the card: a test program that draws and copies the frame into a texture 3000 times with batching on,
  every pixel right; WebGL 1 and 2 right. A tester (RX 9070 XT) ran Dubler2 2.7.2 with Logic Pro for 1.5 minutes with
  batching on: no crash, clean exit.

- **Sleep with the generic 4K DP DSC mode (kernel 0.1.168, pull request #11).** With `navi48-dp4k` the sleep was refused; it
  can now be turned on with NVRAM `navi48-s3dp4k=1` (opt-in, off by default). With that switch the card's resume waits while
  macOS wakes only in the dark (Power Nap) and runs when the display comes on. The clock rebase after the wake also takes the
  external display's floors. Follow-up fix: the dark-wake wait is for `navi48-s3dp4k` only; every other sleeping setup
  (`navi48-s3=1/2`, `navi48-s3foreign=1`) resumes the card 1 s after the wake, as in 0.1.7. And a new sleep that is called off
  after such a wake now resumes the card instead of opening it unresumed (that could leave a black screen).
  Unchanged for everybody who sleeps: HDR and variable refresh are turned off for a moment before every sleep and come back
  after it. On the card (`navi48-s3=2`, the reference monitor, no `navi48-dp4k`): one sleep, the card back after 11 s, both
  displays and the picture right. A 4K DP DSC monitor, a dark wake and a called-off sleep were not run.
- **Metal caches (Metal 292, pull request #12).** Framebuffers, render passes and descriptor sets are kept and reused instead
  of made again for every pass; kill files `n48m-nofbcache`, `n48m-nolayered`, `n48m-nozero284`, `n48m-nofreshclear` are now
  read once per process (`n48m-nobtcache236` once a second). A render pass or framebuffer that cannot be made now fails its
  command buffer. Follow-up fix: the framebuffer of a Metal 4 layered pass whose shader reads the attachment is never cached
  (its views are freed with the command buffer); today that combination is refused before it gets there, so the fix guards
  the day the refusal goes. On the card: a Metal 4 test program ran a layered pass and an attachment-reading pass 5000 times
  each, every pixel right; the two together were refused as expected. Speed was not measured.

- **Switch files (Metal 291, in 0.1.8).** `/private/tmp` is writable by every local user, and five files there did more than turn a
  feature back: `n48m-off` made the Metal driver decline in every process started afterwards, and `n48m-metal4`,
  `n48m-metal4-family`, `n48m-early` (also in `/private/var/tmp`), `n48m-crc` and `n48m-hold` turned test code on. Another user of
  the same Mac could use them against everybody. They now count only as a regular file **owned by root** (`sudo touch
  /private/tmp/n48m-off`); a file of another owner is left where it is and ignored (`n48m-off`: one log line says so). The root
  services that make `n48m-off` at start-up always made it as root. The kept Metal 4 switch
  (`/Library/GPUBundles/Navi48Metal.metal4-on`, root's) is read directly; until 290 the bundle wrote `/private/tmp/n48m-metal4`
  itself, as whichever user loaded it first. The switches that only turn something back (`n48m-no…`) are as they were.
  On the card: a `/private/tmp/n48m-off` made without `sudo` was logged as ignored by a process that loaded the bundle (that
  process was not an admitted application, so it shows the rule, not a drawing application going on); a root-made file was
  not tried with 291.
- **Shader meta (Metal 291, in 0.1.8).** The fields the ray-tracing code, the visible function tables and the Metal 4 threadgroup extra
  read from a shader's meta are checked like the others (`n48_metacheck.h`: a string where an array is read no longer raises in
  the process), and a meta the translator returns in the process goes through the same check as one read from a cache file.
  `test-metacheck.m` 89 checks; the 2,300 meta files in this Mac's caches all still pass. Not this format and not checked: the
  package a tessellation or mesh translation returns in the process.
- **Between applications (kernel 0.1.167, in 0.1.8).** One application could take everything applications may take in VRAM; the next
  one found none (its buffers continued in system memory; a video session was refused and decoded in software). The last part
  (1/64 of the VRAM the driver manages, 64..256 MiB; 241 MiB on the 16 GB test card) now stays for sessions that hold less
  than that. The largest application is told, and gets, that much less: a 16 GB card should show about 13.0 GB (13.2 GB in
  0.1.7; not looked at in an application yet). It is a courtesy, not a wall: a program that opens many sessions gets the small
  holder's part once per session. boot-arg `navi48-appkeep=<MiB>` (0 = off, 16..4096).
  On the card (`tests/live/vramfill.c`): a program asking for 15 GiB was stopped with the part still free (11.25 GiB in VRAM,
  3.75 GiB in system memory); a second one started then got its first 96 MiB in VRAM. It did not get the whole part:
  WindowServer, which no rule holds back, took most of it while the card was full. And the cost showed: a browser helper that
  held 2.2 GB was refused four 56 MiB buffers (they went to system memory) that 0.1.166 would still have placed in VRAM. The
  desktop stayed up; no fault lines beyond the usual.
- **System memory follows the RAM (kernel 0.1.167, in 0.1.8).** A VRAM request that cannot be granted continues in system memory, which
  is wired. The limits were fixed numbers chosen on a 32 GB machine: 6 GiB one application, 10 GiB all. They are now 3/16 and
  5/16 of the RAM, never above those numbers: 32 GB and more as before, 16 GB -> 3 and 5 GiB, 8 GB -> 1.5 and 2.5 GiB. The
  RAM size comes from the boot information; if it cannot be read, or with boot-arg `navi48-sysscale=0`, the fixed numbers apply.
  Not scaled: what an application imports of its own memory (4 GiB per application, inside the total).
  On the card: the test Mac has 32 GB, so its log shows the unchanged 6144 and 10240 MiB; a smaller machine was not run.

## 0.1.7 (2026-12-11)

A security release: kernel 0.1.166, RDNA4FB 0.0.63, Metal 290, the application service and the installer changed; Navi48Accel
0.0.25 and the AV1 / VP9 plug-in 0.2.2 are the files of 0.1.6. Nothing is faster. The package is 0.1.6 (the one with pull requests
#8 and #9) with those components replaced; its files are byte for byte the files of the last trial package that ran on the test
Mac, and both kernel extensions built from a fresh clone of the release commit are the same machine code. The package's own
Update was not run. Adobe AMD Fix on the release page is 1.2 (the hardened `mklpatch.py` below; 1.1 holds the old one). The
entries below are in the order the work was done; each says what was run with the build it describes.

**Hardening after a review of the whole project** (kernel 0.1.162, RDNA4FB 0.0.63, Metal 287).
Run on the test Mac (RX 9070 XT) as a trial package: installed with Update, one start-up, 160 Hz and 165 Hz, no new fault line in
the driver's log, no shader drawn as a fallback. The planted files and the half-way install themselves were exercised only by the
host tests, not on the card; sleep, games and video were not run with this build. **Display:** a FIFO or link planted at a switch-file path (`/private/tmp/n48m-crc`,
`n48m-hold`, `/Users/Shared/RDNA4/hdr-vivid`) made WindowServer wait for ever and stopped the picture; these files are now opened
without waiting and only when they are regular files. WindowServer's pipeline cache and the shared shader cache in
`/private/var/tmp` are used only when they belong to the right user. **Kernel:** a "clear this range" request over an empty range
could hold the driver's lock for tens of millions of steps; missing page tables are now skipped whole. **Installer:** an install
that stops half way puts `config.plist` back by itself and says so (before, the dialog said nothing had changed while the
half-installed driver stayed in the boot config); the copy of `config.plist` is made before anything else; a kext is swapped on
the EFI only after its new copy is complete; Uninstall keeps the `config.plist` you had beside the restored one; a package without
its file list, or with an application the list does not name, is refused. **Services:** the encoder key file counts only when root
made it. **Checks:** the RDNA4FB host tests (12 files that no runner ran; one was out of date) now run with `make test`; CI builds
both kernel extensions; `make lint` fails when a kext's source changed since the last release but its version did not.
What is still open is listed in [SECURITY.md](SECURITY.md).

**Windows of different applications are walled off on the card** (kernel 0.1.164, Metal 289). The copy of a big window surface
that the driver keeps in the card's memory was shared by the surface's number and size alone; a program with access to the card
that guessed them could read or change another application's window pixels. Each copy now has a random token that only processes
holding the surface can read, and the kernel shares the copy only with that token. Run on the test Mac as a trial package
(one start-up, 160 Hz and 165 Hz, about a quarter of an hour): WindowServer attached more than 4,000 times to copies it or an
application had made, no call failed, and the same held after one sleep and wake, a 4K video in a browser with the card's
decoder, Chess and a document in Photoshop. `kernel/navi48-bringup/tests/live/run-shadowprobe.sh` is the attack on the card
itself: a second process that knows a surface's number and size but was never given the surface is answered "none" for the
call older kernels accepted, for the token flag without a token and for six wrong tokens, and macOS refuses it the surface;
the same call with the right token attaches. It passed before and after the sleep. Not tried: a long session, a 3D game
other than Chess, Premiere Pro.

**Four smaller holes closed** (Metal 290; kernel unchanged). Run on the test Mac as a trial package: installed with Update, where
the disk service's log shows the three EFI partitions mounted and each one unmounted again (the two without OpenCore at once, the
chosen one when the update ended); then one start-up with Metal 290: 160 Hz and 165 Hz, 244 pipelines built from the shader
cache with no meta refused and no reflection error, no failed call. Not run: the Adobe service (not installed on that Mac), an
Uninstall, a planted link or a broken shader file outside the host tests, sleep, games and video with this build.
**Adobe AMD Fix:** its service runs as root inside `/Applications/Adobe*`, folders an ordinary user can write. It used to copy,
sign, re-own and swap files by path, so a link put in the right place at the right moment could make root change the owner of,
or write into, another file. Every step now goes through a folder and a file that were opened without following a link and
checked (regular file, one name, sane size); the copy is patched and signed in a folder only root can enter; owner and mode go
on through the open file. A library behind a link is left alone and named in the log. **Uninstall:** games switched by RDNA4
Vulkan Games were put back by a root process that took the game's path from a note in the user's folder; a note naming another
application would have had that application replaced. The restore now runs with the rights of the note's owner; a note that is
a link, belongs to root, or holds `..` is left alone. **Installer:** to find OpenCore the installer mounts every EFI partition and
left them mounted; a mounted EFI has no file owners, so any program could change what the Mac starts from. EFIs the installer
mounted are unmounted again: the ones not chosen when the plan is shown, the chosen one when install, update or uninstall ends,
and on Cancel. An EFI that was mounted before is left as it was. **Metal:** the code that reads a translated shader's SPIR-V and
its `.meta.json` trusted both. A cut-short instruction was read past the end of the module (confirmed with the address
sanitizer on the old code), an id outside the table indexed outside it, a type containing itself never ended, and a string
where the reader expected a dictionary raised an exception in the process (WindowServer included). Both are now checked before
use; `test-spvrefl.c` (97 checks, 30,000 random modules under the sanitizers) and `test-metacheck.m` (47 checks) hold that, and
the 410 real meta files in this Mac's shader cache all still pass. Not covered: the readers of the ray-tracing, visible
function table and Metal 4 extras, which take their meta straight from the translator in the same process.
`installer/build-release.sh --applet` compiles an installer app again from its source (until now a change in
`installer/apps/*.applescript` never reached a package: the apps were copied from the previous release).

**Applications are admitted for what they are, and cannot take WindowServer's memory** (kernel 0.1.165 and 0.1.166; the allow-list
service `apps2.py`). **Identity:** the list of applications that may use the card was a list of names, so a program built
under the name "Chess" was let in. A listed name is now admitted only for a program of the system volume with that file name,
a program signed by the developer team of an installed application, or a program running from the folder of an installed
application without a team; the service sends these "pins" to the kernel by itself and keeps them in step with what is
installed. New: `apps2.py --ident on|off|strict`, `apps2.py --allow /path/to/App.app` (a place pinned by hand, for a program the
discovery does not find), boot-arg `navi48-appident=0`. An application session can now be used only by the process that opened
it. **Memory:** applications leave WindowServer a floor of card memory (16 GB card: about 2 GiB, 8 GB: 1 GiB) and a part of the
CPU-visible pool; all applications' page tables together have a cap; a request past the floor continues in system memory.
Boot-arg `navi48-wsreserve=<MiB>` sets the floor, `0` switches it off. Run on the test Mac (RX 9070 XT) as a trial package:
one start-up, 160 Hz and 165 Hz, the check armed half a minute after the start with 20 pins, every running application admitted
(by team: Edge, Claude, KeePassXC, WireGuard; by folder: two unsigned applications; as system programs: Safari's GPU process,
the video decoder and encoder, Chess); a test program built as "Chess" refused with the log line that names the reason; a test
application asking for 15 GiB got 13 GiB of VRAM and 2 GiB of system memory while WindowServer opened a new window without a
refused or failed call, and the kernel took everything back when it quit
(`kernel/navi48-bringup/tests/live/vramfill.c`); one sleep and wake; a 4K video in a browser decoded by the card; Photoshop
opened. Not run: a 3D game,
`--ident off` and `strict`, a program opened before the check is armed, a Mac with AMFI off, and a card with a small memory
window (RX 9060 XT with a 256 MiB BAR), where a 4K video session may now be refused and decoded in software sooner than before.
**Kernel 0.1.166** loosens one figure of the memory rule after that trial: 0.1.165 kept an eighth of the CPU-visible pool (121 MiB of
968) back from applications, but on the test Mac that pool runs at 80 to 120 MiB free in ordinary use, so with a browser, Photoshop
and a 4K video open one video session was refused and decoded in software, and two small buffers went to system memory. The keep
is now the last 1/32 of the pool (30 MiB there), and a refused video session's log line names the rule that refused it. Run as
a trial package after one restart: Photoshop and a 4K VP9 video together, the video decoded by the card (2873 frames, 0 errors), no
refusal by the rule. The pool was 578 MiB free in that run, so the low-pool case itself was shown by the host test, not on the card.
**If an application you use stops drawing with the card** after this update (a listed program run from a place the discovery does
not scan), `/var/log/navi48-apps.log` and the driver's log name it; pin its place with `--allow /path`. What this does and does
not protect against is in [SECURITY.md](SECURITY.md).

## 0.1.6 (2026-12-11)

**A smoother mouse pointer on the 4K monitor at high refresh rates, and an optional switch for other 4K DisplayPort monitors**
(kernel 0.1.161, RDNA4FB 0.0.62; everything else is 0.1.5's). Both changes were written by
[Zephyr-Lyu](https://github.com/Zephyr-Lyu) (pull requests [#7](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/pull/7)
and [#6](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/pull/6)). **The pointer:** on the 4K monitor at 120 / 144 / 160
Hz the pointer could move in visible steps. While it moves, the driver now reads its position every 2 ms (every 8 ms again once it
has rested for 100 ms), places it with the pixel clock of the rate that is live, writes a new pointer picture in one pass, and lets
the card cut the pointer where the two halves of the 4K picture meet in the middle of the screen. On the test Mac at 160 Hz the
pointer moved without stutter. **Other 4K monitors (optional, off by default, RX 9070 / 9070 XT):** `sudo nvram navi48-dp4k=1`, then
a restart, lists 120 Hz and more on a 4K DisplayPort monitor with DSC that is not of the reference kind; `=2` adds the rates that
need a higher display clock (165 / 170 Hz). The driver reads the monitor's timings from its EDID, checks what the monitor says about
DSC, and runs the rates through the engine the reference monitor uses. A monitor that the firmware starts below 4K is switched to 4K
at 60 Hz during the start-up. Its author ran it on one monitor (a P275MV MAX, 4K at 170 Hz). **It has not run on the project's test
Mac**: that Mac's monitor is the reference kind, where the switch does nothing. Limits: no system sleep while it is active; if the
switch to 4K at the start-up fails, the screen can stay black at every start until the switch is off ("Reset NVRAM" in the OpenCore
boot menu, or safe mode, which ignores the switch; then `sudo nvram -d navi48-dp4k`). Run on the test Mac (RX 9070 XT, the 4K main
monitor and a 1080p 165 Hz second monitor, both on DisplayPort) with this package and the switch not set: installed with Update, one
start-up, 160 Hz and 165 Hz, no fault in the driver's log. Added after the release, same day: the 4K monitor at 120 Hz and 144 Hz, and two short sleeps in one
start-up (15 to 20 seconds each, woken with the power button; the second at 144 Hz): both monitors came back each time, no fault in
the log. A "Variable" mode was tried too: it can be selected and the desktop stays up at 160 Hz, but variable refresh itself did not
start, because the monitor's own Adaptive-Sync option was off. Not tried with it: a long sleep, a single monitor, an RX 9060 XT. **Update:** RDNA4 Install -> Update, restart once. The kernel driver (the one in the EFI folder) and
RDNA4FB change; macOS may ask once more to allow RDNA4FB (System Settings -> Privacy & Security): allow it before the restart.

**Türkçe:** **4K monitörde yüksek yenileme hızlarında daha akıcı fare imleci ve başka 4K DisplayPort monitörler için isteğe bağlı
bir anahtar** (kernel 0.1.161, RDNA4FB 0.0.62; gerisi 0.1.5 ile aynı). İki değişikliği de
[Zephyr-Lyu](https://github.com/Zephyr-Lyu) yazdı (pull request
[#7](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/pull/7) ve
[#6](https://github.com/ekremx25/9070XT-9060XT-Hackintosh-macOS/pull/6)). **İmleç:** 4K monitörde 120 / 144 / 160 Hz'de imleç gözle
görülür adımlarla hareket edebiliyordu. Sürücü artık imleç hareket ederken konumunu 2 ms'de bir okuyor (imleç 100 ms durunca yine 8
ms'de bir), imleci o an çalışan hızın piksel saatine göre yerleştiriyor, yeni imleç resmini tek seferde yazıyor ve 4K görüntünün iki
yarısının ekranın ortasında birleştiği yerde imleci kartın kendisine kestiriyor. Deneme Mac'inde 160 Hz'de imleç takılmadan hareket
etti. **Başka 4K monitörler (isteğe bağlı, varsayılan olarak kapalı, RX 9070 / 9070 XT):** `sudo nvram navi48-dp4k=1`, ardından
yeniden başlatma; referans türünden olmayan, DSC'li bir 4K DisplayPort monitörde 120 Hz ve üstünü listeler. `=2`, daha yüksek ekran
saati isteyen hızları da ekler (165 / 170 Hz). Sürücü monitörün zamanlamalarını EDID'inden okur, monitörün DSC için bildirdiklerini
denetler ve hızları referans monitörün kullandığı motordan geçirir. Ürün yazılımının 4K'nın altında başlattığı bir monitör açılışta
60 Hz'de 4K'ya geçirilir. Yazarı bunu tek bir monitörde çalıştırdı (P275MV MAX, 170 Hz'de 4K). **Projenin deneme Mac'inde
çalıştırılmadı:** o Mac'in monitörü referans türünden, anahtar orada hiçbir şey yapmıyor. Sınırlar: etkinken sistem uykusu yok;
açılıştaki 4K'ya geçiş başarısız olursa ekran, anahtar kapatılana kadar her açılışta siyah kalabilir (OpenCore açılış menüsünde
"Reset NVRAM" ya da anahtarı yok sayan güvenli kip; ardından `sudo nvram -d navi48-dp4k`). Deneme Mac'inde (RX 9070 XT, 4K ana
monitör ve 1080p 165 Hz ikinci monitör, ikisi de DisplayPort) bu paketle, anahtar ayarlı değilken: Update ile kuruldu, bir açılış,
160 Hz ve 165 Hz, sürücü kaydında hata yok. Yayından sonra, aynı gün eklendi: 4K monitör 120 Hz ve 144 Hz'de, ve bir açılışta iki kısa uyku
(her biri 15-20 saniye, güç düğmesiyle uyandırıldı; ikincisi 144 Hz'deyken): iki monitör her seferinde geri geldi, kayıtta hata yok.
Bir "Variable" kipi de denendi: seçilebiliyor ve masaüstü 160 Hz'de ayakta kalıyor, ama değişken yenilemenin kendisi başlamadı, çünkü
monitörün kendi Adaptive-Sync seçeneği kapalıydı. Bu paketle denenmedi: uzun uyku, tek monitör, RX 9060 XT. **Güncelleme:** RDNA4 Install -> Update, bir kez yeniden başlatın. Kernel sürücüsü (EFI klasöründeki) ve RDNA4FB değişiyor;
macOS RDNA4FB için bir kez daha izin isteyebilir (Sistem Ayarları -> Gizlilik ve Güvenlik): yeniden başlatmadan önce izin verin.

## 0.1.5 (2026-12-10)

**The desktop comes back after sleep again: a fault of 0.1.4 is fixed** (kernel 0.1.160; everything else is 0.1.4's). **If you
installed 0.1.4, update.** With 0.1.4 the desktop did not come back after a wake from sleep on the test Mac (RX 9070 XT, the 4K main
monitor at 160 Hz and a 1080p 165 Hz second monitor, both on DisplayPort); only a restart brought it back. 0.1.3 and earlier do not
have the fault. Cause: a step that 0.1.4's kernel added for the start-up with the 4K as the second display (it clears one bit,
HUBP_TTU_DISABLE, on the display pipes that are not in use) also ran in every wake. After it the card's power firmware gave no
answer to the driver's first request after the wake, and the driver then refused every change of the main monitor's rate, about
once a second. The step now runs only in the start-up it was written for. Why the power firmware goes silent is not known; what is
known is the comparison on that Mac: 0.1.3's kernel woke, 0.1.4's did not, and this one wakes with only that step changed. The step
is in the wake path of every card, so it ran wherever real sleep is on; whether a single monitor or an RX 9060 XT was hit is not
known. **Moving the 4K main monitor after a wake** (the optional `navi48-mainmove=1` of 0.1.4): the monitor stayed black on the new
DisplayPort output until a restart. The card's firmware prepares the link settings of every output at start-up, and after a wake
only the output in use gets them back; the move now checks the new output's settings and writes the missing ones before it brings
the link up. Run on that Mac with this kernel: one sleep and wake (both monitors back at 160 Hz and 165 Hz; the driver's resume took
about 11 seconds, as with 0.1.3's kernel), then one move of the 4K main monitor to another output (160 Hz there). Not tried: a long
sleep, more than one sleep in one boot, a single monitor, an RX 9060 XT. **Update:** RDNA4 Install -> Update, restart once. From
0.1.4 only the kernel driver changes (the one in the EFI folder); the two drivers macOS asks to allow are the same files as in 0.1.4.

**Türkçe:** **Uykudan sonra masaüstü yine geliyor: 0.1.4'ün bir hatası düzeltildi** (kernel 0.1.160; gerisi 0.1.4 ile aynı).
**0.1.4 kurduysanız güncelleyin.** 0.1.4 ile deneme Mac'inde (RX 9070 XT, 160 Hz'de 4K ana monitör ve 1080p 165 Hz ikinci monitör,
ikisi de DisplayPort) uykudan uyanınca masaüstü geri gelmiyordu; yalnızca yeniden başlatmak getiriyordu. 0.1.3 ve öncesinde bu hata
yok. Neden: 0.1.4'ün kernel sürücüsüne, 4K'nın ikinci ekran olduğu açılış için eklenen bir adım (kullanılmayan görüntü hatlarında tek
bir biti, HUBP_TTU_DISABLE'ı temizler) her uyanmada da çalışıyordu. Ondan sonra kartın güç yazılımı, sürücünün uyanma sonrasındaki
ilk isteğine yanıt vermiyor, sürücü de ana monitörün her hız değişimini, saniyede yaklaşık bir kez, reddediyordu. Adım artık yalnızca
yazıldığı açılışta çalışıyor. Güç yazılımının neden sustuğu bilinmiyor; bilinen, o Mac'teki karşılaştırma: 0.1.3'ün kernel'i uyandı,
0.1.4'ünki uyanmadı, bu sürüm yalnızca o adım değiştirilerek uyanıyor. Adım her kartın uyanma yolunda, yani gerçek uykunun açık
olduğu her yerde çalışıyordu; tek monitörlü bir kurulumun ya da bir RX 9060 XT'nin etkilenip etkilenmediği bilinmiyor. **Uyanmadan
sonra 4K ana monitörü taşımak** (0.1.4'ün isteğe bağlı `navi48-mainmove=1` özelliği): monitör yeni DisplayPort çıkışında yeniden
başlatana kadar siyah kalıyordu. Kartın ürün yazılımı her çıkışın bağlantı ayarlarını açılışta hazırlar; uyanmadan sonra bunlar
yalnızca kullanılan çıkışa geri yazılır. Taşıma artık bağlantıyı kurmadan önce yeni çıkışın ayarlarını denetliyor ve eksik olanları
yazıyor. O Mac'te bu kernel ile çalıştırıldı: bir uyku ve uyanma (iki monitör de 160 Hz ve 165 Hz'de geri geldi; sürücünün uyanması,
0.1.3'ün kernel'indeki gibi, yaklaşık 11 saniye sürdü), ardından 4K ana monitörün başka bir çıkışa bir kez taşınması (orada 160 Hz).
Denenmedi: uzun uyku, bir açılışta birden fazla uyku, tek monitör, RX 9060 XT. **Güncelleme:** RDNA4 Install -> Update, bir kez
yeniden başlatın. 0.1.4'ten yalnızca kernel sürücüsü değişiyor (EFI klasöründeki); macOS'un izin istediği iki sürücü 0.1.4'tekiyle
aynı dosyalar.

## 0.1.4 (2026-12-10)

**The 4K monitor keeps 120 / 144 / 160 Hz as the second display, a second DisplayPort monitor comes up beside any main monitor, and
cables can be moved while macOS runs** (RX 9070 / 9070 XT; kernel 0.1.159, RDNA4FB 0.0.61, application service). The card's firmware
makes the monitor on the first occupied DisplayPort output the main display. When that is another monitor, a 4K monitor of the
reference kind (preferred timing 3840 x 2160 at 533.25 MHz, for example the ASUS XG27UCS) on a later output now lists 120 / 144 / 160 Hz
there too, at every drawing size (0.1.3: 60 Hz); the rows come from the monitor's own EDID range. A second DisplayPort monitor beside a
main monitor other than the reference one comes up by itself, at its preferred timing (0.1.3 needed trial switches). Off:
`sudo nvram navi48-4k2=0` (the 4K stays at 60 Hz there) or `sudo nvram navi48-foreign2=0` (the main monitor alone, as in 0.1.3), then
restart. Real sleep is not available while the 4K is the second display. **Moving cables:** the second monitor can be moved to another
DisplayPort output while a video plays (before, a hardware-decoded video could leave every display change refused until a restart);
the 4K monitor unplugged and plugged into the same output comes back at its rate. **Optional, off by default:** moving the 4K **main**
monitor to another DisplayPort output while macOS runs: `sudo nvram navi48-mainmove=1`, restart; the picture is back at 160 Hz on the
new output about 9 seconds after the plug (off again: `sudo nvram -d navi48-mainmove`). Also: the 4K's rate change as the second display
shows the last frame instead of black (off: boot-arg `navi48-d2freeze=0`) and the second display starts black instead of colour bars.
**Applications opened right after the start-up get the card** (a 0.1.3 report: Logic Pro opened in the first 2.5 minutes had no
playhead): the application service gives the driver the previous boot's allow-list as soon as it starts (26 seconds after the start-up
on the test Mac; the full scan follows as before), and it no longer runs out of file descriptors on a Mac with many applications. Tested on one RX 9070 XT with an ASUS XG27UCS and a
1080p 165 Hz monitor; limits and what was not tried: [Known issues](docs/KNOWN_ISSUES.md).

**Türkçe:** **4K monitör ikinci ekranken de 120 / 144 / 160 Hz, her ana monitörün yanında ikinci DisplayPort monitör ve bilgisayar
çalışırken kablo değişimi** (RX 9070 / 9070 XT; kernel 0.1.159, RDNA4FB 0.0.61, uygulama hizmeti). Kartın ürün yazılımı, dolu olan ilk
DisplayPort çıkışındaki monitörü ana ekran yapar. O başka bir monitörse, sonraki bir çıkıştaki referans türü 4K monitör (tercihli
zamanlaması 3840 x 2160, 533,25 MHz; örnek: ASUS XG27UCS) artık orada da, her çizim boyutunda 120 / 144 / 160 Hz listeler (0.1.3: 60 Hz);
satırlar monitörün kendi EDID aralığından gelir. Referans monitör dışındaki bir ana monitörün yanındaki ikinci DisplayPort monitör
kendiliğinden, tercihli zamanlamasıyla açılır (0.1.3'te deneme anahtarları gerekiyordu). Kapatmak: `sudo nvram navi48-4k2=0` (4K orada
60 Hz'de kalır) ya da `sudo nvram navi48-foreign2=0` (0.1.3'teki gibi yalnız ana monitör), sonra yeniden başlatın. 4K ikinci ekranken
gerçek uyku yoktur. **Kablo değişimi:** ikinci monitör, video oynarken de başka bir DisplayPort çıkışına taşınabilir (önceden kartta
çözülen bir video, yeniden başlatana kadar her ekran değişikliğinin reddedilmesine yol açabiliyordu); 4K monitör çıkarılıp aynı çıkışa
takılınca hızına geri döner. **İsteğe bağlı, varsayılan kapalı:** 4K **ana** monitörü bilgisayar çalışırken başka bir DisplayPort
çıkışına taşımak: `sudo nvram navi48-mainmove=1`, yeniden başlatın; kablo takıldıktan yaklaşık 9 saniye sonra görüntü yeni çıkışta
160 Hz'de geri gelir (kapatmak: `sudo nvram -d navi48-mainmove`). Ayrıca: 4K ikinci ekranken hız değişiminde siyah yerine son kare
görünür (kapatmak: boot-arg `navi48-d2freeze=0`), ikinci ekran renk şeritleri yerine siyah açılır. **Açılıştan hemen sonra açılan
uygulamalar ekran kartını alır** (bir 0.1.3 bildirimi: ilk 2,5 dakikada açılan Logic Pro'da oynatma çizgisi yoktu): uygulama hizmeti,
başlar başlamaz önceki açılışın izin listesini sürücüye verir (deneme Mac'inde açılıştan 26 saniye sonra; tam tarama eskisi gibi
arkadan gelir) ve çok uygulamalı bir Mac'te artık dosya tanıtıcısı tükenmez. Bir RX 9070 XT'de ASUS XG27UCS ve 1080p 165 Hz monitörle denendi; sınırlar ve denenmeyenler:
[Bilinen sorunlar](docs/KNOWN_ISSUES.md).

## 0.1.3 (2026-12-09)

**The same driver, rebuilt from reorganised sources**: nothing on screen changes. The kernel driver (0.1.158) and the Metal
driver (286) are built from sources split into smaller files (4 and 21); compared with 0.1.2 they have the same classes, methods,
symbols and data. The Metal debug **recording** switches (frame dump, pixel probe, pass timing, command-buffer log, shader dump) now
need a switch file made by root (`sudo touch`); switches that turn a feature off work as before. The installer refuses to write
to the system volume when its mount point is missing. Every host test runs again (`make test`); the card test suite is in `tests/card`, the old `port-0.0.982` folder in `archive/`.

**Türkçe:** **Aynı sürücü, yeniden düzenlenmiş kaynaklardan derlendi**: ekranda bir şey değişmez. Kernel sürücüsü (0.1.158) ve
Metal sürücüsü (286) küçük dosyalara bölünmüş kaynaklardan derlendi (4 ve 21); 0.1.2 ile karşılaştırıldığında sınıflar,
metotlar, adlar ve veriler aynı. Metal **kayıt** anahtarları (kare kaydı, piksel ölçümü, geçiş süresi, komut günlüğü, shader dökümü) artık root'un
oluşturduğu bir dosya ister (`sudo touch`); bir özelliği kapatan anahtarlar eskisi gibi çalışır. Kurulum programı, sistem biriminin
bağlama noktası yoksa sisteme yazmaz. Bütün testler yeniden çalışıyor (`make test`); kart testleri `tests/card`, eski `port-0.0.982` klasörü `archive/` altında.

## 0.1.2 (2026-12-08)

**HDR off really returns the monitor to SDR** (the driver tells the monitor "SDR" for 2 seconds before the HDR packet stops; some monitors stayed in their HDR look with odd contrast), a **third display** on the RX 9070 / 9070 XT (main + second monitor on DisplayPort + a monitor on HDMI: three displays are supported; the HDMI monitor is driven at 1920 x 1080, 60 Hz, and with three displays the main display keeps its boot mode; old behaviour: `sudo nvram navi48-nohdmi3=1`) and **rotation for the second display**. Kernel 0.1.158, Navi48Accel 0.0.25. Already on 0.1.1 / 0.1.0: RDNA4 Install -> Update, restart once.

**Türkçe:** **HDR kapatılınca monitör gerçekten SDR'ye döner** (sürücü, HDR paketi durmadan önce 2 saniye boyunca monitöre "SDR" bildirir; bazı monitörler tuhaf kontrastla HDR görünümünde kalıyordu), RX 9070 / 9070 XT'de **üçüncü ekran** (DisplayPort'ta ana + ikinci monitör + HDMI'da bir monitör: üç ekran desteklenir; HDMI monitör 1920 x 1080, 60 Hz ile sürülür, üç ekranda ana ekran açılıştaki modunda kalır; eski davranış: `sudo nvram navi48-nohdmi3=1`) ve **ikinci ekranda döndürme**. Çekirdek 0.1.158, Navi48Accel 0.0.25. 0.1.1 / 0.1.0 kuruluysa: RDNA4 Install -> Update, bir kez yeniden başlatın.

## 0.1.1 (2026-12-08)

**HDR on every DisplayPort monitor that offers it**, not only on the reference 4K monitor: the **second display** gets its own High Dynamic Range switch (checked on an RX 9070 XT with a DisplayHDR 400 monitor), and **any main monitor** on DisplayPort gets HDR10 modes on its own rate list. The monitor's EDID must announce HDR10; HDMI monitors: not yet. Kernel 0.1.154, RDNA4FB 0.0.60, Navi48Accel 0.0.24. Already on 0.1.0: RDNA4 Install -> Update, restart once.

**Türkçe:** **HDR'yi sunan her DisplayPort monitörde HDR**, yalnızca referans 4K monitörde değil: **ikinci ekran** kendi Yüksek Dinamik Aralık anahtarını alır (RX 9070 XT'de DisplayHDR 400 bir monitörle denendi), DisplayPort'taki **her ana monitör** kendi hız listesinde HDR10 kiplerini alır. Monitörün EDID'i HDR10 bildirmeli; HDMI monitörler: henüz yok. Çekirdek 0.1.154, RDNA4FB 0.0.60, Navi48Accel 0.0.24. 0.1.0 kuruluysa: RDNA4 Install -> Update, bir kez yeniden başlatın.

## 0.1.0 (2026-12-08)

(the first release without "rc") **YouTube / browser AV1 video that stuttered or dropped to 480p** is fixed (plug-in 0.2.2 decodes AV1 "intra block copy" pictures instead of refusing them). **The card's real name in Metal** (an RX 9060 XT no longer shows as "RX 9070 XT", Metal 286). The aerial wallpaper / screen saver gets the card. **RX 9060 XT sleep problems fixed:** real sleep and wake work on an RX 9060 XT (tester: three sleeps in a row in one boot, each wake ~3.5 s; kernel 0.1.152 / 0.1.153). Off by default; turn it on with `sudo nvram navi48-s3=2 navi48-s3foreign=1` and restart (`navi48-s3=1` = one boot only). Also an opt-in for an RX 9070 / 9070 XT whose main monitor is not the reference 4K one (`sudo nvram navi48-s3foreign=1`). Details: READ FIRST on the DMG.

**Türkçe:** ("rc" olmayan ilk sürüm) **YouTube / tarayıcıda takılan ya da 480p'ye düşen AV1 video** düzeldi (eklenti 0.2.2, AV1 "intra block copy" karelerini reddetmek yerine kartta çözer). **Metal'de kartın gerçek adı** (RX 9060 XT artık "RX 9070 XT" görünmez, Metal 286). Hareketli duvar kâğıdı / ekran koruyucu kartı kullanır. **RX 9060 XT uyku sorunları giderildi:** RX 9060 XT gerçek uykuya girip uyanıyor (test: aynı açılışta art arda 3 uyku, her uyanış ~3,5 sn; çekirdek 0.1.152 / 0.1.153). Varsayılan kapalı; açmak için `sudo nvram navi48-s3=2 navi48-s3foreign=1` yazıp yeniden başlatın (`navi48-s3=1` = yalnızca bir açılış). Ayrıca ana monitörü referans 4K olmayan RX 9070 / 9070 XT için isteğe bağlı anahtar (`sudo nvram navi48-s3foreign=1`). Ayrıntı: DMG'deki READ FIRST.

## 0.1.0-rc7n (2026-12-07)

**Variable refresh rate (VRR / Adaptive-Sync / FreeSync)** on every DisplayPort monitor that offers it, main and second display, detected from the monitor itself: turn Adaptive-Sync on in the monitor's menu, then System Settings > Displays > Refresh Rate > "Variable (48-160 Hertz)". **WindowServer first:** the desktop's GPU work has the top queue priority, so a busy game keeps it waiting less (worst wait 104 -> 40 ms). Kernel 0.1.151, RDNA4FB 0.0.59, Navi48Accel 0.0.23. HDMI VRR: not yet.

**Türkçe:** **Değişken yenileme hızı (VRR / Adaptive-Sync / FreeSync)**: destekleyen her DisplayPort monitörde, ana ve ikinci ekranda, monitörden kendisi algılanır: monitörün menüsünde Adaptive-Sync'i açın, sonra Sistem Ayarları > Ekranlar > Yenileme hızı > "Değişken (48-160 Hertz)". **Önce WindowServer:** masaüstünün GPU işi en yüksek kuyruk önceliğinde, ağır bir oyun onu daha az bekletir (en kötü bekleme 104 -> 40 ms). HDMI'da VRR henüz yok.

## 0.1.0-rc7m (2026-12-07)

**League of Legends draws correctly** (Metal 285): pipeline reflection now lists the vertex-descriptor buffers (`vertexBuffer.N`) as Apple's driver does, so the game no longer switches its vertex inputs off. Off: `/private/tmp/n48m-novbarg285`.

**Türkçe:** **League of Legends doğru çiziliyor** (Metal 285): oyun, Metal'in yansıma (reflection) yanıtında olmayan köşe girdilerini kapatıyordu; artık `vertexBuffer.N` girdileri Apple sürücüsündeki gibi listeleniyor. Kapatmak: `/private/tmp/n48m-novbarg285`.

## 0.1.0-rc7l (2026-12-06)

**Safari uses the card with `authenticated-root` ON**: drawing and H.264 / HEVC decoding work on a sealed system (no Recovery step, no snapshot). Only AV1 / VP9 in Safari still need it disabled. On / off: RDNA4 Settings or RDNA4 Control.

**Türkçe:** Safari `authenticated-root` açıkken de ekran kartında çizer ve H.264 / HEVC'yi kartta çözer (mühürlü sistem, Kurtarma adımı yok). Aç / kapat: RDNA4 Settings ya da RDNA4 Control.

## 0.1.0-rc6b (2026-12-02)

the app allow-list holds **1024** apps (was 128) and is filled by priority (GPU helpers and browsers first, not alphabetically); your allow / exclude lists survive Uninstall -> Install; the installer sets OpenCore `ResizeAppleGpuBars` to `10` (with `0` the card gets a 256 MiB BAR and AV1 / VP9 video falls back to software).

**Türkçe:** uygulama izin listesi 128 yerine **1024** uygulama alır ve önceliğe göre dolar; allow / exclude listeleri kaldır/kur sırasında korunur; kurulum OpenCore'da `ResizeAppleGpuBars = 10` yapar (0 olunca AV1 / VP9 video yazılıma düşüyordu).

## 0.1.0-rc6a (2026-12-02)

hardware **AV1** decoding, and **Safari on the card** (drawing + AV1 / VP9 / YouTube live / H.264 / HEVC): Safari's load on YouTube drops from about 100 % of a core to 2-4 %. AV1 / VP9 need `authenticated-root` disabled (since rc7l the rest does not), see [AV1 hardware decoding](docs/SETTINGS.md#av1-hardware-decoding-youtube-safari-edge). It installs on an **RX 9070 / RX 9070 XT** (proven on the developer's machine) and on an **RX 9060 XT** (experimental: desktop, Metal and two monitors work on a tester's card; open issues below). Read `READ FIRST.txt` in the DMG before you install, and

**Türkçe:** donanım **AV1** çözme ve **Safari ekran kartında** (çizim + AV1 / VP9 / YouTube canlı yayın / H.264 / HEVC); YouTube'da Safari'nin yükü ~%100'den %2-4'e iner. AV1 / VP9 için `authenticated-root` kapalı olmalı (aşağıda AV1 bölümü).
