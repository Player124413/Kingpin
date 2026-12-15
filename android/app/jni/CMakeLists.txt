# Kingpin: Life of Crime, Android port.
#
# The app's native build (gradle's externalNativeBuild, see android/app/build.gradle): SDL3 as a subproject of its
# sources, then the engine's own CMakeLists.txt (which makes libmain.so and libref_gl.so there, KP_PLATFORM=sdl plus
# android/), then the game library (libgame.so, android/game/CMakeLists.txt) when its sources are in deps/.
#
# Every library this project builds lands in the folder gradle points the build at, and gradle packages all of them:
# libSDL3.so, libmain.so, libref_gl.so, libgame.so, and libGL.so if gl4es was built into jniLibs (it comes from a
# separate CMake run, android/scripts/build-gl4es.sh, since its own project sets output folders of its own).

cmake_minimum_required(VERSION 3.22)

project(kingpin_android LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD_REQUIRED OFF)

get_filename_component(KP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
set(KP_DEPS "${KP_ROOT}/android/deps")

# ------------------------------------------------------------------------------------------------------------ SDL3

if(NOT EXISTS "${KP_DEPS}/SDL3/CMakeLists.txt")
	message(FATAL_ERROR "SDL3's sources are not in android/deps/SDL3: run android/scripts/fetch-deps.sh")
endif()

set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
set(SDL_UNINSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory("${KP_DEPS}/SDL3" "${CMAKE_BINARY_DIR}/SDL3")

# ------------------------------------------------------------------------------------------------------------ the engine

# KP_PLATFORM=sdl is chosen by the engine's own CMakeLists.txt on Android; it also adds android/platform,
# android/touch and android/perf to the sources there
add_subdirectory("${KP_ROOT}" "${CMAKE_BINARY_DIR}/kingpin")

# ------------------------------------------------------------------------------------------------------------ the game

if(EXISTS "${KP_DEPS}/sdk/gamesrc/G_main.c")
	add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../game" "${CMAKE_BINARY_DIR}/game")
	message(STATUS "game library: android/deps/sdk/gamesrc (libgame.so)")
else()
	message(WARNING "android/deps/sdk/gamesrc is missing: the app is built without libgame.so, and the engine will "
		"not start a game (run android/scripts/fetch-deps.sh)")
endif()
