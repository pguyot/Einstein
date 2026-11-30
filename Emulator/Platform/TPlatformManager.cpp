// ==============================
// File:			TPlatformManager.cp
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

#include "TPlatformManager.h"
#include "Emulator/Log/EinsteinLog.h"

// ANSI C & POSIX
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#else
#include <dirent.h>
#endif
#include <assert.h>
#include <chrono>
#include <sys/stat.h>
#include <thread>

// K
#include <K/Streams/TStream.h>
#include <K/Threads/TMutex.h>
#include <K/Unicode/UUTF16CStr.h>

// Einstein
#include "Emulator/TARMProcessor.h"
#include "Emulator/TEmulator.h"
#include "Emulator/TInterruptManager.h"
#include "Emulator/TMemory.h"
#include "Emulator/Host/THostInfo.h"
#include "Emulator/Log/TLog.h"
#include "Emulator/PCMCIA/TLinearCard.h"
#include "Emulator/PCMCIA/TNE2000Card.h"
#include "Emulator/PCMCIA/TPCMCIAController.h"
#include "Emulator/Screen/TScreenManager.h"

#include "Emulator/Serial/TSerialPortDriver.h"

#include <algorithm>
#include <new>

// Windows headers define min and max as macros.
#undef min
#undef max

// -------------------------------------------------------------------------- //
// Constantes
// -------------------------------------------------------------------------- //

// Limits for the queues in a state file. Events and buffers only wait here
// until NewtonOS fetches them, so there are usually just a few.
static const KUInt32 kMaxSavedEvents = 65536;
static const KUInt32 kMaxSavedBuffers = 1024;
// A buffer holds a package or NewtonScript code, at most the size of the
// largest store (a 64 MB linear card).
static const KUInt32 kMaxBufferSize = 64 * 1024 * 1024;

// -------------------------------------------------------------------------- //
//  * TPlatformManager( TLog*, TScreenManager* )
// -------------------------------------------------------------------------- //
TPlatformManager::TPlatformManager(
	TScreenManager* inScreenManager) :
		mScreenManager(inScreenManager)
{
	mEventQueue = (SEvent*) ::malloc(sizeof(SEvent) * mEventQueueSize);
	mBufferQueue = (SBuffer*) ::malloc(sizeof(SBuffer) * mBufferQueueSize);
	mMutex = new TMutex();
}

// -------------------------------------------------------------------------- //
//  * ~TPlatformManager( void )
// -------------------------------------------------------------------------- //
TPlatformManager::~TPlatformManager(void)
{
	if (mDocDir)
	{
		::free(mDocDir);
	}

	if (mEventQueue)
	{
		::free(mEventQueue);
	}

	if (mBufferQueue)
	{
		KUInt32 indexQueue;
		for (indexQueue = 0; indexQueue < mBufferCount; indexQueue++)
		{
			::free((void*) mBufferQueue[indexQueue].fData);
		}
		::free(mBufferQueue);
	}

	if (mMutex)
	{
		delete mMutex;
	}
}

// -------------------------------------------------------------------------- //
//  * GetVersion()
// -------------------------------------------------------------------------- //
KUInt32
TPlatformManager::GetVersion()
{
	return 5;
}

// -------------------------------------------------------------------------- //
//  * GetNextEvent( KUInt32 )
// -------------------------------------------------------------------------- //
bool
TPlatformManager::GetNextEvent(KUInt32 outEventPAddr)
{
	bool theResult = false;

	mMutex->Lock();

	// If there are still events in the fifo, copy the next pending event
	// from Einstein space into NewtonOS space.
	KUInt32 newCCrsr = mEventQueueCCrsr;
	if (newCCrsr != mEventQueuePCrsr)
	{
		theResult = true;
		SEvent* theEvent = &mEventQueue[newCCrsr++];
		mEventQueueCCrsr = newCCrsr;

		// Copy event to Newton memory.
		KUInt32 theSize = 4;
		switch (theEvent->fType)
		{
			case kAEvent:
				theSize += 8 + theEvent->fData.aevent.fSize;
				break;
		}

		theSize = ((theSize + 3) / 4);

		KUInt32* theEventAsLongs = (KUInt32*) theEvent;
		while (theSize-- > 0)
		{
			(void) mMemory->WriteP(
				outEventPAddr,
				*theEventAsLongs++);
			outEventPAddr += 4;
		}
	}
	if (mEventQueueCCrsr == mEventQueuePCrsr)
	{
		// Reached the end.
		// Reset the cursors.
		mEventQueuePCrsr = 0;
		mEventQueueCCrsr = 0;

		// Redimension the queue.
		if (mEventQueueSize != kDEFAULTEVENTQUEUESIZE)
		{
			mEventQueueSize = kDEFAULTEVENTQUEUESIZE;
			mEventQueue = (SEvent*) ::realloc(
				mEventQueue,
				sizeof(SEvent) * mEventQueueSize);
		}
	}

	mMutex->Unlock();

	return theResult;
}

// -------------------------------------------------------------------------- //
//  * DisposeBuffer( KUInt32 )
// -------------------------------------------------------------------------- //
bool
TPlatformManager::DisposeBuffer(KUInt32 inID)
{
	bool theResult = false;

	mMutex->Lock();

	KUInt32 bufferIndex;
	for (bufferIndex = 0; bufferIndex < mBufferCount; bufferIndex++)
	{
		SBuffer* theBuffer = &mBufferQueue[bufferIndex];
		if (theBuffer->fID == inID)
		{
			// Free the buffer up.
			::free((void*) theBuffer->fData);

			// Remove the buffer from the queue.
			::memmove(
				&mBufferQueue[bufferIndex],
				(const void*) &mBufferQueue[bufferIndex + 1],
				(mBufferCount - bufferIndex) * sizeof(SBuffer));
			mBufferCount--;

			// We're done.
			theResult = true;
			break;
		}
	}

	mMutex->Unlock();

	return theResult;
}

// -------------------------------------------------------------------------- //
//  * CopyBufferData( KUInt32, KUInt32, KUInt32, KUInt32 )
// -------------------------------------------------------------------------- //
bool
TPlatformManager::CopyBufferData(
	KUInt32 inID,
	KUInt32 outVAddress,
	KUInt32 inOffset,
	KUInt32 inAmount)
{
	bool theResult = false;

	mMutex->Lock();

	KUInt32 bufferIndex;
	for (bufferIndex = 0; bufferIndex < mBufferCount; bufferIndex++)
	{
		SBuffer* theBuffer = &mBufferQueue[bufferIndex];
		if (theBuffer->fID == inID)
		{
			// Check the bounds.
			if (theBuffer->fSize < inOffset + inAmount)
			{
				break;
			}
			// Copy the data.
			if (mMemory->FastWriteBuffer(
					outVAddress,
					inAmount,
					&theBuffer->fData[inOffset]))
			{
				break;
			}

			// We're done.
			theResult = true;
			break;
		}
	}

	mMutex->Unlock();

	return theResult;
}

// -------------------------------------------------------------------------- //
//  * AddBuffer( KUInt32, const KUInt8* )
// -------------------------------------------------------------------------- //
KUInt32
TPlatformManager::AddBuffer(KUInt32 inSize, const KUInt8* inData)
{
	mMutex->Lock();

	// Get a new ID.
	KUInt32 theID = mBufferNextID++;

	// Copy the buffer.
	KUInt8* theData = (KUInt8*) ::malloc(inSize);
	::memcpy(theData, inData, inSize);

	// Increase the count.
	mBufferCount++;
	if (mBufferCount == mBufferQueueSize)
	{
		// Increase the queue size.
		mBufferQueueSize += kBUFFERQUEUESIZEINCREMENT;
		mBufferQueue = (SBuffer*) ::realloc(
			mBufferQueue,
			mBufferQueueSize * sizeof(SBuffer));
	}

	// Save the record.
	SBuffer* theNewRecord = &mBufferQueue[mBufferCount - 1];
	theNewRecord->fID = theID;
	theNewRecord->fData = theData;
	theNewRecord->fSize = inSize;

	mMutex->Unlock();

	return theID;
}

// -------------------------------------------------------------------------- //
//  * SendAEvent( EPort, KUInt32, const KUInt8* )
// -------------------------------------------------------------------------- //
void
TPlatformManager::SendAEvent(EPort inPortId, KUInt32 inSize, const KUInt8* inData)
{
	assert(inSize <= kMAXEVENTSIZE);

	mMutex->Lock();

	// Append the Event to the Einstein Platform queue
	KUInt32 newPCrsr = mEventQueuePCrsr;
	SEvent* theEvent = &mEventQueue[newPCrsr++];
	theEvent->fType = kAEvent;
	theEvent->fData.aevent.fPort = inPortId;
	theEvent->fData.aevent.fSize = inSize;
	(void) ::memcpy(theEvent->fData.aevent.fData, inData, inSize);

	// Expand the queue if there are no more entries available
	if (newPCrsr == mEventQueueSize)
	{
		mEventQueueSize += kEVENTQUEUESIZEINCREMENT;
		mEventQueue = (SEvent*) ::realloc(
			mEventQueue,
			sizeof(SEvent) * mEventQueueSize);
	}
	mEventQueuePCrsr = newPCrsr;

	// Trigger the Platform Interrupt to let NewtonOS know that a new event is pending.
	//
	// NewtonOS can only handle one interrupt at a time, so a locking mechanism ensures
	// that only one event is handled at a time.
	//
	// mQueuePreLock protects NewtonOS from repeated interrupts as soon as the current
	// interrupt is triggered until the last recursion of mQueueLockCount is unlocked.
	//
	// mQueueLockCount is a recursive lock that protects the NewtonOS interrupt routine
	// in ./Drivers/TMainPlatformDriver::InterruptHandler.cpp: TMainPlatformDriver::InterruptHandler()
	//
	// If an event is sent before NewtonOS booted, the system will lock up.
	// mQueueBootLock is initially set to protect the queue until boot is completed.
	// Pending events will be triggered when the boot lock is cleared.

	if ((mQueuePreLock == false) && (mQueueLockCount == 0) && (mQueueBootLock == 0))
	{
		mQueuePreLock = true;
		RaisePlatformInterrupt();
	}

	mMutex->Unlock();
}

// -------------------------------------------------------------------------- //
//  * SendNetworkCardEvent( void )
// -------------------------------------------------------------------------- //
void
TPlatformManager::SendNetworkCardEvent(void)
{
	static TNE2000Card* theCard = NULL;

	// FIXME: Change check mark in Menu.
	if (mMemory)
	{
		TPCMCIAController* theController = mMemory->GetPCMCIAController(0);
		if (theController)
		{
			if (theCard == 0L)
			{
				theCard = new TNE2000Card();
				theController->InsertCard(theCard);
			} else
			{
				theController->RemoveCard();
				theCard = NULL;
			}
		}
	}
}

/**
 * Insert or replace a PCCard in a given slot, or remove a PCCard
 */
int
TPlatformManager::InsertPCCard(KUInt32 inSLot, TPCMCIACard* inCard)
{
	if (!mMemory)
		return -1;

	TPCMCIAController* controller = mMemory->GetPCMCIAController(inSLot);
	if (!controller)
		return -1;

	bool doPause = (controller->CurrentCard() != nullptr) && (inCard != nullptr);

	if (controller->CurrentCard())
	{
		controller->RemoveCard();
	}

	if (doPause)
		std::this_thread::sleep_for(std::chrono::seconds(3));

	if (inCard)
	{
		controller->InsertCard(inCard);
	}

	return 0;
}

// -------------------------------------------------------------------------- //
//  * GetPCCard( KUInt32 )
// -------------------------------------------------------------------------- //
TPCMCIACard*
TPlatformManager::GetPCCard(KUInt32 inSlot)
{
	if (!mMemory)
		return nullptr;
	if (inSlot > 1)
		return nullptr;

	TPCMCIAController* controller = mMemory->GetPCMCIAController(inSlot);
	if (!controller)
		return nullptr;

	return controller->CurrentCard();
}

// -------------------------------------------------------------------------- //
//  * SendPowerSwitchEvent( void )
// -------------------------------------------------------------------------- //
void
TPlatformManager::SendPowerSwitchEvent(void)
{
	if (mPowerOn)
	{
		KUInt32 thePowerSwitchEvent[3];
		thePowerSwitchEvent[0] = 'newt';
		thePowerSwitchEvent[1] = 'pg&e';
		thePowerSwitchEvent[2] = 'powr';

		SendAEvent(kPowerPort, sizeof(thePowerSwitchEvent), (KUInt8*) thePowerSwitchEvent);
	} else
	{
		// Just wake the system with an interrupt.
		RaisePlatformInterrupt();
	}
}

// -------------------------------------------------------------------------- //
//  * SendBacklightEvent( void )
// -------------------------------------------------------------------------- //
void
TPlatformManager::SendBacklightEvent(void)
{
	KUInt32 theBacklightEvent[3];
	theBacklightEvent[0] = 'newt';
	theBacklightEvent[1] = 'pg&e';
	theBacklightEvent[2] = 'bklt';

	SendAEvent(kPowerPort, sizeof(theBacklightEvent), (KUInt8*) theBacklightEvent);
}

// -------------------------------------------------------------------------- //
//  * SendKeyEvent( KUInt32, KUInt8, KUInt32 )
// -------------------------------------------------------------------------- //
void
TPlatformManager::SendKeyEvent(KUInt32 inType, KUInt8 inKeyCode, KUInt32 /* when */)
{
	KUInt32 theKeyEvent[11];
	theKeyEvent[0] = 'newt';
	theKeyEvent[1] = 'idle';
	theKeyEvent[2] = 'keyb';
	theKeyEvent[3] = inType;
	theKeyEvent[4] = 0x00000001; // ?
	theKeyEvent[5] = inKeyCode;
	theKeyEvent[6] = 0x00000001; // ?
	theKeyEvent[7] = 0x00000000; // ?
	theKeyEvent[8] = 0x00000000; // ?
	theKeyEvent[9] = 0x00000000; // ?
	theKeyEvent[10] = 0x00000000; // ?

	SendAEvent(kNewtPort, sizeof(theKeyEvent), (KUInt8*) theKeyEvent);
}

// -------------------------------------------------------------------------- //
//  * RaisePlatformInterrupt( void )
// -------------------------------------------------------------------------- //
void
TPlatformManager::RaisePlatformInterrupt(void)
{
	// Use the power switch interrupt.
	mInterruptManager->RaiseGPIO(0x00000001);
}

// -------------------------------------------------------------------------- //
//  * PowerOff( void )
// -------------------------------------------------------------------------- //
void
TPlatformManager::PowerOff(void)
{
	mPowerOn = false;
	if (mScreenManager)
	{
		mScreenManager->PowerOff();
	}
}

// -------------------------------------------------------------------------- //
//  * PowerOn( void )
// -------------------------------------------------------------------------- //
void
TPlatformManager::PowerOn(void)
{
	mPowerOn = true;
	if (mScreenManager)
	{
		mScreenManager->PowerOn();
	}
}

// -------------------------------------------------------------------------- //
//  * TransferState( TStream* )
// -------------------------------------------------------------------------- //
// The queues are saved by content: the pending events and buffers. Their
// capacity is a detail of this process and is not saved.
void
TPlatformManager::TransferState(TStream* inStream)
{
	// The UI and sound threads add events at any time. The guard unlocks the
	// mutex when we leave, even if reading fails with an exception.
	struct SUnlockGuard {
		TMutex* fMutex;
		~SUnlockGuard() { fMutex->Unlock(); }
	};
	mMutex->Lock();
	SUnlockGuard theUnlockGuard { mMutex };

	// Power state, and the locks shared with the platform driver in NewtonOS.
	// A reset powers on, empties the queues, and locks the queue until
	// NewtonOS finished booting again, as at startup.
	bool thePowerOn = mPowerOn;
	inStream->TransferBoolean(thePowerOn, true);
	inStream->TransferBoolean(mQueuePreLock, false);
	inStream->TransferInt32BE(mQueueLockCount, 0);
	inStream->TransferInt32BE(mQueueBootLock, 1);
	inStream->TransferInt32BE(mBufferNextID);

	// Events that NewtonOS did not fetch yet.
	KUInt32 theEventCount = mEventQueuePCrsr - mEventQueueCCrsr;
	inStream->TransferInt32BE(theEventCount, 0);
	inStream->CheckLimit(theEventCount, kMaxSavedEvents, "the number of platform events");
	if (inStream->IsReading() || inStream->IsResetting())
	{
		if (theEventCount >= mEventQueueSize)
		{
			KUInt32 theNewSize = theEventCount + kEVENTQUEUESIZEINCREMENT;
			SEvent* theNewQueue = (SEvent*) ::realloc(mEventQueue, sizeof(SEvent) * theNewSize);
			if (theNewQueue == nullptr)
				throw std::bad_alloc();
			mEventQueue = theNewQueue;
			mEventQueueSize = theNewSize;
		}
		// The loop below counts the events that were read completely, so a
		// failed load leaves no half-read event in the queue.
		mEventQueueCCrsr = 0;
		mEventQueuePCrsr = inStream->IsReading() ? 0 : theEventCount;
	}
	for (KUInt32 indexEvent = 0; indexEvent < theEventCount; indexEvent++)
	{
		SEvent* theEvent = &mEventQueue[mEventQueueCCrsr + indexEvent];
		KUInt32 theType = theEvent->fType;
		KUInt32 thePort = theEvent->fData.aevent.fPort;
		inStream->TransferInt32BE(theType);
		inStream->TransferInt32BE(thePort);
		KUInt32 theSize = theEvent->fData.aevent.fSize;
		inStream->TransferInt32BE(theSize);
		inStream->CheckDataSize(theSize, kMAXEVENTSIZE, "the size of a platform event");
		theEvent->fType = (EEventType) theType;
		theEvent->fData.aevent.fPort = (EPort) thePort;
		theEvent->fData.aevent.fSize = theSize;
		inStream->Transfer(theEvent->fData.aevent.fData, &theSize);
		if (inStream->IsReading())
			mEventQueuePCrsr++;
	}

	// Buffers that NewtonOS did not fetch yet.
	KUInt32 theBufferCount = mBufferCount;
	inStream->TransferInt32BE(theBufferCount, 0);
	inStream->CheckLimit(theBufferCount, kMaxSavedBuffers, "the number of platform buffers");
	if (inStream->IsReading() || inStream->IsResetting())
	{
		for (KUInt32 indexBuffer = 0; indexBuffer < mBufferCount; indexBuffer++)
			::free((void*) mBufferQueue[indexBuffer].fData);
		mBufferCount = 0;
		if (theBufferCount >= mBufferQueueSize)
		{
			KUInt32 theNewSize = theBufferCount + kBUFFERQUEUESIZEINCREMENT;
			SBuffer* theNewQueue = (SBuffer*) ::realloc(mBufferQueue, sizeof(SBuffer) * theNewSize);
			if (theNewQueue == nullptr)
				throw std::bad_alloc();
			mBufferQueue = theNewQueue;
			mBufferQueueSize = theNewSize;
		}
		// No stale pointers if reading fails halfway.
		for (KUInt32 indexBuffer = 0; indexBuffer < theBufferCount; indexBuffer++)
		{
			mBufferQueue[indexBuffer].fData = nullptr;
			mBufferQueue[indexBuffer].fSize = 0;
		}
		mBufferCount = theBufferCount;
	}
	for (KUInt32 indexBuffer = 0; indexBuffer < theBufferCount; indexBuffer++)
	{
		SBuffer* theBuffer = &mBufferQueue[indexBuffer];
		inStream->TransferInt32BE(theBuffer->fID);
		KUInt32 theSize = theBuffer->fSize;
		inStream->TransferInt32BE(theSize);
		if (inStream->IsReading())
		{
			inStream->CheckDataSize(theSize, kMaxBufferSize, "the size of a platform buffer");
			theBuffer->fData = (const KUInt8*) ::calloc(1, std::max(theSize, (KUInt32) 1));
			if (theBuffer->fData == nullptr)
				throw std::bad_alloc();
			theBuffer->fSize = theSize;
		}
		inStream->Transfer((void*) theBuffer->fData, &theSize);
	}

	if (inStream->IsReading() || inStream->IsResetting())
		mPowerOn = thePowerOn;
}

// -------------------------------------------------------------------------- //
//  * LockEventQueue( void )
// -------------------------------------------------------------------------- //
void
TPlatformManager::LockEventQueue(void)
{
	mMutex->Lock();
	mQueueLockCount++;
	mMutex->Unlock();
}

// -------------------------------------------------------------------------- //
//  * UnlockEventQueue( void )
// -------------------------------------------------------------------------- //
void
TPlatformManager::UnlockEventQueue(void)
{
	mMutex->Lock();

	// mQueueLockCount should never be less than or equal to zero. If it is, we called
	// Unlock() more often than Lock(), which may trigger severe bugs
	assert(mQueueLockCount > 0);

	mQueueLockCount--;

	// as soon as the lock is completely unlocked, we can trigger more pending interrupts
	if (mQueueLockCount == 0 && mQueueBootLock == 0)
	{
		// allow Einstein to trigger new interrupts
		mQueuePreLock = false;

		// check if there are more platform events pending
		if (mEventQueuePCrsr != mEventQueueCCrsr)
		{
			// no further interrupts may be triggered
			mQueuePreLock = true;

			// trigger another interrupt that will take care of handling remaining events
			RaisePlatformInterrupt();
		}
	}

	mMutex->Unlock();
}

// -------------------------------------------------------------------------- //
//  * UnlockQueueBootLock()
// -------------------------------------------------------------------------- //
void
TPlatformManager::UnlockQueueBootLock()
{
	if (mQueueBootLock)
	{
		LockEventQueue();
		mMutex->Lock();
		mQueueBootLock = 0;
		mMutex->Unlock();
		UnlockEventQueue();
	}
}

// -------------------------------------------------------------------------- //
//  * IsQueueBootLocked()
// -------------------------------------------------------------------------- //
bool
TPlatformManager::IsQueueBootLocked() const
{
	mMutex->Lock();
	bool locked = (mQueueBootLock != 0);
	mMutex->Unlock();
	return locked;
}

// -------------------------------------------------------------------------- //
//  * ResetEventQueueLocks()
// -------------------------------------------------------------------------- //
void
TPlatformManager::ResetEventQueueLocks()
{
	mMutex->Lock();
	mQueuePreLock = false;
	mQueueLockCount = 0;
	mQueueBootLock = 1;
	mBootCount++;
	mMutex->Unlock();
}

// -------------------------------------------------------------------------- //
//  * GetUserInfo( EUserInfoSel, KUInt32, KUInt32 )
// -------------------------------------------------------------------------- //
KUInt32
TPlatformManager::GetUserInfo(
	EUserInfoSel inSelector,
	KUInt32 inBufferSize,
	KUInt32 outAddress) const
{
	const KUInt16* theString = THostInfo::GetHostInfo()->GetUserInfo(inSelector);
	size_t theSize = (UUTF16CStr::StrLen(theString) + 1) * sizeof(KUInt16);

	// Write the string.
	if (outAddress != 0)
	{
		if (inBufferSize < theSize)
		{
			theSize = inBufferSize;
		}
		mMemory->FastWriteBuffer(
			outAddress,
			(KUInt32) theSize,
			(const KUInt8*) theString);
	}

	return (KUInt32) theSize;
}

// -------------------------------------------------------------------------- //
//  * GetHostTimeZone( void )
// -------------------------------------------------------------------------- //
int
TPlatformManager::GetHostTimeZone(void) const
{
	return THostInfo::GetHostInfo()->GetHostTimeZone();
}

// -------------------------------------------------------------------------- //
//  * SendBufferAEvent( EPort, KUInt32, KUInt32, KUInt32, KUInt32, const KUInt8* )
// -------------------------------------------------------------------------- //
void
TPlatformManager::SendBufferAEvent(
	EPort inPortId,
	KUInt32 inClass,
	KUInt32 inID,
	KUInt32 inDataClass,
	KUInt32 inSize,
	const KUInt8* inData)
{
	SEinsteinBufferEvent theEvent;
	theEvent.fEventClass = inClass;
	theEvent.fEventID = inID;
	theEvent.fDataClass = inDataClass;
	theEvent.fSize = inSize;
	theEvent.fBufferID = AddBuffer(inSize, inData);

	SendAEvent(
		inPortId,
		sizeof(theEvent),
		(const KUInt8*) &theEvent);
}

// -------------------------------------------------------------------------- //
//  * EvalNewtonScript( const char* )
// -------------------------------------------------------------------------- //
void
TPlatformManager::EvalNewtonScript(const char* inNewtonScriptCode)
{
#ifdef TARGET_UI_FLTK
	size_t srcLen = UUTF16CStr::StrLen((KUInt8*) inNewtonScriptCode);
	size_t dstLen = 0;

	KUInt16* utf16buf = (KUInt16*) malloc((srcLen + 1) * sizeof(KUInt16));
	KUInt8* macBuf = (KUInt8*) malloc(srcLen + 1);

	UUTF16CStr::FromUTF8((KUInt8*) inNewtonScriptCode, utf16buf, srcLen + 1);
	UUTF16CStr::ToISO88591(utf16buf, macBuf, srcLen + 1, &dstLen);

	SendBufferAEvent(
		kNewtPort,
		kEinsteinNSEventClass,
		kEventRuntimeWithSData,
		kNewtonScriptEvalData,
		(KUInt32) dstLen,
		(const KUInt8*) macBuf);

	free(utf16buf);
	free(macBuf);
#else
	SendBufferAEvent(
		kNewtPort,
		kEinsteinNSEventClass,
		kEventRuntimeWithSData,
		kNewtonScriptEvalData,
		(KUInt32)::strlen(inNewtonScriptCode),
		(const KUInt8*) inNewtonScriptCode);
#endif
}

// -------------------------------------------------------------------------- //
//  * InstallPackage(const KUInt8* inPackageData, KUInt32 inPackageSize)
// -------------------------------------------------------------------------- //
void
TPlatformManager::InstallPackage(const KUInt8* inPackageData, KUInt32 inPackageSize)
{
	// TODO: we should probably do some basic check if this is really package data
	// TODO: we should return meaningful error codes, so the app can inform the user
	SendBufferAEvent(kNewtPort,
		kEinsteinNSEventClass,
		kEventRuntimeWithSData,
		kPackageInstallData,
		inPackageSize,
		inPackageData);
}

// -------------------------------------------------------------------------- //
//  * InstallPackage( const char* )
// -------------------------------------------------------------------------- //
void
TPlatformManager::InstallPackage(const char* inPackagePath)
{
	K_LOG_INFO(Einstein::Log::Platform, "Installing package '%s'", inPackagePath);
	// Open the package.
	FILE* thePackageFile = ::fopen(inPackagePath, "rb");
	if (thePackageFile != NULL)
	{
		// Read it entirely.
		(void) ::fseek(thePackageFile, 0, SEEK_END);
		long theSize = ::ftell(thePackageFile);
		::rewind(thePackageFile);

		KUInt8* theBuffer = (KUInt8*) ::malloc(theSize);
		if (((long) ::fread(theBuffer, sizeof(KUInt8), theSize, thePackageFile)) != theSize)
		{
			K_LOG_ERROR(Einstein::Log::Platform, "Problem while reading '%s'", inPackagePath);
		} else
		{
			InstallPackage(theBuffer, (KUInt32) theSize);
		}

		(void) ::fclose(thePackageFile);
		::free(theBuffer);
	} else
	{
		K_LOG_ERROR(Einstein::Log::Platform, "Cannot open package '%s'", inPackagePath);
	}
}

// -------------------------------------------------------------------------- //
//  * InstallNewPackages( const char* )
// --------------------------------------------------------------------------
void
TPlatformManager::InstallNewPackages(const char* inPackageDir)
{
#ifndef _WIN32
	// -- find the directory
	if (!inPackageDir)
		inPackageDir = mDocDir;

	if (!inPackageDir)
	{
		K_LOG_DEBUG(Einstein::Log::Platform, "TPlatformManager::InstallNewPackages: No package directory specified, skipping.");
		return;
	}

	DIR* dir = opendir(inPackageDir);

	if (!dir)
	{
		K_LOG_WARN(Einstein::Log::Platform, "TPlatformManager::InstallNewPackages: Can't open package directory: '%s'", inPackageDir);
		return;
	}

	// -- find the last installation date
	char buf[2048];
	snprintf(buf, 2047, "%s/.lastInstall", inPackageDir);
	struct stat lastInstall;
	int statErr = ::stat(buf, &lastInstall);
	K_LOG_DEBUG(Einstein::Log::Platform, "TPlatformManager: checking for new packages");

	// -- run the directory and install every file that is newer than lastInstall
	struct dirent* de;
	while ((de = readdir(dir)))
	{
		if (de->d_type == DT_REG)
		{
			const char* dot = strrchr(de->d_name, '.');
			if (dot && strcasecmp(dot, ".pkg") == 0 && strncmp(de->d_name, "._", 2) != 0)
			{
				K_LOG_TRACE(Einstein::Log::Platform, "TPlatformManager: Checking '%s'", de->d_name);
				struct stat pkgStat;
				snprintf(buf, 2047, "%s/%s", inPackageDir, de->d_name);
				if (::stat(buf, &pkgStat) < 0)
					continue;
				if (statErr >= 0
					&& pkgStat.st_mtime < lastInstall.st_mtime
					&& pkgStat.st_ctime < lastInstall.st_mtime)
					continue;
				K_LOG_INFO(Einstein::Log::Platform, "TPlatformManager: Installing '%s'", de->d_name);
				InstallPackage(buf);
			}
		}
	}
	closedir(dir);

	// -- update the modification data
	K_LOG_DEBUG(Einstein::Log::Platform, "TPlatformManager: updating last package installation date");
	snprintf(buf, 2047, "%s/.lastInstall", inPackageDir);
	FILE* f = fopen(buf, "wb");
	if (f)
		fclose(f);
#endif
}

// -------------------------------------------------------------------------- //
//  * OpenEinsteinMenu()
// -------------------------------------------------------------------------- //
void
TPlatformManager::OpenEinsteinMenu()
{
	// mScreenManager->OpenEinsteinMenu();
}

// -------------------------------------------------------------------------- //
//  * SetDocDir()
// -------------------------------------------------------------------------- //
void
TPlatformManager::SetDocDir(const char* inDocDir)
{
	if (mDocDir)
		::free(mDocDir);
	mDocDir = strdup(inDocDir);
}

/**
 NewtonOS can call this method to get access into the Einstein system.
 The NTK project must link with NTKGlue.ntkc which provides access to Einstein
 by calling <tt>call Einstein.Platform with ('command, args);</tt> .

 \a arg0 is a Newt symbol that indicates the function call,
 \a arg1 depends on the function call and can be just a value, or an Array
 or a Frame of values. This call can return complex values by using
 Newton ROM functions at known locations (as set by Apple) to create
 Binary Objects like Text or Reals, and if multiple values are need,
 by building Arrays and Frames.

 \param inRcvr the receiver of this call, so basically the calling function
 \param inArg0 a symbol that declares the Einstein command that we want to call
 \param inArg1 the argument fo the call as a NewtonRef
 \return the result of the call as a NewtonRef

 \see TNewt
 */
NewtRef
TPlatformManager::NewtonScriptCall(TNewt::RefArg inRcvr, TNewt::RefArg inArg0, TNewt::RefArg inArg1)
{
	using namespace TNewt;

	NewtRef arg0 = inArg0.Ref();
	if (TNewt::RefIsSymbol(arg0))
	{
		char sym[64] = { 0 };
		if (TNewt::SymbolToLowerCaseCString(arg0, sym, 64))
		{
			auto it = CallMap.find(sym);
			if (it != CallMap.end())
			{
				PlatformCall call = it->second;
				return call(inRcvr, inArg1);
			} else
			{
				TNewt::SymbolToCString(arg0, sym, 64);
				K_LOG_WARN(Einstein::Log::Platform, "WARNING: TPlatformManager::NewtonScriptCall: Unknown command: %s", sym);
				return TNewt::MakeInt(kNSErrUndefinedMethod);
			}
		}
	} else
	{
		K_LOG_WARN(Einstein::Log::Platform, "WARNING: TPlatformManager::NewtonScriptCall: First argument must be a symbol: 0x%08x", arg0);
	}
	return TNewt::MakeInt(kNSErrNotASymbol);
}

// ====================================================================== //
// Nurse Donna:    Oh, Groucho, I'm afraid I'm gonna wind up an old maid. //
// Groucho:        Well, bring her in and we'll wind her up together.     //
// Nurse Donna:    Do you believe in computer dating?                     //
// Groucho:        Only if the computers really love each other.          //
// ====================================================================== //
