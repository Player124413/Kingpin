#!/bin/sh
# Kingpin: Life of Crime, Android port.
#
# Builds gl4es into app/src/main/jniLibs/arm64-v8a/libGL.so.
#
# gl4es is built in its own CMake project rather than as part of the app's: its CMakeLists.txt decides its output
# folder itself, so gradle would not find the library there. Its result is a plain libGL.so in jniLibs, which gradle
# packages like any other, and which the renderer loads (ref_gl/qgl_sdl.c) for the GL 1.x functions it was compiled
# against.
#
# Options, as gl4es' own Android build sets them:
#   -DANDROID=ON          -DANDROID -DNOX11 -DNO_GBM -DDEFAULT_ES=2
#
# USE_ANDROID_LOG is deliberately NOT set: it would send gl4es' log (its banner, what it could not translate, a shader
# that failed to build and why) to logcat, which an app cannot read - so the one thing that explains a broken picture
# on a phone would be lost. Without it gl4es writes to stdout and stderr, and the port points both at
# <home>/kingpin-android.log (android_platform.c), which the launcher's "Лог" sends.
set -eu

here=$(cd "$(dirname "$0")" && pwd)
root="$here/../.."
deps="$here/../deps"
abi=${ABI:-arm64-v8a}
api=${ANDROID_API:-21}
build="$root/build/gl4es-$abi"

if [ ! -f "$deps/gl4es/CMakeLists.txt" ]; then
	echo "android/deps/gl4es is missing: run android/scripts/fetch-deps.sh first" >&2
	exit 1
fi

: "${ANDROID_NDK_HOME:=${ANDROID_NDK_ROOT:-}}"
if [ -z "$ANDROID_NDK_HOME" ]; then
	for candidate in "$ANDROID_HOME/ndk"/* "$HOME/Android/Sdk/ndk"/*; do
		[ -f "$candidate/build/cmake/android.toolchain.cmake" ] && ANDROID_NDK_HOME=$candidate
	done
fi
if [ -z "$ANDROID_NDK_HOME" ] || [ ! -f "$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" ]; then
	echo "set ANDROID_NDK_HOME to an NDK r27 (or later) install" >&2
	exit 1
fi

echo "ndk:   $ANDROID_NDK_HOME"
echo "cmake: $(cmake --version | head -n 1)"
echo "build: $build"

cmake -S "$deps/gl4es" -B "$build" \
	-DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
	-DANDROID_ABI="$abi" \
	-DANDROID_PLATFORM="android-$api" \
	-DANDROID=ON \
	-DNOX11=ON \
	-DNO_GBM=ON \
	-DDEFAULT_ES=2 \
	-DCMAKE_BUILD_TYPE=Release

cmake --build "$build" --target GL --parallel "$(nproc 2>/dev/null || echo 4)"

# gl4es names its library libGL.so.1 (its CMakeLists.txt gives every .so that suffix), and its CMakeLists.txt puts the
# result in the source tree's lib/ folder, not the build folder: an APK wants libGL.so, so it is copied under that name
out="$here/../app/src/main/jniLibs/$abi"
mkdir -p "$out"
for candidate in "$deps/gl4es/lib/libGL.so.1" "$deps/gl4es/lib/libGL.so" \
	"$build/lib/libGL.so.1" "$build/lib/libGL.so"; do
	if [ -f "$candidate" ]; then
		cp "$candidate" "$out/libGL.so"
		echo "libGL.so -> $out/libGL.so (from $candidate)"
		exit 0
	fi
done
echo "gl4es did not produce libGL.so: looked in $deps/gl4es/lib and $build/lib" >&2
exit 1
