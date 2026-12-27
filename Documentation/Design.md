# Einstein Design and Implementation Guidelines

This document covers C++ design patterns, standard library usage, concurrency
and I/O idioms, and portability rules for code changes in Einstein. For system
structure see [Architecture.md](Architecture.md); for formatting, build, and
testing workflow see [CONTRIBUTING.md](../CONTRIBUTING.md).

## 1. C++20 Standards and Library Usage

Einstein compiles with **C++20** (`CMAKE_CXX_STANDARD 20`, `CMAKE_CXX_EXTENSIONS
OFF`). Because the macOS deployment target is currently `10.13`, only
**header-only C++20 features** are available (do not use `std::jthread` or
`std::stop_token` until the Apple deployment floor is raised; see
[Roadmap.md](Roadmap.md)).

- **Standard types and headers:**
  - Use `<cstdint>` (`uint8_t`, `uint16_t`, `uint32_t`, …) and `<cstddef>`
    (`std::size_t`, `std::ptrdiff_t`) in new and refactored code instead of
    legacy `KUInt*`, `Boolean`, or POSIX `ssize_t` (except where required to
    match an existing virtual or public signature).
  - Use C++ standard headers (`<cstdio>`, `<cstring>`, `<cerrno>`, `<cstdlib>`)
    instead of raw C `.h` headers.
- **Prefer C++20 utilities over C idioms:**
  - Use `<bit>` (`std::endian`), `<chrono>`, `<array>`, `<span>`, and
    `<string_view>` where appropriate.
  - Prefer `std::from_chars` (`<charconv>`) or explicit base-10 parsing over
    `sscanf` (in particular, avoid `%i`, which silently parses leading-zero
    inputs as octal).
  - Use `constexpr` tables (e.g., `static constexpr std::array<...>`) or C++11
    magic statics instead of unsynchronized lazy-init `static bool` guards.
- **No `K/Threads/` in new code:** Use `<thread>`, `<mutex>`,
  `<condition_variable>`, and `<atomic>` directly instead of `K`'s `TThread`,
  `TMutex`, or `TCondVar`.

## 2. Ownership and Resource Management

- Express ownership with `std::unique_ptr` or value members; use raw pointers
  and references strictly for non-owning observation.
- Avoid raw owning `new`/`delete` and never introduce cyclic raw pointers
  between frontends and `TEmulator`.
- Manage OS handles (file descriptors, sockets, lock files) with RAII wrappers
  or clear destructor cleanup paths so early returns cannot leak resources.

## 3. Concurrency and Event-Driven I/O

- **Cooperative thread shutdown:** Every worker thread must observe a
  cancellation condition and be `join()`ed in its owner's stop/destructor path
  before any shared state is destroyed. Never detach threads that hold raw
  pointers to instance state.
- **I/O multiplexing:**
  - Prefer `poll()` / `WSAPoll()` paired with a wake-up pipe or event channel
    over `select()` and over fixed-interval sleep polling.
  - Use non-blocking descriptors and handle `EINTR` / `EAGAIN` / `EWOULDBLOCK`
    explicitly so shutdown cannot block indefinitely on a peer or FIFO.
- **ThreadSanitizer cleanliness:** Guard any cross-thread shared state
  (including framebuffer/orientation snapshots) with atomics or mutexes; never
  rely on unsynchronized retry loops over non-atomic fields.

## 4. Platform Portability and Toolchain Rules

Follow the feature-detection hierarchy in [TARGETS.md](../TARGETS.md) (C++20 →
CMake `HAVE_*` probes → compiler OS macros). Never add legacy `TARGET_OS_*` or
`TARGET_RT_*` macros.

- **Compiler strictness:** Code must build warning-free under macOS AppleClang
  (`-Wall -Wextra -Wpedantic -Werror`), Linux GCC/Clang, and Windows
  **MinGW-w64**.
- **Capability parity:** If a feature relies on a platform-specific mechanism
  (e.g., POSIX FIFOs, PTYs), gate both its implementation and its CLI/UI
  exposure behind a CMake capability macro (`HAVE_*`) or provide a portable
  implementation rather than exposing options that fail at runtime on Tier 1
  platforms.

## 5. Logging Discipline

Use `K_LOG_*` macros with `Einstein::Log::*` categories as documented in
[Logging.md](Logging.md).

- Einstein's default log level is **`Error`**. Log operational failures at
  `Error` (or `Warn` for recoverable issues) — never at `Info`, where they are
  suppressed in default runs.
- Do not emit diagnostics via raw `printf`/`fprintf`/`std::cerr` in emulator or
  shared app code (interactive CLI prompt output in `TCLIApp` is the exception).
