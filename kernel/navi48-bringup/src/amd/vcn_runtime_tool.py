#!/usr/bin/env python3
"""Reviewer-only: accel vcnrt status|up|down|ring|ib. --decode uses no IOKit."""
import argparse
import json
import os

CODES = ['OK','switch-off','argument','busy','device','discovery','main-not-60Hz',
         'display-round-active','160Hz-state-held','owner-unavailable','mailbox-not-ready',
         'SMU-uncertain','DCF-DID-not-25','frame-sample-failed','quarantined-reboot-required',
         'already-up','not-powered-by-us','R2-R3-closed-PSP-owner-missing','idle-timer-unavailable','closing']
OPS = ['status','up','down','ring','ib','idle-down']

def decode(words):
    if len(words) != 13 or any(w<0 or w>0xffffffffffffffff for w in words):
        raise ValueError('exactly 13 unsigned 64-bit extra scalar words required')
    lo = lambda w: w & 0xffffffff
    hi = lambda w: w >> 32
    code=words[0]&0xffff
    op=(words[0]>>16)&0xffff
    flags=(words[0]>>32)&0xffffff
    return dict(version=words[0]>>56, op=OPS[op] if op<len(OPS) else op,
                result=CODES[code] if code<len(CODES) else code, code=code,
                enabled=bool(flags&1), powered=bool(flags&2), quarantine=bool(flags&4),
                reserved=bool(flags&8), sent=bool(flags&16),
                discovery=f'{lo(words[1]):08x}', firmware_valid=bool(hi(words[1])&1),
                firmware_loaded=bool(hi(words[1])&2),
                dfs_16e6f=[lo(words[2]),hi(words[2])], dfs_16e72=[lo(words[3]),hi(words[3])],
                pll_request=[lo(words[4]),hi(words[4])], power=lo(words[5]), status=hi(words[5]),
                vcpu_control=lo(words[6]), smu_response=hi(words[6]),
                main_millihz=lo(words[7]), activity=hi(words[7]),
                lit_otgs=[lo(words[8]),hi(words[8])],
                frame_deltas_before_after=[[lo(w),hi(w)] for w in words[9:]])
# // VCN45-BEGIN

CODES += ['already-tested-this-boot','resources-retained-failure','firmware-validation',
          'PSP-owner-busy','PSP-uncertain','ring-failed','ib-failed','DPG-stop-unverified']
_decode_v1=decode
def decode(words):
    if len(words)!=13 or words[0]>>56!=2:
        return _decode_v1(words)
    if any(w<0 or w>0xffffffffffffffff for w in words):
        raise ValueError('exactly 13 unsigned 64-bit extra scalar words required')
    lo=lambda w:w&0xffffffff
    hi=lambda w:w>>32
    code=words[0]&0xffff
    op=(words[0]>>16)&0xffff
    flags=(words[0]>>32)&0xffffff
    detail=hi(words[2])
    return dict(version=2,op=OPS[op] if op<len(OPS) else op,
                code=code,result=CODES[code] if code<len(CODES) else code,
                enabled=bool(flags&1),powered=bool(flags&2),quarantine=bool(flags&4),reserved=bool(flags&8),
                discovery=f'{lo(words[1]):08x}',firmware_valid=bool(hi(words[1])&1),firmware_loaded=bool(hi(words[1])&2),
                ring_error=lo(words[2]),retained_mask=detail&15,attempted_mask=(detail>>8)&3,
                stopped=bool(detail&(1<<16)),ib_ok=bool(detail&(1<<17)),table_applied=bool(detail&(1<<18)),
                psp_poisoned=bool(detail&(1<<19)),phase=detail>>24,
                psp13=dict(status=lo(words[3]),kr=hi(words[3]),expected_fence=lo(words[11]),observed_fence=hi(words[11])),
                psp49=dict(status=lo(words[4]),kr=hi(words[4]),expected_fence=lo(words[12]),observed_fence=hi(words[12])),
                rptr=[lo(words[5]),hi(words[5])],wptr=lo(words[6]),stop_rptr=hi(words[6]),
                stop_wptr=lo(words[7]),power_after_stop=hi(words[7]),fences=[lo(words[8]),hi(words[8])],
                ib_wait_us=[lo(words[9]),hi(words[9])],ring_wait_us=lo(words[10]),elapsed_us=hi(words[10]))
# // VCN45-END
# // VCN46-BEGIN
__doc__ = 'Reviewer-only: accel vcnrt status|up|down|ring|ib|decode. --decode is offline.'
OPS += ['decode']
CODES += ['decode-failed']
_decode_v2=decode
def decode(words):
    if len(words)!=13 or words[0]>>56!=3:
        return _decode_v2(words)
    if any(w<0 or w>0xffffffffffffffff for w in words):
        raise ValueError('exactly 13 unsigned 64-bit extra scalar words required')
    lo=lambda w:w&0xffffffff
    hi=lambda w:w>>32
    detail=hi(words[2]);flags=(words[0]>>32)&0xffffff;code=words[0]&0xffff
    refs=['15d7c285','65f23788','46c52c4a']
    completed=(detail>>16)&15
    frames=[dict(frame=i,completed=i<completed,crc32=f'{lo(words[5+i]):08x}',reference_crc32=refs[i],
                 matches=i<completed and lo(words[5+i])==int(refs[i],16),wait_us=hi(words[5+i]),
                 fence=lo(words[8+i]),uvd_status=f'{hi(words[8+i]):08x}') for i in range(3)]
    return dict(version=3,op='decode',code=code,result=CODES[code] if code<len(CODES) else code,
                enabled=bool(flags&1),powered=bool(flags&2),quarantine=bool(flags&4),reserved=bool(flags&8),
                decode_error=lo(words[2]),decode_error_name=['OK','prerequisite','parse','write','read','publish','fence-timeout','unexpected-fence','status-read','CRC-mismatch'][lo(words[2])] if lo(words[2])<10 else 'unknown',phase=detail&255,retained_mask=(detail>>8)&63,completed=completed,
                matched=(detail>>20)&15,stopped=bool(detail&(1<<24)),attempted=bool(detail&(1<<25)),
                create_destroy_fences=[lo(words[3]),hi(words[3])],create_destroy_us=[lo(words[4]),hi(words[4])],
                frames=frames,elapsed_us=lo(words[11]),parse_error=hi(words[11]),
                stop_rptr=lo(words[12]),stop_wptr=hi(words[12]),
                evidence='First 16 Y bytes, all status words and addresses: Navi48,VCNRuntimeHistory slots')
# // VCN46-END
# // VCN60-BEGIN
OPS += ['dry']
CODES += ['window-check-failed-before-power']
_decode_v60 = decode
def decode(words):
    result = _decode_v60(words)
    if result.get('code') == 29 or result.get('op') == 'dry':
        result['predicate_id'] = words[1] & 0xffffffff
        result['predicate_raw'] = f'{words[1] >> 32:08x}'
        result['predicate_evidence'] = 'v60_pred/raw in Navi48,VCNRuntimeHistoryNN'
        if result.get('code') == 29:
            result['result'] += ': predicate ' + str(result['predicate_id'])
    return result
# // VCN60-END

def request(op):
    if os.geteuid()!=0:
        raise SystemExit('root required; no service was opened')
    import ctypes as c
    io=c.CDLL('/System/Library/Frameworks/IOKit.framework/IOKit')
    lib=c.CDLL('/usr/lib/libSystem.B.dylib')
    io.IOServiceMatching.argtypes=[c.c_char_p];io.IOServiceMatching.restype=c.c_void_p
    io.IOServiceGetMatchingService.argtypes=[c.c_uint,c.c_void_p];io.IOServiceGetMatchingService.restype=c.c_uint
    io.IOServiceOpen.argtypes=[c.c_uint,c.c_uint,c.c_uint,c.POINTER(c.c_uint)];io.IOServiceOpen.restype=c.c_int
    io.IOConnectCallScalarMethod.argtypes=[c.c_uint,c.c_uint,c.POINTER(c.c_uint64),c.c_uint,c.POINTER(c.c_uint64),c.POINTER(c.c_uint)]
    io.IOConnectCallScalarMethod.restype=c.c_int
    io.IOServiceClose.argtypes=[c.c_uint];io.IOObjectRelease.argtypes=[c.c_uint]
    service=io.IOServiceGetMatchingService(0,io.IOServiceMatching(b'Navi48Bringup'))
    if not service: raise SystemExit('Navi48Bringup service not found')
    connection=c.c_uint()
    try:
        rc=io.IOServiceOpen(service,c.c_uint.in_dll(lib,'mach_task_self_').value,0,c.byref(connection))
        if rc: raise SystemExit(f'IOServiceOpen: {rc&0xffffffff:#x}')
        inputs=(c.c_uint64*2)(110,op)
        outputs=(c.c_uint64*16)();count=c.c_uint(16)
        rc=io.IOConnectCallScalarMethod(connection.value,13,inputs,2,outputs,c.byref(count))
        if rc: raise SystemExit(f'accel vcnrt: IOReturn {rc&0xffffffff:#x}')
        if count.value!=16: raise SystemExit(f'short scalar reply: {count.value}')
        return list(outputs)[3:]
    finally:
        if connection.value: io.IOServiceClose(connection.value)
        io.IOObjectRelease(service)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--decode',nargs=13,metavar='WORD',help='decode offline; never opens IOKit')
    parser.add_argument('verb',nargs='*',help='accel vcnrt status|up|down|ring|ib')
    args=parser.parse_args()
    if args.decode:
        if args.verb: parser.error('--decode cannot be combined with a live verb')
        words=[int(x,0) for x in args.decode]
    else:
# // VCN46-BEGIN
        if len(args.verb)!=3 or args.verb[:2]!=['accel','vcnrt'] or args.verb[2] not in OPS[:5]+['decode']:
            parser.error('expected: accel vcnrt status|up|down|ring|ib|decode')
        legacy_condition = '''
# // VCN46-END
        if len(args.verb)!=3 or args.verb[:2]!=['accel','vcnrt'] or args.verb[2] not in OPS[:5]:
# // VCN46-BEGIN
'''
        if False:
# // VCN46-END
            parser.error('expected: accel vcnrt status|up|down|ring|ib')
        words=request(OPS.index(args.verb[2]))
    result=decode(words)
    print(json.dumps(result,indent=2))
    print('extra words:', ' '.join(f'{w:016x}' for w in words))
    return 0 if result['code']==0 else 2

if __name__=='__main__':
    raise SystemExit(main())
