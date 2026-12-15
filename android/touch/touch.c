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
 * touch.c: the touch layer's entry points (android_local.h) and the controls' picture.
 *
 * The engine calls four of these: Touch_Init once (after Qcommon_Init, so the cvars exist), Touch_Event from
 * sdl/vid_sdl.c's pump (a finger the touch layer used never becomes a mouse event), Touch_Draw at the end of a frame's
 * 2D stage (client/cl_scrn.c), and Touch_Frame once per drawn frame (the frame governor's clock).
 *
 * The controls are only drawn where they belong: in a game that is being played, plus the two corners' controls (the
 * menu and the editor) everywhere but in the console, so a player can always reach the menu with a thumb.
 */
#include "touch.h"
#include "../../client/client.h"
#include "../../client/cl_sys.h"
#include "../../client/vid.h"
#include <SDL3/SDL.h>
#include <math.h>

static qboolean	touch_inited;
static qboolean	touch_atlas_tried;

/*
==========================================================================

Start-up

==========================================================================
*/

void Touch_Init (void)
{
	touch_enabled = Cvar_Get ("touch_enabled", "1", 0);
	touch_scale = Cvar_Get ("touch_scale", "1.0", 0);
	touch_alpha = Cvar_Get ("touch_alpha", "0.45", 0);
	touch_look_speed = Cvar_Get ("touch_look_speed", "1.0", 0);
	touch_edit = Cvar_Get ("touch_edit", "0", 0);

	TouchConfig_Load ();
	TouchInput_Init ();

	touch_inited = true;
	touch_atlas_tried = false;

	if (touch_edit->value != 0)
	{
		Cvar_SetValue ("touch_edit", 0);
		TouchEdit_Open ();
	}
	Com_Printf ("touch: on-screen controls ready (%d controls, layout \"%s\")\n", touch_layout.count, touch_layout.name);
}

void Touch_Shutdown (void)
{
	TouchInput_Reset ();
	touch_inited = false;
	touch_ready = false;
}

void Touch_ResetKeys (void)
{
	if (touch_inited)
		TouchInput_Reset ();
}

qboolean Touch_Editing (void)
{
	return touch_inited && TouchEdit_Open_ ();
}

/*
==========================================================================

The event pump

==========================================================================
*/

qboolean Touch_Event (const void *sdlevent)
{
	const SDL_Event	*ev = sdlevent;

	if (!touch_inited)
		return false;
	if (ev->type == SDL_EVENT_FINGER_DOWN || ev->type == SDL_EVENT_FINGER_MOTION || ev->type == SDL_EVENT_FINGER_UP
		|| ev->type == SDL_EVENT_FINGER_CANCELED)
	{
		if (TouchEdit_Open_ ())
			return TouchEdit_Event (sdlevent);
		return TouchInput_Event (sdlevent);
	}
	// the back button (Escape) is the game's even in the editor
	if ((ev->type == SDL_EVENT_KEY_DOWN || ev->type == SDL_EVENT_KEY_UP) && ev->key.scancode == SDL_SCANCODE_AC_BACK)
	{
		if (TouchEdit_Open_ ())
		{
			if (ev->key.down && !ev->key.repeat)
				TouchEdit_Close (false);
			return true;
		}
		return TouchInput_Event (sdlevent);
	}
	if (TouchEdit_Open_ ())
		return TouchEdit_Event (sdlevent);
	return false;
}

/*
==========================================================================

A frame

==========================================================================
*/

void Touch_Frame (void)
{
	if (!touch_inited)
		return;
	TouchInput_Frame ();
	Android_PerfFrame ();
}

/*
==========================================================================

The picture

==========================================================================
*/

static qboolean Touch_GameplayVisible (void)
{
	// a game in progress, the HUD's screen, and no menu or console over it
	return cls.state == ca_active && cls.key_dest == key_game;
}

static void Touch_DrawButton (int index)
{
	const touch_button_t	*b = &touch_layout.button[index];
	float					x, y, w, h, cx, cy, radius, alpha, side;
	const float				*rgba;

	if (b->flags & TF_HIDDEN)
		return;
	TouchInput_ButtonRect (index, &x, &y, &w, &h);
	if (w < 6 || h < 6)
		return;

	alpha = b->alpha * (touch_alpha ? touch_alpha->value : 0.45f) * 2.0f;	// 0.45 of the cvar is the "normal" look
	if (alpha > 0.95f)
		alpha = 0.95f;

	cx = x + w * 0.5f;
	cy = y + h * 0.5f;
	radius = (w < h ? w : h) * 0.34f;
	side = (w < h ? w : h);

	if (TouchInput_IsPressed (index))
	{
		rgba = touch_col_pressed;
		TD_Panel (x, y, w, h, radius, (const float[4]){ rgba[0], rgba[1], rgba[2], alpha });
	}
	else
	{
		rgba = touch_col_button;
		TD_Panel (x, y, w, h, radius, (const float[4]){ rgba[0], rgba[1], rgba[2], alpha * 0.9f });
	}

	// the picture, and the label under it when there is room
	if (b->label[0] && !(b->flags & TF_NOLABEL) && h > w * 0.85f)
	{
		TD_Icon (b->icon, cx, cy - h * 0.10f, side * 0.50f, (const float[4]){ 1, 1, 1, alpha + 0.20f });
		TD_TextCentered (b->label, cx, cy + h * 0.24f, side * 0.20f, (const float[4]){ 1, 1, 1, alpha + 0.30f });
	}
	else if (b->label[0] && !(b->flags & TF_NOLABEL))
	{
		TD_Icon (b->icon, cx - w * 0.16f, cy, side * 0.46f, (const float[4]){ 1, 1, 1, alpha + 0.20f });
		TD_Text (b->label, cx - w * 0.02f, cy - side * 0.16f, side * 0.30f, (const float[4]){ 1, 1, 1, alpha + 0.35f });
	}
	else
		TD_Icon (b->icon, cx, cy, side * 0.52f, (const float[4]){ 1, 1, 1, alpha + 0.25f });
}

static void Touch_DrawStick (void)
{
	float	px, py, radius, dx, dy;
	qboolean active;

	if (!TouchInput_StickState (&px, &py, &radius, &dx, &dy, &active))
		return;
	if (radius < 8)
		return;
	{
		float	alpha = 0.36f * (touch_alpha ? touch_alpha->value : 0.45f) / 0.45f;
		float	bx = px - dx * radius, by = py - dy * radius;

		TD_Ring (bx, by, radius * 2.0f, (const float[4]){ 0.85f, 0.85f, 0.88f, alpha });
		TD_Circle (px, py, radius * 1.05f, (const float[4]){ 0.92f, 0.92f, 0.95f, active ? alpha * 1.5f : alpha });
		TD_Icon (TI_DOT, px, py, radius * 0.55f, (const float[4]){ 0.1f, 0.1f, 0.12f, active ? 0.85f : 0.6f });
	}
}

static void Touch_DrawFPS (void);

void Touch_Draw (void)
{
	int		i;
	qboolean game;

	if (!touch_inited || !touch_layout.count)
		return;
	if (touch_enabled && !touch_enabled->value && !TouchEdit_Open_ ())
		return;

	if (!touch_atlas_tried)
	{
		touch_atlas_tried = true;
		TouchAtlas_Build ();
	}
	if (!TouchAtlas_Ready ())
		return;

	TD_Begin ();
	game = Touch_GameplayVisible ();
	for (i = 0; i < touch_layout.count; i++)
	{
		const touch_button_t	*b = &touch_layout.button[i];

		// in a menu, in the console or while a level loads: only the two corners' controls
		if (!game && !TouchEdit_Open_ () && Q_stricmp ((char *)b->name, "menu") && Q_stricmp ((char *)b->name, "editor"))
			continue;
		if (b->act == TA_STICK)
			continue;		// the stick draws its own ring and knob below
		Touch_DrawButton (i);
	}
	if (game || TouchEdit_Open_ ())
		Touch_DrawStick ();
	if (TouchEdit_Open_ ())
		TouchEdit_Draw ();
	Touch_DrawFPS ();
	TD_Flush ();
}

/* The FPS readout (perf/android_perf.c) is drawn with the same quads: the touch layer has the font */
static void Touch_DrawFPS (void)
{
	Android_PerfDraw ();
}
