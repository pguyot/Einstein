// SPDX-License-Identifier: CC0-1.0
// ==============================
// File:			EinsteinLog.h
// Project:			Einstein
// ==============================

#ifndef _EINSTEIN_LOG_H
#define _EINSTEIN_LOG_H

#include <K/Log/KLog.h>

#include <memory>
#include <string_view>

class TBufferLog;

namespace Einstein::Log {

inline constexpr std::string_view General = "General";
inline constexpr std::string_view Guest = "Guest";
inline constexpr std::string_view CPU = "CPU";
inline constexpr std::string_view Voyager = "Voyager";
inline constexpr std::string_view Memory = "Memory";
inline constexpr std::string_view ROM = "ROM";
inline constexpr std::string_view Serial = "Serial";
inline constexpr std::string_view Network = "Network";
inline constexpr std::string_view PCMCIA = "PCMCIA";
inline constexpr std::string_view Platform = "Platform";
inline constexpr std::string_view Power = "Power";
inline constexpr std::string_view Sound = "Sound";
inline constexpr std::string_view Screen = "Screen";
inline constexpr std::string_view Tablet = "Tablet";
inline constexpr std::string_view App = "App";
inline constexpr std::string_view Monitor = "Monitor";
inline constexpr std::string_view Printer = "Printer";

/// Initialize Einstein's K::Log subsystem (idempotent).
/// Attaches a ConsoleSink (stderr) once, reads EINSTEIN_LOG from the
/// environment, and applies inSpec if non-null/non-empty.
void Init(const char* inSpec = nullptr);

/// Redirects K::Log output to inPath (or leaves it on stderr if inPath is
/// null/empty).
void SetLogFile(const char* inPath);

/// Removes the default stderr ConsoleSink if it is still active (no-op if
/// SetLogFile() already replaced it with a FileSink).
void DisableConsoleSink();

/// Attaches a compact K::Log sink that forwards log records to inLog.
std::shared_ptr<K::ILogSink> AttachBufferLog(TBufferLog* inLog);

/// Detaches a buffer log sink previously returned by AttachBufferLog().
void DetachBufferLog(const std::shared_ptr<K::ILogSink>& inSink);

/// Parses --log-level=<spec>, --log-level <spec>, --log=<path>, --log <path>,
/// and -l <path> at argv[inIndex].
/// Returns args consumed (1 or 2), 0 if unrecognized, or -1 if a value is missing.
int HandleArg(int argc, const char* const argv[], int inIndex);

} // namespace Einstein::Log

#endif
// _EINSTEIN_LOG_H
