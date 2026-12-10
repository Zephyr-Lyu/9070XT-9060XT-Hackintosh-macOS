# Contributing

Thank you for helping. The driver runs code on a real graphics card in the kernel: a mistake can hang or panic the Mac.
Please keep changes small and testable.

## Reporting a problem

1. Run **RDNA4 Report** (Applications -> RDNA4) and attach the zip it puts on the Desktop.
2. Say what you did, what you expected and what happened; your card model, monitors and how they are connected.
3. A photo of the screen helps when the Mac does not reach the desktop.

## Testing a new card

Cards other than the RX 9070 / 9070 XT start read-only. See `docs/NAVI44_PLAN.md` and the tester guide shipped with the
release: each step is one restart and one report.

## Tests

Every test runs on any Mac and never touches the GPU or an installed driver:

```bash
make test              # host tests of the kernel, xlat12, Metal bundle, VA bridge, installer and services (~20 s)
make test-translator   # the Rust shader translator (needs cargo and SPIR-V Tools' spirv-val)
make lint              # shell / Python syntax, plus shellcheck when it is installed
```

GitHub Actions runs the same on every push to `main` and on every pull request. A change that adds pure logic adds a host test next to
it (`kernel/navi48-bringup/tests/`, `metal/navi48metal/test-*.c`, ...) and lists it in that folder's runner.
Many tests pin source text ("this call stands exactly once, before that one"): a change that moves such code updates
the pins in the same commit. A test that cannot be kept up at once goes on its runner's `STALE` list (run with `--all`);
the lists are empty and should stay so.

## Code style

- Follow the style of the file you are in; `.editorconfig` sets indentation and line endings.
- The kernel extension builds with zero compiler warnings; keep it that way (`make -C kernel/navi48-bringup`).
- Name things by what they do, not by the build number or ticket that introduced them; history belongs in the commit
  message, not in a comment.
- Shell scripts: `set -u` at least, quote every expansion, and guard every `rm -rf` target with `${VAR:?}`.

## Changing code

- Keep every card-touching change behind a switch that is OFF by default until it is proven on hardware.
- Pure logic goes in a header with a host-side test (`tests/`); run the tests before you send a change.
- The kernel kext must not need new kernel symbols by accident: compare `nm -u` of your build with the previous one.
- Never add Apple software, Apple binaries, disassembly listings or files taken from Apple's SDKs.
- Never add personal data: logs, registry dumps, EDIDs with serial numbers, NVRAM dumps, signing keys.
- Third-party code keeps its licence header; add new third-party code to `THIRD-PARTY.md`.

## Switches

- A new boot-argument or NVRAM variable is named `navi48-<what>` or `rdna4-<what>` and read through the readers the code has
  (`PE_parse_boot_argn`, `nb_nvram_u32`, `nb_switch_on`, ...). Run `tools/dev/list-boot-switches.py`: it rewrites
  [docs/BOOT-SWITCHES.md](docs/BOOT-SWITCHES.md), and `make lint` fails while that list is out of date, so no switch arrives unseen.
- A switch a user is meant to set is explained in [docs/SETTINGS.md](docs/SETTINGS.md) in the same change: what it does, its
  values, how to undo it. A switch that guards an experiment stays in the list's "Development" group.
- When the experiment is settled, the switch goes: the proven behaviour becomes the only path (or one documented "off" switch
  stays when users need the way back) and the name is deleted. That changes the driver's code, so it needs a run on the card
  like any other change.
- File switches under `/private/tmp` follow the same rule with `tools/dev/list-switches.py` and
  [docs/DEBUG-SWITCHES.md](docs/DEBUG-SWITCHES.md).

## Source files

- A hand-written source file stays under 3000 lines (`tools/dev/check-source-size.py`, run by `make lint`). The files that
  were larger when the check was added are listed in that script with a ceiling each; they must not grow past it.
- A large file is kept in parts: `Name.cpp` includes `NameTopic.inc` (or the folder's own prefix, for example `ahh_*.inc`)
  in place: one translation unit, the same order. The first line of a part says what it holds.
- Moving text into a part must not change the code. `tools/dev/split-source.py` does the move; build before and after and
  compare the object file and the linked binary with `tools/dev/same-sections.py` (every section identical).
- A test that pins source text reads a divided file through `kernel/navi48-bringup/tests/source_text.h`
  (`n48test::source_with_parts`), which puts the parts back in place.

By sending a change you agree that it is published under this repository's MIT licence (or the licence of the component
folder you change, for the components listed in `THIRD-PARTY.md`).
