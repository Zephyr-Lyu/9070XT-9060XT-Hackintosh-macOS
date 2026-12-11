#!/usr/bin/env python3
"""A kernel extension whose source changed since the last release tag must carry another version number.

Without this, two different builds say the same version: 0.1.6 was published with kernel 0.1.161 / RDNA4FB 0.0.62, pull requests
#8 and #9 then changed both drivers on main, and a build of main still said 0.1.161 / 0.0.62.

  tools/release/check-versions.py            compare the working tree with the newest tag reachable from HEAD
  tools/release/check-versions.py --require  fail (not skip) when no tag can be seen, e.g. in a shallow CI checkout

`make lint` runs it. Exit 0: every changed component has a new version (or nothing changed). Exit 1: a version must be raised.
"""
import plistlib, subprocess, sys

# component: (folder whose change counts, its Info.plist). Tests and documents inside the folder do not count.
COMPONENTS = {
    'Navi48Bringup.kext': ('kernel/navi48-bringup/src', 'kernel/navi48-bringup/Info.plist'),
    'RDNA4FB.kext': ('framebuffer/rdna4fb/src', 'framebuffer/rdna4fb/Info.plist'),
    'Navi48Accel.kext': ('accel/navi48accel/src', 'accel/navi48accel/Info.plist'),
}

def git(*args):
    return subprocess.run(('git',) + args, capture_output=True)

def versions(data):
    p = plistlib.loads(data)
    return p.get('CFBundleVersion'), p.get('CFBundleShortVersionString')

def main():
    require = '--require' in sys.argv[1:]
    tag = git('describe', '--tags', '--abbrev=0')
    if tag.returncode != 0:
        print('check-versions: no release tag is visible from here' + (': failing (--require)' if require else ': skipped'))
        return 1 if require else 0
    tag = tag.stdout.decode().strip()
    bad = 0
    for name, (src, plist) in COMPONENTS.items():
        now = versions(open(plist, 'rb').read())
        if now[0] != now[1]:
            print(f'check-versions: {plist}: CFBundleVersion {now[0]} and CFBundleShortVersionString {now[1]} differ'); bad += 1
        old = git('show', f'{tag}:{plist}')
        if old.returncode != 0:
            continue                                   # the component did not exist at the tag
        changed = git('diff', '--quiet', tag, '--', src).returncode != 0
        if changed and versions(old.stdout) == now:
            print(f'check-versions: {name}: {src} changed since {tag} but {plist} still says {now[0]}: raise the version'); bad += 1
    if not bad:
        print(f'check-versions: versions agree with the changes since {tag}')
    return 1 if bad else 0

if __name__ == '__main__':
    sys.exit(main())
