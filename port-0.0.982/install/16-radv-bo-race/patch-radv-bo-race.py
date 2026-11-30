#!/usr/bin/env python3
"""Applies the BO-handle race fix to a libvulkan_radeon.dylib of the rc4k build (the unsigned one of a Metal input bundle).
No Mesa build tree exists on this Mac, so the shipped library gets the same change as the source
(mesa/new-files/src/amd/common/darwin/ac_darwin_drm.c, 22 Nov 2026) as two one-byte edits:
  acd_bo_alloc +289 and acd_create_bo_from_user_mem +236:  74 xx (je store)  ->  EB xx (jmp store)
so a handle the kernel hands out again always replaces Mesa's table entry instead of failing as "kext returned BO handle twice".
usage: patch-radv-bo-race.py <in.dylib> <out.dylib>     Test: lol-test/borace/Resolve <dylib> 6 2000 32"""
import sys
src, dst = sys.argv[1], sys.argv[2]
b = bytearray(open(src, 'rb').read())
for off, old, ctx in ((0x2f0471, b'\x74\x33', b'\x48\x83\x7c\xc7\x68\x00'), (0x2f07dc, b'\x74\x43', b'\x48\x83\x7c\xcf\x68\x00')):
    if bytes(b[off - 6:off]) != ctx or bytes(b[off:off + 2]) not in (old, b'\xeb' + old[1:]):
        raise SystemExit('not the expected library (offset %#x)' % off)
    b[off] = 0xEB
open(dst, 'wb').write(b)
print('ok')
