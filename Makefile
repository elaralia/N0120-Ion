# N0120-Ion: user port of the Epsilon 26 Ion kernel for the NumWorks N0120.
# Thin wrapper around Epsilon's own build (epsilon/epsilon) + debug tooling.
# Run `make help`.

SLOT ?= A
DEBUG ?= 0
PYTHON ?= $(CURDIR)/.venv/bin/python3

BUILD := $(if $(filter 1,$(DEBUG)),debug,release)
EPSILON_DIR := epsilon/epsilon
OUT := $(EPSILON_DIR)/output/$(BUILD)/n0120
EPSILON_MAKE = $(MAKE) -C $(EPSILON_DIR) PLATFORM=n0120 DEBUG=$(DEBUG) PYTHON=$(PYTHON)

# Upstream slot layout (epsilon/shared/ion/src/device/include/n0120/config/board.h)
SLOT_ORIGIN_A := 0x90000000
SLOT_ORIGIN_B := 0x90400000
USERLAND_ORIGIN_A := 0x90010000
USERLAND_ORIGIN_B := 0x90410000

.PHONY: help setup kernel kernel-fakeboard userland all check size test-qemu test-qemu-all flash-kernel flash-userland \
        dfu-list dfu-dump-internal protection openocd gdb backup snapshot octospi-write regs reference clean

help:
	@echo "N0120-Ion — variables: SLOT=A|B (default A), DEBUG=0|1"
	@echo
	@echo "  make setup            install toolchain, OpenOCD, GDB + Python venv"
	@echo "  make kernel           build kernel.A/B .elf .bin .dfu"
	@echo "  make userland         build Epsilon 26 userland.A/B .elf .dfu"
	@echo "  make all              kernel + userland"
	@echo "  make check            sanity-check kernel layout (+ matching userland)"
	@echo "  make size             section sizes of the kernel"
	@echo "  make kernel-fakeboard size of a kernel with every driver enabled (never flash it)"
	@echo "  make test-qemu        run the kernel core (SVC, circuit breaker, MPU, faults) in QEMU"
	@echo
	@echo "  make dfu-list         list calculators in DFU mode"
	@echo "  make flash-kernel     write kernel.SLOT.dfu over USB DFU (bootloader)"
	@echo "  make flash-userland   write userland.SLOT.dfu over USB DFU and jump to it"
	@echo
	@echo "  make openocd          start OpenOCD (PROBE=auto|cmsis-dap|rpi-native|rpi-gpiod)"
	@echo "  make gdb              GDB on kernel.SLOT.elf (GDB_TARGET=host:3333)"
	@echo "  make protection       RDP level and option bytes over SWD (read-only)"
	@echo "  make backup           external (+ internal at RDP 0) flash over SWD to backups/"
	@echo "  make dfu-dump-internal  internal flash over USB DFU (stock firmware, no debugger)"
	@echo "  make snapshot         dump clock/GPIO/FMC/OCTOSPI config of the running firmware"
	@echo "  make octospi-write    EXPERIMENTAL: write kernel.SLOT.bin over SWD"
	@echo
	@echo "  make regs             regenerate STM32H725 register headers from the SVD"
	@echo "  make reference        fetch Epsilon 18 (last public kernel) into third_party/"
	@echo "  make clean"

setup:
	tools/n0120/setup.sh

$(PYTHON):
	@echo "Missing Python venv: run 'make setup' (or tools/n0120/setup.sh --venv-only)" && exit 1

KERNEL_GOALS := $(foreach s,A B,kernel.$s.elf kernel.$s.bin kernel.$s.dfu)
USERLAND_GOALS := $(foreach s,A B,userland.$s.elf userland.$s.dfu)

# "+": pass the jobserver down (make -j8 kernel). "all" is a single sub-make
# so that kernel and userland never race on shared generated files.
kernel: | $(PYTHON)
	+$(EPSILON_MAKE) $(KERNEL_GOALS)

# Invented pins, every driver enabled: only to check the kernel still fits in
# 64 KiB / its RAM. Separate output tree so it can never be flashed by mistake.
kernel-fakeboard: | $(PYTHON)
	+$(EPSILON_MAKE) OUTPUT_ROOT=output-fakeboard N0120_PORT_FAKE_BOARD=1 kernel.A.elf
	+$(EPSILON_MAKE) OUTPUT_ROOT=output-fakeboard-spi N0120_PORT_FAKE_BOARD=1 N0120_PORT_FAKE_DISPLAY_SPI=1 kernel.A.elf
	@for v in output-fakeboard output-fakeboard-spi; do \
	  echo "== $$v"; \
	  arm-none-eabi-size -A -x $(EPSILON_DIR)/$$v/$(BUILD)/n0120/kernel/kernel.A.elf | grep -E '^\.(text|rodata|data|bss|itcm_text|dtcm_bss|fill) '; \
	done
	-@$(PYTHON) tools/n0120/check-kernel.py $(EPSILON_DIR)/output-fakeboard/$(BUILD)/n0120/kernel/kernel.A.elf | grep -E "FAKEBRD|fake"

# Real kernel SVC/circuit-breaker/MPU/fault code on an emulated Cortex-M7.
test-qemu:
	$(MAKE) -C tools/n0120/qemu clean
	$(MAKE) -C tools/n0120/qemu run

test-qemu-all:
	@for o in -O0 -O1 -O2 -O3 -Os; do \
	  echo "== $$o"; \
	  $(MAKE) -s -C tools/n0120/qemu clean && $(MAKE) -s -C tools/n0120/qemu OPT=$$o run | tail -1 || exit 1; \
	done

userland: | $(PYTHON)
	+$(EPSILON_MAKE) $(USERLAND_GOALS)

all: | $(PYTHON)
	+$(EPSILON_MAKE) $(KERNEL_GOALS) $(USERLAND_GOALS)

check: | $(PYTHON)
	@for s in A B; do \
	  u=$(OUT)/userland.$$s.elf; [ -f $$u ] || u=; \
	  $(PYTHON) tools/n0120/check-kernel.py $(OUT)/kernel/kernel.$$s.elf $$u || exit 1; \
	done

size:
	arm-none-eabi-size -A -x $(OUT)/kernel/kernel.$(SLOT).elf

dfu-list: | $(PYTHON)
	cd $(EPSILON_DIR) && $(PYTHON) tools/device/dfu.py -l

# The calculator must be in the bootloader's DFU mode. Prefer writing the
# slot you are not currently running from.
flash-kernel: | $(PYTHON)
	cd $(EPSILON_DIR) && $(PYTHON) tools/device/dfu.py -D output/$(BUILD)/n0120/kernel/kernel.$(SLOT).dfu

flash-userland: | $(PYTHON)
	cd $(EPSILON_DIR) && $(PYTHON) tools/device/dfu.py -s $(USERLAND_ORIGIN_$(SLOT)):leave -D output/$(BUILD)/n0120/userland.$(SLOT).dfu

openocd:
	tools/n0120/openocd.sh

gdb:
	SLOT=$(SLOT) BUILD=$(BUILD) tools/n0120/gdb.sh

protection:
	tools/n0120/openocd.sh -c "init; n0120_protection; shutdown"

# Internal flash (bootloader, pseudo-OTP, trampoline) read through the
# running firmware's DFU: Epsilon's DFU backend serves reads of any address
# (shared/ion/src/device/shared/drivers/dfu_interfaces.cpp). At RDP 1 this
# only works if no debugger has been attached since the last power-on.
dfu-dump-internal:
	@mkdir -p backups
	dfu-util -d 0483:a291 -a 0 -s 0x08000000:0x80000 -U backups/n0120-internal-dfu.bin

backup:
	tools/n0120/openocd.sh -c "init; n0120_backup $(CURDIR)/backups; shutdown"

snapshot:
	@mkdir -p backups
	tools/n0120/openocd.sh -c "init; n0120_snapshot; shutdown" 2>&1 | tee backups/snapshot-$$(date +%Y%m%d-%H%M%S).txt

octospi-write:
	tools/n0120/openocd.sh -f n0120-octospi.cfg \
	  -c "init; n0120_ext_write $(OUT)/kernel/kernel.$(SLOT).bin $(SLOT_ORIGIN_$(SLOT)); shutdown"

regs:
	tools/n0120/gen-registers.sh

reference:
	tools/n0120/fetch-reference.sh

clean:
	+$(EPSILON_MAKE) clean
