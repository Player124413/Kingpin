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
 * touch_atlas.c: the picture of the on-screen controls.
 *
 * One 512x512 RGBA texture holds everything the controls are drawn from:
 *
 *   - 64x64 white tiles (8 per row from the top left) with the shape of each control: a rounded square (the 9-patch
 *     every panel is made of), a circle, a ring, a dot, the four arrows, a crosshair, three bars, a gear, a bullet, a
 *     hand, plus, minus, check, x, a bin, an eye, a floppy, an undo arrow, two chevrons, a d-pad, a solid white tile and a running figure;
 *   - below them, 8x8 monochrome cells with the glyphs of touch_font8.h ('!' to '~').
 *
 * Each shape is a white mask with an alpha edge (the tiles are drawn at 2x2 samples per pixel, so a circle's edge is
 * smooth at any size) and the drawing code tints it: the game's red for a pressed button, the picture's own colour
 * otherwise. Nothing is loaded from the game data, and nothing is generated at run time but this one texture.
 */
#include "touch.h"
#include "../../client/client.h"
#include "touch_font8.h"
#include <math.h>
#include <string.h>

#define ATLAS_ICON	64									// one tile
#define ATLAS_ICONS_PER_ROW	8
#define ATLAS_FONT_Y	256									// the glyphs start below the tiles
#define ATLAS_FONT_CELL	8
#define ATLAS_FONT_PER_ROW	16

static byte		atlas_pixels[TOUCH_ATLAS_SIZE * TOUCH_ATLAS_SIZE * 4];
static qboolean	atlas_ready;

/*
==========================================================================

Painting (all of it white: the colour comes from the quads)

==========================================================================
*/

static void Atlas_Blend (int x, int y, float a)
{
	byte	*p;

	if (x < 0 || y < 0 || x >= TOUCH_ATLAS_SIZE || y >= TOUCH_ATLAS_SIZE || a <= 0)
		return;
	p = atlas_pixels + ((size_t)y * TOUCH_ATLAS_SIZE + x) * 4;
	if (a > 1)
		a = 1;
	p[0] = p[1] = p[2] = 255;
	if (p[3] < (byte)(a * 255.0f + 0.5f))
		p[3] = (byte)(a * 255.0f + 0.5f);
}

// the tile's own pixel area (its 64x64 block)
static void Atlas_TileOrigin (int tile, int *ox, int *oy)
{
	*ox = (tile % ATLAS_ICONS_PER_ROW) * ATLAS_ICON;
	*oy = (tile / ATLAS_ICONS_PER_ROW) * ATLAS_ICON;
}

static void Atlas_Fill (int ox, int oy, int x, int y, int w, int h, float a)
{
	int		i, j;

	for (j = y; j < y + h; j++)
		for (i = x; i < x + w; i++)
			Atlas_Blend (ox + i, oy + j, a);
}

// a cut-out: the pixels of the tile's rectangle lose their alpha (the eye of a keyhole, a dpad's cross)
static void Atlas_Clear (int ox, int oy, int x, int y, int w, int h)
{
	int		i, j;
	byte	*p;

	for (j = y; j < y + h; j++)
		for (i = x; i < x + w; i++)
		{
			if (ox + i < 0 || oy + j < 0 || ox + i >= TOUCH_ATLAS_SIZE || oy + j >= TOUCH_ATLAS_SIZE)
				continue;
			p = atlas_pixels + ((size_t)(oy + j) * TOUCH_ATLAS_SIZE + (ox + i)) * 4;
			p[0] = p[1] = p[2] = p[3] = 0;
		}
}

/* A shape whose coverage is given by a signed distance (the 2x2 samples make the edge smooth). */
static void Atlas_Shape (int ox, int oy, int x0, int y0, int w, int h, float (*sdf) (float, float, const void *), const void *arg)
{
	int		i, j, k;
	float	sx, sy, cov;

	for (j = 0; j < h; j++)
	{
		for (i = 0; i < w; i++)
		{
			cov = 0;
			for (k = 0; k < 4; k++)
			{
				sx = (float)(x0 + i) + 0.25f + 0.5f * (float)(k & 1);
				sy = (float)(y0 + j) + 0.25f + 0.5f * (float)(k >> 1);
				if (sdf (sx, sy, arg) <= 0)
					cov += 0.25f;
			}
			Atlas_Blend (ox + x0 + i, oy + y0 + j, cov);
		}
	}
}

typedef struct { float cx, cy, r; } atlas_circle_t;
typedef struct { float cx, cy, r, thick; } atlas_ring_t;
typedef struct { float x0, y0, x1, y1, rad; } atlas_round_t;

static float Sdf_Circle (float x, float y, const void *arg)
{
	const atlas_circle_t	*c = arg;

	return sqrtf ((x - c->cx) * (x - c->cx) + (y - c->cy) * (y - c->cy)) - c->r;
}

static float Sdf_Ring (float x, float y, const void *arg)
{
	const atlas_ring_t	*r = arg;
	float				d = sqrtf ((x - r->cx) * (x - r->cx) + (y - r->cy) * (y - r->cy));

	return fabsf (d - r->r) - r->thick * 0.5f;
}

// a rounded rectangle: the distance to the box shrunk by the radius, plus the radius
static float Sdf_Round (float x, float y, const void *arg)
{
	const atlas_round_t *r = arg;
	float				cx = (r->x0 + r->x1) * 0.5f, cy = (r->y0 + r->y1) * 0.5f;
	float				bx = (r->x1 - r->x0) * 0.5f, by = (r->y1 - r->y0) * 0.5f;
	float				qx = fabsf (x - cx) - bx + r->rad, qy = fabsf (y - cy) - by + r->rad;
	float				ax = qx > 0 ? qx : 0, ay = qy > 0 ? qy : 0;
	float				mx = qx > qy ? qx : qy;

	return sqrtf (ax * ax + ay * ay) + (mx < 0 ? mx : 0) - r->rad;
}

static void Atlas_Circle (int ox, int oy, float cx, float cy, float r)
{
	atlas_circle_t	c = { cx, cy, r };

	Atlas_Shape (ox, oy, (int)(cx - r - 2), (int)(cy - r - 2), (int)(2 * r + 5), (int)(2 * r + 5), Sdf_Circle, &c);
}

static void Atlas_Ring (int ox, int oy, float cx, float cy, float r, float thick)
{
	atlas_ring_t	c = { cx, cy, r, thick };

	Atlas_Shape (ox, oy, (int)(cx - r - 2), (int)(cy - r - 2), (int)(2 * r + 5), (int)(2 * r + 5), Sdf_Ring, &c);
}

static void Atlas_Round (int ox, int oy, float x0, float y0, float x1, float y1, float rad)
{
	atlas_round_t	r = { x0, y0, x1, y1, rad };

	Atlas_Shape (ox, oy, (int)x0, (int)y0, (int)(x1 - x0), (int)(y1 - y0), Sdf_Round, &r);
}

// a filled triangle, 2x2 sampled
static void Atlas_Triangle (int ox, int oy, float ax, float ay, float bx, float by, float cx, float cy)
{
	int		i, j, k;
	float	px, py, cov, d1, d2, d3;
	int		x0 = (int)(fminf (ax, fminf (bx, cx)) - 1), x1 = (int)(fmaxf (ax, fmaxf (bx, cx)) + 1);
	int		y0 = (int)(fminf (ay, fminf (by, cy)) - 1), y1 = (int)(fmaxf (ay, fmaxf (by, cy)) + 1);

	for (j = y0; j <= y1; j++)
	{
		for (i = x0; i <= x1; i++)
		{
			cov = 0;
			for (k = 0; k < 4; k++)
			{
				px = (float)i + 0.25f + 0.5f * (float)(k & 1);
				py = (float)j + 0.25f + 0.5f * (float)(k >> 1);
				d1 = (px - bx) * (ay - by) - (ax - bx) * (py - by);
				d2 = (px - cx) * (by - cy) - (bx - cx) * (py - cy);
				d3 = (px - ax) * (cy - ay) - (cx - ax) * (py - ay);
				if ((d1 >= 0 && d2 >= 0 && d3 >= 0) || (d1 <= 0 && d2 <= 0 && d3 <= 0))
					cov += 0.25f;
			}
			Atlas_Blend (ox + i, oy + j, cov);
		}
	}
}

static void Atlas_Bar (int ox, int oy, float x, float y, float w, float h, float rad)
{
	if (rad <= 0.6f)
	{
		Atlas_Fill (ox, oy, (int)x, (int)y, (int)(w + 0.5f), (int)(h + 0.5f), 1);
		return;
	}
	Atlas_Round (ox, oy, x, y, x + w, y + h, rad);
}

/*
==========================================================================

The tiles

==========================================================================
*/

static void Atlas_TileROUND (int ox, int oy)
{
	Atlas_Round (ox, oy, 2, 2, ATLAS_ICON - 2, ATLAS_ICON - 2, 20);
}

static void Atlas_TileCIRCLE (int ox, int oy)
{
	Atlas_Circle (ox, oy, ATLAS_ICON * 0.5f, ATLAS_ICON * 0.5f, ATLAS_ICON * 0.5f - 2);
}

static void Atlas_TileRING (int ox, int oy)
{
	Atlas_Ring (ox, oy, ATLAS_ICON * 0.5f, ATLAS_ICON * 0.5f, ATLAS_ICON * 0.5f - 6, 6);
}

static void Atlas_TileDOT (int ox, int oy)
{
	Atlas_Circle (ox, oy, ATLAS_ICON * 0.5f, ATLAS_ICON * 0.5f, 16);
}

static void Atlas_TileArrow (int ox, int oy, int dir)
{
	float	c = ATLAS_ICON * 0.5f, s = 22;

	switch (dir)
	{
	case 0:		Atlas_Triangle (ox, oy, c, c - s, c - s, c + s, c + s, c + s);		break;	// up
	case 1:		Atlas_Triangle (ox, oy, c, c + s, c - s, c - s, c + s, c - s);		break;	// down
	case 2:		Atlas_Triangle (ox, oy, c - s, c, c + s, c - s, c + s, c + s);		break;	// left
	default:	Atlas_Triangle (ox, oy, c + s, c, c - s, c - s, c - s, c + s);		break;	// right
	}
}

static void Atlas_TileCROSS (int ox, int oy)
{
	Atlas_Bar (ox, oy, 31, 14, 2, 36, 0);		// vertical
	Atlas_Bar (ox, oy, 14, 31, 36, 2, 0);		// horizontal
	Atlas_Circle (ox, oy, 32, 32, 2.5f);
}

static void Atlas_TileMENU (int ox, int oy)
{
	Atlas_Bar (ox, oy, 14, 16, 36, 6, 3);
	Atlas_Bar (ox, oy, 14, 29, 36, 6, 3);
	Atlas_Bar (ox, oy, 14, 42, 36, 6, 3);
}

static void Atlas_TileGEAR (int ox, int oy)
{
	int		i;
	float	a, c = 32;

	Atlas_Ring (ox, oy, c, c, 17, 7);
	for (i = 0; i < 8; i++)
	{
		a = (float)i * (float)M_PI / 4.0f;
		Atlas_Circle (ox, oy, c + cosf (a) * 21.0f, c + sinf (a) * 21.0f, 4.5f);
	}
	Atlas_Circle (ox, oy, c, c, 6);
}

static void Atlas_TileBULLET (int ox, int oy)
{
	Atlas_Bar (ox, oy, 24, 25, 16, 30, 6);		// case
	Atlas_Triangle (ox, oy, 32, 6, 23, 26, 41, 26);	// tip
	Atlas_Bar (ox, oy, 22, 52, 20, 5, 2);
}

static void Atlas_TileHAND (int ox, int oy)
{
	Atlas_Bar (ox, oy, 20, 30, 24, 26, 8);		// palm
	Atlas_Bar (ox, oy, 22, 14, 5, 20, 2.5f);	// fingers
	Atlas_Bar (ox, oy, 30, 10, 5, 24, 2.5f);
	Atlas_Bar (ox, oy, 38, 14, 5, 20, 2.5f);
	Atlas_Bar (ox, oy, 12, 26, 10, 6, 3);		// thumb
}

static void Atlas_TilePLUS (int ox, int oy)
{
	Atlas_Bar (ox, oy, 29, 14, 6, 36, 3);
	Atlas_Bar (ox, oy, 14, 29, 36, 6, 3);
}

static void Atlas_TileMINUS (int ox, int oy)
{
	Atlas_Bar (ox, oy, 14, 29, 36, 6, 3);
}

static void Atlas_TileCHECK (int ox, int oy)
{
	Atlas_Bar (ox, oy, 16, 34, 14, 7, 3.5f);
	Atlas_Bar (ox, oy, 22, 42, 28, 7, 3.5f);
	// the two bars joined: the short one leans up to the long one
	Atlas_Triangle (ox, oy, 26, 28, 34, 24, 34, 40);
}

static void Atlas_TileX (int ox, int oy)
{
	int		i;

	for (i = 0; i < 26; i++)
	{
		Atlas_Bar (ox, oy, 18 + i, 18 + i, 6, 6, 2);
		Atlas_Bar (ox, oy, 18 + i, 43 - i, 6, 6, 2);
	}
}

static void Atlas_TileTRASH (int ox, int oy)
{
	Atlas_Bar (ox, oy, 18, 22, 28, 30, 5);		// body
	Atlas_Bar (ox, oy, 14, 16, 36, 6, 3);		// lid
	Atlas_Bar (ox, oy, 27, 10, 10, 6, 3);		// handle
	Atlas_Clear (ox, oy, 26, 26, 3, 22);		// the two slots of the body
	Atlas_Clear (ox, oy, 35, 26, 3, 22);
}

static void Atlas_TileEYE (int ox, int oy)
{
	Atlas_Ring (ox, oy, 32, 32, 20, 5);
	Atlas_Circle (ox, oy, 32, 32, 9);
}

static void Atlas_TileSAVE (int ox, int oy)
{
	Atlas_Bar (ox, oy, 14, 12, 36, 40, 5);
	Atlas_Clear (ox, oy, 22, 18, 20, 13);		// the label window (the bar below is its label)
	Atlas_Bar (ox, oy, 22, 38, 20, 12, 2);
}

static void Atlas_TileUNDO (int ox, int oy)
{
	Atlas_Ring (ox, oy, 34, 34, 16, 6);
	Atlas_Triangle (ox, oy, 12, 20, 26, 10, 26, 30);
}

static void Atlas_TileCHEV (int ox, int oy, int dir)
{
	int		i;

	for (i = 0; i < 12; i++)
	{
		if (dir < 0)
			Atlas_Bar (ox, oy, 30 - i, 20 + i, 6, 6, 2), Atlas_Bar (ox, oy, 30 - i, 44 - i, 6, 6, 2);
		else
			Atlas_Bar (ox, oy, 18 + i, 20 + i, 6, 6, 2), Atlas_Bar (ox, oy, 18 + i, 44 - i, 6, 6, 2);
	}
}

static void Atlas_TileDPAD (int ox, int oy)
{
	Atlas_Round (ox, oy, 6, 6, 58, 58, 16);		// the plate
	Atlas_Clear (ox, oy, 13, 13, 38, 38);		// a hole: the plate is a frame
	Atlas_Bar (ox, oy, 29, 13, 6, 38, 2);		// and its cross
	Atlas_Bar (ox, oy, 13, 29, 38, 6, 2);
}

static void Atlas_TileWHITE (int ox, int oy)
{
	Atlas_Fill (ox, oy, 0, 0, ATLAS_ICON, ATLAS_ICON, 1);
}

// A simple running figure: head, forward-leaning body, arms and legs. No letter glyphs on the gameplay HUD.
static void Atlas_TileRUN (int ox, int oy)
{
	Atlas_Circle (ox, oy, 39, 10, 5);
	Atlas_Bar (ox, oy, 31, 18, 8, 19, 3);
	Atlas_Bar (ox, oy, 36, 21, 17, 6, 3);
	Atlas_Bar (ox, oy, 19, 24, 16, 6, 3);
	Atlas_Bar (ox, oy, 30, 35, 8, 7, 3);
	Atlas_Bar (ox, oy, 36, 41, 17, 7, 3);
	Atlas_Bar (ox, oy, 21, 39, 8, 7, 3);
	Atlas_Bar (ox, oy, 8, 45, 18, 7, 3);
}

static void Atlas_PaintTile (int tile, int ox, int oy)
{
	switch (tile)
	{
	case TI_ROUND:		Atlas_TileROUND (ox, oy);			break;
	case TI_CIRCLE:		Atlas_TileCIRCLE (ox, oy);			break;
	case TI_RING:		Atlas_TileRING (ox, oy);			break;
	case TI_DOT:		Atlas_TileDOT (ox, oy);				break;
	case TI_UP:			Atlas_TileArrow (ox, oy, 0);		break;
	case TI_DOWN:		Atlas_TileArrow (ox, oy, 1);		break;
	case TI_LEFT:		Atlas_TileArrow (ox, oy, 2);		break;
	case TI_RIGHT:		Atlas_TileArrow (ox, oy, 3);		break;
	case TI_CROSS:		Atlas_TileCROSS (ox, oy);			break;
	case TI_MENU:		Atlas_TileMENU (ox, oy);			break;
	case TI_GEAR:		Atlas_TileGEAR (ox, oy);			break;
	case TI_BULLET:		Atlas_TileBULLET (ox, oy);			break;
	case TI_HAND:		Atlas_TileHAND (ox, oy);			break;
	case TI_PLUS:		Atlas_TilePLUS (ox, oy);			break;
	case TI_MINUS:		Atlas_TileMINUS (ox, oy);			break;
	case TI_CHECK:		Atlas_TileCHECK (ox, oy);			break;
	case TI_X:			Atlas_TileX (ox, oy);				break;
	case TI_TRASH:		Atlas_TileTRASH (ox, oy);			break;
	case TI_EYE:		Atlas_TileEYE (ox, oy);				break;
	case TI_SAVE:		Atlas_TileSAVE (ox, oy);			break;
	case TI_UNDO:		Atlas_TileUNDO (ox, oy);			break;
	case TI_CHEV_L:		Atlas_TileCHEV (ox, oy, -1);		break;
	case TI_CHEV_R:		Atlas_TileCHEV (ox, oy, 1);			break;
	case TI_DPAD:		Atlas_TileDPAD (ox, oy);			break;
	case TI_WHITE:		Atlas_TileWHITE (ox, oy);			break;
	case TI_RUN:		Atlas_TileRUN (ox, oy);			break;
	default:			break;
	}
}

static void Atlas_PaintFont (void)
{
	int		glyph, i, row, col, bit;
	byte	*p;

	for (glyph = 0; glyph < TOUCH_FONT_COUNT; glyph++)
	{
		col = glyph % ATLAS_FONT_PER_ROW;
		row = glyph / ATLAS_FONT_PER_ROW;
		for (i = 0; i < 8; i++)
		{
			for (bit = 0; bit < 8; bit++)
			{
				if (!(touch_font8[glyph][i] & (1 << bit)))
					continue;
				p = atlas_pixels + ((size_t)(ATLAS_FONT_Y + row * ATLAS_FONT_CELL + i) * TOUCH_ATLAS_SIZE
					+ (col * ATLAS_FONT_CELL + bit)) * 4;
				p[0] = p[1] = p[2] = 255;
				p[3] = 255;
			}
		}
	}
}

/*
==========================================================================

The atlas

==========================================================================
*/

void TouchAtlas_Build (void)
{
	int		tile, ox, oy;

	if (atlas_ready)
		return;
	memset (atlas_pixels, 0, sizeof(atlas_pixels));
	for (tile = 1; tile < TI_COUNT; tile++)
	{
		Atlas_TileOrigin (tile, &ox, &oy);
		Atlas_PaintTile (tile, ox, oy);
	}
	Atlas_PaintFont ();

	// one row of the atlas at 4 bytes a pixel: what the renderer's texture upload takes
	if (re.OverlayAtlas)
		re.OverlayAtlas (atlas_pixels, TOUCH_ATLAS_SIZE, TOUCH_ATLAS_SIZE);
	atlas_ready = (re.OverlayAtlas != NULL);
	if (!atlas_ready)
		Com_Printf ("touch controls: the renderer has no overlay slots, the controls are not drawn\n");
}

qboolean TouchAtlas_Ready (void)
{
	return atlas_ready;
}

void TouchAtlas_TileUV (int tile, float *u0, float *v0, float *u1, float *v1)
{
	int		ox, oy;

	Atlas_TileOrigin (tile, &ox, &oy);
	*u0 = (float)ox / TOUCH_ATLAS_SIZE;
	*v0 = (float)oy / TOUCH_ATLAS_SIZE;
	*u1 = (float)(ox + ATLAS_ICON) / TOUCH_ATLAS_SIZE;
	*v1 = (float)(oy + ATLAS_ICON) / TOUCH_ATLAS_SIZE;
}

void TouchAtlas_GlyphUV (int c, float *u0, float *v0, float *u1, float *v1)
{
	int		glyph, col, row;

	if (c < TOUCH_FONT_FIRST || c > TOUCH_FONT_LAST)
		c = '?';
	glyph = c - TOUCH_FONT_FIRST;
	col = glyph % ATLAS_FONT_PER_ROW;
	row = glyph / ATLAS_FONT_PER_ROW;
	// The overlay texture is GL_LINEAR-filtered for the antialiased icon edges. Sampling the cell's borders
	// blends neighbouring letters into every glyph (the smeared labels on the phone); use texel centres so a
	// glyph samples only its own 8x8 bitmap. Its actual 8x8 mask still scales smoothly at the display size.
	*u0 = (float)(col * ATLAS_FONT_CELL + 0.5f) / TOUCH_ATLAS_SIZE;
	*v0 = (float)(ATLAS_FONT_Y + row * ATLAS_FONT_CELL + 0.5f) / TOUCH_ATLAS_SIZE;
	*u1 = (float)(col * ATLAS_FONT_CELL + ATLAS_FONT_CELL - 0.5f) / TOUCH_ATLAS_SIZE;
	*v1 = (float)(ATLAS_FONT_Y + row * ATLAS_FONT_CELL + ATLAS_FONT_CELL - 0.5f) / TOUCH_ATLAS_SIZE;
}
