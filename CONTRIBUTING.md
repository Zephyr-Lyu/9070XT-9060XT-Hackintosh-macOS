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

## Changing code

- Keep every card-touching change behind a switch that is OFF by default until it is proven on hardware.
- Pure logic goes in a header with a host-side test (`tests/`); run the tests before you send a change.
- The kernel kext must not need new kernel symbols by accident: compare `nm -u` of your build with the previous one.
- Never add Apple software, Apple binaries, disassembly listings or files taken from Apple's SDKs.
- Never add personal data: logs, registry dumps, EDIDs with serial numbers, NVRAM dumps, signing keys.
- Third-party code keeps its licence header; add new third-party code to `THIRD-PARTY.md`.

By sending a change you agree that it is published under this repository's MIT licence (or the licence of the component
folder you change, for the components listed in `THIRD-PARTY.md`).
