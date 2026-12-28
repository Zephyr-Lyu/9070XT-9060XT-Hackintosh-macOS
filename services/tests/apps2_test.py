#!/usr/bin/env python3
"""Host tests (apps7, kernel 0.1.92) of the allow-list service's order and of the early NVRAM list built from it.
Run: python3 -I -B services/tests/apps2_test.py   (no root, no driver, touches nothing outside a temporary folder)"""
import importlib.util, json, os, plistlib, tempfile, unittest

HERE = os.path.dirname(os.path.abspath(__file__))
SERVICES = os.path.normpath(os.path.join(HERE, '..', 'navi48'))   # kept outside services/navi48 (that tree is what gets installed)


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m)
    return m


apps2 = load('apps2', os.path.join(SERVICES, 'apps', 'apps2.py'))
applist = load('applist', os.path.join(SERVICES, 'nb', 'applist.py'))
applist_sync = load('applist_sync', os.path.join(SERVICES, 'local', 'applist_sync.py'))

TESTER = ['Audio Plugin Uninstaller', 'Antares License Cleaner User', 'Automator Application Stub', 'applet', 'Ableton Live 12 Suite',
          'After Effects', 'Cinema 4D', 'Discord', 'Discord Helper (GPU)', 'Google Chrome', 'Google Chrome Helper (Aperitif GPU)',
          'NewFileMenuLite', 'RDNA4Control', 'RDNA4 Settings', 'Safari', 'Spotify', 'Spotify Helper (GPU)', 'UAD Console', 'ffmpeg',
          'Microsoft AutoUpdate', 'Software Updater', 'iLok License Manager', 'zoom.us']


class FakeHost:
    def __init__(self, manual, found, excluded=(), kmax=1024, full_after=None):
        self.manual, self.found, self.excl, self.kmax = list(manual), list(found), list(excluded), kmax
        self.kernel, self.full_after = [], full_after
        self.paused = 0

    def names(self): return list(self.manual)
    def save_names(self, n): self.manual = list(n)
    def excluded(self): return list(self.excl)
    def save_excluded(self, n): self.excl = list(n)
    def auto(self): return True
    def discover(self): return list(self.found)
    def kernel_max(self): return self.kmax
    def arguments_active(self, plan): return True
    def pause(self, s): self.paused += 1

    def kernel_list(self, op, name):
        if op == 'add':
            if name[:16] in self.kernel: return dict(rc=0, code=4)
            if len(self.kernel) >= (self.full_after if self.full_after is not None else self.kmax): return dict(rc=0, code=3)
            self.kernel.append(name[:16]); return dict(rc=0, code=0)
        if name[:16] in self.kernel: self.kernel.remove(name[:16]); return dict(rc=0, code=0)
        return dict(rc=0, code=5)


class Order(unittest.TestCase):
    def test_priority_tiers(self):
        manual = ['My Own App', 'Chess', 'VTDecoderXPCService']
        out, left = apps2.effective(manual, TESTER, [], 1024)
        self.assertEqual(out[:3], manual)                                    # (a) allow.txt in its own order
        tier_b = ['Discord Helper (GPU)', 'Google Chrome', 'Google Chrome Helper (Aperitif GPU)', 'RDNA4 Settings', 'RDNA4Control', 'Safari',
                  'Spotify Helper (GPU)']
        # "Google Chrome" and "Google Chrome Helper (...)" have different 16-character keys ("Google Chrome He"): both kept
        self.assertEqual(out[3:3 + len(tier_b)], tier_b)                     # (b) alphabetical, case-insensitive
        rest = out[3 + len(tier_b):]
        self.assertEqual(rest, sorted(rest, key=str.casefold))               # (c) alphabetical
        for n in ('UAD Console', 'After Effects', 'Cinema 4D', 'ffmpeg', 'NewFileMenuLite', 'zoom.us'):
            self.assertIn(n, rest)
        self.assertEqual(left, [])

    def test_priority_names(self):
        for n in ('Google Chrome Helper (GPU)', 'Google Chrome Helper (Aperitif GPU)', 'Discord Helper (GPU)', 'com.apple.WebKit.GPU', 'RDNA4Control',
                  'RDNA4 Settings', 'Safari', 'VTEncoderXPCService', 'Microsoft Edge', 'firefox', 'Brave Browser', 'GPU Monitor'):
            self.assertTrue(apps2.priority(n), n)
        for n in ('UAD Console', 'GPUImageThing', 'DebugPU', 'Safari Technology Preview Updater', 'Discord Helper', 'Spotify'):
            self.assertFalse(apps2.priority(n), n)

    def test_cap_1024(self):
        found = ['App %04d' % i for i in range(1500)] + ['Zed Helper (GPU)']
        out, left = apps2.effective(['Hand'], found, [], 1024)
        self.assertEqual(len(out), 1024)
        self.assertEqual(out[:2], ['Hand', 'Zed Helper (GPU)'])              # a GPU helper is never cut, whatever its letter
        self.assertEqual(len(left), 1500 + 2 - 1024)
        self.assertEqual(left[0], 'App 1022')
        # the old 128-entry kernel: the same order, cut at 128
        out128, _ = apps2.effective(['Hand'], found, [], 128)
        self.assertEqual(out128, out[:128])

    def test_non_gpu_patterns(self):
        out, _ = apps2.effective([], TESTER, [], 1024)
        for n in ('Audio Plugin Uninstaller', 'Antares License Cleaner User', 'Automator Application Stub', 'applet', 'Software Updater',
                  'iLok License Manager'):
            self.assertNotIn(n, out)
        self.assertIn('Microsoft AutoUpdate', out)                           # conservative: only the listed words
        self.assertTrue(apps2.non_gpu('XYZ UNINSTALLER') and apps2.non_gpu('Licence Tool') and not apps2.non_gpu('applets'))

    def test_user_allow_beats_pattern_and_exclude(self):
        manual = ['Audio Plugin Uninstaller', 'applet']
        out, _ = apps2.effective(manual, TESTER, ['UAD Console', 'applet'], 1024)
        self.assertEqual(out[:2], manual)                                    # hand-kept: never dropped by a pattern or by exclude.txt
        self.assertNotIn('UAD Console', out)                                 # exclude.txt keeps a discovered name out
        self.assertEqual(out.count('applet'), 1)

    def test_exclude_by_16_char_key(self):
        out, _ = apps2.effective([], ['Google Chrome Helper (GPU)', 'Google Chrome Helper (Renderer)'], ['Google Chrome Helper'], 1024)
        self.assertEqual(out, [])

    def test_allow_puts_name_first(self):
        h = FakeHost(['Chess', 'Maps'], [])
        r = apps2.edit(h, {}, 'UAD Console', True)
        self.assertEqual(h.manual, ['UAD Console', 'Chess', 'Maps'])
        self.assertEqual(r['status'], 'allowed')
        apps2.edit(h, {}, 'Maps', False)
        self.assertEqual((h.manual, h.excl), (['UAD Console', 'Chess'], ['Maps']))


class Run(unittest.TestCase):
    def run_service(self, host):
        host.installed = lambda: True; host.disabled = lambda: False; host.unhealthy_boots = lambda: []
        host.begin = lambda: None; host.wait_health = lambda: 'ok'; host.mark = lambda h: None
        return apps2.run(host, {'boot_args_added': 'navi48-apps=1 navi48-multisession=1'}, None, None)

    def test_tester_mac(self):
        found = ['Filler %03d' % i for i in range(240)] + TESTER
        h = FakeHost(['UAD Console', 'Chess'], found)
        r = self.run_service(h)
        self.assertEqual(r['status'], 'allow_list_applied')
        self.assertEqual(r['kernel_max'], 1024)
        for n in ('UAD Console', 'Safari', 'RDNA4Control', 'Spotify Helper (GPU)', 'After Effects', 'Cinema 4D', 'ffmpeg'):
            self.assertIn(n[:16], h.kernel)
        self.assertEqual(r['left_out'], [])

    def test_failed_line_keeps_order_and_max(self):
        h = FakeHost(['UAD Console'], TESTER, full_after=5)                  # e.g. a table already holding stale keys
        r = self.run_service(h)
        self.assertEqual(r['status'], 'allow_list_FAILED')
        self.assertEqual(list(r['names'])[:2], ['UAD Console', 'Discord Helper (GPU)'])
        self.assertEqual(r['kernel_max'], 1024)
        self.assertEqual(h.paused, 3)

    # apps8: a release never stays switched off; the non-release (per-machine) plan keeps the old net
    def net_host(self, disabled=False, bad=(), health='ok'):
        h = FakeHost(['Chess'], ['Logic Pro'])
        h.state = dict(disabled=disabled, closed=[], recorded=[], enabled=0, marks=[])
        h.installed = lambda: True; h.disabled = lambda: h.state['disabled']
        h.unhealthy_boots = lambda: [b for b in bad if b not in h.state['closed']]
        h.begin = lambda: None; h.wait_health = lambda: health; h.mark = lambda x: h.state['marks'].append(x)
        h.boot = lambda: 'THIS'
        h.close_boots = lambda boots: h.state['closed'].extend(boots)
        h.record = lambda r: h.state['recorded'].append(r)
        def enable(): h.state['disabled'] = False; h.state['enabled'] += 1
        def disable(reason): h.state['disabled'] = True
        h.enable = enable; h.disable = disable
        return h

    REL = {'release': True, 'boot_args_added': ''}

    def test_release_lifts_an_old_switch_off(self):
        h = self.net_host(disabled=True)
        r = apps2.run(h, self.REL, None, None)
        self.assertEqual(r['status'], 'allow_list_applied')
        self.assertIn('Logic Pro', h.kernel)
        self.assertEqual(h.state['enabled'], 1)
        self.assertFalse(h.state['disabled'])
        self.assertTrue(any('re-enabled' in n for n in r['notes']))

    def test_release_failed_boot_is_noted_not_fatal(self):
        h = self.net_host(bad=['OLD1', 'OLD2'])
        r = apps2.run(h, self.REL, None, None)
        self.assertEqual(r['status'], 'allow_list_applied')
        self.assertEqual(h.state['closed'], ['OLD1', 'OLD2'])
        self.assertFalse(h.state['disabled'])
        self.assertIn('OLD1', r['notes'][0])
        r2 = apps2.run(h, self.REL, None, None)                               # the next boot: nothing left to note
        self.assertEqual(r2['status'], 'allow_list_applied')
        self.assertNotIn('notes', r2)

    def test_release_windowserver_change_costs_one_boot(self):
        h = self.net_host(health='bad')
        r = apps2.run(h, self.REL, None, None)
        self.assertEqual(r['status'], 'windowserver_changed')
        self.assertEqual(h.kernel, [])
        self.assertFalse(h.state['disabled'])
        self.assertEqual(h.state['closed'], ['THIS'])

    def test_release_no_desktop_applies_nothing(self):
        h = self.net_host(health='none')
        r = apps2.run(h, self.REL, None, None)
        self.assertEqual(r['status'], 'no_metal_desktop')
        self.assertEqual(h.kernel, [])

    def test_per_machine_plan_keeps_the_old_net(self):
        h = self.net_host(disabled=True)
        self.assertEqual(apps2.run(h, {'boot_args_added': 'x'}, None, None), {'status': 'disabled'})
        self.assertEqual(h.state['enabled'], 0)

    def test_roots_cover_other_disks(self):
        self.assertIn('/Volumes/*/Applications', apps2.DEFAULT_ROOTS)
        with open(os.path.join(SERVICES, 'apps', 'roots.txt')) as f:
            self.assertIn('/Volumes/*/Applications', f.read().split('\n'))

    def test_roots_find_x_plane_in_its_own_folder(self):
        with open(os.path.join(SERVICES, 'apps', 'roots.txt')) as f:
            shipped = [l.strip() for l in f if l.startswith('/')]
        java, apps2.GAME_JAVA = apps2.GAME_JAVA, ()                        # a Minecraft launcher on the Mac that runs this test
        self.addCleanup(setattr, apps2, 'GAME_JAVA', java)
        for place in ('Users/me/X-Plane 12', 'Users/me/Desktop/X-Plane 12', 'Users/me/Downloads/X-Plane 12 Demo', 'Volumes/Games/X-Plane 12'):
            with tempfile.TemporaryDirectory() as d:
                top = os.path.realpath(d)
                for app in (place + '/X-Plane.app', place + '/X-Plane 12 Installer.app', 'Users/me/Desktop/Other/Other.app'):
                    os.makedirs(os.path.join(top, app, 'Contents'))
                    with open(os.path.join(top, app, 'Contents', 'Info.plist'), 'wb') as f:
                        plistlib.dump({'CFBundleExecutable': os.path.basename(app)[:-4]}, f)
                for roots in (shipped, apps2.DEFAULT_ROOTS):
                    h = apps2.Host()
                    h.roots = lambda: [top + r for r in roots]
                    self.assertEqual(sorted(h.discover()), ['X-Plane', 'X-Plane 12 Installer'], place)


class Cached(unittest.TestCase):
    """apps9: the last list goes to the kernel when the service starts, before the desktop is confirmed."""
    REL = {'release': True, 'boot_args_added': ''}

    def host(self, cached, manual=('Chess',), found=('Logic Pro', 'Safari'), health='ok', bad=(), kmax=1024, answers_after=0):
        h = FakeHost(list(manual), list(found), kmax=kmax)
        h.st = dict(hold=False, notes=[], closed=[], order=[], calls=0)
        h.term = False
        h.installed = lambda: True; h.disabled = lambda: False
        h.unhealthy_boots = lambda: [b for b in bad if b not in h.st['closed']]
        h.close_boots = lambda boots: h.st['closed'].extend(boots)
        h.record = lambda r: None; h.boot = lambda: 'THIS'; h.time = lambda: 100.0
        h.begin = lambda: h.st['order'].append(('begin', list(h.kernel)))
        h.wait_health = lambda: health
        h.mark = lambda x: None
        h.cached_names = lambda: list(cached)
        h.early_hold = lambda: h.st['hold']
        h.set_early_hold = lambda on: h.st.__setitem__('hold', on)
        h.note = lambda d: h.st['notes'].append(d)
        plain = h.kernel_list
        def kernel_list(op, name):
            h.st['calls'] += 1
            return dict(rc=1, code=None) if h.st['calls'] <= answers_after else plain(op, name)
        h.kernel_list = kernel_list
        return h

    def test_cached_list_is_on_the_kernel_before_the_desktop_wait(self):
        h = self.host(['Chess', 'Logic Pro', 'Final Cut Pro'])
        r = apps2.run(h, self.REL, None, None)
        self.assertEqual(h.st['order'], [('begin', ['Chess', 'Final Cut Pro', 'Logic Pro'])])      # all three before the wait began
        self.assertEqual(h.st['notes'], [dict(status='cached_list_applied', count=3, seconds=0.0)])
        self.assertEqual(r['status'], 'allow_list_applied')
        self.assertIn('Safari', h.kernel)                                     # the scan still adds what the cache did not have
        self.assertEqual(r['names'], ['Chess', 'Safari', 'Logic Pro'])        # the logged list is the scan's, not the cache's

    def test_excluded_and_hand_added_names(self):
        h = self.host(['Chess', 'Logic Pro', 'Old Game'], manual=('New Tool', 'Chess'))
        h.excl = ['Old Game']
        apps2.early_apply(h)
        self.assertEqual(h.kernel, ['New Tool', 'Chess', 'Logic Pro'])         # allow.txt first, a denied name never

    def test_discovery_off_applies_the_hand_list_only(self):
        h = self.host(['Chess', 'Logic Pro'])
        h.auto = lambda: False
        self.assertEqual(apps2.early_apply(h), ['Chess'])

    def test_driver_not_answering_yet(self):
        h = self.host(['Chess', 'Logic Pro'], answers_after=3)                 # three refusals, then it answers
        self.assertEqual(apps2.early_apply(h), ['Chess', 'Logic Pro'])
        self.assertEqual(h.paused, 3)
        h = self.host(['Chess', 'Logic Pro'], answers_after=10 ** 6)           # never: nothing early, no endless wait
        self.assertEqual(apps2.early_apply(h), [])
        self.assertEqual(h.paused, apps2.EARLY_TRIES)

    def test_size_is_the_drivers(self):
        h = self.host(['App %03d' % i for i in range(300)], manual=(), found=(), kmax=128)
        self.assertEqual(len(apps2.early_apply(h)), 128)

    def test_windowserver_change_removes_the_early_list_and_holds_one_boot(self):
        h = self.host(['Chess', 'Logic Pro'], health='bad')
        r = apps2.run(h, self.REL, None, None)
        self.assertEqual(r['status'], 'windowserver_changed')
        self.assertEqual(r['early_removed'], 2)
        self.assertEqual(h.kernel, [])
        self.assertTrue(h.st['hold'])
        h.wait_health = lambda: 'ok'; h.st['notes'].clear(); h.st['order'].clear()
        r = apps2.run(h, self.REL, None, None)                                 # the next boot waits for the confirmation, as before apps9
        self.assertEqual(h.st['notes'], [])
        self.assertEqual(h.st['order'], [('begin', [])])
        self.assertEqual(r['status'], 'allow_list_applied')
        self.assertFalse(h.st['hold'])                                         # and the boot after that is early again

    def test_not_after_a_boot_that_went_down(self):
        h = self.host(['Chess', 'Logic Pro'], bad=['OLD'])
        r = apps2.run(h, self.REL, None, None)
        self.assertEqual(h.st['notes'], [])
        self.assertEqual(h.st['order'], [('begin', [])])
        self.assertEqual(r['status'], 'allow_list_applied')

    def test_per_machine_plan_is_unchanged(self):
        h = self.host(['Chess', 'Logic Pro'])
        apps2.run(h, {'boot_args_added': 'x'}, None, None)
        self.assertEqual(h.st['notes'], [])
        self.assertEqual(h.st['order'], [('begin', [])])

    def test_last_logged(self):
        lines = ['2026-12-01 10:00:00 {"status": "allow_list_applied", "count": 1, "names": ["Old"]}',
                 '2026-12-09 20:46:54 {"status": "allow_list_applied", "count": 2, "names": ["Chess", "Logic Pro"], "attempts": 1}',
                 '2026-12-09 20:50:00 {"status": "added_later", "names": ["New Game"]}',
                 '2026-12-09 20:51:00 {"status": "scan_failed", "error": "OSError(24, \'Too many open files\')"}',
                 '2026-12-10 08:00:00 {"status": "cached_list_applied", "count": 3, "seconds": 2.1}',
                 'service attempt 1 failed: x', '2026-12-10 08:00:01 {"status": "added_later", "names": ["bad/name", 7]}']
        self.assertEqual(apps2.last_logged(lines), ['Chess', 'Logic Pro', 'New Game'])
        self.assertEqual(apps2.last_logged(lines[:1] + ['2026-12-02 {"status": "allow_list_FAILED", "names": {"A": {"rc": 1}, "B": {"rc": 0}}}']), ['A', 'B'])
        self.assertEqual(apps2.last_logged(['nothing', '{"status": "added_later", "names": ["X"]}', '[1]']), [])
        self.assertEqual(applist.logged(lines)[0][:3], ['Chess', 'Logic Pro', 'New Game'])   # the early NVRAM list reads the same log the same way

    def test_watch_cap_and_descriptor_limit(self):
        with tempfile.TemporaryDirectory() as d:
            root = os.path.realpath(d)
            for i in range(40):
                os.mkdir(os.path.join(root, 'folder %02d' % i))
            h = apps2.Host()
            h.roots = lambda: [root, root + '/*']
            old, java = apps2.WATCH_MAX, apps2.GAME_JAVA
            apps2.GAME_JAVA = ()                                               # a Minecraft launcher on the Mac that runs this test
            self.addCleanup(setattr, apps2, 'GAME_JAVA', java)
            try:
                apps2.WATCH_MAX = 10
                w = h.watch_folders()
            finally:
                apps2.WATCH_MAX = old
            self.assertEqual(len(w), 10)
            self.assertIn(root, w)                                             # the root itself is never the one left out
            self.assertEqual(len(h.watch_folders()), 42)                       # root, its 40 folders, /Volumes
        import resource
        soft, hard = resource.getrlimit(resource.RLIMIT_NOFILE)
        got = apps2.raise_nofile(soft)                                         # asking for what it has changes nothing
        self.assertEqual(resource.getrlimit(resource.RLIMIT_NOFILE), (soft, hard))
        self.assertEqual(got, soft)


class Early(unittest.TestCase):
    def log(self, *results):
        return ['2026-12-02 10:00:00 ' + json.dumps(r) + '\n' for r in results]

    def test_early_list_is_head_of_priority_order(self):
        found = ['App %04d' % i for i in range(400)] + TESTER
        out, _ = apps2.effective(['UAD Console'], found, [], 1024)
        lines = self.log(dict(status='allow_list_applied', names=out, kernel_max=1024))
        keys, total = applist.early_keys(lines, ['UAD Console'], [], 128)
        self.assertEqual(keys, [applist.key(n) for n in out[:128]])
        self.assertEqual(total, len(out))
        self.assertIn(applist.key('Spotify Helper (GPU)'), keys)
        self.assertIn(applist.key('Safari'), keys)
        # a driver that does not say how many it reads: 64 (kernel table >= 128)
        self.assertEqual(len(applist.early_keys(lines, [], [], None)[0]), 64)
        # never more than 128, whatever the driver says
        self.assertEqual(len(applist.early_keys(lines, [], [], 1024)[0]), 128)

    def test_hand_added_name_and_deny_reach_early_list(self):
        old = ['Name %03d' % i for i in range(200)]                           # the old alphabetical list of an earlier boot
        lines = self.log(dict(status='allow_list_applied', names=old, kernel_max=128))
        keys, _ = applist.early_keys(lines, ['UAD Console', 'Chess'], ['Name 000'], 128)
        self.assertEqual(keys[:2], [applist.key('UAD Console'), applist.key('Chess')])
        self.assertNotIn(applist.key('Name 000'), keys)
        self.assertEqual(keys[2], applist.key('Name 001'))
        self.assertEqual(len(keys), 128)

    def test_failed_and_later_lines(self):
        lines = self.log(dict(status='allow_list_applied', names=['Old'], kernel_max=128),
                         dict(status='allow_list_FAILED', names={'A': {'rc': 0, 'code': 0}, 'B': {'rc': 0, 'code': 3}}, kernel_max=1024),
                         dict(status='added_later', names=['C']))
        keys, total = applist.early_keys(lines, [], [], 128)
        self.assertEqual(keys, [applist.key(n) for n in ('A', 'B', 'C')])
        self.assertEqual(applist.early_keys([], ['A'], [], 128), ([], 0))    # no list from the service yet: nothing (as before)

    def test_key_matches_kernel(self):
        # Navi48AppKey.h n48a_comm_key: FNV-1a 64 of the first 16 bytes, 60 bits, 0 -> 1
        self.assertEqual(applist.key(''), 0xcbf29ce484222325 & ((1 << 60) - 1))
        self.assertEqual(applist.key('Google Chrome Helper (GPU)'), applist.key('Google Chrome He'))

    def test_scripts_end_to_end(self):
        with tempfile.TemporaryDirectory() as d:
            apps = os.path.join(d, 'apps'); os.mkdir(apps)
            for fn, text in (('allow.txt', '# comment\nUAD Console\n'), ('exclude.txt', '# comment\nApp 0001\n')):
                with open(os.path.join(apps, fn), 'w') as f:
                    f.write(text)
            log = os.path.join(d, 'navi48-apps.log')
            with open(log, 'w') as f:
                f.writelines(self.log(dict(status='allow_list_applied', names=['App %04d' % i for i in range(300)], kernel_max=1024)))
            reg = '+-o Navi48Bringup  <class Navi48Bringup>\n    "Navi48,AppListEarlyMax" = 128\n'
            text, total, n = applist_sync.wanted(log, apps, os.path.join(SERVICES, 'nb'), reg)
            ks = text.split(',')
            self.assertEqual((n, total, len(ks)), (128, 300, 128))           # 1 hand-added + 300 - 1 excluded
            self.assertEqual(ks[0], '%x' % applist.key('UAD Console'))
            self.assertNotIn('%x' % applist.key('App 0001'), ks)
            self.assertEqual(applist_sync.wanted(log, apps, os.path.join(SERVICES, 'nb'), 'no driver')[0], '')


# ---- apps10 (kernel 0.1.165): the identity pins -----------------------------------------------------------------------------
def macho(team=None, ident=b'com.example.app', fat=False, version=0x20400, sig=True):
    """A minimal 64-bit Mach-O executable with (or without) an embedded code signature whose CodeDirectory names `team`."""
    import struct
    cd_head = 88
    strings = ident + b'\0' + ((team.encode() + b'\0') if team else b'')
    cd = bytearray(struct.pack('>IIIIIIIIIBBBBI', 0xfade0c02, cd_head + len(strings), version, 0 if team else 2, cd_head + len(strings), cd_head, 0, 0, 0, 32, 2, 0, 12, 0))
    cd += struct.pack('>I', 0)                                                          # scatterOffset (44)
    cd += struct.pack('>I', cd_head + len(ident) + 1 if team else 0)                    # teamOffset (48)
    cd += bytes(cd_head - len(cd)) + strings
    blob = struct.pack('>III', 0xfade0cc0, 12 + 16 + len(cd) + 8, 2) + struct.pack('>II', 2, 28 + len(cd)) + struct.pack('>II', 0, 28) + bytes(cd) + struct.pack('>II', 0xfade0c01, 8)
    lcs = struct.pack('<II', 0x19, 72) + bytes(64)                                      # one segment command
    if sig:
        lcs += struct.pack('<IIII', 0x1d, 16, 32 + len(lcs) + 16, len(blob))
    thin = struct.pack('<IiiIIIII', 0xfeedfacf, 0x01000007, 3, 2, 2 if sig else 1, len(lcs), 0, 0) + lcs + (blob if sig else b'')
    if not fat:
        return thin
    arm = struct.pack('<IiiIIIII', 0xfeedfacf, 0x0100000c, 0, 2, 0, 0, 0, 0)
    return struct.pack('>IIiiIIIiiIII', 0xcafebabe, 2, 0x0100000c, 0, 4096, len(arm), 12, 0x01000007, 3, 8192, len(thin), 12) + bytes(4096 - 48) + arm + bytes(4096 - len(arm)) + thin


def reader(raw):
    return lambda off, n: raw[off:off + n]


class KernelModel:
    """The kernel's verb (native_appident_pure.h verb), re-told in Python: what ident_push's calls do to the two tables."""
    def __init__(self, switch=True, can_path=True, can_team=True, size=4096, old=False, fail_at=None):
        self.switch, self.can_path, self.can_team, self.size, self.old, self.fail_at = switch, can_path, can_team, size, old, fail_at
        self.tab, self.live, self.armed, self.filling, self.lo, self.commits, self.calls, self.opens, self.closes = [[], []], 0, False, False, None, 0, [], 0, 0

    def call(self, arg):
        self.calls.append(arg)
        if self.old:
            return 0xe00002c2, [0] * 13                                               # 0.1.164 and older: BadArgument
        if self.fail_at is not None and len(self.calls) > self.fail_at:
            return 0xe00002bc, [0] * 13
        op, pay = arg >> 60, arg & apps2.IDENT_MASK; sub, val = pay & 0xff, pay >> 8
        fill = self.tab[self.live ^ 1]; code = 0
        if op == 7 and sub == 4: pass
        elif not self.switch: code = 1
        elif op == 5:
            if not self.filling: code = 6
            else: self.lo = pay
        elif op == 6:
            if not self.filling or self.lo is None: code = 6
            else:
                k = (self.lo, pay); self.lo = None
                if k in fill: code = 4
                elif len(fill) >= self.size: code = 3
                else: fill.append(k)
        elif sub == 1: fill.clear(); self.filling = True; self.lo = None
        elif sub == 2:
            if not self.can_path: code = 7
            elif not self.filling or self.lo is not None or len(fill) != val: code = 6
            else: self.live ^= 1; self.armed = True; self.filling = False; self.commits += 1
        else: self.armed = False; self.filling = False; self.lo = None
        o = [0] * 13
        o[0], o[1], o[2], o[3] = code, len(self.tab[self.live]), op, self.size
        o[4] = (1 if self.armed else 0) | (2 if self.filling else 0) | (0x100 if self.switch else 0) | (0x200 if self.can_path else 0) | (0x400 if self.can_team else 0)
        o[5], o[6] = len(self.tab[self.live ^ 1]), self.commits
        kr = {0: 0, 4: 0, 3: 0xe00002db, 1: 0xe00002e2, 6: 0xe00002d8, 7: 0xe00002c7}.get(code, 0xe00002c2)
        return kr, o

    def live_pins(self):
        return set(self.tab[self.live]) if self.armed else None


class IdentHost:
    """What ident_sync needs of a host, with the kernel modelled."""
    def __init__(self, apps, manual=(), paths=(), mode='on', kernel=None, cached=(), system=()):
        self.apps, self.manual, self.paths, self.mode, self.k, self.cached, self.system = list(apps), list(manual), list(paths), mode, kernel or KernelModel(), list(cached), set(system)
        self.saved = None
    def ident_mode(self): return self.mode
    def ident_catalog(self): return list(self.apps)
    def names(self): return list(self.manual)
    def ident_paths(self): return list(self.paths)
    def system_has(self, n): return n in self.system
    def ident_cached(self): return list(self.cached)
    def ident_save(self, keys): self.saved = list(keys)
    def ident_open(self): self.k.opens += 1; return self.k.call
    def ident_close(self): self.k.closes += 1


CHROME = ('/Applications/Google Chrome.app', ['Google Chrome', 'Google Chrome Helper (GPU)'], 'EQHXZ8M8AV',
          [('/Applications/Google Chrome.app/Contents/Frameworks/X.framework/Helpers/Google Chrome Helper (GPU).app', 'EQHXZ8M8AV')])
RYZEN = ('/Applications/RyzenStatus.app', ['RyzenStatus'], None, [])
SAFARI = ('/System/Volumes/Preboot/Cryptexes/App/System/Applications/Safari.app', ['Safari'], None, [])


class Identity(unittest.TestCase):
    def test_key_is_the_kernels(self):
        # the same numbers kernel/navi48-bringup/tests/appident_test.cpp pins for native_appident_pure.h key_of
        self.assertEqual(apps2.ident_key('T', 'EQHXZ8M8AV'), (0xd2b3797cbd225ca, 0x2ac411c599f0222))
        self.assertEqual(apps2.ident_key('P', '/Applications/RyzenStatus.app'), (0x812affe5cfd4cda, 0x503b2cb875c5910))
        self.assertEqual(apps2.ident_key('N', 'heaven_x64.macos'), (0xca464c4ae169b88, 0x1ea81d45bd59fca))
        self.assertEqual(apps2.ident_key('P', '/a'), (0x6567fac2bd0e91a, 0xf85a15d8c31a74f))
        self.assertNotEqual(apps2.ident_key('T', 'X'), apps2.ident_key('P', 'X'))
        self.assertEqual(apps2.ident_key('N', b'heaven_x64.macos'), apps2.ident_key('N', 'heaven_x64.macos'))
        self.assertEqual(apps2.ident_arg(apps2.IDENT_OP_LO, 5) >> 60, 5)
        self.assertEqual(apps2.ident_ctl(apps2.IDENT_COMMIT, 3), (7 << 60) | (3 << 8) | 2)

    def test_paths_as_the_kernel_sees_them(self):
        for p in ('/System/Applications/Chess.app', '/usr/sbin/system_profiler', '/bin/sleep', '/sbin/ping',
                  '/System/Volumes/Preboot/Cryptexes/OS/System/Library/Frameworks/WebKit.framework/x'):
            self.assertTrue(apps2.system_path(p), p)
        for p in ('/System/Volumes/Data/Applications/Chess.app', '/System/Volumes/Data/System/Applications/Chess.app', '/System/Volumes/Preboot/x',
                  '/usr/local/bin/Chess', '/Applications/Chess.app', '/Users/x/System/Chess', '/Systemx/Chess', '/usr', '',
                  '/System/Library/Caches/Chess', '/System/Library/AssetsV2/x/Chess', '/usr/libexec/cups/backend/Chess', '/System/Library/Speech/Chess'):
            self.assertFalse(apps2.system_path(p), p)
        with open(os.path.join(SERVICES, '..', '..', 'kernel', 'navi48-bringup', 'src', 'amd', 'native_appident_pure.h')) as f:
            pure = f.read()
        for d in apps2.DATA_UNDER_SYSTEM:                                                             # the kernel's list, name for name
            self.assertIn('"%s"' % d, pure)
        self.assertEqual(pure.count('"/', pure.index('static const char *const data[]'), pure.index('for (const char *d : data)')), len(apps2.DATA_UNDER_SYSTEM))
        if os.path.exists('/usr/share/firmlinks'):                                                    # and this Mac's firmlinks below /System and /usr
            with open('/usr/share/firmlinks') as f:
                for line in f:
                    link = line.split('\t')[0].strip()
                    if link.startswith(('/System/', '/usr/')):
                        self.assertIn(link + '/', apps2.DATA_UNDER_SYSTEM)
        self.assertEqual(apps2.pin_path('/System/Volumes/Data/Users/x/'), '/Users/x')
        self.assertEqual(apps2.pin_path('/System/Volumes/Database/x'), '/System/Volumes/Database/x')
        self.assertEqual(apps2.pin_path('/Applications/A.app'), '/Applications/A.app')

    def test_team_read_from_the_signature(self):
        self.assertEqual(apps2.macho_team(reader(macho('EQHXZ8M8AV'))), 'EQHXZ8M8AV')
        self.assertEqual(apps2.macho_team(reader(macho('EQHXZ8M8AV', fat=True))), 'EQHXZ8M8AV')       # the x86_64 slice of a fat file
        self.assertIsNone(apps2.macho_team(reader(macho(None))))                                      # ad-hoc: no team
        self.assertIsNone(apps2.macho_team(reader(macho('EQHXZ8M8AV', sig=False))))                   # unsigned
        self.assertIsNone(apps2.macho_team(reader(macho('EQHXZ8M8AV', version=0x20100))))             # a CodeDirectory too old to carry one
        self.assertIsNone(apps2.macho_team(reader(macho('../../etc'))))                               # not a team identifier
        self.assertIsNone(apps2.macho_team(reader(b'#!/bin/sh\necho hello\n' + bytes(64))))
        self.assertIsNone(apps2.macho_team(reader(b'')))
        raw = macho('EQHXZ8M8AV')
        for cut in range(0, len(raw), 7):                                                             # a file that ends anywhere: None or the team, never an exception
            try:
                self.assertIn(apps2.macho_team(reader(raw[:cut])), (None, 'EQHXZ8M8AV'))
            except (__import__('struct').error, ValueError):
                pass                                                                                  # the host's reader treats these as "not Mach-O" (team_of)

    def test_pins(self):
        none = lambda n: False
        pins, rep = apps2.pins_for([CHROME, RYZEN, SAFARI], ['Chess', 'UAD Console', 'RyzenStatus'], [], none)
        self.assertEqual(pins, [('T', 'EQHXZ8M8AV'), ('P', '/Applications/RyzenStatus.app'), ('N', b'UAD Console')])
        self.assertEqual((rep['team'], rep['path'], rep['name_only'], rep['left_out']), (['Google Chrome'], ['RyzenStatus'], ['UAD Console'], []))
        # the reported case: "Chess" (a seed name, macOS's own) is NEVER pinned by name - only the system volume's Chess is admitted
        self.assertNotIn(('N', b'Chess'), pins)
        for seed in apps2.SEED_NAMES:
            self.assertEqual(apps2.pins_for([], [seed], [], none)[0], [], seed)
        # a signed bundle's place is not pinned (changed code in it has no valid signature and no other way in)
        self.assertNotIn(('P', '/Applications/Google Chrome.app'), pins)
        # a name the user added: by name only while it is found nowhere; not once a bundle has it or the system volume has it
        self.assertEqual(apps2.pins_for([], ['UAD Console'], [], none)[0], [('N', b'UAD Console')])
        self.assertEqual(apps2.pins_for([('/Applications/UAD Console.app', ['UAD Console'], None, [])], ['UAD Console'], [], none)[0], [('P', '/Applications/UAD Console.app')])
        self.assertEqual(apps2.pins_for([], ['Font Book'], [], lambda n: n == 'Font Book')[0], [])
        self.assertEqual(apps2.pins_for([], ['A name longer than sixteen'], [], none)[0], [('N', b'A name longer th')])   # the kernel sees 16 bytes of a name
        # ... nor once a path line holds it: then it is admitted from that place
        self.assertEqual(apps2.pins_for([], ['UAD Console'], ['/opt/uad'], none, covered={'UAD Console'})[0], [('P', '/opt/uad')])
        # strict: signed applications, system programs and path lines only
        pins, rep = apps2.pins_for([CHROME, RYZEN, SAFARI], ['UAD Console'], ['/Applications/RyzenStatus.app'], none, 'strict')
        self.assertEqual(pins, [('T', 'EQHXZ8M8AV'), ('P', '/Applications/RyzenStatus.app')])          # RyzenStatus only through its path line
        self.assertEqual(rep['left_out'], ['RyzenStatus', 'UAD Console'])
        self.assertEqual(apps2.pins_for([RYZEN], [], [], none, 'strict')[0], [])
        # a path line is pinned in every mode, in the data volume's short form
        self.assertEqual(apps2.pins_for([], [], ['/System/Volumes/Data/Users/x/Games/Heaven/'], none)[0], [('P', '/Users/x/Games/Heaven')])
        # helpers and tools inside a signed bundle: another team is pinned too, an unsigned one by its own place (not in strict)
        mixed = ('/Applications/Mixed.app', ['Mixed', 'ffmpeg', 'Other Helper (GPU)'], 'AAAAAAAAAA',
                 [('/Applications/Mixed.app/Contents/Frameworks/ffmpeg', None), ('/Applications/Mixed.app/Contents/Frameworks/Other Helper (GPU).app', 'BBBBBBBBBB')])
        self.assertEqual(apps2.pins_for([mixed], [], [], none)[0], [('T', 'AAAAAAAAAA'), ('T', 'BBBBBBBBBB'), ('P', '/Applications/Mixed.app/Contents/Frameworks/ffmpeg')])
        self.assertEqual(apps2.pins_for([mixed], [], [], none, 'strict')[0], [('T', 'AAAAAAAAAA'), ('T', 'BBBBBBBBBB')])
        # a kernel that cannot tell teams: every bundle by its folder
        self.assertEqual(apps2.pins_for([CHROME, RYZEN], [], [], none, 'on', False)[0], [('P', '/Applications/Google Chrome.app'), ('P', '/Applications/RyzenStatus.app')])
        # the system volume needs no pin; a bundle without a readable executable name contributes nothing
        self.assertEqual(apps2.pins_for([SAFARI, ('/Applications/Broken.app', [], None, [])], [], [], none)[0], [])
        # two bundles of one team: one pin
        self.assertEqual(apps2.pins_for([CHROME, ('/Applications/Google Drive.app', ['Google Drive'], 'EQHXZ8M8AV', [])], [], [], none)[0], [('T', 'EQHXZ8M8AV')])

    def test_seed_is_the_shipped_list(self):
        with open(os.path.join(SERVICES, 'apps', 'allow.txt')) as f:
            self.assertEqual(set(apps2.parse_names(f.read())), set(apps2.SEED_NAMES))

    def test_simulator_helpers_have_exact_paths_without_name_only_admission(self):
        with open(os.path.join(SERVICES, 'apps', 'allow.txt')) as f:
            text = f.read()
        paths = apps2.parse_paths(text)
        names = ['Simulator', 'com.apple.CoreSimulator.CoreSimulatorService',
                 'SimMetalHost', 'SimRenderServer', 'SimStreamProcessorService']
        self.assertEqual(len(paths), len(names))
        for name in names:
            self.assertEqual(len([p for p in paths if p.endswith('/Contents/MacOS/' + name)]), 1, name)
        # A machine with no Xcode must not admit a same-named program by name alone.
        self.assertEqual(apps2.pins_for([], names, [], lambda n: False)[0], [])
        for mode in ('on', 'strict'):
            pins, report = apps2.pins_for([], names, paths, lambda n: False, mode=mode)
            self.assertEqual(pins, [('P', p) for p in paths])
            self.assertEqual(report['name_only'], [])

    def test_push_fills_then_commits(self):
        k = KernelModel()
        keys = apps2.ident_keys([('T', 'EQHXZ8M8AV'), ('P', '/Applications/RyzenStatus.app'), ('T', 'EQHXZ8M8AV')])
        self.assertEqual(len(keys), 2)
        self.assertEqual(apps2.ident_push(k.call, keys), dict(state='armed', pins=2))
        self.assertEqual(k.live_pins(), set(keys))
        self.assertEqual([a >> 60 for a in k.calls], [7, 7, 5, 6, 5, 6, 7])                           # STAT, BEGIN, (LO, ADD) x 2, COMMIT
        self.assertEqual(k.calls[-1], apps2.ident_ctl(apps2.IDENT_COMMIT, 2))
        # a second table replaces the first in one step; while it is being filled the first one stays live
        seen = []
        orig = k.call
        def spy(arg):
            seen.append(set(k.tab[k.live])); return orig(arg)
        self.assertEqual(apps2.ident_push(spy, apps2.ident_keys([('P', '/x')]))['state'], 'armed')
        self.assertTrue(all(s == set(keys) for s in seen))
        self.assertEqual(k.live_pins(), {apps2.ident_key('P', '/x')})
        # an empty table is a table (nothing but the system volume is admitted)
        self.assertEqual(apps2.ident_push(k.call, []), dict(state='armed', pins=0)); self.assertEqual(k.live_pins(), set())

    def test_push_leaves_other_kernels_alone(self):
        keys = apps2.ident_keys([('P', '/x')])
        k = KernelModel(old=True)                                                                     # 0.1.164: BadArgument to the first question, nothing else is sent
        self.assertEqual(apps2.ident_push(k.call, keys)['state'], 'no_identity_check_in_this_driver'); self.assertEqual(len(k.calls), 1)
        k = KernelModel(switch=False)                                                                 # boot-arg navi48-appident=0
        self.assertEqual(apps2.ident_push(k.call, keys)['state'], 'switched_off_by_boot_argument'); self.assertEqual(len(k.calls), 1); self.assertIsNone(k.live_pins())
        k = KernelModel(can_path=False)
        self.assertEqual(apps2.ident_push(k.call, keys)['state'], 'kernel_cannot_tell_paths'); self.assertIsNone(k.live_pins())
        k = KernelModel(size=2)                                                                       # more pins than the table: the head (teams, hand-kept paths) goes in
        many = apps2.ident_keys([('T', 'A'), ('P', '/hand'), ('P', '/b'), ('N', b'c')])
        self.assertEqual(apps2.ident_push(k.call, many), dict(state='armed', pins=2, did_not_fit=2)); self.assertEqual(k.live_pins(), set(many[:2]))

    def test_push_that_breaks_off_changes_nothing(self):
        k = KernelModel(); first = apps2.ident_keys([('P', '/first')])
        apps2.ident_push(k.call, first)
        k.fail_at = len(k.calls) + 4                                                                  # the driver stops answering in the middle of the next fill
        r = apps2.ident_push(k.call, apps2.ident_keys([('P', '/a'), ('P', '/b'), ('P', '/c')]))
        self.assertEqual((r['state'], r['step']), ('failed', 'add'))
        self.assertEqual(k.live_pins(), set(first))                                                   # the live table is the first one, whole

    def test_sync(self):
        h = IdentHost([CHROME, RYZEN], ['UAD Console'])
        r = apps2.ident_sync(h)
        self.assertEqual((r['state'], r['pins'], r['by_team'], r['by_folder'], r['name_only']), ('armed', 3, 1, 1, ['UAD Console']))
        self.assertEqual(h.k.live_pins(), {apps2.ident_key('T', 'EQHXZ8M8AV'), apps2.ident_key('P', '/Applications/RyzenStatus.app'), apps2.ident_key('N', b'UAD Console')})
        self.assertEqual(set(h.saved), h.k.live_pins()); self.assertEqual(h.k.opens, h.k.closes)
        n = len(h.k.calls)
        self.assertIsNone(apps2.ident_sync(h)); self.assertEqual(len(h.k.calls), n)                    # nothing changed: the kernel is not even asked
        h.apps.append(('/Applications/New.app', ['New'], None, []))                                  # an application is installed
        self.assertEqual(apps2.ident_sync(h)['pins'], 4); self.assertIn(apps2.ident_key('P', '/Applications/New.app'), h.k.live_pins())
        h.apps.remove(RYZEN)                                                                          # one is removed: its pin goes with the next table
        apps2.ident_sync(h); self.assertNotIn(apps2.ident_key('P', '/Applications/RyzenStatus.app'), h.k.live_pins())
        h.mode = 'strict'; r = apps2.ident_sync(h)
        self.assertEqual(h.k.live_pins(), {apps2.ident_key('T', 'EQHXZ8M8AV')}); self.assertEqual(r['left_out'], ['New', 'UAD Console'])
        h.mode = 'off'; r = apps2.ident_sync(h)                                                       # --ident off: disarmed, then left alone
        self.assertEqual(r['state'], 'off'); self.assertIsNone(h.k.live_pins()); self.assertIsNone(apps2.ident_sync(h))
        h.mode = 'on'; self.assertEqual(apps2.ident_sync(h)['state'], 'armed'); self.assertIsNotNone(h.k.live_pins())
        self.assertEqual(h.k.opens, h.k.closes)

    def test_sync_early_keeps_the_last_boots_pins(self):
        old = apps2.ident_key('P', '/Volumes/Games/Late.app')                                         # a volume that is not mounted yet at the start of the boot
        h = IdentHost([CHROME], cached=[old])
        r = apps2.ident_sync(h, early=True)
        self.assertEqual((r['state'], r['early']), ('armed', True)); self.assertEqual(h.k.live_pins(), {apps2.ident_key('T', 'EQHXZ8M8AV'), old})
        self.assertIsNone(h.saved)                                                                    # an early table is never what the next boot starts from
        r = apps2.ident_sync(h)                                                                       # the regular pass: exactly what is installed
        self.assertEqual(h.k.live_pins(), {apps2.ident_key('T', 'EQHXZ8M8AV')}); self.assertEqual(h.saved, [apps2.ident_key('T', 'EQHXZ8M8AV')])

    def test_sync_never_raises_and_says_a_failure_once(self):
        h = IdentHost([CHROME], kernel=KernelModel(old=True))
        self.assertEqual(apps2.ident_sync(h)['state'], 'no_identity_check_in_this_driver')
        self.assertIsNone(apps2.ident_sync(h))                                                        # an older driver is asked once, not at every pass
        h = IdentHost([CHROME], kernel=KernelModel(fail_at=2))
        self.assertEqual(apps2.ident_sync(h)['step'], 'begin'); self.assertEqual(apps2.ident_sync(h)['step'], 'stat')   # two different failures: each said once
        self.assertIsNone(apps2.ident_sync(h)); self.assertIsNone(apps2.ident_sync(h)); self.assertIsNone(h.k.live_pins())
        h.k.fail_at = None
        self.assertEqual(apps2.ident_sync(h)['state'], 'armed')                                       # and tried again until it works
        class Broken(IdentHost):
            def ident_open(self): raise OSError('no driver')
        h = Broken([CHROME])
        self.assertEqual(apps2.ident_sync(h)['state'], 'error'); self.assertIsNone(apps2.ident_sync(h))
        h = IdentHost([CHROME], kernel=KernelModel(can_team=False))                                   # a kernel without the team function gets folders
        self.assertEqual(apps2.ident_sync(h)['state'], 'armed'); self.assertEqual(h.k.live_pins(), {apps2.ident_key('P', '/Applications/Google Chrome.app')})

    def test_run_and_watch_work_without_identity(self):
        # a host that knows nothing of identity (an older test double, a partial install): the name list is applied exactly as before
        h = FakeHost(['Chess'], ['Discord'])
        self.assertEqual(apps2.watch_once(h, set()), ['Chess', 'Discord'])
        self.assertFalse(hasattr(h, 'ident_open'))

    def test_path_lines(self):
        text = '# c\nChess\n/Applications/My Game.app\n  /Users/x/Games/Heaven  \n/\nUAD Console\n/Applications/My Game.app\n'
        self.assertEqual(apps2.parse_paths(text), ['/Applications/My Game.app', '/Users/x/Games/Heaven'])
        self.assertEqual(apps2.parse_names(text), ['Chess', 'UAD Console'])                          # a path is never a name (and the installer's merge keeps both kinds of line)
        with tempfile.TemporaryDirectory() as d:
            class H(apps2.Host):
                allow_file = apps2.Path(d) / 'allow.txt'
                def _put(self, raw, dst, mode):
                    with open(dst, 'wb') as f: f.write(raw)
                def canon(self, p): return p
            h = H()
            with open(h.allow_file, 'w') as f: f.write(text)
            h.save_names(['New Name'] + h.names())                                                   # what --allow NAME does: the path lines stay
            self.assertEqual(h.names(), ['New Name', 'Chess', 'UAD Console'])
            self.assertEqual(h.ident_paths(), ['/Applications/My Game.app', '/Users/x/Games/Heaven'])
            os.mkdir(os.path.join(d, 'bin')); open(os.path.join(d, 'bin', 'UAD Console'), 'w').close(); open(os.path.join(d, 'tool'), 'w').close()
            self.assertEqual(h.ident_path_names([d, os.path.join(d, 'tool'), os.path.join(d, 'gone')], ['UAD Console', 'Chess']), {'UAD Console', 'tool'})
            r = apps2.edit(h, {}, d, True)                                                           # --allow /absolute/path
            self.assertEqual(r['paths'][0], d); self.assertEqual(h.names(), ['New Name', 'Chess', 'UAD Console'])
            r = apps2.edit(h, {}, d, False)
            self.assertNotIn(d, h.ident_paths())
            with self.assertRaises(Exception):
                apps2.edit(h, {}, os.path.join(d, 'not-there'), True)                                # nothing is there: not pinned

    def test_game_java(self):
        # apps11: a Minecraft launcher's Java is found, pinned by its exact place, and nothing else named java is
        with tempfile.TemporaryDirectory() as d:
            d = os.path.realpath(d)
            tail = 'jre.bundle/Contents/Home/bin'
            pattern = d + '/Users/*/Library/Application Support/minecraft/runtime/*/*/*/' + tail + '/java'
            base = d + '/Users/x/Library/Application Support/minecraft/runtime/'
            def put(folder, name='java', mode=0o755, size=8192):
                os.makedirs(folder, exist_ok=True)
                with open(folder + '/' + name, 'wb') as f: f.write(b'\0' * size)
                os.chmod(folder + '/' + name, mode)
                return folder + '/' + name
            good = put(base + 'java-runtime-delta/mac-os/java-runtime-delta/' + tail)
            good2 = put(base + 'java-runtime-epsilon/mac-os/java-runtime-epsilon/' + tail)
            put(base + 'plain/mac-os/plain/' + tail, mode=0o644)                                     # not a program
            other = put(d + '/elsewhere/' + tail)
            os.makedirs(base + 'link/mac-os/link/' + tail); os.symlink(other, base + 'link/mac-os/link/' + tail + '/java')   # a link to a Java elsewhere
            os.makedirs(base + 'dirlink/mac-os'); os.symlink(d + '/elsewhere', base + 'dirlink/mac-os/dirlink')              # its folder is a link
            class H(apps2.Host):
                def roots(self): return []
                def canon(self, p): return os.path.realpath(p)
            old = apps2.GAME_JAVA; apps2.GAME_JAVA = (pattern,)
            try:
                h = H()
                self.assertEqual(h.discover(), ['java'])
                self.assertEqual([e[0] for e in h._catalog], [good, good2])
                pins, rep = apps2.pins_for(h._catalog, [], [], lambda n: False)
                self.assertEqual(pins, [('P', good), ('P', good2)])                                  # the exact files: no team, no name
                self.assertEqual(apps2.pins_for(h._catalog, [], [], lambda n: False, 'strict')[0], [])
                self.assertIn(base.rstrip('/'), h.watch_folders())
                apps2.GAME_JAVA = (d + '/none/*/*/*/' + tail + '/java',)
                self.assertEqual(H().discover(), [])
            finally:
                apps2.GAME_JAVA = old
        for p in apps2.GAME_JAVA:
            self.assertTrue(p.startswith('/Users/*/Library/Application Support/') and p.endswith('/java') and '/*/*/*/jre.bundle' in p)

    def test_kernel_model_matches_the_words(self):
        # the argument words ident_push sends are the kernel's (native_appident_pure.h: operation in bits 60..63, control = sub | value << 8)
        self.assertEqual((apps2.IDENT_OP_LO, apps2.IDENT_OP_ADD, apps2.IDENT_OP_CTL), (5, 6, 7))
        self.assertEqual((apps2.IDENT_BEGIN, apps2.IDENT_COMMIT, apps2.IDENT_DISARM, apps2.IDENT_STAT), (1, 2, 3, 4))
        self.assertEqual((apps2.IDENT_ARMED, apps2.IDENT_SWITCH_ON, apps2.IDENT_CAN_PATH, apps2.IDENT_CAN_TEAM), (1, 0x100, 0x200, 0x400))
        with open(os.path.join(SERVICES, '..', '..', 'kernel', 'navi48-bringup', 'src', 'amd', 'native_appident_pure.h')) as f:
            pure = f.read()
        for text in ('constexpr uint64_t kOpLo = 5ull;', 'constexpr uint64_t kOpAdd = 6ull;', 'constexpr uint64_t kOpCtl = 7ull;',
                     'enum Ctl : uint64_t { kCtlBegin = 1ull, kCtlCommit = 2ull, kCtlDisarm = 3ull, kCtlStat = 4ull };',
                     'enum Flag : uint64_t { kFlagArmed = 1ull, kFlagFilling = 2ull, kFlagSwitchOn = 0x100ull, kFlagCanPath = 0x200ull, kFlagCanTeam = 0x400ull };',
                     'static const char dom[] = "navi48" "-appident-1";', "enum Kind : uint8_t { kKindTeam = 'T', kKindPath = 'P', kKindName = 'N' };"):
            self.assertIn(text, pure)


class ShippedFiles(unittest.TestCase):
    def test_shipped_allow_list_parses(self):
        with open(os.path.join(SERVICES, 'apps', 'allow.txt')) as f:
            names = apps2.parse_names(f.read())
        self.assertIn('com.apple.WebKit.GPU', names)
        self.assertFalse(any(apps2.non_gpu(n) for n in names))


if __name__ == '__main__':
    unittest.main(verbosity=1)
