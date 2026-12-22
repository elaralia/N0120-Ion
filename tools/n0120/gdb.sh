#!/usr/bin/env bash
# Connect GDB to OpenOCD (tools/n0120/openocd.sh) with the kernel symbols.
#
#   SLOT=A|B            which kernel ELF to load (default A)
#   BUILD=release|debug output flavour (default release)
#   GDB_TARGET=host:port   OpenOCD GDB server (default localhost:3333). When
#                       OpenOCD runs on the Raspberry Pi, use pi.local:3333
#                       (and start it with BIND=0.0.0.0).
#
# Extra arguments go to GDB, e.g. tools/n0120/gdb.sh -ex n0120-reset-kernel

set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SLOT="${SLOT:-A}"
BUILD="${BUILD:-release}"
GDB_TARGET="${GDB_TARGET:-localhost:3333}"
elf="$root/epsilon/epsilon/output/$BUILD/n0120/kernel/kernel.$SLOT.elf"

if [[ ! -f "$elf" ]]; then
  echo "Missing $elf. Build it first: make kernel" >&2
  exit 1
fi

gdb="${GDB:-}"
if [[ -z "$gdb" ]]; then
  for candidate in arm-none-eabi-gdb gdb-multiarch; do
    if command -v "$candidate" >/dev/null; then
      gdb="$candidate"
      break
    fi
  done
fi
if [[ -z "$gdb" ]]; then
  echo "No ARM-capable GDB found (install gdb-multiarch or arm-none-eabi-gdb)." >&2
  exit 1
fi

cd "$root"
exec "$gdb" -q "$elf" \
  -ex "set architecture armv7e-m" \
  -x "$root/tools/n0120/gdb/n0120-kernel.gdb" \
  -ex "target extended-remote $GDB_TARGET" \
  -ex "n0120-help" \
  "$@"
