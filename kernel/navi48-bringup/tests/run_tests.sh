#!/bin/bash
# Host unit tests of the Navi48Bringup kernel extension.
#
# Builds every pure (no kernel headers) test with the host compiler and runs it.
# Nothing here touches the GPU, the kernel or the installed driver.
#
#   tests/run_tests.sh          run the maintained tests (exit 1 if any fails)
#   tests/run_tests.sh --all    also run the tests listed under STALE below
#   tests/run_tests.sh -v       print each test's full output
#   tests/run_tests.sh --only TEXT   run only the tests (of both lists) whose path contains TEXT
#
# Needs: clang/clang++ (Xcode Command Line Tools). Run from anywhere.
set -u
cd "$(dirname "$0")/.." || exit 2
ALL=0; VERBOSE=0; ONLY=
while [ $# -gt 0 ]; do
  case "$1" in
    --all) ALL=1 ;;
    -v) VERBOSE=1 ;;
    --only) [ $# -ge 2 ] || { echo "$0: --only needs a text" >&2; exit 2; }; ONLY=$2; shift ;;
    *) echo "usage: $0 [--all] [-v] [--only TEXT]" >&2; exit 2 ;;
  esac
  shift
done

OUT=$(mktemp -d "${TMPDIR:-/tmp}/n48-kernel-tests.XXXXXX") || exit 2
trap 'rm -rf "${OUT:?}"' EXIT

CXXFLAGS=(-std=c++17 -O1 -g -Wall -Wextra -Wno-missing-field-initializers -pthread
          -Isrc -Isrc/amd -Isrc/dcn -Isrc/fw -Isrc/vendor/rx4darwin -I../dml)

# Display tests link the planner (navi48_rx4_sources.cpp) and AMD's display model (../dml).
DISPLAY=(src/dcn/navi48_rx4_sources.cpp "$OUT/libdml.a")
DCN_CUR=("$OUT/dcn41_dp_cursor.o")
DP4K=("$OUT/libdcn41dp.a" "$OUT/libdml.a")

# test file | extra sources
TESTS=(
  "tests/appallow_test.cpp|"
  "tests/appvis_test.cpp|"
  "tests/audio_path_test.cpp|"
  "tests/hdmi3_mode_test.cpp|"
  "tests/dp2_hdmi_audio_test.cpp|"
  "tests/auto_depth_test.cpp|"
  "tests/boost_test.cpp|"
  "tests/bootarg_cache_test.cpp|"
  "tests/capnotice_test.cpp|"
  "tests/fairq_test.cpp|"
  "tests/fbwake_test.cpp|"
  "tests/console_base_test.cpp|"
  "tests/copywait_test.cpp|"
  "tests/ext_slots_test.cpp|"
  "tests/hdr2_dsc_test.cpp|DP4K"
  "tests/hdr2_caps_test.cpp|"
  "tests/hdr2_retire_test.cpp|"
  "tests/hdr2_look_test.cpp|"
  "tests/log_console_test.cpp|"
  "tests/dp2_i2c_test.cpp|src/dcn/navi48_aux_owner_policy.cpp"
  "tests/idlex_test.cpp|"
  "tests/idle_detail_test.cpp|"
  "tests/dbalign_test.cpp|"
  "tests/s3_floors_test.cpp|"
  "tests/kcprofile_test.cpp|"
  "tests/n44_sensors_test.cpp|"
  "tests/park_test.cpp|"
  "tests/prt_test.cpp|"
  "tests/ptbatch_test.cpp|"
  "tests/quar_test.cpp|"
  "tests/roleswap/roleswap_test.cpp|"
  "tests/pipeswap/pipeswap_test.cpp|"
  "tests/pipeswap/engine_view_test.cpp|"
  "tests/pipeswap/scanx_pair_test.cpp|"
  "tests/pipeswap/engine_rows_test.cpp|"
  "tests/pipeswap/mainmove_test.cpp|"
  "tests/pipeswap/engine_producer_test.cpp|"
  "tests/pipeswap/d2cursor_pair_test.cpp|"
  "tests/pipeswap/extfloor_clock_test.cpp|"
  "tests/s3arm_test.cpp|"
  "tests/s3ev_test.cpp|"
  "tests/vcn_contract_test.cpp|"
  "tests/m6_forget_test.cpp|"
  "tests/m6_arrival_test.cpp|"
  "tests/vcn_dp4k_test.cpp|"
  "tests/vcn_late_answer_test.cpp|"
  "tests/vcn_foreign_test.cpp|"
  "tests/vcn_hint_test.cpp|"
  "tests/vcn_hint_transport_test.cpp|"
  "tests/vcn_idle_test.cpp|"
  "tests/vcn_recover_test.cpp|"
  "tests/ws_hifirst_test.cpp|"
  "tests/xhci_quiesce_test.cpp|"
  "tests/shadow_token_test.cpp|"
  "tests/appident_test.cpp|"
  "tests/wsreserve_test.cpp|"
  "tests/sysscale_test.cpp|"
  "tests/g1/main_rates_abi_test.cpp|"
  "tests/dp2_wake_test.cpp|-I../dcn41"
  "tests/dual_identity_test.cpp|"
  "tests/hdmi_limits_test.cpp|"
  "tests/display_identity_test.cpp|"
  "tests/mainhdmi/mainhdmi_test.cpp|"
  "tests/ports/ports_test.cpp|"
  "tests/ports/hdmi_pick_test.cpp|"
  "tests/ports/foreign_hdmi_test.cpp|"
  "tests/ports/irregular_hdmi_test.cpp|"
  "tests/s986/sessions986_test.cpp|"
  "tests/hevc8k/hevc8k_test.cpp|"
  "tests/uni/fan_test.cpp|"
  "tests/uni/fan_generic_test.cpp|"
  "tests/uni/tune_test.cpp|"
  "tests/uni/tune_live_test.cpp|"
  "tests/uni/app_profile_test.cpp|"
  "tests/uni/card_profile_test.cpp|src/amd/card_profile.cpp src/amd/fw_table.cpp"
  "tests/g2/edid_wide_test.cpp|DISPLAY"
  "tests/g2/scanned_base_test.cpp|DISPLAY"
  "tests/g2/main_why_test.cpp|DISPLAY"
  "tests/g3/main_depth_test.cpp|DISPLAY"
  "tests/hdmi4k/hdmi4k_test.cpp|DISPLAY"
  "tests/hdmi4k/second_sizes_test.cpp|DISPLAY"
  "tests/hp2/hdmic_adopt_test.cpp|DISPLAY"
  "tests/hp2/hdmic_sizes_test.cpp|DISPLAY"
  "tests/hp2/hdmi_route_test.cpp|DISPLAY"
  "tests/hp2/hdmib_route_test.cpp|"
  "tests/hp2/hdmib_rates_test.cpp|DISPLAY"
  "tests/hp1/observe_test.cpp|"
  "tests/hp2/hdmi_test.cpp|"
  "tests/hp1/idle_test.cpp|DISPLAY"
  "tests/hp2/hdmi_boot_slot_test.cpp|DISPLAY"
  "tests/hp3/hdmi_rate_test.cpp|DISPLAY"
  "tests/hp3/idle_base_test.cpp|DISPLAY"
  "tests/dp_cursor_poll_test.cpp|DCN_CUR"
  "tests/dp4k/dyn_profile_test.cpp|DP4K"
  "tests/dp4k/dp4k_pure_test.cpp|DISPLAY"
  "tests/dp4k/vrr_p275mv_test.cpp|"
  "tests/dp4k/smu_tier2_policy_test.cpp|"
  "tests/dp4k/dp_mode2_test.cpp|"
  "tests/dp_want_tick_test.cpp|"
)

# Tests whose expectations predate later driver releases go here until they are updated
# (they build; their failures are known). None at present: keep it that way by updating
# a test's source pins in the same change that moves the code they match.
STALE=()

# Tests that read driver sources only when they are given the source folder as their argument.
WANT_SRC=" tests/g3/main_depth_test.cpp tests/mainhdmi/mainhdmi_test.cpp tests/hp2/hdmib_route_test.cpp tests/ports/foreign_hdmi_test.cpp tests/ports/irregular_hdmi_test.cpp tests/vcn_late_answer_test.cpp "
# Not built here: compute_test.cpp (needs kernel headers), av1/av1_test.cpp and
# av1/wire_test.cpp (need Mesa's AV1 sources), g1/pipe_param_test.cpp (compares
# against an old header kept outside the tree), vcn_test.cpp (needs the VCN 5.0
# firmware file from linux-firmware as its argument).

build_dml() {
  local inc=(-I../dml -I../dml/include -I../dml/vendor/inc -I../dml/vendor/src/inc) d f
  for d in ../dml/vendor/src/dml2_*; do inc+=(-I"$d"); done
  mkdir -p "$OUT/dml"
  for f in ../dml/n48dml.c ../dml/vendor/src/*/*.c; do
    clang -std=c11 -O1 -ffp-contract=off -fno-fast-math -w "${inc[@]}" \
      -c "$f" -o "$OUT/dml/$(echo "${f#../dml/}" | tr / _).o" || return 1
  done
  ar rcs "$OUT/libdml.a" "$OUT"/dml/*.o
}

build_dcn41_cursor() {
  clang -std=c11 -O1 -Wall -Wextra -I../dcn41 \
    -c ../dcn41/dcn41_dp_cursor.c -o "$OUT/dcn41_dp_cursor.o"
}

build_dcn41_dp() {
  mkdir -p "$OUT/dcn41dp"
  local f
  for f in ../dcn41/dcn41_dp_secondary.c ../dcn41/dcn41_dp_profile60.c ../dcn41/dcn41_dp_stream.c \
           ../dcn41/dcn41_dp_cursor.c ../dcn41/dcn41_dp160_modeset.c ../dcn41/dcn41_dp160_restore60.c; do
    clang -std=c11 -O1 -Wall -Wextra -I../dcn41 -I../dml \
      -c "$f" -o "$OUT/dcn41dp/$(basename "$f" .c).o" || return 1
  done
  ar rcs "$OUT/libdcn41dp.a" "$OUT"/dcn41dp/*.o
}

pass=0; fail=0; failed=()
run_one() {   # $1 = "test|extra"
  local t=${1%%|*} extra=${1#*|} name exe log
  local srcs=()
  if [ "$extra" = DISPLAY ]; then srcs=("${DISPLAY[@]}")
  elif [ "$extra" = DCN_CUR ]; then srcs=("${DCN_CUR[@]}")
  elif [ "$extra" = DP4K ]; then srcs=("${DP4K[@]}")
  elif [ -n "$extra" ]; then read -r -a srcs <<< "$extra"; fi
  name=$(echo "${t#tests/}" | tr / _); name=${name%.cpp}
  exe="$OUT/$name"; log="$OUT/$name.log"
  if ! clang++ "${CXXFLAGS[@]}" -o "$exe" "$t" ${srcs[@]+"${srcs[@]}"} > "$log" 2>&1; then
    printf 'BUILD FAIL  %s\n' "$t"; sed 's/^/    /' "$log" | head -20
    fail=$((fail + 1)); failed+=("$t"); return
  fi
  local arg=(); case "$WANT_SRC" in *" $t "*) arg=(src) ;; esac
  if "$exe" ${arg[@]+"${arg[@]}"} >> "$log" 2>&1; then   # from navi48-bringup: some tests read sources
    printf 'pass        %s\n' "$t"; pass=$((pass + 1))
  else
    printf 'FAIL        %s\n' "$t"; tail -5 "$log" | sed 's/^/    /'
    fail=$((fail + 1)); failed+=("$t")
  fi
  [ "$VERBOSE" = 1 ] && sed 's/^/    /' "$log"
  return 0
}

if [ -n "$ONLY" ]; then
  sel=(); need_dml=0; need_dcn_cur=0; need_dcn41=0
  for e in "${TESTS[@]}" ${STALE[@]+"${STALE[@]}"}; do
    case "${e%%|*}" in *"$ONLY"*)
      sel+=("$e")
      [ "${e#*|}" = DISPLAY ] && need_dml=1
      [ "${e#*|}" = DCN_CUR ] && need_dcn_cur=1
      [ "${e#*|}" = DP4K ] && { need_dml=1; need_dcn41=1; }
    ;; esac
  done
  [ ${#sel[@]} -gt 0 ] || { echo "no test path contains '$ONLY'" >&2; exit 2; }
  if [ "$need_dml" = 1 ]; then build_dml || { echo "could not build ../dml for the display tests" >&2; exit 1; }; fi
  if [ "$need_dcn_cur" = 1 ]; then build_dcn41_cursor || { echo "could not build ../dcn41/dcn41_dp_cursor.c" >&2; exit 1; }; fi
  if [ "$need_dcn41" = 1 ]; then build_dcn41_dp || { echo "could not build ../dcn41 for the dp4k tests" >&2; exit 1; }; fi
  for e in "${sel[@]}"; do run_one "$e"; done
  echo "kernel host tests: $pass passed, $fail failed"
  [ "$fail" = 0 ]; exit
fi
build_dml || { echo "could not build ../dml for the display tests" >&2; exit 1; }
build_dcn41_cursor || { echo "could not build ../dcn41/dcn41_dp_cursor.c" >&2; exit 1; }
build_dcn41_dp || { echo "could not build ../dcn41 for the dp4k tests" >&2; exit 1; }
# The generated pipe-exchange table must match the plans it was made from.
if python3 tools/gen-pipeswap.py --check; then printf 'pass        %s\n' "tools/gen-pipeswap.py --check"; pass=$((pass + 1))
else printf 'FAIL        %s\n' "tools/gen-pipeswap.py --check"; fail=$((fail + 1)); failed+=("gen-pipeswap"); fi
for e in "${TESTS[@]}"; do run_one "$e"; done
if [ "$ALL" = 1 ]; then
  echo "--- stale tests (known failures) ---"
  for e in ${STALE[@]+"${STALE[@]}"}; do run_one "$e"; done
fi
echo "kernel host tests: $pass passed, $fail failed"
[ "$fail" = 0 ]
