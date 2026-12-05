#!/usr/bin/env python3
# Metal 267: writes impl.metal (one [[visible]] extern "C" function per matmul2d run variant the headers declare, int4 excluded).
# Then: lol-test/airdump/Resolve -src impl.metal -all <dir>  and  this script with "pack <dir>" -> impl.ll.txt
import re, sys, os
here = os.path.dirname(os.path.abspath(__file__))
H = "/System/Library/Frameworks/MetalPerformancePrimitives.framework/Versions/A/Headers/__impl/MPPTensorOpsMatMul2dImpl.h"
T = {"f16": "half", "f32": "float", "b16": "bfloat", "bf": "bfloat", "i8": "char", "ui8": "uchar", "i32": "int"}
HC = H.replace("MatMul2dImpl", "Convolution2dImpl")
SP = {"dv": "device", "tg": "threadgroup", "th": "thread"}
def variants():
    names = set(re.findall(r"__tensorops_impl_matmul2d_op_run_([a-z0-9_]+)\(", open(H).read()))
    out = set()
    for n in names:
        if "cooperative" in n: continue
        n = n[len("single_thread_"):] if n.startswith("single_thread_") else n
        p = n.split("_")
        if len(p) != 6 or any(p[i] not in SP for i in (0, 2, 4)) or any(p[i] not in T for i in (1, 3, 5)): continue
        out.add(n)
    return sorted(out)
def conv_variants():
    out = set()
    for n in set(re.findall(r"__tensorops_impl_convolution2d_op_run_([a-z0-9_]+)\(", open(HC).read())):
        p = n.split("_")
        if "cooperative" in n or len(p) != 6 or any(p[i] not in ("dv", "tg") for i in (0, 2, 4)) or any(p[i] not in T for i in (1, 3, 5)): continue
        out.add(n)
    return sorted(out)
if len(sys.argv) > 2 and sys.argv[1] == "pack":
    d = sys.argv[2]; parts = []
    for name in ["__n48mpp_mm_" + v for v in variants()] + ["__n48mpp_cv_" + v for v in conv_variants()]:
        txt = open(os.path.join(d, name + ".ll")).read()
        keep = [l for l in txt.splitlines() if not l.startswith(("; ModuleID", "source_filename", "!llvm.", "!air.")) and not re.match(r"^!\d+ = ", l)]
        txt = "\n".join(keep)
        txt = re.sub(r", !(tbaa|alias\.scope|noalias|llvm\.loop|tbaa\.struct) !\d+", "", txt)
        parts.append(";N48MPP %s\n%s\n" % (name, txt))
    open(os.path.join(here, "impl.ll.txt"), "w").write("".join(parts)); print(len(parts), "modules"); sys.exit(0)
src = [open(os.path.join(here, "impl_head.metal")).read()]
for v in variants():
    p = v.split("_"); ta, tb, tc = T[p[1]], T[p[3]], T[p[5]]
    acc = "int" if tc == "int" else "float"
    ops = []
    for k, (s, t) in enumerate([(p[0], ta), (p[2], tb), (p[4], tc)]):
        x = "abc"[k]; ops.append("%s %s *%s, long %s0, long %s1, long %ss0, long %ss1, long %sb" % (SP[s], t, x, x, x, x, x, x))
    src.append('extern "C" [[visible]] void __n48mpp_mm_%s(thread const N48MMDesc &d, %s, int threads, int single)\n{ n48mm<%s, %s, %s, %s>(d, a, a0, a1, as0, as1, ab, b, b0, b1, bs0, bs1, bb, c, c0, c1, cs0, cs1, cb, threads, single); }\n' % (v, ", ".join(ops), acc, ta, tb, tc))
for v in conv_variants():
    p = v.split("_"); ta, tb, tc = T[p[1]], T[p[3]], T[p[5]]
    acc = "int" if tc == "int" else "float"
    ops = []
    for k, (s_, t) in enumerate([(p[0], ta), (p[2], tb), (p[4], tc)]):
        x = "awo"[k]; ops.append("%s %s *%s, %s, %s, long %sb" % (SP[s_], t, x, ", ".join("long %s%d" % (x, i) for i in range(4)), ", ".join("long %ss%d" % (x, i) for i in range(4)), x))
    args = ", ".join("%s, %s, %s, %sb" % (x, ", ".join("%s%d" % (x, i) for i in range(4)), ", ".join("%ss%d" % (x, i) for i in range(4)), x) for x in "awo")
    src.append('extern "C" [[visible]] void __n48mpp_cv_%s(thread const N48CVDesc &d, %s, int threads, thread const int2 &off)\n{ n48cv<%s, %s, %s, %s>(d, %s, threads, off); }\n' % (v, ", ".join(ops), acc, ta, tb, tc, args))
open(os.path.join(here, "impl.metal"), "w").write("\n".join(src)); print(len(src) - 1, "variants (matmul2d + convolution2d)")
