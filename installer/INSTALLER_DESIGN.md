# Generic installer: design (18 Nov 2026)

Goal: one package that installs on any OpenCore PC with an RX 9070 / 9070 XT / 9060 XT, like NullMoth's single
installer. Today's installers (`n1/install*.scpt`, `package-NNN/install/*.py`) are pinned to the owner's machine and
cannot be given to anyone.

## Principle (owner, 18 Nov: "kullanıcı çok fazla uğraşmasın")

The user never opens Terminal, never edits config.plist, never types an NVRAM key, a boot-arg or a fan curve, never signs anything.

What the user does:
1. Downloads the release and double-clicks **RDNA4 Install**.
2. Reads one screen (what will be installed, how to undo it) and clicks Devam.
3. Types their password into macOS's own dialog (the installer never sees it).
4. Clicks **Allow** once in System Settings -> Privacy & Security for the framebuffer kext (macOS requires this for kexts in
   /Library/Extensions; the installer opens that pane and waits). This is the only step that cannot be automated.
5. Restarts.

What the installer does by itself:
- preflight (n48-preflight.sh): macOS version, card, OpenCore, disk space; stops with a plain sentence if something is missing;
- finds the EFI partition that holds OC/config.plist (asks only if there are several), backs up config.plist and the kexts next to it;
- adds the kexts in the right OpenCore order (Lilu if missing, AMFIAnchor, the machine's own anchor, Navi48Bringup) and the boot-args;
- sets the per-card defaults (the proven set for Navi 48; read-only for a card still being ported);
- creates this Mac's own signing CA, signs the GPU bundles, makes the anchor kext (n48_local_signing.py), installs the bundles and services;
- writes a receipt; puts three small apps next to it.

The three apps:
- **RDNA4 Settings** (n48-settings.sh): fans Automatic / Quiet / Cool / "fans always on", chosen from a list; more settings later
  the same way (never raw numbers).
- **RDNA4 Report**: one click collects what a bug report needs (driver log lines, card, versions), without serial numbers, user names
  or other logs, and shows the file to attach.
- **RDNA4 Uninstall**: puts the backed-up config.plist back and removes every installed file listed in the receipt.

Safety net without user effort: if a boot does not reach the desktop the user picks the backup entry in the OpenCore menu (the
installer adds it) or simply restarts: the boot guard clears one-boot switches by itself.

## What is pinned today, and what the generic installer does instead

| Pinned today | Generic |
|---|---|
| EFI volume / partition UUID (`plan.json`) | the user picks the EFI (mounted by `diskutil`); the installer checks it holds `OC/config.plist` |
| `config_sha256_any` (a list of the owner's config.plist hashes) | read the user's config.plist, add / update our `Kernel -> Add` entries and boot-args with a dated backup next to it |
| `old_driver` UUID that must be loaded | any or none; the receipt records what was there for rollback |
| desktop / HDMI manifests with the owner's monitor EDIDs and boot-specific hashes | built on the user's machine at first boot from what the kext reports (EDID, ports) |
| Metal / VA bundles signed by the owner's CA | see "Signing" (decision pending) |
| apps allow-list (owner's apps) | starts empty, the apps service fills it from the user's own Applications |
| `/usr/local/navi48` tools, LaunchDaemons with the owner's switch set | the minimal set: gva, apps, desktop-startup / watch, nbguard; experiment services off |
| 40-odd experiment boot-args (`navi48-dp160-trial`, `navi48-smu-board-capture`, ...) | the minimal set the release needs, documented one by one |

## Pieces

1. `n48-preflight.sh` (done, read-only): macOS version, card (proven / being ported / unknown), OpenCore, Lilu,
   our kexts, other RDNA4 drivers, boot-args, AMFI route, disk space.
2. `n48-install` (to write): preflight -> EFI choice -> backup -> kexts into `EFI/OC/Kexts` + config entries -> GPU
   bundles into `/Library/GPUBundles` -> services -> receipt. Only with the administrator password the user types into
   macOS's own dialog. No restart by itself.
3. `n48-uninstall`: undoes the receipt (config.plist backup back, files removed).
4. Per-card defaults: Navi 48 = the proven boot-arg set; Navi 44 = read-only until each step is released.

## Signing: DECIDED 18 Nov = each user's own CA

The owner's machine: AMFIAnchor (b00t0x, BSD-3, published Lilu plugin) + a codeless anchor kext with the owner's CA public
key; the GPU bundles are signed by that CA. Other users get **the same setup with their own CA**, made on their machine by
`n48_local_signing.py` (since replaced by the shell port `n48-sign.sh`, which is what the installer runs), following AMFIAnchor's own "sign your own modules" guide (`third_party/amfianchor`, unmodified
`signing-ca.cnf` + `make_injector.py`, BSD-3 licence kept):

```
python3 n48_local_signing.py init                                  # private chain in ~/Library/Application Support/Navi48/LocalSigning (0700)
python3 n48_local_signing.py anchor --out Navi48LocalAnchor.kext   # codeless anchor kext from the PUBLIC root only
python3 n48_local_signing.py --rcodesign ./rcodesign sign Navi48Metal.bundle    signed/Navi48Metal.bundle
python3 n48_local_signing.py --rcodesign ./rcodesign sign Navi48VADriver.bundle signed/Navi48VADriver.bundle
```

- Certificate names: `Navi48 Local Root CA <8 random hex>` etc. No user, host or e-mail in them.
- `init` builds the chain aside and renames it into place only when complete; it never overwrites an existing chain.
- `sign` never changes its input; it repairs rcodesign 0.29's legacy SHA-1 seal entries (the bug the owner's trial found),
  signs the main executable again over the repaired seal, and verifies every Mach-O.
- OpenCore order: Lilu -> AMFIAnchor -> Navi48LocalAnchor (ExecutablePath empty, MinKernel 20.0.0, MaxKernel 25.99.99).
- rcodesign 0.29.0 (apple-codesign, MPL-2.0): fetched by the installer from its GitHub release
  `apple-codesign-0.29.0-x86_64-apple-darwin.tar.gz`, sha256 `14ef11bedd51a8d95eafd767939ae96d5900e5a61511bef75bb21db6e7c74140`.
- What the anchor means (README must say it): platform trust for ANY code signed under that machine's root. Only that
  machine holds the key. Deleting the key folder and the anchor kext withdraws it.
- `amfi=0x80` stays documented as the no-signing alternative (lowers system security).

Tested here, 18 Nov 02:5x, in the scratch folder only (nothing installed, the owner's keys not touched): `init` (and its
refusal to overwrite), `status`, `anchor` (Info.plist = AMFIAnchor schema 1, 20-byte SKID, no private key), `sign` on copies
of the INSTALLED Navi48Metal 137 and Navi48VADriver bundles: `rcodesign verify` ok on all 4 Mach-O, `codesign -dvv` shows the
same structure as the owner's working signatures (identifier, 3 authorities, sealed files 2 / 0, no entitlements). NOT yet
proven: CoreTrust acceptance on a boot with a NEW anchor (needs a test machine; the owner's EFI stays as it is).
Note: copy bundles out of `/Library/GPUBundles` with `cp -R`, not `ditto` (`ditto` keeps the `restricted` flag and fails).

## Built 18 Nov 03:4x (tested in a scratch folder only: a fake OpenCore EFI + a fake system root, N48_FAKE=1; nothing installed here)

| File | What |
|---|---|
| `apps/install.applescript` -> **RDNA4 Install.app** | preflight -> one explanation screen -> ONE password dialog -> EFI found by itself (asks only if several) -> install -> opens Privacy & Security for the one Allow -> restart button |
| `apps/uninstall.applescript` -> **RDNA4 Uninstall.app** | one confirmation -> uninstall from the receipt -> restart button |
| `apps/settings.applescript` -> **RDNA4 Settings.app** | runs `n48-settings.sh` (fan presets) |
| `apps/report.applescript` -> **RDNA4 Report.app** | runs `n48-report.sh`, shows the zip in Finder |
| `n48-install-root.sh` | the privileged part: find-efi / install / uninstall, receipt-driven |
| `n48-sign.sh` | the shell port of `n48_local_signing.py` (no Python on a clean macOS; the Python original is not in this repository) |
| `n48-report.sh` | privacy-safe report (allow-listed registry keys, scrubbed log lines) |
| `build-release.sh` | (not in this repository) assembles `RDNA4-Driver-<ver>/` (the app with everything inside, README.txt, LICENSES); releases are currently assembled by the maintainer from the built components |

Tests (all passed): anchor kext from the shell tool == AMFIAnchor's own make_injector.py output; both GPU bundles signed by the shell
tool, every nested file matches its seal, `codesign --verify --deep --strict` clean; install on a fake EFI: kext order Lilu ->
AMFIAnchor -> own anchor -> (user's kexts) -> Navi48Bringup, user's boot-args kept, the driver's old switches replaced by the card's
set, boot-args added to NVRAM -> Delete, other config sections unchanged; second install refused; uninstall restores config.plist
byte for byte and leaves the user's own kexts; refused without touching anything: a hand-made installation (/usr/local/navi48),
a config that already lists Navi48Bringup, no supported card; EFI without Lilu: Lilu added FIRST; RX 9060 XT: only
navi48bringup=1; the built release installs and the copy in Applications/RDNA4 uninstalls; the report has no user / host name,
UUID or serial number. Fixed on the way: PlistBuddy aborts with many -c per call (now one per call); Lilu was appended last;
stale navi48 / rdna4- switches survived.

Still needed before a real release (inputs of build-release.sh):
- the generic services (`navi48/`, `LaunchDaemons/`) without the owner's manifests, monitor EDIDs or config hashes;
- GPU bundles built from source and NOT signed (each Mac signs its own), Navi48Accel, Lilu (acidanthera release), rcodesign 0.29.0;
- the owner's review of `defaults/navi48.bootargs` / `navi48.nvram` (DRAFT);
- Gatekeeper: an unsigned app downloaded from the internet opens with right-click -> Open the first time; only a paid Apple
  Developer ID + notarization removes that step (owner's decision);
- a first real install on a test machine (not the owner's: the installer refuses a hand-made installation on purpose).

## Added 18 Nov 04:0x after reading how NullMoth (1401.app) installs (tested on a fake EFI, nothing installed)

1. **Change preview** (`n48-install-root.sh plan`): the installer shows, in plain words, every kext entry, the boot-args before /
   after, the boot-picker entry, the files and NVRAM keys, before the "Kur" button; it works on a COPY of config.plist.
2. **Boot-picker way back** "RDNA4: Remove the driver (restore the pre-install config)": OpenCore's own UEFI shell (OpenShell.efi, BSD-3,
   from the OpenCore release) copied to EFI/OC/Tools/RDNA4/RDNA4Remove.efi with `RealPath=true`, so it runs ITS folder's
   startup.nsh (`rdna4-startup.nsh`); the user's normal UEFI Shell entry is untouched. The script restores
   EFI/OC/config.plist.rdna4-pre on the one volume that carries EFI/OC/rdna4-restore.txt, then resets. NOT yet run in real
   firmware (cannot be tested here): first real test on a test machine.
3. **Signed releases**: `make-release-key.sh` (EC P-256, key kept OFFLINE by the maintainer, never committed), `build-release.sh`
   with N48_RELEASE_KEY writes SHA256SUMS of every installer file + SHA256SUMS.sig + release-key.pub; the installer refuses a
   changed file, a changed list or a wrong signature (development builds without a key: list only).
4. **OpenCore Vault**: if `Misc -> Security -> Vault` is not Optional the installer stops before touching anything (new files
   would make OpenCore refuse to boot).

Bugs found and fixed while testing: the Tools counter also matched `RealPath = ` (an empty entry was padded in); uninstall left
the recovery tool and its files on the EFI.
Comparison with RX4Darwin v0.3.0 (read 18 Nov): their kext is a Lilu plugin injected by OpenCore and uses Apple's own signed
paravirtual Metal, so a user only copies one kext and adds one Kernel -> Add entry: no signing, no Allow. Our native Metal 3/4 and
hardware video need our own bundle in every app (hence the per-Mac CA, done by the installer) and RDNA4FB / Navi48Accel link
IOGraphicsFamily, which OpenCore cannot inject (hence the one Allow). Adopted from them: published SHA-256 per release asset,
documented kill switch (navi48bringup=0 / -liluoff), "keep a copy of your EFI on a USB stick", a manual-install section for experts.

## Added 2 Dec 2026: the optional system-volume step ("system video")

Why: three features work only from the sealed system volume. (1) The AV1 decoder `Navi48AV1Decoder.bundle` (VideoToolbox plug-in):
CoreMedia loads `/Library/Video/Plug-Ins` only when Apple signed the plug-in; `/System/Library/Video/Plug-Ins` has no such check.
(2) Safari's GPU process (`com.apple.WebKit.GPU`) may map code from `/System/Library/Extensions` but not from `/Library/GPUBundles`,
while Metal looks its plug-in up only at `/Library/GPUBundles/Navi48Metal.bundle`; so an identical copy in `/System/Library/Extensions`
plus a link at the GPUBundles path. Measured by hand on the reference machine (2 Dec): Safari YouTube GPU process ~100 % -> 2.6 % CPU,
WindowServer 30-46 % -> 11 %; Edge's GPU process loads through the link too. (3) The same for the video decode driver
`Navi48VADriver.bundle`: without a system copy + link at `/Library/GPUBundles/Navi48VADriver.bundle` Safari's GPU process decodes
H.264 / HEVC with AppleH264SW; with it (hand-made, 2 Dec) 4K60 H.264 plays on the card at ~4 % CPU. (VP9 in Safari is the AV1
plug-in's second decoder, `vp09`, which runs inside the GPU process: YouTube live (VP9) GPU process 62-100 % -> ~4 %.)

| Decision | Why |
|---|---|
| Only when `csrutil authenticated-root status` already says disabled; otherwise skipped with one plan line, the rest installs | the installer never lowers a protection itself; with authenticated root on the volume cannot be changed anyway |
| Its own process (`n48-install-root.sh system-video <release-dir>`), called by `install` | a refusal there exits that process only (set -e stays meaningful); the main install neither stops nor rolls back; the same command re-applies the step after a macOS update |
| ONE mount (`mount -o nobrowse -t apfs` of the volume under the booted snapshot), ONE `bless --folder <mnt>/System/Library/CoreServices --bootefi --create-snapshot` | one restart; the live volume keeps other root patches; never `--last-sealed-snapshot` (it would drop the user's other patches) |
| Sanity before writing: SystemVersion.plist ProductVersion = `sw_vers -productVersion`, a separate writable mount, both target folders exist | never write into the wrong volume or the running read-only snapshot |
| Each copy: the previous copy is kept outside the volume, the new one compared byte for byte with its source (`diff -rq`) and `codesign --verify --strict` | any failure (copy, compare, verify, bless) puts the live volume back as it was and makes no snapshot: the next boot is unchanged |
| Only three system paths can ever be written or removed (`sv_ours`): `/System/Library/Video/Plug-Ins/Navi48AV1Decoder.bundle`, `/System/Library/Extensions/Navi48Metal.bundle`, `/System/Library/Extensions/Navi48VADriver.bundle` | a damaged receipt cannot point the script anywhere else |
| The AV1 decoder is signed with this Mac's key (n48-sign.sh, like Navi48VADriver); the Metal and video driver copies are the installed, already signed folders (both must exist and verify, or the step changes nothing) | the system copy is byte-identical to `/Library/GPUBundles`, so the boot guard can compare them |
| Payload: `payload/VideoPlugIns/Navi48AV1Decoder.bundle` (unsigned / ad-hoc, like the GPU bundles). Missing: only the Metal and video driver copies | AV1 and Safari's GPU drawing / H.264 decode are independent |
| The links are NOT made by the installer but by the boot guard (`services/navi48/nb/gpubundle-links.sh`, called first thing by `nbguard.sh`) at the next start, each one when its flag (`/usr/local/navi48/nb/metal-system-link`, `.../vadriver-system-link`) exists and its system copy has the same code | the new snapshot runs only after a restart: a link made at install time would point at nothing until then |
| The guard, every start, for each of the two bundles on its own (same rules): link + target gone (macOS update) or other code (driver updated, system copy not) -> link replaced by the real folder (`.<name>.bundle.real`); a hand-made link (no flag) is only checked, never made; one log line per change (`nb/metal-link.last`, `nb/vadriver-link.last`) | worst case Safari draws / decodes H.264 in software again; nothing else breaks. "Same code" = CFBundleVersion + sha256 of the executable + sha256 of `_CodeSignature/CodeResources` (the seal covers every resource): two files hashed per copy, cheap |
| Receipt: `sysvol-file <system path>` (written before the volume is touched; uninstall removes only what exists), `sysvol-snapshot <date>`, `gpubundle-link <path>` per link (written after success) | uninstall needs no guessing; lines are never repeated by a re-run |
| Uninstall: both links removed first (real folders back), then `system-video-remove` (one mount, one snapshot, nothing if all copies are gone), then the usual files | if the system volume cannot be changed (authenticated root on again), everything else is still removed and the copies are listed in `system-leftovers.txt` for a later `system-video-remove` |
| Anything that replaces `Navi48Metal.bundle` or `Navi48VADriver.bundle` later must remove the link first (`gpub_links_undo`; install and system-video do) | writing through the link hits the read-only system; a plain `rm` + copy leaves `.real` behind, and the guard then refuses to link ("stale-real") until it is cleaned up |

The app: there is no per-component consent screen; the plan ("Changes that will be made") lists the system-volume lines or the
reason the step is skipped, before the Install button. `N48_SYSTEM_VIDEO=0` in the environment turns the step off (manual runs).

Tests (`installer/tests/system_video_test.sh`, fake mode: `N48_SYSVOL` = a folder standing for the mounted volume, `N48_AUTHROOT`,
`N48_FAKE_BLESS_FAIL`, `N48_SIGN_TOOL` = stub signer), 20 checks: authenticated root on (plan line, skipped, nothing touched); full
install (one mount, one snapshot, three copies identical, receipt), guard links both once and stays silent, re-run while linked
(idempotent, receipt lines not repeated), Metal update and video driver update each (only that link back to the real folder, waiting
state logged once), macOS update (targets gone), uninstall while linked; no AV1 in the payload; bless failure (older copies put back,
no flags); signing failure (no mount); installed video driver missing (refused before the mount); wrong macOS on the volume;
mount failure; uninstall with a partial receipt / missing copies / both gone (no snapshot); authenticated root turned on before
uninstall (leftovers, later removal); `system-video` without a receipt; guard alone (hand-made links kept, targets gone one by one,
half-made links recovered, no flag = never linked, one flag links only its bundle, called by nbguard.sh). NOT tested here: a real mount / bless / codesign (the hand-made steps of 2 Dec are the only
real-system evidence).
