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
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <utility>

#ifndef _WIN32
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "Emulator/EinsteinConfig.h"
#include "Emulator/TEmulator.h"
#include "Emulator/Platform/TPlatformManager.h"
#include "Emulator/Screen/TInputManager.h"
#include "Emulator/Screen/TScreenManager.h"

// -------------------------------------------------------------------------- //
//  * ParseNumbers( std::string_view, std::vector<int>& )
// Decimal numbers, separated by blanks, and nothing else.
// -------------------------------------------------------------------------- //
static bool
ParseNumbers(std::string_view inText, std::vector<int>& outNumbers)
{
	static constexpr std::string_view kBlanks = " \t";
	outNumbers.clear();
	while (true)
	{
		const std::size_t start = inText.find_first_not_of(kBlanks);
		if (start == std::string_view::npos)
			return true;
		inText.remove_prefix(start);
		const std::string_view word = inText.substr(0, inText.find_first_of(kBlanks));
		int number = 0;
		const char* const end = word.data() + word.size();
		const auto [parsed, error] = std::from_chars(word.data(), end, number, 10);
		if (error != std::errc() || parsed != end)
			return false;
		outNumbers.push_back(number);
		inText.remove_prefix(word.size());
	}
}

TRemoteControl::TRemoteControl(TEmulator* inEmulator, TScreenManager* inScreenManager, Printer inPrinter) :
		mEmulator(inEmulator),
		mScreenManager(inScreenManager),
		mPrinter(std::move(inPrinter)),
		mSync(std::make_shared<SSync>())
{
}

TRemoteControl::~TRemoteControl()
{
	StopListening();
}

// -------------------------------------------------------------------------- //
//  * Dispatch( Action )
// Waits for the action, so commands take effect in the order they are given.
// StopListening() ends the wait; an action that did not start by then is
// dropped. It may run after we are gone, so it only uses what it holds.
// -------------------------------------------------------------------------- //
bool
TRemoteControl::Dispatch(Action inAction)
{
	if (!mDispatcher)
	{
		inAction();
		return true;
	}
	std::shared_ptr<SSync> sync = mSync;
	auto done = std::make_shared<bool>(false);
	Action action = [sync, done, inAction]() {
		{
			std::lock_guard<std::mutex> lock(sync->fMutex);
			if (sync->fCancelled)
				return;
		}
		inAction();
		std::lock_guard<std::mutex> lock(sync->fMutex);
		*done = true;
		sync->fCondVar.notify_all();
	};
	// refused if the UI thread has too much to do: try again
	while (!mDispatcher(action))
	{
		if (!Wait(10))
			return false;
	}
	std::unique_lock<std::mutex> lock(sync->fMutex);
	sync->fCondVar.wait(lock, [&]() { return *done || sync->fCancelled; });
	return *done;
}

// -------------------------------------------------------------------------- //
//  * Wait( int )
// -------------------------------------------------------------------------- //
bool
TRemoteControl::Wait(int inMilliseconds)
{
	if (mWaiter)
		return mWaiter(inMilliseconds);
	std::unique_lock<std::mutex> lock(mSync->fMutex);
	return !mSync->fCondVar.wait_for(lock, std::chrono::milliseconds(inMilliseconds),
		[this]() { return mSync->fCancelled; });
}

// -------------------------------------------------------------------------- //
//  * Info( const char* ) const
//  * Error( const char* ) const
// -------------------------------------------------------------------------- //
void
TRemoteControl::Info(const char* inMessage) const
{
	mPrinter(K::LogLevel::Info, inMessage);
}

void
TRemoteControl::Error(const char* inMessage) const
{
	mPrinter(K::LogLevel::Error, inMessage);
}

// -------------------------------------------------------------------------- //
//  * TransferState( const StateHandler&, std::string_view, const char*, const char* )
// The handler only hands the request to the monitor. Wait until it is done.
// -------------------------------------------------------------------------- //
void
TRemoteControl::TransferState(const StateHandler& inRequest, std::string_view inPath, const char* inSuccess, const char* inFailure)
{
	enum class EResult { kPending,
		kFailed,
		kSucceeded };
	std::string path(inPath);
	std::shared_ptr<SSync> sync = mSync;
	auto result = std::make_shared<EResult>(EResult::kPending);
	auto done = [sync, result](bool inSucceeded) {
		std::lock_guard<std::mutex> lock(sync->fMutex);
		*result = inSucceeded ? EResult::kSucceeded : EResult::kFailed;
		sync->fCondVar.notify_all();
	};
	if (!Dispatch([inRequest, path, done]() {
			if (!inRequest(path.c_str(), done))
				done(false);
		}))
		return;
	bool succeeded;
	{
		std::unique_lock<std::mutex> lock(sync->fMutex);
		sync->fCondVar.wait(lock, [&]() { return *result != EResult::kPending || sync->fCancelled; });
		if (*result == EResult::kPending)
			return;
		succeeded = *result == EResult::kSucceeded;
	}
	if (succeeded)
		Info(inSuccess);
	else
		Error(inFailure);
}

// -------------------------------------------------------------------------- //
//  * CheckPoint( int, int ) const
// -------------------------------------------------------------------------- //
bool
TRemoteControl::CheckPoint(int inX, int inY) const
{
	// NewtonOS may rotate the screen meanwhile: read the orientation once.
	const bool landscape = (mScreenManager->GetScreenOrientation() & TScreenManager::kOrientation_LandscapeBit) != 0;
	int width = static_cast<int>(mScreenManager->GetPortraitWidth());
	int height = static_cast<int>(mScreenManager->GetPortraitHeight());
	if (landscape)
		std::swap(width, height);
	if (inX >= 0 && inY >= 0 && inX < width && inY < height)
		return true;
	Error("The point is not on the screen");
	return false;
}

// -------------------------------------------------------------------------- //
//  * OpenRegularFile( const char* )
// Only opens regular files: reading a pipe, such as our own control pipe, could
// block forever, and StopListening() with it.
// -------------------------------------------------------------------------- //
static FILE*
OpenRegularFile(const char* inPath)
{
#ifdef _WIN32
	return std::fopen(inPath, "rb");
#else
	// O_NONBLOCK: don't wait for a writer if this is a pipe
	int fd = ::open(inPath, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0)
		return nullptr;
	struct stat st;
	FILE* f = nullptr;
	if (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode))
		f = ::fdopen(fd, "rb");
	if (f == nullptr)
		::close(fd);
	return f;
#endif
}

// -------------------------------------------------------------------------- //
//  * ReadRegularFile( const std::string&, std::string& )
// -------------------------------------------------------------------------- //
static bool
ReadRegularFile(const std::string& inPath, std::string& outData)
{
	outData.clear();
	FILE* f = OpenRegularFile(inPath.c_str());
	if (f == nullptr)
		return false;
	char buf[4096];
	std::size_t n;
	while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
		outData.append(buf, n);
	const bool succeeded = std::ferror(f) == 0;
	std::fclose(f);
	return succeeded;
}

// -------------------------------------------------------------------------- //
//  * InstallFile( const std::string& )
// Reads the package here, so the UI thread never waits for a file.
// -------------------------------------------------------------------------- //
void
TRemoteControl::InstallFile(const std::string& inPath)
{
	auto package = std::make_shared<std::string>();
	if (!ReadRegularFile(inPath, *package))
	{
		Error("Cannot read the package file");
		return;
	}
	TPlatformManager* platform = mEmulator->GetPlatformManager();
	Dispatch([platform, package]() {
		platform->InstallPackage(reinterpret_cast<const uint8_t*>(package->data()),
			static_cast<uint32_t>(package->size()));
	});
}

// -------------------------------------------------------------------------- //
//  * EvalFile( const std::string& )
// A whole file of NewtonScript, which may span several lines.
// -------------------------------------------------------------------------- //
void
TRemoteControl::EvalFile(const std::string& inPath)
{
	std::string code;
	if (!ReadRegularFile(inPath, code))
	{
		Error("Cannot read the NewtonScript file");
		return;
	}
	TPlatformManager* platform = mEmulator->GetPlatformManager();
	Dispatch([platform, code]() { platform->EvalNewtonScript(code.c_str()); });
}

// -------------------------------------------------------------------------- //
//  * Execute( std::string_view )
// -------------------------------------------------------------------------- //
bool
TRemoteControl::Execute(std::string_view inCommand)
{
	const std::size_t blank = inCommand.find(' ');
	const std::string_view name = inCommand.substr(0, blank);
	// The rest of the line, with the spaces inside.
	std::string_view rest = (blank == std::string_view::npos) ? std::string_view() : inCommand.substr(blank);
	rest.remove_prefix(std::min(rest.find_first_not_of(" \t"), rest.size()));
	std::vector<int> numbers;

	if (name == "ns" || name == "nsfile" || name == "install" || name == "screenshot"
		|| (mSaveState && name == "save") || (mRestoreState && name == "restore"))
	{
		if (rest.empty())
		{
			Error("The command needs an argument");
			return true;
		}
		const std::string argument(rest);
		if (name == "ns")
		{
			TPlatformManager* platform = mEmulator->GetPlatformManager();
			Dispatch([platform, argument]() { platform->EvalNewtonScript(argument.c_str()); });
		} else if (name == "nsfile")
		{
			EvalFile(argument);
		} else if (name == "install")
		{
			InstallFile(argument);
		} else if (name == "screenshot")
		{
			if (mScreenManager->TakeSnapshot(argument) == 0)
				Info("Screenshot saved");
			else
				Error("Saving the screenshot failed");
		} else if (name == "save")
		{
			TransferState(mSaveState, rest, "State saved", "Saving the state failed");
		} else
		{
			TransferState(mRestoreState, rest, "State restored", "Restoring the state failed");
		}
	} else if (name == "tap" || name == "pendown")
	{
		if (!ParseNumbers(rest, numbers) || numbers.size() != 2)
		{
			Error("The command takes x and y");
			return true;
		}
		const int x = numbers[0];
		const int y = numbers[1];
		if (!CheckPoint(x, y))
			return true;
		if (name == "tap")
		{
			Tap(x, y);
		} else
		{
			TInputManager* input = mEmulator->GetInputManager();
			Dispatch([input, x, y]() { input->PenDown(static_cast<uint16_t>(x), static_cast<uint16_t>(y)); });
		}
	} else if (name == "stroke")
	{
		if (!ParseNumbers(rest, numbers) || numbers.size() < 4 || (numbers.size() & 1) != 0)
		{
			Error("stroke takes at least two x y pairs");
			return true;
		}
		for (std::size_t i = 0; i < numbers.size(); i += 2)
		{
			if (!CheckPoint(numbers[i], numbers[i + 1]))
				return true;
		}
		Stroke(numbers);
	} else if (name == "sleep")
	{
		if (!ParseNumbers(rest, numbers) || numbers.size() != 1 || numbers[0] < 0)
		{
			Error("sleep takes a time in milliseconds");
			return true;
		}
		Wait(numbers[0]);
	} else if (inCommand == "penup")
	{
		TInputManager* input = mEmulator->GetInputManager();
		Dispatch([input]() { input->PenUp(); });
	} else if (inCommand == "power")
	{
		TPlatformManager* platform = mEmulator->GetPlatformManager();
		Dispatch([platform]() { platform->SendPowerSwitchEvent(); });
	} else if (mQuit && inCommand == "quit")
	{
		Dispatch(mQuit);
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
		if (!Dispatch([input, inX, inY]() { input->PenDown(static_cast<uint16_t>(inX), static_cast<uint16_t>(inY)); }) || !Wait(20))
			return;
	}
	Dispatch([input]() { input->PenUp(); });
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
		return Dispatch([input, inX, inY]() { input->PenDown(static_cast<uint16_t>(inX), static_cast<uint16_t>(inY)); }) && Wait(10);
	};
	if (!sample(inPoints[0], inPoints[1]))
		return;
	for (size_t i = 2; i + 1 < inPoints.size(); i += 2)
	{
		int x0 = inPoints[i - 2], y0 = inPoints[i - 1];
		int x1 = inPoints[i], y1 = inPoints[i + 1];
		int steps = std::max<int>(1, std::max<int>(std::abs(x1 - x0), std::abs(y1 - y0)) / 2);
		for (int s = 1; s <= steps; s++)
		{
			if (!sample(x0 + (x1 - x0) * s / steps, y0 + (y1 - y0) * s / steps))
				return;
		}
	}
	// rest a moment at the end, then lift
	for (int i = 0; i < 3; i++)
	{
		if (!sample(inPoints[inPoints.size() - 2], inPoints[inPoints.size() - 1]))
			return;
	}
	Dispatch([input]() { input->PenUp(); });
}

// -------------------------------------------------------------------------- //
//  * PrintHelp( void )
// -------------------------------------------------------------------------- //
void
TRemoteControl::PrintHelp() const
{
	Info("ns code            compile and execute NewtonScript (the result goes to the log)");
	Info("nsfile path        compile and execute a file of NewtonScript");
	Info("install path       install a package");
	Info("screenshot path    save the screen as a grayscale PNG");
	Info("tap x y            tap the screen at x, y");
	Info("stroke x y x y ... draw a line through the points, pen down all along");
	Info("pendown x y        put the pen down, or move it, at x, y");
	Info("penup              lift the pen");
	Info("power              press the power button");
	Info("sleep ms           wait (in scripts)");
	if (mSaveState)
		Info("save path          save the state to a file");
	if (mRestoreState)
		Info("restore path       restore the state from a file");
}

// -------------------------------------------------------------------------- //
//  * StartListening( const char* )
// -------------------------------------------------------------------------- //
#if !HAVE_MKFIFO
bool
TRemoteControl::StartListening(const char*)
{
	Error("This system has no named pipes to read commands from");
	return false;
}

void
TRemoteControl::StopListening()
{
}
#else
bool
TRemoteControl::StartListening(const char* inPath)
{
	if (mListening)
		return false;
	struct stat st;
	if (::stat(inPath, &st) != 0)
	{
		if (::mkfifo(inPath, 0600) != 0)
		{
			Error("Cannot create the control pipe");
			return false;
		}
	} else if (!S_ISFIFO(st.st_mode))
	{
		Error("The control path is not a named pipe");
		return false;
	}
	// Read and write, so the pipe never reports end-of-file between writers.
	// Nonblocking, in case another reader empties the pipe between our poll()
	// and read(): StopListening() could not end that read.
	mPipe = ::open(inPath, O_RDWR | O_NONBLOCK | O_CLOEXEC);
	if (mPipe < 0)
	{
		Error("Cannot open the control pipe");
		return false;
	}
	// Whoever can write to the pipe can write files as us. Check the pipe we
	// opened, the path may lead somewhere else by now.
	if (::fstat(mPipe, &st) != 0 || !S_ISFIFO(st.st_mode)
		|| st.st_uid != ::geteuid() || (st.st_mode & (S_IWGRP | S_IWOTH)) != 0)
	{
		Error("The control pipe must be yours, and not writable by others");
		ClosePipes();
		return false;
	}
	if (::pipe(mWakeUpPipe) != 0)
	{
		mWakeUpPipe[0] = mWakeUpPipe[1] = -1;
		Error("Cannot create the wake-up pipe");
		ClosePipes();
		return false;
	}
	for (int fd : mWakeUpPipe)
		(void) ::fcntl(fd, F_SETFD, FD_CLOEXEC);
	mSync = std::make_shared<SSync>();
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
	{
		// end a sleep, a stroke, or the wait for an action
		std::lock_guard<std::mutex> lock(mSync->fMutex);
		mSync->fCancelled = true;
		mSync->fCondVar.notify_all();
	}
	// end the poll()
	const char wake = 0;
	(void) !::write(mWakeUpPipe[1], &wake, 1);
	if (mListener.joinable())
		mListener.join();
	ClosePipes();
}

void
TRemoteControl::ClosePipes()
{
	for (int* fd : { &mPipe, &mWakeUpPipe[0], &mWakeUpPipe[1] })
	{
		if (*fd >= 0)
			::close(*fd);
		*fd = -1;
	}
}

void
TRemoteControl::ListenLoop()
{
	std::string line;
	char buf[1024];
	struct pollfd fds[2] = { { mPipe, POLLIN, 0 }, { mWakeUpPipe[0], POLLIN, 0 } };
	while (mListening)
	{
		if (::poll(fds, 2, -1) < 0)
		{
			if (errno == EINTR)
				continue;
			Error("Waiting for the control pipe failed");
			return;
		}
		if (fds[1].revents != 0)
			return; // StopListening()
		if (fds[0].revents == 0)
			continue;
		// Codacy (flawfinder) warns about any read() in a loop. This one is
		// safe: it reads at most sizeof(buf) bytes, and only the n bytes it
		// returned are used.
		const std::ptrdiff_t n = ::read(mPipe, buf, sizeof(buf)); // Flawfinder: ignore
		if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
			continue; // another reader was faster: wait again
		if (n <= 0)
		{
			Error("Reading the control pipe failed");
			return;
		}
		line.append(buf, static_cast<std::size_t>(n));
		std::size_t eol;
		while (mListening && (eol = line.find('\n')) != std::string::npos)
		{
			std::string command = line.substr(0, eol);
			line.erase(0, eol + 1);
			if (!command.empty() && command.back() == '\r')
				command.pop_back();
			if (!command.empty() && !Execute(command))
				Error(("Unknown remote command: " + command).c_str());
		}
	}
}
#endif
