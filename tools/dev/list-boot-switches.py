#!/usr/bin/env python3
"""list-boot-switches.py — write docs/BOOT-SWITCHES.md: every boot-argument and NVRAM variable the drivers know
(names `navi48-*`, `rdna4-*` and `navi48bringup` in the driver sources), with how it is read, its built-in default,
the files that read it and the user document that explains it.

    tools/dev/list-boot-switches.py          rewrite the document
    tools/dev/list-boot-switches.py --check  exit 1 if the document is out of date (used by `make lint`)

The file switches under /private/tmp have their own list: tools/dev/list-switches.py -> docs/DEBUG-SWITCHES.md.
"""
import os, re, subprocess, sys
from collections import defaultdict

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DOC = os.path.join(ROOT, "docs", "BOOT-SWITCHES.md")
DRIVERS = ("kernel/", "framebuffer/", "accel/")                  # the code that reads the switches
SKIP = re.compile(r"(^|/)(tests?|vendor|third_party|build)/|^archive/")
SRC = re.compile(r"\.(c|cc|cpp|h|hpp|inc|m|mm)$")
OTHER_SRC = re.compile(r"\.(c|cc|cpp|h|hpp|inc|m|mm|py|sh|zsh|swift|plist|bootargs|txt)$")
LITERAL = re.compile(r'"((?:navi48|rdna4)-[a-z0-9]+(?:-[a-z0-9]+)*|navi48bringup)"')
CALL = re.compile(r'([A-Za-z_][A-Za-z_0-9]*)\s*\(\s*"((?:navi48|rdna4)-[a-z0-9]+(?:-[a-z0-9]+)*|navi48bringup)"')
DEFAULT = re.compile(r'\{\s*"([a-z0-9-]+)"\s*,\s*(\d+)\s*\}')
BOOT_ARG = {"PE_parse_boot_argn", "bootArgU32", "n48_boot_arg"}
NVRAM = {"nb_nvram_u32", "navi48_nvram_u32", "nb_switch_on", "nb_nvram_read", "nb_nvram_text", "navi48_nvram_text",
         "n48_nvram_present", "n48_nvram_decimal", "rdna4_nvram_decimal", "rdna4_nvram_present",
         "copyProperty", "getProperty", "setProperty", "removeProperty"}
ON_UNLESS_ZERO = {"nb_switch_on"}
# the user documents, in the order a reader is sent to them
USER_DOCS = (("docs/SETTINGS.md", "Settings"), ("docs/KNOWN_ISSUES.md", "Known issues"), ("docs/INSTALL.md", "Install"))
DEFAULTS_FILE = "kernel/navi48-bringup/src/amd/n48_bootarg_defaults.h"


def tracked():
    return subprocess.run(["git", "-C", ROOT, "ls-files"], capture_output=True, text=True, check=True).stdout.split()


def read(path):
    try:
        return open(os.path.join(ROOT, path), encoding="utf-8", errors="replace").read()
    except OSError:
        return ""


def component(path):
    parts = path.split("/")
    return "/".join(parts[:2]) if len(parts) > 2 else parts[0]


def collect():
    files = tracked()
    readers = defaultdict(set)      # name -> driver files that hold the name
    kinds = defaultdict(set)        # name -> {"boot-arg", "NVRAM"}
    on_unless_zero = set()
    for f in files:
        if not f.startswith(DRIVERS) or SKIP.search(f) or not SRC.search(f):
            continue
        text = read(f)
        for m in LITERAL.finditer(text):
            readers[m.group(1)].add(f)
        for m in CALL.finditer(text):
            fn, name = m.group(1), m.group(2)
            if fn in BOOT_ARG:
                kinds[name].add("boot-arg")
            elif fn in NVRAM:
                kinds[name].add("NVRAM")
            if fn in ON_UNLESS_ZERO:
                on_unless_zero.add(name)
    defaults = {m.group(1): m.group(2) for m in DEFAULT.finditer(read(DEFAULTS_FILE))}
    for name in defaults:
        if name in readers:
            kinds[name].add("boot-arg")
    elsewhere = defaultdict(set)    # name -> components outside the drivers that name it (installer, services, tools)
    for f in files:
        if f.startswith(DRIVERS) or f.startswith(("docs/", "archive/")) or SKIP.search(f) or not OTHER_SRC.search(f):
            continue
        if f.endswith(".md") or f == "tools/dev/list-boot-switches.py":
            continue
        text = read(f)
        for name in readers:
            if name in text and re.search(r"(?<![a-z0-9-])" + re.escape(name) + r"(?![a-z0-9-])", text):
                elsewhere[name].add(component(f))
    documented = {}
    doc_text = {path: read(path) for path, _ in USER_DOCS}
    for name in readers:
        pat = re.compile(r"(?<![a-z0-9-])" + re.escape(name) + r"(?![a-z0-9-])")
        documented[name] = [label for path, label in USER_DOCS if pat.search(doc_text[path])]
    return readers, kinds, on_unless_zero, defaults, elsewhere, documented


def row(name, readers, kinds, on_unless_zero, defaults, elsewhere):
    files = sorted(readers[name])
    kind = " + ".join(sorted(kinds[name])) if kinds[name] else "other use"
    if name in defaults:
        default = defaults[name]
    elif name in on_unless_zero:
        default = "on unless 0"
    else:
        default = ""
    shown = ", ".join(f"`{f}`" for f in files[:2]) + (f" (+{len(files) - 2})" if len(files) > 2 else "")
    also = ", ".join(sorted(elsewhere[name])) if name in elsewhere else ""
    return f"| `{name}` | {kind} | {default} | {shown} | {also} |"


def render(data):
    readers, kinds, on_unless_zero, defaults, elsewhere, documented = data
    groups = {"settings": [], "notes": [], "developer": []}
    for name in sorted(readers):
        labels = documented[name]
        groups["settings" if "Settings" in labels else "notes" if labels else "developer"].append(name)
    head = ["| Name | Read as | Built-in default | Read by | Also named in |", "|---|---|---|---|---|"]
    out = [
        "# Boot-arguments and NVRAM switches",
        "",
        "<!-- generated by tools/dev/list-boot-switches.py; do not edit by hand -->",
        "",
        "Every `navi48-*` / `rdna4-*` name the kernel driver, the display driver and the accelerator know. A name is read as a",
        "**boot-arg** (OpenCore `boot-args`), as an **NVRAM** variable (`sudo nvram name=value`, read at the next start-up) or as both.",
        "\"Built-in default\" is the value the driver takes on an RX 9070 / 9070 XT when the boot-arg is absent",
        "(`n48_bootarg_defaults.h`); \"on unless 0\" is a switch that is on until it is set to 0. An empty default means off / not set.",
        "\"Also named in\" lists the installer, services and tools that set or show the name.",
        "",
        "The meaning of a name is in the user document its group points to, or in the source next to the name. The third group is",
        "for development: those names are not settings, and a name can go when the experiment it guarded is finished",
        "(see [CONTRIBUTING.md](../CONTRIBUTING.md), \"Switches\"). The file switches under `/private/tmp` are in",
        "[DEBUG-SWITCHES.md](DEBUG-SWITCHES.md).",
        "",
        f"{len(readers)} names: {len(groups['settings'])} settings, {len(groups['notes'])} named in the notes, "
        f"{len(groups['developer'])} for development.",
        "",
        f"## Settings ({len(groups['settings'])}): explained in [SETTINGS.md](SETTINGS.md)",
        "",
        *head,
        *[row(n, readers, kinds, on_unless_zero, defaults, elsewhere) for n in groups["settings"]],
        "",
        f"## Named in the notes ({len(groups['notes'])}): [KNOWN_ISSUES.md](KNOWN_ISSUES.md), [INSTALL.md](INSTALL.md)",
        "",
        *head,
        *[row(n, readers, kinds, on_unless_zero, defaults, elsewhere) for n in groups["notes"]],
        "",
        f"## Development ({len(groups['developer'])}): no user document",
        "",
        *head,
        *[row(n, readers, kinds, on_unless_zero, defaults, elsewhere) for n in groups["developer"]],
    ]
    return "\n".join(out) + "\n"


def main():
    text = render(collect())
    if "--check" in sys.argv:
        old = open(DOC, encoding="utf-8").read() if os.path.exists(DOC) else ""
        if old != text:
            print("docs/BOOT-SWITCHES.md is out of date: run tools/dev/list-boot-switches.py")
            return 1
        return 0
    with open(DOC, "w", encoding="utf-8") as fh:
        fh.write(text)
    print(f"wrote {os.path.relpath(DOC, ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
