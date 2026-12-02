#!/usr/local/navi48/python/bin/python3
# roadmap-4k160 895: the keys of the application allow-list that the service applied last (apps2.py --run writes one JSON line per boot
# to /var/log/navi48-apps.log), in the form the driver reads from NVRAM navi48-applist: hexadecimal keys separated by commas.
# The key is Navi48AppKey.h's: 60-bit FNV-1a of the first 16 characters of the process name (0 becomes 1). Prints nothing on any doubt.
#
# apps7 (2 Dec 2026, kernel 0.1.92): the kernel table holds 1024 names, the early list still 128 keys (n48applist::kMaxKeys). Which 128:
#   1. the names of allow.txt first, in the file's order (apps2.py --allow puts a new name first): a name the user added by hand is in
#      the next boot's early list even before the service has applied it once;
#   2. then the service's last list in ITS order (apps2.py logs it by priority: GPU helpers, browsers, video services, RDNA4 apps before
#      the other discovered names), then the names it added later; the names in exclude.txt (apps2.py --deny) are left out.
# The last list is taken from an "allow_list_applied" line and also from an "allow_list_FAILED" one: before, a boot whose list did not
# fit kept the early list of an older boot for good (a tester Mac: 128 alphabetical names every boot, the hand-added ones never in).
# local/applist_sync.py loads this file and uses early_keys() too.
import json, re, subprocess, sys
LOG = '/var/log/navi48-apps.log'
APPS = '/usr/local/navi48/apps'
EARLY_CAP = 128       # n48applist::kMaxKeys: what the driver reads from NVRAM at most (0.0.993 and later; the kernel table is 1024 from 0.1.92)
NAME_RE = re.compile(r'[^\x00-\x1f\x7f/#]{1,64}')   # apps2.py NAME_RE


def key(name):
    h = 0xcbf29ce484222325
    for c in name.encode('utf-8')[:16]:
        h = ((h ^ c) * 0x100000001b3) & 0xffffffffffffffff
    h &= (1 << 60) - 1
    return h or 1


def read_names(path):
    """Names of allow.txt / exclude.txt (apps2.py parse_names); [] when the file is missing or unreadable."""
    try:
        with open(path, errors='replace') as f:
            text = f.read()
    except OSError:
        return []
    out = []
    for line in text.splitlines():
        line = line.strip()
        if line and not line.startswith('#') and NAME_RE.fullmatch(line) and line not in out:
            out.append(line)
    return out


def logged(lines):
    """(names, kernel_max) of the service's last list (applied or failed) plus the names it added later; (None, None) without one."""
    names = None; kmax = None
    for line in lines:
        i = line.find('{')
        if i < 0 or '"status"' not in line:
            continue
        try:
            r = json.loads(line[i:])
        except ValueError:
            continue
        st = r.get('status'); ns = r.get('names')
        if st in ('allow_list_applied', 'allow_list_FAILED') and isinstance(ns, (list, dict)):
            names = list(ns); kmax = r.get('kernel_max')       # a FAILED line's names are a dict in the same (priority) order
        elif st == 'added_later' and names is not None and isinstance(ns, list):
            names += ns
    return names, kmax


def early_keys(lines, allow=(), excluded=(), driver_max=None):
    """The early list's keys, in order: allow.txt, then the service's list minus exclude.txt. Its length: 64 when the service's
    kernel had at least 128 entries (32 before), up to what the driver says it reads ("Navi48,AppListEarlyMax", at most EARLY_CAP).
    Returns (keys, total) where keys is already cut to the limit; ([], 0) when the service has not logged a list yet."""
    names, kmax = logged(lines)
    if names is None:
        return [], 0
    blocked = {key(n) for n in excluded if isinstance(n, str) and n}
    keys = []
    for n in list(allow) + [n for n in names if isinstance(n, str) and n and key(n) not in blocked]:
        if isinstance(n, str) and n:
            k = key(n)
            if k not in keys:
                keys.append(k)
    early = 64 if isinstance(kmax, int) and kmax >= 128 else 32
    if isinstance(driver_max, int) and driver_max > early:
        early = min(driver_max, EARLY_CAP)
    return keys[:early], len(keys)


def driver_early_max(reg):
    """"Navi48,AppListEarlyMax" from `ioreg -r -c Navi48Bringup -d 1` output (0.0.993+), or None."""
    m = re.search(r'"Navi48,AppListEarlyMax" = (\d+)', reg or '')
    return int(m.group(1)) if m else None


def ioreg():
    return subprocess.run(['/usr/sbin/ioreg', '-r', '-c', 'Navi48Bringup', '-d', '1', '-w', '0'], capture_output=True, text=True, timeout=20,
                          env={'PATH': '/usr/bin:/bin:/usr/sbin:/sbin', 'LANG': 'C'}).stdout


def main():
    log = sys.argv[1] if len(sys.argv) > 1 else LOG
    apps = sys.argv[2] if len(sys.argv) > 2 else APPS
    try:
        dmax = driver_early_max(ioreg())
    except Exception:
        dmax = None
    with open(log, errors='replace') as f:
        keys, _ = early_keys(f, read_names(apps + '/allow.txt'), read_names(apps + '/exclude.txt'), dmax)
    if keys:
        print(','.join('%x' % k for k in keys))


if __name__ == '__main__':
    try:
        main()
    except Exception:
        pass
