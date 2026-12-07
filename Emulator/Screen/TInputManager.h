// ==============================
// File:			TInputManager.h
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

#ifndef _TINPUTMANAGER_H
#define _TINPUTMANAGER_H

#include <K/Defines/KDefinitions.h>

#include <array>

#include "Emulator/Screen/TScreenManager.h"

class TInterruptManager;
class TPlatformManager;
class TStream;

///
/// Class to handle tablet (pen) and keyboard input for the emulator.
/// Owned by TEmulator; accepts logical Newton coordinates only.
///
class TInputManager
{
public:
	using EOrientation = TScreenManager::EOrientation;

	///
	/// Tablet states.
	/// States 1-7 are simplified since NewtonOS doesn't seem to care about them.
	///
	enum ETabletState {
		kPenIsUp = 0,
		kPenIsDown = 1,
		kTabletIsBypassed = 8,
		kTabletIsOff = 9
	};

	///
	/// Tablet constants.
	///
	enum {
		kDefaultSampleRate = 0x0000B400,
		kTabletBufferSize = 512
	};

	///
	/// Constructor from interrupt and platform managers.
	///
	TInputManager(
		TInterruptManager* inInterruptManager,
		TPlatformManager* inPlatformManager,
		const TScreenManager* inScreenManager = nullptr);

	///
	/// Destructor.
	///
	~TInputManager(void) = default;

	TInputManager(const TInputManager&) = delete;
	TInputManager& operator=(const TInputManager&) = delete;

	///
	/// Wake up tablet. Called by the tablet driver.
	///
	void WakeUpTablet(void);

	///
	/// Shut down tablet. Called by the tablet driver.
	///
	void ShutDownTablet(void);

	///
	/// Start bypassing the tablet. Events are ignored.
	///
	void StartBypassTablet(void);

	///
	/// Stop bypassing the tablet. Events are no longer ignored.
	///
	void StopBypassTablet(void);

	///
	/// Get the current tablet sample rate.
	///
	KUInt32
	GetTabletSampleRate(void) const
	{
		return mTabletSampleRate;
	}

	///
	/// Set the tablet sample rate.
	///
	void
	SetTabletSampleRate(KUInt32 inSampleRate)
	{
		mTabletSampleRate = inSampleRate;
	}

	///
	/// Get the tablet state.
	///
	ETabletState GetTabletState(void) const;

	///
	/// Access a sample from the tablet ring buffer.
	///
	bool GetSample(KUInt32* outPackedSample, KUInt32* outTimeInTicks);

	///
	/// Get the tablet orientation.
	///
	EOrientation
	GetTabletOrientation(void) const
	{
		return mTabletOrientation;
	}

	///
	/// Set the tablet orientation.
	///
	void
	SetTabletOrientation(EOrientation inOrientation)
	{
		mTabletOrientation = inOrientation;
	}

	///
	/// Insert a sample with pen down in logical Newton coordinates.
	///
	/// \param inXCoord      x coordinate of the pen (11 bits)
	/// \param inYCoord      y coordinate of the pen (11 bits)
	/// \param inPressure    pressure of the event (0-7)
	/// \param inTimeInTicks time of the event (in ticks)
	///
	void PenDown(
		KUInt16 inXCoord,
		KUInt16 inYCoord,
		KUInt8 inPressure = 4,
		KUInt32 inTimeInTicks = 0);

	///
	/// The pen was lifted.
	///
	void PenUp(KUInt32 inTimeInTicks = 0);

	///
	/// Send a key down event to the Newton.
	///
	void KeyDown(KUInt8 inKeyCode);

	///
	/// Send a key up event to the Newton.
	///
	void KeyUp(KUInt8 inKeyCode);

	///
	/// Send a key repeat event to the Newton.
	///
	void KeyRepeat(KUInt8 inKeyCode);

	///
	/// Save or restore the input state to and from a stream.
	///
	void TransferState(TStream* inStream);

private:
	///
	/// Insert sample into the ring buffer.
	///
	void InsertSample(KUInt32 inPackedSample, KUInt32 inTimeInTicks = 0);

	///
	/// Raise interrupt to wake the tablet driver.
	///
	void RaiseTabletInterrupt(void) const;

	TInterruptManager* mInterruptManager { nullptr };
	TPlatformManager* mPlatformManager { nullptr };
	const TScreenManager* mScreenManager { nullptr };

	bool mBypassTablet { false };
	bool mTabletIsDown { false };
	bool mPenIsDown { false };
	KUInt32 mTabletSampleRate { kDefaultSampleRate };
	std::array<KUInt32, kTabletBufferSize> mTabletBuffer {};
	KUInt32 mTabletBufCCrsr { 0 };
	KUInt32 mTabletBufPCrsr { 0 };
	EOrientation mTabletOrientation { TScreenManager::kOrientation_Default };
};

#endif
// _TINPUTMANAGER_H
