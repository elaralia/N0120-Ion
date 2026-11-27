#include "usb.h"

#include <config/board.h>
#include <config/port_board.h>
#include <ion/src/shared/keyboard.h>
#include <ion/src/shared/keyboard_queue.h>
#include <shared/drivers/kernel_header.h>
#include <shared/drivers/usb.h>
#include <shared/regs/otg.h>
#include <stm32h725/pwr.h>
#include <stm32h725/rcc.h>

#include "clocks.h"
#include "events.h"
#include "gpio.h"
#include "keyboard.h"
#include "mmio.h"
#include "timing.h"

namespace Ion {
namespace Device {

extern const KernelHeader k_kernelHeader;

namespace USB {

namespace BoardUSB = Port::Board::USB;
using Regs::OTG;

static bool s_initialized = false;

static bool configured() { return BoardUSB::Configured; }

/* RM0468 §57 (OTG_HS) with the internal FS PHY, and AN4879. */
void init() {
  if (!configured() || s_initialized) {
    return;
  }
  // 1. USB transceiver supply: enable the VDD33USB level detector.
  reg32<STM32H725::PWR::CR3>() |= 1u << 24;  // USB33DEN (absent from the SVD)
  waitFor(STM32H725::PWR::CR3::k_address, 1u << 26, 1u << 26, 100000);  // USB33RDY

  // 2. 48 MHz kernel clock: HSI48 trimmed by the CRS on USB SOF packets.
  Clocks::enableHSI48();
  auto ccip = STM32H725::RCC::D2CCIP2R::Read();
  ccip.setUSBSEL(3);  // hsi48_ck
  ccip.write();
  reg32<STM32H725::RCC::APB1HENR>() |= 1u << 1;  // CRSEN
  constexpr uint32_t CRS_CR = 0x40008400;
  reg32(CRS_CR) |= (1u << 6) | (1u << 5);  // AUTOTRIMEN | CEN (SYNCSRC resets to USB SOF)

  // 3. Pins: DM/DP alternate function 10, VBUS sense as plain input.
  GPIO::configureAlternate(BoardUSB::DMPin, 10);
  GPIO::configureAlternate(BoardUSB::DPPin, 10);
  GPIO::configureInput(BoardUSB::VbusPin, GPIO::Pull::None);

  // 4. Core clock. The ULPI clock must stay off in sleep (WFI) or the
  //    embedded FS PHY stops working (ST erratum / AN4879).
  reg32<STM32H725::RCC::AHB1ENR>() |= 1u << 25;      // USB1OTGHSEN
  reg32<STM32H725::RCC::AHB1ENR>() &= ~(1u << 26);   // USB1OTGHSULPIEN
  reg32<STM32H725::RCC::AHB1LPENR>() &= ~(1u << 26); // ULPI clock in sleep
  readBack(STM32H725::RCC::AHB1ENR::k_address);

  // 5. Core reset with the FS PHY selected.
  OTG.GUSBCFG()->setPHYSEL(true);
  waitFor(REGS_CONFIG_OTG_BASE_ADDRESS + 0x010, 1u << 31, 1u << 31);  // GRSTCTL.AHBIDL
  OTG.GRSTCTL()->setCSRST(true);
  waitFor(REGS_CONFIG_OTG_BASE_ADDRESS + 0x010, 1u, 0);

  // 6. Transceiver on, VBUS sensing on PA9.
  OTG.GCCFG()->setPWRDWN(true);
  OTG.GCCFG()->setVBDEN(true);

  // 7. Device mode, full speed, soft-disconnected until the userland calls
  //    Ion::USB::enable().
  OTG.GUSBCFG()->setFDMOD(true);
  Ion::Timing::msleep(25);
  OTG.GUSBCFG()->setTRDT(6);  // turnaround for AHB >= 32 MHz with FS PHY
  OTG.DCFG()->setDSPD(OTG::DCFG::DSPD::FullSpeed);
  OTG.DCTL()->setSDIS(true);

  // 8. FIFOs and masks used by the polled userland stack.
  OTG.GRXFSIZ()->setRXFD(128);  // words; the stack sets DIEPTXF0 at 128
  OTG.DIEPMSK()->setXFRCM(true);
  OTG.DAINTMSK()->setIEPM(1);
  OTG.DAINTMSK()->setOEPM(1);
  OTG.GINTSTS()->set(0xFFFFFFFF);  // clear everything
  OTG.GAHBCFG()->setGINTMSK(false);  // polled: no interrupt line

  s_initialized = true;
}

void shutdown() {
  if (!s_initialized) {
    return;
  }
  OTG.DCTL()->setSDIS(true);
  OTG.GCCFG()->setPWRDWN(false);
  reg32<STM32H725::RCC::AHB1ENR>() &= ~(1u << 25);
  s_initialized = false;
}

/* DFU runs in the userland. While it does, it does not ask for events, so
 * keep the stall detector from preempting it (Home would otherwise load a
 * checkpoint in the middle of a firmware write). */
void willExecuteDFU() {
  Events::setStallDetectionEnabled(false);
  slotInfo()->updateKernelHeader();
}

void didExecuteDFU() {
  Ion::Keyboard::Queue::sharedQueue()->flush();
  Ion::Keyboard::resetMemoizedState();
  Events::setStallDetectionEnabled(true);
}

bool shouldInterruptDFU(Ion::Keyboard::State exitKeys, bool bubbleUpEvents) {
  Ion::Keyboard::State state = Keyboard::scanRaw();
  if ((uint64_t(state) & uint64_t(exitKeys)) == 0) {
    return false;
  }
  if (bubbleUpEvents) {
    Ion::Keyboard::keyboardWasScanned(state);
  }
  return true;
}

/* The userland's SlotInfo lives at the start of its RAM (.slot_info). */
SlotInfo* slotInfo() {
  return reinterpret_cast<SlotInfo*>(Board::Config::UserlandSRAMOrigin);
}

void SlotInfo::updateKernelHeader() {
  m_kernelHeaderAddress = const_cast<KernelHeader*>(&k_kernelHeader);
}

}  // namespace USB
}  // namespace Device
}  // namespace Ion

namespace Ion {
namespace USB {

bool isPlugged() {
  if (!Device::USB::configured()) {
    return false;
  }
  return Device::GPIO::read(Device::Port::Board::USB::VbusPin);
}

bool isEnumerated() {
  return Device::USB::s_initialized && Device::Regs::OTG.GINTSTS()->getENUMDNE();
}

}  // namespace USB
}  // namespace Ion
