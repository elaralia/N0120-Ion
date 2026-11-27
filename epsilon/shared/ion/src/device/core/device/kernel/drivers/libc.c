/* Minimal freestanding string/memory functions for the kernel.
 *
 * The upstream "kernel" goal (epsilon/build/rules.device.mak) links
 * liba.armv7m, which only brings setjmp/longjmp: memcpy & co. come from
 * liba's "minimal" flavor, which the kernel goal does not use. Rather than
 * patching the upstream goal, the port provides the few it needs here.
 *
 * Byte loops on purpose: the kernel is size constrained (64 KiB), and these
 * run on small buffers. no-tree-loop-distribute-patterns stops GCC from
 * turning the loops back into calls to themselves. */

#include <stddef.h>
#include <stdint.h>

#define LIBC_FN __attribute__((used, optimize("no-tree-loop-distribute-patterns")))

LIBC_FN void* memcpy(void* dst, const void* src, size_t n) {
  uint8_t* d = (uint8_t*)dst;
  const uint8_t* s = (const uint8_t*)src;
  while (n--) {
    *d++ = *s++;
  }
  return dst;
}

LIBC_FN void* memmove(void* dst, const void* src, size_t n) {
  uint8_t* d = (uint8_t*)dst;
  const uint8_t* s = (const uint8_t*)src;
  if (d < s) {
    while (n--) {
      *d++ = *s++;
    }
  } else if (d > s) {
    d += n;
    s += n;
    while (n--) {
      *--d = *--s;
    }
  }
  return dst;
}

LIBC_FN void* memset(void* dst, int c, size_t n) {
  uint8_t* d = (uint8_t*)dst;
  while (n--) {
    *d++ = (uint8_t)c;
  }
  return dst;
}

LIBC_FN int memcmp(const void* a, const void* b, size_t n) {
  const uint8_t* x = (const uint8_t*)a;
  const uint8_t* y = (const uint8_t*)b;
  for (; n; n--, x++, y++) {
    if (*x != *y) {
      return *x - *y;
    }
  }
  return 0;
}

LIBC_FN size_t strlen(const char* s) {
  const char* p = s;
  while (*p) {
    p++;
  }
  return p - s;
}

LIBC_FN int strncmp(const char* a, const char* b, size_t n) {
  for (; n; n--, a++, b++) {
    if (*a != *b || *a == 0) {
      return (unsigned char)*a - (unsigned char)*b;
    }
  }
  return 0;
}

LIBC_FN size_t strlcpy(char* dst, const char* src, size_t len) {
  size_t srcLength = strlen(src);
  if (len) {
    size_t copyLength = srcLength < len ? srcLength : len - 1;
    memcpy(dst, src, copyLength);
    dst[copyLength] = 0;
  }
  return srcLength;
}

/* AEABI entry points GCC may emit for struct copies / zeroing. */
LIBC_FN void __aeabi_memcpy(void* d, const void* s, size_t n) { memcpy(d, s, n); }
LIBC_FN void __aeabi_memcpy4(void* d, const void* s, size_t n) { memcpy(d, s, n); }
LIBC_FN void __aeabi_memcpy8(void* d, const void* s, size_t n) { memcpy(d, s, n); }
LIBC_FN void __aeabi_memmove(void* d, const void* s, size_t n) { memmove(d, s, n); }
LIBC_FN void __aeabi_memclr(void* d, size_t n) { memset(d, 0, n); }
LIBC_FN void __aeabi_memclr4(void* d, size_t n) { memset(d, 0, n); }
LIBC_FN void __aeabi_memclr8(void* d, size_t n) { memset(d, 0, n); }
