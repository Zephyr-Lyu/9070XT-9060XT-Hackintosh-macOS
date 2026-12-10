#!/usr/bin/env python3
"""Generate src/dcn/navi48_pipeswap_table.h: the pipe 0 <-> pipe 1 exchange of the 4K high-rate register plans.

The 4K 120/144/160 Hz plans (../dcn41/dcn41_dp1{20,44,60}_modeset_profile.h) drive the 4K on pipe 0 + its ODM partner pipe 3; with the
"pipe-1 variant" the second display runs on pipe 1. Exchanging pipe 0 and pipe 1 everywhere gives the layout where the firmware's
display (the 1080p) is the main one on pipe 0 and the 4K is the second display on pipe 1 + pipe 3.

The plans name every register in a comment. Instance numbers in those names give the pairs; a block family's instance stride is fixed
below and checked against every register the plans name on both pipe 0 and pipe 3 ((offset3 - offset0) / 3). A register whose plan has
only one instance takes its family's stride. Registers that pack one field per instance (the clock block's shared controls) and fields
whose VALUE names an instance (source / mux / lock selects) are listed with their rewrite kind.

    tools/gen-pipeswap.py            write the header
    tools/gen-pipeswap.py --check    exit 1 if the header on disk differs (tests run this)
"""
import os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..'))
PROFILES = [os.path.normpath(os.path.join(ROOT, '..', 'dcn41', f'dcn41_dp{r}_modeset_profile.h')) for r in ('160', '144', '120')]
OUT = os.path.join(ROOT, 'src', 'dcn', 'navi48_pipeswap_table.h')

# (segment, family) -> pipe 0 -> pipe 1 offset delta. Segment 1 = DCCG, 2 = DCN, 3 = MPC (the plans' numbering).
STRIDE = {
    (2, 'HUBP'): 0xdc, (2, 'HUBPREQ'): 0xdc, (2, 'HUBPRET'): 0xdc, (2, 'CURSOR'): 0xdc,
    (2, 'CNVC_CFG'): 0x16b, (2, 'CM'): 0x16b, (2, 'DSCL'): 0x16b, (2, 'DPP_TOP'): 0x16b,
    (2, 'DSCC'): 0x5c, (2, 'DSCCIF'): 0x5c, (2, 'DSC_TOP'): 0x5c, (2, 'DSCRM'): 1,
    (2, 'DCHUBBUB_DET'): 1, (2, 'OPP_PIPE'): 0x5a, (2, 'ODM'): 0x10, (2, 'OTG'): 0x80, (2, 'VTG'): 1,
    (3, 'MPCC'): 0x15, (3, 'MPCC_MCM'): 0xb0, (3, 'MPCC_OGAM'): 0x5e, (3, 'MPC_OUT'): None,   # MPC_OUT: per register, from the data
    (1, 'OTG'): 4, (1, 'DP_DTO'): 4, (1, 'DPPCLK'): 1,
}
# Power domains: DOMAIN<n> = group base + instance; a domain is two registers (PG_CONFIG, PG_STATUS) wide.
DOMAIN_GROUPS = (0, 16, 22)
# Offsets the plans hold but the stride rule cannot give. UNVERIFIED: not read from AMD's register header.
EXPLICIT = {(1, 0x6c): (0x6d, 'DSCCLK0_DTO_PARAM -> DSCCLK1_DTO_PARAM (UNVERIFIED: DSCCLK3 sits at 0x45, out of line)')}
# Names with a number that is not an instance.
NOT_INSTANCE = re.compile(r'^(DCHUBBUB_ARB_|DCCG_GATE_DISABLE_CNTL)')

# Value kinds (must match n48ps::Kind in navi48_pipeswap_pure.h).
KIND = {'None': 0, 'OdmSrc': 1, 'Nib0': 2, 'Nib4': 3, 'LockSel': 4, 'Mem2': 5}
VALUE_KIND = {   # (segment, family, register suffix) -> kind; applies to both instances
    (2, 'ODM', '_OPTC_DATA_SOURCE_SELECT'): 'OdmSrc',           # OPP id per ODM segment, bits 19:16 / 23:20 / 27:24 / 31:28
    (2, 'ODM', '_OPTC_MEMORY_CONFIG'): 'Mem2',                   # OPTC_MEM_SEL: two bits per OPP (the plan's 0x41 = OPP0 + OPP3)
    (3, 'MPCC', '_MPCC_TOP_SEL'): 'Nib0', (3, 'MPCC', '_MPCC_BOT_SEL'): 'Nib0', (3, 'MPCC', '_MPCC_OPP_ID'): 'Nib0',
    (3, 'MPCC', '_MPCC_UPDATE_LOCK_SEL'): 'Nib0', (3, 'MPC_OUT', '_MUX'): 'Nib0',
    (2, 'DSCRM', '_DSCRM_DSC_FORWARD_CONFIG'): 'Nib4',                 # DSCRM_DSC_OPP_PIPE_SOURCE 7:4
    (2, 'HUBP', '_DCHUBP_CNTL'): 'Nib4',                         # HUBP_VTG_SEL 7:4
    (2, 'OTG', '_OTG_GLOBAL_CONTROL2'): 'LockSel',               # OTG_MASTER_UPDATE_LOCK_SEL 27:25
}
# Shared registers with one field per instance: (segment, offset) -> list of (width, stride, base, name).
SHARED = {
    (1, 0x68): [(3, 3, 0, 'DTBCLK_P_CNTL: DTBCLK_P<n> source + enable')],
    (1, 0x69): [(1, 1, 0, 'DCCG_GATE_DISABLE_CNTL5: DTBCLK_P<n>_GATE_DISABLE')],
    (1, 0x6f): [(5, 5, 0, 'OTG_PIXEL_RATE_DIV: OTG<n> DIVK1 + DIVK2')],
    (1, 0xa7): [(1, 1, 0, 'DSCCLK_DTO_CTRL: DSCCLK<n> enable')],
    (1, 0xa8): [(3, 3, 0, 'DPPCLK_CTRL: DPPCLK<n> fields (EN = bit 3n)')],
    (2, 0x5a): [(2, 2, 8, 'DCCG_GATE_DISABLE_CNTL3: SYMCLK32 ROOT_SE<n> / SE<n>'), (2, 2, 20, 'DCCG_GATE_DISABLE_CNTL3: SYMCLK32 ROOT_LE<n> / LE<n>')],
}


def rows(path):
    tab = None
    for line in open(path):
        m = re.match(r'static const struct (\w+) (\w+)\[\]', line)
        if m:
            tab = m.group(2)
            continue
        m = re.match(r'\s*\{([^}]*)\},?\s*/\*\s*(\S+)', line)
        if not m or not tab:
            continue
        f = [x.strip().rstrip('u') for x in m.group(1).split(',')]
        seg, off = (int(f[2], 0), int(f[3], 0)) if tab.endswith('steps') else (int(f[0], 0), int(f[1], 0))
        yield tab, seg, off, m.group(2).rstrip(':,')


def split(name):
    if NOT_INSTANCE.match(name):
        return None
    m = re.match(r'^CURSOR(\d+)_(\d+)(_.*)$', name)     # CURSOR<k>_<pipe>: the PIPE is the second number
    if m:
        return ('CURSOR', int(m.group(2)), f'{m.group(1)}{m.group(3)}')
    m = re.match(r'^([A-Z_]*?[A-Z])(\d+)(_.*)$', name)
    return (m.group(1), int(m.group(2)), m.group(3)) if m else None


def main():
    named = {}       # (seg, family, suffix) -> {instance: offset}
    offsets = {}     # (seg, off) -> a name of every row
    for p in PROFILES:
        for tab, seg, off, name in rows(p):
            offsets.setdefault((seg, off), name)
            s = split(name)
            if not s:
                continue
            fam, inst, suf = s
            if fam == 'DOMAIN':
                g = max(b for b in DOMAIN_GROUPS if b <= inst)
                fam, inst = f'DOMAIN{g}', inst - g
            d = named.setdefault((seg, fam, suf), {})
            if d.get(inst, off) != off:
                sys.exit(f'{name}: two offsets {hex(d[inst])} / {hex(off)}')
            d[inst] = off
    pairs, selfpairs, errors = {}, {}, []
    for (seg, fam, suf), d in sorted(named.items()):
        if fam.startswith('DOMAIN'):
            stride = 2
        elif (seg, fam) in STRIDE:
            stride = STRIDE[(seg, fam)]
        elif (seg, fam) == (1, 'DSCCLK'):
            stride = None
        else:
            errors.append(f'no stride for family {seg}/{fam} ({fam}<n>{suf})')
            continue
        if 0 in d and 3 in d and stride is not None and fam != 'DSCCLK':
            if (d[3] - d[0]) % 3 or (stride and (d[3] - d[0]) // 3 != stride):
                if stride is not None and (seg, fam) != (3, 'MPC_OUT'):
                    errors.append(f'{fam}<n>{suf}: pipe 3 - pipe 0 = {hex(d[3] - d[0])}, not 3 x {hex(stride)}')
        if (seg, fam) == (3, 'MPC_OUT'):
            if not (0 in d and 3 in d) or (d[3] - d[0]) % 3:
                errors.append(f'MPC_OUT<n>{suf}: no pipe-3 twin to measure its stride')
                continue
            stride = (d[3] - d[0]) // 3
        kind = VALUE_KIND.get((seg, fam, suf), 'None')
        if 0 in d or 1 in d:
            if (seg, fam) == (1, 'DSCCLK'):
                a = d.get(0)
                if a is None or (seg, a) not in EXPLICIT:
                    errors.append(f'DSCCLK<n>{suf}: no explicit pipe-1 offset')
                    continue
                b = EXPLICIT[(seg, a)][0]
            else:
                a = d[0] if 0 in d else d[1] - stride
                b = a + stride
                if 1 in d and d[1] != b:
                    errors.append(f'{fam}<n>{suf}: pipe 1 at {hex(d[1])}, the stride says {hex(b)}')
            name = (fam if not fam.startswith('DOMAIN') else 'DOMAIN') + suf
            pairs[(seg, a)] = (b, KIND[kind], name)
        # A field naming an instance is rewritten on pipes 2 and 3 too (HUBP3's VTG_SEL names OTG0: it becomes OTG1): a pair with
        # itself, which keeps the address.
        if kind != 'None':
            for i in (2, 3):
                if i in d:
                    selfpairs[(seg, d[i])] = (d[i], KIND[kind], f'{fam}{i}{suf} (value only)')
    # Rows the plans name without a register (comments such as "original"): every one must be a pair end, a shared register,
    # or outside pipes 0 and 1.
    ends = {(s, a) for (s, a) in pairs} | {(s, b) for (s, a), (b, _, _) in pairs.items()}
    if len(ends) != 2 * len(pairs) or ends & set(selfpairs):
        errors.append('a pipe-1 offset is also another pair\'s pipe-0 offset')
    # Every row the plans hold must be classified: a pair end, a value-only register, a shared register, a register whose name says
    # it is global or of pipe 2 / 3, or one of the unnamed rows below (checked by hand).
    UNNAMED_OK = {(2, 0x1c89): 'OTG2 master update lock (HDMI secondary lock)', (2, 0x889): 'HUBP3 clock (pipe 3)'}
    for (seg, off), name in sorted(offsets.items()):
        if (seg, off) in ends or (seg, off) in selfpairs or (seg, off) in SHARED or (seg, off) in UNNAMED_OK:
            continue
        sp = split(name)
        if sp and sp[1] in (2, 3) and not (sp[0] == 'DOMAIN'):
            continue
        if sp and sp[0] == 'DOMAIN' and sp[1] not in (0, 1, 16, 17, 22, 23):
            continue
        if re.match(r'^[A-Z][A-Z0-9_]+$', name) and (not sp or NOT_INSTANCE.match(name)):
            continue                     # a global register (no instance in its name)
        errors.append(f'unclassified row {seg}/{hex(off)} ({name})')
    for k, v in selfpairs.items():
        pairs[k] = v
    # Option 4, stage 4: registers of pipe 0 the ENGINE reads or writes outside the plans (the paired cursor, dcn41_dp_cursor.c, and the
    # OTG counters the measurement and the cursor lock read). The cursor file names each register on pipe 0 AND pipe 3 ({p0, p3}
    # arrays): pipe 3 - pipe 0 must be 3 strides, which proves the family and the stride; pipe 1 = pipe 0 + 1 stride.
    cur = open(os.path.join(ROOT, '..', 'dcn41', 'dcn41_dp_cursor.c')).read()
    arr = {m.group(1): (int(m.group(2), 16), int(m.group(3), 16)) for m in re.finditer(r'(\w+)\[2\]=\{(0x[0-9a-f]+)u,(0x[0-9a-f]+)u\}', cur)}
    extra = []   # (seg, pipe-0 offset, stride, name)
    for key, stride, offs, label in (('base', 0xdc, range(8), 'CURSOR0_<n> +'), ('cm', 0x16b, (0, 3, 4, 5), 'CM_CUR<n> +'),
                                     ('settings', 0xdc, (0,), 'HUBP<n> cursor settings'), ('mall', 0xdc, (0,), 'HUBP<n> MALL config')):
        if key not in arr:
            errors.append(f'dcn41_dp_cursor.c: no {key}[2] array')
            continue
        p0, p3 = arr[key]
        if p3 - p0 != 3 * stride:
            errors.append(f'dcn41_dp_cursor.c {key}: pipe 3 - pipe 0 = {hex(p3 - p0)}, not 3 x {hex(stride)}')
            continue
        extra += [(2, p0 + k, stride, f'{label}{k} (cursor)' if label.endswith('+') else label) for k in offs]
    extra += [(2, 0x1b4d, 0x80, 'OTG<n>_OTG_STATUS_FRAME_COUNT (engine reads)'), (2, 0x1b9e, 0x80, 'OTG<n> status read by the cursor lock'),
              (2, 0x1b89, 0x80, 'OTG<n>_OTG_MASTER_UPDATE_LOCK (engine)')]
    added = 0
    for seg, a, stride, name in extra:
        b = a + stride
        if (seg, a) in pairs:
            if pairs[(seg, a)][0] != b:
                errors.append(f'engine register {seg}/{hex(a)}: the plans pair it with {hex(pairs[(seg, a)][0])}, the stride says {hex(b)}')
            continue
        if any(x in ends or x in selfpairs for x in ((seg, a), (seg, b))):
            errors.append(f'engine register {seg}/{hex(a)} <-> {hex(b)} collides with a pair end')
            continue
        pairs[(seg, a)] = (b, 0, name); ends |= {(seg, a), (seg, b)}; added += 1
    if added == 0:
        errors.append('no engine register added (dcn41_dp_cursor.c changed?)')
    # Cross-check: every per-instance register macro of dcn41_regs.h (offsets of all four instances, from AMD's header) whose pipe-0
    # offset is a pair must have its pipe-1 offset as that pair's other end.
    regs = open(os.path.join(ROOT, '..', 'dcn41', 'dcn41_regs.h')).read()
    checked = 0
    for m in re.finditer(r'#define (DCN41_\w+)\(i\) \(\(unsigned\)\(\(i\) == 0 \? (0x[0-9a-f]+)u : \(i\) == 1 \? (0x[0-9a-f]+)u', regs):
        bm = re.search(r'#define ' + m.group(1) + r'_BASE_IDX (\d+)u', regs)
        if not bm:
            continue
        key = (int(bm.group(1)), int(m.group(2), 16))
        if key in pairs:
            checked += 1
            if pairs[key][0] != int(m.group(3), 16):
                errors.append(f'{m.group(1)}: dcn41_regs.h has pipe 1 at {m.group(3)}, the table {hex(pairs[key][0])}')
    if checked == 0:
        errors.append('no dcn41_regs.h macro checked the table')
    if errors:
        sys.exit('gen-pipeswap: ' + '\n  '.join(errors))
    out = []
    out.append('// Generated by tools/gen-pipeswap.py from the 4K 120/144/160 Hz register plans. Do not edit: run the tool.')
    out.append('// The pipe 0 <-> pipe 1 exchange (navi48_pipeswap_pure.h): every register of pipes 0 / 1 the plans name, as {segment, kind,')
    out.append('// pipe-0 offset, pipe-1 offset}, and the shared registers that hold one field per instance.')
    out.append('#pragma once')
    out.append('#include <stdint.h>')
    out.append('namespace n48ps {')
    out.append('struct Pair { uint8_t seg, kind; uint32_t a, b; };')
    out.append('struct Shared { uint8_t seg; uint32_t off; uint8_t width, stride, base; };')
    out.append('static const Pair kPairs[] = {')
    for (seg, a), (b, kind, name) in sorted(pairs.items()):
        note = ' ' + EXPLICIT[(seg, a)][1] if (seg, a) in EXPLICIT else ''
        out.append(f' {{{seg}u, {kind}u, 0x{a:04x}u, 0x{b:04x}u}},  /* {name}{note} */')
    out.append('};')
    out.append('static const Shared kShared[] = {')
    for (seg, off), fields in sorted(SHARED.items()):
        for w, st, base, name in fields:
            out.append(f' {{{seg}u, 0x{off:04x}u, {w}u, {st}u, {base}u}},  /* {name} */')
    out.append('};')
    out.append(f'constexpr unsigned kPairCount = {len(pairs)}u, kSharedCount = {sum(len(v) for v in SHARED.values())}u;')
    out.append('// UNVERIFIED offsets (not read from AMD\'s register header): ' + '; '.join(v[1] for v in EXPLICIT.values()))
    out.append('} // namespace n48ps')
    text = '\n'.join(out) + '\n'
    if '--check' in sys.argv:
        cur = open(OUT).read() if os.path.exists(OUT) else ''
        sys.exit(0 if cur == text else f'{OUT} is stale: run tools/gen-pipeswap.py')
    open(OUT, 'w').write(text)
    print(f'wrote {OUT}: {len(pairs)} pairs, {sum(len(v) for v in SHARED.values())} shared fields, {checked} checked against dcn41_regs.h')


if __name__ == '__main__':
    main()
