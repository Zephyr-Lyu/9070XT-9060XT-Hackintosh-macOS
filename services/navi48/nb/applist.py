#!/usr/local/navi48/python/bin/python3
# roadmap-4k160 895: the keys of the application allow-list that the service applied last (apps2.py --run writes one JSON line per boot
# to /var/log/navi48-apps.log), in the form the driver reads from NVRAM navi48-applist: hexadecimal keys separated by commas.
# The key is Navi48AppKey.h's: 60-bit FNV-1a of the first 16 characters of the process name (0 becomes 1). Prints nothing on any doubt.
import json, sys
LOG = sys.argv[1] if len(sys.argv) > 1 else '/var/log/navi48-apps.log'
def key(name):
    h = 0xcbf29ce484222325
    for c in name.encode('utf-8')[:16]:
        h = ((h ^ c) * 0x100000001b3) & 0xffffffffffffffff
    h &= (1 << 60) - 1
    return h or 1
try:
    names = None; kmax = None
    for line in open(LOG, errors='replace'):
        i = line.find('{')
        if i < 0 or '"allow_list_applied"' not in line: continue
        try: r = json.loads(line[i:])
        except ValueError: continue
        if r.get('status') == 'allow_list_applied' and isinstance(r.get('names'), list): names = r['names']; kmax = r.get('kernel_max')
    keys = []
    for n in names or []:
        if isinstance(n, str) and n:
            k = key(n)
            if k not in keys: keys.append(k)
    # apps5 (15 Nov): the first keys in the service's priority order (hand-kept list first) instead of nothing when there are more than fit.
    # How many the driver reads at boot (n48applist::kMaxKeys): 64 from 0.0.921 (its table has 128 entries), 32 before. An older driver given
    # more than it reads would refuse the whole text, so 64 only when the last applied list came from a 128-entry kernel.
    early = 64 if isinstance(kmax, int) and kmax >= 128 else 32
    # 0.0.993: a driver that reads more says so ("Navi48,AppListEarlyMax"); then the whole list fits (128 = the kernel table)
    try:
        import subprocess, re
        reg = subprocess.run(['/usr/sbin/ioreg', '-r', '-c', 'Navi48Bringup', '-d', '1', '-w', '0'], capture_output=True, text=True, timeout=20,
                             env={'PATH': '/usr/bin:/bin:/usr/sbin:/sbin', 'LANG': 'C'}).stdout
        m = re.search(r'"Navi48,AppListEarlyMax" = (\d+)', reg)
        if m and int(m.group(1)) > early: early = min(int(m.group(1)), 128)
    except Exception:
        pass
    if keys: print(','.join('%x' % k for k in keys[:early]))
except Exception:
    pass
