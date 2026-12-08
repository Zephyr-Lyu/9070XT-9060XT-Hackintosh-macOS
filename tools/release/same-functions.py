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


def functions(path, bodies=False):
    out = subprocess.run(["otool", "-tvV", binary(path)], check=True, capture_output=True, text=True).stdout
    funcs, name, body = {}, None, []
    for line in out.splitlines()[1:]:
        if line.endswith(":") and not line.startswith(("\t", " ", "0")):
            if name is not None:
                funcs[name] = body
            name, body = unlink(line[:-1]), []
            continue
        parts = line.split(None, 1)   # address, then the instruction
        if len(parts) == 2:
            body.append(DISP.sub("", NOTE.sub("", unlink(STAMP.sub('"<stamp>"', ADDR.sub("", parts[1]))))))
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
