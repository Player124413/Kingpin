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
 * android_platform.c: the process start-up of the Android port.
 *
 * The launcher (Java, android/app/src/main/java/com/kingpin/lifeofcrime/LauncherActivity.java) decides where the game
 * data is and how the game should run, writes launcher.cfg and starts the game activity, which passes the folder as a
 * command line ("-basedir <folder>") the way a desktop player would. This file turns all that into the environment the
 * engine expects:
 *
 *   - the game folder becomes the working folder (the engine's basedir is ".", so main/ is where the player's data
 *     is), and HOME becomes the app's own storage (Sys_HomeDir: <home>/.kingpin, saves, config.cfg, the crash log);
 *   - the GL4ES variables are set before anything loads the renderer: the renderer is OpenGL 1.x and the phone offers
 *     GLES, so gl4es (libGL.so beside the engine in the APK) is the OpenGL the renderer talks to;
 *   - the SDL hints that matter on a phone (raw finger events, no mouse synthesized from touch, the back button kept
 *     for the game, both landscape orientations);
 *   - launcher.cfg is read into a small table the rest of the port uses, and applied as cvars after Qcommon_Init.
 *
 * Everything is guarded by __ANDROID__ in the engine's own files; a desktop build never compiles this folder.
 */
#include "../platform/android_local.h"
#include "../../client/client.h"
#include "../../client/cl_sys.h"
#include "../../client/keys.h"
#include <SDL3/SDL.h>
#include <android/log.h>
#include "kp_build.h"			// build\gen: KP_RELEASE and the commit, as the log and the session file say them
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

char		android_home_dir[MAX_OSPATH];
char		android_game_dir[MAX_OSPATH];
qboolean	android_paths_ready;

cvar_t		*android_log_file;

#define ANDROID_LOG_TAG		"Kingpin"
#define ANDROID_CONFIG_NAME	"launcher.cfg"

/*
==========================================================================

The launcher's settings (launcher.cfg)

Plain "key value" lines, one per line, '#' starts a comment. The launcher writes it; the game reads it here and writes
the values it changes in its own settings back (Android_ConfigSet), so both sides always see the player's choices.

==========================================================================
*/

#define ANDROID_CONFIG_MAX	64

static struct
{
	char	key[32];
	char	value[192];
} android_config[ANDROID_CONFIG_MAX];
static int android_config_count;

static void Android_ConfigParseLine (char *line)
{
	char	*key, *value, *end;

	if ((key = line) == NULL)
		return;
	while (*key == ' ' || *key == '\t')
		key++;
	if (!*key || *key == '#' || *key == ';')
		return;
	if ((value = strpbrk (key, " \t=")) == NULL)
		return;
	*value++ = 0;
	while (*value == ' ' || *value == '\t' || *value == '=')
		value++;
	if ((end = value + strlen (value)) > value)
	{
		while (end > value && (end[-1] == '\n' || end[-1] == '\r' || end[-1] == ' ' || end[-1] == '\t'))
			*--end = 0;
	}
	if (!*key || strlen (key) >= sizeof (android_config[0].key))
		return;
	if (android_config_count < ANDROID_CONFIG_MAX)
	{
		Android_CopyString (android_config[android_config_count].key, key, sizeof (android_config[0].key));
		Android_CopyString (android_config[android_config_count].value, value, sizeof (android_config[0].value));
		android_config_count++;
	}
}

static void Android_ConfigLoad (void)
{
	char	path[MAX_OSPATH], line[512];
	FILE	*fp;

	android_config_count = 0;
	if (!android_home_dir[0])
		return;
	Com_sprintf (path, sizeof(path), "%s/" ANDROID_CONFIG_NAME, android_home_dir);
	if ((fp = fopen (path, "r")) == NULL)
		return;
	while (fgets (line, sizeof(line), fp) != NULL)
		Android_ConfigParseLine (line);
	fclose (fp);
}

static const char *Android_ConfigFind (const char *key)
{
	int		i;

	for (i = 0; i < android_config_count; i++)
		if (!Q_stricmp (android_config[i].key, (char *) key))
			return android_config[i].value;
	return NULL;
}

const char *Android_ConfigString (const char *key, const char *def)
{
	const char	*v = Android_ConfigFind (key);

	return v && *v ? v : def;
}

float Android_ConfigFloat (const char *key, float def)
{
	const char	*v = Android_ConfigFind (key);

	return v && *v ? (float) atof (v) : def;
}

int Android_ConfigInt (const char *key, int def)
{
	const char	*v = Android_ConfigFind (key);

	return v && *v ? atoi (v) : def;
}

/* Writes the whole table back: the launcher reads the same keys it wrote, so a value the game changes must not be
   lost when the player next starts the game from the launcher. */
void Android_ConfigSet (const char *key, const char *value)
{
	int		i;

	for (i = 0; i < android_config_count; i++)
	{
		if (!Q_stricmp (android_config[i].key, (char *) key))
		{
			Android_CopyString (android_config[i].value, value, sizeof (android_config[0].value));
			break;
		}
	}
	if (i == android_config_count && android_config_count < ANDROID_CONFIG_MAX)
	{
		Android_CopyString (android_config[android_config_count].key, key, sizeof (android_config[0].key));
		Android_CopyString (android_config[android_config_count].value, value, sizeof (android_config[0].value));
		android_config_count++;
	}
}

/* The file on disk, made of the table (the launcher's comment lines are not kept: it writes its own header). */
static void Android_ConfigSave (void)
{
	char	path[MAX_OSPATH], temp[MAX_OSPATH];
	FILE	*fp;
	int		i;

	if (!android_home_dir[0])
		return;
	Com_sprintf (path, sizeof(path), "%s/" ANDROID_CONFIG_NAME, android_home_dir);
	Com_sprintf (temp, sizeof(temp), "%s.tmp", path);
	if ((fp = fopen (temp, "w")) == NULL)
		return;
	fprintf (fp, "# Kingpin: Life of Crime, Android port\n# Written by the game and by the launcher; both read it.\n");
	for (i = 0; i < android_config_count; i++)
		fprintf (fp, "%s %s\n", android_config[i].key, android_config[i].value);
	if (fclose (fp) == 0)
		rename (temp, path);
}

/*
==========================================================================

The log: logcat, and <home>/kingpin-android.log (android_log_file, 1 by default)

The file matters more than the logcat here: a phone cannot be asked for its logcat, so the log the player can send
(LauncherActivity's "Лог") is this file, the engine's own (.kingpin/last-run.log) and the crash reports. The file
starts a run empty; it says how the run ended only when the ending is an error, and <home>/session.run, which the game
removes when it quits normally, is what the launcher reads to know that it should ask for the log at all.

stdout and stderr go into the file too (dup2), so what a library prints - SDL, the GLES driver's own chatter, the C
runtime's message before an abort - is in it as well.

==========================================================================
*/

static FILE	*android_log_fp;
static qboolean android_log_captured;		// stdout and stderr point at the file

#define ANDROID_LOG_LIMIT	(4 * 1024 * 1024)	// a run's log stops here: a phone has a small flash, and a log is for one run

static void Android_LogOpen (void)
{
	char	path[MAX_OSPATH];

	if (android_log_fp || !android_home_dir[0])
		return;
	Com_sprintf (path, sizeof(path), "%s/kingpin-android.log", android_home_dir);
	android_log_fp = fopen (path, "w");
}

/* the process's own output into the log file: called once, right after the file is made, before SDL starts */
static void Android_CaptureStdio (void)
{
	int		fd;

	if (android_log_captured || !android_log_fp)
		return;
	android_log_captured = true;
	fd = fileno (android_log_fp);
	if (fd < 0)
		return;
	fflush (stdout);
	fflush (stderr);
	/* line buffered: a crash keeps the last lines the library wrote, and a run does not fill the buffer between reads */
	setvbuf (stdout, NULL, _IOLBF, 0600);
	setvbuf (stderr, NULL, _IOLBF, 0);
	dup2 (fd, STDOUT_FILENO);
	dup2 (fd, STDERR_FILENO);
}

void Android_Log (const char *text)
{
	if (!text)
		return;
	__android_log_write (ANDROID_LOG_INFO, ANDROID_LOG_TAG, text);
	if (android_log_file && !android_log_file->value)
		return;						// the player turned the file off (android_log_file 0), logcat still has it
	if (!android_log_fp)
		Android_LogOpen ();
	if (!android_log_fp)
		return;
	if (ftell (android_log_fp) > ANDROID_LOG_LIMIT)
		return;
	fputs (text, android_log_fp);
	fflush (android_log_fp);
}

/* SDL's own log (SDL_Log, and what SDL reports about the video and audio devices) into the same file */
static void Android_SDLLog (void *userdata, int category, SDL_LogPriority priority, const char *message)
{
	static const char	*const names[] = { "verbose", "debug", "info", "warn", "error", "critical" };
	const char				*name = priority >= 0 && priority < (int)(sizeof(names) / sizeof(names[0])) ? names[priority] : "?";
	char					line[1600];

	(void) userdata;
	(void) category;
	SDL_snprintf (line, sizeof(line), "SDL: %s: %s\n", name, message ? message : "");
	Android_Log (line);
}

/*
================
Android_SessionBegin / Android_SessionEnd

<home>/session.run: the game writes it when it starts and removes it when it quits. The launcher finds it still there
after a run that ended in an error or a crash, and offers the log instead of letting the player wonder.
================
*/
static void Android_SessionPath (char *path, int size)
{
	Com_sprintf (path, size, "%s/session.run", android_home_dir);
}

static void Android_SessionBegin (void)
{
	char	path[MAX_OSPATH];
	FILE	*fp;

	if (!android_home_dir[0])
		return;
	Android_SessionPath (path, sizeof(path));
	if ((fp = fopen (path, "w")) != NULL)
	{
		char	when[64];
		time_t	now = time (NULL);

		strftime (when, sizeof(when), "%Y-%m-%d %H:%M:%S", localtime (&now));
		fprintf (fp, "started %s\nbuild %s+%s\n", when, KP_RELEASE, KP_BUILD_REVISION);
		fclose (fp);
	}
}

static void Android_SessionEnd (void)
{
	char	path[MAX_OSPATH];

	if (!android_home_dir[0])
		return;
	Android_SessionPath (path, sizeof(path));
	remove (path);
}

/*
==========================================================================

Paths

The launcher passes the game folder as "-basedir <folder>". When a player starts the game from the recents list, or
from an old shortcut, there are no arguments: then the folder the launcher recorded is used, else Kingpin/ on the
shared storage (where a player would copy the game), else Kingpin/ in the app's own storage (what the launcher's
"import" writes).

==========================================================================
*/

static qboolean Android_DirExists (const char *path)
{
	struct stat	st;

	return path && *path && stat (path, &st) == 0 && S_ISDIR (st.st_mode);
}

/* mkdir -p, for the home folder (the game's own folders are made by the engine) */
static void Android_MakeDirs (const char *path)
{
	char	temp[MAX_OSPATH];
	char	*p;
	size_t	len;

	Android_CopyString (temp, path, sizeof(temp));
	len = strlen (temp);
	while (len > 1 && temp[len - 1] == '/')
		temp[--len] = 0;
	for (p = temp + 1; *p; p++)
	{
		if (*p != '/')
			continue;
		*p = 0;
		mkdir (temp, 0770);
		*p = '/';
	}
	mkdir (temp, 0770);
}

/* A folder is a Kingpin install when it has main/ with the pak files (or the launcher's own marker). */
static qboolean Android_IsGameDir (const char *path)
{
	char	temp[MAX_OSPATH];
	FILE	*fp;

	if (!Android_DirExists (path))
		return false;
	Com_sprintf (temp, sizeof(temp), "%s/main", path);
	if (!Android_DirExists (temp))
		return false;
	Com_sprintf (temp, sizeof(temp), "%s/main/pak0.pak", path);
	if ((fp = fopen (temp, "rb")) != NULL)
	{
		fclose (fp);
		return true;
	}
	/* the launcher's import may be of a folder whose paks are named otherwise (a GOG or Steam install): main/ alone
	   is what the engine needs, so anything inside it counts */
	Com_sprintf (temp, sizeof(temp), "%s/main", path);
	{
		DIR			*dir;
		struct dirent	*ent;

		if ((dir = opendir (temp)) != NULL)
		{
			while ((ent = readdir (dir)) != NULL)
			{
				if (ent->d_name[0] == '.')
					continue;
				closedir (dir);
				return true;
			}
			closedir (dir);
		}
	}
	return false;
}

/* <home>: the -home argument, else the app's internal storage. First of all, because launcher.cfg lives in it */
static void Android_ResolveHome (void)
{
	const char	*internal = SDL_GetAndroidInternalStoragePath ();

	if (!android_home_dir[0])
	{
		if (internal && *internal)
			Com_sprintf (android_home_dir, sizeof(android_home_dir), "%s/home", internal);
		else
			Com_sprintf (android_home_dir, sizeof(android_home_dir), "%s", "/data/local/tmp/kingpin");
	}
	Android_MakeDirs (android_home_dir);
}

/*
The game folder: the -basedir argument, else the folder the launcher recorded in launcher.cfg (its basedir: what the
player picked, or the copy an import made), else Kingpin/ on the shared storage, else Kingpin/ in the app's own.

Called after Android_ConfigLoad: the recorded folder is in that file, and a start that reads it afterwards is a start
that plays an empty folder - which is what "Couldn't load pics/colormap.pcx" was, with the game sitting in Download
all along.
*/
static void Android_ResolveGameDir (void)
{
	const char	*internal;
	char		external[MAX_OSPATH];

	internal = SDL_GetAndroidInternalStoragePath ();

	if (android_game_dir[0])
		return;						// -basedir: the launcher's choice for this run, not to be second-guessed

	/* the launcher's recorded folder */
	{
		const char	*recorded = Android_ConfigString ("basedir", NULL);

		if (recorded && recorded[0])
			Android_CopyString (android_game_dir, recorded, sizeof(android_game_dir));
	}
	if (Android_IsGameDir (android_game_dir))
		return;
	if (android_game_dir[0])
	{
		char	line[MAX_OSPATH + 64];

		Com_sprintf (line, sizeof(line), "android: launcher.cfg basedir=%s has no main/ to play: looking further\n",
			android_game_dir);
		Android_Log (line);
	}

	/* the shared storage, where a player copies the game */
	{
		const char	*shared = SDL_GetAndroidExternalStoragePath ();

		external[0] = 0;
		if (shared)
			Android_CopyString (external, shared, sizeof(external));
	}
	if (external[0])
	{
		char	try[MAX_OSPATH];

		Com_sprintf (try, sizeof(try), "%s/Kingpin", external);
		if (Android_IsGameDir (try))
		{
			Android_CopyString (android_game_dir, try, sizeof(android_game_dir));
			return;
		}
		Com_sprintf (try, sizeof(try), "%s/kingpin", external);
		if (Android_IsGameDir (try))
		{
			Android_CopyString (android_game_dir, try, sizeof(android_game_dir));
			return;
		}
	}

	/* the app's own storage (an imported copy, or nothing yet: the engine then says what is missing) */
	if (internal && *internal)
		Com_sprintf (android_game_dir, sizeof(android_game_dir), "%s/Kingpin", internal);
	else
		Android_CopyString (android_game_dir, android_home_dir, sizeof(android_game_dir));
}

/* The command line the launcher passes: -basedir <folder> -home <folder>. Parsed here and taken out of argv, so the
   engine's own argument handling (COM_InitArgv) never sees them. */
static void Android_ParseArgs (int *argc, char ***argv)
{
	int		i, out = 1;
	char	**av = *argv;

	for (i = 1; i < *argc; i++)
	{
		if (!strcmp (av[i], "-basedir") && i + 1 < *argc)
			Android_CopyString (android_game_dir, av[++i], sizeof(android_game_dir));
		else if (!strcmp (av[i], "-home") && i + 1 < *argc)
			Android_CopyString (android_home_dir, av[++i], sizeof(android_home_dir));
		else
			av[out++] = av[i];
	}
	av[out] = NULL;
	*argc = out;
}

/*
==========================================================================

The GL4ES environment

The renderer (ref_gl) is OpenGL 1.x with ARB multitexture, as the game's own ref_gl.dll was, and it loads its entry
points from a library named by gl_driver ("libGL.so": gl4es, shipped in the APK's lib folder). gl4es turns them into
GLES 2/3 calls. Its behaviour comes from these variables, which must be set before the library is loaded.

Quality presets come from the launcher (gl4es_mipmap, gl4es_shrink); GL4ES draw merging is temporarily forced off as a
compatibility baseline while investigating device-specific rendering/crash reports.

==========================================================================
*/

static void Android_SetEnv (const char *name, const char *value)
{
	if (value && *value)
		setenv (name, value, 1);
}

static void Android_SetGL4ESEnvironment (void)
{
	char	buf[32];

	/* GLES 2.0 backend: every phone since 2012 has it, and it is what gl4es is fastest with. It is also a
	   requirement of the next line: GLSL shaders are what gl4es implements the GL 2.1 API with */
	Android_SetEnv ("LIBGL_ES", "2");
	/* the OpenGL the game is told it has: 2.1 with GLSL 1.20, which is what the renderer's GL layer needs (ref_gl's
	   GLC_Init: "OpenGL 2.1 with GLSL 1.20 is required" stops R_Init - a black screen - on anything less; 15 is
	   gl4es's fixed-function-only mode, and glGetString (GL_SHADING_LANGUAGE_VERSION) is empty there). The renderer
	   builds its programs itself, and gl4es translates them to GLES 2.0 (shaderconv.c) */
	Android_SetEnv ("LIBGL_GL", Android_ConfigString ("gl4es_gl", "21"));
	/* no banner, no "not found" lines in logcat unless the player asked for them */
	Android_SetEnv ("LIBGL_NOBANNER", "1");
	Android_SetEnv ("LIBGL_SILENTSTUB", Android_ConfigInt ("gl4es_verbose", 0) ? "0" : "1");
	Android_SetEnv ("LIBGL_NOERROR", "1");
	/* Keep GL4ES draw merging off as a controlled compatibility baseline during Android rendering diagnostics.
	 * This isolates one optional GL4ES feature; it is not a proven fix for the reported crash or graphics issues. */
	Android_SetEnv ("LIBGL_BATCH", "0");
	/* Ask GL4ES to append its own native backtrace if its signal handler catches a crash. */
	Android_SetEnv ("LIBGL_STACKTRACE", "1");
	/* vsync is SDL's (gl_swapinterval): gl4es must not wait a second time */
	Android_SetEnv ("LIBGL_VSYNC", "0");
	/* the GPU's own depth buffer setup, and no 16-bit texture downsampling of compressed textures: Kingpin's textures
	   are uncompressed TGAs, but the launcher's "low" preset shrinks them below */
	Android_SetEnv ("LIBGL_NODOWNSAMPLING", "1");
	Android_SetEnv ("LIBGL_AVOID16BITS", "0");
	/* mipmaps: 0 as the driver, 3 to drop them entirely (faster, aliased), from the launcher's texture quality */
	switch (Android_ConfigInt ("gl4es_mipmap", 0))
	{
	case 3:		Android_SetEnv ("LIBGL_MIPMAP", "3");		break;
	case 6:		Android_SetEnv ("LIBGL_MIPMAP", "6");		break;
	default:	Android_SetEnv ("LIBGL_MIPMAP", "0");		break;
	}
	/* texture shrinking: 0 keeps the artwork as it is, the higher presets halve the big ones (memory and bandwidth) */
	Com_sprintf (buf, sizeof(buf), "%d", Android_ConfigInt ("gl4es_shrink", 0));
	Android_SetEnv ("LIBGL_SHRINK", buf);
	/* the wrapper's own framebuffer: not used (the engine's resolution scale is r_render_scale in ref_gl) */
	Android_SetEnv ("LIBGL_FBO", Android_ConfigString ("gl4es_fbo", ""));
	Android_SetEnv ("LIBGL_GAMMA", Android_ConfigString ("gl4es_gamma", ""));

	/* a value below 21 cannot work, and the renderer's own message for it says nothing about this setting */
	if (Android_ConfigInt ("gl4es_gl", 21) < 21)
	{
		char	line[192];

		Com_sprintf (line, sizeof(line), "android: gl4es_gl=%d cannot work: the renderer needs OpenGL 2.1 (gl4es_gl 21)\n",
			Android_ConfigInt ("gl4es_gl", 21));
		Android_Log (line);
	}
}

/*
==========================================================================

SDL hints

==========================================================================
*/

static void Android_SetSDLHint (const char *name, const char *value)
{
	SDL_SetHint (name, value);
}

static void Android_SetSDLEnvironment (void)
{
	/* fingers are fingers: the touch layer reads SDL_EVENT_FINGER_*, and no finger may become a mouse click */
	Android_SetSDLHint (SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
	Android_SetSDLHint (SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
	/* the back button is Escape (the touch layer maps it): SDL must not finish the activity on its own */
	Android_SetSDLHint (SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
	/* the game keeps running while it has no focus only to finish a frame: audio keeps its callback short and the
	   pause is not blocked (a phone call must not freeze the game forever) */
	Android_SetSDLHint (SDL_HINT_ANDROID_BLOCK_ON_PAUSE, "0");
	/* landscape both ways; the launcher locks the orientation in the manifest */
	Android_SetSDLHint (SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
	/* the touch layer draws the on-screen keyboard prompt itself where it needs one */
	Android_SetSDLHint (SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");
	/* audio: small buffers for a short latency (snd_sdl.c owns the real device settings) */
	Android_SetSDLHint (SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "512");
	/* the mouse: no relative mode on a phone without one, the touch layer feeds the view directly */
	/* and the window is NOT minimised when the app loses the focus: that takes the EGL surface (and with it the next
	   SDL_GL_SwapWindow, which ended the game as "GLimp_EndFrame - SwapBuffers failed" when the player pulled the
	   notification shade or switched apps). The frame is simply not presented while the app is away */
	Android_SetSDLHint (SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
}

/*
==========================================================================

Start-up

==========================================================================
*/

void Android_PreInit (int *argc, char ***argv)
{
	Android_ParseArgs (argc, argv);

	/* the log first of all: what follows is what explains a start that fails, and the log is what the player sends */
	Android_ResolveHome ();
	Android_LogOpen ();
	Android_CaptureStdio ();
	Android_SessionBegin ();
	SDL_SetLogOutputFunction (Android_SDLLog, NULL);

	/* home is known, so launcher.cfg can be read - and the game folder it records chosen before the defaults */
	Android_ConfigLoad ();
	Android_ResolveGameDir ();

	android_paths_ready = android_home_dir[0] && android_game_dir[0];

	Android_SetSDLEnvironment ();
	Android_SetGL4ESEnvironment ();

	/* HOME: Sys_HomeDir builds <home>/.kingpin from it (unix/q_shunix.c), which is where config.cfg, the saves and
	   the crash log of the Android port live */
	if (android_home_dir[0])
		Android_SetEnv ("HOME", android_home_dir);

	/* the game folder is the working folder: the engine's basedir is "." and its file system looks in ./main and in
	   ./<gamedir> */
	if (android_game_dir[0] && chdir (android_game_dir) != 0)
	{
		char	line[MAX_OSPATH + 96];

		Com_sprintf (line, sizeof(line), "android: chdir (%s) failed: %s\n", android_game_dir, strerror (errno));
		Android_Log (line);
	}

	{
		char	line[512];
		int		i;

		Com_sprintf (line, sizeof(line), "android: home=%s game=%s\n", android_home_dir, android_game_dir);
		Android_Log (line);
		for (i = 0 ; i < android_config_count ; i++)
		{
			Com_sprintf (line, sizeof(line), "android: launcher.cfg %s=%s\n", android_config[i].key,
				android_config[i].value);
			Android_Log (line);
		}
		/* what the renderer will be translating through: the first thing to look at when the screen stays black */
		{
			static const char	*const vars[] = { "LIBGL_ES", "LIBGL_GL", "LIBGL_FBO", "LIBGL_MIPMAP", "LIBGL_SHRINK",
				"LIBGL_BATCH", "LIBGL_STACKTRACE", "LIBGL_VSYNC", "LIBGL_SILENTSTUB", NULL };
			int					j;

			for (j = 0 ; vars[j] ; j++)
			{
				const char	*value = getenv (vars[j]);

				Com_sprintf (line, sizeof(line), "android: env %s=%s\n", vars[j], value ? value : "(unset)");
				Android_Log (line);
			}
		}
	}
}

/*
The launcher's settings as cvars. They are set once, before the first frame, after Qcommon_Init (the cvars exist and
config.cfg has been read: a player's own config still wins for everything the launcher does not set, and the launcher's
values are the per-install choices the game's menu writes back through the cvar system).

The values the engine itself owns (vid_fullscreen, gl_swapinterval, cl_maxfps) are applied by the Android defaults of
perf/android_perf.c; here are the ones that belong to the port.
*/
static void Android_ApplyLauncherCvars (void)
{
	char	cmd[1024];
	float	scale = Android_ConfigFloat ("render_scale", 1.0f);
	char	line[192];
	const char *renderer = Android_ConfigString ("renderer_backend", "gl4es");

	/* gl_driver is registered later by ref_gl; creating it here preserves this choice when the renderer registers its
	 * default. The GLES 3 path is intentionally exposed as experimental until its full QGL adaptation lands. */
	if (!Q_stricmp ((char *) renderer, "gles3"))
	{
		Cvar_Set ("gl_driver", "libGLESv3.so");
		Android_Log ("android: selected experimental GLES 3 renderer\n");
	}
	else
	{
		Cvar_Set ("gl_driver", "libGL.so");
		Android_Log ("android: selected GL4ES compatibility renderer\n");
	}

	if (scale < 0.35f)
		scale = 0.35f;
	if (scale > 1.0f)
		scale = 1.0f;

	Com_sprintf (line, sizeof(line), "%.3f", scale);
	Cvar_Set ("r_render_scale", line);

	Com_sprintf (cmd, sizeof(cmd),
		"set touch_enabled %d\n"
		"set touch_scale %.3f\n"
		"set touch_alpha %.3f\n"
		"set touch_haptic %d\n"
		"set touch_look_speed %.3f\n"
		"set touch_profile \"%s\"\n",
		Android_ConfigInt ("touch_enabled", 1),
		Android_ConfigFloat ("touch_scale", 1.0f),
		Android_ConfigFloat ("touch_alpha", 0.45f),
		Android_ConfigInt ("touch_haptic", 1),
		Android_ConfigFloat ("touch_look_speed", 1.0f),
		Android_ConfigString ("touch_profile", "default"));
	Cbuf_AddText (cmd);

	Android_ConfigSet ("render_scale", line);

	/* the player's last in-game choices (the launcher's "Экран" page shows the same values) */
	if (Android_ConfigFind ("fps_cap"))
	{
		int		fps = Android_ConfigInt ("fps_cap", 60);
		char	buf[32];

		Com_sprintf (buf, sizeof(buf), "%d", fps);
		Cvar_Set ("cl_maxfps", buf);
		Cvar_Set ("r_maxfps", buf);
	}
	if (Android_ConfigFind ("dyn_res"))
		Cvar_SetValue ("r_dyn_res", Android_ConfigInt ("dyn_res", 1));
	if (Android_ConfigFind ("show_fps"))
		Cvar_SetValue ("r_showfps", Android_ConfigInt ("show_fps", 0));
	if (Android_ConfigFind ("gl4es_batch"))
		Cvar_SetValue ("r_batch", Android_ConfigInt ("gl4es_batch", 0) ? 1 : 0);

	/* the launcher's "Раскладка": the game starts with the touch layout editor open. One shot: the key is cleared as
	   soon as it has been read, so quitting the editor and starting the game again plays */
	if (Android_ConfigInt ("touch_edit", 0))
		Cvar_SetValue ("touch_edit", 1);
	Android_ConfigSet ("touch_edit", "0");

	/* the folder that is actually played, when it is not the one launcher.cfg recorded: the launcher shows the truth
	   (a recorded folder with no main/ is skipped by Android_ResolveGameDir, and the player still sees it in the list) */
	if (android_game_dir[0] && strcmp (Android_ConfigString ("basedir", ""), android_game_dir) != 0)
	{
		char	line2[MAX_OSPATH + 64];

		Android_ConfigSet ("basedir", android_game_dir);
		Com_sprintf (line2, sizeof(line2), "android: playing %s\n", android_game_dir);
		Android_Log (line2);
	}
	Android_ConfigSave ();
}

/*
The navigation library's folder. The bots' navigation is the SDK's NavLib (the reconstructed one: android/game/),
and it reads and writes <game folder>/<game dir>/navdata/<map>.nav with fopen, not through the engine's file system:
a level's baked nodes come from there, and the dynamic navigation (nav_dynamic 1, or the nav_save command) writes
back into it. The published NavLib only makes that folder on Windows (#ifdef _WIN32 around _mkdir) and its write
fails with gi.error when the folder is not there, so the port makes it, for the game the player is running.
*/
static void Android_MakeNavFolder (void)
{
	char	path[MAX_OSPATH];
	char	game[MAX_QPATH];
	int		i;

	Android_CopyString (game, Cvar_VariableString ("game"), sizeof(game));
	if (!game[0])
		Android_CopyString (game, "main", sizeof(game));
	/* a mod's name is a single path component: "<game folder>/<game>/navdata" cannot leave the game folder */
	for (i = 0; game[i]; i++)
		if (game[i] == '/' || game[i] == '\\')
			game[i] = '_';
	if (!android_game_dir[0])
		return;
	Com_sprintf (path, sizeof(path), "%s/%s/navdata", android_game_dir, game);
	Android_MakeDirs (path);
}

void Android_PostInit (void)
{
	android_log_file = Cvar_Get ("android_log_file", "1", 0);	// the file the launcher's "Лог" sends

	Android_PerfInit ();
	Android_ApplyLauncherCvars ();
	Android_MakeNavFolder ();
	Touch_Init ();

	Android_Log ("android: initialised\n");
}

/*
==========================================================================

The game library

A Linux install has gamex86_64.so in its game folders (unix/sys_unix.c). Android has no such folder a player can drop
a library into that the package manager allows to execute, so the port ships libgame.so in the APK (built from the
Kingpin SDK and the NavLib sources: android/game/), which the linker finds by name in the APK's native library folder.

==========================================================================
*/

static void	*android_game_library;

void *Android_LoadGameLibrary (void)
{
	const char	*names[] = { "libgame.so", "gameaarch64.so", NULL };
	int			i;
	char		path[MAX_OSPATH];

	if (android_game_library)
		return android_game_library;

	for (i = 0; names[i]; i++)
	{
		if ((android_game_library = dlopen (names[i], RTLD_NOW | RTLD_LOCAL)) != NULL)
		{
			char	line[256];

			Com_sprintf (line, sizeof(line), "android: game library %s loaded from the APK\n", names[i]);
			Android_Log (line);
			return android_game_library;
		}
	}

	/* a library the player put beside the game data (a mod's own build): the same rule as the Linux loader, the game
	   folders only, never the home folder */
	if (android_game_dir[0])
	{
		const char	*rel[] = { "/baseq2", "/main", "", NULL };

		for (i = 0; rel[i]; i++)
		{
			Com_sprintf (path, sizeof(path), "%s%s/libgame.so", android_game_dir, rel[i]);
			if ((android_game_library = dlopen (path, RTLD_NOW | RTLD_LOCAL)) != NULL)
			{
				char	line[256];

				Com_sprintf (line, sizeof(line), "android: game library %s loaded\n", path);
				Android_Log (line);
				return android_game_library;
			}
		}
	}
	return NULL;
}

void Android_UnloadGameLibrary (void)
{
	if (android_game_library)
		dlclose (android_game_library);
	android_game_library = NULL;
}

/*
==========================================================================

Quitting, the display

==========================================================================
*/

void Android_QuitToLauncher (void)
{
	/* The engine shuts down first (Sys_Quit does that); the process then ends, which destroys the activity and leaves
	   the player in the launcher. SDL's Android layer runs the main thread's exit through its own JNI shim. */
	Android_Log ("android: quit\n");
	Android_SessionEnd ();
	exit (0);
}

float Android_RefreshRate (void)
{
	SDL_DisplayID	display;
	const SDL_DisplayMode	*mode;

	if (!SDL_WasInit (SDL_INIT_VIDEO))
		return 0;
	if ((display = SDL_GetPrimaryDisplay ()) == 0)
		return 0;
	if ((mode = SDL_GetCurrentDisplayMode (display)) == NULL)
		return 0;
	return mode->refresh_rate;
}
