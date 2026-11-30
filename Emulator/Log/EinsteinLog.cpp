// SPDX-License-Identifier: CC0-1.0
// ==============================
// File:			EinsteinLog.cpp
// Project:			Einstein
// ==============================

#include "Emulator/Log/EinsteinLog.h"
#include "Emulator/Log/TBufferLog.h"
#include "K/Log/KLog.h"

#include <K/Log/KLogSinks.h>

#include <cstring>
#include <memory>
#include <mutex>
#include <string>

namespace Einstein::Log {

namespace {
	std::mutex sPrimarySinkMutex;
	std::shared_ptr<K::ILogSink> sPrimarySink;
	bool sUsingConsoleSink = false;

	char
	LevelChar(K::LogLevel inLevel)
	{
		switch (inLevel)
		{
			case K::LogLevel::Fatal:
				return 'F';
			case K::LogLevel::Error:
				return 'E';
			case K::LogLevel::Warn:
				return 'W';
			case K::LogLevel::Info:
				return 'I';
			case K::LogLevel::Debug:
				return 'D';
			case K::LogLevel::Trace:
				return 'T';
			default:
				return '?';
		}
	}

	class TBufferLogSink final : public K::ILogSink
	{
	public:
		explicit TBufferLogSink(TBufferLog* inLog) :
				mLog(inLog)
		{
		}

		bool
		NeedsFormattedText() const override
		{
			return false;
		}

		void
		Write(const K::LogRecord& inRecord, std::string_view) override
		{
			if (!mLog)
			{
				return;
			}
			std::string prefix;
			prefix.reserve(inRecord.category.size() + 5);
			prefix.push_back(LevelChar(inRecord.level));
			prefix.append(" [");
			prefix.append(inRecord.category);
			prefix.append("] ");

			std::string_view msg = inRecord.message;
			size_t pos = 0;
			do
			{
				size_t nl = msg.find('\n', pos);
				std::string_view part = (nl == std::string_view::npos)
					? msg.substr(pos)
					: msg.substr(pos, nl - pos);
				if (!part.empty() && part.back() == '\r')
				{
					part.remove_suffix(1);
				}
				if (nl == std::string_view::npos && part.empty() && pos > 0)
				{
					break;
				}
				std::string line = prefix;
				line.append(part);
				mLog->LogLine(line.c_str());
				if (nl == std::string_view::npos)
				{
					break;
				}
				pos = nl + 1;
			} while (pos <= msg.size());
		}

	private:
		TBufferLog* mLog;
	};
} // namespace

void
Init(const char* inSpec)
{
	static std::once_flag sOnce;
	std::call_once(sOnce, []() {
		K::Log::SetDefaultLevel(K::LogLevel::Error);
		{
			std::lock_guard<std::mutex> lock(sPrimarySinkMutex);
			sPrimarySink = std::make_shared<K::ConsoleSink>();
			sUsingConsoleSink = true;
			K::Log::AddSink(sPrimarySink);
		}
		K::Log::ConfigureFromEnv("EINSTEIN_LOG");
	});

	if (inSpec != nullptr && inSpec[0] != '\0')
	{
		K::Log::Configure(inSpec);
	}
}

void
SetLogFile(const char* inPath)
{
	Init();
	if (inPath == nullptr || inPath[0] == '\0')
	{
		return;
	}
	auto sink = std::make_shared<K::FileSink>(inPath);
	if (sink->IsOpen())
	{
		std::lock_guard<std::mutex> lock(sPrimarySinkMutex);
		if (sPrimarySink)
		{
			K::Log::RemoveSink(sPrimarySink);
		}
		sPrimarySink = std::move(sink);
		sUsingConsoleSink = false;
		K::Log::AddSink(sPrimarySink);
	} else
	{
		K_LOG_ERROR(Einstein::Log::App, "Could not open log file '%s', logging to stderr", inPath);
	}
}

void
DisableConsoleSink()
{
	Init();
	std::lock_guard<std::mutex> lock(sPrimarySinkMutex);
	if (sUsingConsoleSink && sPrimarySink)
	{
		K::Log::RemoveSink(sPrimarySink);
		sPrimarySink.reset();
		sUsingConsoleSink = false;
	}
}

std::shared_ptr<K::ILogSink>
AttachBufferLog(TBufferLog* inLog)
{
	if (!inLog)
	{
		return nullptr;
	}
	auto sink = std::make_shared<TBufferLogSink>(inLog);
	K::Log::AddSink(sink);
	return sink;
}

void
DetachBufferLog(const std::shared_ptr<K::ILogSink>& inSink)
{
	if (inSink)
	{
		K::Log::RemoveSink(inSink);
	}
}

int
HandleArg(int argc, const char* const argv[], int inIndex)
{
	if (inIndex >= argc || argv[inIndex] == nullptr)
	{
		return 0;
	}
	const char* arg = argv[inIndex];
	if (std::strncmp(arg, "--log-level=", 12) == 0)
	{
		Init(&arg[12]);
		return 1;
	}
	if (std::strcmp(arg, "--log-level") == 0)
	{
		if (inIndex + 1 >= argc)
		{
			return -1;
		}
		Init(argv[inIndex + 1]);
		return 2;
	}
	if (std::strncmp(arg, "--log=", 6) == 0)
	{
		SetLogFile(&arg[6]);
		return 1;
	}
	if (std::strcmp(arg, "--log") == 0 || std::strcmp(arg, "-l") == 0)
	{
		if (inIndex + 1 >= argc || argv[inIndex + 1][0] == '-')
		{
			return -1;
		}
		SetLogFile(argv[inIndex + 1]);
		return 2;
	}
	return 0;
}

} // namespace Einstein::Log
