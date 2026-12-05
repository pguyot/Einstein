# Implementation Plan

## Scope

Phase 1 of the dependency-injection topic (prerequisite for dock-tcp-exception reactor synthesis). Covers Emulator/TEmulator.{h,cpp}, peripheral destructors (TNetworkManager, TFLPrinterManager, sound/serial audit), all 5 frontends (TFLApp, TCLIApp, TSDLApp, TCocoaAppController, iEinsteinViewController), and EinsteinTests. Out of scope for this plan: Phase 2 (TScreenManager/TInputManager split and state v6->v7 bump) and Phase 3 (TPCMCIACard slot ownership).

## Evidence


## Goal

### Objective

Transfer ownership of peripheral managers (TNetworkManager, TSoundManager, TPrinterManager) into TEmulator via std::unique_ptr, fix TEmulator member destruction order, and ensure peripheral destructors cleanly stop/join host threads and callbacks before emulated hardware is torn down.

### Success criteria

TEmulator owns mInterruptManager, mDMAManager, mPlatformManager, mNetworkManager, mSoundManager, and mPrinterManager via std::unique_ptr with guaranteed reverse member destruction order (peripherals + SerialPorts -> Platform/DMA/Interrupt -> Processor -> Memory); all 5 frontends transfer ownership at construction with no post-emulator deletes or leaks; peripheral destructors stop/join cleanly without deadlock or UAF; EinsteinTests, FLTK, Headless, SDL3, and macOS Xcode builds pass and clang-format is clean.

## Design

### Decisions

1. Transfer TNetworkManager, TSoundManager, and TPrinterManager ownership to TEmulator via std::unique_ptr constructor parameters; keep TScreenManager* raw until Phase 2.
2. Convert mInterruptManager, mDMAManager, and mPlatformManager to std::unique_ptr and remove manual deletes from ~TEmulator().
3. Enforce deterministic C++ reverse member destruction order in TEmulator: declare mMemory -> mProcessor -> mInterruptManager -> mDMAManager -> mPlatformManager before mNetworkManager, mSoundManager, mPrinterManager, and public TSerialPorts SerialPorts.
4. Move mPrinterManager->SetMemory(&mMemory) into TEmulator's constructor so frontends do not touch the moved-from printer manager.
5. Fix TFLPrinterManager::~TFLPrinterManager() to run AsyncDtor() directly instead of deadlocking on CallAsync() after Fl::run() exits, and fix TNetworkManager::~TNetworkManager() to stop/join mThread before freeing mSelectCondVar/mSelectMutex.

### Packages

Emulator/ (TEmulator.{h,cpp}), Emulator/Network/ (TNetworkManager.{h,cpp}), Emulator/Printer/ (TFLPrinterManager.cpp), app/FLTK/ (TFLApp.{h,cpp}), app/ (TCLIApp.{h,cpp}, TCocoaAppController.{h,mm}), app/SDL/ (TSDLApp.{h,cpp}), app/iEinstein/Classes/ (iEinsteinViewController.{h,mm}), _Tests_/ (unit tests)

### Functions

TEmulator::TEmulator(...std::unique_ptr<TSoundManager>, TScreenManager*, std::unique_ptr<TNetworkManager>, KUInt32, std::unique_ptr<TPrinterManager>), TEmulator::~TEmulator(), TEmulator::Get{Interrupt,DMA,Platform,Network,Sound,Printer}Manager(), TNetworkManager::~TNetworkManager(), TNetworkManager::Run(), TFLPrinterManager::~TFLPrinterManager(), and frontend startup/teardown methods in TFLApp, TCLIApp, TSDLApp, TCocoaAppController, iEinsteinViewController.

### Structures

TEmulator member layout (private core hardware members first, followed by std::unique_ptr peripheral managers and a trailing public section for TSerialPorts SerialPorts so SerialPorts is destroyed while core hardware is still alive).

## Steps

### [ ] Harden peripheral destructors for safe teardown

#### Precondition

Current master (33aacb49). TFLPrinterManager::~TFLPrinterManager() calls CallAsync(AsyncDtorCB) which deadlocks if destroyed on the UI thread after Fl::run() exits (previously hidden because TFLApp leaked printerManager). TNetworkManager::~TNetworkManager() deletes mSelectMutex before mThread exits its infinite Run() loop.

#### Action

1. Update TFLPrinterManager::~TFLPrinterManager() to clean up directly via AsyncDtor() (safe because ~TEmulator() runs on the UI thread after the emulator thread has joined) rather than posting via CallAsync().
2. Update TNetworkManager (header + Run() + ~TNetworkManager()) to signal a stopping flag, wake mSelectCondVar, and cleanly exit/join mThread before deleting mSelectCondVar and mSelectMutex.
3. Audit TCoreAudioSoundManager, TPulseAudioSoundManager, TWaveSoundManager, TSDLSoundManager, TUsermodeNetwork, TSerialPortDriverTcpClient, and TSerialPorts destructors to confirm each stops/joins its threads/callbacks before returning.

#### Result

All peripheral manager destructors safely stop and join their own host threads/callbacks without deadlocking or touching freed synchronization primitives.

#### Verification

Build EinsteinTests and FLTK frontend; verify no hang or crash on shutdown in Headless/FLTK/unit test teardown.

### [ ] Transfer manager ownership and fix destruction order in TEmulator

#### Precondition

Peripheral destructors are safe to invoke from ~TEmulator() while core emulated hardware is still alive.

#### Action

1. In Emulator/TEmulator.h: include <memory>; update the main TEmulator constructor signature to take std::unique_ptr<TSoundManager>, TScreenManager*, std::unique_ptr<TNetworkManager>, KUInt32 inRAMSize, std::unique_ptr<TPrinterManager> = nullptr.
2. Convert mInterruptManager, mDMAManager, mPlatformManager, mNetworkManager, mSoundManager, and mPrinterManager to std::unique_ptr, and update Get*Manager() accessors to return raw pointers via .get().
3. Reorder TEmulator members so declaration order is: mMemory, mProcessor, mInterruptManager, mDMAManager, mPlatformManager, then mNetworkManager, mSoundManager, mPrinterManager, and move `public: TSerialPorts SerialPorts;` after mPlatformManager (trailing public section) so reverse destruction tears down SerialPorts and peripheral managers before mPlatformManager -> mDMAManager -> mInterruptManager -> mProcessor -> mMemory.
4. In Emulator/TEmulator.cpp: initialize std::unique_ptr members via std::make_unique / std::move in both constructors, call `if (mPrinterManager) mPrinterManager->SetMemory(&mMemory);` in the main constructor, and remove manual delete statements from ~TEmulator().

#### Result

TEmulator uniquely owns its core hardware and peripheral managers with deterministic, UAF-free destruction order.

#### Verification

Inspect member declaration order and constructor initializer list order (-Wreorder clean); verify TEmulator.cpp compiles cleanly.

### [ ] Update FLTK (TFLApp) and Headless CLI (TCLIApp) frontends

#### Precondition

TEmulator accepts std::unique_ptr for TSoundManager, TNetworkManager, and TPrinterManager.

#### Action

1. In app/FLTK/TFLApp.{h,cpp}: remove mSoundManager and mNetworkManager members and their delete statements in ~TFLApp(); change InitSound()/InitNetwork() (or local unique_ptrs) to return std::unique_ptr<TSoundManager> and std::unique_ptr<TNetworkManager>; pass std::move(soundManager), mScreenManager, std::move(networkManager), ramPages << 16, std::make_unique<TFLPrinterManager>() to TEmulator; remove manual printerManager->SetMemory(...).
2. In app/TCLIApp.{h,cpp}: remove mNetworkManager and mSoundManager members (or convert mSoundManager to a temporary std::unique_ptr moved into TEmulator) and remove their delete statements in ~TCLIApp(); pass std::move(soundManager), mScreenManager, std::make_unique<TNullNetworkManager>() into TEmulator.

#### Result

TFLApp and TCLIApp no longer retain raw pointers to or delete emulator-owned peripheral managers; TFLPrinterManager is no longer leaked.

#### Verification

Build both -DEINSTEIN_FRONTEND=HEADLESS and -DEINSTEIN_FRONTEND=FLTK targets cleanly with zero warnings on modified files.

### [ ] Update SDL3, macOS Cocoa, and iOS frontends

#### Precondition

TEmulator accepts std::unique_ptr for TSoundManager, TNetworkManager, and TPrinterManager.

#### Action

1. In app/SDL/TSDLApp.{h,cpp}: remove mSoundManager and mNetworkManager members; pass std::make_unique<TSDLSoundManager>() and std::make_unique<TUsermodeNetwork>() into TEmulator.
2. In app/TCocoaAppController.{h,mm}: remove mNetworkManager and mSoundManager ivars, NULL initializations, and delete statements in dealloc; construct local std::unique_ptr<TNetworkManager> and std::unique_ptr<TSoundManager> and std::move them into TEmulator.
3. In app/iEinstein/Classes/iEinsteinViewController.{h,mm}: remove mNetworkManager, mSoundManager, and mPrinterManager ivars, NULL initializations, delete statements in dealloc and resetEmulator, and manual mPrinterManager->SetMemory(...); update the initialized/running check (lines ~444-446) to check mEmulator != nullptr; move std::unique_ptr instances into TEmulator.

#### Result

All 5 frontends cleanly transfer peripheral manager ownership into TEmulator.

#### Verification

Build -DEINSTEIN_FRONTEND=SDL3 and macOS Xcode target (xcodebuild -project _Build_/Xcode/Einstein.xcodeproj -scheme Einstein CODE_SIGNING_ALLOWED=NO); review iEinsteinViewController.mm carefully for ARC/Obj-C++ correctness.

### [ ] Add teardown unit tests and run full verification

#### Precondition

TEmulator and all 5 frontends are updated.

#### Action

1. Add a focused unit test in _Tests_/ (EinsteinTests) verifying TEmulator construction and destruction with std::unique_ptr managers (including TNetworkManager/TUsermodeNetwork, TNullSoundManager, and TPrinterManager) completes cleanly without hangs or dangling-pointer issues, and verifies manager destruction occurs before core hardware teardown.
2. Run full verification: EinsteinTests (ctest --output-on-failure), Headless CLI build, FLTK build, SDL3 build, macOS Xcode build, and clang-format check on all modified files.
3. Update .topics/dependency-injection/state.md to record completion of Step 1.

#### Result

Step 1 of dependency-injection is complete, verified across frontends and unit tests, and ready for Phase 2 (TInputManager extraction) or dock-tcp-exception reactor synthesis.

#### Verification

All builds succeed, ctest passes 100%, clang-format reports no diffs on modified files.

