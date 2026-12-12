// ==============================
// File:			TPCMCIAController.cp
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

#include "TPCMCIAController.h"

// ANSI C & POSIX
#include <assert.h>

// Einstein
#include "Emulator/TARMProcessor.h"
#include "Emulator/TEmulator.h"
#include "Emulator/TInterruptManager.h"
#include "Emulator/Log/EinsteinLog.h"
#include "Emulator/PCMCIA/TPCMCIACard.h"
#include "K/Log/KLog.h"
#include <K/Streams/TMemoryStream.h>
#include <K/Streams/TStream.h>

#define DEBUGPCMCIA 1

// -------------------------------------------------------------------------- //
// Constantes
// -------------------------------------------------------------------------- //

// Largest card state block in a state file. Today the blocks are small, but a
// linear card holds up to 64 MB plus a few KB for the CIS, in case its
// contents are saved one day.
static const KUInt32 kMaxCardStateSize = 64 * 1024 * 1024 + 4096;

// -------------------------------------------------------------------------- //
//  * TPCMCIAController( TLog*, TEmulator*, int )
// -------------------------------------------------------------------------- //
TPCMCIAController::TPCMCIAController(
	TEmulator* inEmulator,
	int inSocketIx) :
		mIntManager(inEmulator->GetInterruptManager()),
		mEmulator(inEmulator),
		mSocketIx(inSocketIx)
{
}

// -------------------------------------------------------------------------- //
//  * ~TPCMCIAController( void )
// -------------------------------------------------------------------------- //
TPCMCIAController::~TPCMCIAController(void)
{
	std::lock_guard<std::mutex> lock(mCardMutex);
	if (mCard)
	{
		mCard->Remove();
	}
}

// -------------------------------------------------------------------------- //
//  * Read( KUInt32 )
// -------------------------------------------------------------------------- //
KUInt32
TPCMCIAController::Read(KUInt32 inOffset)
{
	std::lock_guard<std::mutex> lock(mCardMutex);
	KUInt32 theResult = 0;
	if (!(inOffset & ~kAttrEndMask))
	{
		if (mCard)
		{
			theResult = mCard->ReadAttr(inOffset);
		}
	} else if (!(inOffset & ~kIOEndMask))
	{
		if (mCard)
		{
			theResult = mCard->ReadIO(inOffset - kIOSpace);
		}
	} else if (!(inOffset & ~kMemEndMask))
	{
		if (mCard)
		{
			theResult = mCard->ReadMem(inOffset - kMemSpace);
		}
	} else if (inOffset == kHdWr_Reg0000)
	{
		theResult = mReg_0000;
	} else if (inOffset == kHdWr_IntCtrlReg)
	{
		theResult = mIntCtrlReg;
	} else if (inOffset == kHdWr_Reg0C00)
	{
		theResult = mReg_0C00;
	} else if (inOffset == kHdWr_Reg1000)
	{
		theResult = mReg_1000;
	} else if (inOffset == kHdWr_Reg1400)
	{
		theResult = mReg_1400;
	} else if (inOffset == kHdWr_Reg1800)
	{
		theResult = mReg_1800;
	} else if (inOffset == kHdWr_Reg1C00)
	{
		theResult = UpdatePins();
	} else if (inOffset == kHdWr_Reg2000)
	{
		theResult = mReg_2000;
	} else if (inOffset == kHdWr_Reg2400)
	{
		theResult = mReg_2400;
	} else if (inOffset == kHdWr_Reg2800)
	{
		theResult = mReg_2800;
	} else if (inOffset == kHdWr_Reg2C00)
	{
		theResult = mReg_2C00;
	} else if (inOffset == kHdWr_Reg3000)
	{
		theResult = mReg_3000;
	} else if (inOffset == kHdWr_Reg3800)
	{
		theResult = mReg_3800;
	} else if (inOffset == kHdWr_Reg4400)
	{
		theResult = 0xFC;
#if DEBUGPCMCIA
	} else
	{

#endif
	}
#if DEBUGPCMCIA

#endif

	return theResult;
}

// -------------------------------------------------------------------------- //
//  * Write( KUInt32, KUInt32 )
// -------------------------------------------------------------------------- //
void
TPCMCIAController::Write(KUInt32 inOffset, KUInt32 inValue)
{
	std::lock_guard<std::mutex> lock(mCardMutex);
	K_LOG_TRACE(Einstein::Log::PCMCIA, "TPCMCIAController: Write word access to PCMCIA #%i at +0x%.8X (%.8X)",
		mSocketIx,
		(unsigned int) inOffset,
		(unsigned int) inValue);
	if (inOffset >= kHdWr_Reg0000 && inOffset <= kHdWr_Reg4400)
		LogRegister(inOffset, inValue);
	if (!(inOffset & ~kAttrEndMask))
	{
		if (mCard)
		{
			mCard->WriteAttr(inOffset, inValue);
		}
	} else if (!(inOffset & ~kIOEndMask))
	{
		if (mCard)
		{
			mCard->WriteIO(inOffset - kIOSpace, inValue);
		}
	} else if (!(inOffset & ~kMemEndMask))
	{
		if (mCard)
		{
			mCard->WriteMem(inOffset - kMemSpace, inValue);
		}
	} else if (inOffset == kHdWr_IntCtrlReg)
	{
		// Enabling an interrupt that is already pending raises it.
		mIntCtrlReg = inValue;
		UpdateInterruptLines();
	} else if (inOffset == kHdWr_Reg0800)
	{
		// Writing 1 clears the pending interrupt.
		mReg_0800 = inValue;
		mReg_0000 &= ~inValue;
	} else if (inOffset == kHdWr_Reg0C00)
	{
		mReg_0C00 = inValue;
		UpdateInterruptLines();
	} else if (inOffset == kHdWr_Reg1000)
	{
		mReg_1000 = inValue;
	} else if (inOffset == kHdWr_Reg1400)
	{
		mReg_1400 = inValue;
	} else if (inOffset == kHdWr_Reg1800)
	{
		mReg_1800 = inValue;
	} else if (inOffset == kHdWr_Reg1C00)
	{
		mReg_1C00 = inValue;
		if (mCard)
		{
			mCard->SetVPCPins(mReg_1C00);
		}
	} else if (inOffset == kHdWr_Reg2000)
	{
		mReg_2000 = inValue;
	} else if (inOffset == kHdWr_Reg2400)
	{
		mReg_2400 = inValue;
	} else if (inOffset == kHdWr_Reg2800)
	{
		mReg_2800 = inValue;
	} else if (inOffset == kHdWr_Reg2C00)
	{
		mReg_2C00 = inValue;
	} else if (inOffset == kHdWr_Reg3000)
	{
		mReg_3000 = inValue;
	} else if (inOffset == kHdWr_Reg3400)
	{
		mReg_3400 = inValue;
	} else if (inOffset == kHdWr_Reg3800)
	{
		mReg_3800 = inValue;
	} else if (inOffset == kHdWr_Reg3C00)
	{
		mReg_3C00 = inValue;
	} else if (inOffset == kHdWr_Reg4000)
	{
		mReg_4000 = inValue;
	}
}

// -------------------------------------------------------------------------- //
//  * ReadB( KUInt32 )
// -------------------------------------------------------------------------- //
KUInt8
TPCMCIAController::ReadB(KUInt32 inOffset)
{
	std::lock_guard<std::mutex> lock(mCardMutex);
	K_LOG_TRACE(Einstein::Log::PCMCIA,
		"TPCMCIAController: Read byte access to PCMCIA #%i at +0x%.8X",
		mSocketIx,
		(unsigned int) inOffset);
	KUInt8 theResult = 0;
	if (!(inOffset & ~kAttrEndMask))
	{
		if (mCard)
		{
			theResult = mCard->ReadAttrB(inOffset);
		}
	} else if (!(inOffset & ~kIOEndMask))
	{
		if (mCard)
		{
			theResult = mCard->ReadIOB(inOffset - kIOSpace);
		}
	} else if (!(inOffset & ~kMemEndMask))
	{
		if (mCard)
		{
			theResult = mCard->ReadMemB(inOffset - kMemSpace);
		}
	}

	return theResult;
}

// -------------------------------------------------------------------------- //
//  * WriteB( KUInt32, KUInt8 )
// -------------------------------------------------------------------------- //
void
TPCMCIAController::WriteB(KUInt32 inOffset, KUInt8 inValue)
{
	std::lock_guard<std::mutex> lock(mCardMutex);
	K_LOG_TRACE(Einstein::Log::PCMCIA,
		"TPCMCIAController: Write byte access to PCMCIA #%i at +0x%.8X (%.8X)",
		mSocketIx,
		(unsigned int) inOffset,
		(unsigned int) inValue);
	if (!(inOffset & ~kAttrEndMask))
	{
		if (mCard)
		{
			mCard->WriteAttrB(inOffset, inValue);
		}
	} else if (!(inOffset & ~kIOEndMask))
	{
		if (mCard)
		{
			mCard->WriteIOB(inOffset - kIOSpace, inValue);
		}
	} else if (!(inOffset & ~kMemEndMask))
	{
		if (mCard)
		{
			mCard->WriteMemB(inOffset - kMemSpace, inValue);
		}
	}
}

// -------------------------------------------------------------------------- //
//  * InsertCard( TPCMCIACard* )
// -------------------------------------------------------------------------- //
void
TPCMCIAController::InsertCard(std::unique_ptr<TPCMCIACard> inCard)
{
	std::lock_guard<std::mutex> lock(mCardMutex);
	assert(mCard == nullptr);
	assert(inCard != nullptr);

	KUInt32 theOldPins = UpdatePins();

	mCard = std::move(inCard);

	// Init the card.
	mCard->Init(this);

	// -CD1 and -CD2 go low. If the card server waits for a card, it has set
	// a falling edge interrupt on them. At boot, it polls instead.
	LatchPinChanges(theOldPins, UpdatePins());
}

// -------------------------------------------------------------------------- //
//  * TransferState( TStream* )
// -------------------------------------------------------------------------- //
// Which card is inserted is a preference. The card's state is saved as a tag
// and a block of known length, so that a different card can be skipped when
// the state is loaded.
void
TPCMCIAController::TransferState(TStream* inStream)
{
	std::lock_guard<std::mutex> lock(mCardMutex);
	// A reset clears pending and enabled interrupts. The other registers are
	// kept, because they also show whether a card is inserted.
	inStream->TransferInt32BE(mReg_0000, 0);
	inStream->TransferInt32BE(mIntCtrlReg, 0);
	inStream->TransferInt32BE(mReg_0800);
	inStream->TransferInt32BE(mReg_0C00);
	inStream->TransferInt32BE(mReg_1000);
	inStream->TransferInt32BE(mReg_1400);
	inStream->TransferInt32BE(mReg_1800);
	inStream->TransferInt32BE(mReg_1C00);
	inStream->TransferInt32BE(mReg_2000);
	inStream->TransferInt32BE(mReg_2400);
	inStream->TransferInt32BE(mReg_2800);
	inStream->TransferInt32BE(mReg_2C00);
	inStream->TransferInt32BE(mReg_3000);
	inStream->TransferInt32BE(mReg_3400);
	inStream->TransferInt32BE(mReg_3800);
	inStream->TransferInt32BE(mReg_3C00);
	inStream->TransferInt32BE(mReg_4000);

	KUInt32 theCardTag = mCard ? mCard->GetStateTag() : 0;
	if (inStream->IsResetting())
	{
		// Reset the card as well.
		if (mCard)
			mCard->TransferState(inStream);
	} else if (inStream->IsWriting())
	{
		TMemoryStream theCardState;
		if (mCard)
			mCard->TransferState(&theCardState);
		KUInt32 theSize = (KUInt32) theCardState.GetData().size();
		inStream->TransferInt32BE(theCardTag);
		inStream->TransferInt32BE(theSize);
		if (theSize > 0)
			inStream->Transfer((void*) theCardState.GetData().data(), &theSize);
	} else if (inStream->IsReading())
	{
		KUInt32 theSavedTag = 0;
		KUInt32 theSize = 0;
		inStream->TransferInt32BE(theSavedTag);
		inStream->TransferInt32BE(theSize);
		inStream->CheckDataSize(theSize, kMaxCardStateSize, "the PCMCIA card state size");
		std::vector<KUInt8> theData(theSize);
		if (theSize > 0)
			inStream->Transfer(theData.data(), &theSize);
		if (theSavedTag != theCardTag)
		{
			K_LOG_WARN(Einstein::Log::PCMCIA,
				"PCMCIA socket %d: the state was saved with a different card (or none). "
				"The card state is not loaded.",
				mSocketIx);
		} else if (mCard && theSize > 0)
		{
			TMemoryStream theCardState(theData.data(), theSize);
			mCard->TransferState(&theCardState);
		}
	}
}

// -------------------------------------------------------------------------- //
//  * TransferCardContents( TStream* )
// -------------------------------------------------------------------------- //
// The contents of the inserted card, only in debug files. TEmulator::LoadState()
// only gets here with the same kind and size of card, and only if the user
// agreed to overwrite contents that changed.
void
TPCMCIAController::TransferCardContents(TStream* inStream)
{
	std::lock_guard<std::mutex> lock(mCardMutex);
	KUInt32 theCardTag = mCard ? mCard->GetStateTag() : 0;
	KUInt32 theContentsTag = theCardTag;
	inStream->TransferInt32BE(theContentsTag);
	if (inStream->IsReading() && theContentsTag != theCardTag)
		throw std::runtime_error("the card contents were saved from a different kind of card");
	if (mCard)
		mCard->TransferContents(inStream);
}

// -------------------------------------------------------------------------- //
//  * RemoveCard( void )
// -------------------------------------------------------------------------- //
void
TPCMCIAController::RemoveCard(void)
{
	std::lock_guard<std::mutex> lock(mCardMutex);
	assert(mCard != nullptr);

	KUInt32 theOldPins = UpdatePins();

	mCard->Remove();

	mCard.reset();

	// The card lock/eject switch is wired to GPIO 2, 3, 13, 14 for sockets
	// 0..3 (gpioIntVectorNumbers in the ROM).
	if (mSocketIx == 0)
	{
		mEmulator->GetInterruptManager()->RaiseGPIO(1 << 0x2);
	} else if (mSocketIx == 1)
	{
		mEmulator->GetInterruptManager()->RaiseGPIO(1 << 0x3);
	}

	// -CD1 and -CD2 go high. Once a card is in, the card server sets a
	// rising edge interrupt on them.
	LatchPinChanges(theOldPins, UpdatePins());
}

// -------------------------------------------------------------------------- //
//  * RaiseInterrupt( int )
// -------------------------------------------------------------------------- //
void
TPCMCIAController::RaiseInterrupt(int inVector)
{

	mReg_0000 |= inVector;

	UpdateInterruptLines();
}

// -------------------------------------------------------------------------- //
//  * UpdateInterruptLines( void )
// -------------------------------------------------------------------------- //
void
TPCMCIAController::UpdateInterruptLines(void)
{
	// The ROM dispatches interrupts of all sockets on both CPU lines. The
	// handler on kPCMCIA0IntMask only looks at interrupts promoted to FIQ in
	// 0x0C00, the one on kPCMCIA1IntMask only looks at the others.
	KUInt32 theActive = mReg_0000 & mIntCtrlReg;
	if (theActive & mReg_0C00)
	{
		mIntManager->RaiseInterrupt(TInterruptManager::kPCMCIA0IntMask);
	}
	if (theActive & ~mReg_0C00)
	{
		mIntManager->RaiseInterrupt(TInterruptManager::kPCMCIA1IntMask);
	}
}

// -------------------------------------------------------------------------- //
//  * UpdatePins( void )
// -------------------------------------------------------------------------- //
KUInt32
TPCMCIAController::UpdatePins(void)
{
	// -CD1 and -CD2 are low when a card is inserted.
	if (mCard)
	{
		mReg_1C00 = mCard->GetVPCPins() & ~k1C00_CardIsPresent;
	} else
	{
		mReg_1C00 |= k1C00_CardIsPresent;
	}
	return mReg_1C00;
}

// -------------------------------------------------------------------------- //
//  * LatchPinChanges( KUInt32, KUInt32 )
// -------------------------------------------------------------------------- //
void
TPCMCIAController::LatchPinChanges(KUInt32 inOldPins, KUInt32 inNewPins)
{
	// Pin changes become pending interrupts if the edge is enabled in
	// 0x1000 (rising) or 0x1400 (falling).
	KUInt32 theChanges = ((~inOldPins & inNewPins) & mReg_1000)
		| ((inOldPins & ~inNewPins) & mReg_1400);
	if (theChanges)
	{
		RaiseInterrupt(theChanges);
	}
}

// -------------------------------------------------------------------------- //
//  * RaiseInterrupt( int )
// -------------------------------------------------------------------------- //
void
TPCMCIAController::LogRegister(KUInt32 reg, KUInt32 v)
{
	if (!K::Log::IsEnabled(Einstein::Log::PCMCIA, K::LogLevel::Trace))
		return;
	(void) reg;
	(void) v;
	char logInterrupts = 0;
	switch (reg)
	{
		case kHdWr_Reg0000:
			K_LOG_TRACE(Einstein::Log::PCMCIA, "---- PCMCIA Register 0000 (0x%04x) - active interrupts", v);
			logInterrupts = 1;
			break;
		case kHdWr_IntCtrlReg:
			K_LOG_TRACE(Einstein::Log::PCMCIA, "---- PCMCIA Register 0400 (0x%04x) - enabled interrupts", v);
			logInterrupts = 1;
			break;
		case kHdWr_Reg0800:
			K_LOG_TRACE(Einstein::Log::PCMCIA, "---- PCMCIA Register 0800 (0x%04x) - interrupts ?", v);
			logInterrupts = 1;
			break;
		case kHdWr_Reg0C00:
			K_LOG_TRACE(Einstein::Log::PCMCIA, "---- PCMCIA Register 0C00 (0x%04x) - promote interrupts to FIQ", v);
			logInterrupts = 1;
			break;
		case kHdWr_Reg1000:
			K_LOG_TRACE(Einstein::Log::PCMCIA, "---- PCMCIA Register 1000 (0x%04x) - interrupt on rising edge", v);
			logInterrupts = 1;
			break;
		case kHdWr_Reg1400:
			K_LOG_TRACE(Einstein::Log::PCMCIA, "---- PCMCIA Register 1400 (0x%04x) - interrupt on falling edge", v);
			logInterrupts = 1;
			break;
		case kHdWr_Reg1800:
			K_LOG_TRACE(Einstein::Log::PCMCIA, "---- PCMCIA Register 1800 (0x%04x) - interrupt causes wakeup", v);
			logInterrupts = 1;
			break;
		case kHdWr_Reg1C00:
			K_LOG_TRACE(Einstein::Log::PCMCIA, "---- PCMCIA Register 1c00 (0x%04x) - Pin access", v);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "  63/BVD1/-STSCHG/-PDTAG = %d", (v & k1C00_Pin63_46) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "     62/BVD2/-SPKR/-DASP = %d", (v & k1C00_Pin62_45) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                 36/-CD1 = %d", (v & k1C00_Pin36_26) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                 67/-CD2 = %d", (v & k1C00_Pin67_25) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                  43/VS1 = %d", (v & k1C00_Pin43_33) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                  57/VS2 = %d", (v & k1C00_Pin57_40) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "            61/REG/VDREQ = %d", (v & k1C00_Pin61_44) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "          07/-CE1/VPCTL1 = %d", (v & k1C00_Pin07_07) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "          42/-CE2/VPCTL2 = %d", (v & k1C00_Pin42_32) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "           33/WP/-IOIS16 = %d", (v & k1C00_Pin33_24) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "        16/RDY/-BSY/IREQ = %d", (v & k1C00_Pin16_37) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "           FIFOThreshold = %d", (v & k1C00_VWrFIFOThreshld) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "               FIFOEmpty = %d", (v & k1C00_VWrFIFOEmpty) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "              Write Fail = %d", (v & k1C00_VWriteFailure) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "               Read Fail = %d", (v & k1C00_VReadFailure) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x8000) != 0);
			break;
		case kHdWr_Reg2000:
			K_LOG_TRACE(Einstein::Log::PCMCIA, "---- PCMCIA Register 2000 (0x%04x) - FIFO", v);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0001) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0002) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0004) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0008) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0008) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "  k2000_RdWrQueueCtrl = 0x%02x", (v & 0x001f));
			K_LOG_TRACE(Einstein::Log::PCMCIA, "     k2000_EndianConvert = %d", (v & 0x0020) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0040) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "    k2000_HandshakeReady = %d", (v & 0x0080) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "        k2000_Assembly32 = %d", (v & 0x0100) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0200) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "          k2000_SwapSize = %d", (v & 0x0400) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "       k2000_DynamicSwap = %d", (v & 0x0800) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x1000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x2000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x4000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x8000) != 0);
			break;
		case kHdWr_Reg2400:
			K_LOG_TRACE(Einstein::Log::PCMCIA, "---- PCMCIA Register 2400 (0x%04x) - pin access and direction", v);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0001) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0002) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0004) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0008) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0010) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0020) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0040) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "      k2400_NoByteAccess = %d", (v & 0x0080) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "          k2400_SelectIO = %d", (v & 0x0100) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "    k2400_SWWriteProtect = %d", (v & 0x0200) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "         k2400_EnableBus = %d", (v & 0x0400) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "    k2400_EnableResetOut = %d", (v & 0x0800) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "       k2400_ResetPCMCIA = %d", (v & 0x1000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x2000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x4000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x8000) != 0);
			break;
		case kHdWr_Reg2800:
			K_LOG_TRACE(Einstein::Log::PCMCIA, "---- PCMCIA Register 2800 (0x%04x) - pullups and power", v);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0001) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0002) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0004) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0008) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0010) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "             k2800_VccOn = %d", (v & 0x0020) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0040) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0080) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0100) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0200) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "   SetPullupControl = 0x%04x", (v & 0x7C00));
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x8000) != 0);
			break;
		case kHdWr_Reg2C00:
			K_LOG_TRACE(Einstein::Log::PCMCIA, "---- PCMCIA Register 2C00 (0x%04x) - power, pin access", v);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0001) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0002) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                 k2C00_VppOn = %d", (v & 0x0004) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0008) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0010) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0020) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0040) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0080) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0100) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0200) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0400) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0800) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "            k2C00_VS1Out = %d", (v & 0x1000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "            k2C00_VS2Out = %d", (v & 0x2000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "            k2C00_VS1Dir = %d", (v & 0x4000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "            k2C00_VS2Dir = %d", (v & 0x8000) != 0);
			break;
		case kHdWr_Reg3000:
			K_LOG_TRACE(Einstein::Log::PCMCIA, "---- PCMCIA Register 3000 (0x%04x) - memory speed", v);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "       Memory Speed = 0x%04x", (v & 0x003f));
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0040) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0080) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0100) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0200) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0400) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0800) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x1000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x2000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x4000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x8000) != 0);
			break;
		case kHdWr_Reg3400:
			K_LOG_TRACE(Einstein::Log::PCMCIA, "---- PCMCIA Register 3400 (0x%04x) - ??", v);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0001) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0002) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0004) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0008) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0010) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0020) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0040) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0080) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0100) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0200) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0400) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0800) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x1000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x2000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x4000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x8000) != 0);
			break;
		case kHdWr_Reg3800:
			K_LOG_TRACE(Einstein::Log::PCMCIA, "---- PCMCIA Register 3800 (0x%04x) - I/O speed", v);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "          I/O Speed = 0x%04x", (v & 0x003f));
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0040) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0080) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0100) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0200) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0400) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0800) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x1000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x2000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x4000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x8000) != 0);
			break;
		case kHdWr_Reg3C00:
			K_LOG_TRACE(Einstein::Log::PCMCIA, "---- PCMCIA Register 3C00 (0x%04x) - ??", v);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0001) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0002) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0004) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0008) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0010) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0020) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0040) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0080) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0100) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0200) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0400) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0800) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x1000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x2000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x4000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x8000) != 0);
			break;
		case kHdWr_Reg4000:
			K_LOG_TRACE(Einstein::Log::PCMCIA, "---- PCMCIA Register 4000 (0x%04x) - ??", v);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0001) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0002) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0004) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0008) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0010) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0020) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0040) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0080) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0100) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0200) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0400) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0800) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x1000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x2000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x4000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x8000) != 0);
			break;
		case kHdWr_Reg4400:
			K_LOG_TRACE(Einstein::Log::PCMCIA, "---- PCMCIA Register 4400 (0x%04x) - ??", v);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0001) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0002) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0004) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0008) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0010) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0020) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0040) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0080) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0100) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0200) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0400) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x0800) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x1000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x2000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x4000) != 0);
			K_LOG_TRACE(Einstein::Log::PCMCIA, "                      ?? = %d", (v & 0x8000) != 0);
			break;
	}
	if (logInterrupts)
	{
		if (v & kSocketBusyIntVector)
			K_LOG_TRACE(Einstein::Log::PCMCIA, "    kSocketBusyIntVector = 1");
		if (v & kSocketStatusChangedIntVector)
			K_LOG_TRACE(Einstein::Log::PCMCIA, "    kSocketStatusChangedIntVector = 1");
		if (v & kSocketCardDetectedIntVector)
			K_LOG_TRACE(Einstein::Log::PCMCIA, "    kSocketCardDetectedIntVector = 1");
		if (v & kSocketCardLockIntVector)
			K_LOG_TRACE(Einstein::Log::PCMCIA, "    kSocketCardLockIntVector = 1");
		if (v & kSocketCardIREQIntVector)
			K_LOG_TRACE(Einstein::Log::PCMCIA, "    kSocketCardIREQIntVector = 1");
		if (v & kSocketSpeakerIntVector)
			K_LOG_TRACE(Einstein::Log::PCMCIA, "    kSocketSpeakerIntVector = 1");
		if (v & kSocketDREQIntVector)
			K_LOG_TRACE(Einstein::Log::PCMCIA, "    kSocketDREQIntVector = 1");
		if (v & kSocketWPIntVector)
			K_LOG_TRACE(Einstein::Log::PCMCIA, "    kSocketWPIntVector = 1");
		if (v & kSocketReadFailureIntVector)
			K_LOG_TRACE(Einstein::Log::PCMCIA, "    kSocketReadFailureIntVector = 1");
		if (v & kSocketWriteFailureIntVector)
			K_LOG_TRACE(Einstein::Log::PCMCIA, "    kSocketWriteFailureIntVector = 1");
		if (v & kSocketWrFIFOEmptyIntVector)
			K_LOG_TRACE(Einstein::Log::PCMCIA, "    kSocketWrFIFOEmptyIntVector = 1");
		if (v & kSocketWrFIFOThreshldIntVector)
			K_LOG_TRACE(Einstein::Log::PCMCIA, "    kSocketWrFIFOThreshldIntVector = 1");
	}
}

// ============================================================= //
// In computing, the mean time to failure keeps getting shorter. //
// ============================================================= //
