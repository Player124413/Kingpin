# Kingpin: Life of Crime, Android port.
#
# libgame.so: the game library, built from Kingpin's SDK sources (the GPL release of the game code: gamesrc/ of
# Kingpin-SDK-v1.21) with the bot navigation library beside them. The engine loads it as libgame.so
# (unix/sys_unix.c, android/platform/android_platform.c) like ref_gl.so, and calls GetGameAPI in it.
#
# The sources are the 1999 PC ones: C_ONLY keeps the x86 assembly out (Q_SHARED.C and the maths in it have C paths),
# and the SDK's own game_import_t gi lives in the library, so nothing has to come from the engine at link time.
# What does not compile as-is with a current clang is patched by the patches in android/patches/ (game-*.patch), which
# fetch-deps.sh applies when there are any.

cmake_minimum_required(VERSION 3.22)

set(KP_DEPS "${CMAKE_CURRENT_SOURCE_DIR}/../deps")
set(KP_SDK "${KP_DEPS}/sdk/gamesrc")

if(NOT EXISTS "${KP_SDK}/G_main.c")
	message(FATAL_ERROR "the game sources are not in ${KP_SDK}: run android/scripts/fetch-deps.sh")
endif()

file(GLOB KP_GAME_SOURCES CONFIGURE_DEPENDS
	"${KP_SDK}/*.c"
	"${KP_SDK}/NavLib/*.c")

add_library(game SHARED ${KP_GAME_SOURCES})

target_compile_definitions(game PRIVATE C_ONLY)
target_include_directories(game PRIVATE "${KP_SDK}" "${KP_SDK}/NavLib")

# the 1999 code warns about everything and means none of it
target_compile_options(game PRIVATE -w -fcommon -fno-strict-aliasing)
set_target_properties(game PROPERTIES PREFIX "lib" OUTPUT_NAME "game")

if(NOT "${CMAKE_C_FLAGS}" MATCHES "-fsanitize")
	# the library may only take the C library and libm from the system: a missing piece would otherwise show up as a
	# crash in the middle of a match
	target_link_options(game PRIVATE LINKER:--no-undefined)
endif()
