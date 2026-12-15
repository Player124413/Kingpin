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
 * The controls are drawn whenever the touch layer is on, not only inside a level: the same set, quieter over a menu or
 * a loading level (a control that appears and disappears with the game's state reads as a bug), and the two corners'
 * controls (the menu and the editor) everywhere but in the console, so a player can always reach the menu with a thumb.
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

static qboolean Touch_MenuVisible (void)
{
	return cls.key_dest == key_menu;
}

static qboolean Touch_AlwaysButton (const touch_button_t *b)
{
	return !Q_stricmp ((char *)b->name, "menu") || !Q_stricmp ((char *)b->name, "editor");
}

/*
=================
Touch_DrawButton

A control: a near-black plate with a worn-brass rim, its picture in bone white, and its name beside the picture when
the plate has the room for it (never a label cut off by the edge - the name is dropped instead). Pressed, the plate
turns Kingpin's red and the picture goes white.

The plate is drawn a little inside the finger's rectangle: the rectangle is the touch area, and a control that fills it
edge to edge looks like a sticker on the screen rather than a button in it.
=================
*/
static void Touch_DrawButton (int index, qboolean loud)
{
	const touch_button_t	*b = &touch_layout.button[index];
	const float				*plate, *rim, *picture;
	float					x, y, w, h, cx, cy, pw, ph, side, radius, alpha, ink_a;
	qboolean				pressed, wide, disc;
	float					shadow[4], rimc[4], platec[4], inkc[4], sub[4];
	const char				*label;
	float					icon, th, tw, gap, total;

	if (b->flags & TF_HIDDEN)
		return;
	TouchInput_ButtonRect (index, &x, &y, &w, &h);
	if (w < 6 || h < 6)
		return;

	// The stored 0..1 setting scales from a visible baseline, not a raw opacity multiplier: the default .45 used
	// to make even the joystick almost disappear against the game. Keep the control legible on both dark and bright art.
	alpha = b->alpha * (touch_alpha ? touch_alpha->value : 0.45f) * (0.62f / 0.45f);
	if (!loud)
		alpha *= 0.82f;							// slightly quieter over a menu; still readable and usable
	if (alpha > 0.92f)
		alpha = 0.92f;
	if (alpha < 0.02f)
		return;

	cx = x + w * 0.5f;
	cy = y + h * 0.5f;
	pw = w * 0.92f;
	ph = h * 0.92f;
	side = (pw < ph ? pw : ph);
	pressed = TouchInput_IsPressed (index);
	wide = pw > ph * 1.25f;
	disc = !wide;

	plate = pressed ? touch_col_pressed : touch_col_button;
	rim = pressed ? touch_col_pressedge : touch_col_edge;
	picture = pressed ? touch_col_white : touch_col_ink;
	ink_a = alpha + 0.40f;

	TD_Tint (shadow, touch_col_shadow, alpha * 0.85f);
	TD_Tint (rimc, rim, alpha);
	TD_Tint (platec, plate, alpha);
	TD_Tint (inkc, picture, ink_a);
	TD_Tint (sub, picture, ink_a * 0.92f);

	// the plate, laid on a shadow so it sits on the world instead of floating over it
	if (disc)
	{
		TD_Circle (cx, cy + side * 0.045f, side, shadow);
		TD_DiscPlate (cx, cy, side, rimc, 2.0f + side * 0.014f, platec);
	}
	else
	{
		float	rimw = 2.0f + ph * 0.014f;

		radius = ph * 0.34f;
		TD_Panel (cx - pw * 0.5f, cy - ph * 0.5f + ph * 0.045f, pw, ph, radius, shadow);
		TD_Plate (cx - pw * 0.5f, cy - ph * 0.5f, pw, ph, radius, rimc, rimw, platec);
	}

	// the picture, and the name when it fits
	// Gameplay controls are pictograms only. In particular, long English labels must never crowd tiny buttons or
	// become unreadable at the native phone resolution; descriptive text belongs in the layout editor, not on the HUD.
	label = NULL;
	icon = side * (wide ? 0.42f : 0.48f);
	th = TD_SnapText (side * 0.17f);
	tw = label ? TD_TextWidth (label, th) : 0.0f;
	gap = th * 0.34f;
	total = icon + (label ? gap + tw : 0.0f);
	if (label && total > pw * 0.84f)
	{
		label = NULL;
		tw = 0.0f;
		total = icon;
	}

	if (label)
	{
		TD_Icon (b->icon, cx - total * 0.5f + icon * 0.5f, cy, icon, inkc);
		TD_Text (label, cx - total * 0.5f + icon + gap, cy - th * 0.5f, th, sub);
	}
	else
		TD_Icon (b->icon, cx, cy, icon, inkc);
}

/*
=================
Touch_DrawStick

The movement stick: the well the thumb pushes in, and the knob the thumb pushes. Both are drawn from two discs
instead of the atlas' ring, whose rim is a fixed part of the tile and would be as thick as the stick on a phone.
=================
*/
static void Touch_DrawStick (void)
{
	float	px, py, radius, dx, dy, alpha, bx, by;
	qboolean active;
	float	shadow[4], rimc[4], platec[4], knob[4], dot[4];

	if (!TouchInput_StickState (&px, &py, &radius, &dx, &dy, &active))
		return;
	if (radius < 8)
		return;

	alpha = (touch_alpha ? touch_alpha->value : 0.45f) * (0.78f / 0.45f);
	if (alpha > 0.90f)
		alpha = 0.90f;
	if (active)
		alpha *= 1.20f;
	if (alpha > 1.0f)
		alpha = 1.0f;

	bx = px - dx * radius;
	by = py - dy * radius;

	TD_Tint (shadow, touch_col_shadow, alpha * 0.80f);
	TD_Tint (rimc, touch_col_edge, alpha * 0.62f);
	TD_Tint (platec, touch_col_button, alpha * 0.70f);
	TD_Tint (knob, active ? touch_col_accent : touch_col_ink, alpha * (active ? 0.55f : 0.30f));
	TD_Tint (dot, active ? touch_col_white : touch_col_ink, alpha * (active ? 0.90f : 0.45f));

	TD_Circle (bx, by + radius * 0.04f, radius * 2.0f, shadow);
	TD_DiscPlate (bx, by, radius * 2.0f, rimc, 2.0f + radius * 0.020f, platec);
	TD_Circle (px, py, radius * 0.92f, knob);
	TD_Icon (TI_DOT, px, py, radius * 0.34f, dot);
}

static void Touch_DrawFPS (void);

/*
=================
Touch_Draw

The controls match the current screen: movement and action in a game, UP/DOWN/SELECT in a menu, and the menu / EDIT
corners at all times. The stick is shown only when it can steer the player, not over a menu or cinematic.
=================
*/
void Touch_Draw (void)
{
	int		i;
	qboolean game, editing, console, menu;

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
	editing = TouchEdit_Open_ ();
	console = (cls.key_dest == key_console);
	menu = Touch_MenuVisible ();
	for (i = 0; i < touch_layout.count; i++)
	{
		const touch_button_t	*b = &touch_layout.button[i];
		qboolean always = Touch_AlwaysButton (b);
		qboolean menu_only = (b->flags & TF_MENU_ONLY) != 0;

		if (editing && menu_only)
			continue;		// navigation buttons are not part of the game layout editor
		if (console && !editing && !always)
			continue;
		if (!editing && menu_only != menu && !always)
			continue;		// menus get arrows/SELECT, gameplay gets movement and action buttons
		if (!editing && !game && !menu && !always && !menu_only)
			continue;		// no game commands floating over a splash or a cinematic
		if (b->act == TA_STICK)
			continue;		// the stick draws its own well and knob below
		Touch_DrawButton (i, game || editing || menu_only);
	}
	if (game || editing)
		Touch_DrawStick ();
	if (editing)
		TouchEdit_Draw ();
	Touch_DrawFPS ();
	TD_Flush ();
}

/* The FPS readout (perf/android_perf.c) is drawn with the same quads: the touch layer has the font */
static void Touch_DrawFPS (void)
{
	Android_PerfDraw ();
}
