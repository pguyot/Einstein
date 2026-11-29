// ==============================
// File:			TNetworkManager.cp
// Project:			Einstein
//
// Copyright 2010-2020 by Matthias Melcher (mm@matthiasm.com).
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

#include "TNetworkManager.h"
#include "Emulator/TMemory.h"
#include "Emulator/Log/TLog.h"
#include "Emulator/PCMCIA/TPCMCIAController.h"
#include <cerrno>
#include <chrono>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#else
#include <sys/select.h>
#endif

const bool TNetworkManager::sTrace = (getenv("EINSTEIN_NET_TRACE") != nullptr);

// -------------------------------------------------------------------------- //
//  * Trace(const char* inFormat, ...)
// -------------------------------------------------------------------------- //
void
TNetworkManager::Trace(const char* inFormat, ...)
{
	if (!sTrace)
		return;
	static const auto sStart = std::chrono::steady_clock::now();
	std::chrono::duration<double> t = std::chrono::steady_clock::now() - sStart;
	fprintf(stderr, "net %8.3f ", t.count());
	va_list args;
	va_start(args, inFormat);
	vfprintf(stderr, inFormat, args);
	va_end(args);
	fprintf(stderr, "\n");
}

// -------------------------------------------------------------------------- //
//  * TNetworkManager(TLog* inLog)
// -------------------------------------------------------------------------- //
TNetworkManager::TNetworkManager(TLog* inLog) :
		mLog(inLog)
{
	std::unique_lock<std::mutex> lock(mSelectMutex);
	mThread = std::thread(&TNetworkManager::Run, this);
	mSelectCondVar.wait(lock, [this] { return mSelectThreadStarted; });
}

// -------------------------------------------------------------------------- //
//  * ~TNetworkManager()
// -------------------------------------------------------------------------- //
TNetworkManager::~TNetworkManager()
{
	Shutdown();
}

void
TNetworkManager::Shutdown()
{
	{
		std::lock_guard<std::mutex> lock(mSelectMutex);
		mSelectExiting = true;
		mSelectCondVar.notify_one();
	}
	if (mThread.joinable())
	{
		mThread.join();
	}
}

void
TNetworkManager::LogBuffer(KUInt8* data, std::size_t size)
{
	if (mLog)
	{
		mLog->FLogLine("%d bytes at %p", (int) size, data);
		char t[72];
		KUInt32 i;
		for (i = 0; i < size; i++)
		{
			if ((i & 15) == 0)
			{
				memset(t, ' ', 71);
				t[71] = 0;
				snprintf(t, 71, "0x%04x:  ", i);
				t[9] = ' ';
			}
			unsigned char v = data[i];
			int p = 9 + (i & 15) * 5 / 2;
			snprintf(t + p, 71 - p, "%02x", v);
			t[p + 2] = ' ';
			p = 50 + (i & 15);
			t[p] = ((v >= 32) && (v < 127)) ? v : '.';
			if ((i & 15) == 15)
				mLog->LogLine(t);
		}
		if (((i - 1) & 15) != 15)
			mLog->LogLine(t);
	}
}

void
TNetworkManager::LogARPPacket(KUInt8* data, std::size_t size)
{
	(void) data;
	(void) size;
	if (mLog)
	{
		mLog->FLogLine("**** ARP Logging not yet supported ****");
	}
}

void
TNetworkManager::LogIPv4Packet(KUInt8* d, std::size_t n)
{
	if (mLog)
	{
		mLog->FLogLine("  > IPv4 Internet protocol");
		mLog->FLogLine("    [14] Version: %d (4)", d[14] >> 4);
		mLog->FLogLine("    [14] Header Length: %d (5)", d[14] & 0x0f);
		mLog->FLogLine("    [15] Type Of Service: 0x%02x", d[15]);
		mLog->FLogLine("    [16] Total Length: %d (%d)", (d[16] << 8) | d[17], (int) (n - 14)); // minus 14 bytes for Ethernet header
		mLog->FLogLine("    [18] ID: %d", (d[18] << 8) | d[19]);
		mLog->FLogLine("    [20] Flags: %d", d[20] >> 5);
		mLog->FLogLine("    [20] Fragment: %d", ((d[20] << 8) | d[21]) & 0x1fff);
		mLog->FLogLine("    [22] Time To Live: %d", d[22]);
		mLog->FLogLine("    [23] Protocol: %d", d[23]); // TCP, UDP, etc.
		mLog->FLogLine("    [24] Header Checksum: 0x%04x (0x%04x==0)", (d[24] << 8) | d[25], GetIPv4Checksum(d, n));
		mLog->FLogLine("    [26] Src IP: %d.%d.%d.%d", d[26], d[27], d[28], d[29]);
		mLog->FLogLine("    [30] Dst IP: %d.%d.%d.%d", d[30], d[31], d[32], d[33]);

		switch (d[23])
		{
			case 6:
				LogTCPPacket(d, n);
				break;
			case 17:
				LogUDPPacket(d, n);
				break;
			case 1:
				mLog->FLogLine("    > **** Unsupported Protocol: 'ICMP' ****\n");
				break;
			default:
				mLog->FLogLine("    > **** Unknown Protocol: %d ****\n", d[23]);
				break;
		}
	}
}

void
TNetworkManager::LogTCPPacket(KUInt8* d, std::size_t n)
{
	if (mLog)
	{
		mLog->FLogLine("    > Protocol is TCP");
		mLog->FLogLine("      [34] Src Port: %d", (d[34] << 8) | d[35]);
		mLog->FLogLine("      [36] Dst Port: %d", (d[36] << 8) | d[37]);
		mLog->FLogLine("      [38] Seq#: %d", (d[38] << 24) | (d[39] << 16) | (d[40] << 8) | d[41]);
		mLog->FLogLine("      [42] Ack#: %d", (d[42] << 24) | (d[43] << 16) | (d[44] << 8) | d[45]);
		mLog->FLogLine("      [46] Header Length: %d (5)", d[46] >> 4);
		mLog->FLogLine("      [47] Flags: %s %s %s %s %s %s",
			d[47] & 0x20 ? "URG" : "urg",
			d[47] & 0x10 ? "ACK" : "ack",
			d[47] & 0x08 ? "PSH" : "psh",
			d[47] & 0x04 ? "RST" : "rst",
			d[47] & 0x02 ? "SYN" : "syn",
			d[47] & 0x01 ? "FIN" : "fin");
		mLog->FLogLine("      [48] Window:    0x%04x", (d[48] << 8) | d[49]);
		mLog->FLogLine("      [50] Checksum:  0x%04x (0x%04x==0?)", (d[50] << 8) | d[51], GetTCPChecksum(d, n));
		mLog->FLogLine("      [52] UrgentPtr: 0x%04x", (d[52] << 8) | d[53]);
		mLog->FLogLine("      [54] ... %d bytes of payload\n", (int) (n - 54));
	}
}

void
TNetworkManager::LogUDPPacket(KUInt8* d, std::size_t n)
{
	if (mLog)
	{
		mLog->FLogLine("    > Protocol is UDP");
		mLog->FLogLine("      [34] Src Port: %d", (d[34] << 8) | d[35]);
		mLog->FLogLine("      [36] Dst Port: %d", (d[36] << 8) | d[37]);
		mLog->FLogLine("      [38] Length: %d", (d[38] << 8) | d[39]);
		mLog->FLogLine("      [40] Checksum:  0x%04x (0x%04x==0?)", (d[40] << 8) | d[41], GetUDPChecksum(d, n));
		mLog->FLogLine("      [42] ... %d bytes of payload\n", (int) (n - 42));
	}
}

void
TNetworkManager::LogPacket(KUInt8* d, std::size_t n)
{
	if (mLog)
	{
		mLog->FLogLine("TNetworkManager: Log Packet of %d bytes:", (int) n);
		mLog->FLogLine("  [0] Dst MAC: %02x:%02x:%02x:%02x:%02x:%02x", d[0], d[1], d[2], d[3], d[4], d[5]);
		mLog->FLogLine("  [6] Src MAC: %02x:%02x:%02x:%02x:%02x:%02x", d[6], d[7], d[8], d[9], d[10], d[11]);
		KUInt32 t = (d[12] << 8) | d[13];
		mLog->FLogLine("  [12] Type:   0x%04x", (int) t);
		switch (t)
		{
			case 0x0800:
				LogIPv4Packet(d, n);
				break;
			case 0x0806:
				LogARPPacket(d, n);
				break;
			case 0x809b:
				mLog->LogLine("  **** unsupported: Apple Talk ****");
				break;
			case 0x86dd:
				mLog->LogLine("  **** unsupported: IPv6 ****");
				break;
			default:
				mLog->FLogLine("  **** unsupported type: 0x%04x ****", (int) t);
				break;
		}
	}
}

KUInt16
TNetworkManager::GetUDPChecksum(KUInt8* d, std::size_t n, bool set)
{
	KUInt32 s = 0;
	KUInt16 UDPLength = n - 34;
	std::size_t i;
	// UDP Pseudo Header:
	s = s + (d[26] << 8) + d[27] + (d[28] << 8) + d[29]; // src IP
	s = s + (d[30] << 8) + d[31] + (d[32] << 8) + d[33]; // dst IP
	s = s + d[23] + UDPLength;
	if (set)
	{
		d[40] = d[41] = 0;
	}
	// UDP Data
	for (i = 34; i < n; i += 2)
	{
		s += (d[i] << 8);
		if (i + 1 < n)
			s += d[i + 1];
	}
	// 1's complement
	while (s >> 16)
		s = (s & 0xFFFF) + (s >> 16);
	s = ~s;
	// set it
	if (set)
	{
		if (s == 0)
			s = 0xffff;
		d[40] = s >> 8;
		d[41] = s;
	}
	return s;
}

KUInt16
TNetworkManager::GetTCPChecksum(KUInt8* d, std::size_t n, bool set)
{
	KUInt32 s = 0;
	KUInt16 TCPLength = n - 34;
	std::size_t i;
	// TCP Pseudo Header:
	s = s + (d[26] << 8) + d[27] + (d[28] << 8) + d[29]; // src IP
	s = s + (d[30] << 8) + d[31] + (d[32] << 8) + d[33]; // dst IP
	s = s + d[23] + TCPLength;
	if (set)
	{
		d[50] = d[51] = 0;
	}
	// TCP Data
	for (i = 34; i < n; i += 2)
	{
		s += (d[i] << 8);
		if (i + 1 < n)
			s += d[i + 1];
	}
	// 1's complement
	while (s >> 16)
		s = (s & 0xFFFF) + (s >> 16);
	s = ~s;
	// set it
	if (set)
	{
		if (s == 0)
			s = 0xffff;
		d[50] = s >> 8;
		d[51] = s;
	}
	return s;
}

KUInt16
TNetworkManager::GetIPv4Checksum(KUInt8* d, std::size_t n, bool set)
{
	(void) n;
	(void) set;

	KUInt32 s = 0;
	KUInt16 v, i;
	if (set)
	{
		d[24] = d[25] = 0;
	}
	for (i = 14; i < 34; i += 2)
	{
		v = (d[i] << 8) | d[i + 1];
		s += v;
	}
	while (s >> 16)
		s = (s & 0xFFFF) + (s >> 16);
	s = ~s;
	if (set)
	{
		if (s == 0)
			s = 0xffff;
		d[24] = s >> 8;
		d[25] = s;
	}
	return s;
}

// -------------------------------------------------------------------------- //
//  * AsyncWaitForReadyToRead(int, const fd_set*)
// -------------------------------------------------------------------------- //
void
TNetworkManager::AsyncWaitForReadyToRead(int nfds, const fd_set* inFDSet)
{
	std::lock_guard<std::mutex> lock(mSelectMutex);
	mSelectNFDS = nfds;
	mSelectSet = *inFDSet;
	mSelectPending = true;
	mSelectCondVar.notify_one();
}

// -------------------------------------------------------------------------- //
//  * Run( void )
// -------------------------------------------------------------------------- //
void
TNetworkManager::Run()
{
	std::unique_lock<std::mutex> lock(mSelectMutex);
	mSelectThreadStarted = true;
	mSelectCondVar.notify_one(); // Synchronization with constructor.
	while (!mSelectExiting)
	{
		mSelectCondVar.wait(lock, [this] { return mSelectExiting || mSelectPending; });
		if (mSelectExiting)
		{
			break;
		}

		int nfds = mSelectNFDS;
		fd_set readSet = mSelectSet;
		mSelectPending = false;

		while (!mSelectExiting)
		{
			if (mSelectPending)
			{
				nfds = mSelectNFDS;
				readSet = mSelectSet;
				mSelectPending = false;
			}
			fd_set activeSet = readSet;
			lock.unlock();

			struct timeval timeout {
				0, 50000
			};
			int nbReady = select(nfds, &activeSet, NULL, NULL, &timeout);
			if (nbReady > 0)
			{
				IsReadyToRead(&activeSet);
				lock.lock();
				break;
			}

			lock.lock();
			if (nbReady < 0 && errno != EINTR)
			{
				return;
			}
		}
	}
}

// -------------------------------------------------------------------------- //
//  * IsReadyToRead(fd_set* inFDSet)
// -------------------------------------------------------------------------- //
void
TNetworkManager::IsReadyToRead(fd_set* inFDSet)
{
	(void) inFDSet;
	// TODO: this assumes that the network card is in slot 0
	// TODO: please document why we are doing this here
	mMemory->GetPCMCIAController(0)->RaiseInterrupt(TPCMCIAController::kSocketCardIREQIntVector);
}

// -------------------------------------------------------------------------- //
//  * SetReadFDSet(fd_set* ioFDSet)
// -------------------------------------------------------------------------- //
int
TNetworkManager::SetReadFDSet(fd_set* ioFDSet)
{
	(void) ioFDSet;
	// We don't have fds yet (those would be connected sockets once the Newton
	// can establish connections with this interface).
	return 0;
}

// ================================================================== //
// We are experiencing system trouble -- do not adjust your terminal. //
// ================================================================== //
