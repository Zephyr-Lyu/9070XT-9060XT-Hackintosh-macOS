#!/usr/bin/env python3
"""Compares the parser's per-frame lines (av1_stream_test -v) with FFmpeg's own AV1 header parser (bitstream filter
trace_headers, CBS): every syntax element both report must be equal, frame by frame. Usage: av1_check_trace.py ffmpeg file.ivf ours.txt"""
import re, subprocess, sys

ffmpeg, ivf, ours_path = sys.argv[1:4]
log = subprocess.run([ffmpeg, '-hide_banner', '-v', 'info', '-i', ivf, '-c', 'copy', '-bsf:v', 'trace_headers', '-f', 'null', '-'],
                     capture_output=True, text=True).stderr.splitlines()
elem = re.compile(r'^\[trace_headers @ [^\]]+\] \d+\s+(\S+)\s+[01]+ = (-?\d+)$')
sect = re.compile(r'^\[trace_headers @ [^\]]+\] ([A-Za-z][A-Za-z ]+)$')
frames, cur = [], None
for line in log:
    m = sect.match(line)
    if m:
        name = m.group(1).strip()
        if name == 'Frame Header':
            cur = {}
            frames.append(cur)
        else:
            cur = None
        continue
    m = elem.match(line)
    if m and cur is not None:
        cur.setdefault(m.group(1), int(m.group(2)))

keymap = {'se': ['show_existing_frame'], 'idx': ['frame_to_show_map_idx'], 'type': ['frame_type'], 'show': ['show_frame'],
          'showable': ['showable_frame'], 'order': ['order_hint'], 'refresh': ['refresh_frame_flags'], 'q': ['base_q_idx'],
          'prf': ['primary_ref_frame'], 'seg': ['segmentation_enabled'], 'lf': ['loop_filter_level[0]', 'loop_filter_level[1]'],
          'cdef': ['cdef_bits'], 'grain': ['apply_grain'], 'seed': ['grain_seed'],
          'refs': ['ref_frame_idx[%d]' % i for i in range(7)]}
ours = [l.split() for l in open(ours_path) if l.startswith('F ')]
bad, compared = 0, 0
if len(ours) != len(frames):
    print('FAIL %s: %d frame headers here, %d in the FFmpeg trace' % (ivf, len(ours), len(frames)))
    bad += 1
for i, (o, t) in enumerate(zip(ours, frames)):
    kv = dict(x.split('=', 1) for x in o[2:] if '=' in x)
    for k, names in keymap.items():
        if k not in kv:
            continue
        vals = kv[k].split(',')
        for n, val in zip(names, vals):
            if n in t:
                compared += 1
                if int(val) != t[n]:
                    bad += 1
                    if bad < 10:
                        print('FAIL %s frame %d: %s ours %s, FFmpeg %d' % (ivf, i, n, val, t[n]))
    if 'w' in kv and 'frame_width_minus_1' in t:
        compared += 1
        if int(kv['w']) != t['frame_width_minus_1'] + 1:
            bad += 1
print('%s trace %s: %d frame headers, %d values compared with FFmpeg' % ('FAIL' if bad else 'PASS', ivf, len(frames), compared))
sys.exit(1 if bad else 0)
