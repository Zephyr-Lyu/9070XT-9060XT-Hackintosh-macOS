# Security

This driver runs in the macOS kernel and its Metal bundle is loaded into every app that uses the GPU. This page says what
installing it changes on your Mac's security, how the signing works, and how to report a security problem.

## Reporting a vulnerability

Please do **not** open a public issue for a security problem.

- Use GitHub's private report: this repository's **Security** tab -> **Report a vulnerability**.
- If that button is not there, open an issue that only says you have a security report and asks for a private contact. Do not
  put any details in it.

Please include: the release (e.g. `0.1.2`), the macOS version, your card, and the steps or a proof of concept. We try to answer
within a week. A fix ships in the next release, and the [Changelog](CHANGELOG.md) names the problem once the fix is out.

Only the latest release is supported. Older release candidates (`rc*`) get no fixes: update instead.

## What installing the driver changes

| Change | Why | What it opens |
|---|---|---|
| `csr-active-config` = `03000000` (SIP bits `CSR_ALLOW_UNTRUSTED_KEXTS` + `CSR_ALLOW_UNRESTRICTED_FS`) | macOS guards `/Library/GPUBundles`; the Metal bundle must live there; the kexts are not signed by Apple | root processes can write to SIP-protected folders and load kexts that are not notarised. Everything else in SIP stays on |
| optional: bit `0x800` (`CSR_ALLOW_UNAUTHENTICATED_ROOT`), only if **you** add it | AV1 / VP9 plug-ins must sit on the system volume | the sealed system volume can be changed. The installer never sets it ([Settings](docs/SETTINGS.md)) |
| Lilu + AMFIAnchor in OpenCore | AMFI accepts the Metal bundle only if a trusted CA signed it | AMFI trusts one extra CA: the one made on your Mac at install time |
| A signing CA in `/Library/Application Support/RDNA4/Signing` | each Mac signs its own Metal and video bundles | whoever can read the private keys can sign code your Mac trusts. Only root can read them (mode 700 / 600) |
| Kernel extensions (`Navi48Bringup`, `RDNA4FB`, `Navi48Accel`) | the driver itself | code in the kernel: a bug can panic the Mac or be a kernel bug |
| Boot-time services (`/Library/LaunchDaemons`, files in `/usr/local/navi48`) | boot guard, video, display settings | they run as root; the installer writes their files as root |

Not changed: **AMFI stays on** (no `amfi=0x80`), FileVault and the firewall are not touched, and nothing is sent off your Mac.
No signing key is shipped: each Mac makes its own at install time, and the private keys never leave it.

## How the driver touches Apple's code

macOS has no public driver interface for this GPU, so the kernel driver reuses Apple's AMD accelerator and replaces the
parts that do not fit RDNA 4. It does that by swapping function pointers in Apple's objects at run time
(`kernel/navi48-bringup/src/apple/`), never by changing files on disk. Each hook says in its comment which Apple function it
replaces and why. The Metal bundle is a userspace driver loaded by Apple's Metal framework like any third-party GPU bundle.

## Turning it off

- One boot without the driver: add `navi48bringup=0` to boot-args in the OpenCore boot menu.
- One boot without any Lilu plugin (AMFIAnchor included): `-liluoff`.
- Everything back: **RDNA4 Uninstall** (Applications -> RDNA4), or the OpenCore boot-menu entry the installer adds, which
  restores your old `config.plist`. Then set `csr-active-config` back to what you had before.

## Verifying what you install

Every release says how to check the DMG and its files against this source: [Releases: how they are made and
checked](docs/RELEASE.md). The installer refuses to run if any payload file does not match its `SHA256SUMS`.

## Limits we know about

- The release apps and bundles are signed ad hoc (no Apple Developer ID). The first start of **RDNA4 Install** needs
  right-click -> Open.
- Third-party parts (Lilu, AMFIAnchor, OpenShell, rcodesign, Python, SPIR-V Tools) are copied unmodified from their
  releases; see [THIRD-PARTY.md](THIRD-PARTY.md).
- Switch files in `/private/tmp` and `/private/var/tmp` can be made by any local user. Most turn one feature back to its
  older behaviour (`n48m-no...`): they make the driver slower or bring back an old fault; on a shared Mac that is a way to
  disturb the display. The few that did more count only when root made the file (Metal 291, from release 0.1.8; up to 0.1.7
  any local user could make them): `n48m-off`, which makes the Metal driver decline in every process started afterwards
  (WindowServer too, at its next start; now `sudo touch /private/tmp/n48m-off`), and `n48m-metal4`, `n48m-metal4-family`,
  `n48m-early`, `n48m-crc` and `n48m-hold`, which turn test code on. Still open here: a file a user plants at
  `/private/tmp/n48m-off` before the root update service wants to make its own stops that service's run (the service refuses a
  file that is not root's; nothing is switched off by it). The diagnostic switches that record what apps draw
  or log their work (frame dump, pixel probe, pass timing, command-buffer log, shader dumps) count only when root made the
  file (`sudo touch ...`), and their output folders are private to the process's user.
- **Releases are not signed.** The installer checks every file against the `SHA256SUMS` inside the same download, which
  catches a damaged download but not one that was altered together with its list. The check that counts is the SHA-256 on
  the release page against the DMG you downloaded. From 0.1.7 on the installer refuses a package without a file
  list and files (applications included) the list does not name.
- **Which program an application is** (kernel 0.1.165, from release 0.1.7). Up to 0.1.164
  the list of applications that may use the card was a list of program names: a program built or copied under a listed
  name ("Chess") was admitted. Now a listed name is admitted only when the process is (a) a program of the sealed system
  volume whose file has that name, (b) signed, with a signature the kernel holds valid, by a developer team that one of
  the installed applications carries, or (c) running from the folder of an installed application that has no team
  (ad-hoc signed or unsigned). The kernel asks macOS itself about the calling process; nothing the process says counts.
  What this does NOT do, so do not read it as "only trusted code reaches the card":
  the automatic discovery admits every application put into `/Applications`, `~/Applications`, `~/Downloads`, the Desktop
  or a mounted volume within seconds, so a program that can write there can admit itself (`apps2.py --auto off` and
  `--ident strict` narrow this, at the price of adding applications by hand); a folder pin is only as strong as the
  folder's permissions; code loaded INTO an admitted process (scripts, plug-ins, injected libraries) is not checked; a
  team pin admits every validly signed program of that team under any listed name; a name you added by hand that is
  found nowhere still works by its name alone (`apps2.py --status` lists these); before the allow-list service has armed
  the check in a boot (about half a minute) the name decides, and a session opened then is checked at its first call
  afterwards. Not measured: a Mac with AMFI switched off. Off switches: boot-arg `navi48-appident=0`, or
  `apps2.py --ident off`.
- **A window's pixels on the card are shared only with processes that hold the window's surface** (kernel 0.1.164 with
  Metal 289; from release 0.1.7). Up to 0.1.6 the kernel driver shared a window's pixels with
  WindowServer by the window surface's number and size alone, and those numbers are small and reused: a program with
  access to the card (see the point above) that guessed them could read or change another application's window pixels
  through its own GPU work. Now every shared copy has a random 64-bit token that the kernel makes. The process that
  created the copy stores the token on the surface itself, where only processes that were given the surface can read it
  (macOS refuses to open a surface by number for a process that was not given it), and the kernel attaches a process to
  a copy only with that token. What this does not change: a process that was really given a surface can read its pixels,
  as it always could through macOS; and with a kernel driver and a Metal bundle of different releases (between an install
  and the restart) the copies are found the old way or not used at all.
- **Card memory kept for WindowServer** (kernel 0.1.165 and 0.1.166, from release 0.1.7). An application could fill the card's memory, and
  its page tables, which never return to the pool before a restart, had no limit across applications; WindowServer's
  next buffer was then refused until the Mac restarted. Now applications must leave WindowServer a floor (an eighth of
  the card, 512 MiB to 2 GiB) and the last 1/32 of the CPU-visible pool, and all applications together hold at most a quarter
  of that pool as page tables. A request past the floor continues in system memory. The figures are computed, tried on one 16 GB card, not tuned.
  Off switch: boot-arg `navi48-wsreserve=0`.
  Kernel 0.1.167 (from release 0.1.8) adds two things. Between applications: the last 1/64 of the card (64..256 MiB) stays for
  sessions that hold less than that, so one application that fills the card leaves a newly started one, or a video session,
  some VRAM (`navi48-appkeep=0` switches it off). It is a courtesy, not a wall: a program that opens many sessions gets that
  part once per session, and what an application holds is never taken back from it. And the system memory a refused request
  continues in (wired memory) follows the RAM: 3/16 of it for one application and 5/16 for all, at most the 6 and 10 GiB
  that were fixed before (`navi48-sysscale=0` brings those back). Still open: within those limits a program can make the
  Mac slow by wiring memory, as any program can by using memory.
- **Uninstall restores `config.plist` whole** from the copy made at install time. From 0.1.7 on it keeps the
  file you had at that moment beside it (`config.plist.rdna4-before-uninstall-<date>`), so OpenCore changes you made after
  the install are not lost.

What the review of December 2026 fixed (in 0.1.7): a file planted at a switch-file path
could stop WindowServer's picture; a planted pipeline-cache or shader-cache file in `/private/var/tmp` was loaded by
WindowServer; one request from an application could hold the kernel driver's lock for a very long time; an install that
stopped half way left `config.plist` pointing at a half-installed driver while the dialog said nothing had changed.
Later in the same month, also in the source only: the Adobe AMD Fix service (root, working in folders a user can write) no
longer follows links or acts on a path twice; Uninstall puts switched Vulkan games back with the rights of the user who
switched them instead of root's; the installer unmounts the EFI partitions it mounted to find OpenCore (a mounted EFI can be
changed by any program); the Metal bundle checks a translated shader's SPIR-V and its `.meta.json` before reading them.
Metal 291 (from release 0.1.8) covers the meta of the ray-tracing, visible-function-table and Metal 4 extras too, and a meta the
translator returns in the process; not the package of a tessellation or mesh translation, which never comes from a file.
