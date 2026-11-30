#!/bin/sh
# install-smcgpu.sh: adds SMCNavi48GPU.kext (VirtualSMC plugin: GPU temperature as SMC TG0d / TG0D) to the OpenCore EFI on $DISK (default disk2s1 = the EFI this Mac boots from, 21 Nov 2026).
#  1. mounts the EFI, 2. copies the WHOLE EFI folder to ~/rdna4-build/backup/efi-pre-smcgpu, 3. checks that the EFI's VirtualSMC and Lilu
#  export every symbol the plugin needs (stops otherwise), 4. copies the kext to EFI/OC/Kexts and adds ONE Kernel>Add entry right after
#  SMCAMDProcessor (or VirtualSMC), 5. checks the new config (plutil, structure equal to the old one except the new entry).
# Lilu, VirtualSMC, AMFIAnchor and every other file stay untouched. Undo: restore-efi-smcgpu.sh. Run as root.
set -eu
[ "$(id -u)" = 0 ] || { echo "root gerekli"; exit 1; }
DISK=${DISK:-disk2s1}
B=$HOME/rdna4-build; S=$B/smcgpu; BK=$B/backup/efi-pre-smcgpu-$DISK
diskutil mount $DISK >/dev/null
MP=$(diskutil info $DISK | awk -F': *' '/Mount Point/ {print $2}')
[ -n "$MP" ] && [ -f "$MP/EFI/OC/config.plist" ] || { echo "DURDUM: disk1s1 ($DISK) uzerinde EFI/OC/config.plist yok ($MP)"; exit 1; }
K="$MP/EFI/OC/Kexts"
echo "EFI: $MP"; ls "$K" | tr '\n' ' '; echo
[ -d "$K/VirtualSMC.kext" ] && [ -d "$K/Lilu.kext" ] || { echo "DURDUM: VirtualSMC / Lilu EFI'de yok"; exit 1; }
if [ ! -d "$BK/EFI" ]; then mkdir -p "$BK"; cp -R "$MP/EFI" "$BK/EFI"; fi
/usr/bin/diff -rq "$BK/EFI" "$MP/EFI" >/dev/null && echo "yedek: $BK/EFI (EFI ile ayni)" || { echo "DURDUM: yedek EFI ile ayni degil"; exit 1; }
/usr/bin/nm -gU "$K/VirtualSMC.kext/Contents/MacOS/VirtualSMC" "$K/Lilu.kext/Contents/MacOS/Lilu" 2>/dev/null | awk '{print $NF}' | sort -u > /tmp/n48smc-exports.txt
missing=0; while read -r s; do grep -qx "$s" /tmp/n48smc-exports.txt || { echo "EKSIK: $s"; missing=1; }; done < "$S/need-symbols.txt"
[ "$missing" = 0 ] || { echo "DURDUM: gereken semboller EFI'deki VirtualSMC/Lilu'da yok; hicbir sey degismedi"; exit 1; }
echo "semboller: hepsi var ($(wc -l < "$S/need-symbols.txt" | tr -d ' '))"
/usr/bin/python3 - "$MP/EFI/OC/config.plist" <<'PY'
import plistlib, sys, copy
p = sys.argv[1]
old = plistlib.load(open(p, 'rb'))
add = old['Kernel']['Add']
if any(e.get('BundlePath') == 'SMCNavi48GPU.kext' for e in add): sys.exit('zaten var: degistirilmedi')
idx = [i for i, e in enumerate(add) if e.get('BundlePath') in ('SMCAMDProcessor.kext', 'VirtualSMC.kext') and e.get('Enabled')]
if not idx: sys.exit('VirtualSMC girisi yok')
base = add[idx[-1]]
new = {k: base[k] for k in base}
new.update({'BundlePath': 'SMCNavi48GPU.kext', 'Comment': 'RDNA4: GPU temperature as SMC TG0d/TG0D (iStat)', 'Enabled': True,
            'ExecutablePath': 'Contents/MacOS/SMCNavi48GPU', 'PlistPath': 'Contents/Info.plist', 'MinKernel': '20.0.0', 'MaxKernel': ''})
cfg = copy.deepcopy(old)
cfg['Kernel']['Add'].insert(idx[-1] + 1, new)
data = plistlib.dumps(cfg, sort_keys=False)
chk = plistlib.loads(data)
a2 = chk['Kernel']['Add']; del a2[idx[-1] + 1]
assert chk == old, 'yapi farkli'
open(p + '.new', 'wb').write(data)
print('config: yeni giris', idx[-1] + 1, 'sirada, sonrasi', base.get('BundlePath'), '; alanlar', sorted(new))
PY
cp -R "$S/build/SMCNavi48GPU.kext" "$K/SMCNavi48GPU.kext"
xattr -cr "$K/SMCNavi48GPU.kext"
/usr/bin/plutil -lint "$MP/EFI/OC/config.plist.new"
mv -f "$MP/EFI/OC/config.plist.new" "$MP/EFI/OC/config.plist"
echo "KURULDU: SMCNavi48GPU.kext EFI'de; config.plist'e bir giris eklendi. Simdi yeniden baslat."
