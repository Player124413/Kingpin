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
#include "gl_emu_bridge.h"
#include <dlfcn.h>
#include <time.h>
#include <SDL3/SDL.h>

static qboolean	qgl_loaded;		// the library was loaded (SDL_GL_LoadLibrary, or dlopen on Android)
static FILE		*qgl_log_fp;	// gl_log
#ifdef __ANDROID__
static void		*qgl_android_lib;	// GL4ES compatibility library or the Android GLES3 system library
static qboolean	qgl_android_gles3;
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
		dlclose( qgl_android_lib );
		qgl_android_lib = NULL;
		qgl_loaded = false;
	}
	qgl_android_gles3 = false;
#else
	if ( qgl_loaded )
	{
		SDL_GL_UnloadLibrary();
		qgl_loaded = false;
	}
#endif

#define QGL_PROC( ret, name, params, args, logline )	qgl##name = dll##name = NULL;
#include "qgl_funcs.h"
#ifdef __ANDROID__
	qglPointParameterfEXT = NULL;
	qglPointParameterfvEXT = NULL;
	qglSelectTextureSGIS = NULL;
	qglClientActiveTextureARB = NULL;
	qglMTexCoord2fSGIS = NULL;
#endif
}

#ifdef __ANDROID__
static void QGL_InstallGLES3Shim (void)
{
#define SHIM(name, fn) do { qgl##name = (__typeof__(qgl##name)) (fn); dll##name = qgl##name; } while (0)
	SHIM (Begin, kpglBegin); SHIM (End, kpglEnd);
	SHIM (Vertex2f, kpglVertex2f); SHIM (Vertex3f, kpglVertex3f); SHIM (Vertex3fv, kpglVertex3fv);
	SHIM (Color3f, kpglColor3f); SHIM (Color3fv, kpglColor3fv); SHIM (Color4f, kpglColor4f);
	SHIM (Color4fv, kpglColor4fv); SHIM (Color4ubv, kpglColor4ubv); SHIM (TexCoord2f, kpglTexCoord2f);
	SHIM (MatrixMode, kpglMatrixMode); SHIM (LoadIdentity, kpglLoadIdentity); SHIM (LoadMatrixf, kpglLoadMatrixf);
	SHIM (PushMatrix, kpglPushMatrix); SHIM (PopMatrix, kpglPopMatrix); SHIM (Rotatef, kpglRotatef);
	SHIM (Translatef, kpglTranslatef); SHIM (Scalef, kpglScalef); SHIM (Ortho, kpglOrtho);
	SHIM (Enable, kpglEnable); SHIM (Disable, kpglDisable); SHIM (IsEnabled, kpglIsEnabled);
	SHIM (BindTexture, kpglBindTexture); SHIM (TexEnvf, kpglTexEnvf); SHIM (TexEnvi, kpglTexEnvi);
	SHIM (AlphaFunc, kpglAlphaFunc); SHIM (Fogf, kpglFogf); SHIM (Fogi, kpglFogi); SHIM (Fogfv, kpglFogfv);
	SHIM (ShadeModel, kpglShadeModel);
	SHIM (BlendFunc, kpglBlendFunc); SHIM (DepthFunc, kpglDepthFunc); SHIM (DepthMask, kpglDepthMask);
	SHIM (DepthRange, kpglDepthRange); SHIM (CullFace, kpglCullFace); SHIM (ColorMask, kpglColorMask);
	SHIM (PolygonMode, kpglPolygonMode); SHIM (PolygonOffset, kpglPolygonOffset); SHIM (Scissor, kpglScissor);
	SHIM (Viewport, kpglViewport); SHIM (StencilFunc, kpglStencilFunc); SHIM (StencilOp, kpglStencilOp);
	SHIM (StencilMask, kpglStencilMask); SHIM (Hint, kpglHint); SHIM (LineWidth, kpglLineWidth);
	SHIM (PointSize, kpglPointSize); SHIM (DrawBuffer, kpglDrawBuffer); SHIM (ReadBuffer, kpglReadBuffer);
	SHIM (Clear, kpglClear); SHIM (ClearColor, kpglClearColor); SHIM (ClearDepth, kpglClearDepth);
	SHIM (ClearStencil, kpglClearStencil); SHIM (Finish, kpglFinish); SHIM (Flush, kpglFlush);
	SHIM (GetError, kpglGetError); SHIM (GetString, kpglGetString); SHIM (GetFloatv, kpglGetFloatv); SHIM (GetIntegerv, kpglGetIntegerv);
	SHIM (ReadPixels, kpglReadPixels); SHIM (PixelStorei, kpglPixelStorei); SHIM (GenTextures, kpglGenTextures);
	SHIM (DeleteTextures, kpglDeleteTextures); SHIM (TexImage2D, kpglTexImage2D);
	SHIM (TexSubImage2D, kpglTexSubImage2D); SHIM (TexParameterf, kpglTexParameterf);
	SHIM (TexParameteri, kpglTexParameteri); SHIM (GetTexParameteriv, kpglGetTexParameteriv);
	SHIM (GetTexEnviv, kpglGetTexEnviv); SHIM (GetTexImage, kpglGetTexImage);
	SHIM (GetTexLevelParameteriv, kpglGetTexLevelParameteriv);
	SHIM (DrawArrays, kpglDrawArrays); SHIM (DrawElements, kpglDrawElements);
	SHIM (VertexPointer, kpglVertexPointer); SHIM (ColorPointer, kpglColorPointer);
	SHIM (TexCoordPointer, kpglTexCoordPointer); SHIM (EnableClientState, kpglEnableClientState);
	SHIM (DisableClientState, kpglDisableClientState); SHIM (PushAttrib, kpglPushAttrib);
	SHIM (PopAttrib, kpglPopAttrib); SHIM (PushClientAttrib, kpglPushClientAttrib);
	SHIM (PopClientAttrib, kpglPopClientAttrib);
	qglSelectTextureSGIS = (void (APIENTRY *)(GLenum)) kpglActiveTexture;
	qglClientActiveTextureARB = (void (APIENTRY *)(GLenum)) kpglClientActiveTexture;
	qglMTexCoord2fSGIS = (void (APIENTRY *)(GLenum, GLfloat, GLfloat)) kpglMultiTexCoord2f;
#undef SHIM
}

int QGL_UsingGLES3 (void)
{
	return qgl_android_gles3;
}

/*
** QGL_InitAndroid
**
** The Android GL library and its entry points, fetched from one dlopen handle so function pointers are from a single
** implementation. In GLES3 mode, unavailable fixed-function calls are bound to gl_emu_bridge; GL4ES remains the
** compatibility choice. Entry points unavailable in GLES3 are not fatal until the compatibility shim is installed.
*/
static qboolean QGL_InitAndroid( const char *dllname )
{
	const char *library = QGL_LibraryName( dllname );

	qgl_android_gles3 = library && !Q_stricmp( (char *) library, "libGLESv3.so" );
	if ( !library || !Q_stricmp( (char *) library, "opengl32.dll" ) || !Q_stricmp( (char *) library, "libGLESv2.so" ) )
		library = "libGL.so";			// default / a config from another platform: GL4ES compatibility
	qgl_android_lib = dlopen( library, RTLD_NOW | RTLD_GLOBAL );
	if ( !qgl_android_lib )
	{
		R_Printf( PRINT_ALL, "QGL_Init() - dlopen (\"%s\") failed: %s\n", library, dlerror() );
		return false;
	}
	qgl_loaded = true;

#define QGL_PROC( ret, name, params, args, logline )	\
	dll##name = ( ret ( APIENTRY * ) params ) dlsym( qgl_android_lib, "gl" #name ); \
	qgl##name = dll##name; \
	if ( !dll##name && !qgl_android_gles3 ) \
	{ \
		R_Printf( PRINT_ALL, "QGL_Init() - gl" #name " not found in %s\n", library ); \
		QGL_Shutdown(); \
		return false; \
	} \
	if ( !dll##name ) \
		R_Printf( PRINT_DEVELOPER, "...gl" #name " absent from GLES 3; checking compatibility shim\n" );
#include "qgl_funcs.h"

	if ( qgl_android_gles3 )
		QGL_InstallGLES3Shim();

	qglPointParameterfEXT = NULL;
	qglPointParameterfvEXT = NULL;
	if ( !qgl_android_gles3 )
	{
		qglSelectTextureSGIS = NULL;
		qglClientActiveTextureARB = NULL;
		qglMTexCoord2fSGIS = NULL;
	}
	R_Printf( PRINT_DEVELOPER, "...OpenGL from %s (%s)\n", library, qgl_android_gles3 ? "native GLES 3 + fixed-function emulation" : "GL4ES" );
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

/*
** QGL_GetProcAddress (qgl.h): the entry points beyond OpenGL 1.1 (the multitexture and framebuffer extensions the
** renderer asks for), from the same library QGL_Init loaded.
*/
void *QGL_GetProcAddress( const char *name )
{
	if ( !qgl_loaded )
		return NULL;
#ifdef __ANDROID__
	if (qgl_android_gles3)
	{
		if (!strcmp(name, "glBindBuffer")) return (void *) kpglBindBuffer;
		if (!strcmp(name, "glBufferData")) return (void *) kpglBufferData;
		if (!strcmp(name, "glBufferSubData")) return (void *) kpglBufferSubData;
		if (!strcmp(name, "glMapBufferRange")) return (void *) kpglMapBufferRange;
		if (!strcmp(name, "glUnmapBuffer")) return (void *) kpglUnmapBuffer;
		if (!strcmp(name, "glEnableVertexAttribArray")) return (void *) kpglEnableVertexAttribArray;
		if (!strcmp(name, "glDisableVertexAttribArray")) return (void *) kpglDisableVertexAttribArray;
		if (!strcmp(name, "glVertexAttribPointer")) return (void *) kpglVertexAttribPointer;
		if (!strcmp(name, "glBindFramebuffer")) return (void *) kpglBindFramebuffer;
		if (!strcmp(name, "glBlitFramebuffer")) return (void *) kpglBlitFramebuffer;
	}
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
