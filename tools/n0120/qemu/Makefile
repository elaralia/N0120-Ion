# QEMU harness for the N0120-Ion kernel's board-independent core.
#   make -C tools/n0120/qemu run     (or `make test-qemu` at the root)
# Builds the REAL kernel sources listed in KERNEL_SOURCES with the same
# compiler flags as the kernel goal, against include/config/board.h (QEMU
# memory map), and runs them on qemu-system-arm -M mps2-an500 (Cortex-M7).

ROOT := $(abspath ../../..)
ION := $(ROOT)/epsilon/shared/ion
DRV := $(ION)/src/device/core/device/kernel/drivers
OUT := $(ROOT)/epsilon/epsilon/output-qemu
QEMU ?= qemu-system-arm

KERNEL_SOURCES := \
  $(DRV)/svcall_handler_as.S \
  $(DRV)/circuit_breaker_as.S \
  $(DRV)/circuit_breaker.cpp \
  $(DRV)/svcall_unimplemented.cpp \
  $(DRV)/debug.cpp \
  $(DRV)/mpu.cpp \
  $(DRV)/libc.c \
  $(ION)/src/shared/keyboard_queue.cpp \
  $(ION)/src/device/shared/boot/ssp.c \
  $(ION)/src/device/userland/drivers/circuit_breaker.cpp

HARNESS_SOURCES := test_kernel.cpp test_userland.cpp test_userland_stubs.cpp

ARCH := -mcpu=cortex-m7 -mfloat-abi=hard -mfpu=fpv5-d16 -mthumb
OPT ?= -Os
SFLAGS := $(ARCH) $(OPT) -ggdb3 -ffreestanding -nostdinc -nostdlib -fdata-sections \
  -ffunction-sections -fstack-protector-strong \
  -DDEBUG=0 -DASSERTIONS=1 -DOPTIMIZE_ASSERTIONS=0 -DEXTERNAL_APPS_API_LEVEL=0 \
  -DPLATFORM_DEVICE -DEMBED_EXTRA_DATA=0 -DDEVELOPMENT=0 -DIN_FACTORY=0 \
  -DION_DISPLAY_WIDTH=320 -DION_DISPLAY_HEIGHT=240 -DION_DISPLAY_BORDER=0 \
  '-DION_DISPLAY_BORDER_COLOR=KDColor::RGB888(0,0,0)' \
  -DION_KEYBOARD_COLUMNS=6 -DION_KEYBOARD_ROWS=9 -DION_KEYBOARD_HAS_ALPHA=1 \
  -DKANDINSKY_FONT_LARGE_FONT=1 -DKANDINSKY_FONT_COMPRESS=1 -DION_VARIANT_EPSILON \
  -I$(CURDIR)/include \
  -I$(ROOT)/epsilon -I$(ROOT)/epsilon/shared \
  -I$(ION)/include -I$(ION)/include/ion/keyboard/epsilon \
  -I$(ROOT)/epsilon/shared/kandinsky/include -I$(ROOT)/epsilon/shared/liba/include \
  -I$(ROOT)/epsilon/shared/libaxx/include -I$(ROOT)/epsilon/shared/omg/include \
  -I$(ION)/src/device/core/device/shared-core/regs \
  -I$(ION)/src/device/core/device/include/n0120 -I$(ION)/src/device/include/n0120 \
  -I$(ION)/src/device -I$(ION)/src/device/shared \
  -I$(ION)/src/device/core/device -I$(ION)/src/device/core/device/shared-core
CXXFLAGS := -std=c++23 -fno-exceptions -fno-rtti -fno-threadsafe-statics -ffp-contract=off \
  -include $(ROOT)/epsilon/poincare/config.epsilon.h
CFLAGS := -std=c11

OBJECTS := $(patsubst $(ROOT)/%,$(OUT)/%.o,$(KERNEL_SOURCES)) \
  $(patsubst %,$(OUT)/harness/%.o,$(HARNESS_SOURCES))

ELF := $(OUT)/kernel_harness.elf

.PHONY: all run clean
all: $(ELF)

$(OUT)/%.cpp.o: $(ROOT)/%.cpp
	@mkdir -p $(@D)
	arm-none-eabi-g++ $(SFLAGS) $(CXXFLAGS) -c $< -o $@
$(OUT)/%.c.o: $(ROOT)/%.c
	@mkdir -p $(@D)
	arm-none-eabi-gcc $(SFLAGS) $(CFLAGS) -c $< -o $@
$(OUT)/%.S.o: $(ROOT)/%.S
	@mkdir -p $(@D)
	arm-none-eabi-gcc $(SFLAGS) -c $< -o $@
$(OUT)/harness/%.cpp.o: %.cpp $(wildcard *.h include/config/*.h)
	@mkdir -p $(@D)
	arm-none-eabi-g++ $(SFLAGS) $(CXXFLAGS) -c $< -o $@

# The userland side shares this ELF with the kernel, so it must not read the
# kernel's __stack_chk_guard (kernel RAM: the MPU would fault, correctly).
# On the calculator the userland is a separate binary with its own canary.
USERLAND_OBJECTS := $(OUT)/harness/test_userland.cpp.o $(OUT)/harness/test_userland_stubs.cpp.o \
  $(OUT)/epsilon/shared/ion/src/device/userland/drivers/circuit_breaker.cpp.o
$(USERLAND_OBJECTS): SFLAGS += -fno-stack-protector

$(ELF): $(OBJECTS) qemu.ld
	arm-none-eabi-g++ $(ARCH) -nostdlib -Wl,--gc-sections -Wl,-T,qemu.ld \
	  -Wl,-Map,$(ELF).map $(OBJECTS) -lgcc -o $@

run: $(ELF)
	timeout 30 $(QEMU) -M mps2-an500 -nographic -monitor none -serial none \
	  -semihosting-config enable=on,target=native,userspace=on -kernel $(ELF)

clean:
	rm -rf $(OUT)
