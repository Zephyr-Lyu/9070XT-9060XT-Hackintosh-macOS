# Navi48Accel 0.0.16 installation status

This recovered development stack is **not ready for activation**. This document
describes the current installation contract; it does not reconstruct the missing
historical 0.0.4–0.0.7 instructions or claim their experiments passed here.

The bundle identifier is `com.navi48.accelprobe`. The planned versioned location
is `/Library/Extensions/Navi48Accel-0.0.16.kext`. Navi48Bringup is **EFI only**;
do not install another copy in `/Library/Extensions`. Inventory and archive any
older auxiliary package with this same identifier before installing a new one:
duplicate bundle identifiers make the loaded version ambiguous.

Before an auxiliary-collection change, preserve the working EFI and the current
`/Library/KernelCollections/AuxiliaryKernelExtensions.kc` (if present) under
`backup/auxkc-pre-0.0.9`, including its hash and installed kext inventory. Use the
versioned path for all ownership, signature and dependency checks. The package
must be root-owned, directories/executables 0755 and data files 0644. Resolve OS
approval and targeted collection-update requirements on the target installation.
NEVER `kmutil install --update-all` as a shortcut for this experimental package.

The current SMUInit path cannot complete full initialization: the thermal policy
is unqualified and returns NotReady (an unsupported firmware interface returns
Unsupported earlier). Fix and test that path before enabling a native desktop.
Passing host layout tests does not establish GPU readiness.

After a qualified native boot, inspect NativeS1b, the non-hung GPU state and the
actual `layout PASS` runtime record before publishing/using a Metal accelerator.
The auxiliary kext matches software nubs rather than the PCI device. Publishing
a nub is a separate state-changing operation; it is not performed by this guide.
The `navi48-m6=1` latch permits the framebuffer route with the WindowServer latch;
it does not supply SMU, display routing, buffer ownership or scanout qualification.

Recovery must retain a selectable working EFI with native injection disabled.
The auxiliary kill switch is `navi48-aux=0`; it does not disable the separate
bring-up driver. Do not restart WindowServer or reboot with unsaved work. Restore
the archived configuration/package and the appropriate collection through the
target system's recovery procedure if the native boot fails.

Host validation is `make test`; link/layout validation is `make` with the matching
`C64_WORK` kernel-collection analysis inputs. Live validation must separately
establish correct rendering, thermal behavior and WindowServer shader collection.
