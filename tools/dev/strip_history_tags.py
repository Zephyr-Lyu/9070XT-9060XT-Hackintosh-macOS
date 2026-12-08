#!/usr/bin/env python3
"""strip_history_tags.py — take the release-history tags out of // comments, never out of code.

  tools/dev/strip_history_tags.py [--apply] [--show N] FILE...

Rules, applied ONLY to the text of a // comment (a // that is not inside a string or character literal):
  1. a leading version tag: "build 0.0.540 (...) — ", "0.0.22: ", "Metal 165 (21 Nov 2026): ", "kernel 0.1.144: ",
     "0.0.20 / 0.0.21 (...): "  -> removed. A parenthetical right after the tag is kept when it says something
     other than a date / build / note reference (its date and note parts are dropped).
  2. "(an internal design note ...)" and "(D4-PRIME-FIXES.md ...)"-style references to documents that are not in the
     repository -> removed.
  3. "(0.0.385)", "(Metal 165)", "(build 0.0.540)" inline -> removed.
A comment-only line that is left empty is dropped when the next line is also a // comment (no blank "//" lines).
Proof that only comments changed: every changed file is checked, before writing, by stripping all comments from the
old and the new text and comparing the rest token for token (whitespace-insensitive). A file that fails is skipped.
"""
import re
import sys

VER = r"(?:(?:build|kernel|Metal|bundle build|Navi48Accel|Accel|RDNA4FB|FB|VADriver|plug-in)\s+)?(?:\d+\.\d+\.\d+|(?<=Metal )\d{2,3}|(?<=build )\d{1,3})"
VER = r"(?:(?:build|kernel|aux|bundle build|Navi48Accel|Accel|RDNA4FB|VADriver)\s+)?\d+\.\d+\.\d+|Metal\s+\d{2,3}|bundle build\s+\d{1,3}"
TAG = re.compile(r"^(\s*)(?:" + VER + r")(?:\s*(?:/|,|and|\+)\s*(?:" + VER + r"))*"
                 r"(?:\s*(?P<paren>\((?:[^()]|\([^()]*\))*\)))?"
                 r"\s*(?:[:—]|--|-(?=\s))\s*")
DATE = re.compile(r"\b\d{1,2} (?:Jan|Feb|Mar|Apr|May|Jun|Jul|Aug|Sep|Oct|Nov|Dec)[a-z]* \d{4}\b")
NOTE = re.compile(r"\s*\((?:an internal design note|D4-PRIME-FIXES\.md|PORTING\.md|MIB-A1-PATH\.md)[^()]*(?:\([^()]*\)[^()]*)*\)")
NOTE_BARE = re.compile(r"\ban internal design note(?:'s)?\b[^,;:.)]*[,;]?\s*")
INLINE_VER = re.compile(r"\s*\((?:build |Metal |kernel )?(?:\d+\.\d+\.\d+|(?<=Metal )\d{2,3})\)")
INLINE_VER = re.compile(r"\s*\((?:(?:build|kernel)\s+)?\d+\.\d+\.\d+\)|\s*\(Metal\s+\d{2,3}\)")
ONLY_TAG = re.compile(r"^\s*(?:" + VER + r")(?:\s*(?:/|,|and|\+)\s*(?:" + VER + r"))*(?:\s*\((?:[^()]|\([^()]*\))*\))?\s*$")
NOTE_CLAUSE = re.compile(r"[,;]\s*an internal design note\b[^()]*?(?=\))")
NOTE_SENTENCE = re.compile(r"\s*Design: an internal design note\.")
MEANINGLESS = re.compile(r"^[\s,;:()\-–—]*(?:(?:reviewer|review|G\d+ review \w+|C\d+ finding \w+|M\d+|notes? [\d ,a-z()]+|item[s]? [\d\- ,]+|step \d+|PLAN step \d+)[\s,;:]*)*$", re.I)


def comment_start(line):
    """Index of a // that starts a comment, or -1. Tracks "..." and '...' with escapes."""
    i, n, q = 0, len(line), None
    while i < n:
        c = line[i]
        if q:
            if c == "\\":
                i += 2
                continue
            if c == q:
                q = None
        else:
            if c in "\"'":
                q = c
            elif c == "/" and i + 1 < n:
                if line[i + 1] == "/":
                    return i
                if line[i + 1] == "*":
                    return -2   # a /* on this line: leave the line alone
        i += 1
    return -1


def clean_paren(p):
    inner = p[1:-1]
    inner = DATE.sub("", inner)
    inner = NOTE_BARE.sub("", inner)
    inner = re.sub(r"\s*[,;]\s*(?=[,;)]|$)", "", inner).strip(" ,;")
    if not inner or MEANINGLESS.match(inner):
        return ""
    return "(" + inner + ")"


def clean_comment(text):
    """text = what follows the // (may start with / for ///)."""
    lead = re.match(r"^/*!?<?\s?", text).group(0)
    body = text[len(lead):]
    m = TAG.match(body)
    if m:
        rest = body[m.end():]
        par = clean_paren(m.group("paren")) if m.group("paren") else ""
        body = (par + " " + rest).strip() if par else rest
        if body and body[0].islower() and not re.match(r"^[a-z_0-9]+\(|^[a-z]+[A-Z_]|^`", body):
            body = body[0].upper() + body[1:]
    mo = ONLY_TAG.match(body)
    if mo:   # the whole comment was a version tag: keep what its parenthetical says, if anything, else drop it
        par = re.search(r"\((?:[^()]|\([^()]*\))*\)\s*$", body)
        kept = clean_paren(par.group(0))[1:-1] if par else ""
        return lead + kept if kept else None
    body = NOTE.sub("", body)
    body = NOTE_CLAUSE.sub("", body)
    body = NOTE_SENTENCE.sub("", body)
    body = INLINE_VER.sub("", body)
    return lead + body.rstrip()


def strip_all_comments(src):
    out, i, n, q = [], 0, len(src), None
    while i < n:
        c = src[i]
        if q:
            out.append(c)
            if c == "\\" and i + 1 < n:
                out.append(src[i + 1]); i += 2; continue
            if c == q or c == "\n":
                q = None
            i += 1
            continue
        if c in "\"'":
            q = c; out.append(c); i += 1; continue
        if src.startswith("//", i):
            j = src.find("\n", i)
            # a // comment that ends in a backslash continues on the next line
            while j != -1 and src[j - 1] == "\\":
                j = src.find("\n", j + 1)
            i = n if j == -1 else j
            out.append(" ")
            continue
        if src.startswith("/*", i):
            j = src.find("*/", i + 2)
            i = n if j == -1 else j + 2
            out.append(" ")
            continue
        out.append(c); i += 1
    return re.sub(r"\s+", " ", "".join(out)).strip()


def process(path):
    src = open(path, encoding="utf-8", errors="surrogateescape").read()
    lines = src.split("\n")
    new, changed = [], 0
    for k, line in enumerate(lines):
        p = comment_start(line)
        if p < 0 or line.rstrip().endswith("\\"):
            new.append(line); continue
        head, text = line[:p + 2], line[p + 2:]
        t2 = clean_comment(text)
        if t2 is None:   # drop the whole // comment
            if line[:p].strip() == "":
                if k + 1 < len(lines) and lines[k + 1].lstrip().startswith("//") or True:
                    continue
            new.append(line[:p].rstrip()); continue
        if t2 == text.rstrip() and t2 == text:
            new.append(line); continue
        nl = head + (" " + t2.lstrip() if t2.strip() and not t2.startswith((" ", "/", "!", "<")) else t2)
        nl = nl.rstrip()
        if nl != line:
            changed += 1
        only_comment = line[:p].strip() == ""
        if only_comment and nl.strip() == "//" and k + 1 < len(lines) and lines[k + 1].lstrip().startswith("//"):
            continue   # an empty comment line before more comment: dropped
        new.append(nl)
    out = "\n".join(new)
    if out == src:
        return 0, None
    if strip_all_comments(src) != strip_all_comments(out):
        return -1, None
    return changed, out


def main(argv):
    apply = "--apply" in argv
    show = 0
    if "--show" in argv:
        show = int(argv[argv.index("--show") + 1])
    files = [a for a in argv if not a.startswith("--") and not a.isdigit()]
    total, bad = 0, []
    shown = 0
    for f in files:
        n, out = process(f)
        if n < 0:
            bad.append(f); continue
        if not n:
            continue
        total += n
        if show and shown < show:
            import difflib
            a = open(f, encoding="utf-8", errors="surrogateescape").read().split("\n")
            for d in difflib.unified_diff(a, out.split("\n"), lineterm="", n=0):
                if d.startswith(("-", "+")) and not d.startswith(("---", "+++")) and shown < show:
                    print(d[:170]); shown += 1
        if apply:
            open(f, "w", encoding="utf-8", errors="surrogateescape").write(out)
    print(f"{total} comment line(s) changed in {len(files)} file(s); skipped (code would change): {len(bad)}", file=sys.stderr)
    for b in bad:
        print("  skipped " + b, file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
