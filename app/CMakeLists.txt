#
# At this time we only support CMake builds for the FLTK variant of Einstein.
#

if ( _FRONTEND_FLTK )
	include ( app/FLTK/CMakeLists.txt )
endif ()

if ( _FRONTEND_SDL3 )
	include ( app/SDL/CMakeLists.txt )
endif ()

if ( _FRONTEND_HEADLESS )
	list ( APPEND app_sources
		app/einstein.cpp
		app/TCLIApp.cpp
		app/TCLIApp.h
	)
endif ()

list ( APPEND cmake_sources
	app/CMakeLists.txt
)

list ( APPEND common_sources
	app/TRemoteControl.cpp
	app/TRemoteControl.h
	app/TPathHelper.cpp
	app/TPathHelper.h
)

list ( APPEND common_sources
	app/Version.h
	app/Version_CMake.h.in
)

if (${CMAKE_SYSTEM_NAME} STREQUAL "Darwin")
	list (APPEND common_sources
		app/TCocoaPathHelper.mm
		app/TCocoaPathHelper.h
	)
endif()
