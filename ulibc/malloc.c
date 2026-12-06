// malloc, calloc, realloc, free: a fallback, weak, so a Rust module can put them on its own
// allocator (one heap). This one takes memory only through memory.grow, never the region
// between __heap_base and __heap_end that Rust's allocator claims, so the two can coexist.
//
// Power-of-two size classes from 32 bytes to 1 MiB, each with a free list; bigger blocks take
// whole pages and go back to a list of their own. A 16-byte header keeps the block's size and
// the 16-byte alignment C expects. wasm memory never shrinks, so nothing is given back.
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "ulibc.h"

#define PAGE 65536
#define HEADER 16
#define MIN_SHIFT 5   // 32-byte blocks: 16 of header, 16 for data
#define MAX_SHIFT 20  // 1 MiB; above this, whole pages
#define CLASSES (MAX_SHIFT - MIN_SHIFT + 1)

struct header {
  size_t size;  // whole block, header included
  size_t pad[3];
};

struct free_block {
  struct header header;
  struct free_block *next;
};

static struct free_block *free_lists[CLASSES];
static struct free_block *large;  // freed page-sized blocks
static uintptr_t bump, bump_end;  // the rest of the last memory.grow

static void *grow(size_t bytes) {
  size_t pages = (bytes + PAGE - 1) / PAGE;
  size_t old = __builtin_wasm_memory_grow(0, pages);
  if (old == (size_t)-1) return NULL;
  return (void *)(old * PAGE);
}

static int class_of(size_t total) {
  int shift = MIN_SHIFT;
  while (((size_t)1 << shift) < total) shift++;
  return shift - MIN_SHIFT;
}

static struct header *take_small(int c) {
  size_t size = (size_t)1 << (c + MIN_SHIFT);
  if (free_lists[c] != NULL) {
    struct free_block *b = free_lists[c];
    free_lists[c] = b->next;
    return &b->header;
  }
  if (bump_end - bump < size) {
    uintptr_t fresh = (uintptr_t)grow(size);
    if (fresh == 0) return NULL;
    // Contiguous with what is left if nobody else grew memory in between.
    if (fresh != bump_end) bump = fresh;
    bump_end = fresh + ((size + PAGE - 1) / PAGE) * PAGE;
  }
  struct header *h = (struct header *)bump;
  bump += size;
  h->size = size;
  return h;
}

static struct header *take_large(size_t total) {
  size_t size = ((total + PAGE - 1) / PAGE) * PAGE;
  for (struct free_block **p = &large; *p != NULL; p = &(*p)->next) {
    if ((*p)->header.size >= size) {
      struct free_block *b = *p;
      *p = b->next;
      return &b->header;
    }
  }
  struct header *h = grow(size);
  if (h != NULL) h->size = size;
  return h;
}

ULIBC_WEAK void *malloc(size_t n) {
  if (n > SIZE_MAX - PAGE - HEADER) {
    errno = ENOMEM;
    return NULL;
  }
  size_t total = n + HEADER;
  struct header *h =
      total <= ((size_t)1 << MAX_SHIFT) ? take_small(class_of(total)) : take_large(total);
  if (h == NULL) {
    errno = ENOMEM;
    return NULL;
  }
  return (char *)h + HEADER;
}

ULIBC_WEAK void free(void *p) {
  if (p == NULL) return;
  struct free_block *b = (struct free_block *)((char *)p - HEADER);
  if (b->header.size <= ((size_t)1 << MAX_SHIFT)) {
    int c = class_of(b->header.size);
    b->next = free_lists[c];
    free_lists[c] = b;
  } else {
    b->next = large;
    large = b;
  }
}

ULIBC_WEAK void *calloc(size_t count, size_t size) {
  if (size != 0 && count > SIZE_MAX / size) {
    errno = ENOMEM;
    return NULL;
  }
  void *p = malloc(count * size);
  if (p != NULL) __builtin_memset(p, 0, count * size);
  return p;
}

ULIBC_WEAK void *realloc(void *p, size_t n) {
  if (p == NULL) return malloc(n);
  size_t usable = ((struct header *)((char *)p - HEADER))->size - HEADER;
  if (n <= usable) return p;
  void *q = malloc(n);
  if (q != NULL) {
    __builtin_memcpy(q, p, usable);
    free(p);
  }
  return q;
}
