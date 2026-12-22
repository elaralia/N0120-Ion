#include "external_flash.h"

#include <config/board.h>
#include <config/external_flash.h>
#include <shared/drivers/userland_header.h>
#include <string.h>

#include "clocks.h"
#include "cortex.h"
#include "mmio.h"
#include "placement.h"
#include "timing.h"
#include "userland.h"
#include "userland_memory.h"

namespace Ion {
namespace Device {
namespace Flash {

using namespace Board::Config;
namespace FlashConfig = ExternalFlash::Config;

/* Outcome of the last operation, for the debugger:
 *   (gdb) p 'Ion::Device::Flash::g_lastStatus' */
enum class Status : uint32_t {
  None = 0,
  OK,
  Unsupported,     // OCTOSPI mode we do not know how to drive
  Protected,       // overlaps the running image
  OutOfRange,      // not in the external flash / bad sector
  InvalidSource,   // source not readable by the userland
  Timeout,         // flash did not answer
};
volatile Status g_lastStatus = Status::None;

// OCTOSPI1 (RM0468 §24) ---------------------------------------------------

constexpr uint32_t k_ospi = 0x52005000;
constexpr uint32_t CR = 0x000, SR = 0x020, FCR = 0x024, DLR = 0x040, AR = 0x048,
                   DR = 0x050, CCR = 0x100, TCR = 0x108, IR = 0x110, ABR = 0x120;
constexpr uint32_t CR_ABORT = 1u << 1, CR_FMODE_MASK = 3u << 28,
                   CR_FMODE_READ = 1u << 28;
constexpr uint32_t SR_TCF = 1u << 1, SR_FTF = 1u << 2, SR_BUSY = 1u << 5;
constexpr uint32_t FCR_CLEAR_ALL = 0x1B;  // CTEF | CTCF | CSMF | CTOF

/* Everything the ITCM routine needs, prepared by flash code beforehand so
 * that the routine computes nothing and calls nothing. */
struct Operation {
  // Saved memory-mapped configuration
  uint32_t cr, ccr, tcr, ir, abr;
  // CCR values for the command shapes we use
  uint32_t ccrInstruction;          // WREN
  uint32_t ccrInstructionAddress;   // erase
  uint32_t ccrInstructionAddressData;  // page program
  uint32_t ccrInstructionData;      // read status
  uint8_t opcode;
  uint32_t address;  // offset in the flash device
  const uint8_t* data;
  uint32_t length;  // program: 1..256, erase: 0
  uint32_t eraseSpins;
};

KERNEL_DTCM static Operation s_op;
constexpr size_t k_pageSize = 256;
KERNEL_DTCM static uint8_t s_pageBuffer[k_pageSize];

#define OSPI_REG(off) (*reinterpret_cast<volatile uint32_t*>(k_ospi + (off)))
#define OSPI_BYTE(off) (*reinterpret_cast<volatile uint8_t*>(k_ospi + (off)))

KERNEL_RAMFUNC_INLINE bool ramWait(uint32_t mask, uint32_t value, uint32_t spins) {
  while ((OSPI_REG(SR) & mask) != value) {
    if (spins-- == 0) {
      return false;
    }
  }
  return true;
}

KERNEL_RAMFUNC_INLINE bool ramSimpleCommand(const Operation* op, uint32_t ccr,
                                            uint8_t opcode) {
  OSPI_REG(FCR) = FCR_CLEAR_ALL;
  OSPI_REG(CCR) = ccr;
  OSPI_REG(IR) = opcode;  // no address/data phase: starts now
  bool ok = ramWait(SR_TCF, SR_TCF, 1000000);
  OSPI_REG(FCR) = FCR_CLEAR_ALL;
  (void)op;
  return ok;
}

/* Returns 0 on success, 1 on timeout. Runs with interrupts masked, from
 * ITCM, touching only OCTOSPI registers, DTCM (s_op, s_pageBuffer) and its
 * own stack. */
KERNEL_RAMFUNC uint32_t ram_flash_operation(const Operation* op) {
  uint32_t result = 0;

  // Leave memory-mapped mode.
  OSPI_REG(CR) = OSPI_REG(CR) | CR_ABORT;
  ramWait(SR_BUSY, 0, 1000000);
  while (OSPI_REG(CR) & CR_ABORT) {
  }
  uint32_t crWrite = op->cr & ~CR_FMODE_MASK;  // indirect write
  OSPI_REG(CR) = crWrite;
  OSPI_REG(TCR) = op->tcr & ~0x1Fu;  // no dummy cycles for our commands

  // Write Enable (0x06)
  if (!ramSimpleCommand(op, op->ccrInstruction, 0x06)) {
    result = 1;
  }

  if (result == 0) {
    OSPI_REG(FCR) = FCR_CLEAR_ALL;
    if (op->length == 0) {
      // Erase: instruction + address
      OSPI_REG(CCR) = op->ccrInstructionAddress;
      OSPI_REG(IR) = op->opcode;
      OSPI_REG(AR) = op->address;  // starts the command
    } else {
      // Page program: instruction + address + data
      OSPI_REG(DLR) = op->length - 1;
      OSPI_REG(CCR) = op->ccrInstructionAddressData;
      OSPI_REG(IR) = op->opcode;
      OSPI_REG(AR) = op->address;
      for (uint32_t i = 0; i < op->length; i++) {
        if (!ramWait(SR_FTF, SR_FTF, 100000)) {
          result = 1;
          break;
        }
        OSPI_BYTE(DR) = op->data[i];
      }
    }
    if (!ramWait(SR_TCF, SR_TCF, 1000000)) {
      result = 1;
    }
    OSPI_REG(FCR) = FCR_CLEAR_ALL;
  }

  // Poll Read Status Register (0x05) until WIP (bit 0) clears.
  if (result == 0) {
    uint32_t spins = op->eraseSpins;
    while (true) {
      ramWait(SR_BUSY, 0, 100000);
      OSPI_REG(CR) = crWrite | CR_FMODE_READ;
      OSPI_REG(DLR) = 0;
      OSPI_REG(FCR) = FCR_CLEAR_ALL;
      OSPI_REG(CCR) = op->ccrInstructionData;
      OSPI_REG(IR) = 0x05;  // indirect read: starts now
      if (!ramWait(SR_TCF, SR_TCF, 100000)) {
        result = 1;
        break;
      }
      uint8_t status = OSPI_BYTE(DR);
      OSPI_REG(FCR) = FCR_CLEAR_ALL;
      if ((status & 1) == 0) {
        break;
      }
      if (spins-- == 0) {
        result = 1;
        break;
      }
    }
  }

  // Restore memory-mapped mode exactly as configured by the bootloader.
  ramWait(SR_BUSY, 0, 1000000);
  OSPI_REG(CR) = crWrite;
  OSPI_REG(TCR) = op->tcr;
  OSPI_REG(CCR) = op->ccr;
  OSPI_REG(IR) = op->ir;  // has an address phase: does not start a command
  OSPI_REG(ABR) = op->abr;
  OSPI_REG(FCR) = FCR_CLEAR_ALL;
  OSPI_REG(CR) = op->cr;  // FMODE = memory-mapped
  asm volatile("dsb 0xF\n isb 0xF" ::: "memory");
  return result;
}

// Protocol detection ------------------------------------------------------------

/* Fill the CCR templates from the live memory-mapped configuration.
 * Returns false for configurations this driver does not handle. */
static bool prepareProtocol(Operation* op, bool* fourByteAddress) {
  uint32_t cr = OSPI_REG(CR);
  uint32_t ccr = OSPI_REG(CCR);
  if (((cr >> 28) & 3) != 3) {
    return false;  // not memory-mapped: unexpected
  }
  uint32_t imode = ccr & 7;
  bool dtr = ccr & ((1u << 3) | (1u << 11) | (1u << 27));
  uint32_t isize = (ccr >> 4) & 3;
  uint32_t adsize = (ccr >> 12) & 3;
  if (dtr || isize != 0 || (imode != 1 && imode != 3) || adsize < 2) {
    return false;  // octal / DTR / 16-bit instructions: not supported yet
  }
  /* SPI mode (1-line instructions, even if reads are 1-4-4 quad): commands
   * are 1-1-1. QPI mode (4-line instructions): everything is 4-4-4. */
  uint32_t lines = imode;
  op->cr = cr;
  op->ccr = ccr;
  op->tcr = OSPI_REG(TCR);
  op->ir = OSPI_REG(IR);
  op->abr = OSPI_REG(ABR);
  op->ccrInstruction = lines;
  op->ccrInstructionAddress = lines | (lines << 8) | (adsize << 12);
  op->ccrInstructionAddressData = op->ccrInstructionAddress | (lines << 24);
  op->ccrInstructionData = lines | (lines << 24);
  *fourByteAddress = adsize == 3;
  return true;
}

// Protection -----------------------------------------------------------------

static uint32_t s_protectedStart = 0;
static uint32_t s_protectedEnd = 0;

void init() {
  /* Running slot from its start up to the userland's external apps area
   * (kernel, userland code and constants). */
  s_protectedStart = Userland::kernelRunsFromSlotA() ? SlotAOrigin : SlotBOrigin;
  s_protectedEnd = s_protectedStart + ExternalFlashLength / 2;
  uint32_t header = Userland::headerAddress();
  if (UserlandHeader::ValidAddress(header)) {
    s_protectedEnd = reinterpret_cast<uint32_t>(
        reinterpret_cast<const UserlandHeader*>(header)->externalAppsAddressFlash());
  }
}

static bool overlapsProtected(uint32_t start, uint32_t length) {
  return start < s_protectedEnd && start + length > s_protectedStart;
}

static void invalidateCaches(uint32_t address, uint32_t length) {
  constexpr uint32_t CCR_REG = 0xE000ED14, DCIMVAC = 0xE000EF5C, ICIALLU = 0xE000EF50;
  uint32_t ccr = reg32(CCR_REG);
  Cortex::dsb();
  if (ccr & (1u << 16)) {  // D-cache enabled
    for (uint32_t a = address & ~31u; a < address + length; a += 32) {
      reg32(DCIMVAC) = a;
    }
  }
  if (ccr & (1u << 17)) {  // I-cache enabled
    reg32(ICIALLU) = 0;
  }
  Cortex::dsb();
  Cortex::isb();
}

/* Runs one prepared operation with interrupts masked. */
static bool run(Operation* op, uint32_t absoluteAddress, uint32_t length) {
  uint32_t primask;
  asm volatile("mrs %0, primask\n cpsid i" : "=r"(primask)::"memory");
  uint32_t start = Clocks::cycles();
  uint32_t failed = ram_flash_operation(op);
  invalidateCaches(absoluteAddress, length);
  Timing::compensateMaskedInterval(start);
  asm volatile("msr primask, %0" ::"r"(primask) : "memory");
  g_lastStatus = failed ? Status::Timeout : Status::OK;
  return !failed;
}

// Sectors ---------------------------------------------------------------------

struct Sector {
  uint32_t offset;
  uint32_t size;
};

static bool sector(int i, Sector* s) {
  constexpr int n4 = FlashConfig::NumberOf4KSectors;
  constexpr int n32 = FlashConfig::NumberOf32KSectors;
  if (i < 0 || i >= FlashConfig::NumberOfSectors) {
    return false;
  }
  if (i < n4) {
    *s = {uint32_t(i) << 12, 0x1000};
  } else if (i < n4 + n32) {
    *s = {uint32_t(n4) << 12, 0x8000};  // the single 32K sector after them
  } else {
    *s = {uint32_t(i - n4 - n32 + 1) << 16, 0x10000};
  }
  return true;
}

bool EraseSectorWithInterruptions(int i, bool handleInterrupts) {
  (void)handleInterrupts;  // interrupts are always masked while busy
  Sector s;
  if (!sector(i, &s)) {
    g_lastStatus = Status::OutOfRange;
    return false;
  }
  uint32_t absolute = ExternalFlashOrigin + s.offset;
  if (overlapsProtected(absolute, s.size)) {
    g_lastStatus = Status::Protected;
    return false;
  }
  bool fourByte;
  if (!prepareProtocol(&s_op, &fourByte)) {
    g_lastStatus = Status::Unsupported;
    return false;
  }
  // 4K: 0x20 / 0x21, 32K: 0x52 / 0x5C, 64K: 0xD8 / 0xDC (4-byte variants)
  if (s.size == 0x1000) {
    s_op.opcode = fourByte ? 0x21 : 0x20;
  } else if (s.size == 0x8000) {
    s_op.opcode = fourByte ? 0x5C : 0x52;
  } else {
    s_op.opcode = fourByte ? 0xDC : 0xD8;
  }
  s_op.address = s.offset;
  s_op.data = nullptr;
  s_op.length = 0;
  s_op.eraseSpins = 20000000;  // 64K erase: up to ~2 s
  return run(&s_op, absolute, s.size);
}

void MassEraseWithInterruptions(bool handleInterrupts) {
  /* A real chip erase would wipe the running kernel. Erase every sector
   * outside the protected image instead. */
  for (int i = 0; i < FlashConfig::NumberOfSectors; i++) {
    Sector s;
    sector(i, &s);
    if (!overlapsProtected(ExternalFlashOrigin + s.offset, s.size)) {
      EraseSectorWithInterruptions(i, handleInterrupts);
    }
  }
}

bool WriteMemoryWithInterruptions(uint8_t* destination, const uint8_t* source,
                                  size_t length, bool handleInterrupts) {
  (void)handleInterrupts;
  uint32_t dst = reinterpret_cast<uint32_t>(destination);
  if (length == 0) {
    return true;
  }
  if (!UserlandMemory::rangeWithin(dst, length, ExternalFlashOrigin, ExternalFlashLength)) {
    g_lastStatus = Status::OutOfRange;
    return false;
  }
  if (!UserlandMemory::isReadable(source, length)) {
    g_lastStatus = Status::InvalidSource;
    return false;
  }
  if (overlapsProtected(dst, length)) {
    g_lastStatus = Status::Protected;
    return false;
  }
  bool fourByte;
  if (!prepareProtocol(&s_op, &fourByte)) {
    g_lastStatus = Status::Unsupported;
    return false;
  }
  s_op.opcode = fourByte ? 0x12 : 0x02;  // Page Program
  s_op.eraseSpins = 200000;              // page program: < 3 ms
  while (length > 0) {
    // Never cross a 256-byte page boundary in one program command.
    uint32_t offset = dst - ExternalFlashOrigin;
    size_t chunk = k_pageSize - (offset % k_pageSize);
    if (chunk > length) {
      chunk = length;
    }
    // The flash is unreadable during the command: stage the data in DTCM.
    memcpy(s_pageBuffer, source, chunk);
    s_op.address = offset;
    s_op.data = s_pageBuffer;
    s_op.length = chunk;
    if (!run(&s_op, dst, chunk)) {
      return false;
    }
    dst += chunk;
    source += chunk;
    length -= chunk;
  }
  return true;
}

}  // namespace Flash
}  // namespace Device
}  // namespace Ion
