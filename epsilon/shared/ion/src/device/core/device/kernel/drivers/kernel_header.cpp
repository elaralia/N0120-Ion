#include <config/port_board.h>
#include <shared/drivers/kernel_header.h>

/* The userland reads this header through Board::kernelHeader() to obtain the
 * software version and commit hash, and refuses to run if the version does
 * not match the one it was built for (UserlandHeader::m_expectedSoftwareVersion).
 * Keep APP_VERSION in epsilon/epsilon/Makefile in sync for kernel and
 * userland builds. */

#ifndef SOFTWARE_VERSION
#error This file expects SOFTWARE_VERSION to be defined
#endif

#ifndef COMMIT_HASH
#error This file expects COMMIT_HASH to be defined
#endif

namespace Ion {
namespace Device {

constexpr KernelHeader::KernelHeader()
    : m_header(Magic),
      m_softwareVersion{SOFTWARE_VERSION},
#if N0120_PORT_FAKE_BOARD
      /* Size-measurement build with invented pins: mark it so that
       * tools/n0120/check-kernel.py refuses it. */
      m_commitHash{"FAKEBRD"},
#else
      m_commitHash{COMMIT_HASH},
#endif
      m_footer(Magic) {}

/* Declared extern first so that the constexpr definition keeps external
 * linkage: drivers/userland.cpp reads it. */
extern const KernelHeader k_kernelHeader;

constexpr KernelHeader __attribute__((section(".kernel_header"), used))
k_kernelHeader;

static_assert(sizeof(KernelHeader) == 24,
              "kernel_shared.ld assumes a 24-byte KernelHeader");

}  // namespace Device
}  // namespace Ion
