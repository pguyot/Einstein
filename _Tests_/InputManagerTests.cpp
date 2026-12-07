#include <gtest/gtest.h>

#include <K/Streams/TMemoryStream.h>

#include "Emulator/Screen/TInputManager.h"
#include "Emulator/Screen/TNullScreenManager.h"

namespace {

TEST(InputManagerTests, PenDownAndPenUpEmitOrderedSamples)
{
	TInputManager input(nullptr, nullptr);
	EXPECT_EQ(input.GetTabletState(), TInputManager::kPenIsUp);

	input.PenDown(100, 200, 4, 10);
	EXPECT_EQ(input.GetTabletState(), TInputManager::kPenIsDown);

	input.PenDown(110, 210, 5, 20);
	input.PenUp(30);
	EXPECT_EQ(input.GetTabletState(), TInputManager::kPenIsUp);

	KUInt32 sample = 0;
	KUInt32 ticks = 0;

	// 1. PenDown marker
	ASSERT_TRUE(input.GetSample(&sample, &ticks));
	EXPECT_EQ(sample, 0x0000000Du);
	EXPECT_EQ(ticks, 10u);

	// 2. First coordinate sample
	ASSERT_TRUE(input.GetSample(&sample, &ticks));
	EXPECT_EQ((sample >> 21) & 0x7FFu, 100u);
	EXPECT_EQ((sample >> 7) & 0x7FFu, 200u);
	EXPECT_EQ(sample & 0x0Fu, 4u);
	EXPECT_EQ(ticks, 10u);

	// 3. Second coordinate sample (no duplicate PenDown marker)
	ASSERT_TRUE(input.GetSample(&sample, &ticks));
	EXPECT_EQ((sample >> 21) & 0x7FFu, 110u);
	EXPECT_EQ((sample >> 7) & 0x7FFu, 210u);
	EXPECT_EQ(sample & 0x0Fu, 5u);
	EXPECT_EQ(ticks, 20u);

	// 4. PenUp marker
	ASSERT_TRUE(input.GetSample(&sample, &ticks));
	EXPECT_EQ(sample, 0x0000000Eu);
	EXPECT_EQ(ticks, 30u);

	// 5. Buffer is now empty
	EXPECT_FALSE(input.GetSample(&sample, &ticks));
}

TEST(InputManagerTests, BypassAndShutdownStatesIgnoreSamples)
{
	TInputManager input(nullptr, nullptr);

	input.StartBypassTablet();
	EXPECT_EQ(input.GetTabletState(), TInputManager::kTabletIsBypassed);
	input.PenDown(50, 60);
	KUInt32 sample = 0;
	KUInt32 ticks = 0;
	EXPECT_FALSE(input.GetSample(&sample, &ticks));

	input.StopBypassTablet();
	EXPECT_EQ(input.GetTabletState(), TInputManager::kPenIsUp);

	input.ShutDownTablet();
	EXPECT_EQ(input.GetTabletState(), TInputManager::kTabletIsOff);
	input.PenDown(50, 60);
	EXPECT_FALSE(input.GetSample(&sample, &ticks));

	input.WakeUpTablet();
	EXPECT_EQ(input.GetTabletState(), TInputManager::kPenIsUp);
}

TEST(InputManagerTests, TransferStateRoundTrip)
{
	TInputManager writer(nullptr, nullptr);
	writer.SetTabletSampleRate(0x00012345);
	writer.SetTabletOrientation(TScreenManager::kOrientation_AppleRight);
	writer.PenDown(42, 84, 3, 99);

	class TTestMemoryStream : public TMemoryStream
	{
	public:
		void
		SetWritingMode(bool writing)
		{
			mIsWriting = writing ? 1 : 0;
			mIsReading = writing ? 0 : 1;
		}
	};

	TTestMemoryStream stream;
	stream.SetWritingMode(true);
	writer.TransferState(&stream);

	stream.SetWritingMode(false);
	stream.SetCursor(0, TMemoryStream::kFromStart);

	TInputManager reader(nullptr, nullptr);
	reader.TransferState(&stream);

	EXPECT_EQ(reader.GetTabletSampleRate(), 0x00012345u);
	EXPECT_EQ(reader.GetTabletOrientation(), TScreenManager::kOrientation_AppleRight);
	EXPECT_EQ(reader.GetTabletState(), TInputManager::kPenIsDown);

	KUInt32 sample = 0;
	KUInt32 ticks = 0;
	ASSERT_TRUE(reader.GetSample(&sample, &ticks));
	EXPECT_EQ(sample, 0x0000000Du);
	ASSERT_TRUE(reader.GetSample(&sample, &ticks));
	EXPECT_EQ((sample >> 21) & 0x7FFu, 42u);
	EXPECT_EQ((sample >> 7) & 0x7FFu, 84u);
	EXPECT_EQ(ticks, 99u);
}

TEST(ScreenManagerTests, MapScreenPointWindowedIsIdentity)
{
	TNullScreenManager screen(320, 480, false);
	KUInt16 x = 100;
	KUInt16 y = 200;
	screen.MapScreenPoint(x, y, TScreenManager::kOrientation_AppleBottom);
	EXPECT_EQ(x, 100u);
	EXPECT_EQ(y, 200u);
}

TEST(ScreenManagerTests, MapScreenPointFullScreenRotatesAllOrientations)
{
	TNullScreenManager screen(320, 480, true);

	// Note: in fullscreen with default inScreenIsLandscape=true,
	// TScreenManager stores mPhysicalWidth=480, mPhysicalHeight=320.
	// AppleBottom: (y, mPhysicalHeight - x - 1)
	KUInt16 x = 100, y = 200;
	screen.MapScreenPoint(x, y, TScreenManager::kOrientation_AppleBottom);
	EXPECT_EQ(x, 200u);
	EXPECT_EQ(y, 219u);

	// AppleTop: (mPhysicalWidth - y - 1, x)
	x = 100;
	y = 200;
	screen.MapScreenPoint(x, y, TScreenManager::kOrientation_AppleTop);
	EXPECT_EQ(x, 279u);
	EXPECT_EQ(y, 100u);

	// AppleRight: identity
	x = 100;
	y = 200;
	screen.MapScreenPoint(x, y, TScreenManager::kOrientation_AppleRight);
	EXPECT_EQ(x, 100u);
	EXPECT_EQ(y, 200u);

	// AppleLeft: (mPhysicalHeight - x - 1, mPhysicalWidth - y - 1)
	x = 100;
	y = 200;
	screen.MapScreenPoint(x, y, TScreenManager::kOrientation_AppleLeft);
	EXPECT_EQ(x, 219u);
	EXPECT_EQ(y, 279u);
}

TEST(InputManagerTests, FullScreenPenDownAppliesTabletOrientation)
{
	// iOS default: 320x480 portrait fullscreen (mPhysicalWidth=320, mPhysicalHeight=480).
	TNullScreenManager screen(320, 480, true, false);
	// Deliberately set display orientation differently to verify mTabletOrientation drives samples.
	screen.SetScreenOrientation(TScreenManager::kOrientation_AppleRight);

	TInputManager input(nullptr, nullptr, &screen);
	input.WakeUpTablet();

	KUInt32 sample = 0;
	KUInt32 ticks = 0;

	// Default tablet orientation is kOrientation_AppleBottom.
	// On iOS 320x480, a touch 1/4 across and down produces (360, 80) in touchesBegan(),
	// which maps to (80, 480 - 360 - 1) = (80, 119).
	input.PenDown(360, 80, 4, 1);
	ASSERT_TRUE(input.GetSample(&sample, &ticks));
	EXPECT_EQ(sample, 0x0000000Du); // kPenDownSample
	ASSERT_TRUE(input.GetSample(&sample, &ticks));
	EXPECT_EQ((sample >> 21) & 0x7FFu, 80u);
	EXPECT_EQ((sample >> 7) & 0x7FFu, 119u);
	input.PenUp(2);
	ASSERT_TRUE(input.GetSample(&sample, &ticks));
	EXPECT_EQ(sample, 0x0000000Eu); // kPenUpSample

	// AppleTop: (mPhysicalWidth - y - 1, x) = (320 - 50 - 1, 100) = (269, 100)
	input.SetTabletOrientation(TScreenManager::kOrientation_AppleTop);
	input.PenDown(100, 50, 4, 3);
	ASSERT_TRUE(input.GetSample(&sample, &ticks)); // kPenDownSample
	ASSERT_TRUE(input.GetSample(&sample, &ticks));
	EXPECT_EQ((sample >> 21) & 0x7FFu, 269u);
	EXPECT_EQ((sample >> 7) & 0x7FFu, 100u);
	input.PenUp(4);
	ASSERT_TRUE(input.GetSample(&sample, &ticks)); // kPenUpSample

	// AppleRight: identity = (100, 50)
	input.SetTabletOrientation(TScreenManager::kOrientation_AppleRight);
	input.PenDown(100, 50, 4, 5);
	ASSERT_TRUE(input.GetSample(&sample, &ticks)); // kPenDownSample
	ASSERT_TRUE(input.GetSample(&sample, &ticks));
	EXPECT_EQ((sample >> 21) & 0x7FFu, 100u);
	EXPECT_EQ((sample >> 7) & 0x7FFu, 50u);
	input.PenUp(6);
	ASSERT_TRUE(input.GetSample(&sample, &ticks)); // kPenUpSample

	// AppleLeft: (mPhysicalHeight - x - 1, mPhysicalWidth - y - 1) = (480 - 100 - 1, 320 - 50 - 1) = (379, 269)
	input.SetTabletOrientation(TScreenManager::kOrientation_AppleLeft);
	input.PenDown(100, 50, 4, 7);
	ASSERT_TRUE(input.GetSample(&sample, &ticks)); // kPenDownSample
	ASSERT_TRUE(input.GetSample(&sample, &ticks));
	EXPECT_EQ((sample >> 21) & 0x7FFu, 379u);
	EXPECT_EQ((sample >> 7) & 0x7FFu, 269u);
}

TEST(InputManagerTests, WindowedPenDownDoesNotRotateCoordinates)
{
	TNullScreenManager screen(320, 480, false, false);
	TInputManager input(nullptr, nullptr, &screen);
	input.WakeUpTablet();
	input.SetTabletOrientation(TScreenManager::kOrientation_AppleBottom);

	input.PenDown(100, 50, 4, 1);
	KUInt32 sample = 0;
	KUInt32 ticks = 0;
	ASSERT_TRUE(input.GetSample(&sample, &ticks)); // kPenDownSample
	ASSERT_TRUE(input.GetSample(&sample, &ticks));
	EXPECT_EQ((sample >> 21) & 0x7FFu, 100u);
	EXPECT_EQ((sample >> 7) & 0x7FFu, 50u);
}

} // namespace
