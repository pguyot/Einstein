// ==============================
// File:			TFLApp.h
// Project:			Einstein
//
// Copyright 2003-2022 by Paul Guyot and Matthias Melcher.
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

#ifndef _TFLAPP_H
#define _TFLAPP_H

#include "app/Version.h"

#include <K/Defines/KDefinitions.h>

#include <FL/Enumerations.H>
#if (FL_API_VERSION < 10400)
#error Einstein for FLTK requires FLTK 1.4.0 or higher to compile.
#endif
#include <FL/Fl_Widget.H>
#include <FL/x.H>

#include <memory>
#include <string>
#include <thread>
#include <vector>

typedef std::vector<std::string> StringList;

class TROMImage;
class TEmulator;
class TSoundManager;
class TInputManager;
class TScreenManager;
class TLog;
class TBufferLog;
class TPlatformManager;
class TNetworkManager;
class TPrinterManager;
class TMonitor;
class TRemoteControl;
class TSymbolList;
#if USE_TOOLKIT
class TToolkit;
#endif

class Fl_Widget;
class TFLApp;
class TFLSettingsUI;
class TFLSpecialKeys;
class TFLFileLock;

extern TFLApp* gApp;

typedef std::vector<const char*> StringArray;

/**
 This is the central class that manages application launch and the user interface.
 */
class TFLApp
{
public:
	// --- Constructor and destructor

	// Constructor.
	TFLApp();

	// Destructor.
	~TFLApp();

	// no copy constructor
	TFLApp(const TFLApp& inCopy) = delete;

	// no assignment constructor
	TFLApp& operator=(const TFLApp& inCopy) = delete;

	// --- Startup and run the emulator.

	// Launch the app.
	void Run(int argc, char* argv[]);

	// --- User Actions

	// user wants to quit the emulator
	void UserActionQuit();

	// user wants to end the emulation; Einstein keeps running if the Settings
	// window is open, otherwise this is the same as Quit
	void UserActionClose();

	// user pull power switch
	void UserActionTogglePower();

	// user toggles backlight
	void UserActionToggleBacklight();

	// install a package
	void InstallPackagesFromURI(const char* filenames);

	// user wants to install a package
	void UserActionInstallPackage();

	// user wants to reset or reboot the emulator
	void UserActionReset(int inType);

	// user wants to save the state of the emulated Newton to the current state file
	void UserActionSaveState();

	// user wants to save the state to a file of their choice
	void UserActionSaveStateAs();

	// user wants to return to the state saved or restored last
	void UserActionRestoreLastState();

	// user wants to return to a state saved in a file of their choice
	void UserActionRestoreStateFrom();

	// user wants to check that saving and loading is symmetric (temporary)
	void UserActionCheckState();

	// user wants to see the About window
	void UserActionShowAboutPanel();

	// user wants to read the user guide (opens it in the web browser)
	void UserActionShowUserManual();

	// user wants to see the Setting window
	void UserActionShowSettingsPanel();

	// user wants screen to be its original size
	void UserActionOriginalScreenSize();

	// user wants Einstein to take over the entire screen
	void UserActionToggleFullscreen();

	// user wants to download a ROM file from a physical device
	void UserActionFetchROM();

	// react to a right-click on the main screen
	void UserActionPopupMenu();

	// Show or raise or hide the Monitor window
	void UserActionToggleMonitor();

	// Show or raise or hide the Toolkit window
	void UserActionShowToolkit();

	// User wants to create a PCMCIA image from snapshot files and add it to the PCMCIA card list.
	int UserActionPCMCIAImageFromSnapshot(const char* dst, const char* data, const char* cis, const char* name);

	// User wants to insert or remove PCMCIA card into ot from controller 0.
	int UserActionPCCard(int inSlot, long inIndex);

	// User wants to keep this card in the PCCard slot during reboots
	int UserActionKeepPCCardInSlot(int inSlot, int inIndex);

	// User wants to print a screenshot
	void UserActionPrintScreen();

	// User wants to save a screenshot to a png file
	void UserActionSnapScreen();

	// User wants to save the next screenshot under the previous name, numbered
	void UserActionSnapNextScreen();

	// User wants to install essential software from UNNA and friends.
	void UserActionInstallEssentials();

	// ---  Events from within the emulator

	// this is called by the screen manager when the state of the backlight changed
	void PowerChangedEvent(bool);

	// this is called by the screen manager when the state of the backlight changed
	void BacklightChangedEvent(bool);

	// Newton OS needs a new screen size (usually by rotating the screen)
	void ResizeFromNewton(int w, int h);

	// --- Getter and setter

	TPlatformManager*
	GetPlatformManager()
	{
		return mPlatformManager;
	}

	TInputManager*
	GetInputManager();

	TFLSettingsUI*
	GetSettings()
	{
		return mFLSettings;
	}

	const char* ChooseExistingFile(const char* message, const char* pat, const char* fname);
	const char* ChooseExistingDirectory(const char* message, const char* pat, const char* fname);
	const char* ChooseNewFile(const char* message, const char* pat, const char* fname);

private:
	void InitSettings();

	void InitFLTK(int argc, char** argv);

	void InitScreen();

	std::unique_ptr<TSoundManager> InitSound();

	std::unique_ptr<TNetworkManager> InitNetwork();

	void InitSerialPorts();

	void InitMonitor(const char* theROMImagePath);

	void MountPCCardsKeptInSlot();

	// Result of LoadFastStartState()
	enum EFastStart {
		kFastStartNone, ///< no fast start file, or fast start is off
		kFastStartFailed, ///< the file did not match; its cards are inserted
		kFastStartLoaded ///< the emulator continues where it was quit
	};

	// On launch: insert the cards from the fast start file and load it
	EFastStart LoadFastStartState();

	// On quit: start letting the Newton fall asleep, so apps save their
	// entries, and save the fast start file if Fast start is on. Returns false
	// if the Newton can't sleep (the emulator is halted). If it returns true,
	// QuitNow() is called when the Newton sleeps and the state was saved (or
	// after a timeout).
	bool StartSavingFastStartState();

	// Timer callback that runs while the fast start file is being saved
	static void SaveFastStartStateTimer(void* inData);

	// Close all windows, which ends Fl::run()
	void QuitNow();

	// Called when the Newton sleeps after Quit or Close: QuitNow(), or
	// CloseNow() if only the emulation ends
	void QuitOrCloseNow();

	// End the emulation and close all windows but the Settings
	void CloseNow();

	// Stop the emulator, flush the cards and save the machine's settings
	void EndEmulation();

public:
	// Start another Einstein that runs this machine (one machine per process).
	void LaunchMachine(const char* inUUID);

private:
	// Find the card in the card list that was saved in a state file, -1 if none
	long FindCardForState(KUInt32 inTag, const std::string& inImagePath);

	// Progress of saving the fast start file. The UI keeps running meanwhile;
	// waiting inside a callback (for example a macOS menu bar action) could
	// keep the emulator thread from getting the FLTK lock.
	enum class EFastStartSave {
		kIdle,
		kWaitForSleep,
		kSave,
		kWaitForSave
	};
	EFastStartSave mFastStartSave { EFastStartSave::kIdle };

	// The user chose Close, not Quit: when the Newton sleeps, end the
	// emulation, but keep the Settings window if it is open.
	bool mCloseOnly { false };

	// The emulator was told to quit and the machine was saved (Close, or the
	// end of Run()). After Close, the Settings window is still open.
	bool mEmulationEnded { false };

	// Save State and Restore: the request handed to the monitor, and its file
	enum class EStateAction {
		kIdle,
		kSave,
		kRestore
	};
	EStateAction mStateAction { EStateAction::kIdle };
	std::string mStateActionPath;

	std::string CurrentStatePath();
	void SaveStateTo(const std::string& inPath);
	void StartRemoteControl(const char* inPath);
	void RestoreStateFrom(const std::string& inPath);
	void WaitForStateAction(EStateAction inAction, const std::string& inPath);
	static void StateActionTimer(void* inData);

	// The last screenshot saved, for Next Screenshot (empty: none yet)
	std::string mScreenshotPath;
	void SaveScreenshot(const std::string& inPath);

	// When the current step of saving the fast start file started, in seconds
	double mFastStartSaveStepStart { 0.0 };

	// create the driver for our screen output
	void CreateScreenManager(
		const char* inClass,
		int inPortraitWidth,
		int inPortraitHeight,
		bool inFullScreen);

	// run the emulation in a new thread
	void EmulatorThreadEntry(void);

	// called when the user closes the emulator window (close button on window decoration)
	void static close_cb(Fl_Widget* w, void* p);

	// store the current size of the app window in mWindowed...
	void StoreAppWindowSize();

	void DeferredOnPowerRestored();

	// Variables
	const char* mProgramName = nullptr;
	TROMImage* mROMImage = nullptr;
	TEmulator* mEmulator = nullptr;
	TScreenManager* mScreenManager = nullptr;
	TPlatformManager* mPlatformManager = nullptr;
	TLog* mLog = nullptr;
	TBufferLog* mMonitorLog = nullptr;
	TMonitor* mMonitor = nullptr;
	TSymbolList* mSymbolList = nullptr;
	TFLSettingsUI* mFLSettings = nullptr;
#if USE_TOOLKIT
	TToolkit* mToolkit = nullptr;
#endif
	Fl_Widget* mNewtonScreen = nullptr;
	// the eMate's Special Keys under the screen, null if not shown
	TFLSpecialKeys* mSpecialKeys = nullptr;
	// held while this Einstein runs its machine (Machine.lock in its folder)
	TFLFileLock* mMachineLock = nullptr;
	std::unique_ptr<TRemoteControl> mRemote; ///< reads commands from the --control pipe
	// runs the emulator or the monitor, see EmulatorThreadEntry()
	std::thread* mEmulatorThread = nullptr;
	int mWindowedX = 150;
	int mWindowedY = 150;
	int mWindowedWidth = 320;
	int mWindowedHeight = 480;
	//    bool                mPresentEssentialsInstaller = false;
};

#endif
// _TFLAPP_H

// ============================================================================ //
// Mac Airways:                                                                 //
// The cashiers, flight attendants and pilots all look the same, feel the same  //
// and act the same. When asked questions about the flight, they reply that you //
// don't want to know, don't need to know and would you please return to your   //
// seat and watch the movie.                                                    //
// ============================================================================ //
