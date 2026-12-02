# QNX SDP 8.0 build. First: source <sdp>/qnxsdp-env.sh
#   make -C qnx            # x86_64 (QEMU) and aarch64le
#   make -C qnx ARCHES=x86_64
ARCHES  ?= x86_64 aarch64le
QCC     ?= qcc
ROOT    := ..
CFLAGS  := -O2 -g -Wall -Wextra -std=gnu11 -I$(ROOT)/include -I$(ROOT)/src/qnx
CORE    := $(ROOT)/src/esb_hw.c $(ROOT)/src/wdsup.c $(ROOT)/src/kicker.c
OUT     := out-qnx

all: $(foreach a,$(ARCHES),$(OUT)/$(a)/esbwatch $(OUT)/$(a)/esbctl)

$(OUT)/%/esbwatch: $(ROOT)/src/qnx/esbwatch.c $(ROOT)/src/qnx/esb_bus_qnx.c $(CORE)
	mkdir -p $(dir $@)
	$(QCC) -Vgcc_nto$* $(CFLAGS) -o $@ $^ -l pci

$(OUT)/%/esbctl: $(ROOT)/src/qnx/esbctl.c
	mkdir -p $(dir $@)
	$(QCC) -Vgcc_nto$* $(CFLAGS) -o $@ $^

clean:
	rm -rf $(OUT)

.PHONY: all clean
