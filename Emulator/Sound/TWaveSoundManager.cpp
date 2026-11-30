// ==============================
// File:			TWaveSoundManager.cp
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
#include "TWaveSoundManager.h"

// ANSI C & POSIX
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>

// K
#include <K/Defines/UByteSex.h>
#include <K/Misc/TCircleBuffer.h>
#include <K/Threads/TMutex.h>

// Einstein.
#include "Emulator/TMemory.h"
#include "Emulator/Log/EinsteinLog.h"

// -------------------------------------------------------------------------- //
// Constantes
// -------------------------------------------------------------------------- //

// -------------------------------------------------------------------------- //
//  * TWaveSoundManager( TLog* )
// -------------------------------------------------------------------------- //
TWaveSoundManager::TWaveSoundManager(void/* = nullptr */) :
		TSoundManager(),
		waveOut(0L),
		noWaveOut(false),
		playNext(0),
		nextAvailable(0),
		isPlaying(false),
		volume(32768),
		mutex(0L),
		doneEvent(0L),
		doneThread(0L),
		quitDoneThread(false)
{
	mutex = new TMutex();
	K_LOG_TRACE(Einstein::Log::Sound, "v WAVE constructor");
	mutex->Lock();
	for (int i = 0; i < NWaveBuffer; i++)
		initWaveBuffer(i);
	mutex->Unlock();
	doneEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
	doneThread = new std::thread(&TWaveSoundManager::doneThreadEntry, this);
	K_LOG_TRACE(Einstein::Log::Sound, "^ WAVE constructor");
}

// -------------------------------------------------------------------------- //
//  * ~TWaveSoundManager( void )
// -------------------------------------------------------------------------- //
TWaveSoundManager::~TWaveSoundManager(void)
{
	K_LOG_TRACE(Einstein::Log::Sound, "v WAVE destructor");
	StopOutput();

	quitDoneThread = true;
	SetEvent(doneEvent);
	doneThread->join();
	delete doneThread;

	mutex->Lock();
	for (int i = 0; i < NWaveBuffer; i++)
		freeWaveBuffer(i);
	mutex->Unlock();

	if (waveOut)
		waveOutClose(waveOut);
	CloseHandle(doneEvent);

	delete mutex;

	K_LOG_TRACE(Einstein::Log::Sound, "^ WAVE destructor");
}

// -------------------------------------------------------------------------- //
//  * ScheduleOutput( const KUInt8*, KUInt32 )
// -------------------------------------------------------------------------- //
void
TWaveSoundManager::ScheduleOutputBuffer(KUInt32 inBufferAddr, KUInt32 inSize)
{
	// if we previously figured out that there is no device, leave.
	if (noWaveOut)
		return;

	// if there is no data to play, leave.
	if (inSize == 0)
		return;

	K_LOG_TRACE(Einstein::Log::Sound, "v WAVE schedule %d bytes", inSize);

	mutex->Lock();

	// find an available buffer
	if (wb[nextAvailable].state != available)
	{
		K_LOG_TRACE(Einstein::Log::Sound, "^ WAVE schedule (no available buffer)");
		mutex->Unlock();
		return;
	}

	if (!waveOut)
	{
		openWaveOut();
		if (!waveOut)
		{
			K_LOG_TRACE(Einstein::Log::Sound, "^ WAVE schedule (no available audio device)");
			mutex->Unlock();
			return;
		}
	}

	// now fill the available buffer
	int thisBuffer = nextAvailable;
	nextAvailable = next(nextAvailable);

	fillWaveBuffer(thisBuffer, inBufferAddr, inSize);

	if (!OutputIsRunning())
	{
		playNext = thisBuffer;
	} else
	{
		while (wb[playNext].state == pending)
		{
			sendWaveBuffer(playNext);
		}
	}

	if (wb[nextAvailable].state == available)
	{
		RaiseOutputInterrupt();
	}

	mutex->Unlock();

	K_LOG_TRACE(Einstein::Log::Sound, "^ WAVE schedule %d bytes", inSize);
}

// -------------------------------------------------------------------------- //
//  * StartOutput( void )
// -------------------------------------------------------------------------- //
void
TWaveSoundManager::StartOutput(void)
{
	K_LOG_TRACE(Einstein::Log::Sound, "v WAVE start");

	mutex->Lock();

	if (playNext == -1)
	{
		K_LOG_TRACE(Einstein::Log::Sound, "^ WAVE start (nothing to play)");
		mutex->Unlock();
		return;
	}

	while (wb[playNext].state == pending)
	{
		sendWaveBuffer(playNext);
	}

	mutex->Unlock();

	K_LOG_TRACE(Einstein::Log::Sound, "^ WAVE start");
}

// -------------------------------------------------------------------------- //
//  * StopOutput( void )
// -------------------------------------------------------------------------- //
void
TWaveSoundManager::StopOutput(void)
{
	K_LOG_TRACE(Einstein::Log::Sound, "v WAVE stop");

	mutex->Lock();

	// Nothing waits for the done thread here, so the mutex can be held.
	if (waveOut)
		waveOutReset(waveOut);

	for (int i = 0; i < NWaveBuffer; i++)
	{
		WaveBuffer& b = wb[i];
		if (waveOut && (b.waveHdr.dwFlags & WHDR_PREPARED))
			waveOutUnprepareHeader(waveOut, &b.waveHdr, sizeof(b.waveHdr));
		b.state = available;
	}
	isPlaying = false;

	mutex->Unlock();

	K_LOG_TRACE(Einstein::Log::Sound, "^ WAVE stop");
}

// -------------------------------------------------------------------------- //
//  * OutputIsRunning( void )
// -------------------------------------------------------------------------- //
bool
TWaveSoundManager::OutputIsRunning(void)
{
	K_LOG_TRACE(Einstein::Log::Sound, "v WAVE isRunning");
	/*
#if 0
	K_LOG_TRACE(Einstein::Log::Sound, "OutputIsRunning: %i", !mOutputBuffer->IsEmpty());
	return !mOutputBuffer->IsEmpty();
#endif
	return wb[0].playing || wb[1].playing;
	*/
	bool ret = isPlaying;
	K_LOG_TRACE(Einstein::Log::Sound, "^ WAVE isRunning (%d)", ret);
	return ret;
}

void
TWaveSoundManager::doneThreadEntry()
{
	for (;;)
	{
		WaitForSingleObject(doneEvent, INFINITE);
		if (quitDoneThread)
			break;
		mutex->Lock();
		// Oldest buffer first: the one after the next buffer to fill.
		for (int k = 0; k < NWaveBuffer; k++)
		{
			int ix = (nextAvailable + k) % NWaveBuffer;
			if (wb[ix].state == playing && (wb[ix].waveHdr.dwFlags & WHDR_DONE))
				bufferDone(ix);
		}
		mutex->Unlock();
	}
}

/**
 Called with the mutex held when buffer ix was played.
 */
void
TWaveSoundManager::bufferDone(int ix)
{
	K_LOG_TRACE(Einstein::Log::Sound, "v WAVE done (%d)", ix);

	WaveBuffer& b = wb[ix];

	// close out this buffer and make it available
	waveOutUnprepareHeader(waveOut, &b.waveHdr, sizeof(b.waveHdr));
	b.state = available;

	while (wb[playNext].state == pending)
	{
		sendWaveBuffer(playNext);
	}

	isPlaying = false;
	for (int i = 0; i < NWaveBuffer; i++)
	{
		if (wb[i].state == playing)
		{
			isPlaying = true;
			break;
		}
	}

	if (ix == nextAvailable)
	{
		RaiseOutputInterrupt();
	}

	K_LOG_TRACE(Einstein::Log::Sound, "^ WAVE done");
}

void
TWaveSoundManager::initWaveBuffer(int ix)
{
	K_LOG_TRACE(Einstein::Log::Sound, "  v init wave buffer %d", ix);

	WaveBuffer& b = wb[ix];
	memset(&b.waveHdr, 0, sizeof(b.waveHdr));
	b.buffer = 0L;
	b.nBuffer = 0L;
	b.state = available;

	K_LOG_TRACE(Einstein::Log::Sound, "  ^ init wave buffer %d", ix);
}

void
TWaveSoundManager::freeWaveBuffer(int ix)
{
	K_LOG_TRACE(Einstein::Log::Sound, "  v free wave buffer %d", ix);

	WaveBuffer& b = wb[ix];
	if (b.state != available)
	{
		K_LOG_TRACE(Einstein::Log::Sound, "  ^ free wave buffer %d (buffer still in use!)", ix);
	}
	if (b.buffer)
	{
		free(b.buffer);
		b.buffer = 0;
	}

	K_LOG_TRACE(Einstein::Log::Sound, "  ^ free wave buffer %d", ix);
}

void
TWaveSoundManager::fillWaveBuffer(int ix, KUInt32 inBufferAddr, KUInt32 inSize)
{
	K_LOG_TRACE(Einstein::Log::Sound, "  v fill wave buffer %d", ix);

	WaveBuffer& b = wb[ix];

	if (!b.buffer)
	{
		b.buffer = (KSInt16*) calloc(kNewtonBufferSize, 1);
	}

	if (inSize > kNewtonBufferSize)
	{
		K_LOG_TRACE(Einstein::Log::Sound, "| truncating buffer!");
		inSize = kNewtonBufferSize;
	}

	GetMemory()->FastReadBuffer(inBufferAddr, inSize, (KUInt8*) b.buffer);
	b.nBuffer = inSize;

	KUInt32 frames = inSize / sizeof(KSInt16);
	KSInt16* p = b.buffer;
	for (; frames--; p++)
	{
		*p = UByteSex_FromBigEndian((KUInt16) (*p));
	}

	b.state = pending;

	K_LOG_TRACE(Einstein::Log::Sound, "  ^ fill wave buffer %d", ix);
}

void
TWaveSoundManager::sendWaveBuffer(int ix)
{
	K_LOG_TRACE(Einstein::Log::Sound, "  v send wave buffer %d", ix);

	WaveBuffer& b = wb[ix];

	memset(&b.waveHdr, 0, sizeof(b.waveHdr));
	b.waveHdr.lpData = (LPSTR) b.buffer;
	b.waveHdr.dwBufferLength = b.nBuffer;
	b.waveHdr.dwFlags = 0;
	b.waveHdr.dwUser = ix;

	MMRESULT err = waveOutPrepareHeader(waveOut, &b.waveHdr, sizeof(b.waveHdr));
	if (err)
	{
		K_LOG_TRACE(Einstein::Log::Sound, "ERROR: Prepare sound returned %d", err);
		logError("Error preparing waveOut sound buffer", err);
	}

	err = waveOutWrite(waveOut, &b.waveHdr, sizeof(b.waveHdr));
	if (err)
	{
		K_LOG_TRACE(Einstein::Log::Sound, "ERROR: Write sound returned %d", err);
		logError("Error writing waveOut sound buffer", err);
	}

	isPlaying = true;
	b.state = playing;
	playNext = next(ix);

	K_LOG_TRACE(Einstein::Log::Sound, "  ^ send wave buffer %d", ix);
}

int
TWaveSoundManager::next(int ix)
{
	ix++;
	if (ix >= NWaveBuffer)
		ix = 0;
	return ix;
}

void
TWaveSoundManager::openWaveOut()
{
	K_LOG_TRACE(Einstein::Log::Sound, "  v open wave out device");
	// we will play some sound, so open the sound device now
	if (!waveOut)
	{
		static WAVEFORMATEX waveFormat = {
			WAVE_FORMAT_PCM, 1,
			22050, 44100, 2, 16, 0
		};
		MMRESULT err = waveOutOpen(
			&waveOut, WAVE_MAPPER, &waveFormat,
			(DWORD_PTR) doneEvent, 0,
			CALLBACK_EVENT);
		if (err)
		{
			logError("Error opening waveOut sound device", err);
			noWaveOut = true;
		}
		updateVolume();
	}
	K_LOG_TRACE(Einstein::Log::Sound, "  ^ open wave out device");
}

void
TWaveSoundManager::logError(const char* msg, MMRESULT err)
{
	TCHAR desc[MAXERRORLENGTH];
	MMRESULT errText = waveOutGetErrorText(err, (LPTSTR) desc, MAXERRORLENGTH);
	if (errText == MMSYSERR_NOERROR)
		K_LOG_ERROR(Einstein::Log::Sound, "%s: \"%s\"", msg, desc);
	else
		K_LOG_ERROR(Einstein::Log::Sound, "%s: Unknown error %d", msg, (int) err);
}

void
TWaveSoundManager::updateVolume()
{
	KUInt32 vol = OutputVolume();

	const KUInt32 div = ((kOutputVolume_Max - kOutputVolume_Min) / 0xffff) + 1;

	if (vol == kOutputVolume_Max)
	{
		volume = 0xffff;
	} else if (vol <= kOutputVolume_Min || vol == kOutputVolume_Zero)
	{
		volume = 0;
	} else
	{
		volume = (vol - kOutputVolume_Min) / div;
	}
	K_LOG_TRACE(Einstein::Log::Sound, "Newton volume = 0x%10x (%d) = PC volume 0x%04x (%d)", vol, vol, volume, volume);

	if (waveOut)
	{
		waveOutSetVolume(waveOut, volume | (volume << 16));
	}
}

// ============================================================================= //
// As in Protestant Europe, by contrast, where sects divided endlessly into      //
// smaller competing sects and no church dominated any other, all is different   //
// in the fragmented world of IBM.  That realm is now a chaos of conflicting     //
// norms and standards that not even IBM can hope to control.  You can buy a     //
// computer that works like an IBM machine but contains nothing made or sold by  //
// IBM itself.  Renegades from IBM constantly set up rival firms and establish   //
// standards of their own.  When IBM recently abandoned some of its original     //
// standards and decreed new ones, many of its rivals declared a puritan         //
// allegiance to IBM's original faith, and denounced the company as a divisive   //
// innovator.  Still, the IBM world is united by its distrust of icons and       //
// imagery.  IBM's screens are designed for language, not pictures.  Graven      //
// images may be tolerated by the luxurious cults, but the true IBM faith relies //
// on the austerity of the word.                                                 //
//                 -- Edward Mendelson, "The New Republic", February 22, 1988    //
// ============================================================================= //
