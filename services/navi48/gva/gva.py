#!/usr/local/navi48/python/bin/python3
"""roadmap-4k160 vt1: card tool for accel action 112 `gva` (root). Registry properties only (no hardware IO).
Usage: gva.py status | publish | remove
  publish = Navi48Accelerator gets IOGVACodec=AMDVCN2, IODVDBundleName=Navi48VADriver, IOVARendererID=0x01020002 (needs NVRAM navi48-gva=1
  on this boot); remove = takes the three away again (always allowed)."""
import ctypes as c, json, sys
RC = ['OK', 'switch-off (navi48-gva=1 not latched this boot)', 'argument', 'no Navi48Accelerator']
OPS = {'status': 0, 'publish': 1, 'remove': 2}
def call(op):
    io = c.CDLL('/System/Library/Frameworks/IOKit.framework/IOKit'); lib = c.CDLL('/usr/lib/libSystem.B.dylib')
    io.IOServiceMatching.argtypes = [c.c_char_p]; io.IOServiceMatching.restype = c.c_void_p
    io.IOServiceGetMatchingService.argtypes = [c.c_uint, c.c_void_p]; io.IOServiceGetMatchingService.restype = c.c_uint
    io.IOServiceOpen.argtypes = [c.c_uint, c.c_uint, c.c_uint, c.POINTER(c.c_uint)]; io.IOServiceOpen.restype = c.c_int
    io.IOConnectCallScalarMethod.argtypes = [c.c_uint, c.c_uint, c.POINTER(c.c_uint64), c.c_uint, c.POINTER(c.c_uint64), c.POINTER(c.c_uint)]
    io.IOConnectCallScalarMethod.restype = c.c_int
    svc = io.IOServiceGetMatchingService(0, io.IOServiceMatching(b'Navi48Bringup')); assert svc, 'no Navi48Bringup'
    conn = c.c_uint(); rc = io.IOServiceOpen(svc, c.c_uint.in_dll(lib, 'mach_task_self_').value, 0, c.byref(conn)); assert rc == 0, hex(rc & 0xffffffff)
    i = (c.c_uint64 * 2)(112, op); o = (c.c_uint64 * 16)(); n = c.c_uint(16)
    r = io.IOConnectCallScalarMethod(conn.value, 13, i, 2, o, c.byref(n)); io.IOServiceClose(conn.value)
    assert r == 0 and n.value == 16, 'IOReturn %#x count %d (a kernel without action 112 refuses it)' % (r & 0xffffffff, n.value)
    w = list(o)[3]; code = w & 0xffff; p = (w >> 16) & 0xffff
    return dict(result=RC[code] if code < len(RC) else code, code=code, latched=bool((w >> 32) & 1),
                present={'IODVDBundleName': bool(p & 1), 'IOGVACodec': bool(p & 2), 'IOVARendererID': bool(p & 4)})
if __name__ == '__main__':
    if len(sys.argv) != 2 or sys.argv[1] not in OPS: raise SystemExit(__doc__)
    d = call(OPS[sys.argv[1]]); print(json.dumps(d, indent=1)); sys.exit(0 if d['code'] == 0 else 1)
