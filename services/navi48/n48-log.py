#!/usr/local/navi48/python/bin/python3
"""Saves the RDNA4 driver's own log to a text file on the Desktop.

The driver (Navi48Bringup) is loaded by OpenCore, and macOS keeps none of its messages: `log show` and `dmesg`
show nothing. The driver therefore keeps its own copy in memory. This tool reads that copy. It only reads;
it changes nothing in the driver or on the card.

Run it in Terminal (it asks for your password, the driver only answers an administrator):

    sudo /usr/local/navi48/python/bin/python3 ~/Downloads/n48-log.py

It writes n48-log.txt to your Desktop. Send that file.
"""
import ctypes as c, os, sys

SEL_READ_LOG = 10       # kNavi48SelReadLog: in scalar = offset; out struct = bytes; out scalar = bytes held
CHUNK = 4096            # NAVI48_UC_MAX_XFER


def read_log():
    io = c.CDLL('/System/Library/Frameworks/IOKit.framework/IOKit')
    lib = c.CDLL('/usr/lib/libSystem.B.dylib')
    io.IOServiceMatching.argtypes = [c.c_char_p]
    io.IOServiceMatching.restype = c.c_void_p
    io.IOServiceGetMatchingService.argtypes = [c.c_uint, c.c_void_p]
    io.IOServiceGetMatchingService.restype = c.c_uint
    io.IOServiceOpen.argtypes = [c.c_uint, c.c_uint, c.c_uint, c.POINTER(c.c_uint)]
    io.IOServiceOpen.restype = c.c_int
    io.IOServiceClose.argtypes = [c.c_uint]
    io.IOConnectCallMethod.argtypes = [c.c_uint, c.c_uint32, c.POINTER(c.c_uint64), c.c_uint32, c.c_void_p, c.c_size_t,
                                       c.POINTER(c.c_uint64), c.POINTER(c.c_uint32), c.c_void_p, c.POINTER(c.c_size_t)]
    io.IOConnectCallMethod.restype = c.c_int

    svc = io.IOServiceGetMatchingService(0, io.IOServiceMatching(b'Navi48Bringup'))
    if not svc:
        raise SystemExit('The driver Navi48Bringup is not loaded on this Mac.')
    conn = c.c_uint()
    rc = io.IOServiceOpen(svc, c.c_uint.in_dll(lib, 'mach_task_self_').value, 0, c.byref(conn))
    if rc != 0:
        raise SystemExit('The driver refused the connection (IOReturn %#x). Run this with sudo.' % (rc & 0xffffffff))
    data = bytearray()
    total = None
    try:
        while True:
            offset = (c.c_uint64 * 1)(len(data))
            out = (c.c_uint64 * 1)()
            n_out = c.c_uint32(1)
            buf = (c.c_char * CHUNK)()
            size = c.c_size_t(CHUNK)
            rc = io.IOConnectCallMethod(conn.value, SEL_READ_LOG, offset, 1, None, 0, out, c.byref(n_out), buf, c.byref(size))
            if rc != 0:
                raise SystemExit('Reading the log failed at offset %d (IOReturn %#x).' % (len(data), rc & 0xffffffff))
            total = out[0]
            if size.value == 0:
                break
            data += buf.raw[:size.value]
            if len(data) >= total or len(data) > 16 * 1024 * 1024:
                break
    finally:
        io.IOServiceClose(conn.value)
    return bytes(data), total


def main():
    data, total = read_log()
    user = os.environ.get('SUDO_USER') or os.environ.get('USER') or ''
    home = os.path.expanduser('~' + user) if user else os.path.expanduser('~')
    path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(home, 'Desktop', 'n48-log.txt')
    with open(path, 'wb') as f:
        f.write(data)
    uid, gid = os.environ.get('SUDO_UID'), os.environ.get('SUDO_GID')
    if uid and gid:
        try:
            os.chown(path, int(uid), int(gid))
        except OSError:
            pass
    lines = data.count(b'\n')
    print('Saved %d bytes (%d lines) of the driver log to %s' % (len(data), lines, path))
    if total is not None and len(data) < total:
        print('Note: the driver holds %d bytes; only %d were read.' % (total, len(data)))


if __name__ == '__main__':
    main()
