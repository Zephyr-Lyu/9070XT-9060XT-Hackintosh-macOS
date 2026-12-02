#!/usr/bin/env python3
# 0.1.91 AV1 host test helper: copies functions VERBATIM out of Mesa's src/amd/common/ac_vcn_dec.c (Copyright 2017 Advanced Micro
# Devices, Inc., SPDX-License-Identifier: MIT) so the test runs Mesa's own code, not a transcription of it.
import sys
src = open(sys.argv[1]).read().split('\n')
out = ['/* Extracted from %s by extract_mesa.py (Copyright 2017 Advanced Micro Devices, Inc., SPDX-License-Identifier: MIT) */' % sys.argv[1]]
for name in sys.argv[3:]:
    for i, l in enumerate(src):
        if l.startswith(name + '('):
            j = i
            while src[j] != '}':
                j += 1
            out += src[i - 1:j + 1] + ['']
            break
    else:
        raise SystemExit('function %s not found in Mesa' % name)
open(sys.argv[2], 'w').write('\n'.join(out) + '\n')
