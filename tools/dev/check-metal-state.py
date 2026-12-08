#!/usr/bin/env python3
"""check-metal-state.py — the Metal bundle is several source files that all include Navi48Internal.h.

A `static` variable in a file that every part includes would exist once per part: a part that only reads it would
never see what another part wrote. So state that header-level code declares must be one hidden global:

    #ifdef N48_SHARED                 /* inside the bundle: one copy, defined in a part */
    N48_SHARED extern int n48_state;
    #else
    static int n48_state;             /* a host test that includes the header alone */
    #endif

This check reads Navi48Internal.h and every file it includes and reports a file-scope `static` variable that is not
written that way (constants with an initialiser are fine: a copy per part is the same thing).

    tools/dev/check-metal-state.py        exit 1 with the list when something is found (used by `make lint`)
"""
import os, re, sys

D = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "metal", "navi48metal")
INC = re.compile(r'^#\s*(?:include|import)\s*"([^"]+)"', re.M)
PPIF = re.compile(r"#\s*(if|ifdef|ifndef)\b")


def strip(text):
    """comments and string contents blanked, line structure kept"""
    text = re.sub(r"/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m.group(0)), text, flags=re.S)
    text = re.sub(r'"(?:[^"\\\n]|\\.)*"', '""', text)
    return re.sub(r"//[^\n]*", "", text)


def variables(name, lines, first, last):
    """file-scope static variables in lines[first:last] that are not constants and not under the bundle's #else"""
    out, stack = [], []          # stack of [is the N48_SHARED conditional, in its #else branch]
    k = first
    while k < last:
        l = lines[k]
        if PPIF.match(l): stack.append([bool(re.match(r"#\s*ifdef\s+N48_SHARED\b", l)), False])
        elif re.match(r"#\s*else\b", l) and stack: stack[-1][1] = True
        elif re.match(r"#\s*endif\b", l) and stack: stack.pop()
        elif l.startswith("static ") and not (k and lines[k - 1].rstrip().endswith("\\")):
            stmt, j, depth = "", k, 0
            while j < last:                       # the statement, to its ';' or its function body
                stmt += lines[j] + " "; depth += lines[j].count("{") - lines[j].count("}")
                if depth == 0 and (lines[j].rstrip().endswith(";") or lines[j].rstrip().endswith("}")): break
                j += 1
            head = re.split(r"[={]", stmt, 1)[0]
            anon = re.match(r"static\s+(?:const\s+)?(?:struct|union)\s*\{", stmt)
            par = head.find("(")                    # `T name(` is a function, `T (*name)(` a variable
            is_fn = not anon and par > 0 and re.search(r"\w\s*$", head[:par]) and not re.match(r"\(\s*[*^]", head[par:])
            const = "=" in stmt and (re.match(r"static\s+const\b", stmt) or re.search(r"\*\s*const\s+\w+\s*(\[[^\]]*\]\s*)*=", stmt))
            fallback = any(s[0] and s[1] for s in stack)
            if not is_fn and not const and not fallback:
                out.append((name, k + 1, lines[k].strip()[:110]))
            k = j
        k += 1
    return out


def main():
    seen, found = set(), []
    def visit(name, section=None):
        path = os.path.join(D, name)
        if (name, section) in seen or not os.path.exists(path): return
        seen.add((name, section))
        raw = open(path, encoding="utf-8", errors="replace").read()
        lines = strip(raw).split("\n"); raw = raw.split("\n")
        first, last = 0, len(lines)
        # a two-pass include (#ifndef N48_X_DECLARED ... #else ... #endif): the header gets the first section only
        for i, l in enumerate(lines):
            if re.match(r"#\s*ifndef\s+N48_\w*DECLARED\b", l):
                depth = 0
                for j in range(i, len(lines)):
                    if PPIF.match(lines[j]): depth += 1
                    elif re.match(r"#\s*endif\b", lines[j]): depth -= 1
                    if depth == 1 and re.match(r"#\s*else\b", lines[j]): first, last = i + 1, j; break
                    if depth == 0: break
                break
        found.extend(variables(name, lines, first, last))
        for k in range(first, min(last, len(raw))):
            m = INC.match(raw[k]) if lines[k].startswith("#") else None
            if m: visit(m.group(1))
    visit("Navi48Internal.h")
    if found:
        print("state that every part of the Metal bundle would get its own copy of (see tools/dev/check-metal-state.py):")
        for name, line, text in found: print(f"  metal/navi48metal/{name}:{line}: {text}")
        return 1
    print(f"metal bundle: no per-part state in {len(seen)} header-level files")
    return 0


if __name__ == "__main__":
    sys.exit(main())
