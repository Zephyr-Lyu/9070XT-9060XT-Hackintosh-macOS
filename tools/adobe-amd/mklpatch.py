#!/usr/bin/env python3
"""mklpatch: let Adobe apps run Intel MKL's optimized code on AMD CPUs, for every Adobe version, automatically.

Adobe ships Intel MKL. On an AMD CPU, `mkl_serv_intel_cpu_true()` returns 0, MKL picks a generic code path whose library Adobe does
not ship, and the app calls exit(1) (Photoshop closes at start; Premiere / Media Encoder lose CPU features). The fix is the well-known
one: make that function return 1 (`mov eax, 1; ret`).

Unlike the older hand-made patch, nothing here depends on an Adobe version: every libmkl*.dylib under the Adobe folders is read, the
function is found through the file's own Mach-O symbol table (thin or fat, x86_64 slice), and only those 6 bytes are written.

Safety:
  - the file is never written in place: a patched copy is swapped in atomically (a running app keeps the old file mapped and is not
    disturbed); owner and mode are kept;
  - the original is copied once to the backup folder first (--restore puts the originals back);
  - a file whose symbol is missing, outside __TEXT, or already patched is left alone.

This runs as root inside folders an ordinary user can write (/Applications/Adobe*), so no step trusts a path twice:
  - the folder of a library is opened component by component without following a symbolic link, and the library, the temporary
    file and the swap are all done relative to that open folder; a symbolic link anywhere in the path means "left alone";
  - only a regular file with one name (no hard link) and a sane size is read, through the descriptor that was checked;
  - the copy is made, inspected, patched and signed in a folder only root can enter (work/); what is inspected is what is installed;
  - owner and mode go onto the new file through its descriptor (fchown / fchmod), never through a name;
  - the swap happens only while the name still stands for the file that was read.

Usage (root for --apply / --restore):  mklpatch.py --check | --apply | --restore
"""
import fcntl, json, mmap, os, stat as statmod, struct, subprocess, sys, tempfile, time

ROOTS = ['/Applications', '/Library/Application Support/Adobe']
STATE = '/Library/Application Support/RDNA4/adobe-amd'
BACKUP = STATE + '/backup'
INDEX = STATE + '/patched.json'
WORK = STATE + '/work'                      # root only: copies are inspected, patched and signed here
LOCK = STATE + '/.lock'
MAX_BYTES = 1 << 30                         # a library larger than this is not MKL (the largest shipped one is about 0.2 GiB)
SYMBOL = b'_mkl_serv_intel_cpu_true'
PATCH = b'\xb8\x01\x00\x00\x00\xc3'          # mov eax, 1 ; ret
CPU_X86_64 = 0x01000007
LC_SEGMENT_64, LC_SYMTAB = 0x19, 0x2


def log(msg):
    print(time.strftime('%Y-%m-%d %H:%M:%S'), msg, flush=True)


def candidates():
    """libmkl*.dylib files inside Adobe applications and Adobe's shared support folder."""
    for root in ROOTS:
        if not os.path.isdir(root):
            continue
        tops = [root] if root != '/Applications' else [os.path.join(root, d) for d in sorted(os.listdir(root)) if d.startswith('Adobe')]
        for top in tops:
            for dirpath, dirnames, filenames in os.walk(top, followlinks=False):
                for f in filenames:
                    if f.startswith('libmkl') and f.endswith('.dylib'):
                        p = os.path.join(dirpath, f)
                        if not os.path.islink(p):
                            yield p


def slice_offsets(data):
    """(slice offset, slice size) of the x86_64 Mach-O image(s) in a thin or fat file."""
    magic = data[:4]
    if magic == b'\xcf\xfa\xed\xfe':                          # thin 64-bit little endian
        cpu = struct.unpack_from('<i', data, 4)[0]
        return [(0, len(data))] if cpu == CPU_X86_64 else []
    if magic in (b'\xca\xfe\xba\xbe', b'\xca\xfe\xba\xbf'):  # fat (32- or 64-bit arch table), big endian
        n = struct.unpack_from('>I', data, 4)[0]
        wide = magic == b'\xca\xfe\xba\xbf'
        out, off = [], 8
        for _ in range(n):
            if wide:
                cpu, _sub, o, s, _al, _r = struct.unpack_from('>iiQQII', data, off); off += 32
            else:
                cpu, _sub, o, s, _al = struct.unpack_from('>iiIII', data, off); off += 20
            if cpu == CPU_X86_64:
                out.append((o, s))
        return out
    return []


def find_function(data, base):
    """File offset of SYMBOL's code in the 64-bit image at `base`, or None."""
    if data[base:base + 4] != b'\xcf\xfa\xed\xfe':
        return None
    ncmds = struct.unpack_from('<I', data, base + 16)[0]
    off = base + 32
    segs, symtab = [], None
    for _ in range(ncmds):
        cmd, size = struct.unpack_from('<II', data, off)
        if cmd == LC_SEGMENT_64:
            name = data[off + 8:off + 24].rstrip(b'\0')
            vmaddr, vmsize, fileoff, filesize = struct.unpack_from('<QQQQ', data, off + 24)
            segs.append((name, vmaddr, vmsize, fileoff, filesize))
        elif cmd == LC_SYMTAB:
            symtab = struct.unpack_from('<IIII', data, off + 8)
        off += size
    if not symtab:
        return None
    symoff, nsyms, stroff, strsize = symtab
    strs = data[base + stroff:base + stroff + strsize]
    for i in range(nsyms):
        strx, ntype, nsect, _desc, value = struct.unpack_from('<IBBHQ', data, base + symoff + 16 * i)
        if ntype & 0xe0 or (ntype & 0x0e) != 0x0e or nsect == 0:      # skip debug entries; only symbols defined in a section
            continue
        end = strs.find(b'\0', strx)
        if strs[strx:end] != SYMBOL:
            continue
        for name, vmaddr, vmsize, fileoff, filesize in segs:
            if name == b'__TEXT' and vmaddr <= value < vmaddr + min(vmsize, filesize) - len(PATCH):
                return base + fileoff + (value - vmaddr)
        return None
    return None


class Unsafe(Exception):
    """The path is not a plain file in plain folders (a symbolic link, a hard link, a device, a pipe): left alone."""


def open_dir(path):
    """Descriptor of the folder `path`, reached from / one component at a time, none of them a symbolic link."""
    if not path.startswith('/'):
        raise Unsafe('not an absolute path')
    fd = os.open('/', os.O_RDONLY | os.O_DIRECTORY)
    try:
        for part in path.split('/'):
            if part == '':
                continue
            if part in ('.', '..'):
                raise Unsafe('"." or ".." in the path')
            try:
                nfd = os.open(part, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW, dir_fd=fd)
            except OSError as e:
                raise Unsafe(f'{part}: not a plain folder ({e.strerror})')
            os.close(fd); fd = nfd
        return fd
    except BaseException:
        os.close(fd); raise


def open_library(path):
    """(folder descriptor, file name, file descriptor, fstat) of a library: a regular file with one name, opened without following a
    symbolic link and without waiting (a pipe put in its place must not stall the service)."""
    dfd = open_dir(os.path.dirname(path))
    name = os.path.basename(path)
    try:
        try:
            ffd = os.open(name, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK, dir_fd=dfd)
        except OSError as e:
            raise Unsafe(f'not a plain file ({e.strerror})')
        try:
            st = os.fstat(ffd)
            if not statmod.S_ISREG(st.st_mode):
                raise Unsafe('not a regular file')
            if st.st_nlink != 1:
                raise Unsafe(f'the file has {st.st_nlink} names (hard links)')
            if st.st_size > MAX_BYTES:
                raise Unsafe(f'{st.st_size} bytes: too large to be an MKL library')
            return dfd, name, ffd, st
        except BaseException:
            os.close(ffd); raise
    except BaseException:
        os.close(dfd); raise


def inspect_fd(fd):
    """[(file offset, current 6 bytes)] for every x86_64 image that defines the function. The file is mapped, not read: only the
    header, load commands, symbol table and the 6 bytes are touched."""
    if os.fstat(fd).st_size < 4096:
        return []
    with mmap.mmap(fd, 0, access=mmap.ACCESS_READ) as data:
        out = []
        for base, _size in slice_offsets(data):
            fo = find_function(data, base)
            if fo is not None:
                out.append((fo, bytes(data[fo:fo + len(PATCH)])))
        return out


def inspect(path):
    dfd, _name, ffd, _st = open_library(path)
    try:
        return inspect_fd(ffd)
    finally:
        os.close(ffd); os.close(dfd)


def stamp(path):
    st = os.lstat(path)
    return [st.st_ino, st.st_size, st.st_mtime_ns]


def private_dir(path):
    """A folder only its owner can enter, owned by this process's user and not a symbolic link."""
    try:
        os.mkdir(path, 0o700)
    except FileExistsError:
        pass
    st = os.lstat(path)
    if not statmod.S_ISDIR(st.st_mode) or st.st_uid != os.geteuid():
        raise Unsafe(f'{path} is not a folder of this user')
    os.chmod(path, 0o700)


def state_ready():
    """The state folder belongs to this user and nobody else can write it; work/ and backup/ are private. work/ starts empty."""
    os.makedirs(STATE, exist_ok=True)
    st = os.lstat(STATE)
    if not statmod.S_ISDIR(st.st_mode) or st.st_uid != os.geteuid() or st.st_mode & 0o022:
        raise Unsafe(f'{STATE} must be a folder of this user that nobody else can write')
    private_dir(WORK); private_dir(BACKUP)
    for f in os.listdir(WORK):
        p = os.path.join(WORK, f)
        if not os.path.isdir(p) or os.path.islink(p):
            os.unlink(p)


def copy_fd(src, dst, limit=MAX_BYTES):
    """Copy everything from descriptor src (from its start) to descriptor dst; more than `limit` bytes is an error."""
    os.lseek(src, 0, os.SEEK_SET)
    total = 0
    while True:
        b = os.read(src, 1 << 20)
        if not b:
            return total
        total += len(b)
        if total > limit:
            raise Unsafe('the file grew past the size limit while being read')
        while b:
            b = b[os.write(dst, b):]


def sign(path):
    r = subprocess.run(['/usr/bin/codesign', '--force', '--sign', '-', path], capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError('codesign: ' + r.stderr.strip())


def install(dfd, name, st, src_path):
    """Put the file src_path in place of `name` in the open folder dfd, with the owner and mode of `st`, only while `name` still
    stands for the file `st` was taken from. Everything is relative to dfd or through a descriptor."""
    tmp = f'.mklpatch-{os.getpid()}-{time.monotonic_ns()}'
    tfd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 0o600, dir_fd=dfd)
    try:
        with open(src_path, 'rb') as src:
            copy_fd(src.fileno(), tfd)
        os.fchown(tfd, st.st_uid, st.st_gid)
        os.fchmod(tfd, st.st_mode & 0o777)
        os.fsync(tfd)
        now = os.stat(name, dir_fd=dfd, follow_symlinks=False)
        if (now.st_ino, now.st_dev) != (st.st_ino, st.st_dev):
            raise Unsafe('the file was replaced while it was being patched')
        os.rename(tmp, name, src_dir_fd=dfd, dst_dir_fd=dfd)
        tmp = None
    finally:
        os.close(tfd)
        if tmp is not None:
            try:
                os.unlink(tmp, dir_fd=dfd)
            except OSError:
                pass


def load_index():
    try:
        with open(INDEX) as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def save_index(idx):
    os.makedirs(STATE, exist_ok=True)
    fd, tmp = tempfile.mkstemp(prefix='.patched-', dir=STATE)
    with os.fdopen(fd, 'w') as f:
        json.dump(idx, f, indent=1, sort_keys=True)
    os.replace(tmp, INDEX)


def backup_name(path):
    return os.path.join(BACKUP, path.strip('/').replace('/', '__'))


def patch_file(path, idx):
    """Patch one library. Returns the file offsets written ([] = it was patched already, None = it does not define the function)."""
    dfd, name, ffd, st = open_library(path)
    wfd, work = tempfile.mkstemp(prefix='lib-', dir=WORK)
    try:
        copy_fd(ffd, wfd)                                                # from here on only the private copy is looked at
        found = inspect_fd(wfd)
        if not found:
            return None
        offsets = [fo for fo, cur in found if cur != PATCH]
        if not offsets:
            return []
        bak = backup_name(path)
        bfd, btmp = tempfile.mkstemp(prefix='.bak-', dir=BACKUP)          # 0600: the newest original of this path
        try:
            copy_fd(wfd, bfd)
        finally:
            os.close(bfd)
        os.replace(btmp, bak)
        for fo in offsets:
            os.pwrite(wfd, PATCH, fo)
        os.fsync(wfd)
        sign(work)
        install(dfd, name, st, work)
        idx[path] = {'backup': bak, 'offsets': offsets, 'patched': time.strftime('%Y-%m-%d %H:%M:%S')}
        return offsets
    finally:
        os.close(wfd); os.close(ffd); os.close(dfd)
        try:
            os.unlink(work)
        except OSError:
            pass


def restore_file(path, bak):
    """Put the saved original back over the library that is there now (its owner and mode are kept)."""
    if os.path.dirname(os.path.abspath(bak)) != BACKUP or os.path.islink(bak):
        raise Unsafe('the recorded backup is not a file of the backup folder')
    dfd, name, ffd, st = open_library(path)
    try:
        install(dfd, name, st, bak)
    finally:
        os.close(ffd); os.close(dfd)


def main():
    mode = sys.argv[1] if len(sys.argv) > 1 else '--check'
    if mode not in ('--check', '--apply', '--restore'):
        print(__doc__); return 2
    if mode != '--check' and os.geteuid() != 0:
        print('needs root'); return 1
    if mode != '--check':                       # one patcher at a time (launchd's run and the installer's run can overlap)
        try:
            state_ready()
        except Unsafe as e:
            log(f'stopped: {e}'); return 1
        lock = open(LOCK, 'w')
        fcntl.flock(lock, fcntl.LOCK_EX)
    idx = load_index()
    if not isinstance(idx, dict):
        idx = {}
    if mode == '--restore':
        idx.pop('_seen', None)
        kept = {}
        for path, rec in sorted(idx.items()):
            if not isinstance(rec, dict):
                continue
            bak = rec.get('backup')
            if not isinstance(bak, str) or not os.path.isfile(bak):
                continue
            if os.path.lexists(path):
                try:
                    restore_file(path, bak); log('restored ' + path)
                except (Unsafe, OSError) as e:                          # the record and the original stay for another --restore
                    kept[path] = rec; log(f'NOT restored {path}: {e} (the original stays in {bak})'); continue
            os.unlink(bak)
        save_index(kept); return 0
    counts = {'patched': 0, 'already': 0, 'no-symbol': 0, 'failed': 0}
    seen = idx.pop('_seen', {}) if mode == '--apply' else {}
    new_seen = {}
    for path in candidates():
        try:
            st = stamp(path)
        except OSError:
            continue
        if mode == '--apply' and time.time() - st[2] / 1e9 < 120:
            continue                                                    # still being written by an installer / updater: next run
        if mode == '--apply' and seen.get(path, [None])[:3] == st:
            new_seen[path] = seen[path]; counts[seen[path][3]] += 1; continue
        try:
            found = inspect(path)
        except Unsafe as e:
            log(f'left alone ({e}) {path}'); counts['failed'] += 1; continue
        except (OSError, ValueError, struct.error) as e:
            log(f'skip (unreadable: {e}) {path}'); counts['failed'] += 1; continue
        if not found:
            counts['no-symbol'] += 1; new_seen[path] = st + ['no-symbol']; continue
        todo = [fo for fo, cur in found if cur != PATCH]
        if not todo:
            counts['already'] += 1; new_seen[path] = st + ['already']
            if mode == '--check':
                log(f'already patched  {path}  ' + ' '.join(hex(fo) for fo, _ in found))
            continue
        if mode == '--check':
            log(f'needs patch      {path}  ' + ' '.join(f'{hex(fo)}={cur.hex()}' for fo, cur in found)); continue
        try:
            done = patch_file(path, idx)
            if done:
                counts['patched'] += 1; new_seen[path] = stamp(path) + ['already']
                log(f'patched {path} at ' + ' '.join(hex(fo) for fo in done))
            else:                                                       # it changed between the look and the copy: next run decides
                log(f'changed while being read, left for the next run: {path}')
        except Unsafe as e:
            counts['failed'] += 1; log(f'left alone ({e}) {path}')
        except Exception as e:                                          # one bad file never stops the others
            counts['failed'] += 1; log(f'FAILED {path}: {e}')
    if mode == '--apply':
        idx = {p: r for p, r in idx.items() if os.path.exists(p)}
        idx['_seen'] = new_seen
        save_index(idx)
    if mode == '--check' or counts['patched'] or counts['failed']:
        log('summary: ' + ', '.join(f'{k} {v}' for k, v in counts.items()))
    return 0


if __name__ == '__main__':
    sys.exit(main())
