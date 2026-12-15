# Kingpin: Life of Crime, Android port.
#
# libgame.so: the game library, built from Kingpin's SDK sources (the GPL release of the game code: gamesrc/ of
# Kingpin-SDK-v1.21) plus the navigation library the SDK ships only as a Windows .lib: drFredz's reconstructed
# Kingpin_NavLib (deps/navlib), whose four g_nav*.c files fetch-deps.sh puts in gamesrc/NavLib/.
#
# The engine loads the result as libgame.so (unix/sys_unix.c, android/platform/android_platform.c) and calls
# GetGameAPI in it, as it would a gamex86.dll on Windows. The library keeps the SDK's own game_import_t gi, so it
# needs nothing from the engine at link time: only the C library and libm (~1630 symbols exported, checked with
# -Wl,--no-undefined).
#
# Three things make the 1999 sources buildable at all (fetch-deps.sh does the first two):
#   - the names are the Windows ones: G_LOCAL.H is included as "g_local.h", and half the sources are .C, which CMake
#     would compile as C++. deps/sdk/gamesrc/ is normalised on a case-sensitive file system, .C files renamed to .c;
#   - the few sources that do not compile as published (a static definition against a header's extern) are patched by
#     android/patches/game-*.patch;
#   - the CRT names they use (stricmp, _mkdir, <direct.h>) come from compat/ (game_compat.h, force-included below).
#
# The game library is 64-bit here, as it is on a 64-bit Linux build: the SDK's FOFS casts pointer offsets to int,
# which is what every 64-bit Quake II port does, and the offsets are small.

cmake_minimum_required(VERSION 3.22)

set(KP_DEPS "${CMAKE_CURRENT_SOURCE_DIR}/../deps")
set(KP_SDK "${KP_DEPS}/sdk/gamesrc")

if(NOT EXISTS "${KP_SDK}/G_main.c")
	message(FATAL_ERROR "the game sources are not in ${KP_SDK}: run android/scripts/fetch-deps.sh")
endif()
if(NOT EXISTS "${KP_SDK}/NavLib/g_nav.c")
	message(FATAL_ERROR "the navigation library is not in ${KP_SDK}/NavLib: run android/scripts/fetch-deps.sh")
endif()

file(GLOB KP_GAME_SOURCES CONFIGURE_DEPENDS
	"${KP_SDK}/*.c"
	"${KP_SDK}/NavLib/*.c")

add_library(game SHARED ${KP_GAME_SOURCES})

target_compile_definitions(game PRIVATE C_ONLY)
target_include_directories(game PRIVATE
	"${CMAKE_CURRENT_SOURCE_DIR}/compat"
	"${KP_SDK}"
	"${KP_SDK}/NavLib")

# the sources are the 1999 C the compiler of the day accepted: gnu89 keeps a current clang from rejecting what MSVC 6
# allowed, -fcommon is for their tentative definitions, and game_compat.h (force-included) gives them the Windows CRT
# names they call. Their warnings are meaningless, and number in the thousands
target_compile_options(game PRIVATE
	-w -fcommon -fno-strict-aliasing -std=gnu89
	-include "${CMAKE_CURRENT_SOURCE_DIR}/compat/game_compat.h")

set_target_properties(game PROPERTIES PREFIX "lib" OUTPUT_NAME "game")

if(NOT "${CMAKE_C_FLAGS}" MATCHES "-fsanitize")
	# the library may only take the C library and libm from the system: a missing piece would otherwise show up as a
	# crash in the middle of a match
	target_link_options(game PRIVATE LINKER:--no-undefined)
	target_link_libraries(game PRIVATE m)
endif()
