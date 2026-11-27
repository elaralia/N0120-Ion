#pragma once

/* ARM semihosting (QEMU -semihosting-config enable=on,userspace=on), usable
 * from privileged and unprivileged code. `static`: each side gets its own
 * copy. A shared inline copy compiled for the kernel (stack protector on)
 * would make the userland read the kernel's canary, which the MPU forbids. */

#include <stdint.h>

namespace Semihosting {

static inline int call(int op, const void* arg) {
  register int r0 asm("r0") = op;
  register const void* r1 asm("r1") = arg;
  asm volatile("bkpt 0xAB" : "+r"(r0) : "r"(r1) : "memory");
  return r0;
}

static inline void write(const char* s) { call(0x04, s); }  // SYS_WRITE0

[[noreturn]] static inline void exit(bool success) {
  // SYS_EXIT; ADP_Stopped_ApplicationExit -> QEMU exit status 0, else 1
  call(0x18, reinterpret_cast<const void*>(success ? 0x20026 : 0x20023));
  while (true) {
  }
}

static inline void writeHex(uint32_t v) {
  char s[11] = {'0', 'x'};
  for (int i = 0; i < 8; i++) {
    s[2 + i] = "0123456789abcdef"[(v >> (28 - 4 * i)) & 0xF];
  }
  s[10] = 0;
  write(s);
}

}  // namespace Semihosting
