// ==============================
// File:			TCLIApp.cp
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

#include <K/Defines/KDefinitions.h>
#include "TCLIApp.h"
#include "TRemoteControl.h"

// ANSI C & POSIX
#include <Emulator/Serial/TSerialPortDriverTcpClient.h>
#include <algorithm>
#include <chrono>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <sys/types.h>
#include <termios.h>
#include <thread>
#include <unistd.h>

// Einstein
#include "Emulator/EinsteinConfig.h"
#include "Emulator/ROM/TAIFROMImageWithREXes.h"
#include "Emulator/ROM/TFlatROMImageWithREX.h"
#include "Emulator/ROM/TROMImage.h"
#if HAVE_COREAUDIO
#include "Emulator/Sound/TCoreAudioSoundManager.h"
#endif
#if HAVE_PULSEAUDIO
#include "Emulator/Sound/TPulseAudioSoundManager.h"
#endif
#include "Emulator/TEmulator.h"
#include "Emulator/JIT/Generic/TJITGenericROMPatch.h"
#include "Emulator/TInterruptManager.h"
#include "Emulator/TMemory.h"
#include "Monitor/TMonitor.h"
#include "Monitor/TSymbolList.h"
#include "Emulator/Log/EinsteinLog.h"
#include "Emulator/Log/TBufferLog.h"
#include "Emulator/Log/TLog.h"
#include "Emulator/Network/TNetworkManager.h"
#include "Emulator/Platform/TPlatformManager.h"
#include "Emulator/Screen/TNullScreenManager.h"
#include "Emulator/Screen/TScreenManager.h"
#include "Emulator/Sound/TNullSoundManager.h"

// -------------------------------------------------------------------------- //
// Constantes & Signal Handling
// -------------------------------------------------------------------------- //

static int sSignalPipe[2] = { -1, -1 };

static void
HandleTerminationSignal(int)
{
	if (sSignalPipe[1] >= 0)
	{
		char sig = 'S';
		ssize_t ignored = ::write(sSignalPipe[1], &sig, 1);
		(void) ignored;
	}
}

// -------------------------------------------------------------------------- //
//  * TCLIApp( void )
// -------------------------------------------------------------------------- //
TCLIApp::TCLIApp(void) :
		mProgramName(nullptr),
		mROMImage(nullptr),
		mEmulator(nullptr),
		mScreenManager(nullptr),
		mPlatformManager(),
		mLog(nullptr),
		mMonitor(nullptr),
		mSymbolList(nullptr),
		mQuit(false)
{
	if (::pipe(mCmdPipe) != 0)
	{
		mCmdPipe[0] = -1;
		mCmdPipe[1] = -1;
	}
}

// -------------------------------------------------------------------------- //
//  * ~TCLIApp( void )
// -------------------------------------------------------------------------- //
TCLIApp::~TCLIApp(void)
{
	// it uses the emulator and the screen manager
	mRemote.reset();
	if (mCmdPipe[0] >= 0)
	{
		::close(mCmdPipe[0]);
	}
	if (mCmdPipe[1] >= 0)
	{
		::close(mCmdPipe[1]);
	}
	if (mEmulator)
	{
		delete mEmulator;
	}
	if (mScreenManager)
	{
		delete mScreenManager;
	}
	if (mMonitor)
	{
		delete mMonitor;
	}
	if (mLog)
	{
		delete mLog;
	}
	if (mROMImage)
	{
		delete mROMImage;
	}
	if (mSymbolList)
	{
		delete mSymbolList;
	}
}

// -------------------------------------------------------------------------- //
// Run( int, char** )
// -------------------------------------------------------------------------- //
void
TCLIApp::Run(int argc, char* argv[])
{
	mProgramName = argv[0];
	Einstein::Log::Init();

	const char* defaultMachineString = "717006";
	const char* theMachineString = nullptr;
	const char* theRestoreFile = nullptr;
	bool useOriginalTimeBase = false;
	const char* theSoundManagerClass = nullptr;
	const char* theScreenManagerClass = nullptr;
	const char* theDataPath = ::getenv("EINSTEIN_HOME");
	const char* theSerialPortDriver = "tcp"; // default settings,
	int portraitWidth = TScreenManager::kDefaultPortraitWidth;
	int portraitHeight = TScreenManager::kDefaultPortraitHeight;
	int ramSize = 0x40;
	bool useAIFROMFile = false; // Default is to use flat rom format.
	bool faceless = false; // Default is to run with an interactive console.
	bool useMonitor = false; // Default is to not have a monitor.
	int indexArgs = 1;
	if (argc < 2 && theDataPath == NULL)
	{
		SyntaxError();
	}
	if (theDataPath == NULL)
		theDataPath = argv[argc - 1];

	while (indexArgs < argc)
	{
		// TODO: add code for network manager
		if ((::strcmp(argv[indexArgs], "--help") == 0)
			|| (::strcmp(argv[indexArgs], "-h") == 0))
		{
			Help();
		} else if ((::strcmp(argv[indexArgs], "--version") == 0)
			|| (::strcmp(argv[indexArgs], "-v") == 0))
		{
			Version();
		} else if (::strcmp(argv[indexArgs], "-a") == 0)
		{
			indexArgs++;
			if ((indexArgs == argc - 1) || (mSoundManager != nullptr))
			{
				SyntaxError(argv[indexArgs - 1]);
			}

			theSoundManagerClass = argv[indexArgs];
		} else if (::strncmp(argv[indexArgs], "--audio=", 8) == 0)
		{
			if (mSoundManager != nullptr)
			{
				SyntaxError(argv[indexArgs]);
			}

			theSoundManagerClass = &argv[indexArgs][8];
		} else if (::strcmp(argv[indexArgs], "-s") == 0)
		{
			indexArgs++;
			if ((indexArgs == argc - 1) || (mScreenManager != nullptr))
			{
				SyntaxError(argv[indexArgs - 1]);
			}

			theScreenManagerClass = argv[indexArgs];
		} else if (::strncmp(argv[indexArgs], "--screen=", 9) == 0)
		{
			if (mScreenManager != nullptr)
			{
				SyntaxError(argv[indexArgs]);
			}

			theScreenManagerClass = &argv[indexArgs][9];
		} else if (int logConsumed = Einstein::Log::HandleArg(argc, argv, indexArgs); logConsumed != 0)
		{
			if (logConsumed < 0)
			{
				SyntaxError(argv[indexArgs]);
			}
			indexArgs += logConsumed - 1;
		} else if (::strcmp(argv[indexArgs], "--monitor") == 0)
		{
			if (mLog)
			{
				(void) ::printf("A log already exists (--monitor & --log are exclusive)\n");
				::exit(1);
			}
			Einstein::Log::DisableConsoleSink();
			mLog = new TBufferLog();
			useMonitor = true;
		} else if (::strcmp(argv[indexArgs], "-r") == 0)
		{
			indexArgs++;
			if ((indexArgs == argc - 1) || (theRestoreFile != nullptr))
			{
				SyntaxError(argv[indexArgs - 1]);
			}

			theRestoreFile = argv[indexArgs];
		} else if (::strncmp(argv[indexArgs], "--clock=", 8) == 0)
		{
			// --clock=YYYY-MM-DD: the Newton's clock starts at noon on that date
			const char* date = &argv[indexArgs][8];
			int year, month, day, length = 0;
			// NewtonScript seconds can't represent earlier dates, and the
			// RTC overflows in February 2040.
			if (::sscanf(date, "%d-%d-%d%n", &year, &month, &day, &length) != 3
				|| date[length] != 0 || year < 1977 || year > 2039)
			{
				SyntaxError(argv[indexArgs]);
			}
			struct tm when = {};
			when.tm_year = year - 1900;
			when.tm_mon = month - 1;
			when.tm_mday = day;
			when.tm_hour = 12;
			when.tm_isdst = -1;
			time_t noon = ::mktime(&when);
			// mktime() turns February 30 into March 1 or 2
			if (when.tm_year != year - 1900 || when.tm_mon != month - 1 || when.tm_mday != day)
			{
				SyntaxError(argv[indexArgs]);
			}
			TInterruptManager::SetHostClockShift((long) (noon - ::time(nullptr)));
			// The 2024 time base starts at the end of 2006, the original one
			// ends in January 2010.
			useOriginalTimeBase = (year < 2008);
		} else if (::strncmp(argv[indexArgs], "--restore=", 10) == 0)
		{
			if (theRestoreFile != nullptr)
			{
				SyntaxError(argv[indexArgs]);
			}

			theRestoreFile = &argv[indexArgs][10];
		} else if (::strcmp(argv[indexArgs], "-m") == 0)
		{
			indexArgs++;
			if ((indexArgs == argc - 1) || (theMachineString != nullptr))
			{
				SyntaxError(argv[indexArgs - 1]);
			}

			theMachineString = argv[indexArgs];
		} else if (::strncmp(argv[indexArgs], "--machine=", 10) == 0)
		{
			if (theMachineString != nullptr)
			{
				SyntaxError(argv[indexArgs]);
			}

			theMachineString = &argv[indexArgs][10];
		} else if (::sscanf(argv[indexArgs], "--width=%i", &portraitWidth) == 1)
		{
			if (portraitWidth < (int) TScreenManager::kDefaultPortraitWidth)
			{
				(void) ::fprintf(
					stderr,
					"Warning, width is smaller than original (%i)\n",
					(int) TScreenManager::kDefaultPortraitWidth);
			}
		} else if (::sscanf(argv[indexArgs], "--height=%i", &portraitHeight) == 1)
		{
			if (portraitHeight < (int) TScreenManager::kDefaultPortraitHeight)
			{
				(void) ::fprintf(
					stderr,
					"Warning, height is smaller than original (%i)\n",
					(int) TScreenManager::kDefaultPortraitHeight);
			}
		} else if (::sscanf(argv[indexArgs], "--ram=%i", &ramSize) == 1)
		{
			if ((ramSize < 1) || (ramSize > 0x100))
			{
				(void) ::fprintf(
					stderr,
					"Ram size must be between 1 and 255 (for now, because only "
					"first bank is handled)\nI'll boot with 4 MB (64).\n");
				ramSize = 0x40;
			}
		} else if (::strncmp(argv[indexArgs], "--serial=tcp:", 13) == 0)
		{
			theSerialPortDriver = argv[indexArgs] + 9;
		} else if (::strcmp(argv[indexArgs], "--serial=tcp") == 0)
		{
			theSerialPortDriver = argv[indexArgs] + 9;
		} else if (::strcmp(argv[indexArgs], "--serial=null") == 0)
		{
			theSerialPortDriver = nullptr; // no string sets null driver
		} else if (::strcmp(argv[indexArgs], "--aif") == 0)
		{
			useAIFROMFile = true;
		} else if (::strcmp(argv[indexArgs], "--faceless") == 0)
		{
			faceless = true;
		} else if ((::strcmp(argv[indexArgs], "--help") == 0)
			|| (::strcmp(argv[indexArgs], "-h") == 0))
		{
			Help();
		} else if ((::strcmp(argv[indexArgs], "--version") == 0)
			|| (::strcmp(argv[indexArgs], "-v") == 0))
		{
			Version();
		}

		indexArgs++;
	}

	if (faceless && useMonitor)
	{
		(void) ::printf("--monitor and --faceless are exclusive.\n");
		::exit(0);
	}

	if (portraitHeight < portraitWidth)
	{
		(void) ::fprintf(
			stderr,
			"Warning, (portrait) height (%i) is smaller than width (%i). Boot screen won't be displayed properly\n",
			portraitHeight,
			portraitWidth);
	}

	(void) ::printf("Welcome to Einstein console.\n");
	(void) ::printf("This is %s.\n", VERSION_STRING);
	if (theSoundManagerClass == nullptr)
	{
#if HAVE_COREAUDIO
		mSoundManager = std::make_unique<TCoreAudioSoundManager>();
#else
		mSoundManager = std::make_unique<TNullSoundManager>();
#endif
	} else
	{
		CreateSoundManager(theSoundManagerClass);
	}
	if (theScreenManagerClass == nullptr)
	{
		CreateScreenManager("null", portraitWidth, portraitHeight);
	} else
	{
		CreateScreenManager(theScreenManagerClass, portraitWidth, portraitHeight);
	}
	if (theMachineString == nullptr)
	{
		theMachineString = defaultMachineString;
	}
	char theROMImagePath[512];
	char theREX1Path[512];
	char theFlashPath[512];
	(void) ::snprintf(theREX1Path, 512, "%s/Einstein.rex", theDataPath);
	(void) ::snprintf(theFlashPath, 512, "%s/flash", theDataPath);

	if (useAIFROMFile)
	{
		char theREX0Path[512];
		(void) ::snprintf(theREX0Path, 512, "%s/%s.rex", theDataPath, theMachineString);
		(void) ::snprintf(theROMImagePath, 512, "%s/%s.aif", theDataPath, theMachineString);
		mROMImage = new TAIFROMImageWithREXes(
			theROMImagePath, theREX0Path, theREX1Path);
	} else
	{
		(void) ::snprintf(theROMImagePath, 512, "%s/%s", theDataPath, theMachineString);
		mROMImage = new TFlatROMImageWithREX(
			theROMImagePath, theREX1Path);
	}
	if (mROMImage->GetErrorCode() != TROMImage::kNoError)
	{
		(void) ::fprintf(
			stderr,
			"Failed to load ROM image %s (error %u)\n",
			theROMImagePath,
			(unsigned int) mROMImage->GetErrorCode());
		::exit(1);
	}
	mEmulator = new TEmulator(mROMImage, theFlashPath,
		std::move(mSoundManager), mScreenManager, std::make_unique<TNullNetworkManager>(), ramSize << 16);
	if (useOriginalTimeBase)
	{
		TJITGenericPatchManager::UseOriginalTimeBase((KUInt32*) mROMImage->GetPointer(), mROMImage->GetROMId());
	}

	mPlatformManager = mEmulator->GetPlatformManager();
	mRemote = std::make_unique<TRemoteControl>(mEmulator, mScreenManager,
		[this](K::LogLevel, const char* inLine) { PrintLine(inLine); });
	mRemote->SetWaiter([this](int inMilliseconds) { return WaitForQuit(inMilliseconds); });
	mNextStopCount = mEmulator->GetStopCount();

	if (!useMonitor)
	{
		mEmulator->CallOnQuit(
			[this]() {
				{
					std::lock_guard<std::mutex> lock(mSaveMutex);
					if (mSaveRequested)
					{
						return;
					}
				}
				if (mCmdPipe[1] >= 0)
				{
					(void) ::write(mCmdPipe[1], "Q", 1);
				}
			});
	}

	// the commandline argument is --serial=tcp:server:port . We currently support only TCP connections
	// theSerialDriver is either nil or text in the format 'server' or 'server:port' without single quotes
	auto extrPortDriverType = TSerialPorts::kNullDriver;
	if (theSerialPortDriver && strncmp(theSerialPortDriver, "tcp", 3) == 0)
		extrPortDriverType = TSerialPorts::kTcpClientDriver;
	mEmulator->SerialPorts.Initialize(
		extrPortDriverType,
		TSerialPorts::kNullDriver,
		TSerialPorts::kNullDriver,
		TSerialPorts::kNullDriver);
	if (extrPortDriverType == TSerialPorts::kTcpClientDriver)
	{
		TSerialPortDriver* sDriver = mEmulator->SerialPorts.GetDriverFor(TSerialPorts::kExtr);
		TSerialPortDriverTcpClient* tcp = dynamic_cast<TSerialPortDriverTcpClient*>(sDriver);
		if (tcp)
		{
			int port = 3679;
			theSerialPortDriver += 3; // skip 'tcp'
			if (theSerialPortDriver[0] == ':')
				theSerialPortDriver++; // skip the ':' in 'tcp:'
			char* server = strdup(theSerialPortDriver);
			char* sep = strrchr(server, ':');
			if (sep)
			{
				port = atoi(sep + 1);
				*sep = 0;
			}
			if (server[0] == 0)
			{
				::free(server);
				server = strdup("127.0.0.1");
			}
			tcp->SetServerPort(port);
			tcp->SetServerAddress(server);
			::free(server);
		}
	}
	if (theRestoreFile != nullptr)
	{
		if (!mEmulator->LoadState(theRestoreFile))
		{
			(void) ::fprintf(
				stderr,
				"Failed to restore state from %s\n",
				theRestoreFile);
			::exit(1);
		}
	}

	if (useMonitor)
	{
		char theSymbolListPath[512];
		(void) ::snprintf(theSymbolListPath, 512, "%s/%s.symbols",
			theDataPath, theMachineString);
		mSymbolList = new TSymbolList(theSymbolListPath);
		mMonitor = new TMonitor((TBufferLog*) mLog, mEmulator, mSymbolList, theDataPath);
	}

	pthread_t theThread;
	int theErr = ::pthread_create(&theThread, NULL, SThreadEntry, this);
	if (theErr)
	{
		(void) ::fprintf(stderr, "Error with pthread_create (%i)\n", theErr);
		::exit(2);
	}

	if (::pipe(sSignalPipe) == 0)
	{
		(void) ::fcntl(sSignalPipe[0], F_SETFL, O_NONBLOCK);
		(void) ::fcntl(sSignalPipe[1], F_SETFL, O_NONBLOCK);
		struct sigaction sa = {};
		sa.sa_handler = HandleTerminationSignal;
		sigemptyset(&sa.sa_mask);
		sa.sa_flags = SA_RESTART;
		(void) ::sigaction(SIGINT, &sa, nullptr);
		(void) ::sigaction(SIGTERM, &sa, nullptr);
	}

	if (!useMonitor)
	{
		(void) ::printf("Booting...\n");
		(void) ::fflush(stdout);
	}

	if (!faceless)
	{
		MenuLoop();
	} else
	{
		while (true)
		{
			fd_set watchFDs;
			FD_ZERO(&watchFDs);
			int maxFD = -1;
			if (mCmdPipe[0] >= 0)
			{
				FD_SET(mCmdPipe[0], &watchFDs);
				maxFD = std::max(maxFD, mCmdPipe[0]);
			}
			if (sSignalPipe[0] >= 0)
			{
				FD_SET(sSignalPipe[0], &watchFDs);
				maxFD = std::max(maxFD, sSignalPipe[0]);
			}
			if (maxFD < 0)
			{
				break;
			}
			int ret = ::select(maxFD + 1, &watchFDs, nullptr, nullptr, nullptr);
			if (ret < 0)
			{
				if (errno == EINTR)
					continue;
				break;
			}
			if (sSignalPipe[0] >= 0 && FD_ISSET(sSignalPipe[0], &watchFDs))
			{
				mEmulator->Quit();
				break;
			}
			if (mCmdPipe[0] >= 0 && FD_ISSET(mCmdPipe[0], &watchFDs))
			{
				break;
			}
		}
	}

	// Wait for the thread to finish.
	(void) ::pthread_join(theThread, NULL);

	if (sSignalPipe[0] >= 0)
	{
		::close(sSignalPipe[0]);
		sSignalPipe[0] = -1;
	}
	if (sSignalPipe[1] >= 0)
	{
		::close(sSignalPipe[1]);
		sSignalPipe[1] = -1;
	}
}

// -------------------------------------------------------------------------- //
// ThreadEntry( void )
// -------------------------------------------------------------------------- //
void
TCLIApp::ThreadEntry(void)
{
	if (mMonitor)
	{
		mMonitor->Run();
		if (mCmdPipe[1] >= 0)
		{
			(void) ::write(mCmdPipe[1], "Q", 1);
		}
	} else
	{
		while (true)
		{
			KUInt32 theStopCount = 0;
			{
				std::unique_lock<std::mutex> lock(mSaveMutex);
				if (mSaveRequested)
				{
					mEmulatorStoppedForSave = true;
					mSaveCondVar.notify_all();
					mSaveCondVar.wait(lock, [this]() { return !mSaveRequested; });
					mEmulatorStoppedForSave = false;
					continue;
				}
				theStopCount = mNextStopCount;
			}
			mEmulator->Run(theStopCount);
			std::unique_lock<std::mutex> lock(mSaveMutex);
			if (!mSaveRequested)
			{
				mThreadExited = true;
				if (mCmdPipe[1] >= 0)
				{
					(void) ::write(mCmdPipe[1], "Q", 1);
				}
				mSaveCondVar.notify_all();
				break;
			}
			mEmulatorStoppedForSave = true;
			mSaveCondVar.notify_all();
			mSaveCondVar.wait(lock, [this]() { return !mSaveRequested; });
			mEmulatorStoppedForSave = false;
		}
	}
	// Quit if the emulator quitted.
	mQuit = true;
}

// -------------------------------------------------------------------------- //
// WaitForQuit( int )
// Leaves the pipes unread, so the menu loops see why the wait ended.
// -------------------------------------------------------------------------- //
bool
TCLIApp::WaitForQuit(int inMilliseconds)
{
	using Clock = std::chrono::steady_clock;
	const Clock::time_point end = Clock::now() + std::chrono::milliseconds(inMilliseconds);
	// poll() ignores negative descriptors
	struct pollfd fds[2] = { { sSignalPipe[0], POLLIN, 0 }, { mCmdPipe[0], POLLIN, 0 } };
	while (true)
	{
		const auto left = std::chrono::ceil<std::chrono::milliseconds>(end - Clock::now()).count();
		const int ready = ::poll(fds, 2, static_cast<int>(std::max<long long>(left, 0)));
		if (ready > 0)
			return false;
		if (ready == 0)
			return true;
		if (errno != EINTR)
			return false;
	}
}

// -------------------------------------------------------------------------- //
// MenuLoop( void )
// -------------------------------------------------------------------------- //
void
TCLIApp::MenuLoop(void)
{
	PrintLine("Type help for help on available commands.");

	mQuit = false;

	if (mMonitor)
	{
		MonitorMenuLoop();
	} else
	{
		AppMenuLoop();
	}
}

// -------------------------------------------------------------------------- //
// MonitorMenuLoop( void )
// -------------------------------------------------------------------------- //
void
TCLIApp::MonitorMenuLoop(void)
{
	fd_set theSocketSet;

	// Configure the terminal.
	struct termios theOldOptions;
	(void) ::tcgetattr(STDIN_FILENO, &theOldOptions);
	struct termios theNewOptions = theOldOptions;
	// Disable echo, canonical processing and signals.
	theNewOptions.c_lflag &= ~(ECHO | ICANON | ISIG | ECHOE);
	// Only one byte.
	theNewOptions.c_cc[VMIN] = 1;
	(void) ::tcsetattr(STDIN_FILENO, TCSANOW, &theNewOptions);

	int monitor_fd = mMonitor->GetMonitorSocket();

	char theCommand[2048];
	KUInt32 theIndex = 0;
	while (!mQuit)
	{
		theCommand[theIndex] = 0;
		bool hasCommand = false;
		mMonitor->DrawScreen();

		// Prompt.
		(void) ::printf("\033[Keinstein> %s", theCommand);
		(void) ::fflush(stdout);
		(void) ::fflush(stdin);

		// Wait for a command via select.
		FD_ZERO(&theSocketSet);
		FD_SET(STDIN_FILENO, &theSocketSet);
		FD_SET(monitor_fd, &theSocketSet);
		FD_SET(mCmdPipe[0], &theSocketSet);
		if (sSignalPipe[0] >= 0)
		{
			FD_SET(sSignalPipe[0], &theSocketSet);
		}

		int readyFd = ::select(FD_SETSIZE, &theSocketSet, NULL, NULL, NULL);
		if (readyFd > 0)
		{
			if (sSignalPipe[0] >= 0 && FD_ISSET(sSignalPipe[0], &theSocketSet))
			{
				mQuit = true;
				break;
			}
			if (FD_ISSET(STDIN_FILENO, &theSocketSet))
			{
				// Read one byte.
				ssize_t amount = ::read(STDIN_FILENO, &theCommand[theIndex], 1);

				if (amount < 1)
				{
					// File was closed.
					break;
				}

				// Seek a return.
				if ((theIndex == 2047) || (theCommand[theIndex] == '\n'))
				{
					// Found.
					// Stop here (ignore what's next).
					theCommand[theIndex] = 0;
					theIndex = 0;
					hasCommand = true;
				} else
				{
					// Processing: delete.
					if (theCommand[theIndex] == theNewOptions.c_cc[VERASE])
					{
						if (theIndex > 0)
						{
							theIndex--;
						} else
						{
							(void) ::printf("\007");
						}
					} else if ((theCommand[theIndex] == theNewOptions.c_cc[VINTR])
						|| (theCommand[theIndex] == theNewOptions.c_cc[VEOF]))
					{
						// Control-C & Control-D
						mQuit = true;
						break;
					} else
					{
						theIndex++;
					}
				}
			}

			if (FD_ISSET(monitor_fd, &theSocketSet))
			{
				// Drain all queued refresh notifications (non-blocking socket).
				char drainBuf[64];
				while (::read(monitor_fd, drainBuf, sizeof(drainBuf)) > 0)
				{
				}
			}

			if (FD_ISSET(mCmdPipe[0], &theSocketSet))
			{
				// Emulator is quitting, so leave the loop, too.
				mQuit = true;
				break;
			}
		} else
		{
			// Interrupted.
			// Let's exit the loop.
			mQuit = true;
			break;
		}

		if (hasCommand)
		{
			bool knownCommand = ExecuteCommand(theCommand);
			if (!knownCommand)
			{
				char buffer[256];
				(void) ::snprintf(buffer, sizeof(buffer), "Unknown command '%s'", theCommand);
				(void) ::printf("\007");
				PrintLine(buffer);
			}
		}
	}

	mMonitor->Stop();

	// Revert termios options.
	(void) ::tcsetattr(STDIN_FILENO, TCSANOW, &theOldOptions);
}

// -------------------------------------------------------------------------- //
// AppMenuLoop( void )
// -------------------------------------------------------------------------- //
void
TCLIApp::AppMenuLoop(void)
{
	char theCommand[2048];
	size_t theIndex = 0;
	bool showPrompt = true;
	while (!mQuit)
	{
		if (showPrompt)
		{
			// Prompt.
			(void) ::printf("einstein> ");
			(void) ::fflush(stdout);
			showPrompt = false;
		}

		// This input loop blocks until the user enters text, receives a command pipe event, or gets a termination signal.
		fd_set watchFDs;
		FD_ZERO(&watchFDs);
		FD_SET(STDIN_FILENO, &watchFDs);
		int maxFD = STDIN_FILENO;
		if (mCmdPipe[0] >= 0)
		{
			FD_SET(mCmdPipe[0], &watchFDs);
			maxFD = std::max(maxFD, mCmdPipe[0]);
		}
		if (sSignalPipe[0] >= 0)
		{
			FD_SET(sSignalPipe[0], &watchFDs);
			maxFD = std::max(maxFD, sSignalPipe[0]);
		}
		int ret = ::select(maxFD + 1, &watchFDs, nullptr, nullptr, nullptr);
		if (ret < 0)
		{
			if (errno == EINTR)
				continue;
			mQuit = true;
			break;
		}
		if (sSignalPipe[0] >= 0 && FD_ISSET(sSignalPipe[0], &watchFDs))
		{
			mQuit = true;
			break;
		}
		if (mCmdPipe[0] >= 0 && FD_ISSET(mCmdPipe[0], &watchFDs))
		{
			mQuit = true;
			return;
		}
		if (FD_ISSET(STDIN_FILENO, &watchFDs))
		{
			char ch = 0;
			ssize_t amount = ::read(STDIN_FILENO, &ch, 1);
			if (amount <= 0)
			{
				if (amount < 0 && errno == EINTR)
					continue;
				mQuit = true;
				break;
			}
			if (ch == '\n' || theIndex == sizeof(theCommand) - 1)
			{
				theCommand[theIndex] = '\0';
				if (theIndex > 0)
				{
					bool knownCommand = ExecuteCommand(theCommand);
					if (!knownCommand)
					{
						char buffer[256];
						(void) ::snprintf(buffer, sizeof(buffer), "Unknown command '%s'", theCommand);
						PrintLine(buffer);
					}
				} // else: ignore empty lines.
				theIndex = 0;
				showPrompt = true;
			} else if (ch != '\r')
			{
				theCommand[theIndex++] = ch;
			}
		}
	}

	mEmulator->Quit();
}

// -------------------------------------------------------------------------- //
// ExecuteCommand( const char* inCommand )
// -------------------------------------------------------------------------- //
bool
TCLIApp::ExecuteCommand(const char* inCommand)
{
	char theArg[2048];

	// save and quit stay here: the console handles them with its monitor
	if (mRemote && ::strncmp(inCommand, "save ", 5) != 0 && mRemote->Execute(inCommand))
	{
		return true;
	}

	bool knownCommand = true;
	if (::strcmp(inCommand, "help") == 0)
	{
		PrintHelp();
	} else if (::sscanf(inCommand, "install %s", theArg) == 1)
	{
		mPlatformManager->InstallPackage(theArg);
	} else if (::sscanf(inCommand, "ns %s", theArg) == 1)
	{
		mPlatformManager->EvalNewtonScript(theArg);
	} else if (::strcmp(inCommand, "power") == 0)
	{
		mPlatformManager->SendPowerSwitchEvent();
	} else if (::strcmp(inCommand, "backlight") == 0)
	{
		mPlatformManager->SendBacklightEvent();
	} else if (::sscanf(inCommand, "save %s", theArg) == 1)
	{
		if (mMonitor)
		{
			if (!mMonitor->RequestSaveState(theArg))
			{
				PrintLine("Monitor is busy, could not save state");
			} else
			{
				while (mMonitor->IsStateRequestPending())
				{
					std::this_thread::sleep_for(std::chrono::milliseconds(5));
				}
			}
		} else
		{
			bool exited = false;
			{
				std::unique_lock<std::mutex> lock(mSaveMutex);
				if (mThreadExited)
				{
					exited = true;
				} else
				{
					mSaveRequested = true;
					mEmulator->Stop();
					mSaveCondVar.wait(lock, [this]() { return mEmulatorStoppedForSave || mThreadExited; });
					exited = mThreadExited;
				}
			}
			bool saved = mEmulator->SaveState(theArg);
			{
				std::lock_guard<std::mutex> lock(mSaveMutex);
				mNextStopCount = mEmulator->GetStopCount();
				mSaveRequested = false;
				mSaveCondVar.notify_all();
			}
			if (!saved)
			{
				PrintLine("Saving emulator state failed");
			} else if (exited)
			{
				PrintLine("Emulator state saved");
			}
		}
	} else if (::strcmp(inCommand, "quit") == 0)
	{
		mQuit = true;
	} else
	{
		knownCommand = false;
		if (mMonitor)
		{
			knownCommand = mMonitor->ExecuteCommand(inCommand);
		}
	}

	return knownCommand;
}

// -------------------------------------------------------------------------- //
// PrintHelp( void )
// -------------------------------------------------------------------------- //
void
TCLIApp::PrintHelp(void)
{
	PrintLine("help               show this help");
	PrintLine("backlight          press the power button (long)");
	if (mRemote)
	{
		mRemote->PrintHelp();
	}
	PrintLine("save path          save state to file");
	if (mMonitor)
	{
		mMonitor->PrintHelp();
	}
	PrintLine("quit or ctrl-D     quit");
}

// -------------------------------------------------------------------------- //
// PrintLine( const char* )
// -------------------------------------------------------------------------- //
void
TCLIApp::PrintLine(const char* inLine)
{
	if (mMonitor)
	{
		mMonitor->PrintLine(inLine, 0);
	} else
	{
		(void) ::printf("%s\n", inLine);
	}
}

// -------------------------------------------------------------------------- //
// SyntaxError( const char* )
// -------------------------------------------------------------------------- //
void
TCLIApp::SyntaxError(const char* inBadOption)
{
	(void) ::fprintf(
		stderr,
		"%s -- syntax error with option %s\n",
		mProgramName,
		inBadOption);
	(void) ::fprintf(
		stderr,
		"Try %s --help for more help\n",
		mProgramName);
	::exit(1);
}

// -------------------------------------------------------------------------- //
// SyntaxError( void )
// -------------------------------------------------------------------------- //
void
TCLIApp::SyntaxError(void)
{
	(void) ::fprintf(
		stderr,
		"%s -- syntax error\n",
		mProgramName);
	(void) ::fprintf(
		stderr,
		"syntax is %s [options] [path_to_data] (or set the environment variable EINSTEIN_HOME)\n",
		mProgramName);
	(void) ::fprintf(
		stderr,
		"Try %s --help for more help\n",
		mProgramName);
	::exit(1);
}

// -------------------------------------------------------------------------- //
// Help( void )
// -------------------------------------------------------------------------- //
void
TCLIApp::Help(void)
{
	(void) ::printf(
		"%s - Einstein Platform\n",
		mProgramName);
	(void) ::printf(
		"%s [options] [data_path] (or set the environment variable EINSTEIN_HOME)\n",
		mProgramName);
	(void) ::printf(
		"  -a | --audio=audiodriver        (null, coreaudio, pulseaudio)\n");
	(void) ::printf(
		"  -s | --screen=screen driver     (null)\n");
	(void) ::printf(
		"  --serial=serialdriver           (null, tcp:server:port, default is tcp:127.0.0.1:3679)\n");
	(void) ::printf(
		"  --width=portrait width          (default is 320)\n");
	(void) ::printf(
		"  --height=portrait height        (default is 480)\n");
	(void) ::printf(
		"  -l | --log=log file             (default: stderr)\n");
	(void) ::printf(
		"  --log-level=spec                (e.g. debug, App=trace)\n");
	(void) ::printf(
		"  --clock=YYYY-MM-DD              start the Newton's clock at that date, 1977 to 2039 (default: now)\n"
		"  -r | --restore=restore file     (default to start from scratch)\n");
	(void) ::printf(
		"  -m | --machine=machine string   (717006, 737041, 747129)\n");
	(void) ::printf(
		"  --monitor                       monitor mode\n");
	(void) ::printf(
		"  --ram=size                      ram size in 64 KB (1-255) (default: 64, i.e. 4 MB)\n");
	(void) ::printf(
		"  --aif                           read aif files\n");
	(void) ::printf(
		"  --faceless                      run without interactive console menu\n");
	::exit(0);
}

// -------------------------------------------------------------------------- //
// Version( void )
// -------------------------------------------------------------------------- //
void
TCLIApp::Version(void)
{
	(void) ::printf("%s\n", VERSION_STRING);
	(void) ::printf("%s.\n", COPYRIGHT_STRING);
	::exit(0);
}

// -------------------------------------------------------------------------- //
// CreateSoundManager( const char* )
// -------------------------------------------------------------------------- //
void
TCLIApp::CreateSoundManager(const char* inClass)
{
	if (::strcmp(inClass, "null") == 0)
	{
		mSoundManager = std::make_unique<TNullSoundManager>();
#if HAVE_COREAUDIO
	} else if (::strcmp(inClass, "coreaudio") == 0)
	{
		mSoundManager = std::make_unique<TCoreAudioSoundManager>();
#endif
#if HAVE_PULSEAUDIO
	} else if (::strcmp(inClass, "pulseaudio") == 0)
	{
		mSoundManager = std::make_unique<TPulseAudioSoundManager>();
#endif
	} else
	{
		(void) ::fprintf(stderr, "Unknown sound manager class %s\n", inClass);
		::exit(1);
	}
}

// -------------------------------------------------------------------------- //
// CreateScreenManager( const char*, int, int )
// -------------------------------------------------------------------------- //
void
TCLIApp::CreateScreenManager(
	const char* inClass,
	int inPortraitWidth,
	int inPortraitHeight)
{
	if (::strcmp(inClass, "null") == 0)
	{
		mScreenManager = new TNullScreenManager((KUInt32) inPortraitWidth,
			(KUInt32) inPortraitHeight);
	} else
	{
		(void) ::fprintf(stderr, "Unknown screen manager class %s\n", inClass);
		::exit(1);
	}
}

// ======================================================================= //
//         THE LESSER-KNOWN PROGRAMMING LANGUAGES #10: SIMPLE              //
//                                                                         //
// SIMPLE is an acronym for Sheer Idiot's Monopurpose Programming Language //
// Environment.  This language, developed at the Hanover College for       //
// Technological Misfits, was designed to make it impossible to write code //
// with errors in it.  The statements are, therefore, confined to BEGIN,   //
// END and STOP.  No matter how you arrange the statements, you can't make //
// a syntax error.  Programs written in SIMPLE do nothing useful.  Thus    //
// they achieve the results of programs written in other languages without //
// the tedious, frustrating process of testing and debugging.              //
// ======================================================================= //
