#!/usr/bin/env python3
"""Reject oversized real kernel frames in the nested owned-clock path.

Uses compiler .su files, not host unit-test stack sizes. This bounds the four
simultaneously live driver frames; it does not model kernel/interrupt stacks or
prove hardware behavior. Leave the remaining kernel stack for callees and IOKit.
"""
from pathlib import Path
import json
import sys

CORE = {
    'diagnostic': '20ownedClockDiagnostic',
    'reservation': '23DisplayClockReservation7refresh',
    'dal': '25dal_display_clock_refresh',
    'smu': '32smu_display_clock_refresh_locked',
}
CORE_LIMIT = 4096
FRAME_LIMIT = 2048


def check(build):
    found = {name: [] for name in CORE}
    for path in sorted(build.rglob('*.su')):
        for line in path.read_text().splitlines():
            for name, needle in CORE.items():
                if needle in line:
                    location, size, kind = line.rsplit('\t', 2)
                    found[name].append(dict(bytes=int(size), kind=kind, location=location))
    errors = []
    frames = {}
    for name, rows in found.items():
        if len(rows) != 1:
            errors.append(f'{name}: expected one compiler record, found {len(rows)}')
            continue
        frames[name] = rows[0]
        if rows[0]['kind'] != 'static':
            errors.append(name + ': dynamic or unbounded stack')
        # .su excludes the return address on this x86_64 build.
        if rows[0]['bytes'] + 8 > FRAME_LIMIT:
            errors.append(name + ': frame exceeds 2048 bytes including return address')
    total = sum(row['bytes'] + 8 for row in frames.values())
    if total > CORE_LIMIT:
        errors.append('nested owned-clock frames exceed 4096 bytes')
    return dict(status='failed' if errors else 'passed', frames=frames,
                nested_bytes_including_returns=total, limit=CORE_LIMIT,
                errors=errors, hardware_verified=False)


if __name__ == '__main__':
    if len(sys.argv) != 2:
        raise SystemExit('usage: check-owned-clock-stack.py BUILD_DIRECTORY')
    result = check(Path(sys.argv[1]))
    print(json.dumps(result, indent=2))
    raise SystemExit(1 if result['errors'] else 0)
