// printf and the FILE functions. There are no files: without fopen (OPENSSL_NO_FILESYSTEM) the
// only FILE is stderr, whose output goes to ulibc_stderr_write. Reading or seeking any FILE fails.
//
// printf covers the integer, character and string conversions with flags, width, precision and
// length modifiers; BoringSSL uses no floating point formats, so those print nothing.
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ulibc.h"

struct _IO_FILE {
  int unused;
};

static FILE stderr_file;
ULIBC_WEAK FILE *const stderr = &stderr_file;

ULIBC_WEAK void ulibc_stderr_write(const char *s, size_t n) {
  (void)s;
  (void)n;
}

// --- The formatting engine.

static void pad(ulibc_put put, void *ctx, char c, int n) {
  char buf[16];
  __builtin_memset(buf, c, sizeof(buf));
  for (; n > 0; n -= 16) put(ctx, buf, n < 16 ? (size_t)n : 16);
}

int ulibc_format(ulibc_put put, void *ctx, const char *fmt, va_list ap) {
  int total = 0;
  while (*fmt) {
    const char *lit = fmt;
    while (*fmt && *fmt != '%') fmt++;
    if (fmt > lit) {
      put(ctx, lit, (size_t)(fmt - lit));
      total += (int)(fmt - lit);
    }
    if (!*fmt) break;
    fmt++;  // '%'

    int left = 0, zero = 0, plus = 0, space = 0, alt = 0;
    for (;; fmt++) {
      if (*fmt == '-') left = 1;
      else if (*fmt == '0') zero = 1;
      else if (*fmt == '+') plus = 1;
      else if (*fmt == ' ') space = 1;
      else if (*fmt == '#') alt = 1;
      else break;
    }
    int width = 0, prec = -1;
    if (*fmt == '*') {
      width = va_arg(ap, int);
      if (width < 0) left = 1, width = -width;
      fmt++;
    } else {
      while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0');
    }
    if (*fmt == '.') {
      fmt++;
      prec = 0;
      if (*fmt == '*') {
        prec = va_arg(ap, int);
        fmt++;
      } else {
        while (*fmt >= '0' && *fmt <= '9') prec = prec * 10 + (*fmt++ - '0');
      }
    }
    int len = 0;  // 0 int, 1 long, 2 long long, 3 size_t/ptrdiff_t, 4 intmax_t, 5 short, 6 char
    if (*fmt == 'h') {
      fmt++, len = 5;
      if (*fmt == 'h') fmt++, len = 6;
    } else if (*fmt == 'l') {
      fmt++, len = 1;
      if (*fmt == 'l') fmt++, len = 2;
    } else if (*fmt == 'z' || *fmt == 't') {
      fmt++, len = 3;
    } else if (*fmt == 'j') {
      fmt++, len = 4;
    } else if (*fmt == 'L') {
      fmt++;
    }

    char conv = *fmt ? *fmt++ : 0;
    char num[24];  // digits, built from the end
    const char *body = NULL;
    int body_len = 0;
    const char *prefix = "";
    switch (conv) {
      case '%':
        body = "%", body_len = 1;
        break;
      case 'c':
        num[0] = (char)va_arg(ap, int);
        body = num, body_len = 1;
        break;
      case 's':
        body = va_arg(ap, const char *);
        if (body == NULL) body = "(null)";
        body_len = 0;
        while ((prec < 0 || body_len < prec) && body[body_len]) body_len++;
        break;
      case 'd':
      case 'i':
      case 'u':
      case 'x':
      case 'X':
      case 'o':
      case 'p': {
        uintmax_t v;
        int negative = 0;
        if (conv == 'p') {
          v = (uintptr_t)va_arg(ap, void *);
          alt = 1, conv = 'x';
        } else if (conv == 'd' || conv == 'i') {
          intmax_t s = len == 0 ? va_arg(ap, int)
                       : len == 5 ? (short)va_arg(ap, int)
                       : len == 6 ? (signed char)va_arg(ap, int)
                       : len == 1 ? va_arg(ap, long)
                       : len == 2 ? va_arg(ap, long long)
                       : len == 3 ? va_arg(ap, ptrdiff_t)
                                  : va_arg(ap, intmax_t);
          negative = s < 0;
          v = negative ? -(uintmax_t)s : (uintmax_t)s;
        } else {
          v = len == 0 ? va_arg(ap, unsigned)
              : len == 5 ? (unsigned short)va_arg(ap, unsigned)
              : len == 6 ? (unsigned char)va_arg(ap, unsigned)
              : len == 1 ? va_arg(ap, unsigned long)
              : len == 2 ? va_arg(ap, unsigned long long)
              : len == 3 ? va_arg(ap, size_t)
                         : va_arg(ap, uintmax_t);
        }
        unsigned base = conv == 'o' ? 8 : conv == 'x' || conv == 'X' ? 16 : 10;
        const char *digits = conv == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
        char *end = num + sizeof(num), *p = end;
        for (uintmax_t x = v; x != 0; x /= base) *--p = digits[x % base];
        int ndigits = (int)(end - p);
        int min = prec < 0 ? 1 : prec;  // "%.0d" of 0 prints nothing
        while (ndigits < min) *--p = '0', ndigits++;
        body = p, body_len = ndigits;
        if (negative) prefix = "-";
        else if (plus && (conv == 'd' || conv == 'i')) prefix = "+";
        else if (space && (conv == 'd' || conv == 'i')) prefix = " ";
        else if (alt && v != 0 && conv == 'x') prefix = "0x";
        else if (alt && v != 0 && conv == 'X') prefix = "0X";
        else if (alt && conv == 'o' && body[0] != '0') prefix = "0";
        if (prec >= 0) zero = 0;
        break;
      }
      default:  // floating point, %n, or an unknown conversion: nothing
        continue;
    }

    int prefix_len = (int)strlen(prefix);
    int fill = width - body_len - prefix_len;
    if (fill < 0) fill = 0;
    if (!left && !zero) pad(put, ctx, ' ', fill);
    put(ctx, prefix, (size_t)prefix_len);
    if (!left && zero) pad(put, ctx, '0', fill);
    put(ctx, body, (size_t)body_len);
    if (left) pad(put, ctx, ' ', fill);
    total += prefix_len + body_len + fill;
  }
  return total;
}

// --- snprintf: into a buffer, NUL-terminated, returning the length the whole result needs.

struct buffer {
  char *out;
  size_t room, used;
};

static void to_buffer(void *ctx, const char *s, size_t n) {
  struct buffer *b = ctx;
  if (b->used < b->room) {
    size_t k = b->room - b->used < n ? b->room - b->used : n;
    __builtin_memcpy(b->out + b->used, s, k);
  }
  b->used += n;
}

ULIBC_WEAK int vsnprintf(char *out, size_t size, const char *fmt, va_list ap) {
  struct buffer b = {out, size > 0 ? size - 1 : 0, 0};
  int n = ulibc_format(to_buffer, &b, fmt, ap);
  if (size > 0) out[b.used < b.room ? b.used : b.room] = 0;
  return n;
}

ULIBC_WEAK int snprintf(char *out, size_t size, const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(out, size, fmt, ap);
  va_end(ap);
  return n;
}

// --- stderr, the one FILE: writes go to ulibc_stderr_write, everything else fails.

static void to_stderr(void *ctx, const char *s, size_t n) {
  (void)ctx;
  if (n > 0) ulibc_stderr_write(s, n);
}

static int bad(FILE *f) {
  if (f == stderr) return 0;
  errno = EBADF;
  return 1;
}

ULIBC_WEAK int fprintf(FILE *f, const char *fmt, ...) {
  if (bad(f)) return -1;
  va_list ap;
  va_start(ap, fmt);
  int n = ulibc_format(to_stderr, NULL, fmt, ap);
  va_end(ap);
  return n;
}

ULIBC_WEAK size_t fwrite(const void *p, size_t size, size_t n, FILE *f) {
  if (bad(f)) return 0;
  to_stderr(NULL, p, size * n);
  return n;
}

ULIBC_WEAK int fputs(const char *s, FILE *f) {
  if (bad(f)) return EOF;
  to_stderr(NULL, s, strlen(s));
  return 0;
}

ULIBC_WEAK int fputc(int c, FILE *f) {
  if (bad(f)) return EOF;
  char ch = (char)c;
  to_stderr(NULL, &ch, 1);
  return (unsigned char)c;
}

ULIBC_WEAK void perror(const char *s) {
  const char *msg = strerror(errno);
  if (s != NULL && *s) {
    to_stderr(NULL, s, strlen(s));
    to_stderr(NULL, ": ", 2);
  }
  to_stderr(NULL, msg, strlen(msg));
  to_stderr(NULL, "\n", 1);
}

ULIBC_WEAK int fflush(FILE *f) { return f == NULL || !bad(f) ? 0 : EOF; }

ULIBC_WEAK int fclose(FILE *f) { return bad(f) ? EOF : 0; }

ULIBC_WEAK size_t fread(void *p, size_t size, size_t n, FILE *f) {
  (void)p, (void)size, (void)n, (void)f;
  errno = EBADF;
  return 0;
}

ULIBC_WEAK char *fgets(char *s, int n, FILE *f) {
  (void)s, (void)n, (void)f;
  errno = EBADF;
  return NULL;
}

ULIBC_WEAK int fseek(FILE *f, long offset, int whence) {
  (void)f, (void)offset, (void)whence;
  errno = ESPIPE;
  return -1;
}

ULIBC_WEAK long ftell(FILE *f) {
  (void)f;
  errno = ESPIPE;
  return -1;
}

ULIBC_WEAK int feof(FILE *f) { return f != stderr; }

ULIBC_WEAK int ferror(FILE *f) { return f != stderr; }
