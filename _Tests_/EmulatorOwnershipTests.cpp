// ==============================
// File:			EmulatorOwnershipTests.cpp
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

#include "Emulator/TEmulator.h"
#include "Emulator/TMemory.h"
#include "Emulator/TMemoryConsts.h"
#include "Emulator/Network/TNetworkManager.h"
#include "Emulator/PCMCIA/TNE2000Card.h"
#include "Emulator/Platform/TPlatformManager.h"
#include "Emulator/Printer/TPrinterManager.h"
#include "Emulator/ROM/TROMImage.h"
#include "Emulator/Screen/TNullScreenManager.h"
#include "Emulator/Sound/TNullSoundManager.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <gtest/gtest.h>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace {

class TInMemoryROMImage : public TROMImage
{
public:
	TInMemoryROMImage()
	{
		std::vector<KUInt8> rom(TMemoryConsts::kROMEnd, 0);
		CreateImage(rom.data());
	}
};

struct SManagerTeardownState {
	TEmulator* emulator { nullptr };
	int soundDestroyed { 0 };
	int networkDestroyed { 0 };
	int printerDestroyed { 0 };
	bool soundDepsAlive { false };
	bool networkDepsAlive { false };
	bool printerDepsAlive { false };
	std::atomic<int> networkReadyCalls { 0 };
};

bool
AreCoreEmulatorDepsAlive(TEmulator* inEmulator, TMemory* inMemory, TInterruptManager* inInterruptManager)
{
	if (!inEmulator || !inMemory)
	{
		return false;
	}
	if (inInterruptManager && inInterruptManager != inEmulator->GetInterruptManager())
	{
		return false;
	}
	return inEmulator->GetPlatformManager() != nullptr
		&& inEmulator->GetDMAManager() != nullptr
		&& inEmulator->GetInterruptManager() != nullptr
		&& inMemory == inEmulator->GetMemory()
		&& inMemory->GetRAMSize() > 0;
}

class TTrackingSoundManager : public TNullSoundManager
{
public:
	explicit TTrackingSoundManager(SManagerTeardownState& inState) :
			mState(inState)
	{
	}

	~TTrackingSoundManager() override
	{
		mState.soundDestroyed++;
		mState.soundDepsAlive = AreCoreEmulatorDepsAlive(
			mState.emulator, GetMemory(), nullptr);
	}

private:
	SManagerTeardownState& mState;
};

class TTrackingNetworkManager : public TNullNetworkManager
{
public:
	explicit TTrackingNetworkManager(SManagerTeardownState& inState, int inArmedReadFD = -1) :
			mState(inState)
	{
#ifndef _WIN32
		if (inArmedReadFD >= 0)
		{
			fd_set readSet;
			FD_ZERO(&readSet);
			FD_SET(inArmedReadFD, &readSet);
			AsyncWaitForReadyToRead(inArmedReadFD + 1, &readSet);
		}
#else
		(void) inArmedReadFD;
#endif
	}

	~TTrackingNetworkManager() override
	{
		StopWorkerThread();
		mState.networkDestroyed++;
		mState.networkDepsAlive = AreCoreEmulatorDepsAlive(
			mState.emulator, mMemory, mInterruptManager);
	}

protected:
	void
	IsReadyToRead(fd_set* inFDSet) override
	{
		(void) inFDSet;
		mState.networkReadyCalls.fetch_add(1);
	}

private:
	SManagerTeardownState& mState;
};

class TTrackingPrinterManager : public TPrinterManager
{
public:
	explicit TTrackingPrinterManager(SManagerTeardownState& inState) :
			mState(inState)
	{
	}

	~TTrackingPrinterManager() override
	{
		mState.printerDestroyed++;
		mState.printerDepsAlive = AreCoreEmulatorDepsAlive(
			mState.emulator, mMemory, nullptr);
	}

private:
	SManagerTeardownState& mState;
};

class TTempFlashFile
{
public:
	explicit TTempFlashFile(const char* inName) :
			mPath(::testing::TempDir() + inName)
	{
		std::remove(mPath.c_str());
	}

	~TTempFlashFile()
	{
		std::remove(mPath.c_str());
	}

	const char*
	c_str() const
	{
		return mPath.c_str();
	}

private:
	std::string mPath;
};

} // namespace

TEST(EmulatorOwnershipTests, DestroysOwnedManagersOnceWhileDependenciesRemainAlive)
{
	TInMemoryROMImage rom;
	TNullScreenManager screenManager;
	TTempFlashFile flashFile("einstein_ownership_test.flash");
	SManagerTeardownState state;

	auto sound = std::make_unique<TTrackingSoundManager>(state);
	auto network = std::make_unique<TTrackingNetworkManager>(state);
	auto printer = std::make_unique<TTrackingPrinterManager>(state);
	TSoundManager* soundPtr = sound.get();
	TNetworkManager* networkPtr = network.get();
	TPrinterManager* printerPtr = printer.get();

	{
		TEmulator emulator(
			&rom,
			flashFile.c_str(),
			std::move(sound),
			&screenManager,
			std::move(network),
			0x00400000,
			std::move(printer));
		state.emulator = &emulator;

		EXPECT_EQ(emulator.GetSoundManager(), soundPtr);
		EXPECT_EQ(emulator.GetNetworkManager(), networkPtr);
		EXPECT_EQ(emulator.GetPrinterManager(), printerPtr);
		EXPECT_EQ(state.soundDestroyed, 0);
		EXPECT_EQ(state.networkDestroyed, 0);
		EXPECT_EQ(state.printerDestroyed, 0);
	}

	EXPECT_EQ(state.soundDestroyed, 1);
	EXPECT_EQ(state.networkDestroyed, 1);
	EXPECT_EQ(state.printerDestroyed, 1);
	EXPECT_TRUE(state.soundDepsAlive);
	EXPECT_TRUE(state.networkDepsAlive);
	EXPECT_TRUE(state.printerDepsAlive);
}

#ifndef _WIN32
TEST(EmulatorOwnershipTests, ArmedNetworkManagerStopsWithoutTrafficOnEmulatorTeardown)
{
	int fds[2] { -1, -1 };
	ASSERT_EQ(pipe(fds), 0);

	TInMemoryROMImage rom;
	TNullScreenManager screenManager;
	TTempFlashFile flashFile("einstein_armed_net_test.flash");
	SManagerTeardownState state;

	auto emulator = std::make_unique<TEmulator>(
		&rom,
		flashFile.c_str(),
		std::make_unique<TTrackingSoundManager>(state),
		&screenManager,
		std::make_unique<TTrackingNetworkManager>(state, fds[0]),
		0x00400000,
		std::make_unique<TTrackingPrinterManager>(state));
	state.emulator = emulator.get();

	// Let the network worker enter select() on the idle pipe.
	std::this_thread::sleep_for(std::chrono::milliseconds(20));

	auto start = std::chrono::steady_clock::now();
	emulator.reset();
	auto elapsed = std::chrono::steady_clock::now() - start;

	EXPECT_LT(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count(), 1000);
	EXPECT_EQ(state.networkReadyCalls.load(), 0);
	EXPECT_EQ(state.soundDestroyed, 1);
	EXPECT_EQ(state.networkDestroyed, 1);
	EXPECT_EQ(state.printerDestroyed, 1);
	EXPECT_TRUE(state.soundDepsAlive);
	EXPECT_TRUE(state.networkDepsAlive);
	EXPECT_TRUE(state.printerDepsAlive);

	close(fds[0]);
	close(fds[1]);
}
#endif

class TTrackingPCCard : public TNE2000Card
{
public:
	TTrackingPCCard(int& inRemoved, int& inDestroyed) :
			mRemoved(inRemoved),
			mDestroyed(inDestroyed)
	{
	}

	~TTrackingPCCard() override
	{
		++mDestroyed;
	}

	void
	Remove() override
	{
		++mRemoved;
		TNE2000Card::Remove();
	}

private:
	int& mRemoved;
	int& mDestroyed;
};

TEST(EmulatorOwnershipTests, PCMCIACardOwnershipOnEjectAndTeardown)
{
	TInMemoryROMImage rom;
	TNullScreenManager screenManager;
	TTempFlashFile flashFile("einstein_pcmcia_ownership_test.flash");

	int card1Removed = 0;
	int card1Destroyed = 0;
	int card2Removed = 0;
	int card2Destroyed = 0;

	{
		TEmulator emulator(
			&rom,
			flashFile.c_str(),
			std::make_unique<TNullSoundManager>(),
			&screenManager,
			std::make_unique<TNullNetworkManager>(),
			0x00400000);

		TPlatformManager* platform = emulator.GetPlatformManager();
		ASSERT_NE(platform, nullptr);

		auto card1 = std::make_unique<TTrackingPCCard>(card1Removed, card1Destroyed);
		TPCMCIACard* card1Raw = card1.get();
		ASSERT_EQ(platform->InsertPCCard(0, std::move(card1)), 0);
		EXPECT_EQ(platform->GetPCCard(0), card1Raw);
		EXPECT_EQ(card1Removed, 0);
		EXPECT_EQ(card1Destroyed, 0);

		// Ejecting destroys the card.
		ASSERT_EQ(platform->InsertPCCard(0, nullptr), 0);
		EXPECT_EQ(platform->GetPCCard(0), nullptr);
		EXPECT_EQ(card1Removed, 1);
		EXPECT_EQ(card1Destroyed, 1);

		// Inserting a second card and letting TEmulator tear down removes and destroys it.
		auto card2 = std::make_unique<TTrackingPCCard>(card2Removed, card2Destroyed);
		ASSERT_EQ(platform->InsertPCCard(0, std::move(card2)), 0);
		EXPECT_EQ(card2Removed, 0);
		EXPECT_EQ(card2Destroyed, 0);
	}

	EXPECT_EQ(card2Removed, 1);
	EXPECT_EQ(card2Destroyed, 1);
}
