#pragma once

#include <stdint.h>

namespace Ion {
namespace Device {
namespace Clocks {

/* The kernel keeps the clock tree the bootloader configured (it executes
 * from the external flash, so the bootloader must have set clocks and
 * OCTOSPI up already). init() works out the resulting frequencies:
 *   - from RCC registers when the PLL source is HSI or CSI, or HSE with
 *     Port::Board::Clocks::HSEFrequency known;
 *   - otherwise by timing the core against the 64 MHz HSI (LPTIM1 on per_ck),
 *     then rounding the implied HSE crystal to a whole MHz.
 * See g_clockSource in the debugger to know which path was used. */
void init();

uint32_t coreFrequency();  // CPU (SysTick, DWT cycle counter)
uint32_t hclkFrequency();  // AHB, i.e. most peripherals' bus clock
uint32_t apb1Frequency();  // D2 APB1 (TIMx on APB1 run at 2x if prescaled)

/* Data Watchpoint and Trace cycle counter, enabled by init(). */
void enableCycleCounter();
uint32_t cycles();

/* HSI48: USB and RNG kernel clock. Idempotent. Returns false on timeout. */
bool enableHSI48();

/* Snapshot / restore of the clock tree, for Stop mode (which falls back to
 * HSI and turns the PLLs off). */
void saveConfiguration();
void restoreConfiguration();

}  // namespace Clocks
}  // namespace Device
}  // namespace Ion
