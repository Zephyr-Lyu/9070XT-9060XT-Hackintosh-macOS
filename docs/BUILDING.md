# Repository layout and building

[← Back to the README](../README.md)

## Repository layout

| Folder | What | Licence |
|---|---|---|
| `kernel/navi48-bringup` | `Navi48Bringup.kext`: the kernel driver (PSP, SMU, GFX, SDMA, MES, display, VCN, memory, Apple accelerator glue) | MIT / BSD-3 base, per file |
| `kernel/dcn41`, `kernel/dml` | display engine and AMD display mode library pieces | MIT (AMD) |
| `kernel/xlat12`, `kernel/shadercache` | GPU command / shader translation helpers used by the kernel | MIT |
| `kernel/navi48-bringup/firmware` | AMD firmware files from linux-firmware | AMD redistributable licence |
| `framebuffer/rdna4fb` | `RDNA4FB.kext`: the console / boot framebuffer | BSD-3-Clause |
| `accel/navi48accel` | `Navi48Accel.kext`: the accelerator personality macOS attaches to | MIT / BSD-3 |
| `metal/navi48metal` | `Navi48Metal.bundle`: the Metal driver loaded into applications and WindowServer | MIT |
| `translator/metal2vulkan` | Metal shader (AIR) -> SPIR-V translator, built as `libn48xlate.dylib` | LGPL-3.0-or-later |
| `mesa` | patches for Mesa RADV (Vulkan) on Darwin, against Mesa commit `f5cb8ee032a` | MIT |
| `video/va-bridge` | `Navi48VADriver.bundle`: the bridge between Apple's video frameworks and the card's VCN | MIT |
| `video/vtav1` | `Navi48AV1Decoder.bundle`: the VideoToolbox decoder plug-in for AV1 and VP9 (Safari, Edge, Chrome) | MIT |
| `video/av1-tools` | developer tools: decode an IVF file on the card and compare each picture with FFmpeg | MIT |
| `services` | boot-time services (boot guard, desktop start, video capabilities, application allow-list) | MIT |
| `installer` | the one-click installer, settings, report and uninstall apps | MIT |
| `tools/navi4xprobe` | a read-only identification kext for testers with new cards | MIT |
| `tools/rdna4-control` | `RDNA4 Control.app`: fan curve editor, live hot spot / fan graph and menu-bar readout, busy boost, GPU clock floor, AV1 / Safari video status (DMG in Releases) | MIT |
| `tools/youtube-av1` | `youtube-prefer-av1.user.js`: optional Tampermonkey script that makes YouTube send AV1 to Edge / Chrome at the larger sizes too; video plays on the card without it (from wh0ami7/vcn-video-decoders) | MIT |
| `tools/adobe-amd` | Adobe AMD Fix: automatic MKL patch so Photoshop / Premiere / Media Encoder run on AMD Ryzen, re-applied after every Adobe update; optional AdobeWatch (DMG in Releases) | MIT |
| `tools/smcnavi48gpu` | `SMCNavi48GPU.kext` (VirtualSMC plugin: GPU temperatures as SMC keys) and the `n48smu` service that feeds it | MIT |
| `tools/depth10` | switch the main display between 24-bit and 30-bit colour | MIT |
| `tools/vrr` | VRR helpers: restore Adaptive-Sync on the second display after login, list a display's modes | MIT |
| `tools/n48probe` | read-only temperature, fan and display-clock readout used by **RDNA4 Report** | MIT |
| `docs` | design notes (RX 9060 XT plan, fan code review) | MIT |
| `tests/card` | the Metal test suite that runs on the card (`tests/card/README.md`) | MIT |
| `tools/framedump` | readers for the Metal frame dump, pixel probe and pass timing | MIT |
| `archive/port-0.0.982` | the earlier 0.0.982 port and its one-machine install steps, kept as a record (not built or installed) | MIT |

## Building (developers)

Requirements: macOS 26 on x86_64, Xcode command-line tools, [MacKernelSDK](https://github.com/acidanthera/MacKernelSDK),
Rust (for the translator), a Mesa checkout at commit `f5cb8ee032a` with `mesa/radv-darwin.patch` applied and the files in
`mesa/new-files/` added, meson + ninja.

```bash
make -C kernel/navi48-bringup all BUILD=build MKSDK=/path/to/MacKernelSDK
```

Each component folder has its own `Makefile` or `build.sh` (the Metal bundle: `metal/navi48metal/build.sh`,
which builds `libn48xlate.dylib` from `translator/metal2vulkan` and takes the RADV library from `N48_RADV_LIB`).

### Sources of the Metal bundle

`metal/navi48metal/SOURCES` lists the Objective-C files of `Navi48Metal.bundle` in link order; `build.sh`
compiles each to an object and links them.

| File | What it holds |
|---|---|
| `Navi48Internal.h` | the one header the files include. It includes the topic headers `Navi48InternalBase.h`, `Navi48InternalDevice.h`, `Navi48InternalDisplay.h`, `Navi48InternalResources.h`, `Navi48InternalPipelines.h`, `Navi48InternalCommands.h` and `Navi48InternalMetal4.h` in that order, which hold every declaration the files share: includes, macros, types, class interfaces, and the declaration of each name that more than one file uses (`N48_SHARED` = visible inside the bundle only) |
| `Navi48Core.m`, `Navi48CoreDevice.m`, `Navi48CoreImport.m` | shared helpers and state: logging, switches, admission; the Vulkan entry points, the RADV device and queue, memory and descriptor pools; IOSurface imports, VRAM shadows, the live-import ledger, one-shot command buffers |
| `Navi48CoreDisplay.m`, `Navi48CoreScanout.m`, `Navi48CorePresent.m` | the display path: the display-surface rules and the kernel's scanout calls; display surfaces in VRAM, classification, the plane acquire; the DP private-copy plan, copy and completion |
| `Navi48CoreResources.m` | AIR dump and cache keys, resource completion for OpenGL clients, Managed-buffer twins |
| `Navi48Buffer.m`, `Navi48Texture.m`, `Navi48TextureClass.m` | `MTLBuffer`; texture helpers; `MTLTexture` and the IOSurface imports |
| `Navi48HeapSampler.m` | `MTLHeap`, `MTLSamplerState`, `MTLDepthStencilState`, fences |
| `Navi48Pipelines.m`, `Navi48PipelineStates.m` | shader translation, linked functions, libraries, reflection, descriptor set layouts; render and compute pipeline states |
| `Navi48CommandBuffer.m`, `Navi48CommandBufferClass.m`, `Navi48EncoderShared.m` | `MTLCommandQueue`, batched submission, IOSurface coherency; `MTLCommandBuffer` (encode, commit, present); what the encoders share, the frame dump |
| `Navi48RenderEncoder.m`, `Navi48ComputeBlit.m` | the render encoder; the compute and blit encoders |
| `Navi48Metal4.m` | Metal 4 objects: registry, argument tables, residency sets |
| `Navi48Device.m` | the `MTLDevice` itself (the bundle's principal class) and argument encoders |
| `Navi48Features.m` | feature modules implemented in `.inc` files (mesh, tessellation, ray tracing, counters) |

Two rules keep the files one program:

- A function or variable used by more than one file is defined once, without `static`, and declared in
  `Navi48Internal.h` (one of its topic headers) with `N48_SHARED`.
- State must have one copy. A `static` variable in a header that every file includes would exist once per file,
  and a file that only reads it would never see another file's write. Such a variable is declared
  `N48_SHARED extern` under `#ifdef N48_SHARED` (with the `static` form under `#else`, for a host test that
  includes the header alone) and defined in one file. A header function that keeps a `static` variable of its
  own (the translation engine of `n48_xlate.h`, for example) is called from one file only, for the same reason.
  `make lint` checks the sources for the first case (`tools/dev/check-metal-state.py`), and `build.sh` checks
  the objects for both (`metal/navi48metal/check-parts.sh`).

Tests run on any Mac and never touch the GPU:

```bash
make test              # kernel, xlat12, Metal bundle, VA bridge, installer and services host tests
make test-translator   # the Rust shader translator (needs cargo; SPIR-V Tools' spirv-val on PATH)
make lint              # shell / Python syntax, plus shellcheck when installed
```

GitHub Actions runs the same checks on every push to `main` and on every pull request (`.github/workflows/ci.yml`).

Built binaries are not stored in this repository; the release DMG carries them. Exceptions: AMD firmware (the `.bin` files in
`kernel/navi48-bringup/firmware/`; the build turns them into C arrays in `src/fw/`, which are not stored, except the
shader blobs, the shader cache and the VCN array there), documentation images, and one compressed LLVM module the translator embeds
(`translator/metal2vulkan/src/mpp267/impl.ll.lzfse`).

Comments that mention unpublished design notes (`D4-PRIME-FIXES.md`, `notes/*.md`, "an internal design note"): see
[DESIGN-NOTES.md](DESIGN-NOTES.md).

The `/private/tmp/n48*` test switches the code reads are listed in [DEBUG-SWITCHES.md](DEBUG-SWITCHES.md)
(generated by `tools/dev/list-switches.py`; `make lint` fails when it is out of date).
The boot-arguments and NVRAM variables the drivers know are listed in [BOOT-SWITCHES.md](BOOT-SWITCHES.md)
(generated by `tools/dev/list-boot-switches.py`, checked by `make lint` in the same way).
