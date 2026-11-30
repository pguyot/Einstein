// ==============================
// File:			einstein.mm
// Project:			Einstein
//
// Copyright 2004-2007 by Paul Guyot (pguyot@kallisys.net).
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

#import <Cocoa/Cocoa.h>

#include "Emulator/Log/EinsteinLog.h"

// -------------------------------------------------------------------------- //
// Constantes
// -------------------------------------------------------------------------- //

// -------------------------------------------------------------------------- //
//  * main( int, const char** )
// -------------------------------------------------------------------------- //
int
main(int argc, const char* argv[])
{
	Einstein::Log::Init();
	for (int i = 1; i < argc;)
	{
		int consumed = Einstein::Log::HandleArg(argc, argv, i);
		i += (consumed > 0) ? consumed : 1;
	}
	return NSApplicationMain(argc, argv);
}

// ============================================================================ //
// Build a system that even a fool can use and only a fool will want to use it. //
// ============================================================================ //
