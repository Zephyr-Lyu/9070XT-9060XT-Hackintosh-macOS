#!/usr/bin/env python3
"""check-source-size.py — keep hand-written source files readable: none may pass LIMIT lines.

    tools/dev/check-source-size.py          list the files over the limit and their ceilings
    tools/dev/check-source-size.py --check  exit 1 when a file passes the limit or its ceiling (used by `make lint`)

The files in KNOWN were over the limit when the check was added (10 Dec 2026). Each may stay up to its ceiling and
must not grow past it: new code goes into a new file, or a part moves out with tools/dev/split-source.py (the
machine code stays the same: tools/dev/same-sections.py). When a file comes under the limit, take it off the list.
Firmware images, vendor code, generated tables and tests are not counted.
"""
import os, re, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
LIMIT = 3000
FOLDERS = ("kernel/navi48-bringup/src/", "kernel/xlat12/", "kernel/dcn41/", "framebuffer/rdna4fb/src/", "accel/navi48accel/src/",
           "metal/navi48metal/", "video/va-bridge/src/", "services/", "installer/")
SRC = re.compile(r"\.(c|cc|cpp|h|hpp|inc|m|mm|py|sh)$")
SKIP = re.compile(r"/(tests?|vendor|fw|build)/")
KNOWN = {                                                        # file: the most lines it may have
    "kernel/xlat12/xlat12_ib.c": 5600,
    "kernel/navi48-bringup/src/apple/ahh_armed_path.inc": 4800,
    "kernel/navi48-bringup/src/amd/native_s1c.cpp": 4600,
    "framebuffer/rdna4fb/src/framebuffer.cpp": 4200,
    "kernel/navi48-bringup/src/apple/ahh_gfx_neuter.inc": 4100,
    "kernel/navi48-bringup/src/apple/ahh_frame_gates.inc": 4100,
    "kernel/navi48-bringup/src/Navi48BringupScanout.cpp": 3900,
    "kernel/navi48-bringup/src/apple/ahh_census_lut.inc": 3300,
    "kernel/navi48-bringup/src/apple/ahh_renderxlat.inc": 3200,
    "kernel/navi48-bringup/src/apple/DisplayPipeGuard.cpp": 3200,
    "kernel/navi48-bringup/src/amd/cp_v12_0.cpp": 3100,
    "kernel/navi48-bringup/src/apple/ahh_ringib_sdma_wrapper.inc": 3100,
}


def sizes():
    files = subprocess.run(["git", "-C", ROOT, "ls-files", "-c", "-o", "--exclude-standard"], capture_output=True, text=True, check=True).stdout.split("\n")
    out = {}
    for f in sorted(set(files)):
        if not f.startswith(FOLDERS) or not SRC.search(f) or SKIP.search(f):
            continue
        try:
            with open(os.path.join(ROOT, f), "rb") as fh:
                out[f] = fh.read().count(b"\n")
        except OSError:
            pass
    return out


def main():
    size, bad = sizes(), []
    for f, n in sorted(size.items(), key=lambda kv: -kv[1]):
        if n <= LIMIT:
            continue
        ceiling = KNOWN.get(f)
        if ceiling is None:
            bad.append(f"{f}: {n} lines, over the limit of {LIMIT}: move a part into its own file (tools/dev/split-source.py)")
        elif n > ceiling:
            bad.append(f"{f}: {n} lines, over its ceiling of {ceiling}: put the new code in its own file, or move a part out")
        elif "--check" not in sys.argv:
            print(f"{n:6d} of {ceiling}  {f}")
    for f in KNOWN:
        if size.get(f, 0) <= LIMIT and "--check" not in sys.argv:
            print(f"{f} is under the limit now: take it off the KNOWN list")
    for line in bad:
        print(line)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
