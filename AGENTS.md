# Agent Instructions for Einstein

This file provides operating guidelines for AI coding agents working in the
Einstein repository.

## Required Context

Read these documents before proposing or implementing non-trivial changes:

- [Documentation/Architecture.md](Documentation/Architecture.md): module
  boundaries, ownership/teardown order, thread and state invariants.
- [Documentation/Design.md](Documentation/Design.md): C++20 standards,
  resource/concurrency/I/O idioms, MinGW/POSIX portability, logging rules.
- [Documentation/Roadmap.md](Documentation/Roadmap.md): future direction for
  Einstein.
- [TARGETS.md](TARGETS.md): feature detection hierarchy (`C++20` → `HAVE_*`
  → compiler macros).
- [Documentation/Logging.md](Documentation/Logging.md): `K::Log` API and
  categories.
- [CONTRIBUTING.md](CONTRIBUTING.md): presets, formatting, and test workflow.

## Hard Guardrails

1. **No copyrighted ROMs:** Never commit Apple Newton ROM files, extract ROM
   bytes into tests, or hardcode ROM download URLs anywhere in the repo. Use
   ROM-free unit tests or the synthetic 8 MB ARM ROM pattern in
   `_Tests_/run_headless_smoke.sh`.
2. **Respect module boundaries:**
   - Do not add `TARGET_UI_*`, UI toolkit headers, or frontend globals (`gApp`,
     `gToolkit`) to `Emulator/` or `Monitor/`.
   - Keep application frontend code separate from `common_sources` in CMake.
   - Keep `Drivers/` (ARMv4 `TARGET_OS_NEWTON`) isolated from host builds.
3. **Do not regress modernized subsystems:**
   - Ownership: use `std::unique_ptr` / RAII; no raw owning `new`/`delete` or
     cyclic raw pointers with `TEmulator`.
   - C++20 & `cDCL::K`: use `<cstdint>`, `<cstddef>`, `<c*>` headers, and
     standard `<thread>`/`<mutex>`/`<condition_variable>`/`<atomic>`. Do not use
     `K/Threads/`, legacy `KUInt*`/`Boolean`/`ssize_t` in new code, or
     `std::jthread`/`std::stop_token` while macOS deployment target is `10.13`.
   - Target macros: never add `TARGET_OS_*` or `TARGET_RT_*` in host code.
   - Concurrency & I/O: join all worker threads cooperatively on shutdown; use
     `poll()`/`WSAPoll()` + wake-up pipe instead of `select()`, synchronize any
     cross-thread framebuffer or emulator access (TSan-clean).
   - Logging: use `K_LOG_*` with `Einstein::Log::*`. Default level is `Error`,
     so operational failures must be logged at `Error`, not `Info`.
4. **Do not hand-edit generated files:** Never edit FLUID-generated `.cpp`/`.h`
   files (regenerate from `.fl`) or CMake-generated headers.
5. **Avoid investing in retired areas:** Do not build new features on
   `TTapNetwork`, legacy Voyager serial managers (`TPty`/`TPipes`/`TBasiliskII`)

## Verification Checklist

Before concluding a change, run the checks relevant to the touched area:

```sh
# 1. Build and run unit tests (fast, ROM-free)
cmake --preset tests && cmake --build --preset tests && ctest --preset tests

# 2. Build and run headless smoke tests (macOS / Linux)
cmake --preset headless && cmake --build --preset headless && ./_Tests_/run_headless_smoke.sh

# 3. Verify frontend build if UI files changed
cmake --preset fltk && cmake --build --preset fltk
# or: cmake --preset sdl3 && cmake --build --preset sdl3

# 4. Check formatting on modified files (do not reformat unrelated files)
clang-format --style=file --dry-run -Werror <modified-files...>
```

If a check cannot be run in the current environment (e.g., Windows MinGW or
Android cross-build), state that explicitly in your summary rather than assuming
it passes.
