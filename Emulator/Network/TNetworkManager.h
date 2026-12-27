// ==============================
// File:			TNetworkManager.h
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

#ifndef _TNETWORKMANAGER_H
#define _TNETWORKMANAGER_H

#include <K/Defines/KDefinitions.h>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <thread>
#ifdef _WIN32
#ifdef _WINSOCKAPI_
#error winsock.h included before winsock2.h - you must define WIN32_LEAN_AND_MEAN somewhere!
#endif
#include <winsock2.h>
#else
#include <sys/select.h>

#if __has_include(<sys/socket.h>)
#include <sys/socket.h>
#endif

#endif

class TLog;
class TInterruptManager;
class TMemory;

///
/// Emulation of a PCMCIA network card on PCMCIA driver level (see Lantern)
///
/// \author Matthias Melcher <mm@matthiasm.com>
///
class TNetworkManager
{
public:
	TNetworkManager(void);

	///
	/// Destructor.
	///
	virtual ~TNetworkManager();

	///
	/// Set the interrupt manager.
	/// This method is called once the interrupt manager is created.
	///
	/// \param inManager	reference to the interrupt manager
	///
	void
	SetInterruptManager(TInterruptManager* inManager)
	{
		mInterruptManager = inManager;
	}

	///
	/// Set the memory interface.
	/// This method is called once the memory interface is created.
	///
	/// \param inManager	reference to the memory interface
	///
	void
	SetMemory(TMemory* inMemory)
	{
		mMemory = inMemory;
	}

	///
	/// Newton sends a block of data.
	/// This is a raw ethernet network datagram. The network manager is expected
	/// to somehow send this package to the outside world.
	///
	/// \param data send this block of data from the Newton to the world
	/// \param size of the block
	///
	virtual int SendPacket(KUInt8* data, KUInt32 size) = 0;

	///
	/// Fill the buffer with the MAC address of the network card.
	///
	/// \param data pointer to a six byte buffer
	/// \param size ethernet MAC addresses are always 6 bytes
	///
	virtual int GetDeviceAddress(KUInt8* data, KUInt32 size) = 0;

	///
	/// Number of bytes available for Newton.
	/// This number is polled on a regular base. If no block is available,
	/// return 0. If a block of data is waiting, return the size of the raw
	/// ethernet datagram. Do not split blocks of data unless you create a
	/// complete raw ethernet datagramm for each of them.
	///
	/// \return the number of bytes in the first block that is available for the Newton
	///
	virtual KUInt32 DataAvailable() = 0;

	///
	/// Newton receives a block of data.
	/// Copy the block that was received from the outside world into this buffer.
	/// The Newton expects a raw ethernet datagramm. The size will always be
	/// whatever the menager returned in a previous call to DataAvailable().
	///
	/// \param data fill this buffer with the next available block of data
	/// \param size the number of bytes that we expect in the buffer
	///
	virtual int ReceiveData(KUInt8* data, KUInt32 size) = 0;

	///
	/// Newton device driver timer expired.
	///
	/// \return the time in milliseconds until the driver's next tick
	///
	virtual int
	TimerExpired()
	{
		return kSlowTickMS;
	}

	/// The driver's tick while nothing happens on the network.
	static const int kSlowTickMS = 100;

	/// The driver's tick while packets flow.
	static const int kFastTickMS = 20;

	///
	/// When Einstein::Log::Network is enabled at Trace level (e.g.
	/// EINSTEIN_LOG=Network=trace or --log-level=Network=trace), log one line
	/// about the NE2000 driver or a packet.
	///
	static void Trace(const char* inFormat, ...);

	void LogBuffer(KUInt8* data, std::size_t size);
	void LogPacket(KUInt8* data, std::size_t size);
	void LogARPPacket(KUInt8* data, std::size_t size);
	void LogIPv4Packet(KUInt8* data, std::size_t size);
	void LogTCPPacket(KUInt8* data, std::size_t size);
	void LogUDPPacket(KUInt8* data, std::size_t size);
	// void LogPayload(KUInt8 *data, std::size_t size, const char *d="");

	KUInt16 GetIPv4Checksum(KUInt8* data, std::size_t size, bool set = 0);
	void
	SetIPv4Checksum(KUInt8* data, std::size_t size)
	{
		GetIPv4Checksum(data, size, true);
	}

	KUInt16 GetTCPChecksum(KUInt8* data, std::size_t size, bool set = 0);
	void
	SetTCPChecksum(KUInt8* data, std::size_t size)
	{
		GetTCPChecksum(data, size, true);
	}

	KUInt16 GetUDPChecksum(KUInt8* data, std::size_t size, bool set = 0);
	void
	SetUDPChecksum(KUInt8* data, std::size_t size)
	{
		GetUDPChecksum(data, size, true);
	}

	///
	/// Asynchronously wait for sockets to be readable and call IsReadyToRead in the async thread.
	/// This function returns immediatly. The fd_set is copied.
	///
	void AsyncWaitForReadyToRead(int nfds, const fd_set* inFDSet);

	///
	/// Thread loop entry point.
	/// Select on fds.
	///
	virtual void Run();

protected:
	///
	/// Method called (from the thread) when a file descriptor of the set is read for reading.
	/// Default implementation raises an interrupt on PCMCIA card 0 (FIXME: provide the socket number somehow).
	///
	virtual void IsReadyToRead(fd_set* inFDSet);

	///
	/// Define the select fd set (in the thread).
	/// Return the max fd + 1. If the result is 0, the thread exits.
	///
	virtual int SetReadFDSet(fd_set* ioFDSet);

	/// Reference to the log.

	/// Stop and join the worker thread before tearing down derived state.
	void StopWorkerThread();

	/// Reference to the interrupt mgr.
	TInterruptManager* mInterruptManager { nullptr };

	/// Interface to the memory.
	TMemory* mMemory { nullptr };

private:
	/// Main worker thread
	std::thread mThread;

	/// Class local mutex
	std::mutex mSelectMutex;

	/// Class local thread signaling
	std::condition_variable mSelectCondVar;

	/// Handshake and exit flags
	bool mSelectThreadStarted { false };
	bool mSelectPending { false };

	/// Highest number of file descriptor in select call
	int mSelectNFDS { 0 };

	/// Set of file descriptors for select call
	fd_set mSelectSet {};

	/// Set to true when tearing down to exit Run()
	bool mStopThread { false };

#ifndef _WIN32
	/// Self-pipe used to interrupt select() on shutdown
	int mWakeupPipe[2] { -1, -1 };
#endif
};

class TNullNetworkManager : public TNetworkManager
{
public:
	TNullNetworkManager(void) :
			TNetworkManager() { }
	virtual ~TNullNetworkManager() { }
	virtual int
	SendPacket(KUInt8* data, KUInt32 size)
	{
		(void) data;
		(void) size;
		return -1;
	}
	virtual int
	GetDeviceAddress(KUInt8* data, KUInt32 size)
	{
		(void) data;
		(void) size;
		return -1;
	}
	virtual KUInt32
	DataAvailable()
	{
		return 0;
	}
	virtual int
	ReceiveData(KUInt8* data, KUInt32 size)
	{
		(void) data;
		(void) size;
		return -1;
	}
};

#endif
// _TNETWORKMANAGER_H

// ============================================ //
// The first time, it's a KLUDGE!               //
// The second, a trick.                         //
// Later, it's a well-established technique!    //
//                 -- Mike Broido, Intermetrics //
// ============================================ //
