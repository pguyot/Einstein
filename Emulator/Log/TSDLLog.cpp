// ==============================
// File:			TSDLLog.cp
// Project:			Einstein
//
// Copyright 2025 by Matthias Melcher.
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License along
// with this program; if not, write to the Free Software Foundation, Inc.,
// 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
// ==============================
// $Id$
// ==============================

#include "TSDLLog.h"

#include <K/Log/KLog.h>
#include <SDL3/SDL_log.h>

#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string_view>

namespace {
std::mutex gCaptureMutex;
std::deque<std::string> gCapturedLines;
constexpr size_t kMaxCapturedLines = 300;
SDL_LogOutputFunction gDefaultOutput = nullptr;
void* gDefaultUserData = nullptr;

void
AppendCapturedLine(std::string_view inLine)
{
	if (inLine.empty() || inLine.find("Handle event ") != std::string_view::npos)
	{
		return; // one line per SDL event would hide everything else
	}
	std::lock_guard<std::mutex> lock(gCaptureMutex);
	gCapturedLines.emplace_back(inLine);
	while (gCapturedLines.size() > kMaxCapturedLines)
	{
		gCapturedLines.pop_front();
	}
}

#ifdef __ANDROID__
SDL_LogPriority
ToSDLPriority(K::LogLevel inLevel)
{
	switch (inLevel)
	{
		case K::LogLevel::Fatal:
			return SDL_LOG_PRIORITY_CRITICAL;
		case K::LogLevel::Error:
			return SDL_LOG_PRIORITY_ERROR;
		case K::LogLevel::Warn:
			return SDL_LOG_PRIORITY_WARN;
		case K::LogLevel::Info:
			return SDL_LOG_PRIORITY_INFO;
		case K::LogLevel::Debug:
			return SDL_LOG_PRIORITY_DEBUG;
		case K::LogLevel::Trace:
			return SDL_LOG_PRIORITY_TRACE;
		case K::LogLevel::Off:
		default:
			return SDL_LOG_PRIORITY_INFO;
	}
}
#endif

class SDLLogSink final : public K::ILogSink
{
public:
	void
	Write(const K::LogRecord& inRecord, std::string_view inFormatted) override
	{
		(void) inRecord;
		size_t pos = 0;
		while (pos < inFormatted.size())
		{
			size_t nl = inFormatted.find('\n', pos);
			std::string_view line = (nl == std::string_view::npos)
				? inFormatted.substr(pos)
				: inFormatted.substr(pos, nl - pos);
			if (!line.empty() && line.back() == '\r')
			{
				line.remove_suffix(1);
			}
			if (!line.empty())
			{
				AppendCapturedLine(line);
#ifdef __ANDROID__
				if (gDefaultOutput)
				{
					std::string lineStr(line);
					gDefaultOutput(gDefaultUserData, SDL_LOG_CATEGORY_APPLICATION,
						ToSDLPriority(inRecord.level), lineStr.c_str());
				}
#endif
			}
			if (nl == std::string_view::npos)
			{
				break;
			}
			pos = nl + 1;
		}
	}
};

void SDLCALL
CaptureOutput(void* inUserData, int inCategory,
	SDL_LogPriority inPriority, const char* inMessage)
{
	(void) inUserData;
	if (gDefaultOutput)
	{
		gDefaultOutput(gDefaultUserData, inCategory, inPriority, inMessage);
	}
	if (!inMessage)
	{
		return;
	}
	AppendCapturedLine(inMessage);
}
}

void
TSDLLog::InstallCapture(void)
{
	static std::once_flag sOnce;
	std::call_once(sOnce, []() {
		SDL_GetLogOutputFunction(&gDefaultOutput, &gDefaultUserData);
		SDL_SetLogOutputFunction(CaptureOutput, nullptr);
		K::Log::AddSink(std::make_shared<SDLLogSink>());
	});
}

std::vector<std::string>
TSDLLog::RecentLines(size_t inMaxLines)
{
	std::lock_guard<std::mutex> lock(gCaptureMutex);
	size_t n = gCapturedLines.size() < inMaxLines ? gCapturedLines.size() : inMaxLines;
	return std::vector<std::string>(gCapturedLines.end() - n, gCapturedLines.end());
}

// -------------------------------------------------------------------------- //
// Constantes
// -------------------------------------------------------------------------- //

// -------------------------------------------------------------------------- //
//  * TStdOutLog( void )
// -------------------------------------------------------------------------- //
TSDLLog::TSDLLog(void)
{
}

// -------------------------------------------------------------------------- //
//  * DoLogLine( const char* )
// -------------------------------------------------------------------------- //
void
TSDLLog::DoLogLine(const char* inLine)
{
	// Log a message with SDL_LOG_CATEGORY_APPLICATION and SDL_LOG_PRIORITY_INFO.
	SDL_Log(" %s", inLine);
}

// ======================================================================= //
// I am professionally trained in computer science, which is to say        //
// (in all seriousness) that I am extremely poorly educated.               //
//                 -- Joseph Weizenbaum, "Computer Power and Human Reason" //
// ======================================================================= //
