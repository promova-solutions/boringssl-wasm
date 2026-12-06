// The string and search functions libcrypto and libssl call. memcpy and memset are not here:
// with bulk-memory, clang emits memory.copy and memory.fill instead of calling them.
#include <stdlib.h>
#include <string.h>

#include "ulibc.h"

ULIBC_WEAK void *memchr(const void *s, int c, size_t n) {
  const unsigned char *p = s;
  for (; n > 0; p++, n--)
    if (*p == (unsigned char)c) return (void *)p;
  return NULL;
}

ULIBC_WEAK int memcmp(const void *a, const void *b, size_t n) {
  const unsigned char *x = a, *y = b;
  for (; n > 0; x++, y++, n--)
    if (*x != *y) return *x - *y;
  return 0;
}

ULIBC_WEAK size_t strlen(const char *s) {
  const char *p = s;
  while (*p) p++;
  return (size_t)(p - s);
}

ULIBC_WEAK char *strchr(const char *s, int c) {
  for (;; s++) {
    if (*s == (char)c) return (char *)s;
    if (*s == 0) return NULL;
  }
}

ULIBC_WEAK int strcmp(const char *a, const char *b) {
  for (; *a && *a == *b; a++, b++) {
  }
  return (unsigned char)*a - (unsigned char)*b;
}

ULIBC_WEAK int strncmp(const char *a, const char *b, size_t n) {
  for (; n > 0; a++, b++, n--) {
    if (*a != *b || *a == 0) return (unsigned char)*a - (unsigned char)*b;
  }
  return 0;
}

ULIBC_WEAK void *bsearch(const void *key, const void *base, size_t n, size_t size,
                         int (*cmp)(const void *, const void *)) {
  const char *lo = base;
  while (n > 0) {
    const char *mid = lo + (n / 2) * size;
    int r = cmp(key, mid);
    if (r == 0) return (void *)mid;
    if (r > 0) {
      lo = mid + size;
      n -= n / 2 + 1;
    } else {
      n /= 2;
    }
  }
  return NULL;
}
