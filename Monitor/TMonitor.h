
// ==============================
// File:			TMonitor.h
// Project:			Einstein
//
// Copyright 2003-2007 by Paul Guyot (pguyot@kallisys.net).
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

#ifndef _TMONITOR_H
#define _TMONITOR_H

#include <K/Defines/KDefinitions.h>
#include <K/Threads/TCondVar.h>
#include <K/Threads/TMutex.h>
#include <K/Threads/TThread.h>

#include <atomic>
#include <functional>
#include <mutex>
#include <string>

#include "TMonitorCore.h"
#include "Emulator/Log/TBufferLog.h"

class TEmulator;
class TMemory;
class TARMProcessor;
class TInterruptManager;
class TSymbolList;

///
/// Class for the monitor (in monitor mode).
///
/// \author Paul Guyot <pguyot@kallisys.net>
/// \version $Revision: 113 $
///
/// \test	aucun test défini.
///
class TMonitor : public TMonitorCore
{
public:
	///
	/// Constructor from the emulator.
	///
	TMonitor(
		TBufferLog* inLog,
		TEmulator* inEmulator,
		TSymbolList* inSymbolList,
		const char* inMonitorStartupScriptPath);

	///
	/// Destructor.
	///
	virtual ~TMonitor(void);

	///
	/// Draw screen.
	/// Return true if the screen was erased.
	///
	virtual bool DrawScreen();

	///
	/// Determine if the machine is halted.
	///
	bool
	IsHalted(void) const
	{
		return mHalted;
	}

	///
	/// Was the last screen update showing the "Halted..." screen?
	///
	bool
	IsLastScreenHalted() const
	{
		return mLastScreenHalted;
	}

	///
	/// Was the last screen update showing the "Halted..." screen?
	///
	void
	SetLastScreenHalted(bool v)
	{
		mLastScreenHalted = v;
	}

	///
	/// Monitor loop.
	///
	void Run(void);

	///
	/// Exit from monitor loop.
	///
	void Stop(void);

	/// Receives the result of a save or load request.
	using StateRequestDone = std::function<void(bool inSucceeded)>;

	///
	/// Save the emulator state to a file. Call this from the UI thread, while
	/// the emulator runs or while it is halted. A running emulator is stopped,
	/// saved, and continues to run, or stays halted if inHaltAfter is set.
	/// The save is done by the monitor thread, use IsStateRequestPending() to
	/// see when it is done. A fast start file holds a checksum of the flash
	/// instead of its contents (see TEmulator::EStateKind).
	/// If the request is accepted, inDone is called with the result of this
	/// very request when it is done, on the thread that did it.
	/// \return false if the monitor is busy and the state was not saved.
	///
	bool RequestSaveState(const char* inPath, bool inFastStart = false, bool inHaltAfter = false, StateRequestDone inDone = nullptr);

	///
	/// True while a request from RequestSaveState() and friends waits for the
	/// monitor thread or is being done.
	///
	bool
	IsStateRequestPending() const
	{
		return mStateRequest != kStateRequestNone;
	}

	///
	/// True if the last save or load request succeeded. Read it once
	/// IsStateRequestPending() is false; TEmulator::GetLastStateError() says
	/// why it failed.
	///
	bool
	LastStateRequestSucceeded() const
	{
		return mLastStateRequestOK;
	}

	///
	/// Load the emulator state from a file, see RequestSaveState(). With
	/// inOverwriteCards, a debug file also replaces the contents of PCMCIA
	/// cards that changed since it was saved (see TEmulator::LoadState()).
	/// \return false if the monitor is busy and the state was not loaded.
	///
	bool RequestLoadState(const char* inPath, bool inOverwriteCards = false, StateRequestDone inDone = nullptr);

	///
	/// Check that saving and loading the state is symmetric: save the state
	/// to <inBasePath>A.state, load it, save it again to <inBasePath>B.state,
	/// and compare both files. The result is printed to the monitor log.
	/// Call from the UI thread, see RequestSaveState().
	/// \return false if the monitor is busy and the check did not run.
	///
	bool RequestCheckState(const char* inBasePath);

	///
	/// Reset the machine (see TEmulator::ResetState()). Call from the UI
	/// thread, see RequestSaveState(). A running emulator continues to run.
	/// With inZAPMemory, it is a Brain Wipe: NewtonOS offers to erase the
	/// flash when it boots.
	/// \return false if the monitor is busy and the machine was not reset.
	///
	bool RequestReset(bool inZAPMemory = false);

	///
	/// Stop the emulator, call inWork on the calling thread while the
	/// monitor thread waits for a command (so the emulator can't run), then
	/// let the emulator run again if it was running. Use it for changes the
	/// emulator thread must not see halfway, such as removing a PC Card.
	/// Call from the UI thread, not from the monitor or emulator thread.
	/// \return false if a state request is pending; inWork was not called.
	///
	bool RunWhileHalted(const std::function<void()>& inWork);

	///
	/// Let a halted emulator run again, for example after
	/// RequestSaveState(path, fast, true). Waits until the monitor thread
	/// waits for a command, so the run command can't get lost while the
	/// monitor is still finishing a request. Call from the UI thread.
	/// \return false if the monitor did not get there within inTimeoutMS.
	///
	bool ResumeEmulator(KUInt32 inTimeoutMS = 10000);

	///
	/// Print help for the available commands.
	///
	void PrintHelp(void);

	///
	/// Print help for the log commands.
	///
	void PrintLoggingHelp(void);

	///
	/// Print help for the script commands.
	///
	void PrintScriptingHelp(void);

	///
	/// Print help for the watchpoint commands.
	///
	void PrintWatchpointHelp(void);

	///
	/// Output a line.
	///
	virtual void
	PrintLine(const char* inLine, int type)
	{
		(void) type;
		mLog->LogLine(inLine);
	}

#if TARGET_UI_FLTK || defined(_WIN32) || TARGET_UI_SDL
	// no support for signaling yet
#else
	///
	/// Get monitor socket (notified of state changes), creating the
	/// non-blocking socket pair on demand and binding it to the log buffer.
	///
	int GetMonitorSocket(void);
#endif

	///
	/// Execute startup script.
	///
	/// \return true if /ROMPath/monitorrc was found and run.
	///
	bool ExecuteStartupScript();

	///
	/// Execute a command.
	///
	/// \return true if the command was known.
	///
	bool ExecuteCommand(const char* inCommand);

	///
	/// Execute the help command.
	///
	/// \return true if the command was known.
	///
	bool ExecuteHelpCommand(const char* inCommand);

	///
	/// Save the current state of the Emulator to a file, as a debug file
	/// (with the flash) or a fast start file (flash checksum only).
	/// \return false if the state could not be saved.
	///
	bool SaveEmulatorState(const char* inFilename = 0L, bool inFastStart = false);

	///
	/// Read the current emulator state from a file.
	/// \return false if the state could not be loaded.
	///
	bool LoadEmulatorState(const char* inFilename = 0L, bool inOverwriteCards = false);

	///
	/// Save the current state of the Emulator to a file.
	///
	void SnapEmulatorState(const char* inFilename = 0L);

	///
	/// Read the current emulator state from a file.
	///
	void RevertEmulatorState(const char* inFilename = 0L);

	///
	/// Run the emulator as soon as we run the monitor
	///
	void
	RunOnStartup(bool inRun)
	{
		mRunOnStartup = inRun;
	}

	///
	/// Show the Monitor window
	///
	virtual void
	Show()
	{
	}

	///
	/// Hide the Monitor window
	///
	virtual void
	Hide()
	{
	}

protected:
	/// Constants.
	static const char* kEraseLine;
	static const char* const kRegisterNames[16];
	static const char* const kModesNames[32];

	enum ECommand {
		kNop,
		kRun,
		kStep,
		kExit,
		kSaveState,
		kLoadState
	};

	enum {
		kPermanentBP = 0,
		kTemporaryBP = 1,
		kWatch0BP = 2,
		kWatch1BP = 3,
		kWatch2BP = 4,
		kWatch3BP = 5
	};

	///
	/// Draw screen when the emulator is halted.
	///
	void DrawScreenHalted(void);

	///
	/// Draw screen when the emulator is running.
	///
	void DrawScreenRunning(void);

	///
	/// Output current instruction (to the log).
	///
	void PrintCurrentInstruction(void);

	///
	/// Output instruction at a given address.
	///
	void PrintInstruction(KUInt32 inAddr);

	///
	/// Output the contents of the current stack.
	///
	void PrintBacktrace(KSInt32 inNWords = 0);

	///
	/// Display a NS reference
	///
	void PrintNSRef(KUInt32 inRef);

	///
	/// Accessor on interrupt manager.
	///
	inline TInterruptManager*
	GetInterruptManager() const
	{
		return mInterruptManager;
	}

	///
	/// Accessor on processor.
	///
	inline TARMProcessor*
	GetProcessor() const
	{
		return mProcessor;
	}

	///
	/// Accessor on Log
	///
	inline TBufferLog*
	GetLog() const
	{
		return mLog;
	}

	///
	/// Process a breakpoint.
	///
	/// \param inBPID		ID of the breakpoint.
	/// \param inBPAddr		address of the breakpoint.
	/// \return true if the machine should be stopped.
	///
	virtual bool ProcessBreakpoint(KUInt16 inBPID, KUInt32 inBPAddr);

	TEmulator*
	GetEmulator()
	{
		return mEmulator;
	}

protected:
	///
	/// Run the emulator (handle breakpoint if we're on a BP).
	///
	void RunEmulator(void);

	///
	/// Step the emulator (handle breakpoint if we're on a BP).
	///
	void StepEmulator(void);

	/// \name Platform threading primitives

	///
	/// Create the condition variable and the mutex.
	///
	void CreateCondVarAndMutex(void);

	///
	/// Delete the condition variable and the mutex.
	///
	void DeleteCondVarAndMutex(void);

	///
	/// Signal the condition varaible.
	///
	void SignalCondVar(void);

	///
	/// Wait (forever) on the emulator condition varaible.
	///
	void WaitOnCondVar(void);

	///
	/// Acquire the mutex.
	///
	void AcquireMutex(void);

	///
	/// Release the mutex.
	///
	void ReleaseMutex(void);

	enum {
		kTagInteger,
		kTagPointer,
		kTagImmed,
		kTagMagicPtr
	};

	///
	/// Format an NS Ref, using snprintf
	///
	int FormatNSRef(char* buffer, size_t bufferSize, KUInt32 inRef, int ident, int maxDepth);

	///
	/// Format an NS frame.
	///
	int FormatNSFrame(char* buffer, size_t bufferSize, KUInt32 addr, unsigned int length, KUInt32 mapRef, int indent, int maxDepth);

	///
	/// Format an NS binary.
	///
	int FormatNSBinary(char* buffer, size_t bufferSize, KUInt32 addr, unsigned int length, KUInt32 classRef, int indent, int maxDepth);

private:
	///
	/// Constructeur par copie volontairement indisponible.
	///
	/// \param inCopy		objet à copier
	///
	TMonitor(const TMonitor& inCopy) = delete;

	///
	/// Opérateur d'assignation volontairement indisponible.
	///
	/// \param inCopy		objet à copier
	///
	TMonitor& operator=(const TMonitor& inCopy) = delete;

protected:
	/// \name Variables
	TEmulator* mEmulator { nullptr }; ///< Emulator.
	TARMProcessor* mProcessor { nullptr }; ///< CPU.
	TInterruptManager* mInterruptManager { nullptr }; ///< Interrupt manager.
	TBufferLog* mLog { nullptr }; ///< Interface to the log.
	std::atomic<bool> mHalted { false }; ///< If the emulator is halted (written by the monitor thread, read by the UI).
	TCondVar* mCondVar { nullptr };
	TMutex* mMutex { nullptr };
	std::atomic<ECommand> mCommand { kNop }; ///< Next command for the
	///< monitor thread (written by the UI, read by the monitor thread).

	/// Save or load requests from the UI while the emulator runs.
	enum EStateRequest {
		kStateRequestNone,
		kStateRequestSave,
		kStateRequestLoad,
		kStateRequestCheck,
		kStateRequestReset
	};
	std::atomic<EStateRequest> mStateRequest { kStateRequestNone }; ///< Pending request for the monitor thread.
	std::mutex mStateRequestMutex; ///< Held while the UI queues a request, and while the monitor thread sets mHalted after running.
	std::string mStateRequestPath; ///< File for mStateRequest, set before mStateRequest.
	StateRequestDone mStateRequestDone; ///< Called when mStateRequest is done, set before mStateRequest.
	bool mStateRequestFastStart { false }; ///< Save a fast start file, set before mStateRequest.
	bool mStateRequestHaltAfter { false }; ///< Stay halted after mStateRequest, set before it.
	bool mSaveFastStart { false }; ///< Kind of file for the "save" command, set before kSaveState.
	bool mLoadOverwriteCards { false }; ///< "load overwrite": replace changed card contents, set before kLoadState.
	bool mStateRequestOverwriteCards { false }; ///< Load request may replace changed card contents, set before mStateRequest.
	bool mStateRequestZAPMemory { false }; ///< Reset request is a Brain Wipe, set before mStateRequest.
	std::atomic<bool> mLastStateRequestOK { true }; ///< Result of the last save or load request, see LastStateRequestSucceeded().

	/// Hand a save or load request to the monitor thread, or do it right away if halted.
	bool RequestStateTransfer(EStateRequest inRequest, const char* inPath, bool inHaltAfter = false, StateRequestDone inDone = nullptr);

	/// Save or load the state now. The emulator must not be running.
	void DoStateTransfer(EStateRequest inRequest, const char* inPath);

	/// Called by the monitor thread when the emulator stopped. Returns true if
	/// it stopped because of a save or load request, which is now done.
	bool ProcessStateRequest();

	/// Save, load, save again, and compare. The emulator must not be running.
	void CheckStateRoundTrip(const char* inBasePath);
	char* mFilename { nullptr }; ///< Argument for next command.
#if TARGET_UI_FLTK
	// no signaling between monitor and log yet
#else
#if !TARGET_UI_FLTK && !defined(_WIN32) && !TARGET_UI_SDL
	void NotifyMonitorSocket(void);
#endif

	int mSocketPair[2] { -1, -1 }; ///< Socket pair for monitor state changes.
#endif
	bool mLastScreenHalted { true }; ///< If last screen was halted.
	char* mMonitorStartupScriptPath { nullptr }; ///< path to monitor startup script file
	char* mROMImageDir { nullptr }; /// < path to the ROM file directory

	bool mRunOnStartup { false }; ///< Run the emulation as soon as the monitor starts
};

#endif
// _TMONITOR_H

// ============================ //
// All constants are variables. //
// ============================ //
