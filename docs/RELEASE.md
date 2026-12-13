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
The installer's own scripts and its applets come from the base release too. `--installer-file n48-install-root.sh=installer/n48-install-root.sh`
puts this repository's script in, and `--applet "RDNA4 Install.app=installer/apps/install.applescript"` compiles an applet again
from its source (`osacompile`); without them a fix in those files reaches no package.
0.1.3 is 0.1.2 with the kernel driver and the Metal bundle built from this repository and the installer script of `main`:

```bash
installer/build-release.sh --base "/path/to/RDNA4 0.1.2" --version 0.1.3 --out /tmp/rel-0.1.3 \
  --readfirst "READ FIRST 0.1.3.txt" \
  --swap EFI-Kexts/Navi48Bringup.kext=kernel/navi48-bringup/build/Navi48Bringup.kext \
  --swap GPUBundles/Navi48Metal.bundle=<the 0.1.2 bundle with Contents/MacOS/Navi48Metal from metal/navi48metal/build.sh> \
  --file ../n48-install-root.sh=installer/n48-install-root.sh
```

0.1.4 is 0.1.3 with the kernel driver (0.1.159), the framebuffer driver (0.0.61) and the application service of this repository:

```bash
installer/build-release.sh --base "/path/to/RDNA4 0.1.3" --version 0.1.4 --out /tmp/rel-0.1.4 \
  --readfirst "READ FIRST 0.1.4.txt" \
  --swap EFI-Kexts/Navi48Bringup.kext=kernel/navi48-bringup/build/Navi48Bringup.kext \
  --swap Extensions/RDNA4FB.kext=framebuffer/rdna4fb/build/RDNA4FB.kext \
  --file navi48/apps/apps2.py=services/navi48/apps/apps2.py
```

0.1.5 is 0.1.4 with the kernel driver (0.1.160); the kext put in is the build that ran the card tests:

```bash
installer/build-release.sh --base "/path/to/RDNA4 0.1.4" --version 0.1.5 --out /tmp/rel-0.1.5 \
  --readfirst "READ FIRST 0.1.5.txt" \
  --swap EFI-Kexts/Navi48Bringup.kext=kernel/navi48-bringup/build/Navi48Bringup.kext
```

0.1.6 is 0.1.5 with the kernel driver (0.1.161) and the framebuffer driver (0.0.62), each built from a clean copy of the source:

```bash
installer/build-release.sh --base "/path/to/RDNA4 0.1.5" --version 0.1.6 --out /tmp/rel-0.1.6 \
  --readfirst "READ FIRST 0.1.6.txt" \
  --swap EFI-Kexts/Navi48Bringup.kext=kernel/navi48-bringup/build/Navi48Bringup.kext \
  --swap Extensions/RDNA4FB.kext=framebuffer/rdna4fb/build/RDNA4FB.kext
```

0.1.7 is 0.1.6 (the package with pull requests #8 and #9) with the kernel driver (0.1.166), the framebuffer driver (0.0.63), the
Metal driver (290), four service files, the installer script (all six copies) and the Install app compiled from its source:

```bash
installer/build-release.sh --base "/path/to/RDNA4 0.1.6" --version 0.1.7 --out /tmp/rel-0.1.7 \
  --readfirst "READ FIRST 0.1.7.txt" \
  --swap EFI-Kexts/Navi48Bringup.kext=kernel/navi48-bringup/build/Navi48Bringup.kext \
  --swap Extensions/RDNA4FB.kext=framebuffer/rdna4fb/build/RDNA4FB.kext \
  --swap GPUBundles/Navi48Metal.bundle=<the 0.1.6 bundle with Contents/MacOS/Navi48Metal from metal/navi48metal/build.sh, version 290> \
  --file navi48/apps/apps2.py=services/navi48/apps/apps2.py --file navi48/apps/allow.txt=services/navi48/apps/allow.txt \
  --file navi48/gva/gva-boot.py=services/navi48/gva/gva-boot.py --file navi48/n48-bootlog.sh=services/navi48/n48-bootlog.sh \
  --installer-file n48-install-root.sh=installer/n48-install-root.sh \
  --applet "RDNA4 Install.app=installer/apps/install.applescript"
```

0.1.8 is 0.1.7 with the kernel driver (0.1.168) and the Metal driver (293; the first 0.1.8 package of the same day held 292):

```bash
installer/build-release.sh --base "/path/to/RDNA4 0.1.7" --version 0.1.8 --out /tmp/rel-0.1.8 \
  --readfirst "READ FIRST 0.1.8.txt" \
  --swap EFI-Kexts/Navi48Bringup.kext=kernel/navi48-bringup/build/Navi48Bringup.kext \
  --swap GPUBundles/Navi48Metal.bundle=<the 0.1.7 bundle with Contents/MacOS/Navi48Metal from metal/navi48metal/build.sh, version 293>
```

0.1.9 is 0.1.8 (as replaced on 12 Dec 2026, Metal 293) with the kernel driver (0.1.169) and RDNA4FB (0.0.64):

```bash
installer/build-release.sh --base "/path/to/RDNA4 0.1.8" --version 0.1.9 --out /tmp/rel-0.1.9 \
  --readfirst "READ FIRST 0.1.9.txt" \
  --swap EFI-Kexts/Navi48Bringup.kext=kernel/navi48-bringup/build/Navi48Bringup.kext \
  --swap Extensions/RDNA4FB.kext=framebuffer/rdna4fb/build/RDNA4FB.kext
```

0.1.10 is 0.1.9 with the kernel driver (0.1.171), the Metal driver (294: the 0.1.9 bundle with `Contents/Resources/libn48xlate.dylib`
from `translator/metal2vulkan`) and the video decoder (0.5.13, `make -C video/va-bridge n48rel`):

```bash
installer/build-release.sh --base "/path/to/RDNA4 0.1.9" --version 0.1.10 --out /tmp/rel-0.1.10 \
  --readfirst "READ FIRST 0.1.10.txt" \
  --swap EFI-Kexts/Navi48Bringup.kext=kernel/navi48-bringup/build/Navi48Bringup.kext \
  --swap GPUBundles/Navi48Metal.bundle=<the 0.1.9 bundle with Contents/Resources/libn48xlate.dylib from translator/metal2vulkan, version 294> \
  --swap GPUBundles/Navi48VADriver.bundle=video/va-bridge/build/rel/Navi48VADriver.bundle
```

The translator's daemon copy (`navi48/libn48xlate.dylib`) is the one of 0.1.9.

## How to check a release yourself

1. **The download.** Compare the DMG's SHA-256 with `SHA256SUMS.txt` on the release page:
   `shasum -a 256 RDNA4-macOS-0.1.2.dmg`.
2. **The installer's files.** Open the DMG and run, inside `RDNA4 Install.app/Contents/Resources/Installer`:
   `shasum -a 256 -c SHA256SUMS` (every line must say OK; the installer does the same before it starts).
3. **The drivers against this source.** Build them at the release's commit and compare the machine code with the
   files in the DMG (`P` = `/Volumes/RDNA4 0.1.2/RDNA4 Install.app/Contents/Resources/Installer/payload`):

   ```bash
   git checkout v0.1.2
   make -C kernel/navi48-bringup MKSDK=/path/to/MacKernelSDK
   tools/release/same-code.sh kernel/navi48-bringup/build/Navi48Bringup.kext "$P/EFI-Kexts/Navi48Bringup.kext"
   make -C framebuffer/rdna4fb MKSDK=/path/to/MacKernelSDK
   tools/release/same-code.sh framebuffer/rdna4fb/build/RDNA4FB.kext "$P/Extensions/RDNA4FB.kext"
   ```

   The build files of RDNA4FB and Navi48Accel were fixed after v0.1.2 (they pointed at developer-only folders), and
   their sources changed since only in comments: for 0.1.2, build those two from `main`.

   Builds with debug information get a new UUID every time, so their SHA-256 never match. `same-code.sh` compares the
   disassembled instructions without their addresses (and without the build date / time some code embeds);
   `same-functions.py` does the same function by function and names any function that differs.

   | Binary in 0.1.2 | Built from this repository | Result |
   |---|---|---|
   | `Navi48Bringup.kext` 0.1.158 | `kernel/navi48-bringup` | SAME CODE |
   | `RDNA4FB.kext` 0.0.60 | `framebuffer/rdna4fb` | SAME CODE (249 / 249 functions) |
   | `Navi48Accel.kext` 0.0.25 | `accel/navi48accel` (needs the layout of your Mac's Apple accelerator family first: `accel/ioaccel-layout/README.md`) | SAME CODE (343 / 343 functions) |
   | `Navi48Metal.bundle` executable | `metal/navi48metal` (`clang` line in `build.sh`) | SAME CODE (2762 / 2762 functions) |

   | Binary in 0.1.3 | Built from this repository | Result |
   |---|---|---|
   | `Navi48Bringup.kext` 0.1.158 | `kernel/navi48-bringup` (sources split into four files) | SAME FUNCTIONS (5010 / 5010) |
   | `Navi48Metal.bundle` executable 286 | `metal/navi48metal/build.sh` (sources split into 21 files) | same exported (1067) and undefined (431) symbols, ObjC classes (107) and methods (1864), state and constructor order as the 0.1.2 build; functions differ only by inlining across the new file borders |
   | `RDNA4FB.kext`, `Navi48Accel.kext` | as in 0.1.2 | unchanged files; `accel/navi48accel` now writes its real version (0.0.25) into the kmod info, the 0.1.2 binary carries 0.0.17 there (data only) |

   | Binary in 0.1.4 | Built from this repository | Result |
   |---|---|---|
   | `Navi48Bringup.kext` 0.1.159 | `kernel/navi48-bringup` | SAME CODE as the build that ran the card tests of 10 Dec 2026 (only the version in `Info.plist` differs) |
   | `RDNA4FB.kext` 0.0.61 | `framebuffer/rdna4fb` | SAME CODE as the build that ran those tests |
   | everything else | as in 0.1.3 | unchanged files |

   | Binary in 0.1.5 | Built from this repository | Result |
   |---|---|---|
   | `Navi48Bringup.kext` 0.1.160 | `kernel/navi48-bringup` | the file in the DMG is the build that ran the card tests of 10 Dec 2026 (a sleep and wake, a main move after it); a build from a clean copy of the commit is SAME CODE |
   | everything else | as in 0.1.4 | unchanged files |

   | Binary in 0.1.6 | Built from this repository | Result |
   |---|---|---|
   | `Navi48Bringup.kext` 0.1.161 | `kernel/navi48-bringup` | the file in the DMG is the build that ran the start-up on the test Mac on 11 Dec 2026; a build from a clean copy of the commit is SAME CODE |
   | `RDNA4FB.kext` 0.0.62 | `framebuffer/rdna4fb` | the same: the file that ran that start-up, and SAME CODE as a build from a clean copy of the commit |
   | everything else | as in 0.1.5 | unchanged files |

   | Binary in 0.1.7 | Built from this repository | Result |
   |---|---|---|
   | `Navi48Bringup.kext` 0.1.166 | `kernel/navi48-bringup` | the file in the DMG is the build that ran the start-ups on the test Mac on 11 Dec 2026; a build from a fresh clone of the release commit is SAME CODE |
   | `RDNA4FB.kext` 0.0.63 | `framebuffer/rdna4fb` | the same: the file that ran those start-ups, and SAME CODE as a build from a fresh clone |
   | `Navi48Metal.bundle` executable 290 | `metal/navi48metal/build.sh` | the file that ran those start-ups; not compared with a second build |
   | everything else | as in 0.1.6 | unchanged files |

   | Binary in 0.1.8 | Built from this repository | Result |
   |---|---|---|
   | `Navi48Bringup.kext` 0.1.168 | `kernel/navi48-bringup` | the file in the DMG is the build that ran the trial on the test Mac on 12 Dec 2026 (start-ups, a sleep and wake); a build from a clean copy of the release commit is SAME CODE |
   | `Navi48Metal.bundle` executable 293 | `metal/navi48metal/build.sh` | the file that ran on the test Mac from 12 Dec 2026 06:26 (and at the tester's, Dubler2); SAME CODE as a build of the commit with the fix |
   | everything else | as in 0.1.7 | unchanged files |

   The Metal bundle also carries Mesa's RADV and the shader translator as libraries; those are built from `mesa/` and
   `translator/` and are not compared yet.

## Limits

- The kexts and GPU bundles are signed ad hoc; the GPU bundles are signed again on each Mac with a key made there.
  There is no Apple Developer ID signature or notarisation (macOS asks for right-click -> Open the first time).
- `make-release-key.sh` and signed `SHA256SUMS.sig` files exist in the installer, but releases so far are not signed
  with a project key.
- Third-party binaries (Lilu, AMFIAnchor, OpenShell, rcodesign, Python, SPIRV-Tools) are copied unmodified from their
  releases; check them against those releases' own hashes.
