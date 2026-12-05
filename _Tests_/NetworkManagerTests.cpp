// ==============================
// File:			NetworkManagerTests.cpp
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

#include "Emulator/Network/TNetworkManager.h"
#include <atomic>
#include <chrono>
#include <gtest/gtest.h>
#include <memory>
#include <thread>

#ifndef _WIN32
#include <unistd.h>
#endif

TEST(NetworkManagerTests, DestroysCleanlyWhenIdle)
{
	auto manager = std::make_unique<TNullNetworkManager>();
	manager.reset();
	SUCCEED();
}

#ifndef _WIN32
namespace {

class TTestSelectNetworkManager : public TNullNetworkManager
{
public:
	explicit TTestSelectNetworkManager(int inReadFD)
	{
		fd_set readSet;
		FD_ZERO(&readSet);
		FD_SET(inReadFD, &readSet);
		AsyncWaitForReadyToRead(inReadFD + 1, &readSet);
	}

	~TTestSelectNetworkManager() override
	{
		StopWorkerThread();
	}

	std::atomic<int> readyCalls { 0 };

protected:
	void
	IsReadyToRead(fd_set* inFDSet) override
	{
		(void) inFDSet;
		readyCalls.fetch_add(1);
	}
};

} // namespace

TEST(NetworkManagerTests, StopsCleanlyWhileBlockedInSelect)
{
	int fds[2] { -1, -1 };
	ASSERT_EQ(pipe(fds), 0);

	auto manager = std::make_unique<TTestSelectNetworkManager>(fds[0]);
	// Give the worker thread a moment to enter select() on the idle pipe.
	std::this_thread::sleep_for(std::chrono::milliseconds(20));

	auto start = std::chrono::steady_clock::now();
	EXPECT_EQ(manager->readyCalls.load(), 0);
	manager.reset();
	auto elapsed = std::chrono::steady_clock::now() - start;

	EXPECT_LT(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count(), 1000);

	close(fds[0]);
	close(fds[1]);
}
#endif
