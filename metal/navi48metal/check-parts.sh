#!/bin/zsh
# check-parts.sh <object dir> <linked binary> — run by build.sh after the link.
# The bundle is several objects. Fails when
#   - a state variable is defined in more than one object (a `static` in a file every part includes: each part
#     would keep its own copy; see tools/dev/check-metal-state.py for how such state is declared), or
#   - the binary exports a C symbol (a name shared between the parts must be N48_SHARED = hidden).
set -eu
O="$1"; BIN="$2"; rc=0
# Compiler-made names (selector and class references, block literals, strings, Mach-O non-`_` assembler-local `l*`/`L*`
# labels such as arm64 `ltmp*`/`lCPI*`/`LOS_LOG*`), read-only constant sections (`__TEXT,__const`, `__DATA,__const`,
# matching tools/dev/check-metal-state.py), and log-once flags (`.once_`, `.n_`, `.nu`, named after the method alone,
# so two classes share a name) are not mutable state of this kind.
dup=$(for o in "$O"/*.o; do
        nm -m "$o" | awk -v o="${o:t}" '
          /non-external/ && $0 !~ /\((__TEXT,(__text|__const|__cstring|__literal|__oslogstring|__objc_|__eh_frame|__gcc_except_tab|__ustring|__stubs|__unwind_info)|__DATA,(__const|__objc_|__cfstring)|__DATA_CONST,|__LD,|__LLVM,)/ {
            print $NF, o
          }'
      done |
      /usr/bin/grep -v -E '^([lL]|_OBJC_|__OBJC_|___block_|__unnamed|GCC_except)' |
      /usr/bin/grep -v -E '\.(once_|n_|nu)(\.[0-9]+)? |block_invoke' | sed -E 's/\.[0-9]+ / /' | sort -u |
      awk '{c[$1]++; w[$1]=w[$1]" "$2} END{for(k in c) if(c[k]>1) print "  " k ":" w[k]}' | sort)
if [ -n "$dup" ]; then echo "check-parts: state defined in more than one object (one copy per part):"; echo "$dup"; rc=1; fi
exp=$(nm -gU "$BIN" | awk '{print $3}' | /usr/bin/grep -v -E '^_OBJC_(CLASS|METACLASS|IVAR|EHTYPE)_\$_' || true)
if [ -n "$exp" ]; then echo "check-parts: exported C symbols (declare shared names with N48_SHARED):"; echo "$exp" | sed 's/^/  /' | head -20; rc=1; fi
[ $rc = 0 ] && echo "check-parts: every state variable has one copy, nothing but the classes is exported"
exit $rc
