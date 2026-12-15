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
 * android_local.h: what the Android platform layer of the engine (android/platform/) offers the rest of the engine.
 *
 * The engine proper is platform independent: sdl/vid_sdl.c makes the window, sdl/in_sdl.c reads the keyboard and the
 * mouse, sdl/snd_sdl.c plays the sound and unix/ is the POSIX side. Android adds three things on top of that:
 *
 *   - android_platform.c: the process start-up (the game folder the launcher chose, HOME, the log, the NG-GL4ES-compatible
 *     environment, the launcher's settings as cvars) and the Android-only services (logcat, the game library from
 *     the APK, quitting back to the launcher);
 *   - touch/: the on-screen controls (touch_input.c: fingers to keys and to the view; touch_draw.c: the buttons and
 *     the editor's panels; touch_config.c: the layouts on disk; touch_edit.c: the layout editor);
 *   - perf/android_perf.c: the frame-time governor (adaptive resolution), the FPS readout and the Android defaults
 *     of the performance cvars.
 *
 * Nothing here is built into a desktop engine: android/app/jni/CMakeLists.txt adds these sources with the engine
 * target, so the same tree still builds kingpin for Linux, Windows and macOS without them.
 */
#ifndef ANDROID_LOCAL_H
#define ANDROID_LOCAL_H

#include "../../qcommon/qcommon.h"
#include <stddef.h>

/* The screen: viddef is the renderer's, filled by VID_NewWindow from the window's pixel size. The touch layout is
   stored in fractions of the screen (0..1), so a phone held in either orientation, a tablet and a foldable all get
   the same reachable controls. */

/*
==========================================================================
android_platform.c
==========================================================================
*/

/* Paths of the app's own storage, from the launcher's arguments (-home, -basedir) or the defaults of the package
   (Android_DefaultPaths). Both are absolute, without a trailing slash, and exist (made when needed). */
/* q_shared.h has no bounded string copy (Q_strncpyz is not this engine's): size counts the terminator, and the
   result is terminated even when the source is cut. */
static inline void Android_CopyString (char *dest, const char *src, size_t size)
{
	if (size == 0)
		return;
	if (!src)
		src = "";
	strncpy (dest, src, size - 1);
	dest[size - 1] = 0;
}

extern char	android_home_dir[MAX_OSPATH];		// writable: configs, saves, touch layouts
extern char	android_game_dir[MAX_OSPATH];		// the folder that holds main/ (the player's Kingpin install)
extern qboolean	android_paths_ready;			// both are set: the touch layer and the log can use them

/* Before Qcommon_Init: the paths (the arguments, else the defaults), HOME, the working folder, the qualifiers of the
   app's own files, the NG-GL4ES-compatible environment and the SDL hints. Reads launcher.cfg when it is there. */
void	Android_PreInit (int *argc, char ***argv);

/* After Qcommon_Init (the cvars exist): the launcher's settings as cvars, the Android defaults of the ones it does
   not set, and the touch layer. Called from main, before the first frame. */
void	Android_PostInit (void);

/* The Android log (logcat) and, when android_log_file is 1, the same text in <home>/kingpin-android.log. */
void	Android_Log (const char *text);
extern cvar_t	*android_log_file;

/* The game library of the APK: /data/app/.../lib/<abi>/libgame.so, loaded the way unix/sys_unix.c loads the one of a
   Linux install. Used by Sys_GetGameAPI on Android. */
void	*Android_LoadGameLibrary (void);
void	 Android_UnloadGameLibrary (void);

/* Back to the launcher: the activity finishes (JNI), the process ends if it cannot. */
void	Android_QuitToLauncher (void);

/* The launcher's settings file, for the touch layer (its own values are read back from the cvars). */
const char *Android_ConfigString (const char *key, const char *def);
float		Android_ConfigFloat (const char *key, float def);
int			Android_ConfigInt (const char *key, int def);
void		Android_ConfigSet (const char *key, const char *value);	// writes launcher.cfg for the launcher's UI

/* The refresh rate of the display (Hz), 0 when unknown: the frame governor's target when the player picks "screen". */
float		Android_RefreshRate (void);

/*
==========================================================================
touch/touch.h  (declared here too: the engine includes only this header)
==========================================================================
*/

/* The touch layer, from android_platform.c's Android_PostInit (cvars, defaults, layout). */
void	Touch_Init (void);
void	Touch_Shutdown (void);

/* sdl/vid_sdl.c's pump: true when the event is the touch layer's (a finger on a control, the look area, the editor). */
qboolean Touch_Event (const void *sdlevent);

/* client/cl_scrn.c's 2D stage, before re.EndFrame: the controls, the FPS readout and the editor. */
void	Touch_Draw (void);

/* Every frame (client/cl_scrn.c calls it at the end of a frame): the frame governor's clock. */
void	Touch_Frame (void);

/* The key states the touch layer holds down: a key released on a control is released here even when the finger was
   lifted outside it. vid_restart, a menu or a console clear them too (Touch_ResetKeys). */
void	Touch_ResetKeys (void);

/* The editor is open: the game's own input is not wanted (the touch layer takes every finger) and cvars changed in
   it are not written to the layout until the player saves. */
qboolean Touch_Editing (void);

/* sdl/in_sdl.c: the view's motion from the touch layer (the accumulator IN_ReadMouse reads, in pixels) */
void	IN_SDLVirtualMotion (int dx, int dy);

/* perf/android_perf.c */
void	Android_PerfInit (void);		// the Android defaults of the performance cvars, after Qcommon_Init
void	Android_PerfFrame (void);	// once per frame: the frame time, the adaptive resolution
void	Android_PerfDraw (void);	// the FPS readout and the frame graph, in the 2D stage
qboolean Android_PerfWanted (void);	// the readout is on (r_showfps or r_perfgrap)

#endif	// ANDROID_LOCAL_H
