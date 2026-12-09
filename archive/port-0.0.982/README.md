> **Archive.** This folder is a record of the 0.0.982 port (19-21 November 2026) and is not built, tested or installed.
> What is still in use moved out of it: the card test suite is `tests/card/suite`, the frame-dump readers are `tools/framedump`.
> Paths like `tests/suite` and `tests/framedump` below are the old places.

> **Note for the public repository:** `install/` holds the developer's own step-by-step install / rollback scripts for ONE machine.
> Home paths and EFI partition UUIDs in them were replaced by placeholders (`$HOME`, `<YOUR-EFI-PARTITION-UUID>`); they are kept as a
> record of how each change was tried, not as an installer. Users install with the DMG from the Releases page.

# RDNA4 0.0.982 — work done on an RX 9070 XT (19–21 November 2026)

This repository holds the published source of the RDNA4 driver for macOS (kernel 0.0.976, rc4) and the changes made
on top of it on one machine. The first commit is the unchanged source; every later commit is one step.

- Machine: OpenCore PC, AMD Radeon RX 9070 XT, macOS 26.7.3 (Tahoe), two monitors (ASUS XG27UCS 4K + 1080p).
- Starting point: the release installer `RDNA4-9060XT-test-rc4k` (driver 0.1.0-rc4k, kernel 0.0.981, Accel 0.0.13, Metal 137).
- Result: kernel **0.0.983**, Navi48Accel **0.0.15**, Navi48Metal **176**, a fixed `startup.py`, `roots.txt`, the `applist-sync` job.

## What changed

| Component | Version | Change | Source |
|---|---|---|---|
| Kernel driver | 0.0.976 → 0.0.982 | Final reset at shutdown (the 0.0.977 feature, re-created from the 0.0.981 binary); whole VRAM for applications (`navi48-appvram`, default 100); accelerator found under any parent | `kernel/navi48-bringup` |
| Kernel driver | 0.0.982 → 0.0.983 | The final reset is sent at restart only. At power off it is skipped (the card loses its power anyway): `navi48-final-reset=2` sends it at both again. Made while looking for the cause of the shutdown problem below; **it did not cure it** (tested 20 Nov 18:59), so the reset was not the cause. Kept: the reset is not needed at power off | `kernel/navi48-bringup` |
| Navi48Accel | 0.0.13 → 0.0.15 | The GPU's IOPCIDevice is the accelerator's first parent (how DaVinci Resolve finds the card) | `accel/navi48accel` |
| Navi48Metal | 137 → 138 | The Metal nub is found among all parents | `metal/navi48metal` |
| Navi48Metal | 138 → 139 | `recommendedMaxWorkingSetSize` = the card's memory size (16304 MiB; Resolve shows 15.9 GiB) | `metal/navi48metal` |
| Navi48Metal | 139 → 140 | Reflection for native Metal pipelines, a nil copy no longer drops the command buffer, cube-array textures | `metal/navi48metal` |
| Navi48Metal | 140 → 141 | `dedicatedMemorySize` = the card's size, so OpenGL reports 16304 MB of video memory instead of 1024 (Feral's Rise of the Tomb Raider blocks a card below 1500 MB) | `metal/navi48metal` |
| Navi48Metal | 141 → 142 | An IOSurface texture with an sRGB twin format (RGBA8 / BGRA8) gets a format-mutable image, so a view that differs only in sRGB-ness works (Rise of the Tomb Raider draws into its sRGB drawable through a UNORM view; the refused view left every pass without an attachment: black picture) | `metal/navi48metal` |
| Navi48Metal | 142 → 143 | BC texture-to-texture copies between the formats of one class and between 2D-layered types; whole-texture copy of every level and slice | `metal/navi48metal` |
| Navi48Metal | 143 → 144 | A shader that the translator refuses, or translates to its flattened fallback form (one dispatcher loop around one big switch: correct but far too slow on the GPU), is run through LLVM's `loop-simplify` pass and translated again; the second result is used when it is structured. Ships together with the rebuilt translator library (atomics fix) | `metal/navi48metal/n48_xlate.h`, `translator/metal2vulkan` |
| Navi48Metal | 144 → 145 | General fixes found by `tests/suite` (verified on the card, 20 Nov): a BC copy with a block-rounded size on a small level is clamped to the level edge, and a copy region that is not possible is skipped instead of failing (and so dropping) the command buffer; depth clip mode Clamp and fill mode Lines in the classic encoder; `RGB9E5Float`; sampler address mode `MirrorClampToEdge`; `maxAnisotropy`; depth / stencil **2D arrays, cubes and cube arrays** (shadow maps); `readWriteTextureSupport` = tier 2; protocol methods that were missing (sampler-array setters with LOD clamps, the slice / level-count texture copy, compute pipeline `gpuResourceID` and others). WindowServer keeps its old answers for the new formats and texture types | `metal/navi48metal` |
| Navi48Metal | 145 → 146 | The retry of 144 became a ladder: when a shader is still refused or flattened after `loop-simplify`, a second level runs `function(lowerswitch,fix-irreducible,unify-loop-exits,structurizecfg)` (LLVM's CFG structurizer) and translates again. Rise of the Tomb Raider's two remaining flattened compute kernels become structured (221040 → 78936 and 30344 → 14904 bytes); its command buffers went from 760 ms to 5 ms and the stutter is gone (seen by the user) | `metal/navi48metal/n48_xlate.h` |
| Navi48Metal | 146 → 148 | Frame dump for debugging (off unless `/private/tmp/n48m-framedump` exists; see "Frame dump" below) | `metal/navi48metal` |
| Navi48Metal | 148 → 149 | **A fragment input is linked to the vertex output of the same name.** Metal matches the two stages by the attribute name (`user(TEXCOORD1)`), in any order and for any subset; the translator numbers each stage's varyings on its own in declaration order, so a fragment function that reads only some of the outputs read the wrong ones. At render-pipeline creation the bundle now asks the translator library for both stages' varyings (its existing export `n48x_translate_reflected_v1`, run on the translation worker; the answer is kept in `<cache>/<sha of the bitcode>.vary`) and rewrites the fragment module's input `Location` decorations. Applications only; OpenGL's generated functions, tessellation and ray pipelines keep the declaration order, and so does a pipeline with a name the vertex stage does not have. The translator library and the cache key are unchanged. **This was the black picture of Rise of the Tomb Raider** (suite test `varying_by_name`) | `metal/navi48metal` |
| Navi48Metal | 149 → 150 | Per-pass GPU timing for debugging (`/private/tmp/n48m-passtime`, see "Pass timing" below); the varyings request waits up to 10 s | `metal/navi48metal` |
| Navi48Metal | 150 → 151 | Descriptor pools are recycled (free list 4096 for applications) and texture uploads are no longer waited for one by one. Rise of the Tomb Raider's benchmark went from 24 to 52 FPS overall: the render threads had spent 50–67% of their time creating and destroying pools | `metal/navi48metal` |
| Navi48Metal | 151 → 152 | `presentDrawable:` (also `atTime:` / `afterMinimumDuration:`) of an application is carried out when the GPU has finished the command buffer, not when it is submitted: WindowServer composited a drawable that was still being rendered (a white block over the picture) | `metal/navi48metal` |
| Navi48Metal | 152 → 154 | Before a command buffer first writes an IOSurface, an application waits (≤ 40 ms) while another process still uses that surface | `metal/navi48metal` |
| Navi48Metal | 154 → 155 | A buffer bound at an offset that is not a multiple of the device's alignment is bound through an aligned copy (Apple's OpenGL layer does this: Unigine Heaven drew nothing) | `metal/navi48metal` |
| Navi48Metal | 155 → 160 | `-commitAndWaitUntilSubmitted` of an application's command buffer that wrote an IOSurface returns when the GPU has finished it (≤ 100 ms). The OpenGL layer swaps its window surface right after that call; without the wait the picture of Heaven jumped back to an older frame. 156–159 were other attempts at the same problem (a wait in `-commit`, a late "scheduled" notification, a reader-side wait in WindowServer); they are off or opt-in | `metal/navi48metal` |
| Navi48Metal | 160 → 161 | An application keeps at most about 8 ms of its own work waiting on the GPU, so the desktop's composite is never far behind a game (the GPU has no priority for WindowServer). Rule changed in 176 | `metal/navi48metal` |
| Navi48Metal | 161 → 162 | Every application command buffer returns the attachments it sampled to the read-only layout at its end | `metal/navi48metal` |
| Navi48Metal | 162 → 164 | **`[[stage_in]]` in a compute kernel**: each attribute is bound in place, gathered on the GPU (16-byte formats in wider elements) or converted on the CPU. Rise of the Tomb Raider runs its vertex stage as kernels for some meshes; without this they read garbage (a flickering dark frame) | `metal/navi48metal` |
| Navi48Metal | 164 → 165 | Frame dump of 3D textures (three depth slices). In `n48_xlate.h`: the first marker a dead process leaves behind allows one more translation (`.retry`); only the second one disables the shader. Quitting a game during a translation used to blacklist that shader for good | `metal/navi48metal` |
| Navi48Metal | 165 → 166 | **A render pass that clears a 3D attachment clears the whole volume**, not one slice (also a layered pass over an array texture). The game's fog volumes kept stale data in the other slices: NaN in the fog pass, black picture | `metal/navi48metal` |
| Navi48Metal | 166 → 167 | Pixel probe for debugging (see "Pixel probe" below); 170, 171 and 173 extended it (bound buffers, depth textures, the raster state in the log) | `metal/navi48metal` |
| Navi48Metal | 167 → 168 | The translated-shader cache may hold 4 GiB per application (was 256 MiB: Rise of the Tomb Raider's 14000 shaders did not fit, every start translated thousands of them again) | `metal/navi48metal/n48_xlate.h` |
| Navi48Metal | 168 → 169 | **A new Private buffer starts out zero-filled**, as Metal defines | `metal/navi48metal` |
| Navi48Metal | 171 → 172 | The Position built-in of every application vertex function is decorated `Invariant` | `metal/navi48metal` |
| Navi48Metal | 173 → 174 | **Position canonicaliser** (`n48_spvcanon.h`): in everything that feeds a vertex function's position, every chain of float additions becomes one sum in a fixed order and every dot product becomes explicit products. A depth pre-pass and the colour pass after it (depth compare Equal) use two different vertex functions whose additions come out of the Metal compiler in a different order; the depths differed in the last bits and the Equal test threw fragments away (black blotches on Lara's trousers). See "How the blotches were found" | `metal/navi48metal/n48_spvcanon.h` |
| Navi48Metal | 174 → 175 | The canonicaliser also turns fused multiply-adds into products and sums, and orders a sum independently of the vertex attribute location (the far terrain's pre-pass is written with `fma` and takes the position from another attribute slot than the colour pass: whole triangles of the far mountains stayed black) | `metal/navi48metal/n48_spvcanon.h` |
| Navi48Metal | 175 → 176 | The cache trim no longer scans the directory after every translated shader (measured once per process, then kept by adding bytes; the trim itself is sort-based). The 8 ms rule of 161 counts queued work (buffers on the GPU × their measured average GPU time) instead of the age of the oldest buffer. In the game's menu scene the new rule made no measurable difference (see "Frame rate") | `metal/navi48metal`, `n48_xlate.h` |
| Navi48Accel | 0.0.15 → 0.0.16 | The accelerator's `PerformanceStatistics` carries `Temperature(C)` and `Fan Speed(RPM)` (every 2 s from the thermal controller registers, `THM_TCON_CUR_TMP` 0x16600 and `CG_TACH_STATUS` 0x16615 in BAR5; no firmware message, so it works during video and streaming). iStat Menus' CPU & GPU dropdown shows it | `accel/navi48accel` |
| SMCNavi48GPU (new) | 1.0.0 → 1.1.2 | A VirtualSMC plugin (OpenCore, after VirtualSMC / SMCAMDProcessor; Lilu and AMFIAnchor untouched) that publishes the GPU temperatures as SMC keys: `TG0d` / `TG0D` = hot spot (from Accel 0.0.16), `TG0p` / `TG0P` / `TG1d` = edge and `TG0M` = memory (from the service below). iStat's MacPro7,1 table offers only `TC0P`, `TG0d` ("GPU 1 - Die") and `TG1d` ("GPU 2 - Die"), so the edge also goes to `TG1d`. 1.1.1: VirtualSMC finds a plugin's keys by binary search, they must be added in ascending order (1.1.0 added them unsorted and `TG0d` could not be read by name) | `tools/smcnavi48gpu` |
| Temperature service (new) | — | `local.n48smu`: about once a second (the driver's minimum gap is 1 s; after the boot guard verified the boot) the kernel driver's full reading (selector 35: edge, hot spot, memory, fan, power; three firmware messages) is handed to SMCNavi48GPU. Single "busy" refusals (a few per 30 s) keep the last value for at most 3 s; while the video engine runs (160 Hz video window) the driver refuses every reading and edge / memory read 0. After a transport / layout / faulted refusal the service stops for good | `tools/smcnavi48gpu/svc` |
| Kernel driver | 0.0.983 → 0.0.984 | **Not installed.** An attempt to admit the temperature reading inside an open video window (each message announced and committed like the window's own send, power operations wait for a running reading). A review showed it cannot work as written: inside the window every firmware message is refused by other guards (`smu_query_probe_owned`), and a failed reading there would leave the video engine powered and every DisplayPort operation blocked until restart. Kept as a patch only | `patches/kernel-0.0.983-to-0.0.984-thermal-window-NOT-INSTALLED.patch` |
| Desktop service | — | `startup.py`: counts registry objects instead of ioreg lines | `services/navi48/desktop` |
| Application list | — | `roots.txt`: Riot Games' folders added to the automatic discovery | `services/navi48/apps` |
| Early application list | — | `applist_sync.py` + launchd job (every 30 s; WatchPaths on the log never fired): NVRAM `navi48-applist` follows the allow-list service at once, so a known application is admitted from the first second of the next boot (it used to take two boots, and anything started in the first two minutes was declined) | `services/navi48/local` |

The same changes are kept as patches under `patches/`.

## Verified on the card

- Kernel 0.0.982 loaded, the boot guard writes "verified" for every boot, `Navi48,NativeBoot = active`.
- A warm restart from 0.0.982 shows the PSP line "bootloader READY, sOS down" (the final reset works).
- Two monitors, scaled (HiDPI) modes and the 60/120/144/160 Hz list on the 4K monitor, Metal 4.
- Applications get a VRAM budget of 15480 MiB (was 5805 MiB).
- DaVinci Resolve started from its normal app: "Matches: CoreGraphics, IOKit, Metal, OpenCL", 15.9 GiB, compute API Metal.
- Hardware H.264 / HEVC encode and decode in VideoProc and Kdenlive.
- Rise of the Tomb Raider (Steam, Feral): menu, gameplay and the built-in benchmark at 3840x2160 (Metal 175 / 176, 21 Nov). The user
  confirmed the picture (Lara's trousers, the far mountains, the menu that had turned black). Frame rate: see "Frame rate".
- Unigine Heaven (OpenGL through Apple's layer) is smooth and fast (Metal 160, confirmed by the user).

## Not working / not done

- Rise of the Tomb Raider: the blowing-snow effect and the colours right after entering the game were reported as wrong
  before Metal 174 / 175 and have not been looked at on their own since.
- Suite gaps: layered rendering (`render_target_array_index` is ignored by the classic encoder), 3D and A8 render targets.
- The 176 rule for queued work lets only ONE command buffer be in flight when a game submits a frame as one to three large
  buffers (this game does); it should never wait with fewer than three in flight. No effect on the frame rate was measured.
- Full-screen presentation itself works (`tests/win.m`: 493 frames in 8 s, seen on the display).
- **League of Legends:** the client opens and recognises the card, but the **in-game picture is black.** Cause: the game
  binds its resources by name (`Diffuse_Texture_TX`, `PerFramePixelCB`, struct members) and asks the pipeline reflection
  for those names; its metallib files carry no reflection data. Metal 140 hands out a reflection only for libraries that
  **do** carry reflection data. Missing work: build the reflection from the AIR metadata (`air.arg_name`,
  `air.location_index`, `air.struct_type_info`). Starting material is under `tests/` (`dump.h`, `truth_vs.txt` /
  `truth_fs.txt`). Depth cube textures are still refused as well.
- **"Shut Down" switches the PC off and it comes straight back on** (cold POST about half a second later). Not the
  GPU driver: the same with the final reset removed at power off (0.0.983). A shutdown from the login window 35 s after
  a boot stayed off once. The same symptom is reported for other AM5 boards under macOS since AGESA 1.2.0.2
  (forum.amd-osx.com threads 5469 and 6391): the CPU's own USB controllers (here `\_SB.PCI0.GP17.XHC0` 1022:15b6,
  `GP17.XHC1` 1022:15b7, `GP19.XHC2` 1022:15b8; keyboard and mouse sit on XHC2) wake the board. Reported cures: an SSDT
  that hides XHC0-XHC2 from macOS (worked on a B650M Pro RS, not on a B650E Steel Legend), switching those controllers
  off in the BIOS, or an older BIOS. The classic OpenCore fix (`_PTS` to `ZPTS` + an SSDT that clears the controller's
  PME enable at S5) is written for Intel's `XHC.PMEE` and did not help the AM5 reporters. Tried here (20 Nov 19:16) and removed again: the USB 2.0 controller
  `GP19.XHC2` hidden from macOS with a `class-code` device property (`install/8-xhci-off`): no driver attached, the PC
  still came back. Not tried: all three controllers hidden, BIOS "ErP Ready" enabled, the BIOS's own USB controller
  switches, an older BIOS.
- The first boot with 0.0.983 had WindowServer crash three times within a minute (MPSImage assertion, CoreAnimation
  `push_surface` assertion, a vImage bus error); the next two boots were clean. Cause unknown.
- Steam's own interface must stay on software rendering: with "Steam Helper" on the allow-list it drew a skewed cyan band.
- The RX 9060 XT (Navi 44) tester steps are **not** in 0.0.982 (0.0.981 had them; its source was not published).
- No long test under load; no real project or render was tried in Resolve.
- The kernel driver reads at most 64 keys of the early application list at boot.
- Four more of the 4700 cached shaders of Rise of the Tomb Raider were in the flattened form
  (`tests/translator/flattened.py <cache dir>`); Metal 146 runs its second pass level on them at their next use (not
  checked one by one).
- Metal 149: the first varyings requests of a process can run into their 4 s wait while the worker thread loads LLVM
  ("not ready in 4 s (worker busy)" in the log; two system blit shaders in the game's first run). Such a pipeline keeps
  the declaration order for its lifetime. Interface blocks (a `Location` on a struct member) are not re-linked.
- A new translator library means a new cache key (`tests/translator/cache-key.c`), i.e. every shader is translated
  again. The old cache directory can be copied to the new key by hand when the translator's output is known to be the
  same; the first process that starts under the new library removes every other key directory.

## How the black picture of Rise of the Tomb Raider was found

Rise of the Tomb Raider (Steam, Feral) started, passed its hardware check and presented frames, but its picture was black.
What was measured, in order (each step is a general fix, none is specific to the game):

1. Its drawable views were refused → fixed (Metal 142).
2. 336 BC texture-to-texture copies failed their command buffers → fixed (Metal 143).
3. The two **tiled light-culling compute kernels** are refused by the translator (`atomic i32 pointer targets
   Array(Int(32), 1)`: threadgroup `atomic_uint v[1]` named by a constant GEP), so the bundle runs a placeholder that
   encodes nothing: no light reaches the scene. Fixed in `translator/metal2vulkan/src/native/emitter/ops/atomics.rs`:
   both kernels translate, 34 other shaders translate to byte-identical SPIR-V with the shipped and the rebuilt library,
   and `tests/threadgroup-atomics.m` passes on the card (16 groups, min / max / add / or and a list through the counter,
   equal to the CPU).
4. With the real kernels the game lost its GPU context at the first dispatch ("The CS has been cancelled because the
   context is lost"). Cause: the translator's structured tier rejects the kernels' loop (`selection:nested-exit-bypass`,
   a loop left by a `break` from nested ifs) and falls back to its flattened form: 138820 bytes of SPIR-V, one loop
   around a 200-way switch. That form needs 181 ms for 200x113 groups **with no lights at all**; with the game's data
   it runs past the kernel driver's job limit (about 1.5 s), the job is cancelled and the context is lost. After a few
   such losses the driver latches "hung" and refuses every new process until the next boot (**never run a GPU job
   that can exceed about a second in a test**).
   Fixed in Metal 144: `function(loop-simplify)` (LLVM's new pass manager, `LLVMRunPasses` in the OS's GPUCompiler
   libLLVM) before the translator gives the structured tier a shape it accepts: 48744 / 47340 bytes, and the same
   dispatch takes 0.1 ms (0.7 ms with 3000 lights). `tests/translate-job.c` runs the bundle's real job on a bitcode
   file; `tests/loop-break-atomics.m` checks the loop shape against the CPU on the card (512 groups, 0 wrong).
   Installed and checked on the card (20 Nov): the installed bundle translates both kernels to the structured form by
   itself (48744 / 47340 bytes in the new cache), the test programs pass, and the game no longer loses its context.
5. First game run with Metal 144: the picture was still black and the game ran at 1-3 frames a second. Two compute
   kernels stayed in the flattened form even after `loop-simplify` (`36130ecc...`, 221040 bytes, 62-way switch;
   `b6be655e...`, 30344 bytes, 18-way switch) and took 760 ms per command buffer. Their bitcode is not in the game's
   `.tiger` archives; it was cut out of Metal's own shader cache
   (`$TMPDIR/../C/<bundle id>/com.apple.metal/<n>/libraries.data`: every runtime-compiled library, each bitcode module
   behind the wrapper magic `de c0 17 0b`). LLVM's CFG structurizer makes both structured: Metal 146. 5 ms per command
   buffer afterwards, no stutter.
6. The picture was still black. The frame dump (Metal 148) of one frame showed where it was lost: the interface is
   drawn into an RG11B10Float texture (content present), one full-screen draw copies it into an RGBA8Unorm_sRGB
   texture, and that output was all zero. The draw's vertex function writes `user(idxVarying1_f)` and
   `user(idxVarying2_f)`; its fragment function reads only `user(idxVarying2_f)` (the texture coordinate). Both were
   at Location 0 of their own stage, so the fragment sampled with the first output: one corner texel for the whole
   screen. Fixed in Metal 149 (link by name); the game shows its menu.

## How the blotches were found

Lara's trousers had black blotches with hatched edges; later the far mountains had black triangles with staircase edges.
The pixel probe (below) showed that no fragment ran in those places: the colour pass uses depth compare Equal against a
depth pre-pass, and the two passes use different vertex functions. Both compute the same position, but

- trousers: `((x*M0 + y*M1) + z*M2) + M3` in one function, `((y*M1 + M3) + x*M0) + z*M2` in the other (the Metal compiler's
  fast-math reassociation), vectors built through different shuffles, a zero constant against a null constant;
- far terrain: `M3 + fma(z, M2, fma(x, M0, y*M1))` in the pre-pass against separate products and sums in the colour pass,
  and the position read from attribute location 3 in one and 2 in the other.

Evaluated as written the depths differ in the last bits. `n48_spvcanon.h` rewrites the position expression of every vertex
module into one form (see the table); a module it does not fully understand is left alone. Check on the game's cache: of 679
vertex modules, 624 are rewritten, and the number of distinct position expressions falls from 328 to 211
(`tests/translator/canon-hash.c`). Suite tests: `position_invariance`, `position_fma_pair` (fails on 174 and older).

## Pixel probe

`echo "x y w h [fragment-prefix|-|zpass] [max width]" > /private/tmp/n48m-probe` (x, y, w, h as fractions of the target):
after every draw whose fragment function starts with the prefix (`-` = every draw) the driver writes that rectangle of
colour attachment 0 to `/private/var/tmp/n48m-frames/<pid>/`, up to 1600 dumps per arming. With a prefix it also dumps the
textures and the first 64 KiB of the buffers the draw has bound, depth textures as raw values, and logs the draw's state
(depth compare, write, bias, cull, winding, viewport). `zpass` dumps the depth of depth-only passes.
`tests/framedump/probeseq.py <dir> <command buffer> [texture]` lists the draws that changed the rectangle and how many
pure-black pixels are left after each; `fdcrop.py` turns dumps into pictures.

## Pass timing

`touch /private/tmp/n48m-passtime`: the next 7000 passes get GPU timestamps; one line per pass goes to
`/private/var/tmp/n48m-frames/<pid>/passtime.txt`. `tests/framedump/passtime.py` prints frames per second, the share of
time the GPU was busy and the most expensive passes; `samplethreads.py` summarises a `sample <pid>` report per thread.

## Frame rate (Rise of the Tomb Raider, 3840x2160, FXAA, medium settings)

| State | Result |
|---|---|
| Metal 149, first benchmark | 24 FPS overall (46.6 / 38.9 / 7.2) |
| Metal 152 | 56 FPS overall (59.8 / 54.2 / 54.3) |
| Metal 175, display at 60 Hz, VSync on (user's run) | 53.1 overall (59.0 / 55.3 / 45.3): every scene sat on the 60 Hz cap, the GPU was busy 34–70% of the time |
| Display and the game's refresh rate at 160 Hz, Metal 175 | 62–69 FPS in play (user), GPU busy about 70% |
| Metal 176, menu scene at 160 Hz | 70–90 FPS, GPU busy 64–79%, 8–11 ms of GPU time per frame |

In the menu scene the frame rate follows the GPU time per frame, and the 8 ms rule made no measurable difference (off:
73 / 85 FPS; rule of 161: 71 / 83 / 88; rule of 176: 70 / 72 / 90). The benchmark was not run again on 176. What is left:
the GPU is idle about a fifth of the time while the game's render thread waits in `nextDrawable`.

## Frame dump

`touch /private/tmp/n48m-framedump` makes every admitted application write its next 1200 textures to
`/private/var/tmp/n48m-frames/<pid>/`: each render pass's colour attachments (`a`), the textures its fragment stage reads
(`f`) and the textures of each compute pass (`c`), scaled to at most 320 pixels wide as RGBA half floats, plus `index.txt`
with one line per texture (command buffer, `R:<fragment function>|<vertex function>:draws=N` or `C:<kernel>`, size, pixel
format, min / max / mean, NaN count). Touching the file again arms it again. `tests/framedump/frame.py index.txt` prints
one frame pass by pass (which texture each pass reads and writes), `fd2png.py` makes a contact sheet, `spvloc.py` prints
the input / output locations of a SPIR-V module, `mkmetallib.py` wraps one bitcode module into a one-function metallib
(byte-identical to the library Metal writes) so a dumped shader can be run in a test program.

## General Metal test suite (`tests/suite`)

53 small tests of the Metal features games use (render state, depth / stencil, blending, MSAA, draws, texture formats, uploads,
copies, sampling, compute). Each renders or computes 64x64 on the card, reads the result back and compares it with what Metal
defines. Build: `clang -fobjc-arc -O1 -framework Foundation -framework Metal -o Resolve suite.m`; run one test per process
(`./Resolve list`, `./Resolve <name>`).

| Bundle | Tests | Pass | Fail |
|---|---|---|---|
| Metal 144 (`run-144.txt`) | 38 | 32 | depth clip clamp, fill mode lines, layered rendering, formats (depth arrays / cubes, RGB9E5, 3D and A8 targets), `MirrorClampToEdge` sampler, block-rounded BC copy |
| Metal 145 (`run-145.txt`) | 39 | 37 | layered rendering (`render_target_array_index` is ignored by the classic encoder: everything lands in layer 0); 3D render targets and A8 render targets are refused |
| Metal 146 (`run-146.txt`) | 39 | 37 | the same two |
| Metal 149 (`run-149.txt`) | 41 | 39 | the same two. New tests: `base_vertex_instance`, `varying_by_name` (failed on 148: a fragment function reading the second of three outputs got the first) |
| Metal 164 (`run-164.txt`) | 43 | 41 | the same two. New: `kernel_stage_in`, `kernel_stage_in_gpu` |
| Metal 169 (`run-169.txt`) | 47 | 45 | the same two. New: `fresh_texture_zero`, `fresh_3d_attachment` (fails up to 165), `float_bit_masks`, `fresh_buffer_zero` (fails up to 168) |
| Metal 175 / 176 (`run-175.txt`, `run-176.txt`) | 50 | 48 | the same two. New: `depth_bias`, `position_invariance`, `position_fma_pair` (fails up to 174) |
| Metal 182 – 190 | 50 | 48 | the same two, after every build |
| Metal 192 – 201 | 50 | 48 | the same two |
| Metal 202 – 206 (`run-202.txt` … `run-206.txt`) | 53 | 53 | none. Layered rendering, 3D and A8 render targets implemented; new: `a8_target`, `rt3d_plane`, `layered_3d` |

Still open beyond the suite: shaders that stay in the translator's flattened form, the `.crash` false blacklist.

## Euro Truck Simulator 2 in Vulkan, Metal 177 – 190 (22 Nov 2026)

ETS2 on macOS draws with OpenGL by default (Apple's OpenGL on Metal: 8–10 FPS here) and ships a Vulkan renderer through its own
MoltenVK. These builds make the Vulkan path work and fast, and make the game choose it by itself.

| Build | Change |
|---|---|
| 177 | Reflection for stripped metallibs, read from the AIR metadata of the bitcode (`n48_airrefl.h`, `n48_airrefl_objc.inc`, host test `test-airrefl.m`). Matches Apple's reflection on the test shaders; League of Legends still draws nothing (see below). |
| 178 – 179 | Plain command buffers batched (up to 32 per `vkQueueSubmit`, one shared fence); per-queue pool lock; the Metal 160 submit wait only for OpenGL's present flush; no backlog cap for OpenGL clients. |
| 180 – 181 | Texture buffers (MTLTextureTypeTextureBuffer from a buffer) for every application; square 2D arrays of 6n slices are cube-compatible, so cube views of them work (MoltenVK needs both). |
| 182 | A command buffer that only signals events may overtake a blocked `encodeWaitForEvent` of its own queue (MoltenVK's acquire signal); a wait still blocked after 1 s is logged. |
| 183 | A wait satisfied by the same buffer's earlier `encodeSignalEvent` (MoltenVK `vkCmdSetEvent` + `vkCmdWaitEvents` in one command buffer) becomes a full barrier instead of a CPU wait (it deadlocked: the game hung entering the world). |
| 184 | Waits whose signal is already submitted to the (single) Vulkan queue are left to the GPU: a barrier at the wait, no CPU sleep; timestamp query pools are recycled instead of created per command buffer. |
| 185 | Kept `VkCommandBuffer`s are reset on the completion thread, not in `vkBeginCommandBuffer` on the application's thread. |
| 186 | Per render pass caches: viewport / scissor / blend constants, stencil, depth bias, vertex and index buffers are set only when they change. |
| 187 | Descriptor-set signatures double-buffered (no 2 KiB copy per new set); `n48Retain` skips objects already retained by the command buffer. |
| 188 | The per-draw block in `n48PrepareDraw` is made only on the path that uses it (it was heap-copied and released on every draw). |
| 189 | The device is no longer retained and released per draw (on x86_64 its reference count lives in the runtime's side table: a lock per draw). |
| 190 | ETS2 / American Truck Simulator: when the game quits, an empty `r_device` in its `config.cfg` becomes `"vk"`, so the next start uses Vulkan without a launch option. A value the user chose is left alone. |

Measured in the world at 3840x2160 (user's FPS counter; Metal HUD from 188): Vulkan reached the world on 183 at ~20 FPS;
185: 25; 186: 27–30; 187: 30–40; 188 with the Steam overlay off: 38; 189: 47–50. The GPU needs ~6.4 ms per frame there:
the limit is the CPU (MoltenVK plus this bundle, ~7400 draws a frame). The Steam overlay costs about a third of the render
thread (it draws over every frame through this bundle). Tests for the event work: `tests/events/` (`sigovertake.m`,
`selfwait.m`, `gpuwait.m`; build each as an executable named `Chess`, which is on the allow-list).

League of Legends (not solved): with 177 its pipelines get reflection and the constant buffers hold sane matrices, but no draw
changes a single pixel, and fragment shaders marked to write a fixed colour never ran, so the vertices are lost before raster.
Paused: the client's Mac anti-cheat check changed state during the tests.

## Adobe Premiere Pro 2026 on the GPU, kernel 0.0.985 and Metal 191 – 196 (22 Nov 2026)

Premiere Pro 2026 (26.5.3) ran in CPU mode ("No graphics processor suitable for GPU-accelerated rendering"), its big windows were
blank, and with the GPU on, the Program monitor stayed black and timeline clips showed a flat colour. Each step was found with the
frame dump (`/private/tmp/n48m-framedump`) and a small kernel test on the card, then fixed in the bundle.

| Build | Change |
|---|---|
| kernel 0.0.985 + Metal 191 | Per-buffer host import limit 128 -> 256 MiB (`native_hostimport_pure.h`, `N48_IMPORT_MAX_BO`): Premiere's half-float window surfaces on a 2x display are 141.5 MiB. Scripts: `install/13-kernel-0.0.985/`. |
| 192 | `supportsFamily(MTLGPUFamilyMac1)` is YES for applications when BC compression is available (`n48_mac1.h`, `test-mac1.c`). `supportsFeatureSet:` maps macOS_GPUFamily1_v1..v4 to Mac1, and Premiere's `GF::MetalDevice::Create` skips any device that answers NO to feature set 10000. Mac1 is a subset of Mac2, which the device already claims. |
| 193 | Diagnostic only: names what a non-pipeline `setRenderPipelineState:` received and who releases render pipelines (`n48_psodiag.h`, `test-psodiag.m`). Kept, rate-limited. |
| 194 | Pipeline creation writes `*error = nil` on success, as Metal does. Premiere's `DS::BuildPipelineState` passes an uninitialised `NSError *` and dropped every display pipeline (black Program monitor). |
| 195 | Dynamic threadgroup memory in the classic compute encoder: `setThreadgroupMemoryLength:atIndex:` was ignored; now the dispatch uses the M104 threadgroup specialisation of the pipeline (`n48_m4tg104.inc`), cached per length set. Kill file `/private/tmp/n48m-notg195`. |
| 196 | A constexpr `coord::pixel` sampler is a normalized `VkSampler` for applications: the translator already divides the coordinate by the size for the hardware-filtered path, so an unnormalized sampler read the top-left texel everywhere (Premiere's MotionKernel, i.e. every timeline clip). WindowServer unchanged. Kill file `/private/tmp/n48m-pixunnorm`. |

Tests: `tests/threadgroup/` (`tg.m`, `tg2.m`: dynamic threadgroup memory, 1D and 8x8 / 16x16 / 32x32; `smp.m`, `smp3.m`,
`smp4.m`: compute sampling, normalized and pixel coordinates, nearest and linear). Build each as an executable named `Resolve`
(on the allow-list). On 196 all pass and the general suite stays at 48 of 50. Verified by the user: Premiere plays a 4K HEVC
clip on the timeline with Mercury Playback Engine GPU Acceleration (Metal), and exports correctly.

Still open: the kernel's hardware decoder allows 4 sessions (`N48V_MAX_SESSIONS`), and Premiere opens several per project, so a
clip can fall back to its software decoder; `ColorAndContrastKernel` does not translate (native emitter: owned Store references
an undefined id).

## Premiere Pro: decoder sessions and the Export page stutter, kernel 0.0.986 – 0.0.987 and Metal 197 – 198 (22 Nov 2026)

| Build | Change |
|---|---|
| kernel 0.0.986 | Hardware decoder sessions 4 -> 8 (`N48V_MAX_SESSIONS`, `kDecodeSlots`), decoder budget 2 -> 4 GiB (CPU-visible 512 MiB kept). Only slots 0..3 get the GART system-memory picture view (GART is a 256 MiB bump allocator that is never returned); slots 4..7 are decoders on the BO output path, encoders keep to slots 0..3. Host test `tests/s986/sessions986_test.cpp`. On the card: 7 simultaneous 4K HEVC sessions decode the right picture (the 8th slot was held by another process). |
| 197 | Metal 132 VRAM shadows also for 8-byte surfaces (RGBA16Float EDR windows). Premiere's 4072x2290 RGBA16F Export / Program surfaces were drawn over PCIe: an OpaqueAlpha pass took 35 ms, the display pass 8.4 ms (now 3.2 ms). Kill file `/private/var/tmp/n48m-noshadow8`. |
| 198 | Import cache: Adobe Premiere Pro / Media Encoder / Photoshop / After Effects keep unused IOSurface imports 30 s in one class (`n48ic_cache.idleNs`). Under the two-class rule none of Premiere's surfaces was ever "proven" and each was imported again after 1 s idle (20 – 140 ms per import: hovering the Export page menus stuttered). Kill file `/private/tmp/n48m-imp-adobe-off`. |
| kernel 0.0.987 | All VRAM shadows together 1 -> 4 GiB (`kShadowCapBytes`, `native_s1c.cpp`). Premiere keeps 9 – 36 surfaces of 75 MB; with 1 GiB the ones made on a second visit of the Export page were refused and drawn over PCIe again. |

Verified by the user: the Export page no longer stutters (shadows refused 0, command buffers at most 55 – 74 ms instead of
250 – 614 ms). Suite 48 of 50 on 197 and 198. Scripts: `install/14-kernel-0.0.986/`, `install/15-kernel-0.0.987/`.

## Premiere / Resolve export speed, a VRAM leak, and suite 53 of 53: Metal 199 – 206 (22 Nov 2026)

An 18 min 4K60 HEVC clip exported to 1080p H.264 in Premiere Pro: about 28 frames/s at the start of the day, about 160 frames/s
on 206 (38 min -> about 7 min; rates measured over the first minutes of each export, none was run to the end after 201).

| Build | Change |
|---|---|
| 199 | Written IOSurface textures < 16 MiB in Adobe applications take path (b). Never triggers in practice (wrong hypothesis); harmless, kill file `/private/tmp/n48m-nob199`. |
| 200 | **Twin Managed buffers.** A Managed buffer >= 1 MiB of an Adobe application keeps its GPU copy in video memory and the CPU copy in a Shared companion; they meet where Metal says so (`didModifyRange:`, blit `synchronizeResource:` / `synchronizeTexture:`, `getBytes`). Premiere's BGRA -> YUV kernel wrote 4K float frames into system memory: 20.5 -> 2.15 ms. Kill file `/private/tmp/n48m-notwin`. Tests `tests/managed/mb.m`, `twin.m`. |
| 201 | **BO handle race in Mesa's Darwin port** (`mesa/.../darwin/ac_darwin_drm.c`). `acd_bo_free` frees the BO in the kernel and takes it out of Mesa's handle table afterwards; a create on another thread in between gets the same handle back, was reported as "kext returned BO handle twice", failed, and left the new kernel BO without an owner. Premiere lost 12.4 GB of VRAM in 90 s of export (97 x 127.5 MiB), then every 4K frame was built in system memory (110 -> 22 frames/s); the same race refused about one `newBufferWithBytesNoCopy` a second. Fix: a handle handed out again replaces the table entry. No Mesa build tree exists on the test Mac, so the shipped `libvulkan_radeon.dylib` gets the same change as two one-byte edits (`install/16-radv-bo-race/patch-radv-bo-race.py`). Test `tests/borace/race.c`: 47 failures and 1.5 GB lost per run before, 0 / 0 after. Affects every multi-threaded application. |
| 202 | **Layered rendering, 3D and A8 render targets** (suite gaps). A pass with `renderTargetArrayLength` > 1 attaches 2D-array views and a framebuffer of that many layers (draws used to land in layer 0). A 3D texture with RenderTarget usage is created 2D_ARRAY_COMPATIBLE and attached one depth plane at a time (`depthPlane`), or layered. A8Unorm render targets are `VK_FORMAT_A8_UNORM_KHR` (VK_KHR_maintenance5; only the extension is enabled). Kill files `/private/tmp/n48m-nolayered`, `-nort3d`, `-noa8k`. |
| 203 | **Translator: kernel names with `::`** (`translator/.../n48xlate/src/mesh.rs`). DaVinci Resolve names its kernels `<hash>::<hash>`; the entry selection refused them ("mesh: unsupported entry spelling"), so the threadgroup specialisation of Metal 195 failed and those dispatches ran without their threadgroup memory: horizontal black bands in Resolve's viewer. Quoted IR names are now read and written. Test `tg104::tests::quoted_namespace_entry`. |
| 204 | Adobe applications recycle whole allocations up to 256 MiB (3 GiB cached / waiting for the fence; pool limits are run-time fields of `n48_pool.h`) and free no-copy imports on a background queue. Premiere allocated and freed one 127.5 MiB image and one 12.5 MB import per frame on its render thread (about 50 % of it). 105 -> about 145 frames/s. Kill files `/private/tmp/n48m-nobigpool`, `-noasyncfree`. |
| 205 | Tried and dropped: a cache of released host imports, reused when the range is still the same VM object. Correct (`tests/hostcache/hc.m`) and twice as fast in the harness, but Premiere does not reuse recent addresses (13 hits of 6144). Not in the source. |
| 206 | The import of a no-copy buffer >= 1 MiB of an Adobe application runs on a background queue; `-vkBuffer` waits for it; the buffer is retained until it is done; a failed import becomes a copy buffer and is logged. About 160 frames/s. Premiere uses a frame right after registering it, so nearly every use still waits (5 ms on average): the kernel's host import (wire, page list, GPU VA map, about 3 ms per 4K NV12 frame) is what is left. Kill file `/private/tmp/n48m-noasyncimport`. |

Verified by the user: Resolve's viewer has no bands (203), Premiere's export "fixed" on 206. Suite 53 of 53 since 202
(three functional tests were added: `a8_target`, `rt3d_plane`, `layered_3d`). Measuring tools: `tests/vram/vram.c` (free bytes
of both VRAM pools, no administrator), `tests/vram/sessstat.py` (VRAM / GTT / imports / BOs per kernel session, administrator),
`tests/framepath/fp.m` (Premiere's per-frame Metal pattern), `tests/video/decode-rate.swift` and `decode-bands.swift`
(hardware decode rate; unwritten row bands), `tests/fmtprobe/probe.c` (what RADV offers for A8 and 3D render targets).
Harnesses for the Adobe-only paths must be named `Adobe Premiere Pro 2026`.

Hardware decode of that clip: 216 frames/s in one session (345 – 380 with 2 – 4 sessions), so the decoder is not the limit;
Resolve renders the same clip at about 145 frames/s (its 24 fps timeline needs fewer frames).

## Hardware video decoder plug-in 0.5.6 (22 Nov 2026)

With Metal 206 the export was limited by the hardware decoder plug-in (`video/va-bridge`, `Navi48VADriver.bundle`): its decode
thread in `VTDecoderXPCService` was busy 93 % at 6.25 ms a 4K picture. The source in the repo builds (Makefile `n48rel` line)
to a `__text` byte-identical to the installed 0.5.5, so the change was made on it.

| Change | Before | 0.5.6 |
|---|---|---|
| Copy of the decoded 4K NV12 picture to the caller's surface (`nv12.c`) | one thread, ~0.85 ms | three bands in parallel for pictures of 6 MB and more (`N48_COPY_PARTS`; `/private/tmp/n48va-copy1` keeps one thread) |
| Guarded reads of the caller's structures (`record.c`, `n48avd.c rd`) | two system calls per 256 bytes (`mach_vm_region` + `mach_vm_read_overwrite`) | readable regions remembered for 2 ms per thread (reads only; a write is always checked), 512-byte steps |
| Wait while the encoder's job holds the video engine (`bridge.h`) | 200 us naps | 50 us naps, same 8 ms window |

Measured: decode of the 4K60 HEVC clip in one session 211 -> 373 – 384 frames/s (NV12), 126 -> 231 (BGRA); decoded pictures
identical (SHA-256 of 3 x 240 frames with bands and with one thread, `tests/video/decode-hash.swift`). Host test:
`tests/video/vadriver-506-host-test.c` (copy bytes for 7 layouts, reads of readable / protected / unmapped memory). Export through
Media Encoder: about 179 frames/s (18 min 4K60 -> 1080p in about 6 min). Install: `install/17-vadriver-0.5.6/` (signs the bundle
with this Mac's installer key; running video services keep the old plug-in until they restart). What limits now: the import of each
decoded frame's memory into the GPU (Metal 206 waits about 5 ms a frame for it).

## Geekbench 7 GPU (Metal): validation and speed, Metal 207 – 217 and kernel 0.0.988 (22 – 23 Nov 2026)

Geekbench 7 GPU (Metal) went from 9 of 11 workloads passing its own validation to **11 of 11**, and its score from
**105 068** (first result after the twin fix, Metal 214) to **153 846** (Metal 217 + kernel 0.0.988, idle fix on, busy boost on;
result uploaded by the user). Nothing in the driver looks for Geekbench: every change is a general Metal / Vulkan fix, and
Geekbench's validation passes on every build listed. Geekbench's own source and binaries are not in this repository.

| Build | Change |
|---|---|
| Metal 207 – 209 | ICB and threadgroup-memory fixes on the way to the ML workloads (patches `metal-206-to-207` … `metal-208-to-209`). |
| Metal 210 | **Prelink** (`n48_prelink210.inc`): a compute pipeline whose descriptor links functions (MPSGraph's convolutions link 10) is linked and inlined with the system's own LLVM (`GPUCompiler.framework` libLLVM) and translated as one plain kernel. |
| Translator (211 – 212) | A threadgroup barrier also orders device memory between the threads of the threadgroup, as Apple GPUs do; buffers that a kernel with barriers writes are `Coherent` (`air_calls.rs`, `n48xlate/src/lib.rs`). |
| Metal 212 | ICB commands that bind arguments by position (a texture argument given as the buffer under a linear texture). |
| Metal 213 | A buffer and the linear texture over it used in turn inside one command buffer (Geekbench RAW): the stale copy is refreshed. |
| Metal 214 | **Twins for every application that keeps the Managed contract**: after an application's first own `-didModifyRange:` its new Managed buffers ≥ 1 MiB get a video-memory copy. Before, a Managed buffer was host memory and every GPU access went over PCIe (0.43 ms vs 0.015 ms per dispatch). Also: a batch of command buffers is sent at once when someone waits on one (round trip 1.08 → 0.055 ms). Kill files `/private/tmp/n48m-notwin214`, `n48m-nowait214`. |
| Metal 215 | **A texture over a buffer shares the buffer's memory** (a linear image bound to the buffer's own allocation, when Vulkan's layout matches the requested row pitch) instead of an image of its own that was copied in and out in every command buffer; a process-wide cache of threadgroup-memory specialisations (MPS makes new pipeline objects per graph run). Photo Filter 48 806 → 140 266. |
| Metal 216 | **Loop unrolling in the prelink**: MPS's AMD convolution kernels keep a per-thread accumulator `float[32][32][4][4][4]` (256 KB, the template bound) indexed by loop counters; without unrolling RADV put it in scratch (128 KB per wave). Now 0 of 55 Background Blur shaders use scratch; convolution GPU time ÷2 … ÷4.3 (Super Resolution 4338 → 1014 ms). `tests/geekbench/plpass.m` replays the prelink offline. Kill file `n48m-nounroll216`. |
| Metal 217 | A process-wide cache of compute pipelines for plain kernels: re-creating the same pipeline 140 µs → 3 µs (Video Filter makes ~40 a frame). Kill file `n48m-nopsocache217`. |
| Kernel 0.0.988 | **Busy boost** (`src/amd/n48_boost_pure.h`, host test `tests/boost_test.cpp`): while application queues keep the GPU busy ≥ 12 ms in a 100 ms window, the idle poke and the kick of the idle fix are skipped for 250 ms, so the firmware keeps the clock up during work and the card still rests at the desktop. Nothing is sent to the SMU. Off unless NVRAM `navi48-boost=2` (the one-boot value 1 does not work: the variable cannot be deleted at start). Same boot settings: 140 000 → 153 846; desktop 45 – 46 °C afterwards. Scripts: `install/18-kernel-0.0.988/`. |

What was measured and ruled out on the way (all in `tests/geekbench/`): wave64 changes per-kernel GPU time by ~0
(`RADV_PERFTEST=cswave64`); the GPU clock does not fall after 5 s idle (`dpm.m`); host memory is cached, 13 GB/s CPU reads
(`cpuread.m`); a tiny job on a busy queue completes 6.5 µs after the previous one, so RADV's per-submission preamble is not
the cost, while an idle queue costs ~25 – 98 µs depending on the idle gap (`rttq.m`, `gap.m`, `tick.m`). Run-to-run noise
of single Geekbench workloads is up to ±30 %; scores from boots with a different idle-fix state (`Navi48,IdleX`) are not
comparable. The system `memmove` is the slow Base variant on this CPU (11.5 GB/s, 30 GB/s possible) because the AMD
OpenCore patch reports the Penryn CPU family; left as it is. `verify-213.sh` … `verify-217.sh` are the checks run after
each install.

## OpenCL: from a crash to Geekbench 7 OpenCL ~107 000, Metal 218 – 223 (23 Nov 2026)

macOS runs OpenCL on Metal: Apple's `AppleMetalOpenGLRenderer` ("GLD") compiles each OpenCL kernel to AIR, asks the Metal driver
for its arguments and drives it with Metal command buffers. Before 218 Geekbench 7 OpenCL crashed in `GLDKernelRec::initWithConfig`
(`NSRangeException`), and a plain `a[i] = a[i] * k + 1` kernel returned zeros. Score history on this card (uploaded runs):
crash → **7 684** (219) → **97 195** (220) → **106 454** (221) → **103 872 – 107 125** (223, three runs; noise ±10 %).
For comparison: the same card under Windows with AMD's own OpenCL 199 140; NVMTL (Metal over NVK, the same Apple OpenCL layer)
on an RTX 5070 Ti / 5080 ~122 000. All validation of Geekbench passes on 219 – 223. Nothing looks for Geekbench.

| Build | Change |
|---|---|
| Metal 218 | The AIR reader (Metal 177) knew `air.buffer`, `air.texture`, `air.sampler` only. OpenCL passes every by-value argument (int, float4, a struct) as **`air.constant`** and `__local` pointers as `air.buffer` in address space 3: the argument list had holes (the crash) and values were never bound. Host test `metal/navi48metal/test-airrefl-cl.m`. |
| Metal 219 | **The OpenCL binding contract** (reverse engineered from GLD; nothing of Apple's is in this repository): `-[_MTLFunction reflectionWithOptions:pipelineLibrary:]` asks the device's compiler service, which this device does not have, so GLD saw kernels with **0 arguments** (`CL_KERNEL_NUM_ARGS` 0, `clSetKernelArg` −49). It now answers from the AIR metadata (by-value = argument type 22, `__local` = threadgroup memory, `isConstantBuffer`). Without a linker-script plist GLD binds buffer 0 = global offset / work_dim, 1 = printf, 2 = image types, then pointer and by-value arguments from 3; a pipeline made with `openCLModeEnabled` therefore shifts the encoder's buffer indices by 3, and its reflection starts with three inactive placeholders. Kill file `n48m-nocl219`. **Translator**: OpenCL `get_global_id` / `get_group_id` / `get_num_groups` / `get_global_size` use the region push constants (a split dispatch rewrote the first elements and left its own empty); `vload` / `vstore` lowered (kernels with them did not translate at all); float → int conversions honour `.rte / .rtn / .rtp / .sat` (patch `xlate-212-to-219`). |
| Metal 220 | **Speed.** (1) GLD backs every `cl_mem` with its own memory as `newBufferWithBytesNoCopy` Managed (+ its bit 20); that was imported host memory and kernels ran over PCIe at 43 GB/s. It is now a **video-memory twin** whose CPU copy is GLD's memory: 525 GB/s. (2) Every `clEnqueueRead/WriteBuffer` wraps the caller's memory: importing it pinned the pages each time (1 MiB: 2.9 ms); wraps < 64 MiB are refused and GLD copies through its staging buffer (0.27 ms). (3) GLD's staging buffers are not zero-filled (neither API promises contents) and OpenCL processes recycle allocations up to 256 MiB. Kill files `n48m-notwin220`, `n48m-wrap220`, `n48m-nozero220-off`. |
| Metal 221 / 222 | **Latency.** Geekbench waits (`clWaitForEvents`) after nearly every kernel, so the round trip is the score of its ML workloads. In an OpenCL process command buffers are no longer batched (Metal 178). 222 fixes 220 / 221's test for "an OpenCL process" (`OpenCL.framework` is loaded in every Metal process, so the rules reached games): it is now the first OpenCL program / pipeline. The fence polling of 221 brought nothing measurable (kill file `n48m-nocl221`). |
| Metal 223 | Feature Matching's 547 MiB buffer was refused as one import (> 256 MiB) and became host memory (its copy kernel ran at 41 GB/s): a no-copy Managed buffer larger than one import is now a twin whose CPU copy is **several imports**; GLD's own Managed buffers in OpenCL processes are twins too; the 220 rules apply to OpenCL processes only (games through GLD's OpenGL path keep host memory). Feature Matching 87 576 → ~199 000. Kill files `n48m-nopieces223`, `n48m-noglmanaged223`. |

Tools (`tests/opencl/`; build every program as an executable named `Resolve`): `clsuite.c` runs each kernel on Apple's **CPU OpenCL
device and on the card** and compares (13 of 21 equal; the rest are precision: sin / cos / rsqrt / log / exp ulp and fused
multiply-add, plus one test whose CPU local size differs); `cldiff.c` (`DYLD_INSERT_LIBRARIES`) replays every kernel of an
application on the CPU device with the same inputs and compares the buffers; `cltime.c` times each OpenCL call (with a time
window); `clflags.c` counts `clCreateBuffer` flags; `hook.m` saves the bitcode of each compute function; `clfix.m` / `twin220.m`
are the prototypes of 219 / 220 (injected on top of an installed bundle); `retrans.sh` + `tools/xl2.py` re-translate cached kernels
with a new `libn48xlate`; `tools/sel.py` annotates a disassembly with Objective-C selectors and CF strings; `bench/` measures launch
cost, bandwidth, image and buffer transfers, a 600 MiB buffer (`clbig.c`), the round trip (`clwait.c`, Metal `lat.m` / `steps.m`,
raw Vulkan `fencelat.c`). `verify/verify-218.sh` … `verify-223.sh` are the checks run after each install.

Open: the round trip. A tiny kernel runs 1.7 µs on the GPU; raw Vulkan submit → signalled is ~35 µs (thread hops, number of BOs, fence
creation, barriers and CPU idle states change nothing measurable); a Metal command buffer round trip here is 60 – 85 µs. The ~30 µs
in between is not yet located (it needs timestamps inside the bundle's submission path).

## Maps opens again, Metal 224 (23 Nov 2026)

Maps (and anything drawn with VectorKit) closed about 2 s after launch: `-[N48BinaryArchive newSpecializedFunctionWithHash:libraryPath:]:
unrecognized selector`. VectorKit asks for functions specialized with function constants and puts a binary archive of the device in the
`MTLFunctionDescriptor`; Metal's own function cache (`MultiLevelFunctionCache::newFunctionWithKey`) then asks every archive for a
ready-made function with private selectors of Apple's `_MTLBinaryArchive`. An N48 archive keeps pipeline fingerprints, not compiled
functions, so it now answers "not here" (`nil`) for that selector and three similar lookups, and Metal compiles the function as it
would without the archive; any other private selector of Apple's archive gets a zero answer and one log line instead of an exception
(`n48_archive_impl.inc`, `patches/metal-223-to-224.patch`). `tests/maps/arch.m` (build as `Resolve`) reproduces the crash on 223 and
passes on 224; `tests/maps/verify-224.sh` also opens Maps and counts new crash reports. After the install: Maps stays open and draws
correctly, Metal suite 54 / 54, OpenCL suite unchanged.

## Shut Down stays off: kernel 0.0.989 – 0.0.990 (23 Nov 2026)

"Shut Down" switched the PC off and the power supply clicked it straight back on. loginwindow logs every logout type
(`log show --predicate 'process == "loginwindow" AND eventMessage CONTAINS "logoutType:"'`): all four desktop Shut Downs since 19 Nov
came back (restarts were never affected); the OpenCore logs (UTC) show the power-on a few seconds after the halt.

- **0.0.989** does at power off what Linux `amdgpu_pci_shutdown` does: PME off on the card's functions and the ports above it, SMU
  `DisableAllSmuFeatures` + `PrepareMp1ForUnload` (0x2E, `smu_v14_0_2_ppsmc.h`), then no more register access (boot-arg
  `navi48-poweroff` 0 / 1 / 2 = off / all / PME only; properties `Navi48,PowerOff`, `Navi48,PowerOffPME`). It did **not** stop the wake;
  it stays as a clean card shutdown.
- **The cause**: hiding the AM5 CPU's three xHCI controllers (1022:15b6, 15b7, 15b8; OpenCore `class-code` FFFFFFFF,
  `install/19-kernel-0.0.990/usb-off-install.sh`) made Shut Down stay off - with every rear port dead under macOS. macOS leaves these
  controllers able to wake the board from S5 (the AM5 reports since AGESA 1.2.0.2 say the same).
- **0.0.990** keeps them working and quiesces them at the very end of a power off, as Linux `xhci_shutdown` leaves them: every PORTSC
  loses its wake-on-connect / disconnect / over-current bits (written in the neutral form, no RW1C bit set), USBCMD.RS and INTE are cleared
  (wait for HCH), PME_En is cleared and PME_Status acknowledged on the three controllers and on their root ports (GP17, GP19). It runs
  in `N48ShutdownTail`, an IOService joined to the power tree directly under IOPMrootDomain: `notifySystemShutdown` notifies the tree
  deepest level first, so the tail is told after AppleUSBXHCIPCI. (The platform halt actions, `IOCPURunPlatformHaltRestartActions`, have
  no caller in the x86 kernel of macOS 26.7.3 - a halt action would never run.) Property `Navi48,UsbQuiesce`; boot-arg
  `navi48-usbquiesce=0` turns it off. Restarts are left as they were.

Result: Shut Down from the desktop stays off; all four xHCI controllers run under macOS. Install `install/19-kernel-0.0.990/`
(WD EFI only, backup on the Mac disk, `rollback-990.sh`); patches `kernel-0.0.988-to-0.0.989.patch`, `kernel-0.0.989-to-0.0.990.patch`.
Note: a Shut Down in the first minute of a boot (before the boot guard's "verified") leaves the next boot without the native desktop
(one monitor); `r982/rearm-native.sh` + restart.

## Reset NVRAM, and RDNA4FB 0.0.25 (23 Nov 2026)

A Reset NVRAM wipes every setting this driver keeps there. What has to come back afterwards (all in one admin step):
`r982/rearm-native.sh` (the one-boot switches; the boot guard re-arms them only after a verified boot), the installer's persistent set
`installer/defaults/navi48.nvram` (`navi48-gva`, `vcnrt`, `dp2idle`, `dp2hdmi`, `dp2hidpi`, `hdmirate`, `hdmiedid`, `foreign2`,
`foreign-clk`, `foreign-pref`), and the user's own choices (`navi48-boost=2`, fan settings). After a reset the firmware may also boot
another disk's OpenCore (`LauncherOption` is Disabled, so the BIOS boot priority decides).

The scaled 4K (HiDPI) list and the 120 / 144 / 160 Hz modes came from two NVRAM keys of RDNA4FB, `rdna4-modes=3` and `rdna4-hidpi=2`,
set by hand earlier and not by the installer. **RDNA4FB 0.0.25** uses them as defaults when neither NVRAM nor a boot-arg sets them (an
explicit `0` still turns them off). Fan settings stay in NVRAM on purpose.

The installed RDNA4FB is 0.0.23 (rc4k installer); this repository has 0.0.24 = 0.0.23 + blocks marked `DP51-BEGIN` / `DP51-END`.
`framebuffer-0.0.25/strip-dp51.py framebuffer/rdna4fb` removes them and gives back 0.0.23 (same strings and code as the installed kext,
except 14 bytes of compiler codegen in `RDNA4FB::start`). 0.0.25 = that + `framebuffer-0.0.25/rdna4fb-0.0.23-to-0.0.25.patch`; its
`Info.plist` is the installed one with the version changed (the 0.0.24 tree's plist has an extra Navi 44 personality). Build: the tree
needs `MacKernelSDK` and `../source-tree/Cobalt64/src/{navi48-bringup,dcn41}` next to it (`make`). Install
`install/20-rdna4fb-0.0.25/install-fb025.sh` (replaces `/Library/Extensions/RDNA4FB.kext`, updates the desktop manifest's driver entry
and the two file hashes; then the user Allows the extension in Privacy & Security and the new version must be in the Auxiliary Kernel
Collection before the restart); undo `rollback-fb025.sh`. Verified: a boot with neither key in NVRAM logged "four modes requested" and
drawing sizes up to 6720 x 3780; the desktop came up HiDPI at 160 Hz.

## Temperatures and fans (21 Nov 2026)

- **Which temperature is which.** The thermal controller register gives one value that follows the **hot spot** (junction).
  Edge and memory exist only in the firmware's metrics table, which the driver reads on request and refuses while the video
  engine runs. Linux MangoHud shows `GPU` = edge and `Jnc` = hot spot.
- **Fan curve.** NVRAM `navi48-fan-curve` (five points "hot-spot °C : fan %", written by RDNA4 Settings or by hand) together
  with `navi48-fan-zero=0` (fans always turn). The generic curve upload was first used on this card on 21 Nov and works
  (`Navi48,FanSettings` "curve … IN FORCE", 160 Hz and hardware video unaffected). Measured: fan % → rpm ≈ 30 → 1000,
  40 → 1500, 60 → 2300 (the slope flattens at the top). The curve in use, shifted 4 °C below the memory temperature
  (under load memory ≈ hot spot + 4 °C): `56:30,66:40,76:52,82:66,86:74` (top ≈ 2850 rpm).
- **Measured in Rise of the Tomb Raider, 4K, ~280 W** (firmware reading, 3 minutes): edge 61 °C, hot spot 82 °C, memory
  86 °C, fan 2100–2570 rpm. Linux on the same machine and game: edge 65, junction 81, memory 92 °C, 2736 rpm, 277 W.
  With the card's own automatic curve the fan stayed at 1500–2000 rpm and the hot spot reached 85–89 °C.
- **iStat Menus** (MacPro7,1 SMBIOS): the menu bar shows `GPU 1 - Die` = hot spot and `GPU 2 - Die` = edge (see
  SMCNavi48GPU above). Restart "iStat Menus Status" after the plugin changes.

## What the installer leaves out (fixed by hand)

Done by hand on this machine after the release installer; needed again after a reinstall:

1. **4K scaled modes:** OpenCore `config.plist` → `UEFI/Output/Resolution = Max`. RDNA4FB publishes its multi-mode list
   only when the boot framebuffer is exactly 3840x2160.
2. **Metal 4:** empty root-owned files `/Library/GPUBundles/Navi48Metal.metal4-on` and `.metal4-family`.
3. **Hardware codecs:** `VTEncoderXPCService` and `VTDecoderXPCService` on the allow-list (`apps2.py --allow`).
4. **HEVC encode:** `/Library/GPUBundles/AMDRadeonVADriver2.bundle/Contents/MacOS/AMDRadeonVADriver2` linked to the
   `Navi48VADriver` binary.
5. **Early application list:** the flag file `/usr/local/navi48/nb/always-applist`.

## Building

Needed: Xcode Command Line Tools; for the kernel driver the AMD firmware tables (`src/fw/fw_table.h` and the generated
`fw_*.c`, see `kernel/navi48-bringup/Makefile`); for RDNA4FB the MacKernelSDK (not in this repository); for Metal the
Vulkan headers.

```sh
# kernel driver
cd kernel/navi48-bringup && make -j12 BUILD=build-982 all
# Accel
cd accel/navi48accel && make
# Metal (main binary only; the RADV library comes from the installed bundle)
# translator: cd translator/metal2vulkan && MACOSX_DEPLOYMENT_TARGET=12.0 cargo build --release -p n48xlate --target x86_64-apple-darwin
clang -I<vulkan-headers> -arch x86_64 -mmacosx-version-min=12.0 -fobjc-arc -O2 -Wall -Wextra -Werror \
  -DN48_LAZY=1 -DN48_9D=1 -Imetal/navi48metal -bundle -framework Foundation -framework Metal -framework IOKit \
  -framework IOSurface -o Navi48Metal metal/navi48metal/Navi48Device.m
```

Measured: in this environment the 0.0.976 source builds code that is byte-identical to the archived original 0.0.976 binary.

## Install scripts (`install/`)

The scripts are **specific to this machine** (`$HOME/rdna4-build` paths, this Mac's signing key). They are kept
as examples. The order matters; restart right after every step.

| Folder | Installs | Undo |
|---|---|---|
| `1-kernel` | Kernel 0.0.982 (EFI) + one line of the manifest | `rollback-982.sh` |
| `2-accel-metal138-startup` | Accel 0.0.15 + Metal 138 + `startup.py` + manifest | `rollback-B.sh` |
| `3-metal139-roots` | Metal 139 + `roots.txt` | `rollback-C.sh` |
| `4-metal` | Any newer Metal build (140 and 143 to 149 were installed with it) | `rollback-metal.sh <version> <backup>` |
| `5-metal141-applist-sync` | Metal 141 + the `applist-sync` job (`update-sync.sh` re-installs the job alone) | `rollback-E.sh` |
| `6-metal142` | Metal 142; "Steam Helper" taken off the allow-list again | `rollback-metal.sh 141 <backup>` |
| `7-kernel-0.0.983` | Kernel 0.0.983 (EFI) + one line of the manifest | `rollback-983.sh` |
| `8-xhci-off` | **Experiment** for the shutdown problem (did not help with XHC2 alone; removed again): hides the CPU's USB 2.0 controller (`GP19.XHC2`, 1022:15b8) from macOS through OpenCore `DeviceProperties` (`class-code` = FFFFFFFF); `all` hides XHC0 and XHC1 too. Changes OpenCore's `config.plist` only | `xhci-off-rollback.sh` |
| `9-accel-0.0.16` | Accel 0.0.16 (`/Library/Extensions`; needs **Allow**) | `rollback-accel015.sh` |
| `10-smcgpu` | SMCNavi48GPU: `install-smcgpu.sh` adds 1.0.0 + one `Kernel>Add` entry (old script: `DISK` defaults to `disk2s1`, **disk numbers change between boots**, pass the current one); `install-smcgpu11.sh` 1.1.0 + the `local.n48smu` service, finds the EFI by its partition UUID; `update-smcgpu111.sh` the later 1.1.x builds. Full EFI backup first | `rollback-smcgpu11.sh` (→ 1.0.0), `restore-efi-smcgpu.sh` |
| `11-n48temp` | `local.n48temp`: writes the register temperature and fan to `/Users/Shared/n48-temp.txt` every 3 s | `remove-n48temp.sh` |
| `parked-kernel-0.0.984` | Install / rollback for the 0.0.984 attempt above. **Not used** | — |
| `recovery` | Scripts to get back from a broken boot | — |

Things to know:

- **Manifest:** the desktop service compares the hash of every installed driver file with
  `/usr/local/navi48/desktop/manifest.json`. One changed file makes the boot "unverified" and the guard zeroes the NVRAM
  switches. `update-manifest.pl` updates the manifest with text edits only (the JSON is never re-encoded; the order of
  `drivers` matters), `check-manifest.pl` repeats the service's check.
- **Kext approval:** a changed kext under `/Library/Extensions` does not enter the kernel collection until **Allow** is
  clicked in System Settings → Privacy & Security; the kernel keeps loading the old version. Do not hide the output of
  `kmutil load -p <kext>`.
- **Boot guard:** every boot zeroes the one-boot NVRAM switches after one second and writes them back only when the boot is
  verified (about 40 s after the start). A boot that is shut down before that leaves the record at "attempted": the next
  boots come up without the native desktop and without the accelerator (`"Navi48,NativeBoot" = "off"` /
  `"failed:needs-native"`). `recovery/rearm-native.sh` arms the switches again (no file is changed); then restart.
  Leave the machine on for a minute after every boot.
- **Watcher:** when installed files change, the service closes the applications' GPU access until the next start.
  Restart right after an install.
- **Application list service:** `apps2.py` switches itself off when a boot "went down before the desktop was confirmed"
  (`apps-state/disabled.json`); every later boot then logs `{"status": "disabled"}` and an application that is not on
  the early NVRAM list is declined (seen with Iriun Webcam: no picture). `recovery/apps-reenable.sh [NAME ...]` removes
  the marker, allows the names given and restarts the service; no restart needed.
- Running the project's own installer puts everything back to 0.0.981 / 0.0.13 / 137.
- `18-kernel-0.0.988/` — kernel 0.0.988 (busy boost) on the WD disk EFI and the manifest line; `rollback-988.sh` puts 0.0.987 back. The boost itself is switched by NVRAM `navi48-boost=2` (`sudo nvram -d navi48-boost` turns it off).

## Other folders

- `patches/` — unified patches per component (kernel 976→982→983 and the parked 983→984, Accel 13→15→16, Metal 137→138→ … →175→176→ … →189→190, one patch per step (177→179 is the combined 178 + 179); 146→147 and 147→148 are the frame dump).
- `resolve-launcher/` — the workaround used before Accel 0.0.15: an interposer that shows the accelerator's parent as the
  PCI device to Resolve's `libgpudetect` only, and a launcher. No longer needed; it documents how the rule was found.
- `vram-binary-patch/` — the workaround used before the source change: a six-instruction binary patch that removes the
  VRAM cap in the 0.0.981 binary, and scripts that compare the 976 / 981 / 982 binaries. Replaced by kernel 0.0.982.
- `tests/framedump/`, `tests/varyings-job.c`, `tests/translator/` — host tools: frame-dump, probe and pass-timing readers,
  SPIR-V helpers, the bundle's varyings job on a bitcode file, bitcode → LLVM text with the bundle's own reader, and host
  tests of the canonicaliser (`canon-test.c`, `canon-hash.c`), the crash-marker rule (`retry-marker.c`) and the cache trim
  (`trim-test.c`).
- `tests/perf/`, `tests/video/`, `tests/display-modes.c` — measuring scripts (`menu-measure.sh`, `bench-rec.sh`), a fill-rate
  test, a reader for a screen recording (repeated / jumped-back frames), the display mode list.
- `tests/thermal/` — `n48temp.c` / `thmprobe.c` (register temperature and fan, root), `n48metrics.c` / `n48metrics-keep.c`
  (the driver's full reading every 2 s; `N48M_KEEP=1` waits out "busy" refusals), `smcdump.c` (SMC keys), `gputemp.m`
  (an on-screen overlay, not used any more), `setprop.m` (shows that user space cannot set a kernel object's property
  without its `setProperties`).
- `tests/opencl/` — the OpenCL work (see that section).
- `tests/geekbench/` — the measurements and checks of the Geekbench work (see that section); `kdump.m` / `ptstat.m` read Geekbench kernel sources from a local `../gbsrc`, which is not part of this repository.
- `tests/` — small test programs run on the card. The binary must be named `Resolve` (a name on the allow-list),
  otherwise the driver declines the process.

## Licence

The source is MIT licensed (`LICENSE`); see `LICENSES/` and `THIRD-PARTY.md` for third-party components and the AMD firmware.

## Boot-args into the drivers, the whole app list from the first second, Wi-Fi (24 Nov 2026)

**31 boot-args built in** (kernel 0.0.991 - 0.0.992, RDNA4FB 0.0.26, Navi48Accel 0.0.17). OpenCore's boot-args went from 47 words to
16: `-v debug=0x100 keepsyms=1 -utbacpioff` and, on the owner's decision, the power-management / clock and measurement switches
(`navi48-smu`, `-smu-704-compat`, `-smu-tools`, `-early-uclk`, `-idle-clamp`, `-ppsmc-uclk-probe`, `-ppsmc-table-probe`,
`-clock-capture`, `-smu-board-capture`, `-live-metrics`, `-post-engine-metrics`, `rdna4-card-facts`). The other 31 of the proven set
(`installer/defaults/navi48.bootargs`) are a table in `amd/n48_bootarg_defaults.h`, used by the driver's single boot-arg reader
(`amd/n48_bootarg_cache.cpp`) when the argument is absent - only when a Navi 48 (1002:7550 / 7551) is in the machine and
`navi48-nodefaults` is not set; an argument on the line always wins, and `navi48bringup=0` still disables the driver. 0.0.991 looked for
the card with `getMatchingServices`, which returns only services in the matched state - the card's own IOPCIDevice is still being matched
to this driver then, so the defaults stayed off; 0.0.992 walks the service plane. The kernel publishes `Navi48,BootDefaults`
("on (31 of 31 switches from the built-in table)") FIRST in its start and `Navi48,BootSwitches` (the value of each switch).
RDNA4FB 0.0.26: `rdna4-vbl`, `rdna4-hwcursor`, `rdna4-curmode` built in, and the 0.0.25 defaults (`rdna4-modes`, `rdna4-hidpi`) now only
on Navi 48. Navi48Accel 0.0.17 (`patches/accel-0.0.16-to-0.0.17.patch`; its source rebuilt first to the installed 0.0.16's exact code
and strings): `navi48-aux`, `navi48-metal-ws`, `navi48-m6` take 1 when the kernel says its defaults are on. `startup.py` required ten
switches on `kern.bootargs` and `apps2.py` two (`navi48-apps`, `navi48-multisession`, else the allow list is never applied): both now
take a switch that is not on the line from `Navi48,BootSwitches`. Install: `install/21-bootargs-into-drivers/` (`install-991.sh` updates
the desktop manifest: three driver entries, four file hashes, `startup.py`, `aux_sha256`; then the two /L/E kexts need the user's Allow
and must be in the Auxiliary KC before the restart; `install-992-kernel.sh`; `phase2-install.sh` + `bootargs-clean.py` remove the 31
from config.plist only while the driver says its defaults are on). Verified: boot with 16 boot-args, 31 of 31 from the table, 160 Hz,
two displays, HiDPI, Metal 4, video, allow list.

**The whole application list from the first second** (kernel 0.0.993). The early list (NVRAM `navi48-applist`, read at the start of the
boot) held 64 keys; the list had 87 names and the GPU helpers sat at 65 - 71 (`Microsoft Edge Helper (Aperitif GPU)`, the Claude,
Discord and OBS helpers), so a browser opened in the first ~2 minutes (before the service applies the list) decoded video on the CPU.
`n48applist::kMaxKeys` 64 -> 128 (the whole kernel table), property `Navi48,AppListEarlyMax`; `nb/applist.py` (guard) and
`local/applist_sync.py` (every 30 s) write as many keys as that property says (64 for an older driver). `applist_sync.py` also writes
nothing when the driver cannot be asked: during a shutdown it fell back to 64 and shrank the list the guard had just written.
Verified: "87 key(s) read from NVRAM, 87 on the allow-list at the start of the boot"; Edge opened right after login uses the GPU.
Install `install/22-applist-128/` (it checks first that NVRAM takes a 1.4 KB value).

**Wi-Fi.** The board's Wi-Fi is a Qualcomm WCN7850 / FastConnect 7800 (`17cb:1107`; the ACPI names are swapped on this board: `WN00` is
the Realtek LAN, `LN00` the Wi-Fi). Driver: [razvanccr/AirportWCN7850](https://github.com/razvanccr/AirportWCN7850) 0.0.2 (GPL-2.0;
OpenBSD `qwz(4)` on itlwm's 802.11 stack; native Wi-Fi menu, 802.11ac VHT80, WPA2, no WPA3 / 6 GHz / AirDrop), built here from source
(firmware from linux-firmware 20260309, checksums verified) - identical sections, symbols and plist to the author's release. Added to the
WD EFI with `install/23-wifi-wcn7850/install-wifi.sh` (`kext-add.py` appends the Kernel > Add entry as text and checks the result;
PlistBuddy's `Add :Kernel:Add:N dict` mis-inserted it on a copy). Verified: Wi-Fi port `en1`, 2.4 + 5 GHz scan. Bluetooth
(BluetoothWCN7850) was prepared and left out on the owner's decision.


**HDR output** (kernel 0.0.994 - 0.0.997, RDNA4FB 0.0.27 - 0.0.31, Navi48Metal 225 - 227; notes and the measurements of each stage in
`install/24-hdr/HDR_PLAN.md`). macOS offers "High Dynamic Range" for a monitor whose EDID has the CTA HDR static metadata block with
SMPTE ST 2084 - the rule is the monitor, never the card.
- *The switch in System Settings* (RDNA4FB 0.0.27, `framebuffer-0.0.31/rdna4fb-0.0.26-to-0.0.27.patch`). CoreDisplay 26.7.3 wants three
  things: the HDR block in the EDID it is given (the framebuffer hands out the base block + a CTA block with only the HDR and colorimetry
  data blocks), `supportedDynamicRangeModes` with HDR10 in `IOFBTimingRange`, and for each mode a second mode with the same detailed
  timing and dynamic range HDR10 (the "twin", id | 0x100).
- *The signal* (kernel 0.0.994 / 0.0.995, RDNA4FB 0.0.28 / 0.0.29). While macOS has a twin mode selected the bring-up kext sends the HDR
  static metadata SDP (built from the monitor's EDID: primaries, white point, peak / minimum luminance) in VPG generic slot 3 and, when
  DPCD 0x2210 lists it, a VSC SDP (RGB, BT.2020, 10 bpc; MSA MISC1 bit 6) in slot 0. Both are stopped before every rate transition
  (`dcn41_dp_hdr.c`, `navi48_dp_hdr.inc`, `Navi48DpHdr.h`). Without the VSC SDP the monitor took the BT.2020 picture for BT.709 (washed).
- *The 10-bit desktop* (kernel 0.0.996 / 0.0.997, RDNA4FB 0.0.30, Metal 225 / 226; off by default, `rdna4-hdr=255`). The 0x711 scaler
  reply lists ARGB2101010 next to ARGB8888; the plane(s) (HUBP `SURFACE_PIXEL_FORMAT` + DPP CNVC, both pipes of the 160 Hz pair) follow
  the format of the slot that is presented, and rate transitions run under a format hold at 8. The first try took the desktop down at
  boot: the Vulkan library's gate (`acd_kext_call`) passes only selectors 22..26 unchanged and refused both ways Metal 225 marked a
  10-bit present, Metal failed closed (`tests/hdr/libgate_test.c` shows it on the binary). 0.0.997 + Metal 226: the present calls are
  Metal 224's again, the format is a note of its own (selector 24, instance 0) and the kernel never refuses a present for the format.
  CoreDisplay asks for an 'l10r' surface only while EDR headroom is requested (real HDR content on screen).
- *Brightness pumping in HDR mode* (Metal 227). In HDR mode CoreDisplay composites into a working display surface and its final GPUPass
  writes the PQ picture into the scanout surfaces. Metal decided "scanout surface" by IOSurface id (the kernel's surface table, its own
  flags); the ids are reused when the surfaces are made again at the HDR switch, so the working surface was presented between the
  encoded frames. Now, while RDNA4FB says HDR is wanted, a composite presents only into a surface a final pass has targeted since HDR
  came on; 'l10r' surfaces are display surfaces only with switch bit 128.
- *No boot-arg* (RDNA4FB 0.0.31). `rdna4-hdr` is a decimal bit mask (1 EDID view, 2 timing range, 4 timing info, 8 twin modes, 16
  connection attributes, 32 HDR packet, 64 VSC packet, 128 10-bit desktop). Absent everywhere it is 127 on the cards the other built-in
  defaults apply to; 0 turns HDR off. Registry: `RDNA4,HDR`, `RDNA4,HDRSwitch`, `RDNA4,HDRSwitchSource`, `RDNA4,HDRWanted`,
  `Navi48,HDR`, `Navi48,ScanFmt`.
Install records `install/24-hdr/stage1 .. stage3d` (each with its rollback; `stage3b` holds the one-boot trial job for 255). Tests and
small tools `tests/hdr/` (`tools/hdrq.c` state, `hdrset.c` toggle, `edrtest.m` EDR content). Verified on the ASUS XG27UCS at 3840x2160
160 Hz: HDR video, HDR toggled inside a session without pumping, HDR after a restart with no NVRAM variable. Open: a retest of 255 with
Metal 227; the same id-reuse weakness is harmless outside HDR and on the HDMI instances and is left as it is.


**Video decode without the copy, 10-bit VP9, the second monitor at any rate** (kernel 0.0.998 - 0.1.2, Navi48VADriver 0.5.7 - 0.5.11;
notes and every measurement in `install/25-video-copy-free/NOTES.md`).
- *VP9 profile 2* (0.0.998, VADriver 0.5.7, `services/navi48/gva/vp9_10.plist`): YouTube's HDR streams decode in hardware (P010 target,
  `p010_mode` / `msb_mode`, context + 8 * 2 * 4096). AppleGVA refused them before ("matchFunctionOutputFormat no match (x420)").
- *The second DisplayPort monitor at any mode up to its 165 Hz pixel clock* (0.0.998, `vcn55_pure.h`): the VCN bracket compares the
  pipe-1 clock words it captured instead of the 165 Hz constants. Built and reviewed; not yet exercised at 60 Hz on the card.
- *The picture straight into the caller's surface* (0.0.999, N48V_OUT_SURFACE). The request names the locked IOSurface memory; the
  kernel wires it and the decoder's GART target is those pages, so `n48_nv12_copy` is not run. It never engaged at first: real
  surfaces are a 32-byte header, then the luma plane, rows exactly as wide as the picture, the second plane align(height, 16) rows later.
- *Real surfaces* (0.1.0, VADriver 0.5.9 / 0.5.10): the luma address may be anywhere in its page (given in the target address), pitch
  and plane distance multiples of 16 in the kernel; every write the decoder could make for the request (`surfaceReach`) must stay
  inside memory the kernel owns or wired. Proven on the card with `tests/video/tools/surftest.sh` (every picture against the software
  decoder): right for H.264, HEVC 8/10-bit, VP9; WRONG pictures when the pitch is not a multiple of 128 samples (960, 1088), so the
  plug-in asks only for those (0.5.11) and copies the others.
- *Wiring once* (0.1.1): wiring and walking ~3000 pages for every 4K picture cost more than the copy. A cache keeps a session's
  surfaces wired (64 entries, released when unused for 2 s by its own timer, at DESTROY and at client close; lock-free claim protocol,
  `vcn_service_native.inc`). 4K60: 12.5 % -> 7.8 %, but 1080p and decode-only speed were still behind the copy.
- *Mapping once* (0.1.2): what was left was the page-table writes of pointing the slot's GART window at the surface and back (130 ns a
  PTE through BAR0, 0.27 us per page and picture). The GART is 512 MiB now (upstream's default; page table 1 MiB at vramBase +
  0x700000) and every cached surface gets its own GART range once (`vcn_service_backend.inc`, the surface arena); unmapping goes
  through the service context before the pages are unwired.
Measured on 0.1.2 (VTDecoderXPCService, YouTube VP9 60 fps): 4K 2.9 % (copy 12.5 %), 1080p 2.1 % (copy 3.1 %); decode-only H.264 4K
208 fps (192), HEVC 1440p 488 (425), H.264 1080p 645 (590). Switch files: `/private/tmp/n48va-nosurface` (copy path for new
sessions), `n48va-hash` (log a hash of each session's first 24 pictures). Install records `install/25-video-copy-free/stage998 ..
stage102`, each with its rollback. Open items in `docs/ROADMAP.md`.


## RX 9060 XT (Navi 44) to a desktop with hardware video, any-panel HiDPI, write-combining (24 - 25 Nov 2026)

Kernel 0.1.3 - 0.1.9, RDNA4FB 0.0.32 - 0.0.34, installer / services / RDNA4 Settings / RDNA4 Report, tester packages rc4l - rc4r.
The day by day record with every measurement is `docs/NAVI44_NOTES.md`; the open work is in `docs/ROADMAP.md`.

| Version | What |
|---|---|
| Kernel 0.1.3 | **Write-combining for VRAM stores** (`src/amd/n48_wc.inc`): PAT entry 6 = WC on every CPU, as stock XNU has it (the OpenCore "Fix PAT" patch leaves all entries WB). H.264 4K decode 208 -> 320 fps. |
| Kernel 0.1.4 - 0.1.6 | **Navi 44 tester steps on the current tree** (re-created from the rc4k 0.0.981 binary): tester desktop switch (`card_profile.h`), native boot deferred until RDNA4FB has matched, the Navi 44 SMU identity (PMFW 0x664700), the card's own name, the read guard for ODM_MEM_PWR_CTRL2 (register 0x52ef freezes Navi 44; RX4Darwin PR #17, BSD-3). 0.1.6: `n48captureboot::Board::valid()` accepts any 0x7590 as rc4k did (0.1.4 / 0.1.5 stopped every RX 9060 XT at SMUInit), and a tester step that reaches the SMU runs the full setup. |
| Kernel 0.1.5 | **Rate plans by pipe** (`dcn/navi48_dp2_rate_pure.h`: pipe and lane parameters; pipe 1 plans proven identical, `tests/g1/pipe_param_test.cpp`) and the **main display's rate list on an unqualified monitor** (`dcn/navi48_main_rate.inc`, `Navi48MainRates.h`, NVRAM `navi48-mainrates=1`, default off; never run on a card). |
| Kernel 0.1.7 | NVRAM `navi48-gfxmax=1` waives the 200 MHz GFX maximum on Navi 44 too (`kernel_smu_704_boot.inc`). |
| Kernel 0.1.8 | GFX clock gating also for GC 12.0.0 (Linux soc24.c gives 12.0.0 and 12.0.1 the same cg_flags). |
| Kernel 0.1.9 | **Hardware video on a foreign main display** (`vcn_runtime_pure.h` displayReason: activity bit 2, pixel clock <= 533.25 MHz, any steady rate with the idle DCF divider; `tests/vcn_foreign_test.cpp`); an untouched DAL mailbox counts as idle (`vcn_runtime_smu.inc`). |
| RDNA4FB 0.0.32 - 0.0.34 | probe() takes 0x7590; **HiDPI drawing sizes for any panel** (`src/hidpigen.hpp`, `tests/hidpigen_test.cpp`; the qualified 3840 x 2160 monitor keeps its fixed table); the main-rates provider. 0.0.34: the sizes and the aperture are set up after the console framebuffer is known (0.0.33 did it before: no HiDPI at all). Kept as `framebuffer-0.0.34/rdna4fb-0.0.31-to-0.0.34.patch`. |
| Installer | Metal 4 marker files, the AMDRadeonVADriver2 link (HEVC encode), `always-applist`, `navi48-fan-zero=1` (a known fan policy: without one the 160 Hz round and hardware video at 160 Hz are refused), `navi48-boost=2`, VideoToolbox services and benchmark helpers on the allow-list, roots for Riot Games, the app-list sync service; **the EFI's anchor is rebuilt when it belongs to another signing chain** (a tester's WindowServer refused the Metal bundle: "mapping process is a platform binary, but mapped file is not"). |
| Boot guard | A card with an unproven profile has no qualified monitor: its foreign-display native boot is verified by the desktop service's receipt like any other (`nb/nbguard.sh`); `defaults/navi44.always` = `always`, `always-applist`. |
| RDNA4 Settings | RX 9060 XT steps 4 - 7: desktop (stays on), + full graphics clock, + idle fix and clock gating, + hardware video. No fan choices on an unproven card. |
| RDNA4 Report | WindowServer crash reports, the Metal driver's lines, service logs, `trust.txt` (anchor against the bundle's signing root), the clock / video switches, the guard's record, `probe.txt` from `tools/n48probe` (GPU temperature, fan, display clock words, firmware mailboxes; register reads only). |

Results on two testers' machines (same board model, Sapphire 1da2:a493): Geekbench 7 Metal 89 469 and 97 573 without the cap; 35 - 43 C
at the desktop with the fans stopped; hardware decode sessions from QuickTime, Safari and Edge at 2560 x 1440 @ 60. Open there: 4K60 VP9
in Chromium browsers stays in software.
Install records for the reference machine: `install/26-navi44-monitors-video/` (kernel 0.1.5 + RDNA4FB 0.0.33, RDNA4FB 0.0.34, kernel 0.1.9).

**Sleep (dark state, S3 probe, the card's state after S3) and the BO table** (kernel 0.1.10 - 0.1.16, RDNA4FB 0.0.35 - 0.0.37,
Navi48Metal 228; measurements in `docs/SLEEP_S3.md`, the BO table in `radv-bo-table/README.md`).

| Version | What |
|---|---|
| RDNA4FB 0.0.36 | A kernel assertion against **idle sleep** (`createPMAssertion`, `initForPM` / `stop`): under the driver's sleep veto macOS still started an idle sleep and left the main display dark. (0.0.35 tried `kIOPMPreventIdleSleep`, which xnu ignores from a third-party driver.) |
| Kernel 0.1.10 | **Apple menu > Sleep** under the veto = the dark state: `capability_notice_ignorable` keeps the boot DPM tables when the CPU capability is on both sides (`amd/smu_boot_dpm.h`, `tests/capnotice_test.cpp`). |
| Kernel 0.1.11, 0.1.13, RDNA4FB 0.0.37 | `navi48-s3probe=1`: one identify-only boot (the driver does not attach, RDNA4FB holds no veto) to measure the platform's own S3; 0.1.13 disarms the switch by write + read back. |
| Kernel 0.1.14 | `navi48-s3probe=2`: the S3 witness (`src/s3_witness.inc`, `amd/n48_s3ev_pure.h`, `tests/s3ev_test.cpp`, 38 checks). |
| Kernel 0.1.15 | The witness reads the card's state around the sleep (13 registers through BAR5, read only; one VRAM test page). |
| Kernel 0.1.16, Metal 228 | **BO table and VA map table 16384 per session**; map scans stop at a high-water mark. |

Patches: `patches/kernel-0.1.9-to-0.1.10-capnotice-darkstate.patch`, `patches/kernel-0.1.9-to-0.1.16.patch`,
`framebuffer-0.0.37/rdna4fb-0.0.34-to-0.0.37.patch`. Install records: `install/27-sleep-probe-bo-table/`.
