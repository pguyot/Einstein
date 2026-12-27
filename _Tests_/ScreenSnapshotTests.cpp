// ==============================
// File:			ScreenSnapshotTests.cpp
// Project:			Einstein
//
// Copyright 2026 by Paul Guyot and contributors.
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

#include "TTempDir.h"
#include "Emulator/Screen/TNullScreenManager.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <gtest/gtest.h>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

namespace {

struct SChunk {
	std::string type;
	std::vector<uint8_t> data;
};

struct SImage {
	uint32_t width { 0 };
	uint32_t height { 0 };
	std::vector<uint8_t> pixels;
};

uint32_t
GetBE32(const std::vector<uint8_t>& inData, std::size_t inPos)
{
	return (uint32_t(inData.at(inPos)) << 24) | (uint32_t(inData.at(inPos + 1)) << 16)
		| (uint32_t(inData.at(inPos + 2)) << 8) | uint32_t(inData.at(inPos + 3));
}

/// Bitwise, so it does not share the table of the writer.
uint32_t
CRC32(const std::vector<uint8_t>& inData, std::size_t inStart, std::size_t inEnd)
{
	uint32_t crc = 0xFFFFFFFFU;
	for (std::size_t i = inStart; i < inEnd; i++)
	{
		crc ^= inData.at(i);
		for (int k = 0; k < 8; k++)
			crc = (crc & 1) ? 0xEDB88320U ^ (crc >> 1) : crc >> 1;
	}
	return crc ^ 0xFFFFFFFFU;
}

std::vector<uint8_t>
ReadFile(const std::string& inPath)
{
	std::ifstream file(inPath, std::ios::binary);
	return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), {});
}

/// Checks the signature, the chunks with their CRCs, and the zlib stream.
void
DecodePNG(const std::vector<uint8_t>& inPNG, SImage& outImage)
{
	const std::vector<uint8_t> signature = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
	ASSERT_GE(inPNG.size(), signature.size());
	ASSERT_TRUE(std::equal(signature.begin(), signature.end(), inPNG.begin()));

	std::vector<SChunk> chunks;
	std::size_t pos = signature.size();
	while (pos < inPNG.size())
	{
		ASSERT_LE(pos + 12, inPNG.size());
		const std::size_t length = GetBE32(inPNG, pos);
		ASSERT_LE(pos + 12 + length, inPNG.size());
		const auto data = inPNG.begin() + pos + 8;
		chunks.push_back({ std::string(data - 4, data), std::vector<uint8_t>(data, data + length) });
		EXPECT_EQ(GetBE32(inPNG, pos + 8 + length), CRC32(inPNG, pos + 4, pos + 8 + length));
		pos += 12 + length;
	}
	ASSERT_EQ(chunks.size(), 3U);
	EXPECT_EQ(chunks[0].type, "IHDR");
	EXPECT_EQ(chunks[1].type, "IDAT");
	EXPECT_EQ(chunks[2].type, "IEND");
	EXPECT_TRUE(chunks[2].data.empty());

	const std::vector<uint8_t>& ihdr = chunks[0].data;
	ASSERT_EQ(ihdr.size(), 13U);
	outImage.width = GetBE32(ihdr, 0);
	outImage.height = GetBE32(ihdr, 4);
	EXPECT_EQ(std::vector<uint8_t>(ihdr.begin() + 8, ihdr.end()), (std::vector<uint8_t> { 8, 0, 0, 0, 0 }));

	// zlib header, stored blocks, Adler-32
	const std::vector<uint8_t>& idat = chunks[1].data;
	ASSERT_GE(idat.size(), 6U);
	EXPECT_EQ(((idat[0] << 8) | idat[1]) % 31, 0);
	std::vector<uint8_t> raw;
	pos = 2;
	bool last = false;
	while (!last)
	{
		ASSERT_LE(pos + 5, idat.size());
		ASSERT_LE(idat[pos], 1);
		last = idat[pos] == 1;
		const std::size_t length = idat[pos + 1] | (idat[pos + 2] << 8);
		const std::size_t check = idat[pos + 3] | (idat[pos + 4] << 8);
		ASSERT_EQ(length ^ check, 0xFFFFU);
		pos += 5;
		ASSERT_LE(pos + length + 4, idat.size());
		raw.insert(raw.end(), idat.begin() + pos, idat.begin() + pos + length);
		pos += length;
	}
	ASSERT_EQ(pos + 4, idat.size());
	uint32_t a = 1, b = 0;
	for (uint8_t byte : raw)
	{
		a = (a + byte) % 65521;
		b = (b + a) % 65521;
	}
	EXPECT_EQ(GetBE32(idat, pos), (b << 16) | a);

	const std::size_t rowSize = outImage.width + 1;
	ASSERT_EQ(raw.size(), rowSize * outImage.height);
	for (std::size_t y = 0; y < outImage.height; y++)
	{
		ASSERT_EQ(raw[y * rowSize], 0);
		outImage.pixels.insert(outImage.pixels.end(), raw.begin() + y * rowSize + 1, raw.begin() + (y + 1) * rowSize);
	}
}

class ScreenSnapshotTests : public ::testing::Test
{
protected:
	TTempDir mDir;
};

} // namespace

TEST_F(ScreenSnapshotTests, WritesAllGraysAsPNG)
{
	TNullScreenManager screen(320, 480);
	KUInt8* buffer = screen.GetScreenBuffer();
	for (std::size_t i = 0; i < 320 * 480 / 2; i++)
		buffer[i] = static_cast<KUInt8>(i * 7);

	ASSERT_EQ(screen.TakeSnapshot(mDir.Path("shot.png")), 0);

	SImage image;
	DecodePNG(ReadFile(mDir.Path("shot.png")), image);
	if (HasFatalFailure())
		return;
	ASSERT_EQ(image.width, 320U);
	ASSERT_EQ(image.height, 480U);
	for (std::size_t i = 0; i < image.pixels.size(); i++)
	{
		const int gray = (i & 1) ? (buffer[i / 2] & 0x0F) : (buffer[i / 2] >> 4);
		ASSERT_EQ(image.pixels[i], gray * 17) << "pixel " << i;
	}
}

TEST_F(ScreenSnapshotTests, UsesTheSizeOfTheRotatedScreen)
{
	TNullScreenManager screen(320, 480);
	screen.SetScreenOrientation(TScreenManager::kOrientation_AppleRight);
	const bool landscape = (TScreenManager::kOrientation_AppleRight & TScreenManager::kOrientation_LandscapeBit) != 0;
	ASSERT_EQ(screen.TakeSnapshot(mDir.Path("shot.png")), 0);

	SImage image;
	DecodePNG(ReadFile(mDir.Path("shot.png")), image);
	EXPECT_EQ(image.width, landscape ? 480U : 320U);
	EXPECT_EQ(image.height, landscape ? 320U : 480U);
}

TEST_F(ScreenSnapshotTests, ReplacesAFileAndLeavesNoOther)
{
	TNullScreenManager screen(320, 480);
	std::ofstream(mDir.Path("shot.png")) << "old";
	// left behind by a crash: must neither be used nor deleted
	std::ofstream(mDir.Path("shot.png.0.tmp")) << "keep";

	ASSERT_EQ(screen.TakeSnapshot(mDir.Path("shot.png")), 0);

	SImage image;
	DecodePNG(ReadFile(mDir.Path("shot.png")), image);
	EXPECT_EQ(image.width, 320U);
	const std::vector<uint8_t> kept = ReadFile(mDir.Path("shot.png.0.tmp"));
	EXPECT_EQ(std::string(kept.begin(), kept.end()), "keep");
	EXPECT_FALSE(mDir.Exists("shot.png.1.tmp"));
}

TEST_F(ScreenSnapshotTests, ReportsErrors)
{
	TNullScreenManager screen(320, 480);
	EXPECT_NE(screen.TakeSnapshot(mDir.Path("missing/shot.png")), 0);
	// a directory can't be replaced, and the temporary file is removed
	ASSERT_TRUE(mDir.MakeDir("dir"));
	ASSERT_TRUE(mDir.MakeDir("dir/sub"));
	EXPECT_NE(screen.TakeSnapshot(mDir.Path("dir")), 0);
	EXPECT_FALSE(mDir.Exists("dir.0.tmp"));
}

// Run with -fsanitize=thread to check the locking, too.
TEST_F(ScreenSnapshotTests, CanRunWhileTheScreenRotates)
{
	TNullScreenManager screen(320, 480);
	std::atomic<bool> stop { false };
	std::thread rotate([&]() {
		while (!stop)
		{
			screen.SetScreenOrientation(TScreenManager::kOrientation_AppleRight);
			screen.SetScreenOrientation(TScreenManager::kOrientation_AppleBottom);
			screen.ChangeScreenSize(320, 480);
		}
	});
	for (int i = 0; i < 20; i++)
	{
		EXPECT_EQ(screen.TakeSnapshot(mDir.Path("shot.png")), 0);
		SImage image;
		DecodePNG(ReadFile(mDir.Path("shot.png")), image);
		EXPECT_EQ(image.width * image.height, 320U * 480U);
	}
	stop = true;
	rotate.join();
}
