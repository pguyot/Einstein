# ==============================
# File:     CMakeLists.txt
# Project:  Einstein
#
# Copyright 2003-2026 by Paul Guyot (pguyot@kallisys.net) and others.
# ==============================

cmake_minimum_required(VERSION 3.28)

# Minimum macOS version. This must be set before project(), so it applies to
# all targets including FLTK and NEWT64. Override with -D CMAKE_OSX_DEPLOYMENT_TARGET=...
set( CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version to deploy to" )

set( EINSTEIN_VERSION "2026.12.12" CACHE STRING "Einstein version (YYYY.MM.DD)" )
project( "Einstein" VERSION "${EINSTEIN_VERSION}" )

# ---- Configuration options

set( _einstein_default_frontend "FLTK" )
if ( ANDROID )
	set( _einstein_default_frontend "SDL3" )
endif ()

set( EINSTEIN_FRONTEND "${_einstein_default_frontend}" CACHE STRING
	"Frontend to build (FLTK, SDL3, HEADLESS)" )
set_property( CACHE EINSTEIN_FRONTEND PROPERTY STRINGS FLTK SDL3 HEADLESS )

string( TOUPPER "${EINSTEIN_FRONTEND}" _einstein_frontend_upper )
if ( NOT _einstein_frontend_upper STREQUAL EINSTEIN_FRONTEND )
	set( EINSTEIN_FRONTEND "${_einstein_frontend_upper}" CACHE STRING
		"Frontend to build (FLTK, SDL3, HEADLESS)" FORCE )
endif ()

if ( NOT EINSTEIN_FRONTEND MATCHES "^(FLTK|SDL3|HEADLESS)$" )
	message( FATAL_ERROR "Invalid EINSTEIN_FRONTEND='${EINSTEIN_FRONTEND}'. Valid values are: FLTK, SDL3, HEADLESS." )
endif ()

# Derived internal boolean flags for downstream CMakeLists.txt files.
set( _FRONTEND_FLTK OFF )
set( _FRONTEND_SDL3 OFF )
set( _FRONTEND_HEADLESS OFF )
if ( EINSTEIN_FRONTEND STREQUAL "FLTK" )
	set( _FRONTEND_FLTK ON )
elseif ( EINSTEIN_FRONTEND STREQUAL "SDL3" )
	set( _FRONTEND_SDL3 ON )
elseif ( EINSTEIN_FRONTEND STREQUAL "HEADLESS" )
	set( _FRONTEND_HEADLESS ON )
endif ()

# fluid is only needed to edit .fl files and for the 'fluid_update' target.
# The CI builds don't need it. It is never built when cross compiling.
option (EINSTEIN_BUILD_FLUID "Build the FLTK fluid UI designer" ON)

# The unit tests (mainly for the JIT) are built and run by their own CI workflow.
# Turning this on downloads googletest and adds the EinsteinTests target.
option (EINSTEIN_BUILD_TESTS "Build the EinsteinTests unit tests" OFF)

# Build the NewtonOS ROM Extension (REx) drivers as part of Einstein.
# Requires an ARM cross-compiler (arm-none-eabi-gcc or arm-eabi-gcc) supporting armv4.
option (EINSTEIN_BUILD_DRIVERS "Build NewtonOS REx drivers as part of Einstein" OFF)

# ---- Configuration for all targets on all platforms

set( CMAKE_CXX_STANDARD 20 )
set( CMAKE_CXX_STANDARD_REQUIRED ON )
set( CMAKE_CXX_EXTENSIONS OFF )

# ---- Include some additional functionality

include( CheckSymbolExists )
include( CheckCXXSymbolExists )
include( CheckFunctionExists )
include( CheckIncludeFile )
include( FetchContent )

# ---- Configuration per platform

if ( ${CMAKE_SYSTEM_NAME} STREQUAL "Darwin" )

	# TODO: enable this for release builds
	#set( CMAKE_OSX_ARCHITECTURES arm64;x86_64 )
	# TODO: Fix this for release builds
	set( CMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_REQUIRED "NO" )
	set( CMAKE_XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "" )

elseif ( ${CMAKE_SYSTEM_NAME} STREQUAL "Windows" )

	# Link the C and C++ runtime statically (/MT), so Einstein.exe runs without
	# the Visual C++ Redistributable. An older msvcp140.dll on the user's machine
	# crashes a program built with a newer Visual Studio. FLTK sets its own
	# runtime, so it is told the same below (FLTK_MSVC_RUNTIME_DLL).
	set( CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>" )
	set( FLTK_MSVC_RUNTIME_DLL OFF )

elseif ( ANDROID )

	if ( _FRONTEND_HEADLESS )
		message( FATAL_ERROR "EINSTEIN_FRONTEND=HEADLESS is not supported on Android." )
	endif ()

	if ( NOT _FRONTEND_SDL3 )
		message( WARNING "Changing frontend for Android to SDL3." )
		set( EINSTEIN_FRONTEND "SDL3" CACHE STRING
			"Frontend to build (FLTK, SDL3, HEADLESS)" FORCE )
		set ( _FRONTEND_FLTK OFF )
		set ( _FRONTEND_SDL3 ON )
	endif ()

elseif ( UNIX AND NOT APPLE AND NOT ANDROID )

	if ( ${CMAKE_SYSTEM_NAME} STREQUAL "OpenBSD" )
		set_property ( GLOBAL PROPERTY FIND_LIBRARY_USE_OPENBSD_VERSIONING 1 )
	endif ()

else ()

	# Warn the caller that this is not supported
	message( FATAL_ERROR "Einstein is not configured to build on this platform: " ${CMAKE_SYSTEM_NAME} "." )

endif ()


#
# ==== Embedding Binary Data ===================================================
#

function(generate_embedded_file resource_file_name source_file_name variable_name)
    file(READ ${resource_file_name} hex_content HEX)
    string(REPEAT "[0-9a-f]" 32 column_pattern)
    string(REGEX REPLACE "(${column_pattern})" "\\1\n" content "${hex_content}")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1, " content "${content}")
    string(REGEX REPLACE ", $" "" content "${content}")
    set(array_extern "extern const unsigned char ${variable_name}[];\n")
    set(array_definition "const unsigned char ${variable_name}[] =\n{\n${content}\n};")
    set(source "// Auto generated file.\n${array_extern}${array_definition}\n\nunsigned int ${variable_name}Size = sizeof(${variable_name});\n\n")
    file(WRITE "${source_file_name}" "${source}")
endfunction()

function ( embed_resource resource_file_name source_file_name variable_name )
	set_source_files_properties (
		${CMAKE_SOURCE_DIR}/${source_file_name}
		PROPERTIES GENERATED TRUE
	)
    if ( NOT EXISTS ${CMAKE_SOURCE_DIR}/${source_file_name}
         OR ${CMAKE_SOURCE_DIR}/${resource_file_name} IS_NEWER_THAN ${CMAKE_SOURCE_DIR}/${source_file_name}
       )
		generate_embedded_file ( ${resource_file_name} ${source_file_name} ${variable_name} )
	endif ()
endfunction ()


#
# ==== External Dependencies ===================================================
#
# ---- Declare dependencies on outside content
#

if ( _FRONTEND_FLTK )

FetchContent_Declare(
  FLTK
  GIT_REPOSITORY  https://github.com/fltk/fltk
  GIT_TAG         release-1.4.5
  GIT_SHALLOW     TRUE
  # rint() is defined twice with the static C runtime on Windows ARM64
  PATCH_COMMAND   ${CMAKE_COMMAND} -P ${CMAKE_SOURCE_DIR}/cmake/PatchFLTKMath.cmake
)

FetchContent_Declare(
  NEWT64
  GIT_REPOSITORY  https://github.com/MatthiasWM/NEWT64
  GIT_TAG         master
)

endif ()

if ( _FRONTEND_SDL3 )

if ( NOT ANDROID )
FetchContent_Declare(
    SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL
    # GIT_TAG release-3.2.x
    GIT_TAG release-3.2.16
    # GIT_TAG "main"
    EXCLUDE_FROM_ALL
)
endif ()

endif ()


#
# ---- cDCL K library ----------------------------------------------------------
#

set( _cdcl_exclude )
if ( CMAKE_VERSION VERSION_GREATER_EQUAL 3.28 )
	set( _cdcl_exclude EXCLUDE_FROM_ALL )
endif ()

FetchContent_Declare(
	cDCL
	GIT_REPOSITORY https://github.com/ekoeppen/cDCL.git
	GIT_TAG        3.3.1
	${_cdcl_exclude}
)
FetchContent_MakeAvailable(cDCL)
if ( CMAKE_VERSION VERSION_LESS 3.28 AND TARGET DCL )
	set_target_properties( DCL PROPERTIES EXCLUDE_FROM_ALL TRUE )
endif ()

#
# ---- Newt/64 library ---------------------------------------------------------
#

if ( _FRONTEND_FLTK )

message(STATUS "Downloading and configuring NEWT64 if necessary, please wait...")
FetchContent_MakeAvailable(NEWT64)
message(STATUS "Downloading and configuring NEWT64 - done.")
# Newt64_BINARY_DIR
set( NEWT64_FOUND true )
set( newt64_incl_path "${Newt64_SOURCE_DIR}/src/newt_core/incs/" )
set( newt64_lib libnewt64 )

if ( NOT MSVC )
	foreach ( target libnewt64 newt64 )
		if ( TARGET ${target} )
			get_target_property( _opts ${target} COMPILE_OPTIONS )
			if ( _opts )
				list( REMOVE_ITEM _opts "/bigobj" )
				if ( MINGW )
					list( APPEND _opts "-Wa,-mbig-obj" )
				endif ()
				set_target_properties( ${target} PROPERTIES COMPILE_OPTIONS "${_opts}" )
			endif ()
			get_target_property( _iopts ${target} INTERFACE_COMPILE_OPTIONS )
			if ( _iopts )
				list( REMOVE_ITEM _iopts "/bigobj" )
				if ( MINGW )
					list( APPEND _iopts "-Wa,-mbig-obj" )
				endif ()
				set_target_properties( ${target} PROPERTIES INTERFACE_COMPILE_OPTIONS "${_iopts}" )
			endif ()
			if ( CMAKE_C_COMPILER_ID MATCHES "GNU|Clang" )
				target_compile_options( ${target} PRIVATE -Wno-error=implicit-function-declaration )
			endif ()
		endif ()
	endforeach ()
endif ()

endif ()

#
# ---- FLTK library ------------------------------------------------------------
#

if ( _FRONTEND_FLTK )

message(STATUS "Downloading and configuring FLTK if necessary, please wait...")
set( FLTK_USE_SYSTEM_LIBJPEG OFF )
set( FLTK_USE_SYSTEM_ZLIB OFF )
set( FLTK_USE_SYSTEM_LIBPNG OFF )
set( FLTK_BUILD_EXAMPLES OFF )
set( FLTK_BUILD_FLTK_OPTIONS OFF )
set( FLTK_BUILD_FORMS OFF )
set( FLTK_BUILD_GL OFF )
set( FLTK_BUILD_SHARED_LIBS OFF )
set( FLTK_BUILD_TEST OFF )
if ( CMAKE_CROSSCOMPILING OR NOT EINSTEIN_BUILD_FLUID )
	# fluid is not needed to build Einstein, and it can't run on the build host when cross compiling
	set( FLTK_BUILD_FLUID OFF )
else()
	set( FLTK_BUILD_FLUID ON )
endif ()
FetchContent_MakeAvailable(FLTK)
message(STATUS "Downloading and configuring FLTK - done.")

# The code that fluid generates from .fl files is stored in git next to the .fl
# files, so Einstein can be built without running fluid (which is not possible
# when cross compiling). After changing a .fl file, regenerate the code by
# saving the file in fluid, or by building the 'fluid_update' target.
function ( check_fluid_sources name dir )
	set( fl_file "${CMAKE_SOURCE_DIR}/${dir}/${name}.fl" )
	# the code is written by fluid, so clang-format must not check it
	set_source_files_properties (
		"${CMAKE_SOURCE_DIR}/${dir}/${name}.cpp"
		"${CMAKE_SOURCE_DIR}/${dir}/${name}.h"
		PROPERTIES EINSTEIN_FLUID_OUTPUT TRUE
	)
	# re-run this check when the .fl file changes
	set_property ( DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${fl_file}" )
	file ( TIMESTAMP "${fl_file}" fl_time "%s" )
	foreach ( ext cpp h )
		file ( TIMESTAMP "${CMAKE_SOURCE_DIR}/${dir}/${name}.${ext}" code_time "%s" )
		if ( "${code_time}" STREQUAL "" OR fl_time GREATER code_time )
			message ( WARNING "${dir}/${name}.fl is newer than ${dir}/${name}.${ext}. "
				"Please regenerate the code with fluid, or build the 'fluid_update' target." )
		endif ()
	endforeach ()
	if ( TARGET fltk::fluid )
		add_custom_target ( fluid_update_${name}
			COMMAND fltk::fluid -c ${name}.fl
			WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}/${dir}"
			COMMENT "Generating ${dir}/${name}.cpp and .h with fluid"
			VERBATIM
		)
		if ( NOT TARGET fluid_update )
			add_custom_target ( fluid_update )
		endif ()
		add_dependencies ( fluid_update fluid_update_${name} )
	endif ()
endfunction ()

endif ()

#
# ---- SDL3 library ------------------------------------------------------------
#

if ( _FRONTEND_SDL3 )

if ( ANDROID )

# find "android-project/app/libs/SDL3-3.2.16.aar"
message(STATUS "Fetching prebuilt SDL3...")
set( SDL_SHARED ON )
set( SDL_STATIC ON )
find_package(SDL3 REQUIRED CONFIG)

else ()

message(STATUS "Downloading and configuring SDL3 if necessary, please wait...")
set( SDL_SHARED OFF )
set( SDL_STATIC ON )
FetchContent_MakeAvailable(SDL3)
message(STATUS "Downloading and configuring SDL3 - done.")

endif ()

endif ()

#
# ==== Configuring Einstein Build ==============================================
#
# ---- Einstein Source Files ---------------------------------------------------
#

set( cmake_sources
	cmake/EinsteinConfig.h.in
)
set( common_sources )
set( app_sources )
set( test_sources )
set( fluid_sources )

# ---- Host Capability Probing -------------------------------------------------

if ( NOT ANDROID AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS" AND NOT WIN32 )
	check_include_file( "termios.h" _einstein_have_termios_h )
	check_cxx_symbol_exists( posix_openpt "stdlib.h;fcntl.h" _einstein_have_posix_openpt )
	if ( _einstein_have_termios_h AND _einstein_have_posix_openpt )
		set( HAVE_PTY 1 )
	else ()
		set( HAVE_PTY 0 )
	endif ()
else ()
	set( HAVE_PTY 0 )
endif ()

if ( WIN32 )
	set( HAVE_SOCKETS 1 )
else ()
	check_include_file( "sys/socket.h" HAVE_SOCKETS )
endif ()

if ( WIN32 )
	set( HAVE_MKFIFO 0 )
else ()
	check_cxx_symbol_exists( mkfifo "sys/types.h;sys/stat.h" HAVE_MKFIFO )
endif ()

if ( APPLE )
	check_include_file( "AudioUnit/AudioUnit.h" HAVE_COREAUDIO )
else ()
	set( HAVE_COREAUDIO 0 )
endif ()

if ( UNIX AND NOT APPLE AND NOT ANDROID )
	find_library( pulse_lib NAMES pulse )
	find_path( pulse_incl NAMES pulse/pulseaudio.h )
	if ( pulse_lib AND pulse_incl )
		set( HAVE_PULSEAUDIO 1 )
	else ()
		set( HAVE_PULSEAUDIO 0 )
	endif ()
else ()
	set( HAVE_PULSEAUDIO 0 )
endif ()

if ( WIN32 )
	set( HAVE_WAVEOUT 1 )
else ()
	set( HAVE_WAVEOUT 0 )
endif ()

if ( CMAKE_SIZEOF_VOID_P EQUAL 4 AND NOT ANDROID AND NOT APPLE AND NOT WIN32 )
	find_library( ffi_lib NAMES ffi )
	find_path( ffi_incl_dir NAMES ffi.h )
	if ( ffi_lib AND ffi_incl_dir )
		set( HAVE_LIBFFI 1 )
	else ()
		set( HAVE_LIBFFI 0 )
	endif ()
else ()
	set( HAVE_LIBFFI 0 )
endif ()

configure_file(
	${CMAKE_CURRENT_SOURCE_DIR}/cmake/EinsteinConfig.h.in
	${CMAKE_CURRENT_BINARY_DIR}/generated/EinsteinGeneratedConfig.h
)

# collect source code from the source code directory tree
include( app/CMakeLists.txt )
include( Emulator/CMakeLists.txt )
include( Monitor/CMakeLists.txt )
if ( NEWT64_FOUND MATCHES true )
	include( Toolkit/CMakeLists.txt )
endif ()
include( _Tests_/CMakeLists.txt )

# ---- NewtonOS Drivers / REx --------------------------------------------------

if ( EINSTEIN_BUILD_DRIVERS )
	find_program ( ARM_GCC NAMES arm-none-eabi-gcc arm-eabi-gcc )
	if ( NOT ARM_GCC )
		message ( FATAL_ERROR "EINSTEIN_BUILD_DRIVERS is ON, but arm-none-eabi-gcc or arm-eabi-gcc was not found." )
	endif ()
	add_subdirectory ( Drivers )
endif ()

if ( ${CMAKE_SYSTEM_NAME} STREQUAL "Darwin" AND NOT _FRONTEND_HEADLESS )
	# additional source code
	list ( APPEND app_sources
		# Apple macOS required resources
		Resources/macOS/Info.plist.in
		Resources/macOS/Einstein.icns
		Resources/macOS/Entitlements.plist
	)
endif ()

#
# ---- Common IDE setup --------------------------------------------------------
#

set_property( GLOBAL PROPERTY USE_FOLDERS ON )
source_group( TREE "${CMAKE_SOURCE_DIR}" PREFIX "Sources" FILES ${cmake_sources} )
source_group( TREE "${CMAKE_SOURCE_DIR}" PREFIX "Sources" FILES ${common_sources} )
source_group( TREE "${CMAKE_SOURCE_DIR}" PREFIX "Sources" FILES ${app_sources} )
source_group( TREE "${CMAKE_SOURCE_DIR}" PREFIX "Sources" FILES ${test_sources} )
source_group( TREE "${CMAKE_SOURCE_DIR}" PREFIX "Sources" FILES ${fluid_sources} )
if ( WIN32 )
	source_group(TREE "${CMAKE_SOURCE_DIR}" PREFIX "Sources" FILES Resources/MSWindows/Einstein.rc.in)
endif ()

#
# ---- Platform specific rules ----------------------------------------------------------
#

if ( ${CMAKE_SYSTEM_NAME} STREQUAL "Darwin" )

	if ( _FRONTEND_HEADLESS )
		add_executable ( Einstein
			${common_sources}
			${app_sources}
			${cmake_sources}
		)
	else ()
		# take care of the app icon
		set( MACOSX_BUNDLE_ICON_FILE "Einstein.icns" )
		set( MACOSX_BUNDLE_GUI_IDENTIFIER "org.messagepad.einstein" )
		set_source_files_properties (
			Resources/macOS/${MACOSX_BUNDLE_ICON_FILE}
			PROPERTIES MACOSX_PACKAGE_LOCATION "Resources"
		)

		# create the applications
		add_executable ( Einstein MACOSX_BUNDLE
			${common_sources}
			${app_sources}
			${cmake_sources}
		)
	endif ()
	if ( _FRONTEND_FLTK )
		add_library ( EinsteinFLGUI STATIC
			${fluid_sources}
		)
	endif()

	# how to compile and link
	target_compile_options( Einstein PUBLIC
		-Wall -Wextra -Wpedantic -Wno-missing-field-initializers -Werror
	)
	if ( _FRONTEND_FLTK )
		target_compile_options( EinsteinFLGUI PUBLIC
			-Wall -Wextra -Wpedantic -Wno-missing-field-initializers -Werror
		)
	endif ()
	if ( _FRONTEND_FLTK )
		target_compile_definitions ( Einstein PRIVATE
			TARGET_UI_FLTK=1 NS_BLOCK_ASSERTIONS=1
		)
	endif ()
	if ( _FRONTEND_SDL3 )
		target_compile_definitions ( Einstein PRIVATE
			TARGET_UI_SDL=1 NS_BLOCK_ASSERTIONS=1
		)
	endif ()
	if ( _FRONTEND_HEADLESS )
		target_compile_definitions ( Einstein PRIVATE
			NS_BLOCK_ASSERTIONS=1
		)
	endif ()
	if ( _FRONTEND_FLTK )
		target_compile_definitions ( EinsteinFLGUI PRIVATE
			TARGET_UI_FLTK=1 NS_BLOCK_ASSERTIONS=1
		)
	endif ()
	target_link_libraries ( Einstein
		${system_libs}
		pthread
		"-framework AddressBook"
		"-framework AudioUnit"
		"-framework AppKit"
		"-framework CoreAudio"
		"-framework Cocoa"
	)
	if ( _FRONTEND_FLTK )
		target_link_libraries ( Einstein
			EinsteinFLGUI
		)
	endif ()
	if ( _FRONTEND_SDL3 )
		target_link_libraries ( Einstein
			SDL3::SDL3-static
		)
	endif ()
	if ( _FRONTEND_FLTK )
		target_link_libraries ( EinsteinFLGUI
			fltk::images fltk::png fltk::z
		)
  	endif ()

	if ( NOT _FRONTEND_HEADLESS )
		set_target_properties ( Einstein PROPERTIES
			MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Resources/macOS/Info.plist.in"
		)
		set_target_properties ( Einstein PROPERTIES
			CPACK_BUNDLE_APPLE_ENTITLEMENTS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/macOS/Entitlements.plist"
		)
	endif ()
	if ( XCODE )
		# Fix indentation settings that are cleared by CMake at every generator call.
		add_custom_target ( FixTabSettings
			COMMAND ${CMAKE_HOME_DIRECTORY}/cmake/xcodeFixIndentation
			WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
		)
	endif ()

elseif ( UNIX AND NOT APPLE AND NOT ANDROID )

	# create the application
	add_executable ( Einstein
		${common_sources}
		${app_sources}
		${cmake_sources}
	)
	if ( _FRONTEND_FLTK )
		add_library ( EinsteinFLGUI STATIC
			${fluid_sources}
		)
	endif ()

	# how to compile and link
	target_compile_options ( Einstein PUBLIC
		-Wall -Wno-multichar -Wno-misleading-indentation -Wno-unused-result
		-Wno-missing-field-initializers # -Werror
		# Werror is disabled for testing purposes. Must reenable as soon as all Linux warnings are fixed.
	)
	if ( CMAKE_CXX_COMPILER_ID STREQUAL "GNU" )
		target_compile_options ( Einstein PUBLIC -Wno-stringop-truncation )
	endif ()
	if ( _FRONTEND_FLTK )
		target_compile_options ( EinsteinFLGUI PUBLIC
			-Wall -Wno-multichar -Wno-misleading-indentation -Wno-unused-result
			-Wno-missing-field-initializers -Werror
		)
		if ( CMAKE_CXX_COMPILER_ID STREQUAL "GNU" )
			target_compile_options ( EinsteinFLGUI PUBLIC -Wno-stringop-truncation )
		endif ()
		target_compile_definitions ( Einstein PRIVATE
			TARGET_UI_FLTK=1
		)
		target_compile_definitions ( EinsteinFLGUI PRIVATE
			TARGET_UI_FLTK=1
		)
		target_link_libraries ( Einstein
			${system_libs}
			fltk::images fltk::png fltk::z
			EinsteinFLGUI
			pthread
		)
		target_link_libraries ( EinsteinFLGUI
			fltk::images fltk::png fltk::z
		)
	elseif ( _FRONTEND_SDL3 )
		target_compile_definitions ( Einstein PRIVATE
			TARGET_UI_SDL=1
		)
		target_link_libraries ( Einstein
			${system_libs}
			SDL3::SDL3-static
			pthread
		)
	elseif ( _FRONTEND_HEADLESS )
		target_link_libraries ( Einstein
			${system_libs}
			pthread
			${CMAKE_DL_LIBS}
		)
	endif ()

	if ( HAVE_LIBFFI )
		target_include_directories ( Einstein SYSTEM PUBLIC ${ffi_incl_dir} )
		target_link_libraries ( Einstein ${ffi_lib} )
	endif ()

	if ( (_FRONTEND_FLTK OR _FRONTEND_HEADLESS) AND HAVE_PULSEAUDIO )
		target_include_directories ( Einstein SYSTEM PUBLIC ${pulse_incl} )
		target_link_libraries ( Einstein ${pulse_lib} )
	endif ()

	if ( ${CMAKE_SYSTEM_NAME} STREQUAL "OpenBSD" )
		if ( _FRONTEND_FLTK )
			# Under OpenBSD, X11 is in /usr/X11R6
			include ( FindX11 )
			if ( X11_FOUND )
				target_include_directories ( Einstein SYSTEM PUBLIC ${X11_INCLUDE_DIR} )
				target_link_libraries ( Einstein ${X11_LIBRARIES} )
			endif ()
		endif ()
	endif ()

elseif ( WIN32 )

	if ( _FRONTEND_HEADLESS )
		message( FATAL_ERROR "EINSTEIN_FRONTEND=HEADLESS is not supported on Windows." )
	endif ()

	# Create a resources file for Windows
	configure_file (
		Resources/MSWindows/Einstein.rc.in
		Einstein.rc
	)

	# create the binaries
	add_executable ( Einstein WIN32
		${common_sources} ${app_sources} ${cmake_sources} ${data}
		${CMAKE_CURRENT_BINARY_DIR}/Einstein.rc
	)
	if ( _FRONTEND_FLTK )
		add_library ( EinsteinFLGUI STATIC
			${fluid_sources}
		)
	endif ()

	# how to compile and link
	if ( MSVC )
		target_compile_options( Einstein PUBLIC "/bigobj" )
		if ( _FRONTEND_FLTK )
			target_compile_options( EinsteinFLGUI PUBLIC "/bigobj" )
		endif ()
		if ( $<CONFIG:Debug> )
			target_compile_options( Einstein PUBLIC "/ZI" )
			if ( _FRONTEND_FLTK )
			target_compile_options( EinsteinFLGUI PUBLIC "/ZI" )
			endif ()
		endif ()
	elseif ( MINGW )
		target_compile_options( Einstein PUBLIC "-Wa,-mbig-obj" )
		if ( _FRONTEND_FLTK )
			target_compile_options( EinsteinFLGUI PUBLIC "-Wa,-mbig-obj" )
		endif ()
		target_link_options( Einstein PRIVATE -static )
	endif ()
	if ( _FRONTEND_FLTK )
		target_compile_definitions ( Einstein PRIVATE
			TARGET_UI_FLTK=1
			WIN32_LEAN_AND_MEAN=1 _CRT_SECURE_NO_WARNINGS=1
		)
		target_compile_definitions ( EinsteinFLGUI PRIVATE
			TARGET_UI_FLTK=1
			WIN32_LEAN_AND_MEAN=1 _CRT_SECURE_NO_WARNINGS=1
		)
		target_link_libraries ( Einstein
			${system_libs}
			fltk::images fltk::png fltk::z
			EinsteinFLGUI
			winmm
		gdiplus
			ws2_32
		)
		target_link_libraries ( EinsteinFLGUI
			fltk::images fltk::png fltk::z
		)
	endif ()
	if ( _FRONTEND_SDL3 )
		target_compile_definitions ( Einstein PRIVATE
			TARGET_UI_SDL=1
			WIN32_LEAN_AND_MEAN=1 _CRT_SECURE_NO_WARNINGS=1
		)
		target_link_libraries ( Einstein
			${system_libs}
			SDL3::SDL3-static
			winmm
			gdiplus
			ws2_32
		)
	endif ()

elseif ( ANDROID )

	# create the applications
	add_library ( einstein SHARED
		${common_sources}
		${app_sources}
		${cmake_sources}
	)
	target_compile_definitions ( einstein PRIVATE
		TARGET_UI_SDL=1
	)
	target_link_libraries ( einstein PRIVATE
		SDL3::SDL3
		cDCL::K
	)

endif ()

# ---- Late NEWT64 Processing --------------------------------------------------

if ( NEWT64_FOUND MATCHES true )
	if ( WIN32 )
		target_include_directories ( Einstein SYSTEM PUBLIC
			${newt64_incl_path}
			${newt64_incl_path}/win
		)
		target_link_libraries ( Einstein shlwapi )
	else ()
		# On Linux/macOS, use darwin includes
		target_include_directories ( Einstein SYSTEM PUBLIC
			${newt64_incl_path}
			${newt64_incl_path}/darwin
		)
	endif ()
	target_link_libraries ( Einstein ${newt64_lib} )
	message ( STATUS "NEWT64 library at " ${newt64_lib} )
	target_compile_definitions ( Einstein PRIVATE USE_TOOLKIT=1 )
    add_dependencies( Einstein ${newt64_lib} )
endif ()

#
# ---- Einstein Platform Independent Build Instructions ------------------------
#

if ( ANDROID )

target_include_directories (
	einstein BEFORE PUBLIC
	$<TARGET_PROPERTY:cDCL::K,INTERFACE_INCLUDE_DIRECTORIES>
)
target_include_directories (
	einstein PUBLIC
	${CMAKE_SOURCE_DIR}
	${CMAKE_CURRENT_BINARY_DIR}/generated
)
target_compile_definitions ( einstein PUBLIC EINSTEIN_HAVE_GENERATED_CONFIG=1 )

else ()

target_link_libraries ( Einstein cDCL::K )
target_include_directories (
	Einstein BEFORE PUBLIC
	$<TARGET_PROPERTY:cDCL::K,INTERFACE_INCLUDE_DIRECTORIES>
)
target_include_directories (
	Einstein PUBLIC
	${CMAKE_SOURCE_DIR}
	${CMAKE_CURRENT_BINARY_DIR}/generated
	${FLTK_INCLUDE_DIRS}
)
if ( _FRONTEND_FLTK )
	target_link_libraries ( EinsteinFLGUI cDCL::K )
	target_include_directories (
		EinsteinFLGUI BEFORE PUBLIC
		$<TARGET_PROPERTY:cDCL::K,INTERFACE_INCLUDE_DIRECTORIES>
	)
	target_include_directories (
		EinsteinFLGUI PUBLIC
		${CMAKE_SOURCE_DIR}
		${CMAKE_CURRENT_BINARY_DIR}/generated
		${FLTK_INCLUDE_DIRS}
	)
endif ()

target_compile_definitions ( Einstein PUBLIC "$<$<CONFIG:DEBUG>:_DEBUG>" USE_CMAKE EINSTEIN_HAVE_GENERATED_CONFIG=1 )
if ( _FRONTEND_FLTK )
	target_compile_definitions ( EinsteinFLGUI PUBLIC "$<$<CONFIG:DEBUG>:_DEBUG>" USE_CMAKE EINSTEIN_HAVE_GENERATED_CONFIG=1 )
endif ()

endif ()

# ---- Unit Tests --------------------------------------------------------------

if ( EINSTEIN_BUILD_TESTS AND NOT ANDROID )
	include( _Tests_/EinsteinTests.cmake )
endif ()

if ( TARGET EinsteinDrivers )
	if ( TARGET Einstein )
		add_dependencies ( Einstein EinsteinDrivers )
	endif ()
	if ( TARGET einstein )
		add_dependencies ( einstein EinsteinDrivers )
	endif ()
endif ()


# ---- Generated Files ---------------------------------------------------------

set_source_files_properties (
	/app/Version_CMake.h
	PROPERTIES GENERATED TRUE
)

string ( TIMESTAMP COMPILE_TIME_YYYY "%Y" )
string ( TIMESTAMP COMPILE_TIME_MM "%m" )
string ( TIMESTAMP COMPILE_TIME_DD "%d" )

configure_file (
	${CMAKE_CURRENT_SOURCE_DIR}/app/Version_CMake.h.in
	${CMAKE_CURRENT_SOURCE_DIR}/app/Version_CMake.h
)


#
# ---- clang-format ------------------------
#

find_program(CLANG_FORMAT_EXECUTABLE
    NAMES clang-format-14 clang-format-mp-14 clang-format
    HINTS /usr/local/opt/clang-format@14/bin/ /usr/lib/llvm-14/bin/
    DOC "clang-format executable")
if(CLANG_FORMAT_EXECUTABLE)
  execute_process(COMMAND ${CLANG_FORMAT_EXECUTABLE} -version
                  OUTPUT_VARIABLE clang_format_version
                  ERROR_QUIET OUTPUT_STRIP_TRAILING_WHITESPACE)
  # Ubuntu clang-format version 13.0.1-++20220112083154+b9a243d1cac2-1~exp1~20220112203239.53
  # clang-format version 13.0.0
  # Note, Matt, Aug 2025: we are at V14 or even V17 by now.

  if(clang_format_version MATCHES ".*clang-format version ([0-9]+).*")
    string(REGEX
           REPLACE ".*clang-format version ([0-9]+).*"
                   "\\1"
                   CLANG_FORMAT_VERSION
                   "${clang_format_version}")
    list(GET clang_format_version 0 CLANG_FORMAT_VERSION_MAJOR)
  endif()
endif()

if(CLANG_FORMAT_EXECUTABLE)
  if (CLANG_FORMAT_VERSION GREATER 12)
    set(CLANG_FORMAT_FOUND TRUE)
    message(STATUS "Found clang-format at ${CLANG_FORMAT_EXECUTABLE}")
  else()
    message(WARNING "clang-format not usable, as version of ${CLANG_FORMAT_EXECUTABLE} doesn't match : ${CLANG_FORMAT_VERSION_MAJOR} < 13")
    set(CLANG_FORMAT_FOUND FALSE)
  endif()
else()
  set(CLANG_FORMAT_FOUND FALSE)
    message(WARNING "clang-format not found")
endif()

if(CLANG_FORMAT_FOUND)
    set( format_sources )
    list( APPEND format_sources ${common_sources} )
    list( APPEND format_sources ${app_sources} )
    list( APPEND format_sources ${tests_sources} )
    list( FILTER format_sources INCLUDE REGEX "\\.(h|cpp|mm|t|m)$" )

    foreach (SOURCE ${format_sources})
        get_property (SOURCE_IS_GENERATED
                      SOURCE "${SOURCE}"
                      PROPERTY GENERATED)
        get_property (SOURCE_IS_FLUID_OUTPUT
                      SOURCE "${SOURCE}"
                      PROPERTY EINSTEIN_FLUID_OUTPUT)
        if (NOT SOURCE_IS_GENERATED AND NOT SOURCE_IS_FLUID_OUTPUT)
            list (APPEND format_sources_not_generated "${SOURCE}")
        endif ()
    endforeach ()

    add_custom_target(
            clang-format-check
            COMMAND ${CLANG_FORMAT_EXECUTABLE}
            -n
            ${format_sources_not_generated}
            WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    )
    add_custom_target(
            clang-format
            COMMAND ${CLANG_FORMAT_EXECUTABLE}
            -i
            ${format_sources_not_generated}
            WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    )
endif()
