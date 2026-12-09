#!/usr/bin/python3
# manifest-991.py <manifest in> <manifest out> <bringup uuid> <fb uuid> <accel uuid> <path=sha256>...
# Text edit of the desktop manifest (the service relies on the ORDER of "drivers", so it is never re-encoded): the three driver entries
# get their new version + UUID, and each given file's hash is replaced (installed_files by full path, package_files by name).
import json, re, sys
src, dst, ub, uf, ua = sys.argv[1:6]; pairs = [a.split('=', 1) for a in sys.argv[6:]]
t = open(src).read(); old = json.loads(t)
for ident, ver, u in (('com.navi48.bringup', '0.0.991', ub), ('com.hackintosh.RDNA4FB', '0.0.26', uf), ('com.navi48.accelprobe', '0.0.17', ua)):
    t, n = re.subn(r'("%s": \[")[^"]+(", ")[0-9A-Fa-f-]{36}("\])' % re.escape(ident), r'\g<1>%s\g<2>%s\g<3>' % (ver, u), t)
    if n != 1: sys.exit('driver entry %s found %d times' % (ident, n))
for path, h in pairs:
    t, n = re.subn(r'("%s": ")[0-9a-f]{64}(")' % re.escape(path), r'\g<1>%s\g<2>' % h, t)
    if n != 1: sys.exit('hash entry %s found %d times' % (path, n))
new = json.loads(t)
if list(new) != list(old) or list(new['drivers']) != list(old['drivers']): sys.exit('order changed')
open(dst, 'w').write(t); print('manifest: 3 drivers, %d hashes' % len(pairs))
