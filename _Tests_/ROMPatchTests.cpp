// ==============================
// File:			ROMPatchTests.cpp
// Project:			Einstein
//
// Copyright 2026 by Paul Guyot and contributors.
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

#include "Emulator/JIT/JIT.h"

#ifdef JITTARGET_GENERIC

#include "Emulator/TMemoryConsts.h"
#include "Emulator/ROM/TROMImage.h"
#include "Emulator/JIT/Generic/TJITGenericROMPatch.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <vector>

// CheckSerialNumber must return at once, or the boot scripts after it are
// skipped and ink vanishes while writing. The ROMs are not part of the sources,
// so the original words of the function are placed in an empty image.

static const KUInt32 kCheckSerialNumberUS = 0x005691F0 / 4;
static const KUInt32 kCheckSerialNumberD = 0x005891A4 / 4;

using Words = std::vector<KUInt32>;

static const Words kOriginal { 0x270D3B30, 0xA3182820, 0xC21938A4 };
static const Words kPatched { 0x22023B30, 0xA3182820, 0xC21938A4 }; // push nil; return

/// Put the words at an offset in an empty image, patch it, and read them back.
static Words
PatchWordsAt(KUInt32 inOffset, const Words& inWords, KSInt32 inROMId)
{
	Words theROM(TMemoryConsts::kHighROMEnd / sizeof(KUInt32));
	std::copy(inWords.begin(), inWords.end(), theROM.begin() + inOffset);
	TJITGenericPatchManager::DoPatchROM(theROM.data(), inROMId);
	return Words(theROM.begin() + inOffset, theROM.begin() + inOffset + inWords.size());
}

TEST(ROMPatchTests, CheckSerialNumberReturnsAtOnce)
{
	EXPECT_EQ(PatchWordsAt(kCheckSerialNumberUS, kOriginal, TROMImage::k717006), kPatched);
	EXPECT_EQ(PatchWordsAt(kCheckSerialNumberD, kOriginal, TROMImage::kMP2x00DROM), kPatched);
}

TEST(ROMPatchTests, CheckSerialNumberLeavesOtherCodeAlone)
{
	// One word differs: this is not the function we know.
	Words theOther = kOriginal;
	theOther.back() ^= 1;
	EXPECT_EQ(PatchWordsAt(kCheckSerialNumberUS, theOther, TROMImage::k717006), theOther);
	EXPECT_EQ(PatchWordsAt(kCheckSerialNumberD, theOther, TROMImage::kMP2x00DROM), theOther);

	// No address is known for these ROMs.
	EXPECT_EQ(PatchWordsAt(kCheckSerialNumberUS, kOriginal, TROMImage::kEMate300ROM), kOriginal);
	EXPECT_EQ(PatchWordsAt(kCheckSerialNumberUS, kOriginal, TROMImage::kWatsonROM), kOriginal);
}

#endif
