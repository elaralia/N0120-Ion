#!/usr/bin/env bash
# Regenerate the STM32H725 register headers committed under
#   epsilon/shared/ion/src/device/core/device/shared-core/regs/stm32h725/
# with Epsilon's own generator (epsilon/tools/device/registers), from ST's
# SVD (Apache-2.0, mirrored by modm-io/cmsis-svd-stm32).
#
#   tools/n0120/gen-registers.sh [path/to/STM32H725.svd]

set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
python="${PYTHON:-$root/.venv/bin/python3}"
generator="$root/epsilon/tools/device/registers/generate_peripherals.py"
regs="$root/epsilon/shared/ion/src/device/core/device/shared-core/regs"
svd_url="https://raw.githubusercontent.com/modm-io/cmsis-svd-stm32/main/stm32h7/STM32H725.svd"

work="$root/third_party/svd"
mkdir -p "$work"

svd="${1:-$work/STM32H725.svd}"
if [[ ! -f "$svd" ]]; then
  echo "Downloading $svd_url"
  curl -fsSL -o "$svd" "$svd_url"
fi
svd="$(cd "$(dirname "$svd")" && pwd)/$(basename "$svd")"

# The generator writes into the current directory: give it a fresh one.
out="$(mktemp -d "$work/out.XXXXXX")"
(cd "$out" && "$python" "$generator" "$svd")

# Replace only the generated peripheral directory.
rm -rf -- "${regs:?}/stm32h725"
cp -r "$out/stm32h725" "$regs/stm32h725"
cp "$root/epsilon/tools/device/registers/data/register.h" "$regs/register.h"
echo "Updated $regs/stm32h725 ($(ls "$regs/stm32h725" | wc -l) peripherals)."
echo "GDB helpers generated in $out/stm32h725.gdb (upstream ships the same in epsilon/tools/gdb/)."
