// Per-socket worker integration tests: deliberately never tick the driver timer.
#include "Emulator/TEmulator.h"
#include "Emulator/TMemory.h"
#include "Emulator/Network/TUsermodeNetwork.h"
#include "Emulator/PCMCIA/TNE2000Card.h"
#include "Emulator/PCMCIA/TPCMCIAController.h"
#include <gtest/gtest.h>

#if !TARGET_OS_WIN32
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <thread>
#include <vector>

namespace {
using Bytes = std::vector<KUInt8>;
using namespace std::chrono_literals;

struct Socket {
	int fd = -1;
	explicit Socket(int type) :
			fd(::socket(AF_INET, type, 0)) { }
	~Socket()
	{
		if (fd >= 0)
			::close(fd);
	}
	Socket(const Socket&) = delete;
	Socket& operator=(const Socket&) = delete;
	KUInt16
	Bind()
	{
		sockaddr_in address {};
		address.sin_family = AF_INET;
		address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		if (::bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0)
			return 0;
		socklen_t size = sizeof(address);
		if (::getsockname(fd, reinterpret_cast<sockaddr*>(&address), &size) != 0)
			return 0;
		::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
		return ntohs(address.sin_port);
	}
};

void
Put16(Bytes& b, size_t i, KUInt16 v)
{
	b[i] = v >> 8;
	b[i + 1] = v;
}
void
Put32(Bytes& b, size_t i, KUInt32 v)
{
	b[i] = v >> 24;
	b[i + 1] = v >> 16;
	b[i + 2] = v >> 8;
	b[i + 3] = v;
}
KUInt32
Get32(const Bytes& b, size_t i)
{
	return (KUInt32(b[i]) << 24) | (KUInt32(b[i + 1]) << 16) | (KUInt32(b[i + 2]) << 8) | b[i + 3];
}
Bytes
IPPacket(KUInt8 protocol, size_t transportSize, KUInt16 port)
{
	Bytes b(34 + transportSize);
	b[0] = 2;
	b[6] = 4;
	Put16(b, 12, 0x0800);
	b[14] = 0x45;
	b[22] = 64;
	b[23] = protocol;
	Put16(b, 16, 20 + transportSize);
	Put32(b, 26, 0x0a000002);
	Put32(b, 30, INADDR_LOOPBACK);
	Put16(b, 34, 50123);
	Put16(b, 36, port);
	return b;
}
Bytes
UDP(KUInt16 port)
{
	auto b = IPPacket(17, 9, port);
	Put16(b, 38, 9);
	b[42] = 42;
	return b;
}
Bytes
TCP(KUInt16 port, KUInt8 flags, KUInt32 seq, KUInt32 ack, KUInt16 window = 8192)
{
	auto b = IPPacket(6, 20, port);
	Put32(b, 38, seq);
	Put32(b, 42, ack);
	b[46] = 0x50;
	b[47] = flags;
	Put16(b, 48, window);
	return b;
}

template <class Predicate>
bool
Await(Predicate ready)
{
	auto deadline = std::chrono::steady_clock::now() + 2s;
	do
	{
		if (ready())
			return true;
		std::this_thread::sleep_for(1ms);
	} while (std::chrono::steady_clock::now() < deadline);
	return false;
}
Bytes
Receive(TUsermodeNetwork& net)
{
	if (!Await([&] { return net.DataAvailable() != 0; }))
		return {};
	Bytes b(net.DataAvailable());
	if (net.ReceiveData(b.data(), b.size()) != 0)
		return {};
	return b;
}

TEST(UsermodeNetworkWorkers, UDPReplyWithoutTimerAndIdleShutdown)
{
	Socket server(SOCK_DGRAM);
	auto port = server.Bind();
	ASSERT_NE(port, 0);
	TUsermodeNetwork net(nullptr);
	auto request = UDP(port);
	ASSERT_EQ(net.SendPacket(request.data(), request.size()), 0);
	sockaddr_in peer {};
	socklen_t size = sizeof(peer);
	char byte = 0;
	ASSERT_TRUE(Await([&] { return ::recvfrom(server.fd, &byte, 1, 0, reinterpret_cast<sockaddr*>(&peer), &size) == 1; }));
	EXPECT_EQ(byte, 42);
	const char response[] = "reply";
	ASSERT_EQ(::sendto(server.fd, response, 5, 0, reinterpret_cast<sockaddr*>(&peer), size), 5);
	auto packet = Receive(net);
	ASSERT_EQ(packet.size(), 47u);
	EXPECT_EQ(std::memcmp(packet.data() + 42, response, 5), 0);
	// Also support an empty UDP datagram (not TCP EOF).
	ASSERT_EQ(::sendto(server.fd, response, 0, 0, reinterpret_cast<sockaddr*>(&peer), size), 0);
	packet = Receive(net);
	EXPECT_EQ(packet.size(), 42u);
	auto start = std::chrono::steady_clock::now();
	net.Shutdown();
	net.Shutdown();
	EXPECT_LT(std::chrono::steady_clock::now() - start, 2s);
	EXPECT_EQ(net.SendPacket(request.data(), request.size()), -1);
}

TEST(UsermodeNetworkWorkers, MultipleUDPWorkersDeliverQueuedReplies)
{
	Socket server(SOCK_DGRAM);
	auto port = server.Bind();
	ASSERT_NE(port, 0);
	TUsermodeNetwork net(nullptr);
	for (int i = 0; i < 8; ++i)
	{
		auto request = UDP(port);
		Put16(request, 34, 50123 + i);
		request[42] = i;
		ASSERT_EQ(net.SendPacket(request.data(), request.size()), 0);
	}
	for (int i = 0; i < 8; ++i)
	{
		sockaddr_in peer {};
		socklen_t size = sizeof(peer);
		char byte;
		ASSERT_TRUE(Await([&] { return ::recvfrom(server.fd, &byte, 1, 0, reinterpret_cast<sockaddr*>(&peer), &size) == 1; }));
		ASSERT_EQ(::sendto(server.fd, &byte, 1, 0, reinterpret_cast<sockaddr*>(&peer), size), 1);
	}
	unsigned seen = 0;
	for (int i = 0; i < 8; ++i)
	{
		auto packet = Receive(net);
		ASSERT_EQ(packet.size(), 43u);
		ASSERT_LT(packet[42], 8);
		seen |= 1u << packet[42];
	}
	EXPECT_EQ(seen, 0xffu);
}

TEST(UsermodeNetworkWorkers, UDPWithDescriptorsAboveFDSetLimit)
{
	Socket server(SOCK_DGRAM);
	auto port = server.Bind();
	ASSERT_NE(port, 0);
	struct DescriptorLimit {
		rlimit saved {};
		bool changed = false;
		~DescriptorLimit()
		{
			if (changed)
				::setrlimit(RLIMIT_NOFILE, &saved);
		}
	} limit;
	if (::getrlimit(RLIMIT_NOFILE, &limit.saved) == 0 && limit.saved.rlim_cur < FD_SETSIZE + 128)
	{
		auto raised = limit.saved;
		raised.rlim_cur = std::min<rlim_t>(raised.rlim_max, FD_SETSIZE + 128);
		limit.changed = ::setrlimit(RLIMIT_NOFILE, &raised) == 0;
	}
	struct Descriptors {
		std::vector<int> fds;
		~Descriptors()
		{
			for (int fd : fds)
				::close(fd);
		}
	} occupied;
	while (occupied.fds.empty() || occupied.fds.back() < FD_SETSIZE + 8)
	{
		int fd = ::dup(server.fd);
		if (fd < 0)
			GTEST_SKIP() << "Descriptor limit too low for high-fd test";
		occupied.fds.push_back(fd);
	}
	TUsermodeNetwork net(nullptr); // socket AND cancellation pipe will be high-fd
	auto request = UDP(port);
	ASSERT_EQ(net.SendPacket(request.data(), request.size()), 0);
	sockaddr_in peer {};
	socklen_t size = sizeof(peer);
	char byte;
	ASSERT_TRUE(Await([&] { return ::recvfrom(server.fd, &byte, 1, 0, reinterpret_cast<sockaddr*>(&peer), &size) == 1; }));
	ASSERT_EQ(::sendto(server.fd, "y", 1, 0, reinterpret_cast<sockaddr*>(&peer), size), 1);
	auto packet = Receive(net);
	ASSERT_EQ(packet.size(), 43u);
	EXPECT_EQ(packet[42], 'y');
	net.Shutdown(); // cancellation must work above FD_SETSIZE as well
}

TEST(UsermodeNetworkWorkers, TCPReplyAndDeferredEOFFinWithoutTimer)
{
	Socket listener(SOCK_STREAM);
	auto port = listener.Bind();
	ASSERT_NE(port, 0);
	ASSERT_EQ(::listen(listener.fd, 1), 0);
	TUsermodeNetwork net(nullptr);
	auto syn = TCP(port, 2, 100, 0);
	ASSERT_EQ(net.SendPacket(syn.data(), syn.size()), 0);
	Socket peer(SOCK_STREAM);
	::close(peer.fd);
	peer.fd = -1;
	ASSERT_TRUE(Await([&] { peer.fd = ::accept(listener.fd, nullptr, nullptr); return peer.fd >= 0; }));
	auto packet = Receive(net);
	ASSERT_GE(packet.size(), 54u);
	ASSERT_EQ(packet[47], 0x12);
	auto hostSeq = Get32(packet, 38) + 1;
	auto ack = TCP(port, 0x10, 101, hostSeq);
	ASSERT_EQ(net.SendPacket(ack.data(), ack.size()), 0);
	const char response[] = "hello";
	ASSERT_EQ(::send(peer.fd, response, 5, 0), 5);
	ASSERT_EQ(::shutdown(peer.fd, SHUT_WR), 0);
	packet = Receive(net);
	ASSERT_EQ(packet.size(), 59u);
	EXPECT_EQ(std::memcmp(packet.data() + 54, response, 5), 0);
	// EOF must not queue FIN until Newton acknowledges the outstanding data.
	std::this_thread::sleep_for(30ms);
	EXPECT_EQ(net.DataAvailable(), 0u);
	ack = TCP(port, 0x10, 101, hostSeq + 5);
	ASSERT_EQ(net.SendPacket(ack.data(), ack.size()), 0);
	packet = Receive(net);
	ASSERT_GE(packet.size(), 54u);
	EXPECT_EQ(packet[47] & 1, 1);
}

TEST(UsermodeNetworkWorkers, ZeroWindowRearmsAfterNewtonACK)
{
	Socket listener(SOCK_STREAM);
	auto port = listener.Bind();
	ASSERT_NE(port, 0);
	ASSERT_EQ(::listen(listener.fd, 1), 0);
	TUsermodeNetwork net(nullptr);
	auto syn = TCP(port, 2, 100, 0);
	ASSERT_EQ(net.SendPacket(syn.data(), syn.size()), 0);
	Socket peer(SOCK_STREAM);
	::close(peer.fd);
	peer.fd = -1;
	ASSERT_TRUE(Await([&] { peer.fd = ::accept(listener.fd, nullptr, nullptr); return peer.fd >= 0; }));
	auto packet = Receive(net);
	ASSERT_GE(packet.size(), 54u);
	auto hostSeq = Get32(packet, 38) + 1;
	auto ack = TCP(port, 0x10, 101, hostSeq, 0);
	ASSERT_EQ(net.SendPacket(ack.data(), ack.size()), 0);
	ASSERT_EQ(::send(peer.fd, "x", 1, 0), 1);
	std::this_thread::sleep_for(30ms);
	EXPECT_EQ(net.DataAvailable(), 0u);
	ack = TCP(port, 0x10, 101, hostSeq);
	ASSERT_EQ(net.SendPacket(ack.data(), ack.size()), 0);
	packet = Receive(net);
	ASSERT_EQ(packet.size(), 55u);
	EXPECT_EQ(packet[54], 'x');
}

TEST(UsermodeNetworkWorkers, ControllerInterruptRegistersAndCardRemoval)
{
	struct FlashFile {
		char path[64] = "/tmp/EinsteinNetworkTests.XXXXXX";
		~FlashFile() { ::unlink(path); }
	} flash;
	int fd = ::mkstemp(flash.path);
	ASSERT_GE(fd, 0);
	::close(fd);
	::unlink(flash.path);
	Bytes rom(8 * 1024 * 1024);
	TEmulator emulator(nullptr, rom.data(), flash.path);
	auto* ctrl = emulator.GetMemory()->GetPCMCIAController(0);
	ASSERT_NE(ctrl, nullptr);
	TNE2000Card card;
	ctrl->InsertCard(&card);
	ASSERT_EQ(ctrl->CurrentCard(), &card);
	const auto vector = TPCMCIAController::kSocketCardIREQIntVector;
	std::jthread worker([&](std::stop_token stop) {
		while (!stop.stop_requested())
			ctrl->RaiseNetworkInterrupt();
	});
	for (int i = 0; i < 10000; ++i)
	{
		ctrl->Write(TPCMCIAController::kHdWr_Reg0800, vector);
		ctrl->Read(TPCMCIAController::kHdWr_Reg0000);
		ctrl->Write(TPCMCIAController::kHdWr_IntCtrlReg, (i & 1) ? vector : 0);
		ctrl->Write(TPCMCIAController::kHdWr_Reg0C00, (i & 1) ? vector : 0);
		if (i % 100 == 0)
		{
			ctrl->RemoveCard();
			ctrl->InsertCard(&card);
		}
	}
	worker.request_stop();
	worker.join();
	ctrl->Write(TPCMCIAController::kHdWr_Reg0800, vector);
	ctrl->RaiseNetworkInterrupt();
	EXPECT_NE(ctrl->Read(TPCMCIAController::kHdWr_Reg0000) & vector, 0u);
	ctrl->RemoveCard();
	ctrl->Write(TPCMCIAController::kHdWr_Reg0800, vector);
	ctrl->RaiseNetworkInterrupt();
	EXPECT_EQ(ctrl->Read(TPCMCIAController::kHdWr_Reg0000) & vector, 0u);
}

TEST(UsermodeNetworkWorkers, RepeatedTCPResetAndRetirement)
{
	Socket listener(SOCK_STREAM);
	auto port = listener.Bind();
	ASSERT_NE(port, 0);
	ASSERT_EQ(::listen(listener.fd, 1), 0);
	TUsermodeNetwork net(nullptr);
	for (int i = 0; i < 20; ++i)
	{
		auto syn = TCP(port, 2, 100, 0);
		ASSERT_EQ(net.SendPacket(syn.data(), syn.size()), 0);
		Socket peer(SOCK_STREAM);
		::close(peer.fd);
		peer.fd = -1;
		ASSERT_TRUE(Await([&] { peer.fd = ::accept(listener.fd, nullptr, nullptr); return peer.fd >= 0; }));
		auto packet = Receive(net);
		ASSERT_GE(packet.size(), 54u);
		auto ack = TCP(port, 0x10, 101, Get32(packet, 38) + 1);
		ASSERT_EQ(net.SendPacket(ack.data(), ack.size()), 0);
		auto rst = TCP(port, 4, 101, 0);
		ASSERT_EQ(net.SendPacket(rst.data(), rst.size()), 0);
	}
}
} // namespace
#endif
