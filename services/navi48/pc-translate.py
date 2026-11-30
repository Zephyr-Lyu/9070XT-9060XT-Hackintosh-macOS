#!/usr/bin/env python3
"""Watch the bundle's per-UID AIR dumps and publish validated shader pairs."""
import argparse
import fcntl
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import signal
import sqlite3
import stat
import subprocess
import tempfile
import time

SHA = re.compile(r'[0-9a-f]{64}\.air\Z')
MAX_AIR = 4 * 1024 * 1024
MAX_RSS_KB = 500 * 1024
NOFOLLOW = os.O_NOFOLLOW | os.O_NONBLOCK

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def trusted_dir(path, mode):
    path.mkdir(mode=mode, parents=True, exist_ok=True)
    s = path.lstat()
    if not stat.S_ISDIR(s.st_mode) or s.st_uid != os.geteuid() or s.st_mode & 0o022:
        raise ValueError('unsafe service directory: ' + str(path))

def snapshot(src):
    """Hold directory descriptors across checks; never follow dump symlinks."""
    try:
        root = os.open(src, os.O_RDONLY | os.O_DIRECTORY | NOFOLLOW)
    except FileNotFoundError:
        return
    try:
        for uid in sorted(os.listdir(root)):
            if not uid.isascii() or not uid.isdecimal():
                continue
            try:
                sub = os.open(uid, os.O_RDONLY | os.O_DIRECTORY | NOFOLLOW, dir_fd=root)
            except OSError:
                continue
            try:
                ds = os.fstat(sub)
                if ds.st_uid != int(uid) or ds.st_mode & 0o022:
                    continue
                for name in sorted(os.listdir(sub)):
                    if not SHA.fullmatch(name):
                        continue
                    try:
                        fd = os.open(name, os.O_RDONLY | NOFOLLOW, dir_fd=sub)
                    except OSError:
                        continue
                    try:
                        fs = os.fstat(fd)
                        if not stat.S_ISREG(fs.st_mode) or fs.st_uid != int(uid):
                            continue
                        if not 4 <= fs.st_size <= MAX_AIR:
                            continue
                        with os.fdopen(os.dup(fd), 'rb') as f:
                            data = f.read(MAX_AIR + 1)
                        if len(data) != fs.st_size or hashlib.sha256(data).hexdigest() != name[:-4]:
                            continue
                        yield name[:-4], data, None
                    finally:
                        os.close(fd)
            finally:
                os.close(sub)
    finally:
        os.close(root)

def kill_group(pid):
    try:
        os.killpg(pid, signal.SIGKILL)
    except ProcessLookupError:
        pass

def bounded(cmd, log, deadline, rss_limit=MAX_RSS_KB):
    peak = 0
    with log.open('wb') as output:
        p = subprocess.Popen([str(x) for x in cmd], stdout=output, stderr=output,
                             start_new_session=True)
        try:
            while True:
                pid, status, usage = os.wait4(p.pid, os.WNOHANG)
                if pid:
                    p.returncode = os.waitstatus_to_exitcode(status)
                    peak = max(peak, usage.ru_maxrss // 1024)
                    if time.monotonic() > deadline:
                        raise RuntimeError('timeout')
                    if peak > rss_limit:
                        raise RuntimeError('memory limit')
                    if p.returncode:
                        raise RuntimeError('worker exit %d: %s' %
                                           (p.returncode, log.read_text(errors='replace')[-1600:]))
                    return peak
                table = subprocess.check_output(['/bin/ps', '-axo', 'pgid=,rss='], text=True)
                rss = sum(int(fields[1]) for line in table.splitlines()
                          if len(fields := line.split()) == 2 and fields[0] == str(p.pid))
                peak = max(peak, rss)
                if peak > rss_limit:
                    raise RuntimeError('memory limit')
                if time.monotonic() > deadline:
                    raise RuntimeError('timeout')
                time.sleep(0.025)
        finally:
            kill_group(p.pid)
            if p.returncode is None:
                _, status, _ = os.wait4(p.pid, 0)
                p.returncode = os.waitstatus_to_exitcode(status)

def sandbox_command(args, cmd):
    if args.no_sandbox:
        return cmd
    return ['/usr/bin/sandbox-exec', '-D', 'SRC=' + str(args.src),
            '-D', 'HERE=' + str(args.here), '-D', 'OUT=' + str(args.out),
            '-D', 'STATE=' + str(args.state), '-f', str(args.here/'n48-translate.sb')] + cmd

def publish(args, sha, data):
    start = time.monotonic()
    deadline = start + 20
    if data[:4] not in (b'BC\xc0\xde', b'\xde\xc0\x17\x0b'):
        raise RuntimeError('not LLVM bitcode')
    with tempfile.TemporaryDirectory(prefix='job-', dir=args.state) as tmp:
        job = Path(tmp)
        air, prefix = job/'input.air', job/'result'
        air.write_bytes(data)
        peak = bounded(sandbox_command(args, [args.here/'n48-translate-one',
                       args.here/'libn48xlate.dylib', air, prefix]), job/'translate.log', deadline)
        spv, meta = prefix.with_suffix('.spv'), prefix.with_suffix('.meta.json')
        if not 20 <= spv.stat().st_size <= 16*1024*1024 or meta.stat().st_size > 4*1024*1024:
            raise RuntimeError('output size cap')
        peak = max(peak, bounded(sandbox_command(args, [args.here/'spirv-val',
                   '--target-env', 'vulkan1.2', spv]), job/'validate.log', deadline))
        m = json.loads(meta.read_text())
        if not isinstance(m, dict) or not m.get('stage') or not m.get('entry_point'):
            raise RuntimeError('invalid reflection metadata')
        if time.monotonic() >= deadline:
            raise RuntimeError('timeout before publication')
        # Staging in OUT ensures rename stays on the same filesystem.
        for source, suffix in ((meta, '.meta.json'), (spv, '.spv')):
            fd, temp = tempfile.mkstemp(prefix='.' + sha + '-', dir=args.out)
            try:
                with os.fdopen(fd, 'wb') as f:
                    f.write(source.read_bytes())
                    f.flush()
                    os.fchmod(f.fileno(), 0o644)
                    os.fsync(f.fileno())
                os.replace(temp, args.out/(sha+suffix))
            finally:
                if os.path.exists(temp):
                    os.unlink(temp)
        if time.monotonic() >= deadline:
            raise RuntimeError('timeout during publication')
        return {'seconds': round(time.monotonic()-start, 4), 'peak_rss_kb': peak,
                'entry_point': m['entry_point'], 'stage': m['stage']}

def fingerprint(args):
    h = hashlib.sha256()
    for name in ('pc-translate.py', 'n48-translate-one', 'libn48xlate.dylib',
                 'spirv-val', 'n48-translate.sb'):
        h.update(name.encode())
        h.update(bytes.fromhex(digest(args.here/name)))
    h.update(subprocess.check_output(['/usr/sbin/sysctl', '-n', 'kern.osversion']))
    h.update(b'vulkan1.2;local=64,1,1;cache-format=1')
    return h.hexdigest()

def retire(args, sha, old_key):
    backup = args.state/'backup'/old_key
    backup.mkdir(parents=True, exist_ok=True)
    # Withdraw the SPIR-V first so readers cannot see old SPIR-V with new metadata.
    for suffix in ('.spv', '.meta.json'):
        source = args.out/(sha+suffix)
        if source.exists() or source.is_symlink():
            os.replace(source, backup/source.name)
    backups = sorted(backup.parent.iterdir(), key=lambda p: p.stat().st_mtime, reverse=True)
    for old in backups[2:]:
        shutil.rmtree(old)

def main():
    def stop(signum, frame):
        raise SystemExit(128 + signum)
    signal.signal(signal.SIGTERM, stop)
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--here', type=Path, default=Path(__file__).resolve().parent)
    parser.add_argument('--src', type=Path, default=Path('/private/tmp/n48m'))
    parser.add_argument('--out', type=Path, default=Path('/private/var/tmp/n48m-spv'))
    parser.add_argument('--state', type=Path, default=Path('/private/var/tmp/n48m-translate-state'))
    parser.add_argument('--once', action='store_true')
    parser.add_argument('--poll', type=float, default=0.5)
    parser.add_argument('--no-sandbox', action='store_true', help='local test only')
    args = parser.parse_args()
    if args.poll < 0.1:
        parser.error('--poll must be at least 0.1 seconds')
    for name in ('here', 'src', 'out', 'state'):
        setattr(args, name, Path(os.path.abspath(getattr(args, name))))
    trusted_dir(args.out, 0o755)
    trusted_dir(args.state, 0o700)
    lock = os.open(args.state/'lock', os.O_CREAT | os.O_RDWR | NOFOLLOW, 0o600)
    fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    key = fingerprint(args)
    db = sqlite3.connect(args.state/'done.sqlite3')
    db.execute('CREATE TABLE IF NOT EXISTS done (sha TEXT PRIMARY KEY, key TEXT, status TEXT, detail TEXT)')
    print(json.dumps({'event': 'start', 'key': key, 'sandbox': not args.no_sandbox}), flush=True)
    while True:
        for sha, data, error in snapshot(args.src):
            old = db.execute('SELECT key,status FROM done WHERE sha=?', (sha,)).fetchone()
            if old and old[0] == key:
                if old[1] == 'FAIL' or all((args.out/(sha+s)).is_file() for s in ('.spv', '.meta.json')):
                    continue
            if old:
                retire(args, sha, old[0])
            status = 'ok'
            try:
                if error:
                    raise RuntimeError(error)
                detail = publish(args, sha, data)
            except (RuntimeError, ValueError, OSError) as e:
                status, detail = 'FAIL', {'error': str(e)}
                for suffix in ('.spv', '.meta.json'):
                    (args.out/(sha+suffix)).unlink(missing_ok=True)
            db.execute('INSERT OR REPLACE INTO done VALUES (?,?,?,?)', (sha, key, status, json.dumps(detail)))
            db.commit()
            print(json.dumps({'sha': sha, 'status': status, **detail}), flush=True)
        if args.once:
            break
        time.sleep(args.poll)

if __name__ == '__main__':
    main()
