#!/bin/sh
# Kingpin: Life of Crime, Android port.
#
# Builds the APK: dependencies (once), gl4es (once per gl4es checkout), then gradle.
#
#   android/scripts/build.sh            debug APK, installable with adb install
#   android/scripts/build.sh release    release APK, signed with the machine's debug key
#   android/scripts/build.sh clean      removes the build folders (deps stay)
#
# Environment: ANDROID_HOME (or ANDROID_SDK_ROOT) and ANDROID_NDK_HOME, or an SDK found by gradle itself.
set -eu

here=$(cd "$(dirname "$0")" && pwd)
root="$here/../.."
mode=${1:-debug}

if [ "$mode" = "clean" ]; then
	rm -rf "$root/build" "$here/../.gradle" "$here/../app/.cxx" "$here/../app/build" "$here/../build"
	echo "cleaned"
	exit 0
fi

if [ ! -d "$here/../deps/sdk/gamesrc" ]; then
	"$here/fetch-deps.sh"
fi

if [ ! -f "$here/../app/src/main/jniLibs/arm64-v8a/libGL.so" ]; then
	"$here/build-gl4es.sh"
fi

cd "$here/.."
if [ -x "./gradlew" ]; then
	gradle_cmd="./gradlew"
else
	gradle_cmd=gradle
fi

case "$mode" in
	debug)   "$gradle_cmd" :app:assembleDebug ;;
	release) "$gradle_cmd" :app:assembleRelease ;;
	*) echo "usage: $0 [debug|release|clean]" >&2; exit 2 ;;
esac

echo
echo "APK: $(find app/build/outputs/apk -name '*.apk' 2>/dev/null | head -n 1)"
