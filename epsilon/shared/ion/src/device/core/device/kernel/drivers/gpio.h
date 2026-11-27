#pragma once

/* STM32H7 GPIO helpers (RM0468 §11). Inline: the keyboard scan runs them
 * from the SysTick interrupt every few milliseconds. */

#include <config/port_board.h>
#include <stm32h725/rcc.h>

#include "mmio.h"

namespace Ion {
namespace Device {
namespace GPIO {

using Pin = Port::Board::Pin;

enum class Mode : uint8_t { Input = 0, Output = 1, Alternate = 2, Analog = 3 };
enum class Pull : uint8_t { None = 0, Up = 1, Down = 2 };
enum class Speed : uint8_t { Low = 0, Medium = 1, High = 2, VeryHigh = 3 };

constexpr uint32_t k_firstPortAddress = 0x58020000;  // GPIOA
constexpr uint32_t k_portStride = 0x400;

constexpr uint32_t base(Pin p) { return k_firstPortAddress + p.port * k_portStride; }
constexpr uint32_t MODER = 0x00, OTYPER = 0x04, OSPEEDR = 0x08, PUPDR = 0x0C,
                   IDR = 0x10, ODR = 0x14, BSRR = 0x18, AFRL = 0x20, AFRH = 0x24;

inline void enableClock(Pin p) {
  // RCC_AHB4ENR: GPIOxEN is bit x for ports A..K.
  reg32<STM32H725::RCC::AHB4ENR>() |= (1u << p.port);
  readBack(STM32H725::RCC::AHB4ENR::k_address);  // read back: clock is on before use
}

inline void setField2(uint32_t address, int pin, uint32_t value) {
  reg32(address) = (reg32(address) & ~(3u << (2 * pin))) | (value << (2 * pin));
}

inline void setMode(Pin p, Mode m) {
  setField2(base(p) + MODER, p.number, static_cast<uint32_t>(m));
}
inline void setPull(Pin p, Pull u) {
  setField2(base(p) + PUPDR, p.number, static_cast<uint32_t>(u));
}
inline void setSpeed(Pin p, Speed s) {
  setField2(base(p) + OSPEEDR, p.number, static_cast<uint32_t>(s));
}
inline void setOpenDrain(Pin p, bool openDrain) {
  uint32_t a = base(p) + OTYPER;
  reg32(a) = (reg32(a) & ~(1u << p.number)) | (uint32_t(openDrain) << p.number);
}
inline void setAlternateFunction(Pin p, uint8_t af) {
  uint32_t a = base(p) + (p.number < 8 ? AFRL : AFRH);
  int shift = 4 * (p.number & 7);
  reg32(a) = (reg32(a) & ~(0xFu << shift)) | (uint32_t(af & 0xF) << shift);
}

inline void write(Pin p, bool high) {
  // BSRR: atomic set (bits 0-15) / reset (bits 16-31)
  reg32(base(p) + BSRR) = high ? (1u << p.number) : (1u << (16 + p.number));
}
inline bool read(Pin p) { return (reg32(base(p) + IDR) >> p.number) & 1; }

inline void configureInput(Pin p, Pull pull) {
  enableClock(p);
  setPull(p, pull);
  setMode(p, Mode::Input);
}

inline void configureOutput(Pin p, bool initialHigh, bool openDrain = false,
                            Speed speed = Speed::Low) {
  enableClock(p);
  write(p, initialHigh);  // set the level before the pin starts driving
  setOpenDrain(p, openDrain);
  setSpeed(p, speed);
  setMode(p, Mode::Output);
}

inline void configureAlternate(Pin p, uint8_t af, Speed speed = Speed::VeryHigh,
                               Pull pull = Pull::None) {
  enableClock(p);
  setAlternateFunction(p, af);
  setSpeed(p, speed);
  setPull(p, pull);
  setOpenDrain(p, false);
  setMode(p, Mode::Alternate);
}

/* Lowest-power, safe state. */
inline void configureAnalog(Pin p) {
  enableClock(p);
  setPull(p, Pull::None);
  setMode(p, Mode::Analog);
}

}  // namespace GPIO
}  // namespace Device
}  // namespace Ion
