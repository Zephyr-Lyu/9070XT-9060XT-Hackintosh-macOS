#!/usr/bin/python3
# xl.py <libn48xlate.dylib> <out dir> <bitcode or metallib files...>: bitcode -> LLVM text (the OS's libLLVM, opaque pointers, as the
# Metal bundle's reader does) -> n48x_translate; writes <name>.spv / .meta.json / .err and prints one line per input.
import ctypes, sys, os, struct, hashlib
lib, out, files = sys.argv[1], sys.argv[2], sys.argv[3:]
L = ctypes.CDLL('/System/Library/PrivateFrameworks/GPUCompiler.framework/Versions/Current/Libraries/libLLVM.dylib')
L.LLVMContextCreate.restype = ctypes.c_void_p
L.LLVMCreateMemoryBufferWithMemoryRangeCopy.restype = ctypes.c_void_p; L.LLVMCreateMemoryBufferWithMemoryRangeCopy.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_char_p]
L.LLVMParseBitcodeInContext2.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p)]
L.LLVMPrintModuleToString.restype = ctypes.c_void_p; L.LLVMPrintModuleToString.argtypes = [ctypes.c_void_p]
sop = getattr(L, '_ZNK4llvm11LLVMContext17setOpaquePointersEb'); sop.argtypes = [ctypes.c_void_p, ctypes.c_int]
X = ctypes.CDLL(lib)
X.n48x_translate.restype = ctypes.c_int
X.n48x_translate.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_void_p), ctypes.POINTER(ctypes.c_size_t), ctypes.POINTER(ctypes.c_void_p), ctypes.POINTER(ctypes.c_size_t), ctypes.c_char_p, ctypes.c_size_t]
X.n48x_free.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
os.makedirs(out, exist_ok=True)
def text(path):
    d = open(path, 'rb').read(); i = d.find(b'\xde\xc0\x17\x0b')
    if i >= 0: off, size = struct.unpack_from('<II', d, i + 8); bc = d[i:i + off + size]
    else:
        i = d.find(b'BC\xc0\xde'); bc = d[i:] if i >= 0 else d
    ctx = L.LLVMContextCreate(); sop(ctx, 1)
    buf = L.LLVMCreateMemoryBufferWithMemoryRangeCopy(bc, len(bc), b'air'); m = ctypes.c_void_p()
    if L.LLVMParseBitcodeInContext2(ctx, buf, ctypes.byref(m)): return None
    return ctypes.string_at(L.LLVMPrintModuleToString(m))
for f in files:
    name = os.path.basename(f)[:-3] if f.endswith(".bc") else os.path.basename(f)[:40]; t = text(f)
    if t is None: print(name, 'bitcode not readable'); continue
    spv = ctypes.c_void_p(); sl = ctypes.c_size_t(); meta = ctypes.c_void_p(); ml = ctypes.c_size_t(); err = ctypes.create_string_buffer(2048)
    local = (ctypes.c_uint32 * 3)(*[int(x) for x in os.environ.get('LOCAL', '0,0,0').split(',')])
    rc = X.n48x_translate(t, len(t), local if local[0] else None, ctypes.byref(spv), ctypes.byref(sl), ctypes.byref(meta), ctypes.byref(ml), err, 2048)
    if rc == 0:
        s = ctypes.string_at(spv, sl.value); mt = ctypes.string_at(meta, ml.value)
        open(os.path.join(out, name + '.spv'), 'wb').write(s); open(os.path.join(out, name + '.meta.json'), 'wb').write(mt)
        print(name, 'ok spv %d bytes sha %s meta %d' % (len(s), hashlib.sha256(s).hexdigest()[:12], len(mt)))
        X.n48x_free(spv, sl); X.n48x_free(meta, ml)
    else:
        open(os.path.join(out, name + '.err'), 'wb').write(err.value); print(name, 'rc', rc, err.value.decode('utf-8', 'replace')[:160])
