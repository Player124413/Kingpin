#!/bin/sh
# Kingpin: Life of Crime, Android port.
#
# Puts the four things the APK is built from that are not in this repository into android/deps/:
#
#   SDL3       libsdl-org/SDL, the 3.2 branch: the window, input, sound and GL context on the phone
#   ng-gl4es   NG-GL4ES: libGL.so, a GL compatibility layer on top of Android GLES
#   sdk        Kingpin-SDK-v1.21: the game sources (gamesrc/), the GPL release of Kingpin's game code
#   navlib     drFredz/Kingpin_NavLib: the navigation system, which the SDK ships only as a Windows NavLib.lib and
#              whose own repository has the four g_nav*.c files the game library needs
#
# Then it makes the SDK's sources usable on a case-sensitive file system (G_LOCAL.H is included as "g_local.h", and
# 29 of them are .C), puts the navigation library inside gamesrc/NavLib where the SDK's own build has it, and applies
# android/patches/game-*.patch.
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
		git -C "$deps/$name" fetch --depth 1 origin "$ref" &&
			git -C "$deps/$name" checkout --force FETCH_HEAD ||
			git -C "$deps/$name" fetch --depth 1 origin HEAD
	else
		echo "== $name: cloning $url ($ref)"
		# a ref that has been renamed or removed falls back to the repository's own default branch
		git clone --depth 1 --branch "$ref" "$url" "$deps/$name" 2>/dev/null ||
			git clone --depth 1 "$url" "$deps/$name"
	fi
}

# 3.2.30 is the newest 3.2 patch release: 3.2.12 is the first the engine accepts (whole-click wheel events)
clone SDL3  https://github.com/libsdl-org/SDL.git                release-3.2.30
# NG-GL4ES version pinned to the revision used by sandstranger/com.mobilerpgpack.phone.
ng_gl4es_rev=a5fa799f7ec2a3c5e6f07699970c3fadbaba75b3
if [ -d "$deps/ng-gl4es/.git" ]; then
	echo "== ng-gl4es: updating to $ng_gl4es_rev"
	git -C "$deps/ng-gl4es" fetch --depth 1 origin "$ng_gl4es_rev"
	git -C "$deps/ng-gl4es" checkout --force --detach FETCH_HEAD
else
	echo "== ng-gl4es: cloning NG-GL4ES at $ng_gl4es_rev"
	git clone --depth 1 https://github.com/sandstranger/NG-GL4ES.git "$deps/ng-gl4es"
	git -C "$deps/ng-gl4es" fetch --depth 1 origin "$ng_gl4es_rev"
	git -C "$deps/ng-gl4es" checkout --force --detach FETCH_HEAD
fi
git -C "$deps/ng-gl4es" submodule update --init --recursive --depth 1
# The host SDL context owns the Android EGLDisplay; the upstream pbuffer probe calls eglTerminate on that display.
# Android's wrapper must probe the current SDL context and must not tear down EGL after initialization.
echo "== ng-gl4es: use SDL-owned Android EGL context"
git -C "$deps/ng-gl4es" apply "$here/../patches/ng-gl4es-android-host-context.patch"

clone sdk   https://github.com/QuakeTools/Kingpin-SDK-v1.21.git  master
clone navlib https://github.com/drFredz/Kingpin_NavLib.git       main

# ------------------------------------------------------------------------------------------------- the game sources

sdk_src="$deps/sdk/gamesrc"

# the navigation library goes where the SDK's own project keeps it: gamesrc/NavLib. Its four sources include the game's
# g_local.h and are compiled as part of the game library (android/game/CMakeLists.txt)
echo "== navlib: into gamesrc/NavLib"
mkdir -p "$sdk_src/NavLib"
cp "$deps"/navlib/*.c "$sdk_src/NavLib/"

# the names, for a case-sensitive file system: the sources include their headers in both cases (G_LOCAL.H is
# "g_local.h" in most of them, "G_LOCAL.H" in a few), and 29 of the sources are .C, which CMake would compile as C++
# and which the game GUI builds as C
echo "== sdk: file names"
cd "$sdk_src"
for f in *.H *.h; do
	[ -e "$f" ] || continue
	lower=$(printf '%s' "$f" | tr 'A-Z' 'a-z')
	upper=$(printf '%s' "$f" | tr 'a-z' 'A-Z')
	[ -e "$lower" ] || { ln -s "$f" "$lower" 2>/dev/null || cp "$f" "$lower"; }
	[ -e "$upper" ] || { ln -s "$f" "$upper" 2>/dev/null || cp "$f" "$upper"; }
done
for f in *.C; do
	[ -e "$f" ] || continue
	lower=$(printf '%s' "$f" | sed 's/\.C$/.c/')
	[ -e "$lower" ] || mv "$f" "$lower"
done

# the few sources that do not compile as published: a static definition that contradicts a header's extern
for patch in "$here"/../patches/game-*.patch; do
	[ -e "$patch" ] || continue
	echo "== $(basename "$patch")"
	git -C "$deps/sdk" apply --ignore-whitespace "$patch" 2>/dev/null ||
		echo "   (already applied)"
done

echo
echo "deps ready in $deps"
