# Raspberry Pi SWD debugger for the N0120

Three setups are supported. `tools/n0120/openocd.sh` (`make openocd`) picks
one automatically, or set `PROBE=` explicitly.

| `PROBE=` | Hardware | OpenOCD runs on | Driver |
|---|---|---|---|
| `cmsis-dap` | **Raspberry Pi Debug Probe**, or a Pico running [debugprobe](https://github.com/raspberrypi/debugprobe) | your computer (USB) | `cmsis-dap` |
| `rpi-native` | Raspberry Pi 1/2/3/4/Zero GPIO header | the Pi | `bcm2835gpio` (needs root) |
| `rpi-gpiod` | any Pi, **required for the Pi 5** (RP1) | the Pi | `linuxgpiod` |

`PROBE=auto` (the default) picks `rpi-gpiod` on a Pi 5, `rpi-native` on
other Pis, and `cmsis-dap` anywhere else.

## Calculator side

The STM32H725 SWD pins are **PA13 = SWDIO** and **PA14 = SWCLK**. Find the
SWD test points on your N0120 board and confirm each one with a continuity
check to those MCU pins before soldering. Also wire **GND**. NRST is
optional. Without it, OpenOCD resets through `SYSRESETREQ`, which is enough.

* Signals are 3.3 V, the same as the Pi's GPIO and the Debug Probe.
* **Do not connect any 3V3 supply.** The calculator runs from its own
  battery/USB; share ground only.
* Keep the wires short. If you get `DAP init failed` / `SWD ack not OK`,
  lower the clock: `SWD_KHZ=200 make openocd`.

## Raspberry Pi Debug Probe / Pico debugprobe

```
Debug Probe "D" port   →  N0120
  SC (orange)          →  SWCLK (PA14)
  SD (yellow)          →  SWDIO (PA13)
  GND (black)          →  GND
Pico + debugprobe: GP2 = SWCLK, GP3 = SWDIO
```

```sh
PROBE=cmsis-dap make openocd        # default 4000 kHz
```

## OpenOCD on the Pi's GPIO header

Default pins (BCM numbering, OpenOCD's own defaults):

```
Pi header pin 23  GPIO11  →  SWCLK (PA14)
Pi header pin 22  GPIO25  →  SWDIO (PA13)
Pi header pin 20  GND     →  GND
Pi header pin 12  GPIO18  →  NRST   (optional: SRST_GPIO=18)
```

Change them with `SWCLK_GPIO=… SWDIO_GPIO=… SRST_GPIO=…`.

On the Pi (needs OpenOCD 0.12 or later, built with `bcm2835gpio` /
`linuxgpiod`; check with `openocd -c "adapter list; shutdown"`):

```sh
sudo apt install openocd gpiod gdb-multiarch
git clone <this repo> && cd N0120-Ion
sudo PROBE=rpi-native make openocd   # Pi 1-4
PROBE=rpi-gpiod make openocd         # Pi 5 (or any Pi, slower, no root if in group gpio)
```

### Debugging from another computer

Build on your computer, run OpenOCD on the Pi, connect GDB over the network:

```sh
# on the Pi
BIND=0.0.0.0 PROBE=rpi-gpiod make openocd
# on your computer
GDB_TARGET=raspberrypi.local:3333 make gdb SLOT=A
```

OpenOCD has no authentication. Only bind to `0.0.0.0` on a network you
trust, or use an SSH tunnel instead:
`ssh -L 3333:localhost:3333 pi@raspberrypi.local`.

## First connection

```sh
make openocd               # terminal 1, should report a "Cortex-M7 ... processor detected"
telnet localhost 4444      # terminal 2
> n0120_slots              # header magics of both slots, slot info in SRAM
> n0120_snapshot           # or: make snapshot
```

Then **back up both flashes** before writing anything:

```sh
make backup                # backups/n0120-internal-*.bin (512 KiB), n0120-external-*.bin (8 MiB)
```

The backup contains your device's serial/OTP data and your stored scripts:
keep it private (`backups/` is git-ignored).

## USB permissions (Linux)

For DFU (`make flash-kernel`) and the Debug Probe without `sudo`:

```sh
sudo tee /etc/udev/rules.d/60-n0120.rules >/dev/null <<'EOF'
# NumWorks calculator (DFU)
SUBSYSTEM=="usb", ATTR{idVendor}=="0483", ATTR{idProduct}=="a291", MODE="0666"
# Raspberry Pi Debug Probe / Pico debugprobe (CMSIS-DAP)
SUBSYSTEM=="usb", ATTR{idVendor}=="2e8a", ATTR{idProduct}=="000c", MODE="0666"
EOF
sudo udevadm control --reload-rules && sudo udevadm trigger
```

## Writing the external flash over SWD (experimental)

`make octospi-write SLOT=B` uses OpenOCD's `stmqspi` driver on OCTOSPI1. It
attaches without reset, so it reuses the bootloader's OCTOSPI setup, then
erases, writes and verifies `kernel.B.bin` at `0x90400000`. It has not been
tested on an N0120. If `flash probe` fails, use DFU instead. Never write
the slot the core is executing from.
