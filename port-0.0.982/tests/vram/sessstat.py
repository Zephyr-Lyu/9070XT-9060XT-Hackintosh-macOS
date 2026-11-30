#!/usr/local/navi48/python/bin/python3
"""Per-session GPU memory of the RDNA4 driver (read-only; accel verb 103 `sessstat`). Needs an administrator:
   /usr/local/navi48/python/bin/python3 sessstat.py [outfile]"""
import ctypes as c, sys, time
io = c.CDLL('/System/Library/Frameworks/IOKit.framework/IOKit'); lib = c.CDLL('/usr/lib/libSystem.B.dylib')
io.IOServiceMatching.argtypes = [c.c_char_p]; io.IOServiceMatching.restype = c.c_void_p
io.IOServiceGetMatchingService.argtypes = [c.c_uint, c.c_void_p]; io.IOServiceGetMatchingService.restype = c.c_uint
io.IOServiceOpen.argtypes = [c.c_uint, c.c_uint, c.c_uint, c.POINTER(c.c_uint)]; io.IOServiceOpen.restype = c.c_int
io.IOConnectCallScalarMethod.argtypes = [c.c_uint, c.c_uint32, c.POINTER(c.c_uint64), c.c_uint32, c.POINTER(c.c_uint64), c.POINTER(c.c_uint32)]
io.IOConnectCallScalarMethod.restype = c.c_int
svc = io.IOServiceGetMatchingService(0, io.IOServiceMatching(b'Navi48Bringup'))
conn = c.c_uint(); rc = io.IOServiceOpen(svc, c.c_uint.in_dll(lib, 'mach_task_self_').value, 0, c.byref(conn))
if rc: raise SystemExit('open %#x (run as administrator)' % (rc & 0xffffffff))
def stat(page):
    i = (c.c_uint64 * 2)(103, page); o = (c.c_uint64 * 16)(); n = c.c_uint32(16)
    rc = io.IOConnectCallScalarMethod(conn.value, 13, i, 2, o, c.byref(n))
    return rc & 0xffffffff, list(o)[3:16]
out = open(sys.argv[1], 'w') if len(sys.argv) > 1 else sys.stdout
count = int(sys.argv[2]) if len(sys.argv) > 2 else 1; step = float(sys.argv[3]) if len(sys.argv) > 3 else 2.0
pages = list(range(0, 4)) + list(range(6, 10)) + list(range(16, 32))
for k in range(count):
    rc, g = stat(4)
    if count == 1:
        print(time.strftime('%H:%M:%S'), file=out)
        print('global rc %#x: open/dead/flags %#x othersVram %d MiB othersCap %d MiB' % (rc, g[2], g[5] >> 20, g[6] >> 20), file=out)
    line = []
    for p in pages:
        rc, v = stat(p)
        if rc or (v[5] == 0 and v[6] == 0 and v[10] == 0): continue
        if count == 1: print('slot %2d flags %#x vmid %d id %d: VRAM %6d MiB  GTT %5d MiB  imported %5d MiB  BOs %d' % (v[1], v[2], v[3], v[4], v[5] >> 20, v[6] >> 20, v[7] >> 20, v[10]), file=out)
        elif (v[5] >> 20) >= 64 or (v[6] >> 20) >= 64: line.append('s%d:%d/%d/%d/%d' % (v[1], v[5] >> 20, v[6] >> 20, v[7] >> 20, v[10]))
    if count > 1:   # one line per sample: slot:VRAM/GTT/imported MiB/BOs for every session holding >= 64 MiB
        print(time.strftime('%H:%M:%S'), ' '.join(line), file=out); out.flush(); time.sleep(step)
