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
 * touch_draw.c: a frame's controls as quads.
 *
 * The engine has no GL of its own (the renderer is a separate library), so the touch layer never calls GL: it builds a
 * list of textured quads in screen pixels and hands it to the renderer through the extended interface
 * (re.OverlayDraw, ref_gl/gl_overlay.c), which draws it in the 2D stage with the renderer's own state handling.
 *
 * Everything is made of the atlas' tiles: a panel is the rounded tile in nine pieces (the corners keep their radius at
 * any size), a button is the rounded tile or the circle, an arrow is its tile, and text is the 8x8 font of the atlas.
 */
#include "touch.h"
#include "../../client/client.h"
#include "../../client/vid.h"
#include <math.h>
#include <string.h>

#define TD_MAX_QUADS	4096
#define TD_ROUND_INSET	20.0f / 64.0f		// the radius of the rounded tile, in atlas units

/*
The controls' palette: the game's world is soot, brick and rust, and its menus are black metal with a brass edge. A
control is a near-black plate (so a bright wall does not turn it into a white blob), a thin worn-brass rim that reads
on any background, and a bone-white picture; pressed, the plate is Kingpin's red.
*/
const float	touch_col_white[4]		= { 1.00f, 1.00f, 1.00f, 1.00f };
const float	touch_col_text[4]		= { 0.94f, 0.91f, 0.85f, 0.95f };		// bone white
const float	touch_col_dim[4]		= { 0.62f, 0.59f, 0.54f, 0.75f };
const float	touch_col_accent[4]		= { 0.86f, 0.28f, 0.16f, 1.00f };		// Kingpin's red
const float	touch_col_panel[4]		= { 0.06f, 0.06f, 0.07f, 0.90f };
const float	touch_col_bar[4]		= { 0.04f, 0.04f, 0.05f, 0.92f };		// the editor's bars
const float	touch_col_button[4]		= { 0.09f, 0.09f, 0.10f, 0.82f };		// a control's plate
const float	touch_col_edge[4]		= { 0.66f, 0.58f, 0.42f, 0.70f };		// its worn brass rim
const float	touch_col_pressed[4]	= { 0.62f, 0.13f, 0.07f, 0.90f };
const float	touch_col_pressedge[4]	= { 1.00f, 0.52f, 0.28f, 0.95f };
const float	touch_col_ink[4]		= { 0.96f, 0.94f, 0.88f, 1.00f };		// a picture, a label
const float	touch_col_shadow[4]		= { 0.00f, 0.00f, 0.00f, 0.55f };		// what a plate lies on

static touch_quad_t	td_quads[TD_MAX_QUADS];
static int			td_count;

void TD_Begin (void)
{
	td_count = 0;
}

int TD_QuadCount (void)
{
	return td_count;
}

int TD_Flush (void)
{
	if (!td_count || !re.OverlayDraw || !TouchAtlas_Ready ())
		return 0;
	re.OverlayDraw ((const struct refoverlay_quad_s *)td_quads, td_count);
	return 1;
}

static void TD_AddQuad (float x, float y, float w, float h, float u0, float v0, float u1, float v1, const float *rgba)
{
	touch_quad_t	*q;

	if (td_count >= TD_MAX_QUADS || !rgba || rgba[3] <= 0.002f || w <= 0 || h <= 0)
		return;
	q = &td_quads[td_count++];
	q->x = x;
	q->y = y;
	q->w = w;
	q->h = h;
	q->u0 = u0;
	q->v0 = v0;
	q->u1 = u1;
	q->v1 = v1;
	q->r = rgba[0];
	q->g = rgba[1];
	q->b = rgba[2];
	q->a = rgba[3];
}

void TD_TilePart (float x, float y, float w, float h, int tile, float su0, float sv0, float su1, float sv1,
	const float *rgba)
{
	float	u0, v0, u1, v1;

	TouchAtlas_TileUV (tile, &u0, &v0, &u1, &v1);
	TD_AddQuad (x, y, w, h,
		u0 + (u1 - u0) * su0, v0 + (v1 - v0) * sv0,
		u0 + (u1 - u0) * su1, v0 + (v1 - v0) * sv1, rgba);
}

void TD_Push (float x, float y, float w, float h, int tile, const float *rgba)
{
	TD_TilePart (x, y, w, h, tile, 0, 0, 1, 1, rgba);
}

void TD_Fill (float x, float y, float w, float h, const float *rgba)
{
	if (w <= 0 || h <= 0)
		return;
	TD_Push (x, y, w, h, TI_WHITE, rgba);
}

/*
=================
TD_Tint

A colour with its alpha scaled: every quad needs its own (the layout's, the cvar's, pressed or not), and the colours
themselves are shared.
=================
*/
void TD_Tint (float *out, const float *c, float a)
{
	out[0] = c[0];
	out[1] = c[1];
	out[2] = c[2];
	out[3] = c[3] * a;
	if (out[3] > 1.0f)
		out[3] = 1.0f;
	if (out[3] < 0.0f)
		out[3] = 0.0f;
}

/*
=================
TD_Panel

The rounded tile as a nine-patch: the four corners are drawn at their radius, the edges and the middle stretched. A
thin panel looks like a rounded bar at any size, which is what every panel and every wide control needs.
=================
*/
void TD_Panel (float x, float y, float w, float h, float radius, const float *rgba)
{
	float	ix, iy, cx, cy;
	float	su, sv;

	if (w <= 0 || h <= 0 || !rgba || rgba[3] <= 0)
		return;
	if (radius <= 0.5f)
	{
		TD_Fill (x, y, w, h, rgba);
		return;
	}
	ix = radius * TD_ROUND_INSET / 0.34f;		// the tile's radius covers 20/64 of its size: invert that
	if (ix * 2 > w)
		ix = w * 0.5f;
	if (ix * 2 > h)
		ix = h * 0.5f;
	iy = ix;
	su = TD_ROUND_INSET;						// the part of the tile the corners take
	sv = TD_ROUND_INSET;
	cx = (w - 2 * ix);
	cy = (h - 2 * iy);

	// corners
	TD_TilePart (x, y, ix, iy, TI_ROUND, 0, 0, su, sv, rgba);
	TD_TilePart (x + ix + cx, y, ix, iy, TI_ROUND, 1 - su, 0, 1, sv, rgba);
	TD_TilePart (x, y + iy + cy, ix, iy, TI_ROUND, 0, 1 - sv, su, 1, rgba);
	TD_TilePart (x + ix + cx, y + iy + cy, ix, iy, TI_ROUND, 1 - su, 1 - sv, 1, 1, rgba);
	// edges
	if (cx > 0)
	{
		TD_TilePart (x + ix, y, cx, iy, TI_ROUND, su, 0, 1 - su, sv, rgba);
		TD_TilePart (x + ix, y + iy + cy, cx, iy, TI_ROUND, su, 1 - sv, 1 - su, 1, rgba);
	}
	if (cy > 0)
	{
		TD_TilePart (x, y + iy, ix, cy, TI_ROUND, 0, sv, su, 1 - sv, rgba);
		TD_TilePart (x + ix + cx, y + iy, ix, cy, TI_ROUND, 1 - su, sv, 1, 1 - sv, rgba);
	}
	if (cx > 0 && cy > 0)
		TD_TilePart (x + ix, y + iy, cx, cy, TI_ROUND, su, sv, 1 - su, 1 - sv, rgba);
}

void TD_Border (float x, float y, float w, float h, float thickness, const float *rgba)
{
	if (thickness <= 0 || w <= 0 || h <= 0)
		return;
	TD_Fill (x, y, w, thickness, rgba);
	TD_Fill (x, y + h - thickness, w, thickness, rgba);
	TD_Fill (x, y + thickness, thickness, h - 2 * thickness, rgba);
	TD_Fill (x + w - thickness, y + thickness, thickness, h - 2 * thickness, rgba);
}

void TD_Circle (float cx, float cy, float diameter, const float *rgba)
{
	TD_Push (cx - diameter * 0.5f, cy - diameter * 0.5f, diameter, diameter, TI_CIRCLE, rgba);
}

void TD_Ring (float cx, float cy, float diameter, const float *rgba)
{
	TD_Push (cx - diameter * 0.5f, cy - diameter * 0.5f, diameter, diameter, TI_RING, rgba);
}

void TD_Icon (int icon, float cx, float cy, float size, const float *rgba)
{
	if (icon <= TI_NONE || icon >= TI_COUNT)
		return;
	TD_Push (cx - size * 0.5f, cy - size * 0.5f, size, size, icon, rgba);
}

/*
=================
TD_Plate / TD_DiscPlate

A plate with a rim: the rim's colour fills the whole shape, the plate's colour covers all of it but a band of `rim`
pixels, which is what makes a control read as a piece of metal laid on the picture instead of a foggy smear.
=================
*/
void TD_Plate (float x, float y, float w, float h, float radius, const float *edge, float rim, const float *plate)
{
	if (!plate || plate[3] <= 0)
		return;
	if (!edge || edge[3] <= 0 || rim <= 0)
	{
		TD_Panel (x, y, w, h, radius, plate);
		return;
	}
	TD_Panel (x, y, w, h, radius, edge);
	TD_Panel (x + rim, y + rim, w - 2 * rim, h - 2 * rim, radius > rim ? radius - rim : 0, plate);
}

void TD_DiscPlate (float cx, float cy, float diameter, const float *edge, float rim, const float *plate)
{
	if (!plate || plate[3] <= 0)
		return;
	if (!edge || edge[3] <= 0 || rim <= 0)
	{
		TD_Circle (cx, cy, diameter, plate);
		return;
	}
	TD_Circle (cx, cy, diameter, edge);
	TD_Circle (cx, cy, diameter - 2 * rim, plate);
}

/*
=================
TD_SnapText

The atlas' font is 8x8. At a whole multiple of 8 the glyphs land on the same pixels they were drawn with, which is
what keeps a label crisp at a phone's scale instead of smearing it over three and a half pixels.
=================
*/
float TD_SnapText (float want)
{
	float	k = want * (1.0f / 8.0f);

	if (k < 1.5f)
		return 8.0f;
	k = (float)(int)(k + 0.5f);
	if (k > 4.0f)
		k = 4.0f;
	return k * 8.0f;
}

/*
=================
Text (the atlas' 8x8 font, uppercase: the font has no lowercase)
=================
*/
float TD_TextWidth (const char *text, float height)
{
	float adv;

	if (!text)
		return 0;
	adv = (float)(int)(height * 0.78f + 0.5f);
	if (adv < 1.0f)
		adv = 1.0f;
	return (float)strlen (text) * adv;
}

void TD_Text (const char *text, float x, float y, float height, const float *rgba)
{
	float	px, u0, v0, u1, v1, adv;
	int		c;

	if (!text || height <= 0)
		return;
	adv = (float)(int)(height * 0.78f + 0.5f);
	if (adv < 1.0f)
		adv = 1.0f;
	// The glyphs are 8x8 bitmap cells. Their heights are snapped to 8-pixel multiples above, and their origins
	// and advances must also land on pixels or GL_LINEAR blends each bright letter into the next one.
	x = floorf (x + 0.5f);
	y = floorf (y + 0.5f);
	for (px = x; *text; text++, px += adv)
	{
		c = (unsigned char)*text;
		if (c >= 'a' && c <= 'z')
			c -= 'a' - 'A';
		if (c == ' ')
			continue;
		TouchAtlas_GlyphUV (c, &u0, &v0, &u1, &v1);
		TD_AddQuad (px, y, height, height, u0, v0, u1, v1, rgba);
	}
}

void TD_TextCentered (const char *text, float cx, float y, float height, const float *rgba)
{
	TD_Text (text, cx - TD_TextWidth (text, height) * 0.5f, y, height, rgba);
}

void TD_TextRight (const char *text, float right, float y, float height, const float *rgba)
{
	TD_Text (text, right - TD_TextWidth (text, height), y, height, rgba);
}
