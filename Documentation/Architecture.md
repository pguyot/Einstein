# Einstein Architecture

This document describes Einstein's system architecture: its subsystems,
dependency boundaries, object ownership model, and runtime invariants. For
coding and implementation patterns see [Design.md](Design.md); for planned
structural changes see [Roadmap.md](Roadmap.md).

## 1. Subsystem Topology and Dependency Direction

Einstein is organized into five repository areas plus one fetched core utility
library:

| Subsystem | Path | Role |
| :--- | :--- | :--- |
| **Emulator Core** | `Emulator/` | ARM CPU, MMU/RAM/ROM/Flash, Voyager ASIC (DMA, interrupts), PCMCIA controllers and cards, platform/native primitives, serial, networking, sound, screen output, and input (`TInputManager`). |
| **Monitor** | `Monitor/` | Debugger, disassembler, symbol lookup, breakpoints, and halted-state transfer coordination (`TMonitor`). |
| **NewtonOS REx & Drivers** | `Drivers/` | ARMv4 guest ROM Extension (`Einstein.rex`) and NewtonOS packages (`NE2K.pkg`, `EinsteinPrefs`), cross-compiled independently of host toolchains. |
| **Application Frontends** | `app/` | Host shells and UI layers: FLTK (`app/FLTK/`), SDL3 (`app/SDL/`), Headless CLI (`app/TCLIApp.*`, `app/einstein.cpp`), macOS Cocoa (`app/TCocoa*`), and iOS (`app/iEinstein/`). |
| **Toolkit (Optional)** | `Toolkit/` | FLTK-only NewtonScript development toolkit backed by `NEWT64`. |
| **Core Utilities (`cDCL::K`)** | Fetched via CMake (`FetchContent`) | Newton and host-platform primitives (`TStream`, `TCircleBuffer`, `TMappedFile`, `UByteSex`, `CRC32`, `K::Log`). |

### Dependency Rules

- **Core does not depend on frontends:** `Emulator/` and `Monitor/` must remain
  independent of UI frameworks and frontend globals (`gApp`, `gToolkit`,
  `TARGET_UI_*`). *(Legacy exceptions still being retired are tracked in
  [Roadmap.md](Roadmap.md).)*
- **CMake source boundaries:** `common_sources` is linked into every frontend
  and into `EinsteinTests`. Frontend-specific or app-only code belongs in
  frontend source lists or `app_sources`, not `common_sources`.
- **Boundary with `cDCL::K`:** Newton/domain primitives live in `cDCL::K`;
  general-purpose host abstractions use the C++20 standard library directly.

## 2. Ownership and Lifetime Architecture

Einstein maintains a strict boundary between **emulator-owned hardware
lifetimes** and **app-owned UI and asset lifetimes**:

- **`TEmulator` owns hardware and peripheral managers** via `std::unique_ptr`
  and value members. Declaration order in `Emulator/TEmulator.h` enforces
  deterministic teardown:
  1. Host-facing peripheral managers (`mPrinterManager`, `mSoundManager`,
     `mNetworkManager`, `SerialPorts`) stop their worker threads while emulated
     hardware is still intact.
  2. Emulated system services (`mInputManager`, `mPlatformManager`,
     `mDMAManager`, `mInterruptManager`) tear down next.
  3. Core machine state (`mProcessor`, `mMemory`) tears down last.
- **`TPCMCIAController` owns inserted `TPCMCIACard` instances** via
  `std::unique_ptr`.
- **Screen output is decoupled from input:**
  - `TScreenManager` is **output-only** and app-owned. It holds zero
    back-pointers into `TEmulator`; `Blit()` receives `TMemory&` per call.
  - `TInputManager` is **input-only** and emulator-owned
    (`TEmulator::GetInputManager()`). Frontends dispatch pen and keyboard events
    through `TInputManager`, never through `TScreenManager`.
- **App-owned objects** (`TScreenManager`, `TROMImage`, `TMonitor`,
  `TSymbolList`, frontend settings/controllers) must outlive `TEmulator` or be
  stopped/detached before `TEmulator` is destroyed.

## 3. Runtime Execution and State Model

- **Thread topology:** An active session runs an emulator execution thread
  (CPU), a host UI or CLI loop thread, a virtual RTC/interrupt timer thread
  (`TInterruptManager`), host audio callbacks, and host I/O worker threads
  (serial/network).
- **Emulated-state thread boundary:** Emulated memory, CPU registers, hardware
  registers, and framebuffer/orientation state are mutated on the emulator
  thread. Any cross-thread observation or injection (UI, monitor, automation,
  host drivers) must cross an explicit synchronization boundary.
- **Unified state lifecycle:** Save, load, and hardware reset traverse a single
  `TransferState(TStream*)` tree while the emulator is halted, coordinated
  through `TMonitor::RequestSaveState()`, `RequestLoadState()`, and
  `RequestReset()`. Any change to the serialized layout requires bumping
  `kStateFileVersion` in `Emulator/TEmulator.cpp`.

## 4. Guest / Host Boundary and Cross-Cutting Subsystems

- **Guest vs. Host:** Code in `Drivers/` targets ARMv4 NewtonOS
  (`TARGET_OS_NEWTON`) and communicates with the emulator through native
  primitives (`Emulator/TNativePrimitives.cpp`). Host code must not use
  `TARGET_OS_NEWTON` outside the shared guest/host protocol headers.
- **Platform & capability detection:** See [TARGETS.md](../TARGETS.md).
- **Logging architecture:** See [Logging.md](Logging.md).
