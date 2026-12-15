#!/bin/zsh
# check-parts.sh <object dir> <linked binary> [expected-arch] — run by build.sh after the link.
# The bundle is several objects. Fails when
#   - inputs are missing, empty, non-Mach-O, wrong architecture, or unreadable by nm/otool/lipo,
#   - a state variable is defined in more than one object (a `static` in a file every part includes: each part
#     would keep its own copy; see tools/dev/check-metal-state.py for how such state is declared), or
#   - the binary exports a C symbol (a name shared between the parts must be N48_SHARED = hidden).
set -euo pipefail

if [ "$#" -lt 2 ] || [ "$#" -gt 3 ]; then
  echo "usage: check-parts.sh <object dir> <linked binary> [expected-arch]" >&2
  exit 2
fi

O="$1"
BIN="$2"
EXPECTED_ARCH="${3:-}"

if [ -n "$EXPECTED_ARCH" ] && ! [[ "$EXPECTED_ARCH" =~ '^[A-Za-z0-9_]+$' ]]; then
  echo "check-parts: invalid expected-arch: $EXPECTED_ARCH" >&2
  exit 2
fi

TMPW="$(mktemp -d "${TMPDIR:-/tmp}/n48-check-parts.XXXXXX")"
cleanup_tmp() {
  local t="${TMPW:-}"
  TMPW=""
  if [ -n "$t" ] && [ -d "$t" ] && [[ "$t" == */n48-check-parts.* ]]; then
    rm -rf -- "$t"
  fi
}
trap cleanup_tmp EXIT ZERR
trap 'cleanup_tmp; exit 130' INT
trap 'cleanup_tmp; exit 143' TERM
trap 'cleanup_tmp; exit 129' HUP

ERRF="$TMPW/err.txt"
HDRO="$TMPW/otool.txt"
NM_OBJ="$TMPW/nm-obj.txt"
NM_BIN="$TMPW/nm-bin.txt"
STATE_RAW="$TMPW/state-raw.txt"
STATE_F1="$TMPW/state-f1.txt"
STATE_F2="$TMPW/state-f2.txt"
STATE_F3="$TMPW/state-f3.txt"
STATE_F4="$TMPW/state-f4.txt"
DUP_RAW="$TMPW/dup-raw.txt"
DUP_OUT="$TMPW/dup.txt"
EXP_SYMS="$TMPW/exp-syms.txt"
EXP_OUT="$TMPW/exp.txt"
: > "$STATE_RAW"

rc=0

# Run grep -v -E explicitly, distinguishing exit 1 ("no matches") from grep errors (>= 2).
filter_grep_v() {
  local pattern="$1" infile="$2" outfile="$3" grc=0
  /usr/bin/grep -v -E "$pattern" "$infile" > "$outfile" 2> "$ERRF" || grc=$?
  if [ "$grc" -eq 0 ] || [ "$grc" -eq 1 ]; then
    return 0
  fi
  echo "check-parts: grep failed (rc=$grc) for pattern '$pattern': $(tr '\n' ' ' < "$ERRF")" >&2
  return "$grc"
}

# Verify path is a thin single-arch Mach-O file (not an archive/fat binary/garbage) and print "<arch> <filetype>".
inspect_macho() {
  local target_file="$1" archs="" ftype=""
  local -a words
  if ! archs="$(lipo -archs "$target_file" 2> "$ERRF")"; then
    echo "check-parts: not a valid Mach-O file ($target_file): $(tr '\n' ' ' < "$ERRF")" >&2
    return 1
  fi
  words=(${=archs})
  if [ "${#words[@]}" -ne 1 ]; then
    echo "check-parts: expected single-arch thin Mach-O ($target_file), got: '$archs'" >&2
    return 1
  fi
  if ! otool -hv "$target_file" > "$HDRO" 2> "$ERRF"; then
    echo "check-parts: otool -hv failed on $target_file: $(tr '\n' ' ' < "$ERRF")" >&2
    return 1
  fi
  ftype="$(awk '
    /^Archive :/ { bad = 1; exit 1 }
    /^[[:space:]]*Mach header[[:space:]]*$/ { headers++; seen = 1; next }
    seen && /^MH_MAGIC/ && NF >= 5 { ftype = $5; seen = 0; next }
    END {
      if (bad || headers != 1 || ftype == "") exit 1
      print ftype
    }
  ' "$HDRO")" || {
    echo "check-parts: missing or invalid Mach-O header in $target_file" >&2
    return 1
  }
  print -r -- "${words[1]} $ftype"
}

# 1. Validate object directory and linked binary exist and are non-empty.
if [ ! -d "$O" ] || [ ! -r "$O" ]; then
  echo "check-parts: object directory missing or unreadable: $O" >&2
  exit 1
fi

if [ ! -f "$BIN" ] || [ ! -r "$BIN" ] || [ ! -s "$BIN" ]; then
  echo "check-parts: linked binary missing, unreadable, or empty: $BIN" >&2
  exit 1
fi

bin_info=""
if ! bin_info="$(inspect_macho "$BIN")"; then
  exit 1
fi
bin_arch="${bin_info%% *}"
bin_ftype="${bin_info#* }"

case "$bin_ftype" in
  BUNDLE|DYLIB|EXECUTE) ;;
  *)
    echo "check-parts: linked binary $BIN has unexpected Mach-O filetype '$bin_ftype' (expected BUNDLE/DYLIB/EXECUTE)" >&2
    exit 1
    ;;
esac

if [ -n "$EXPECTED_ARCH" ]; then
  target_arch="$EXPECTED_ARCH"
  if [ "$bin_arch" != "$target_arch" ]; then
    echo "check-parts: linked binary $BIN arch '$bin_arch' != expected '$target_arch'" >&2
    exit 1
  fi
else
  target_arch="$bin_arch"
fi

# 2. Validate object directory contains >= 1 non-empty valid Mach-O OBJECT files matching target_arch.
objs=("$O"/*.o(N))
if [ "${#objs[@]}" -lt 1 ]; then
  echo "check-parts: no .o object files found in: $O" >&2
  exit 1
fi

# Compiler-made names (selector and class references, block literals, strings, Mach-O non-`_` assembler-local `l*`/`L*`
# labels such as arm64 `ltmp*`/`lCPI*`/`LOS_LOG*`), read-only constant sections (`__TEXT,__const`, `__DATA,__const`,
# matching tools/dev/check-metal-state.py), and log-once flags (`.once_`, `.n_`, `.nu`, named after the method alone,
# so two classes share a name) are not mutable state of this kind.
for o in "${objs[@]}"; do
  if [ ! -f "$o" ] || [ ! -r "$o" ] || [ ! -s "$o" ]; then
    echo "check-parts: invalid or empty object file: $o" >&2
    rc=1
    continue
  fi
  obj_info=""
  if ! obj_info="$(inspect_macho "$o")"; then
    rc=1
    continue
  fi
  obj_arch="${obj_info%% *}"
  obj_ftype="${obj_info#* }"
  if [ "$obj_ftype" != "OBJECT" ]; then
    echo "check-parts: $o has Mach-O filetype '$obj_ftype' (expected OBJECT)" >&2
    rc=1
    continue
  fi
  if [ "$obj_arch" != "$target_arch" ]; then
    echo "check-parts: object $o arch '$obj_arch' != expected '$target_arch'" >&2
    rc=1
    continue
  fi
  if ! nm -m "$o" > "$NM_OBJ" 2> "$ERRF"; then
    echo "check-parts: nm -m failed on $o: $(tr '\n' ' ' < "$ERRF")" >&2
    rc=1
    continue
  fi
  if ! awk -v o="${o:t}" '
    /non-external/ && $0 !~ /\((__TEXT,(__text|__const|__cstring|__literal|__oslogstring|__objc_|__eh_frame|__gcc_except_tab|__ustring|__stubs|__unwind_info)|__DATA,(__const|__objc_|__cfstring)|__DATA_CONST,|__LD,|__LLVM,)/ {
      print $NF, o
    }
  ' "$NM_OBJ" >> "$STATE_RAW"; then
    echo "check-parts: awk failed while parsing nm -m output for $o" >&2
    rc=1
  fi
done

if [ -s "$STATE_RAW" ]; then
  filter_grep_v '^([lL]|_OBJC_|__OBJC_|___block_|__unnamed|GCC_except)' "$STATE_RAW" "$STATE_F1" || rc=1
  filter_grep_v '\.(once_|n_|nu)(\.[0-9]+)? |block_invoke' "$STATE_F1" "$STATE_F2" || rc=1
  if [ -s "$STATE_F2" ]; then
    sed -E 's/\.[0-9]+ / /' "$STATE_F2" > "$STATE_F3"
    sort -u "$STATE_F3" > "$STATE_F4"
    awk '{c[$1]++; w[$1]=w[$1]" "$2} END{for(k in c) if(c[k]>1) print "  " k ":" w[k]}' "$STATE_F4" > "$DUP_RAW"
    sort "$DUP_RAW" > "$DUP_OUT"
    if [ -s "$DUP_OUT" ]; then
      echo "check-parts: state defined in more than one object (one copy per part):"
      cat "$DUP_OUT"
      rc=1
    fi
  fi
fi

# 3. Run nm -gU on linked binary explicitly (never mask nm exit code with a pipe or || true).
if ! nm -gU "$BIN" > "$NM_BIN" 2> "$ERRF"; then
  echo "check-parts: nm -gU failed on $BIN: $(tr '\n' ' ' < "$ERRF")" >&2
  rc=1
else
  awk 'NF >= 3 {print $3} NF == 2 {print $2}' "$NM_BIN" > "$EXP_SYMS"
  if [ -s "$EXP_SYMS" ]; then
    filter_grep_v '^_OBJC_(CLASS|METACLASS|IVAR|EHTYPE)_\$_' "$EXP_SYMS" "$EXP_OUT" || rc=1
    if [ -s "$EXP_OUT" ]; then
      echo "check-parts: exported C symbols (declare shared names with N48_SHARED):"
      head -n 20 "$EXP_OUT" | sed 's/^/  /'
      rc=1
    fi
  fi
fi

if [ "$rc" -eq 0 ]; then
  echo "check-parts: every state variable has one copy, nothing but the classes is exported (arch=$target_arch, objects=${#objs[@]})"
fi
exit "$rc"
