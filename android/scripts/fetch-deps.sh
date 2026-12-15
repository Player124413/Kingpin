#!/bin/sh
# Kingpin: Life of Crime, Android port.
#
# Puts the four things the APK is built from that are not in this repository into android/deps/:
#
#   SDL3       libsdl-org/SDL, the 3.2 branch: the window, input, sound and GL context on the phone
#   gl4es      ptitSeb/gl4es: libGL.so, OpenGL 1.x on top of the phone's OpenGL ES 2.0 (the renderer is GL 1.x code)
#   sdk        Kingpin-SDK-v1.21: the game sources (gamesrc/), the GPL release of Kingpin's game code
#   navlib     drFredz/Kingpin_NavLib: the bots' navigation, which the SDK's sources expect beside them
#
# Re-running it updates what is already there. Nothing here is committed: deps/ is ignored.
set -eu

here=$(cd "$(dirname "$0")" && pwd)
deps="$here/../deps"
mkdir -p "$deps"

clone()
{
	name=$1
	url=$2
	ref=$3
	if [ -d "$deps/$name/.git" ]; then
		echo "== $name: updating"
		git -C "$deps/$name" fetch --depth 1 origin "$ref"
		git -C "$deps/$name" checkout --force FETCH_HEAD
	else
		echo "== $name: cloning $url ($ref)"
		git clone --depth 1 --branch "$ref" "$url" "$deps/$name"
	fi
}

# 3.2.30 is the newest 3.2 patch release: 3.2.12 is the first the engine accepts (whole-click wheel events)
clone SDL3  https://github.com/libsdl-org/SDL.git                    release-3.2.30
clone gl4es https://github.com/ptitSeb/gl4es.git                     master
clone sdk   https://github.com/QuakeTools/Kingpin-SDK-v1.21.git      master

# the navigation library goes inside the SDK's sources, where their includes look for it
if [ ! -d "$deps/sdk/gamesrc/NavLib" ] || [ -z "$(ls -A "$deps/sdk/gamesrc/NavLib" 2>/dev/null)" ]; then
	clone navlib https://github.com/drFredz/Kingpin_NavLib.git master
	echo "== navlib: into the SDK's gamesrc/NavLib"
	mkdir -p "$deps/sdk/gamesrc/NavLib"
	cp "$deps"/navlib/*.c "$deps"/navlib/*.h "$deps/sdk/gamesrc/NavLib/" 2>/dev/null || true
fi

# the SDK's 1999 sources need a few fixes to compile with a current clang: applied here, in deps/, so the patches stay
# readable beside the port (android/patches/game-*.patch)
for patch in "$here"/../patches/game-*.patch; do
	[ -e "$patch" ] || continue
	echo "== $(basename "$patch")"
	git -C "$deps/sdk" apply --ignore-whitespace "$patch" 2>/dev/null ||
		echo "   (already applied)"
done

echo
echo "deps ready in $deps"
