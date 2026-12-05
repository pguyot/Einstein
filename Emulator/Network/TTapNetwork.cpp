// ==============================
// File:			TTapNetwork.cp
// Project:			Einstein
//
// Copyright 2010 by Paul Guyot (pguyot@kallisys.net).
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

#include "TTapNetwork.h"
#include "Emulator/Log/EinsteinLog.h"
#include "Emulator/Log/TLog.h"

#ifdef _WIN32
#else
#include <net/if.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/sockio.h>
#include <unistd.h>
#endif
#include "Emulator/TMemory.h"
#include "Emulator/PCMCIA/TPCMCIAController.h"
#include <cassert>

TTapNetwork::TTapNetwork(void) :
		TNetworkManager()
{
	mBufferSize = 0;
	mTapFileDescriptor = open("/dev/tap0", O_RDWR);
	if (mTapFileDescriptor < 0)
	{
		{
			K_LOG_ERROR(Einstein::Log::Network, "Could not open tap device! (%i)", errno);
		}
	} else
	{
		fcntl(mTapFileDescriptor, F_SETFL, O_NONBLOCK);
		fd_set readSet;
		FD_ZERO(&readSet);
		FD_SET(mTapFileDescriptor, &readSet);
		AsyncWaitForReadyToRead(mTapFileDescriptor + 1, &readSet);
	}
}

TTapNetwork::~TTapNetwork()
{
	StopWorkerThread();
	if (mTapFileDescriptor >= 0)
	{
		close(mTapFileDescriptor);
		mTapFileDescriptor = -1;
	}
}

/*
 * This function handles packet that are sent by the Newton to the outside
 * world.
 */
int
TTapNetwork::SendPacket(KUInt8* data, KUInt32 size)
{
	ssize_t nbWritten = write(mTapFileDescriptor, data, size);
	if (nbWritten != size)
	{
		K_LOG_ERROR(Einstein::Log::Network, "Sending packet failed. (%i)", errno);
	}

	// Raise an interrupt if it sends a packet
	// (actually, we should call AsyncWaitForReadyToRead only when the card
	// is inserted).
	if (mBufferSize > 0)
	{
		mMemory->GetPCMCIAController(0)->RaiseInterrupt();
	}

	return 0;
}

int
TTapNetwork::GetDeviceAddress(KUInt8* data, KUInt32 size)
{
	(void) size;
	static KUInt8 gLocalMAC[] = { 0x58, 0xb0, 0x35, 0x77, 0xd7, 0x23 };
	assert(size == 6);
	memcpy(data, gLocalMAC, 6);
	return 0;
}

KUInt32
TTapNetwork::DataAvailable()
{
	if (mBufferSize == 0)
	{
		ssize_t nbRead = read(mTapFileDescriptor, mBuffer, sizeof(mBuffer));
		if (nbRead > 0)
		{
			mBufferSize = (KUInt32) nbRead;
		}
	}
	return mBufferSize;
}

int
TTapNetwork::ReceiveData(KUInt8* data, KUInt32 size)
{
	int result;
	if (mBufferSize == size)
	{
		memcpy(data, mBuffer, size);
		mBufferSize = 0;
		result = 0;
	} else
	{
		{
			K_LOG_WARN(Einstein::Log::Network, "Tried to read %u bytes, while %u are available", (unsigned) size, (unsigned) mBufferSize);
		}
		result = -1;
	}
	// Asynchronously select for next packet.
	fd_set readSet;
	FD_ZERO(&readSet);
	FD_SET(mTapFileDescriptor, &readSet);
	AsyncWaitForReadyToRead(mTapFileDescriptor + 1, &readSet);

	return result;
}

// -------------------------------------------------------------------------- //
//  * SetReadFDSet(fd_set* ioFDSet)
// -------------------------------------------------------------------------- //
int
TTapNetwork::SetReadFDSet(fd_set* ioFDSet)
{
	FD_SET(mTapFileDescriptor, ioFDSet);
	return mTapFileDescriptor + 1;
}

// ================================================================== //
// We are experiencing system trouble -- do not adjust your terminal. //
// ================================================================== //
