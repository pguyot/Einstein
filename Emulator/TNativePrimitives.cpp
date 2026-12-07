// ==============================
// File:			TNativePrimitives.cp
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

#include "TNativePrimitives.h"
#include "Emulator/EinsteinConfig.h"
#include "Emulator/Log/KPrintf.h"
#include "K/Log/KLog.h"

// POSIX
#include <algorithm>
#include <signal.h>
#include <stdlib.h>
#include <sys/types.h>

#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

// K
#include <K/Streams/TStream.h>

// Einstein
#include "Emulator/TARMProcessor.h"
#include "Emulator/TEmulator.h"
#include "Emulator/TInterruptManager.h"
#include "Emulator/TMemory.h"
#include "Emulator/Log/EinsteinLog.h"
#include "Emulator/Log/TLog.h"
#include "Emulator/Network/TNetworkManager.h"
#include "Emulator/Printer/TPrinterManager.h"
#include "Emulator/Screen/TInputManager.h"
#include "Emulator/Screen/TScreenManager.h"
#include "Emulator/Serial/TSerialHostPortDirect.h"
#include "Emulator/Sound/TSoundManager.h"
#if HAVE_LIBFFI
#include "Emulator/NativeCalls/TNativeCalls.h"
#endif
#include "Emulator/NativeCalls/TVirtualizedCalls.h"
#include "Emulator/PCMCIA/TPCMCIAController.h"
#include "Emulator/Platform/PlatformGestalt.h"
#include "Emulator/Platform/TPlatformManager.h"
#ifdef __APPLE__
#include "Emulator/NativeCalls/TObjCBridgeCalls.h"
#endif

#ifdef USE_TOOLKIT
#include "Toolkit/TToolkit.h"
#include "app/FLTK/TFLApp.h"
#include <FL/fl_utf8.h>
#endif

// Native primitives implement stores to coprocessor #10

struct NewtonPixmap {
	KUInt32 addy;
	KUInt32 rowBytes;
	TScreenManager::SRect bounds;
	KUInt32 flags;
	KUInt32 table;
};

#define debugFlash 0

// -------------------------------------------------------------------------- //
// Constantes
// -------------------------------------------------------------------------- //

// -------------------------------------------------------------------------- //
//  * TNativePrimitives( TLog*, TMemory* )
// -------------------------------------------------------------------------- //
TNativePrimitives::TNativePrimitives(
	TMemory* inMemory) :
		mMemory(inMemory)
{
#if HAVE_LIBFFI
	mNativeCalls = new TNativeCalls(inMemory);
#endif
#ifdef __APPLE__
	mObjCBridgeCalls = new TObjCBridgeCalls(inMemory);
#endif
}

// -------------------------------------------------------------------------- //
//  * ~TNativePrimitives( void )
// -------------------------------------------------------------------------- //
TNativePrimitives::~TNativePrimitives(void)
{
#if HAVE_LIBFFI
	delete mNativeCalls;
#endif

	if (mVirtualizedCalls)
	{
		delete mVirtualizedCalls;
		mVirtualizedCalls = nullptr;
	}
}

// -------------------------------------------------------------------------- //
//  * SetEmulator( TEmulator* )
// -------------------------------------------------------------------------- //
void
TNativePrimitives::SetEmulator(TEmulator* inEmulator)
{
	if (inEmulator)
	{
		mNetworkManager = inEmulator->GetNetworkManager();
		mPrinterManager = inEmulator->GetPrinterManager();
		mSoundManager = inEmulator->GetSoundManager();
		mInputManager = inEmulator->GetInputManager();
		mScreenManager = inEmulator->GetScreenManager();
		mPlatformManager = inEmulator->GetPlatformManager();
		mEmulator = inEmulator;
		mVirtualizedCalls = new TVirtualizedCalls(inEmulator, mMemory, inEmulator->GetProcessor());
	} else
	{
		mNetworkManager = nullptr;
		mPrinterManager = nullptr;
		mSoundManager = nullptr;
		mInputManager = nullptr;
		mScreenManager = nullptr;
		mPlatformManager = nullptr;
		mEmulator = nullptr;
		if (mVirtualizedCalls)
		{
			delete mVirtualizedCalls;
			mVirtualizedCalls = nullptr;
		}
	}
}

// -------------------------------------------------------------------------- //
//  * ExecuteNative( KUInt32 )
// -------------------------------------------------------------------------- //
void
TNativePrimitives::ExecuteNative(KUInt32 inInstruction)
{
	if (inInstruction & 0x80000000)
	{
		// If the high bit is set, this instruction is actually a patch, not
		// a real ARM instruction.  The lower 31 bits are an enum value
		// identifying a virtualized call. These enums are defined in
		// TVirtualizedCallsPatches.h

		mVirtualizedCalls->Execute(inInstruction & ~0x80000000);
	} else
	{
		// Now execute the native implementation of the coprocessor

		switch (inInstruction >> 8)
		{
			case 0x000000:
				ExecuteFlashDriverNative(inInstruction);
				break;

			case 0x000001:
				ExecutePlatformDriverNative(inInstruction);
				break;

			case 0x000002:
				ExecuteSoundDriverNative(inInstruction);
				break;

			case 0x000003:
				ExecuteBatteryDriverNative(inInstruction);
				break;

			case 0x000004:
				ExecuteScreenDriverNative(inInstruction);
				break;

			case 0x000005:
				ExecuteTabletDriverNative(inInstruction);
				break;

			case 0x000006:
				ExecuteSerialDriverNative(inInstruction);
				break;

			case 0x000007:
				ExecuteInTranslatorNative(inInstruction);
				break;

			case 0x000008:
				ExecuteOutTranslatorNative(inInstruction);
				break;

			case 0x000009:
				ExecuteHostCallNative(inInstruction);
				break;

			case 0x00000A:
				ExecuteNetworkManagerNative(inInstruction);
				break;

#ifdef __APPLE__
			case 0x00000B:
				ExecuteHostiOSNativeiOS(inInstruction);
				break;
#endif

			case 0x00000C:
				ExecutePrinterDriverNative(inInstruction);
				break;

			default:
				K_LOG_WARN(Einstein::Log::Platform, "Unimplemented native primitive %.8X (pc=%.8X)",
					(unsigned int) inInstruction,
					(unsigned int) mProcessor->GetRegister(15));
		}
	}
}

// -------------------------------------------------------------------------- //
//  * ExecuteFlashDriverNative( KUInt32 )
// -------------------------------------------------------------------------- //
void
TNativePrimitives::ExecuteFlashDriverNative(KUInt32 inInstruction)
{
	switch (inInstruction & 0xFF)
	{
		case 0x01: {
#if debugFlash
			KUInt32 chipAddr = mProcessor->GetRegister(1);
#endif
			// 34000000 & 34400000
			KUInt32 mask = mProcessor->GetRegister(2);
			KUInt32 theIDStructAddr = mProcessor->GetRegister(3);
#if debugFlash
			K_LOG_TRACE(Einstein::Log::Memory, "TEinsteinFlashDriver::Identify(%.8X, %.8X, %.8X)",
				(unsigned int) chipAddr,
				(unsigned int) mask,
				(unsigned int) theIDStructAddr);
#endif
			// For 4MB, just return 1 for 0x34000000 only.
			//			if ((chipAddr == 0x34000000)
			//				&&
			if ((mask == 0xFF000000)
				|| (mask == 0x00FF0000)
				|| (mask == 0x0000FF00)
				|| (mask == 0x000000FF))
			//				if ((mask == 0xFFFF0000)
			//					|| (mask == 0x0000FFFF))
			//				if (mask == 0x0000FF00) // 1 lane.
			{
				mProcessor->SetRegister(0, 1);
				(void) mMemory->Write(theIDStructAddr + 0x00, 0x00000089);
				(void) mMemory->Write(theIDStructAddr + 0x04, 0x00000000);
				(void) mMemory->Write(theIDStructAddr + 0x08, 0x00000002);
				(void) mMemory->Write(theIDStructAddr + 0x0C, 0x00000002);
				(void) mMemory->Write(theIDStructAddr + 0x10, 0x00200000);
				(void) mMemory->Write(theIDStructAddr + 0x14, 0x00010000);
			} else
			{
				mProcessor->SetRegister(0, 0);
			}
		}
		break;

		case 0x02:
#if debugFlash
			K_LOG_TRACE(Einstein::Log::Memory, "TEinsteinFlashDriver::CleanUp");
#endif
			mProcessor->SetRegister(0, 0);
			break;

		case 0x03:
#if debugFlash
			K_LOG_TRACE(Einstein::Log::Memory, "TEinsteinFlashDriver::Init");
#endif
			mProcessor->SetRegister(0, 0);
			break;

		case 0x04:
#if debugFlash
			K_LOG_TRACE(Einstein::Log::Memory, "TEinsteinFlashDriver::InitializeDriverData");
#endif
			mProcessor->SetRegister(0, 0);
			break;

		case 0x05:
#if debugFlash
			K_LOG_TRACE(Einstein::Log::Memory, "TEinsteinFlashDriver::CleanUpDriverData");
#endif
			mProcessor->SetRegister(0, 0);
			break;

		case 0x06:
#if debugFlash > 1
			K_LOG_TRACE(Einstein::Log::Memory, "TEinsteinFlashDriver::StartReadingArray");
#endif
			mProcessor->SetRegister(0, 0);
			break;

		case 0x07:
#if debugFlash > 1
			K_LOG_TRACE(Einstein::Log::Memory, "TEinsteinFlashDriver::DoneReadingArray");
#endif
			mProcessor->SetRegister(0, 0);
			break;

		case 0x08: {
			KUInt32 flashRange;
			(void) mMemory->Read(mProcessor->GetRegister(13) + 4, flashRange);
			KUInt32 virtualTable;
			(void) mMemory->Read(flashRange, virtualTable);
			// Very ugly way to determine that we do 32 bits.
			// (btw, we only have 16 bits accesses from the OS, but
			// 8 bits may be possible as well).

			// PLATFORM SPECIFIC HACK
			//					16 bits		32 bits
			// MP2100D			0001E3C8	0001E3E0
			// MP2x00US			0001E3BC	0001E3D4
			// EM300			0001E168	0001E180
			// Watson			0001E3BC	0001E3D4
			bool is32bits = (virtualTable == 0x0001E3D4)
				|| (virtualTable == 0x0001E3E0)
				|| (virtualTable == 0x0001E180);
#if debugFlash
			K_LOG_TRACE(Einstein::Log::Memory, "TEinsteinFlashDriver::Write(data=%.8X, mask=%.8X, addr=%.8X, VT=%.8X, %s)",
				(unsigned int) mProcessor->GetRegister(1),
				(unsigned int) mProcessor->GetRegister(2),
				(unsigned int) mProcessor->GetRegister(3),
				(unsigned int) virtualTable,
				is32bits ? "32bits" : "16bits");
#endif
			bool theResult;
			if (is32bits)
			{
				theResult = mMemory->WriteToFlash32Bits(
					(unsigned int) mProcessor->GetRegister(1),
					(unsigned int) mProcessor->GetRegister(2),
					(unsigned int) mProcessor->GetRegister(3));
			} else
			{
				theResult = mMemory->WriteToFlash16Bits(
					(unsigned int) mProcessor->GetRegister(1),
					(unsigned int) mProcessor->GetRegister(2),
					(unsigned int) mProcessor->GetRegister(3));
			}
			if (theResult)
			{
				mProcessor->SetRegister(0,
					(unsigned int) -10562 /* kError_Flash_AddressOutOfRange */);
			} else
			{
				mProcessor->SetRegister(0, 0);
			}
		}
		break;

		case 0x09: {
			KUInt32 flashRange = mProcessor->GetRegister(1);
			KUInt32 virtualTable;
			(void) mMemory->Read(flashRange, virtualTable);
			// Very ugly way to determine that we do 32 bits.
			// (btw, we only have 16 bits accesses from the OS, but
			// 8 bits may be possible as well).

			// PLATFORM SPECIFIC HACK
			//					16 bits		32 bits
			// MP2100D			0001E3C8	0001E3E0
			// MP2x00US			0001E3BC	0001E3D4
			// EM300			0001E168	0001E180
			// Watson			0001E3BC	0001E3D4
			bool is32bits = (virtualTable == 0x0001E3D4)
				|| (virtualTable == 0x0001E3E0)
				|| (virtualTable == 0x0001E180);

#if debugFlash
			K_LOG_TRACE(Einstein::Log::Memory, "TEinsteinFlashDriver::StartErase(FR, %.8X, %s)",
				(unsigned int) mProcessor->GetRegister(2),
				is32bits ? "32bits" : "16bits");
#endif
			bool theResult;
			if (is32bits)
			{
				theResult = mMemory->EraseFlash(
					(unsigned int) mProcessor->GetRegister(2),
					0x20000);
			} else
			{
				theResult = mMemory->EraseFlash(
					(unsigned int) mProcessor->GetRegister(2),
					0x10000);
			}

			if (theResult)
			{
				mProcessor->SetRegister(0,
					(unsigned int) -10562 /* kError_Flash_AddressOutOfRange */);
			} else
			{
				mProcessor->SetRegister(0, 0);
			}
		}
		break;

		case 0x0A:
#if debugFlash > 1
			K_LOG_TRACE(Einstein::Log::Memory, "TEinsteinFlashDriver::ResetBlockStatus");
#endif
			mProcessor->SetRegister(0, 0);
			break;

		case 0x0B:
#if debugFlash
			K_LOG_TRACE(Einstein::Log::Memory, "TEinsteinFlashDriver::IsEraseComplete");
#endif
			// Erase is always complete with no error :D
			mProcessor->SetRegister(0, 1);
			(void) mMemory->Write(
				(unsigned int) mProcessor->GetRegister(3),
				(unsigned int) 0x00000000);
			break;

		case 0x0C:
#if debugFlash
			K_LOG_TRACE(Einstein::Log::Memory, "TEinsteinFlashDriver::LockBlock(FR, %.8X)",
				(unsigned int) mProcessor->GetRegister(2));
#endif
			mProcessor->SetRegister(0, 0);
			break;

		case 0x0D:
#if debugFlash
			K_LOG_TRACE(Einstein::Log::Memory, "TEinsteinFlashDriver::BeginWrite(%.8X, %.8X, %.8X)",
				(unsigned int) mProcessor->GetRegister(1),
				(unsigned int) mProcessor->GetRegister(2),
				(unsigned int) mProcessor->GetRegister(3));
#endif
			if (mMemory->TranslateAndCheckFlashAddress(mProcessor->GetRegister(2), nullptr))
			{
				mProcessor->SetRegister(0,
					(unsigned int) -10562 /* kError_Flash_AddressOutOfRange */);
			} else
			{
				mProcessor->SetRegister(0, 0);
			}
			break;

		case 0x0E:
#if debugFlash
			K_LOG_TRACE(Einstein::Log::Memory, "TEinsteinFlashDriver::ReportWriteResult");
#endif
			mProcessor->SetRegister(0, 0);
			break;

		case 0x0F: {
			KUInt32 startOfBlock;
			(void) mMemory->Read(mProcessor->GetRegister(13) + 4, startOfBlock);
#if debugFlash
			K_LOG_TRACE(Einstein::Log::Memory, "TEinsteinFlashDriver::DoWrite(data=%.8X, mask=%.8X, addr=%.8X, Start=%.8X)",
				(unsigned int) mProcessor->GetRegister(1),
				(unsigned int) mProcessor->GetRegister(2),
				(unsigned int) mProcessor->GetRegister(3),
				(unsigned int) startOfBlock);
#endif
			mProcessor->SetRegister(0, 0);
		}
		break;

		case 0x10: {
#if debugFlash
			K_LOG_TRACE(Einstein::Log::Memory, "TEinsteinFlashDriver::DoErase(start=%.8X, size=%.8X)",
				(unsigned int) mProcessor->GetRegister(1),
				(unsigned int) mProcessor->GetRegister(2));
#endif
			bool theResult = mMemory->EraseFlash(
				(unsigned int) mProcessor->GetRegister(1),
				(unsigned int) mProcessor->GetRegister(2));

			if (theResult)
			{
				mProcessor->SetRegister(0,
					(unsigned int) -10562 /* kError_Flash_AddressOutOfRange */);
			} else
			{
				mProcessor->SetRegister(0, 0);
			}
		}
		break;

		default:
			K_LOG_WARN(Einstein::Log::Memory, "Unknown flash driver native primitive %.8X (pc=%.8X)",
				(unsigned int) inInstruction,
				(unsigned int) mProcessor->GetRegister(15));
	}
}

// -------------------------------------------------------------------------- //
//  * ExecutePlatformDriverNative( KUInt32 )
// -------------------------------------------------------------------------- //
void
TNativePrimitives::ExecutePlatformDriverNative(KUInt32 inInstruction)
{
	switch (inInstruction & 0xFF)
	{
		case 0x01:
			K_LOG_TRACE(Einstein::Log::Platform, "TMainPlatformDriver::New");
			break;

		case 0x02:
			K_LOG_TRACE(Einstein::Log::Platform, "TMainPlatformDriver::Delete");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x03:
			K_LOG_TRACE(Einstein::Log::Platform, "TMainPlatformDriver::Init");
			// NewtonOS starts, also after a reboot. Events wait until the boot
			// is complete (PowerOnDeviceCheck).
			mPlatformManager->ResetEventQueueLocks();
			mProcessor->SetRegister(0, 0);
			break;

		case 0x04:
			K_LOG_TRACE(Einstein::Log::Screen, "TMainPlatformDriver::BacklightTrigger");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x05:
			K_LOG_TRACE(Einstein::Log::Power, "TMainPlatformDriver::RegisterPowerSwitchInterrupt");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x06:
			K_LOG_TRACE(Einstein::Log::Power, "TMainPlatformDriver::EnableSysPowerInterrupt");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x07:
			K_LOG_TRACE(Einstein::Log::Platform, "TMainPlatformDriver::InterruptHandler");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x08:
			K_LOG_TRACE(Einstein::Log::Platform, "TMainPlatformDriver::TimerInterruptHandler");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x09:
			K_LOG_TRACE(Einstein::Log::Platform, "TMainPlatformDriver::ResetZAPStoreCheck");
			if (mEmulator->ZAPMemory())
			{
				mProcessor->SetRegister(0, 1);
				mEmulator->ZAPMemory(false);
			} else
			{
				mProcessor->SetRegister(0, 0);
			}
			break;

		case 0x0A: {
			// Boot process powers system up in this order: 0x1d, 0x01, 0x23, 0x22
			// Power switch on events create the same event order
			// Inserting a PCMCIA card powers up 0x1d
			// Starting "Dock" creates 0x1d, starting serial com generates 0x01, 0x23, 0x22

			// Physical supply bitmap
			// 01: TGeoPortDebugLink::PowerCycle(unsigned char)
			// 02: PowerOnSrc12v
			// 08: PowerOnIC5v
			// 10: PowerOnDMA

			// Calls to IOPowerOn, calling TPlatformDriver::PowerOnSubsystem(unsigned long):
			// 01: TSerialChipVoyager
			// 01, 02, 03, 04: TSerialChipVoyager::PowerOn(void), PowerOnSrc5v
			// 10 (Vcc), 14 (Vpp): PCMCIA Port 0
			// 11 (Vcc), 15 (Vpp): PCMCIA Port 1
			// 1c: TBIOInterface::Init(void)
			// 1d: PCMCIA Cards power: RestoreCardPower(unsigned long)
			// 18, 1a: sound: PCirrusSoundDriver::PowerInputOn(long)
			// 1b: PCirrusSoundDriver::PowerOutputOn(long)
			// 1f, 20, 1c: TVoyagerPlatform::PowerOnSystem(void)
			// 22: TDMAManager::PowerOnAssignment(unsigned long)
			// 23: TAsyncSerToolF, DMAManager

			// Subsystems may be Serial, Screen :: 0x0014824C
			KUInt32 theSubsystem = mProcessor->GetRegister(1);
			K_LOG_TRACE(Einstein::Log::Power, "TMainPlatformDriver::PowerOnSubsystem( %.8X )",
				(unsigned int) theSubsystem);
			if (theSubsystem == 0x1D)
			{
				mMemory->PowerOnFlash();
				//					mEmulator->BreakInMonitor();
			}
			mProcessor->SetRegister(0, 0);
		}
		break;

		case 0x0B: {
			KUInt32 theSubsystem = mProcessor->GetRegister(1);
			K_LOG_TRACE(Einstein::Log::Power, "TMainPlatformDriver::PowerOffSubsystem( %.8X )",
				(unsigned int) theSubsystem);
			if (theSubsystem == 0x1D)
			{
				mMemory->PowerOffFlash();
			}
			mProcessor->SetRegister(0, 0);
		}
		break;

		case 0x0C:
			K_LOG_TRACE(Einstein::Log::Power, "TMainPlatformDriver::PowerOffAllSubsystems");
			mMemory->PowerOffFlash();
			mProcessor->SetRegister(0, 0);
			break;

		case 0x0D:
			//				K_LOG_TRACE(Einstein::Log::Platform, "TMainPlatformDriver::PauseSystem");
			mEmulator->PauseSystem();
			mProcessor->SetRegister(0, 0);
			break;

		case 0x0E:
			K_LOG_TRACE(Einstein::Log::Power, "TMainPlatformDriver::PowerOffSystem");
			mMemory->PowerOffFlash();
			mPlatformManager->PowerOff();
			if (mQuit)
			{
				mEmulator->Quit();
			} else
			{
				mEmulator->PauseSystem();
			}
			mProcessor->SetRegister(0, 0);
			break;

		case 0x0F:
			K_LOG_TRACE(Einstein::Log::Power, "TMainPlatformDriver::PowerOnSystem");
			mMemory->PowerOnFlash();
			mPlatformManager->PowerOn();
			mProcessor->SetRegister(0, 0);
			break;

		case 0x10:
			K_LOG_TRACE(Einstein::Log::Power, "TMainPlatformDriver::TranslatePowerEvent( %.8X )",
				(unsigned int) mProcessor->GetRegister(1));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x11:
			// kPCMCIA5VAvailable   =    0x0001,    // 5.0 V available
			// kPCMCIA12VAvailable  =    0x0002,    // 12.0 V available
			// kPCMCIA3p3VAvailable =    0x0004,    // 3.3 V available
			// kPCMCIAXpXVAvailable =    0x0008,    // X.X V available
			// kPCMCIAYpYVAvailable =    0x0010,    // Y.Y V available
			// kPCMCIA0VAvailable   =    0x0020     // 0 V available (for example: 0 V Vpp)
			K_LOG_TRACE(Einstein::Log::Power, "TMainPlatformDriver::GetPCMCIAPowerSpec( %.8X )",
				(unsigned int) mProcessor->GetRegister(1));

			if (mProcessor->GetRegister(1) == 0)
			{
				(void) mMemory->Write(
					(unsigned int) mProcessor->GetRegister(2),
					(unsigned int) 5); // 3.3V, 5V
				mProcessor->SetRegister(0, 0);
			} else if (mProcessor->GetRegister(1) == 1)
			{
				(void) mMemory->Write(
					(unsigned int) mProcessor->GetRegister(2),
					(unsigned int) 7); // 3.3V, 5V, 12V
				mProcessor->SetRegister(0, 0);
			} else
			{
				mProcessor->SetRegister(0, (unsigned int) -10005); // "Call not implemented"
			}
			break;

		case 0x12:
			K_LOG_TRACE(Einstein::Log::Power, "TMainPlatformDriver::PowerOnDeviceCheck( %.8X )",
				(unsigned int) mProcessor->GetRegister(1));
			{
				// The system is up and running, deliver the Einstein events that
				// waited for the boot. This is called again after each wake-up,
				// and after a Hardware Reset, which locks the queue again
				// (TEmulator::ResetState()). Unlocking twice does nothing.
				mPlatformManager->UnlockQueueBootLock();

				static int firstPause = 1;
				if (firstPause)
				{
					firstPause--;
					// This will remove the boot-progress display
					if (mScreenManager->OverlayIsOn())
					{
						mScreenManager->OverlayOff();
					}
					// this is a hack that will install packages that were added to a
					// directory on the host. This is used by iOS/iPhone/Android.
					if (firstPause == 0)
					{
						mPlatformManager->InstallNewPackages();
					}
				}
			}
			mProcessor->SetRegister(0, 0);
			break;

		case 0x13:
			K_LOG_TRACE(Einstein::Log::Power, "TMainPlatformDriver::SetSubsystemPower( %.8X, %.8X )",
				(unsigned int) mProcessor->GetRegister(1),
				(unsigned int) mProcessor->GetRegister(2));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x14:
			K_LOG_TRACE(Einstein::Log::Power, "TMainPlatformDriver::GetSubsystemPower( %.8X )",
				(unsigned int) mProcessor->GetRegister(1));
			(void) mMemory->Write(
				(unsigned int) mProcessor->GetRegister(2),
				(unsigned int) 0);
			mProcessor->SetRegister(0, 0);
			break;

		case 0x15:
			// GetNextEvent.
			{
				KUInt32 theWiredAddress;
				(void) mMemory->TranslateW(mProcessor->GetRegister(1), theWiredAddress);
				bool gotSomeEvent = mPlatformManager->GetNextEvent(theWiredAddress);
				mProcessor->SetRegister(0, gotSomeEvent);
			}
			break;

		case 0x16:
			K_LOG_TRACE(Einstein::Log::Platform, "TMainPlatformDriver::Hop!");
			mProcessor->SetRegister(15, mProcessor->GetRegister(15) + 4);
			mEmulator->BreakInMonitor("TMainPlatformDriver::Hop!");
			break;

		case 0x17:
			K_LOG_TRACE(Einstein::Log::Platform, "TMainPlatformDriver::FillGestaltEmulatorInfo");
			(void) mMemory->Write(
				(unsigned int) mProcessor->GetRegister(1),
				(unsigned int) kUP2Version);
			mProcessor->SetRegister(0, 0);
			break;

		case 0x18:
			mPlatformManager->LockEventQueue();
			break;

		case 0x19:
			mPlatformManager->UnlockEventQueue();
			break;

		case 0x1A:
			// Log
			{
				KUInt32 theAddress = mProcessor->GetRegister(1);
				char theLine[512];
				KUInt32 amount = sizeof(theLine);
				(void) mMemory->FastReadString(theAddress, &amount, theLine);
#ifdef USE_TOOLKIT
				// theLine is encoded in ISO format
				// if the Toolkit is available, send the text to the monitor
				if (gToolkit)
				{
					unsigned srcLen = (unsigned) strlen(theLine);
					unsigned dstLen = fl_utf8froma(nullptr, 0, theLine, srcLen);

					char* dstText = (char*) ::malloc(dstLen + 1);
					fl_utf8froma(dstText, dstLen + 1, theLine, srcLen);
					for (char* t = dstText; *t; t++)
						if (*t == '\r')
							*t = '\n';
					gToolkit->PrintStd(dstText);
					free(dstText);
					// gToolkit->PrintStd("\n");
				}
#endif
				// TODO should we convert the output text into another encoding?
				K_LOG_INFO(Einstein::Log::Guest, "%s", theLine);
			}
			break;

		case 0x1B:
			mProcessor->SetRegister(0,
				mPlatformManager->GetUserInfo(
					(EUserInfoSel) mProcessor->GetRegister(1),
					mProcessor->GetRegister(2),
					mProcessor->GetRegister(3)));
			break;

		case 0x1C:
			mProcessor->SetRegister(0,
				mPlatformManager->GetHostTimeZone());
			break;

		case 0x1D:
// CalibrateTablet.
#ifdef _WIN32
			// FIXME call the Win32 tablet calibration app
#elif defined(__APPLE__)
#elif defined(__ANDROID__)
#else
		{
			// Try xtscal
			FILE* theFile = popen("xtscal", "r+");
			if (theFile)
			{
				(void) pclose(theFile);
			} // Otherwise, don't do anything.
		}
#endif
			break;

		case 0x1E:
			// Quit.
			if (mQuit)
			{
				// Force.
				mEmulator->Quit();
			} else
			{
				mQuit = true;
				mPlatformManager->SendPowerSwitchEvent();
			}
			break;

		case 0x1F:
			// DisposeBuffer.
			mProcessor->SetRegister(0,
				mPlatformManager->DisposeBuffer(mProcessor->GetRegister(1)));
			break;

		case 0x20:
			// CopyBufferData.
			{
				KUInt32 fourthParam;
				(void) mMemory->Read(mProcessor->GetRegister(13) + 4, fourthParam);
				mProcessor->SetRegister(0,
					mPlatformManager->CopyBufferData(
						mProcessor->GetRegister(1),
						mProcessor->GetRegister(2),
						mProcessor->GetRegister(3),
						fourthParam));
			}
			break;

		case 0x21:
			K_LOG_TRACE(Einstein::Log::Platform, "TMainPlatformDriver::OpenEinsteinMenu()");
			mPlatformManager->OpenEinsteinMenu();
			break;

		case 0x22:
			K_LOG_TRACE(Einstein::Log::Platform, "TMainPlatformDriver::NewtonScriptCall()");
			{
				using namespace TNewt;
				NewtRef ret = mPlatformManager->NewtonScriptCall(
					RefVar::FromPtr(mProcessor->GetRegister(0)),
					RefVar::FromPtr(mProcessor->GetRegister(1)),
					RefVar::FromPtr(mProcessor->GetRegister(2)));
				mProcessor->SetRegister(0, ret);
			}
			break;

		default:
			K_LOG_WARN(Einstein::Log::Platform, "Unknown platform driver native primitive %.8X (pc=%.8X)",
				(unsigned int) inInstruction,
				(unsigned int) mProcessor->GetRegister(15));
	}
}

// -------------------------------------------------------------------------- //
//  * ExecuteSoundDriverNative( KUInt32 )
// -------------------------------------------------------------------------- //
void
TNativePrimitives::ExecuteSoundDriverNative(KUInt32 inInstruction)
{
	//	mEmulator->BreakInMonitor();
	switch (inInstruction & 0xFF)
	{
			// No longer native.
			//		case 0x01:
			//			if (LOG_SOUND)
			//			{
			//				K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::New");
			//			}
			//			break;

			// No longer native.
			//		case 0x02:
			//			if (LOG_SOUND)
			//			{
			//				K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::Delete");
			//			}
			//			mProcessor->SetRegister( 0, 0 );
			//			break;

		case 0x03:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::SetSoundHardwareInfo");
			mProcessor->SetRegister(0, (KUInt32) -30009);
			break;

		case 0x04:
			//			mEmulator->BreakInMonitor();
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::GetSoundHardwareInfo");
			{
				KUInt32 theInfoStructAddr = mProcessor->GetRegister(1);
				(void) mMemory->Write(theInfoStructAddr + 0x00, 0x00000001); // unknown
				(void) mMemory->Write(theInfoStructAddr + 0x04, 0x00000001); // unknown
				(void) mMemory->Write(theInfoStructAddr + 0x08, 0x00000001); // unknown
				(void) mMemory->Write(theInfoStructAddr + 0x0C, 0x54600000); // unknown
				(void) mMemory->Write(theInfoStructAddr + 0x10, 0x00000006); // unknown
				(void) mMemory->Write(theInfoStructAddr + 0x14, 0x00000010); // unknown
				(void) mMemory->Write(theInfoStructAddr + 0x18, 0x00000001); // unknown
			}
			mProcessor->SetRegister(0, 0);
			break;

		case 0x05: {
			// mEmulator->BreakInMonitor();
			KUInt32 fourthParam;
			(void) mMemory->Read(mProcessor->GetRegister(13) + 4, fourthParam);
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::SetOutputBuffers(");
			K_LOG_TRACE(Einstein::Log::Sound, "  %.8X, %.8X, %.8X, %.8X )",
				(unsigned int) mProcessor->GetRegister(1),
				(unsigned int) mProcessor->GetRegister(2),
				(unsigned int) mProcessor->GetRegister(3),
				(unsigned int) fourthParam);
			mSoundOutputBuffer1Addr = mProcessor->GetRegister(1);
			//				mSoundOutputBuffer1Size = mProcessor->GetRegister(2);
			mSoundOutputBuffer2Addr = mProcessor->GetRegister(3);
			//				mSoundOutputBuffer2Size = fourthParam;
		}
			mProcessor->SetRegister(0, 0);
			break;

		case 0x06:
			if (K::Log::IsEnabled(Einstein::Log::Sound, K::LogLevel::Trace))
			{
				KUInt32 fourthParam;
				(void) mMemory->Read(mProcessor->GetRegister(13) + 4, fourthParam);

				K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::SetInputBuffers(");
				K_LOG_TRACE(Einstein::Log::Sound, "  %.8X, %.8X, %.8X, %.8X )",
					(unsigned int) mProcessor->GetRegister(1),
					(unsigned int) mProcessor->GetRegister(2),
					(unsigned int) mProcessor->GetRegister(3),
					(unsigned int) fourthParam);
			}
			mProcessor->SetRegister(0, 0);
			break;

		case 0x07:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::ScheduleOutputBuffer( %.8X, %.8X )",
				(unsigned int) mProcessor->GetRegister(1),
				(unsigned int) mProcessor->GetRegister(2));
			{
				KUInt32 buffer;
				if (mProcessor->GetRegister(1))
				{
					buffer = mSoundOutputBuffer2Addr;
				} else
				{
					buffer = mSoundOutputBuffer1Addr;
				}
				KUInt32 amount = mProcessor->GetRegister(2);
				mSoundManager->ScheduleOutputBuffer(buffer, amount);
			}
			mProcessor->SetRegister(0, 0);
			break;

		case 0x08:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::ScheduleInputBuffer( %.8X, %.8X )",
				(unsigned int) mProcessor->GetRegister(1),
				(unsigned int) mProcessor->GetRegister(2));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x09:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::PowerOutputOn( %i )",
				(unsigned int) mProcessor->GetRegister(1));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x0A:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::PowerOutputOff");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x0B:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::PowerInputOn");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x0C:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::PowerInputOff");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x0D:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::StartOutput");
			mSoundManager->StartOutput();
			mProcessor->SetRegister(0, 0);
			break;

		case 0x0E:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::StartInput");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x0F:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::StopOutput");
			mSoundManager->StopOutput();
			mProcessor->SetRegister(0, 0);
			break;

		case 0x10:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::StopInput");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x11:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::OutputIsEnabled");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x12:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::InputIsEnabled");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x13:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::OutputIsRunning");
			mProcessor->SetRegister(0, mSoundManager->OutputIsRunning());
			break;

		case 0x14:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::InputIsRunning");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x15:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::CurrentOutputPtr");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x16:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::CurrentInputPtr");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x17:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::OutputVolume( %.8X )",
				(unsigned int) mProcessor->GetRegister(1));
			mSoundManager->OutputVolume(mProcessor->GetRegister(1));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x18:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::OutputVolume");
			mProcessor->SetRegister(0, mSoundManager->OutputVolume());
			break;

		case 0x19:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::InputVolume( %.8X )",
				(unsigned int) mProcessor->GetRegister(1));
			{
				KUInt32 param = mProcessor->GetRegister(1);
				if (param > 0xFF)
				{
					param = 0xFF;
				}
				mInputVolume = (KUInt8) param;
			}
			mProcessor->SetRegister(0, 0);
			break;

		case 0x1A:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::InputVolume");
			mProcessor->SetRegister(0, mInputVolume);
			break;

		case 0x1B:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::EnableExtSoundSource");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x1C:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::DisableExtSoundSource");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x1D:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::OutputIntHandler");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x1E:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::InputIntHandler");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x1F:
			K_LOG_TRACE(Einstein::Log::Sound, "PMainSoundDriver::NativeSetInterruptMask( %.8X, %.8X )",
				(unsigned int) mProcessor->GetRegister(1),
				(unsigned int) mProcessor->GetRegister(2));
			mSoundManager->SetInterruptMask(
				mProcessor->GetRegister(1),
				mProcessor->GetRegister(2));
			break;

		default:
			K_LOG_WARN(Einstein::Log::Sound, "Unknown sound driver native primitive %.8X (pc=%.8X)",
				(unsigned int) inInstruction,
				(unsigned int) mProcessor->GetRegister(15));
	}
}

// -------------------------------------------------------------------------- //
//  * ExecuteBatteryDriverNative( KUInt32 )
// -------------------------------------------------------------------------- //
void
TNativePrimitives::ExecuteBatteryDriverNative(KUInt32 inInstruction)
{
	switch (inInstruction & 0xFF)
	{
		case 0x01:
			K_LOG_TRACE(Einstein::Log::Power, "PMainBatteryDriver::New");
			break;

		case 0x02:
			K_LOG_TRACE(Einstein::Log::Power, "PMainBatteryDriver::Delete");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x03:
			K_LOG_TRACE(Einstein::Log::Power, "PMainBatteryDriver::Init");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x04:
			K_LOG_TRACE(Einstein::Log::Power, "PMainBatteryDriver::WakeUp");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x05:
			K_LOG_TRACE(Einstein::Log::Power, "PMainBatteryDriver::ShutDown");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x06:
			K_LOG_TRACE(Einstein::Log::Power, "PMainBatteryDriver::Count");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x07:
			/*
			 #import <IOKit/ps/IOPowerSources.h>
			 #import <IOKit/ps/IOPSKeys.h>
			 CFTypeRef               info;
			 CFArrayRef              list;
			 CFDictionaryRef         battery;
			 info = IOPSCopyPowerSourcesInfo();
			 list = IOPSCopyPowerSourcesList(info);	// ->CFRelease(info);
			 if(CFArrayGetCount(list) && (battery = IOPSGetPowerSourceDescription(info, CFArrayGetValueAtIndex(list, 0)))) {
				outputCapacity = [[(NSDictionary*)battery objectForKey:@kIOPSCurrentCapacityKey] doubleValue];
			 }
			 */
			K_LOG_TRACE(Einstein::Log::Power, "PMainBatteryDriver::Status");
			{
				KUInt32 theInfoStructAddr = mProcessor->GetRegister(2);
				(void) mMemory->Write(theInfoStructAddr + 0x00, 0x00000003); // mBatteryType
				(void) mMemory->Write(theInfoStructAddr + 0x04, 0x000587C0); // mVoltage1
				(void) mMemory->Write(theInfoStructAddr + 0x08, 0x00000064); // mBatteryLevel
				(void) mMemory->Write(theInfoStructAddr + 0x0C, 0x00000014); // mBatteryAlert
				(void) mMemory->Write(theInfoStructAddr + 0x10, 0x00000000); // unknown
				(void) mMemory->Write(theInfoStructAddr + 0x14, 0x006CF999); // mVoltage6
				(void) mMemory->Write(theInfoStructAddr + 0x18, 0x00000000); // mAdapterPlugged
				(void) mMemory->Write(theInfoStructAddr + 0x1C, 0x00003F36); // mVoltage7
				(void) mMemory->Write(theInfoStructAddr + 0x20, 0x00000000); // unknown
				(void) mMemory->Write(theInfoStructAddr + 0x24, 0xFFFFFFFF); // unknown
				(void) mMemory->Write(theInfoStructAddr + 0x28, 0xFFFFFFFF); // mUnknownDIOPins33Related
				(void) mMemory->Write(theInfoStructAddr + 0x2C, 0x001A2F28); // mVoltage4
				(void) mMemory->Write(theInfoStructAddr + 0x30, 0x001A8D79); // mVoltage5
			}
			mProcessor->SetRegister(0, 0);
			break;

		case 0x08:
			K_LOG_TRACE(Einstein::Log::Power, "PMainBatteryDriver::RawStatus");
			{
				KUInt32 theInfoStructAddr = mProcessor->GetRegister(2);
				(void) mMemory->Write(theInfoStructAddr + 0x00, 0x00000003); // mBatteryType
				(void) mMemory->Write(theInfoStructAddr + 0x04, 0x0C97D000); // mVoltage1
				(void) mMemory->Write(theInfoStructAddr + 0x08, 0x00000064); // mBatteryLevel
				(void) mMemory->Write(theInfoStructAddr + 0x0C, 0x00000014); // mBatteryAlert
				(void) mMemory->Write(theInfoStructAddr + 0x10, 0x00000000); // unknown
				(void) mMemory->Write(theInfoStructAddr + 0x14, 0x00E19000); // mVoltage6
				(void) mMemory->Write(theInfoStructAddr + 0x18, 0x00000000); // mAdapterPlugged
				(void) mMemory->Write(theInfoStructAddr + 0x1C, 0x005C0000); // mVoltage7
				(void) mMemory->Write(theInfoStructAddr + 0x20, 0x00000000); // unknown
				(void) mMemory->Write(theInfoStructAddr + 0x24, 0xFFFFFFFF); // unknown
				(void) mMemory->Write(theInfoStructAddr + 0x28, 0xFFFFFFFF); // mUnknownDIOPins33Related
				(void) mMemory->Write(theInfoStructAddr + 0x2C, 0x086E2000); // mVoltage4
				(void) mMemory->Write(theInfoStructAddr + 0x30, 0x07D3B000); // mVoltage5
			}
			mProcessor->SetRegister(0, 0);
			break;

		case 0x09:
			K_LOG_TRACE(Einstein::Log::Power, "PMainBatteryDriver::StartSleepCharge");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x0A:
			K_LOG_TRACE(Einstein::Log::Power, "PMainBatteryDriver::SetType");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x0B:
			K_LOG_TRACE(Einstein::Log::Power, "PMainBatteryDriver::ReadADCVoltage");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x0C:
			K_LOG_TRACE(Einstein::Log::Power, "PMainBatteryDriver::ConvertVoltage");
			mProcessor->SetRegister(0, 0);
			break;

		default:
			K_LOG_WARN(Einstein::Log::Power, "Unknown battery driver native primitive %.8X (pc=%.8X)",
				(unsigned int) inInstruction,
				(unsigned int) mProcessor->GetRegister(15));
	}
}

// -------------------------------------------------------------------------- //
//  * ExecuteScreenDriverNative( KUInt32 )
// -------------------------------------------------------------------------- //
void
TNativePrimitives::ExecuteScreenDriverNative(KUInt32 inInstruction)
{
	switch (inInstruction & 0xFF)
	{
		case 0x01:
			K_LOG_TRACE(Einstein::Log::Screen, "TMainDisplayDriver::Delete");
			mProcessor->SetRegister(0, 0);
			break;

			//		case 0x02:
			//			if (LOG_SCREEN)
			//			{
			//				K_LOG_TRACE(Einstein::Log::Screen, "TMainDisplayDriver::ScreenSetup");
			//			}
			//			mProcessor->SetRegister( 0, 0 );
			//			break;

		case 0x03:
			K_LOG_TRACE(Einstein::Log::Screen, "TMainDisplayDriver::GetScreenInfo");
			{
				KUInt32 theInfoStructAddr = mProcessor->GetRegister(1);
				(void) mMemory->Write(theInfoStructAddr + 0x00, mScreenManager->GetScreenHeight());
				(void) mMemory->Write(theInfoStructAddr + 0x04, mScreenManager->GetScreenWidth());
				(void) mMemory->Write(theInfoStructAddr + 0x08, TScreenManager::kBitsPerPixel);
				(void) mMemory->Write(theInfoStructAddr + 0x0C, 0x00000037); // unknown
				(void) mMemory->Write(theInfoStructAddr + 0x10, 0x00640064); // resolution
				(void) mMemory->Write(theInfoStructAddr + 0x14, 0x00000020); // unknown
				(void) mMemory->Write(theInfoStructAddr + 0x18, 0x00000020); // unknown
			}
			mProcessor->SetRegister(0, 0);
			break;

		case 0x04:
			K_LOG_TRACE(Einstein::Log::Screen, "TMainDisplayDriver::PowerInit");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x05:
			K_LOG_TRACE(Einstein::Log::Screen, "TMainDisplayDriver::PowerOn");
			mScreenManager->PowerOnScreen();
			mProcessor->SetRegister(0, 0);
			break;

		case 0x06:
			K_LOG_TRACE(Einstein::Log::Screen, "TMainDisplayDriver::PowerOff");
			mScreenManager->PowerOffScreen();
			mProcessor->SetRegister(0, 0);
			break;

		case 0x07: {
			KUInt32 theMode;
			(void) mMemory->Read(mProcessor->GetRegister(13) + 4, theMode);

			//	ULong	Blit(PixelMap*, Rect*, Rect*, long);
			TScreenManager::SRect srcRect;

			KUInt32 tmp = 0;

			(void) mMemory->Read(mProcessor->GetRegister(2), tmp);
			srcRect.fTop = (KUInt16) (tmp >> 16);
			srcRect.fLeft = (KUInt16) (tmp & 0x0000FFFF);
			(void) mMemory->Read(mProcessor->GetRegister(2) + 4, tmp);
			srcRect.fBottom = (KUInt16) (tmp >> 16);
			srcRect.fRight = (KUInt16) (tmp & 0x0000FFFF);

			TScreenManager::SRect dstRect;

			(void) mMemory->Read(mProcessor->GetRegister(3), tmp);
			dstRect.fTop = (KUInt16) (tmp >> 16);
			dstRect.fLeft = (KUInt16) (tmp & 0x0000FFFF);
			(void) mMemory->Read(mProcessor->GetRegister(3) + 4, tmp);
			dstRect.fBottom = (KUInt16) (tmp >> 16);
			dstRect.fRight = (KUInt16) (tmp & 0x0000FFFF);

			mScreenManager->Blit(
				*mMemory,
				mProcessor->GetRegister(1),
				&srcRect,
				&dstRect,
				theMode);
			mProcessor->SetRegister(0, 0);
		}
		break;

		case 0x08:
			K_LOG_TRACE(Einstein::Log::Screen, "TMainDisplayDriver::GetFeature( %.8X )",
				(unsigned int) mProcessor->GetRegister(1));
			{
				KUInt32 theFeature = (unsigned int) mProcessor->GetRegister(1);
				if (theFeature == 0x00000000)
				{
					// Contrast?
					mProcessor->SetRegister(0, mScreenManager->GetContrast());
				} else if (theFeature == 0x00000001)
				{
					mProcessor->SetRegister(0, 0x00000001);
				} else if (theFeature == 0x00000002)
				{
					mProcessor->SetRegister(0, mScreenManager->GetBacklight());
				} else if (theFeature == 0x00000003)
				{
					mProcessor->SetRegister(0, 0x00000000);
				} else if (theFeature == 0x00000004)
				{
					mProcessor->SetRegister(0, mScreenManager->GetScreenOrientation());
				} else if (theFeature == 0x00000005)
				{
					mProcessor->SetRegister(0, 0x0000000A);
				} else
				{
					mProcessor->SetRegister(0, 0xFFFFFFFF);
				}
			}
			break;

		case 0x09:
			K_LOG_TRACE(Einstein::Log::Screen, "TMainDisplayDriver::SetFeature( %.8X, %.8X )",
				(unsigned int) mProcessor->GetRegister(1),
				(unsigned int) mProcessor->GetRegister(2));
			{
				KUInt32 theFeature = (unsigned int) mProcessor->GetRegister(1);
				KUInt32 theValue = (unsigned int) mProcessor->GetRegister(2);
				if (theFeature == 0x00000000)
				{
					mScreenManager->SetContrast(theValue != 0);
				} else if (theFeature == 0x00000002)
				{
					mScreenManager->SetBacklight(theValue != 0);
				} else if (theFeature == 0x00000004)
				{
					mScreenManager->SetScreenOrientation(
						(TScreenManager::EOrientation) theValue);
				}
			}
			break;

		case 0x0A:
			K_LOG_TRACE(Einstein::Log::Screen, "TMainDisplayDriver::AutoAdjustFeatures");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x0B:
			K_LOG_TRACE(Einstein::Log::Screen, "TMainDisplayDriver::DoubleBlit( PM=%.8X, PM=%.8X, R=%.8X, R, long )",
				(unsigned int) mProcessor->GetRegister(1),
				(unsigned int) mProcessor->GetRegister(2),
				(unsigned int) mProcessor->GetRegister(3));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x0C:
			K_LOG_TRACE(Einstein::Log::Screen, "TMainDisplayDriver::EnterIdleMode");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x0D:
			K_LOG_TRACE(Einstein::Log::Screen, "TMainDisplayDriver::ExitIdleMode");
			mProcessor->SetRegister(0, 0);
			break;

		default:
			K_LOG_WARN(Einstein::Log::Screen, "Unknown screen driver native primitive %.8X (pc=%.8X)",
				(unsigned int) inInstruction,
				(unsigned int) mProcessor->GetRegister(15));
	}
}

// -------------------------------------------------------------------------- //
//  * ExecuteTabletDriverNative( KUInt32 )
// -------------------------------------------------------------------------- //
void
TNativePrimitives::ExecuteTabletDriverNative(KUInt32 inInstruction)
{
	//	mEmulator->BreakInMonitor();
	switch (inInstruction & 0xFF)
	{
		case 0x01:
			K_LOG_TRACE(Einstein::Log::Tablet, "TMainTabletDriver::New");
			break;

		case 0x02:
			K_LOG_TRACE(Einstein::Log::Tablet, "TMainTabletDriver::Delete");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x03:
			K_LOG_TRACE(Einstein::Log::Tablet, "TMainTabletDriver::Init");
			mTabletCalibration.fUnknown_00 = 0xFFFFDFA5;
			mTabletCalibration.fUnknown_04 = 0x000015EC;
			mTabletCalibration.fUnknown_08 = 0x01F5F6B0;
			mTabletCalibration.fUnknown_0C = 0xFFEE8314;
			mTabletCalibration.fUnknown_10 = 0xC8E60000;
			mTabletSampleRate = 0x0000B400;
			break;

		case 0x04:
			K_LOG_TRACE(Einstein::Log::Tablet, "TMainTabletDriver::WakeUp");
			mInputManager->WakeUpTablet();
			mProcessor->SetRegister(0, 0);
			break;

		case 0x05:
			K_LOG_TRACE(Einstein::Log::Tablet, "TMainTabletDriver::ShutDown");
			mInputManager->ShutDownTablet();
			mProcessor->SetRegister(0, 0);
			break;

		case 0x06:
			K_LOG_TRACE(Einstein::Log::Tablet, "TMainTabletDriver::TabletIdle");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x07:
			K_LOG_TRACE(Einstein::Log::Tablet, "TMainTabletDriver::GetSampleRate");
			mProcessor->SetRegister(0, mInputManager->GetTabletSampleRate());
			break;

		case 0x08:
			K_LOG_TRACE(Einstein::Log::Tablet, "TMainTabletDriver::SetSampleRate( %.8X )",
				(unsigned int) mProcessor->GetRegister(1));
			// mEmulator->BreakInMonitor();
			mInputManager->SetTabletSampleRate(mProcessor->GetRegister(1));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x09:
			K_LOG_TRACE(Einstein::Log::Tablet, "TMainTabletDriver::GetTabletCalibration");
			{
				KUInt32 tabletCalibrationAddy = mProcessor->GetRegister(1);
				(void) mMemory->Write(
					tabletCalibrationAddy,
					mTabletCalibration.fUnknown_00);
				(void) mMemory->Write(
					tabletCalibrationAddy + 0x04,
					mTabletCalibration.fUnknown_04);
				(void) mMemory->Write(
					tabletCalibrationAddy + 0x08,
					mTabletCalibration.fUnknown_08);
				(void) mMemory->Write(
					tabletCalibrationAddy + 0x10,
					mTabletCalibration.fUnknown_0C);
				(void) mMemory->Write(
					tabletCalibrationAddy + 0x10,
					mTabletCalibration.fUnknown_0C);
			}
			break;

		case 0x0A:
			K_LOG_TRACE(Einstein::Log::Tablet, "TMainTabletDriver::SetTabletCalibration");
			{
				KUInt32 tabletCalibrationAddy = mProcessor->GetRegister(1);
				(void) mMemory->Read(
					tabletCalibrationAddy,
					mTabletCalibration.fUnknown_00);
				(void) mMemory->Read(
					tabletCalibrationAddy + 0x04,
					mTabletCalibration.fUnknown_04);
				(void) mMemory->Read(
					tabletCalibrationAddy + 0x08,
					mTabletCalibration.fUnknown_08);
				(void) mMemory->Read(
					tabletCalibrationAddy + 0x10,
					mTabletCalibration.fUnknown_0C);
				(void) mMemory->Read(
					tabletCalibrationAddy + 0x10,
					mTabletCalibration.fUnknown_0C);
			}
			break;

		case 0x0B:
			K_LOG_TRACE(Einstein::Log::Tablet, "TMainTabletDriver::SetDoingCalibration");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x0C:
			K_LOG_TRACE(Einstein::Log::Tablet, "TMainTabletDriver::GetTabletResolution");
			// mEmulator->BreakInMonitor();
			(void) mMemory->Write(
				mProcessor->GetRegister(1),
				0x3200000);
			(void) mMemory->Write(
				mProcessor->GetRegister(2),
				0x3200000);
			break;

		case 0x0D:
			K_LOG_TRACE(Einstein::Log::Tablet, "TMainTabletDriver::TabSetOrientation");
			mInputManager->SetTabletOrientation(
				(TScreenManager::EOrientation) mProcessor->GetRegister(1));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x0E:
			//				K_LOG_TRACE(Einstein::Log::Tablet, "TMainTabletDriver::GetTabletState");
			mProcessor->SetRegister(0, (KUInt32) mInputManager->GetTabletState());
			break;

		case 0x0F:
			K_LOG_TRACE(Einstein::Log::Tablet, "TMainTabletDriver::GetFingerInputState");
			mProcessor->SetRegister(0, (KUInt32) -56008);
			break;

		case 0x10:
			K_LOG_TRACE(Einstein::Log::Tablet, "TMainTabletDriver::SetFingerInputState");
			mProcessor->SetRegister(0, (KUInt32) -56008);
			break;

		case 0x11:
			K_LOG_TRACE(Einstein::Log::Tablet, "TMainTabletDriver::RecalibrateTabletAfterRotate");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x12:
			K_LOG_TRACE(Einstein::Log::Tablet, "TMainTabletDriver::TabletNeedsRecalibration");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x13:
			K_LOG_TRACE(Einstein::Log::Tablet, "TMainTabletDriver::StartBypassTablet");
			mInputManager->StartBypassTablet();
			mProcessor->SetRegister(0, 0);
			break;

		case 0x14:
			K_LOG_TRACE(Einstein::Log::Tablet, "TMainTabletDriver::StopBypassTablet");
			mInputManager->StopBypassTablet();
			mProcessor->SetRegister(0, 0);
			break;

		case 0x15:
			K_LOG_TRACE(Einstein::Log::Tablet, "TMainTabletDriver::ReturnTabletToConsciousness");
			mProcessor->SetRegister(0, 0);
			break;

		case 0x16:
			//				K_LOG_TRACE(Einstein::Log::Tablet, "TMainTabletDriver::NativeGetSample");
			{
				//				mEmulator->BreakInMonitor();
				KUInt32 theSampleRecord = 0;
				KUInt32 theSampleTime = 0;
				bool gotSomeSample = mInputManager->GetSample(&theSampleRecord, &theSampleTime);
				if (gotSomeSample)
				{
					(void) mMemory->Write(
						mProcessor->GetRegister(1), theSampleRecord);
					(void) mMemory->Write(
						mProcessor->GetRegister(2), theSampleTime);
				}
				mProcessor->SetRegister(0, gotSomeSample);
			}
			break;

		default:
			K_LOG_WARN(Einstein::Log::Tablet, "Unknown tablet driver native primitive %.8X (pc=%.8X)",
				(unsigned int) inInstruction,
				(unsigned int) mProcessor->GetRegister(15));
	}
}

// -------------------------------------------------------------------------- //
//  * ExecuteSerialDriverNative( KUInt32 )
// -------------------------------------------------------------------------- //
void
TNativePrimitives::ExecuteSerialDriverNative(KUInt32 inInstruction)
{
	KUInt32 r = 0;
	KUInt32 chip = mProcessor->GetRegister(0); // TSerialChipEinstein instance on the Newton side

	// Ignore calls for the Voyager chipset as it needs to be handled on
	// the lower levels of the emulator.
	if ((inInstruction & 0xFF) < 0x30)
	{
		mProcessor->SetRegister(0, -10000);
		return;
	}
	if ((inInstruction & 0xFF) == 0x4C || (inInstruction & 0xFF) == 0x4D)
	{
		// Start initializing the host based serial driver as part of the options based setup.
		// If the 'eloc' option is given, instantiate the host driver with the location (extr, intr, irda,
		// mdem), the requested type (basic driver, PTY handler), and any additional configuration data
		// such as the host serial port path or the PTY file name.
		KUInt32 optionAddr = mProcessor->GetRegister(1);
		KUInt32 label;
		KUInt32 flags;
		mMemory->ReadAligned(optionAddr, label);
		mMemory->ReadAligned(optionAddr + 8, flags);
		K_LOG_DEBUG(Einstein::Log::Serial, "TSerialChipEinstein::Process/InitByOption %08x %08x %08x", chip, label, flags);

		switch (label)
		{
			// The 'eloc' (Einstein location) option determines which host driver to use
			case 'eloc': {
				KUInt32 location;
				KUInt32 type;
				mMemory->ReadAligned(optionAddr + 12, location);
				mMemory->ReadAligned(optionAddr + 16, type);
				K_LOG_TRACE(Einstein::Log::Serial, "  'eloc' %08x %d", location, (KSInt32) type);
				char c[61];
				KUInt32 configDataSize = 0;
				memset(c, 0, sizeof(c));

				// Update the driver on the Newton side with the requested location
				mMemory->WriteAligned(chip + 0x10, location);

				// If configuration data is set, use it during initialization
				mMemory->ReadAligned(optionAddr + 20, configDataSize);
				if (configDataSize > 0)
				{
					mMemory->FastReadString(optionAddr + 24, &configDataSize, c);
				}
				std::string configData(c);

				// Enable the driver on the Einstein side with the available configuration data
				TSerialHostPort* port = mEmulator->SerialPorts.SetDriver(location,
					static_cast<TSerialPorts::EDriverID>(type), configData);
				if (port == NULL)
				{
					mProcessor->SetRegister(0, -16022);
					return;
				}

				// Update the driver on the Newton side with the interrupt ID
				mMemory->WriteAligned(chip + 0x14, port->GetInterruptID());
			}
			break;
			case 'sers':
				KUInt32 features, location, supported, type;
				mMemory->ReadAligned(optionAddr + 12, location);
				if (K::Log::IsEnabled(Einstein::Log::Serial, K::LogLevel::Trace))
				{
					mMemory->ReadAligned(optionAddr + 16, features);
					mMemory->ReadAligned(optionAddr + 20, supported);
					mMemory->ReadAligned(optionAddr + 24, type);
					K_LOG_TRACE(Einstein::Log::Serial, "  'sers' %08x %08x %08x %08x", location, features, supported, type);
				}

				// Update the serial chip spec option with some reasonable defaults, using the
				// location as stored in the driver on the Newton side
				mMemory->ReadAligned(chip + 0x10, location);
				mMemory->WriteAligned(optionAddr + 8, 0x0C000100); // fFlags: kOptionType | opSetNegotiate
				mMemory->WriteAligned(optionAddr + 12, location);
				mMemory->WriteAligned(optionAddr + 16, 0x80000003); // fSerFeatures: Einstein | kSerFeatureVersion2 | kSerFeatureDefault
				mMemory->WriteAligned(optionAddr + 20, 0x02200018); // f...Support: kSerOutRTS | kSerInCTS | kSerCap_DataBits_8 | kSerCap_StopBits_1
				mMemory->WriteAligned(optionAddr + 24, 0x02010000); // fUARTType: kSerialChip16550, fChipNotInUse
				break;
			default:
				break;
		}
		mProcessor->SetRegister(0, r);
		return;
	}
	// Forward calls to the host driver
	KUInt32 location;
	mMemory->ReadAligned(chip + 0x10, location);
	TSerialHostPort* port = mEmulator->SerialPorts.GetDriverFor(location);
	if (port == NULL)
	{
		K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein: %08x %02x %08x", chip, inInstruction & 0xff, location);
		mProcessor->SetRegister(0, r);
		return;
	}
	switch (inInstruction & 0xFF)
	{
		// TSerialChipEinstein primitives
		case 0x33:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::InstallChipHandler %08x", chip);
			break;

		case 0x34:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::RemoveChipHandler %08x", chip);
			break;

		case 0x35:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::PutByte %08x [%02x]", chip, mProcessor->GetRegister(1));
			port->PutByte(mProcessor->GetRegister(1));
			break;

		case 0x36:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::ResetTxBEmpty %08x", chip);
			port->ResetTxBEmpty();
			break;

		case 0x37:
			r = port->GetByte();
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::GetByte %08x [%02x]", chip, r);
			break;

		case 0x38:
			r = port->TxBufEmpty();
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::TxBufEmpty %08x %d", chip, r);
			break;

		case 0x39:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::RxBufFull %08x", chip);
			r = port->RxBufFull();
			break;

		case 0x3A:
			K_LOG_WARN(Einstein::Log::Serial, "TSerialChipEinstein::GetRxErrorStatus %08x", chip);
			// SCC read register 1 bits: host ports never see parity,
			// framing or overrun errors.
			r = 0;
			break;

		case 0x3B:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::GetSerialStatus %08x", chip);
			r = port->GetSerialStatus();
			break;

		case 0x3C:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::ResetSerialStatus %08x", chip);
			port->ResetSerialStatus();
			break;

		case 0x3D:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::SetSerialOutputs %08x %08x", chip, mProcessor->GetRegister(1));
			port->SetSerialOutputs(mProcessor->GetRegister(1));
			break;

		case 0x3E:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::ClearSerialOutputs %08x %08x", chip, mProcessor->GetRegister(1));
			port->ClearSerialOutputs(mProcessor->GetRegister(1));
			break;

		case 0x3F:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::GetSerialOutputs %08x", chip);
			r = port->GetSerialOutputs();
			break;

		case 0x40:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::PowerOff %08x", chip);
			port->PowerOff();
			break;

		case 0x41:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::PowerOn %08x", chip);
			port->PowerOn();
			break;

		case 0x42:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::PowerIsOn %08x", chip);
			r = 1;
			break;

		case 0x43:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::SetInterruptEnable %08x", chip);
			break;

		case 0x44:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::Reset %08x", chip);
			port->Reset();
			break;

		case 0x45:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::SetBreak %08x", chip);
			port->SetBreak(mProcessor->GetRegister(1));
			break;

		case 0x46:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::SetSpeed %08x", chip);
			port->SetSpeed(mProcessor->GetRegister(1));
			break;

		case 0x47:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::SetIOParms %08x", chip);
			break;

		case 0x48:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::Reconfigure %08x", chip);
			port->Reconfigure();
			break;

		case 0x49:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::Init %08x", chip);
			break;

		case 0x4A:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::CardRemoved %08x", chip);
			break;

		case 0x4B:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::GetFeatures %08x", chip);
			r = port->GetFeatures();
			break;

		case 0x4E:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::SetSerialMode %08x", chip);
			r = port->SetSerialMode(mProcessor->GetRegister(1));
			break;

		case 0x4F:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::SysEventNotify %08x", chip);
			break;

		case 0x50:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::SetTxDTransceiverEnable %08x", chip);
			break;

		case 0x51:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::GetByteAndStatus %08x", chip);
			break;

		case 0x52:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::SetIntSourceEnable %08x", chip);
			break;

		case 0x53:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::AllSent %08x", chip);
			r = port->AllSent();
			break;

		case 0x54:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::ConfigureForOutput %08x", chip);
			break;

		case 0x55:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::InitTxDMA %08x", chip);
			break;

		case 0x56:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::InitRxDMA %08x", chip);
			break;

		case 0x57:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::TxDMAControl %08x", chip);
			break;

		case 0x58:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::RxDMAControl %08x", chip);
			break;

		case 0x59:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::SetSDLCAddress %08x", chip);
			break;

		case 0x5A:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::ReEnableReceiver %08x", chip);
			break;

		case 0x5B:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::LinkIsFree %08x", chip);
			break;

		case 0x5C:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::SendControlPacket %08x", chip);
			break;

		case 0x5D:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::WaitForPacket %08x", chip);
			break;

		case 0x5E:
			K_LOG_TRACE(Einstein::Log::Serial, "TSerialChipEinstein::WaitForAllSent %08x", chip);
			break;

		default:
			K_LOG_WARN(Einstein::Log::Serial, "Unknown serial driver native primitive %.8X (pc=%.8X)",
				(unsigned int) inInstruction,
				(unsigned int) mProcessor->GetRegister(15));
	}
	mProcessor->SetRegister(0, r);
}

// -------------------------------------------------------------------------- //
//  * ExecuteInTranslatorNative( KUInt32 )
// -------------------------------------------------------------------------- //
void
TNativePrimitives::ExecuteInTranslatorNative(KUInt32 inInstruction)
{
	switch (inInstruction & 0xFF)
	{
		default:
			K_LOG_WARN(Einstein::Log::Platform, "Unknown in-translator native primitive %.8X (pc=%.8X)",
				(unsigned int) inInstruction,
				(unsigned int) mProcessor->GetRegister(15));
			mProcessor->SetRegister(0, 0);
	}
}

// -------------------------------------------------------------------------- //
//  * ExecuteOutTranslatorNative( KUInt32 )
// -------------------------------------------------------------------------- //
void
TNativePrimitives::ExecuteOutTranslatorNative(KUInt32 inInstruction)
{
	switch (inInstruction & 0xFF)
	{
		default:
			K_LOG_WARN(Einstein::Log::Platform, "Unknown out-translator native primitive %.8X (pc=%.8X)",
				(unsigned int) inInstruction,
				(unsigned int) mProcessor->GetRegister(15));
			mProcessor->SetRegister(0, 0);
	}
}

// -------------------------------------------------------------------------- //
//  * ExecuteHostCallNative( KUInt32 )
// -------------------------------------------------------------------------- //
void
TNativePrimitives::ExecuteHostCallNative(KUInt32 inInstruction)
{
	(void) inInstruction;
#if HAVE_LIBFFI
	switch (inInstruction & 0xFF)
	{
		case 0x01:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::New");
			break;

		case 0x02:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::Delete");
			break;

		case 0x03:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::OpenLib");
			mProcessor->SetRegister(0,
				mNativeCalls->OpenLib(mProcessor->GetRegister(1)));
			break;

		case 0x04:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::CloseLib");
			mNativeCalls->CloseLib(mProcessor->GetRegister(1));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x05:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::PrepareFFIStructure");
			mProcessor->SetRegister(0,
				mNativeCalls->PrepareFFIStructure(
					mProcessor->GetRegister(1),
					mProcessor->GetRegister(2),
					mProcessor->GetRegister(3)));
			break;

		case 0x06:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::DisposeFFIStructure");
			mNativeCalls->DisposeFFIStructure(mProcessor->GetRegister(1));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x07:
			K_LOG_WARN(Einstein::Log::Platform, "TEinsteinNativeCalls::GetErrorMessage");
			mNativeCalls->GetErrorMessage(
				mProcessor->GetRegister(1),
				mProcessor->GetRegister(2));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x10:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::SetArgValue_uint8");
			mNativeCalls->SetArgValue_uint8(
				mProcessor->GetRegister(1),
				mProcessor->GetRegister(2),
				mProcessor->GetRegister(3));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x11:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::SetArgValue_sint8");
			mNativeCalls->SetArgValue_sint8(
				mProcessor->GetRegister(1),
				mProcessor->GetRegister(2),
				mProcessor->GetRegister(3));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x12:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::SetArgValue_uint16");
			mNativeCalls->SetArgValue_uint16(
				mProcessor->GetRegister(1),
				mProcessor->GetRegister(2),
				mProcessor->GetRegister(3));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x13:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::SetArgValue_sint16");
			mNativeCalls->SetArgValue_sint16(
				mProcessor->GetRegister(1),
				mProcessor->GetRegister(2),
				mProcessor->GetRegister(3));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x14:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::SetArgValue_uint32");
			mNativeCalls->SetArgValue_uint32(
				mProcessor->GetRegister(1),
				mProcessor->GetRegister(2),
				mProcessor->GetRegister(3));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x15:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::SetArgValue_sint32");
			mNativeCalls->SetArgValue_sint32(
				mProcessor->GetRegister(1),
				mProcessor->GetRegister(2),
				mProcessor->GetRegister(3));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x16:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::SetArgValue_uint64");
			//			mNativeCalls->SetArgValue_uint64(
			//							mProcessor->GetRegister(1),
			//							mProcessor->GetRegister(2),
			//							mProcessor->GetRegister(3));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x17:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::SetArgValue_sint64");
			//			mNativeCalls->SetArgValue_sint64(
			//							mProcessor->GetRegister(1),
			//							mProcessor->GetRegister(2),
			//							mProcessor->GetRegister(3));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x18:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::SetArgValue_float");
			//			mNativeCalls->SetArgValue_float(
			//							mProcessor->GetRegister(1),
			//							mProcessor->GetRegister(2),
			//							mProcessor->GetRegister(3));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x19:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::SetArgValue_double");
			//			mNativeCalls->SetArgValue_double(
			//							mProcessor->GetRegister(1),
			//							mProcessor->GetRegister(2),
			//							mProcessor->GetRegister(3));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x1A:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::SetArgValue_longdouble");
			//			mNativeCalls->SetArgValue_longdouble(
			//							mProcessor->GetRegister(1),
			//							mProcessor->GetRegister(2),
			//							mProcessor->GetRegister(3));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x1B:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::SetArgValue_string");
			{
				KUInt32 fourthParam;
				(void) mMemory->Read(mProcessor->GetRegister(13) + 4, fourthParam);
				mNativeCalls->SetArgValue_string(
					mProcessor->GetRegister(1),
					mProcessor->GetRegister(2),
					mProcessor->GetRegister(3),
					fourthParam);
				mProcessor->SetRegister(0, 0);
			}
			break;

		case 0x1C:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::SetArgValue_binary");
			{
				KUInt32 fourthParam;
				(void) mMemory->Read(mProcessor->GetRegister(13) + 4, fourthParam);
				mNativeCalls->SetArgValue_binary(
					mProcessor->GetRegister(1),
					mProcessor->GetRegister(2),
					mProcessor->GetRegister(3),
					fourthParam);
				mProcessor->SetRegister(0, 0);
			}
			break;

		case 0x1D:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::SetArgValue_pointer");
			mNativeCalls->SetArgValue_pointer(
				mProcessor->GetRegister(1),
				mProcessor->GetRegister(2),
				mProcessor->GetRegister(3));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x20:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::SetResultType");
			mNativeCalls->SetResultType(
				mProcessor->GetRegister(1),
				(EFFI_Type) mProcessor->GetRegister(2));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x21:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::GetOutArgValue_string");
			{
				KUInt32 fourthParam;
				(void) mMemory->Read(mProcessor->GetRegister(13) + 4, fourthParam);
				mNativeCalls->GetOutArgValue_string(
					mProcessor->GetRegister(1),
					mProcessor->GetRegister(2),
					mProcessor->GetRegister(3),
					fourthParam);
				mProcessor->SetRegister(0, 0);
			}
			break;

		case 0x22:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::GetOutArgValue_binary");
			{
				KUInt32 fourthParam;
				(void) mMemory->Read(mProcessor->GetRegister(13) + 4, fourthParam);
				mNativeCalls->GetOutArgValue_binary(
					mProcessor->GetRegister(1),
					mProcessor->GetRegister(2),
					mProcessor->GetRegister(3),
					fourthParam);
				mProcessor->SetRegister(0, 0);
			}
			break;

		case 0x30:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::Call_void");
			mNativeCalls->Call_void(
				mProcessor->GetRegister(1));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x31:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::Call_int");
			mProcessor->SetRegister(0,
				mNativeCalls->Call_int(
					mProcessor->GetRegister(1)));
			break;

		case 0x32:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::Call_real");
			//			mProcessor->SetRegister(0,
			//				mNativeCalls->Call_real(
			//							mProcessor->GetRegister(1)));
			break;

		case 0x33:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::Call_string");
			mNativeCalls->Call_string(
				mProcessor->GetRegister(1),
				mProcessor->GetRegister(2),
				mProcessor->GetRegister(3));
			mProcessor->SetRegister(0, 0);
			break;

		case 0x34:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::Call_string");
			mProcessor->SetRegister(0,
				/* (KUInt32) */ mNativeCalls->Call_pointer(mProcessor->GetRegister(1)));
			break;

		case 0x40:
			K_LOG_TRACE(Einstein::Log::Platform, "TEinsteinNativeCalls::GetErrno");
			mProcessor->SetRegister(0, mNativeCalls->GetErrno());
			break;

		default:
			K_LOG_WARN(Einstein::Log::Platform, "Unknown call native primitive %.8X (pc=%.8X)",
				(unsigned int) inInstruction,
				(unsigned int) mProcessor->GetRegister(15));
			mProcessor->SetRegister(0, 0);
	}
#else
	K_LOG_TRACE(Einstein::Log::Platform, "Native primitives not supported on this platform");
#endif
}

// -------------------------------------------------------------------------- //
//  * ExecuteNetworkManagerNative( KUInt32 )
// -------------------------------------------------------------------------- //
void
TNativePrimitives::ExecuteNetworkManagerNative(KUInt32 inInstruction)
{
	// With tracing enabled for the Network category, trace the calls of the NE2000 driver:
	// every 10th timer tick, the packet sizes, and all other natives except
	// DataAvailable (0x14), which is traced below when a packet waits.
	if (K::Log::IsEnabled(Einstein::Log::Network, K::LogLevel::Trace))
	{
		static unsigned sTicks = 0;
		KUInt32 id = inInstruction & 0xFF;
		if (id == 0x11)
		{
			if ((sTicks++ % 10) == 0)
				TNetworkManager::Trace("timer tick %u", sTicks);
		} else if (id == 0x0a)
		{
			TNetworkManager::Trace("SendPacket %u bytes", (unsigned) mProcessor->GetRegister(2));
		} else if (id == 0x15)
		{
			TNetworkManager::Trace("ReceiveData %u bytes", (unsigned) mProcessor->GetRegister(2));
		} else if (id != 0x14)
		{
			TNetworkManager::Trace("native 0x%02x", (unsigned) id);
		}
	}
	switch (inInstruction & 0xFF)
	{
			// Debugging Helpers

		case 0x00:
			// Just log some unknown function without causing a fuss
			K_LOG_WARN(Einstein::Log::Network, "TNetworkManager::Unknown");
			break;
		case 0x01: {
			// Write some string to the log buffer (reg0 points to the string)
			KUInt32 addr = mProcessor->GetRegister(0);
			if (addr && K::Log::IsEnabled(Einstein::Log::Network, K::LogLevel::Trace))
			{
				char buffer[1024];
				memset(buffer, 0, sizeof(buffer));
				for (size_t i = 0; i < sizeof(buffer) - 1; i++)
				{
					KUInt8 v;
					mMemory->ReadB(addr++, v);
					buffer[i] = (char) v;
					if (v == 0)
						break;
				}
				K_LOG_TRACE(Einstein::Log::Network, "%s", buffer);
			}
		}
		break;

			// Protocol Class Interface

		case 0x02:
			// a new driver is beeing created
			K_LOG_TRACE(Einstein::Log::Network, "TNetworkManager::New");
			break;
		case 0x03:
			// the driver is beeing deleted
			K_LOG_TRACE(Einstein::Log::Network, "TNetworkManager::Delete");
			break;

			// Task services

		case 0x04:
			// Initialize the card driver
			K_LOG_TRACE(Einstein::Log::Network, "TNetworkManager::Init");
			break;
		case 0x05:
			// Enable the card (switch power on)
			K_LOG_TRACE(Einstein::Log::Network, "TNetworkManager::Enable");
			break;
		case 0x06:
			// Disable the card (power off to save battery)
			K_LOG_TRACE(Einstein::Log::Network, "TNetworkManager::Disable");
			break;
		case 0x07:
			// Handle any kind of interrupt by the hardware
			K_LOG_TRACE(Einstein::Log::Network, "TNetworkManager::InterruptHandler");
			break;

			// Client Services (from event handlers of TLanternDriverAPI)

		case 0x08:
			// Newton transfers data to the world (calls SendPacket)
			K_LOG_TRACE(Einstein::Log::Network, "TNetworkManager::SendBuffer");
			break;
		case 0x09:
			// Newton transfers data to the world (calls SendPacket)
			K_LOG_TRACE(Einstein::Log::Network, "TNetworkManager::SendCBufferList");
			break;
		case 0x0a: {
			// Newton wants to send a raw packet into the world
			KUInt32 addr = mProcessor->GetRegister(1);
			KUInt32 size = mProcessor->GetRegister(2), i;
			K_LOG_TRACE(Einstein::Log::Network, "TNetworkManager::SendPacket(0x%08x, %d)", (unsigned int) addr, (int) size);
			// 1514 bytes: the largest Ethernet frame without its CRC
			if (mNetworkManager && size && size <= 1514)
			{
				KUInt8 *data = (KUInt8*) malloc(size), v;
				for (i = 0; i < size; i++)
				{
					mMemory->ReadB(addr + i, v);
					data[i] = v;
				}
				mNetworkManager->SendPacket(data, size);
				free(data);
			}
			break;
		}
		case 0x0b: {
			// NewtonOS wants the hardware MAC address of the card
			KUInt32 dstBuffer = mProcessor->GetRegister(1);
			KUInt32 dstBufferSize = mProcessor->GetRegister(2);
			KUInt32 i, err = 0;
			K_LOG_TRACE(Einstein::Log::Network, "TNetworkManager::GetDeviceAddress(0x%08x, %d)", (unsigned int) dstBuffer, (int) dstBufferSize);
			if (mNetworkManager && dstBufferSize)
			{
				KUInt8 mac[6] = { 0 };
				if (dstBufferSize > sizeof(mac))
					dstBufferSize = sizeof(mac);
				err = (KUInt32) mNetworkManager->GetDeviceAddress(mac, dstBufferSize);
				for (i = 0; i < dstBufferSize; i++)
					mMemory->WriteB(dstBuffer + i, mac[i]);
			}
			mProcessor->SetRegister(0, err);
			break;
		}
		case 0x0c:
			// NewtonOS wants to add a multicast address (not implemented)
			K_LOG_TRACE(Einstein::Log::Network, "TNetworkManager::AddMulticastAddress");
			break;
		case 0x0d:
			// NewtonOS wants to remove a multicast address (not implemented)
			K_LOG_TRACE(Einstein::Log::Network, "TNetworkManager::DelMulticastAddress");
			break;
		case 0x0e:
			// NewtonOS wants to know if the links are OK  (not implemented)
			K_LOG_TRACE(Einstein::Log::Network, "TNetworkManager::GetLinkIntegrity");
			break;

			// Optional services

		case 0x0f:
			// receive every packet on the network, even those that are not meant for us (not implemented)
			K_LOG_TRACE(Einstein::Log::Network, "TNetworkManager::SetPromiscuous");
			break;
		case 0x10:
			// return some number that gives the actual speed of the connection (not implemented)
			K_LOG_TRACE(Einstein::Log::Network, "TNetworkManager::GetThroughput");
			break;

			// Private Template Services

		case 0x11:
			// a regular timer that can help us poll data and monitor integrity and throughput
			// K_LOG_TRACE(Einstein::Log::Network, "TNetworkManager::TimerExpired");
			{
				// Return the time until the next tick in milliseconds.
				static KUInt32 sLastTick = 0;
				KUInt32 tick = mNetworkManager ? (KUInt32) mNetworkManager->TimerExpired()
											   : (KUInt32) TNetworkManager::kSlowTickMS;
				if (tick != sLastTick)
					TNetworkManager::Trace("tick now %u ms", (unsigned) tick);
				sLastTick = tick;
				mProcessor->SetRegister(0, tick);
			}
			break;

			// NE2000 Template driver specific

		case 0x12:
			// Initialize card (not needed?!)
			K_LOG_TRACE(Einstein::Log::Network, "TNetworkManager::InitCard");
			break;
		case 0x13:
			// Set the card info (not needed?!)
			K_LOG_TRACE(Einstein::Log::Network, "TNetworkManager::SetCardInfo");
			break;
		case 0x14: {
			// Return number of bytes in the first packet available in R0
			KUInt32 size = 0;
			if (mNetworkManager)
			{
				size = mNetworkManager->DataAvailable();
			}
			if (size)
				TNetworkManager::Trace("DataAvailable %u bytes", (unsigned) size);
			mProcessor->SetRegister(0, size);
			if (size > 0)
				K_LOG_TRACE(Einstein::Log::Network, "TNetworkManager::DataAvailable(Avail: %d)", (int) size);
			break;
		}
		case 0x15: {
			// Copy the next available packet into the buffer pointed to by R1
			KUInt32 dst = mProcessor->GetRegister(1);
			KUInt32 i, n = mProcessor->GetRegister(2);
			K_LOG_TRACE(Einstein::Log::Network, "TNetworkManager::ReceiveData (buffer=0x%08x, size=%d", (unsigned int) dst, (int) n);
			if (mNetworkManager && n)
			{
				// Only a packet of the size that DataAvailable reported
				// reaches the Newton, nothing uninitialized.
				KUInt8* buffer = (KUInt8*) malloc(n);
				if (buffer && mNetworkManager->ReceiveData(buffer, n) == 0)
				{
					for (i = 0; i < n; i++)
						mMemory->WriteB(dst + i, buffer[i]);
				}
				free(buffer);
			}
			break;
		}
		case 0x16: {
			// Print some memory location
			KUInt32 addr = mProcessor->GetRegister(0);
			KUInt32 size = (std::min)(mProcessor->GetRegister(1), 4096u), i;
			if (size && K::Log::IsEnabled(Einstein::Log::Network, K::LogLevel::Trace))
			{
				KUInt8* buffer = (KUInt8*) malloc(size);
				for (i = 0; i < size; i++)
				{
					KUInt8 v;
					mMemory->ReadB(addr + i, v);
					buffer[i] = v;
				}
				mNetworkManager->LogBuffer(buffer, size);
				free(buffer);
			}
			break;
		}

		default:
			K_LOG_WARN(Einstein::Log::Network, "TNetworkManager: Unknown native primitive %.8X (pc=%.8X)",
				(unsigned int) inInstruction,
				(unsigned int) mProcessor->GetRegister(15));
	}
}

#ifdef __APPLE__
void
TNativePrimitives::ExecuteHostiOSNativeiOS(KUInt32 inInstruction)
{
	switch (inInstruction & 0xFF)
	{
		case 0x01:
			K_LOG_TRACE(Einstein::Log::Platform, "TObjCBridgeCalls::HostGetCPUArchitecture");
			//
			mProcessor->SetRegister(0, mObjCBridgeCalls->HostGetCPUArchitecture());
			break;
		case 0x02:
			K_LOG_TRACE(Einstein::Log::Platform, "TObjCBridgeCalls::HostMakeNSInvocation");
			mProcessor->SetRegister(0,
				mObjCBridgeCalls->HostMakeNSInvocation(mProcessor->GetRegister(0),
					mProcessor->GetRegister(1),
					mProcessor->GetRegister(2)));
			break;
		case 0x03:
			K_LOG_TRACE(Einstein::Log::Platform, "TObjCBridgeCalls::HostSetInvocationTarget");
			mProcessor->SetRegister(0,
				mObjCBridgeCalls->HostSetInvocationTarget(mProcessor->GetRegister(0),
					mProcessor->GetRegister(1)));
			break;
		case 0x04:
			K_LOG_TRACE(Einstein::Log::Platform, "TObjCBridgeCalls::HostSetInvocationArgument_Object");
			mProcessor->SetRegister(0,
				mObjCBridgeCalls->HostSetInvocationArgument_Object(mProcessor->GetRegister(0), mProcessor->GetRegister(1), mProcessor->GetRegister(2)));
			break;
		case 0x05:
			K_LOG_TRACE(Einstein::Log::Platform, "TObjCBridgeCalls::HostGetInvocationReturn_Object");
			mProcessor->SetRegister(0,
				mObjCBridgeCalls->HostGetInvocationReturn_Object(mProcessor->GetRegister(0), mProcessor->GetRegister(1)));
			break;
		case 0x06:
			K_LOG_TRACE(Einstein::Log::Platform, "TObjCBridgeCalls::HostInvoke");
			mProcessor->SetRegister(0,
				mObjCBridgeCalls->HostInvoke(mProcessor->GetRegister(0)));
			break;
		case 0x07:
			K_LOG_TRACE(Einstein::Log::Platform, "TObjCBridgeCalls::HostReleaseObject");
			mProcessor->SetRegister(0,
				mObjCBridgeCalls->HostReleaseObject(mProcessor->GetRegister(0)));
			break;
		case 0x08:
			K_LOG_TRACE(Einstein::Log::Platform, "TObjCBridgeCalls::HostMakeNSString");
			mProcessor->SetRegister(0,
				mObjCBridgeCalls->HostMakeNSString(mProcessor->GetRegister(0),
					mProcessor->GetRegister(1)));
			break;
	}
}
#endif

#if defined(TARGET_UI_FLTK) || (defined(__APPLE__) && TARGET_OS_IOS)
// -------------------------------------------------------------------------- //
//  * ExecutePrinterDriverNative( KUInt32 )
// -------------------------------------------------------------------------- //
void
TNativePrimitives::ExecutePrinterDriverNative(KUInt32 inInstruction)
{
	KUInt32 ret = 0;

	switch (inInstruction & 0xFF)
	{
		case 0x01: // never called: void PDNew(DRIVERCLASSNAME *self);
			K_LOG_TRACE(Einstein::Log::Printer, "void PDNew(DRIVERCLASSNAME *self);");
			break;

		case 0x02: // void PDDelete(DRIVERCLASSNAME *self);
			K_LOG_TRACE(Einstein::Log::Printer, "void PDDelete(DRIVERCLASSNAME *self);");
			if (mPrinterManager)
				mPrinterManager->Delete(mProcessor->GetRegister(0));
			break;

		case 0x03: // NewtonErr PDOpen(DRIVERCLASSNAME *self);
			K_LOG_TRACE(Einstein::Log::Printer, "NewtonErr PDOpen(DRIVERCLASSNAME *self);");
			if (mPrinterManager)
				ret = mPrinterManager->Open(mProcessor->GetRegister(0));
			mProcessor->SetRegister(0, ret);
			break;

		case 0x04: // NewtonErr PDClose(DRIVERCLASSNAME *self);
			K_LOG_TRACE(Einstein::Log::Printer, "NewtonErr PDClose(DRIVERCLASSNAME *self);");
			if (mPrinterManager)
				ret = mPrinterManager->Close(mProcessor->GetRegister(0));
			mProcessor->SetRegister(0, ret);
			break;

		case 0x05: // NewtonErr PDOpenPage(DRIVERCLASSNAME *self);
			K_LOG_TRACE(Einstein::Log::Printer, "NewtonErr PDOpenPage(DRIVERCLASSNAME *self);");
			if (mPrinterManager)
				ret = mPrinterManager->OpenPage(mProcessor->GetRegister(0));
			mProcessor->SetRegister(0, ret);
			break;

		case 0x06: // NewtonErr PDClosePage(DRIVERCLASSNAME *self);
			K_LOG_TRACE(Einstein::Log::Printer, "NewtonErr PDClosePage(DRIVERCLASSNAME *self);");
			if (mPrinterManager)
				ret = mPrinterManager->ClosePage(mProcessor->GetRegister(0));
			mProcessor->SetRegister(0, ret);
			break;

		case 0x07: // NewtonErr PDImageBand(DRIVERCLASSNAME *self, PixelMap* theBand, const Rect* minRect);
			K_LOG_TRACE(Einstein::Log::Printer, "NewtonErr PDImageBand(DRIVERCLASSNAME *self, PixelMap* theBand, const Rect* minRect);");
			if (mPrinterManager)
				ret = mPrinterManager->ImageBand(
					mProcessor->GetRegister(0),
					mProcessor->GetRegister(1),
					mProcessor->GetRegister(2));
			mProcessor->SetRegister(0, ret);
			break;

		case 0x08: // void PDCancelJob(DRIVERCLASSNAME *self, bool asyncCancel);
			K_LOG_TRACE(Einstein::Log::Printer, "void PDCancelJob(DRIVERCLASSNAME *self, Boolean asyncCancel);");
			if (mPrinterManager)
				mPrinterManager->CancelJob(
					mProcessor->GetRegister(0),
					mProcessor->GetRegister(1));
			break;

		case 0x09: // PrProblemResolution PDIsProblemResolved(DRIVERCLASSNAME *self);
			K_LOG_TRACE(Einstein::Log::Printer, "PrProblemResolution PDIsProblemResolved(DRIVERCLASSNAME *self);");
			if (mPrinterManager)
				ret = mPrinterManager->IsProblemResolved(mProcessor->GetRegister(0));
			mProcessor->SetRegister(0, ret);
			break;

		case 0x0A: // void PDGetPageInfo(DRIVERCLASSNAME *self, PrPageInfo* info);
			K_LOG_TRACE(Einstein::Log::Printer, "void PDGetPageInfo(DRIVERCLASSNAME *self, PrPageInfo* info);");
			if (mPrinterManager)
				mPrinterManager->GetPageInfo(
					mProcessor->GetRegister(0),
					mProcessor->GetRegister(1));
			break;

		case 0x0B: // void PDGetBandPrefs(DRIVERCLASSNAME *self, DotPrinterPrefs* prefs);
			K_LOG_TRACE(Einstein::Log::Printer, "void PDGetBandPrefs(DRIVERCLASSNAME *self, DotPrinterPrefs* prefs);");
			if (mPrinterManager)
				mPrinterManager->GetBandPrefs(
					mProcessor->GetRegister(0),
					mProcessor->GetRegister(1));
			break;

		case 0x0C: // NewtonErr PDFaxEndPage(DRIVERCLASSNAME *self, long pageCount);
			K_LOG_TRACE(Einstein::Log::Printer, "NewtonErr PDFaxEndPage(DRIVERCLASSNAME *self, long pageCount);");
			if (mPrinterManager)
				ret = mPrinterManager->FaxEndPage(
					mProcessor->GetRegister(0),
					mProcessor->GetRegister(1));
			mProcessor->SetRegister(0, ret);
			break;

		default:
			K_LOG_WARN(Einstein::Log::Printer, "Unknown Printer Driver Call: 0x%08x", inInstruction);
			break;
	}
}
#else
void
TNativePrimitives::ExecutePrinterDriverNative(KUInt32 inInstruction)
{
	(void) inInstruction;
	K_LOG_TRACE(Einstein::Log::Printer, "Printer Driver Calls not supported on this platform.");
}
#endif

// -------------------------------------------------------------------------- //
//  * TransferState( TStream* )
// -------------------------------------------------------------------------- //
void
TNativePrimitives::TransferState(TStream* inStream)
{
	// The various registers.
	inStream->TransferInt32BE(mTabletCalibration.fUnknown_00);
	inStream->TransferInt32BE(mTabletCalibration.fUnknown_04);
	inStream->TransferInt32BE(mTabletCalibration.fUnknown_08);
	inStream->TransferInt32BE(mTabletCalibration.fUnknown_0C);
	inStream->TransferInt32BE(mTabletCalibration.fUnknown_10);
	inStream->TransferInt32BE(mTabletSampleRate);
	inStream->TransferByte(mInputVolume);
	inStream->TransferInt32BE(mSoundOutputBuffer1Addr, 0);
	inStream->TransferInt32BE(mSoundOutputBuffer2Addr, 0);
}

// ============================================================================== //
// Dear Sir,                                                                      //
//         I am firmly opposed to the spread of microchips either to the home or  //
// to the office,  We have more than enough of them foisted upon us in public     //
// places.  They are a disgusting Americanism, and can only result in the farmers //
// being forced to grow smaller potatoes, which in turn will cause massive un-    //
// employment in the already severely depressed agricultural industry.            //
//         Yours faithfully,                                                      //
//         Capt. Quinton D'Arcy, J.P.                                             //
//         Sevenoaks                                                              //
//                 -- Letters To The Editor, The Times of London                  //
// ============================================================================== //
