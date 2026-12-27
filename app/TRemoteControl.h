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

#include <K/Log/KLog.h>

#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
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
	/// Returns false if it can't take the action now.
	using Dispatcher = std::function<bool(Action)>;
	/// Shows a message: LogLevel::Error if a command failed, else LogLevel::Info.
	using Printer = std::function<void(K::LogLevel, const char*)>;
	/// Receives the result of a save or restore, on any thread.
	using StateDone = std::function<void(bool)>;
	using StateHandler = std::function<bool(const char*, StateDone)>;

	TRemoteControl(TEmulator* inEmulator, TScreenManager* inScreenManager, Printer inPrinter);
	~TRemoteControl();

	/// By default actions run on the calling thread.
	void
	SetDispatcher(Dispatcher inDispatcher)
	{
		mDispatcher = std::move(inDispatcher);
	}

	/// Enables "save path" and "restore path". The handlers run through the
	/// dispatcher and return true if the request was accepted. Then they must
	/// call the StateDone with the result.
	void
	SetStateHandlers(StateHandler inSave, StateHandler inRestore)
	{
		mSaveState = std::move(inSave);
		mRestoreState = std::move(inRestore);
	}

	/// Replaces the wait of "sleep" and between the points of a stroke. Takes
	/// milliseconds and returns false if something ended the wait early.
	using Waiter = std::function<bool(int)>;
	void
	SetWaiter(Waiter inWaiter)
	{
		mWaiter = std::move(inWaiter);
	}

	/// Enables "quit".
	void
	SetQuitHandler(Action inQuit)
	{
		mQuit = std::move(inQuit);
	}

	///
	/// Run a command line.
	/// \return false if the command is not one of ours.
	///
	bool Execute(std::string_view inCommand);

	///
	/// Read commands, one per line, from the named pipe at inPath (created if
	/// needed) on a thread of our own. The pipe must belong to the user, and
	/// others must not be able to write to it. Needs HAVE_MKFIFO.
	///
	bool StartListening(const char* inPath);

	/// Stop reading the pipe. Ends a running command, and drops actions that
	/// were dispatched but did not run yet. Call this on the UI thread.
	void StopListening();

	/// Print the commands.
	void PrintHelp() const;

private:
	/// Shared with the dispatched actions, which may outlive us.
	struct SSync {
		std::mutex fMutex;
		std::condition_variable fCondVar;
		bool fCancelled { false };
	};

	/// Run an action through the dispatcher and wait until it is done.
	/// \return false if we stopped listening meanwhile.
	bool Dispatch(Action inAction);
	/// Sleep. \return false if we stopped listening, or the waiter ended it.
	bool Wait(int inMilliseconds);
	void TransferState(const StateHandler& inRequest, std::string_view inPath, const char* inSuccess, const char* inFailure);
	void Info(const char* inMessage) const;
	void Error(const char* inMessage) const;
	/// Is the point on the screen? Prints a message if not.
	bool CheckPoint(int inX, int inY) const;
	void InstallFile(const std::string& inPath);
	void EvalFile(const std::string& inPath);
	void Tap(int inX, int inY);
	void Stroke(const std::vector<int>& inPoints);
	void ListenLoop();
	void ClosePipes();

	TEmulator* mEmulator;
	TScreenManager* mScreenManager;
	Printer mPrinter;
	Dispatcher mDispatcher;
	StateHandler mSaveState;
	StateHandler mRestoreState;
	Action mQuit;
	Waiter mWaiter;

	std::shared_ptr<SSync> mSync;
	int mPipe { -1 };
	int mWakeUpPipe[2] { -1, -1 }; ///< ends the poll() in ListenLoop()
	std::thread mListener;
	std::atomic<bool> mListening { false };
};

#endif
// _TREMOTECONTROL_H
