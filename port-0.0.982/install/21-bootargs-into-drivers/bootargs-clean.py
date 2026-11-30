#!/usr/bin/python3
# bootargs-clean.py <config in> <config out> : removes the 31 switches now built into the drivers (kernel 0.0.992, RDNA4FB 0.0.26,
# Accel 0.0.17) from NVRAM > Add > 7C436110 > boot-args, as TEXT (only that one <string> changes). Every other word stays in its order.
# The result must parse and equal the old content with only boot-args changed, else nothing is written.
import plistlib, sys, copy, html
G = '7C436110-AB2A-4BBB-A880-FE41995C9F82'
BUILT_IN = {'navi48bringup=1','navi48-stage=17','navi48-psp=1','navi48-interrupts=1','navi48-userq=3','navi48-native=1','navi48-aux=1','rdna4-off=0',
  'navi48-metal=1','navi48-metal-ws=1','navi48-metal-disp=1','navi48-metal-fact=0','navi48-accel-gate=0','navi48-disp2=1','navi48-fb2=1',
  'navi48-dmubcmd=1','navi48-m6=1','navi48-m6flip=1','navi48-dal-numdisplays=1','navi48-dal-wmtable=1','rdna4-vbl=1','rdna4-hwcursor=1',
  'rdna4-curmode=2','navi48-dp120-linktest=1','navi48-dp160-trial=1','navi48-dp160-dcf750=1','navi48-hdmi-rates-norestore=1',
  'navi48-early-dal=1','navi48-dalsmc=1','navi48-apps=1','navi48-multisession=1'}
assert len(BUILT_IN) == 31
src, dst = sys.argv[1:3]
raw = open(src, 'rb').read(); text = raw.decode('utf-8'); old = plistlib.loads(raw)
ba = old['NVRAM']['Add'][G]['boot-args']; words = ba.split()
missing = BUILT_IN - set(words)
if missing: sys.exit('not on the line (already removed?): ' + ' '.join(sorted(missing)))
keep = [w for w in words if w not in BUILT_IN]
new_ba = ' '.join(keep)
needle = '<string>%s</string>' % html.escape(ba, quote=False)
if text.count(needle) != 1: sys.exit('boot-args string found %d times as text' % text.count(needle))
new_text = text.replace(needle, '<string>%s</string>' % html.escape(new_ba, quote=False))
want = copy.deepcopy(old); want['NVRAM']['Add'][G]['boot-args'] = new_ba
if plistlib.loads(new_text.encode('utf-8')) != want: sys.exit('result is not the old content with only boot-args changed')
open(dst, 'wb').write(new_text.encode('utf-8'))
print('boot-args: %d words -> %d words; kept: %s' % (len(words), len(keep), new_ba))
