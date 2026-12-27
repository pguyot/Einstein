// ==============================
// File:			TJITGenericROMPatch.h
// Project:			Einstein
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

#ifndef _TJITGENERICROMPATCH_H
#define _TJITGENERICROMPATCH_H

#include <K/Defines/KDefinitions.h>
#include "Emulator/JIT/JIT.h"
#include "Emulator/Log/KPrintf.h"

typedef void (*AnyFunctionPtr)();

class TJITGenericPatchObject;

// number of ROM IDs that the patch system supports
// see: TROMImage::kUnknownROM etc.
const int kROMPatchNumIDs = 4;

// if a patch does not exist for a specific platform, mark it void
const KUInt32 kROMPatchVoid = ~0;

/**
 \brief Manage all code patches.

 This class is completely static and does not need to be instatiated anywhere.
 It keeps track of all patches as they are created, and applies them after the
 ROM is initialized.
 */
class TJITGenericPatchManager
{

private:
	static TJITGenericPatchObject** mPatchList;
	static KUInt32 mPatchListTop, mPatchListSize;

public:
	/// Get number of patches
	static KUInt32
	GetNumPatches()
	{
		return mPatchListTop;
	}

	/// Add a new patch to the patch list.
	static KUInt32 Add(TJITGenericPatchObject* patch);

	/// Loop through all patched and actually apply them.
	static void DoPatchROM(KUInt32* inROMPtr, KSInt32 inROMId);

	/// Get patch at a given index.
	static TJITGenericPatchObject* GetPatchAt(KUInt32 ix);

	/// Count NewtonScript seconds from 1993, as the original ROM does, and not
	/// from 2024. Needed to run the clock at a date before 2007. Call this when
	/// the emulator was created, but before it runs: state files check the ROM
	/// by the checksum it had then.
	static void UseOriginalTimeBase(KUInt32* inROMPtr, KSInt32 inROMId);
};

/**
 \brief This abstract class is the base implementation for all types of patches.

 New types of patches can be based on this class or any of the derived classes.
 The only method that must be overridden is `Apply(KUInt32 *ROM)`, which
 replaces one instruction word in ROM with another instruction.
 */
class TJITGenericPatchObject
{
private:
	KUInt32 mIndex;
	KUInt32 mAddress[kROMPatchNumIDs];
	KUInt32 mOriginalInstruction;
	const char* mName;

	/// Add this patch to the patch manager and return the new index.
	KUInt32
	AddToManager()
	{
		return TJITGenericPatchManager::Add(this);
	}

protected:
	// Instruction format for SWI. NewtonOS uses SWIs 0 to 34.
	// The patch manager uses SWIs with bit 23 (P) set.
	// Bit 22 indicates if the patch is applied before (native code injection,
	// I=1) or instead (native code call, I=0) of an instruction.
	// -Cond-- 1  1  1  1   P  N -----------ignored by processor------------------ Software Interrupt
	static const KUInt32 kPatchMask = 0xFF800000;
	static const KUInt32 kNativeMask = 0xFFC00000;
	static const KUInt32 kSWIIndexMask = 0x003FFFFF;
	static const KUInt32 kSWI = 0xEF000000;
	static const KUInt32 kSWIPatch = 0xEF800000;
	static const KUInt32 kSWINativeCall = 0xEF800000;
	static const KUInt32 kSWINativeInjection = 0xEFC00000;

	/// Remember the priginal instruction at this address before the patch was applied.
	void
	SetOrigialInstruction(KUInt32 instr)
	{
		mOriginalInstruction = instr;
	}

	/// Return the offset of the instruction into the ROM word array.
	KUInt32 GetOffsetInROM(KSInt32 inROMId);

	/// Return the index into the manager
	KUInt32
	GetIndex()
	{
		return mIndex;
	}

public:
	/// Create and add a new patch
	TJITGenericPatchObject(KUInt32 inAddr0, KUInt32 inAddr1, KUInt32 inAddr2, KUInt32 inAddr3,
		const char* name = 0L);

	/// Destructor
	virtual ~TJITGenericPatchObject();

	/// Patch the ROM word
	virtual void Apply(KUInt32* ROM, KSInt32 inROMId) = 0;

	/// Call the patch code
	virtual JITUnit*
	Call(JITUnit* ioUnit, TARMProcessor* ioCPU)
	{
		(void) ioUnit;
		(void) ioCPU;
		return 0;
	}

	/// Return the name of this patch.
	const char*
	GetName()
	{
		return mName;
	}

	/// Return the data word at the patch address before the patch was applied.
	KUInt32
	GetOriginalInstruction()
	{
		return mOriginalInstruction;
	}

	// return 1 if the instruction is a patch
	static inline KUInt8
	IsPatch(KUInt32 instr)
	{
		return (instr & kPatchMask) == kSWIPatch;
	}

	// return 1 if the instruction is a native injection
	static inline KUInt8
	IsNativeInjection(KUInt32 inInstruction)
	{
		return (inInstruction & kNativeMask) == kSWINativeInjection;
	}

	// return 1 if the instruction is a native call
	static inline KUInt8
	IsNativeCall(KUInt32 inInstruction)
	{
		return (inInstruction & kNativeMask) == kSWINativeCall;
	}

	/// Return the index into the manager
	static KUInt32
	GetIndex(KUInt32 inInstruction)
	{
		return (inInstruction & kSWIIndexMask);
	}
};

/**
 \brief This patch replaces one instruction in ROM with another instruction.

 This is the simpelest form of a patch. It replaces one word in ROM with a
 new word. The JIT system will interprete the new instruction instead of
 the original. No further action is taken.
 */
class TJITGenericPatch : public TJITGenericPatchObject
{
private:
	KUInt32 mNewInstruction;

protected:
	/// Return the new instruction that replaces the original one.
	KUInt32
	GetNewInstruction()
	{
		return mNewInstruction;
	}

public:
	/// Create and add a new patch
	TJITGenericPatch(KUInt32 inAddr0, KUInt32 inAddr1, KUInt32 inAddr2, KUInt32 inAddr3,
		KUInt32 value, const char* name = 0L);

	/// Patch the ROM word
	void Apply(KUInt32* ROM, KSInt32 inROMId) override;

	/// Put the original word back
	void Revert(KUInt32* ROM, KSInt32 inROMId);
};

/**
 \brief Find and replace words in an area of the ROM.
 */
class TJITGenericPatchFindAndReplace : public TJITGenericPatch
{
private:
	KUInt32* mKey;
	KUInt32* mReplacement;

public:
	/// Create and add a new patch
	TJITGenericPatchFindAndReplace(KUInt32 inAddr0, KUInt32 inAddr1, KUInt32 inAddr2, KUInt32 inAddr3,
		KUInt32* key, KUInt32* replacement,
		const char* name = 0L);

	/// Patch the ROM
	void Apply(KUInt32* ROM, KSInt32 inROMId) override;
};

/**
 \brief This patch type is used to call a JIT stub \b instead of an instruction.

 Use this patch type to replace the ARM instruction at the give address in ROM
 with a call to native code. The native code has full access to the entire
 emulator including CPU and Memory.

 - `Apply()` patches the current instruction with an SWI instruction, indexing
   this patch in the manager. Bit 23 is set to indicate a patch, bit 22 is
   clear to indicate a native call, not an injection (kSWINativeCall)
 - in the JIT translation phase, the instruction is transcoded into a JITUnit
   calling `CallPatchNative`, followed by a JITUnit containing the index
 - `Call()` is called when running JITUnits later in the emulation

 \see JITInstructionProto(CallPatchNative)
 \see Translate_SWIAndCoproc
 \see Translate_PatchNativeCall
 */
class TJITGenericPatchNativeCall : public TJITGenericPatchObject
{
private:
	JITFuncPtr mStub;

protected:
	/// Return the JIT Stub address for this patch.
	JITFuncPtr
	GetStub()
	{
		return mStub;
	}

public:
	/// Create and add a call to a JIT instruction
	TJITGenericPatchNativeCall(KUInt32 inAddr0, KUInt32 inAddr1, KUInt32 inAddr2, KUInt32 inAddr3,
		JITFuncPtr stub, const char* name) :
			TJITGenericPatchObject(inAddr0, inAddr1, inAddr2, inAddr3, name),
			mStub(stub) { }

	/// Patch the ROM word
	void Apply(KUInt32* ROM, KSInt32 inROMId) override;

	/// Call the patch code
	JITUnit* Call(JITUnit* ioUnit, TARMProcessor* ioCPU) override;
};

/**
 \brief This Macro makes it easy to replace code anywhere in ROM.

 The original ARM command at the given address is replaced with a call into
 native code. The 'C' code can immediately follow the Macro. The function must
 end in `return ioUnit;` if the next instruction is to be executed, or in
 `return 0L;` if the PC changed and execution shall continue elsewhere.
 Two parameters are available to the function: 'JITUnit* ioUnit' and
 'TARMProcessor* ioCPU'.

 The sample code replaces this sequence that returns
 error code -36018, "Unsupported primitive":

 \code
 // mvn     r0, #177                        @ 0x00025158
 // sub     r0, r0, #35840
 // mov     pc, lr

 T_ROM_PATCH(
	 0x00000010, 0x00000010, 0x00000010, 0x00000010,
	 "TADSPEndpoint::RemoveFromAppWorld(void)")
 {
	 ioCPU->SetRegister(0, -36018);
	 ioCPU->SetRegister(15, ioCPU->GetRegister(14));
	 return 0L;
 }
 \endcode

 \param inAddr0 this is the address in the MP2100US ROM that we want to patch, must
		be word-aligned
 \param inAddr1 this is the address in the MP2100DE ROM or kROMPatchVoid
 \param inAddr2 this is the address in the eMate300 ROM or kROMPatchVoid
 \param inAddr3 this is the address in the Watson ROM or kROMPatchVoid
 \param name naming the patch makes debugging easier

 */
#define T_ROM_PATCH(inAddr0, inAddr1, inAddr2, inAddr3, name)                                         \
	extern JITInstructionProto(patch_##inAddr0);                                                      \
	TJITGenericPatchNativeCall i##inAddr0(inAddr0, inAddr1, inAddr2, inAddr3, patch_##inAddr0, name); \
	JITInstructionProto(patch_##inAddr0)

/**
 \brief This patch type is used to call a JIT stub \b before another instruction.

 An Injection is different to a Patch. It will call native code, but then
 return and execute the original code.

 Use this patch type to insert a native call just before the ARM instruction at
 the give address in ROM. The native code has full access to the entire
 emulator including CPU and Memory.

 - `Apply()` patches the current instruction with an SWI instruction, indexing
   this patch in the manager. Bit 23 is set to indicate a patch, bit 22 is
   also set to indicate an injection (kSWINativeInjection)
 - before any JIT translation, the instruction is transcoded into a JITUnit
   calling `CallPatchNative`, followed by a JITUnit containing the index. The
   translation then continuse with the original instruction at this address.
 - `Call()` is called when running JITUnits later in the emulation

 \see JITInstructionProto(CallPatchNative)
 \see Translate_SWIAndCoproc
 \see Translate_PatchNativeCall
 */
class TJITGenericPatchNativeInjection : public TJITGenericPatchNativeCall
{

public:
	/// Create and add a call to a JIT instruction as an injection
	TJITGenericPatchNativeInjection(KUInt32 inAddr0, KUInt32 inAddr1, KUInt32 inAddr2, KUInt32 inAddr3,
		JITFuncPtr stub, const char* name) :
			TJITGenericPatchNativeCall(inAddr0, inAddr1, inAddr2, inAddr3, stub, name) { }

	/// Patch the ROM word
	void Apply(KUInt32* ROM, KSInt32 inROMId) override;
};

/**
 \brief This Macro makes it easy to insert native code anywhere in ROM.

 The original ARM instruction at the given address is executed after the injected
 code returns. The 'C' code can immediatly follow the Macro. The function must end
 in `return ioUnit;`. Two prameters are available to the function:
 'JITUnit* ioUnit' and 'TARMProcessor* ioCPU'.

 The sample code outputs a message for each Data Abort interrupt and then
 continues execution of the ROM code.

 \code
 T_ROM_INJECTION(
	 0x00000010, 0x00000010, 0x00000010, 0x00000010,
	 "Data Abort")
 {
	 K_LOG_WARN(Einstein::Log::ROM, "DATA ABORT called from 0x%08X", (unsigned int) (ioCPU->mR14abt_Bkup - 8));
	 return ioUnit;
 }
 \endcode

 \param inAddr0 this is the address in the MP2100US ROM that we want to patch, must
		be word-aligned
 \param inAddr1 this is the address in the MP2100DE ROM or kROMPatchVoid
 \param inAddr2 this is the address in the eMate300 ROM or kROMPatchVoid
 \param inAddr3 this is the address in the Watson ROM or kROMPatchVoid
 \param name naming the patch makes debugging easier
 */
#define T_ROM_INJECTION(inAddr0, inAddr1, inAddr2, inAddr3, name)                                          \
	extern JITInstructionProto(patch_##inAddr0);                                                           \
	TJITGenericPatchNativeInjection i##inAddr0(inAddr0, inAddr1, inAddr2, inAddr3, patch_##inAddr0, name); \
	JITInstructionProto(patch_##inAddr0)

#endif
