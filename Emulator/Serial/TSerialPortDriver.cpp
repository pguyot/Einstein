// ==============================
// File:			TSerialPortDriver.cp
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

#include "TSerialPortDriver.h"

#include "Emulator/Log/TFileLog.h"
#include "Emulator/Log/TStdOutLog.h"

// POSIX
#include <csignal>
#include <cstring>
#include <sys/types.h>

#ifndef _WIN32
#include <sys/time.h>
#include <unistd.h>
#endif

#include "Emulator/TDMAManager.h"
#include "Emulator/TInterruptManager.h"
#include "Emulator/Log/EinsteinLog.h"
#include "Emulator/Log/TLog.h"

#include "Emulator/TEmulator.h"

// -------------------------------------------------------------------------- //
// Constantes
// -------------------------------------------------------------------------- //

// -------------------------------------------------------------------------- //
//  * TSerialPortDriver( TLog*, ELocationID )
// -------------------------------------------------------------------------- //
TSerialPortDriver::TSerialPortDriver(
	TSerialPorts::EPortIndex inPortIx) :
		mNewtPortIndex(inPortIx)
{
	K_LOG_DEBUG(Einstein::Log::Serial, "TSerialPortDriver initializing for port %d", mNewtPortIndex);
}

// -------------------------------------------------------------------------- //
//  * ~TSerialPortDriver( void )
// -------------------------------------------------------------------------- //
TSerialPortDriver::~TSerialPortDriver() = default;

// -------------------------------------------------------------------------- //
//  * WriteRegister( KUInt32, KUInt8 )
// -------------------------------------------------------------------------- //
void
TSerialPortDriver::WriteRegister(KUInt32 inOffset, KUInt8 inValue)
{
	K_LOG_TRACE(Einstein::Log::Serial, "[%d] - Write %.2X to serial register %.4X", mNewtPortIndex, inValue, inOffset);
}

// -------------------------------------------------------------------------- //
//  * ReadRegister( KUInt32 )
// -------------------------------------------------------------------------- //
KUInt8
TSerialPortDriver::ReadRegister(KUInt32 inOffset)
{
	KUInt8 theResult = 0;
	if (inOffset == 0x4400)
	{
		// Both buffers are empty for now.
		// We also don't want a beacon.
		theResult = 0x80;
	} else if (inOffset == 0x4800)
	{
		// RxEOF
		//		theResult = 0x80;
		//		TDebugger::BreakInDebugger();
	} else
	{
		//		TDebugger::BreakInDebugger();
		K_LOG_WARN(
			Einstein::Log::Serial,
			"[%d] - Read unknown serial register %.4X : %.2X",
			mNewtPortIndex,
			(unsigned int) inOffset,
			(unsigned int) theResult);
	}

	return theResult;
}

// -------------------------------------------------------------------------- //
//  * ReadDMARegister( KUInt32, KUInt32, KUInt32 )
// -------------------------------------------------------------------------- //
KUInt32
TSerialPortDriver::ReadDMARegister(KUInt32 inBank, KUInt32 inChannel, KUInt32 inRegister)
{
	KUInt32 theResult = 0L;
	K_LOG_TRACE(
		Einstein::Log::Serial,
		"[%d] - Read DMA register %i.%i for channel %i : %.8X",
		mNewtPortIndex,
		(int) inBank,
		(int) inRegister, (int) inChannel,
		(unsigned int) theResult);
	return theResult;
}

// -------------------------------------------------------------------------- //
//  * WriteDMARegister( KUInt32, KUInt32, KUInt32, KUInt32 )
// -------------------------------------------------------------------------- //
void
TSerialPortDriver::WriteDMARegister(KUInt32 inBank, KUInt32 inChannel, KUInt32 inRegister, KUInt32 inValue)
{
	K_LOG_TRACE(
		Einstein::Log::Serial,
		"[%d] - Write DMA bank %i, channel %i, register %i : %.8X",
		mNewtPortIndex,
		(int) inBank,
		(int) inChannel, (int) inRegister,
		(unsigned int) inValue);
}

// ================================================================== //
// We are experiencing system trouble -- do not adjust your terminal. //
// ================================================================== //
