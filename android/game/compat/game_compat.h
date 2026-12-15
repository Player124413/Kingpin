/*
Copyright (C) 2026 The Community Kingpin contributors

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

See the GNU General Public License for more details.
*/
/*
 * game_compat.h: what Kingpin's 1999 game sources need of a C library that is not MSVC 6's.
 *
 * They were written against the Windows CRT: 31 calls to stricmp, one _mkdir in the reconstructed navigation library
 * (deps/navlib's g_nav_io.c), and an <direct.h> include. None of that exists on Android, where the game library is
 * built by android/game/CMakeLists.txt: this header is force-included into every one of its sources (-include), so
 * the sources themselves stay as they were published.
 *
 * It is not compiled into the engine: the engine has Q_stricmp and never sees these names.
 */
#ifndef GAME_COMPAT_H
#define GAME_COMPAT_H

#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#ifndef _WIN32

// the Windows CRT's case-insensitive compares (q_shared.h has them as Q_stricmp, but the game library's own files
// call the CRT's name directly)
#define stricmp(s1, s2)			strcasecmp ((s1), (s2))
#define strnicmp(s1, s2, n)		strncasecmp ((s1), (s2), (n))
#define _stricmp(s1, s2)		strcasecmp ((s1), (s2))
#define _strnicmp(s1, s2, n)	strncasecmp ((s1), (s2), (n))

// <direct.h> exists here too (compat/direct.h): only _mkdir is wanted from it, for the .nav folder a level's
// dynamic navigation is written to
#define _mkdir(path)			mkdir ((path), 0755)

#endif // _WIN32

#endif // GAME_COMPAT_H
