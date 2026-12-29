include loongarch_sc/src/Makefile.testcase

.PHONY: run clean test-c test-a test-b

PYTHON ?= python3

ifndef INCLUDE_DIR
INCLUDE_DIR := ./temu/include
endif
ifndef SRC_DIR
SRC_DIR := ./temu/src
endif
ifndef BUILD_DIR
BUILD_DIR := build/
endif
DEBUG := false

# Compilation flags
CC := gcc
CFLAGS := -I$(INCLUDE_DIR) -I$(INCLUDE_DIR)/cpu -I$(INCLUDE_DIR)/memory -I$(INCLUDE_DIR)/monitor -Wall -Werror
LDFLAGS := -lreadline

# Files to be compiled
SRCS := $(wildcard $(SRC_DIR)/*.c) $(wildcard $(SRC_DIR)/memory/*.c) $(wildcard $(SRC_DIR)/cpu/*.c) $(wildcard $(SRC_DIR)/monitor/*.c)

TEMU_TARGET := temu

ifeq ($(DEBUG), true)
CFLAGS += -g
endif

export	INCLUDE_DIR
export	SRC_DIR
export	BUILD_DIR

# ********************
# Rules of Compilation
# ********************

$(BUILD_DIR)$(TEMU_TARGET): 
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) -o $@ $(SRCS) $(LDFLAGS)

run: $(BUILD_DIR)$(TEMU_TARGET)
	@./$(BUILD_DIR)$(TEMU_TARGET) $(USER_PROGRAM)

# C's command/trace regression tests use test doubles for B's expression and
# watchpoint modules, so they need neither a LoongArch cross-toolchain nor
# libreadline.
test-c:
	$(PYTHON) tests/c/test_c_integration.py

test-a:
	$(PYTHON) tests/a/test_la32_cpu.py

# B's expression/watchpoint regression runs B's C unit test and then the
# command-level integration test using the real B modules, real CPU core,
# C's command layer and only the portable readline stub.
test-b:
	$(PYTHON) tests/b/test_b_integration.py

clean-temu:
	rm -f -r $(BUILD_DIR)

clean:
	rm -f -r $(BUILD_DIR)
	rm -f -r ./loongarch_sc/build
	rm -f -r tests/a/.work
	rm -f -r tests/c/.work
	rm -f -r tests/b/.work
	rm -f -r tests/a/__pycache__ tests/b/__pycache__ tests/c/__pycache__
	rm -f log.txt
	rm -f goldentrace.txt
	rm -f *.bin

