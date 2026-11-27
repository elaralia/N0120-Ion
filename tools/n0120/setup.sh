#!/usr/bin/env bash
# Install what N0120-Ion needs to build the kernel/userland and to debug over
# SWD. Debian/Ubuntu/Raspberry Pi OS (apt) and macOS (Homebrew).
#
#   tools/n0120/setup.sh             toolchain + OpenOCD + GDB + Python venv
#   tools/n0120/setup.sh --venv-only only (re)create the Python venv
#
# Epsilon's own tools/setup.sh also installs simulator dependencies; run it
# from epsilon/ if you want to build the simulator.

set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"

install_packages() {
  case "$OSTYPE" in
    linux*)
      sudo apt-get update -y
      sudo apt-get install -y --no-install-recommends \
        build-essential git make pkg-config python3 python3-venv python3-pip \
        gcc-arm-none-eabi binutils-arm-none-eabi libnewlib-arm-none-eabi \
        libstdc++-arm-none-eabi-newlib \
        imagemagick libpng-dev libfreetype6-dev libjpeg-dev \
        openocd gdb-multiarch dfu-util libusb-1.0-0 gpiod qemu-system-arm
      ;;
    darwin*)
      brew install make python3 imagemagick libpng freetype libusb \
        open-ocd dfu-util qemu
      brew install numworks/tap/arm-none-eabi-gcc
      echo "macOS ships GNU Make 3.81; use gmake or add \$(brew --prefix make)/libexec/gnubin to PATH."
      ;;
    *)
      echo "Unsupported OS $OSTYPE: install arm-none-eabi-gcc >= 12, OpenOCD >= 0.12, GDB and Python 3 by hand." >&2
      ;;
  esac
}

create_venv() {
  python3 -m venv "$root/.venv"
  "$root/.venv/bin/pip" install --upgrade pip
  # Same set as epsilon/tools/setup.sh, plus pyusb (tools/device/dfu.py)
  # and six (tools/device/registers/cmsis_svd).
  "$root/.venv/bin/pip" install \
    setuptools lz4 black parse pyelftools pypng pyyaml rich stringcase \
    pyusb six
}

if [[ "${1:-}" != "--venv-only" ]]; then
  install_packages
fi
create_venv

cat <<EOF

Done. Check the toolchain:
  arm-none-eabi-gcc --version   (needs >= 12)
  openocd --version             (needs >= 0.12)

Linux USB access for DFU without sudo: install a udev rule for 0483:a291
(NumWorks) and 2e8a:000c (Raspberry Pi Debug Probe), see docs/raspberry-pi-debugger.md.
EOF
