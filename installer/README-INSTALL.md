# Installing the RDNA4 driver (RX 9070 / RX 9070 XT, RX 9060 XT in progress)

> DRAFT for the first public release. Values marked *(draft)* are still under review.

## Before you start

| You need | |
|---|---|
| A PC that boots macOS with **OpenCore** 1.0.x | OpenCore `Misc -> Security -> Vault` must be `Optional` |
| **macOS 26 Tahoe** | built and tested on 26.7.2; other 26.x builds untested |
| An **AMD Radeon RX 9070 / 9070 XT** (Navi 48, PCI `1002:7550`) | RX 9060 XT (`1002:7590`): the driver only identifies it for now |
| ~2 GB free disk space | |
| A **copy of your working EFI folder on a USB stick** | always, before any driver change |

Not needed: turning SIP off, `amfi=0x80`, Terminal. AMFI stays **on**.

Do not run two RDNA4 drivers at once (e.g. RX4Darwin's `AMDRadeonRDNA4.kext`, WhateverGreen GPU patches): disable them first.

## Easy way (recommended)

1. Download `RDNA4-Driver-<version>.zip` from Releases and check its SHA-256 against the value on the release page.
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
  - **RDNA4 Report**: a report file for bug reports (no serial numbers, user names or other logs);
  - **RDNA4 Uninstall**: uninstall, puts everything back as it was.

It refuses to run (and changes nothing) on a Mac where the driver was installed by hand, or where OpenCore Vault is on.

## If the Mac does not start

1. In the OpenCore boot menu choose **RDNA4: Remove the driver (restore the pre-install config)**. It restores your previous OpenCore settings and restarts.
   Once macOS is up, run **RDNA4 Uninstall** to remove the rest.
2. Or boot from the EFI copy on your USB stick.
3. Kill switches in `boot-args`: `navi48bringup=0` (driver off), `-liluoff` (all Lilu plugins off, including AMFIAnchor).

## Manual install (for experts)

Everything the installer does, by hand. Paths are relative to the unpacked release
(`RDNA4 Install.app/Contents/Resources/Installer/`).

### 1. Kexts in `EFI/OC/Kexts` and `Kernel -> Add`

Copy `payload/EFI-Kexts/*.kext` (skip Lilu / AMFIAnchor if you already have them) and add, in this order:

| Order | BundlePath | ExecutablePath | MinKernel | MaxKernel |
|---|---|---|---|---|
| 1 | `Lilu.kext` (1.7.2 or newer) | `Contents/MacOS/Lilu` | | |
| 2 | `AMFIAnchor.kext` | `Contents/MacOS/AMFIAnchor` | `20.0.0` | `25.99.99` |
| 3 | your own anchor kext (step 2) | *(empty)* | `20.0.0` | `25.99.99` |
| ... | your other kexts | | | |
| last | `Navi48Bringup.kext` | `Contents/MacOS/Navi48Bringup` | | |

`PlistPath` = `Contents/Info.plist`, `Arch` = `Any`, `Enabled` = `true` for each.

### 2. This Mac's own signing (AMFI stays on)

```
sudo ./n48-sign.sh init
sudo ./n48-sign.sh anchor /Volumes/EFI/EFI/OC/Kexts/Navi48LocalAnchor.kext
sudo ./n48-sign.sh sign payload/GPUBundles/Navi48Metal.bundle    /Library/GPUBundles/Navi48Metal.bundle
sudo ./n48-sign.sh sign payload/GPUBundles/Navi48VADriver.bundle /Library/GPUBundles/Navi48VADriver.bundle
```

If an older copy is already in `/Library/GPUBundles`, move it away first (the tool never overwrites).
The key folder (`/Library/Application Support/RDNA4/Signing`, root only) holds this Mac's private key: keep it private. Anything
signed under it gets platform trust **on this Mac**; nobody else has the key. Deleting the folder and the anchor kext withdraws it.
This follows AMFIAnchor's own "sign your own modules" guide (AMFIAnchor by b00t0x, BSD-3-Clause).

### 3. boot-args

In `NVRAM -> Add -> 7C436110-AB2A-4BBB-A880-FE41995C9F82 -> boot-args` add the lines of `payload/defaults/navi48.bootargs` *(draft)*
(remove older `navi48*` / `rdna4-*` entries first), and make sure `boot-args` is listed in
`NVRAM -> Delete -> 7C436110-AB2A-4BBB-A880-FE41995C9F82`.

### 4. Framebuffer and services

```
sudo cp -R payload/Extensions/*.kext /Library/Extensions/
sudo cp -R payload/navi48 /usr/local/navi48
sudo cp payload/LaunchDaemons/*.plist /Library/LaunchDaemons/
```

Then **Allow** the extensions in System Settings -> Privacy & Security.

### 5. Driver switches (NVRAM)

Each line of `payload/defaults/navi48.nvram` *(draft)*: `sudo nvram <key>=<value>`.

### 6. Restart

### Manual uninstall

Put back your `config.plist` backup, delete the files above, `sudo nvram -d <key>` for each switch, restart.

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
