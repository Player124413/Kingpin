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
 * direct.h: MSVC's <direct.h>, as much of it as the game sources use.
 *
 * deps/navlib/g_nav_io.c includes <direct.h> for _mkdir (it writes a level's dynamic navigation into a folder); the
 * compat folder is on the include path of the game library before the system's, so that include finds this, and
 * game_compat.h turns _mkdir into mkdir.
 */
#ifndef KP_COMPAT_DIRECT_H
#define KP_COMPAT_DIRECT_H

#include <sys/stat.h>
#include <unistd.h>

#endif // KP_COMPAT_DIRECT_H
