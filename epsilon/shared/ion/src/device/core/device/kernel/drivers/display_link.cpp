#include "display_link.h"

#include <config/port_board.h>
#include <stm32h725/rcc.h>

#include "gpio.h"
#include "mmio.h"

namespace Ion {
namespace Device {
namespace Display {
namespace Link {

namespace Config = Port::Board::Display;
constexpr bool k_fmc = Config::PanelBus == Config::Bus::FMC8080;
constexpr bool k_spi = Config::PanelBus == Config::Bus::SPI4Wire;

// FMC 8080 -----------------------------------------------------------------

namespace FMC {

/* The FMC bank was set up by the bootloader. Each access to CommandAddress
 * or DataAddress is one bus cycle with D/CX low or high. The MPU maps this
 * window as Device memory (mpu.cpp), so writes are neither cached nor
 * merged. */
template <typename T>
inline volatile T* port(uint32_t address) {
  return reinterpret_cast<volatile T*>(address);
}

inline bool configured() { return Config::CommandAddress != 0 && Config::DataAddress != 0; }

inline void command(uint8_t c) {
  if constexpr (Config::BusIs16Bit) {
    *port<uint16_t>(Config::CommandAddress) = c;
  } else {
    *port<uint8_t>(Config::CommandAddress) = c;
  }
}

inline void data(uint8_t d) {
  if constexpr (Config::BusIs16Bit) {
    *port<uint16_t>(Config::DataAddress) = d;
  } else {
    *port<uint8_t>(Config::DataAddress) = d;
  }
}

inline void pixel(uint16_t p) {
  if constexpr (Config::BusIs16Bit) {
    *port<uint16_t>(Config::DataAddress) = p;
  } else {
    *port<uint8_t>(Config::DataAddress) = p >> 8;
    *port<uint8_t>(Config::DataAddress) = p & 0xFF;
  }
}

inline uint16_t read() {
  if constexpr (Config::BusIs16Bit) {
    return *port<uint16_t>(Config::DataAddress);
  } else {
    return *port<uint8_t>(Config::DataAddress);
  }
}

}  // namespace FMC

// SPI (STM32H7 SPI v2, RM0468 §52) --------------------------------------------

namespace SPI {

struct Instance {
  uint32_t base;
  uint32_t enableRegister;
  uint8_t enableBit;
  uint8_t kernelClock;  // 0: SPI1-3 (D2CCIP1R.SPI123SEL), 1: SPI4/5, 2: SPI6
};

constexpr Instance k_instances[7] = {
    {0, 0, 0, 0},
    {0x40013000, STM32H725::RCC::APB2ENR::k_address, 12, 0},
    {0x40003800, STM32H725::RCC::APB1LENR::k_address, 14, 0},
    {0x40003C00, STM32H725::RCC::APB1LENR::k_address, 15, 0},
    {0x40013400, STM32H725::RCC::APB2ENR::k_address, 13, 1},
    {0x40015000, STM32H725::RCC::APB2ENR::k_address, 20, 1},
    {0x58001400, STM32H725::RCC::APB4ENR::k_address, 5, 2},
};

static_assert(!k_spi || (Config::SPIInstance >= 1 && Config::SPIInstance <= 6),
              "SPIInstance must be 1..6");
constexpr Instance k_spiInstance = k_instances[k_spi ? Config::SPIInstance : 0];
constexpr uint32_t k_base = k_spiInstance.base;
constexpr uint32_t CR1 = 0x00, CR2 = 0x04, CFG1 = 0x08, CFG2 = 0x0C, SR = 0x14,
                   IFCR = 0x18, TXDR = 0x20, RXDR = 0x30;
constexpr uint32_t CR1_SPE = 1u << 0, CR1_CSTART = 1u << 9, CR1_SSI = 1u << 12;
constexpr uint32_t SR_RXP = 1u << 0, SR_TXP = 1u << 1, SR_EOT = 1u << 3,
                   SR_TXC = 1u << 12;
constexpr uint32_t CFG2_COMM_SHIFT = 17;
constexpr uint32_t COMM_TRANSMITTER = 1, COMM_RECEIVER = 2;

inline bool configured() {
  return k_spiInstance.base != 0 && Port::Board::isValid(Config::SPISCKPin) &&
         Port::Board::isValid(Config::SPIMOSIPin) &&
         Port::Board::isValid(Config::DataCommandPin);
}

inline void select(bool selected) {
  if (Port::Board::isValid(Config::ChipSelectPin)) {
    GPIO::write(Config::ChipSelectPin, !selected);
  }
}

inline void setDataCommand(bool isData) { GPIO::write(Config::DataCommandPin, isData); }

inline void setDirection(uint32_t comm, uint32_t size) {
  reg32(k_base + CR1) &= ~CR1_SPE;
  reg32(k_base + CFG2) = (reg32(k_base + CFG2) & ~(3u << CFG2_COMM_SHIFT)) |
                         (comm << CFG2_COMM_SHIFT);
  reg32(k_base + CR2) = size;  // TSIZE (0 = endless)
  reg32(k_base + IFCR) = 0xFF8;  // clear EOT/TXTF/UDR/OVR/... flags
  reg32(k_base + CR1) |= CR1_SPE;
  reg32(k_base + CR1) |= CR1_CSTART;
}

inline void init() {
  reg32(k_spiInstance.enableRegister) |= 1u << k_spiInstance.enableBit;
  readBack(k_spiInstance.enableRegister);
  GPIO::configureAlternate(Config::SPISCKPin, Config::SPIAlternateFunction);
  GPIO::configureAlternate(Config::SPIMOSIPin, Config::SPIAlternateFunction);
  if (Port::Board::isValid(Config::SPIMISOPin)) {
    GPIO::configureAlternate(Config::SPIMISOPin, Config::SPIAlternateFunction);
  }
  GPIO::configureOutput(Config::DataCommandPin, true, false, GPIO::Speed::VeryHigh);
  if (Port::Board::isValid(Config::ChipSelectPin)) {
    GPIO::configureOutput(Config::ChipSelectPin, true, false, GPIO::Speed::VeryHigh);
  }

  constexpr uint32_t CFG2_MASTER = 1u << 22;
  bool alreadyMaster = (reg32(k_base + CR1) & CR1_SPE) && (reg32(k_base + CFG2) & CFG2_MASTER);
  if (!alreadyMaster) {
    reg32(k_base + CR1) &= ~CR1_SPE;
    /* SPI1-3 run from pll1_q by default; if that output is off, fall back
     * to per_ck (HSI by default). */
    if (k_spiInstance.kernelClock == 0 &&
        !(reg32<STM32H725::RCC::PLLCFGR>() & (1u << 17))) {  // DIVQ1EN
      reg32<STM32H725::RCC::CR>() |= (1u << 1) | 1u;        // HSIKERON | HSION
      auto ccip = reg32<STM32H725::RCC::D2CCIP1R>();
      reg32<STM32H725::RCC::D2CCIP1R>() = (ccip & ~(7u << 12)) | (4u << 12);  // SPI123SEL = per_ck
    }
    // 8-bit frames, MBR divider, FIFO threshold 1
    reg32(k_base + CFG1) = (uint32_t(Config::SPIBaudRateExponent & 7) << 28) | 7u;
    uint32_t cfg2 = CFG2_MASTER | (1u << 26) /* SSM */ | (1u << 31) /* AFCNTR */ |
                    (COMM_TRANSMITTER << CFG2_COMM_SHIFT);
    if (Config::SPIMode3) {
      cfg2 |= (1u << 25) | (1u << 24);  // CPOL | CPHA
    }
    reg32(k_base + CFG2) = cfg2;
    reg32(k_base + CR1) = CR1_SSI;  // internal NSS high (master)
  }
  setDirection(COMM_TRANSMITTER, 0);
}

inline void send(uint8_t b) {
  while (!(reg32(k_base + SR) & SR_TXP)) {
  }
  *reinterpret_cast<volatile uint8_t*>(k_base + TXDR) = b;
}

inline void flush() {
  while (!(reg32(k_base + SR) & SR_TXC)) {
  }
}

inline void command(uint8_t c) {
  flush();
  select(true);
  setDataCommand(false);
  send(c);
  flush();
  setDataCommand(true);
}

inline void data(uint8_t d) { send(d); }

inline void pixel(uint16_t p) {
  send(p >> 8);
  send(p & 0xFF);
}

inline void endWrite() {
  flush();
  select(false);
}

inline bool canRead() { return Port::Board::isValid(Config::SPIMISOPin); }

inline bool beginRead(size_t units) {
  if (!canRead() || units == 0 || units > 0xFFFF) {
    return false;
  }
  flush();
  setDirection(COMM_RECEIVER, units);  // clocks exactly `units` bytes in
  return true;
}

inline uint16_t read() {
  for (uint32_t spins = 1000000; spins; spins--) {
    if (reg32(k_base + SR) & SR_RXP) {
      return *reinterpret_cast<volatile uint8_t*>(k_base + RXDR);
    }
  }
  return 0;
}

inline void endRead() {
  for (uint32_t spins = 1000000; spins && !(reg32(k_base + SR) & SR_EOT); spins--) {
  }
  setDirection(COMM_TRANSMITTER, 0);
  select(false);
}

}  // namespace SPI

// Dispatch -------------------------------------------------------------------

bool configured() {
  if (!Config::Configured) {
    return false;
  }
  if constexpr (k_fmc) {
    return FMC::configured();
  } else {
    return SPI::configured();
  }
}

void init() {
  if (!configured()) {
    return;
  }
  if constexpr (k_spi) {
    SPI::init();
  }
}

void command(uint8_t c) {
  if constexpr (k_fmc) {
    FMC::command(c);
  } else {
    SPI::command(c);
  }
}

void data(uint8_t d) {
  if constexpr (k_fmc) {
    FMC::data(d);
  } else {
    SPI::data(d);
  }
}

void pixels(const uint16_t* p, size_t n) {
  while (n--) {
    if constexpr (k_fmc) {
      FMC::pixel(*p++);
    } else {
      SPI::pixel(*p++);
    }
  }
}

void repeated(uint16_t pixel, size_t n) {
  while (n--) {
    if constexpr (k_fmc) {
      FMC::pixel(pixel);
    } else {
      SPI::pixel(pixel);
    }
  }
}

void endWrite() {
  if constexpr (k_spi) {
    SPI::endWrite();
  }
}

bool canRead() {
  if constexpr (k_fmc) {
    return true;
  } else {
    return SPI::canRead();
  }
}

bool beginRead(size_t units) {
  if constexpr (k_fmc) {
    return units > 0;
  } else {
    return SPI::beginRead(units);
  }
}

uint16_t readUnit() {
  if constexpr (k_fmc) {
    return FMC::read();
  } else {
    return SPI::read();
  }
}

void endRead() {
  if constexpr (k_spi) {
    SPI::endRead();
  }
}

}  // namespace Link
}  // namespace Display
}  // namespace Device
}  // namespace Ion
