# Einstein Modernization Roadmap

The long term vision is for Einstein to evolve from a monolithic application
with split build systems into a lean, C++20 Einstein core library consumed by
thin, cross-platform frontends and automated testing/reverse-engineering tooling
under a single CMake build system.

This roadmap helps contributors align new features and fixes with the project's
direction and avoid investing in legacy subsystems slated for retirement. For
current invariants see [Architecture.md](Architecture.md) and
[Design.md](Design.md).

## Platform Support Strategy

Support is governed by three tiers (see [README.md](../README.md) for the
current status of each build):

- **Tier 1 (Release-blocking):** Automated PR CI, passes `EinsteinTests`, and
  ships in official releases.
- **Tier 2 (CI-checked):** Automated CI verifies builds, not release-blocking.
- **Tier 3 (Best-effort):** No CI; source compatibility via C++20, POSIX, and
  CMake capability probing.

### Target Evolution

| Target                             |      Planned Tier      | Direction                                                                                                                |
| :--------------------------------- | :--------------------: | :----------------------------------------------------------------------------------------------------------------------- |
| **macOS** (`arm64` + `x86_64`)     |         Tier 1         | FLTK, Headless CLI, and native Apple UI (`Cocoa + Xcode` → `Cocoa + CMake` → shared `SwiftUI + CMake`).                  |
| **Linux** (`x86_64`, `arm64`)      |    Tier 1 / Tier 2     | FLTK and Headless CLI at Tier 1; SDL3 at Tier 2.                                                                         |
| **Windows** (`x86_64`, `arm64`)    |         Tier 1         | FLTK built with **MinGW-w64** (`llvm-mingw` for ARM64); potentially retire MSVC workflows once ARM64 MinGW is validated. |
| **Android** (`arm64-v8a`)          |         Tier 2         | SDL3 via `android-project/` driving the root `CMakeLists.txt`.                                                           |
| **iOS / iPadOS** (`arm64`)         | Tier 2 *(from Tier 3)* | Shared `SwiftUI + CMake` frontend with automated simulator CI.                                                           |
| **BSD** (FreeBSD, OpenBSD, NetBSD) |         Tier 3         | Best-effort via C++20, POSIX, and CMake `HAVE_*` probing.                                                                |
| **WebAssembly** (`wasm32`)         |   Tier 3 *(future)*    | Emscripten build over `EinsteinCore` with in-memory storage fallback.                                                    |
| **NewtonOS REx (`Drivers/`)**      |         Tier 1         | Isolated ARMv4 guest build artifact embedded once in `EinsteinCore`.                                                     |

### Retired and Out-of-Scope Areas

Do not add new features or compatibility shims for retired targets and
subsystems: Maemo / OpenZaurus, legacy Android JNI, raw X11 / Linux framebuffer,
PortAudio, Cygwin, Classic Mac OS / BeOS, legacy `TARGET_OS_*` / `TARGET_RT_*`
macros.

---

## Modernization Tracks

### Track 1: Core Hygiene, Standards, and Toolchains

**Completed foundation** (do not regress):

- Dead-code removal and retirement of legacy platforms/backends.
- C++20 baseline, standard compiler macros, and CMake `HAVE_*` capability
  probing ([TARGETS.md](../TARGETS.md)).
- External `cDCL::K` via `FetchContent` (vendored `K/` removed) and unified
  `K::Log` sink-based logging ([Logging.md](Logging.md)).
- Deterministic `std::unique_ptr` ownership in `TEmulator` and
  `TPCMCIAController`, and the `TScreenManager` / `TInputManager` split.
- `CMakePresets.json` (`fltk`, `sdl3`, `headless`, `tests`) and headless
  synthetic-ROM smoke CI.

**In progress / next:**

- Finish migrating remaining `K/Threads/` (`TThread`, `TMutex`, `TCondVar`)
  usages in `Monitor`, `TInterruptManager`, `TNetworkManager`, serial, and sound
  to standard C++ concurrency.
- Gate PRs on `EinsteinTests`, validate Windows ARM64 with `llvm-mingw`, and
  retire MSVC CI workflows.

### Track 2: Subsystem Consolidation

- **Event-driven networking:** Replace polling in `TUsermodeNetwork` with a
  single `poll()` / `WSAPoll()` reactor (keeping async DNS lookup isolated) and
  retire `TTapNetwork`.
- **Serial port migration:** Switch to the REx-based `TSerialChipEinstein` +
  non-blocking `TSerialHostPort` drivers by default and retire the legacy
  Voyager host DMA serial managers (`TPty`, `TPipes`, `TBasiliskII`).
- **Optional host bridges:** Make `TNativeCalls` optional via a CMake capability
  flag (for sandboxed iOS and future WebAssembly targets); decide long-term
  lifecycle for `TObjCBridgeCalls` and `Toolkit/`.
- **Guest drivers:** Keep `Drivers/` cleanly isolated and migrate
  `EinsteinPrefs` into NewtonOS's built-in Preferences.

### Track 3: `EinsteinCore`, Thin Frontends, and Headless Automation

- **Extract `EinsteinCore` (`Einstein::Core`):**
  - Split `Emulator/` and `Monitor/` into a static library target with zero
    `TARGET_UI_*` definitions, zero UI toolkit headers, and `-Wundef` enabled.
  - Embed the built-in `Einstein.rex` once inside `EinsteinCore` (removing
    duplicate per-frontend hex dumps).
  - Break remaining core-to-UI reverse dependencies (`gApp->PowerChangedEvent`,
    `gToolkit->PrintStd`, and `TMonitor` UI coupling via an abstract
    `IMonitorTransport` / `TMonitorCore`).
- **Shared device interfaces and session facade:**
  - Unify framebuffer conversion, orientation handling, and thread-safe
    `TakeSnapshot()` PNG capture in a shared screen manager, alongside a
    pull-based PCM audio ring buffer.
  - Move frontend-specific managers (`TFLPrinterManager`, `TIOSPrinterManager`,
    `TCocoaFileManager`) out of `Emulator/` into their respective frontends.
  - Introduce `TMachineConfig` and `TEinsteinSession` (plus a thin C ABI for
    Swift/Kotlin/WebAssembly) to eliminate duplicated startup and lifecycle
    choreography across frontends.
- **Headless CLI and structured automation API:**
  - Promote the headless CLI (`EINSTEIN_FRONTEND=HEADLESS`) to Tier 1 on macOS
    and Linux.
  - Build a self-documenting **JSON-RPC / NDJSON** automation interface
    (`--rpc=stdio`, `--rpc=unix:<path>`, `rpc.discover`) on top of
    `TEinsteinSession`, covering lifecycle, screen info/snapshots, pen and
    keyboard input, NewtonOS eval/package install, synchronization primitives
    (`wait.*`), and structured monitor inspection.
- **Single build system and frontend convergence:**
  - Bring macOS Cocoa under CMake (`CMakePresets.json`) and retire
    `_Build_/Xcode/Einstein.xcodeproj`.
  - Build a shared SwiftUI shell over `EinsteinCore` for macOS (Tier 1) and
    iOS/iPadOS (Tier 2), while continuing SDL3 for Android and Linux.

---

## Using This Roadmap When Contributing

- **Check alignment before building new infrastructure:** If a feature touches
  networking, serial ports, snapshotting, or automation, design it to fit the
  target seams above (e.g., `TScreenManager::TakeSnapshot()`, `poll()` reactors,
  or `TEinsteinSession`-compatible boundaries) rather than adding parallel
  mechanisms.
- **Avoid deepening legacy coupling:** Do not build new features on top of
  `K/Threads/`, `TARGET_UI_*`, `TTapNetwork`, legacy Voyager serial managers, or
  MSVC/Xcode-only paths.
- **Propose larger architectural work via an issue first** so it can be
  sequenced cleanly with in-flight Track 1–3 work.
