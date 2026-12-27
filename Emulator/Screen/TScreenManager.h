// ==============================
// File:			TScreenManager.h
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

#ifndef _TSCREENMANAGER_H
#define _TSCREENMANAGER_H

#include <K/Defines/KDefinitions.h>

#include <atomic>
#include <mutex>
#include <string>

class TMemory;
class TStream;

#define SIXTEEN_GREYS 1
#define TWOHUNDREDANDFIFTYSIX_GREYS 0
#define MILLIONS_OF_COLORS 0

///
/// Class to handle the display and the tablet.
/// The tablet needs two event handlers:
/// -> pen down at x,y with pressure p
/// -> pen up
///
/// By default, pressure is 4. Time is also 0 by default (the screen manager
/// will ask the current time to the interrupt manager).
///
/// \author Paul Guyot <pguyot@kallisys.net>
/// \version $Revision: 151 $
///
/// \test	aucun test défini.
///
class TScreenManager
{
public:
	///
	/// Rect structure (as defined in QD)
	///
	struct SRect {
		KUInt16 fTop;
		KUInt16 fLeft;
		KUInt16 fBottom;
		KUInt16 fRight;
	};

	///
	/// Screen & tablet orientations.
	///
	enum EOrientation {
		kOrientation_AppleTop = 0x00000000,
		kOrientation_AppleRight = 0x00000001,
		kOrientation_AppleBottom = 0x00000002,
		kOrientation_AppleLeft = 0x00000003,
		kOrientation_LandscapeBit = 0x00000001,
		kOrientation_Default = kOrientation_AppleBottom
	};

	///
	/// Other constants relative to the screen.
	///
	enum {
		kDefaultContrast = 0xFFFFFFF8,
		kDefaultBacklight = false /* off */,
		kDefaultPortraitWidth = 320,
		kDefaultPortraitHeight = 480,
#if SIXTEEN_GREYS
		kBitsPerPixel = 4,
#endif
#if TWOHUNDREDANDFIFTYSIX_GREYS
		kBitsPerPixel = 8,
#endif
#if MILLIONS_OF_COLORS
		kBitsPerPixel = 32,
#endif
	};

	///
	/// Constructor from a log and dimensions.
	///
	/// \param inLog				log interface (can be null)
	/// \param inPortraitWidth		width (in portrait mode).
	/// \param inPortraitHeight		height (in portrait mode).
	/// \param inFullScreen			whether we're full screen (and we do
	///								emulate the rotation).
	/// \param inScreenIsLandscape	whether the physical screen is in landscape.
	///
	TScreenManager(
		KUInt32 inPortraitWidth = kDefaultPortraitWidth,
		KUInt32 inPortraitHeight = kDefaultPortraitHeight,
		bool inFullScreen = false,
		bool inScreenIsLandscape = true);

	///
	/// Destructor.
	///
	virtual ~TScreenManager(void);

	///
	/// This method is called by the platform manager when the emulator is
	/// turned on.
	///
	virtual void PowerOn(void) = 0;

	///
	/// This method is called by the platform manager when the emulator is
	/// turned off.
	///
	virtual void PowerOff(void) = 0;

	///
	/// Power on the screen (open the window?)
	/// This method is called by the display driver.
	///
	virtual void PowerOnScreen(void) = 0;

	///
	/// Power off the screen (close the window?)
	/// This method is called by the display driver.
	///
	virtual void PowerOffScreen(void) = 0;

	///
	/// Notify that the screen orientation changed.
	/// This method is called when the display driver calls SetScreenOrientation.
	///
	/// \param inNewOrientation	the new orientation of the screen.
	///
	virtual void ScreenOrientationChanged(
		EOrientation inNewOrientation)
		= 0;

	///
	/// Notify that the contrast changed.
	/// This method is called when the display driver calls SetScreenContrast.
	///
	/// \param inNewContrast the new contrast of the screen.
	///
	virtual void ContrastChanged(KUInt32 inNewContrast) = 0;

	///
	/// Notify that the backlight changed.
	/// This method is called when the display driver calls SetScreenContrast.
	///
	/// \param inNewBacklight the new state of the backlight.
	///
	virtual void BacklightChanged(bool inNewBacklight) = 0;

	///
	/// Get the screen orientation.
	/// This method is called by the display driver.
	///
	EOrientation
	GetScreenOrientation(void) const
	{
		return mScreenOrientation;
	}

	///
	/// Set the screen orientation.
	/// This method is called by the display driver.
	///
	void
	SetScreenOrientation(
		EOrientation inOrientation)
	{
		if (mScreenOrientation != inOrientation)
		{
			{
				std::lock_guard<std::mutex> lock(mScreenMutex);
				mScreenOrientation = inOrientation;
			}
			ScreenOrientationChanged(inOrientation);
		}
	}

	///
	/// Get the contrast of the screen.
	/// This method is called by the display driver.
	///
	/// \return the contrast of the screen.
	///
	KUInt32
	GetContrast(void) const
	{
		return mContrast;
	}

	///
	/// Set the contrast of the screen.
	/// This method is called by the display driver.
	///
	/// \param inContrast	new contrast of the screen.
	///
	void
	SetContrast(KUInt32 inContrast)
	{
		if (inContrast != mContrast)
		{
			mContrast = inContrast;
			ContrastChanged(inContrast);
		}
	}

	///
	/// Get the state of the backlight.
	/// This method is called by the display driver.
	///
	bool
	GetBacklight(void) const
	{
		return mBacklight;
	}

	///
	/// Set the state of the backlight.
	/// This method is called by the display driver.
	///
	void
	SetBacklight(bool inBacklight)
	{
		if (inBacklight != mBacklight)
		{
			mBacklight = inBacklight;
			BacklightChanged(inBacklight);
		}
	}

	///
	/// Notify that some screen bits changed.
	///
	/// \param inUpdateRect	rectangle of the bits that changed.
	///
	virtual void UpdateScreenRect(SRect* inUpdatedRect) = 0;

	///
	/// Get the screen width in portrait orientation, as configured.
	///
	KUInt32
	GetPortraitWidth(void) const
	{
		return mPortraitWidth;
	}

	///
	/// Get the screen height in portrait orientation, as configured.
	///
	KUInt32
	GetPortraitHeight(void) const
	{
		return mPortraitHeight;
	}

	///
	/// Get the screen width (from the orientation)
	///
	/// \return the screen width (from the current orientation)
	///
	KUInt32
	GetScreenWidth(void) const
	{
		if (mScreenOrientation & kOrientation_LandscapeBit)
		{
			return mPortraitHeight;
		} else
		{
			return mPortraitWidth;
		}
	}

	///
	/// Get the screen height (from the orientation)
	///
	/// \return the screen height (from the current orientation)
	///
	KUInt32
	GetScreenHeight(void) const
	{
		if (mScreenOrientation & kOrientation_LandscapeBit)
		{
			return mPortraitWidth;
		} else
		{
			return mPortraitHeight;
		}
	}

	///
	/// Get the actual screen width (physical or virtual)
	///
	/// \return the actual screen width
	///
	KUInt32
	GetActualScreenWidth(void) const
	{
		if (mFullScreen)
		{
			return mPhysicalWidth;
		} else
		{
			return GetScreenWidth();
		}
	}

	///
	/// Get the actual screen height (physical or virtual)
	///
	/// \return the actual screen height
	///
	KUInt32
	GetActualScreenHeight(void) const
	{
		if (mFullScreen)
		{
			return mPhysicalHeight;
		} else
		{
			return GetScreenHeight();
		}
	}

	///
	/// Determine if the screen is full screen.
	///
	/// \return true if the display is full screen.
	///
	bool
	IsFullScreen(void) const
	{
		return mFullScreen;
	}

	///
	/// Update some screen bits.
	/// This method is called by the display driver.
	///
	void Blit(
		TMemory& inMemory,
		KUInt32 inPixelMapAddr,
		SRect* inSrcRect,
		SRect* inDstRect,
		KUInt32 inMode);

	///
	/// Map host screen coordinates to tablet sample coordinates.
	/// In fullscreen mode, rotates according to the tablet orientation.
	/// In windowed mode, leaves coordinates unchanged.
	///
	void MapScreenPoint(
		KUInt16& ioXCoord,
		KUInt16& ioYCoord,
		EOrientation inTabletOrientation) const;

	///
	/// Full screen emulators can use this to offer interactive host functionality.
	///
	virtual void
	OpenEinsteinMenu()
	{
	}

	///
	/// Save or restore the state to and from a stream.
	///
	void TransferState(TStream* inStream);

	///
	/// Change Screen Size.
	///
	void ChangeScreenSize(int inWidth, int inHeight);

	///
	/// Switch the status overlay on
	///
	void OverlayOn();

	///
	/// Switch the status overlay off
	///
	void OverlayOff();

	///
	/// Switch the status overlay on
	///
	bool
	OverlayIsOn()
	{
		return mOverlayIsOn;
	}

	///
	/// Push the overlay changes to the screen
	///
	void OverlayFlush();

	///
	/// Clear the contents of the overlayplane
	///
	void OverlayClear(KSInt32 line = -1);

	///
	/// print some text into the status overlay
	///
	void OverlayPrintAt(KSInt32 x, KSInt32 y, const char* text, bool centered = 0);

	///
	/// print a progress bar
	///
	void OverlayPrintProgress(KSInt32 y, KUInt32 percent);

	///
	/// Take a screenshot and save it to an 8-bit grayscale PNG file. Can be
	/// called from any thread.
	///
	/// \param inPath	path of the file, in UTF-8. An existing file is replaced.
	/// \return 0, or -1 if the file could not be written.
	///
	int TakeSnapshot(const std::string& inPath) const;

protected:
	///
	/// Set the orientation that the screen starts with, before the front end
	/// creates its window. Does not call ScreenOrientationChanged().
	///
	void
	InitScreenOrientation(EOrientation inOrientation)
	{
		mScreenOrientation = inOrientation;
	}

public:
	///
	/// Accessor on the screen buffer.
	///
	KUInt8*
	GetScreenBuffer(void) const
	{
		return mScreenBuffer;
	}

private:
	///
	/// Constructeur par copie volontairement indisponible.
	///
	/// \param inCopy		objet à copier
	///
	TScreenManager(const TScreenManager& inCopy) = delete;

	///
	/// Opérateur d'assignation volontairement indisponible.
	///
	/// \param inCopy		objet à copier
	///
	TScreenManager& operator=(const TScreenManager& inCopy) = delete;

	///
	/// Update some screen bits, with no rotation.
	///
	inline void Blit_0(
		TMemory& inMemory,
		KUInt32 inBaseAddy,
		KUInt32 inSrcRowBytes,
		KUInt16 inPixmapTop,
		KUInt16 inPixmapLeft,
		SRect* inSrcRect,
		SRect* inDstRect,
		KUInt32 inMode);

	///
	/// Update some screen bits, with a 90 clockwise rotation.
	///
	inline void Blit_90(
		TMemory& inMemory,
		KUInt32 inBaseAddy,
		KUInt32 inSrcRowBytes,
		KUInt16 inPixmapTop,
		KUInt16 inPixmapLeft,
		SRect* inSrcRect,
		SRect* inDstRect,
		KUInt32 inMode);

	///
	/// Update some screen bits, with a 180 clockwise rotation.
	///
	inline void Blit_180(
		TMemory& inMemory,
		KUInt32 inBaseAddy,
		KUInt32 inSrcRowBytes,
		KUInt16 inPixmapTop,
		KUInt16 inPixmapLeft,
		SRect* inSrcRect,
		SRect* inDstRect,
		KUInt32 inMode);

	///
	/// Update some screen bits, with a 90 counter-clockwise rotation.
	///
	inline void Blit_270(
		TMemory& inMemory,
		KUInt32 inBaseAddy,
		KUInt32 inSrcRowBytes,
		KUInt16 inPixmapTop,
		KUInt16 inPixmapLeft,
		SRect* inSrcRect,
		SRect* inDstRect,
		KUInt32 inMode);

	// \name Variables

	/// Width in portrait mode.
	KUInt32 mPortraitWidth { 0 };

	/// Height in portrait mode.
	KUInt32 mPortraitHeight { 0 };

	/// Actual screen width (full screen).
	KUInt32 mPhysicalWidth { 0 };

	/// Actual screen height (full screen).
	KUInt32 mPhysicalHeight { 0 };

	/// Full screen mode.
	bool mFullScreen { false };

	/// Whether screen is landscape.
	bool mScreenIsLandscape { false };

	/// Held while the screen buffer, its size, or the orientation change, and
	/// while TakeSnapshot() copies them. Never held during a callback to the
	/// front end.
	mutable std::mutex mScreenMutex;

	/// Current screen orientation.
	std::atomic<EOrientation> mScreenOrientation { kOrientation_Default };

	/// Current screen contrast.
	KUInt32 mContrast { (KUInt32) kDefaultContrast };

	/// Current screen backlight.
	bool mBacklight { false };

	/// Buffer of the screen.
	KUInt8* mScreenBuffer { nullptr };

protected:
	/// Show overlay on screen
	bool mOverlayIsOn { false };

	/// There is something visible in the overlay buffer line
	bool mOverlayIsDirty[4];

	/// Overlay text buffer
	char mOverlay[4][40];

	/// Position and size of overlay on screen
	SRect mOverlayRect;

	/// Pixeldata for overlay font
	static KUInt8 mFontData[128][13];
};

#endif
// _TSCREENMANAGER_H

// =================================================== //
// Can't open /usr/fortunes.  Lid stuck on cookie jar. //
// =================================================== //
