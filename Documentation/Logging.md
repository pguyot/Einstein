# Logging

Einstein uses the thread-safe, category-based `K::Log` facility from
[cDCL](https://github.com/pguyot/cDCL) (`K/Log/KLog.h`, `K/Log/KLogSinks.h`; see
`Documentation/Logging.md` in cDCL for the full `K::Log` API).

Einstein's wrapper lives in `Emulator/Log/EinsteinLog.h` and defines the
emulator's categories, default level, environment/CLI configuration, and Monitor
log buffer integration.

## Log Levels

`K::LogLevel` defines the following severity levels (in increasing order of
verbosity):

| Level             | String  | `ParseLogLevel` aliases |
| ----------------- | ------- | ----------------------- |
| `LogLevel::Off`   | `OFF`   | `off`, `none`           |
| `LogLevel::Fatal` | `FATAL` | `fatal`                 |
| `LogLevel::Error` | `ERROR` | `error`, `err`          |
| `LogLevel::Warn`  | `WARN`  | `warn`, `warning`       |
| `LogLevel::Info`  | `INFO`  | `info`                  |
| `LogLevel::Debug` | `DEBUG` | `debug`, `dbg`          |
| `LogLevel::Trace` | `TRACE` | `trace`                 |

Einstein initializes the default log level to **`Error`** (overriding cDCL's
default of `Warn`) so normal runs stay quiet unless errors occur or a more
verbose level is requested.

## Categories

Every log message has a `std::string_view` category defined in
`namespace Einstein::Log` (`Emulator/Log/EinsteinLog.h`):

| Constant                  | String       | Subsystem                                                                  |
| ------------------------- | ------------ | -------------------------------------------------------------------------- |
| `Einstein::Log::General`  | `"General"`  | Uncategorized emulator messages                                            |
| `Einstein::Log::Guest`    | `"Guest"`    | Messages emitted from NewtonOS guest code                                  |
| `Einstein::Log::CPU`      | `"CPU"`      | ARM processor, JIT, and native primitives                                  |
| `Einstein::Log::Voyager`  | `"Voyager"`  | Voyager ASIC, DMA, and interrupt controller                                |
| `Einstein::Log::Memory`   | `"Memory"`   | MMU, RAM/ROM/Flash, and hardware register access                           |
| `Einstein::Log::ROM`      | `"ROM"`      | ROM loading, patching, and REx handling                                    |
| `Einstein::Log::Serial`   | `"Serial"`   | Serial port drivers (PTY, TCP, Basilisk, host)                             |
| `Einstein::Log::Network`  | `"Network"`  | NE2000 driver and usermode networking (including `TNetworkManager::Trace`) |
| `Einstein::Log::PCMCIA`   | `"PCMCIA"`   | PCMCIA controller and PC Cards (ATA, Linear, NE2000, NewsCard)             |
| `Einstein::Log::Platform` | `"Platform"` | Platform manager, events, and NewtonScript host bridge                     |
| `Einstein::Log::Power`    | `"Power"`    | Power management and battery state                                         |
| `Einstein::Log::Sound`    | `"Sound"`    | Audio managers (CoreAudio, PortAudio, PulseAudio, etc.)                    |
| `Einstein::Log::Screen`   | `"Screen"`   | Screen/display managers                                                    |
| `Einstein::Log::Tablet`   | `"Tablet"`   | Pen/tablet input                                                           |
| `Einstein::Log::App`      | `"App"`      | Frontend application lifecycle, settings, and CLI                          |
| `Einstein::Log::Monitor`  | `"Monitor"`  | Debugger/monitor subsystem                                                 |
| `Einstein::Log::Printer`  | `"Printer"`  | Printer manager                                                            |

DCL categories (e.g. `DCL.MNP`, `DCL.Pipe`, `DCL.Dock`, `DCL.Sync`,
`DCL.Inspector`, `DCL.Exception`) can also be configured using the same
specification syntax.

## Configuration

Log levels are applied in the following order (later settings override earlier
ones):

1. Default level: `Error`
1. Environment variable: `EINSTEIN_LOG`
1. Command-line option: `--log-level`

### Specification Syntax

Both `EINSTEIN_LOG` and `--log-level` accept a comma-separated specification
parsed by `K::Log::Configure()`:

- A bare level token (e.g. `info`) sets the default level and clears any
  previous category overrides.
- A `Category=level` token (e.g. `Network=trace`) sets an explicit override for
  that category.
- Level names are case-insensitive; category names are case-sensitive.

### Examples

```sh
# Enable Network and Sound tracing via environment variable
EINSTEIN_LOG=Network=trace,Sound=trace ./Einstein

# Raise global level to warn and trace PCMCIA cards
EINSTEIN_LOG=warn,PCMCIA=trace ./Einstein

# Configure via command-line flags and write logs to a file
./Einstein --log-level=info,Network=trace --log=/tmp/einstein.log
```

### Command-Line Options

`Einstein::Log::HandleArg()` supports the following options across frontends:

- `--log-level=<spec>` or `--log-level <spec>` — apply a `K::Log::Configure()`
  specification.
- `--log=<path>`, `--log <path>`, or `-l <path>` — redirect log output to a file
  (appending) instead of `stderr`.

## Sinks and Monitor Integration

- **Console (`stderr`):** `Einstein::Log::Init()` attaches a `K::ConsoleSink`
  writing `HH:MM:SS.mmm LEVEL Category message` lines to `stderr`.
- **File (`--log`):** `Einstein::Log::SetLogFile()` replaces the `stderr`
  console sink with a `K::FileSink`.
- **Monitor (`TBufferLog`):** When a Monitor is active, `TBufferLog` attaches a
  compact `K::ILogSink` formatting records as `L [Category] message` (where `L`
  is `F`, `E`, `W`, `I`, `D`, or `T`) so diagnostics fit inside the Monitor's
  79-character ring buffer. The sink is detached automatically when `TBufferLog`
  is destroyed.
- **CLI `--monitor`:** The terminal monitor disables the `stderr` console sink
  via `Einstein::Log::DisableConsoleSink()` so log lines do not corrupt the
  full-screen terminal UI; diagnostics appear in the Monitor log pane instead
  (and are still written to disk if `--log <path>` is also passed).

## Emitting Logs in Code

Include `Emulator/Log/EinsteinLog.h` and use the `K_LOG*` macros (which skip
argument evaluation when the category/level is disabled):

```cpp
#include "Emulator/Log/EinsteinLog.h"

K_LOG_ERROR(Einstein::Log::Memory, "Invalid access at 0x%08X", addr);
K_LOG_WARN(Einstein::Log::Serial, "Port disconnected");
K_LOG_INFO(Einstein::Log::App, "Loaded ROM from %s", path);
K_LOG_DEBUG(Einstein::Log::PCMCIA, "CIS read offset 0x%04X", offset);
K_LOG_TRACE(Einstein::Log::Sound, "Buffer queued (%ld frames)", frames);

// Hex + ASCII dump (16 bytes per row):
K_LOG_HEXDUMP(Einstein::Log::Network, Trace, "RX", packet, length);
```

For high-frequency networking traces, `TNetworkManager::Trace()` is a
convenience wrapper that logs at `Einstein::Log::Network` / `LogLevel::Trace`.
