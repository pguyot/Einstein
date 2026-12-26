// ==============================
// File:			TInterruptManager.h
// Project:			Einstein
//
// Copyright 2003-2007 by Paul Guyot (pguyot@kallisys.net).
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

#ifndef _TINTERRUPTMANAGER_H
#define _TINTERRUPTMANAGER_H

#include <K/Defines/KDefinitions.h>

// ANSI C & POSIX
#include <stdio.h>

// C++ std lib
#include <atomic>

// K
#include <K/Threads/TCondVar.h>

class TARMProcessor;
class TLog;
class TThread;
class TMutex;
class TStream;

///
/// Class for the interrupt manager.
/// The interrupt manager is a thread that waits most of the time for the next
/// interrupt to happen. It is also woken up when the timer variables change
/// (either some timers are enabled/disabled or the values changed).
/// The interrupt manager also handles interrupts raised by other bits of the
/// emulator.
///
/// \author Paul Guyot <pguyot@kallisys.net>
/// \version $Revision: 147 $
///
/// \test	aucun test défini.
///
class TInterruptManager
{
public:
	/*
	 Interrupt controller registers, as used by the MP2x00 ROM
	 (EnableInterrupt, DisableInterrupt, ClearInterrupt at ROM 0x000E5768..,
	 DispatchIRQInterrupt/DispatchFIQInterrupt at 0x000E5BA0.., FIQHandler at
	 0x0038D7A0, _EnterFIQAtomicFast at 0x00392B90). All registers use the
	 interrupt bits below.

	 0x0F183000  r   Pending interrupts (GetIntRaised).
	 0x0F183400  r/w Interrupt mask (mIntCtrlReg). The dispatchers handle
					 pending & mask (& FIQ mask for FIQ, & ~FIQ mask for IRQ).
					 The OS rewrites it on every atomic section: 0x0C400000
					 while inside, gIntMaskShadowReg | 0x0C400000 when done.
	 0x0F183800  w   Interrupt clear, write 1 to clear (ClearInterrupts). The
					 dispatchers clear an interrupt before calling its handler.
	 0x0F183C00  r/w FIQ mask, set bits are dispatched as FIQ (mFIQMask).
	 0x0F184000  r/w EnableInterrupt sets the bit if the enable flags contain
					 0x001, DisableInterrupt clears it. Purpose unknown.
	 0x0F184400  r/w Same for enable flag 0x002, cleared by DisableInterrupt.
	 0x0F184800  r/w Wake-up mask. Same for enable flag 0x400, not cleared by
					 DisableInterrupt. PCMCIA and GPIO use flags 0x401. While
					 sleeping, SaveCPUStateAndStopSystem uses it as interrupt
					 mask, and PowerOnSystem uses 0x0F183000 & 0x0F184800 to
					 find what woke up the Newton.
	 0x0F184C00  r   Current level of the interrupt inputs, not latched.
					 FIQHandler checks the reset switch (0x00400000) here.

	 Enabling an interrupt also sets its bit in gIntMaskShadowReg, so it ends
	 up in 0x0F183400 after the next atomic section.
	 DisableAllInterrupts writes 0x0C400000 to 0x0F184000, 0x0F183C00 and
	 0x0F183400, 0x0C000000 to 0x0F184400, and 0x00400000 to 0x0F184800.

	 GPIO interrupt registers (TGPIOInterface, ROM 0x0026BD18..), one bit per
	 GPIO line. kGPIOIntMask is raised if any enabled GPIO interrupt is pending.

	 0x0F18C000  r   Pending GPIO interrupts (mGPIORaised).
	 0x0F18C400  r/w GPIO interrupt enable (mGPIOCtrlReg).
	 0x0F18C800  w   GPIO interrupt clear, write 1 to clear (ClearGPIO).
	 0x0F18CC00  r/w Interrupt flag 0x01, probably rising edge.
	 0x0F18D000  r/w Interrupt flag 0x02, probably falling edge.
	 0x0F18D400  r   GPIO input data.
	 0x0F18D800  r/w Interrupt flag 0x08, wake up (PowerOnSystem clears all GPIO
					 interrupts not set here after waking up).
	 0x0F18DC00  r/w Pullups, 0x0F18E000 polarity, 0x0F18E800 direction,
	 0x0F18EC00  r/w output data.

	 GPIO lines used by Einstein: 0 power switch (also used for platform
	 events), 1 AC adapter, 2 and 3 PCMCIA card lock for sockets 0 and 1.
	 */

	///
	/// Constants for the interrupts.
	///
	/// DMA channel interrupts are 0x80 << channel, as set up by
	/// TDMAManager::RequestAssignment in the ROM (see TDMAManager.h).
	/// Other bits used by the ROM: 0x00020000 (TGeoPortDebugLink),
	/// 0x00200000 ('mdem' serial port DCD).
	///
	enum {
		kRTCAlarmIntMask = 0x00000004, // Alarm register (0x0F181400) matched
		kTimer0IntMask = 0x00000008, // FIQ timer (TFIQTimer), match register 0
		kTimer1IntMask = 0x00000010, // Match register 1, probably the IRQ timer (TIRQTimer)
		kTimer2IntMask = 0x00000020, // TimerInterruptHandler, match register 2
		kTimer3IntMask = 0x00000040, // Scheduler (PreEmptiveTimerInterruptHandler), match register 3
		kDMAChannel0IntMask = 0x00000080, // DMA 0: Serial port 0 rcv
		kDMAChannel1IntMask = 0x00000100, // DMA 1: Serial port 0 tx
		kDMAChannel2IntMask = 0x00000200, // DMA 2: IR rcv/tx
		kDMAChannel3IntMask = 0x00000400, ///< DMA 3: Sound input (or IR tx)
		kDMAChannel4IntMask = 0x00000800, // DMA 4: Tablet ADC samples (TADC)
		kDMAChannel5IntMask = 0x00001000, ///< DMA 5: Sound output
		kDMAChannel6IntMask = 0x00002000, // DMA 6: Modem (3) rcv
		kDMAChannel7IntMask = 0x00004000, // DMA 7: Modem (3) tx
		kKeynesIntMask = 0x00008000, // BIO Interface (Keynes), registered by TBIOInterface
		kPCMCIA0IntMask = 0x00010000, // PCMCIA interrupts promoted to FIQ, all sockets (see TPCMCIAController.h)
		kGPIOIntMask = 0x01000000, // GPIO interface (TGPIOInterface), see the GPIO registers above
		kPCMCIA1IntMask = 0x02000000, // PCMCIA interrupts not promoted to FIQ, all sockets
		kTabletIntMask = 0x10000000, // Tablet (TResistiveTablet)
		kPlatformIntMask = 0x08000000, // Not used: Einstein raises platform events on GPIO 0. In the ROM, FIQHandler resets the Newton if 0x04000000 or 0x08000000 is pending.
		kPowerOffMask = 0x0C400000 // Always enabled: reset switch (0x00400000), 0x04000000 and 0x08000000.
								   // _EnterFIQAtomicFast and DisableAllInterrupts write this to 0x0F183400.
		// IC3 power off mask: 0x00408000
		// 00400000 -> reset switch (FIQ)
		// 00008000 -> BIOInterface (IRQ)
	};

	enum {
		kEpochInNewtonBase = 2082844800 ///< Number of seconds between
										///< 1/1/1970 and 1/1/1904.
	};

	///
	/// Constructor from the processor.
	/// Initializes the timer to 0.
	/// The timer is suspended (resume it with ResumeTimer).
	///
	/// \param inLog				interface for logging.
	/// \param inProcessor	reference to the processor.
	///
	TInterruptManager(TARMProcessor* inProcessor);

	///
	/// Constructor from the processor and a given timer.
	/// The timer is suspended (resume it with ResumeTimer).
	///
	/// \param inLog				interface for logging.
	/// \param inProcessor	reference to the processor.
	/// \param inTimer		initial value of the timer.
	///
	TInterruptManager(
		TARMProcessor* inProcessor,
		KUInt32 inTimer);

	///
	/// Destructor.
	///
	~TInterruptManager(void);

	///
	/// Get the current value of the timer.
	///
	KUInt32 GetTimer(void) const;

	///
	/// Accessor on the frozen timer (for the debugger)
	///
	/// \return the value of the timer.
	///
	KUInt32
	GetFrozenTimer(void) const
	{
		return mTimer;
	}

	///
	/// Suspend the timer (i.e. the emulator time).
	///
	void SuspendTimer(void);

	///
	/// Resume the timer (i.e. the emulator time).
	///
	void ResumeTimer(void);

	///
	/// Wait until next interrupt.
	/// This method allows the emulator thread to pause until an interrupt
	/// occurs, something that happens frequently with NewtonOS to save the
	/// battery.
	///
	/// \param inMaskIRQ	don't wake up if the interrupt is an IRQ.
	/// \param inMaskFIQ	don't wake up if the interrupt is a FIQ.
	///
	void WaitUntilInterrupt(bool inMaskIRQ, bool inMaskFIQ);

	///
	/// Wake the emulator, if it's waiting in the loop.
	///
	void
	WakeEmulatorThread(void)
	{
		mEmulatorCondVar->Signal();
	}

	///
	/// Accessor on the match registers.
	/// The value is what the OS stored.
	///
	/// \param inMatchReg	index of the match register to get.
	/// \return the value of the match register.
	///
	KUInt32
	GetTimerMatchRegister(KUInt32 inMatchReg) const
	{
		return mMatchRegisters[inMatchReg];
	}

	///
	/// Selector on the match registers.
	///
	/// \param inMatchReg	index of the match register to change.
	/// \param inValue		value to set.
	///
	void SetTimerMatchRegister(KUInt32 inMatchReg, KUInt32 inValue);

	///
	/// Accessor on the alarm register.
	///
	/// \return the value of the alarm register.
	///
	KUInt32
	GetAlarm(void) const
	{
		return mAlarmRegister;
	}

	///
	/// Selector on the alarm register.
	///
	/// \param inValue		new value for the alarm register.
	///
	void SetAlarm(KUInt32 inValue);

	///
	/// Accessor on the real time clock (calendar register).
	///
	/// \return the value of the calendar register.
	///
	KUInt32 GetRealTimeClock(void) const;

	///
	/// Host local time in seconds since 1/1/1904, the time base of the
	/// Newton clock. The patched RealClockSeconds() returns it, so NewtonOS
	/// shows the host's time.
	///
	/// \return the current host local time in Newton's base.
	///
	static KUInt32 GetHostLocalTime(void);

	///
	/// Host time in UTC, in seconds since 1/1/1904. The RTC counts UTC, as on
	/// a real Newton: NewtonOS adds GMTOffset() and DaylightSavingsOffset()
	/// to get the local time, and subtracts them from an alarm's local time
	/// (SetSysAlarm).
	///
	static KUInt32 GetHostUTCTime(void);

	///
	/// Run the Newton's clock this many seconds off the host's (for testing
	/// software with an expiry date). Call before the machine boots or a
	/// state is restored.
	///
	static void SetHostClockShift(long inSeconds);

	///
	/// The host's time zone in seconds east of UTC: the standard offset and
	/// the daylight saving offset in effect now. The patched GMTOffset() and
	/// DaylightSavingsOffset() return them instead of the Newton's home city,
	/// so all of NewtonOS's time conversions agree with the host.
	///
	static void GetHostTimeZone(KSInt32& outGMTOffset, KSInt32& outDSTOffset);

	///
	/// Selector on the real time clock.
	///
	/// \param inValue		new value for the calendar register.
	///
	void SetRealTimeClock(KUInt32 inValue);

	///
	/// Raise an interrupt.
	///
	/// \param inIntMask	mask of the interrupt to raise.
	///
	void RaiseInterrupt(KUInt32 inIntMask);

	///
	/// Accessor on the interrupts that were raised (0x0F183000).
	///
	/// \return a mask of the interrupts that were raised.
	///
	KUInt32
	GetIntRaised(void) const
	{
		return mIntRaised;
	}

	///
	/// Accessor on the interrupt mask register (0x0F183400).
	///
	/// \return the interrupt mask register.
	///
	KUInt32
	GetIntCtrlReg(void) const
	{
		return mIntCtrlReg;
	}

	///
	/// Selector on the interrupt mask register (0x0F183400).
	/// Only interrupts set here are passed on to the CPU.
	///
	/// \param inValue	new value for the interrupt mask register.
	///
	void SetIntCtrlReg(KUInt32 inValue);

	///
	/// Accessor on the interrupt control register at 0x0F184000.
	///
	/// \return the interrupt control register at 0x0F184000.
	///
	KUInt32
	GetIntEDReg1(void) const
	{
		return mIntEDReg1;
	}

	///
	/// Selector on the interrupt control register at 0x0F184000.
	///
	/// \param inValue	new value for the interrupt control register.
	///
	void SetIntEDReg1(KUInt32 inValue);

	///
	/// Accessor on the interrupt control register at 0x0F184400.
	///
	/// \return the interrupt control register at 0x0F184400.
	///
	KUInt32
	GetIntEDReg2(void) const
	{
		return mIntEDReg2;
	}

	///
	/// Selector on the interrupt control register at 0x0F184400.
	///
	/// \param inValue	new value for the interrupt control register.
	///
	void SetIntEDReg2(KUInt32 inValue);

	///
	/// Accessor on the interrupt control register at 0x0F184800.
	///
	/// \return the interrupt control register at 0x0F184800.
	///
	KUInt32
	GetIntEDReg3(void) const
	{
		return mIntEDReg3;
	}

	///
	/// Selector on the interrupt control register at 0x0F184800.
	///
	/// \param inValue	new value for the interrupt control register.
	///
	void SetIntEDReg3(KUInt32 inValue);

	///
	/// Accessor on the FIQ mask (0x0F183C00).
	///
	/// \return a mask with the interrupts that should be FIQ.
	///
	KUInt32
	GetFIQMask(void) const
	{
		return mFIQMask;
	}

	///
	/// Selector on the FIQ mask (0x0F183C00).
	///
	/// \param inMask	new mask with the interrupts that should be FIQ.
	///
	void
	SetFIQMask(KUInt32 inValue)
	{
		mFIQMask = inValue;
	}

	///
	/// Clear interrupts (write to 0x0F183800).
	///
	/// \param inMask		mask of the interrupts to clear.
	///
	void ClearInterrupts(KUInt32 inMask);

	///
	/// Raise a GPIO interrupt.
	/// Also raises kGPIOIntMask if the GPIO interrupt is enabled.
	///
	/// \param inIntMask	mask of the GPIO line(s) to raise.
	///
	void RaiseGPIO(KUInt32 inIntMask);

	///
	/// Accessor on the GPIO interrupts that were raised (0x0F18C000).
	///
	/// \return a mask of the GPIO interrupts that were raised.
	///
	KUInt32
	GetGPIORaised(void) const
	{
		return mGPIORaised;
	}

	///
	/// Accessor on the GPIO interrupt enable register (0x0F18C400).
	///
	/// \return the GPIO interrupt enable register.
	///
	KUInt32
	GetGPIOCtrlReg(void) const
	{
		return mGPIOCtrlReg;
	}

	///
	/// Selector on the GPIO interrupt enable register (0x0F18C400).
	///
	/// \param inValue	new value for the GPIO interrupt enable register.
	///
	void SetGPIOCtrlReg(KUInt32 inValue);

	///
	/// Clear a GPIO interrupt (write to 0x0F18C800).
	///
	/// \param inIntMask	mask of the GPIO interrupts to clear.
	///
	void ClearGPIO(KUInt32 inIntMask);

	///
	/// Save or restore the state to or from a stream.
	///
	void TransferState(TStream* inStream);

	///
	/// Thread loop entry point.
	///
	void Run(void);

private:
	///
	/// Constructeur par copie volontairement indisponible.
	///
	/// \param inCopy		objet à copier
	///
	TInterruptManager(const TInterruptManager& inCopy) = delete;

	///
	/// Opérateur d'assignation volontairement indisponible.
	///
	/// \param inCopy		objet à copier
	///
	TInterruptManager& operator=(const TInterruptManager& inCopy) = delete;

	///
	/// Performs initialization (create thread & condition variable).
	///
	void Init(void);

	///
	/// Fire and find next interrupts.
	///
	/// \return \c true if there is any next interrupt.
	///
	bool FireTimersAndFindNext(
		KUInt32 inTicks,
		KUInt32 inNewTicks,
		KUInt32* outNextMatch);

	///
	/// Determine the next timer considering the current time.
	///
	/// \param inNow				current time.
	/// \param inTimerA				first timer.
	/// \param inTimerB				second timer.
	/// \return the first timer, A or B, coming just after now.
	///
	static inline KUInt32 GetNextTimer(
		KUInt32 inNow,
		KUInt32 inTimerA,
		KUInt32 inTimerB);

	/// \name Platform threading primitives

	///
	/// Wait for some ticks on the condition variable.
	///
	/// \param inTicks	number of ticks to sleep.
	///
	void TicksWaitOnCondVar(KUInt32 inTicks);

	///
	/// Accessor on the time in ticks.
	///
	/// \return the time (any base) in ticks.
	///
	static KUInt32 GetTimeInTicks(void);

	/// \name Variables

	/// Interface for logging.

	/// Reference to the processor.
	TARMProcessor* mProcessor { nullptr };

	/// Whether the timer is running.
	std::atomic<bool> mRunning { false };

	/// Whether the object is being destroyed.
	std::atomic<bool> mExiting { false };

	/// Whether some thread is waiting in WaitUntilInterrupt.
	std::atomic<bool> mWaiting { false };

	/// Whether the processor masks IRQ.
	KUInt32 mMaskIRQ { false };

	/// Whether the processor masks FIQ.
	KUInt32 mMaskFIQ { false };

	/// Interrupts that were raised (0x0F183000).
	KUInt32 mIntRaised { 0 };

	/// Interrupt mask (0x0F183400), only these interrupts reach the CPU.
	KUInt32 mIntCtrlReg { 0 };

	/// Mask for FIQ (0x0F183C00), set bits are FIQ, others IRQ.
	KUInt32 mFIQMask { 0 };

	/// Int. register at 0x0F184000, set for EnableInterrupt flag 0x001.
	/// Only stored, it does not affect the emulation.
	KUInt32 mIntEDReg1 { 0 };

	/// Int. register at 0x0F184400, set for EnableInterrupt flag 0x002.
	/// Only stored, it does not affect the emulation.
	KUInt32 mIntEDReg2 { 0 };

	/// Wake-up mask at 0x0F184800, set for EnableInterrupt flag 0x400.
	/// Only stored, it does not affect the emulation.
	KUInt32 mIntEDReg3 { 0 };

	/// GPIO ints that were raised (0x0F18C000).
	KUInt32 mGPIORaised { 0 };

	/// GPIO interrupt enable register (0x0F18C400)
	KUInt32 mGPIOCtrlReg { 0 };

	/// Delta with the RTC (seconds), newton = host UTC - delta.
	/// 0 unless NewtonOS writes the calendar register.
	KSInt32 mCalendarDelta { 0 };

	/// Alarm match register (seconds).
	KUInt32 mAlarmRegister { 0 };

	/// The RTC alarm interrupt fires once when the RTC reaches the alarm
	/// register. Writing a time in the future arms it; NewtonOS also writes
	/// times that have passed and handles those itself, as on the hardware,
	/// which only raises the interrupt when the counter reaches the register.
	/// Not saved: loading a state arms it, so an alarm that passed while
	/// Einstein was quit fires right away, as a sleeping Newton would have
	/// woken for it.
	bool mAlarmArmed { false };

	/// The timer thread checks the RTC against the armed alarm when
	/// mAlarmCheckTicks host ticks (at most a minute) have passed since
	/// mAlarmArmTicks, so it does not read the clock at every turn.
	KUInt32 mAlarmArmTicks { 0 };
	KUInt32 mAlarmCheckTicks { 0 };

	///
	/// Arm the RTC alarm if the register is after the RTC, or always if
	/// inEvenIfPassed. The caller holds mMutex.
	///
	void ArmAlarm(bool inEvenIfPassed);

	/// Delta with the timer (ticks), newton = host - delta.
	KUInt32 mTimerDelta { 0 };

	/// Saved value of the timer (host based).
	KUInt32 mTimer { 0 };

	/// Timer match registers (newton).
	KUInt32 mMatchRegisters[4] { 0, 0, 0, 0 };

	/// Condition variable (timer thread).
	TCondVar* mTimerCondVar { nullptr };

	/// Condition variable (emulator).
	TCondVar* mEmulatorCondVar { nullptr };

	/// Mutex of the thread.
	TMutex* mMutex { nullptr };

	/// The actual thread.
	TThread* mThread { nullptr };
};

#endif
// _TINTERRUPTMANAGER_H

// ============================================================================= //
// Welcome to UNIX!  Enjoy your session!  Have a great time!  Note the           //
// use of exclamation points!  They are a very effective method for              //
// demonstrating excitement, and can also spice up an otherwise plain-looking    //
// sentence!  However, there are drawbacks!  Too much unnecessary exclaiming     //
// can lead to a reduction in the effect that an exclamation point has on        //
// the reader!  For example, the sentence                                        //
//                                                                               //
//         Jane went to the store to buy bread                                   //
//                                                                               //
// should only be ended with an exclamation point if there is something          //
// sensational about her going to the store, for example, if Jane is a           //
// cocker spaniel or if Jane is on a diet that doesn't allow bread or if         //
// Jane doesn't exist for some reason!  See how easy it is?!  Proper control     //
// of exclamation points can add new meaning to your life!  Call now to receive  //
// my free pamphlet, "The Wonder and Mystery of the Exclamation Point!"!         //
// Enclose fifteen(!) dollars for postage and handling!  Operators are           //
// standing by!  (Which is pretty amazing, because they're all cocker spaniels!) //
// ============================================================================= //
