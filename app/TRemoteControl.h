// ==============================
// File:			TRemoteControl.h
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

#ifndef _TREMOTECONTROL_H
#define _TREMOTECONTROL_H

#include <K/Defines/KDefinitions.h>

#include <atomic>
#include <functional>
#include <string>
#include <thread>
#include <vector>

class TEmulator;
class TScreenManager;

///
/// Text commands that drive the emulator from a script: evaluate NewtonScript,
/// install packages, tap the screen, take screenshots, save and restore states.
///
/// The console app runs them from its prompt. A windowed app can also read them
/// from a named pipe (StartListening), so a script drives the emulator while
/// the user watches it.
///
class TRemoteControl
{
public:
	using Action = std::function<void()>;
	/// Runs an action on the thread that owns the emulator's input (the UI thread).
	using Dispatcher = std::function<void(Action)>;
	using Printer = std::function<void(const char*)>;
	using StateHandler = std::function<bool(const char*)>;

	TRemoteControl(TEmulator* inEmulator, TScreenManager* inScreenManager, Printer inPrinter);
	~TRemoteControl();

	/// By default actions run on the calling thread.
	void SetDispatcher(Dispatcher inDispatcher) { mDispatcher = std::move(inDispatcher); }

	/// Enables "save path" and "restore path".
	void
	SetStateHandlers(StateHandler inSave, StateHandler inRestore)
	{
		mSaveState = std::move(inSave);
		mRestoreState = std::move(inRestore);
	}

	/// Enables "quit".
	void SetQuitHandler(Action inQuit) { mQuit = std::move(inQuit); }

	///
	/// Run a command line.
	/// \return false if the command is not one of ours.
	///
	bool Execute(const char* inCommand);

	///
	/// Read commands, one per line, from the named pipe at inPath (created if
	/// needed) on a thread of our own.
	///
	bool StartListening(const char* inPath);

	/// Stop reading the pipe.
	void StopListening();

	/// Print the commands.
	void PrintHelp() const;

	/// Write the screen to inPath as an 8-bit grayscale PNG.
	static bool WriteScreenshot(TScreenManager* inScreenManager, const char* inPath);

private:
	void Tap(int inX, int inY);
	void Stroke(const std::vector<int>& inPoints);
	void ListenLoop();

	TEmulator* mEmulator;
	TScreenManager* mScreenManager;
	Printer mPrinter;
	Dispatcher mDispatcher;
	StateHandler mSaveState;
	StateHandler mRestoreState;
	Action mQuit;

	int mPipe { -1 };
	std::thread mListener;
	std::atomic<bool> mListening { false };
};

#endif
		// _TREMOTECONTROL_H
