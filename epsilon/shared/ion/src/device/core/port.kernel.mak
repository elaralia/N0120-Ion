# N0120-Ion — user port of the Ion kernel
#
# Included from shared/ion/epsilon.device.mak right after the upstream
# epsilon.device.kernel.mak. Upstream's list names NumWorks' closed-source
# kernel files. This file replaces that list with the port's own sources.
#
# Paths in _sources_ion_kernel are relative to $(PATH_ion)/src/.
# Suffixes such as ":+A" or ":-kernelassert" are haussmann flavor filters.

ifneq ($(PLATFORM),n0120)
$(error The N0120-Ion kernel port only supports PLATFORM=n0120 (got $(PLATFORM)))
endif

_ion_port_kernel := device/core/device/kernel

_sources_ion_kernel := \
$(addprefix device/shared/boot/, \
  rt0.cpp \
  rt0_no_init_array.cpp \
  ssp.c \
) \
$(addprefix $(_ion_port_kernel)/, \
  main.cpp \
  boot/isr_stm32h.c \
  boot/rt0.cpp \
  drivers/authentication.cpp \
  drivers/backlight.cpp \
  drivers/battery.cpp \
  drivers/circuit_breaker.cpp \
  drivers/circuit_breaker_as.S \
  drivers/clocks.cpp \
  drivers/cortex.cpp \
  drivers/debug.cpp \
  drivers/display.cpp \
  drivers/display_link.cpp \
  drivers/display_panel_dcs.cpp \
  drivers/events.cpp \
  drivers/external_flash.cpp \
  drivers/kernel_header.cpp \
  drivers/keyboard.cpp \
  drivers/led.cpp \
  drivers/mpu.cpp \
  drivers/libc.c \
  drivers/power.cpp \
  drivers/pwm.cpp \
  drivers/stop_mode.cpp \
  drivers/svcall_handler_as.S \
  drivers/svcall_table.cpp \
  drivers/svcall_unimplemented.cpp \
  drivers/system.cpp \
  drivers/timing.cpp \
  drivers/usb.cpp \
  drivers/userland.cpp \
) \
$(addprefix shared/, \
  events.cpp \
  events_modifier.cpp \
  keyboard.cpp \
  keyboard_queue.cpp \
  layout_events/$(ION_variant)/layout_events.cpp \
) \
$(addprefix device/shared/drivers/, \
  base64.cpp \
  serial_number.cpp \
) \
$(addprefix simulator/shared/, \
  crc32.cpp \
)

_ldflags_ion_kernel := \
  -Wl,-T,$(PATH_ion)/src/$(_ion_port_kernel)/flash/kernel_A.ld:+A \
  -Wl,-T,$(PATH_ion)/src/$(_ion_port_kernel)/flash/kernel_B.ld:+B \
  -Wl,-Map,$(OUTPUT_DIRECTORY)/kernel/kernel.A.map:+A \
  -Wl,-Map,$(OUTPUT_DIRECTORY)/kernel/kernel.B.map:+B \
  -L$(PATH_ion)/src/$(_ion_port_kernel)/flash

_lddeps_ion_kernel := \
  $(PATH_ion)/src/$(_ion_port_kernel)/flash/kernel_A.ld:+A \
  $(PATH_ion)/src/$(_ion_port_kernel)/flash/kernel_B.ld:+B \
  $(PATH_ion)/src/$(_ion_port_kernel)/flash/kernel_shared.ld

# Port-private headers (register definitions generated from the STM32H725 SVD
# by tools/device/registers/generate_peripherals.py).
PRIVATE_SFLAGS_ion += \
  -I$(PATH_ion)/src/device/core/device/shared-core/regs

# make kernel-fakeboard: invented pins, only to measure code size.
ifeq ($(N0120_PORT_FAKE_BOARD),1)
PRIVATE_SFLAGS_ion += -DN0120_PORT_FAKE_BOARD=1
endif
ifeq ($(N0120_PORT_FAKE_DISPLAY_SPI),1)
PRIVATE_SFLAGS_ion += -DN0120_PORT_FAKE_DISPLAY_SPI=1
endif
