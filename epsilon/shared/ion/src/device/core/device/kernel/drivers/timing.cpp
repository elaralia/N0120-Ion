#include "timing.h"

#include "clocks.h"
#include "cortex.h"
#include "events.h"
#include "keyboard.h"
#include "led.h"
#include "mmio.h"
#include "nvic.h"

namespace Ion {
namespace Device {
namespace Timing {

/* Written only by the SysTick handler (and compensateMaskedInterval with
 * interrupts masked). 64-bit: read it inside a critical section. */
static volatile uint64_t s_millis = 0;
static uint32_t s_cyclesPerMillisecond = 64000;

void init() {
  s_cyclesPerMillisecond = Clocks::coreFrequency() / 1000;
  // SysTick on the processor clock, interrupt every millisecond.
  reg32(Cortex::SYST_RVR) = s_cyclesPerMillisecond - 1;
  reg32(Cortex::SYST_CVR) = 0;
  reg32(Cortex::SYST_CSR) = 0b111;  // CLKSOURCE = CPU | TICKINT | ENABLE
}

void shutdown() { reg32(Cortex::SYST_CSR) = 0; }

void compensateMaskedInterval(uint32_t startCycles) {
  uint32_t elapsedMs = (Clocks::cycles() - startCycles) / s_cyclesPerMillisecond;
  NVIC::CriticalSection cs;
  s_millis = s_millis + elapsedMs;
}

}  // namespace Timing
}  // namespace Device
}  // namespace Ion

namespace Ion {
namespace Timing {

uint64_t millis() {
  Device::NVIC::CriticalSection cs;
  return Device::Timing::s_millis;
}

void usleep(uint32_t us) {
  /* Busy-wait on the cycle counter: precise, and fine for the short delays
   * the userland asks for (it uses msleep for long ones). */
  uint32_t start = Device::Clocks::cycles();
  uint32_t cyclesPerMicrosecond = Device::Clocks::coreFrequency() / 1000000;
  uint64_t target = uint64_t(us) * cyclesPerMicrosecond;
  while (Device::Clocks::cycles() - start < target) {
  }
}

void msleep(uint32_t ms) {
  uint64_t end = millis() + ms;
  while (millis() < end) {
    asm volatile("wfi");  // woken by SysTick at least every millisecond
  }
}

}  // namespace Timing
}  // namespace Ion

/* Heartbeat. Priority NVIC::PrioritySysTick: it preempts SVCs, so keep it
 * short and only touch state designed for it (Keyboard::Queue is). */
extern "C" void systick_handler() {
  Ion::Device::Timing::s_millis = Ion::Device::Timing::s_millis + 1;
  uint32_t now = static_cast<uint32_t>(Ion::Device::Timing::s_millis);
  Ion::Device::Keyboard::tick(now);
  Ion::Device::LED::tick(now);
  Ion::Device::Events::tick(now);
}
