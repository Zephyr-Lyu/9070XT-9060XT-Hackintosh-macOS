#!/usr/bin/env python3
"""Host tests (apps7, kernel 0.1.92) of the allow-list service's order and of the early NVRAM list built from it.
Run: python3 -I -B services/tests/apps2_test.py   (no root, no driver, touches nothing outside a temporary folder)"""
import importlib.util, json, os, tempfile, unittest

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


class ShippedFiles(unittest.TestCase):
    def test_shipped_allow_list_parses(self):
        with open(os.path.join(SERVICES, 'apps', 'allow.txt')) as f:
            names = apps2.parse_names(f.read())
        self.assertIn('com.apple.WebKit.GPU', names)
        self.assertFalse(any(apps2.non_gpu(n) for n in names))


if __name__ == '__main__':
    unittest.main(verbosity=1)
