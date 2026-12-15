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
 * gl_scale.c: r_render_scale, the resolution the 3D view is drawn at.
 *
 * A phone's screen is 1080x2400 or more, and Kingpin's renderer is a 1999 fixed-pipeline renderer: the fill rate is
 * what limits it, not the triangle count (a scene is a few thousand polygons). Drawing the view at 0.7 of the screen's
 * size and stretching it to the screen costs less than half the fragments for a picture that on a 6" phone is hard to
 * tell from the full one, and that is where a steady 60 FPS on a mid-range phone comes from.
 *
 * How it works: R_RenderView draws the view into an offscreen frame of vid.width x vid.height times the scale (the
 * renderer's own vid and refdef sizes are scaled for the pass, so every viewport, scissor and projection of the view
 * comes out right), then the frame is drawn to the window as one textured quad with linear filtering. The 2D stage
 * (HUD, menus, the controls) is untouched: it keeps the screen's full resolution.
 *
 * r_render_scale 1 (the default on a desktop) draws straight into the window, exactly as before. The dynamic governor
 * of the Android port (android/perf/android_perf.c) writes this cvar; a player can set it from the console or through
 * the launcher's "Разрешение" slider.
 */
#define R_LOG_AREA	LA_VIDEO
#include "gl_local.h"
#include "gl_core.h"
#include "gl_glstate.h"

#define SGL_FRAMEBUFFER				0x8D40
#define SGL_COLOR_ATTACHMENT0		0x8CE0
#define SGL_DEPTH_STENCIL_ATTACHMENT	0x821A
#define SGL_RENDERBUFFER			0x8D41
#define SGL_FRAMEBUFFER_COMPLETE	0x8CD5
#define SGL_DEPTH24_STENCIL8		0x88F0
#define SGL_DEPTH_COMPONENT24		0x81A6
#define SGL_DEPTH_COMPONENT16		0x81DE
#define SGL_CLAMP_TO_EDGE			0x812F
#define SGL_MAX_RENDERBUFFER_SIZE	0x84E8

static void		(APIENTRY *sglGenFramebuffers) (GLsizei, GLuint *);
static void		(APIENTRY *sglDeleteFramebuffers) (GLsizei, const GLuint *);
static void		(APIENTRY *sglBindFramebuffer) (GLenum, GLuint);
static void		(APIENTRY *sglFramebufferTexture2D) (GLenum, GLenum, GLenum, GLuint, GLint);
static void		(APIENTRY *sglFramebufferRenderbuffer) (GLenum, GLenum, GLenum, GLuint);
static GLenum	(APIENTRY *sglCheckFramebufferStatus) (GLenum);
static void		(APIENTRY *sglGenRenderbuffers) (GLsizei, GLuint *);
static void		(APIENTRY *sglDeleteRenderbuffers) (GLsizei, const GLuint *);
static void		(APIENTRY *sglBindRenderbuffer) (GLenum, GLuint);
static void		(APIENTRY *sglRenderbufferStorage) (GLenum, GLenum, GLsizei, GLsizei);

static cvar_t	*r_render_scale;

static struct
{
	int		state;				// 0 not tried, 1 usable, -1 not available (said once)
	int		failed;				// creation failed for today's size: off until vid_restart (said once)
	int		active;				// this view is being drawn into the offscreen frame
	GLuint	fbo, tex, depth;
	int		w, h;				// the offscreen size (vid size times the scale)
	int		depth_format;
	// the renderer's sizes while the view is drawn (they are put back by SCALE_End)
	int		vid_w, vid_h;
	int		rd_x, rd_y, rd_w, rd_h;
} sgl;

/*
=================
SCALE_Proc

The framebuffer entry points, once. Both the core 3.0 names and the ARB extension are accepted (gl4es offers the ARB
extension on GLES 2 hardware; a desktop driver 3.0 and later has the core names).
=================
*/
static qboolean SCALE_Proc (void)
{
	if (sgl.state)
		return sgl.state > 0;
	sgl.state = -1;
#define SLOAD(v, n)	(*(void **)&(v) = QGL_GetProcAddress (n))
	if (GLC_Version (3, 0) || GLC_Extension ("GL_ARB_framebuffer_object"))
	{
		SLOAD (sglGenFramebuffers, "glGenFramebuffers");
		SLOAD (sglDeleteFramebuffers, "glDeleteFramebuffers");
		SLOAD (sglBindFramebuffer, "glBindFramebuffer");
		SLOAD (sglFramebufferTexture2D, "glFramebufferTexture2D");
		SLOAD (sglFramebufferRenderbuffer, "glFramebufferRenderbuffer");
		SLOAD (sglCheckFramebufferStatus, "glCheckFramebufferStatus");
		SLOAD (sglGenRenderbuffers, "glGenRenderbuffers");
		SLOAD (sglDeleteRenderbuffers, "glDeleteRenderbuffers");
		SLOAD (sglBindRenderbuffer, "glBindRenderbuffer");
		SLOAD (sglRenderbufferStorage, "glRenderbufferStorage");
	}
#undef SLOAD
	if (!sglGenFramebuffers || !sglDeleteFramebuffers || !sglBindFramebuffer || !sglFramebufferTexture2D
		|| !sglFramebufferRenderbuffer || !sglCheckFramebufferStatus || !sglGenRenderbuffers
		|| !sglDeleteRenderbuffers || !sglBindRenderbuffer || !sglRenderbufferStorage)
	{
		ri.Con_Printf (PRINT_ALL, "r_render_scale: no framebuffer objects (OpenGL 3.0 / ARB_framebuffer_object): "
			"the view is drawn at the screen's resolution\n");
		return false;		// sgl.state stays -1
	}
	sgl.state = 1;
	return true;
}

/*
=================
SCALE_Free
=================
*/
static void SCALE_Free (void)
{
	if (sgl.fbo)
		sglDeleteFramebuffers (1, &sgl.fbo);
	if (sgl.depth)
		sglDeleteRenderbuffers (1, &sgl.depth);
	if (sgl.tex)
		qglDeleteTextures (1, &sgl.tex);
	sgl.fbo = sgl.depth = sgl.tex = 0;
	sgl.w = sgl.h = 0;
}

/*
=================
SCALE_Make

The offscreen frame: RGBA8 colour in a texture (linear filtering, the stretch to the screen samples it), depth and
stencil in a renderbuffer (the model shadows and the 2D of a few effects need the stencil). False when the driver
refuses it; nothing is left behind then.
=================
*/
static qboolean SCALE_Make (int w, int h)
{
	static const GLenum	depth_formats[] = { SGL_DEPTH24_STENCIL8, SGL_DEPTH_COMPONENT24, SGL_DEPTH_COMPONENT16 };
	GLint				maxrb = 4096;
	int					i;
	GLenum				err;

	if (w <= 0 || h <= 0)
		return false;
	if (sgl.fbo && sgl.w == w && sgl.h == h)
		return true;
	SCALE_Free ();

	qglGetIntegerv (SGL_MAX_RENDERBUFFER_SIZE, &maxrb);
	if (w > maxrb || h > maxrb)
		return false;

	while (qglGetError () != GL_NO_ERROR)
		;

	qglGenTextures (1, &sgl.tex);
	GL_SelectTexture (GL_TEXTURE0_SGIS);
	qglBindTexture (GL_TEXTURE_2D, sgl.tex);
	gl_state.currenttextures[0] = 0;
	qglTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	qglTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	qglTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, SGL_CLAMP_TO_EDGE);
	qglTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, SGL_CLAMP_TO_EDGE);
	qglTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
	qglBindTexture (GL_TEXTURE_2D, 0);

	sglGenFramebuffers (1, &sgl.fbo);
	sglGenRenderbuffers (1, &sgl.depth);
	sglBindFramebuffer (SGL_FRAMEBUFFER, sgl.fbo);
	sglBindRenderbuffer (SGL_RENDERBUFFER, sgl.depth);
	sglFramebufferTexture2D (SGL_FRAMEBUFFER, SGL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sgl.tex, 0);
	for (i = 0; i < (int)(sizeof(depth_formats) / sizeof(depth_formats[0])); i++)
	{
		sglRenderbufferStorage (SGL_RENDERBUFFER, depth_formats[i], w, h);
		sglFramebufferRenderbuffer (SGL_FRAMEBUFFER, SGL_DEPTH_STENCIL_ATTACHMENT, SGL_RENDERBUFFER, sgl.depth);
		if (qglGetError () == GL_NO_ERROR)
		{
			sgl.depth_format = depth_formats[i];
			break;
		}
	}
	sglBindRenderbuffer (SGL_RENDERBUFFER, 0);
	err = sglCheckFramebufferStatus (SGL_FRAMEBUFFER);
	sglBindFramebuffer (SGL_FRAMEBUFFER, 0);
	if (err != SGL_FRAMEBUFFER_COMPLETE)
	{
		ri.Con_Printf (PRINT_ALL, "r_render_scale: the offscreen frame of %d x %d is incomplete (0x%x): the view is "
			"drawn at the screen's resolution\n", w, h, (unsigned)err);
		SCALE_Free ();
		return false;
	}
	sgl.w = w;
	sgl.h = h;
	R_Printf (PRINT_DEVELOPER, "...r_render_scale: offscreen frame %d x %d (%.1f MB)\n", w, h,
		(double)w * h * 4 / (1024.0 * 1024.0));
	return true;
}

/*
=================
SCALE_Active

True while the view is being drawn into the offscreen frame (gl_post.c turns its pipeline off then: the composite of
the view happens here).
=================
*/
qboolean SCALE_Active (void)
{
	return sgl.active;
}

/*
=================
SCALE_Begin

R_RenderView, before POST_Begin and R_SetupFrame: the view's size (vid and the refdef's rectangle) becomes the
offscreen frame's, the frame is bound, and it is cleared as R_BeginFrame cleared the window.
=================
*/
void SCALE_Begin (void)
{
	float	scale;
	int		w, h;

	sgl.active = 0;
	if (!r_render_scale)
	{
		r_render_scale = ri.Cvar_Get ("r_render_scale", "1", 0);
		ri.Cvar_Set ("r_render_scale", r_render_scale->string);	// the registered default, kept under its name
	}
	scale = r_render_scale->value;
	if (scale >= 0.999f || scale < 0.3f)
		return;										// the screen's resolution, or a value the cvar clamps
	if (!r_worldmodel || (r_newrefdef.rdflags & (RDF_NOWORLDMODEL | RDF_NOWORLDMODELALPHA)))
		return;										// a menu's model, the inventory: no resolution to save
	if (gl_state.stereo_enabled)
		return;										// two eyes: the offscreen frame is not stereo
	if (sgl.failed || !SCALE_Proc ())
		return;
	if (vid.width <= 0 || vid.height <= 0)
		return;
	w = (int)(vid.width * scale + 0.5f);
	h = (int)(vid.height * scale + 0.5f);
	if (w < 320 || h < 240)
		return;
	if (!SCALE_Make (w, h))
	{
		if (!sgl.failed)
			ri.Con_Printf (PRINT_ALL, "r_render_scale %g: no offscreen frame, drawing at the screen's resolution\n",
				(double)r_render_scale->value);
		sgl.failed = 1;
		return;
	}

	// the sizes this pass runs with: vid (viewports, scissor) and the refdef's rectangle
	sgl.vid_w = vid.width;
	sgl.vid_h = vid.height;
	sgl.rd_x = r_newrefdef.x;
	sgl.rd_y = r_newrefdef.y;
	sgl.rd_w = r_newrefdef.width;
	sgl.rd_h = r_newrefdef.height;
	vid.width = w;
	vid.height = h;
	r_newrefdef.x = (int)(sgl.rd_x * scale + 0.5f);
	r_newrefdef.y = (int)(sgl.rd_y * scale + 0.5f);
	r_newrefdef.width = (int)(sgl.rd_w * scale + 0.5f);
	r_newrefdef.height = (int)(sgl.rd_h * scale + 0.5f);

	sglBindFramebuffer (SGL_FRAMEBUFFER, sgl.fbo);
	sgl.active = 1;

	// the window was cleared by R_BeginFrame; the offscreen frame needs the same
	{
		GLboolean	dm = GL_TRUE;

		qglGetBooleanv (GL_DEPTH_WRITEMASK, &dm);
		if (!dm)
			qglDepthMask (GL_TRUE);
		qglClear (gl_clear->value ? (GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT)
			: (GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT));
		if (!dm)
			qglDepthMask (GL_FALSE);
	}
}

/*
=================
SCALE_End

R_RenderView, after POST_End: the offscreen frame stretched to the window (linear filtering), the window bound again,
the renderer's sizes as they were (the 2D stage that follows is the screen's). The projection is left to R_SetGL2D.
=================
*/
void SCALE_End (void)
{
	GLenum	sb, db;

	if (!sgl.active)
		return;
	sgl.active = 0;

	vid.width = sgl.vid_w;
	vid.height = sgl.vid_h;
	r_newrefdef.x = sgl.rd_x;
	r_newrefdef.y = sgl.rd_y;
	r_newrefdef.width = sgl.rd_w;
	r_newrefdef.height = sgl.rd_h;

	sglBindFramebuffer (SGL_FRAMEBUFFER, 0);
	GLS_BlendFunc (&sb, &db);
	qglDisable (GL_DEPTH_TEST);
	qglDisable (GL_CULL_FACE);
	qglDisable (GL_BLEND);
	qglDisable (GL_ALPHA_TEST);
	qglDisable (GL_SCISSOR_TEST);
	qglColor4f (1, 1, 1, 1);
	qglColorMask (GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

	GL_EnableMultitexture (false);
	GL_SelectTexture (GL_TEXTURE0_SGIS);
	qglEnable (GL_TEXTURE_2D);
	qglTexEnvi (GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
	qglBindTexture (GL_TEXTURE_2D, sgl.tex);
	gl_state.currenttextures[0] = 0;

	qglMatrixMode (GL_PROJECTION);
	qglLoadIdentity ();
	qglOrtho (0, 1, 0, 1, -1, 1);
	qglMatrixMode (GL_MODELVIEW);
	qglLoadIdentity ();
	qglViewport (0, 0, sgl.vid_w, sgl.vid_h);

	qglBegin (GL_QUADS);
	qglTexCoord2f (0, 0);	qglVertex2f (0, 0);
	qglTexCoord2f (1, 0);	qglVertex2f (1, 0);
	qglTexCoord2f (1, 1);	qglVertex2f (1, 1);
	qglTexCoord2f (0, 1);	qglVertex2f (0, 1);
	qglEnd ();

	qglDisable (GL_TEXTURE_2D);
	qglBindTexture (GL_TEXTURE_2D, 0);
	gl_state.currenttextures[0] = 0;
	qglBlendFunc (sb, db);
}

/*
=================
SCALE_Shutdown

R_Shutdown (the context still current): the frame goes.
=================
*/
void SCALE_Shutdown (void)
{
	if (sgl.state > 0)
		SCALE_Free ();
	memset (&sgl, 0, sizeof(sgl));
	r_render_scale = NULL;
}
