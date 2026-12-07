// ==============================
// File:			TInputManager.cpp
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

#include "TInputManager.h"

// K
#include <K/Streams/TStream.h>

// Einstein
#include "Emulator/TInterruptManager.h"
#include "Emulator/Platform/TPlatformManager.h"

namespace {
constexpr KUInt32 kPenDownSample = 0x0000000D;
constexpr KUInt32 kPenUpSample = 0x0000000E;
}

// -------------------------------------------------------------------------- //
//  * TInputManager( TInterruptManager*, TPlatformManager* )
// -------------------------------------------------------------------------- //
TInputManager::TInputManager(
	TInterruptManager* inInterruptManager,
	TPlatformManager* inPlatformManager,
	const TScreenManager* inScreenManager /* = nullptr */) :
		mInterruptManager(inInterruptManager),
		mPlatformManager(inPlatformManager),
		mScreenManager(inScreenManager)
{
}

// -------------------------------------------------------------------------- //
//  * WakeUpTablet( void )
// -------------------------------------------------------------------------- //
void
TInputManager::WakeUpTablet(void)
{
	mBypassTablet = false;
	mTabletIsDown = false;
	mPenIsDown = false;
}

// -------------------------------------------------------------------------- //
//  * ShutDownTablet( void )
// -------------------------------------------------------------------------- //
void
TInputManager::ShutDownTablet(void)
{
	mBypassTablet = true;
	mTabletIsDown = true;
}

// -------------------------------------------------------------------------- //
//  * StartBypassTablet( void )
// -------------------------------------------------------------------------- //
void
TInputManager::StartBypassTablet(void)
{
	mBypassTablet = true;
}

// -------------------------------------------------------------------------- //
//  * StopBypassTablet( void )
// -------------------------------------------------------------------------- //
void
TInputManager::StopBypassTablet(void)
{
	mBypassTablet = false;
	mPenIsDown = false;
}

// -------------------------------------------------------------------------- //
//  * GetTabletState( void ) const
// -------------------------------------------------------------------------- //
TInputManager::ETabletState
TInputManager::GetTabletState(void) const
{
	if (mTabletIsDown)
	{
		return kTabletIsOff;
	} else if (mBypassTablet)
	{
		return kTabletIsBypassed;
	} else if (mPenIsDown)
	{
		return kPenIsDown;
	} else
	{
		return kPenIsUp;
	}
}

// -------------------------------------------------------------------------- //
//  * PenDown( KUInt16, KUInt16, KUInt8, KUInt32 )
// -------------------------------------------------------------------------- //
void
TInputManager::PenDown(
	KUInt16 inXCoord,
	KUInt16 inYCoord,
	KUInt8 inPressure /* = 4 */,
	KUInt32 inTimeInTicks /* = 0 */)
{
	KUInt16 theXCoord = inXCoord;
	KUInt16 theYCoord = inYCoord;
	if (mScreenManager)
	{
		mScreenManager->MapScreenPoint(theXCoord, theYCoord, mTabletOrientation);
	}

	// Limit: 2048x2048.
	if (!mPenIsDown)
	{
		InsertSample(kPenDownSample, inTimeInTicks);
		mPenIsDown = true;
	}
	KUInt32 theSampleRecord = (theXCoord & 0x7FF) << 21
		| (theYCoord & 0x7FF) << 7
		| (inPressure & 0x0F);
	InsertSample(theSampleRecord, inTimeInTicks);
}

// -------------------------------------------------------------------------- //
//  * PenUp( KUInt32 )
// -------------------------------------------------------------------------- //
void
TInputManager::PenUp(KUInt32 inTimeInTicks /* = 0 */)
{
	if (mPenIsDown)
	{
		InsertSample(kPenUpSample, inTimeInTicks);
		mPenIsDown = false;
	}
}

// -------------------------------------------------------------------------- //
//  * GetSample( KUInt32*, KUInt32* )
// -------------------------------------------------------------------------- //
bool
TInputManager::GetSample(
	KUInt32* outPackedSample,
	KUInt32* outTimeInTicks)
{
	bool theResult = false;
	KUInt32 newCCrsr = mTabletBufCCrsr;
	if (newCCrsr != mTabletBufPCrsr)
	{
		theResult = true;
		*outPackedSample = mTabletBuffer[newCCrsr++];
		*outTimeInTicks = mTabletBuffer[newCCrsr++];
		if (newCCrsr == kTabletBufferSize)
		{
			newCCrsr = 0;
		}
		mTabletBufCCrsr = newCCrsr;
	}

	return theResult;
}

// -------------------------------------------------------------------------- //
//  * InsertSample( KUInt32, KUInt32 )
// -------------------------------------------------------------------------- //
void
TInputManager::InsertSample(
	KUInt32 inPackedSample,
	KUInt32 inTimeInTicks /* = 0 */)
{
	if (!mBypassTablet)
	{
		KUInt32 newPCrsr = mTabletBufPCrsr;
		mTabletBuffer[newPCrsr++] = inPackedSample;
		mTabletBuffer[newPCrsr++] = inTimeInTicks;
		if (newPCrsr == kTabletBufferSize)
		{
			newPCrsr = 0;
		}
		mTabletBufPCrsr = newPCrsr;

		// Tell the driver.
		RaiseTabletInterrupt();
	}
}

// -------------------------------------------------------------------------- //
//  * RaiseTabletInterrupt( void ) const
// -------------------------------------------------------------------------- //
void
TInputManager::RaiseTabletInterrupt(void) const
{
	if (mInterruptManager)
	{
		mInterruptManager->RaiseInterrupt(TInterruptManager::kTabletIntMask);
	}
}

// -------------------------------------------------------------------------- //
//  * KeyDown( KUInt8 )
// -------------------------------------------------------------------------- //
void
TInputManager::KeyDown(KUInt8 inKeyCode)
{
	if (mPlatformManager)
	{
		mPlatformManager->SendKeyEvent(kKeyDownEventType, inKeyCode);
	}
}

// -------------------------------------------------------------------------- //
//  * KeyUp( KUInt8 )
// -------------------------------------------------------------------------- //
void
TInputManager::KeyUp(KUInt8 inKeyCode)
{
	if (mPlatformManager)
	{
		mPlatformManager->SendKeyEvent(kKeyUpEventType, inKeyCode);
	}
}

// -------------------------------------------------------------------------- //
//  * KeyRepeat( KUInt8 )
// -------------------------------------------------------------------------- //
void
TInputManager::KeyRepeat(KUInt8 inKeyCode)
{
	if (mPlatformManager)
	{
		mPlatformManager->SendKeyEvent(kKeyRepeatEventType, inKeyCode);
	}
}

// -------------------------------------------------------------------------- //
//  * TransferState( TStream* )
// -------------------------------------------------------------------------- //
void
TInputManager::TransferState(TStream* inStream)
{
	inStream->TransferBoolean(mBypassTablet);
	inStream->TransferBoolean(mTabletIsDown, false);
	inStream->TransferBoolean(mPenIsDown, false);
	inStream->TransferInt32BE(mTabletSampleRate);
	KUInt32 t = mTabletOrientation;
	inStream->TransferInt32BE(t);
	inStream->CheckLimit(t, TScreenManager::kOrientation_AppleLeft, "the tablet orientation");
	mTabletOrientation = (EOrientation) t;

	// Pen samples that NewtonOS did not fetch yet (ring buffer).
	inStream->TransferInt32ArrayBE(mTabletBuffer.data(), kTabletBufferSize, 0);
	KUInt32 theCCrsr = mTabletBufCCrsr;
	KUInt32 thePCrsr = mTabletBufPCrsr;
	inStream->TransferInt32BE(theCCrsr, 0);
	inStream->TransferInt32BE(thePCrsr, 0);
	inStream->CheckLimit(theCCrsr, kTabletBufferSize - 1, "the pen sample read position");
	inStream->CheckLimit(thePCrsr, kTabletBufferSize - 1, "the pen sample write position");
	mTabletBufCCrsr = theCCrsr;
	mTabletBufPCrsr = thePCrsr;
}
