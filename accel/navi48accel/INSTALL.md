# Navi48Accel: where it is installed and how it is switched off

Navi48Accel is the auxiliary kernel extension of the stack (bundle identifier
`com.navi48.accelprobe`): the framebuffers of the second and third display and
the accelerator the Metal bundle talks to. Users do not install it by hand: the
installer does (see `docs/INSTALL.md` in the repository root).

- **One copy, one place.** The installer puts it at
  `/Library/Extensions/Navi48Accel.kext`. The path carries no version: a second
  package with the same identifier is a duplicate, and duplicate bundle
  identifiers make the loaded version ambiguous. Remove an older copy before
  placing a new one.
- **Navi48Bringup is EFI only.** The main driver is injected by OpenCore; do not
  put another copy of it in `/Library/Extensions`.
- **Approval.** macOS loads a new or changed copy only after **Allow** in
  System Settings -> Privacy & Security and a restart. Ownership must be
  root:wheel, directories and executables 0755, data files 0644.
- **Kill switch.** The boot-arg `navi48-aux=0` keeps this extension passive. It
  does not switch off the separate bring-up driver.
- **Second display route.** The framebuffer route is on by default; the boot-arg
  `navi48-m6=0` switches it off (`navi48-m6=1` is the built-in value).

## For developers

The host tests are `make -C tests all` (no GPU, no kernel). `make` builds the
extension and runs the link and layout gates; they need the kernel-collection
analysis inputs named by `C64_WORK` (see `docs/BUILDING.md`). Passing host tests
says nothing about a real boot: test a changed extension on the card, with a
bootable EFI that does not inject the stack kept at hand.
