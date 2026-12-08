#!/usr/bin/env python3
"""same-functions.py A B : compare two builds of a driver function by function.

same-code.sh says whether the whole __text section is the same. When code moves between source files (a split into
several translation units) the order of functions and the addresses change, so the whole-section check fails even when
every function is unchanged. This tool disassembles both binaries (otool -tvV), cuts the listing at each symbol label,
takes the addresses out, and compares the functions by name.

  tools/release/same-functions.py old/Navi48Bringup.kext new/Navi48Bringup.kext

Prints how many functions are identical, and lists those only in A, only in B, or different. Exit 0 when every function
is in both and identical, 1 otherwise. --allow NAME (repeatable) accepts a difference in that function (for example a
function that the split made non-static on purpose).
"""
import argparse
import hashlib
import os
import plistlib
import re
import subprocess
import sys

ADDR = re.compile(r"0x[0-9a-f]+")
# __TIME__ / __DATE__ strings that a build embeds: the same source built a minute later differs only there
STAMP = re.compile(r'"(?:\d\d:\d\d:\d\d|[A-Z][a-z]{2} +\d{1,2} \d{4})"')
# A split into several translation units turns file-static names into shared ones: the symbol loses its
# internal-linkage mark (__ZL8gBringup -> _gBringup, __ZL12fc_lock_getv -> __Z12fc_lock_getv) and the
# disassembler's "## name" note may come and go. The instruction is the same, so both spellings compare equal.
LOCAL = re.compile(r"__ZL(\d+)(\w+)")
NOTE = re.compile(r"\s*## .*$")
# otool names a register displacement after any symbol whose address happens to equal it ("sym(%rbx)"); with the
# addresses moved, that name is noise. A rip-relative operand is a real reference and keeps its name.
DISP = re.compile(r"[\w$.]+(?=\(%r(?!ip\)))")
# The compiler numbers local data per translation unit ("_useHeap:.once_.3065", l_.str.12, _OBJC_SELECTOR_REFERENCES_.35).
# After a split the numbers change although the data is the same; where the disassembler says what the operand is
# (a selector, a string, a class), that is what gets compared, and the number is dropped.
KEEP = re.compile(r"## (Objc cfstring ref: |Objc class ref: |literal pool for: )(.*)$")
RIP = re.compile(r"(?<![\w$.])(0x[0-9a-f]+)\(%rip\)")
NUMBERED = re.compile(r"(?<![0-9a-fx$-])(?<!cold)\.\d+(?=\W|$)")


def unlink(text):
    def one(m):
        n, rest = int(m.group(1)), m.group(2)
        return "_" + rest if len(rest) == n else "__Z" + m.group(1) + rest
    return LOCAL.sub(one, text)


def binary(path):
    if os.path.isdir(path):
        with open(os.path.join(path, "Contents", "Info.plist"), "rb") as f:
            name = plistlib.load(f)["CFBundleExecutable"]
        return os.path.join(path, "Contents", "MacOS", name)
    return path


def selectors(path):
    """address of every Objective-C selector reference -> the selector (empty for a binary without them)"""
    out = subprocess.run(["otool", "-l", path], check=True, capture_output=True, text=True).stdout
    segs = [(int(a, 16), int(z, 16), int(o)) for a, z, o in re.findall(r"cmd LC_SEGMENT_64.*?vmaddr (0x[0-9a-f]+)\s+vmsize (0x[0-9a-f]+)\s+fileoff (\d+)", out, flags=re.S)]
    m = re.search(r"sectname __objc_selrefs.*?addr (0x[0-9a-f]+)\s+size (0x[0-9a-f]+)\s+offset (\d+)", out, flags=re.S)
    if not m:
        return {}
    addr, size, off = int(m.group(1), 16), int(m.group(2), 16), int(m.group(3))
    with open(path, "rb") as f:
        data = f.read()
    refs = {}
    for k in range(0, size, 8):
        v = int.from_bytes(data[off + k:off + k + 8], "little")
        v &= 0xFFFFFFFFF if v >> 36 else 0xFFFFFFFFFFFFFFFF      # a chained fixup keeps the target in its low 36 bits
        for a, z, o in segs:
            if a <= v < a + z:
                at = o + v - a
                refs[addr + k] = data[at:data.index(b"\0", at)].decode("utf-8", "replace")
    return refs


def functions(path, bodies=False):
    path = binary(path)
    sel = selectors(path)
    lines = subprocess.run(["otool", "-tvV", path], check=True, capture_output=True, text=True).stdout.splitlines()[1:]
    if sel:    # a selector is loaded by address: put its name there, so that the name is what gets compared
        nxt = None
        for k in range(len(lines) - 1, -1, -1):
            parts = lines[k].split(None, 1)
            if len(parts) == 2 and re.fullmatch(r"[0-9a-f]{16}", parts[0]):
                m = RIP.search(parts[1]) if nxt is not None else None
                if m and nxt + int(m.group(1), 16) in sel:
                    lines[k] = parts[0] + "\t" + parts[1][:m.start()] + "<selector " + sel[nxt + int(m.group(1), 16)] + ">(%rip)" + parts[1][m.end():]
                nxt = int(parts[0], 16)
    funcs, name, body = {}, None, []
    for line in lines:
        if line.endswith(":") and not line.startswith(("\t", " ", "0")):
            if name is not None:
                funcs[name] = body
            name, body = NUMBERED.sub("", unlink(line[:-1])), []
            continue
        parts = line.split(None, 1)   # address, then the instruction
        if len(parts) == 2:
            ins = unlink(STAMP.sub('"<stamp>"', ADDR.sub("", parts[1])))
            what = KEEP.search(ins)
            ins = NUMBERED.sub("", DISP.sub("", NOTE.sub("", ins)))
            if what:   # the operand's label is a per-file number: compare what it refers to
                ins = re.sub(r"[\w$.]+\(%rip\)", "<" + what.group(1).rstrip(": ") + ">(%rip)", ins) + "  ## " + what.group(2)
            body.append(ins)
    if name is not None:
        funcs[name] = body
    # local labels that the compiler numbers per translation unit (ltmp0, l_.str...) are not functions
    funcs = {n: b for n, b in funcs.items() if not n.startswith(("ltmp", "l_"))}
    if bodies:
        return funcs
    return {n: hashlib.sha256("\n".join(b).encode()).hexdigest() for n, b in funcs.items()}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("a")
    ap.add_argument("b")
    ap.add_argument("--allow", action="append", default=[], help="function whose difference is expected")
    ap.add_argument("-v", action="store_true", help="list every difference, not only the first 40")
    ap.add_argument("--show", metavar="NAME", help="print the address-free diff of one function and exit")
    o = ap.parse_args()
    if o.show:
        import difflib
        ba, bb = functions(o.a, True).get(o.show, []), functions(o.b, True).get(o.show, [])
        sys.stdout.writelines(l + "\n" for l in difflib.unified_diff(ba, bb, "A", "B", lineterm="", n=2))
        return 0 if ba == bb else 1
    fa, fb = functions(o.a), functions(o.b)
    only_a = sorted(set(fa) - set(fb))
    only_b = sorted(set(fb) - set(fa))
    diff = sorted(n for n in set(fa) & set(fb) if fa[n] != fb[n] and n not in o.allow)
    same = sum(1 for n in set(fa) & set(fb) if fa[n] == fb[n])
    print(f"functions: A {len(fa)}, B {len(fb)}, identical {same}")
    lim = None if o.v else 40
    for title, items in (("only in A", only_a), ("only in B", only_b), ("different", diff)):
        if items:
            print(f"{title}: {len(items)}")
            for n in items[:lim]:
                print("  " + n)
    ok = not only_a and not only_b and not diff
    print("SAME FUNCTIONS" if ok else "FUNCTIONS DIFFER")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
