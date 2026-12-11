#!/usr/local/navi48/python/bin/python3
"""Navi48 VideoToolbox bridge: publish the AppleGVA properties on Navi48Accelerator once per boot (root LaunchDaemon com.navi48.gva).
Waits for the accelerator (up to 5 minutes), publishes the three base properties (H.264), then the capability properties of the further
codecs the loaded kernel decodes: VP9 (vp9.plist, Bringup 0.0.939 or later; vp9_10.plist = profiles 0 + 2, 0.0.998 or later) and HEVC (hevc.plist = Main, 0.0.941 or later;
hevc10.plist = Main + Main10, 0.0.942 or later). One line per step in /var/log/navi48-gva.log.
Encoder registry keys: only on request, see enc().
Registry properties only."""
import json, os, re, subprocess, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gva
def log(d):
    with open('/var/log/navi48-gva.log', 'a') as f: f.write(time.strftime('%Y-%m-%d %H:%M:%S ') + json.dumps(d) + '\n')
def codec(name, least):
    """Hand NAME.plist (capability properties of one codec) to the kernel when the loaded Bringup decodes that codec."""
    plist, tool = os.path.join(HERE, name + '.plist'), os.path.join(HERE, 'gvacaps')
    if not (os.path.exists(plist) and os.path.exists(tool)): return
    out = subprocess.run(['/usr/sbin/kextstat', '-l', '-b', 'com.navi48.bringup'], capture_output=True, text=True).stdout
    m = re.search(r'com\.navi48\.bringup \((\d+)\.(\d+)\.(\d+)\)', out)
    version = tuple(int(x) for x in m.groups()) if m else (0, 0, 0)
    if version < least:
        log(dict(status=name + '_skipped', kernel='.'.join(map(str, version)))); return
    r = subprocess.run([tool, plist], capture_output=True, text=True)
    log(dict(status=name + ('_published' if r.returncode == 0 else '_failed'), kernel='.'.join(map(str, version)), output=(r.stdout + r.stderr).strip()[:200]))
def kernel():
    out = subprocess.run(['/usr/sbin/kextstat', '-l', '-b', 'com.navi48.bringup'], capture_output=True, text=True).stdout
    m = re.search(r'com\.navi48\.bringup \((\d+)\.(\d+)\.(\d+)\)', out)
    return tuple(int(x) for x in m.groups()) if m else (0, 0, 0)
def vp9():
    # VP9: profile 0 + profile 2 (10-bit, vp9_10.plist) on a kernel that decodes it (0.0.998+), else profile 0 only (vp9.plist, 0.0.939+).
    if kernel() >= (0, 0, 998) and os.path.exists(os.path.join(HERE, 'vp9_10.plist')): codec('vp9_10', (0, 0, 998))
    else: codec('vp9', (0, 0, 939))
    # HEVC: Main + Main10 (hevc10.plist) on a kernel that decodes 10 bit (0.0.942+), else Main only (hevc.plist, 0.0.941+).
    if kernel() >= (0, 0, 942) and os.path.exists(os.path.join(HERE, 'hevc10.plist')): codec('hevc10', (0, 0, 942))
    else: codec('hevc', (0, 0, 941))
ENC_KEYS = ('IOGVAHEVCEncode', 'IOGVAHEVCEncodeCapabilities', 'IOGVAH264EncodeCapabilities')
# Bringup 0.0.957: the service-name keys of Apple's HEVC encoder plug-in. They create / rename a kernel service, so they pass only
# when the switch file was written in THIS boot (a file left over from an earlier boot never re-creates them by itself).
NAME_KEYS = ('Navi48GvaAlias', 'Navi48GvaRename')
# Bringup 0.0.960: the VCN power hint (what the SMU is told while the VCN is powered; the kernel checks the value against its own
# short list). Development only, the same rule as the name keys: a switch file written in THIS boot, and only "0x" + hex words
# with commas between (Bringup 0.0.961: a list of up to four entries; 0.0.960's single 64-bit word is no longer published).
HINT_KEY = 'Navi48VcnPowerHint'
def hint_ok(v): return isinstance(v, str) and re.fullmatch(r'0x[0-9a-fA-F]{1,8}(,0x[0-9a-fA-F]{1,8}){0,3}', v) is not None   # 0.0.961: a list
def boot_time():
    out = subprocess.run(['/usr/sbin/sysctl', '-n', 'kern.boottime'], capture_output=True, text=True).stdout
    m = re.search(r'sec = (\d+)', out)
    return int(m.group(1)) if m else None
ENC_SWITCH = '/private/var/tmp/n48va-enc-keys'
def enc():
    """Encoder development (Bringup 0.0.956 or later): the encoder registry keys are published only on request. The switch file
    (made by root: sudo touch; the daemon also runs when it appears or changes) is either empty = encdev.plist next to this script,
    or itself a small property list; only the three encoder keys pass, rewritten into a root-owned file for the tool."""
    import plistlib, stat
    try: st = os.lstat(ENC_SWITCH)
    except OSError: return
    if not stat.S_ISREG(st.st_mode) or st.st_size > 16384:
        log(dict(status='enc_keys_refused', why='not a small regular file')); return
    # /private/var/tmp is open to every local user, and what this file names is published into the kernel driver's registry by a
    # root tool (encoder capabilities, the accelerator's name, the VCN power hint). Only a file root made counts, the rule the
    # Metal bundle's recording switches follow (n48_rootflag.h): sudo touch / sudo cp.
    if st.st_uid != 0:
        log(dict(status='enc_keys_refused', why='the switch file was not made by root (owner uid %d): use sudo' % st.st_uid)); return
    if kernel() < (0, 0, 956):
        log(dict(status='enc_keys_skipped', kernel='.'.join(map(str, kernel())))); return
    try:
        fd = os.open(ENC_SWITCH if st.st_size else os.path.join(HERE, 'encdev.plist'), os.O_RDONLY | os.O_NOFOLLOW)
        with os.fdopen(fd, 'rb') as f: d = plistlib.load(f)
        boot = boot_time()
        names = kernel() >= (0, 0, 957) and boot is not None and st.st_mtime > boot and st.st_size > 0
        hint = kernel() >= (0, 0, 961) and boot is not None and st.st_mtime > boot and st.st_size > 0
        d = {k: v for k, v in d.items() if k in ENC_KEYS or (names and k in NAME_KEYS and isinstance(v, str)) or (hint and k == HINT_KEY and hint_ok(v))}
        if not d: raise ValueError('no encoder key in the property list')
        out = '/var/run/navi48-enc-keys.plist'
        with open(out, 'wb') as f: plistlib.dump(d, f)
        r = subprocess.run([os.path.join(HERE, 'gvacaps'), out], capture_output=True, text=True)
        log(dict(status='enc_keys_' + ('published' if r.returncode == 0 else 'failed'), keys=sorted(d), output=(r.stdout + r.stderr).strip()[:200]))
    except Exception as e:
        log(dict(status='enc_keys_failed', error=str(e)[:200]))
ENC_FILE = os.path.join(HERE, 'enc.plist')
def enc_boot():
    """Hardware ENCODE (H.264 + HEVC proven on the card 17 Nov, Bringup 0.0.957 or later): the encoder capability keys and the
    accelerator's registry name Apple's HEVC encoder plug-in looks for (Navi48GvaRename), from the root-owned enc.plist, at every
    boot. Off switch a user can create: /private/var/tmp/n48va-enc-off (the same file switches the bridge's encoders off)."""
    if not os.path.exists(ENC_FILE): return
    if os.path.lexists('/private/var/tmp/n48va-enc-off'):
        log(dict(status='enc_off', why='/private/var/tmp/n48va-enc-off')); return
    if kernel() < (0, 0, 957):
        log(dict(status='enc_skipped', kernel='.'.join(map(str, kernel())))); return
    r = subprocess.run([os.path.join(HERE, 'gvacaps'), ENC_FILE], capture_output=True, text=True)
    log(dict(status='enc_' + ('published' if r.returncode == 0 else 'failed'), output=(r.stdout + r.stderr).strip()[:200]))
last = None
for attempt in range(60):
    try:
        d = gva.call(1)
        d['attempt'] = attempt
        if d['code'] == 0 and all(d['present'].values()):
            log(dict(status='published', **d)); vp9(); enc_boot(); enc(); sys.exit(0)
        if d['code'] == 1:      # navi48-gva=1 not latched this boot: nothing to wait for
            log(dict(status='switch_off', **d)); sys.exit(0)
        last = d
    except Exception as e:
        last = dict(error=str(e), attempt=attempt)
    time.sleep(5)
log(dict(status='gave_up', last=last)); sys.exit(1)
