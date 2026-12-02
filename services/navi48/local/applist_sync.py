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
# nb/applist.py), the first 64 (32 for a kernel table below 128 entries; 128 when the driver says it reads 128) - what the driver reads at boot.
# Writes only when the guard's own conditions hold: nb/always-applist exists, nb/state says this boot is verified, and the NVRAM
# variable is armed (the guard sets it to 0 after an unverified boot). `--print` prints the text instead of writing.
# apps7 (2 Dec 2026, kernel 0.1.92): which keys and in which order is nb/applist.py's early_keys() (loaded from that file, one rule for
# both): allow.txt first, then the service's last list (applied or failed) in its priority order and the names added later, minus
# exclude.txt; at most 128 (the driver's NVRAM list; its table holds 1024 from 0.1.92).
import importlib.util, os, subprocess, sys
LOG = '/var/log/navi48-apps.log'
NB = '/usr/local/navi48/nb'
APPS = '/usr/local/navi48/apps'
NVRAM = '/usr/sbin/nvram'
def applist(nb=NB):
    spec = importlib.util.spec_from_file_location('n48_applist', nb + '/applist.py')
    m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m)
    return m
def wanted(log=LOG, apps=APPS, nb=NB, reg=None):
    al = applist(nb)
    try:
        if reg is None: reg = al.ioreg()
        if 'Navi48Bringup' not in reg: return '', 0, 0     # the driver cannot be asked now (shutdown, start): never write a guess
    except Exception:
        return '', 0, 0
    with open(log, errors='replace') as f:
        keys, total = al.early_keys(f, al.read_names(apps + '/allow.txt'), al.read_names(apps + '/exclude.txt'), al.driver_early_max(reg))
    return ','.join('%x' % k for k in keys), total, len(keys)
def main():
    text, total, early = wanted(sys.argv[2] if len(sys.argv) > 2 else LOG)
    if len(sys.argv) > 1 and sys.argv[1] == '--print':
        print(text); print('keys %d, %d in the early list' % (total, early), file=sys.stderr); return
    if not text or not os.path.exists(NB + '/always-applist'): return
    try: state = open(NB + '/state').read().strip()
    except OSError: return
    if state != 'verified': return
    p = subprocess.run([NVRAM, 'navi48-applist'], capture_output=True, text=True)
    cur = p.stdout.split('\t', 1)[1].strip() if p.returncode == 0 and '\t' in p.stdout else ''
    if not cur or cur == '0' or cur == text: return          # not armed (the guard decides that), or already current
    if subprocess.run([NVRAM, 'navi48-applist=' + text]).returncode == 0:
        subprocess.run([NVRAM, '-s'], capture_output=True); os.sync()
        print('early application allow-list updated: %d of %d keys' % (early, total), flush=True)
if __name__ == '__main__':
    try: main()
    except Exception as e: print('applist_sync: %r' % (e,), flush=True)
