#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$ROOT"
export TMPDIR="$ROOT/.tmp"
mkdir -p "$TMPDIR" "$ROOT/kext/tests/build"
python3 kext/tools/vcn-registers.py --check
python3 kext/tests/check_linux_contract.py
clang++ -std=c++17 -Wall -Wextra -Werror kext/tests/build/linux_layout.cpp -o kext/tests/build/linux_layout
kext/tests/build/linux_layout
python3 - <<'PY'
from pathlib import Path
import hashlib
p=Path('ref/fetch/linux-firmware/amdgpu/vcn_5_0_0.bin')
assert hashlib.sha256(p.read_bytes()).hexdigest()=='9a0ab35bf157c835cbbc4a207ba819ea0111e2a65fe7f8c20910ffff3122f903'
assert Path('kext/firmware/vcn_5_0_0.bin').read_bytes()==p.read_bytes()
print('Pinned firmware SHA256 and embedded source match')
PY
clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer -g \
 -Ikext/src/amd kext/tests/vcn_test.cpp kext/src/amd/vcn_firmware.cpp \
 kext/src/amd/vcn_discovery.cpp kext/src/ipdiscovery.cpp kext/src/amd/vcn_ring.cpp \
 -o kext/tests/build/vcn_test
kext/tests/build/vcn_test ref/fetch/linux-firmware/amdgpu/vcn_5_0_0.bin
printf '%s\n' 'ALL PASSED'
