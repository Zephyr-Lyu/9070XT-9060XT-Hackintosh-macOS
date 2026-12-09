#!/usr/bin/env python3
"""Raises the Mesa port's BO handle table from 4096 to 16384 entries in a libvulkan_radeon.dylib of the rc4k build (the one of the
Metal 227 bundle, BO-race patch already applied). No Mesa build tree exists on this Mac, so the library gets the same change as the
source (N48N_MAX_BOS in mesa/new-files/include/darwin/navi48_native_abi.h, used by ac_darwin_drm.c / ac_darwin_kext.c) as seven
immediate edits. struct acd_core ends in `struct amdgpu_bo *bos[N48N_MAX_BOS]` at offset 0x68 and is calloc'ed whole:
  acd core create     2ef452  mov  esi, 0x8068          -> 0x20068      (calloc size = 0x68 + 16384 * 8)
  acd_device_deinit   2ef91c  cmp  r15, 0x100d          -> 0x400d       (free loop: index 13 .. 13 + N)
  acd_ioctl (x3)      2efc97, 2efdd3, 2efe52  cmp ecx, 0xffe -> 0x3ffe  (bo_lookup: handle - 1 > N - 2 = not in the table)
  acd_kext_bo_create  2f163a  lea rdx, [rcx - 0x1000]   -> - 0x4000     ; 2f1641  cmp rdx, -0xfff -> -0x3fff
  acd_kext_bo_import  2f178a  lea rdx, [rcx - 0x1000]   -> - 0x4000     ; 2f1791  cmp rdx, -0xfff -> -0x3fff
Needs kernel >= 0.1.16 only for the larger table itself; on an older kernel (handles 1..4095) the patched library behaves as before.
usage: patch-radv-bo16k.py <in.dylib> <out.dylib>"""
import sys
src, dst = sys.argv[1], sys.argv[2]
b = bytearray(open(src, 'rb').read())
edits = (
    (0x2ef452, 'be68800000',     'be68000200'),
    (0x2ef91c, '4981ff0d100000', '4981ff0d400000'),
    (0x2efc97, '81f9fe0f0000',   '81f9fe3f0000'),
    (0x2efdd3, '81f9fe0f0000',   '81f9fe3f0000'),
    (0x2efe52, '81f9fe0f0000',   '81f9fe3f0000'),
    (0x2f163a, '488d9100f0ffff', '488d9100c0ffff'),
    (0x2f1641, '4881fa01f0ffff', '4881fa01c0ffff'),
    (0x2f178a, '488d9100f0ffff', '488d9100c0ffff'),
    (0x2f1791, '4881fa01f0ffff', '4881fa01c0ffff'),
)
for off, old, new in edits:
    old, new = bytes.fromhex(old), bytes.fromhex(new)
    if bytes(b[off:off + len(old)]) != old:
        raise SystemExit('not the expected library (offset %#x: %s)' % (off, bytes(b[off:off + len(old)]).hex()))
    b[off:off + len(new)] = new
open(dst, 'wb').write(b)
print('ok: %d edits' % len(edits))
