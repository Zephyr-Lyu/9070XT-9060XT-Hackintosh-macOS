#!/usr/bin/env python3
"""Host test of mklpatch.py (no root, no Adobe): a real x86_64 dylib that defines the function is patched, restored, and every
trick that would make a root patcher touch another file is refused.   python3 -B tools/adobe-amd/test_mklpatch.py"""
import ctypes, importlib.util, os, platform, stat, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('mklpatch', os.path.join(HERE, 'mklpatch.py'))
m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m)

fails = 0; checks = 0
def ok(cond, what):
    global fails, checks
    checks += 1
    if not cond:
        fails += 1; print('FAIL:', what)
def refused(fn, what):
    try:
        fn()
    except m.Unsafe:
        ok(True, what); return
    except Exception as e:
        ok(False, f'{what}: {type(e).__name__} {e} instead of a refusal'); return
    ok(False, what + ': not refused')

with tempfile.TemporaryDirectory(prefix='n48-mkl-') as tmp:
    root = os.path.realpath(tmp)                       # /var is a symbolic link on macOS: start from the real folder
    m.STATE = root + '/state'; m.BACKUP = m.STATE + '/backup'; m.WORK = m.STATE + '/work'
    m.INDEX = m.STATE + '/patched.json'; m.LOCK = m.STATE + '/.lock'
    app = root + '/Adobe Test/Frameworks'; os.makedirs(app)
    lib = app + '/libmkl_test.dylib'
    src = root + '/f.c'
    open(src, 'w').write('int mkl_serv_intel_cpu_true(void) { return 0; }\nint other(void) { return 7; }\n')
    r = subprocess.run(['cc', '-arch', 'x86_64', '-O0', '-dynamiclib', '-o', lib, src], capture_output=True, text=True)
    if r.returncode != 0:
        print('SKIP: no x86_64 compiler here:', r.stderr.strip()[:200]); sys.exit(0)
    os.chmod(lib, 0o750)
    original = open(lib, 'rb').read()

    # the state folder must be this user's and closed to others
    os.makedirs(m.STATE); os.chmod(m.STATE, 0o777)
    refused(m.state_ready, 'a state folder others can write is refused')
    os.chmod(m.STATE, 0o755); m.state_ready()
    ok(stat.S_IMODE(os.lstat(m.WORK).st_mode) == 0o700 and stat.S_IMODE(os.lstat(m.BACKUP).st_mode) == 0o700, 'work/ and backup/ are private')

    # the honest path
    found = m.inspect(lib)
    ok(len(found) == 1 and found[0][1] != m.PATCH, 'the function is found unpatched')
    idx = {}
    done = m.patch_file(lib, idx)
    ok(done == [found[0][0]], 'patch_file reports the offset it wrote')
    now = open(lib, 'rb').read()
    ok(now[found[0][0]:found[0][0] + 6] == m.PATCH, 'the six bytes are in the installed file')
    ok(stat.S_IMODE(os.lstat(lib).st_mode) == 0o750, 'the mode is kept')
    ok(subprocess.run(['/usr/bin/codesign', '--verify', lib], capture_output=True).returncode == 0, 'the installed file has a valid signature')
    bak = idx[lib]['backup']
    ok(open(bak, 'rb').read() == original and stat.S_IMODE(os.lstat(bak).st_mode) == 0o600, 'the backup is the original and private')
    ok(os.listdir(m.WORK) == [] and not [f for f in os.listdir(app) if f.startswith('.mklpatch-')], 'no temporary file is left')
    if platform.machine() == 'x86_64':
        ok(ctypes.CDLL(lib).mkl_serv_intel_cpu_true() == 1, 'the patched function answers 1')
    ok(m.patch_file(lib, idx) == [], 'a second run finds it patched')
    m.restore_file(lib, bak)
    ok(open(lib, 'rb').read() == original, 'restore puts the original back')
    refused(lambda: m.restore_file(lib, root + '/f.c'), 'restore takes a file only from the backup folder')

    # a symbolic link for a folder of the path
    os.symlink(root + '/Adobe Test', root + '/Adobe Link')
    refused(lambda: m.patch_file(root + '/Adobe Link/Frameworks/libmkl_test.dylib', {}), 'a symbolic link in the path is refused')
    ok(open(lib, 'rb').read() == original, 'the library behind the link is untouched')
    refused(lambda: m.open_dir(root + '/Adobe Test/../Adobe Test'), '".." in a path is refused')

    # a symbolic link, a hard link, a pipe in the library's place
    victim = root + '/victim.dylib'; open(victim, 'wb').write(original)
    os.symlink(victim, app + '/libmkl_link.dylib')
    refused(lambda: m.patch_file(app + '/libmkl_link.dylib', {}), 'a symbolic link as the library is refused')
    os.link(victim, app + '/libmkl_hard.dylib')
    refused(lambda: m.patch_file(app + '/libmkl_hard.dylib', {}), 'a hard link as the library is refused')
    ok(open(victim, 'rb').read() == original, 'the file behind the links is untouched')
    os.mkfifo(app + '/libmkl_pipe.dylib')
    refused(lambda: m.patch_file(app + '/libmkl_pipe.dylib', {}), 'a pipe as the library is refused without waiting')

    # the library is swapped for another file between the look and the install
    dfd, name, ffd, st = m.open_library(lib)
    os.rename(lib, lib + '.moved'); open(lib, 'wb').write(b'someone else put this here')
    refused(lambda: m.install(dfd, name, st, victim), 'install refuses when the name stands for another file')
    os.close(ffd); os.close(dfd)
    ok(open(lib, 'rb').read() == b'someone else put this here', 'the swapped-in file is untouched')
    ok(not [f for f in os.listdir(app) if f.startswith('.mklpatch-')], 'the refused install leaves no temporary file')

    # a file that is not MKL
    junk = app + '/libmkl_junk.dylib'; open(junk, 'wb').write(b'\xcf\xfa\xed\xfe' + b'\xff' * 8000)
    try:
        ok(m.patch_file(junk, {}) is None, 'a broken Mach-O is not patched')
    except Exception:                                  # an error is as good as "no function": what counts is the next check
        pass
    ok(open(junk, 'rb').read()[:4] == b'\xcf\xfa\xed\xfe' and os.path.getsize(junk) == 8004, 'the broken file is untouched')

# the source keeps to descriptors
text = open(os.path.join(HERE, 'mklpatch.py')).read()
for bad in ('os.chown(', 'shutil', 'os.chmod(tmp', "open(tmp, 'r+b')", 'followlinks=True'):
    ok(bad not in text, f'mklpatch.py does not use {bad}')
for good in ('os.fchown(tfd', 'os.fchmod(tfd', 'os.O_NOFOLLOW', 'src_dir_fd=dfd, dst_dir_fd=dfd', 'st.st_nlink != 1'):
    ok(good in text, f'mklpatch.py uses {good}')

print(f'mklpatch: {checks - fails} passed, {fails} failed')
sys.exit(1 if fails else 0)
