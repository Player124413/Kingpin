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
 * gl_overlay.c: the on-screen controls of the Android port, drawn by the renderer.
 *
 * The host (android/touch/touch_draw.c) builds the frame's controls as textured quads in screen pixels and hands them
 * over through the extended interface (OverlayAtlas / OverlayDraw, ref_ex.h); the drawing itself is here, where the GL
 * state and its CPU copies (gl_glstate.c) are, so nothing the host does can leave the renderer's cached state wrong.
 *
 * The 2D projection is the one R_SetGL2D / R_BeginFrame leave: the whole screen in pixels with y down. The quads
 * sample one RGBA8 atlas (the icons and the font, touch_atlas.c) with the ordinary alpha blend. State is put back the
 * way a 2D frame starts, and the texture unit 0 cache is cleared so the next picture binds its own texture.
 */
#define R_LOG_AREA	LA_VIDEO
#include "gl_local.h"
#include "gl_glstate.h"

static GLuint	overlay_texture;
static int		overlay_width, overlay_height;

#define OVERLAY_CLAMP_TO_EDGE	0x812F

/*
=================
GL_OverlayAtlas

The atlas: uploaded again whenever the host rebuilds it (once per run). width 0 frees the texture.
=================
*/
void GL_OverlayAtlas (const byte *rgba, int width, int height)
{
	if (!rgba || width <= 0 || height <= 0)
	{
		if (overlay_texture)
			qglDeleteTextures (1, &overlay_texture);
		overlay_texture = 0;
		overlay_width = overlay_height = 0;
		return;
	}
	if (!overlay_texture)
	{
		GL_SelectTexture (GL_TEXTURE0_SGIS);
		qglGenTextures (1, &overlay_texture);
	}
	GL_EnableMultitexture (false);
	GL_SelectTexture (GL_TEXTURE0_SGIS);
	qglBindTexture (GL_TEXTURE_2D, overlay_texture);
	gl_state.currenttextures[0] = 0;		// not one of the engine's pictures: it rebinds its own
	qglTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	qglTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	qglTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, OVERLAY_CLAMP_TO_EDGE);
	qglTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, OVERLAY_CLAMP_TO_EDGE);
	qglPixelStorei (GL_UNPACK_ALIGNMENT, 1);
	qglTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
	qglBindTexture (GL_TEXTURE_2D, 0);
	qglPixelStorei (GL_UNPACK_ALIGNMENT, 4);
	overlay_width = width;
	overlay_height = height;
	R_Printf (PRINT_DEVELOPER, "touch controls: %d x %d atlas uploaded\n", width, height);
}

/*
=================
GL_OverlayDraw

The quads, in the 2D stage (after the HUD, before EndFrame). Nothing is drawn without an atlas.
=================
*/
void GL_OverlayDraw (const refoverlay_quad_t *quads, int count)
{
	const refoverlay_quad_t	*q;
	int						i;

	if (!overlay_texture || !quads || count <= 0)
		return;

	GL_EnableMultitexture (false);
	GL_SelectTexture (GL_TEXTURE0_SGIS);
	qglDisable (GL_DEPTH_TEST);
	qglDisable (GL_CULL_FACE);
	qglDisable (GL_ALPHA_TEST);
	qglDisable (GL_SCISSOR_TEST);
	qglEnable (GL_BLEND);
	qglBlendFunc (GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	qglEnable (GL_TEXTURE_2D);
	qglTexEnvi (GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
	qglBindTexture (GL_TEXTURE_2D, overlay_texture);
	gl_state.currenttextures[0] = 0;

	qglBegin (GL_QUADS);
	for (i = 0, q = quads; i < count; i++, q++)
	{
		if (q->w <= 0 || q->h <= 0 || q->a <= 0)
			continue;
		qglColor4f (q->r, q->g, q->b, q->a);
		qglTexCoord2f (q->u0, q->v0);	qglVertex2f (q->x, q->y);
		qglTexCoord2f (q->u1, q->v0);	qglVertex2f (q->x + q->w, q->y);
		qglTexCoord2f (q->u1, q->v1);	qglVertex2f (q->x + q->w, q->y + q->h);
		qglTexCoord2f (q->u0, q->v1);	qglVertex2f (q->x, q->y + q->h);
	}
	qglEnd ();

	// back to the state a 2D frame starts with, and no texture bound (the engine rebinds its own)
	qglColor4f (1, 1, 1, 1);
	qglDisable (GL_BLEND);
	qglDisable (GL_TEXTURE_2D);
	qglBindTexture (GL_TEXTURE_2D, 0);
	gl_state.currenttextures[0] = 0;
	qglBlendFunc (GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

/*
=================
GL_OverlayShutdown

The window is going (vid_restart, GL_Shutdown): the texture dies with the context.
=================
*/
void GL_OverlayShutdown (void)
{
	// the context is still current when R_Shutdown calls this: free the name as every other GL object
	if (overlay_texture)
		qglDeleteTextures (1, &overlay_texture);
	overlay_texture = 0;
	overlay_width = overlay_height = 0;
}
