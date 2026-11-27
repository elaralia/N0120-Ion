# Porting the Ion kernel to the N0120

This is the working guide for the port: what the calculator expects, what is
already in place, and the order in which to bring up the rest.

Source of truth for every number below: the public Epsilon 26 headers in
`epsilon/shared/ion/src/device/`, mainly `include/n0120/config/board.h`,
`include/n0120/config/boot.h`, `shared/drivers/kernel_header.h`,
`shared/drivers/userland_header.h` and `shared/drivers/svcall.h`.

## 1. The three firmware pieces

```
 internal flash 0x08000000 (512 KiB)        external flash 0x90000000 (8 MiB, OCTOSPI1, XIP)
┌─────────────────────────────┐           ┌──────────── slot A ───────────┬──────── slot B ────────┐
│ bootloader  (closed source, │  jumps to │ kernel (64 KiB) │ userland …  │ kernel │ userland …    │
│ unlocked on your device)    │──────────▶│ ← THIS PORT     │ Epsilon 26  │        │               │
│ pseudo-OTP │ trampoline     │           └─────────────────┴─────────────┴────────┴───────────────┘
└─────────────────────────────┘
```

* **Bootloader**: in internal flash. Sets up clocks, OCTOSPI memory-mapped
  mode and probably the LCD, picks a slot and jumps to that slot's kernel.
  It also offers the USB DFU "recovery" mode. Not part of this port.
* **Kernel**: privileged code, the first 64 KiB of a slot. Owns the
  hardware, handles interrupts, and serves the userland through `svc`.
* **Userland**: Epsilon itself, unprivileged, on the process stack. It
  reaches hardware only through the 60 SVCs.

## 2. What the kernel image must look like

`device/kernel/flash/kernel_shared.ld` produces this layout. `make check`
verifies it on every build:

| Offset in slot | Content | Notes |
|---|---|---|
| `+0x00` | signed payload prefix, 8 B | security level + payload length. Left `0xFF`, the unlocked bootloader should not check it |
| `+0x08` | `KernelHeader`, 24 B | magic `0xDEC00DF0`, `"26.1.0"`, commit hash, magic. The userland reads it at `slot + SignedPayloadLength` |
| `+0x20` | initialisation vector, 145 words | `[0]` initial MSP = `0x2403F400`, `[1]` reset = `start` |
| … | `.text`, `.rodata`, `.data` image | |
| … → `+0xFFFF` | `0xFF` fill | image is exactly `KernelLength` |
| `+0x10000` | userland (`UserlandHeader`, magic `0xDEC0EDFE`) | built by upstream as is |

RAM (AXI SRAM `0x24000000`–`0x2403FFFF`):

| Range | Owner |
|---|---|
| `0x24000000` | userland `.data/.bss`, heap, process stack (32 KiB). The first 16 bytes are the userland's `SlotInfo` |
| `0x2403F000`–`0x2403F3FF` | kernel main stack (1 KiB) |
| `0x2403F400`–`0x2403F643` | relocated vector table (VTOR, 1 KiB aligned) |
| … `0x2403FFFB` | kernel `.data` / `.bss` (about 2.4 KiB left) |
| `0x2403FFFC` | stack-protector canary |

Assumptions to check against **your** bootloader. They follow from the
public headers, but the bootloader source isn't public:

1. It jumps to `vector[1]` of the slot it boots, with the external flash
   memory-mapped. *Check:* `make backup`, then look at the official kernel's
   first 0x40 bytes (`od -A x -t x4 -N 64 backups/n0120-external-*.bin`).
   They should show the same prefix/header/vector shape as
   `epsilon/epsilon/output/release/n0120/kernel/kernel.A.bin`.
2. It doesn't reject a kernel without a valid signature, which is what
   "unlocked" should mean. If yours checks the security-level/length
   words, fill them in `.signed_payload_prefix`.
3. It leaves clocks running. The kernel assumes the clock tree the
   bootloader set up; `make snapshot` records it.

## 3. The SVC ABI (userland → kernel)

Every userland driver function in `shared/ion/src/device/userland/drivers/`
is a `noinline` AAPCS function containing `svc #N`. The kernel side
(`drivers/svcall_handler_as.S`) does this:

1. Checks the caller was thread mode on PSP and that `N < 60`.
2. Reloads `r0–r3`, plus `s0–s15` if the caller had an FP context, from the
   exception frame.
3. Calls `k_svcallTable[N]`, a function with **exactly** the same C++
   signature as the userland stub.
4. Writes `r0`, `r1` and `s0` back to the frame, so the userland sees
   32-bit, 64-bit and float returns. Struct returns go through a pointer in
   `r0` (`SVC_RETURNING_STASH_ADDRESS_IN_R0`) and need nothing special.

To implement an SVC, write the function, put it in its row of
`drivers/svcall_table.cpp`, and add the file to `port.kernel.mak`. A
`static_assert` keeps the rows in SVC-number order. Every row still set to
`UNIMPLEMENTED` returns 0, counts its calls, and halts once in the debugger
(`n0120-svc-report` lists them).

> TODO before trusting third-party userlands: validate userland pointers
> (display buffers, text buffers, flash write sources) and set the MPU
> before dropping privileges (`drivers/userland.cpp`).

## 4. Porting roadmap

Recommended order. Each step gives visible progress on the next. "Stub
file" is the userland side, in `epsilon/shared/ion/src/device/userland/drivers/`.

| # | Area | SVCs | Stub file | Hardware hints |
|---|---|---|---|---|
| 0 | **Boot to userland** | none | | Already written. First hardware milestone: `n0120-reset-kernel`, step to `Userland::launch`, check `n0120-launch` says `Launched` |
| 1 | Timing | `TIMING_MILLIS/MSLEEP/USLEEP` | `timing.cpp` | SysTick 1 kHz (define `systick_handler`); core clock from `make snapshot` (RCC PLL1) |
| 2 | Keyboard + events | `KEYBOARD_SCAN/POP_STATE`, `EVENTS_*` | `keyboard.cpp`, `events.cpp` | Row/column matrix on GPIOs: the snapshot's MODER/PUPDR show which pins are outputs and which are pulled-up inputs. Event logic: `shared/ion/src/shared/events*.cpp`, `keyboard_queue.cpp` |
| 3 | Display | `DISPLAY_*` | `display.cpp` | LCD on FMC (snapshot: FMC BCR1/BTR1 + GPIO AF12 pins). The bootloader has already initialised the panel, so `pushRect` is pixel writes to the FMC data address |
| 4 | Backlight, LED | `BACKLIGHT_*`, `LED_*` | `backlight.cpp`, `led.cpp` | Timer PWM / GPIO, from the snapshot |
| 5 | Battery, USB plug | `BATTERY_*`, `USB_IS_PLUGGED` | `battery.cpp`, `usb_svcall.cpp` | ADC (snapshot ADC1/ADC3), VBUS sense GPIO |
| 6 | Serial, PCB, FCC, random | `SERIAL_NUMBER_COPY`, `PCB_VERSION`, `FCC_ID`, `RANDOM` | | Unique ID `0x1FF1E800`, OTP/pseudo-OTP, RNG peripheral |
| 7 | USB DFU | `USB_*_DFU`, `USB_SHOULD_INTERRUPT` | `usb.cpp` | OTG_HS; the device stack is public: `shared/ion/src/device/shared/usb/` |
| 8 | External flash write | `FLASH_*_WITH_INTERRUPTIONS` | `flash_write_with_interruptions.cpp` | OCTOSPI indirect mode, run from RAM while XIP is off. Needed for Python scripts/storage persistence |
| 9 | Power | `POWER_*`, `RESET_*` | `power.cpp`, `reset_svcall.cpp` | Stop/standby, wake-up on ON/OFF key; `Cortex::resetCore()` exists |
| 10 | Circuit breaker, board, misc | `CIRCUIT_BREAKER_*`, `BOARD_*`, `COMPILATION_FLAGS`, `BOOTLOADER_CRC32` | | Software. The circuit breaker is the HOME/OnOff interrupt used to stop Python scripts |

Reference material:

* `make reference` fetches **Epsilon 18**, the last public kernel. It
  targets the N0110 (STM32F730) and an older ABI, but its driver structure
  (keyboard scanning, display over FMC, USB, external flash) carries over.
  Port the logic, not the code: registers and pins differ.
* `make snapshot` (official firmware running) dumps RCC, every GPIO port,
  FMC, OCTOSPI and ADC registers. It's the stand-in for schematics.
* RM0468 (STM32H723/733/725/735/730 reference manual) and the generated
  register classes in `device/shared-core/regs/stm32h725/`, used like this:
  `auto cr = STM32H725::RCC::CR::Read(); cr.getBits(…);`
* `epsilon/tools/gdb/stm32h725.gdb` (`n0120-regs` in GDB) gives
  `showRCC_CR`-style register printers.

## 5. Constraints and gotchas

* **64 KiB kernel, about 2.4 KiB of RAM.** The linker fails when either
  overflows. `make size` shows usage. `DEBUG=1` kernels are built with
  `-Os` upstream; this port keeps that. If you outgrow the RAM, the D3-domain
  SRAM4 (`0x38000000`, 16 KiB) is a candidate (check its clock in the
  snapshot). You can also change `board.h`, but then only userlands built
  from this tree will fit.
* **No static constructors.** `.init_array` must stay empty, and the linker
  enforces it. Use `constexpr` objects or explicit `init()` calls.
* **Hardware breakpoints only.** Code executes from external flash. OpenOCD
  forces `hbreak`; the Cortex-M7 has 8 comparators.
* **Version lock.** The kernel refuses a userland whose expected version
  differs (`g_launchStatus = VersionMismatch`). Build both from this tree
  (`APP_VERSION` in `epsilon/epsilon/Makefile`).
* **Don't brick it.** Never erase internal flash sectors or change option
  bytes from OpenOCD without a backup. RDP level 2 permanently disables SWD.
  Prefer writing the slot you are *not* running from.
* **Authentication.** `Port::clearanceLevel()` reports `ThirdParty`, which
  disables exam mode and similar features in the userland. Change it in
  `drivers/svcall_table.cpp` if your setup should behave as official.

## 6. Debug loop

```sh
make -j8 all && make check
make flash-kernel SLOT=B && make flash-userland SLOT=B   # bootloader DFU mode
make openocd                                             # terminal 1
make gdb SLOT=B                                          # terminal 2
(gdb) n0120-reset-kernel        # stops at start() after the bootloader
(gdb) hbreak Ion::Device::Userland::launch
(gdb) continue
(gdb) n0120-launch              # Launched / InvalidHeader / VersionMismatch …
(gdb) n0120-userland-syms       # optional: userland symbols too
(gdb) continue                  # first unimplemented SVC halts here
(gdb) n0120-svc-report
(gdb) n0120-fault               # after a fault: decoded CFSR/HFSR, faulting pc
```
