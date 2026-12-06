// errno, abort, getenv, strerror, time, and the three C++ runtime symbols libssl uses.
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "ulibc.h"

// Without atomics, clang compiles _Thread_local as a plain global: one thread, one errno.
ULIBC_WEAK _Thread_local int errno;

ULIBC_WEAK _Noreturn void abort(void) { __builtin_trap(); }

// A Worker has no environment.
ULIBC_WEAK char *getenv(const char *name) {
  (void)name;
  return NULL;
}

ULIBC_WEAK char *strerror(int e) {
  switch (e) {
    case 0: return "Success";
    case EBADF: return "Bad file descriptor";
    case EINVAL: return "Invalid argument";
    case ENOENT: return "No such file or directory";
    case ENOMEM: return "Out of memory";
    case ESPIPE: return "Invalid seek";
    default: return "Unknown error";
  }
}

// gettimeofday comes from the embedder (Date.now in a Worker).
ULIBC_WEAK time_t time(time_t *t) {
  struct timeval tv;
  if (gettimeofday(&tv, NULL) != 0) return (time_t)-1;
  if (t != NULL) *t = tv.tv_sec;
  return tv.tv_sec;
}

// --- C++: libssl is C++ compiled without exceptions or RTTI and needs only these three.

// operator delete(void*, size_t), from virtual destructors. libssl allocates with OPENSSL_malloc.
void ulibc_delete(void *p, size_t size) __asm__("_ZdlPvm");
ULIBC_WEAK void ulibc_delete(void *p, size_t size) {
  (void)size;
  free(p);
}

// std::__libcpp_verbose_abort(const char*, ...): a libc++ assertion failed.
_Noreturn void ulibc_verbose_abort(const char *fmt, ...) __asm__("_ZNSt3__222__libcpp_verbose_abortEPKcz");
ULIBC_WEAK _Noreturn void ulibc_verbose_abort(const char *fmt, ...) {
  static int writing;
  if (!writing) {
    writing = 1;
    va_list ap;
    va_start(ap, fmt);
    char msg[256];
    int n = vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    ulibc_stderr_write(msg, n < (int)sizeof(msg) ? (size_t)n : sizeof(msg) - 1);
  }
  __builtin_trap();
}

// std::__sort<std::__less<unsigned short>&, unsigned short*>: libc++ keeps this instantiation in
// its library; libssl sorts lists of signature algorithms with it. They are short: insertion sort.
void ulibc_sort_u16(uint16_t *first, uint16_t *last, void *less)
    __asm__("_ZNSt3__26__sortIRNS_6__lessIttEEPtEEvT0_S5_T_");
ULIBC_WEAK void ulibc_sort_u16(uint16_t *first, uint16_t *last, void *less) {
  (void)less;
  for (uint16_t *i = first + 1; i < last; i++) {
    uint16_t v = *i;
    uint16_t *j = i;
    for (; j > first && j[-1] > v; j--) *j = j[-1];
    *j = v;
  }
}
