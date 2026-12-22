# Nion

**Nion** is an open kernel for the **NumWorks N0120** (STM32H725), built against
**Epsilon 26**. It targets a calculator whose bootloader is unlocked (it runs
kernels NumWorks didn't sign), debugged over SWD with a **Raspberry Pi**.

Nion is not NumWorks' Ion kernel — it is a clean reimplementation of the
kernel-side half of Ion. Epsilon 26's public tree ships the Ion *userland* but
not `shared/ion/src/device/core/`, which holds the real kernel, bootloader and
privileged drivers. That code is unpublished, so the upstream `kernel` goal
cannot be built. Nion fills that directory with a kernel written from scratch
that implements the same userland↔kernel SVC interface, so the stock Epsilon 26
userland runs on top of it unmodified. Because Epsilon's build expects these
files under `shared/ion/...` and in the `Ion::` C++ namespace, Nion keeps both;
the name "Nion" is the project, not the code's namespaces.

> The git repository and working branch may still be named `N0120-Ion`.

## Status

Nothing here has run on an N0120 yet. Everything below builds, links into
the 64 KiB kernel slot, and passes `make check`. The board-independent core
also passes 22 tests on an emulated Cortex-M7 (`make test-qemu`).

| Piece | State |
|---|---|
| Epsilon 26 (`version-26`, 26.1.0) under `epsilon/` | ✅ git subtree, one build hook |
| Userland `userland.A/B` | ✅ builds unmodified |
| Kernel image layout, reset path, TCMs, MPU privilege separation, fault capture + crash screen | ✅ written; SVC/MPU/fault paths tested in QEMU |
| SVC dispatcher + all 57 used SVCs, signatures checked against the userland stubs at compile time | ✅ written; ABI tested in QEMU |
| Clocks, timing, events and preemption, circuit breaker, external-flash erase/program, USB core, RNG, reset cause, serial number, flags, authentication | ✅ written; circuit breaker tested in QEMU, incl. interrupt-driven loads |
| Keyboard, display (DCS over FMC 16/8-bit or SPI), backlight (GPIO / pulse / PWM), LED (GPIO / timer PWM), battery ADC, VBUS, Stop-mode suspend, standby | ✅ written, **inert until their pins are filled in** in `config/port_board.h` |
| Pins / panel controller of the N0120 | ⏳ need `make snapshot` + probing, see [PORTING.md](PORTING.md) §5 |
| OpenOCD + GDB for Raspberry Pi Debug Probe / Pi GPIO / Pi 5 | ✅ configs parse; not run against a device |

## Quick start

```sh
make setup        # arm-none-eabi-gcc, OpenOCD, gdb-multiarch, dfu-util, Python venv
make -j8 all      # kernel.A/B + userland.A/B (.elf .bin .dfu)
make check        # verify kernel layout + kernel/userland version match
make kernel-fakeboard   # size with every driver enabled (never flash it)
make test-qemu          # kernel core on an emulated Cortex-M7 (22 tests)
```

Outputs are in `epsilon/epsilon/output/release/n0120/`, or `.../debug/...`
with `DEBUG=1`.

With the probe wired up (see [docs/raspberry-pi-debugger.md](docs/raspberry-pi-debugger.md)):

```sh
make backup       # FIRST: dump internal + external flash to backups/
make snapshot     # record how the official firmware set up clocks/GPIO/FMC/OCTOSPI
make openocd      # leave running; PROBE=auto|cmsis-dap|rpi-native|rpi-gpiod
make gdb          # other terminal; then: n0120-reset-kernel, n0120-svc-report, n0120-fault
```

To flash a slot through the bootloader's USB DFU (calculator in DFU/recovery mode):

```sh
make flash-kernel SLOT=B
make flash-userland SLOT=B
```

`make help` lists everything.

## Layout

```
epsilon/                              Epsilon 26, imported with git subtree (upstream code)
  shared/ion/epsilon.device.mak       + 4-line hook including the port's kernel.mak
  shared/ion/src/device/core/         ← THE PORT (missing upstream)
    port.kernel.mak                   kernel source list / linker scripts
    device/kernel/
      boot/       rt0.cpp (reset), isr_stm32h.c (vector table)
      drivers/    svcall_table.cpp (all 60 SVCs), one file per driver
                  (keyboard, display, events, circuit_breaker, external_flash,
                  usb, battery, led, backlight, power, clocks, timing, system)
      flash/      kernel_A.ld, kernel_B.ld, kernel_shared.ld
      main.cpp    driver bring-up, then userland launch
    device/include/n0120/config/port_board.h   ← ALL board-specific values
    device/shared-core/regs/          STM32H725 register classes (generated from ST's SVD)
tools/n0120/
  openocd.sh, gdb.sh                  debug launchers
  openocd/                            n0120.cfg target, probe/*.cfg, n0120-octospi.cfg
  gdb/n0120-kernel.gdb                n0120-* GDB helpers
  check-kernel.py                     image layout checker (make check)
  qemu/                               QEMU test harness (make test-qemu)
  setup.sh, gen-registers.sh, fetch-reference.sh
PORTING.md                            boot contract, SVC ABI, porting roadmap
docs/raspberry-pi-debugger.md         wiring and probe setup
```

## Updating Epsilon

```sh
git subtree pull --prefix=epsilon https://github.com/numworks/epsilon version-26 --squash
```

The only upstream file the port edits is `epsilon/shared/ion/epsilon.device.mak`
(the hook). After a pull, diff `shared/ion/src/device/shared/drivers/svcall.h`
and `include/n0120/config/board.h`. They define the ABI and memory map the
kernel has to match.

## Licensing

See [NOTICE.md](NOTICE.md). Epsilon is © NumWorks ("All rights reserved");
this repository's `LICENSE` (GPLv3) covers only the original port files.
