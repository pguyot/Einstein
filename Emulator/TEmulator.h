// ==============================
// File:			TEmulator.h
// Project:			Einstein
//
// Copyright 2003-2022 by Paul Guyot (pguyot@kallisys.net).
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

#ifndef _TEMULATOR_H
#define _TEMULATOR_H

#include <K/Defines/KDefinitions.h>
#include <atomic>
#include <functional>
#include <string>
#include <vector>

// Einstein
#include "Emulator/TARMProcessor.h"
#include "Emulator/TMemory.h"
#include "Log/TLog.h"
#include "Serial/TSerialPorts.h"
#include "Emulator/Printer/TPrinterManager.h"

#include <memory>

class TInterruptManager;
class TDMAManager;
class TPlatformManager;
class TROMImage;
class TLog;
class TNetworkManager;
class TSoundManager;
class TInputManager;
class TScreenManager;
class TMonitor;
class TStream;
class TFileManager;

///
/// Class for the main loop of the emulator.
/// Also handles the interrupt thread.
///
/// \author Paul Guyot <pguyot@kallisys.net>
/// \version $Revision: 151 $
///
/// \test	aucun test défini.
///
class TEmulator
{
	friend class TMonitor;

public:
	///
	/// Constructor from a ROM image and a RAM size.
	///
	/// Constructor from the ROM Image and the amount of RAM to use
	/// in the emulator.
	///
	/// \param inLog				interface for logging.
	/// \param inROMImage			ROM Image.
	/// \param inFlashPath			path to the flash file.
	/// \param inSoundManager		sound manager.
	/// \param inScreenManager		screen manager.
	/// \param inRAMSize			size of the RAM installed (in bytes)
	///
	TEmulator(
		TROMImage* inROMImage,
		const char* inFlashPath,
		std::unique_ptr<TSoundManager> inSoundManager,
		TScreenManager* inScreenManager,
		std::unique_ptr<TNetworkManager> inNetworkManager,
		KUInt32 inRAMSize = 0x00400000,
		std::unique_ptr<TPrinterManager> inPrinterManager = nullptr);

	///
	/// Constructor from a rom image buffer.
	/// This is typically used in tests.
	///
	/// \param inLog				interface for logging.
	/// \param inROMImageBuffer		pointer to ROM data.
	/// \param inFlashPath			path to the flash file.
	/// \param inRAMSize			size of the RAM installed (in bytes)
	///
	TEmulator(
		KUInt8* inROMImageBuffer,
		const char* inFlashPath,
		KUInt32 inRAMSize = 0x00400000);

	///
	/// Destructor.
	///
	~TEmulator(void);

	///
	/// Run the emulator until it is interrupted.
	///
	void Run(void);

	///
	/// Run the emulator until it is interrupted, unless Stop() was called
	/// since GetStopCount() returned inStopCount. Then a stop that comes just
	/// before the emulator starts running is not lost.
	///
	void Run(KUInt32 inStopCount);

	///
	/// How often Stop() was called, see Run(KUInt32).
	///
	KUInt32
	GetStopCount(void) const
	{
		return mStopCount;
	}

	///
	/// Perform a single step.
	/// This is useful for debugging. Timers are suspended.
	///
	void Step(void);

	///
	/// Signal an interrupt.
	///
	inline void
	SignalInterrupt(void)
	{
		mSignal.store(false);
		mInterrupted = true;
	}

	///
	/// Called after the interrupt was processed.
	///
	inline void
	AckInterrupt(void)
	{
		if (mRunning && (!mPaused))
		{
			mSignal.store(true);
		}
		mInterrupted = false;
	}

	///
	/// Stop the emulator.
	///
	void Stop(void);

	///
	/// Breakpoint.
	/// Method called by the processor when it encounters a BKPT instruction.
	///
	inline void
	Breakpoint(KUInt16 inID)
	{
		mSignal.store(false);
		mRunning = false;
		mBPHalted = true;
		mBPID = inID;
		// We can suppose the emulator is running now.
		// mInterruptManager.WakeEmulatorThread();
	}

	///
	/// NewtonOS Debugger UND instruction.
	/// Method called by the processor when it encounters a SystemBootUND
	/// instruction.
	///
	void SystemBootUND(KUInt32 inPAddr);

	///
	/// NewtonOS Debugger UND instruction.
	/// Method called by the processor when it encounters a DebuggerUND
	/// instruction.
	///
	void DebuggerUND(KUInt32 inPAddr);

	///
	/// NewtonOS Debugger UND instruction.
	/// Method called by the processor when it encounters a TapFileCntlUND
	/// instruction.
	///
	void TapFileCntlUND(KUInt32 inPAddr);

	///
	/// Selector on the monitor.
	///
	/// \param inMonitor	reference to the monitor.
	///
	void
	SetMonitor(TMonitor* inMonitor)
	{
		mMonitor = inMonitor;
	}

	///
	/// Selector on the file manager interface.
	///
	/// \param inMonitor	reference to the manager.
	///
	void
	SetFileManager(TFileManager* inManager)
	{
		mFileManager = inManager;
	}

	///
	/// Break in monitor, if present (don't do anything otherwise).
	///
	void BreakInMonitor(const char* msg = NULL);

	///
	/// Determine if we're stopped in a breakpoint.
	///
	/// \return \c true if we are.
	///
	inline bool
	IsBPHalted(void)
	{
		return mBPHalted;
	}

	///
	/// Determine if we're processing an interrupt.
	///
	/// \return \c true if we are.
	///
	inline bool
	IsInterrupted(void)
	{
		return mInterrupted;
	}

	///
	/// Return the ID of the Breakpoint.
	///
	/// \return the ID.
	///
	inline KUInt16
	GetBPID(void)
	{
		return mBPID;
	}

	///
	/// Determine if we're paused.
	///
	/// \return \c true if we are.
	///
	inline bool
	IsPaused(void)
	{
		return mPaused;
	}

	///
	/// Determine if we're running.
	///
	/// \return \c true if we are.
	///
	inline bool
	IsRunning(void)
	{
		return mRunning;
	}

	///
	/// Accessor on the CPU.
	///
	/// \return a pointer on the CPU interface.
	///
	TARMProcessor*
	GetProcessor(void)
	{
		return &mProcessor;
	}

	///
	/// Accessor on the memory interface.
	///
	/// \return a pointer on the memory interface.
	///
	TMemory*
	GetMemory(void)
	{
		return &mMemory;
	}

	///
	/// Accessor on the interrupt manager interface.
	///
	TInterruptManager*
	GetInterruptManager(void)
	{
		return mInterruptManager.get();
	}

	///
	/// Accessor on the printer manager interface.
	///
	/// \return a pointer to the printer manager.
	///
	TPrinterManager*
	GetPrinterManager(void)
	{
		return mPrinterManager.get();
	}

	///
	/// Accessor on the sound manager interface.
	///
	/// \return a pointer to the sound manager.
	///
	TSoundManager*
	GetSoundManager(void)
	{
		return mSoundManager.get();
	}

	///
	/// Accessor on the network manager interface.
	///
	/// \return a pointer to the network manager.
	///
	TNetworkManager*
	GetNetworkManager(void)
	{
		return mNetworkManager.get();
	}

	///
	/// Accessor on the sound manager interface.
	///
	/// \return a pointer to the screen manager.
	///
	TScreenManager*
	GetScreenManager(void)
	{
		return mScreenManager;
	}

	///
	/// Accessor on the input manager.
	///
	TInputManager*
	GetInputManager(void)
	{
		return mInputManager.get();
	}

	///
	/// Accessor on the file manager interface.
	///
	/// \return a pointer to the file manager.
	///
	TFileManager*
	GetFileManager(void)
	{
		return mFileManager;
	}

	///
	/// Accessor on the sound manager interface.
	///
	/// \return a pointer to the screen manager.
	///
	TPlatformManager*
	GetPlatformManager(void)
	{
		return mPlatformManager.get();
	}

	///
	/// Accessor on the DMA manager interface.
	///
	/// \return a pointer to the DMA manager.
	///
	TDMAManager*
	GetDMAManager(void)
	{
		return mDMAManager.get();
	}

	///
	/// Accessor to the NewtonID.
	///
	/// \return a pointer to the NewtonID.
	///
	const KUInt32*
	GetNewtonID(void)
	{
		return mNewtonID;
	}

	///
	/// Pause system and wait for next interrupt.
	///
	inline void
	PauseSystem(void)
	{
		mSignal.store(false);
		mPaused = true;
	}

	///
	/// Quit.
	///
	void Quit(void);

	///
	/// Kinds of state files.
	///
	enum EStateKind {
		/// For a fast start after quitting: the flash is not saved, only its
		/// checksum, so the file is only loaded if the flash did not change.
		kFastStartState = 'fast',
		/// For debugging: the whole flash is saved and loaded, so a state can
		/// be loaded again after the soups changed.
		kDebugState = 'dbug'
	};

	///
	/// Transfer flag (TStream::TransferFlags()): save or load the flash.
	///
	static const KUInt32 kStateIncludesFlash = 0x00000001;

	///
	/// Transfer flag: save or load the contents of the PCMCIA cards.
	///
	static const KUInt32 kStateIncludesCardContents = 0x00000002;

	///
	/// Save the state to a file.
	///
	/// \return false if the state could not be saved.
	///
	bool SaveState(const char* inPath, EStateKind inKind = kDebugState);

	///
	/// Load the state from a file. The file is only loaded if it belongs to
	/// the same ROM, RAM size, PCMCIA cards (and flash, for fast start files).
	/// Otherwise nothing is changed and false is returned. Debug files hold
	/// the contents of the cards: if a card changed since, the file is only
	/// loaded with inOverwriteCards, which replaces the card's contents (and
	/// its image file).
	///
	/// \return false if the state could not be loaded. Damaged files are
	/// refused before anything changes. If a file fails while it is being
	/// loaded (its contents don't fit), RAM is cleared and the machine is
	/// reset, so NewtonOS boots again.
	///
	bool LoadState(const char* inPath, bool inOverwriteCards = false);

	///
	/// Why the last SaveState() or LoadState() failed, one reason per line,
	/// for the user interface. Empty if it succeeded. Read it only after the
	/// call returned (on the monitor thread: after the request is done).
	///
	const std::string&
	GetLastStateError() const
	{
		return mLastStateError;
	}

	///
	/// A PCMCIA card as recorded in a state file.
	///
	struct SStateCard {
		KUInt32 fTag { 0 }; ///< kind of card (TPCMCIACard::GetStateTag()), 0 if empty
		std::string fImagePath; ///< image file, empty if none
	};

	///
	/// Read which cards were inserted when a state file was saved, without
	/// loading it. A fast start inserts the same cards before loading.
	/// outKind, if given, receives the kind of file (EStateKind).
	/// \return false if the file is damaged or not a state file of this version.
	///
	static bool ReadStateCards(const char* inPath, std::vector<SStateCard>& outCards, KUInt32* outKind = nullptr);

	///
	/// Reset the machine like the reset button: all emulated hardware goes to
	/// its power-on state and the CPU restarts. RAM, flash and the clock are
	/// kept. The emulator must not be running (see TMonitor::RequestReset()).
	///
	void ResetState(void);

	///
	/// A section of a state file, see GetStateSections().
	///
	struct SStateSection {
		const char* fName; ///< what this section holds
		KSInt64 fOffset; ///< start of the section in the file
	};

	///
	/// Where the sections of the last state file written by SaveState()
	/// start. Used to find out which part of the state differs between two
	/// files (see TMonitor's state round trip check).
	///
	const std::vector<SStateSection>&
	GetStateSections() const
	{
		return mStateSections;
	}

	///
	/// Save or restore the state to or from a file.
	///
	void TransferState(TStream* inStream);

	///
	/// Set a new NewtonID
	///
	void SetNewtonID(KUInt32 inID0, KUInt32 inID1);

	///
	/// Lets the Host App set a callback, so it knows when to quit
	///
	void CallOnQuit(std::function<void()> inCallback);

	void
	DoPowerRestored()
	{
		if (mCallOnPowerRestored)
			mCallOnPowerRestored();
	}

	void
	OnPowerRestored(std::function<void()> inCallback)
	{
		mCallOnPowerRestored = std::move(inCallback);
	}

	void
	ZAPMemory(bool inZAP)
	{
		mZAPMemory = inZAP;
	}

	bool
	ZAPMemory()
	{
		return mZAPMemory;
	}

private:
	///
	/// Constructeur par copie volontairement indisponible.
	///
	/// \param inCopy		objet à copier
	///
	TEmulator(const TEmulator& inCopy) = delete;

	///
	/// Opérateur d'assignation volontairement indisponible.
	///
	/// \param inCopy		objet à copier
	///
	TEmulator& operator=(const TEmulator& inCopy) = delete;

	/// \name Variables

	/// Memory.
	TMemory mMemory;

	/// CPU.
	TARMProcessor mProcessor;

	/// Interrupt manager.
	std::unique_ptr<TInterruptManager> mInterruptManager;

	/// DMA manager.
	std::unique_ptr<TDMAManager> mDMAManager;

	/// Platform manager.
	std::unique_ptr<TPlatformManager> mPlatformManager;

	/// Input manager.
	std::unique_ptr<TInputManager> mInputManager;

	/// Network manager.
	std::unique_ptr<TNetworkManager> mNetworkManager;

	/// Sound manager.
	std::unique_ptr<TSoundManager> mSoundManager;

	/// Printer manager
	std::unique_ptr<TPrinterManager> mPrinterManager;

	/// Screen manager.
	TScreenManager* mScreenManager { nullptr };

	/// File Manager
	TFileManager* mFileManager { nullptr };

	/// NewtonID (48 bits, 16+32).
	KUInt32 mNewtonID[2] { 0, 0 };

	/// Interface for logging.

	/// Monitor (or \c nil).
	TMonitor* mMonitor { nullptr };

	/** \brief Tell the JIT thread that an interrupt occurred or that we quit. */
	std::atomic<bool> mSignal { false };

	// The flags below control the emulator thread. They are written by other
	// threads (UI, Monitor, interrupt timer), so they must be atomic. They are
	// not part of the emulated machine and are not saved in a state file.

	/// We got a (processor) interrupt.
	std::atomic<bool> mInterrupted { false };

	/// If we're running.
	std::atomic<bool> mRunning { false };

	/// Number of Stop() calls, see Run(KUInt32).
	std::atomic<KUInt32> mStopCount { 0 };

	/// If we're paused (until next interrupt).
	std::atomic<bool> mPaused { false };

	/// If we're halted because of a breakpoint.
	std::atomic<bool> mBPHalted { false };

	/// ID of the breakpoint.
	std::atomic<KUInt16> mBPID { 0 };

	/// Call this when the user quits Einstein
	std::function<void()> mCallOnQuit;

	/// Call this when power is restored
	std::function<void()> mCallOnPowerRestored;

	/// Sections of the last state file written, see GetStateSections().
	std::vector<SStateSection> mStateSections;

	/// See GetLastStateError().
	std::string mLastStateError;

	/// Print why a state file could not be saved or loaded, and add it to
	/// mLastStateError.
	void StateError(const char* inFormat, ...);

	/// What a state file must match to be loaded: ROM, RAM size, flash, screen
	/// size, for each PCMCIA socket the kind, size and contents of the card,
	/// and the Einstein version.
	std::vector<KUInt32> GetStateIdentity();

	/// if set, OS will offer to erase internal flash on next Reset
	bool mZAPMemory { false };

public:
	///
	/// Managed access to all serial port drivers
	///
	/// Declared last so ~TSerialPorts() tears down host serial threads/sockets
	/// before mPlatformManager, mDMAManager, mInterruptManager, mProcessor, and mMemory.
	///
	TSerialPorts SerialPorts; ///< Serial port driver access
};

#endif
// _TEMULATOR_H

// ============================================================================== //
// Hacker's Guide To Cooking:                                                     //
// 2 pkg. cream cheese (the mushy white stuff in silver wrappings that doesn't    //
//         really  come from Philadelphia after all; anyway, about 16 oz.)        //
// 1 tsp. vanilla  extract  (which is more alcohol than vanilla and pretty        //
//         strong so this part you *GOTTA* measure)                               //
// 1/4 cup sugar (but honey works fine too)                                       //
// 8 oz. Cool Whip (the fluffy stuff devoid of nutritional value that you         //
//         can squirt all over your friends and lick off...)                      //
// "Blend all together until creamy with no lumps."  This is where you get to     //
//         join(1) all the raw data in a big buffer and then filter it through    //
//         merge(1m) with the -thick option, I mean, it starts out ultra lumpy    //
//         and icky looking and you have to work hard to mix it.  Try an electric //
//         beater if you have a cat(1) that can climb wall(1s) to lick it off     //
//         the ceiling(3m).                                                       //
// "Pour into a graham cracker crust..."  Aha, the BUGS section at last.  You     //
//         just happened  to have a GCC sitting around under /etc/food, right?    //
//         If not, don't panic(8), merely crumble a rand(3m) handful of innocent  //
//         GCs into a suitable tempfile and mix in some melted butter.            //
// "...and  refrigerate for an hour."  Leave the  recipe's  stdout in a fridge    //
//         for 3.6E6 milliseconds while you work on cleaning up stderr, and       //
//         by time out your cheesecake will be ready for stdin.                   //
// ============================================================================== //
