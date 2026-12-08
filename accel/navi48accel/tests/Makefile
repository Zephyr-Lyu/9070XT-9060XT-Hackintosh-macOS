# host tests of the Navi48Accel aux kext: `make -C accel/navi48accel/tests all`.
#   all       the host test (fast) - BRING_ROOT=<bring-up tree root> compares the two Navi48MetalOps.h copies
#   plants    the planted breaks of the host test (about 1 minute)
#   gates     the planted breaks of the link gates A/B/C and of the host twin (about 5 minutes)
BRING_ROOT ?= ../..
ROOT := ..
HOST_BIN ?= $(or $(TMPDIR),/tmp)/n48accel_host
all:
	clang++ -std=c++17 -Wall -Wextra -Werror -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -I $(ROOT)/src $(ROOT)/tests/host_test.cpp -o $(HOST_BIN)
	cd $(ROOT) && $(HOST_BIN) . $(BRING_ROOT)
plants:
	BRING_ROOT=$(BRING_ROOT) ./plant.sh
gates:
	./gate_plants.sh
.PHONY: all plants gates
