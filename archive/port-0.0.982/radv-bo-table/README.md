# The BO table: 4096 -> 16384 handles per session (kernel 0.1.16, Navi48Metal 228)

**Symptom.** Microsoft Edge 158 stutters on a heavy page (a live video page with many images): one helper thread at 100 % CPU.

**Cause.** A session of the native route could hold 4095 buffer objects (`N48N_MAX_BOS`). Edge's GPU process (Skia Graphite on
Dawn on Metal) reached that (4095 BOs = 2073 MiB VRAM + 199 MiB GTT, 658 host imports), the kernel refused the next allocation
("memory refused: the session's BO table is full"), Metal returned nil for newTexture / newBuffer, Dawn reported OutOfMemory
and lost the device, the GPU process exited; after three exits Edge composites in software for the rest of that run.

**How to recognise it.** `ps`: an Edge helper with `--type=gpu-process` and a young run time at ~100 %; Crashpad dumps in
`~/Library/Application Support/Microsoft Edge/Crashpad/completed/` whose strings contain "Failed to allocate texture" /
"Buffer allocation failed" / "[Device] is lost"; the kernel log line above.

**Change.**
- Kernel 0.1.16: `N48N_MAX_BOS` 16384 (`src/Navi48NativeABI.h`), `kMaxMaps` 16384 (`src/amd/native_s1c_pure.h`), and
  `Session::mapsHi`, a high-water mark: every scan of the VA map table stops there (it is trimmed at close), so mapping,
  unmapping and submitting cost what they cost before for a session with few mappings. A session record grows by ~2.3 MiB.
- Mesa port: the same constant sizes `struct acd_core::bos[]` and bounds the handle checks
  (`mesa/new-files/include/darwin/navi48_native_abi.h`, changed here). There is no Mesa build tree on the reference machine, so
  the shipped `libvulkan_radeon.dylib` gets the same change as nine immediate edits: `patch-radv-bo16k.py` (each site is
  checked byte for byte; the table is the last member of the calloc'ed struct, at offset 0x68).
- Navi48Metal 228 = 227 with that library and `CFBundleVersion` 228; the bundle's own code is unchanged.
- A patched library on an older kernel behaves as before; an unpatched library on kernel 0.1.16 still stops at 4093.

**Test.** `bocount.c` (build under an allow-listed name: `clang -arch x86_64 -I <vulkan headers> -o Resolve bocount.c`):
`Resolve <libvulkan_radeon.dylib> [target]` holds that many 64 KiB memories at once, twice.

| | kernel 0.1.15 | kernel 0.1.16 |
|---|---|---|
| library of Metal 227 | refused at 4093 | refused at 4093 |
| library of Metal 228 | refused at 4093 | 12000 of 12000 twice; refused cleanly at 16381 with target 20000 |

Metal feature suite on Metal 228: 54 / 54. Edge on the page that showed the problem: the GPU process stays up, no refusal in
the kernel log (26 Nov 2026). The next limit of a session after this one is its page-table cap (32 MiB; 2562 table pages were
in use at 4095 BOs).
