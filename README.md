# boringssl-wasm

BoringSSL compiled to WebAssembly as two static libraries, `libcrypto.a` and `libssl.a`, for a wasm module whose host
is JavaScript: a Rust Worker (`wasm32-unknown-unknown`), say. There is no libc to link with them and no WASI: what
BoringSSL needs from a C library is in `libcrypto.a` (ulibc, below), except two functions only the host can give.

One workflow, `.github/workflows/build.yml`, builds it: exactly the BoringSSL that boring-sys 5.6.1 vendors (API
version 44, no patches), with the wasi-sdk 34 toolchain, pinned. Every push to `main` releases it, tagged with the UTC
time of the build (`YYYYMMDD-HHMMSS`); a pull request only builds.

## What a release holds

```text
boringssl-wasm32-wasip1-<tag>/
  lib/libcrypto.a          libcrypto, and ulibc
  lib/libssl.a
  include/openssl/         BoringSSL's headers
  include/ulibc.h          ulibc's contract with the module that links it
  sysroot/include/         the wasi-libc C headers both were compiled against (types only, no code)
  required-symbols.txt     what the module must define: getentropy, gettimeofday
  BUILD.json               source, toolchain, flags
  LICENSE, README.md, SHA256SUMS
```

The objects are wasm32 with the features rustc enables for `wasm32-unknown-unknown`: bulk-memory, multivalue,
mutable-globals, nontrapping-fptoint, reference-types, sign-ext. They have no static constructors, so nothing has to
call `__wasm_call_ctors`.

## What the module that links it must define

Only JavaScript has entropy and the time of day, so these two are left to the module (the build fails if anything else
is left). Their types are wasi-libc's, as in `sysroot/include`:

```c
// Fills buf with len bytes (at most 256 a call) from a CSPRNG: crypto.getRandomValues in a Worker.
// Returns 0, or -1 on failure, and then BoringSSL aborts: never return anything weaker.
int getentropy(void *buf, size_t len);

// The wall clock, UTC: Date.now() in a Worker. Returns 0. tz is always NULL.
// struct timeval is 16 bytes: int64 tv_sec at offset 0, int64 tv_usec at offset 8.
// BoringSSL reads it for certificate validity and session lifetimes; time() comes from it.
int gettimeofday(struct timeval *restrict tv, void *restrict tz);
```

## What it may define instead of ulibc's

Everything in ulibc is weak: a definition of the same name in the module wins. Two are meant for it:

- `malloc`, `calloc`, `realloc`, `free`: to put C on the module's own allocator, so there is one heap. Replace all four
  or none: a block from one allocator must never reach another's `free`. They keep C's contract: 16-byte alignment,
  `free(NULL)` does nothing, `realloc(NULL, n)` is `malloc(n)`, `calloc` zeroes and checks for overflow. Without them,
  ulibc's allocator runs beside the module's: it takes memory only through `memory.grow`, never the region between
  `__heap_base` and `__heap_end` that Rust's allocator claims, so the two never overlap.
- `void ulibc_stderr_write(const char *s, size_t n)`: where stderr goes, in pieces (not lines, not NUL-terminated).
  ulibc drops it. BoringSSL writes there only right before it aborts (a failed `getentropy`, a libc++ assertion), so
  defining it is how a trap gets its message.

A weak definition loses only to one the linker actually loads. Put these in an object the link always includes (in
Rust, the crate being built, not a dependency): in another static library, the linker may never open it, keep ulibc's,
and say nothing.

## What does not work

Built with `OPENSSL_NO_SOCK`, `OPENSSL_NO_POSIX_IO`, `OPENSSL_NO_FILESYSTEM` and `OPENSSL_SMALL` (smaller curve25519
tables), and for one thread only.

- No files: `BIO_new_file`, `SSL_CTX_use_certificate_file` and the like fail; `getenv` finds nothing, so the default
  certificate paths are empty. Load keys, certificates and trust anchors from memory.
- No sockets or file descriptors: no `SSL_set_fd`, no socket or fd BIOs. Move the bytes yourself: memory BIOs or a
  custom BIO, between `SSL_read`/`SSL_write` and your own transport.
- One thread: `OPENSSL_NO_THREADS_CORRUPT_MEMORY_AND_LEAK_SECRETS_IF_THREADED`, so no locks. Never share it between
  threads (a Worker isolate has one).

## From Rust, with `boring-sys`

Use boring-sys 5.6.1, unmodified from crates.io: the raw bindings, generated from these headers, linking these
libraries. Not the `boring` crate above it: `boring` takes its C types from the `libc` crate, which defines none for
`wasm32-unknown-unknown`, so it does not build there; boring-sys depends on nothing.

boring-sys links prebuilt libraries when told where they are. In `.cargo/config.toml`, with the release extracted at
`<dir>`; the names end in the target, so a native build of the same workspace still builds BoringSSL from source:

```toml
[env]
BORING_BSSL_PATH_wasm32_unknown_unknown = "<dir>"
BORING_BSSL_SYSROOT_wasm32_unknown_unknown = "<dir>/sysroot"
# Parse the headers as the libraries were compiled. clang hides every symbol by default for wasm, and bindgen skips
# hidden functions: -fvisibility=default brings them back.
BINDGEN_EXTRA_CLANG_ARGS_wasm32_unknown_unknown = "--target=wasm32-wasip1 -fvisibility=default"
```

boring-sys then links `libcrypto.a` and `libssl.a`, and nothing else is needed: ulibc is inside. What is left are the
two functions, in the Worker's own crate:

```rust
use core::ffi::{c_int, c_void};

#[unsafe(no_mangle)]
pub unsafe extern "C" fn getentropy(buf: *mut c_void, len: usize) -> c_int {
    let out = unsafe { core::slice::from_raw_parts_mut(buf.cast::<u8>(), len) };
    if getrandom::fill(out).is_ok() { 0 } else { -1 } // getrandom's wasm_js: crypto.getRandomValues
}

#[repr(C)]
pub struct Timeval { tv_sec: i64, tv_usec: i64 }

#[unsafe(no_mangle)]
pub unsafe extern "C" fn gettimeofday(tv: *mut Timeval, _tz: *mut c_void) -> c_int {
    let ms = js_sys::Date::now();
    let sec = (ms / 1000.0).floor();
    unsafe { tv.write(Timeval { tv_sec: sec as i64, tv_usec: ((ms - sec * 1000.0) * 1000.0) as i64 }) };
    0
}
```

To link with `-C link-arg=--fatal-warnings` is worth it: wasm-ld turns a definition whose signature does not match
the call into a trap, with only a warning.

## License

Apache License 2.0, as BoringSSL. A release also carries BoringSSL's own `LICENSE`.
