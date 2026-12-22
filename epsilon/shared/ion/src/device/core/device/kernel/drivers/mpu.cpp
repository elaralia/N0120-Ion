#include "mpu.h"

#include <config/board.h>
#include <shared/regs/otg.h>

#include "cortex.h"
#include "mmio.h"

namespace Ion {
namespace Device {
namespace MPU {

using namespace Board::Config;

constexpr bool k_enabled = true;

bool enabled() { return k_enabled; }

// RASR fields (ARMv7-M B3.5.9)
constexpr uint32_t XN = 1u << 28;
constexpr uint32_t AP_NoUnprivileged = 0b001u << 24;   // priv RW, unpriv none
constexpr uint32_t AP_FullAccess = 0b011u << 24;       // RW for both
constexpr uint32_t AP_ReadOnly = 0b110u << 24;         // RO for both
constexpr uint32_t StronglyOrdered = 0;                // TEX=000 C=0 B=0
constexpr uint32_t Device = (1u << 16) | (1u << 18);   // TEX=000 C=0 B=1, shareable
constexpr uint32_t NormalWT = 1u << 17;                // TEX=000 C=1 B=0
constexpr uint32_t NormalWBWA = (1u << 19) | (1u << 17) | (1u << 16);  // TEX=001 C=1 B=1
constexpr uint32_t Enable = 1;

constexpr uint32_t sizeField(uint32_t bytes) {
  uint32_t log2 = 0;
  while ((1u << log2) < bytes) {
    log2++;
  }
  return (log2 - 1) << 1;
}

struct Region {
  uint32_t base;
  uint32_t size;
  uint32_t attributes;
};

constexpr Region k_regions[] = {
    {0x90000000, 0x10000000, XN | AP_NoUnprivileged | StronglyOrdered},
    {ExternalFlashOrigin, ExternalFlashLength, AP_ReadOnly | NormalWBWA},
    {InternalFlashOrigin, InternalFlashLength, AP_ReadOnly | NormalWT},
    {SRAMOrigin, SRAMLength, XN | AP_FullAccess | NormalWBWA},
    {KernelSRAMOrigin, KernelSRAMLength, XN | AP_NoUnprivileged | NormalWBWA},
    {0x60000000, 0x10000000, XN | AP_NoUnprivileged | Device},
    {REGS_CONFIG_OTG_BASE_ADDRESS, 0x40000, XN | AP_FullAccess | Device},
};

constexpr int k_numberOfRegions = sizeof(k_regions) / sizeof(k_regions[0]);
static_assert(k_numberOfRegions <= NumberOfMPUSectors, "board.h allows 8 MPU regions");

constexpr bool regionIsValid(const Region& r) {
  // power-of-two size >= 32 bytes, base aligned on size
  return r.size >= 32 && (r.size & (r.size - 1)) == 0 && (r.base & (r.size - 1)) == 0;
}

constexpr bool allRegionsValid() {
  for (const Region& r : k_regions) {
    if (!regionIsValid(r)) {
      return false;
    }
  }
  return true;
}
static_assert(allRegionsValid(), "MPU regions must be power-of-two sized and aligned");

void disable() {
  Cortex::dsb();
  reg32(Cortex::MPU_CTRL) = 0;
  Cortex::dsb();
  Cortex::isb();
}

void configureForUserland() {
  if (!k_enabled) {
    return;
  }
  uint32_t available = (reg32(Cortex::MPU_TYPE) >> 8) & 0xFF;  // DREGION
  disable();
  for (uint32_t i = 0; i < available; i++) {
    reg32(Cortex::MPU_RNR) = i;
    reg32(Cortex::MPU_RASR) = 0;  // clear whatever the bootloader left
  }
  for (int i = 0; i < k_numberOfRegions && uint32_t(i) < available; i++) {
    const Region& r = k_regions[i];
    reg32(Cortex::MPU_RNR) = i;
    reg32(Cortex::MPU_RBAR) = r.base;
    reg32(Cortex::MPU_RASR) = r.attributes | sizeField(r.size) | Enable;
  }
  // ENABLE | PRIVDEFENA (privileged: default map elsewhere). HFNMIENA = 0:
  // fault handlers run with the default map.
  reg32(Cortex::MPU_CTRL) = (1u << 2) | 1u;
  Cortex::dsb();
  Cortex::isb();
}

}  // namespace MPU
}  // namespace Device
}  // namespace Ion
