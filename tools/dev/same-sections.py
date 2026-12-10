#!/usr/bin/env python3
"""same-sections.py — are two Mach-O files (object files or driver binaries) the same in everything that runs?

    tools/dev/same-sections.py A B [-v]

Compares every section's bytes and relocation entries, leaving out the debug data (__DWARF) and __LINKEDIT, which
differ between any two builds. Use it after a change that must not alter the code (moving text into a part file,
renaming a local, a comment): build before and after and compare the object files and the linked binary.
Stricter than tools/release/same-code.sh, which reads the disassembly with every number taken out.
Exit 0 when all sections are identical, 1 when not.
"""
import hashlib, struct, sys

ZEROFILL = (1, 12, 18)          # S_ZEROFILL, S_GB_ZEROFILL, S_THREAD_LOCAL_ZEROFILL: no bytes in the file


def sections(path):
    data = open(path, "rb").read()
    magic, = struct.unpack_from("<I", data, 0)
    if magic != 0xfeedfacf:
        sys.exit(f"{path}: not a 64-bit Mach-O file")
    ncmds, = struct.unpack_from("<I", data, 16)
    off, out = 32, {}
    for _ in range(ncmds):
        cmd, size = struct.unpack_from("<II", data, off)
        if cmd == 0x19:                                    # LC_SEGMENT_64
            nsects, = struct.unpack_from("<I", data, off + 64)
            p = off + 72
            for _ in range(nsects):
                sect = data[p:p + 16].rstrip(b"\0").decode()
                seg = data[p + 16:p + 32].rstrip(b"\0").decode()
                _addr, sz, foff, _align, reloff, nreloc, flags = struct.unpack_from("<QQIIIII", data, p + 32)
                body = b"" if (flags & 0xff) in ZEROFILL else data[foff:foff + sz]
                rel = data[reloff:reloff + 8 * nreloc] if nreloc else b""
                out[f"{seg},{sect}"] = (sz, hashlib.sha256(body).hexdigest()[:16], nreloc, hashlib.sha256(rel).hexdigest()[:16])
                p += 80
        off += size
    return out


def main():
    paths = [a for a in sys.argv[1:] if not a.startswith("-")]
    if len(paths) != 2:
        print(__doc__); return 2
    a, b = sections(paths[0]), sections(paths[1])
    same, shown = True, 0
    for key in sorted(set(a) | set(b)):
        if key.startswith(("__DWARF", "__LINKEDIT")):
            continue
        ok = a.get(key) == b.get(key)
        same &= ok; shown += 1
        if not ok or "-v" in sys.argv:
            print("same   " if ok else "DIFFERS", key, a.get(key), b.get(key))
    print(f"{shown} sections compared (debug data left out):", "ALL IDENTICAL, bytes and relocations" if same else "DIFFERENCES")
    return 0 if same else 1


if __name__ == "__main__":
    sys.exit(main())
