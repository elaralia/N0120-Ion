#!/usr/bin/env bash
# Fetch the last public Ion kernel sources as a read-only porting reference.
#
# Epsilon 26 does not publish shared/ion/src/device/core (kernel, bootloader,
# privileged drivers). Epsilon version-18 is the last branch whose kernel was
# public. It targets the N0110 (STM32F730), not the N0120 (STM32H725), and
# its userland/kernel ABI differs from version-26 (SVC numbers, headers).
# Use it to see how the drivers were structured, not as drop-in code.
#
# The sources are NumWorks' ("All rights reserved", see NOTICE.md), so they
# are downloaded into third_party/ (git-ignored) rather than committed.

set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
dest="$root/third_party/epsilon-18-reference"
branch="${1:-version-18}"

if [[ -d "$dest/.git" ]]; then
  echo "Updating $dest"
  git -C "$dest" fetch --depth 1 origin "$branch"
  git -C "$dest" checkout -q FETCH_HEAD
else
  mkdir -p "$(dirname "$dest")"
  git clone --depth 1 --branch "$branch" --filter=blob:none --sparse \
    https://github.com/numworks/epsilon.git "$dest"
  git -C "$dest" sparse-checkout set ion/src/device ion/include build/device
fi

cat <<EOF

Reference checked out in $dest
Most useful places:
  ion/src/device/kernel/            kernel main, SVC handler, drivers
  ion/src/device/n0110/kernel/      model-specific kernel bits + linker scripts
  ion/src/device/n0110/shared/      clocks, external flash, keyboard init, USB
  ion/src/device/shared/regs/       hand-written register classes (STM32F7)
EOF
