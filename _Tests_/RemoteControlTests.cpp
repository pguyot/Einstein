// ==============================
// File:			RemoteControlTests.cpp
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

#include "app/TRemoteControl.h"

#include "TTempDir.h"
#include "Emulator/EinsteinConfig.h"
#include "Emulator/TEmulator.h"
#include "Emulator/TMemoryConsts.h"
#include "Emulator/Network/TNetworkManager.h"
#include "Emulator/ROM/TROMImage.h"
#include "Emulator/Screen/TInputManager.h"
#include "Emulator/Screen/TNullScreenManager.h"
#include "Emulator/Sound/TNullSoundManager.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <gtest/gtest.h>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#if HAVE_MKFIFO
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {

using Clock = std::chrono::steady_clock;

class TInMemoryROMImage : public TROMImage
{
public:
	TInMemoryROMImage()
	{
		std::vector<KUInt8> rom(TMemoryConsts::kROMEnd, 0);
		CreateImage(rom.data());
	}
};

class RemoteControlTests : public ::testing::Test
{
protected:
	RemoteControlTests() :
			mFlashPath(mDir.Path("flash"))
	{
		mEmulator = std::make_unique<TEmulator>(&mROM, mFlashPath.c_str(),
			std::make_unique<TNullSoundManager>(), &mScreen, std::make_unique<TNullNetworkManager>(), 0x00400000);
		mRemote = std::make_unique<TRemoteControl>(mEmulator.get(), &mScreen,
			[this](K::LogLevel inLevel, const char* inLine) {
				std::lock_guard<std::mutex> lock(mMutex);
				(inLevel == K::LogLevel::Error ? mErrors : mInfos).push_back(inLine);
			});
	}

	~RemoteControlTests() override
	{
		mRemote.reset();
		mEmulator.reset();
	}

	/// The pen positions that NewtonOS would read. A tap repeats its position.
	std::vector<std::pair<int, int>>
	TakePoints()
	{
		std::vector<std::pair<int, int>> points;
		KUInt32 sample, ticks;
		while (mEmulator->GetInputManager()->GetSample(&sample, &ticks))
		{
			if (sample != 0x0000000D && sample != 0x0000000E)
				points.emplace_back((sample >> 21) & 0x7FF, (sample >> 7) & 0x7FF);
		}
		points.erase(std::unique(points.begin(), points.end()), points.end());
		return points;
	}

	std::vector<std::string>
	TakeErrors()
	{
		std::lock_guard<std::mutex> lock(mMutex);
		return std::exchange(mErrors, {});
	}

	/// The command is known, but reports an error and does not move the pen.
	void
	ExpectRefused(const char* inCommand)
	{
		SCOPED_TRACE(inCommand);
		EXPECT_TRUE(mRemote->Execute(inCommand));
		EXPECT_EQ(TakeErrors().size(), 1U);
		EXPECT_TRUE(TakePoints().empty());
	}

	using Points = std::vector<std::pair<int, int>>;

	TTempDir mDir;
	std::string mFlashPath;
	TInMemoryROMImage mROM;
	TNullScreenManager mScreen { 320, 480 };
	std::unique_ptr<TEmulator> mEmulator;
	std::mutex mMutex;
	std::vector<std::string> mInfos;
	std::vector<std::string> mErrors;
	std::unique_ptr<TRemoteControl> mRemote;
};

} // namespace

TEST_F(RemoteControlTests, TapsReadDecimalNumbers)
{
	EXPECT_TRUE(mRemote->Execute("tap 100 200"));
	EXPECT_EQ(TakePoints(), (Points { { 100, 200 } }));
	EXPECT_TRUE(mRemote->Execute("tap 010 020"));
	EXPECT_EQ(TakePoints(), (Points { { 10, 20 } }));
	EXPECT_TRUE(mRemote->Execute("tap  080\t090 "));
	EXPECT_EQ(TakePoints(), (Points { { 80, 90 } }));
	EXPECT_TRUE(mRemote->Execute("pendown 0 0"));
	EXPECT_EQ(TakePoints(), (Points { { 0, 0 } }));
	EXPECT_TRUE(mRemote->Execute("penup"));
	EXPECT_TRUE(TakeErrors().empty());
}

TEST_F(RemoteControlTests, RefusesBadPoints)
{
	for (const char* command : { "tap", "tap ", "tap 1", "tap 1 2 3", "tap a b", "tap 1 2x", "tap 0x10 20",
			 "tap 99999999999 1", "tap -1 5", "tap 320 5", "tap 5 480", "pendown 5", "pendown 320 480" })
		ExpectRefused(command);
	EXPECT_TRUE(mRemote->Execute("tap 319 479"));
	EXPECT_TRUE(TakeErrors().empty());
}

TEST_F(RemoteControlTests, ChecksPointsOnARotatedScreen)
{
	mScreen.SetScreenOrientation(TScreenManager::kOrientation_AppleRight);
	const int width = static_cast<int>(mScreen.GetScreenWidth());
	const int height = static_cast<int>(mScreen.GetScreenHeight());
	EXPECT_TRUE(mRemote->Execute("tap " + std::to_string(width - 1) + " " + std::to_string(height - 1)));
	EXPECT_TRUE(TakeErrors().empty());
	(void) TakePoints();
	ExpectRefused(("tap " + std::to_string(width) + " 0").c_str());
	ExpectRefused(("tap 0 " + std::to_string(height)).c_str());
}

TEST_F(RemoteControlTests, StrokesReachTheLastPoint)
{
	EXPECT_TRUE(mRemote->Execute("stroke 010 10 40 10 40 30"));
	const Points points = TakePoints();
	ASSERT_GE(points.size(), 3U);
	EXPECT_EQ(points.front(), std::make_pair(10, 10));
	EXPECT_EQ(points.back(), std::make_pair(40, 30));
	EXPECT_TRUE(TakeErrors().empty());

	for (const char* command : { "stroke", "stroke 1 2", "stroke 1 2 3", "stroke 1 2 3 x", "stroke 1 2 3 480 320 1" })
		ExpectRefused(command);
}

TEST_F(RemoteControlTests, Sleeps)
{
	const auto start = Clock::now();
	EXPECT_TRUE(mRemote->Execute("sleep 050"));
	const auto elapsed = Clock::now() - start;
	EXPECT_GE(elapsed, std::chrono::milliseconds(50));
	EXPECT_TRUE(TakeErrors().empty());

	for (const char* command : { "sleep", "sleep -1", "sleep x", "sleep 1 2" })
		ExpectRefused(command);
}

TEST_F(RemoteControlTests, LeavesUnknownCommandsToTheCaller)
{
	// save, restore, and quit need handlers
	for (const char* command : { "", "tapx 1 2", "unknown", "penup 1", "save x", "restore x", "quit" })
		EXPECT_FALSE(mRemote->Execute(command)) << command;
	EXPECT_TRUE(TakeErrors().empty());

	bool quit = false;
	mRemote->SetQuitHandler([&quit]() { quit = true; });
	EXPECT_TRUE(mRemote->Execute("quit"));
	EXPECT_TRUE(quit);
}

TEST_F(RemoteControlTests, ReportsFilesWithTheirSeverity)
{
	EXPECT_TRUE(mRemote->Execute("screenshot " + mDir.Path("a shot.png")));
	EXPECT_TRUE(mDir.Exists("a shot.png"));
	EXPECT_EQ(mInfos.size(), 1U);
	EXPECT_TRUE(TakeErrors().empty());

	ExpectRefused(("screenshot " + mDir.Path("missing/shot.png")).c_str());
	ExpectRefused("screenshot");
	ExpectRefused(("nsfile " + mDir.Path("missing.ns")).c_str());
	EXPECT_EQ(mInfos.size(), 1U);
}

TEST_F(RemoteControlTests, SkipsBlanksBeforeAnArgument)
{
	EXPECT_TRUE(mRemote->Execute("screenshot  \t" + mDir.Path("a shot.png")));
	EXPECT_TRUE(mDir.Exists("a shot.png"));
	EXPECT_TRUE(TakeErrors().empty());
	ExpectRefused("screenshot  ");
	ExpectRefused("install  ");
}

TEST_F(RemoteControlTests, DispatchesPackagesThatCanBeRead)
{
	int dispatched = 0;
	mRemote->SetDispatcher([&dispatched](TRemoteControl::Action inAction) {
		dispatched++;
		inAction();
		return true;
	});
	ExpectRefused(("install " + mDir.Path("missing.pkg")).c_str());
	EXPECT_EQ(dispatched, 0);
#if HAVE_MKFIFO
	// would block without a writer
	const std::string pipe = mDir.Path("pipe.pkg");
	ASSERT_EQ(::mkfifo(pipe.c_str(), 0600), 0);
	ExpectRefused(("install " + pipe).c_str());
	ExpectRefused(("nsfile " + pipe).c_str());
	EXPECT_EQ(dispatched, 0);
#endif
	const std::string path = mDir.Path("a package.pkg");
	FILE* file = std::fopen(path.c_str(), "wb");
	ASSERT_NE(file, nullptr);
	std::fputs("package0", file);
	std::fclose(file);
	EXPECT_TRUE(mRemote->Execute("install  " + path));
	EXPECT_TRUE(TakeErrors().empty());
	EXPECT_EQ(dispatched, 1);
}

TEST_F(RemoteControlTests, WaiterCanEndAStroke)
{
	int waits = 0;
	mRemote->SetWaiter([&waits](int) { return ++waits < 2; });
	EXPECT_TRUE(mRemote->Execute("stroke 10 10 300 10 300 400"));
	EXPECT_EQ(waits, 2);
}

TEST_F(RemoteControlTests, WaitsForStateHandlers)
{
	std::string saved;
	std::thread worker;
	mRemote->SetStateHandlers(
		[&](const char* inPath, TRemoteControl::StateDone inDone) {
			saved = inPath;
			worker = std::thread([inDone]() { inDone(true); });
			return true;
		},
		[](const char*, TRemoteControl::StateDone) { return false; });
	EXPECT_TRUE(mRemote->Execute("save my state"));
	worker.join();
	EXPECT_EQ(saved, "my state");
	EXPECT_EQ(mInfos.size(), 1U);
	EXPECT_TRUE(TakeErrors().empty());
	ExpectRefused("restore my state");
}

#if HAVE_MKFIFO
TEST_F(RemoteControlTests, ReadsCommandsFromThePipe)
{
	const std::string path = mDir.Path("control");
	ASSERT_TRUE(mRemote->StartListening(path.c_str()));
	const int fd = ::open(path.c_str(), O_WRONLY | O_CLOEXEC);
	ASSERT_GE(fd, 0);
	const std::string commands = "tap 12 34\r\nbogus\n";
	ASSERT_EQ(::write(fd, commands.data(), commands.size()), static_cast<ssize_t>(commands.size()));
	::close(fd);

	std::vector<std::string> errors;
	const auto deadline = Clock::now() + std::chrono::seconds(10);
	while (errors.empty() && Clock::now() < deadline)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
		errors = TakeErrors();
	}
	mRemote->StopListening();
	EXPECT_EQ(errors, (std::vector<std::string> { "Unknown remote command: bogus" }));
	EXPECT_EQ(TakePoints(), (Points { { 12, 34 } }));
}

TEST_F(RemoteControlTests, StopsAnIdleListenerAndASleepAtOnce)
{
	const std::string path = mDir.Path("control");
	for (const std::string command : { "", "sleep 60000\n" })
	{
		ASSERT_TRUE(mRemote->StartListening(path.c_str()));
		const int fd = ::open(path.c_str(), O_WRONLY | O_CLOEXEC);
		ASSERT_GE(fd, 0);
		ASSERT_EQ(::write(fd, command.data(), command.size()), static_cast<ssize_t>(command.size()));
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
		const auto start = Clock::now();
		mRemote->StopListening();
		EXPECT_LT(Clock::now() - start, std::chrono::seconds(5));
		::close(fd);
	}
	EXPECT_TRUE(TakeErrors().empty());
}

TEST_F(RemoteControlTests, ListensWithAFileDescriptorAboveFDSETSIZE)
{
	struct rlimit limit;
	ASSERT_EQ(::getrlimit(RLIMIT_NOFILE, &limit), 0);
	const rlim_t needed = FD_SETSIZE + 64;
	if (limit.rlim_cur < needed)
	{
		if (limit.rlim_max != RLIM_INFINITY && limit.rlim_max < needed)
			GTEST_SKIP() << "too few file descriptors";
		struct rlimit more = limit;
		more.rlim_cur = needed;
		if (::setrlimit(RLIMIT_NOFILE, &more) != 0)
			GTEST_SKIP() << "too few file descriptors";
	}
	std::vector<int> fds;
	int fd;
	while ((fd = ::open("/dev/null", O_RDONLY | O_CLOEXEC)) >= 0)
	{
		fds.push_back(fd);
		if (fd >= FD_SETSIZE)
			break;
	}
	EXPECT_GE(fd, FD_SETSIZE);

	const std::string path = mDir.Path("control");
	EXPECT_TRUE(mRemote->StartListening(path.c_str()));
	const int out = ::open(path.c_str(), O_WRONLY | O_CLOEXEC);
	EXPECT_EQ(::write(out, "bogus\n", 6), 6);
	std::vector<std::string> errors;
	const auto deadline = Clock::now() + std::chrono::seconds(10);
	while (errors.empty() && Clock::now() < deadline)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
		errors = TakeErrors();
	}
	mRemote->StopListening();
	EXPECT_EQ(errors.size(), 1U);
	::close(out);
	for (int other : fds)
		::close(other);
	(void) ::setrlimit(RLIMIT_NOFILE, &limit);
}

TEST_F(RemoteControlTests, RefusesPipesThatOthersCanWriteTo)
{
	const std::string path = mDir.Path("control");
	ASSERT_EQ(::mkfifo(path.c_str(), 0600), 0);
	ASSERT_EQ(::chmod(path.c_str(), 0622), 0);
	EXPECT_FALSE(mRemote->StartListening(path.c_str()));
	EXPECT_EQ(TakeErrors().size(), 1U);
	EXPECT_FALSE(mRemote->StartListening(mFlashPath.c_str()));
	EXPECT_EQ(TakeErrors().size(), 1U);
}
#endif
