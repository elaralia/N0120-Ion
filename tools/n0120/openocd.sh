#!/usr/bin/env bash
# Start OpenOCD for the N0120 with a Raspberry Pi based SWD probe.
#
#   PROBE=auto        (default) on a Raspberry Pi: GPIO bit-banging
#                     (rpi-native on Pi 1-4, rpi-gpiod on Pi 5);
#                     anywhere else: cmsis-dap
#   PROBE=cmsis-dap   Raspberry Pi Debug Probe / Pico running debugprobe
#   PROBE=rpi-native  OpenOCD on a Pi 1-4 (bcm2835gpio, needs root)
#   PROBE=rpi-gpiod   OpenOCD on any Pi incl. Pi 5 (linuxgpiod)
#
# Other knobs (environment):
#   SWD_KHZ=1000        SWD clock. Lower it (e.g. 200) with long jumper wires.
#   SWCLK_GPIO=11 SWDIO_GPIO=25 SRST_GPIO=18   Pi header wiring (BCM numbers)
#   GPIOCHIP=N          gpiochip for rpi-gpiod (auto-detected on a Pi 5)
#   BIND=0.0.0.0        accept GDB/telnet from other machines (OpenOCD has no
#                       authentication: only do this on a network you trust)
#
# Extra arguments are passed to OpenOCD, e.g.
#   tools/n0120/openocd.sh -f tools/n0120/openocd/n0120-octospi.cfg
#   tools/n0120/openocd.sh -c "init; n0120_attach"

set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cfg="$here/openocd"

model=""
if [[ -r /proc/device-tree/model ]]; then
  model="$(tr -d '\0' </proc/device-tree/model)"
fi

PROBE="${PROBE:-auto}"
if [[ "$PROBE" == auto ]]; then
  if [[ "$model" == *"Raspberry Pi 5"* || "$model" == *"Raspberry Pi 500"* || "$model" == *"Compute Module 5"* ]]; then
    PROBE=rpi-gpiod
  elif [[ "$model" == *"Raspberry Pi"* ]]; then
    PROBE=rpi-native
  else
    PROBE=cmsis-dap
  fi
fi

args=(-s "$cfg")

[[ -n "${SWD_KHZ:-}" ]] && args+=(-c "set N0120_SWD_KHZ ${SWD_KHZ}")
[[ -n "${SWCLK_GPIO:-}" ]] && args+=(-c "set N0120_SWCLK_GPIO ${SWCLK_GPIO}")
[[ -n "${SWDIO_GPIO:-}" ]] && args+=(-c "set N0120_SWDIO_GPIO ${SWDIO_GPIO}")
[[ -n "${SRST_GPIO:-}" ]] && args+=(-c "set N0120_SRST_GPIO ${SRST_GPIO}")

case "$PROBE" in
  rpi-native)
    case "$model" in
      *"Raspberry Pi 4"* | *"Raspberry Pi 400"* | *"Compute Module 4"*)
        base=0xFE000000 coeffs="236181 60" ;;
      *"Raspberry Pi 3"* | *"Zero 2"* | *"Compute Module 3"*)
        base=0x3F000000 coeffs="194938 48" ;;
      *"Raspberry Pi 2"*)
        base=0x3F000000 coeffs="225000 36" ;;
      *"Raspberry Pi"*)
        base=0x20000000 coeffs="113714 28" ;;
      *)
        echo "rpi-native: not running on a recognised Raspberry Pi ('$model')." >&2
        echo "Set PROBE=cmsis-dap for a Debug Probe, or run this on the Pi." >&2
        exit 1 ;;
    esac
    args+=(-c "set N0120_RPI_PERIPHERAL_BASE $base" -c "set N0120_RPI_SPEED_COEFFS {$coeffs}")
    if [[ $EUID -ne 0 ]]; then
      echo "note: bcm2835gpio needs /dev/mem; re-run with sudo if OpenOCD cannot map GPIO." >&2
    fi
    ;;
  rpi-gpiod)
    chip="${GPIOCHIP:-}"
    if [[ -z "$chip" ]] && command -v gpiodetect >/dev/null; then
      # Pi 5 header: pinctrl-rp1. Earlier Pis: pinctrl-bcm2711 / bcm2835.
      chip="$(gpiodetect | awk '/pinctrl-rp1|pinctrl-bcm2/ {sub("gpiochip","",$1); print $1; exit}')"
    fi
    args+=(-c "set N0120_GPIOCHIP ${chip:-0}")
    ;;
  cmsis-dap) ;;
  *)
    echo "Unknown PROBE=$PROBE (cmsis-dap, rpi-native, rpi-gpiod, auto)" >&2
    exit 1 ;;
esac

args+=(-f "probe/$PROBE.cfg" -f n0120.cfg)
[[ -n "${BIND:-}" ]] && args+=(-c "bindto ${BIND}")

echo "N0120: probe=$PROBE ${model:+(host: $model)}" >&2
exec openocd "${args[@]}" "$@"
