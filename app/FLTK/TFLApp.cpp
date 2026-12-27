// ==============================
// File:			TFLApp.cp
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

// ----- ASAPs
// TODO: compile for Android
// TODO: FIX 8 and 16 MB internal Flash support
//       This todo is not clear to me anymore. Einstein uses the standard 4MB
//		 Internal Flash plus another 4MB at the ROM Card address 0x10000000.
//		 Additional Flash can be easily created with simulating PCMCIA cards.

// ----- User Interface improvements
// TODO: option to launch Monitor stopped at boot point
//       Note: the Monitor logging, locking and event mechanism is pretty broken
//       Log messages should be displayed and scroll as they come in
//       Quitting the emulator while the Monitor is visible will lock the app
//       Monitor does not switch to the Log-only screen when running
//       Monitor does not show the assembler commands as we step through them
// TODO: make FKey Bar for eMate emulation with contrast and volume slider (screenshot)
// TODO: is the drop-down menu still on par?
// TODO: allow skeuomorphism (use photo of MP as an outline in the UI)

// ----- Minor Improvemnts in Usability
// TODO: install essentials (choose which packages we want to offer)
// TODO: drag'n'drop of multiple files and archives
// TODO: option to load and save complete images including ROM, RAM, Flash, and PCMCIA memory snapshots
// TODO: automated Internet access (install and setup)
// TODO: Toolkit: add global functions to handle images, sounds and other external binary data
// TODO: Toolkit: improve decompiler to generate external binary data and reference it
// TODO: Toolkit: reverse bytecode to source code

// ----- Major new Features
// TODO: NTK Monitor
// TODO: Printer support
// TODO: Wake-up/launch on appointment in the future

// ----- Improvements to the inner workings
// TODO: Full Android support as an address book and calender app
// TODO: Fix locks and race conditions
// TODO: Linux: App Icon, Flatpak?

// ----- Documentations
// TODO: help pages for use of Einstein, Monitor, etc.
// TODO: help for getting started with NewtonOS, links

// ----- Ethernet Emulation
// TODO: NPDS not working: incomming TCP/IP connections don't work

// ----- F*ROM card emulation
// TODO: emulate the 32MB Flash ROM card
//		 Page 0 is ROM, page 1 is used by the Einstein REx, Page 2 is used
//		 by einstein for an additional 4MB of Flash. So we can only really test
//		 the F*ROM on Page 3. Must check if NewtonOS finds REx's on page 3.

/*

Documentation:

User's Manual: Title, Introduction and Purpose, Setup guide, Use Guide for all features, Appendices (Resources, Licenses, Contact Information)
 - it's not a nove, users want to get started quickly
 - what is the purpose of this manual
 - don't leave out even 'obvious' steps when explaining something blow by blow
 - who's the audience? What do they want to achieve? User may not have previous knowledge.
 - collect all information that you want to write down
 - structure the colection, create categories by what users may be trying to find
 - write the content, focus on the goal, help the user solve his issue
 - use numbered lists
 - add structure aith the Table of Contents
 - add graphics, screenshots, and even video (explaining stuff in words isboring)

 Title
  - app name, copyright, authors, linked software and their licenses
 Introduction
  - One short paragraph about the MessagePad/eMate300
  - What is an emulator
  - What does Einstein emulate (and what is lacking)
  - Supported Platforms
 First launch
  - What is a ROM and where to get it
  - What is Flash, and how do I set it up
  - How much system RAM to choose
  - Launching an quitting the meulator
 Essential Apps
  - the Y10k patch
  - built-in NewtTest
 How to use the main screen
  - resizing and fullscreen vs. changing resolution
  - copy and paste
  - drag and drop
  - installing apps from disk and internet
  - menus
 How to sync over the 'serial' line
  - (built-in Einstein Prefs)
  - the Dock and its counterparts on various platforms (does this warrant its own chapter?)
 Networking setup
  - install apps with direct links
  - what to enter in the dialogs
  - browser, eMail, Network Dock
 PCMCIA Card Setup
  - how to create new cards
  - how to use card images
  - how to save and backup cards
  - how to dump physical crads int a card image
 Configuring multiple MessagePads and eMates
  - detailed settings for a new machine
  - detailed settings for a hardware
  - how to launch a different machine setup
 Toolkit overview
  - loading and launching sample apps
 Monitor overview
  - breaking into machine code
  - single stepping
  - looking at ram and registers
  - continue execution
 Appendices
  - more Resources
  - Licenses
  - Contact Information

Developer's Documentation: Basic Ideas, Basic Features, Detailed Class Reference (Doxygen)

*/

/*
 Alternative menus:
 - Show Device Bezels
 - Stay on top
 ----
 - Physical size  CMD-1
 - Point accurate CMD-2
 - Pixel Accurate CMD-3
 - Fit Screen     CMD-4
 */

/*
 Einstein threads:

 - Mainthread: GUI
	The main thread at startup runs all code that creates windows, destroys windows,
	or handles user interaction. In FLTK, callbacks are always running in the main
	thread. If other threads need to call FLTK, the you should do it by guarding
	the call with `Fl::lock(); ... ; Fl::unlock();` and possibly `myWidget->redraw();`

- Emulator/Monitor thread:
	The Emulator runs inside its own thread. If the Monitor is enabled, the Emulator
	runs within the Monitor thread.

 - Interrupt Manager:
	The interrupt manager runs within its own thread.

 - UsermodeNetwork thread:
	Parts of the usermode network driver run within a thread.

 - TCP Serial Port:
	All TCP communications runs within a thread

 */

#include <K/Defines/KDefinitions.h>

#include "TFLApp.h"
#include "TFLAppUI.h"
#include "TFLAppWindow.h"
#include "TFLNE2KImage.h"
#include "TFLSettingsUI.h"
#include "app/TRemoteControl.h"
#if USE_TOOLKIT
#include "Toolkit/TToolkit.h"
#endif

// ANSI C & POSIX
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>

// C++17
#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <string_view>
#include <thread>

// FLTK user interface
#include <FL/Fl.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_File_Chooser.H>
#include <FL/Fl_Native_File_Chooser.H>
#include <FL/Fl_Paged_Device.H>
#include <FL/Fl_Preferences.H>
#include <FL/Fl_Printer.H>
#include <FL/Fl_Shared_Image.H>
#include <FL/Fl_Tooltip.H>
#include <FL/Fl_Window.H>
#include <FL/filename.H>
#include <FL/fl_ask.H>
#include <FL/fl_draw.H>
#include <FL/x.H>
#ifdef __APPLE__
#include <FL/Fl_Sys_Menu_Bar.H>
#endif

// starting another Einstein, see TFLApp::LaunchMachine()
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>

#include "app/FLTK/TFLAppMac.h"
#endif

// Einstein
#include "Emulator/EinsteinConfig.h"
#include "Emulator/TEmulator.h"
#include "Emulator/TMemory.h"
#include "Emulator/Log/EinsteinLog.h"
#include "Emulator/Log/TBufferLog.h"
#include "Emulator/Log/TLog.h"
#include "Emulator/Log/TStdOutLog.h"
#include "Emulator/Network/TNetworkManager.h"
#if HAVE_SOCKETS
#include "Emulator/Network/TUsermodeNetwork.h"
#endif
#include "Emulator/PCMCIA/TLinearCard.h"
#include "Emulator/PCMCIA/TPCMCIAController.h"
#include "Emulator/Platform/TPlatformManager.h"
#include "Emulator/Printer/TFLPrinterManager.h"
#include "Emulator/ROM/TAIFROMImageWithREXes.h"
#include "Emulator/ROM/TFlatROMImageWithREX.h"
#include "Emulator/ROM/TROMImage.h"
#include "Emulator/Screen/TFLScreenManager.h"
#include "Emulator/Screen/TInputManager.h"
#include "Emulator/Serial/TSerialPortDriver.h"
#include "Emulator/Serial/TSerialPortDriverTcpClient.h"
#include "Emulator/Serial/TSerialPorts.h"
#include "Emulator/Sound/TNullSoundManager.h"
#include "app/FLTK/TFLFileLock.h"
#include "app/FLTK/TFLSpecialKeys.h"

// Http Client GET
#undef min
#include "HTTPRequest.hpp"

// Additional managers for every supported platform
#if HAVE_WAVEOUT
#include "Emulator/Sound/TWaveSoundManager.h"
#elif HAVE_PULSEAUDIO
#include "Emulator/Sound/TPulseAudioSoundManager.h"
#elif HAVE_COREAUDIO
#include "Emulator/Sound/TCoreAudioSoundManager.h"
#endif

#include <K/Streams/TFileStream.h>

// Monitor system for debugging ARM code
#include "Monitor/TFLMonitor.h"
#include "Monitor/TSymbolList.h"

enum class FileChooser {
	SaveFile,
	OpenFile,
	ChooseDirectory
};
static const char* tfl_file_chooser(const char* message, const char* pat, const char* fname, FileChooser type);

// -------------------------------------------------------------------------- //
// Constantes
// -------------------------------------------------------------------------- //

// -------------------------------------------------------------------------- //
// Local Classes
// -------------------------------------------------------------------------- //

TFLApp* gApp = nullptr;

// The machine given with --machine <uuid or name>, empty if none.
static std::string sRequestedMachine;
// --control: a named pipe that scripts write commands to (see TRemoteControl)
static std::string sControlPath;

// MARK: - Public: -
// --- Constructor and destructor

/**
 Constructor for the app.
 */
TFLApp::TFLApp(void) = default;

/**
 Clean up time.
 */
TFLApp::~TFLApp(void)
{
	// it uses the emulator and the screen manager
	mRemote.reset();
	delete mEmulator;
	delete mScreenManager;
	delete mMonitor;
	delete mLog;
	delete mMonitorLog;
	delete mROMImage;
	delete mSymbolList;
	delete mFLSettings;
}

// MARK: -
// --- Startup and run the emulator.

/**
 Run Einstein.

 \todo Must urgently refactor this so it becomes readable again.
 */
TInputManager*
TFLApp::GetInputManager()
{
	return mEmulator ? mEmulator->GetInputManager() : nullptr;
}

void
TFLApp::Run(int argc, char* argv[])
{
	mProgramName = argv[0];

	InitFLTK(argc, argv);

	InitSettings();

	bool hidemouse = (bool) mFLSettings->hideMouse;

	K_LOG_INFO(Einstein::Log::App, "Welcome to Einstein console.");
	K_LOG_INFO(Einstein::Log::App, "This is %s.", VERSION_STRING);

	static char theROMImagePath[FL_PATH_MAX + 1];

	// --machine starts that machine right away, without the Settings.
	bool startAtOnce = false;
	if (!sRequestedMachine.empty())
	{
		for (auto* machine : mFLSettings->mMachines)
		{
			if (sRequestedMachine == machine->GetUUID() || sRequestedMachine == machine->GetName())
			{
				mFLSettings->mMachine = machine;
				mFLSettings->mEditMachine = machine;
				startAtOnce = true;
				break;
			}
		}
		if (!startAtOnce)
		{
			// Don't run another machine instead: a script would change the
			// wrong flash without noticing.
			K_LOG_ERROR(Einstein::Log::App, "There is no machine \"%s\".", sRequestedMachine.c_str());
			fl_alert("There is no machine \"%s\".", sRequestedMachine.c_str());
			::exit(1);
		}
	}

	for (bool firstAttempt = true;; firstAttempt = false)
	{
		// The Settings are open in another Einstein: start the machine there.
		if (!firstAttempt || !(mFLSettings->dontShow || startAtOnce))
			if (!mFLSettings->ShowSettingsPanelModal())
				::exit(0);
		// Run the machine that is selected in the Settings.
		mFLSettings->mMachine = mFLSettings->mEditMachine;
		strncpy(theROMImagePath, mFLSettings->mMachine->GetROMPath().c_str(), FL_PATH_MAX);
		mROMImage = TROMImage::LoadROMAndREX(theROMImagePath, 1, mFLSettings->mMachine->mUseBuiltinRex);
		if (!mROMImage)
		{
			fl_alert("Can't load ROM image.\nFile format not supported.");
			continue;
		}
		if (mROMImage->GetErrorCode() == TROMImage::kNoError)
		{
			// A machine runs in one Einstein only: two would write the same
			// flash. The lock is released when this Einstein ends.
			mFLSettings->mMachine->CreateFolder();
			mMachineLock = new TFLFileLock(mFLSettings->mMachine->GetFolder() + "Machine.lock");
			bool locked = mMachineLock->TryLock();
			if (!locked)
				fl_alert("\"%s\" already runs in another Einstein window.", mFLSettings->mMachine->GetName());
			// Nor may two machines run on the same flash file (LockFlash()
			// tells the user).
			if (locked && mFLSettings->LockFlash())
			{
				// for the icon and the description in the machine list
				mFLSettings->mMachine->mROMId = mROMImage->GetROMId();
				break;
			}
			delete mMachineLock;
			mMachineLock = nullptr;
			if (startAtOnce)
				::exit(1);
			delete mROMImage;
			continue;
		}
		switch (mROMImage->GetErrorCode())
		{
			case TROMImage::kErrorLoadingROMFile:
				fl_alert("Can't load ROM file\n%s\n%s", theROMImagePath, strerror(errno));
				break;
			case TROMImage::kErrorLoadingNewtonREXFile:
				fl_alert("Can't load Newton REX file\n%s\n%s", theROMImagePath, strerror(errno));
				break;
			case TROMImage::kErrorLoadingEinsteinREXFile:
				fl_alert("Can't load Einstein REX file\n%s\n%s", theROMImagePath, strerror(errno));
				break;
			case TROMImage::kErrorWrongSize:
				fl_alert("Can't load ROM file\n%s\nUnexpected file size.", theROMImagePath);
				break;
		}
		delete mROMImage;
		// go back to showing the settings panel
	}

	// Started with the machine list shown: the Settings stay open, as they
	// are when opened while a machine runs.
	if (mFLSettings->mSettingsPanel->visible())
		mFLSettings->ShowSettingsPanel();

	const char* theFlashPath = strdup(mFLSettings->mMachine->GetFlashPath().c_str());
	//    std::filesystem::path flashPath( theFlashPath );
	//    mPresentEssentialsInstaller = !std::filesystem::exists(flashPath);

	InitScreen();

	auto soundManager = InitSound();

	auto networkManager = InitNetwork();

	auto printerManager = std::make_unique<TFLPrinterManager>();

	// MP2000: 1MB Dynamic RAM, 4MB Flash RAM
	// MP2100: 4MB Dynamic RAM, 4MB Flash RAM
	// eMate:  1MB Dynamic RAM, 2MB Flash RAM
	// The RAM size is counted in 64 KB pages. The boot code's RAM test
	// (DiagBootStub, ROM 0x00019A10) only passes if the number of pages
	// divided by 3 leaves 1 (16, 64, 127, 253, ...), and the hardware
	// register holds at most 255 pages.
	int ramPages = std::clamp(mFLSettings->mMachine->RAMSize, 16, 253);
	ramPages -= (ramPages + 2) % 3;
	if (ramPages != mFLSettings->mMachine->RAMSize)
		K_LOG_WARN(Einstein::Log::App, "RAM size changed from %d to %d pages of 64 KB, so the ROM's RAM test passes.",
			mFLSettings->mMachine->RAMSize, ramPages);
	mEmulator = new TEmulator(mROMImage, theFlashPath,
		std::move(soundManager), mScreenManager, std::move(networkManager),
		ramPages << 16, std::move(printerManager));

	mPlatformManager = mEmulator->GetPlatformManager();

	// Each machine has its own Newton ID, so the desktop software tells them
	// apart. This also sets the serial number chip.
	mEmulator->SetNewtonID(mFLSettings->mMachine->mNewtonID[0], mFLSettings->mMachine->mNewtonID[1]);

	// yes, this is valid C++ code; it tells the emulator to call us so we can tell FLTK to
	// call us again later from the main thread which then closes all windows, terminating
	// the main application loop which then terminates the thread that called us to begin with.
	// mEmulator->CallOnQuit([](){Fl::awake([](void*){gApp->UserActionQuit();});});

	// This is called after NewtonOS booted or was restored from sleep.
	// It may be called in a few other instances as well.
	mEmulator->OnPowerRestored(
		[]() {
			Fl::awake([](void*) { gApp->DeferredOnPowerRestored(); });
			//            if (gApp->mPresentEssentialsInstaller)
			//                Fl::awake([](void*){gApp->UserActionInstallEssentials();});
		});

	InitSerialPorts(); // do this after creating the emulator

	InitMonitor(theROMImagePath);
	if (mMonitor)
		mMonitor->RunOnStartup(true);

	// Continue where Einstein was quit, if possible. This inserts the cards that
	// were inserted then. Empty slots get the cards that are kept in a slot.
	EFastStart theFastStart = LoadFastStartState();
	MountPCCardsKeptInSlot();

	Fl::lock();
	wAppWindow->show(1, argv);
	StoreAppWindowSize();
#ifdef __APPLE__
	// Closing the window is Close now, but Quit in the application menu
	// must still quit.
	TFLRedirectAppMenuQuit();
#endif
	if (hidemouse)
	{
		wAppWindow->HideMousePointer();
	}

	if (mFLSettings->mLaunchMonitorAtBoot)
	{
		mMonitor->Show();
		// if (mFLSettings->mBreakAtROMBoot) {
		//     mMonitor->Stop();
		// }
	}
	// launch the actual emulation in the background
	mEmulatorThread = new std::thread(&TFLApp::EmulatorThreadEntry, this);

	if (!sControlPath.empty())
		StartRemoteControl(sControlPath.c_str());

	// The fast start state was saved while the Newton was asleep. Wake it up.
	if (theFastStart == kFastStartLoaded)
	{
		Fl::add_timeout(0.5, [](void*) {
			if (!gApp->mPlatformManager->IsPowerOn())
				gApp->mPlatformManager->SendPowerSwitchEvent();
		});
	}

	// run the user interface until all windows are close
	Fl::run();
	Fl::unlock();

	// Close may have ended the emulation already, with the Settings window
	// left open.
	EndEmulation();

	// wait for the emulator to finish before we leave the house, too and lock the doors
	if (mEmulatorThread->joinable())
		mEmulatorThread->join();
}

/**
 Stop the emulator, flush the PC Card contents and save the settings of the
 machine that ran. This runs once, at Close or at the end of Run().
 */
void
TFLApp::EndEmulation()
{
	if (mEmulationEnded)
		return;
	mEmulationEnded = true;

	// no more script commands
	mRemote.reset();

	// if the emulator does not know yet, tell it to wrap things up and quit
	mEmulator->Quit();
	mPlatformManager->InsertPCCard(0, nullptr); // Flush memory card contents
	mPlatformManager->InsertPCCard(1, nullptr);

	// also, let the Monitor know that we are leaving
	if (mMonitor)
		mMonitor->Stop();

	// This is a good time to save preferences that might have changed while running
	if (wAppWindow->fullscreen_active())
	{
		mFLSettings->mMachine->mAppWindowPosX = mWindowedX;
		mFLSettings->mMachine->mAppWindowPosY = mWindowedY;
	} else
	{
		mFLSettings->mMachine->mAppWindowPosX = wAppWindow->x();
		mFLSettings->mMachine->mAppWindowPosY = wAppWindow->y();
	}
	// Start in the same orientation next time.
	mFLSettings->mMachine->mScreenOrientation = mScreenManager->GetScreenOrientation();
	mFLSettings->mMachine->mScreenOrientationROM = mROMImage->GetROMId();
	mFLSettings->SaveRunningMachine();
}

// MARK: -
// --- User Actions

/**
 User wants to quit the emulator and leave the app.
 */
void
TFLApp::UserActionQuit()
{
	// After Close, only the Settings window is left.
	if (mEmulationEnded)
	{
		QuitNow();
		return;
	}
	// A second quit while the fast start file is being saved does nothing,
	// but a Quit after a Close quits.
	mCloseOnly = false;
	if (mFastStartSave != EFastStartSave::kIdle)
		return;

	// Let the Newton fall asleep first, so apps save their open entries, and
	// save its state for the next start if Fast start is on. QuitNow() is
	// called when that is done.
	if (StartSavingFastStartState())
		return;

	QuitNow();
}

/**
 User wants to end the emulation. With the Settings window open, Einstein keeps
 running and shows it, so another machine can be started. Otherwise this is
 the same as Quit.
 */
void
TFLApp::UserActionClose()
{
	if (mEmulationEnded || mFastStartSave != EFastStartSave::kIdle)
		return;

	// As for Quit, the Newton falls asleep first. QuitOrCloseNow() is called
	// when that is done.
	mCloseOnly = true;
	if (StartSavingFastStartState())
		return;

	// Not from inside the menu callback: CloseNow() deletes the macOS menu bar.
	Fl::awake([](void* inApp) { ((TFLApp*) inApp)->QuitOrCloseNow(); }, this);
}

/**
 The path of this program, to start it again.
 */
static std::string
ExecutablePath()
{
#ifdef __APPLE__
	char buf[FL_PATH_MAX];
	uint32_t size = sizeof(buf);
	if (_NSGetExecutablePath(buf, &size) != 0)
		return std::string();
	if (char* resolved = realpath(buf, nullptr))
	{
		std::string result(resolved);
		std::free(resolved);
		return result;
	}
	return std::string(buf);
#elif defined(_WIN32)
	wchar_t buf[MAX_PATH];
	DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
	char utf8[FL_PATH_MAX];
	fl_utf8fromwc(utf8, sizeof(utf8), buf, n);
	return std::string(utf8);
#else
	char buf[FL_PATH_MAX];
	ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
	if (n <= 0)
		return std::string();
	buf[n] = 0;
	return std::string(buf);
#endif
}

/**
 Start another Einstein that runs this machine. Each machine runs in its own
 process, with its own window and Dock icon. The new Einstein does not depend
 on this one: it keeps running when this one quits.
 */
void
TFLApp::LaunchMachine(const char* inUUID)
{
	std::string theProgram = ExecutablePath();
	if (theProgram.empty())
	{
		fl_alert("Einstein can't find its own program file to start another machine.");
		return;
	}
#ifdef _WIN32
	std::string theCommand = "\"" + theProgram + "\" --machine " + inUUID;
	wchar_t wideCommand[FL_PATH_MAX * 2];
	fl_utf8towc(theCommand.c_str(), (unsigned) theCommand.size(), wideCommand, FL_PATH_MAX * 2);
	STARTUPINFOW startup;
	ZeroMemory(&startup, sizeof(startup));
	startup.cb = sizeof(startup);
	PROCESS_INFORMATION process;
	// No inherited handles: the new Einstein must not hold our locks.
	if (!CreateProcessW(nullptr, wideCommand, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process))
	{
		fl_alert("Another Einstein could not be started.");
		return;
	}
	CloseHandle(process.hThread);
	CloseHandle(process.hProcess);
#else
	// Fork twice, so the new Einstein is not our child: it keeps running when
	// we quit, and leaves no zombie. Between fork() and exec, only call
	// functions that are safe there (we have threads).
	const char* program = theProgram.c_str();
	int maxFile = getdtablesize();
	pid_t child = fork();
	if (child == 0)
	{
		if (fork() == 0)
		{
			// Our files (locks, sockets, the flash) are not the new Einstein's.
			for (int fd = 3; fd < maxFile; fd++)
				close(fd);
			execl(program, program, "--machine", inUUID, (char*) nullptr);
			_exit(127);
		}
		_exit(0);
	}
	if (child < 0)
	{
		fl_alert("Another Einstein could not be started.");
		return;
	}
	(void) waitpid(child, nullptr, 0);
#endif
}

/**
 Close all windows, which ends Fl::run(). TFLApp::Run() then shuts down the
 emulator.
 */
void
TFLApp::QuitNow()
{
#if USE_TOOLKIT
	// Close the Toolkit window, so it can save its coordinates in the prefrences
	if (mToolkit)
		mToolkit->Hide();
#endif

	// tell the emulator to shut everything down
	if (mEmulator)
	{
		mEmulator->Quit();
	}

	// closing all windows will end Fl::run();
	Fl_Window* w;
	while ((w = Fl::first_window()))
	{
		w->hide();
	}

	// afte Fl::run() if finished, TFLApp waits for the emulator
	// process to finish as well.
}

/**
 The Newton sleeps after Quit or Close. The Settings window may have been
 closed in the meantime; then Close quits too.
 */
void
TFLApp::QuitOrCloseNow()
{
	if (mCloseOnly && mFLSettings->mSettingsPanel && mFLSettings->mSettingsPanel->visible())
		CloseNow();
	else
		QuitNow();
}

/**
 End the emulation, but keep Einstein running with the Settings window. The
 machine's lock is released, so it can be started again (in a new Einstein).
 Closing the Settings window then ends Fl::run(), and Einstein quits.
 */
void
TFLApp::CloseNow()
{
#if USE_TOOLKIT
	if (mToolkit)
		mToolkit->Hide();
#endif

	EndEmulation();
	// The emulator thread may need the FLTK lock to finish, and we hold it.
	Fl::unlock();
	mEmulatorThread->join();
	Fl::lock();
	delete mMachineLock;
	mMachineLock = nullptr;
	mFLSettings->UnlockFlash();
	mFLSettings->EmulationEnded();

#ifdef __APPLE__
	// The menu bar belongs to the machine that ended.
	delete mFLSettings->wSysMenubar;
	mFLSettings->wSysMenubar = nullptr;
#endif

	// Hide all windows but the Settings. Hiding changes the list of windows,
	// so collect them first.
	std::vector<Fl_Window*> theWindows;
	for (Fl_Window* w = Fl::first_window(); w; w = Fl::next_window(w))
	{
		if (w != mFLSettings->mSettingsPanel)
			theWindows.push_back(w);
	}
	for (Fl_Window* w : theWindows)
		w->hide();
}

/**
 User wants us to toggle the power switch.
 \fixme This is currently the same as Menu Quit
 */
void
TFLApp::UserActionTogglePower()
{
	mPlatformManager->SendPowerSwitchEvent();
}

/**
 User wants us to toggle the backlight.
 */
void
TFLApp::UserActionToggleBacklight()
{
	mPlatformManager->SendBacklightEvent();
}

/**
 Install a package from a file.

 \param filenames This is a list of filenames, separated by \n.

 \todo Support packages that are compressed in the common old compression formats .hqx, .sit, .zip, .sit.hqx, .sae(?)
 \todo grab apckages from the net using https://github.com/elnormous/HTTPRequest
 */
void
TFLApp::InstallPackagesFromURI(const char* filenames)
{
	// bail early if the filenames are emoty
	if (!filenames || !*filenames)
		return;

	// TODO: do we have to handle backslashes on MSWindows?

	// Check the filename extension! Do that in the event handler too.
	char* fName = strdup(filenames);

	// grab the start of the first filename
	char* fn = fName;
	for (;;)
	{
		// find the start of the next filename
		char* nl = strchr(fn, '\n');
		if (nl)
			*nl = 0;

		// remove all the %nn encoding and insert the corresponding characters
		fl_decode_uri(fn);

		// On macOS, dropped files are just absolute BSD paths, starting with a '/'
		// On MSWindows, dropped files are absolute file paths, starting with 'C:\' or anothor drive name
		// URLs start with http://, for example "http://www.unna.org/unna/games/Pyramid/Pyramid.pkg"
		// Packages built into Einstein start with "einstein:", for example "einstein:NE2K.pkg"
		if (strncmp(fn, "einstein:", 9) == 0)
		{
			if (strcmp(fn + 9, "NE2K.pkg") == 0)
				mPlatformManager->InstallPackage(gNE2KPackage, sizeof(gNE2KPackage));
			else
				fl_message("Can't install\n%s\nEinstein has no such package built in.", fn);
		} else if (strncmp(fn, "http://", 7) == 0 || strncmp(fn, "https://", 8) == 0)
		{
			if (std::ranges::equal(std::string_view(fl_filename_ext(fn)), std::string_view(".pkg"),
					[](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); }))
			{
				try
				{
					http::Request request(fn);
					const http::Response response = request.send("GET");
					if (response.status == 404)
					{
						fl_message("Can't install\n%s\nFile not found.", fn);
					} else if (response.status < 200 || response.status >= 300)
					{
						// Status 0: the server closed the connection without a reply.
						fl_message("Can't install\n%s\nFile can't be dowloaded.", fn);
					} else
					{
						const KUInt8* package = reinterpret_cast<const KUInt8*>(response.body.data());
						KUInt32 packageSize = static_cast<KUInt32>(response.body.size());
						if (packageSize < 7 || memcmp(package, "package", 7) != 0)
						{
							fl_message("Can't install\n%s\nThis is not a Newton package.", fn);
						} else
						{
							mPlatformManager->InstallPackage(package, packageSize);
						}
					}
				} catch (const std::exception& e)
				{
					fl_message("Can't install\n%s\n%s", fn, e.what());
				}
			} else
			{
				fl_message("Can't install\n%s\nNetwork download supports only .pkg files.", fn);
			}
		} else
		{
			// install the package
			mPlatformManager->InstallPackage(fn);
		}

		// if there is another filename, loop around
		if (nl)
			fn = nl + 1;
		else
			break;
	}
	free(fName);
}

/**
 User asks Einstein to install a package.

 We open a file chooser dialog and then take the package selected and push it to the emulator.

 \todo Use the system native file chooser!
 */
void
TFLApp::UserActionInstallPackage()
{
	static char* filename = 0L;

	const char* newname = ChooseExistingFile("Install Package...", "Package\t*.pkg", nullptr);
	// "Compressed Package\t*.{sit,sae,hqx,zip,sit.hqx,hqx.sit}");
	// for (int i=0; i<fnfc.count(); i++) {
	//    newname = fnfc.filename(i);
	if (newname && *newname)
	{
		if (!filename)
			filename = (char*) calloc(FL_PATH_MAX + 1, 1);
		strncpy(filename, newname, FL_PATH_MAX);
		filename[FL_PATH_MAX] = 0;
		mPlatformManager->InstallPackage(filename);
	}
	//}
}

/**
 Return the path of a file in the folder of the machine that runs.
 */
static std::string
MachineFilePath(const char* inName)
{
	return gApp->GetSettings()->mMachine->GetFolder() + inName;
}

/**
 Return the state file used by "Save State" and "Restore Last": the last one
 saved or restored, or Einstein.state in the machine's folder.
 */
std::string
TFLApp::CurrentStatePath()
{
	return mFLSettings->mMachine->GetStatePath();
}

/**
 User wants to save the state of the emulated Newton, so they can return to
 it later (for example before trying out a package).
 */
void
TFLApp::UserActionSaveState()
{
	SaveStateTo(CurrentStatePath());
}

/**
 User wants to save the state to a file of their choice.
 */
void
TFLApp::UserActionSaveStateAs()
{
	const char* chosen = ChooseNewFile("Save State As...", "Einstein State\t*.state", CurrentStatePath().c_str());
	if (!chosen)
		return;
	std::string path = chosen;
	if (fl_filename_ext(path.c_str())[0] == 0)
		path += ".state";
	SaveStateTo(path);
}

/**
 User wants to return to the state that was saved or restored last.
 */
void
TFLApp::UserActionRestoreLastState()
{
	std::string path = CurrentStatePath();
	if (!TFileStream::Exists(path.c_str()))
	{
		fl_alert("There is no saved state yet.\n\nUse \"Save State\" first.");
		return;
	}
	RestoreStateFrom(path);
}

/**
 User wants to return to a state saved in a file of their choice.
 */
void
TFLApp::UserActionRestoreStateFrom()
{
	const char* chosen = ChooseExistingFile("Restore From...", "Einstein State\t*.state", CurrentStatePath().c_str());
	if (chosen)
		RestoreStateFrom(chosen);
}

/**
 Hand a save request to the monitor and report the result when it is done.
 */
void
TFLApp::SaveStateTo(const std::string& inPath)
{
	if (!mMonitor || mStateAction != EStateAction::kIdle || !mMonitor->RequestSaveState(inPath.c_str()))
	{
		fl_beep();
		return;
	}
	WaitForStateAction(EStateAction::kSave, inPath);
}

/**
 Ask the user, then hand a load request to the monitor and report the result.
 Restoring replaces the Newton's memory and flash, and the contents of the PC
 Cards that the state holds.
 */
void
TFLApp::RestoreStateFrom(const std::string& inPath)
{
	if (!mMonitor || mStateAction != EStateAction::kIdle)
	{
		fl_beep();
		return;
	}
	std::vector<TEmulator::SStateCard> cards;
	KUInt32 kind = 0;
	if (!TEmulator::ReadStateCards(inPath.c_str(), cards, &kind))
	{
		fl_alert("The saved state at\n%s\nis damaged or from another version of Einstein.", inPath.c_str());
		return;
	}
	if (kind != TEmulator::kDebugState)
	{
		fl_alert("The file\n%s\nwas saved for a fast start and can't be restored.", inPath.c_str());
		return;
	}

	// Cards may be shared with other emulated Newtons, so name them.
	std::string cardNames;
	for (int slot = 0; slot < (int) cards.size(); slot++)
	{
		TPCMCIAController* controller = mEmulator->GetMemory()->GetPCMCIAController(slot);
		TPCMCIACard* card = controller ? controller->CurrentCard() : nullptr;
		if (card && card->GetImagePath() && card->GetStateTag() == cards[slot].fTag)
		{
			if (!cardNames.empty())
				cardNames += ", ";
			cardNames += fl_filename_name(card->GetImagePath());
		}
	}

	char savedWhen[64] = "";
	struct stat fileInfo;
	if (::stat(inPath.c_str(), &fileInfo) == 0)
		(void) ::strftime(savedWhen, sizeof(savedWhen), " on %Y-%m-%d at %H:%M", ::localtime(&fileInfo.st_mtime));
	std::string message = std::string("Restore the state saved") + savedWhen + "?\n\n"
		+ fl_filename_name(inPath.c_str()) + "\n\n"
		+ "The Newton returns to that moment. Its memory and its internal storage "
		  "(flash) are replaced, so everything done since then is lost.";
	if (!cardNames.empty())
		message += "\n\nThe contents of the PC Card " + cardNames
			+ " are replaced as well. The card may also be used by another emulated Newton.";
	if (fl_choice("%s", "Cancel", "Restore", nullptr, message.c_str()) != 1)
		return;

	if (!mMonitor->RequestLoadState(inPath.c_str(), !cardNames.empty()))
	{
		fl_beep();
		return;
	}
	WaitForStateAction(EStateAction::kRestore, inPath);
}

/**
 Wait (without blocking the UI) until the monitor has saved or loaded.
 */
void
TFLApp::WaitForStateAction(EStateAction inAction, const std::string& inPath)
{
	mStateAction = inAction;
	mStateActionPath = inPath;
	fl_cursor(FL_CURSOR_WAIT);
	Fl::add_timeout(0.05, StateActionTimer, this);
}

/**
 Timer: report the result of a save or restore once the monitor is done. A
 file that was saved or restored becomes the current state file.
 */
void
TFLApp::StateActionTimer(void* inData)
{
	TFLApp* app = (TFLApp*) inData;
	if (app->mMonitor->IsStateRequestPending())
	{
		Fl::repeat_timeout(0.05, StateActionTimer, inData);
		return;
	}
	fl_cursor(FL_CURSOR_DEFAULT);
	EStateAction action = app->mStateAction;
	app->mStateAction = EStateAction::kIdle;
	if (app->mMonitor->LastStateRequestSucceeded())
	{
		app->mFLSettings->mMachine->SetStatePath(app->mStateActionPath.c_str());
		return;
	}
	fl_alert(action == EStateAction::kSave ? "The state could not be saved to\n%s\n\n%s"
										   : "The state could not be restored from\n%s\n\n%s",
		app->mStateActionPath.c_str(), app->mEmulator->GetLastStateError().c_str());
}

/**
 User wants to check that saving and loading the state is symmetric.
 Saves, loads and saves again to EinsteinCheckA.state and EinsteinCheckB.state
 in the data folder, and prints the result to the Monitor log.
 This is temporary, to test saving and loading for Fast start.
 */
void
TFLApp::UserActionCheckState()
{
	if (!mMonitor)
		return;
	std::string basePath = MachineFilePath("EinsteinCheck");
	if (!mMonitor->RequestCheckState(basePath.c_str()))
		fl_beep();
}

/**
 User wants to reset or reboot the machine.
 */
void
TFLApp::UserActionReset(int inType)
{
	switch (inType)
	{
		case 0: // Hardware Reset
		case 2: // Brain Wipe: NewtonOS offers to erase the flash when it boots
			if (mMonitor)
			{
				// The monitor stops the emulator, sets the Brain Wipe flag,
				// resets all emulated hardware, and continues.
				if (!mMonitor->RequestReset(inType == 2))
					fl_beep();
			} else
			{
				if (inType == 2)
					mEmulator->ZAPMemory(true);
				mEmulator->GetProcessor()->Reset();
			}
			break;
		case 1:
			mPlatformManager->EvalNewtonScript("Reboot();");
			break;
	}
}

/**
 User wants to read the user guide. It is on GitHub, so it is always the
 latest version.
 */
void
TFLApp::UserActionShowUserManual()
{
	char errorMessage[512] = "";
	if (!fl_open_uri("https://github.com/pguyot/Einstein/blob/master/Documentation/UserGuide.md",
			errorMessage, sizeof(errorMessage)))
		fl_alert("Could not open the user guide in your web browser.\n%s", errorMessage);
}

/**
 User wants to see the About window.

 \todo The About Window is not very beautiful. We should add credits and clickable links
 to give the user complete information on the project. We should also provide version
 information for the REx and maybe other interfaces.
 */
void
TFLApp::UserActionShowAboutPanel()
{
	mFLSettings->ShowAboutDialog();
}

/**
 User wants to see the setting window.
 */
void
TFLApp::UserActionShowSettingsPanel()
{
	mFLSettings->ShowSettingsPanel();
}

/**
 User wants the screen to be the original scale, so resize it back to 1:1; mapping.

 Depending on the preferences, we would leave fullscreen mode.
 */
void
TFLApp::UserActionOriginalScreenSize()
{
	if (wAppWindow->fullscreen_active())
	{
		UserActionToggleFullscreen();
	}
	if (!wAppWindow->fullscreen_active())
	{
		wAppWindow->resizable(mNewtonScreen);
		int y = 0, w = 0, h = 0;
		if (wMenubar->visible())
			y += wMenubar->h();
		if (wToolbar->visible())
			y += wToolbar->h();
		w = (int) (mScreenManager->GetScreenWidth() * mFLSettings->mMachine->screenScale / 100.0);
		h = y + (int) (mScreenManager->GetScreenHeight() * mFLSettings->mMachine->screenScale / 100.0);
		if (mSpecialKeys)
			h += mSpecialKeys->h();
		wAppWindow->size(w, h);
		if (!mFLSettings->mAllowScreenResize)
			wAppWindow->resizable(nullptr);
		StoreAppWindowSize();
	}
}

/**
 User wants the app into or out of fullscreen mode.

 Remove the decoration from the main window and set it into fullscreen mode.
 Switch the menubar and the toolbar off.
 Scale the pixel output to the Newton screen.
 Rotating the screen should actually rotate it upside down and left-sdie right in fullscreen mode.
 */
void
TFLApp::UserActionToggleFullscreen()
{
	if (wAppWindow->fullscreen_active())
	{
		wAppWindow->resizable(mNewtonScreen);
		wAppWindow->fullscreen_off(mWindowedX, mWindowedY, mWindowedWidth, mWindowedHeight);
		if (!mFLSettings->mAllowScreenResize)
			wAppWindow->resizable(nullptr);
	} else
	{
		StoreAppWindowSize();
		wAppWindow->resizable(mNewtonScreen);
		wAppWindow->fullscreen();
		if (!mFLSettings->mAllowScreenResize)
			wAppWindow->resizable(nullptr);
	}
}

/**
 Called by the user interface if the user chooses to reice the ROM via TCP.

 This is a lot of effort for something that can be done better using 'netcat' on Unixes.
 I am sure another tool exists on MSWindows. I am also sure that nobody ever uses
 this because I never got any feedback that it is not working.

 \todo we should remove ROM download support.
 */
void
TFLApp::UserActionFetchROM()
{
	// not yet implemented
#if 0
    static Fl_Window *downloadDialog = 0L;
    if (!downloadDialog) {
        downloadDialog = createROMDownloadDialog();
        wDownloadIP3->value("192");
        wDownloadIP2->value("168");
        wDownloadIP1->value("0");
        wDownloadIP0->value("24");
        wDownloadPort->value("10080");
        char path[FL_PATH_MAX+1]; path[0] = 0;
        fl_filename_absolute(path, ".");
        strcat(path, "myROM");
        wDownloadPath->copy_label(path);
    }
    downloadDialog->show();
#endif
}

void
TFLApp::UserActionPopupMenu()
{
	mFLSettings->HandlePopupMenu();
}

void
TFLApp::UserActionToggleMonitor()
{
	if (mMonitor)
		mMonitor->Show();
}

void
TFLApp::UserActionShowToolkit()
{
#if USE_TOOLKIT
	if (!mToolkit)
		mToolkit = new TToolkit(this);
	mToolkit->Show();
#endif
}

int
TFLApp::UserActionPCMCIAImageFromSnapshot(const char* dst, const char* data, const char* cis, const char* name)
{
	// TODO: make sure that the extension is actually .pcmcia if the file does not exist yet.
	int err = TLinearCard::ComposeImageFile(dst, data, cis, name);
	if (err)
	{
		const char* msg = "An unspecified error occured.";
		switch (err)
		{
			case TLinearCard::kErrCantCreateOutFile:
				msg = "Can't create Image file.";
				break;
			case TLinearCard::kErrCantOpenDataFile:
				msg = "Can't open Data file.";
				break;
			case TLinearCard::kErrCantOpenCISFile:
				msg = "Can't open CIS file.";
				break;
			case TLinearCard::kErrCorruptDataFile:
				msg = "Data file corrupt.";
				break;
			case TLinearCard::kErrDataFileTooBig:
				msg = "Data file too large.";
				break;
			case TLinearCard::kErrOutOfMemory:
				msg = "Out of memory.";
				break;
			case TLinearCard::kErrIncompleteImageFile:
				msg = "Incomplete Image file.";
				break;
			case TLinearCard::kErrCorruptCISFile:
				msg = "CIS file is corrupt.";
				break;
		}
		fl_alert("Can't create Card Image.\n%s", msg);
		return -1;
	}
	return 0;
}

// User wants to insert or remove PCMCIA card into ot from controller 0.
int
TFLApp::UserActionPCCard(int inSlot, long inIndex)
{
	int ret = -1;

	int oldIndex = mFLSettings->CardToIndex(mPlatformManager->GetPCCard(inSlot));

	if (inIndex == -1)
	{
		// Remove the current PC card from the slot.
		ret = mPlatformManager->InsertPCCard(inSlot, nullptr);
		if (ret == 0 && oldIndex >= 0)
			GetSettings()->mCardList[oldIndex]->ClearCard();
		mFLSettings->UnlockCard(inSlot);
		mFLSettings->KeepPCCardInSlot(inSlot, -1);
	} else
	{
		// Insert the selected PC card into the slot, unless another Einstein
		// has its image (LockCard() tells the user).
		TFLPCCardSettings* settings = GetSettings()->mCardList[inIndex];
		if (!settings->Card() && settings->CanCreateCard() && mFLSettings->LockCard(inSlot, settings))
		{
			auto card = settings->CreateCard();
			if (card)
			{
				ret = mPlatformManager->InsertPCCard(inSlot, std::move(card));
				if (ret == 0 && oldIndex >= 0)
					GetSettings()->mCardList[oldIndex]->ClearCard();
			}
			if (ret != 0)
			{
				settings->ClearCard();
				mFLSettings->UnlockCard(inSlot);
			}
		}
	}

	mFLSettings->updateMenus();

	return ret;
}

// User wants to keep this card in the PCCard slot during reboots
int
TFLApp::UserActionKeepPCCardInSlot(int inSlot, int inIndex)
{
	mFLSettings->KeepPCCardInSlot(inSlot, inIndex);
	return 0;
}

// void TFLApp::UserActionAddPCMCIAImage(const char* inImageFilename, const char* inName)
//{
//     // TODO: create a TLinearCard, add it to the Card List, and update the Preferences and the Settings dialog.
// }

void
TFLApp::UserActionPrintScreen()
{
	Fl_Widget* target = mNewtonScreen;
	Fl_Paged_Device* p;
	int err;
	char* err_message = NULL;
	p = new Fl_Printer();
	err = p->begin_job(1, NULL, NULL, &err_message);
	if (!err)
	{
		int w, h;
		p->begin_page();
		// p->scale(72.0/100.0);
		p->printable_rect(&w, &h);
		p->origin((w - target->w()) / 2, (h - target->h()) / 2);
		p->print_widget(target);
		fl_color(FL_BLACK);
		fl_font(FL_HELVETICA, 14);
		fl_draw(VERSION_STRING, 0, target->h(), target->w(), 24,
			FL_ALIGN_INSIDE | FL_ALIGN_CENTER);
		p->end_page();
		p->end_job();
	} else if (err > 1 && err_message)
	{
		fl_alert("%s", err_message);
		delete[] err_message;
	}
	delete p;
}

void
TFLApp::UserActionSnapScreen()
{
	const char* filename = ChooseNewFile(
		"Save Snapshot to PNG Image File",
		"PNG Image\t*.png",
		mScreenshotPath.c_str());
	if (!filename)
		return;

	char buf[FL_PATH_MAX];
	strncpy(buf, filename, sizeof(buf) - 1);
	buf[sizeof(buf) - 1] = 0;
	fl_filename_setext(buf, sizeof(buf), ".png");
	SaveScreenshot(buf);
}

/**
 Return the path of the screenshot after inPath: the last number in the file
 name counts up, keeping its leading zeros ("Shot_009.png" -> "Shot_010.png").
 A name without a number gets "_000" ("Shot.png" -> "Shot_000.png").
 */
static std::string
NextScreenshotPath(const std::string& inPath)
{
	std::string::size_type nameStart = inPath.find_last_of("/\\");
	nameStart = (nameStart == std::string::npos) ? 0 : nameStart + 1;
	std::string::size_type dot = inPath.rfind('.');
	if (dot == std::string::npos || dot < nameStart)
		dot = inPath.size();
	std::string stem = inPath.substr(0, dot);
	std::string ext = inPath.substr(dot);

	std::string::size_type last = stem.find_last_of("0123456789");
	if (last == std::string::npos || last < nameStart)
		return stem + "_000" + ext;
	std::string::size_type first = last;
	while (first > nameStart && isdigit((unsigned char) stem[first - 1]))
		first--;

	// Count up in the string, so any number of digits works
	std::string number = stem.substr(first, last - first + 1);
	int i = (int) number.size() - 1;
	while (i >= 0 && number[i] == '9')
		number[i--] = '0';
	if (i < 0)
		number.insert(0, "1");
	else
		number[i]++;
	return stem.substr(0, first) + number + stem.substr(last + 1) + ext;
}

/**
 Save a screenshot under the previous name with the next number, without
 asking. Files that already exist are skipped. Before the first screenshot,
 this is the same as Screenshot..., which asks for the file.
 */
void
TFLApp::UserActionSnapNextScreen()
{
	if (mScreenshotPath.empty())
	{
		UserActionSnapScreen();
		return;
	}
	std::string path = mScreenshotPath;
	do
		path = NextScreenshotPath(path);
	while (fl_access(path.c_str(), 0) == 0);
	SaveScreenshot(path);
}

void
TFLApp::SaveScreenshot(const std::string& inPath)
{
	int ret = mScreenManager->TakeSnapshot(inPath);
	// A more detailed error handling would be nice.
	if (ret != 0)
	{
		fl_message("Error writing PNG image file\n%s", inPath.c_str());
		return;
	}
	mScreenshotPath = inPath;
}

#define BP fl_begin_polygon()
#define EP fl_end_polygon()
#define BCP fl_begin_complex_polygon()
#define ECP fl_end_complex_polygon()
#define BL fl_begin_line()
#define EL fl_end_line()
#define BC fl_begin_loop()
#define EC fl_end_loop()
#define vv(x, y) fl_vertex(x, y)

#define VF 0.9
#define VL 0.65
#define VB 0.0

#define AF 1.0
#define AL 0.6
#define AB 0.15
#define AA 0.15

static void
extSymbol(Fl_Color c)
{
	fl_color(c);
	BCP;
	// outline square, starting right side
	vv(VF, -VB);
	vv(VF, VF);
	vv(-VF, VF);
	vv(-VF, -VF);
	vv(VB, -VF);
	// inline square
	vv(VB, -VL);
	vv(-VL, -VL);
	vv(-VL, VL);
	vv(VL, VL);
	vv(VL, -VB);
	ECP;
	BCP;
	vv(-AA, -AA);
	vv(0.4, -AL - AA);
	vv(AB, -AF);
	vv(AF, -AF);
	vv(AF, -AB);
	vv(AL + AA, -0.4);
	vv(AA, AA);
	ECP;
#if 0
    fl_color(fl_darker(c));
    BC;
    // outline square, starting right side
    vv(VF, -VB); vv(VF, VF); vv(-VF, VF); vv(-VF, -VF); vv(VB, -VF);
    // inline square
    vv(VB, -VL); vv(-VL, -VL); vv(-VL, VL); vv(VL, VL); vv(VL, -VB);
    EC;
    BC;
    vv(-AA, -AA); vv(0.4, -AL-AA); vv(AB, -AF); vv(AF, -AF); vv(AF, -AB); vv(AL+AA, -0.4); vv(AA, AA);
    EC;
#endif
}

/**
 Create and open a dialog that will give quick access to Newton packages on the Net.

 The dialog presents a hierarchy of Titles, containing Groups, which in turn can
 contain Links to external text and pdf documents, Text blocks, Scripts, and
 Installer links to packages.

 addInstallerLink requires a title and points to multiple external documents.
 The tooltip will display the links after expansion. Users expect only
 one single link though.

 addInstallerText points to a C string. Text is wrapped, and the field is
 sized automatically.

 addInstallerScript can contains multiple scripts that are run sequentially.
 The tooltip will reveal the script texts. One script must not be longer
 than 255 characters. Script lines start with 'S'. Lines starting with 'W'
 will create a Warning dialog for the user.

 addInstallerPackage can contain multiple package links that are installe
 sequentially. Links are expanded using the following rules. Lines starting with
 'W' will create a Warning dialog for the user.

 Links starting with a 'U' will have the Unna link prepended. 'M' will add
 the messegapad.or link as defined in the Settings. 'E' installs a package
 that is built into Einstein (see InstallPackagesFromURI()). Staring text with a 'W'
 will create a Warning dialog to the user, so they can cancel the operation.
 Links starting with a ':' will remain unchanged.
 Scripts must start with the letter 'S'.

 \note We should make the titles, groups, and maybe even comments foldable.
 \note Eventually if would be nice to be able to link to packages inside .zip
	and .sit.hqx archives.
 \note Tooltips for scripts can get very big.
 */
void
TFLApp::UserActionInstallEssentials()
{
	if (!wInstallerWindow)
	{
		fl_add_symbol("ext", extSymbol, 1);
		wInstallerWindow = makeInstaller();
		// --- Essentials
		addInstallerTitle("Essentials");
		// System Updates. Einstein fixes the date (Y2K10) for all four ROMs
		// itself. The Y2K10 patch packages from 40hz.org use a time base of 2008
		// and replace the same functions, so they would undo Einstein's fix.
		addInstallerGroup("System Updates");
		addInstallerText("Apple's last System Update for your ROM fixes several bugs. "
						 "MessagePads and eMates need to install the System Update "
						 "to use NIE and the Einstein Network Card. "
						 "Apple did not release a System Update for the French (Watson) ROM.\n"
						 "\n"
						 "Einstein fixes the Y2K10 bug for all ROMs, up until the year 2040. "
						 "Do *NOT* install the Y2K10 or Y2K25 patch package on Einstein, "
						 "or the Newton no longer goes to sleep.\n"
						 "\n"
						 "If you already installed the Y2K10 or Y2K25 patch package, "
						 "you should first uninstall it: "
						 "back up your Newton, start with a new flash file, and "
						 "install the System Update below instead.\n"
						 "\n"
						 "Please install the System Update that matches your ROM image before "
						 "installing anything else, as this may wipe your Newton's memory.");
		addInstallerLink("The Y2K10 bug, explained by Eckhart Köppen", new StringList { ":https://40hz.org/Pages/newton/hacking/newton-year-2010-problem/" });
		addInstallerPackage("U.S. MP2x00 System Update 2.1 (717260)", new StringList { "WInstalling this patch may irreversibly erase all data\n"
																					   "on your MessagePad.\n\n"
																					   "Please proceed only if this is a new device, or if your\n"
																					   "data is securely backed up!",
																		  "Uunna/apple/software/SystemPatches/english/2x00/mp717260.pkg" });
		addInstallerPackage("German MP2x00 System Update D-2.1 (747260)", new StringList { "WInstalling this patch may irreversibly erase all data\n"
																						   "on your MessagePad.\n\n"
																						   "Please proceed only if this is a new device, or if your\n"
																						   "data is securely backed up!",
																			  "Uunna/apple/software/SystemPatches/german/2x00/mp747260.pkg" });
		addInstallerPackage("eMate 300 System Update 2.1 (737246)", new StringList { "WInstalling this patch may irreversibly erase all data\n"
																					 "on your eMate 300.\n\n"
																					 "Please proceed only if this is a new device, or if your\n"
																					 "data is securely backed up!",
																		"Uunna/apple/software/SystemPatches/english/eMate/EM737246.PKG" });
		// --- Networking
		addInstallerTitle("Networking");
		// NIE
		addInstallerGroup("NIE: Newton Internet Enabler");
		addInstallerText("The Newton Internet Enabler (NIE) allows you to "
						 "access the Internet with your Newton. "
						 "NIE package was released by Apple in 1997.");
		addInstallerPackage("Apple NIE packages", new StringList { "WThis will install four packages on your Newton\nwhich may take a little while.", "Uunna/apple/software/Internet/NIE2/ENETSUP/enetsup.pkg", "Uunna/apple/software/Internet/NIE2/REGPKGS/inetenbl.pkg", "Uunna/apple/software/Internet/NIE2/ENETSUP/newtdev.pkg", "Uunna/apple/software/Internet/NIE2/REGPKGS/inetstup.pkg" });
		addInstallerPackage("Einstein Network Card driver", new StringList { "ENE2K.pkg" });
		addInstallerScript("Open Internet Setup", new StringList { "SGetRoot().|InternetSetup:NIE|:Open();" });

		addInstallerText("Choose the following Internet Setup:\n"
						 "- Generic Setup\n"
						 "- Connect Using > Ethernet\n"
						 "- Setup Name > Einstein\n"
						 "- Configuration > DHCP Server\n"
						 "- Card > PCMCIA Ethernet\n"
						 "- Domain Name > einstein.net");

		// NewtonScript: Reboot(), Sleep(), PowerOff()
		// PlaySoundSync()
		// ROM_alarmWakeup
		//      ROM_click
		//      ROM_crumple
		//      ROM_drawerClose
		//      ROM_drawerOpen
		//      ROM_flip
		//      ROM_funBeep
		//      ROM_hiliteSound
		//      ROM_plinkBeep
		//      ROM_simpleBeep
		//      ROM_wakeupBeep
		//      ROM_plunk
		//      ROM_poof
		// Courier
		addInstallerGroup("Courier Browser 0.5");
		addInstallerText("Courier is a small internet browser. The source code is available on UNNA.");
		addInstallerPackage("Courier packages", new StringList { "WThis will install three packages on your Newton\nwhich may take a little while.", "Uunna/internet/web-browsers/Courier0.5/Courier0.5.pkg", "Uunna/internet/web-browsers/Courier0.5/NHttpLib-3.1.pkg", "Uunna/internet/web-browsers/Courier0.5/NTox-1.6.1.pkg" });
		addInstallerScript("Open Courier Browser", new StringList { "SGetRoot().|Courier:40Hz|:Open();" });
		// -- Developers
		addInstallerTitle("Developer Apps");
		addInstallerGroup("ViewFrame 1.3b");
		addInstallerPackage("ViewFrame packages", new StringList { "WThis will install eight packages on your Newton\nwhich may take a little while.", "Uunna/development/tools/ViewFrame1.3b/PROGKEYB.PKG", "Uunna/development/tools/ViewFrame1.3b/VFEDITOR.PKG", "Uunna/development/tools/ViewFrame1.3b/VFFUNCTI.PKG", "Uunna/development/tools/ViewFrame1.3b/VFGENERA.PKG", "Uunna/development/tools/ViewFrame1.3b/VFINTERC.PKG", "Uunna/development/tools/ViewFrame1.3b/VIEWFRAM.PKG", "Uunna/development/tools/ViewFrame1.3b/ONLYFOR2/VFDANTE.PKG", "Uunna/development/tools/ViewFrame1.3b/ONLYFOR2/VFKEYS.PKG" });
	}
	wInstallerWindow->show();
}

// MARK: -
// ---  Events from within the meulator

/**
 This is called by the screen manager when the state of the backlight changed.
 */
void
TFLApp::PowerChangedEvent(bool inState)
{
	// we have a hidden button in the FLuid file that does nothing but keep
	// track of the "on" image.
	static Fl_Image* onImage = nullptr;
	static Fl_Image* offImage = nullptr;
	Fl::lock();
	if (!onImage)
	{
		onImage = wPowerOnTool->image();
		offImage = wPowerTool->image();
	}
	if (inState)
	{
		wPowerTool->image(onImage);
	} else
	{
		wPowerTool->image(offImage);
	}
	wPowerTool->redraw();
	Fl::awake();
	Fl::unlock();
}

/**
 This is called by the screen manager when the state of the backlight changed.
 */
void
TFLApp::BacklightChangedEvent(bool inState)
{
	// we have a hidden button in the FLuid file that does nothing but keep
	// track of the "on" image.
	static Fl_Image* onImage = nullptr;
	static Fl_Image* offImage = nullptr;
	Fl::lock();
	if (!onImage)
	{
		onImage = wBacklightOnTool->image();
		offImage = wBacklightTool->image();
	}
	if (inState)
	{
		wBacklightTool->image(onImage);
	} else
	{
		wBacklightTool->image(offImage);
	}
	wBacklightTool->redraw();
	Fl::awake();
	Fl::unlock();
}

void
TFLApp::ResizeFromNewton(int w, int h)
{
	if (mNewtonScreen->w() == w && mNewtonScreen->h() == h)
		return;
	Fl::lock();
	wAppWindow->resizable(mNewtonScreen);
	int dw = w - mNewtonScreen->w();
	int dh = h - mNewtonScreen->h();
	wAppWindow->size(wAppWindow->w() + dw, wAppWindow->h() + dh);
	if (!mFLSettings->mAllowScreenResize)
		wAppWindow->resizable(nullptr);
	Fl::unlock();
}

/**
 Read commands from a named pipe, so a script drives the emulator while the
 user watches. Every action runs on the UI thread, as the user's own input
 does. Saving and restoring skip the dialogs.
 */
void
TFLApp::StartRemoteControl(const char* inPath)
{
	mRemote = std::make_unique<TRemoteControl>(mEmulator, mScreenManager,
		[](K::LogLevel inLevel, const char* inLine) {
			if (inLevel == K::LogLevel::Error)
				K_LOG_ERROR(Einstein::Log::App, "%s", inLine);
			else
				K_LOG_INFO(Einstein::Log::App, "%s", inLine);
		});
	mRemote->SetDispatcher([](TRemoteControl::Action inAction) {
		auto* action = new TRemoteControl::Action(std::move(inAction));
		int result = Fl::awake([](void* inData) {
			auto* action = static_cast<TRemoteControl::Action*>(inData);
			(*action)();
			delete action;
		},
			action);
		// FLTK's queue is full
		if (result != 0)
			delete action;
		return result == 0;
	});
	// Refuse while a save or restore from the menu waits for its result: it reads
	// LastStateRequestSucceeded(), which our transfer would overwrite.
	mRemote->SetStateHandlers(
		[this](const char* inPath, TRemoteControl::StateDone inDone) {
			return mMonitor && mStateAction == EStateAction::kIdle
				&& mMonitor->RequestSaveState(inPath, false, false, std::move(inDone));
		},
		[this](const char* inPath, TRemoteControl::StateDone inDone) {
			return mMonitor && mStateAction == EStateAction::kIdle
				&& mMonitor->RequestLoadState(inPath, false, std::move(inDone));
		});
	mRemote->SetQuitHandler([this]() { UserActionQuit(); });
	if (!mRemote->StartListening(inPath))
		K_LOG_ERROR(Einstein::Log::App, "Can't read commands from %s", inPath);
}

// MARK: - Private: -

/**
 Handle the command line options that FLTK does not know.
 \return the number of arguments used, 0 if the option is unknown
 */
static int
HandleArgument(int argc, char** argv, int& i)
{
	if ((strcmp(argv[i], "--machine") == 0 || strcmp(argv[i], "-machine") == 0) && i + 1 < argc)
	{
		sRequestedMachine = argv[i + 1];
		i += 2;
		return 2;
	}
#if HAVE_MKFIFO
	if (strcmp(argv[i], "--control") == 0 && i + 1 < argc)
	{
		sControlPath = argv[i + 1];
		i += 2;
		return 2;
	}
#endif
	if (int consumed = Einstein::Log::HandleArg(argc, argv, i); consumed > 0)
	{
		i += consumed;
		return consumed;
	}
	return 0;
}

#if HAVE_MKFIFO
#define CONTROL_HELP " --control <named pipe for script commands>\n"
#else
#define CONTROL_HELP ""
#endif

void
TFLApp::InitFLTK(int argc, char** argv)
{
	Einstein::Log::Init();
	Fl::scheme("gtk+");
	int i = 1;
	if (Fl::args(argc, argv, i, HandleArgument) < argc)
		Fl::error("Options are:\n --machine <uuid or name>\n" CONTROL_HELP " --log-level=<spec> or --log-level <spec>\n --log=<path>, --log <path>, or -l <path> (default: stderr)\n%s", Fl::help);
	Fl::get_system_colors();
	Fl::use_high_res_GL(1);
	Fl::visual(FL_RGB);
	Fl_Tooltip::size(12);
}

void
TFLApp::InitSettings()
{
	mFLSettings = new TFLSettingsUI();
#ifdef _WIN32
	mFLSettings->mSettingsPanel->icon((char*) LoadIcon(fl_display, MAKEINTRESOURCE(101)));
#endif
	mFLSettings->setAppPath(mProgramName);
	mFLSettings->loadPreferences();
	mFLSettings->revertDialog();
}

std::unique_ptr<TSoundManager>
TFLApp::InitSound()
{
#if HAVE_WAVEOUT
	return std::make_unique<TWaveSoundManager>();
#elif HAVE_PULSEAUDIO
	return std::make_unique<TPulseAudioSoundManager>();
#elif HAVE_COREAUDIO
	return std::make_unique<TCoreAudioSoundManager>();
#else
	return std::make_unique<TNullSoundManager>();
#endif
}

std::unique_ptr<TNetworkManager>
TFLApp::InitNetwork()
{
#if HAVE_SOCKETS
	return std::make_unique<TUsermodeNetwork>();
#else
	return std::make_unique<TNullNetworkManager>();
#endif
}

/**
 Initialize the application window and the screen driver.
 */
void
TFLApp::InitScreen()
{
	// The size in the Settings is the screen as it starts: 320 x 480 for a
	// MessagePad, 480 x 320 for an eMate. NewtonOS gets the portrait size and
	// a landscape orientation for a screen that is wider than high.
	int portraitWidth = mFLSettings->mMachine->screenWidth;
	int portraitHeight = mFLSettings->mMachine->screenHeight;
	bool startInLandscape = (portraitWidth > portraitHeight);
	if (startInLandscape)
		std::swap(portraitWidth, portraitHeight);

	// Start in the orientation that the user left this machine in, so the
	// window does not rotate while NewtonOS boots. A fresh eMate starts in
	// landscape, its normal orientation.
	TScreenManager::EOrientation orientation = TScreenManager::kOrientation_Default;
	if (startInLandscape || (mROMImage->GetROMId() == TROMImage::kEMate300ROM))
		orientation = TScreenManager::kOrientation_AppleRight;
	if ((mFLSettings->mMachine->mScreenOrientationROM == mROMImage->GetROMId())
		&& (mFLSettings->mMachine->mScreenOrientation >= TScreenManager::kOrientation_AppleTop)
		&& (mFLSettings->mMachine->mScreenOrientation <= TScreenManager::kOrientation_AppleLeft))
		orientation = (TScreenManager::EOrientation) mFLSettings->mMachine->mScreenOrientation;
	int screenWidth = portraitWidth;
	int screenHeight = portraitHeight;
	if (orientation & TScreenManager::kOrientation_LandscapeBit)
		std::swap(screenWidth, screenHeight);
	int windowWidth = (int) (screenWidth * (mFLSettings->mMachine->screenScale / 100.0));
	int windowHeight = (int) (screenHeight * (mFLSettings->mMachine->screenScale / 100.0));

	Fl_Group::current(nullptr);
	wAppWindow = CreateApplicationWindow(mFLSettings->mMachine->mAppWindowPosX,
		mFLSettings->mMachine->mAppWindowPosY);
	// Several machines may run at once: the window shows which one this is.
	wAppWindow->copy_label(mFLSettings->mMachine->GetName());

	// -- calculate the height of the screen
	int emulatorScreenY = 0;
	// will there be a menu bar?
	if (mFLSettings->mShowMenubar)
	{
		wMenubar->position(0, 0);
		emulatorScreenY += wMenubar->h();
		wMenubar->show();
	} else
	{
#ifdef __APPLE__
		wMenuItemEssentials->flags &= ~FL_MENU_DIVIDER;
		wMenuItemAbout->hide();
		mFLSettings->wSysMenubar = new Fl_Sys_Menu_Bar(0, 0, 1, 1);
		mFLSettings->wSysMenubar->window_menu_style(Fl_Sys_Menu_Bar::no_window_menu);
		mFLSettings->wSysMenubar->menu(wMenubar->menu());
		mFLSettings->wSysMenubar->about(wMenuItemAbout->callback(), wMenuItemAbout->user_data());
#endif
		wMenubar->hide();
	}
	// will there be a tool bar
	if (mFLSettings->mShowToolbar)
	{
		wToolbar->position(0, emulatorScreenY);
		emulatorScreenY += wToolbar->h();
		wToolbar->show();
	} else
	{
		wToolbar->hide();
	}

	// the eMate's Special Keys go under the screen
	int specialKeysHeight = 0;
	if (mFLSettings->mMachine->mShowSpecialKeys && (mROMImage->GetROMId() == TROMImage::kEMate300ROM))
		specialKeysHeight = TFLSpecialKeys::PreferredHeight(mFLSettings->mMachine->screenScale);

	wAppWindow->size(windowWidth, windowHeight + emulatorScreenY + specialKeysHeight);
	if (windowWidth > screenWidth)
		wAppWindow->size_range(screenWidth, screenHeight + emulatorScreenY + specialKeysHeight);
	wAppWindow->resizable(nullptr);
#ifdef _WIN32
	wAppWindow->icon((char*) LoadIcon(fl_display, MAKEINTRESOURCE(101)));
#endif
	wAppWindow->callback(close_cb, this);
	if (mFLSettings->mAllowFullscreen)
		wMenuItemFullscreen->activate();
	else
		wMenuItemFullscreen->deactivate();

	wAppWindow->begin();
	TFLScreenManager* flScreenManager = new TFLScreenManager(this, portraitWidth, portraitHeight, false, false, orientation);
	mNewtonScreen = flScreenManager->GetWidget();
	mScreenManager = flScreenManager;
	mNewtonScreen->resize(0, emulatorScreenY, windowWidth, windowHeight);
	if (specialKeysHeight)
		mSpecialKeys = new TFLSpecialKeys(0, emulatorScreenY + windowHeight, windowWidth, specialKeysHeight,
			this, mScreenManager);
	wAppWindow->end();

	if (mFLSettings->mAllowScreenResize)
		wAppWindow->resizable(mNewtonScreen);
	else
		wAppWindow->resizable(nullptr);
	StoreAppWindowSize();
}

void
TFLApp::InitSerialPorts()
{
	// The server address and port for the TCP client on the external port, now
	// or whenever the user switches to it later (Einstein Prefs only sends the
	// driver then).
	mEmulator->SerialPorts.SetTcpClientSettings(TSerialPorts::kExtr,
		mFLSettings->mMachine->mExtrTcpServer, mFLSettings->mMachine->mExtrTcpPort);

	// Basic initialization of all serial ports
	mEmulator->SerialPorts.Initialize((TSerialPorts::EDriverID) mFLSettings->mMachine->mExtrDriver,
		TSerialPorts::kNullDriver,
		TSerialPorts::kNullDriver,
		TSerialPorts::kNullDriver);

	// This is called from the emulator thread when an application on the emulated
	// Newton changes the serial port settings. Collect the new settings here and
	// store them in the preferences from the main thread.
	mEmulator->SerialPorts.PortChangedCallback([this](int serPort) -> void {
		if (serPort != TSerialPorts::kExtr)
			return;
		TSerialPortDriver* extr = mEmulator->SerialPorts.GetDriverFor(TSerialPorts::kExtr);
		if (!extr)
			return;
		struct SerialSettings {
			int driver;
			char* tcpServer;
			int tcpPort;
		};
		auto* s = new SerialSettings { (int) extr->GetID(), nullptr, 0 };
		if (extr->GetID() == TSerialPorts::kTcpClientDriver)
		{
			TSerialPortDriverTcpClient* tcp = (TSerialPortDriverTcpClient*) extr;
			s->tcpServer = tcp->GetServerAddressDup();
			s->tcpPort = tcp->GetServerPort();
		}
		Fl::awake([](void* data) {
			auto* s = (SerialSettings*) data;
			TFLSettings* settings = gApp->GetSettings();
			settings->mMachine->mExtrDriver = s->driver;
			if (s->tcpServer)
			{
				// keep the last TCP settings if another driver was selected
				settings->mMachine->SetExtrTcpServer(s->tcpServer);
				settings->mMachine->mExtrTcpPort = s->tcpPort;
				::free(s->tcpServer);
			}
			settings->SaveRunningMachine();
			delete s;
		},
			s);
	});

	// Add default host driver types for the standard four serial port locations.
	// These settings will be used in case no dedicated other settings are used during
	// driver instantiation.
	mEmulator->SerialPorts.SetHostPortSettings('extr',
		{ TSerialPorts::kPtyDriver, std::string("/tmp/einstein-extr.pty") });
	mEmulator->SerialPorts.SetHostPortSettings('mdem',
		{ TSerialPorts::kPtyDriver, std::string("/tmp/einstein-mdem.pty") });
	mEmulator->SerialPorts.SetHostPortSettings('infr',
		{ TSerialPorts::kPtyDriver, std::string("/tmp/einstein-infr.pty") });
	mEmulator->SerialPorts.SetHostPortSettings('tblt',
		{ TSerialPorts::kPtyDriver, std::string("/tmp/einstein-tblt.pty") });
}

void
TFLApp::MountPCCardsKeptInSlot()
{
	for (int slot = 0; slot < 2; slot++)
	{
		// A slot may already hold the card from the fast start state.
		TPCMCIAController* controller = mEmulator->GetMemory()->GetPCMCIAController(slot);
		if (controller && controller->CurrentCard())
			continue;
		int card = mFLSettings->GetCardKeptInSlot(slot);
		if (card != -1)
			UserActionPCCard(slot, card);
	}
}

/**
 Return the path of the fast start file, in the machine's folder.
 */
static std::string
FastStartFilePath()
{
	return MachineFilePath("FastStart.state");
}

/**
 Return a time in seconds, for measuring how long something takes.
 */
static double
SecondsNow()
{
	return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

/**
 Find the card in the card list that matches a card from a state file.

 The network card is found by its kind, all others by their image file.

 \return the index into the card list, or -1 if the card is not in the list
 */
long
TFLApp::FindCardForState(KUInt32 inTag, const std::string& inImagePath)
{
	for (size_t i = 0; i < mFLSettings->mCardList.size(); i++)
	{
		TFLPCCardSettings* card = mFLSettings->mCardList[i];
		if (inTag == 'ne2k')
		{
			if (card->GetType() == TFLPCCardSettings::CardType::kNetwork)
				return (long) i;
		} else if (card->GetImagePath() && inImagePath == card->GetImagePath())
		{
			return (long) i;
		}
	}
	return -1;
}

/**
 Continue where Einstein was quit.

 If there is a fast start file, insert the cards that were inserted when it was
 saved, then load it. It is only loaded if nothing changed since (ROM, flash,
 cards). The file is deleted either way, so an unforeseen error can't cause the
 same failing start over and over.

 This must be called before the emulator thread starts.
 */
TFLApp::EFastStart
TFLApp::LoadFastStartState()
{
	std::string path = FastStartFilePath();
	if (!TFileStream::Exists(path.c_str()))
		return kFastStartNone;
	if (!mFLSettings->mMachine->mFastStart)
	{
		(void) ::remove(path.c_str());
		return kFastStartNone;
	}

	std::vector<TEmulator::SStateCard> cards;
	if (!TEmulator::ReadStateCards(path.c_str(), cards))
	{
		K_LOG_WARN(Einstein::Log::App, "Fast start: %s is damaged or from another Einstein version.", path.c_str());
		(void) ::remove(path.c_str());
		return kFastStartNone;
	}

	// Insert the same cards as when the state was saved. If the state does not
	// match after all, they stay inserted and NewtonOS mounts them on boot.
	for (size_t slot = 0; slot < cards.size(); slot++)
	{
		if (cards[slot].fTag == 0)
			continue;
		long index = FindCardForState(cards[slot].fTag, cards[slot].fImagePath);
		if (index == -1)
			K_LOG_WARN(Einstein::Log::App, "Fast start: the card %s is not in the card list.", cards[slot].fImagePath.c_str());
		else
			UserActionPCCard((int) slot, index);
	}

	bool loaded = mEmulator->LoadState(path.c_str());
	(void) ::remove(path.c_str());
	if (loaded)
	{
		K_LOG_INFO(Einstein::Log::App, "Fast start: continuing where Einstein was quit.");
		return kFastStartLoaded;
	}

	// Start over as after a normal launch, in case part of the state was
	// loaded before an error.
	K_LOG_INFO(Einstein::Log::App, "Fast start: the saved state was not loaded, booting normally.");
	mEmulator->GetMemory()->ClearRAM();
	mEmulator->ResetState();
	return kFastStartFailed;
}

/**
 Start letting the Newton fall asleep before quitting.

 Like pressing the power button. A Newton saves the entries that are open in
 apps when it goes to sleep; quitting while it is awake would lose them.
 SaveFastStartStateTimer() then waits for the Newton to fall asleep. With Fast
 start on, it stops the emulator and saves the state for the next start. Then
 it calls QuitNow(). If the Newton does not fall asleep in time (an open
 dialog, a hang), Einstein quits anyway and no state is saved, so the next
 start is a normal boot. An old fast start file is always deleted first.

 \return false if the Newton can't fall asleep (the emulator is halted), and
	the caller should quit now.
 */
bool
TFLApp::StartSavingFastStartState()
{
	(void) ::remove(FastStartFilePath().c_str());
	if (!mEmulator || !mMonitor || mMonitor->IsHalted())
		return false;

	fl_cursor(FL_CURSOR_WAIT);
	if (mPlatformManager->IsPowerOn())
		mPlatformManager->SendPowerSwitchEvent();
	mFastStartSave = EFastStartSave::kWaitForSleep;
	mFastStartSaveStepStart = SecondsNow();
	Fl::add_timeout(0.05, SaveFastStartStateTimer, this);
	return true;
}

/**
 Timer callback while the fast start file is being saved, see
 StartSavingFastStartState().
 */
void
TFLApp::SaveFastStartStateTimer(void* inData)
{
	TFLApp* app = (TFLApp*) inData;
	double elapsed = SecondsNow() - app->mFastStartSaveStepStart;
	bool done = false;

	switch (app->mFastStartSave)
	{
		case EFastStartSave::kWaitForSleep:
			if (!app->mPlatformManager->IsPowerOn())
			{
				if (app->mFLSettings->mMachine->mFastStart)
				{
					// The Newton is asleep. Let the monitor thread save it.
					app->mFastStartSave = EFastStartSave::kSave;
					app->mFastStartSaveStepStart = SecondsNow();
				} else
				{
					done = true;
				}
			} else if (elapsed > 10.0)
			{
				K_LOG_WARN(Einstein::Log::App, "Quit: the Newton did not fall asleep, quitting anyway.");
				done = true;
			}
			break;
		case EFastStartSave::kSave:
			// The monitor thread stops the emulator, saves, and stays halted,
			// so nothing changes after the save. It may still be busy for a
			// moment, so try again.
			if (app->mMonitor->RequestSaveState(FastStartFilePath().c_str(), true, true))
			{
				app->mFastStartSave = EFastStartSave::kWaitForSave;
				app->mFastStartSaveStepStart = SecondsNow();
			} else if (elapsed > 5.0)
			{
				K_LOG_WARN(Einstein::Log::App, "Fast start: the monitor is busy, no state saved.");
				done = true;
			}
			break;
		case EFastStartSave::kWaitForSave:
			if (app->mMonitor->IsHalted() && !app->mMonitor->IsStateRequestPending())
			{
				if (!TFileStream::Exists(FastStartFilePath().c_str()))
					K_LOG_WARN(Einstein::Log::App, "Fast start: could not save the state.");
				done = true;
			} else if (elapsed > 10.0)
			{
				K_LOG_WARN(Einstein::Log::App, "Fast start: saving did not finish, quitting anyway.");
				done = true;
			}
			break;
		case EFastStartSave::kIdle:
			done = true;
			break;
	}

	if (done)
	{
		fl_cursor(FL_CURSOR_DEFAULT);
		app->mFastStartSave = EFastStartSave::kIdle;
		// On macOS, timers fire inside the event wait, and Fl::wait() does
		// not return for them. Closing the windows from here would leave
		// Fl::run() waiting. An awake callback ends the wait.
		Fl::awake([](void* inApp) { ((TFLApp*) inApp)->QuitOrCloseNow(); }, app);
	} else
	{
		Fl::repeat_timeout(0.05, SaveFastStartStateTimer, inData);
	}
}

void
TFLApp::InitMonitor(const char* theROMImagePath)
{
	mMonitorLog = new TBufferLog();

	char theSymbolListOrMonitorRcPath[FL_PATH_MAX + 1];
	strncpy(theSymbolListOrMonitorRcPath, theROMImagePath, FL_PATH_MAX);
	fl_filename_setext(theSymbolListOrMonitorRcPath, FL_PATH_MAX, ".symbols");
	mSymbolList = new TSymbolList(theSymbolListOrMonitorRcPath);

	fl_filename_setext(theSymbolListOrMonitorRcPath, FL_PATH_MAX, ".monitorrc");
	TFLMonitor* theMonitor = new TFLMonitor(mMonitorLog, mEmulator, mSymbolList, theSymbolListOrMonitorRcPath);
	theMonitor->SetWindowTitle(std::string("Einstein Monitor \xE2\x80\x93 ") + mFLSettings->mMachine->GetName());
	mMonitor = theMonitor;

	K_LOG_INFO(Einstein::Log::App, "Booting... (Monitor enabled)");
}

/**
 Launch the emulator or monitor thread.
 */
void
TFLApp::EmulatorThreadEntry()
{
	if (mMonitor)
	{
		// mMonitor->RunOnStartup(mFLSettings->mBreakAtROMBoot == 0);
		mMonitor->Run();
	} else
	{
		mEmulator->Run();
	}
	// wake up the FLTK mainloop and have it call GUI Quit, unless the
	// emulator ended because the user chose Close.
	Fl::awake([](void*) {
		if (!gApp->mEmulationEnded)
			gApp->UserActionQuit();
	});
}

/**
 Create the appropriate screen manager for this platform.

 In FLTK world, that would always be the FLTK Screen driver.

 \todo do we have to do any fullscreen management here? RaspberryPI? Linux tablets? Pen PCs?
 */
void
TFLApp::CreateScreenManager(
	const char* inClass,
	int inPortraitWidth,
	int inPortraitHeight,
	bool inFullScreen)
{
	if (::strcmp(inClass, "FL") == 0)
	{
		bool screenIsLandscape = true;

		KUInt32 theWidth;
		KUInt32 theHeight;

#if 0
        if (inFullScreen)
        {
            KUInt32 theScreenWidth;
            KUInt32 theScreenHeight;
            TFLScreenManager::GetScreenSize(&theScreenWidth, &theScreenHeight);
            if (theScreenWidth >= theScreenHeight)
            {
                screenIsLandscape = true;
                theWidth = inPortraitHeight;
                theHeight = inPortraitWidth;
            } else {
                screenIsLandscape = false;
                theWidth = inPortraitWidth;
                theHeight = inPortraitHeight;
            }
        } else {
            theWidth = inPortraitWidth;
            theHeight = inPortraitHeight;
        }
#else
		theWidth = inPortraitWidth;
		theHeight = inPortraitHeight;
#endif

		mScreenManager = new TFLScreenManager(this,
			theWidth,
			theHeight,
			inFullScreen,
			screenIsLandscape);
	} else
	{
		(void) ::fprintf(stderr, "Unknown screen manager class %s\n", inClass);
		::exit(1);
	}
}

/**
 User closed the emulator window (the close button on the window decoration).
 That is the same as Close in the File menu.
 */
void
TFLApp::close_cb(Fl_Widget*, void*)
{
	gApp->UserActionClose();
}

/**
 Store the current size of the app window in mWindowed... .
 */
void
TFLApp::StoreAppWindowSize()
{
	mWindowedX = wAppWindow->x();
	mWindowedY = wAppWindow->y();
	mWindowedWidth = wAppWindow->w();
	mWindowedHeight = wAppWindow->h();
}

/**
 Run Stuff after NewtonOS booted or wakes up from sleep.
 */
void
TFLApp::DeferredOnPowerRestored()
{
}

#include "Emulator/JIT/Generic/TJITGenericROMPatch.h"
#include "Emulator/JIT/Generic/TJITGeneric_Macros.h"

/*
 This outputs an error code which should be translated into clear text and written to the Toolkit and log.
 GetRoot():Notify(6, GetRoot():TranslateToOverview(-8005), GetRoot():TranslateToMessage(-8005));
 */
T_ROM_INJECTION(0x00146938, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "Log Exception")
{
	KSInt32 ex = (KSInt32) ioCPU->GetRegister(0);
	K_LOG_ERROR(Einstein::Log::App, "Exception %d", ex);
	if (gToolkit)
		gToolkit->printErrNo(ex);
	return ioUnit;
}

/**
 * Copy NewtonOS clipboard data to the system clipboard.
 *
 * If the user copies data to the clipboard, Einstein will extract all text it can find
 * and post it to the host system clipboard, so it can be pasted into other apps.
 */
// NS: Get/SetClipboard, FGet/SetClipboard, AddClipboard__9TRootViewFRC6RefVarT1, GetClipboard__9TRootViewFv, class TClipboard
// gRootView (0x0C101934) 000A56DC 000A7A34
// TView::FindDropView(TDragInfo const &, TPoint const &) is just a 'return' instruction. Drived functions in ListView and EditView are implemented.
// TView::Drop(RefVar const &, RefVar const &, TPoint *)
// There is a newtonscript function "ViewDropScript"

// "Paste" : GetView('viewfrontmost)...

// GetClipboard__9TRootViewFv:         @ 0x001B58BC: TRootView::GetClipboard(void)
//  is called, whenever we want to get the clipboard data
// If Cmd-P is pressed, called from DoEditCommand__5TViewFl (arg=2 or 3) (009EA00), "FClipboardCommand(arg)"
T_ROM_INJECTION(0x001B37FC, 0x001B5CD4, 0x001A1660, kROMPatchVoid, "AddClipboard__9TRootViewFRC6RefVarT1")
{
	//    KPrintf("AddClipboard__9TRootViewFRC6RefVarT1\n");
	// TRootView::AddClipboard(RefVar const &, RefVar const &): 0x01ABEF3C
	// r0 is a pointer to TRootView
	// r1 is the clipboard data
	// r2 ...
	TNewt::RefArg a = TNewt::RefVar::FromPtr(ioCPU->GetRegister(1));

	NewtRef data = TNewt::GetFrameSlot(a, TNewt::MakeSymbol("data"));
	//    TNewt::PrintRef(data, 8);
	if (!TNewt::RefIsArray(data))
		return ioUnit; // expected an array
	int nData = (int) TNewt::RefArrayGetNumSlots(data);

	std::string clipboardText = "";
	bool firstText = true;
	for (int i = 0; i < nData; i++)
	{
		NewtRef dataSet = TNewt::RefArrayGetSlot(data, i);
		//        TNewt::PrintRef(dataSet, 8);
		if (!TNewt::RefIsArray(dataSet))
			continue;
		int nDataSet = (int) TNewt::RefArrayGetNumSlots(dataSet);
		for (int j = 0; j < nDataSet; j++)
		{
			NewtRef textRec = TNewt::RefArrayGetSlot(dataSet, j);
			//            TNewt::PrintRef(textRec, 8);
			if (!TNewt::RefIsFrame(textRec))
				continue;
			NewtRef textRef = TNewt::GetFrameSlot(textRec, TNewt::MakeSymbol("text"));
			//            TNewt::PrintRef(textRef, 8);
			if (TNewt::RefIsString(textRef))
			{
				int textLen = TNewt::RefStringLength(textRef);
				char* text = (char*) malloc(textLen + 1);
				TNewt::RefToString(textRef, text, textLen);
				if (firstText)
					firstText = false;
				else
					clipboardText.append("\n");
				clipboardText.append(text);
				free(text);
				break;
			}
		}
	}
	const char* cstring = clipboardText.c_str();
	Fl::copy(cstring, (int) strlen(cstring), 1);
	return ioUnit;
}

#if 0
/*
 The basic idea below is to trace all messages that are ent to view, and in
 what order they are sent. Note however that there are many ways to sent a
 message to a view, and if the receiver does not define the message, it
 is not sent at all (see: FindImplementor, FindProtoImplementor, etc.).
 See: RunCacheScript__5TViewFlRC6RefVarUcPUc to make it more confusing.

 Also, some messages are sent to the package frame directly, like
 InstallScript, DeletionScript, DoNotInstallScript, RemoveScript
 (devInstallScript, devRemoveScript)

 Open:
 ViewSetupFormScript, ViewSetupChildrenScript, ViewSetupDoneScript,
 ViewShowScript, ViewDrawScript

 viewCObject is created NIL, later filled with the C++ pointer of the GUI element

 Show:
 ViewShowScript

 Dirty:
 viewDrawScript?

 SyncView, SetValue:
 ViewSetupFormScript, ViewChangedScript

 Hide:
 ViewHideScript

 Close:
 ViewHideScript, ViewQuitScript

 And many more, not all of them ending in Script:
 ReorientToScreen

 */
T_ROM_INJECTION(0x002F1660, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "DoProtoMessage")
{
  TNewt::RefArg rcvr = TNewt::RefVar::FromPtr(ioCPU->GetRegister(0));
  TNewt::RefArg msg = TNewt::RefVar::FromPtr(ioCPU->GetRegister(1));
  TNewt::RefArg args = TNewt::RefVar::FromPtr(ioCPU->GetRegister(2));
  (void)rcvr;
  (void)msg;
  (void)args;

  NewtRef rcvr_name = TNewt::GetFrameSlot(rcvr, TNewt::MakeSymbol("_debug"));
  if (TNewt::RefIsString(rcvr_name)) {
    printf("---- DoProtoMessage: ");
    TNewt::PrintRef(rcvr_name, 1);
    TNewt::PrintRef(msg.Ref(), 1);
    //TNewt::PrintRef(args.Ref(), 1);
    return ioUnit;
  }

  NewtRef rcvr_proto = TNewt::GetFrameSlot(rcvr, TNewt::MakeSymbol("_proto"));
  if (TNewt::RefIsFrame(rcvr_proto)) {
    NewtRef rcvr_name = TNewt::GetFrameSlot(rcvr_proto, TNewt::MakeSymbol("_debug"));
    if (TNewt::RefIsString(rcvr_name)) {
      printf("---- DoProtoMessage(_proto): ");
      TNewt::PrintRef(rcvr_name, 1);
      TNewt::PrintRef(msg.Ref(), 1);
      //TNewt::PrintRef(args.Ref(), 1);
      return ioUnit;
    }
  }
  printf("---- DoProtoMessage: ");
  TNewt::PrintRef(msg.Ref(), 1);
  return ioUnit;
}

T_ROM_INJECTION(0x002F1A48, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "DoProtoMessageIfDefined")
{
  printf("-------- DoProtoMessageIfDefined\n");
  TNewt::RefArg rcvr = TNewt::RefVar::FromPtr(ioCPU->GetRegister(0));
  TNewt::RefArg msg = TNewt::RefVar::FromPtr(ioCPU->GetRegister(1));
  TNewt::RefArg args = TNewt::RefVar::FromPtr(ioCPU->GetRegister(2));
  (void)rcvr;
  (void)msg;
  (void)args;
  return ioUnit;
}
#endif

static void
clip_callback(int source, void* data)
{
	(void) data;
	if (source == 1)
	{
		K_LOG_DEBUG(Einstein::Log::App, "Clipboard: \"%s\"", (char*) data);
	}
}

static void
draw_ramp(int x, int y, int w, int h, Fl_Color c)
{
	int h1 = (h < 100) ? h : 100;
	for (int i = y; i < y + h1; i++)
	{
		fl_color(fl_color_average(FL_BACKGROUND_COLOR, c, ((i - y) / 100.0)));
		fl_xyline(x, i, x + w);
	}
	if (h >= 100)
	{
		fl_rectf(x, y + 100, w, h - 100, FL_BACKGROUND_COLOR);
	}
}

static void
tabs_box(int x, int y, int w, int h, Fl_Color c)
{
	const int barHgt = 1;
	fl_rectf(x, y, w, barHgt, fl_color_average(FL_FOREGROUND_COLOR, c, 0.5));
	fl_rectf(x, y + barHgt, w, h - barHgt, c);
}

static const char*
tfl_file_chooser(const char* message, const char* pat, const char* fname, FileChooser type)
{
	static char tfl_file_chooser_filename[FL_PATH_MAX + 1];
	char name[FL_PATH_MAX + 1];
	name[0] = 0;
	char fdir[FL_PATH_MAX + 1];
	fdir[0] = 0;

	if (fname && *fname)
	{
		const char* n = fl_filename_name(fname);
		if (n)
		{
			int len = (int) (n - fname);
			strcpy(name, n);
			strncpy(fdir, fname, len);
			fdir[len] = 0;
		} else
		{
			strcpy(name, fname);
		}
	}

	Fl_Native_File_Chooser fnfc;
	fnfc.title(message);
	switch (type)
	{
		case FileChooser::SaveFile:
			fnfc.type(Fl_Native_File_Chooser::BROWSE_SAVE_FILE);
			fnfc.options(Fl_Native_File_Chooser::NEW_FOLDER | Fl_Native_File_Chooser::USE_FILTER_EXT);
			break;
		case FileChooser::OpenFile:
			fnfc.type(Fl_Native_File_Chooser::BROWSE_FILE);
			fnfc.options(Fl_Native_File_Chooser::USE_FILTER_EXT);
			break;
		case FileChooser::ChooseDirectory:
			fnfc.type(Fl_Native_File_Chooser::BROWSE_DIRECTORY);
			fnfc.options(Fl_Native_File_Chooser::USE_FILTER_EXT);
			break;
	}
	fnfc.filter(pat);
	fnfc.directory(fdir);
	fnfc.preset_file(name);
	switch (fnfc.show())
	{
		case -1:
			return nullptr; // Error text is in fnfc.errmsg()
		case 1:
			return nullptr; // user canceled
	}
	if (fnfc.filename())
	{
		strcpy(tfl_file_chooser_filename, fnfc.filename());
		return tfl_file_chooser_filename;
	} else
	{
		return nullptr;
	}
}

const char*
TFLApp::ChooseExistingFile(const char* message, const char* pat, const char* fname)
{
	return tfl_file_chooser(message, pat, fname, FileChooser::OpenFile);
}

const char*
TFLApp::ChooseExistingDirectory(const char* message, const char* pat, const char* fname)
{
	return tfl_file_chooser(message, pat, fname, FileChooser::ChooseDirectory);
}

const char*
TFLApp::ChooseNewFile(const char* message, const char* pat, const char* fname)
{
	return tfl_file_chooser(message, pat, fname, FileChooser::SaveFile);
}

/**
 This is the first function that is called on all platforms.

 We use some static initialization throughout the code that will be called before this function
 is ever reached. Also, different platforms have different entry points (MS Windows for example calls
 WinMain() first). FLTK makes sure that main() is called soon after.
 */
int
main(int argc, char** argv)
{
	if (Fl::abi_check(FL_ABI_VERSION) == 0)
	{
		fl_alert("Warning: FLTK ABI versions don't match:\n%d", FL_ABI_VERSION);
	}
	Fl::add_clipboard_notify(clip_callback);
	Fl::set_boxtype(FL_FREE_BOXTYPE, draw_ramp, 0, 0, 0, 0);
	Fl::set_boxtype((Fl_Boxtype) (FL_FREE_BOXTYPE + 1), draw_ramp, 0, 0, 0, 0);
	Fl::set_boxtype((Fl_Boxtype) (FL_FREE_BOXTYPE + 2), tabs_box, 0, 2, 0, 0);
	Fl::set_boxtype((Fl_Boxtype) (FL_FREE_BOXTYPE + 3), tabs_box, 0, 2, 0, 0);
	fl_register_images();

	gApp = new TFLApp();
	gApp->Run(argc, argv);
	return 0;
}

// ======================================================================= //
// We build our computer (systems) the way we build our cities: over time,
// without a plan, on top of ruins.
//   -- Ellen Ullman
// ======================================================================= //
