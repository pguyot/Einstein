#
# Add source files required to build Einstein.
#

list ( APPEND cmake_sources
	Emulator/Log/CMakeLists.txt
)

list ( APPEND common_sources
	Emulator/Log/EinsteinLog.cpp
	Emulator/Log/EinsteinLog.h
	Emulator/Log/KPrintf.h
	Emulator/Log/TBufferLog.cpp
	Emulator/Log/TBufferLog.h
	Emulator/Log/TFileLog.cpp
	Emulator/Log/TFileLog.h
	Emulator/Log/TLog.cpp
	Emulator/Log/TLog.h
	Emulator/Log/TRAMLog.cpp
	Emulator/Log/TRAMLog.h
	Emulator/Log/TStdOutLog.cpp
	Emulator/Log/TStdOutLog.h
)

if ( EINSTEIN_SDL3_FRONTEND )
list ( APPEND common_sources
	Emulator/Log/TSDLLog.cpp
	Emulator/Log/TSDLLog.h
)
endif ()
