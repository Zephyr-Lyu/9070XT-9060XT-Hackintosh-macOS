# Installing the RDNA4 driver (RX 9070 / RX 9070 XT; RX 9060 XT experimental)

## Before you start

| You need | |
|---|---|
| A PC that boots macOS with **OpenCore** 1.0.x | OpenCore `Misc -> Security -> Vault` must be `Optional` |
| **macOS 26 Tahoe** | built and tested on 26.7.2 and 26.7.3; other 26.x builds untested |
| An **AMD Radeon RX 9070 / 9070 XT** (Navi 48, PCI `1002:7550`) | RX 9060 XT (`1002:7590`): experimental; desktop, Metal and two monitors ran on testers' cards, open points in [Known issues](../docs/KNOWN_ISSUES.md) |
| ~2 GB free disk space | |
| A **copy of your working EFI folder on a USB stick** | always, before any driver change |

Not needed: `amfi=0x80`, Terminal. AMFI stays **on**. SIP is **not** left whole: the install needs `csr-active-config` =
`03000000` in OpenCore (two SIP bits off: untrusted kexts and the guarded `/Library` folders; what that opens is in
[SECURITY.md](../SECURITY.md)). If your config has another value the installer stops, says what to set, and changes nothing.

Do not run two RDNA4 drivers at once (e.g. RX4Darwin's `AMDRadeonRDNA4.kext`, WhateverGreen GPU patches): disable them first.

## Easy way (recommended)

1. Download `RDNA4-macOS-<version>.dmg` from Releases, check its SHA-256 against the value on the release page, and open it.
2. Open **RDNA4 Install**. The first time, right-click it and choose **Open** (the app is not signed with an Apple Developer ID).
3. Read the list of changes it shows, click **Install**, and type your password into macOS's own dialog.
4. In **System Settings -> Privacy & Security**, click **Allow** once for the driver's framebuffer extension (macOS insists on this one step).
5. Restart.

The installer:
- checks your Mac first and stops with a plain sentence if something is missing;
- finds the EFI partition with OpenCore by itself, and **backs up `config.plist`** next to it (`config.plist.rdna4-backup-<date>`);
- adds the kexts in the right OpenCore order and the driver's boot-args, keeping all your other settings;
- creates **this Mac's own signing key** (it never leaves the Mac) and signs the driver's Metal and video bundles with it, so AMFI can stay on;
- adds an OpenCore boot-menu entry **"RDNA4: Remove the driver (restore the pre-install config)"** that puts your OpenCore settings back if the Mac does not start;
- puts three small apps into **Applications -> RDNA4**:
  - **RDNA4 Settings**: fan settings (Automatic / Quiet / Cool / fans always on);
  - **RDNA4 Report**: a report file for bug reports. It holds the driver's and its services' logs, the last kernel panic and
    WindowServer crash reports, and the names of the applications the GPU list found on this Mac. It holds no serial numbers,
    no hardware UUID and not your EFI config. Nothing is sent anywhere: you attach the file yourself, so look into it first;
  - **RDNA4 Uninstall**: uninstall, puts everything back as it was.

**Updating** from a release before rc7f is RDNA4 Uninstall, then the new version's RDNA4 Install (from rc7f on, see
"Updating to a newer release" below: one run, one restart). Your application lists and your choices in RDNA4 Settings
(the fan choice; on an RX 9060 XT also the test step, with its graphics-clock and hardware-video switches) are kept by the uninstall
and put back by the install on the same kind of card. An uninstall made by a version before rc6y does not keep the Settings choices:
pick them once more after that update.

It refuses to run (and changes nothing) on a Mac where the driver was installed by hand, or where OpenCore Vault is on.

## Updating to a newer release (rc7f and later)

Open the new release's **RDNA4 Install**. When the driver is already installed by RDNA4 Install, it offers **Update** instead of a
new install. You choose the EFI you start from, as for an install (the one whose driver kext is running now is listed first and
preselected; another one gets a clear warning). It shows the list of parts that differ (kernel, Metal, services, ...), replaces only those, and asks for one restart.
No RDNA4 Uninstall and no second restart are needed any more.

- Kept: the OpenCore backup from the first install (RDNA4 Uninstall still restores exactly that one), this Mac's signing key, Lilu
  and AMFIAnchor (an update never touches them), your RDNA4 Settings choices, your application lists, the boot guard's state, and
  every driver NVRAM switch that already has a value.
- Every replaced file is copied first to `/Library/Application Support/RDNA4/update-backup/<date>/` (the two newest are kept).
  config.plist is written only if the new release needs other driver boot-args, after a copy in the same folder.
- From Terminal: `sudo sh "RDNA4 Install.app/Contents/Resources/Installer/n48-install-root.sh" update-plan /Volumes/EFI "<...>/Installer"` shows
  the changes; `update` instead of `update-plan` makes them.
- A driver installed by hand (no receipt) cannot be updated this way: install it with RDNA4 Install first.

## Optional: AV1 hardware decode and Safari on the GPU (system volume)

Three features only work from macOS's **system volume**, which is sealed by default:

- **AV1 and VP9 hardware decode** (`Navi48AV1Decoder.bundle`, VideoToolbox decoders for AV1 and VP9): macOS only loads video
  decoders from `/Library/Video/Plug-Ins` when Apple signed them, so it must sit in `/System/Library/Video/Plug-Ins`.
- **Safari's GPU drawing**: Safari's GPU process may only load code from system folders, so it cannot use the Metal driver in
  `/Library/GPUBundles` and draws in software (YouTube in Safari: its GPU process ~100 % CPU instead of ~3 %, WindowServer
  ~30-46 % instead of ~11 % on the reference machine). An identical copy of the Metal driver in `/System/Library/Extensions`,
  plus a link from `/Library/GPUBundles/Navi48Metal.bundle` to it, fixes that. Edge and other apps load it through the link too.
- **Safari's H.264 / HEVC decoding**: for the same reason Safari's GPU process cannot load the video driver
  `/Library/GPUBundles/Navi48VADriver.bundle` and decodes H.264 / HEVC in software. A copy in `/System/Library/Extensions` plus a
  link fixes it the same way (Safari 4K60 H.264: on the card, ~4 % CPU on the reference machine).

The installer does this step **only if authenticated root is already off** on your Mac (`csrutil authenticated-root status` says
`disabled`). Otherwise the list of changes says "macOS system volume: not changed", the step is skipped, and everything else
installs and works as before. The installer never turns authenticated root off for you.

To allow it (your decision: it means macOS no longer verifies its own system volume at start, as with any other root patch):
FileVault must be off; on an OpenCore Mac add the bit `0x800` to `csr-active-config` (e.g. `03000000` -> `03080000`, under
`NVRAM -> Add -> 7C436110-AB2A-4BBB-A880-FE41995C9F82`, listed under `NVRAM -> Delete` as well), restart, then run **RDNA4 Install**.

What the step does, in one go:
1. signs the AV1 decoder with this Mac's own key (like the other GPU bundles) and checks the signatures of the installed Metal and video drivers;
2. mounts the system volume once, copies `Navi48AV1Decoder.bundle` to `/System/Library/Video/Plug-Ins` and exact copies of the
   installed `Navi48Metal.bundle` and `Navi48VADriver.bundle` to `/System/Library/Extensions`, compares each copy with its source
   and verifies it;
3. makes **one** new boot snapshot of the system volume (`bless --create-snapshot`). Other root patches you have stay in it: the
   installer never goes back to Apple's sealed snapshot. If anything does not check out, the system volume is put back as it was,
   no snapshot is made, and the rest of the install continues;
4. at the next start the boot guard makes `/Library/GPUBundles/Navi48Metal.bundle` and `/Library/GPUBundles/Navi48VADriver.bundle`
   links to the system copies (the real folders are kept as `/Library/GPUBundles/.Navi48Metal.bundle.real` and
   `.Navi48VADriver.bundle.real`).

At every start the boot guard checks both links, each on its own. If a system copy is gone (a **macOS update** replaces the system
volume) or has different code than the installed driver, it puts that real folder back and writes one line to
`/var/log/navi48-nbguard.log`: Safari then draws (Metal) or decodes H.264 / HEVC (video driver) in software again, nothing else
changes. To get the feature back after a macOS update, run the step again from the
release folder (the files of `RDNA4 Install.app/Contents/Resources/Installer`) and restart:

```
sudo sh n48-install-root.sh system-video .
```

**Undo:** **RDNA4 Uninstall** removes the links (the real folders come back first), the three system copies (one mount, one new
snapshot) and everything else. To remove only this step: `sudo sh n48-install-root.sh system-video-remove`, then restart. If
authenticated root was turned on again in the meantime, the uninstall still removes everything else and lists the three system
copies in `/Library/Application Support/RDNA4/system-leftovers.txt`; they go with `system-video-remove` (once authenticated root is
off) or with the next macOS update.

## If the Mac does not start

1. In the OpenCore boot menu choose **RDNA4: Remove the driver (restore the pre-install config)**. It restores your previous OpenCore settings and restarts.
   Once macOS is up, run **RDNA4 Uninstall** to remove the rest.
2. Or boot from the EFI copy on your USB stick.
3. Kill switches in `boot-args`: `navi48bringup=0` (driver off), `-liluoff` (all Lilu plugins off, including AMFIAnchor).

## Manual install (for experts)

Everything the installer does, by hand, with nothing hidden. A Mac set up this way is yours to maintain: **RDNA4 Uninstall** cannot
undo it (there is no receipt), and **RDNA4 Install** refuses to run over it. Use either the installer or these steps, not both.

### 0. Before you start

- A working OpenCore EFI (e.g. built with the [Dortania guide](https://dortania.github.io/OpenCore-Install-Guide/)) and macOS 26
  from Apple. **Back up your EFI folder to a USB stick.**
- `Misc -> Security -> Vault` = `Optional` (Vault refuses any new file in the EFI).
- `/Library/GPUBundles` is guarded by SIP. In `config.plist` set `NVRAM -> Add -> 7C436110-AB2A-4BBB-A880-FE41995C9F82 ->
  csr-active-config` to `03000000` (data), list `csr-active-config` under `NVRAM -> Delete -> 7C436110-...`, restart.
  AMFI stays **on**; no `amfi=` boot-arg is needed.
- No other RDNA4 driver at the same time (e.g. RX4Darwin's `AMDRadeonRDNA4.kext`, WhateverGreen GPU patches for this card).
- Get the files: open the release DMG, right-click **RDNA4 Install** -> Show Package Contents, and copy
  `Contents/Resources/Installer` to a folder of your own. Every command below runs in that folder:

```
cp -R "/Volumes/RDNA4 <version>/RDNA4 Install.app/Contents/Resources/Installer" ~/rdna4-manual
xattr -dr com.apple.quarantine ~/rdna4-manual
cd ~/rdna4-manual
P=payload
CARD=navi48        # RX 9070 / 9070 XT; RX 9060 XT: navi44
```

- Mount the EFI partition (`diskutil list`, then `sudo diskutil mount diskXsY`); below it is `/Volumes/EFI`.

### 1. This Mac's own signing key (AMFI stays on)

The GPU bundles must be signed under a root that AMFIAnchor trusts. You make that root yourself, on this Mac; it never leaves it.

```
sudo ./n48-sign.sh init
sudo ./n48-sign.sh anchor /Volumes/EFI/EFI/OC/Kexts/Navi48LocalAnchor.kext
mkdir -p /tmp/rdna4-signed
sudo ./n48-sign.sh sign $P/GPUBundles/Navi48Metal.bundle    /tmp/rdna4-signed/Navi48Metal.bundle
sudo ./n48-sign.sh sign $P/GPUBundles/Navi48VADriver.bundle /tmp/rdna4-signed/Navi48VADriver.bundle
```

The key folder (`/Library/Application Support/RDNA4/Signing`, root only) holds this Mac's private key: keep it private. Anything
signed under it gets platform trust **on this Mac** only. Deleting the folder and the anchor kext withdraws it. This follows
AMFIAnchor's own "sign your own modules" guide (AMFIAnchor by b00t0x, BSD-3-Clause).

### 2. EFI: kexts and `Kernel -> Add`

```
cp -R $P/EFI-Kexts/Navi48Bringup.kext /Volumes/EFI/EFI/OC/Kexts/
cp -R $P/EFI-Kexts/Lilu.kext $P/EFI-Kexts/AMFIAnchor.kext /Volumes/EFI/EFI/OC/Kexts/   # only if yours are missing or older
```

Lilu must be 1.7.2 or newer (older versions turn themselves off on macOS 26; AMFIAnchor needs 1.7.2). Then add to
`Kernel -> Add`, in this order:

| Order | BundlePath | ExecutablePath | MinKernel | MaxKernel |
|---|---|---|---|---|
| 1 (first) | `Lilu.kext` | `Contents/MacOS/Lilu` | | |
| 2 | `AMFIAnchor.kext` | `Contents/MacOS/AMFIAnchor` | `20.0.0` | `25.99.99` |
| 3 | `Navi48LocalAnchor.kext` (step 1) | *(empty: it has no code)* | `20.0.0` | `25.99.99` |
| ... | your other kexts | | | |
| last | `Navi48Bringup.kext` | `Contents/MacOS/Navi48Bringup` | | |

`PlistPath` = `Contents/Info.plist`, `Arch` = `Any`, `Enabled` = `true` for each.

### 3. EFI: boot-args

Print the driver's boot-args:

```
grep -v '^#' $P/defaults/$CARD.bootargs | tr '\n' ' '; echo
```

Add them to `NVRAM -> Add -> 7C436110-AB2A-4BBB-A880-FE41995C9F82 -> boot-args`, after your own (remove older `navi48*` /
`rdna4-*` entries first), and make sure `boot-args` is listed in `NVRAM -> Delete -> 7C436110-AB2A-4BBB-A880-FE41995C9F82`
(OpenCore only overwrites a variable listed there). Check the file with `plutil -lint /Volumes/EFI/EFI/OC/config.plist`.

### 4. macOS: kexts and GPU bundles

```
sudo cp -R $P/Extensions/RDNA4FB.kext $P/Extensions/Navi48Accel.kext /Library/Extensions/
sudo cp -R /tmp/rdna4-signed/Navi48Metal.bundle /tmp/rdna4-signed/Navi48VADriver.bundle /Library/GPUBundles/
# Metal 4: the bundle offers Metal 4 only when these two marker files exist
sudo touch /Library/GPUBundles/Navi48Metal.metal4-on /Library/GPUBundles/Navi48Metal.metal4-family
# HEVC hardware encode: VideoToolbox looks for AMDRadeonVADriver2. Only if NO AMDRadeonVADriver2.bundle exists yet:
sudo mkdir -p /Library/GPUBundles/AMDRadeonVADriver2.bundle/Contents/MacOS
sudo ln -s /Library/GPUBundles/Navi48VADriver.bundle/Contents/MacOS/Navi48VADriver \
  /Library/GPUBundles/AMDRadeonVADriver2.bundle/Contents/MacOS/AMDRadeonVADriver2
```

### 5. macOS: services

```
sudo mkdir -p /usr/local
sudo cp -R $P/navi48 /usr/local/navi48
sudo cp -R $P/python /usr/local/navi48/python      # the services' own Python 3.12 (python-build-standalone)
sudo cp $P/LaunchDaemons/*.plist /Library/LaunchDaemons/
sudo chmod 644 /Library/LaunchDaemons/com.navi48.*.plist
sudo mkdir -p /Library/Logs/RDNA4 "/Library/Application Support/Navi48/apps-state"
echo '{"boot_id": "manual-install", "time": "'"$(date '+%Y-%m-%d %H:%M:%S')"'"}' | \
  sudo tee "/Library/Application Support/Navi48/apps-state/installed.json" >/dev/null
```

The package has no symbolic links (some unpackers break them); create the Python ones:

```
cd /usr/local/navi48/python
while read -r l t; do sudo rm -f "$l"; sudo ln -s "$t" "$l"; done <<'LINKS'
bin/2to3 2to3-3.12
bin/idle3 idle3.12
bin/pydoc3 pydoc3.12
bin/python python3.12
bin/python3 python3.12
bin/python3-config python3.12-config
lib/pkgconfig/python3-embed.pc python-3.12-embed.pc
lib/pkgconfig/python3.pc python-3.12.pc
share/man/man1/python.1 python3.12.1
share/man/man1/python3.1 python3.12.1
LINKS
cd ~/rdna4-manual
/usr/local/navi48/python/bin/python3 -I -c 'import sqlite3, ctypes, plistlib, hashlib, json' && echo python ok
```

Boot-guard flags (which one-boot switches the guard re-arms after a verified boot):

```
sudo mkdir -p /usr/local/navi48/nb
grep -v '^#' $P/defaults/$CARD.always | while IFS='=' read -r f v; do
  [ -n "$f" ] && printf '%s' "$v" | sudo tee "/usr/local/navi48/nb/$f" >/dev/null
done
```

Owner, permissions, quarantine (launchd refuses programs that are not root-owned or that carry the download flag):

```
for d in /Library/Extensions/RDNA4FB.kext /Library/Extensions/Navi48Accel.kext /Library/GPUBundles/Navi48Metal.bundle \
         /Library/GPUBundles/Navi48VADriver.bundle /Library/GPUBundles/AMDRadeonVADriver2.bundle /usr/local/navi48; do
  [ -e "$d" ] || continue
  sudo chown -R root:wheel "$d"; sudo chmod -R go-w "$d"; sudo chmod -R a+rX "$d"; sudo xattr -dr com.apple.quarantine "$d"
done
sudo chown root:wheel /Library/GPUBundles/Navi48Metal.metal4-*; sudo chmod 644 /Library/GPUBundles/Navi48Metal.metal4-*
```

The desktop service only starts programs whose checksums are in its manifest
(`/usr/local/navi48/desktop/manifest.json`: driver versions, macOS build, file hashes). Write it with the `manifest` command of
this repository's [`n48-install-root.sh`](n48-install-root.sh) (it reads files, writes only the manifest; release DMGs up to rc5c
do not have this command yet). Run it again after you replace a driver file or update macOS:

```
sudo sh /path/to/repo/installer/n48-install-root.sh manifest /Volumes/EFI
```

### 6. NVRAM switches

```
grep -v '^#' $P/defaults/$CARD.nvram | while IFS='=' read -r k v; do
  case "$k" in navi48-*) sudo nvram "$k=$v" ;; esac
done
```

### 7. Optional: the apps

```
sudo mkdir -p /Applications/RDNA4
sudo cp -R "apps/RDNA4 Settings.app" "apps/RDNA4 Report.app" /Applications/RDNA4/
sudo xattr -dr com.apple.quarantine /Applications/RDNA4
```

(Leave out RDNA4 Uninstall: it only undoes what the installer did.)

### 7b. Optional: AV1 / VP9 decode and Safari on the GPU (authenticated root off only)

See [the section above](#optional-av1-hardware-decode-and-safari-on-the-gpu-system-volume) for what this means. The installer's
`system-video` command needs its receipt, so a manual install does it by hand (the device is the one under `diskutil info /`'s
`Device Node` without its last `sN`, e.g. `/dev/disk3s4s1` -> `/dev/disk3s4`):

```
sudo ./n48-sign.sh sign $P/VideoPlugIns/Navi48AV1Decoder.bundle /tmp/rdna4-signed/Navi48AV1Decoder.bundle
sudo mkdir /private/var/tmp/sysvol && sudo mount -o nobrowse -t apfs /dev/diskXsY /private/var/tmp/sysvol
sudo cp -R /tmp/rdna4-signed/Navi48AV1Decoder.bundle /private/var/tmp/sysvol/System/Library/Video/Plug-Ins/
sudo cp -R /Library/GPUBundles/Navi48Metal.bundle /Library/GPUBundles/Navi48VADriver.bundle /private/var/tmp/sysvol/System/Library/Extensions/
sudo chown -R root:wheel /private/var/tmp/sysvol/System/Library/Video/Plug-Ins/Navi48AV1Decoder.bundle \
  /private/var/tmp/sysvol/System/Library/Extensions/Navi48Metal.bundle /private/var/tmp/sysvol/System/Library/Extensions/Navi48VADriver.bundle
sudo bless --folder /private/var/tmp/sysvol/System/Library/CoreServices --bootefi --create-snapshot
sudo umount /private/var/tmp/sysvol
sudo touch /usr/local/navi48/nb/metal-system-link /usr/local/navi48/nb/vadriver-system-link   # the boot guard makes the links at the next start
```

Undo: `sudo rm /usr/local/navi48/nb/metal-system-link /usr/local/navi48/nb/vadriver-system-link`; for each of `Navi48Metal` and
`Navi48VADriver`: if `/Library/GPUBundles/<name>.bundle` is a link,
`sudo rm /Library/GPUBundles/<name>.bundle && sudo mv /Library/GPUBundles/.<name>.bundle.real /Library/GPUBundles/<name>.bundle`;
then mount the system volume as above, delete the three bundles there, `bless ... --create-snapshot` again and restart.

### 8. Allow and restart

```
sudo kmutil load -p /Library/Extensions/RDNA4FB.kext
sudo kmutil load -p /Library/Extensions/Navi48Accel.kext
```

Click **Allow** in System Settings -> Privacy & Security (macOS may ask for one more restart for it), then restart. The first boot
takes 1-2 minutes before the desktop comes; wait.

### Manual uninstall

1. Put back your `config.plist` backup (or remove the four `Kernel -> Add` entries you added and the driver's boot-args), and
   delete `Navi48Bringup.kext` and `Navi48LocalAnchor.kext` from `EFI/OC/Kexts` (Lilu / AMFIAnchor only if nothing else uses them).
   If you did step 7b, undo it first (see there).
2. Delete the files of steps 4, 5 and 7:

```
sudo launchctl bootout system /Library/LaunchDaemons/com.navi48.*.plist 2>/dev/null
sudo rm -rf /Library/Extensions/RDNA4FB.kext /Library/Extensions/Navi48Accel.kext \
  /Library/GPUBundles/Navi48Metal.bundle /Library/GPUBundles/Navi48VADriver.bundle /Library/GPUBundles/Navi48Metal.metal4-* \
  /usr/local/navi48 /Library/LaunchDaemons/com.navi48.*.plist /Library/Logs/RDNA4 "/Library/Application Support/Navi48" \
  /Applications/RDNA4
```

   Delete `/Library/GPUBundles/AMDRadeonVADriver2.bundle` only if you made it in step 4 (it holds just the link).
3. NVRAM: `sudo nvram -d <key>` for every key in `defaults/<card>.nvram`, plus the ones RDNA4 Settings may have written:
   `navi48-s3one navi48-fan-curve navi48-fan-zero navi48-n44 navi48-gfxmax navi48-gfxcg navi48-idlex navi48-gva navi48-vcnrt`.
4. To withdraw the signing trust: `sudo rm -rf "/Library/Application Support/RDNA4/Signing"` (after the anchor kext is gone).
5. Restart.

## Firefox

Firefox on the card needs the boot-arg `ipc_control_port_options=0`. It lowers a macOS protection of process control ports, so the
installer does **not** set it: add it yourself to `boot-args` in OpenCore if you use Firefox and accept that trade-off.
Edge, Brave and other Chromium browsers do not need it.

## Fan settings without the app

The app writes these NVRAM keys; they apply at the next restart:

```
sudo nvram navi48-fan-zero=0                                  # fans always turn
sudo nvram navi48-fan-zero=1                                  # fans stop while cool (the card's default)
sudo nvram navi48-fan-curve=40:30,55:40,65:55,75:75,85:100    # 5 points, hotspot C : fan %
sudo nvram -d navi48-fan-curve                                # back to the card's automatic curve
```

The driver checks every curve against the card's own limits (rising temperatures, speeds never falling, last point at least 50 %
and at most 95 C) and refuses anything else; `ioreg -r -c Navi48Bringup -l | grep FanSettings` shows what is in force.
