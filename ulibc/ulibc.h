// ulibc: the C library functions libcrypto and libssl call, for a wasm module whose host is
// JavaScript (a Rust Worker). Built against wasi-libc's headers, as BoringSSL is, so every
// type and prototype is the one BoringSSL was compiled with; no wasi-libc code, no WASI imports.
// Every definition is weak: whoever links the module may replace any of them.
//
// Left to the embedder, because only JavaScript has them: getentropy() and gettimeofday().
//
// Compiled with -fno-builtin, so clang never turns a loop here into a call to the function
// being defined; memcpy and memset are written __builtin_*, which bulk-memory makes
// memory.copy and memory.fill.
#ifndef ULIBC_H
#define ULIBC_H

#include <stdarg.h>
#include <stddef.h>

#define ULIBC_WEAK __attribute__((weak))

// Where stderr goes. The default drops it; the embedder may define it (a Worker: console.error).
void ulibc_stderr_write(const char *s, size_t n);

// printf's engine: formats into `put`, returns the length of the whole result.
typedef void (*ulibc_put)(void *ctx, const char *s, size_t n);
int ulibc_format(ulibc_put put, void *ctx, const char *fmt, va_list ap);

#endif  // ULIBC_H
