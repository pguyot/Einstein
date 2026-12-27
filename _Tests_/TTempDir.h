// ==============================
// File:			TTempDir.h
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

#ifndef _TTEMPDIR_H
#define _TTEMPDIR_H

#include <cstdio>
#include <cstdlib>
#include <gtest/gtest.h>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef _WIN32
#include <direct.h>
#include <io.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

///
/// Directory for the files of the current test. Deletes them at the end.
/// (std::filesystem needs macOS 10.15, and Einstein supports 10.13.)
///
class TTempDir
{
public:
	TTempDir()
	{
		const ::testing::TestInfo* test = ::testing::UnitTest::GetInstance()->current_test_info();
		mPath = ::testing::TempDir() + "einstein_" + test->test_suite_name() + "_" + test->name() + "_XXXXXX";
		// A new directory of our own: others may write to the parent.
#ifdef _WIN32
		const bool created = ::_mktemp_s(mPath.data(), mPath.size() + 1) == 0 && MakeDirectory(mPath);
#else
		const bool created = ::mkdtemp(mPath.data()) != nullptr;
#endif
		// Fails the test. The destructor does not run, so nothing gets deleted.
		if (!created)
			throw std::runtime_error("cannot create a directory for the test");
	}

	~TTempDir()
	{
		for (auto path = mPaths.rbegin(); path != mPaths.rend(); ++path)
			Delete(*path);
		Delete(mPath);
	}

	TTempDir(const TTempDir&) = delete;
	TTempDir& operator=(const TTempDir&) = delete;

	/// Path of a file, which gets deleted with the directory if it exists.
	std::string
	Path(const std::string& inName)
	{
		mPaths.push_back(mPath + "/" + inName);
		return mPaths.back();
	}

	bool
	MakeDir(const std::string& inName)
	{
		return MakeDirectory(Path(inName));
	}

	/// Is there a file that can be read?
	bool
	Exists(const std::string& inName)
	{
		FILE* file = std::fopen(Path(inName).c_str(), "rb");
		if (file == nullptr)
			return false;
		std::fclose(file);
		return true;
	}

private:
	static bool
	MakeDirectory(const std::string& inPath)
	{
#ifdef _WIN32
		return ::_mkdir(inPath.c_str()) == 0;
#else
		return ::mkdir(inPath.c_str(), 0700) == 0;
#endif
	}

	static void
	Delete(const std::string& inPath)
	{
		(void) std::remove(inPath.c_str());
#ifdef _WIN32
		(void) ::_rmdir(inPath.c_str());
#else
		(void) ::rmdir(inPath.c_str());
#endif
	}

	std::string mPath;
	std::vector<std::string> mPaths;
};

#endif
// _TTEMPDIR_H
