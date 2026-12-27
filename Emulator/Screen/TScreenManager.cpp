// ==============================
// File:			TScreenManager.cp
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

//
// The original Newton MP2x00 is a black and white LCD screen with 480x320
// resolution and a removable backlight. Screen data is stored at 16 shades of
// gray in memory. The DMA hardware displays those shades of gray by turning
// pixels on and off at various pulse widths and pattern.
// The resistive touchscreen is glued to the front of the display. The viewing
// area of the display is 129mm x 87mm.
// The active area is 124.8mm x 83.2mm, 96dpi
// The screen diagonal is 156mm or 6.15 inches.
//
// Markings on the display are 4C112522AH52, LCDFAT650MC, and M650-LOA, 93 11 18
// LM48019K STN480X C, 97H00928 a, 5.4"
//
// The display data is sent via a AWM 2896 80C VW 1 flat ribbon cable (20pin).
// Backlight and touchscreen use additional wires.
//
// LQ055:
// LQ056: 114x83
// LQ057Q: 115x86
// LQ058T: 128x70
// LQ064: 129x97, 640x480, case: 178.8x126.8x12.0 (LQ064V1DS11)

// ??? Sharp LM5H40TA (119x80) LQ057V3DG02 (115x86 + margin), similar (same?) pinout
// SHARP 5.5 inch display panel recommendation:
// LS055R1SX04 LS055R1SX03 LS055T1SX01 (122x69) LS055R3SX01 LQ055K3SX02 LQ055T3SX02
// LS055R1SC01 LQ055T3SX03 LQ055T3SX02Z  LS055T3SX05 LS055D1SX02 LS055R3SX01 (G)
// LM6Q32 LS055R1SX08 LS055T1SX01A LS055D1SX05(G) LM32C04P LM6Q40A
// LQ055W1GC01 LS055T1SX10 LQ055T3SX02Z(G) LS055D1SX04 LS055T3SX13 LS055T3SX09
// LQ055T3SX05 LS055T1SX13 LQ055W1GC01Z LM5H40TA LM5H40TB
// LQ055T1SX05 LQ055T3SX02(G) LS055T3SX01(G) LS055T1SX09
//
// GDN-D567AT-GTI056TN52 (112x84, 640x800)
//
// 6 inch e-ink: ED060SC7 (122x90, 600x800) EPD ($28, Kindle 3 D009001 spare part)
// 6 inch e-ink: GDE060BA-T, GDE060BAFL-T (front light, touch), (122x90, 600x800), 4:3,
// parallel port with 20+ data pins (cut to 14?!)
// 122.4x90.6mm active, 138.4x101.8 outline
//
// Boox Tab Mini C: 1404 x 1872  (4: 360x468, 3:468x624)
//

#include "TScreenManager.h"

// ANSI C / C++
#include <algorithm>
#include <array>
#include <bit>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

// K
#include <K/Defines/UByteSex.h>
#include <K/Streams/TStream.h>

// Einstein
#include "Emulator/TMemory.h"

// -------------------------------------------------------------------------- //
// Constantes
// -------------------------------------------------------------------------- //

/// ABCDEFGH -> HGFEDCBA
inline KUInt32
Swap_Pixels_FromBigEndian(const KUInt32 inWord)
{
	// ABCDEFGH -> GHEFCDAB
	if constexpr (std::endian::native == std::endian::little)
	{
		return (inWord >> 4 & 0x0F0F0F0F)
			| (inWord << 4 & 0xF0F0F0F0);
	} else
	{
		KUInt32 Swapped1 = UByteSex::Swap(inWord);
		return (Swapped1 >> 4 & 0x0F0F0F0F)
			| (Swapped1 << 4 & 0xF0F0F0F0);
	}
}

// -------------------------------------------------------------------------- //
//  * TScreenManager( TLog* )
// -------------------------------------------------------------------------- //
TScreenManager::TScreenManager(
	KUInt32 inPortraitWidth /* = kDefaultPortraitWidth */,
	KUInt32 inPortraitHeight /* = kDefaultPortraitHeight */,
	bool inFullScreen /* = false */,
	bool inScreenIsLandscape /* = true */) :
		mPortraitWidth(inPortraitWidth),
		mPortraitHeight(inPortraitHeight),
		mFullScreen(inFullScreen),
		mScreenIsLandscape(inScreenIsLandscape)
{
	memset(mOverlayIsDirty, 0, sizeof(mOverlayIsDirty));
	memset(mOverlay, 0, sizeof(mOverlay));
	ChangeScreenSize(inPortraitWidth, inPortraitHeight);
}

// -------------------------------------------------------------------------- //
//  * ChangeScreenSize( int, int )
//  Calling this requires a reboot.
// -------------------------------------------------------------------------- //
void
TScreenManager::ChangeScreenSize(int inPortraitWidth, int inPortraitHeight)
{
	std::lock_guard<std::mutex> lock(mScreenMutex);

	mPortraitWidth = inPortraitWidth;
	mPortraitHeight = inPortraitHeight;

	if (mScreenBuffer)
		::free(mScreenBuffer);

	mScreenBuffer = (KUInt8*) ::calloc(1, inPortraitWidth * inPortraitHeight * kBitsPerPixel / 8);

	if (mFullScreen)
	{
		if (mScreenIsLandscape)
		{
			if (inPortraitWidth > inPortraitHeight)
			{
				mPhysicalWidth = inPortraitWidth;
				mPhysicalHeight = inPortraitHeight;
			} else
			{
				mPhysicalWidth = inPortraitHeight;
				mPhysicalHeight = inPortraitWidth;
			}
		} else
		{
			if (inPortraitWidth > inPortraitHeight)
			{
				mPhysicalWidth = inPortraitHeight;
				mPhysicalHeight = inPortraitWidth;
			} else
			{
				mPhysicalWidth = inPortraitWidth;
				mPhysicalHeight = inPortraitHeight;
			}
		}
	}
	// FIXME: calculate the actual overlay dimensions
	mOverlayRect.fTop = 0;
	mOverlayRect.fLeft = 0;
	mOverlayRect.fRight = static_cast<KUInt16>(GetScreenWidth());
	mOverlayRect.fBottom = static_cast<KUInt16>(GetScreenHeight());
}

// -------------------------------------------------------------------------- //
//  * ~TScreenManager( void )
// -------------------------------------------------------------------------- //
TScreenManager::~TScreenManager(void)
{
	if (mScreenBuffer)
	{
		::free(mScreenBuffer);
	}
}

// -------------------------------------------------------------------------- //
//  * Blit( KUInt32, SRect*, SRect* )
// -------------------------------------------------------------------------- //
void
TScreenManager::Blit(
	TMemory& inMemory,
	KUInt32 inPixelMapAddr,
	SRect* inSrcRect,
	SRect* inDstRect,
	KUInt32 inMode)
{
	// Update the local screen buffer.
	KUInt32 baseAddy;
	(void) inMemory.Read(inPixelMapAddr, baseAddy);
	KUInt32 srcRowBytes;
	(void) inMemory.Read(inPixelMapAddr + 4, srcRowBytes);
	srcRowBytes = srcRowBytes >> 16;
	KUInt32 pixmapTopLeft;
	(void) inMemory.Read(inPixelMapAddr + 8, pixmapTopLeft);

	KUInt16 pixmapTop = (KUInt16) (pixmapTopLeft >> 16);
	KUInt16 pixmapLeft = (KUInt16) (pixmapTopLeft & 0xFFFF);

	// Call the proper function depending on the orientation.
	if (mFullScreen)
	{
		switch (mScreenOrientation)
		{
			case kOrientation_AppleTop:
				Blit_270(
					inMemory,
					baseAddy,
					srcRowBytes,
					pixmapTop,
					pixmapLeft,
					inSrcRect,
					inDstRect,
					inMode);
				break;
			case kOrientation_AppleLeft:
			case kOrientation_AppleRight:
				Blit_0(
					inMemory,
					baseAddy,
					srcRowBytes,
					pixmapTop,
					pixmapLeft,
					inSrcRect,
					inDstRect,
					inMode);
				break;
			case kOrientation_AppleBottom:
				Blit_90(
					inMemory,
					baseAddy,
					srcRowBytes,
					pixmapTop,
					pixmapLeft,
					inSrcRect,
					inDstRect,
					inMode);
				break;
				/* FIXME: Matt says: Blit_180 seems broken.
			case kOrientation_AppleLeft:
				Blit_180(
					inMemory,
					baseAddy,
					srcRowBytes,
					pixmapTop,
					pixmapLeft,
					inSrcRect,
					inDstRect,
					inMode);
			break;
				 */
		}
	} else
	{
		Blit_0(
			inMemory,
			baseAddy,
			srcRowBytes,
			pixmapTop,
			pixmapLeft,
			inSrcRect,
			inDstRect,
			inMode);
	}
}

// -------------------------------------------------------------------------- //
//  * Blit_0( KUInt32, SRect*, SRect* )
// inMode is 0 for srcCopy, or 1 for darken only (pen overlay)
// TODO: use FastReadBuffer to read pixels much quicker!
// -------------------------------------------------------------------------- //
inline void
TScreenManager::Blit_0(
	TMemory& inMemory,
	KUInt32 inBaseAddy,
	KUInt32 inSrcRowBytes,
	KUInt16 inPixmapTop,
	KUInt16 inPixmapLeft,
	SRect* inSrcRect,
	SRect* inDstRect,
	KUInt32 inMode)
{
	// We copy more pixels than what we should.
	KUInt16 srcLeft = inSrcRect->fLeft - inPixmapLeft;
	KUInt16 dstLeft = inDstRect->fLeft;

	KUInt16 additionalLeftPixels = srcLeft & 0x07;
	dstLeft -= additionalLeftPixels;
	srcLeft -= additionalLeftPixels;
	KUInt32 leftMask = (KUInt32) (0xFFFFFFFF >> (additionalLeftPixels * 4));
	KUInt16 srcRight = inSrcRect->fRight - inPixmapLeft;
	KUInt16 additionalRightPixels = srcRight & 0x07;
	KUInt32 rightMask;
	if (additionalRightPixels)
	{
		additionalRightPixels = 8 - additionalRightPixels;
	}
	rightMask = (KUInt32) (0xFFFFFFFF << (additionalRightPixels * 4));
	srcRight += additionalRightPixels;

	KUInt32 dstRowBytes = GetScreenWidth() * kBitsPerPixel / 8;

	KUInt16 srcTop = inSrcRect->fTop - inPixmapTop;
	KUInt16 srcBottom = inSrcRect->fBottom - inPixmapTop;
	KUInt32 nbRows = srcBottom - srcTop;
	KUInt32 indexRows;
	KUInt32 srcRowAddy = inBaseAddy
		+ (srcTop * inSrcRowBytes)
		+ (srcLeft * kBitsPerPixel / 8);
	UpdateScreenRect(inDstRect);

	std::unique_lock<std::mutex> lock(mScreenMutex);
	KUInt8* dstPixelsRow = mScreenBuffer
		+ (inDstRect->fTop * dstRowBytes)
		+ (dstLeft * kBitsPerPixel / 8);
	KUInt32 srcWidthInBytes = (srcRight - srcLeft)
		* kBitsPerPixel / 8;
	KUInt32 chunk;

	if (srcWidthInBytes <= 4)
	{
		// Single column
		KUInt32 theMask = leftMask & rightMask;
		for (indexRows = nbRows; indexRows != 0; indexRows--)
		{
			KUInt32* rowPixels = (KUInt32*) dstPixelsRow;

			(void) inMemory.Read(srcRowAddy, chunk);
			KUInt32 originalWord = UByteSex_FromBigEndian(*rowPixels);
			if (inMode == 0)
			{
				// srcCopy
				originalWord = (originalWord & ~theMask)
					| ((~chunk) & theMask);
			} else /* if (inMode == 1) */
			{
				originalWord = ~((~originalWord) | (chunk & theMask));
			}
			*rowPixels = UByteSex_ToBigEndian(originalWord);

			srcRowAddy += inSrcRowBytes;
			dstPixelsRow += dstRowBytes;
		}
	} else
	{
		for (indexRows = nbRows; indexRows != 0; indexRows--)
		{
			KUInt32* rowPixels = (KUInt32*) dstPixelsRow;

			// First column.
			(void) inMemory.Read(srcRowAddy, chunk);
			KUInt32 originalWord = UByteSex_FromBigEndian(*rowPixels);
			if (inMode == 0)
			{
				// srcCopy
				originalWord = (originalWord & (~leftMask))
					| ((~chunk) & leftMask);
			} else /* if (inMode == 1) */
			{
				originalWord = ~((~originalWord)
					| (chunk & leftMask));
			}
			*rowPixels++ = UByteSex_ToBigEndian(originalWord);

			// Middle columns.
			KUInt32 srcCursor = srcRowAddy + 4;
			KUInt32 lastPixAddy = srcRowAddy + srcWidthInBytes - 4;
			while (srcCursor < lastPixAddy)
			{
				(void) inMemory.Read(srcCursor, chunk);
				srcCursor += 4;
				if (inMode == 0)
				{
					// srcCopy
					*rowPixels++ = UByteSex_ToBigEndian(~chunk);
				} else
				{
					originalWord = UByteSex_FromBigEndian(*rowPixels);
					*rowPixels++ = UByteSex_ToBigEndian(~(~originalWord | chunk));
				}
			}

			// Last column.
			(void) inMemory.Read(srcCursor, chunk);
			originalWord = UByteSex_FromBigEndian(*rowPixels);
			if (inMode == 0)
			{
				// srcCopy
				originalWord = (originalWord & (~rightMask))
					| ((~chunk) & rightMask);
			} else /* if (inMode == 1) */
			{
				originalWord = ~((~originalWord)
					| (chunk & rightMask));
			}
			*rowPixels = UByteSex_ToBigEndian(originalWord);

			srcRowAddy += inSrcRowBytes;
			dstPixelsRow += dstRowBytes;
		}
	}

	lock.unlock();

	// Tell the implementation that the screen was updated.
	UpdateScreenRect(inDstRect);
}

// -------------------------------------------------------------------------- //
//  * Blit_90( KUInt32, SRect*, SRect* )
// -------------------------------------------------------------------------- //
inline void
TScreenManager::Blit_90(
	TMemory& inMemory,
	KUInt32 inBaseAddy,
	KUInt32 inSrcRowBytes,
	KUInt16 inPixmapTop,
	KUInt16 inPixmapLeft,
	SRect* inSrcRect,
	SRect* inDstRect,
	KUInt32 inMode)
{
	// We copy more pixels than what we should.
	KUInt16 srcLeft = inSrcRect->fLeft - inPixmapLeft;
	KUInt16 dstLeft = inDstRect->fLeft;

	KUInt16 additionalLeftPixels = srcLeft & 0x07;
	dstLeft -= additionalLeftPixels;
	srcLeft -= additionalLeftPixels;
	KUInt32 leftMask = (KUInt32) (0xFFFFFFFF >> (additionalLeftPixels * 4));
	KUInt16 srcRight = inSrcRect->fRight - inPixmapLeft;
	KUInt16 additionalRightPixels = srcRight & 0x07;
	KUInt32 rightMask;
	if (additionalRightPixels)
	{
		additionalRightPixels = 8 - additionalRightPixels;
	}
	rightMask = (KUInt32) (0xFFFFFFFF << (additionalRightPixels * 4));
	srcRight += additionalRightPixels;

	KUInt32 dstRowBytes = mPhysicalWidth * kBitsPerPixel / 8;

	KUInt16 srcTop = inSrcRect->fTop - inPixmapTop;
	KUInt16 srcBottom = inSrcRect->fBottom - inPixmapTop;
	KUInt32 nbRows = srcBottom - srcTop;
	KUInt32 indexRows;
	KUInt32 srcRowAddy = inBaseAddy
		+ (srcTop * inSrcRowBytes)
		+ (srcLeft * kBitsPerPixel / 8);
	std::unique_lock<std::mutex> lock(mScreenMutex);
	KUInt8* dstPixelsRow = mScreenBuffer
		+ (inDstRect->fTop * dstRowBytes)
		+ (dstLeft * kBitsPerPixel / 8);
	KUInt32 srcWidthInBytes = (srcRight - srcLeft)
		* kBitsPerPixel / 8;
	KUInt32 chunk;

	if (srcWidthInBytes <= 4)
	{
		// Single column
		KUInt32 theMask = leftMask & rightMask;
		for (indexRows = nbRows; indexRows != 0; indexRows--)
		{
			KUInt32* rowPixels = (KUInt32*) dstPixelsRow;

			(void) inMemory.Read(srcRowAddy, chunk);
			KUInt32 originalWord = UByteSex_FromBigEndian(*rowPixels);
			if (inMode == 0)
			{
				// srcCopy
				originalWord = (originalWord & ~theMask)
					| ((~chunk) & theMask);
			} else /* if (inMode == 1) */
			{
				originalWord = ~((~originalWord) | (chunk & theMask));
			}
			*rowPixels = UByteSex_ToBigEndian(originalWord);

			srcRowAddy += inSrcRowBytes;
			dstPixelsRow += dstRowBytes;
		}
	} else
	{
		for (indexRows = nbRows; indexRows != 0; indexRows--)
		{
			KUInt32* rowPixels = (KUInt32*) dstPixelsRow;

			// First column.
			(void) inMemory.Read(srcRowAddy, chunk);
			KUInt32 originalWord = UByteSex_FromBigEndian(*rowPixels);
			if (inMode == 0)
			{
				// srcCopy
				originalWord = (originalWord & (~leftMask))
					| ((~chunk) & leftMask);
			} else /* if (inMode == 1) */
			{
				originalWord = ~((~originalWord)
					| (chunk & leftMask));
			}
			*rowPixels++ = UByteSex_ToBigEndian(originalWord);

			// Middle columns.
			KUInt32 srcCursor = srcRowAddy + 4;
			KUInt32 lastPixAddy = srcRowAddy + srcWidthInBytes - 4;
			while (srcCursor < lastPixAddy)
			{
				(void) inMemory.Read(srcCursor, chunk);
				srcCursor += 4;
				if (inMode == 0)
				{
					// srcCopy
					*rowPixels++ = UByteSex_ToBigEndian(~chunk);
				} else
				{
					originalWord = UByteSex_FromBigEndian(*rowPixels);
					*rowPixels++ = UByteSex_ToBigEndian(~(~originalWord | chunk));
				}
			}

			// Last column.
			(void) inMemory.Read(srcCursor, chunk);
			originalWord = UByteSex_FromBigEndian(*rowPixels);
			if (inMode == 0)
			{
				// srcCopy
				originalWord = (originalWord & (~rightMask))
					| ((~chunk) & rightMask);
			} else /* if (inMode == 1) */
			{
				originalWord = ~((~originalWord)
					| (chunk & rightMask));
			}
			*rowPixels = UByteSex_ToBigEndian(originalWord);

			srcRowAddy += inSrcRowBytes;
			dstPixelsRow += dstRowBytes;
		}
	}

	lock.unlock();

	// Tell the implementation that the screen was updated.
	UpdateScreenRect(inDstRect);
}

// -------------------------------------------------------------------------- //
//  * Blit_180( KUInt32, SRect*, SRect* )
// FIXME: this function is quite different to Blit_0. Blit_0 is working for me.
// -------------------------------------------------------------------------- //
inline void
TScreenManager::Blit_180(
	TMemory& inMemory,
	KUInt32 inBaseAddy,
	KUInt32 inSrcRowBytes,
	KUInt16 inPixmapTop,
	KUInt16 inPixmapLeft,
	SRect* inSrcRect,
	SRect* inDstRect,
	KUInt32 inMode)
{
	// We copy more pixels than what we should.
	KUInt16 srcLeft = inSrcRect->fLeft - inPixmapLeft;
	KUInt16 dstLeft = inDstRect->fLeft;

	KUInt16 additionalLeftPixels = srcLeft & 0x07;
	dstLeft -= additionalLeftPixels;
	srcLeft -= additionalLeftPixels;
	KUInt32 leftMask = (KUInt32) (0xFFFFFFFF >> (additionalLeftPixels * 4));
	KUInt16 srcRight = inSrcRect->fRight - inPixmapLeft;
	KUInt16 additionalRightPixels = srcRight & 0x07;
	KUInt32 rightMask;
	if (additionalRightPixels)
	{
		additionalRightPixels = 8 - additionalRightPixels;
	}
	rightMask = (KUInt32) (0xFFFFFFFF << (additionalRightPixels * 4));
	srcRight += additionalRightPixels;

	KUInt32 dstRowBytes = mPhysicalWidth * kBitsPerPixel / 8;

	KUInt16 srcTop = inSrcRect->fTop - inPixmapTop;
	KUInt16 srcBottom = inSrcRect->fBottom - inPixmapTop;
	KUInt32 nbRows = srcBottom - srcTop;
	KUInt32 indexRows;
	KUInt32 srcRowAddy = inBaseAddy
		+ (srcTop * inSrcRowBytes)
		+ (srcLeft * kBitsPerPixel / 8);
	std::unique_lock<std::mutex> lock(mScreenMutex);
	KUInt8* dstPixelsRow = mScreenBuffer
		+ ((mPhysicalHeight - inDstRect->fTop - 1) * dstRowBytes)
		+ ((mPhysicalWidth - dstLeft) * kBitsPerPixel / 8);
	KUInt32 srcWidthInBytes = (srcRight - srcLeft)
		* kBitsPerPixel / 8;
	KUInt32 chunk;

	if (srcWidthInBytes <= 4)
	{
		// Single column
		KUInt32 theMask = leftMask & rightMask;
		for (indexRows = nbRows; indexRows != 0; indexRows--)
		{
			KUInt32* rowPixels = (KUInt32*) dstPixelsRow;

			(void) inMemory.Read(srcRowAddy, chunk);
			// Swap the word.
			--rowPixels;
			KUInt32 originalWord = Swap_Pixels_FromBigEndian(*rowPixels);
			if (inMode == 0)
			{
				// srcCopy
				originalWord = (originalWord & ~theMask)
					| ((~chunk) & theMask);
			} else /* if (inMode == 1) */
			{
				originalWord = ~((~originalWord) | (chunk & theMask));
			}
			// Swap the word again.
			*rowPixels = Swap_Pixels_FromBigEndian(originalWord);

			srcRowAddy += inSrcRowBytes;
			dstPixelsRow -= dstRowBytes;
		}
	} else
	{
		for (indexRows = nbRows; indexRows != 0; indexRows--)
		{
			KUInt32* rowPixels = (KUInt32*) dstPixelsRow;

			// First column.
			(void) inMemory.Read(srcRowAddy, chunk);
			// Swap the word.
			--rowPixels;
			KUInt32 originalWord = Swap_Pixels_FromBigEndian(*rowPixels);
			if (inMode == 0)
			{
				// srcCopy
				originalWord = (originalWord & (~leftMask))
					| ((~chunk) & leftMask);
			} else /* if (inMode == 1) */
			{
				originalWord = ~((~originalWord)
					| (chunk & leftMask));
			}
			// Swap the word again.
			*rowPixels-- = Swap_Pixels_FromBigEndian(originalWord);

			// Middle columns.
			KUInt32 srcCursor = srcRowAddy + 4;
			KUInt32 lastPixAddy = srcRowAddy + srcWidthInBytes - 4;
			while (srcCursor < lastPixAddy)
			{
				(void) inMemory.Read(srcCursor, chunk);
				srcCursor += 4;
				if (inMode == 0)
				{
					// srcCopy
					*rowPixels-- = Swap_Pixels_FromBigEndian(~chunk);
				} else
				{
					originalWord = Swap_Pixels_FromBigEndian(*rowPixels);
					*rowPixels-- = Swap_Pixels_FromBigEndian(~(~originalWord | chunk));
				}
			}

			// Last column.
			(void) inMemory.Read(srcCursor, chunk);
			// Swap.
			originalWord = Swap_Pixels_FromBigEndian(*rowPixels);
			if (inMode == 0)
			{
				// srcCopy
				originalWord = (originalWord & (~rightMask))
					| ((~chunk) & rightMask);
			} else /* if (inMode == 1) */
			{
				originalWord = ~((~originalWord)
					| (chunk & rightMask));
			}
			// Swap again.
			*rowPixels = Swap_Pixels_FromBigEndian(originalWord);

			srcRowAddy += inSrcRowBytes;
			dstPixelsRow -= dstRowBytes;
		}
	}

	lock.unlock();

	// Tell the implementation that the screen was updated.
	SRect theDstRect;
	theDstRect.fTop = mPhysicalHeight - inDstRect->fBottom;
	theDstRect.fBottom = mPhysicalHeight - inDstRect->fTop;
	theDstRect.fLeft = mPhysicalWidth - inDstRect->fRight;
	theDstRect.fRight = mPhysicalWidth - inDstRect->fLeft;
	UpdateScreenRect(&theDstRect);
}

// -------------------------------------------------------------------------- //
//  * Blit_270( KUInt32, SRect*, SRect* )
// -------------------------------------------------------------------------- //
inline void
TScreenManager::Blit_270(
	TMemory& inMemory,
	KUInt32 inBaseAddy,
	KUInt32 inSrcRowBytes,
	KUInt16 inPixmapTop,
	KUInt16 inPixmapLeft,
	SRect* inSrcRect,
	SRect* inDstRect,
	KUInt32 inMode)
{
	// We copy more pixels than what we should.
	KUInt16 srcLeft = inSrcRect->fLeft - inPixmapLeft;
	KUInt16 dstLeft = inDstRect->fLeft;

	KUInt16 additionalLeftPixels = srcLeft & 0x07;
	dstLeft -= additionalLeftPixels;
	srcLeft -= additionalLeftPixels;
	KUInt32 leftMask = (KUInt32) (0xFFFFFFFF >> (additionalLeftPixels * 4));
	KUInt16 srcRight = inSrcRect->fRight - inPixmapLeft;
	KUInt16 additionalRightPixels = srcRight & 0x07;
	KUInt32 rightMask;
	if (additionalRightPixels)
	{
		additionalRightPixels = 8 - additionalRightPixels;
	}
	rightMask = (KUInt32) (0xFFFFFFFF << (additionalRightPixels * 4));
	srcRight += additionalRightPixels;

	KUInt32 dstRowBytes = mPhysicalWidth * kBitsPerPixel / 8;

	KUInt16 srcTop = inSrcRect->fTop - inPixmapTop;
	KUInt16 srcBottom = inSrcRect->fBottom - inPixmapTop;
	KUInt32 nbRows = srcBottom - srcTop;
	KUInt32 indexRows;
	KUInt32 srcRowAddy = inBaseAddy
		+ (srcTop * inSrcRowBytes)
		+ (srcLeft * kBitsPerPixel / 8);
	std::unique_lock<std::mutex> lock(mScreenMutex);
	KUInt8* dstPixelsRow = mScreenBuffer
		+ (inDstRect->fTop * dstRowBytes)
		+ (dstLeft * kBitsPerPixel / 8);
	KUInt32 srcWidthInBytes = (srcRight - srcLeft)
		* kBitsPerPixel / 8;
	KUInt32 chunk;

	if (srcWidthInBytes <= 4)
	{
		// Single column
		KUInt32 theMask = leftMask & rightMask;
		for (indexRows = nbRows; indexRows != 0; indexRows--)
		{
			KUInt32* rowPixels = (KUInt32*) dstPixelsRow;

			(void) inMemory.Read(srcRowAddy, chunk);
			KUInt32 originalWord = UByteSex_FromBigEndian(*rowPixels);
			if (inMode == 0)
			{
				// srcCopy
				originalWord = (originalWord & ~theMask)
					| ((~chunk) & theMask);
			} else /* if (inMode == 1) */
			{
				originalWord = ~((~originalWord) | (chunk & theMask));
			}
			*rowPixels = UByteSex_ToBigEndian(originalWord);

			srcRowAddy += inSrcRowBytes;
			dstPixelsRow += dstRowBytes;
		}
	} else
	{
		for (indexRows = nbRows; indexRows != 0; indexRows--)
		{
			KUInt32* rowPixels = (KUInt32*) dstPixelsRow;

			// First column.
			(void) inMemory.Read(srcRowAddy, chunk);
			KUInt32 originalWord = UByteSex_FromBigEndian(*rowPixels);
			if (inMode == 0)
			{
				// srcCopy
				originalWord = (originalWord & (~leftMask))
					| ((~chunk) & leftMask);
			} else /* if (inMode == 1) */
			{
				originalWord = ~((~originalWord)
					| (chunk & leftMask));
			}
			*rowPixels++ = UByteSex_ToBigEndian(originalWord);

			// Middle columns.
			KUInt32 srcCursor = srcRowAddy + 4;
			KUInt32 lastPixAddy = srcRowAddy + srcWidthInBytes - 4;
			while (srcCursor < lastPixAddy)
			{
				(void) inMemory.Read(srcCursor, chunk);
				srcCursor += 4;
				if (inMode == 0)
				{
					// srcCopy
					*rowPixels++ = UByteSex_ToBigEndian(~chunk);
				} else
				{
					originalWord = UByteSex_FromBigEndian(*rowPixels);
					*rowPixels++ = UByteSex_ToBigEndian(~(~originalWord | chunk));
				}
			}

			// Last column.
			(void) inMemory.Read(srcCursor, chunk);
			originalWord = UByteSex_FromBigEndian(*rowPixels);
			if (inMode == 0)
			{
				// srcCopy
				originalWord = (originalWord & (~rightMask))
					| ((~chunk) & rightMask);
			} else /* if (inMode == 1) */
			{
				originalWord = ~((~originalWord)
					| (chunk & rightMask));
			}
			*rowPixels = UByteSex_ToBigEndian(originalWord);

			srcRowAddy += inSrcRowBytes;
			dstPixelsRow += dstRowBytes;
		}
	}

	lock.unlock();

	// Tell the implementation that the screen was updated.
	UpdateScreenRect(inDstRect);
}

// -------------------------------------------------------------------------- //
//  * MapScreenPoint( KUInt16&, KUInt16&, EOrientation ) const
// -------------------------------------------------------------------------- //
void
TScreenManager::MapScreenPoint(
	KUInt16& ioXCoord,
	KUInt16& ioYCoord,
	EOrientation inTabletOrientation) const
{
	if (mFullScreen)
	{
		KUInt16 theXCoord = ioXCoord;
		KUInt16 theYCoord = ioYCoord;
		switch (inTabletOrientation)
		{
			case kOrientation_AppleTop:
				theXCoord = static_cast<KUInt16>(mPhysicalWidth - ioYCoord - 1);
				theYCoord = ioXCoord;
				break;

			case kOrientation_AppleRight:
				break;

			case kOrientation_AppleBottom:
				theXCoord = ioYCoord;
				theYCoord = static_cast<KUInt16>(mPhysicalHeight - ioXCoord - 1);
				break;

			case kOrientation_AppleLeft:
				theXCoord = static_cast<KUInt16>(mPhysicalHeight - ioXCoord - 1);
				theYCoord = static_cast<KUInt16>(mPhysicalWidth - ioYCoord - 1);
				break;
		}
		ioXCoord = theXCoord;
		ioYCoord = theYCoord;
	}
}

// -------------------------------------------------------------------------- //
//  * TransferState( TStream* )
// -------------------------------------------------------------------------- //
void
TScreenManager::TransferState(TStream* inStream)
{
	KUInt32 t;

	// Screen orientation
	t = mScreenOrientation;
	inStream->TransferInt32BE(t);
	inStream->CheckLimit(t, kOrientation_AppleLeft, "the screen orientation");
	SetScreenOrientation((EOrientation) t);

	// Contrast and backlight
	inStream->TransferInt32BE(mContrast, kDefaultContrast);
	inStream->TransferBoolean(mBacklight, kDefaultBacklight);

	// Screen pixel buffer
	KUInt32 count = mPortraitWidth * mPortraitHeight * kBitsPerPixel / 8;
	{
		std::lock_guard<std::mutex> lock(mScreenMutex);
		inStream->Transfer(mScreenBuffer, &count);
	}

	ContrastChanged(mContrast);
	BacklightChanged(mBacklight);

	// Refresh the display on restore
	if (inStream->IsReading())
	{
		SRect fullScreen;
		fullScreen.fTop = 0;
		fullScreen.fLeft = 0;
		fullScreen.fBottom = static_cast<KUInt16>(GetActualScreenHeight());
		fullScreen.fRight = static_cast<KUInt16>(GetActualScreenWidth());
		UpdateScreenRect(&fullScreen);
	}
}

// -------------------------------------------------------------------------- //
//  * OverlayOff()
// -------------------------------------------------------------------------- //
void
TScreenManager::OverlayOff()
{
	mOverlayIsOn = false;
	OverlayFlush();
}

// -------------------------------------------------------------------------- //
//  * OverlayFlush()
// -------------------------------------------------------------------------- //
void
TScreenManager::OverlayFlush()
{
	UpdateScreenRect(&mOverlayRect);
}

// -------------------------------------------------------------------------- //
//  * OverlayClear()
// -------------------------------------------------------------------------- //
void
TScreenManager::OverlayClear(KSInt32 line)
{
	if (line == -1)
	{
		memset(mOverlayIsDirty, 0, sizeof(mOverlayIsDirty));
		memset(mOverlay, 32, sizeof(mOverlay));
	} else if (line >= 0 && line <= 3)
	{
		if (mOverlayIsDirty[line])
		{
			mOverlayIsDirty[line] = 0;
			memset(mOverlay[line], 32, sizeof(mOverlay[line]));
		}
	}
}

// -------------------------------------------------------------------------- //
//  * OverlayPrintAt( int, int, const char*, char )
//  The screen overlay area ia small text screen (40x4 characters) that is
//  rendered on top of the Einstein screen. It is used to show boot progress
//  or inform the user of error conditions.
// -------------------------------------------------------------------------- //
void
TScreenManager::OverlayPrintAt(KSInt32 x, KSInt32 y, const char* text, bool centered)
{
	size_t len = strlen(text);
	if (centered)
	{
		if (len > 40)
			len = 40;
		std::size_t i, margin = (40 - len) / 2;
		char* dst = mOverlay[y];
		const char* src = text;
		for (i = margin; i > 0; i--)
			*dst++ = 32;
		for (i = len; i > 0; i--)
			*dst++ = *src++;
		for (i = 40 - len - margin; i > 0; i--)
			*dst++ = 32;
	} else
	{
		if (len + x > 40)
			len = 40 - x;
		memcpy(mOverlay[y] + x, text, len);
	}
	mOverlayIsDirty[y] = 1;
}

// -------------------------------------------------------------------------- //
//  * OverlayPrintProgress( KUInt32, KUInt32 )
// -------------------------------------------------------------------------- //
void
TScreenManager::OverlayPrintProgress(KSInt32 y, KUInt32 percent)
{
	if (percent > 100)
		percent = 100;
	snprintf(mOverlay[y], 39, "%3d%%", (unsigned int) percent);
	int i, n = percent * 34 / 100;
	char* d = mOverlay[y] + 4;
	*d++ = 1;
	for (i = n; i > 0; i--)
		*d++ = 3;
	for (i = 34 - n; i > 0; i--)
		*d++ = 2;
	*d++ = 4;
	mOverlayIsDirty[y] = 1;
}

KUInt8 TScreenManager::mFontData[128][13] = {
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x01, 0x03, 0x06, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x06, 0x03, 0x01, 0x00 }, // (    Progress bar elements
	{ 0x00, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0xff, 0x00 }, //  =
	{ 0x00, 0xff, 0xff, 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00, 0xff, 0xff, 0x00 }, //   #
	{ 0x00, 0x80, 0xc0, 0x60, 0x30, 0x30, 0x30, 0x30, 0x30, 0x60, 0xc0, 0x80, 0x00 }, //    )
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, //
	{ 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, // ' '
	{ 0x00, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x00, 0x10, 0x00, 0x00, 0x00 }, // '!'
	{ 0x00, 0x24, 0x24, 0x24, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, // '"'
	{ 0x00, 0x00, 0x24, 0x24, 0x7e, 0x24, 0x7e, 0x24, 0x24, 0x00, 0x00, 0x00, 0x00 }, // '#'
	{ 0x00, 0x10, 0x3c, 0x50, 0x50, 0x38, 0x14, 0x14, 0x78, 0x10, 0x00, 0x00, 0x00 }, // '$'
	{ 0x00, 0x22, 0x52, 0x24, 0x08, 0x08, 0x10, 0x24, 0x2a, 0x44, 0x00, 0x00, 0x00 }, // '%'
	{ 0x00, 0x00, 0x00, 0x30, 0x48, 0x48, 0x30, 0x4a, 0x44, 0x3a, 0x00, 0x00, 0x00 }, // '&'
	{ 0x00, 0x10, 0x10, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, // '''
	{ 0x00, 0x04, 0x08, 0x08, 0x10, 0x10, 0x10, 0x08, 0x08, 0x04, 0x00, 0x00, 0x00 }, // '('
	{ 0x00, 0x20, 0x10, 0x10, 0x08, 0x08, 0x08, 0x10, 0x10, 0x20, 0x00, 0x00, 0x00 }, // ')'
	{ 0x00, 0x00, 0x00, 0x24, 0x18, 0x7e, 0x18, 0x24, 0x00, 0x00, 0x00, 0x00, 0x00 }, // '*'
	{ 0x00, 0x00, 0x00, 0x10, 0x10, 0x7c, 0x10, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00 }, // '+'
	{ 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x38, 0x30, 0x40, 0x00, 0x00 }, // ','
	{ 0x00, 0x00, 0x00, 0x00, 0x00, 0x7c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, // '-'
	{ 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x38, 0x10, 0x00, 0x00 }, // '.'
	{ 0x00, 0x02, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x80, 0x00, 0x00, 0x00 }, // '/'
	{ 0x00, 0x18, 0x24, 0x42, 0x42, 0x42, 0x42, 0x42, 0x24, 0x18, 0x00, 0x00, 0x00 }, // '0'
	{ 0x00, 0x10, 0x30, 0x50, 0x10, 0x10, 0x10, 0x10, 0x10, 0x7c, 0x00, 0x00, 0x00 }, // '1'
	{ 0x00, 0x3c, 0x42, 0x42, 0x02, 0x04, 0x18, 0x20, 0x40, 0x7e, 0x00, 0x00, 0x00 }, // '2'
	{ 0x00, 0x7e, 0x02, 0x04, 0x08, 0x1c, 0x02, 0x02, 0x42, 0x3c, 0x00, 0x00, 0x00 }, // '3'
	{ 0x00, 0x04, 0x0c, 0x14, 0x24, 0x44, 0x44, 0x7e, 0x04, 0x04, 0x00, 0x00, 0x00 }, // '4'
	{ 0x00, 0x7e, 0x40, 0x40, 0x5c, 0x62, 0x02, 0x02, 0x42, 0x3c, 0x00, 0x00, 0x00 }, // '5'
	{ 0x00, 0x1c, 0x20, 0x40, 0x40, 0x5c, 0x62, 0x42, 0x42, 0x3c, 0x00, 0x00, 0x00 }, // '6'
	{ 0x00, 0x7e, 0x02, 0x04, 0x08, 0x08, 0x10, 0x10, 0x20, 0x20, 0x00, 0x00, 0x00 }, // '7'
	{ 0x00, 0x3c, 0x42, 0x42, 0x42, 0x3c, 0x42, 0x42, 0x42, 0x3c, 0x00, 0x00, 0x00 }, // '8'
	{ 0x00, 0x3c, 0x42, 0x42, 0x46, 0x3a, 0x02, 0x02, 0x04, 0x38, 0x00, 0x00, 0x00 }, // '9'
	{ 0x00, 0x00, 0x00, 0x10, 0x38, 0x10, 0x00, 0x00, 0x10, 0x38, 0x10, 0x00, 0x00 }, // ':'
	{ 0x00, 0x00, 0x00, 0x10, 0x38, 0x10, 0x00, 0x00, 0x38, 0x30, 0x40, 0x00, 0x00 }, // ';'
	{ 0x00, 0x04, 0x08, 0x10, 0x20, 0x40, 0x20, 0x10, 0x08, 0x04, 0x00, 0x00, 0x00 }, // '<'
	{ 0x00, 0x00, 0x00, 0x00, 0x7f, 0x00, 0x7f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, // '='
	{ 0x00, 0x40, 0x20, 0x10, 0x08, 0x04, 0x08, 0x10, 0x20, 0x40, 0x00, 0x00, 0x00 }, // '>'
	{ 0x00, 0x3c, 0x42, 0x42, 0x02, 0x04, 0x08, 0x08, 0x00, 0x08, 0x00, 0x00, 0x00 }, // '?'
	{ 0x00, 0x3c, 0x42, 0x42, 0x4e, 0x52, 0x56, 0x4a, 0x40, 0x3c, 0x00, 0x00, 0x00 }, // '@'
	{ 0x00, 0x18, 0x24, 0x42, 0x42, 0x42, 0x7e, 0x42, 0x42, 0x42, 0x00, 0x00, 0x00 }, // 'A'
	{ 0x00, 0x78, 0x44, 0x42, 0x44, 0x78, 0x44, 0x42, 0x44, 0x78, 0x00, 0x00, 0x00 }, // 'B'
	{ 0x00, 0x3c, 0x42, 0x40, 0x40, 0x40, 0x40, 0x40, 0x42, 0x3c, 0x00, 0x00, 0x00 }, // 'C'
	{ 0x00, 0x78, 0x44, 0x42, 0x42, 0x42, 0x42, 0x42, 0x44, 0x78, 0x00, 0x00, 0x00 }, // 'D'
	{ 0x00, 0x7e, 0x40, 0x40, 0x40, 0x78, 0x40, 0x40, 0x40, 0x7e, 0x00, 0x00, 0x00 }, // 'E'
	{ 0x00, 0x7e, 0x40, 0x40, 0x40, 0x78, 0x40, 0x40, 0x40, 0x40, 0x00, 0x00, 0x00 }, // 'F'
	{ 0x00, 0x3c, 0x42, 0x40, 0x40, 0x40, 0x4e, 0x42, 0x46, 0x3a, 0x00, 0x00, 0x00 }, // 'G'
	{ 0x00, 0x42, 0x42, 0x42, 0x42, 0x7e, 0x42, 0x42, 0x42, 0x42, 0x00, 0x00, 0x00 }, // 'H'
	{ 0x00, 0x7c, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x7c, 0x00, 0x00, 0x00 }, // 'I'
	{ 0x00, 0x1e, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x44, 0x38, 0x00, 0x00, 0x00 }, // 'J'
	{ 0x00, 0x42, 0x44, 0x48, 0x50, 0x60, 0x50, 0x48, 0x44, 0x42, 0x00, 0x00, 0x00 }, // 'K'
	{ 0x00, 0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x7e, 0x00, 0x00, 0x00 }, // 'L'
	{ 0x00, 0x82, 0x82, 0xc6, 0xaa, 0x92, 0x92, 0x82, 0x82, 0x82, 0x00, 0x00, 0x00 }, // 'M'
	{ 0x00, 0x42, 0x42, 0x62, 0x52, 0x4a, 0x46, 0x42, 0x42, 0x42, 0x00, 0x00, 0x00 }, // 'N'
	{ 0x00, 0x3c, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x3c, 0x00, 0x00, 0x00 }, // 'O'
	{ 0x00, 0x7c, 0x42, 0x42, 0x42, 0x7c, 0x40, 0x40, 0x40, 0x40, 0x00, 0x00, 0x00 }, // 'P'
	{ 0x00, 0x3c, 0x42, 0x42, 0x42, 0x42, 0x42, 0x52, 0x4a, 0x3c, 0x02, 0x00, 0x00 }, // 'Q'
	{ 0x00, 0x7c, 0x42, 0x42, 0x42, 0x7c, 0x50, 0x48, 0x44, 0x42, 0x00, 0x00, 0x00 }, // 'R'
	{ 0x00, 0x3c, 0x42, 0x40, 0x40, 0x3c, 0x02, 0x02, 0x42, 0x3c, 0x00, 0x00, 0x00 }, // 'S'
	{ 0x00, 0xfe, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x00, 0x00, 0x00 }, // 'T'
	{ 0x00, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x3c, 0x00, 0x00, 0x00 }, // 'U'
	{ 0x00, 0x82, 0x82, 0x44, 0x44, 0x44, 0x28, 0x28, 0x28, 0x10, 0x00, 0x00, 0x00 }, // 'V'
	{ 0x00, 0x82, 0x82, 0x82, 0x82, 0x92, 0x92, 0x92, 0xaa, 0x44, 0x00, 0x00, 0x00 }, // 'W'
	{ 0x00, 0x82, 0x82, 0x44, 0x28, 0x10, 0x28, 0x44, 0x82, 0x82, 0x00, 0x00, 0x00 }, // 'X'
	{ 0x00, 0x82, 0x82, 0x44, 0x28, 0x10, 0x10, 0x10, 0x10, 0x10, 0x00, 0x00, 0x00 }, // 'Y'
	{ 0x00, 0x7e, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x40, 0x7e, 0x00, 0x00, 0x00 }, // 'Z'
	{ 0x00, 0x3c, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x3c, 0x00, 0x00, 0x00 }, // '['
	{ 0x00, 0x80, 0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x02, 0x00, 0x00, 0x00 }, // '\'
	{ 0x00, 0x78, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x78, 0x00, 0x00, 0x00 }, // ']'
	{ 0x00, 0x10, 0x28, 0x44, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, // '^'
	{ 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xfe, 0x00, 0x00 }, // '_'
	{ 0x10, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, // '`'
	{ 0x00, 0x00, 0x00, 0x00, 0x3c, 0x02, 0x3e, 0x42, 0x46, 0x3a, 0x00, 0x00, 0x00 }, // 'a'
	{ 0x00, 0x40, 0x40, 0x40, 0x5c, 0x62, 0x42, 0x42, 0x62, 0x5c, 0x00, 0x00, 0x00 }, // 'b'
	{ 0x00, 0x00, 0x00, 0x00, 0x3c, 0x42, 0x40, 0x40, 0x42, 0x3c, 0x00, 0x00, 0x00 }, // 'c'
	{ 0x00, 0x02, 0x02, 0x02, 0x3a, 0x46, 0x42, 0x42, 0x46, 0x3a, 0x00, 0x00, 0x00 }, // 'd'
	{ 0x00, 0x00, 0x00, 0x00, 0x3c, 0x42, 0x7e, 0x40, 0x42, 0x3c, 0x00, 0x00, 0x00 }, // 'e'
	{ 0x00, 0x1c, 0x22, 0x20, 0x20, 0x7c, 0x20, 0x20, 0x20, 0x20, 0x00, 0x00, 0x00 }, // 'f'
	{ 0x00, 0x00, 0x00, 0x00, 0x3a, 0x44, 0x44, 0x38, 0x40, 0x3c, 0x42, 0x3c, 0x00 }, // 'g'
	{ 0x00, 0x40, 0x40, 0x40, 0x5c, 0x62, 0x42, 0x42, 0x42, 0x42, 0x00, 0x00, 0x00 }, // 'h'
	{ 0x00, 0x00, 0x10, 0x00, 0x30, 0x10, 0x10, 0x10, 0x10, 0x7c, 0x00, 0x00, 0x00 }, // 'i'
	{ 0x00, 0x00, 0x04, 0x00, 0x0c, 0x04, 0x04, 0x04, 0x04, 0x44, 0x44, 0x38, 0x00 }, // 'j'
	{ 0x00, 0x40, 0x40, 0x40, 0x44, 0x48, 0x70, 0x48, 0x44, 0x42, 0x00, 0x00, 0x00 }, // 'k'
	{ 0x00, 0x30, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x7c, 0x00, 0x00, 0x00 }, // 'l'
	{ 0x00, 0x00, 0x00, 0x00, 0xec, 0x92, 0x92, 0x92, 0x92, 0x82, 0x00, 0x00, 0x00 }, // 'm'
	{ 0x00, 0x00, 0x00, 0x00, 0x5c, 0x62, 0x42, 0x42, 0x42, 0x42, 0x00, 0x00, 0x00 }, // 'n'
	{ 0x00, 0x00, 0x00, 0x00, 0x3c, 0x42, 0x42, 0x42, 0x42, 0x3c, 0x00, 0x00, 0x00 }, // 'o'
	{ 0x00, 0x00, 0x00, 0x00, 0x5c, 0x62, 0x42, 0x62, 0x5c, 0x40, 0x40, 0x40, 0x00 }, // 'p'
	{ 0x00, 0x00, 0x00, 0x00, 0x3a, 0x46, 0x42, 0x46, 0x3a, 0x02, 0x02, 0x02, 0x00 }, // 'q'
	{ 0x00, 0x00, 0x00, 0x00, 0x5c, 0x22, 0x20, 0x20, 0x20, 0x20, 0x00, 0x00, 0x00 }, // 'r'
	{ 0x00, 0x00, 0x00, 0x00, 0x3c, 0x42, 0x30, 0x0c, 0x42, 0x3c, 0x00, 0x00, 0x00 }, // 's'
	{ 0x00, 0x00, 0x20, 0x20, 0x7c, 0x20, 0x20, 0x20, 0x22, 0x1c, 0x00, 0x00, 0x00 }, // 't'
	{ 0x00, 0x00, 0x00, 0x00, 0x44, 0x44, 0x44, 0x44, 0x44, 0x3a, 0x00, 0x00, 0x00 }, // 'u'
	{ 0x00, 0x00, 0x00, 0x00, 0x44, 0x44, 0x44, 0x28, 0x28, 0x10, 0x00, 0x00, 0x00 }, // 'v'
	{ 0x00, 0x00, 0x00, 0x00, 0x82, 0x82, 0x92, 0x92, 0xaa, 0x44, 0x00, 0x00, 0x00 }, // 'w'
	{ 0x00, 0x00, 0x00, 0x00, 0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0x00, 0x00, 0x00 }, // 'x'
	{ 0x00, 0x00, 0x00, 0x00, 0x42, 0x42, 0x42, 0x46, 0x3a, 0x02, 0x42, 0x3c, 0x00 }, // 'y'
	{ 0x00, 0x00, 0x00, 0x00, 0x7e, 0x04, 0x08, 0x10, 0x20, 0x7e, 0x00, 0x00, 0x00 }, // 'z'
	{ 0x00, 0x0e, 0x10, 0x10, 0x08, 0x30, 0x08, 0x10, 0x10, 0x0e, 0x00, 0x00, 0x00 }, // '{'
	{ 0x00, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x00, 0x00, 0x00 }, // '|'
	{ 0x00, 0x70, 0x08, 0x08, 0x10, 0x0c, 0x10, 0x08, 0x08, 0x70, 0x00, 0x00, 0x00 }, // '}'
	{ 0x00, 0x24, 0x54, 0x48, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, // '~'
	{ 0x00, 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7f, 0x00, 0x00 }, // DEL
};

// -------------------------------------------------------------------------- //
// PNG
// The image is not compressed (stored deflate blocks), so no library is needed.
// -------------------------------------------------------------------------- //

/// CRC-32 of IEEE 802.3, which PNG uses.
static constexpr auto kPNGCRCTable = []() {
	std::array<uint32_t, 256> table {};
	for (uint32_t n = 0; n < 256; n++)
	{
		uint32_t c = n;
		for (int k = 0; k < 8; k++)
			c = (c & 1) ? 0xEDB88320U ^ (c >> 1) : c >> 1;
		table[n] = c;
	}
	return table;
}();

static void
PNGPutBE32(std::vector<uint8_t>& ioOut, uint32_t inValue)
{
	for (int shift = 24; shift >= 0; shift -= 8)
		ioOut.push_back(static_cast<uint8_t>(inValue >> shift));
}

static void
PNGPutChunk(std::vector<uint8_t>& ioOut, const char* inType, const std::vector<uint8_t>& inData)
{
	PNGPutBE32(ioOut, static_cast<uint32_t>(inData.size()));
	const std::size_t start = ioOut.size();
	ioOut.insert(ioOut.end(), inType, inType + 4);
	ioOut.insert(ioOut.end(), inData.begin(), inData.end());
	uint32_t crc = 0xFFFFFFFFU;
	for (std::size_t i = start; i < ioOut.size(); i++)
		crc = kPNGCRCTable[(crc ^ ioOut[i]) & 0xFF] ^ (crc >> 8);
	PNGPutBE32(ioOut, crc ^ 0xFFFFFFFFU);
}

/// inScanlines holds the filter type (0) and the 8-bit gray pixels of each row.
static std::vector<uint8_t>
MakeGrayscalePNG(uint32_t inWidth, uint32_t inHeight, const std::vector<uint8_t>& inScanlines)
{
	std::vector<uint8_t> zlib = { 0x78, 0x01 };
	uint32_t adlerA = 1, adlerB = 0;
	std::size_t pos = 0;
	do
	{
		const std::size_t len = std::min<std::size_t>(65535, inScanlines.size() - pos);
		const bool last = (pos + len == inScanlines.size());
		zlib.push_back(last ? 1 : 0);
		zlib.push_back(static_cast<uint8_t>(len));
		zlib.push_back(static_cast<uint8_t>(len >> 8));
		zlib.push_back(static_cast<uint8_t>(~len));
		zlib.push_back(static_cast<uint8_t>(~len >> 8));
		for (std::size_t i = 0; i < len; i++)
		{
			const uint8_t b = inScanlines[pos + i];
			zlib.push_back(b);
			adlerA = (adlerA + b) % 65521;
			adlerB = (adlerB + adlerA) % 65521;
		}
		pos += len;
	} while (pos < inScanlines.size());
	PNGPutBE32(zlib, (adlerB << 16) | adlerA);

	std::vector<uint8_t> ihdr;
	PNGPutBE32(ihdr, inWidth);
	PNGPutBE32(ihdr, inHeight);
	// 8 bits, grayscale, deflate, adaptive filtering, no interlace
	ihdr.insert(ihdr.end(), { 8, 0, 0, 0, 0 });

	std::vector<uint8_t> png = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
	PNGPutChunk(png, "IHDR", ihdr);
	PNGPutChunk(png, "IDAT", zlib);
	PNGPutChunk(png, "IEND", {});
	return png;
}

#ifdef _WIN32
static std::wstring
WidePath(const std::string& inPath)
{
	const int size = ::MultiByteToWideChar(CP_UTF8, 0, inPath.c_str(), -1, nullptr, 0);
	std::wstring wide(size > 0 ? size : 1, L'\0');
	(void) ::MultiByteToWideChar(CP_UTF8, 0, inPath.c_str(), -1, wide.data(), size);
	return wide;
}
#endif

/// Create a file for writing. Never opens a file, or follows a link, that is
/// already there. fopen()'s "x" does this too, but not in msvcrt.dll.
static FILE*
CreateNewFile(const std::string& inPath)
{
#ifdef _WIN32
	const int fd = ::_wopen(WidePath(inPath).c_str(),
		_O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY, _S_IREAD | _S_IWRITE);
	if (fd < 0)
		return nullptr;
	FILE* file = ::_fdopen(fd, "wb");
	if (file == nullptr)
		::_close(fd);
#else
	const int fd = ::open(inPath.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
	if (fd < 0)
		return nullptr;
	FILE* file = ::fdopen(fd, "wb");
	if (file == nullptr)
		::close(fd);
#endif
	return file;
}

static bool
ReplaceFile(const std::string& inFrom, const std::string& inTo)
{
#ifdef _WIN32
	return ::MoveFileExW(WidePath(inFrom).c_str(), WidePath(inTo).c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
#else
	return std::rename(inFrom.c_str(), inTo.c_str()) == 0;
#endif
}

static void
DeleteFileAt(const std::string& inPath)
{
#ifdef _WIN32
	(void) ::DeleteFileW(WidePath(inPath).c_str());
#else
	(void) ::unlink(inPath.c_str());
#endif
}

// -------------------------------------------------------------------------- //
//  * TakeSnapshot( const std::string& ) const
// -------------------------------------------------------------------------- //
int
TScreenManager::TakeSnapshot(const std::string& inPath) const
{
	static_assert(kBitsPerPixel == 4, "TakeSnapshot() expects 16 grays");

	// Only copy the screen while we hold the mutex.
	std::vector<uint8_t> screen;
	uint32_t width, height;
	{
		std::lock_guard<std::mutex> lock(mScreenMutex);
		if (mScreenBuffer == nullptr)
			return -1;
		width = GetActualScreenWidth();
		height = GetActualScreenHeight();
		screen.assign(mScreenBuffer, mScreenBuffer + width * height / 2);
	}

	// The left pixel is in the high nibble, 0 is black.
	std::vector<uint8_t> scanlines;
	scanlines.reserve((width + 1) * height);
	for (uint32_t y = 0; y < height; y++)
	{
		scanlines.push_back(0);
		const uint8_t* row = screen.data() + y * (width / 2);
		for (uint32_t x = 0; x < width; x++)
		{
			const uint8_t gray = (x & 1) ? (row[x / 2] & 0x0F) : (row[x / 2] >> 4);
			scanlines.push_back(static_cast<uint8_t>(gray * 17));
		}
	}
	const std::vector<uint8_t> png = MakeGrayscalePNG(width, height, scanlines);

	// Write a temporary file, then rename it, so a reader never sees half a file.
	std::string tmp;
	FILE* file = nullptr;
	for (int i = 0; i < 100 && file == nullptr; i++)
	{
		tmp = inPath + "." + std::to_string(i) + ".tmp";
		file = CreateNewFile(tmp);
		if (file == nullptr && errno != EEXIST)
			return -1;
	}
	if (file == nullptr)
		return -1;
	bool ok = std::fwrite(png.data(), 1, png.size(), file) == png.size();
	ok = (std::fclose(file) == 0) && ok;
	ok = ok && ReplaceFile(tmp, inPath);
	if (!ok)
		DeleteFileAt(tmp);
	return ok ? 0 : -1;
}

// ======================================================================= //
// "Our attitude with TCP/IP is, `Hey, we'll do it, but don't make a big   //
// system, because we can't fix it if it breaks -- nobody can.'"           //
//                                                                         //
// "TCP/IP is OK if you've got a little informal club, and it doesn't make //
// any difference if it takes a while to fix it."                          //
//                 -- Ken Olson, in Digital News, 1988                     //
// ======================================================================= //
