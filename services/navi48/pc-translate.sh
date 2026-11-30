#!/bin/sh
set -eu
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd -P)
exec "${N48_PYTHON:-/usr/local/navi48/python/bin/python3}" "$HERE/pc-translate.py" "$@"
