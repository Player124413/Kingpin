#!/bin/sh
# Kingpin: Life of Crime, Android port.
#
# Builds the pinned NG-GL4ES compatibility library and packages it as libGL.so, the name ref_gl loads.
# NG-GL4ES is built separately from the app because its CMake project owns its target and output paths.
set -eu

here=$(cd "$(dirname "$0")" && pwd)
root="$here/../.."
deps="$here/../deps"
abi=${ABI:-arm64-v8a}
api=${ANDROID_API:-21}
build="$root/build/ng-gl4es-$abi"
source="$deps/ng-gl4es"

if [ ! -f "$source/CMakeLists.txt" ] || [ ! -f "$source/3rdparty/glslang/CMakeLists.txt" ]; then
	echo "android/deps/ng-gl4es is missing or its source submodules are not initialized: run android/scripts/fetch-deps.sh first" >&2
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

echo "NG-GL4ES: $(git -C "$source" rev-parse --short HEAD)"
echo "ndk:       $ANDROID_NDK_HOME"
echo "cmake:     $(cmake --version | head -n 1)"
echo "build:     $build"

# SDL owns the Android EGL display/context. Build NG-GL4ES without EGL management so capability probing uses SDL's
# current context instead of creating/destroying a pbuffer and calling eglTerminate on SDL's display.
cmake -S "$source" -B "$build" \
	-DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
	-DANDROID_ABI="$abi" \
	-DANDROID_PLATFORM="android-$api" \
	-DANDROID=ON \
	-DNOX11=ON \
	-DNO_GBM=ON \
	-DCMAKE_C_FLAGS=-DNOEGL \
	-DCMAKE_CXX_FLAGS=-DNOEGL \
	-DCMAKE_BUILD_TYPE=Release

cmake --build "$build" --target ng_gl4es --parallel "$(nproc 2>/dev/null || echo 4)"

# ref_gl expects libGL.so and obtains the compatibility entry points with dlsym from that library's handle.
out="$here/../app/src/main/jniLibs/$abi"
mkdir -p "$out"
for candidate in "$build/libng_gl4es.so" "$build/lib/libng_gl4es.so"; do
	if [ -f "$candidate" ]; then
		python3 - "$root/ref_gl/qgl_funcs.h" "$candidate" <<'PY'
import re
import subprocess
import sys

header, library = sys.argv[1:]
source = open(header, encoding="utf-8").read()
required = {"gl" + name for name in re.findall(r"^QGL_(?:PROC|FUNC)\(\s*[^,]+,\s*(\w+)", source, re.M)}
required.update({"initializeGL4ESData", "initialize_gl4es", "close_gl4es"})
output = subprocess.check_output(["nm", "-D", "--defined-only", library], text=True)
exports = {line.split()[-1] for line in output.splitlines() if line.split()}
missing = sorted(required - exports)
if missing:
    print("NG-GL4ES is missing QGL/runtime exports:", ", ".join(missing), file=sys.stderr)
    sys.exit(1)
print(f"verified {len(required)} NG-GL4ES QGL/runtime exports")
PY
		cp "$candidate" "$out/libGL.so"
		echo "libGL.so -> $out/libGL.so (NG-GL4ES $candidate)"
		exit 0
	fi
done
echo "NG-GL4ES did not produce libng_gl4es.so: looked in $build and $build/lib" >&2
exit 1
