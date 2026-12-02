#!/usr/bin/env python3
# 0.1.91 AV1 host test helper: lists every field of our AV1 wire structs (src/amd/vcn_decode_wire.h), checks that Mesa's header
# declares exactly the same field names in the same order, and writes fields.inc (F(type, field) per field) for wire_test.cpp.
import re, sys
ours_path, mesa_dec, mesa_def, out = sys.argv[1:5]
STRUCTS = ['rvcn_dec_message_header_t', 'rvcn_dec_message_index_t', 'rvcn_dec_message_decode_t',
           'rvcn_dec_message_dynamic_dpb_t2_t', 'rvcn_decode_buffer_t',
           'rvcn_dec_warped_motion_params_t', 'rvcn_dec_film_grain_params_t', 'rvcn_dec_av1_tile_info_t',
           'rvcn_dec_message_av1_t', 'rvcn_dec_av1_fg_init_buf_t', 'rvcn_av1_vcn4_frame_context_t']
def body(text, name):
    m = re.search(r'typedef\s+struct\s*\w*\s*\{([^{}]*)\}\s*' + re.escape(name) + r'\s*;', text, re.S)
    if not m:
        raise SystemExit('struct %s not found' % name)
    return m.group(1)
def fields(b):
    b = re.sub(r'/\*.*?\*/', '', b, flags=re.S)
    b = re.sub(r'//[^\n]*', '', b)
    names = []
    for decl in b.split(';'):
        decl = ' '.join(decl.split())
        if not decl:
            continue
        parts = decl.split(',')
        first = re.sub(r'\[[^\]]*\]', '', parts[0]).split()
        names.append(first[-1])
        for p in parts[1:]:
            names.append(re.sub(r'\[[^\]]*\]', '', p).strip())
    return names
ours = open(ours_path).read()
mesa = open(mesa_dec).read() + open(mesa_def).read()
lines = []
bad = 0
for s in STRUCTS:
    a, b = fields(body(ours, s)), fields(body(mesa, s))
    if a != b:
        print('FIELD LIST DIFFERS for %s:\n ours %s\n mesa %s' % (s, a, b)); bad += 1
    lines += ['F(%s, %s);' % (s, f) for f in a]
open(out, 'w').write('\n'.join(lines) + '\n')
print('gen_fields: %d structs, %d fields%s' % (len(STRUCTS), len(lines), ', NAME MISMATCH' if bad else ', names equal to Mesa'))
sys.exit(1 if bad else 0)
