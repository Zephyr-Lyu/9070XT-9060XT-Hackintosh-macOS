#!/usr/local/navi48/python/bin/python3
"""Contain a later WindowServer PID change; never call a GPU helper or signal it."""
import hashlib
import json
import os
from pathlib import Path
import re
import stat
import subprocess
import sys
import time

BASE = Path('/usr/local/navi48/desktop')
STATE = Path('/Library/Application Support/Navi48/desktop-startup-state')
OFF = Path('/private/tmp/n48m-off')
HEADLESS = Path('/private/tmp/n48m-headless-no')
PACKAGE = ('startup.py', 'watcher.py', 'hdmi_stage.py', 'native_health.py', 'com.navi48.desktop-startup.plist',
           'com.navi48.desktop-watch.plist')
KEYS = {'boot_id', 'ws_pid', 'headless_dev', 'headless_ino', 'helper_manifest_sha256'}


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def protected(path, directory=False, private=False):
    s = path.lstat()  # A symlink never passes the file/directory type check.
    require((stat.S_ISDIR(s.st_mode) if directory else stat.S_ISREG(s.st_mode)) and
            s.st_uid == 0 and not s.st_mode & 0o022 and
            (not private or stat.S_IMODE(s.st_mode) == 0o600), 'unsafe path: ' + str(path))
    return s


def ancestry(path):
    for p in reversed((path, *path.parents)):
        protected(p, directory=True)


def receipt_valid(r, manifest_sha):
    return (isinstance(r, dict) and set(r) == KEYS and
            isinstance(r['boot_id'], str) and
            re.fullmatch(r'[0-9A-F]{8}(?:-[0-9A-F]{4}){3}-[0-9A-F]{12}', r['boot_id']) and
            all(type(r[k]) is int and r[k] > 0 for k in ('ws_pid', 'headless_dev', 'headless_ino')) and
            r['helper_manifest_sha256'] == manifest_sha)


# rc4k (19 Nov 2026, VM): one `pgrep -x WindowServer` that took longer than 5 s while DaVinci Resolve was being installed and
# started closed GPU access for every application until the next restart ("CONTAINED: watcher observation failed: ... timed
# out"). A slow observation is not evidence that WindowServer changed: up to SLOW_LIMIT timeouts in a row are only logged.
# A real change (a different PID, none, or two) still contains at once, and so does any other failure.
SLOW_LIMIT = 15


class Watcher:
    def __init__(self, host):
        self.h, self.trusted = host, None
        self.slow = 0

    def contain(self, reason):
        r = self.trusted
        if not r:
            return
        errors = []
        try:
            if self.h.consumed(r):
                return
        except Exception as e:
            # A corrupt consumption record must not bypass admission closure.
            errors.append(str(e))
        # OFF first: a crash before the receipt is consumed leaves admission closed.
        # Repeating this idempotent filesystem action after a crash is harmless.
        for action in (self.h.ensure_off, lambda: self.h.remove_headless(r)):
            try:
                action()
            except Exception as e:
                errors.append(str(e))
        if errors:
            self.h.log('CONTAINMENT INCOMPLETE: ' + reason + '; ' + '; '.join(errors))
            raise RuntimeError('containment filesystem operation failed')
        self.h.consume(r, reason, [])
        self.h.log('CONTAINED: ' + reason)

    def tick(self):
        changed = False
        try:
            digest = self.h.verify_install()
            boot = self.h.boot_id()
            if self.trusted and self.trusted['boot_id'] != boot:
                self.trusted = None
            r = self.h.receipt(digest)
            if r is None or r['boot_id'] != boot:
                return
            self.trusted = r
            if self.h.consumed(r):
                return
            changed = self.h.ws_pid() != r['ws_pid']
            self.slow = 0
        except subprocess.TimeoutExpired as e:
            self.slow += 1
            if self.slow < SLOW_LIMIT:
                if self.slow == 1:
                    self.h.log('slow observation (not contained, %d in a row allowed): %s' % (SLOW_LIMIT, e))
                return
            self.contain('watcher observation failed %d times in a row: %s' % (self.slow, e))
            raise
        except Exception as e:
            self.contain('watcher observation failed: ' + str(e))
            raise
        # A containment failure propagates once; the daemon's next invocation
        # can retry because no success/consumed marker was written.
        if changed:
            self.contain('WindowServer PID missing, ambiguous, or changed')


class Host:
    def log(self, message):
        print(time.strftime('%Y-%m-%d %H:%M:%S'), message, flush=True)

    def command(self, args, accepted=(0,)):
        p = subprocess.run(args, capture_output=True, text=True, timeout=5,
                           env={'PATH': '/usr/bin:/bin:/usr/sbin:/sbin', 'LANG': 'C'})
        require(p.returncode in accepted, 'observation command failed: ' + repr(args))
        return p.stdout

    def verify_install(self):
        require(os.geteuid() == 0 and Path(__file__).absolute() == BASE / 'watcher.py',
                'root installed invocation required')
        ancestry(BASE)
        ancestry(Path('/Library/LaunchDaemons'))
        protected(BASE / 'manifest.json')
        raw = (BASE / 'manifest.json').read_bytes()
        m = json.loads(raw)
        require(set(m['package_files']) == set(PACKAGE), 'incomplete package manifest')
        for name in PACKAGE:
            p = (Path('/Library/LaunchDaemons') if name.endswith('.plist') else BASE) / name
            protected(p)
            expected = m['package_files'][name]
            require(isinstance(expected, str) and re.fullmatch('[0-9a-f]{64}', expected) and
                    hashlib.sha256(p.read_bytes()).hexdigest() == expected, 'package changed: ' + name)
        return hashlib.sha256(raw).hexdigest()

    def boot_id(self):
        b = self.command(['/usr/sbin/sysctl', '-n', 'kern.bootsessionuuid']).strip().upper()
        require(re.fullmatch(r'[0-9A-F]{8}(?:-[0-9A-F]{4}){3}-[0-9A-F]{12}', b), 'invalid boot UUID')
        return b

    def receipt(self, digest):
        # Before startup has run, the state directory/receipt may not exist yet.
        try:
            ancestry(STATE)
            protected(STATE / 'receipt.json', private=True)
        except FileNotFoundError:
            return None
        r = json.loads((STATE / 'receipt.json').read_text())
        require(receipt_valid(r, digest), 'invalid or mismatched success receipt')
        return r

    def consumed_path(self, r):
        return STATE / ('watch-consumed-' + r['boot_id'] + '.json')

    def consumed(self, r):
        ancestry(STATE)
        try:
            protected(self.consumed_path(r), private=True)
        except FileNotFoundError:
            return False
        obj = json.loads(self.consumed_path(r).read_text())
        require(obj.get('receipt') == r, 'consumed marker differs from success receipt')
        return True

    def ws_pid(self):
        words = self.command(['/usr/bin/pgrep', '-x', 'WindowServer'], (0, 1)).split()
        return int(words[0]) if len(words) == 1 and words[0].isdigit() and int(words[0]) > 0 else None

    def ensure_off(self):
        try:
            fd = os.open(OFF, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 0o644)
        except FileExistsError:
            s = protected(OFF)
            fd = os.open(OFF, os.O_RDONLY | os.O_NOFOLLOW)
            try:
                held = os.fstat(fd)
                require((held.st_dev, held.st_ino) == (s.st_dev, s.st_ino), 'stop marker changed')
                os.fchmod(fd, 0o644)
            finally:
                os.close(fd)
            return
        with os.fdopen(fd, 'w') as f:
            os.fchmod(f.fileno(), 0o644)
            f.write('WindowServer changed after desktop startup qualification.\n')
            f.flush()
            os.fsync(f.fileno())

    def remove_headless(self, r):
        try:
            s = protected(HEADLESS)
        except FileNotFoundError:
            return
        if (s.st_dev, s.st_ino) == (r['headless_dev'], r['headless_ino']):
            HEADLESS.unlink()

    def consume(self, r, reason, errors):
        ancestry(STATE)
        path = self.consumed_path(r)
        try:
            fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 0o600)
        except FileExistsError:
            self.consumed(r)
            return
        with os.fdopen(fd, 'w') as f:
            os.fchmod(f.fileno(), 0o600)
            json.dump({'receipt': r, 'reason': reason, 'errors': errors}, f)
            f.flush()
            os.fsync(f.fileno())


def main():
    require(sys.argv[1:] == ['--watch'], 'usage: watcher.py --watch')
    host = Host()
    watcher = Watcher(host)
    try:
        while True:
            watcher.tick()
            time.sleep(2)
    except Exception as e:
        host.log('STOP: ' + str(e))
        return 1


if __name__ == '__main__':
    sys.exit(main())
