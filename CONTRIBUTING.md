# Contributing to Einstein

Thank you for contributing to Einstein. Before opening a pull request, please
familiarize yourself with the project's technical documentation:

- [Architecture](Documentation/Architecture.md) — subsystem boundaries,
  ownership model, and runtime invariants.
- [Design and Implementation Guidelines](Documentation/Design.md) — C++20
  standards, concurrency/I/O patterns, portability, and logging rules.
- [Roadmap](Documentation/Roadmap.md) — platform support tiers, active
  modernization tracks, and retired areas.
- [Targets and Feature Support](TARGETS.md) — platform and capability
  detection.
- [Logging](Documentation/Logging.md) — unified `K::Log` usage and categories.
- [Building Einstein](BUILDING.md) — detailed per-platform build setup.

If you are using an AI coding agent, point it at [AGENTS.md](AGENTS.md).

## Building Locally

Einstein uses CMake (>= 3.28) with presets defined in `CMakePresets.json`:

```sh
# Build the desktop FLTK app, SDL3 app, or headless CLI
cmake --preset fltk     && cmake --build --preset fltk
cmake --preset sdl3     && cmake --build --preset sdl3
cmake --preset headless && cmake --build --preset headless
```

## Running Tests

### Unit Tests (`EinsteinTests`)

```sh
cmake --preset tests
cmake --build --preset tests
ctest --preset tests
```

Add GoogleTest coverage in `_Tests_/` for new core, protocol, or shared utility
logic. Tests must run without an Apple Newton ROM.

### Headless Smoke Tests

On macOS and Linux, build the `headless` preset and run the synthetic-ROM smoke
suite (the same script used in CI):

```sh
cmake --preset headless && cmake --build --preset headless && ./_Tests_/run_headless_smoke.sh
```

## Code Formatting and Generated Files

- **`.clang-format`:** All non-generated `.h`, `.cpp`, `.mm`, `.t`, and `.c`
  sources must follow `.clang-format`. Run the `clang-format` or
  `clang-format-check` CMake target (or `clang-format -i` on modified files; a
  `.pre-commit-config.yaml` hook is also available).
- **FLTK FLUID files:** Do **not** hand-edit `.cpp`/`.h` files generated from
  `.fl` UI definitions. Edit the `.fl` file and regenerate via FLUID or the
  `fluid_update` CMake target.
- **Generated headers:** Do not commit or hand-edit generated files such as
  `app/Version_CMake.h` or build-directory `EinsteinGeneratedConfig.h`.

## Pull Request Expectations

- **Check roadmap alignment:** For larger features or architectural changes,
  open an issue first so work aligns with
  [Roadmap.md](Documentation/Roadmap.md).
- **State-file compatibility:** If a change alters `TransferState()` layout,
  bump `kStateFileVersion` in `Emulator/TEmulator.cpp` and verify save/restore
  round trips.
- **Compiler warnings:** Keep builds warning-free across macOS AppleClang
  (`-Wall -Wextra -Wpedantic -Werror`), Linux GCC/Clang, and Windows MinGW-w64.
- **ROM copyright hygiene:** Apple Newton ROMs are copyrighted. **Never** commit
  a ROM file, embed ROM dumps in tests, or hardcode external ROM download URLs
  in scripts, documentation, or CI workflows.
- **Squash commits:** Keep the commit history concise and squash intermediate
  commits (for example updates during reviews).
