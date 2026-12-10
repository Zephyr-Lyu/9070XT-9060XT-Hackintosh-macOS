#!/usr/bin/env python3
"""split-source.py — move whole line ranges of a source file into part files beside it.

    tools/dev/split-source.py FILE START END PART "what the part holds" [START END PART "..."]...

Each range START..END (1-based, inclusive; blank lines at its edges stay behind) goes to PART with a one-line
header, and `#include "PART"` takes its place. The compiler reads the same text in the same order, so the machine
code cannot change: prove it with tools/dev/same-sections.py on the object file built before and after.
Cut between complete top-level definitions; an #if must not be cut in half (checked).
"""
import os, re, sys


def main():
    if len(sys.argv) < 6 or (len(sys.argv) - 2) % 4:
        print(__doc__); return 2
    path, args = sys.argv[1], sys.argv[2:]
    lines = open(path, encoding="utf-8").read().split("\n")
    jobs = sorted(((int(args[i]), int(args[i + 1]), args[i + 2], args[i + 3]) for i in range(0, len(args), 4)), reverse=True)
    base = os.path.basename(path)
    for start, end, part, desc in jobs:
        while not lines[start - 1].strip(): start += 1
        while not lines[end - 1].strip(): end -= 1
        body = lines[start - 1:end]
        depth = 0
        for line in body:
            if re.match(r"\s*#\s*if", line): depth += 1
            if re.match(r"\s*#\s*endif", line): depth -= 1
            if depth < 0: sys.exit(f"{part}: the range holds an #endif without its #if")
        if depth: sys.exit(f"{part}: the range cuts an #if in half")
        dest = os.path.join(os.path.dirname(path), part)
        if os.path.exists(dest): sys.exit(f"{dest} exists")
        with open(dest, "w", encoding="utf-8") as fh:
            fh.write("\n".join([f"// {os.path.basename(part)} — part of {base}: {desc}"] + body) + "\n")
        lines[start - 1:end] = [f'#include "{part}"']
        print(f"{part}: {len(body)} lines")
    with open(path, "w", encoding="utf-8") as fh:
        fh.write("\n".join(lines))
    print(f"{base}: {len(lines) - 1} lines left")
    return 0


if __name__ == "__main__":
    sys.exit(main())
