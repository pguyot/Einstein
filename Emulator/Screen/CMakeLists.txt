#
# Add source files required to build Einstein.
#

list ( APPEND cmake_sources
	Emulator/Screen/CMakeLists.txt
)

list ( APPEND common_sources
	Emulator/Screen/TInputManager.cpp
	Emulator/Screen/TInputManager.h
	Emulator/Screen/TNullScreenManager.cpp
	Emulator/Screen/TNullScreenManager.h
	Emulator/Screen/TScreenManager.cpp
	Emulator/Screen/TScreenManager.h
)

if ( _FRONTEND_FLTK )

list ( APPEND app_sources
	Emulator/Screen/TFLScreenManager.cpp
	Emulator/Screen/TFLScreenManager.h
)

endif ()

if ( _FRONTEND_SDL3 )

list ( APPEND app_sources
	Emulator/Screen/TSDLScreenManager.cpp
	Emulator/Screen/TSDLScreenManager.h
)

endif ()
