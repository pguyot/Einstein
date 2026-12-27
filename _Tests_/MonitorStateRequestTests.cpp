// ==============================
// File:			MonitorStateRequestTests.cpp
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

#include "TTempDir.h"
#include "Emulator/TEmulator.h"
#include "Emulator/TMemoryConsts.h"
#include "Monitor/TMonitor.h"
#include "Monitor/TSymbolList.h"
#include "Emulator/Log/TBufferLog.h"
#include "Emulator/Network/TNetworkManager.h"
#include "Emulator/ROM/TROMImage.h"
#include "Emulator/Screen/TNullScreenManager.h"
#include "Emulator/Sound/TNullSoundManager.h"

#include <chrono>
#include <future>
#include <gtest/gtest.h>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

/// A ROM that loops at the reset vector.
class TLoopROMImage : public TROMImage
{
public:
	TLoopROMImage()
	{
		std::vector<KUInt8> rom(TMemoryConsts::kROMEnd, 0);
		rom[0] = 0xEA;
		rom[1] = 0xFF;
		rom[2] = 0xFF;
		rom[3] = 0xFE;
		CreateImage(rom.data());
	}
};

class MonitorStateRequestTests : public ::testing::Test
{
protected:
	MonitorStateRequestTests()
	{
		mEmulator = std::make_unique<TEmulator>(&mROM, mDir.Path("flash").c_str(),
			std::make_unique<TNullSoundManager>(), &mScreen, std::make_unique<TNullNetworkManager>(), 0x00400000);
		mSymbols = std::make_unique<TSymbolList>(mDir.Path("symbols").c_str());
		mMonitor = std::make_unique<TMonitor>(&mLog, mEmulator.get(), mSymbols.get(), mDir.Path("monitorrc").c_str());
	}

	~MonitorStateRequestTests() override
	{
		mMonitor.reset();
		mEmulator.reset();
	}

	/// Request a save and wait for the callback.
	/// \return the thread that called back, or no thread if the request was refused
	std::thread::id
	Save(const std::string& inPath, bool inExpected)
	{
		using Result = std::pair<bool, std::thread::id>;
		auto result = std::make_shared<std::promise<Result>>();
		std::future<Result> future = result->get_future();
		if (!mMonitor->RequestSaveState(inPath.c_str(), false, false,
				[result](bool inSucceeded) { result->set_value({ inSucceeded, std::this_thread::get_id() }); }))
			return {};
		if (future.wait_for(std::chrono::seconds(20)) != std::future_status::ready)
		{
			ADD_FAILURE() << "no callback";
			return {};
		}
		const Result value = future.get();
		EXPECT_EQ(value.first, inExpected);
		return value.second;
	}

	TTempDir mDir;
	TLoopROMImage mROM;
	TNullScreenManager mScreen;
	TBufferLog mLog;
	std::unique_ptr<TEmulator> mEmulator;
	std::unique_ptr<TSymbolList> mSymbols;
	std::unique_ptr<TMonitor> mMonitor;
};

} // namespace

TEST_F(MonitorStateRequestTests, ReportsSavesOfAHaltedEmulator)
{
	EXPECT_EQ(Save(mDir.Path("state"), true), std::this_thread::get_id());
	EXPECT_TRUE(mDir.Exists("state"));
	EXPECT_EQ(Save(mDir.Path("missing/state"), false), std::this_thread::get_id());
}

TEST_F(MonitorStateRequestTests, ReportsSavesOfARunningEmulator)
{
	mMonitor->RunOnStartup(true);
	std::thread thread([this]() { mMonitor->Run(); });
	const std::thread::id monitorThread = thread.get_id();

	// Until the emulator runs, requests are refused or done on this thread.
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
	bool running = false;
	while (!running && std::chrono::steady_clock::now() < deadline)
	{
		running = Save(mDir.Path("state"), true) == monitorThread;
		if (!running)
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	EXPECT_TRUE(running);
	EXPECT_TRUE(mDir.Exists("state"));
	EXPECT_EQ(Save(mDir.Path("missing/state"), false), monitorThread);
	// the emulator goes on after a save
	EXPECT_FALSE(mMonitor->IsHalted());

	mMonitor->Stop();
	thread.join();
}
