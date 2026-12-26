// ==============================
// File:			TRemoteControl.cpp
// Project:			Einstein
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

#include "TRemoteControl.h"

#include <algorithm>
#include <cstdlib>
#include <chrono>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include "Emulator/TEmulator.h"
#include "Emulator/Platform/TPlatformManager.h"
#include "Emulator/Screen/TInputManager.h"
#include "Emulator/Screen/TScreenManager.h"

TRemoteControl::TRemoteControl(TEmulator* inEmulator, TScreenManager* inScreenManager, Printer inPrinter) :
		mEmulator(inEmulator),
		mScreenManager(inScreenManager),
		mPrinter(std::move(inPrinter)),
		mDispatcher([](Action inAction) { inAction(); })
{
}

TRemoteControl::~TRemoteControl()
{
	StopListening();
}

// -------------------------------------------------------------------------- //
//  * Execute( const char* )
// -------------------------------------------------------------------------- //
bool
TRemoteControl::Execute(const char* inCommand)
{
	TPlatformManager* platform = mEmulator->GetPlatformManager();
	int x, y, ms;

	// The argument of these is the rest of the line, spaces included.
	if (::strncmp(inCommand, "ns ", 3) == 0)
	{
		std::string code(inCommand + 3);
		mDispatcher([platform, code]() { platform->EvalNewtonScript(code.c_str()); });
	} else if (::strncmp(inCommand, "nsfile ", 7) == 0)
	{
		// A whole file of NewtonScript, which may span several lines.
		FILE* f = ::fopen(inCommand + 7, "rb");
		if (f == nullptr)
		{
			mPrinter("Cannot open the NewtonScript file");
			return true;
		}
		std::string code;
		char buf[4096];
		size_t n;
		while ((n = ::fread(buf, 1, sizeof(buf), f)) > 0)
			code.append(buf, n);
		::fclose(f);
		mDispatcher([platform, code]() { platform->EvalNewtonScript(code.c_str()); });
	} else if (::strncmp(inCommand, "install ", 8) == 0)
	{
		std::string path(inCommand + 8);
		mDispatcher([platform, path]() { platform->InstallPackage(path.c_str()); });
	} else if (::strncmp(inCommand, "screenshot ", 11) == 0)
	{
		mPrinter(WriteScreenshot(mScreenManager, inCommand + 11) ? "Screenshot saved" : "Saving the screenshot failed");
	} else if (::sscanf(inCommand, "tap %i %i", &x, &y) == 2)
	{
		Tap(x, y);
	} else if (::strncmp(inCommand, "stroke ", 7) == 0)
	{
		std::vector<int> points;
		const char* p = inCommand + 7;
		char* end;
		for (long v = ::strtol(p, &end, 10); end != p; v = ::strtol(p, &end, 10))
		{
			points.push_back((int) v);
			p = end;
		}
		if (points.size() < 4 || (points.size() & 1))
		{
			mPrinter("stroke takes at least two x y pairs");
			return true;
		}
		Stroke(points);
	} else if (::sscanf(inCommand, "pendown %i %i", &x, &y) == 2)
	{
		TInputManager* input = mEmulator->GetInputManager();
		mDispatcher([input, x, y]() { input->PenDown((KUInt16) x, (KUInt16) y); });
	} else if (::strcmp(inCommand, "penup") == 0)
	{
		TInputManager* input = mEmulator->GetInputManager();
		mDispatcher([input]() { input->PenUp(); });
	} else if (::strcmp(inCommand, "power") == 0)
	{
		mDispatcher([platform]() { platform->SendPowerSwitchEvent(); });
	} else if (::sscanf(inCommand, "sleep %i", &ms) == 1)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(ms));
	} else if (mSaveState && ::strncmp(inCommand, "save ", 5) == 0)
	{
		std::string path(inCommand + 5);
		auto save = mSaveState;
		auto print = mPrinter;
		mDispatcher([save, print, path]() { print(save(path.c_str()) ? "State saved" : "Saving the state failed"); });
	} else if (mRestoreState && ::strncmp(inCommand, "restore ", 8) == 0)
	{
		std::string path(inCommand + 8);
		auto restore = mRestoreState;
		auto print = mPrinter;
		mDispatcher([restore, print, path]() { print(restore(path.c_str()) ? "State restored" : "Restoring the state failed"); });
	} else if (mQuit && ::strcmp(inCommand, "quit") == 0)
	{
		mDispatcher(mQuit);
	} else
	{
		return false;
	}
	return true;
}

// -------------------------------------------------------------------------- //
//  * Tap( int, int )
// -------------------------------------------------------------------------- //
void
TRemoteControl::Tap(int inX, int inY)
{
	// A short press: a few samples while the pen rests on the screen, as the
	// tablet would report them.
	TInputManager* input = mEmulator->GetInputManager();
	for (int i = 0; i < 5; i++)
	{
		mDispatcher([input, inX, inY]() { input->PenDown((KUInt16) inX, (KUInt16) inY); });
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
	}
	mDispatcher([input]() { input->PenUp(); });
}

// -------------------------------------------------------------------------- //
//  * Stroke( const std::vector<int>& )
// -------------------------------------------------------------------------- //
void
TRemoteControl::Stroke(const std::vector<int>& inPoints)
{
	// Move the pen through the points with a sample every 2 pixels or so,
	// 10 ms apart, as a hand would draw.
	TInputManager* input = mEmulator->GetInputManager();
	auto sample = [this, input](int inX, int inY) {
		mDispatcher([input, inX, inY]() { input->PenDown((KUInt16) inX, (KUInt16) inY); });
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	};
	sample(inPoints[0], inPoints[1]);
	for (size_t i = 2; i + 1 < inPoints.size(); i += 2)
	{
		int x0 = inPoints[i - 2], y0 = inPoints[i - 1];
		int x1 = inPoints[i], y1 = inPoints[i + 1];
		int steps = std::max(1, std::max(std::abs(x1 - x0), std::abs(y1 - y0)) / 2);
		for (int s = 1; s <= steps; s++)
			sample(x0 + (x1 - x0) * s / steps, y0 + (y1 - y0) * s / steps);
	}
	// rest a moment at the end, then lift
	for (int i = 0; i < 3; i++)
		sample(inPoints[inPoints.size() - 2], inPoints[inPoints.size() - 1]);
	mDispatcher([input]() { input->PenUp(); });
}

// -------------------------------------------------------------------------- //
//  * PrintHelp( void )
// -------------------------------------------------------------------------- //
void
TRemoteControl::PrintHelp() const
{
	mPrinter("ns code            compile and execute NewtonScript (the result goes to the log)");
	mPrinter("nsfile path        compile and execute a file of NewtonScript");
	mPrinter("install path       install a package");
	mPrinter("screenshot path    save the screen as a grayscale PNG");
	mPrinter("tap x y            tap the screen at x, y");
	mPrinter("stroke x y x y ... draw a line through the points, pen down all along");
	mPrinter("pendown x y        put the pen down, or move it, at x, y");
	mPrinter("penup              lift the pen");
	mPrinter("power              press the power button");
	mPrinter("sleep ms           wait (in scripts)");
	if (mSaveState)
		mPrinter("save path          save the state to a file");
	if (mRestoreState)
		mPrinter("restore path       restore the state from a file");
}

// -------------------------------------------------------------------------- //
//  * StartListening( const char* )
// -------------------------------------------------------------------------- //
bool
TRemoteControl::StartListening(const char* inPath)
{
	if (mListening)
		return false;
	struct stat st;
	if (::stat(inPath, &st) != 0)
	{
		if (::mkfifo(inPath, 0600) != 0)
			return false;
	} else if (!S_ISFIFO(st.st_mode))
	{
		return false;
	}
	// Read and write, so the pipe never reports end-of-file between writers.
	mPipe = ::open(inPath, O_RDWR | O_CLOEXEC);
	if (mPipe < 0)
		return false;
	mListening = true;
	mListener = std::thread(&TRemoteControl::ListenLoop, this);
	return true;
}

void
TRemoteControl::StopListening()
{
	if (!mListening)
		return;
	mListening = false;
	if (mListener.joinable())
		mListener.join();
	::close(mPipe);
	mPipe = -1;
}

void
TRemoteControl::ListenLoop()
{
	std::string line;
	char buf[1024];
	while (mListening)
	{
		fd_set fds;
		FD_ZERO(&fds);
		FD_SET(mPipe, &fds);
		struct timeval timeout = { 0, 200000 };
		int ready = ::select(mPipe + 1, &fds, nullptr, nullptr, &timeout);
		if (ready < 0 && errno != EINTR)
			break;
		if (ready <= 0)
			continue;
		ssize_t n = ::read(mPipe, buf, sizeof(buf));
		if (n <= 0)
			continue;
		line.append(buf, (size_t) n);
		size_t eol;
		while ((eol = line.find('\n')) != std::string::npos)
		{
			std::string command = line.substr(0, eol);
			line.erase(0, eol + 1);
			if (!command.empty() && command.back() == '\r')
				command.pop_back();
			if (!command.empty() && !Execute(command.c_str()))
				mPrinter(("Unknown remote command: " + command).c_str());
		}
	}
}

// -------------------------------------------------------------------------- //
//  * WriteScreenshot( TScreenManager*, const char* )
// The PNG is uncompressed (stored deflate blocks), so no library is needed.
// -------------------------------------------------------------------------- //
static KUInt32
PNGCRC32(const KUInt8* inData, size_t inLength)
{
	static KUInt32 sTable[256];
	static bool sTableReady = false;
	if (!sTableReady)
	{
		for (KUInt32 n = 0; n < 256; n++)
		{
			KUInt32 c = n;
			for (int k = 0; k < 8; k++)
				c = (c & 1) ? 0xEDB88320U ^ (c >> 1) : c >> 1;
			sTable[n] = c;
		}
		sTableReady = true;
	}
	KUInt32 c = 0xFFFFFFFFU;
	for (size_t i = 0; i < inLength; i++)
		c = sTable[(c ^ inData[i]) & 0xFF] ^ (c >> 8);
	return c ^ 0xFFFFFFFFU;
}

static void
PNGPutBE32(std::vector<KUInt8>& ioOut, KUInt32 inValue)
{
	ioOut.push_back((KUInt8) (inValue >> 24));
	ioOut.push_back((KUInt8) (inValue >> 16));
	ioOut.push_back((KUInt8) (inValue >> 8));
	ioOut.push_back((KUInt8) inValue);
}

static void
PNGPutChunk(std::vector<KUInt8>& ioOut, const char* inType, const std::vector<KUInt8>& inData)
{
	PNGPutBE32(ioOut, (KUInt32) inData.size());
	std::vector<KUInt8> typeAndData(inType, inType + 4);
	typeAndData.insert(typeAndData.end(), inData.begin(), inData.end());
	ioOut.insert(ioOut.end(), typeAndData.begin(), typeAndData.end());
	PNGPutBE32(ioOut, PNGCRC32(typeAndData.data(), typeAndData.size()));
}

bool
TRemoteControl::WriteScreenshot(TScreenManager* inScreenManager, const char* inPath)
{
	const KUInt8* screen = inScreenManager->GetScreenBuffer();
	if (screen == nullptr)
		return false;
	// 4 bits per pixel, the left pixel in the high nibble, 0 is black
	const KUInt32 width = inScreenManager->GetScreenWidth();
	const KUInt32 height = inScreenManager->GetScreenHeight();
	const KUInt32 srcPitch = width / 2;

	// scanlines, each after its filter type (0, none)
	std::vector<KUInt8> raw;
	raw.reserve((width + 1) * height);
	for (KUInt32 y = 0; y < height; y++)
	{
		raw.push_back(0);
		const KUInt8* row = screen + y * srcPitch;
		for (KUInt32 x = 0; x < width; x++)
		{
			KUInt8 nibble = (x & 1) ? (row[x / 2] & 0x0F) : (row[x / 2] >> 4);
			raw.push_back((KUInt8) (nibble * 17));
		}
	}

	// a zlib stream of stored blocks
	std::vector<KUInt8> zlib = { 0x78, 0x01 };
	KUInt32 adlerA = 1, adlerB = 0;
	size_t pos = 0;
	do
	{
		size_t len = std::min<size_t>(65535, raw.size() - pos);
		bool last = (pos + len == raw.size());
		zlib.push_back(last ? 1 : 0);
		zlib.push_back((KUInt8) len);
		zlib.push_back((KUInt8) (len >> 8));
		zlib.push_back((KUInt8) ~len);
		zlib.push_back((KUInt8) (~len >> 8));
		for (size_t i = 0; i < len; i++)
		{
			KUInt8 b = raw[pos + i];
			zlib.push_back(b);
			adlerA = (adlerA + b) % 65521;
			adlerB = (adlerB + adlerA) % 65521;
		}
		pos += len;
	} while (pos < raw.size());
	PNGPutBE32(zlib, (adlerB << 16) | adlerA);

	std::vector<KUInt8> png = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
	std::vector<KUInt8> ihdr;
	PNGPutBE32(ihdr, width);
	PNGPutBE32(ihdr, height);
	ihdr.push_back(8); // bit depth
	ihdr.push_back(0); // grayscale
	ihdr.push_back(0); // deflate
	ihdr.push_back(0); // adaptive filtering
	ihdr.push_back(0); // no interlace
	PNGPutChunk(png, "IHDR", ihdr);
	PNGPutChunk(png, "IDAT", zlib);
	PNGPutChunk(png, "IEND", {});

	// Write a temporary file, then rename it, so a reader never sees half a file.
	std::string tmp = std::string(inPath) + ".tmp";
	FILE* f = ::fopen(tmp.c_str(), "wb");
	if (f == nullptr)
		return false;
	bool ok = ::fwrite(png.data(), 1, png.size(), f) == png.size();
	ok = (::fclose(f) == 0) && ok;
	ok = ok && ::rename(tmp.c_str(), inPath) == 0;
	return ok;
}
