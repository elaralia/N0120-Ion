#pragma once

#include <stdint.h>

/* Lives in userland RAM (the userland writes it, the kernel reads it). */
extern "C" volatile int g_testFailures;

#define USERLAND_DATA __attribute__((section(".userland_bss")))

/* Same shape as Ion::Keyboard::State: an 8-byte class passed by value. */
class TestState {
 public:
  constexpr TestState(uint64_t s = 0) : m_bits(s) {}
  operator uint64_t() const { return m_bits; }

 private:
  uint64_t m_bits;
};
