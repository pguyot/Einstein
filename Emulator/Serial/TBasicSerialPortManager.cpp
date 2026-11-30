// ==============================
// File:			TBasicSerialPortManager.cp
// Project:			Einstein
//
// Copyright 2017 by Matthias Melcher (mm@matthiasm.com).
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

#include "TBasicSerialPortManager.h"
#include "app/TPathHelper.h"
#include "Emulator/Log/EinsteinLog.h"
#include <K/Streams/TStream.h>

// POSIX
#include <signal.h>
#include <string.h>
#include <sys/types.h>

#ifndef _WIN32
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <termios.h>
#include <unistd.h>
#endif

#include "Emulator/TARMProcessor.h"
#include "Emulator/TDMAManager.h"
#include "Emulator/TInterruptManager.h"
#include "Emulator/TMemory.h"
#include "Emulator/Log/TLog.h"

// --- include these to be able to patch the ROM before the emulator starts
#include "Emulator/JIT/Generic/TJITGenericROMPatch.h"
#include "Emulator/JIT/Generic/TJITGeneric_Macros.h"

/*

 TODO: change named pipe path from "Einstein Emulator" to "Einstein Platform"
		(see: TCococaAppController: + (NSString *)getAppSupportDirectory)

 Software using the Serial Port
 ==============================

 NCU	The origial Newton Connect Utilities. NCU runs under Classic MacOS. The
		commonly used emulator, BasiliskII, has no serial port emulation. It
		may be possible to patch BasiliskII to support the serial port emulation
		used in this file.
		2022: I patched  Basilisk a while ago to emulate the serial port. It
		now even works with Hammer and all other Classic tools.
		See: http://messagepad.org/Newton_Installs.html
 NCX	Simon Bell's Newton Connection for Mac OS X. As of Feb. 2017, a patched
		version is available from GitHub that connects to Einstein:
		https://github.com/MatthiasWM/newton-connection/releases/tag/mv0.1
 socat  Not a Newton tool by itself, but a Unix way of rerouting file system
		based pipes of all kind. In order to reroute the "named pipe" approach
		below into something that look like a true serial port, use this:
		  sudo socat -d -d -d PTY,raw,mode=666,echo=0 \
			PIPE:$(HOME)/Library/Application\ Support/Einstein\ Emulator/ExtrSerPortSend\!\!PIPE:$(HOME)/Library/Application\ Support/Einstein\ Emulator/ExtrSerPortRecv
 NewtonInspector   Jake Borden's implementation of the NTK Inspector window.
		Jake has tested Einstein Serial emulation with his NewtonInspector and
		as of Feb. 2017 it is working. There seems to be a remaining flaw when
		transfering large data set. Speed is also still an issue that needs
		to be fixed in Einstein.
		https://github.com/jake-b/NewtonInspector
 DyneTK	Currently not compilable, and, according to the author, the
		wrong approach to modern app development
 tntk	Eckhart Koeppen's approach to develop apps for NewtonOS on OS X. It is a
		combination of the NewtonScript compiler newt/0, and the DCL tools to
		communicate with a device. More investigation needed.
		https://github.com/ekoeppen/tntk/
		http://40hz.org/Pages/Mottek:%202011-01-16 etc.
 NewTen More information needed.
		https://github.com/panicsteve/NewTen/blob/master/Instructions.rtf
 UnixNPI by Victor Rehorst, More information needed.
		http://unixnpi.sourceforge.net


 TSerialChipVoyager : TSerialChip : TProtocol
 ============================================

 +36    0x24: HW Base Address
 +56    0x38: Recieve buffer size
 +100    0x64: bit 7: set if Tx Buffer is full
 +116    0x74: Rx: TSerialDMAEngine*
 +120    0x78: Tx: TSerialDMAEngine*
 +136    0x88: TCircleBuf Rx
 +143    0x8F: b: 02 to handle rx int
 +144    0x90: w:


 Serial port registers starting at 0x0F1C0000
 ============================================

 ? kSerReg_BreakDuplex	= 0x2400,

 0000:  w 40
 0400:  w 06
 0800:  w 00
 0C00:  w 02
 1000:  w 00
 2000:  w 62 (EnableRxDMA writes 62)
 bit 1: write: Clear Rx Error Status?
 2400: rw 25 (EnableTxDMA)
 bit 0: TxDMAEnable
 2800:  w 23 (SetTxDTransceiverEnable writes 23)
 bit 1: write: set outputs? DTR, RTS?
 3000: rw F9 (SetInterruptEnable writes F9) Writes the mask of all enabled interrupts
 3400:  w F9
 3800:  w 19
 3C00:  w 40 (SetIntSourceEnable(0x00000040, 1) writes 40) Setting a bit here enables additional interrupt sources
 bit 7: write: Tx Buffer is empty
 4400: r  00
 bit 7: read:  Tx Buffer is empty
 bit 6: read:  Rx Buffer is full
 bit 5: read:  Rx Byte available?
 bit 4: read:  DCD asserted
 bit 3: read:  CTS asserted
 bit 2: read:  Tx underrun (also in 3000)
 bit 0: read:  Serial abort (also in 3000)
 4800: r  00
 bit 7, 6, 5, 4: read:  Rx Error Status
 5000:  w 00
 5400:  w 02
 5800: r  00
 5C00: r  00
 6000:       tx byte buffer (non-DMA)
 7000:       rx byte buffer (non-DAM)
 8000:  w 00

 // TSerialPortVoyager
 //  +36 : HW Base Address
 // +100, bit 7: set if Tx Buffer is full

 //0x0F1C0000	kExternalSerialBase
 //0x0F1D0000	kInfraredSerialBase
 //0x0F1E0000	kBuiltInSerialBase
 //0x0F1F0000	kModemSerialBase

 // Port base address: 0F1C0000 'extr', 'vshw'=kHMOSerialVoyagerHardware
 // Port base address: 0F1D0000 'infr'
 // Port base address: 0F1E0000 'tblt'
 // Port base address: 0F1F0000 'mdem'
 //  +2000 : bit 1: write: Clear Rx Error Status?
 //  +2400 : bit 0: read/write: enable tx DMA
 //  +2800 : bit 1: write: set outputs? DTR, RTS?
 //  +3000 : read (some status mask?)
 //  +3000 : write: interrupt enable?
 //  +3C00 : bit 7: write: Tx Buffer is empty
 //  +4000 : ??
 //  +4400 : bit 7: read:  Tx Buffer is empty  see 0x001D6B70: TSerialChipVoyager::TxBufEmpty(void)
 //  +4400 : bit 6: read:  Rx Buffer is full
 //  +4400 : bit 5: read:  Rx Byte available?
 //  +4400 : bit 4: read:  DCD asserted
 //  +4400 : bit 3: read:  CTS asserted
 //  +4400 : bit 2: read:  Tx underrun (also in 3000)
 //  +4400 : bit 0: read:  Serial abort (also in 3000)
 //  +4800 : bit 7, 6, 5, 4: read:  Rx Error Status
 //        : bit 0: read:  Tx buffer all bytes sent?  see 0x001D7A5C: TSerialChipVoyager::AllSent(void)
 //  +6000 : tx byte buffer: a byte written to this address is added to the transmit buffer
 //  +7000 : rx byte buffer

 compare to Cirrus Logig EP93xx registers:
 quite a bunch of registers there...


 Serial port DMA
 ===============

 Address   Bank, Channel, Register (names as in TDMAManager.h)
 Receive:
 F080000 = 1,0,0:  w: Base: rx physical buffer address (InitRxDMA)
 F080400 = 1,0,1:  w: Pointer: physical address of the next byte (RxDMAControl)
 F080800 = 1,0,2:  r: Word: incomplete last word (StopRxDMA)
 F080C00 = 1,0,3:  w: Control: 00000080 (RxDMAControl)
 F081000 = 1,0,4: rw: Count: free bytes in the buffer, read by StopRxDMA to compute the received byte count
 F081400 = 1,0,5:  w: Size: bytes to end of buffer (RxDMAControl)
 F081800 = 1,0,6:  w: Compare: 00000000 (InitRxDMA), notify level (RxDMAControl)
 F090000 = 2,0,0:  w: Interrupt enable: 00000006 (RxDMAControl), 00000000 to disable
 F090400 = 2,0,1: r : Interrupt status (RxDMAControl)
 F090800 = 2,0,2:  w: Interrupt clear: writes back the value read from 2,0,1 (RxDMAControl)
 F090C00 = 2,0,3:  w: 00000006 (InitRxDMA), purpose unknown
 Transmit:
 F082000 = 1,1,0:  w: Base: tx physical buffer address (InitTxDMA)
 F082400 = 1,1,1: rw: Pointer: physical address of data start
 F082800 = 1,1,2:     Word
 F082C00 = 1,1,3:  w: Control: 000000C0 (TxDMAControl)
 F083000 = 1,1,4: rw: Count: number of bytes to write (TxDMAControl)
 F083400 = 1,1,5:  w: Size: bytes to end of buffer (TxDMAControl)
 F083800 = 1,1,6:  w: Compare: 00000000 (InitTxDMA)
 F091000 = 2,1,0:  w: Interrupt enable: 00000002 (TxDMAControl)
 F091400 = 2,1,1: r : Interrupt status (TxDMAControl)
 F091800 = 2,1,2:  w: Interrupt clear: whatever we read from 2,1,1 (TxDMAControl)
 F091C00 = 2,1,3:  w: 00000002 (InitTxDMA), purpose unknown

 compare to Cirrus Logig EP93xx registers:
 CONTROL rw  flags that enable run modi and interrupts
 INTERRUPT rw  write bits to clear interrupt flag, read to see which int was triggered
 PPALLOC rw  declare the periphery that connects to this DMA
 STATUS ro  status of the state machine: running, stalling, stop, etc.
 REMAIN ro  number of bytes remaining in the current DMA transfer
 MAXCNT1 rw  maximum byte count for this buffer
 BASE1 rw  base address for the current and next DMA transfer
 CURRENT1 ro  current position, read BASE when DMA is started

 // ^^ control, base address, current pointer, size, count, word, compare, interrupt mask

 AssignmentRegister:     InitByOption is setting bit 2
 EnableRegister:      w: 00000001, 00000002 (RxDMAControl) // Bits set to 1 will start the DMA transfers.
 StatusRegister:         Bits set to 1 indicate pending dma transfers.
 DisableRegister:     w: 00000001, 00000002 // Bits set to 1 will abort the DMA transfers.
 WordStatusRegister: r : Bits set to 1 indicate words in channel word registers.

// ---

 DMA Channel Assignemnet Register (global)
 - the channel assignment is static in the Newton:
   * Ch0 = ser 0 rx
   * Ch1 = ser 0 tx, etc.

 DMA Enable Register (global)
 - enables individual DMA channels using a mask
 - works as a status register: reading it determins if a channel is enabled
 - when DMA operation completes, the corresponding bit is cleared

 DMA disable Register (global)
 - setting a bit will pause DMA operation on that channel and clear the Enable Register bit
 - DMA also automatically disables when:
   * wrapping is disabled and the count registeer goes to 0
   * the size register goes to 0
   * chan 0 receives End Of Frame form SCC Channel 0

 Word Status Register (global)
 - a bit is set if a valid word still exists in the word register of that channel
   read that word to complete and= interrupted DMA operation

// - per channel registers, bank 1 (see TDMAManager.h)

 Control Register (1.3)
 - used to configure the channel: 0x80 serial, 0x40 memory to device,
   0x20 probably stop at end of buffer. Serial rx 0x80, tx 0xC0.

 Base Register
 - physical start address of DMA buffer (or next buffer during chained DMA)
 - word aligned

 Pointer Register
 - can point anywhere in the buffer
 - word aligned! Read a word and store it in the Word Register, increment by four!
 - if wrapping is enabled, will be loaded with Base Register on wrap

 Count Register (1.4)
 - number of byte remaining to be transferred, decremented by one after every byte sent
 - the serial driver computes the number of received bytes from it

 Size Register (1.5)
 - the serial driver writes the number of bytes until the end of the circular
   buffer, the Pointer wraps to Base when it reaches 0 (not the buffer size!)
 - the sound driver writes the buffer size, Count probably holds the size of the
   next buffer and is reloaded into Size on wrap
 - the lower two bits tell how many bytes are in the Word Register

 Word Register
 - four bytes are received and stored in the word register
 - when the register is 'full', data is copied to memory
 - if the received data had a non-module 4 size, the word register must be read as it contains the remaining bytes!

 Compare Register (1.6)
 - generate an interrupt when the size register equals this value.
 - the serial driver writes its rx notify level here

// - per channel registers, bank 2

 Interrupt Enable (2.0)
 - 0x01 end of buffer, 0x02 transfer done, 0x04 compare, 0x10 end of frame
 - serial rx writes 0x06 (0x12 for LocalTalk), tx writes 0x02, 0 disables

 Interrupt Status (2.1), Interrupt Clear (2.2)
 - read the status, write the same bits back to clear them

 Unknown (2.3)
 - written once with the same value as Interrupt Enable


 DMA Interface SCC registers are:
 Tx_CMD
 Rx_CMD

// ---



 Serial port interrupts
 ======================

 kDMAChannel0IntMask	= 0x00000080,						// Serial port 0 rcv
 kDMAChannel1IntMask	= 0x00000100,						// Serial port 0 tx

 compare to Cirrus Logig EP93xx registers:
 DMA interrupts are the exact same!
 There are two interrupts (23, 24) for bytebang serial IO
	Registers:
 IRQ Status ro
 FIQ Status ro
 Raw Status ro
 Int Select rw
 Int Enable rw
 Int Clear Enable wo
 Software Int wo (write a 1 to trigger an int)
 Software Int clear wo


 Which register holds the values below?
 typedef ULong SerialIntSource;	// matches Voyager interrupt mask reg bits
 #define kSerIntSrcAbort		(0x00000001)	// break or abort
 #define kSerIntSrcHunt			(0x00000002)
 #define kSerIntSrcUnderRun		(0x00000004)
 #define kSerIntSrcCTS			(0x00000008)
 #define kSerIntSrcDCD			(0x00000010)
 #define kSerIntSrcRxSpecial		(0x00000020)
 #define kSerIntSrcRxOnAllChars		(0x00000040)
 #define kSerIntSrcTxBufEmpty		(0x00000080)
 #define kSerIntSrcRxOnFirstChar	(0x00000100)	// may go away


 Hammer Commands

 These are commands recognized by debugging stub in Newton:

 Open <0,..>
 Close <1,...>
 ReadMemory <2,addr,count>
 WriteMemory <3,addr,count,data+>
 ReadARM600Registers <8>
 WriteARM600Registers <9,data+>
 Execute <16,...>
 Info
 ReadPhysicalMemory <24,add,count>
 WritePhysicalMemory <24,addr,count,data+>
 SpecOperation <26,cmd,data+>
 GetAndClearPreDebuggerPackageInfo <26,0,val,val>
 SetgWantSerialDebuging <26,1,val,val>
 ChangePrimaryMappingToPages <26,2,val,val>
 RestorePrimaryMapping <26,3,...>
 ChangePageMapping <26,4,...>
 RestorePageMapping <26,5,...>
 Stop <27,S,T,O,P>
 Go <28,...>
 XOpen
 DownloadBootLoader
 ImageCommand
 Ping <120>
 To each command Newton responds with one of these:

 Pong <121>
 Result <95,...,status>
 Error <96,error>
 Fatal <94,...>
 ImageCommandDone
 StopWithStatus <32,...>
 Reset <127>
 Inquiry <128>
 Hammer link protocol

 Hammer commands are transported exactly as Docking protocol frames, that is every frame starts
 with SYN DLE STX, every DLE in data is followed by another DLE, and at the end of frame is DLE ETX CHECKSUM.
 */

#if 0
 Android to macOS bridge over USB (may require root on macOS, so not very good):

import android.hardware.usb.*;
import android.content.Context;

public class UsbSerialBridge {
	private UsbManager usbManager;
	private UsbDeviceConnection connection;
	private UsbEndpoint epIn, epOut;

	public UsbSerialBridge(Context ctx, UsbDevice device) {
		usbManager = (UsbManager) ctx.getSystemService(Context.USB_SERVICE);
		connection = usbManager.openDevice(device);
		if (connection == null) throw new RuntimeException("Cannot open USB device");

		UsbInterface intf = device.getInterface(0);
		connection.claimInterface(intf, true);

		// Find endpoints
		for (int i = 0; i < intf.getEndpointCount(); i++) {
			UsbEndpoint ep = intf.getEndpoint(i);
			if (ep.getType() == UsbConstants.USB_ENDPOINT_XFER_BULK) {
				if (ep.getDirection() == UsbConstants.USB_DIR_IN) {
					epIn = ep;
				} else {
					epOut = ep;
				}
			}
		}
	}

	public void send(byte[] data) {
		connection.bulkTransfer(epOut, data, data.length, 1000);
	}

	public byte[] receive() {
		byte[] buffer = new byte[64];
		int len = connection.bulkTransfer(epIn, buffer, buffer.length, 1000);
		if (len > 0) {
			byte[] result = new byte[len];
			System.arraycopy(buffer, 0, result, 0, len);
			return result;
		}
		return null;
	}
}


UsbSerialBridge bridge = new UsbSerialBridge(context, myUsbDevice);
bridge.send("Hello from Android!".getBytes());
byte[] reply = bridge.receive();

#include <libusb-1.0/libusb.h>
#include <stdio.h>
#include <string.h>

#define VENDOR_ID 0x18D1 // Google, change if needed
#define PRODUCT_ID 0x4EE7 // Example, change to your device’s PID

int main() {
	libusb_context *ctx = NULL;
	libusb_device_handle *handle = NULL;
	int r;

	r = libusb_init(&ctx);
	if (r < 0) return r;

	handle = libusb_open_device_with_vid_pid(ctx, VENDOR_ID, PRODUCT_ID);
	if (!handle) {
		printf("Device not found\n");
		return -1;
	}

	libusb_claim_interface(handle, 0);

	unsigned char outData[] = "Hello from macOS!";
	int actual;
	r = libusb_bulk_transfer(handle, 0x01, outData, sizeof(outData), &actual, 1000);
	if (r == 0) {
		printf("Sent %d bytes\n", actual);
	}

	unsigned char inData[64];
	r = libusb_bulk_transfer(handle, 0x81, inData, sizeof(inData), &actual, 2000);
	if (r == 0) {
		printf("Received: %.*s\n", actual, inData);
	}

	libusb_release_interface(handle, 0);
	libusb_close(handle);
	libusb_exit(ctx);
	return 0;
}

#endif

// -------------------------------------------------------------------------- //
//  * TBasicSerialPortManager()
//		Create a DMA and Interrupt emulation for a serial port.
//		The original Newton ROM does not seem to have the driver system via
//		ROM Extension sufficiently implemented. To circumvent patching a
//		multitude of ROMs, Einstein emulates the hardware at the lowest
//		level.
//
//		The registers for serial hardware access, DMA access, and interrupt
//		documentation has not been accessible as of February 2017. All
//		implementations of this driver are based on observation on the
//		original NewtonOS and are emulated as needed. Emulation is by
//		no means complete, or correct.
//
// TODO: This class should be made more universal and then be derived into
//		three new classes to emulate the external serial port, the modem,
//		and possibly the third internal port.
// TODO: it would be nice to implement access to a host hardware serial
//		port, especially for mobile devices over the USB tether.
// -------------------------------------------------------------------------- //
TBasicSerialPortManager::TBasicSerialPortManager(
	TSerialPorts::EPortIndex inPortIx) :
		TSerialPortDriver(inPortIx)
{
}

// -------------------------------------------------------------------------- //
//  * ~TBasicSerialPortManager( void )
// -------------------------------------------------------------------------- //
TBasicSerialPortManager::~TBasicSerialPortManager()
{
	// TODO: clean up!
}

// -------------------------------------------------------------------------- //
//  * run( TInterruptManager*, TDMAManager*, TMemory* )
// -------------------------------------------------------------------------- //
void
TBasicSerialPortManager::run(TInterruptManager* inInterruptManager,
	TDMAManager* inDMAManager,
	TMemory* inMemory)
{
	mInterruptManager = inInterruptManager;
	mDMAManager = inDMAManager;
	mMemory = inMemory;
	// nothing to do here
}

// -------------------------------------------------------------------------- //
//  * Suspend( void )
// -------------------------------------------------------------------------- //
// Wait until the worker thread has finished the transfer it is working on,
// and keep it from starting another one until Resume() is called. Connections
// stay open. Must be called from the same thread as Resume().
void
TBasicSerialPortManager::Suspend()
{
	mDMAMutex.lock();
}

// -------------------------------------------------------------------------- //
//  * Resume( void )
// -------------------------------------------------------------------------- //
void
TBasicSerialPortManager::Resume()
{
	mDMAMutex.unlock();
}

// While data flows, a throttled worker thread wakes up about once per time
// slice and transfers all bytes that the throttle allowed since its last turn
// in one chunk.
static constexpr int kTimeSliceMicroseconds = 10000;

// A throttled line may catch up on this much time, so that late wake-ups
// (the Windows timer ticks every 15.6 ms) don't lower the rate.
static constexpr int kMaxCatchUpMicroseconds = 20000;

/**
 \brief Number of bytes that may be transferred now.
 \param[in] inMax return at most this many bytes
 \return 0 if the next byte must wait
 */
KUInt32
TBasicSerialPortManager::TThrottle::Allowance(KUInt32 inMax)
{
	if (mMicrosecondsPerByte <= 0)
		return inMax;
	Clock::time_point now = Clock::now();
	if (mReadyTime > now)
		return 0;
	// Don't save up more than kMaxCatchUpMicroseconds while the line is idle.
	Clock::time_point earliest = now - std::chrono::microseconds(kMaxCatchUpMicroseconds);
	if (mReadyTime < earliest)
		mReadyTime = earliest;
	long long us = std::chrono::duration_cast<std::chrono::microseconds>(now - mReadyTime).count();
	long long n = us / mMicrosecondsPerByte + 1;
	return (n < inMax) ? (KUInt32) n : inMax;
}

/**
 \brief Count bytes that were transferred.
 The next byte may follow after the time that these bytes took.
 */
void
TBasicSerialPortManager::TThrottle::Consume(KUInt32 inBytes)
{
	mReadyTime += std::chrono::microseconds((long long) mMicrosecondsPerByte * inBytes);
}

/**
 \brief Microseconds until inBytes may be transferred.
 Waits for at most one time slice of bytes, so they go out in one chunk.
 \return 0 if they may be transferred now
 */
long long
TBasicSerialPortManager::TThrottle::Delay(KUInt32 inBytes) const
{
	if (mMicrosecondsPerByte <= 0 || inBytes == 0)
		return 0;
	// (no std::min/max: Windows.h defines min and max as macros)
	long long slice = kTimeSliceMicroseconds / mMicrosecondsPerByte;
	if (slice < 1)
		slice = 1;
	long long n = (inBytes < slice) ? inBytes : slice;
	return MicrosecondsUntil(mReadyTime + std::chrono::microseconds((n - 1) * mMicrosecondsPerByte));
}

// -------------------------------------------------------------------------- //
//  * MicrosecondsUntil( Clock::time_point )
// -------------------------------------------------------------------------- //
long long
TBasicSerialPortManager::MicrosecondsUntil(Clock::time_point inTime)
{
	Clock::time_point now = Clock::now();
	if (inTime <= now)
		return 0;
	return std::chrono::duration_cast<std::chrono::microseconds>(inTime - now).count() + 1;
}

/**
 \brief Worker thread: number of bytes DMA has to send.
 Takes mDMAMutex, so call it without holding the mutex.
 */
KUInt32
TBasicSerialPortManager::PendingTxBytes()
{
	std::lock_guard<std::mutex> lock(mDMAMutex);
	return (mTxDMAIntEnable & 0x00000002) ? mTxDMADataCountdown : 0;
}

/**
 \brief Worker thread: number of bytes receive DMA can take now.
 A host sends faster than a serial line (a TCP server writes a whole MNP frame
 at once), and writing past the DMA count overwrote bytes NewtonOS had not
 read yet: broken frames, which the Newton asked for again and again. A real
 line can't overrun the DMA, so the bytes wait at the host's end instead.
 Takes mDMAMutex, so call it without holding the mutex.
 */
KUInt32
TBasicSerialPortManager::RxDMARoom()
{
	std::lock_guard<std::mutex> lock(mDMAMutex);
	return mRxDMADataCountdown;
}

// -------------------------------------------------------------------------- //
//  * TransferState( TStream* )
// -------------------------------------------------------------------------- //
void
TBasicSerialPortManager::TransferState(TStream* inStream)
{
	inStream->TransferInt32BE(mTxDMAPhysicalBufferStart, 0);
	inStream->TransferInt32BE(mTxDMAPhysicalData, 0);
	inStream->TransferInt32BE(mTxDMADataCountdown, 0);
	inStream->TransferInt32BE(mTxDMABytesToBufferEnd, 0);
	inStream->TransferInt32BE(mTxDMAIntEnable, 0);
	inStream->TransferInt32BE(mTxDMAEvent, 0);
	inStream->TransferInt32BE(mRxDMAPhysicalBufferStart, 0);
	inStream->TransferInt32BE(mRxDMAPhysicalData, 0);
	inStream->TransferInt32BE(mRxDMADataCountdown, 0);
	inStream->TransferInt32BE(mRxDMABytesToBufferEnd, 0);
	inStream->TransferInt32BE(mRxDMAIntEnable, 0);
	inStream->TransferInt32BE(mRxDMAEvent, 0);

	// Let the driver thread look at the new DMA state when it resumes.
	if (inStream->IsReading() || inStream->IsResetting())
		TriggerEvent(kSerCmd_TxCtrlChanged);
}

// -------------------------------------------------------------------------- //
//  * WriteRegister( KUInt32, KUInt8 )
//		This function is called whenever the TMemory class determines a write
//		operation to a memory address that represents a hardware register
//		associated with this serial port.
//
//		Hardware registers control the baud rate, modem signals, but also
//		some DMA activity. All serial ports can be configured to use no DMA
//		at all and instead read and write directly to the serial port via
//		hardware register access alone.
//
//		Einstein does not implement many registers. In particular, data
//		transfer via hardware registers is not implemented at all. "Dock" and
//		"Inspector" use DMA transfer only.
//
// TODO: If we decide to support the host's serial port hardware, we will have
//		to put a sizeable amount of research into understanding the hardware
//		registers. For communication via named pipe or software null modem,
//		emulation can stay at a minimum.
// -------------------------------------------------------------------------- //
void
TBasicSerialPortManager::WriteRegister(KUInt32 inOffset, KUInt8 inValue)
{
	//	K_LOG_WARN(Einstein::Log::Serial, "***** 'extr' serial, writing unknown register 0x%08X = 0x%08X", inOffset, inValue);

	K_LOG_TRACE(
		Einstein::Log::Serial,
		"[%d] - Write %.2X to serial register %.4X",
		mNewtPortIndex,
		(unsigned int) inValue,
		(unsigned int) inOffset);
	switch (inOffset)
	{
		case 0x2400:
			TriggerEvent(kSerCmd_TxCtrlChanged);
			break;
	}
}

// -------------------------------------------------------------------------- //
//  * ReadRegister( KUInt32 )
//		This function is called whenever the TMemory class determines a read
//		operation to a memory address that represents a hardware register
//		associated with this serial port.
// -------------------------------------------------------------------------- //
KUInt8
TBasicSerialPortManager::ReadRegister(KUInt32 inOffset)
{
	//	K_LOG_WARN(Einstein::Log::Serial, "***** 'extr' serial, reading unknown register 0x%08X", inOffset);

	KUInt8 theResult = 0;

	if (inOffset == 0x4400)
	{
		// TODO: what is this? Please write more documentation
		// Both buffers are empty for now.
		// We also don't want a beacon.
		theResult = 0x80;
	} else if (inOffset == 0x4800)
	{
		// TODO: what is this? Please write more documentation
		// RxEOF
		//		theResult = 0x80;
		//		TDebugger::BreakInDebugger();
		theResult = 0x01;
	} else
	{
		K_LOG_WARN(
			Einstein::Log::Serial,
			"[%d] - Read unknown serial register %.4X : %.2X",
			mNewtPortIndex,
			(unsigned int) inOffset,
			(unsigned int) theResult);
	}

	return theResult;
}

// -------------------------------------------------------------------------- //
//  * ReadDMARegister( KUInt32, KUInt32, KUInt32 )
//		TDMAManage has determined that the CPU reads a memory address that
//		refers to a DMA register associated with this serial port.
//		This function dispatches to the DMA emulation.
// -------------------------------------------------------------------------- //
KUInt32
TBasicSerialPortManager::ReadDMARegister(KUInt32 inBank, KUInt32 inChannel, KUInt32 inRegister)
{
	if (inChannel == TDMAManager::kSerialPort0Receive)
	{
		return ReadRxDMARegister(inBank, inRegister);
	} else if (inChannel == TDMAManager::kSerialPort0Transmit)
	{
		return ReadTxDMARegister(inBank, inRegister);
	} else
	{
		return TSerialPortDriver::ReadDMARegister(inBank, inChannel, inRegister);
	}
}

// -------------------------------------------------------------------------- //
//  * WriteDMARegister( KUInt32, KUInt32, KUInt32, KUInt32 )
//		TDMAManage has determined that the CPU writes a memory address that
//		refers to a DMA register associated with this serial port.
//		This function dispatches to the DMA emulation.
// -------------------------------------------------------------------------- //
void
TBasicSerialPortManager::WriteDMARegister(KUInt32 inBank, KUInt32 inChannel, KUInt32 inRegister, KUInt32 inValue)
{
	if (inChannel == TDMAManager::kSerialPort0Receive)
	{
		return WriteRxDMARegister(inBank, inRegister, inValue);
	} else if (inChannel == TDMAManager::kSerialPort0Transmit)
	{
		return WriteTxDMARegister(inBank, inRegister, inValue);
	} else
	{
		return TSerialPortDriver::WriteDMARegister(inBank, inChannel, inRegister, inValue);
	}
}

// -------------------------------------------------------------------------- //
//  * ReadRxDMARegister( KUInt32, KUInt32, KUInt32 )
// -------------------------------------------------------------------------- //
KUInt32
TBasicSerialPortManager::ReadRxDMARegister(KUInt32 inBank, KUInt32 inRegister)
{
	KUInt32 result = 0;

	if (inBank == 1)
	{
		switch (inRegister)
		{
			case 0:
				result = mRxDMAPhysicalBufferStart;
				break;
			case 1:
				result = mRxDMAPhysicalData;
				break;
			case 3:
				result = 0;
				break;
			case 4:
				result = mRxDMADataCountdown;
				break;
			case 5:
				result = mRxDMABytesToBufferEnd;
				break;
			case 6:
				result = 0;
				break;
			case 2:
			default:
				K_LOG_WARN(Einstein::Log::Serial, "***** 'extr' serial Rx, reading unknown DMA register %d %d %d", inBank, 0, inRegister);
				break;
		}
	} else if (inBank == 2)
	{
		switch (inRegister)
		{
			case 0:
				result = mRxDMAIntEnable;
				break;
			case 1: // TSerialDMAEngine::StartRxDMA reading
				// K_LOG_TRACE(Einstein::Log::Serial, "----- 'extr' serial Rx DMA, reading interrupt reason (?) %d %d %d (0x%08X)", inBank, 0, inRegister, mRxDMAEvent);
				result = mRxDMAEvent;
				break; // FIXME: additional action needed?
			case 2:
			case 3:
				result = 0;
				break;
			default:
				K_LOG_WARN(Einstein::Log::Serial, "***** 'extr' serial Rx, reading unknown DMA register %d %d %d", inBank, 0, inRegister);
				break;
		}
	}

	return result;
}

// -------------------------------------------------------------------------- //
//  * WriteRxDMARegister( KUInt32, KUInt32, KUInt32, KUInt32 )
// -------------------------------------------------------------------------- //
void
TBasicSerialPortManager::WriteRxDMARegister(KUInt32 inBank, KUInt32 inRegister, KUInt32 inValue)
{
	if (inBank == 1)
	{
		switch (inRegister)
		{
			case 0: // TSerialDMAEngine::BindToBuffer buffer start
				// K_LOG_TRACE(Einstein::Log::Serial, "----- 'extr' serial Rx DMA, set buffer start %d %d %d = 0x%08X", inBank, 0, inRegister, inValue);
				mRxDMAPhysicalBufferStart = inValue;
				break;
			case 1: // TSerialDMAEngine::StartRxDMA data start
				// K_LOG_TRACE(Einstein::Log::Serial, "----- 'extr' serial Rx DMA, set data start %d %d %d = 0x%08X", inBank, 0, inRegister, inValue);
				mRxDMAPhysicalData = inValue;
				break;
			case 3: // Control: TSerialDMAEngine::StartRxDMA writes 00000080
				// K_LOG_TRACE(Einstein::Log::Serial, "----- 'extr' serial Rx DMA, set control register %d %d %d = 0x%08X", inBank, 0, inRegister, inValue);
				break; // FIXME: will other values be written here? What do they do?
			case 4: // TSerialDMAEngine::StartRxDMA buffer max count
				// K_LOG_TRACE(Einstein::Log::Serial, "----- 'extr' serial Rx DMA, set data count %d %d %d = 0x%08X", inBank, 0, inRegister, inValue);
				mRxDMADataCountdown = inValue;
				// room to receive again: the worker thread reads what waits
				TriggerEvent(kSerCmd_RxCtrlChanged);
				break;
			case 5: // Size: TSerialDMAEngine::StartRxDMA writes the bytes to end of buffer
				// K_LOG_TRACE(Einstein::Log::Serial, "----- 'extr' serial Rx DMA, set bytes to end of buffer %d %d %d = 0x%08X", inBank, 0, inRegister, inValue);
				mRxDMABytesToBufferEnd = inValue;
				break;
			case 6:
				// TSerialDMAEngine::BindToBuffer writing 00000000
				// TSerialDMAEngine::StartRxDMA writing 000000FF
				// K_LOG_TRACE(Einstein::Log::Serial, "----- 'extr' serial Rx DMA, set ??? %d %d %d = 0x%08X", inBank, 0, inRegister, inValue);
				break; // FIXME: additional action needed?
			case 2:
			default:
				K_LOG_WARN(Einstein::Log::Serial, "***** 'extr' serial Rx, writing unknown DMA register %d %d %d = 0x%08X", inBank, 0, inRegister, inValue);
				break;
		}
	} else if (inBank == 2)
	{
		switch (inRegister)
		{
			case 0: // Interrupt enable: TSerialDMAEngine::Init writing 00000000, TSerialDMAEngine::StartRxDMA writing 00000006
				// K_LOG_TRACE(Einstein::Log::Serial, "----- 'extr' serial Rx DMA, set interrupt enable %d %d %d = 0x%08X", inBank, 0, inRegister, inValue);
				mRxDMAIntEnable = inValue;
				break;
			case 1:
				// K_LOG_TRACE(Einstein::Log::Serial, "----- 'extr' serial Rx DMA, set interrupt reason %d %d %d = 0x%08X", inBank, 0, inRegister, inValue);
				mRxDMAEvent = inValue;
				break;
			case 2: // TSerialDMAEngine::StartRxDMA writing 00000000
				// in all likelyhodd, this clears the events that were triggered and read from mRxDMAEvent
				// K_LOG_TRACE(Einstein::Log::Serial, "----- 'extr' serial Rx DMA, clear event mask %d %d %d = 0x%08X", inBank, 0, inRegister, inValue);
				mRxDMAEvent &= ~inValue;
				break; // FIXME: additional action needed?
			case 3: // TSerialDMAEngine::ConfigureInterrupts writing 00000006
				// K_LOG_TRACE(Einstein::Log::Serial, "----- 'extr' serial Rx DMA, set interrupt select (?) %d %d %d = 0x%08X", inBank, 0, inRegister, inValue);
				break; // FIXME: additional action needed?
			default:
				K_LOG_WARN(Einstein::Log::Serial, "***** 'extr' serial Rx, writing unknown DMA register %d %d %d = 0x%08X", inBank, 0, inRegister, inValue);
				break;
		}
	}
}

// -------------------------------------------------------------------------- //
//  * ReadTxDMARegister( KUInt32, KUInt32, KUInt32 )
// -------------------------------------------------------------------------- //
KUInt32
TBasicSerialPortManager::ReadTxDMARegister(KUInt32 inBank, KUInt32 inRegister)
{
	KUInt32 result = 0;

	if (inBank == 1)
	{
		switch (inRegister)
		{
			case 0:
				result = mTxDMAPhysicalBufferStart;
				break;
			case 1:
				result = mTxDMAPhysicalData;
				break;
			case 3:
				result = 0;
				break;
			case 4:
				result = mTxDMADataCountdown;
				break;
			case 5:
				result = mTxDMABytesToBufferEnd;
				break;
			case 6:
				result = 0;
				break;
			case 2:
			default:
				K_LOG_WARN(Einstein::Log::Serial, "***** 'extr' serial Tx, reading unknown DMA register %d %d %d", inBank, 1, inRegister);
				break;
		}
	} else if (inBank == 2)
	{
		switch (inRegister)
		{
			case 0:
				result = mTxDMAIntEnable;
				break;
			case 1:
				// TSerialDMAEngine::StartTxDMA reads this register
				// TSerialDMAEngine::DMAInterrupt reads this register as a very first step!
				// K_LOG_TRACE(Einstein::Log::Serial, "----- 'extr' serial Tx DMA, reading interrupt reason (?) %d %d %d (0x%08X)", inBank, 1, inRegister, mTxDMAEvent);
				result = mTxDMAEvent;
				break; // FIXME: additional action needed?
			case 2:
			case 3:
				result = 0;
				break;
			default:
				K_LOG_WARN(Einstein::Log::Serial, "***** 'extr' serial Tx, reading unknown DMA register %d %d %d", inBank, 1, inRegister);
				break;
		}
	}

	return result;
}

// -------------------------------------------------------------------------- //
//  * WriteTxDMARegister( KUInt32, KUInt32, KUInt32, KUInt32 )
// -------------------------------------------------------------------------- //
void
TBasicSerialPortManager::WriteTxDMARegister(KUInt32 inBank, KUInt32 inRegister, KUInt32 inValue)
{
	if (inBank == 1)
	{
		switch (inRegister)
		{
			case 0: // TSerialDMAEngine::BindToBuffer writing the start address of the buffer
				// K_LOG_TRACE(Einstein::Log::Serial, "----- 'extr' serial Tx DMA, set buffer start %d %d %d = 0x%08X", inBank, 1, inRegister, inValue);
				mTxDMAPhysicalBufferStart = inValue;
				break;
			case 1: // TSerialDMAEngine::StartTxDMA writes the start address of the transfer
				// K_LOG_TRACE(Einstein::Log::Serial, "----- 'extr' serial Tx DMA, set data start %d %d %d = 0x%08X", inBank, 1, inRegister, inValue);
				mTxDMAPhysicalData = inValue;
				break;
			case 3: // Control: TSerialDMAEngine::StartTxDMA writes 000000C0
				// K_LOG_TRACE(Einstein::Log::Serial, "----- 'extr' serial Tx DMA, set control register %d %d %d = 0x%08X", inBank, 1, inRegister, inValue);
				break; // FIXME: will other values be written here? What do they do?
			case 4: // TSerialDMAEngine::StartTxDMA writes the number of bytes to be sent
				// K_LOG_TRACE(Einstein::Log::Serial, "----- 'extr' serial Tx DMA, set data count %d %d %d = 0x%08X", inBank, 1, inRegister, inValue);
				mTxDMADataCountdown = inValue;
				break;
			case 5: // Size: TSerialDMAEngine::StartTxDMA writes the bytes to end of buffer
				// K_LOG_TRACE(Einstein::Log::Serial, "----- 'extr' serial Tx DMA, set bytes to end of buffer %d %d %d = 0x%08X", inBank, 1, inRegister, inValue);
				mTxDMABytesToBufferEnd = inValue;
				break;
			case 6: // TSerialDMAEngine::BindToBuffer writing 0
				// K_LOG_TRACE(Einstein::Log::Serial, "----- 'extr' serial Tx DMA, set ??? %d %d %d = 0x%08X", inBank, 1, inRegister, inValue);
				break; // FIXME: additional action needed?
			case 2:
			default:
				K_LOG_WARN(Einstein::Log::Serial, "***** 'extr' serial Tx, writing unknown DMA register %d %d %d = 0x%08X", inBank, 1, inRegister, inValue);
				break;
		}
	} else if (inBank == 2)
	{
		switch (inRegister)
		{
			case 0:
				// Interrupt enable:
				// TSerialDMAEngine::Init writes 0 (disables the channel interrupts)
				// TSerialDMAEngine::StartTxDMA writes 00000002 (transfer done interrupt), then starts the channel
				// TSerialDMAEngine::StopTxDMA writes 0
				// K_LOG_TRACE(Einstein::Log::Serial, "----- 'extr' serial Tx DMA, set interrupt enable %d %d %d = 0x%08X", inBank, 1, inRegister, inValue);
				mTxDMAIntEnable = inValue;
				break;
			case 1:
				// K_LOG_TRACE(Einstein::Log::Serial, "----- 'extr' serial Tx DMA, set interrupt reason %d %d %d = 0x%08X", inBank, 1, inRegister, inValue);
				mTxDMAEvent = inValue;
				break;
			case 2:
				// TSerialDMAEngine::StartTxDMA writes whatever it reads in 2.1.1
				// TSerialDMAEngine::DMAInterrupt set this to 0 after reading 2.1.1
				// in all likelyhodd, this clears the events that were triggered and read from mTxDMAEvent
				// K_LOG_TRACE(Einstein::Log::Serial, "----- 'extr' serial Tx DMA, clear event mask %d %d %d = 0x%08X", inBank, 1, inRegister, inValue);
				mTxDMAEvent &= ~inValue;
				break; // FIXME: additional action needed?
			case 3: // TSerialDMAEngine::ConfigureInterrupts writes 00000002
				// K_LOG_TRACE(Einstein::Log::Serial, "----- 'extr' serial Tx DMA, set interrupt select (?) %d %d %d = 0x%08X", inBank, 1, inRegister, inValue);
				break; // FIXME: additional action needed?
			default:
				K_LOG_WARN(Einstein::Log::Serial, "***** 'extr' serial Tx, writing unknown DMA register %d %d %d = 0x%08X", inBank, 1, inRegister, inValue);
				break;
		}
	}
}

// -------------------------------------------------------------------------- //
// Enable the ROM patches below to get an overview of the calls related to
// serial communication. I left those in for reference and if anyone feels like
// taking a peek at the complexity of a serial port via DMA.
// -------------------------------------------------------------------------- //

#if 0

T_ROM_INJECTION(0x001D6780, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "Init__18TSerialChipVoyagerFP11TCardSocketP12TCardHandlerPUc") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D6780: TSerialChipVoyager::Init(TCardSocket *, TCardHandler *, unsigned char *)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D678C, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "InitByOption__18TSerialChipVoyagerFP7TOption") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D678C: TSerialChipVoyager::InitByOption(TOption *)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D6A14, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "InstallChipHandler__18TSerialChipVoyagerFPvP14SCCChannelInts") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D6A14: TSerialChipVoyager::InstallChipHandler(void *, SCCChannelInts *)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D6A5C, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "RemoveChipHandler__18TSerialChipVoyagerFPv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D6A5C: TSerialChipVoyager::RemoveChipHandler(void *)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D6A88, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "InitializeForNextHandler__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D6A88: TSerialChipVoyager::InitializeForNextHandler(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D6AF0, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "PutByte__18TSerialChipVoyagerFUc") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D6AF0: TSerialChipVoyager::PutByte(unsigned char)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D6B3C, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "ResetTxBEmpty__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D6B3C: TSerialChipVoyager::ResetTxBEmpty(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D6B60, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "GetByte__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D6B60: TSerialChipVoyager::GetByte(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D6B70, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "TxBufEmpty__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D6B70: TSerialChipVoyager::TxBufEmpty(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D6B84, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "RxBufFull__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D6B84: TSerialChipVoyager::RxBufFull(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D6BAC, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "GetRxErrorStatus__18TSerialChipVoyagerFv") {
	K_LOG_WARN(Einstein::Log::Serial, "0x001D6BAC: TSerialChipVoyager::GetRxErrorStatus(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D6BD8, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "GetSerialStatus__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D6BD8: TSerialChipVoyager::GetSerialStatus(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D6C6C, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "ResetSerialStatus__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D6C6C: TSerialChipVoyager::ResetSerialStatus(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D6C70, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "SetSerialOutputs__18TSerialChipVoyagerFUl") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D6C70: TSerialChipVoyager::SetSerialOutputs(unsigned long)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D6CA0, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "ClearSerialOutputs__18TSerialChipVoyagerFUl") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D6CA0: TSerialChipVoyager::ClearSerialOutputs(unsigned long)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D6CCC, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "GetSerialOutputs__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D6CCC: TSerialChipVoyager::GetSerialOutputs(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D6CFC, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "PowerOff__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D6CFC: TSerialChipVoyager::PowerOff(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D6E58, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "PowerOn__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D6E58: TSerialChipVoyager::PowerOn(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D6F70, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "PowerIsOn__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D6F70: TSerialChipVoyager::PowerIsOn(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D6F78, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "SetInterruptEnable__18TSerialChipVoyagerFUc") {
	KUInt32 r1 = ioCPU->GetRegister(1);
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D6F78: TSerialChipVoyager::SetInterruptEnable(%d)", (unsigned)r1);
	return ioUnit;
}

T_ROM_INJECTION(0x001D6FA8, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "Reset__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D6FA8: TSerialChipVoyager::Reset(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D6FAC, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "SetBreak__18TSerialChipVoyagerFUc") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D6FAC: TSerialChipVoyager::SetBreak(unsigned char)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D6FD4, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "SetSpeed__18TSerialChipVoyagerFUl") {
	KUInt32 r1 = ioCPU->GetRegister(1);
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D6FD4: TSerialChipVoyager::SetSpeed(%d)", (unsigned)r1);
	return ioUnit;
}

T_ROM_INJECTION(0x001D7148, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "SetIOParms__18TSerialChipVoyagerFP17TCMOSerialIOParms") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D7148: TSerialChipVoyager::SetIOParms(TCMOSerialIOParms *)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D7204, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "Reconfigure__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D7204: TSerialChipVoyager::Reconfigure(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D7364, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "GetFeatures__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D7364: TSerialChipVoyager::GetFeatures(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D73DC, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "ProcessOption__18TSerialChipVoyagerFP7TOption") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D73DC: TSerialChipVoyager::ProcessOption(TOption *)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D7808, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "SetSerialMode__18TSerialChipVoyagerFUl") {
	KUInt32 r1 = ioCPU->GetRegister(1);
	char buf[128] = { 0 };
	switch (r1&3) {
		case 0: strcpy(buf, "kSerModeAsync"); break;
		case 1: strcpy(buf, "kSerModeSync"); break;
		case 2: strcpy(buf, "kSerModeLocalTalk"); break;
		default: strcpy(buf, "unknown"); break;
	}
	if (r1&0x04) {
		strcat(buf, " | kSerModeHalfDuplex");
	}
	if (r1&0x08) {
		strcat(buf, " | kSerModePolled");
	}
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D7808: TSerialChipVoyager::SetSerialMode(0x%08X=\"%s\")", (unsigned)r1, buf);
	return ioUnit;
}

T_ROM_INJECTION(0x001D7920, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "SysEventNotify__18TSerialChipVoyagerFUl") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D7920: TSerialChipVoyager::SysEventNotify(unsigned long)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D793C, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "SetTxDTransceiverEnable__18TSerialChipVoyagerFUc") {
	KUInt32 r1 = ioCPU->GetRegister(1);
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D793C: TSerialChipVoyager::SetTxDTransceiverEnable(%d)", (unsigned)r1);
	return ioUnit;
}

T_ROM_INJECTION(0x001D799C, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "GetByteAndStatus__18TSerialChipVoyagerFPUc") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D799C: TSerialChipVoyager::GetByteAndStatus(unsigned char *)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D79DC, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "SetIntSourceEnable__18TSerialChipVoyagerFUlUc") {
	KUInt32 r1 = ioCPU->GetRegister(1);
	KUInt32 r2 = ioCPU->GetRegister(2);
	char buf[1024];
	buf[0] = 0;
	if (r1&0x001) strcat(buf, "Abort ");
	if (r1&0x002) strcat(buf, "Hunt ");
	if (r1&0x004) strcat(buf, "UnderRun ");
	if (r1&0x008) strcat(buf, "CTS ");
	if (r1&0x010) strcat(buf, "DCD ");
	if (r1&0x020) strcat(buf, "RxSpecial ");
	if (r1&0x040) strcat(buf, "RxOnAllChars ");
	if (r1&0x080) strcat(buf, "TxBufEmpty ");
	if (r1&0x100) strcat(buf, "RxOnFirstChar ");
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D79DC: TSerialChipVoyager::SetIntSourceEnable(0x%08X=\"%s\", enable=%d)", (unsigned)r1, buf, (unsigned)r2);
	return ioUnit;
}

T_ROM_INJECTION(0x001D7A5C, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "AllSent__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D7A5C: TSerialChipVoyager::AllSent(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D7A78, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "WaitForAllSent__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D7A78: TSerialChipVoyager::WaitForAllSent(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D7ABC, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "ConfigureForOutput__18TSerialChipVoyagerFUc") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D7ABC: TSerialChipVoyager::ConfigureForOutput(unsigned char)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D7BCC, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "SetSDLCAddress__18TSerialChipVoyagerFUc") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D7BCC: TSerialChipVoyager::SetSDLCAddress(unsigned char)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D7C00, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "ReEnableReceiver__18TSerialChipVoyagerFUc") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D7C00: TSerialChipVoyager::ReEnableReceiver(unsigned char)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D7CC4, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "InitTxDMA__18TSerialChipVoyagerFP10TCircleBufPFPv_v") {
	KUInt32 r2 = ioCPU->GetRegister(2);
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D7CC4: TSerialChipVoyager::InitTxDMA(TCircleBuf *, void (*)(void *)=0x%08X)", unsigned(r2));
	// For the external serial port and the Docking app, this is:
	// TxDMAInterrupt__13TAsyncSerToolFv:
	// @ 0x0003A7C4: TAsyncSerTool::TxDMAInterrupt(void)
	return ioUnit;
}

T_ROM_INJECTION(0x001D7D70, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "InitRxDMA__18TSerialChipVoyagerFP10TCircleBufUlPFPvUl_v") {
	KUInt32 r2 = ioCPU->GetRegister(2);
	KUInt32 r3 = ioCPU->GetRegister(3);
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D7D70: TSerialChipVoyager::InitRxDMA(TCircleBuf *, notifyLevel=0x%08X, void (*)(void *, unsigned long)=0x%08X)", unsigned(r2), unsigned(r3));
	// For the external serial port and the Docking app, this is:
	// RxMultiByteInterrupt__13TAsyncSerToolFUl:
	// @ 0x0003ABC8: TAsyncSerTool::RxMultiByteInterrupt(unsigned long)
	return ioUnit;
}

T_ROM_INJECTION(0x001D7DF0, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "TxDMAControl__18TSerialChipVoyagerFUc") {
	KUInt32 r1 = ioCPU->GetRegister(1);
	char buf[64] = { 0 };
	switch (r1&15) {
		case 0: strcpy(buf, "kDMANoOp"); break;
		case 1: strcpy(buf, "kDMAStart"); break;
		case 2: strcpy(buf, "kDMAStop"); break;
		case 3: strcpy(buf, "kDMASuspend"); break;
		case 4: strcpy(buf, "kDMASync"); break;
		case 5: strcpy(buf, "kDMAFlush"); break;
		default: strcpy(buf, "unknown"); break;
	}
	if (r1&0x10) {
		strcat(buf, " | kDMANotifyOnNext");
	}
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D7DF0: TSerialChipVoyager::TxDMAControl(0x%02X=\"%s\")", (unsigned)r1, buf);

	return ioUnit;
}

T_ROM_INJECTION(0x001D7F28, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "RxDMAControl__18TSerialChipVoyagerFUc") {
	KUInt32 r1 = ioCPU->GetRegister(1);
	char buf[64] = { 0 };
	switch (r1&15) {
		case 0: strcpy(buf, "kDMANoOp"); break;
		case 1: strcpy(buf, "kDMAStart"); break;
		case 2: strcpy(buf, "kDMAStop"); break;
		case 3: strcpy(buf, "kDMASuspend"); break;
		case 4: strcpy(buf, "kDMASync"); break;
		case 5: strcpy(buf, "kDMAFlush"); break;
		default: strcpy(buf, "unknown"); break;
	}
	if (r1&0x10) {
		strcat(buf, " | kDMANotifyOnNext");
	}
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D7F28: TSerialChipVoyager::RxDMAControl(0x%02X=\"%s\")", (unsigned)r1, buf);
	return ioUnit;
}

T_ROM_INJECTION(0x001D8088, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "LinkIsFree__18TSerialChipVoyagerFUc") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D8088: TSerialChipVoyager::LinkIsFree(unsigned char)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D80B4, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "SendControlPacket__18TSerialChipVoyagerFUcN21") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D80B4: TSerialChipVoyager::SendControlPacket(unsigned char, unsigned char, unsigned char)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D8180, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "WaitForPacket__18TSerialChipVoyagerFUl") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D8180: TSerialChipVoyager::WaitForPacket(unsigned long)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D81C8, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "RegisterPrimaryInterrupt__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D81C8: TSerialChipVoyager::RegisterPrimaryInterrupt(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D8238, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "ReconfigureIOParms__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D8238: TSerialChipVoyager::ReconfigureIOParms(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D82D4, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "ReconfigureAll__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D82D4: TSerialChipVoyager::ReconfigureAll(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D8380, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "IRCmdTxInterrupt__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D8380: TSerialChipVoyager::IRCmdTxInterrupt(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D83E0, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "IRCmdOtherInterrupt__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D83E0: TSerialChipVoyager::IRCmdOtherInterrupt(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D8420, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "ConfigureIRChip__18TSerialChipVoyagerFUc") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D8420: TSerialChipVoyager::ConfigureIRChip(unsigned char)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D885C, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "Sizeof__18TSerialChipVoyagerSFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D885C: static TSerialChipVoyager::Sizeof(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D8864, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "EnableTVModeIR__18TSerialChipVoyagerFP17TCMOSlowIRBitBang") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D8864: TSerialChipVoyager::EnableTVModeIR(TCMOSlowIRBitBang *)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D8914, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "WriteNextByteWithTimeOut__18TSerialChipVoyagerFUc") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D8914: TSerialChipVoyager::WriteNextByteWithTimeOut(unsigned char)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D8964, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "ReadNextByteWithTimeOut__18TSerialChipVoyagerFPUc") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D8964: TSerialChipVoyager::ReadNextByteWithTimeOut(unsigned char *)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D89BC, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "WaitNextByteWithTimeOut__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D89BC: TSerialChipVoyager::WaitNextByteWithTimeOut(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D8A00, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "EnableRxDMA__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D8A00: TSerialChipVoyager::EnableRxDMA(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D8A24, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "DisableRxDMA__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D8A24: TSerialChipVoyager::DisableRxDMA(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D8A48, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "TxDMAEnable__18TSerialChipVoyagerFi") {
	KUInt32 r1 = ioCPU->GetRegister(1);
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D8A48: TSerialChipVoyager::TxDMAEnable(%d)", (unsigned)r1);
	return ioUnit;
}

T_ROM_INJECTION(0x001D8A84, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "StartSendDMAPacket__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D8A84: TSerialChipVoyager::StartSendDMAPacket(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D8BB8, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "ReceivePacket__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D8BB8: TSerialChipVoyager::ReceivePacket(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D8D84, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "DCDInterrupt__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D8D84: TSerialChipVoyager::DCDInterrupt(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D8D90, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "New__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D8D90: TSerialChipVoyager::New(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D8E10, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "SetModemDCDIntEnable__18TSerialChipVoyagerFUc") {
	KUInt32 r1 = ioCPU->GetRegister(1);
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D8E10: TSerialChipVoyager::SetModemDCDIntEnable(%d)", (unsigned)r1);
	return ioUnit;
}

T_ROM_INJECTION(0x001D8E48, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "SerialInterrupt__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D8E48: TSerialChipVoyager::SerialInterrupt(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D8F8C, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "AsyncDMAOutInt__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D8F8C: TSerialChipVoyager::AsyncDMAOutInt(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D8FC4, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "AsyncDMAInInt__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D8FC4: TSerialChipVoyager::AsyncDMAInInt(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D9020, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "LocalTalkInterrupt__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D9020: TSerialChipVoyager::LocalTalkInterrupt(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D90EC, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "LocalTalkDMAOutInt__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D90EC: TSerialChipVoyager::LocalTalkDMAOutInt(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D916C, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "LTReceiveTimer__18TSerialChipVoyagerFUl") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D916C: TSerialChipVoyager::LTReceiveTimer(unsigned long)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D917C, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "LocalTalkDMAInInt__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D917C: TSerialChipVoyager::LocalTalkDMAInInt(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D91B0, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "StopRcvDataPacket__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D91B0: TSerialChipVoyager::StopRcvDataPacket(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D920C, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "Delete__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D920C: TSerialChipVoyager::Delete(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x001D9278, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "CardRemoved__18TSerialChipVoyagerFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D9278: TSerialChipVoyager::CardRemoved(void)");
	return ioUnit;
}

T_ROM_INJECTION(0x00384A00, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "ClassInfo__18TSerialChipVoyagerSFv") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x00384A00: static TSerialChipVoyager::ClassInfo(void)");
	return ioUnit;
}



T_ROM_INJECTION(0x001B975C, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "PutBytes__8TSerToolFP11CBufferList") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001B975C: TSerTool::PutBytes(CBufferList *)");
	return ioUnit;
}

T_ROM_INJECTION(0x001B9778, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "PutFramedBytes__8TSerToolFP11CBufferListUc") {
	K_LOG_TRACE(Einstein::Log::Serial, "0x001B9778: TSerTool::PutFramedBytes(CBufferList *, unsigned char)");
	return ioUnit;
}

T_ROM_INJECTION(0x001B9794, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "StartOutput__8TSerToolFP11CBufferList") {
	KUInt32 r1 = ioCPU->GetRegister(1);
	K_LOG_TRACE(Einstein::Log::Serial, "0x001B9794: TSerTool::StartOutput(CBufferList *0x%08X)", (unsigned int)r1);
	return ioUnit;
}




T_ROM_INJECTION(0x001D9304, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "StopRxDMA__16TSerialDMAEngineFv") {
	KUInt32 r0 = ioCPU->GetRegister(0);
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D9304: (0x%08X) TSerialDMAEngine::StopRxDMA(void)", (unsigned int)r0);
	return ioUnit;
}

T_ROM_INJECTION(0x001D9440, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "StartTxDMA__16TSerialDMAEngineFv") {
	KUInt32 r0 = ioCPU->GetRegister(0);
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D9440: (0x%08X) TSerialDMAEngine::StartTxDMA(void)", (unsigned int)r0);
	return ioUnit;
}

T_ROM_INJECTION(0x001D94D0, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "StartTxDMA__16TSerialDMAEngineFv") {
#if 0
	TEmulator *emu = ioCPU->GetEmulator();
	TDMAManager *dma = emu->GetDMAManager();
	TMemory *mem = ioCPU->GetMemory();
	KUInt32 bufferStart = dma->ReadChannel1Register(1, 0);
	KUInt32 dataStart = dma->ReadChannel1Register(1, 1);
	KUInt32 dataSize = dma->ReadChannel1Register(1, 4);
	KUInt32 bytesToEndOfBuffer = dma->ReadChannel1Register(1, 5);
	K_LOG_TRACE(Einstein::Log::Serial, "Sending %d bytes:", (unsigned)dataSize);
	for (int i=0;;++i) {
		KUInt8 data;
		if (dataSize==0) break;
		mem->ReadBP(dataStart, data);
		K_LOG_TRACE(Einstein::Log::Serial, "  0x%08X (%.3d): 0x%02X", dataStart, i, data);
		dataSize--;
		dataStart++;
		bytesToEndOfBuffer--;
		if (bytesToEndOfBuffer==0)
			dataStart = bufferStart;
	}
#endif
	return ioUnit;
}

T_ROM_INJECTION(0x001D94D4, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "StopTxDMA__16TSerialDMAEngineFUc") {
	KUInt32 r0 = ioCPU->GetRegister(0);
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D94D4: (0x%08X) TSerialDMAEngine::StopTxDMA(unsigned char)", (unsigned int)r0);
	return ioUnit;
}

T_ROM_INJECTION(0x001D9550, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "DMAInterrupt__16TSerialDMAEngineFv") {
	KUInt32 r0 = ioCPU->GetRegister(0);
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D9550: (0x%08X) TSerialDMAEngine::DMAInterrupt(void)", (unsigned int)r0);
	return ioUnit;
}

T_ROM_INJECTION(0x001D9594, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "Init__16TSerialDMAEngineFP21TDMAChannelDiscriptorPvUc") {
	KUInt32 r0 = ioCPU->GetRegister(0);
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D9594: (0x%08X) TSerialDMAEngine::Init(TDMAChannelDiscriptor *, void *, unsig", (unsigned int)r0);
	return ioUnit;
}

T_ROM_INJECTION(0x001D966C, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "BindToBuffer__16TSerialDMAEngineFP10TCircleBufUc") {
	KUInt32 r0 = ioCPU->GetRegister(0);
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D966C: (0x%08X) TSerialDMAEngine::BindToBuffer(TCircleBuf *, unsigned char)", (unsigned int)r0);
	return ioUnit;
}

T_ROM_INJECTION(0x001D96F8, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "ConfigureInterrupts__16TSerialDMAEngineFUlPFPv_l") {
	KUInt32 r0 = ioCPU->GetRegister(0);
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D96F8: (0x%08X) TSerialDMAEngine::ConfigureInterrupts(unsigned long, long (*)(void *))", (unsigned int)r0);
	return ioUnit;
}

T_ROM_INJECTION(0x001D970C, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "PauseDMA__16TSerialDMAEngineFUc") {
	KUInt32 r0 = ioCPU->GetRegister(0);
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D970C: (0x%08X) TSerialDMAEngine::PauseDMA(unsigned char)", (unsigned int)r0);
	return ioUnit;
}

T_ROM_INJECTION(0x001D972C, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "ShareEngine__16TSerialDMAEngineFPv") {
	KUInt32 r0 = ioCPU->GetRegister(0);
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D972C: (0x%08X) TSerialDMAEngine::ShareEngine(void *)", (unsigned int)r0);
	return ioUnit;
}

T_ROM_INJECTION(0x001D9734, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "StartIn__16TSerialDMAEngineFv") {
	KUInt32 r0 = ioCPU->GetRegister(0);
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D9734: (0x%08X) TSerialDMAEngine::StartIn(void)", (unsigned int)r0);
	return ioUnit;
}

T_ROM_INJECTION(0x001D97E0, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "StopIn__16TSerialDMAEngineFi") {
	KUInt32 r0 = ioCPU->GetRegister(0);
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D97E0: (0x%08X) TSerialDMAEngine::StopIn(int)", (unsigned int)r0);
	return ioUnit;
}

T_ROM_INJECTION(0x001D987C, kROMPatchVoid, kROMPatchVoid, kROMPatchVoid, "StartRxDMA__16TSerialDMAEngineFUl") {
	KUInt32 r0 = ioCPU->GetRegister(0);
	K_LOG_TRACE(Einstein::Log::Serial, "0x001D987C: (0x%08X) TSerialDMAEngine::StartRxDMA(unsigned long)", (unsigned int)r0);
	return ioUnit;
}

#endif

// ================================================================== //
// You never finish a program, you just stop working on it.           //
//  - Anonymous                                                       //
// ================================================================== //
