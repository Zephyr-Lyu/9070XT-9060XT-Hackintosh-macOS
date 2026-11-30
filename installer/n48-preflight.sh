#!/bin/sh
# n48-preflight.sh - is this Mac ready for the RDNA4 (RX 9070 / 9070 XT / 9060 XT) driver?
# READ-ONLY: changes nothing, needs no password, sends nothing anywhere. Prints a checklist.
set -u
ok=0; warn=0; bad=0
pass() { printf '  [ OK ] %s\n' "$1"; ok=$((ok+1)); }
note() { printf '  [ !! ] %s\n' "$1"; warn=$((warn+1)); }
fail() { printf '  [FAIL] %s\n' "$1"; bad=$((bad+1)); }

echo "RDNA4 driver - preflight (read-only)"
echo

echo "macOS"
ver=$(/usr/bin/sw_vers -productVersion); build=$(/usr/bin/sw_vers -buildVersion)
case "$ver" in
  26.7.2) pass "macOS $ver ($build): the version the driver is built and tested on" ;;
  26.*)   note "macOS $ver ($build): built and tested on 26.7.2; other 26.x builds are untested" ;;
  *)      fail "macOS $ver ($build): not supported (needs macOS 26 Tahoe)" ;;
esac
[ "$(/usr/bin/uname -m)" = x86_64 ] && pass "Intel/AMD (x86_64) Mac" || fail "not an x86_64 machine"

echo; echo "Graphics card"
cards=$(/usr/sbin/ioreg -r -c IOPCIDevice -d 1 -l 2>/dev/null | /usr/bin/awk '
  /"vendor-id"/ { v=$0 } /"device-id"/ { d=$0 }
  /^\+-o|^  \+-o/ { if (v ~ /<02100000>/ && d != "") print d; v=""; d="" }
  END { if (v ~ /<02100000>/ && d != "") print d }' | /usr/bin/sed -E 's/.*<(..)(..)....>.*/\2\1/' | /usr/bin/sort -u)
found=0
for id in $cards; do
  case "$id" in
    7550) pass "AMD 1002:7550 = Navi 48 (RX 9070 XT / 9070 / 9070 GRE): supported, proven"; found=1 ;;
    7551) pass "AMD 1002:7551 = Navi 48 (Radeon AI PRO R9700): same chip, display untested"; found=1 ;;
    7590) note "AMD 1002:7590 = Navi 44 (RX 9060 XT): being ported; the driver stays read-only on it until each step is proven"; found=1 ;;
    75*)  note "AMD 1002:$id = an RDNA4 card this driver does not know yet (please report it)"; found=1 ;;
  esac
done
[ $found = 1 ] || fail "no RDNA4 card (AMD 1002:75xx) found"

echo; echo "Boot loader and kexts"
oc=$(/usr/sbin/nvram 4D1FDA02-38C7-4A6A-9CC6-4BCCA8B30102:opencore-version 2>/dev/null | /usr/bin/awk '{print $2}')
[ -n "$oc" ] && pass "OpenCore $oc" || fail "OpenCore not detected (the driver kext is injected by OpenCore)"
loaded=$(/usr/bin/kmutil showloaded --list-only 2>/dev/null)
echo "$loaded" | /usr/bin/grep -q "as.vit9696.Lilu " && pass "Lilu loaded" || note "Lilu not loaded (needed only for the AMFIAnchor route)"
echo "$loaded" | /usr/bin/grep -q "com.navi48.bringup " && pass "driver kext loaded: $(echo "$loaded" | /usr/bin/grep "com.navi48.bringup " | /usr/bin/awk '{print $7}')" || note "driver kext (com.navi48.bringup) not loaded yet"
echo "$loaded" | /usr/bin/grep -q "com.hackintosh.RDNA4FB " && pass "RDNA4FB loaded" || note "RDNA4FB (console framebuffer) not loaded yet"
for other in AMDRadeonRDNA4 WhateverGreen NootRX NootedRed; do
  echo "$loaded" | /usr/bin/grep -qi "$other" && note "$other is loaded: do not run two RDNA4 drivers on the same card"
done
args=$(/usr/sbin/nvram boot-args 2>/dev/null | /usr/bin/cut -f2-)
case " $args " in *" navi48bringup=1 "*) pass "boot-arg navi48bringup=1 present" ;; *) note "boot-arg navi48bringup=1 missing (the kext stays idle without it)" ;; esac

echo; echo "Code signing (Metal bundle is loaded into every app that uses Metal)"
csr=$(/usr/bin/csrutil status 2>/dev/null | /usr/bin/head -1)
echo "    $csr"
if echo "$loaded" | /usr/bin/grep -q "org.b00t0x.AMFIAnchor "; then
  pass "AMFIAnchor loaded (CA-signed GPU bundles are accepted with AMFI on)"
elif case " $args " in *" amfi=0x80 "*|*" amfi_get_out_of_my_way=1 "*) true ;; *) false ;; esac; then
  note "AMFI is relaxed by a boot-arg (works, but lowers system security)"
else
  note "neither AMFIAnchor nor an AMFI boot-arg: the Metal bundle will be refused (desktop stays on the boot framebuffer)"
fi

echo; echo "Disk"
free=$(/bin/df -k /System/Volumes/Data | /usr/bin/awk 'NR==2 {print int($4/1024)}')
[ "$free" -ge 2048 ] && pass "${free} MB free" || fail "${free} MB free (needs at least 2048 MB)"

echo
echo "Summary: $ok ok, $warn notes, $bad failures"
[ $bad = 0 ]
