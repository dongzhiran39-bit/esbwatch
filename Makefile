# Host build: portable core + unit/integration tests + qtest harness.
# The QNX build is in qnx/ (needs QNX SDP 8.0: source qnxsdp-env.sh first).
CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Werror -Iinclude -Isim
CORE    := src/esb_hw.c src/wdsup.c src/kicker.c
SIM     := sim/esb_model.c
TESTS   := build-host/test_esb_hw build-host/test_wdsup build-host/test_integration

all: $(TESTS) build-host/qtest_check

build-host/%: tests/%.c $(CORE) $(SIM) | build-host
	$(CC) $(CFLAGS) -o $@ $^

build-host/qtest_check: tools/qtest_check.c tools/qtest_bus.c $(CORE) | build-host
	$(CC) $(CFLAGS) -Itools -o $@ $^

build-host:
	mkdir -p $@

test: $(TESTS)
	@for t in $(TESTS); do ./$$t || exit 1; done

# Drives QEMU's real i6300esb through esb_hw.c (needs qemu-system-x86_64).
qtest: build-host/qtest_check
	./build-host/qtest_check

clean:
	rm -rf build-host

.PHONY: all test qtest clean
