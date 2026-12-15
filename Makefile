# Tactile: virtio multitouch driver for QNX 8.0
#
#   make            build for QNX (needs QNX SDP 8.0: source qnxsdp-env.sh first)
#   make test       host unit tests (any Linux/macOS with a C compiler)
#   make check-qnx  compile the QNX sources against tests/qnx-shim (no SDP needed)
#   make dist       package the QNX build and target files as build/tactile-<version>-<arch>.tar.gz
#   make clean

ARCH    ?= x86_64
QCC     ?= qcc -Vgcc_nto$(ARCH)
CFLAGS  ?= -O2 -g -Wall -Wextra -std=gnu11
OUT     := build/$(ARCH)

CORE    := src/vinput.c src/virtq.c
XPORT   := src/virtio_pci.c src/virtio_mmio.c src/osdep_qnx.c src/log.c
DRV     := src/mtouch_virtio.c src/stats.c $(XPORT) $(CORE)

all: $(OUT)/libmtouch-virtio.so $(OUT)/tactile-probe $(OUT)/tactile-guard $(OUT)/tactile-verify $(OUT)/fingerpaint

$(OUT):
	mkdir -p $@

$(OUT)/libmtouch-virtio.so: $(DRV) src/*.h | $(OUT)
	$(QCC) $(CFLAGS) -shared -fPIC -o $@ $(DRV) -lpci -linputevents -lslog2

$(OUT)/tactile-probe: tools/tactile-probe.c $(XPORT) $(CORE) src/*.h | $(OUT)
	$(QCC) $(CFLAGS) -o $@ tools/tactile-probe.c $(XPORT) $(CORE) -lpci -lslog2

$(OUT)/tactile-guard: tools/tactile-guard.c | $(OUT)
	$(QCC) $(CFLAGS) -o $@ tools/tactile-guard.c

$(OUT)/tactile-verify: tools/tactile-verify.c | $(OUT)
	$(QCC) $(CFLAGS) -o $@ tools/tactile-verify.c

$(OUT)/fingerpaint: apps/fingerpaint.c | $(OUT)
	$(QCC) $(CFLAGS) -o $@ apps/fingerpaint.c -lscreen

# ---- host checks (no QNX needed) ----
HOSTCC     ?= cc
HOSTCFLAGS := -O1 -g -Wall -Wextra -Werror -std=gnu11 -fsanitize=address,undefined

test: build/host/test_vinput build/host/test_virtq build/host/test_driver build/host/tactile-guard build/host/tactile-verify
	build/host/test_vinput
	build/host/test_virtq
	build/host/test_driver
	python3 host/gesture.py --unit
	python3 host/tactile_mcp.py --unit
	python3 host/tactile_lab.py --unit
	sh tests/test_guard.sh build/host/tactile-guard
	python3 tests/test_record.py build/host/tactile-verify

build/host/test_%: tests/test_%.c $(CORE) src/*.h
	mkdir -p build/host
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $< $(CORE)

build/host/tactile-guard: tools/tactile-guard.c
	mkdir -p build/host
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $<

# tactile-verify only needs mtouch_event_t from QNX, so it runs on the host too.
build/host/tactile-verify: tools/tactile-verify.c tests/qnx-shim/input/event_types.h
	mkdir -p build/host
	$(HOSTCC) $(HOSTCFLAGS) -Itests/qnx-shim -o $@ $<

# The real driver glue on the host: fake device below, fake mtouch above.
build/host/test_driver: tests/test_driver.c src/mtouch_virtio.c src/stats.c src/log.c $(CORE) src/*.h tests/qnx-shim/*/*.h
	mkdir -p build/host
	$(HOSTCC) $(HOSTCFLAGS) -Wno-unused-parameter -Itests/qnx-shim -D_GNU_SOURCE -D_LARGEFILE64_SOURCE \
		-pthread -o $@ tests/test_driver.c src/stats.c src/log.c $(CORE)

# Type-check the QNX-only files against minimal stand-ins of the QNX headers,
# written from the QNX 8.0 docs. Catches typos and signature mistakes early;
# the real proof is `make` with the SDP.
SHIM := -Itests/qnx-shim -D__QNXNTO__ -D_GNU_SOURCE -D_LARGEFILE64_SOURCE -std=gnu11 -Wall -Wextra -Werror -fsyntax-only
check-qnx:
	$(HOSTCC) $(SHIM) src/mtouch_virtio.c
	$(HOSTCC) $(SHIM) src/virtio_pci.c
	$(HOSTCC) $(SHIM) src/virtio_mmio.c
	$(HOSTCC) $(SHIM) src/osdep_qnx.c
	$(HOSTCC) $(SHIM) src/stats.c
	$(HOSTCC) $(SHIM) src/log.c
	$(HOSTCC) $(SHIM) tools/tactile-probe.c
	$(HOSTCC) $(SHIM) tools/tactile-verify.c
	$(HOSTCC) $(SHIM) tools/tactile-guard.c
	$(HOSTCC) $(SHIM) apps/fingerpaint.c
	@echo "check-qnx: QNX sources type-check against the shim"

# End-to-end: QEMU virtio-multitouch -> Linux guest -> src/vinput.c, checked
# against gestures sent over QMP. Needs qemu-system-x86_64 and a host kernel.
e2e:
	python3 tests/e2e/run.py

# One archive to copy to a target: unpack it there and run install.sh.
VERSION := $(shell git describe --tags --always 2>/dev/null || echo dev)
DIST    := build/tactile-$(VERSION)-$(ARCH)
BINS    := $(OUT)/libmtouch-virtio.so $(OUT)/tactile-probe $(OUT)/tactile-guard $(OUT)/tactile-verify $(OUT)/fingerpaint
dist: $(BINS)
	rm -rf $(DIST)
	mkdir -p $(DIST)
	cp $(BINS) target/* LICENSE $(DIST)/
	tar -C build -czf $(DIST).tar.gz $(notdir $(DIST))
	@echo "dist: $(DIST).tar.gz"

clean:
	rm -rf build

.PHONY: all test check-qnx e2e dist clean
