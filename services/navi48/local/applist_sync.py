#!/usr/local/navi48/python/bin/python3
# applist_sync.py (20 Nov 2026): keeps the EARLY application allow-list (NVRAM navi48-applist, read by the kernel driver at the start of
# a boot) in step with the allow-list service, so an application is admitted from the first second of the next boot.
#
# Why. The boot guard writes navi48-applist once per boot, about a minute after the start, from the last "allow_list_applied" line of
# /var/log/navi48-apps.log (nb/applist.py). The service applies its list only about two minutes after the start, and applications found
# later in the session are logged as "added_later". So a new application reached the early list two boots later, and anything started
# in the first two minutes of a boot (login items: Riot Client, Steam) was declined until it was restarted.
#
# What. Run by launchd every 30 seconds (WatchPaths on /var/log/navi48-apps.log never fired: measured 20 Nov 2026, runs = 0 after the
# service had appended to the log; a run that finds nothing to do reads one small file and exits): the names of the last applied list plus every name added later, as
# keys in the service's order (Navi48AppKey.h: 60-bit FNV-1a of the first 16 characters of the process name; the same code as
# nb/applist.py), the first 64 (32 for a kernel table below 128 entries) - what the driver reads at boot.
# Writes only when the guard's own conditions hold: nb/always-applist exists, nb/state says this boot is verified, and the NVRAM
# variable is armed (the guard sets it to 0 after an unverified boot). `--print` prints the text instead of writing.
import json, os, subprocess, sys
LOG = '/var/log/navi48-apps.log'
NB = '/usr/local/navi48/nb'
NVRAM = '/usr/sbin/nvram'
def key(name):
    h = 0xcbf29ce484222325
    for c in name.encode('utf-8')[:16]:
        h = ((h ^ c) * 0x100000001b3) & 0xffffffffffffffff
    h &= (1 << 60) - 1
    return h or 1
def wanted(log=LOG):
    names = None; kmax = None
    for line in open(log, errors='replace'):
        i = line.find('{')
        if i < 0: continue
        try: r = json.loads(line[i:])
        except ValueError: continue
        st = r.get('status'); ns = r.get('names')
        if not isinstance(ns, list): continue
        if st == 'allow_list_applied': names = list(ns); kmax = r.get('kernel_max')
        elif st == 'added_later' and names is not None: names += ns
    keys = []
    for n in names or []:
        if isinstance(n, str) and n:
            k = key(n)
            if k not in keys: keys.append(k)
    early = 64 if isinstance(kmax, int) and kmax >= 128 else 32
    # 0.0.993: a driver that reads more says so ("Navi48,AppListEarlyMax"); then the whole list fits (128 = the kernel table)
    try:
        import re
        reg = subprocess.run(['/usr/sbin/ioreg', '-r', '-c', 'Navi48Bringup', '-d', '1', '-w', '0'], capture_output=True, text=True, timeout=20,
                             env={'PATH': '/usr/bin:/bin:/usr/sbin:/sbin', 'LANG': 'C'}).stdout
        if 'Navi48Bringup' not in reg: return '', len(keys), 0     # the driver cannot be asked now (shutdown, start): never write a guess
        m = re.search(r'"Navi48,AppListEarlyMax" = (\d+)', reg)
        if m and int(m.group(1)) > early: early = min(int(m.group(1)), 128)
    except Exception:
        return '', len(keys), 0
    return ','.join('%x' % k for k in keys[:early]), len(keys), early
def main():
    text, total, early = wanted(sys.argv[2] if len(sys.argv) > 2 else LOG)
    if len(sys.argv) > 1 and sys.argv[1] == '--print':
        print(text); print('keys %d, early limit %d' % (total, early), file=sys.stderr); return
    if not text or not os.path.exists(NB + '/always-applist'): return
    try: state = open(NB + '/state').read().strip()
    except OSError: return
    if state != 'verified': return
    p = subprocess.run([NVRAM, 'navi48-applist'], capture_output=True, text=True)
    cur = p.stdout.split('\t', 1)[1].strip() if p.returncode == 0 and '\t' in p.stdout else ''
    if not cur or cur == '0' or cur == text: return          # not armed (the guard decides that), or already current
    if subprocess.run([NVRAM, 'navi48-applist=' + text]).returncode == 0:
        subprocess.run([NVRAM, '-s'], capture_output=True); os.sync()
        print('early application allow-list updated: %d of %d keys' % (min(total, early), total), flush=True)
try: main()
except Exception as e: print('applist_sync: %r' % (e,), flush=True)
