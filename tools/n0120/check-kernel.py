#!/usr/bin/env python3
"""Sanity-check a built N0120-Ion kernel ELF against the slot layout.

  check-kernel.py KERNEL_ELF [USERLAND_ELF]

Checks the things the bootloader and the userland rely on (see
epsilon/shared/ion/src/device/core/device/kernel/flash/kernel_shared.ld):
  - image starts at the slot origin and is exactly KernelLength (64 KiB)
  - KernelHeader at +8 with both magics and a NUL-terminated version
  - initialisation vector at +0x20: MSP inside kernel RAM, Thumb reset
    handler inside the kernel image
  - SVC table: SVC_NUMBER_OF_CALLS entries, all Thumb, all in the image
  - optional: the userland expects the same software version
"""

import struct
import sys

from elftools.elf.elffile import ELFFile

SLOTS = {0x90000000: "A", 0x90400000: "B"}
KERNEL_LENGTH = 0x10000
KERNEL_HEADER_MAGIC = 0xDEC00DF0
USERLAND_HEADER_MAGIC = 0xDEC0EDFE
KERNEL_SRAM = (0x2403F000, 0x24040000)
SVC_NUMBER_OF_CALLS = 60

errors = []


def check(condition, message):
    print(("  ok    " if condition else "  FAIL  ") + message)
    if not condition:
        errors.append(message)


def load_image(elf):
    """Flash image built from the LMAs of the loadable sections."""
    chunks = []
    for segment in elf.iter_segments():
        if segment["p_type"] == "PT_LOAD" and segment["p_filesz"]:
            chunks.append((segment["p_paddr"], segment.data()))
    start = min(a for a, _ in chunks)
    end = max(a + len(d) for a, d in chunks)
    image = bytearray(b"\xff" * (end - start))
    for address, data in chunks:
        image[address - start : address - start + len(data)] = data
    return start, bytes(image)


def symbol(elf, name):
    table = elf.get_section_by_name(".symtab")
    found = table.get_symbol_by_name(name) if table else None
    return found[0]["st_value"] if found else None


def version_string(raw):
    return raw.split(b"\0", 1)[0].decode("ascii", "replace")


def main():
    if len(sys.argv) not in (2, 3):
        print(__doc__)
        return 2
    with open(sys.argv[1], "rb") as f:
        elf = ELFFile(f)
        origin, image = load_image(elf)
        svc_table = symbol(elf, "k_svcallTable")

    print(f"{sys.argv[1]}")
    check(origin in SLOTS, f"image starts at a slot origin (0x{origin:08x})")
    check(len(image) == KERNEL_LENGTH, f"image is 64 KiB (0x{len(image):x} bytes)")

    header = image[8 : 8 + 24]
    magic_head, version, commit, magic_foot = struct.unpack("<I8s8sI", header)
    check(magic_head == KERNEL_HEADER_MAGIC and magic_foot == KERNEL_HEADER_MAGIC,
          "KernelHeader magics 0xDEC00DF0 at +0x08")
    check(b"\0" in version, f"software version '{version_string(version)}'")
    check(b"\0" in commit, f"commit '{version_string(commit)}'")
    check(version_string(commit) != "FAKEBRD",
          "not a fake-board size build (N0120_PORT_FAKE_BOARD=1 must never be flashed)")

    msp, reset = struct.unpack("<II", image[0x20:0x28])
    end = origin + KERNEL_LENGTH
    check(KERNEL_SRAM[0] < msp <= KERNEL_SRAM[1], f"initial MSP 0x{msp:08x} in kernel SRAM")
    check(reset & 1 and origin <= reset < end, f"reset handler 0x{reset:08x} is Thumb, in the image")

    if svc_table is None:
        check(False, "k_svcallTable symbol present")
    else:
        offset = svc_table - origin
        entries = struct.unpack(f"<{SVC_NUMBER_OF_CALLS}I",
                                image[offset : offset + 4 * SVC_NUMBER_OF_CALLS])
        bad = [i for i, e in enumerate(entries) if not (e & 1 and origin <= e < end)]
        check(not bad, f"{SVC_NUMBER_OF_CALLS} SVC table entries point to Thumb code in the image"
              + (f" (bad: {bad})" if bad else ""))

    if len(sys.argv) == 3:
        with open(sys.argv[2], "rb") as f:
            u_header = ELFFile(f).get_section_by_name(".userland_header")
            u_origin = u_header["sh_addr"]
            u_magic, u_version = struct.unpack("<I8s", u_header.data()[:12])
        check(u_magic == USERLAND_HEADER_MAGIC, f"userland header magic at 0x{u_origin:08x}")
        check(u_origin == origin + KERNEL_LENGTH, "userland sits right after this kernel (same slot)")
        check(version_string(u_version) == version_string(version),
              f"userland expects version '{version_string(u_version)}'")

    print("All checks passed." if not errors else f"{len(errors)} check(s) failed.")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
