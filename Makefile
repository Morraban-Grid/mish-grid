CC      ?= gcc
CFLAGS  := -std=c11 -Wall -Wextra -Werror -pedantic -D_POSIX_C_SOURCE=200809L -Iinclude
SANFLAGS := -fsanitize=address,undefined -fno-omit-frame-pointer -g -O0

SRC     := $(wildcard src/*.c)
BUILD   := build

# Library sources shared with unit tests (everything except main.c).
LIB_SRC := $(filter-out src/main.c,$(SRC))
UNIT_SRC := $(wildcard tests/unit/test_*.c)

.PHONY: all san test test-san unit trace audit clean

all: mish

ifeq ($(wildcard src/main.c),)
mish mish-san:
	@echo "mish: src/main.c does not exist yet (the executable arrives in milestone 3)"
else
OBJ     := $(SRC:src/%.c=$(BUILD)/rel/%.o)
SANOBJ  := $(SRC:src/%.c=$(BUILD)/san/%.o)

mish: $(OBJ)
	$(CC) $(CFLAGS) -o $@ $^

mish-san: $(SANOBJ)
	$(CC) $(CFLAGS) $(SANFLAGS) -o $@ $^

$(BUILD)/rel/%.o: src/%.c $(wildcard include/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD)/san/%.o: src/%.c $(wildcard include/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(SANFLAGS) -c -o $@ $<
endif

san: mish-san

# Unit tests: each tests/unit/test_*.c is linked with the library sources and run.
unit:
ifeq ($(strip $(UNIT_SRC)),)
	@echo "unit: no unit tests yet"
else
	@mkdir -p $(BUILD)/unit
	@for t in $(UNIT_SRC); do \
	  name=$$(basename $$t .c); \
	  echo "== $$name"; \
	  $(CC) $(CFLAGS) $(SANFLAGS) -o $(BUILD)/unit/$$name $$t $(LIB_SRC) && $(BUILD)/unit/$$name || exit 1; \
	done
endif

trace:
	tests/check_traceability.sh

audit:
	tests/check_signal_safety.sh

test: all unit trace audit
	MISH=./mish tests/run_tests.sh

test-san: mish-san unit trace audit
	MISH=./mish-san tests/run_tests.sh

clean:
	rm -rf $(BUILD) mish mish-san
