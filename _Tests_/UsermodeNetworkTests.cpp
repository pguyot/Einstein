// ==============================
// File:			UsermodeNetworkTests.cpp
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

#include "Emulator/Network/TUsermodeNetwork.h"
#include <gtest/gtest.h>

#ifndef _WIN32
#include <arpa/inet.h>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace {

// Places in an Ethernet frame with an IPv4 and a TCP header without options.
enum {
	kIPHeader = 14,
	kTCPHeader = 34,
	kTCPPayload = 54
};

enum {
	kFIN = 0x01,
	kSYN = 0x02,
	kRST = 0x04,
	kACK = 0x10
};

/**
 * Plays both ends of a TCP connection through TUsermodeNetwork: the Newton,
 * which sends and receives raw frames, and a server on this computer.
 */
class UsermodeNetworkTests : public ::testing::Test
{
protected:
	void
	SetUp() override
	{
		mListener = ::socket(AF_INET, SOCK_STREAM, 0);
		ASSERT_GE(mListener, 0);
		struct sockaddr_in sa = {};
		sa.sin_family = AF_INET;
		sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK); // any free port
		ASSERT_EQ(::bind(mListener, (struct sockaddr*) &sa, sizeof(sa)), 0);
		ASSERT_EQ(::listen(mListener, 1), 0);
		ASSERT_EQ(::fcntl(mListener, F_SETFL, O_NONBLOCK), 0);
		socklen_t len = sizeof(sa);
		ASSERT_EQ(::getsockname(mListener, (struct sockaddr*) &sa, &len), 0);
		mServerPort = ntohs(sa.sin_port);
	}

	void
	TearDown() override
	{
		if (mServer >= 0)
			::close(mServer);
		if (mListener >= 0)
			::close(mListener);
	}

	/// The Newton opens the connection and sends its first data.
	void
	Connect(const std::string& inFirstData)
	{
		NewtonSends(kSYN);
		mSeq++;
		std::vector<KUInt8> frame;
		ASSERT_TRUE(NewtonReceives(frame));
		ASSERT_EQ(frame[kTCPHeader + 13], kSYN | kACK);
		mAck = Get32(frame, kTCPHeader + 4) + 1;
		NewtonSends(kACK);

		ASSERT_TRUE(TickUntil([&] {
			mServer = ::accept(mListener, nullptr, nullptr);
			return mServer >= 0;
		}));

		NewtonSends(kACK, inFirstData);
		mSeq += (KUInt32) inFirstData.size();
		std::string got;
		EXPECT_TRUE(TickUntil([&] {
			char buf[256];
			auto n = ::recv(mServer, buf, sizeof(buf), MSG_DONTWAIT);
			if (n > 0)
				got.append(buf, n);
			return got.size() >= inFirstData.size();
		}));
		ASSERT_EQ(got, inFirstData);
	}

	/// The server sends all of this at once.
	/// \return the payload of each segment that the Newton gets
	std::vector<std::string>
	ServerSends(const std::string& inData)
	{
		std::vector<std::string> segments;
		EXPECT_EQ(::send(mServer, inData.data(), inData.size(), 0), (ssize_t) inData.size());
		size_t size = 0;
		std::vector<KUInt8> frame;
		while (size < inData.size())
		{
			if (!NewtonReceives(frame))
			{
				ADD_FAILURE() << "only " << size << " of " << inData.size() << " bytes came";
				break;
			}
			if (frame[kTCPHeader + 13] & (kRST | kFIN))
			{
				ADD_FAILURE() << "the connection was closed";
				break;
			}
			size_t start = kTCPHeader + (frame[kTCPHeader + 12] >> 4) * 4;
			if (start >= frame.size())
				continue; // only an ACK
			segments.emplace_back(frame.begin() + start, frame.end());
			size += segments.back().size();
			mAck += (KUInt32) segments.back().size();
			NewtonSends(kACK);
		}
		return segments;
	}

private:
	static void
	Put16(std::vector<KUInt8>& ioFrame, size_t inAt, KUInt32 inValue)
	{
		ioFrame[inAt] = (KUInt8) (inValue >> 8);
		ioFrame[inAt + 1] = (KUInt8) inValue;
	}

	static void
	Put32(std::vector<KUInt8>& ioFrame, size_t inAt, KUInt32 inValue)
	{
		Put16(ioFrame, inAt, inValue >> 16);
		Put16(ioFrame, inAt + 2, inValue);
	}

	static KUInt32
	Get32(const std::vector<KUInt8>& inFrame, size_t inAt)
	{
		return ((KUInt32) inFrame[inAt] << 24) | ((KUInt32) inFrame[inAt + 1] << 16)
			| ((KUInt32) inFrame[inAt + 2] << 8) | inFrame[inAt + 3];
	}

	/// The checksums stay 0: TUsermodeNetwork does not look at the Newton's.
	void
	NewtonSends(KUInt8 inFlags, const std::string& inData = "")
	{
		std::vector<KUInt8> frame(kTCPPayload + inData.size());
		Put16(frame, 12, 0x0800); // IPv4
		frame[kIPHeader] = 0x45; // version 4, 20 bytes
		Put16(frame, kIPHeader + 2, (KUInt32) (frame.size() - kIPHeader));
		frame[kIPHeader + 8] = 64; // time to live
		frame[kIPHeader + 9] = 6; // TCP
		Put32(frame, kIPHeader + 12, 0x0A000202); // 10.0.2.2
		Put32(frame, kIPHeader + 16, INADDR_LOOPBACK);
		Put16(frame, kTCPHeader, 1024);
		Put16(frame, kTCPHeader + 2, mServerPort);
		Put32(frame, kTCPHeader + 4, mSeq);
		Put32(frame, kTCPHeader + 8, mAck);
		frame[kTCPHeader + 12] = 0x50; // 20 bytes
		frame[kTCPHeader + 13] = inFlags;
		Put16(frame, kTCPHeader + 14, 8192); // window
		if (!inData.empty())
			memcpy(&frame[kTCPPayload], inData.data(), inData.size());
		EXPECT_EQ(mNet.SendPacket(frame.data(), (KUInt32) frame.size()), 0);
	}

	/// Ticks as the Newton's driver does until inDone is true. The limit is
	/// only for a connection that hangs.
	/// \return false if it never was
	template <typename Done>
	bool
	TickUntil(Done inDone)
	{
		auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(30);
		while (!inDone())
		{
			if (std::chrono::steady_clock::now() > limit)
				return false;
			mNet.TimerExpired();
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		return true;
	}

	/// \return false if no frame came
	bool
	NewtonReceives(std::vector<KUInt8>& outFrame)
	{
		if (!TickUntil([&] { return mNet.DataAvailable() != 0; }))
			return false;
		outFrame.resize(mNet.DataAvailable());
		return mNet.ReceiveData(outFrame.data(), (KUInt32) outFrame.size()) == 0;
	}

	TUsermodeNetwork mNet;
	int mListener = -1;
	int mServer = -1;
	KUInt16 mServerPort = 0;
	KUInt32 mSeq = 1000;
	KUInt32 mAck = 0;
};

/// A Dock command: its name, the size of its data and the data.
std::string
DockCommand(const std::string& inName, const std::string& inData = "")
{
	return "newtdock" + inName + std::string(3, 0) + (char) inData.size() + inData;
}

} // namespace

// Dock_TCP on the Newton takes one Dock command per segment. NCX sends 'pass'
// and its next command right after each other, and the host joins them.
TEST_F(UsermodeNetworkTests, SplitsJoinedDockCommands)
{
	ASSERT_NO_FATAL_FAILURE(Connect(DockCommand("rtdk", std::string("\0\0\0\x0a", 4))));

	std::string pass = DockCommand("pass", "12345678");
	std::string stores = DockCommand("gsto");
	std::string names = DockCommand("gapp", std::string(4, 0));
	EXPECT_EQ(ServerSends(pass + stores + names), (std::vector<std::string> { pass, stores, names }));
	// and one that comes alone stays whole
	EXPECT_EQ(ServerSends(pass), (std::vector<std::string> { pass }));
}

// Only a Dock connection is cut, not for example a download with that text.
TEST_F(UsermodeNetworkTests, LeavesOtherConnectionsWhole)
{
	ASSERT_NO_FATAL_FAILURE(Connect("GET / HTTP/1.0\r\n\r\n"));

	std::string page = DockCommand("pass", "12345678") + DockCommand("gsto");
	EXPECT_EQ(ServerSends(page), (std::vector<std::string> { page }));
}
#endif
