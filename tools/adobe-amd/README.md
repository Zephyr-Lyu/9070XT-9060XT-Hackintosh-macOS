# Adobe AMD Fix (automatic)

Adobe Photoshop, Premiere Pro, Media Encoder and other Adobe apps on an **AMD Ryzen** Hackintosh, without redoing a patch after every
Adobe install or update. Works with any graphics card; it is not tied to the RDNA4 driver except for borrowing its Python.

## What it does

Adobe ships Intel MKL. On an AMD CPU, MKL's `mkl_serv_intel_cpu_true()` returns 0, MKL picks a code path whose library Adobe does not
ship, and the app exits (Photoshop closes right after start) or loses its fast CPU code paths (Premiere, Media Encoder).

`mklpatch.py` makes that one function return 1 (`mov eax, 1; ret`), the well-known community fix, but without version-specific
offsets: it finds the function in every `libmkl*.dylib` of every Adobe app through the file's own Mach-O symbol table (thin or fat
x86_64). The patched copy is ad-hoc signed and swapped in atomically (a running app is not disturbed); the original is kept in
`/Library/Application Support/RDNA4/adobe-amd/backup` and put back on uninstall.

The service is root and works inside folders an ordinary user can write, so it never follows a symbolic link and never acts on a
path twice: the library's folder is opened link-free, the library must be a regular file with one name, the copy is patched and
signed in a folder only root can enter, and owner and mode are set through the open file. A library behind a link (for example an
Adobe folder moved to another disk and linked back) is left alone and named in the log. `python3 -B test_mklpatch.py` is the test.

A root service (`com.rdna4.adobe-mkl`) runs it at boot, every 5 minutes and whenever `/Applications` changes, so new Adobe apps and
Adobe updates are patched without you doing anything. Unchanged files are skipped (a run takes well under a second); files written in
the last 2 minutes are left for the next run, while an updater may still be writing them.

Only those 6 bytes of Adobe's MKL libraries are changed. Adobe's licensing and sign-in are not touched: use it with your own licensed
Adobe apps.

## Install

1. Python 3 is needed: the RDNA4 driver package brings one (`/usr/local/navi48/python`); otherwise install Apple's Command Line Tools
   (`xcode-select --install`).
2. Double-click **`Install Adobe AMD Fix.command`** (first time: right-click > Open). It asks for your password once and patches the
   Adobe apps that are already installed. The log is `/var/log/rdna4-adobe-mkl.log`.

An Adobe app opened in the first minutes after it was installed or updated may still close once; open it again after the next run.

Check without changing anything: `python3 mklpatch.py --check`.

## Optional: AdobeWatch

**`Install AdobeWatch (optional).command`** installs a small login agent that keeps Adobe's background services (Creative Cloud login
agents, Finder extensions) off while no Adobe app is open, and stops them 10 s after the last Adobe app closes (they use a few GB of
RAM). Creative Cloud then opens only when you click it. Log: `~/Library/Logs/AdobeWatch.log`. Source: `watch.swift`
(`build.sh` rebuilds `bin/AdobeWatch`).

## Uninstall

**`Uninstall Adobe AMD Fix.command`** stops the service, puts the original Adobe libraries back, removes AdobeWatch and turns Adobe's
login services on again.

---

**Türkçe:** AMD Ryzen Hackintosh'ta Adobe uygulamaları için otomatik MKL yaması. Her Adobe sürümünde çalışır; Adobe güncellenince ya da
yeni bir Adobe uygulaması kurulunca kendiliğinden yeniden yamalar. Kurulum: `Install Adobe AMD Fix.command` dosyasına çift tıklayın
(parola bir kez sorulur). Adobe'nin arka plan servislerini yalnızca bir Adobe uygulaması açıkken çalıştırmak isterseniz
`Install AdobeWatch (optional).command`. Kaldırma: `Uninstall Adobe AMD Fix.command`. Adobe lisansına dokunmaz; kendi lisanslı Adobe
uygulamalarınızla kullanın.
