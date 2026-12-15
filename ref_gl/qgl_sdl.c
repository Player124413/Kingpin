/*
Copyright (C) 1997-2001 Id Software, Inc.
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
** QGL_SDL.C
**
** The qgl function pointers outside Windows, the counterpart of qgl_win.c: QGL_Init asks SDL3 to load the OpenGL
** library (SDL_GL_LoadLibrary) and fetches every OpenGL 1.1 entry point of qgl_funcs.h with SDL_GL_GetProcAddress;
** QGL_Shutdown gives the library back. glw_sdl.c's window and context use the same library: SDL loads it once and
** counts the users. The gl_log file is kept here.
*/
#define R_LOG_AREA	LA_VIDEO		// this file's prints are in this log area (R_Printf, gl_local.h)
#include "gl_local.h"
#include "gl_glstate.h"
#include <dlfcn.h>
#include <time.h>
#ifdef __ANDROID__
#include <stdbool.h>
#endif
#include <SDL3/SDL.h>

static qboolean	qgl_loaded;		// the library was loaded (SDL_GL_LoadLibrary, or dlopen on Android)
static FILE		*qgl_log_fp;	// gl_log
#ifdef __ANDROID__
static void		*qgl_android_lib;	// NG-GL4ES' libGL.so: the renderer's desktop-GL compatibility API
static void		(*qgl_nggl4es_init)(void);
static void		(*qgl_nggl4es_close)(void);
static void		(*qgl_nggl4es_set_data)(bool, bool, int, bool, const char *);
static qboolean	qgl_nggl4es_initialized;
#endif

// OpenGL 1.1 entry points: what the renderer calls (the driver's functions, or the logging wrappers below)
#define QGL_PROC( ret, name, params, args, logline )	ret ( APIENTRY * qgl##name ) params;
#include "qgl_funcs.h"

void ( APIENTRY * qglPointParameterfEXT)( GLenum param, GLfloat value );
void ( APIENTRY * qglPointParameterfvEXT)( GLenum param, const GLfloat *value );
void ( APIENTRY * qglSelectTextureSGIS)( GLenum );
void ( APIENTRY * qglClientActiveTextureARB)( GLenum );		// the world vertex buffer sets two texcoord arrays
void ( APIENTRY * qglMTexCoord2fSGIS)( GLenum, GLfloat, GLfloat );

// the driver's own OpenGL 1.1 entry points, kept so the qgl pointers can go back to them when logging stops
#define QGL_PROC( ret, name, params, args, logline )	static ret ( APIENTRY * dll##name ) params;
#include "qgl_funcs.h"

// logging wrappers (gl_log): each writes its line to the log file, then calls the driver's function
#define QGL_WRITE_LOG( ... )	fprintf( qgl_log_fp, __VA_ARGS__ )
#define QGL_PROC( ret, name, params, args, logline )	static ret APIENTRY log##name params { QGL_WRITE_LOG logline; dll##name args; }
#define QGL_FUNC( ret, name, params, args, logline )	static ret APIENTRY log##name params { QGL_WRITE_LOG logline; return dll##name args; }
#include "qgl_funcs.h"
#undef QGL_WRITE_LOG

/*
** QGL_LibraryName
**
** The library SDL is asked to load for gl_driver: NULL (SDL's default, the system's OpenGL library) for "opengl32",
** the Windows name a config from Windows carries, with or without ".dll"; any other value is a library name or path.
*/
static const char *QGL_LibraryName( const char *driver )
{
	if ( !driver[0] || !Q_stricmp( (char *) driver, "opengl32" ) || !Q_stricmp( (char *) driver, "opengl32.dll" ) )
		return NULL;
	return driver;
}

void QGL_Shutdown( void )
{
	if ( qgl_log_fp )
	{
		fclose( qgl_log_fp );
		qgl_log_fp = NULL;
	}
#ifdef __ANDROID__
	if ( qgl_android_lib )
	{
		QGL_PreContextShutdown ();
		qgl_nggl4es_init = NULL;
		qgl_nggl4es_close = NULL;
		qgl_nggl4es_set_data = NULL;
		qgl_nggl4es_initialized = false;
		dlclose( qgl_android_lib );
		qgl_android_lib = NULL;
		qgl_loaded = false;
	}
#else
	if ( qgl_loaded )
	{
		SDL_GL_UnloadLibrary();
		qgl_loaded = false;
	}
#endif

#define QGL_PROC( ret, name, params, args, logline )	qgl##name = dll##name = NULL;
#include "qgl_funcs.h"
}

#ifdef __ANDROID__
/*
** QGL_InitAndroid
**
** The OpenGL entry points of NG-GL4ES, taken from its library with dlsym. SDL_GL_GetProcAddress cannot be used here:
** it asks eglGetProcAddress first, which on a phone answers with the system's GLES functions (glTexImage2D and the rest
** of the shared names) instead of NG-GL4ES' OpenGL wrappers, and mixing the two in one frame corrupts wrapper state
** tracking. dlsym on NG-GL4ES' own handle gives its wrappers for every name, the fixed pipeline included.
*/
static qboolean QGL_InitAndroid( const char *dllname )
{
	const char *library = QGL_LibraryName( dllname );

	if ( !library || !Q_stricmp( (char *) library, "opengl32.dll" ) || !Q_stricmp( (char *) library, "libGLESv2.so" ) )
		library = "libGL.so";			// a config from another platform: the port's own OpenGL
	qgl_android_lib = dlopen( library, RTLD_NOW | RTLD_GLOBAL );
	if ( !qgl_android_lib )
	{
		R_Printf( PRINT_ALL, "QGL_Init() - dlopen (\"%s\") failed: %s\n", library, dlerror() );
		return false;
	}
	qgl_loaded = true;

	/* NG-GL4ES disables its init constructor. Resolve its explicit init API now; QGL_PostContextInit calls it after
	 * SDL has made the GLES3 context current. */
	qgl_nggl4es_set_data = (void (APIENTRY *)(bool, bool, int, bool, const char *))
		dlsym(qgl_android_lib, "initializeGL4ESData");
	qgl_nggl4es_init = (void (APIENTRY *)(void)) dlsym(qgl_android_lib, "initialize_gl4es");
	qgl_nggl4es_close = (void (APIENTRY *)(void)) dlsym(qgl_android_lib, "close_gl4es");
	if (!qgl_nggl4es_set_data || !qgl_nggl4es_init || !qgl_nggl4es_close)
	{
		R_Printf(PRINT_ALL, "QGL_Init() - NG-GL4ES initialization exports missing in %s\n", library);
		QGL_Shutdown();
		return false;
	}

#define QGL_PROC( ret, name, params, args, logline )	\
	if ( ( dll##name = ( ret ( APIENTRY * ) params ) dlsym( qgl_android_lib, "gl" #name ) ) == NULL ) \
	{ \
		R_Printf( PRINT_ALL, "QGL_Init() - gl" #name " not found in %s\n", library ); \
		QGL_Shutdown(); \
		return false; \
	} \
	qgl##name = dll##name;
#include "qgl_funcs.h"

	qglPointParameterfEXT = NULL;
	qglPointParameterfvEXT = NULL;
	qglSelectTextureSGIS = NULL;
	qglClientActiveTextureARB = NULL;
	qglMTexCoord2fSGIS = NULL;
	R_Printf( PRINT_DEVELOPER, "...OpenGL from %s (NG-GL4ES)\n", library );
	return true;
}
#endif

/*
** QGL_Init
**
** Loads the OpenGL library for gl_driver and fetches its OpenGL 1.1 entry points; false (nothing kept) when the library
** cannot be loaded or lacks one of them. SDL3 video must be started (the host does that). The extension pointers are
** cleared: R_Init fetches them after the context exists.
*/
qboolean QGL_Init( const char *dllname )
{
#ifdef __ANDROID__
	return QGL_InitAndroid( dllname );
#else
	const char *library = QGL_LibraryName( dllname );

	if ( !SDL_GL_LoadLibrary( library ) )
	{
		R_Printf( PRINT_ALL, "QGL_Init() - SDL_GL_LoadLibrary (\"%s\") failed: %s\n", library ? library : "default", SDL_GetError() );
		return false;
	}
	qgl_loaded = true;

#define QGL_PROC( ret, name, params, args, logline )	\
	if ( ( dll##name = ( ret ( APIENTRY * ) params ) SDL_GL_GetProcAddress( "gl" #name ) ) == NULL ) \
	{ \
		R_Printf( PRINT_ALL, "QGL_Init() - gl" #name " not found in the OpenGL library\n" ); \
		QGL_Shutdown(); \
		return false; \
	} \
	qgl##name = dll##name;
#include "qgl_funcs.h"

	qglPointParameterfEXT = NULL;
	qglPointParameterfvEXT = NULL;
	qglSelectTextureSGIS = NULL;
	qglClientActiveTextureARB = NULL;
	qglMTexCoord2fSGIS = NULL;

	return true;
#endif		// __ANDROID__
}

qboolean QGL_PostContextInit( void )
{
#ifdef __ANDROID__
	const char *home;
	char shaderCache[1024] = "";

	if (!qgl_android_lib || !qgl_nggl4es_set_data || !qgl_nggl4es_init)
		return false;
	if (qgl_nggl4es_initialized)
		return true;
	home = getenv("HOME");
	if (home && *home)
		snprintf(shaderCache, sizeof(shaderCache), "%s/.ng-gl4es-cache", home);
	qgl_nggl4es_set_data(false, false, 300, false, shaderCache);
	qgl_nggl4es_init();
	qgl_nggl4es_initialized = true;
	R_Printf(PRINT_DEVELOPER, "...NG-GL4ES initialized for GLES 3.0\n");
#endif
	return true;
}

void QGL_PreContextShutdown( void )
{
#ifdef __ANDROID__
	if (qgl_nggl4es_initialized && qgl_nggl4es_close)
		qgl_nggl4es_close();
	qgl_nggl4es_initialized = false;
#endif
}

/*
** QGL_GetProcAddress (qgl.h): the entry points beyond OpenGL 1.1 (the multitexture and framebuffer extensions the
** renderer asks for), from the same library QGL_Init loaded.
*/
void *QGL_GetProcAddress( const char *name )
{
	if ( !qgl_loaded )
		return NULL;
#ifdef __ANDROID__
	{
		void	*p = qgl_android_lib ? dlsym( qgl_android_lib, name ) : NULL;

		if ( p )
			return p;
	}
#endif
	return ( void * ) SDL_GL_GetProcAddress( name );
}

/*
** QGL_SetSwapInterval (qgl.h): gl_swapinterval for the current context.
*/
qboolean QGL_SetSwapInterval( int interval )
{
	if ( SDL_GL_SetSwapInterval( interval ) )
		return true;
	R_Printf( PRINT_DEVELOPER, "...SDL_GL_SetSwapInterval (%d) failed: %s\n", interval, SDL_GetError() );
	return false;
}

void GLimp_EnableLogging( qboolean enable )
{
	if ( enable )
	{
		if ( !qgl_log_fp )
		{
			time_t		aclock;
			struct tm	*now;
			char		buffer[1024], stamp[64] = "";

			time( &aclock );
			if ( ( now = localtime( &aclock ) ) != NULL )
				strftime( stamp, sizeof(stamp), "%a %b %e %H:%M:%S %Y", now );
			Com_sprintf( buffer, sizeof(buffer), "%s/gl.log", ri.FS_Gamedir() );
			if ( ( qgl_log_fp = fopen( buffer, "w" ) ) == NULL )
			{
				R_Printf( PRINT_ALL, "GLimp_EnableLogging() - can't write %s\n", buffer );
				return;
			}
			fprintf( qgl_log_fp, "%s\n\n", stamp );		// the date as asctime writes it, then an empty line
		}

#define QGL_PROC( ret, name, params, args, logline )	qgl##name = log##name;
#include "qgl_funcs.h"
	}
	else
	{
#define QGL_PROC( ret, name, params, args, logline )	qgl##name = dll##name;
#include "qgl_funcs.h"
	}
	GLS_Install ();		// the pointers were reassigned: wrap them again (gl_glstate.c)
}

void GLimp_LogNewFrame( void )
{
	if ( qgl_log_fp )
		fprintf( qgl_log_fp, "*** R_BeginFrame ***\n" );
}
