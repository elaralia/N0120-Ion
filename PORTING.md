# Porting the Ion kernel to the N0120

This is the working guide for the port: what the calculator expects, what the
kernel implements, and how to fill in the board-specific parts.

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

Tightly coupled memories, which the userland doesn't use:

| Range | Owner |
|---|---|
| ITCM `0x00000400`… | `.itcm_text`: the external-flash erase/program routine (must run while that flash is unreadable) |
| DTCM `0x20000000`… | `.dtcm_bss`: circuit-breaker snapshots, flash page buffer, spinner background (~1.7 KiB) |

The TCM sizes assume the option bytes that give the 256 KiB AXI SRAM
`board.h` describes (ITCM ≥ 64 KiB, DTCM 128 KiB fixed on the STM32H725).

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

`drivers/svcall_table.cpp` lists all 60 rows with the handler **and the
stub's C++ type**. A `static_assert` checks every handler against that
type and another checks the row order, so an ABI mismatch is a compile
error. All 57 used SVCs are implemented; numbers 25, 40 and 41 are unused
upstream and go to `svc_unimplemented`. That stub counts its calls, which
`n0120-svc-report` lists.

Pointers coming from the userland are validated (`drivers/userland_memory.h`):
- **writable** means userland RAM (`0x24000000`, ~252 KiB);
- **readable** also includes the memory-mapped external flash.

Not done yet: configuring the MPU before dropping privileges
(`drivers/userland.cpp`). Without it, unprivileged code can still poke
peripheral registers directly. The userland's own USB stack relies on
that.

## 4. What is implemented

The kernel replicates the stock Ion kernel's behaviour as far as the
public sources describe it. Board-independent parts work as written;
board-dependent parts are **inert until configured** (next section).

| Area | Files | How | Board data needed |
|---|---|---|---|
| Boot, faults | `boot/`, `debug.cpp`, `cortex.cpp` | own stack, `.data/.bss`, TCMs, VTOR, FPU, fault capture | none |
| Clocks | `clocks.cpp` | frequencies from RCC; if the PLL runs from an unknown HSE, measured against HSI with LPTIM1 and the crystal rounded to 1 MHz | optional `Clocks::HSEFrequency` |
| Timing | `timing.cpp` | SysTick 1 kHz `millis`; `msleep` = WFI; `usleep` = DWT cycle counter | none |
| Keyboard | `keyboard.cpp` | 9×6 matrix polled every 5 ms from SysTick, 2-scan debounce, into upstream's `Keyboard::Queue` | row and column pins, polarity, optional dedicated ON/OFF pin |
| Events | `events.cpp` + upstream `shared/events*.cpp` | upstream's event logic (repeat, shift/alpha, long press, layout tables) plus device hooks: USB/charge platform events, WFI waiting | none |
| Stall & preemption | `events.cpp` | userland "stalling" after 500 ms without `getEvent`; Home / Back / ON/OFF / any key then load circuit-breaker checkpoints; spinner every 100 ms | none |
| Circuit breaker | `circuit_breaker.cpp`, `circuit_breaker_as.S` | PendSV context switch: saves/restores r4–r11, s16–s31, PSP and a 256-byte stack snapshot per checkpoint (Home, Back, AnyKey) | none |
| Display | `display.cpp`, `display_panel_dcs_fmc.cpp` | clipping, pointer checks, POST pattern, spinner; backend = MIPI DCS over 8080 on FMC (`2A/2B/2C/2E`, TE line) | **controller and bus** (see below), TE pin |
| Backlight | `backlight.cpp` | GPIO on/off, or 1-wire pulse-count dimming (N0110's RT9365 scheme) | pin, mode, levels |
| LED | `led.cpp` | RGB on 3 GPIOs, 16-level software PWM and blinking in SysTick; stock rules (lock for exam mode, NumWorks clearance only, plug/charge colours) | 3 pins, polarity |
| Battery | `battery.cpp` | ADC1/2 (16-bit, PCSEL, BOOST) or ADC3 (12-bit) single conversion, calibration, 8-sample average; 6-level charge with hysteresis | ADC instance + channel, divider ratio, charging pin |
| USB | `usb.cpp` | OTG_HS + embedded FS PHY: USB33 detector, HSI48 + CRS, PA11/PA12 AF10, core reset, device mode, RX FIFO; plug = VBUS pin; DFU hooks | confirm VBUS pin (PA9 assumed) |
| External flash | `external_flash.cpp` | erase (4K/32K/64K, 3- or 4-byte opcodes) and page program from ITCM, interrupts masked; mirrors the bootloader's SPI/QPI setup; refuses writes into the running image; restores XIP; invalidates caches | none (octal/DTR modes refused) |
| Power | `power.cpp` | suspend: display sleep + backlight off, WFI until ON/OFF; standby: WKUP pin, PDDS, reset on wake | wake-up pin index |
| System | `system.cpp`, `authentication.cpp` | RNG (HSI48), reset cause (RCC_RSR), serial number (UID, upstream base64), FCC ID, PCB version, compilation flags, bootloader CRC32, clearance levels | FCC ID / PCB version constants |

Known simplifications compared with stock (all marked `TODO(port)` in
the source):
- **Suspend** stays in Sleep mode (woken every millisecond by SysTick)
  instead of Stop mode with an EXTI wake-up. That is less frugal.
  `Clocks::save/restoreConfiguration` exists for the Stop-mode upgrade.
- **The LED** uses software PWM on GPIOs, not timer PWM.
- **The display backend** only speaks DCS over FMC.
- **No MPU** is configured.

## 5. Filling in `config/port_board.h`

All board knowledge lives in
`epsilon/shared/ion/src/device/core/device/include/n0120/config/port_board.h`.
Each section has a `Configured` flag. While it is `false`, that driver
never touches hardware and reports a neutral value (no key, battery full,
not plugged). This makes it safe to boot the kernel before you know any
pins.

Recommended order, with where the data comes from (`make snapshot` with
the official firmware running):

1. **Keyboard.** In the snapshot, rows are usually open-drain outputs
   (`MODER=01`, `OTYPER=1`) and columns are pulled-up inputs (`MODER=00`,
   `PUPDR=01`). That gives the pin sets, not which key is where. To map
   them: in OpenOCD, `mdw` the column ports' `IDR` while you hold one key.
   Pressing Home must light row 1 / column 0 (`keys.inc` order).
2. **Display.** Find the bus first:
   - FMC: `FMC_BCR1` enabled, and pins in AF12. The address line in AF12
     that is not a data line is D/CX. For a 16-bit bus, `FMC_Ax` gives
     `DataAddress = 0x60000000 | 1 << (x + 1)`.
   - SPI or another bus: a new backend is needed (`display_panel.h` is
     the interface).

   Then identify the controller: send DCS `0x04` (RDDID) from OpenOCD,
   `mww` the command address and `mdh` the data address. Fill in
   `ReadFormat`, then check with the hardware-test app's LCD tests, which
   use `POSTPushMulticolor` and `pullRect`.
3. **Backlight and LED.** Find the remaining GPIO outputs in the snapshot.
   Toggle each candidate from OpenOCD (`mww` on `BSRR`) and watch.
4. **Battery.** An analog pin (`MODER=11`) and the official firmware's
   `ADCx_SQR1` / `PCSEL` give instance and channel. Measure the battery
   with a multimeter, compare with `n0120-status` / `voltage()`, and
   adjust `DividerRatio`. The charge thresholds in `battery.cpp` are
   estimates: tune them against the stock battery icon.
5. **USB.** Confirm PA9 is an input that goes high when plugged.
6. **Power.** Which `WKUPn` pin is ON/OFF: PA0, PA2, PC13 or PC1 on this
   package.

Then run `make kernel-fakeboard` occasionally. It builds with every flag on
and invented pins, only to confirm the kernel still fits. Today that is
~14 KiB of 64 KiB, ~0.55 KiB of the kernel's AXI RAM, 1.7 KiB of DTCM.
It cannot be flashed by mistake: it builds into `output-fakeboard/`, and
`make check` refuses its `FAKEBRD` header.

## 6. Constraints and gotchas

* **64 KiB kernel, ~2.4 KiB of AXI RAM.** The linker fails when either
  overflows. Put larger buffers in DTCM (`KERNEL_DTCM`, `drivers/placement.h`).
* **No static constructors.** `.init_array` must stay empty, and the
  linker enforces it. Use `constexpr` objects, `OMG::GlobalBox` + `init()`,
  or explicit init functions.
* **Code that runs while the external flash is busy** (`KERNEL_RAMFUNC`)
  must not call anything outside ITCM: no library calls, no compiler
  `memcpy`, no `.rodata` tables. Check the disassembly of `.itcm_text`:
  it should contain no `bl`/`blx`.
* **Interrupt priorities** (`drivers/nvic.h`): SysTick 0x40 > SVCall 0x80
  > deferred IRQ 0xC0 > PendSV 0xF0. Anything that draws must run at or
  below SVC priority.
* **GCC 13 LTO:** don't add weak default handlers for symbols that also
  have a strong definition in an assembly file. That crashes the IPA ICF
  pass (see the comment in `debug.cpp`).
* **Hardware breakpoints only.** Code executes from external flash.
* **Version lock.** The kernel refuses a userland whose expected version
  differs (`n0120-launch` shows `VersionMismatch`). Build both from this
  tree.
* **Authentication.** `drivers/authentication.cpp` starts at
  `ThirdParty`. Exam mode and the LED then behave as on any unofficial
  firmware. `NumWorks` enables everything, but makes the exam LED
  meaningless.
* **Don't brick it.** Never erase internal flash sectors or change option
  bytes without a backup. RDP level 2 permanently disables SWD.

## 7. Debug loop

```sh
make -j8 all && make check
make flash-kernel SLOT=B && make flash-userland SLOT=B   # bootloader DFU mode
make openocd                                             # terminal 1
make gdb SLOT=B                                          # terminal 2
(gdb) n0120-reset-kernel        # stops at start() after the bootloader
(gdb) hbreak Ion::Device::Userland::launch
(gdb) continue
(gdb) n0120-status              # clock source/frequency, flash, circuit breaker
(gdb) n0120-launch              # Launched / InvalidHeader / VersionMismatch …
(gdb) n0120-userland-syms       # optional: userland symbols too
(gdb) continue
(gdb) n0120-fault               # after a fault: decoded CFSR/HFSR, faulting pc
```

Reference material: `make reference` (Epsilon 18, last public kernel,
N0110), RM0468 (STM32H72x reference manual), and the generated register
classes in `device/shared-core/regs/stm32h725/`.
