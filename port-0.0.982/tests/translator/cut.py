#!/usr/bin/python3
# cut.py <bitcode> <block label or "none"> <out.spv prefix>: the kernel's LLVM text (opaque pointers, as the bundle's reader prints it) with the
# named block turned into `ret void` (everything after it in the function becomes unreachable for the threads that get there), translated
# with the library in $XL. Used to bisect which part of a kernel costs the time.
import ctypes, sys, os, re, struct
bc_path, label, out = sys.argv[1], sys.argv[2], sys.argv[3]
L = ctypes.CDLL('/System/Library/PrivateFrameworks/GPUCompiler.framework/Versions/Current/Libraries/libLLVM.dylib')
L.LLVMContextCreate.restype = ctypes.c_void_p
L.LLVMCreateMemoryBufferWithMemoryRangeCopy.restype = ctypes.c_void_p; L.LLVMCreateMemoryBufferWithMemoryRangeCopy.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_char_p]
L.LLVMParseBitcodeInContext2.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p)]
L.LLVMPrintModuleToString.restype = ctypes.c_void_p; L.LLVMPrintModuleToString.argtypes = [ctypes.c_void_p]
sop = getattr(L, '_ZNK4llvm11LLVMContext17setOpaquePointersEb'); sop.argtypes = [ctypes.c_void_p, ctypes.c_int]
d = open(bc_path, 'rb').read(); ctx = L.LLVMContextCreate(); sop(ctx, 1)
buf = L.LLVMCreateMemoryBufferWithMemoryRangeCopy(d, len(d), b'air'); m = ctypes.c_void_p(); assert L.LLVMParseBitcodeInContext2(ctx, buf, ctypes.byref(m)) == 0
if os.environ.get('PASSES'):   # run LLVM passes (new pass manager pipeline text) on the module before it is printed
    L.LLVMRunPasses.restype = ctypes.c_void_p; L.LLVMRunPasses.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_void_p, ctypes.c_void_p]
    L.LLVMCreatePassBuilderOptions.restype = ctypes.c_void_p; L.LLVMGetErrorMessage.restype = ctypes.c_char_p; L.LLVMGetErrorMessage.argtypes = [ctypes.c_void_p]
    opts = L.LLVMCreatePassBuilderOptions(); er = L.LLVMRunPasses(m, os.environ['PASSES'].encode(), None, opts)
    if er: print('LLVMRunPasses error:', L.LLVMGetErrorMessage(er).decode()[:300]); sys.exit(3)
t = ctypes.string_at(L.LLVMPrintModuleToString(m)).decode()
if label != 'none':
    lines = t.split('\n'); i = next(k for k, l in enumerate(lines) if l.startswith(label + ':'))
    k = i + 1
    while lines[k].strip() and not re.match(r'^[A-Za-z0-9_.]+:', lines[k]) and lines[k] != '}': k += 1
    # the block keeps its instructions; only its terminator becomes `ret void` (its successors lose this predecessor)
    assert lines[k - 1].lstrip().startswith(('br ', 'switch ', 'ret ')), lines[k - 1]
    lines[k - 1] = '  ret void'; t = '\n'.join(lines)
if os.environ.get('DROP'):   # delete every line that matches (calls without a used result: barriers)
    rx = re.compile(os.environ['DROP']); t = '\n'.join(l for l in t.split('\n') if not rx.search(l))
if os.environ.get('SUB'):    # regex substitution "pattern=>replacement"
    a, b = os.environ['SUB'].split('=>', 1); t = re.sub(a, b, t)
open(out + '.ll', 'w').write(t)
X = ctypes.CDLL(os.environ['XL']); X.n48x_translate.restype = ctypes.c_int
X.n48x_translate.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p), ctypes.POINTER(ctypes.c_size_t), ctypes.POINTER(ctypes.c_void_p), ctypes.POINTER(ctypes.c_size_t), ctypes.c_char_p, ctypes.c_size_t]
spv = ctypes.c_void_p(); sl = ctypes.c_size_t(); meta = ctypes.c_void_p(); ml = ctypes.c_size_t(); err = ctypes.create_string_buffer(2048); tb = t.encode()
rc = X.n48x_translate(tb, len(tb), None, ctypes.byref(spv), ctypes.byref(sl), ctypes.byref(meta), ctypes.byref(ml), err, 2048)
if rc: print('translate rc', rc, err.value.decode()[:300]); sys.exit(1)
open(out + '.spv', 'wb').write(ctypes.string_at(spv, sl.value)); open(out + '.meta.json', 'wb').write(ctypes.string_at(meta, ml.value)); print(label, 'spv', sl.value)
