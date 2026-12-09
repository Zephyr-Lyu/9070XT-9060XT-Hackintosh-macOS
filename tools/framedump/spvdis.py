#!/usr/bin/python3
# spvdis.py <file.spv> [first [last]]: a bare SPIR-V listing (opcode names for the common instructions, ids as %n, constants resolved)
import struct, sys
N = {5:'Name',17:'Capability',19:'TypeVoid',20:'TypeBool',21:'TypeInt',22:'TypeFloat',23:'TypeVector',32:'TypePointer',41:'ConstantTrue',42:'ConstantFalse',43:'Constant',44:'ConstantComposite',46:'ConstantNull',54:'Function',59:'Variable',61:'Load',62:'Store',65:'AccessChain',66:'InBoundsAccessChain',71:'Decorate',79:'VectorShuffle',80:'CompositeConstruct',81:'CompositeExtract',82:'CompositeInsert',109:'ConvertFToU',110:'ConvertFToS',111:'ConvertSToF',112:'ConvertUToF',113:'UConvert',114:'SConvert',124:'Bitcast',126:'SNegate',127:'FNegate',128:'IAdd',129:'FAdd',130:'ISub',131:'FSub',132:'IMul',133:'FMul',136:'FDiv',142:'VectorTimesScalar',148:'Dot',154:'Any',155:'All',156:'IsNan',157:'IsInf',164:'LogicalEqual',165:'LogicalNotEqual',166:'LogicalOr',167:'LogicalAnd',168:'LogicalNot',169:'Select',170:'IEqual',171:'INotEqual',172:'UGreaterThan',176:'ULessThan',177:'SLessThan',180:'FOrdEqual',182:'FOrdNotEqual',183:'FUnordNotEqual',184:'FOrdLessThan',186:'FOrdGreaterThan',194:'ShiftRightLogical',196:'ShiftLeftLogical',197:'BitwiseOr',198:'BitwiseXor',199:'BitwiseAnd',200:'Not',245:'Phi',246:'LoopMerge',247:'SelectionMerge',248:'Label',249:'Branch',250:'BranchConditional',252:'Kill',253:'Return',254:'ReturnValue',12:'ExtInst',86:'SampledImage',87:'ImageSampleImplicitLod',88:'ImageSampleExplicitLod'}
b = open(sys.argv[1], 'rb').read(); w = struct.unpack('<%dI' % (len(b) // 4), b); i = 5; k = 0; const = {}; ty = {}
lo = int(sys.argv[2]) if len(sys.argv) > 2 else 0; hi = int(sys.argv[3]) if len(sys.argv) > 3 else 10 ** 9
NORES = {5, 17, 19, 20, 21, 22, 23, 32, 62, 71, 72, 246, 247, 248, 249, 250, 252, 253, 254, 15, 16, 3, 14, 11, 6}
while i < len(w):
    op, n = w[i] & 0xffff, w[i] >> 16
    if n == 0: break
    a = w[i + 1:i + n]
    if op == 43 and len(a) == 3: const[a[1]] = '0x%08x' % a[2]
    if op in (21, 22): ty[a[0]] = ('i' if op == 21 else 'f') + str(a[1])
    if op == 23: ty[a[0]] = 'v%d%s' % (a[2], ty.get(a[1], '?'))
    if op == 20: ty[a[0]] = 'bool'
    if lo <= k <= hi and op in N and op not in (5, 71, 17):
        def r(x): return const.get(x, '%%%d' % x)
        if op == 248: print('%5d  Label %%%d' % (k, a[0]))
        elif op in NORES: print('%5d  %s %s' % (k, N[op], ' '.join(r(x) for x in a)))
        elif op in (43, 44, 46, 41, 42): print('%5d  %%%d = %s<%s> %s' % (k, a[1], N[op], ty.get(a[0], a[0]), ' '.join(('0x%08x' % x) if op == 43 else r(x) for x in a[2:])))
        elif len(a) < 2: print('%5d  %s %s' % (k, N[op], ' '.join(r(x) for x in a)))
        else: print('%5d  %%%d = %s<%s> %s' % (k, a[1], N[op], ty.get(a[0], '%%%d' % a[0]), ' '.join((str(x) if op in (79, 81, 82) and j >= (2 if op == 79 else 1 if op == 81 else 2) else r(x)) for j, x in enumerate(a[2:]))))
    i += n; k += 1
