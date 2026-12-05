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
#include "Emulator/Log/EinsteinLog.h"
#include "Emulator/PCMCIA/TPCMCIAController.h"
#include <K/Threads/TCondVar.h>
#include <K/Threads/TMutex.h>
#include <K/Threads/TThread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#else
#include <errno.h>
#include <sys/select.h>
#include <unistd.h>
#endif

// -------------------------------------------------------------------------- //
//  * Trace(const char* inFormat, ...)
// -------------------------------------------------------------------------- //
void
TNetworkManager::Trace(const char* inFormat, ...)
{
	if (!K::Log::IsEnabled(Einstein::Log::Network, K::LogLevel::Trace))
		return;
	va_list args;
	va_start(args, inFormat);
	K::Log::LogV(Einstein::Log::Network, K::LogLevel::Trace, __FILE__, __LINE__, inFormat, args);
	va_end(args);
}

// -------------------------------------------------------------------------- //
//  * TNetworkManager(void)
// -------------------------------------------------------------------------- //
TNetworkManager::TNetworkManager(void)
{
#ifndef _WIN32
	if (pipe(mWakeupPipe) != 0)
	{
		mWakeupPipe[0] = -1;
		mWakeupPipe[1] = -1;
	}
#endif
	mSelectCondVar = new TCondVar();
	mSelectMutex = new TMutex();
	mSelectMutex->Lock();
	mThread = new TThread(this);
	mSelectCondVar->Wait(mSelectMutex);
	mSelectMutex->Unlock();
}

// -------------------------------------------------------------------------- //
//  * StopWorkerThread()
// -------------------------------------------------------------------------- //
void
TNetworkManager::StopWorkerThread()
{
	if (!mThread)
	{
		return;
	}
	if (mSelectMutex && mSelectCondVar)
	{
		mSelectMutex->Lock();
		mStopThread = true;
		mSelectCondVar->Signal();
		mSelectMutex->Unlock();
	}
#ifndef _WIN32
	if (mWakeupPipe[1] >= 0)
	{
		char byte = 1;
		ssize_t ignored = write(mWakeupPipe[1], &byte, 1);
		(void) ignored;
	}
#endif
	mThread->Join();
	delete mThread;
	mThread = nullptr;
}

// -------------------------------------------------------------------------- //
//  * ~TNetworkManager()
// -------------------------------------------------------------------------- //
TNetworkManager::~TNetworkManager()
{
	StopWorkerThread();
#ifndef _WIN32
	if (mWakeupPipe[0] >= 0)
	{
		close(mWakeupPipe[0]);
		mWakeupPipe[0] = -1;
	}
	if (mWakeupPipe[1] >= 0)
	{
		close(mWakeupPipe[1]);
		mWakeupPipe[1] = -1;
	}
#endif
	delete mSelectMutex;
	delete mSelectCondVar;
}

void
TNetworkManager::LogBuffer(KUInt8* data, std::size_t size)
{
	K::Log::LogHexDump(Einstein::Log::Network, K::LogLevel::Trace, __FILE__, __LINE__, "buffer", data, size);
}

void
TNetworkManager::LogARPPacket(KUInt8* data, std::size_t size)
{
	(void) data;
	(void) size;
	K_LOG_DEBUG(Einstein::Log::Network, "**** ARP Logging not yet supported ****");
}

void
TNetworkManager::LogIPv4Packet(KUInt8* d, std::size_t n)
{
	if (!K::Log::IsEnabled(Einstein::Log::Network, K::LogLevel::Debug))
		return;
	K_LOG_DEBUG(Einstein::Log::Network, "  > IPv4 Internet protocol");
	K_LOG_DEBUG(Einstein::Log::Network, "    [14] Version: %d (4)", d[14] >> 4);
	K_LOG_DEBUG(Einstein::Log::Network, "    [14] Header Length: %d (5)", d[14] & 0x0f);
	K_LOG_DEBUG(Einstein::Log::Network, "    [15] Type Of Service: 0x%02x", d[15]);
	K_LOG_DEBUG(Einstein::Log::Network, "    [16] Total Length: %d (%d)", (d[16] << 8) | d[17], (int) (n - 14)); // minus 14 bytes for Ethernet header
	K_LOG_DEBUG(Einstein::Log::Network, "    [18] ID: %d", (d[18] << 8) | d[19]);
	K_LOG_DEBUG(Einstein::Log::Network, "    [20] Flags: %d", d[20] >> 5);
	K_LOG_DEBUG(Einstein::Log::Network, "    [20] Fragment: %d", ((d[20] << 8) | d[21]) & 0x1fff);
	K_LOG_DEBUG(Einstein::Log::Network, "    [22] Time To Live: %d", d[22]);
	K_LOG_DEBUG(Einstein::Log::Network, "    [23] Protocol: %d", d[23]); // TCP, UDP, etc.
	K_LOG_DEBUG(Einstein::Log::Network, "    [24] Header Checksum: 0x%04x (0x%04x==0)", (d[24] << 8) | d[25], GetIPv4Checksum(d, n));
	K_LOG_DEBUG(Einstein::Log::Network, "    [26] Src IP: %d.%d.%d.%d", d[26], d[27], d[28], d[29]);
	K_LOG_DEBUG(Einstein::Log::Network, "    [30] Dst IP: %d.%d.%d.%d", d[30], d[31], d[32], d[33]);

	switch (d[23])
	{
		case 6:
			LogTCPPacket(d, n);
			break;
		case 17:
			LogUDPPacket(d, n);
			break;
		case 1:
			K_LOG_DEBUG(Einstein::Log::Network, "    > **** Unsupported Protocol: 'ICMP' ****");
			break;
		default:
			K_LOG_DEBUG(Einstein::Log::Network, "    > **** Unknown Protocol: %d ****", d[23]);
			break;
	}
}

void
TNetworkManager::LogTCPPacket(KUInt8* d, std::size_t n)
{
	if (!K::Log::IsEnabled(Einstein::Log::Network, K::LogLevel::Debug))
		return;
	K_LOG_DEBUG(Einstein::Log::Network, "    > Protocol is TCP");
	K_LOG_DEBUG(Einstein::Log::Network, "      [34] Src Port: %d", (d[34] << 8) | d[35]);
	K_LOG_DEBUG(Einstein::Log::Network, "      [36] Dst Port: %d", (d[36] << 8) | d[37]);
	K_LOG_DEBUG(Einstein::Log::Network, "      [38] Seq#: %d", (d[38] << 24) | (d[39] << 16) | (d[40] << 8) | d[41]);
	K_LOG_DEBUG(Einstein::Log::Network, "      [42] Ack#: %d", (d[42] << 24) | (d[43] << 16) | (d[44] << 8) | d[45]);
	K_LOG_DEBUG(Einstein::Log::Network, "      [46] Header Length: %d (5)", d[46] >> 4);
	K_LOG_DEBUG(Einstein::Log::Network, "      [47] Flags: %s %s %s %s %s %s",
		d[47] & 0x20 ? "URG" : "urg",
		d[47] & 0x10 ? "ACK" : "ack",
		d[47] & 0x08 ? "PSH" : "psh",
		d[47] & 0x04 ? "RST" : "rst",
		d[47] & 0x02 ? "SYN" : "syn",
		d[47] & 0x01 ? "FIN" : "fin");
	K_LOG_DEBUG(Einstein::Log::Network, "      [48] Window:    0x%04x", (d[48] << 8) | d[49]);
	K_LOG_DEBUG(Einstein::Log::Network, "      [50] Checksum:  0x%04x (0x%04x==0?)", (d[50] << 8) | d[51], GetTCPChecksum(d, n));
	K_LOG_DEBUG(Einstein::Log::Network, "      [52] UrgentPtr: 0x%04x", (d[52] << 8) | d[53]);
	K_LOG_DEBUG(Einstein::Log::Network, "      [54] ... %d bytes of payload", (int) (n - 54));
}

void
TNetworkManager::LogUDPPacket(KUInt8* d, std::size_t n)
{
	if (!K::Log::IsEnabled(Einstein::Log::Network, K::LogLevel::Debug))
		return;
	K_LOG_DEBUG(Einstein::Log::Network, "    > Protocol is UDP");
	K_LOG_DEBUG(Einstein::Log::Network, "      [34] Src Port: %d", (d[34] << 8) | d[35]);
	K_LOG_DEBUG(Einstein::Log::Network, "      [36] Dst Port: %d", (d[36] << 8) | d[37]);
	K_LOG_DEBUG(Einstein::Log::Network, "      [38] Length: %d", (d[38] << 8) | d[39]);
	K_LOG_DEBUG(Einstein::Log::Network, "      [40] Checksum:  0x%04x (0x%04x==0?)", (d[40] << 8) | d[41], GetUDPChecksum(d, n));
	K_LOG_DEBUG(Einstein::Log::Network, "      [42] ... %d bytes of payload", (int) (n - 42));
}

void
TNetworkManager::LogPacket(KUInt8* d, std::size_t n)
{
	if (!K::Log::IsEnabled(Einstein::Log::Network, K::LogLevel::Debug))
		return;
	K_LOG_DEBUG(Einstein::Log::Network, "TNetworkManager: Log Packet of %d bytes:", (int) n);
	K_LOG_DEBUG(Einstein::Log::Network, "  [0] Dst MAC: %02x:%02x:%02x:%02x:%02x:%02x", d[0], d[1], d[2], d[3], d[4], d[5]);
	K_LOG_DEBUG(Einstein::Log::Network, "  [6] Src MAC: %02x:%02x:%02x:%02x:%02x:%02x", d[6], d[7], d[8], d[9], d[10], d[11]);
	KUInt32 t = (d[12] << 8) | d[13];
	K_LOG_DEBUG(Einstein::Log::Network, "  [12] Type:   0x%04x", (int) t);
	switch (t)
	{
		case 0x0800:
			LogIPv4Packet(d, n);
			break;
		case 0x0806:
			LogARPPacket(d, n);
			break;
		case 0x809b:
			K_LOG_DEBUG(Einstein::Log::Network, "  **** unsupported: Apple Talk ****");
			break;
		case 0x86dd:
			K_LOG_DEBUG(Einstein::Log::Network, "  **** unsupported: IPv6 ****");
			break;
		default:
			K_LOG_DEBUG(Einstein::Log::Network, "  **** unsupported type: 0x%04x ****", (int) t);
			break;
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
	mSelectMutex->Lock();
	mSelectNFDS = nfds;
	mSelectSet = *inFDSet;
	mSelectCondVar->Signal();
	mSelectMutex->Unlock();
}

// -------------------------------------------------------------------------- //
//  * Run( void )
// -------------------------------------------------------------------------- //
void
TNetworkManager::Run()
{
	mSelectMutex->Lock();
	mSelectCondVar->Signal(); // Synchronization with constructor.
	while (!mStopThread)
	{
		mSelectCondVar->Wait(mSelectMutex);
		if (mStopThread)
		{
			break;
		}

		int nfds = mSelectNFDS;
		fd_set readSet = mSelectSet;
#ifndef _WIN32
		if (mWakeupPipe[0] >= 0)
		{
			FD_SET(mWakeupPipe[0], &readSet);
			if (mWakeupPipe[0] + 1 > nfds)
			{
				nfds = mWakeupPipe[0] + 1;
			}
		}
#endif
		mSelectMutex->Unlock();

#ifdef _WIN32
		int nbReady = 0;
		while (nbReady == 0)
		{
			fd_set pollSet = readSet;
			struct timeval tv;
			tv.tv_sec = 0;
			tv.tv_usec = 50000;
			nbReady = select(nfds, &pollSet, NULL, NULL, &tv);
			if (nbReady > 0)
			{
				readSet = pollSet;
			}
			mSelectMutex->Lock();
			bool stop = mStopThread;
			mSelectMutex->Unlock();
			if (stop)
			{
				break;
			}
		}
#else
		int nbReady;
		do
		{
			fd_set pollSet = readSet;
			nbReady = select(nfds, &pollSet, NULL, NULL, NULL);
			if (nbReady > 0)
			{
				readSet = pollSet;
			}
		} while (nbReady < 0 && errno == EINTR);
#endif
		mSelectMutex->Lock();
		if (mStopThread)
		{
			break;
		}
		if (nbReady > 0)
		{
			IsReadyToRead(&readSet);
		} else if (nbReady < 0)
		{
			break;
		}
	}
	mSelectMutex->Unlock();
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
