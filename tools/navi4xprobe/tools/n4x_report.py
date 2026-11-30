#!/usr/bin/env python3
"""Turn a Navi4xProbe collection into a readable report.

  n4x_report.py n4x-report-*/probe.plist      # the ioreg node saved by n4x_collect.sh
  n4x_report.py --binary dump.bin              # any file holding an AMD IP discovery binary (VBIOS / flash dump)

Reads only; prints text. Parses the discovery binary (header, IP list, GC and harvest tables) the way
Linux amdgpu_discovery.c / include/discovery.h lay it out. Field names follow discovery.h.
"""
import plistlib, struct, sys

SIG_BINARY, SIG_IPDS = 0x28211407, 0x53445049
TABLES = ['IP_DISCOVERY', 'GC', 'HARVEST_INFO', 'VCN_INFO', 'MALL_INFO', 'NPS_INFO']
HW = {1: 'MP1/SMU', 3: 'THM', 4: 'SMUIO', 5: 'FUSE', 6: 'CLKA', 11: 'GC', 12: 'VCN', 34: 'MMHUB', 35: 'ATHUB',
      40: 'OSSSYS/IH', 41: 'HDP', 42: 'SDMA0', 43: 'SDMA1', 46: 'DF', 70: 'PCIE', 108: 'NBIF', 150: 'UMC', 255: 'MP0/PSP',
      271: 'DMU/DCN'}
GC_V1 = ['gc_num_se', 'gc_num_wgp0_per_sa', 'gc_num_wgp1_per_sa', 'gc_num_rb_per_se', 'gc_num_gl2c', 'gc_num_gprs',
         'gc_num_max_gs_thds', 'gc_gs_table_depth', 'gc_gsprim_buff_depth', 'gc_parameter_cache_depth',
         'gc_double_offchip_lds_buffer', 'gc_wave_size', 'gc_max_waves_per_simd', 'gc_max_scratch_slots_per_cu',
         'gc_lds_size', 'gc_num_sc_per_se', 'gc_num_sa_per_se', 'gc_num_packer_per_sc', 'gc_num_gl2a']

def u16(b, o): return struct.unpack_from('<H', b, o)[0]
def u32(b, o): return struct.unpack_from('<I', b, o)[0]

def find_binary(data):
    for off in range(0, len(data) - 64, 4):
        if u32(data, off) != SIG_BINARY: continue
        size = u16(data, off + 10)
        if size < 16 or off + size > len(data): continue
        if (sum(data[off + 10:off + size]) & 0xffff) == u16(data, off + 8):
            return data[off:off + size], off
    return None, None

def parse(b, out):
    vmaj, vmin, size = u16(b, 4), u16(b, 6), u16(b, 10)
    out(f'discovery binary v{vmaj}.{vmin}, {size} bytes')
    tl = 16 if vmaj >= 2 else 12
    tables = {}
    for i, name in enumerate(TABLES):
        o = tl + 8 * i
        if o + 8 > len(b): break
        off, _cs, sz = u16(b, o), u16(b, o + 2), u16(b, o + 4)
        if off: tables[name] = (off, sz)
    out('tables: ' + ', '.join(f'{k}@0x{v[0]:x}' for k, v in tables.items()))
    ipd = tables.get('IP_DISCOVERY', (0, 0))[0]
    if not ipd or u32(b, ipd) != SIG_IPDS:
        out('IPDS table missing'); return
    ipds_ver, ndies = u16(b, ipd + 4), u16(b, ipd + 12)
    out(f'IPDS v{ipds_ver}, {ndies} die(s)')
    die = u16(b, ipd + 16)
    nips = u16(b, die + 2)
    p = die + 4
    out(f'\n{nips} IP blocks (hw id, instance, version, register segment bases):')
    for _ in range(nips):
        hw, inst, nb, ma, mi, rev, var = u16(b, p), b[p + 2], b[p + 3], b[p + 4], b[p + 5], b[p + 6], b[p + 7]
        bases = [u32(b, p + 8 + 4 * k) for k in range(nb)]
        out(f'  {hw:4d} {HW.get(hw, "?"):11s} inst {inst}  v{ma}.{mi}.{rev}  var 0x{var:02x}  ' + ' '.join(f'{x:#x}' for x in bases))
        p += 8 + 4 * nb
    if 'GC' in tables:
        g = tables['GC'][0]
        gmaj, gmin, gsz = u16(b, g + 4), u16(b, g + 6), u32(b, g + 8)
        out(f'\nGC info table v{gmaj}.{gmin} ({gsz} bytes); v1 fields:')
        for k, name in enumerate(GC_V1):
            o = g + 12 + 4 * k
            if o + 4 > len(b) or 12 + 4 * k + 4 > gsz: break
            out(f'  {name:32s} {u32(b, o)}')
        try:
            se, sa, w0 = u32(b, g + 12), u32(b, g + 12 + 4 * 16), u32(b, g + 16)
            out(f'  -> {se} SE x {sa} SA x {w0} WGP = {se * sa * w0} WGP = {se * sa * w0 * 2} CU (before harvesting)')
        except struct.error:
            pass
    if 'HARVEST_INFO' in tables:
        h = tables['HARVEST_INFO'][0]
        rows = []
        for k in range(32):
            o = h + 8 + 4 * k
            if o + 4 > len(b): break
            hw, n = u16(b, o), b[o + 2]
            if hw: rows.append(f'{HW.get(hw, hw)} x{n}')
        out('\nharvested (fused-off) instances: ' + (', '.join(rows) if rows else 'none listed'))

def main(argv):
    lines = []
    out = lambda s: (print(s), lines.append(s))
    if len(argv) == 3 and argv[1] == '--binary':
        data = open(argv[2], 'rb').read()
        b, off = find_binary(data)
        if b is None: sys.exit('no valid discovery binary in ' + argv[2])
        out(f'found at offset 0x{off:x}'); parse(b, out); return
    if len(argv) != 2: sys.exit(__doc__)
    node = plistlib.load(open(argv[1], 'rb'))
    if isinstance(node, list): node = node[0]
    for k in sorted(node):
        if k.startswith('N4X,') and k not in ('N4X,DiscoveryBinary', 'N4X,IPs'):
            out(f'{k[4:]:22s} {node[k]}')
    raw = node.get('N4X,DiscoveryBinary')
    if raw:
        b, _ = find_binary(raw)
        if b is not None: out(''); parse(b, out)
        else: out('\ndiscovery copy present but its checksum does not match')
    else:
        out('\nno discovery copy in the probe node (see N4X,Discovery for why)')

if __name__ == '__main__':
    main(sys.argv)
