# How a release is made, and how to check one

[← Back to the README](../README.md)

## What is in the DMG

`RDNA4-macOS-<version>.dmg` holds three apps (Install, Report, Uninstall), `READ FIRST.txt`, `README.txt`, `LICENSES` and `Tools`.
Everything the installer copies is inside `RDNA4 Install.app/Contents/Resources/Installer/payload/` (the installer's own
scripts, `apps/` and `SHA256SUMS` sit one level up, in `Installer/`):

| Payload path | What | Where it comes from |
|---|---|---|
| `EFI-Kexts/Navi48Bringup.kext` | the kernel driver | `kernel/navi48-bringup` (`make`) |
| `Extensions/Navi48Accel.kext` | the accelerator personality | `accel/navi48accel` |
| `Extensions/RDNA4FB.kext` | the boot / console framebuffer | `framebuffer/rdna4fb` |
| `GPUBundles/Navi48Metal.bundle` | the Metal driver | `metal/navi48metal/build.sh` (with `translator/metal2vulkan` and Mesa RADV built from `mesa/`) |
| `GPUBundles/Navi48VADriver.bundle` | the video bridge | `video/va-bridge` (`make bundle`) |
| `VideoPlugIns/Navi48AV1Decoder.bundle` | the AV1 / VP9 VideoToolbox plug-in | `video/vtav1/build.sh` |
| `navi48/libn48xlate.dylib` | the shader translator | `translator/metal2vulkan` (`cargo build --release -p n48xlate`) |
| `navi48/` (scripts, `desktop/`, `nb/`, `apps/`, `vrr/`, `vulkan/`, `gva/`) | boot-time services | `services/navi48`, `tools/vrr`, `tools/n48probe` |
| `LaunchDaemons/`, `LaunchAgents/` | the services' launchd jobs | `services/` |
| `defaults/` | boot-args and NVRAM defaults per card | `installer/defaults` |
| `../*.sh`, `../apps/`, `../rdna4-startup.nsh` (in `Installer/`) | the installer itself | `installer/` |
| `EFI-Kexts/Lilu.kext`, `EFI-Kexts/AMFIAnchor.kext` | third-party kexts, unmodified | acidanthera / b00t0x releases (see `THIRD-PARTY.md`) |
| `EFI-Tools/OpenShell.efi` | the boot-menu "remove the driver" entry | the OpenCore release, unmodified |
| `tools/rcodesign` | signs the GPU bundles with this Mac's own key | rcodesign 0.29.0 (Gregory Szorc), unmodified |
| `python/` | the Python the services run on (a clean macOS has none) | a relocatable CPython build, unmodified |
| `navi48/spirv-val` | SPIR-V validator used by the translator service | SPIRV-Tools, unmodified |

`Installer/SHA256SUMS` lists every file above with its SHA-256. The installer checks the whole list before it changes anything
and refuses a file that is missing, changed or not on the list.

## How a release is built

Each release is the previous release's folder with the components that changed replaced, put together by
[`installer/build-release.sh`](../installer/build-release.sh):

```bash
installer/build-release.sh --base "/path/to/RDNA4 0.1.1" --version 0.1.2 --out /tmp/rel-0.1.2 \
  --readfirst "READ FIRST 0.1.2.txt" \
  --swap EFI-Kexts/Navi48Bringup.kext=kernel/navi48-bringup/build/Navi48Bringup.kext \
  --swap Extensions/Navi48Accel.kext=accel/navi48accel/build/Navi48Accel.kext \
  --file navi48/desktop/startup.py=services/navi48/desktop/startup.py
```

It copies the base, swaps the components (each must carry a valid signature), rewrites `SHA256SUMS`, signs
`RDNA4 Install.app` ad hoc, verifies every bundle of the project and writes the DMG plus `SHA256SUMS-<version>.txt`.
Run on the 0.1.1 release with the three components above, it reproduces the published 0.1.2 release folder file for file.

## How to check a release yourself

1. **The download.** Compare the DMG's SHA-256 with `SHA256SUMS.txt` on the release page:
   `shasum -a 256 RDNA4-macOS-0.1.2.dmg`.
2. **The installer's files.** Open the DMG and run, inside `RDNA4 Install.app/Contents/Resources/Installer`:
   `shasum -a 256 -c SHA256SUMS` (every line must say OK; the installer does the same before it starts).
3. **The kernel driver against this source.** Build it at the release's commit and compare the machine code:

   ```bash
   git checkout v0.1.2
   make -C kernel/navi48-bringup MKSDK=/path/to/MacKernelSDK
   tools/release/same-code.sh kernel/navi48-bringup/build/Navi48Bringup.kext \
     "/Volumes/RDNA4 0.1.2/RDNA4 Install.app/Contents/Resources/Installer/payload/EFI-Kexts/Navi48Bringup.kext"
   ```

   The two files' SHA-256 differ (a kext built with debug information gets a new UUID on every build), so
   `same-code.sh` compares the disassembled instructions without their addresses. For 0.1.2 the result is `SAME CODE`:
   the published kernel driver is exactly what this repository's source compiles to.

## Limits

- The kexts and GPU bundles are signed ad hoc; the GPU bundles are signed again on each Mac with a key made there.
  There is no Apple Developer ID signature or notarisation (macOS asks for right-click -> Open the first time).
- `make-release-key.sh` and signed `SHA256SUMS.sig` files exist in the installer, but releases so far are not signed
  with a project key.
- Third-party binaries (Lilu, AMFIAnchor, OpenShell, rcodesign, Python, SPIRV-Tools) are copied unmodified from their
  releases; check them against those releases' own hashes.
