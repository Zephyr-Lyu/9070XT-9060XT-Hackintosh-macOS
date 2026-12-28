# Top-level checks for this repository. Nothing here touches the GPU, the kernel or an
# installed driver: every target builds host programs in temporary folders and runs them.
#
#   make test             all fast host tests (about a minute)
#   make test-translator  the Rust shader translator's test suite (several minutes, needs cargo)
#   make lint             syntax of every shell and Python file; shellcheck when it is installed
#   make check            lint + test + test-translator (what CI runs)
#
# Building the drivers themselves is described in README.md ("Building").

SHELL := /bin/bash
TMP   := $(or $(TMPDIR),/tmp)/rdna4-check

.PHONY: test test-kernel test-framebuffer test-xlat12 test-metal test-accel test-va test-installer test-services \
        test-translator lint check

test: test-kernel test-framebuffer test-xlat12 test-metal test-accel test-va test-installer test-services
	@echo "all host tests passed"

test-kernel:
	@mkdir -p $(TMP)
	clang -std=c11 -Wall -Wextra -Werror kernel/dcn41/tests/aux_ack_test.c kernel/dcn41/dcn41_aux1.c -o $(TMP)/aux_ack_test
	$(TMP)/aux_ack_test
	kernel/navi48-bringup/tests/run_tests.sh

test-framebuffer:
	framebuffer/rdna4fb/tests/run_tests.sh

test-xlat12:
	$(MAKE) -C kernel/xlat12 test BUILD=$(TMP)/xlat12

test-metal:
	metal/navi48metal/run-host-tests.sh

test-accel:
	@mkdir -p $(TMP)
	$(MAKE) -C accel/navi48accel/tests all HOST_BIN=$(TMP)/n48accel_host

test-va:
	$(MAKE) -C video/va-bridge test

test-installer:
	@for t in installer/tests/*.sh; do echo "== $$t"; bash "$$t" || exit 1; done

test-services:
	@mkdir -p $(TMP)
	clang++ -std=c++17 -Wall -Wextra tools/smcnavi48gpu/temperatures_test.cpp -o $(TMP)/smc-temperatures
	$(TMP)/smc-temperatures
	python3 -B services/tests/apps2_test.py
	bash services/tests/vulkan_game_test.sh
	python3 -B tools/adobe-amd/test_mklpatch.py
	python3 -B services/navi48/desktop/test_native_state.py services/navi48/desktop
	python3 -B services/navi48/desktop/test_slow_start.py services/navi48/desktop

test-translator:
	cd translator/metal2vulkan && cargo test --release --workspace

# archive/ is a historical record and is not linted.
lint:
	@fail=0; \
	for f in $$(git ls-files '*.sh' | grep -v '^archive/'); do \
	  case "$$(head -1 "$$f")" in *zsh*) zsh -n "$$f" ;; *) bash -n "$$f" ;; esac || { echo "syntax: $$f"; fail=1; }; \
	done; \
	git ls-files '*.py' | grep -v -e '^archive/' -e '^mesa/' | \
	  PYTHONDONTWRITEBYTECODE=1 xargs python3 -c 'import ast,sys; [ast.parse(open(p).read(), p) for p in sys.argv[1:]]' || fail=1; \
	if command -v shellcheck >/dev/null; then \
	  for f in $$(git ls-files '*.sh' | grep -v '^archive/'); do \
	    case "$$(head -1 "$$f")" in *zsh*) ;; *) echo "$$f" ;; esac; \
	  done | xargs shellcheck --severity=error || fail=1; \
	else echo "shellcheck not installed: skipped"; fi; \
	python3 tools/dev/list-switches.py --check || fail=1; \
	python3 tools/dev/list-boot-switches.py --check || fail=1; \
	python3 tools/dev/check-source-size.py --check || fail=1; \
	python3 tools/dev/check-metal-state.py || fail=1; \
	python3 tools/rdna4-control/check-strings.py || fail=1; \
	python3 tools/release/check-versions.py || fail=1; \
	[ $$fail = 0 ] && echo "lint passed"

check: lint test test-translator
