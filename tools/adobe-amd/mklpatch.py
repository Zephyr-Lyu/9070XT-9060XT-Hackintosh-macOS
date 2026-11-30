#!/usr/bin/env python3
"""mklpatch: let Adobe apps run Intel MKL's optimized code on AMD CPUs, for every Adobe version, automatically.

Adobe ships Intel MKL. On an AMD CPU, `mkl_serv_intel_cpu_true()` returns 0, MKL picks a generic code path whose library Adobe does
not ship, and the app calls exit(1) (Photoshop closes at start; Premiere / Media Encoder lose CPU features). The fix is the well-known
one: make that function return 1 (`mov eax, 1; ret`).

Unlike the older hand-made patch, nothing here depends on an Adobe version: every libmkl*.dylib under the Adobe folders is read, the
function is found through the file's own Mach-O symbol table (thin or fat, x86_64 slice), and only those 6 bytes are written.

Safety:
  - the file is never written in place: a patched copy is made next to it, ad-hoc signed, and swapped in atomically (a running app
    keeps the old file mapped and is not disturbed); owner and mode are kept;
  - the original is copied once to the backup folder first (--restore puts the originals back);
  - a file whose symbol is missing, outside __TEXT, or already patched is left alone.

Usage (root for --apply / --restore):  mklpatch.py --check | --apply | --restore
"""
import fcntl, json, mmap, os, shutil, struct, subprocess, sys, tempfile, time

ROOTS = ['/Applications', '/Library/Application Support/Adobe']
STATE = '/Library/Application Support/RDNA4/adobe-amd'
BACKUP = STATE + '/backup'
INDEX = STATE + '/patched.json'
LOCK = STATE + '/.lock'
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
                        if os.path.isfile(p) and not os.path.islink(p):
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


def inspect(path):
    """[(file offset, current 6 bytes)] for every x86_64 image that defines the function. The file is mapped, not read: only the
    header, load commands, symbol table and the 6 bytes are touched."""
    with open(path, 'rb') as f:
        if os.fstat(f.fileno()).st_size < 4096:
            return []
        with mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as data:
            out = []
            for base, _size in slice_offsets(data):
                fo = find_function(data, base)
                if fo is not None:
                    out.append((fo, bytes(data[fo:fo + len(PATCH)])))
            return out


def stamp(path):
    st = os.stat(path)
    return [st.st_ino, st.st_size, st.st_mtime_ns]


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


def patch_file(path, offsets, idx):
    st = os.stat(path)
    os.makedirs(BACKUP, exist_ok=True)
    bak = backup_name(path)
    btmp = bak + '.tmp'
    shutil.copy2(path, btmp)
    with open(btmp, 'rb') as f:                                          # the copy must really be the unpatched original
        for fo in offsets:
            f.seek(fo)
            if f.read(len(PATCH)) == PATCH:
                os.unlink(btmp)
                raise RuntimeError('changed while being read (already patched by someone else); left alone')
    os.replace(btmp, bak)                                                 # the newest original of this path
    fd, tmp = tempfile.mkstemp(prefix='.mklpatch-', dir=os.path.dirname(path))
    try:
        with os.fdopen(fd, 'wb') as out, open(path, 'rb') as src:
            shutil.copyfileobj(src, out, 1 << 20)
        with open(tmp, 'r+b') as f:
            for fo in offsets:
                f.seek(fo); f.write(PATCH)
        r = subprocess.run(['/usr/bin/codesign', '--force', '--sign', '-', tmp], capture_output=True, text=True)
        if r.returncode != 0:
            raise RuntimeError('codesign: ' + r.stderr.strip())
        os.chown(tmp, st.st_uid, st.st_gid); os.chmod(tmp, st.st_mode & 0o7777)
        os.replace(tmp, path)
    finally:
        if os.path.exists(tmp):
            os.unlink(tmp)
    idx[path] = {'backup': bak, 'offsets': offsets, 'patched': time.strftime('%Y-%m-%d %H:%M:%S')}


def main():
    mode = sys.argv[1] if len(sys.argv) > 1 else '--check'
    if mode not in ('--check', '--apply', '--restore'):
        print(__doc__); return 2
    if mode != '--check' and os.geteuid() != 0:
        print('needs root'); return 1
    if mode != '--check':                       # one patcher at a time (launchd's run and the installer's run can overlap)
        os.makedirs(STATE, exist_ok=True)
        lock = open(LOCK, 'w')
        fcntl.flock(lock, fcntl.LOCK_EX)
    idx = load_index()
    if mode == '--restore':
        idx.pop('_seen', None)
        for path, rec in sorted(idx.items()):
            bak = rec.get('backup')
            if bak and os.path.isfile(bak) and os.path.isfile(path):
                st = os.stat(path); tmp = path + '.mklrestore'
                shutil.copy2(bak, tmp); os.chown(tmp, st.st_uid, st.st_gid); os.replace(tmp, path)
                log('restored ' + path)
            if bak and os.path.isfile(bak):
                os.unlink(bak)
        save_index({}); return 0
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
        except (OSError, struct.error) as e:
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
            patch_file(path, todo, idx); counts['patched'] += 1; new_seen[path] = stamp(path) + ['already']
            log(f'patched {path} at ' + ' '.join(hex(fo) for fo in todo))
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
