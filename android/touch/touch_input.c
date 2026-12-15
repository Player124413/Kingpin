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
 * touch_input.c: fingers to the game.
 *
 * SDL3 delivers every finger as SDL_EVENT_FINGER_DOWN / MOTION / UP (normalised to the window) plus a finger id that
 * stays with the finger while it is on the glass; a finger therefore belongs to the control it went down on until it
 * lifts, which is what a gamepad's buttons do and what a player expects (sliding off FIRE does not stop firing). Each
 * finger keeps a small record here: the control (or the look area, or the stick), and its start and current position.
 *
 * Pressing a control sends the game's own command ("+attack") through Cbuf, or a key through Key_Event, so the
 * controls do exactly what the key they stand for does whatever the player's binds are (client/keys.h numbers are the
 * Windows ones). The stick is analog: its axes go into the usercmd of every frame (TouchInput_AddMove, called by
 * client/cl_input.c), and the view follows the look finger through in_sdl.c's mouse accumulator, so the player's
 * sensitivity and m_pitch/m_yaw apply to the touch exactly as to a mouse.
 */
#include "touch.h"
#include "../../client/client.h"
#include "../../client/cl_sys.h"
#include "../../client/keys.h"
#include "../../client/vid.h"
#include <SDL3/SDL.h>
#include <math.h>

cvar_t		*touch_enabled, *touch_scale, *touch_alpha, *touch_look_speed, *touch_edit;
qboolean	touch_ready;

enum
{
	TF_KIND_NONE = 0,
	TF_KIND_BUTTON,
	TF_KIND_STICK,
	TF_KIND_LOOK
};

static struct
{
	SDL_FingerID	id;			// 0: free
	int				kind;
	int				button;		// the layout's index (TF_KIND_BUTTON)
	float			start_x, start_y;
	float			x, y;
} touch_fingers[TOUCH_MAX_FINGERS];

static struct
{
	int		button;				// the layout's index of the stick
	int		finger;				// -1: nobody holds it (SDL0027s fingerID)
	float	bx, by;				// the base, in pixels (the control's centre, kept while the finger moves)
	float	radius;
	float	dx, dy;				// the knob's offset, -1..1 of the radius
	float	px, py;				// the knob's position, in pixels (drawn by touch.c)
	qboolean active;
} touch_stick;

// which finger holds each control (for the pressed look, and to release the right command)
static int	touch_button_finger[TOUCH_MAX_BUTTONS];
static int	touch_button_toggle[TOUCH_MAX_BUTTONS];

static int	touch_look_finger = -1;
static float	touch_look_last_x, touch_look_last_y;
static float	touch_look_rest_x, touch_look_rest_y;	// the accumulated pixels handed to the engine (whole ones)

/*
==========================================================================

Screen size, control rectangles

==========================================================================
*/

static float Touch_PixelW (void)
{
	return viddef.width > 0 ? (float)viddef.width : 1280.0f;
}

static float Touch_PixelH (void)
{
	return viddef.height > 0 ? (float)viddef.height : 720.0f;
}

/* The controls can be scaled as a group (touch_scale): their layout is in fractions of the screen, this multiplies the
   width and the height of each, and keeps the centre. */
static float Touch_ControlScale (void)
{
	return touch_scale && touch_scale->value > 0.3f ? touch_scale->value : 1.0f;
}

void TouchInput_ButtonRect (int index, float *x, float *y, float *w, float *h)
{
	const touch_button_t	*b = &touch_layout.button[index];
	float					s = Touch_ControlScale ();
	float					sw = Touch_PixelW (), sh = Touch_PixelH ();

	*w = b->w * sw * s;
	*h = b->h * sh * s;
	*x = b->x * sw - *w * 0.5f;
	*y = b->y * sh - *h * 0.5f;
}

qboolean TouchInput_IsPressed (int index)
{
	return index >= 0 && index < touch_layout.count && touch_button_finger[index] != 0;
}

qboolean TouchInput_StickState (float *px, float *py, float *radius, float *dx, float *dy, qboolean *active)
{
	if (!touch_stick.button)
		return false;
	if (px)		*px = touch_stick.px;
	if (py)		*py = touch_stick.py;
	if (radius)	*radius = touch_stick.radius;
	if (dx)		*dx = touch_stick.dx;
	if (dy)		*dy = touch_stick.dy;
	if (active)	*active = touch_stick.active;
	return true;
}

/*
==========================================================================

Commands and keys

==========================================================================
*/

/* touch_edit is the editor's own switch (the gear control, or the launcher): not a game command */
static void Touch_RunCommand (const char *cmd)
{
	char	line[128];

	if (!cmd || !cmd[0])
		return;
	if (!Q_stricmp ((char *)cmd, "touch_edit"))
	{
		if (TouchEdit_Open_ ())
			TouchEdit_Close (true);
		else
			TouchEdit_Open ();
		return;
	}
	Com_sprintf (line, sizeof(line), "%s\n", cmd);
	Cbuf_ExecuteText (EXEC_NOW, line);
}

static void Touch_ButtonPress (int index)
{
	touch_button_t	*b = &touch_layout.button[index];

	switch (b->act)
	{
	case TA_CMD:
		Touch_RunCommand (b->cmd);
		break;
	case TA_KEY:
		if (b->key)
			Key_Event (b->key, true, Sys_Milliseconds ());
		break;
	case TA_TOGGLE:
		if (touch_button_toggle[index])
			Touch_RunCommand (b->cmd2);
		else
			Touch_RunCommand (b->cmd);
		touch_button_toggle[index] ^= 1;
		break;
	default:
		break;
	}
}

static void Touch_ButtonRelease (int index)
{
	touch_button_t	*b = &touch_layout.button[index];

	if (b->act == TA_CMD && b->cmd2[0])
		Touch_RunCommand (b->cmd2);
	else if (b->act == TA_KEY && b->key)
		Key_Event (b->key, false, Sys_Milliseconds ());
}

/*
==========================================================================

Fingers

==========================================================================
*/

static int Touch_FindFinger (SDL_FingerID id)
{
	int		i;

	for (i = 0; i < TOUCH_MAX_FINGERS; i++)
		if (touch_fingers[i].id == id && id != 0)
			return i;
	return -1;
}

static int Touch_FreeFinger (void)
{
	int		i;

	for (i = 0; i < TOUCH_MAX_FINGERS; i++)
		if (!touch_fingers[i].id)
			return i;
	return -1;
}

static int Touch_HitTest (float x, float y)
{
	int		i;
	float	bx, by, bw, bh;
	qboolean game = cls.state == ca_active && cls.key_dest == key_game;
	qboolean menu = cls.key_dest == key_menu;
	qboolean console = cls.key_dest == key_console;

	for (i = touch_layout.count - 1; i >= 0; i--)		// the last drawn is on top
	{
		const touch_button_t *b = &touch_layout.button[i];
		qboolean always = !Q_stricmp ((char *)b->name, "menu") || !Q_stricmp ((char *)b->name, "editor");
		qboolean menu_only = (b->flags & TF_MENU_ONLY) != 0;

		if (b->flags & TF_HIDDEN)
			continue;
		if (console && !always)
			continue;
		if (!always && menu_only != menu)
			continue;
		if (!always && !menu && !game && !menu_only)
			continue;
		TouchInput_ButtonRect (i, &bx, &by, &bw, &bh);
		// a finger is about 8 mm wide: the target is a little bigger than the picture
		if (x >= bx - 6 && x <= bx + bw + 6 && y >= by - 6 && y <= by + bh + 6)
			return i;
	}
	return -1;
}

static qboolean Touch_InLookArea (float x, float y)
{
	float	sw = Touch_PixelW (), sh = Touch_PixelH ();
	float	x0 = touch_layout.look_x * sw, y0 = touch_layout.look_y * sh;
	float	x1 = x0 + touch_layout.look_w * sw, y1 = y0 + touch_layout.look_h * sh;

	return x >= x0 && x <= x1 && y >= y0 && y <= y1;
}

static void Touch_StickBegin (int finger, float x, float y)
{
	float	bx, by, bw, bh;

	touch_stick.button = 0;
	{
		int		i;

		for (i = 0; i < touch_layout.count; i++)
			if (touch_layout.button[i].act == TA_STICK && !(touch_layout.button[i].flags & TF_HIDDEN))
			{
				touch_stick.button = i + 1;		// 1-based: 0 is "no stick in this layout"
				break;
			}
	}
	TouchInput_ButtonRect (touch_stick.button ? touch_stick.button - 1 : 0, &bx, &by, &bw, &bh);
	touch_stick.bx = bx + bw * 0.5f;
	touch_stick.by = by + bh * 0.5f;
	touch_stick.radius = (bw < bh ? bw : bh) * 0.5f;
	touch_stick.finger = finger;
	touch_stick.active = true;
	touch_stick.px = touch_stick.bx;
	touch_stick.py = touch_stick.by;
	(void)x;
	(void)y;
}

static void Touch_StickMove (float x, float y)
{
	float	dx, dy, len;

	if (!touch_stick.active || touch_stick.radius <= 1)
		return;
	dx = x - touch_stick.bx;
	dy = y - touch_stick.by;
	len = sqrtf (dx * dx + dy * dy);
	if (len > touch_stick.radius && len > 0)
	{
		dx *= touch_stick.radius / len;
		dy *= touch_stick.radius / len;
		len = touch_stick.radius;
	}
	touch_stick.px = touch_stick.bx + dx;
	touch_stick.py = touch_stick.by + dy;
	touch_stick.dx = len > 1 ? dx / touch_stick.radius : 0;
	touch_stick.dy = len > 1 ? dy / touch_stick.radius : 0;
}

static void Touch_StickEnd (void)
{
	touch_stick.active = false;
	touch_stick.finger = -1;
	touch_stick.dx = touch_stick.dy = 0;
	touch_stick.px = touch_stick.bx;
	touch_stick.py = touch_stick.by;
}

void TouchInput_Reset (void)
{
	int		i;

	for (i = 0; i < touch_layout.count; i++)
	{
		if (touch_button_finger[i])
		{
			Touch_ButtonRelease (i);
			touch_button_finger[i] = 0;
		}
	}
	Touch_StickEnd ();
	touch_look_finger = -1;
	touch_look_rest_x = touch_look_rest_y = 0;
}

/*
==========================================================================

The event

==========================================================================
*/

static void TouchEvent_FingerDown (const SDL_TouchFingerEvent *t)
{
	int		slot, button;
	float	x = t->x * Touch_PixelW (), y = t->y * Touch_PixelH ();

	if ((slot = Touch_FindFinger (t->fingerID)) >= 0)
		return;				// a finger SDL reported twice (a rotation): the first report stands
	if (TouchEdit_Open_ ())
	{
		TouchEdit_Event_ (t);			// the editor takes every finger while it is open
		return;
	}
	if (!touch_layout.count || (touch_enabled && !touch_enabled->value))
		return;

	button = Touch_HitTest (x, y);
	if (button >= 0)
	{
		if (touch_layout.button[button].act == TA_STICK)
		{
			if (touch_stick.active)
				return;		// one thumb on the stick
			if ((slot = Touch_FreeFinger ()) < 0)
				return;
			touch_fingers[slot].id = t->fingerID;
			touch_fingers[slot].kind = TF_KIND_STICK;
			touch_fingers[slot].button = button;
			touch_fingers[slot].start_x = touch_fingers[slot].x = x;
			touch_fingers[slot].start_y = touch_fingers[slot].y = y;
			Touch_StickBegin (slot, x, y);
			touch_stick.button = button + 1;
			Touch_StickMove (x, y);
			return;
		}
		if (touch_button_finger[button])
			return;
		if ((slot = Touch_FreeFinger ()) < 0)
			return;
		touch_fingers[slot].id = t->fingerID;
		touch_fingers[slot].kind = TF_KIND_BUTTON;
		touch_fingers[slot].button = button;
		touch_fingers[slot].start_x = touch_fingers[slot].x = x;
		touch_fingers[slot].start_y = touch_fingers[slot].y = y;
		touch_button_finger[button] = (int)t->fingerID;
		Touch_ButtonPress (button);
		return;
	}
	if (!Touch_InLookArea (x, y))
		return;
	if (touch_look_finger >= 0)
		return;				// one thumb turns the view
	if ((slot = Touch_FreeFinger ()) < 0)
		return;
	touch_fingers[slot].id = t->fingerID;
	touch_fingers[slot].kind = TF_KIND_LOOK;
	touch_fingers[slot].button = -1;
	touch_fingers[slot].start_x = touch_fingers[slot].x = x;
	touch_fingers[slot].start_y = touch_fingers[slot].y = y;
	touch_look_finger = (int)t->fingerID;
	touch_look_last_x = x;
	touch_look_last_y = y;
}

static void TouchEvent_FingerMotion (const SDL_TouchFingerEvent *t)
{
	int		slot;
	float	x = t->x * Touch_PixelW (), y = t->y * Touch_PixelH ();

	if (TouchEdit_Open_ ())
	{
		TouchEdit_Event_ (t);
		return;
	}
	if ((slot = Touch_FindFinger (t->fingerID)) < 0)
		return;
	touch_fingers[slot].x = x;
	touch_fingers[slot].y = y;
	switch (touch_fingers[slot].kind)
	{
	case TF_KIND_STICK:
		Touch_StickMove (x, y);
		break;
	case TF_KIND_LOOK:
	{
		float	speed = touch_look_speed && touch_look_speed->value > 0 ? touch_look_speed->value : 1.0f;
		float	dx = (x - touch_look_last_x) * speed;
		float	dy = (y - touch_look_last_y) * speed;

		touch_look_last_x = x;
		touch_look_last_y = y;
		touch_look_rest_x += dx;
		touch_look_rest_y += dy;
		{
			int	ix = (int)touch_look_rest_x, iy = (int)touch_look_rest_y;

			if (ix || iy)
			{
				touch_look_rest_x -= (float)ix;
				touch_look_rest_y -= (float)iy;
				IN_SDLVirtualMotion (ix, iy);
			}
		}
		break;
	}
	default:
		break;
	}
}

static void TouchEvent_FingerUp (const SDL_TouchFingerEvent *t, qboolean canceled)
{
	int		slot, button, i;

	if (TouchEdit_Open_ ())
	{
		TouchEdit_Event_ (t);
		return;
	}
	if ((slot = Touch_FindFinger (t->fingerID)) < 0)
		return;
	button = touch_fingers[slot].button;
	switch (touch_fingers[slot].kind)
	{
	case TF_KIND_BUTTON:
		if (button >= 0 && button < touch_layout.count && touch_button_finger[button] == (int)t->fingerID)
		{
			touch_button_finger[button] = 0;
			Touch_ButtonRelease (button);
		}
		break;
	case TF_KIND_STICK:
		Touch_StickEnd ();
		break;
	case TF_KIND_LOOK:
		if (touch_look_finger == (int)t->fingerID)
			touch_look_finger = -1;
		break;
	default:
		break;
	}
	touch_fingers[slot].id = 0;
	touch_fingers[slot].kind = TF_KIND_NONE;
	touch_fingers[slot].button = -1;
	(void)canceled;

	// every other record of this finger (the editor may have moved a control under it)
	for (i = 0; i < touch_layout.count; i++)
		if (touch_button_finger[i] == (int)t->fingerID)
			touch_button_finger[i] = 0;
}

qboolean TouchInput_Event (const void *sdlevent)
{
	const SDL_Event	*ev = sdlevent;

	switch (ev->type)
	{
	case SDL_EVENT_FINGER_DOWN:
		TouchEvent_FingerDown (&ev->tfinger);
		return true;
	case SDL_EVENT_FINGER_MOTION:
		TouchEvent_FingerMotion (&ev->tfinger);
		return true;
	case SDL_EVENT_FINGER_UP:
	case SDL_EVENT_FINGER_CANCELED:
		TouchEvent_FingerUp (&ev->tfinger, ev->type == SDL_EVENT_FINGER_CANCELED);
		return true;
	case SDL_EVENT_KEY_DOWN:
	case SDL_EVENT_KEY_UP:
		// the phone's back button is the game's Escape (SDL keeps the activity alive for it: SDL_HINT_ANDROID_TRAP_BACK_BUTTON)
		if (ev->key.scancode == SDL_SCANCODE_AC_BACK)
		{
			if (ev->key.down && !ev->key.repeat)
				Key_Event (K_ESCAPE, true, Sys_Milliseconds ());
			else if (!ev->key.down)
				Key_Event (K_ESCAPE, false, Sys_Milliseconds ());
			return true;
		}
		return false;
	default:
		return false;
	}
}

/*
==========================================================================

The frame, the movement

==========================================================================
*/

void TouchInput_Init (void)
{
	int		i;

	memset (touch_fingers, 0, sizeof(touch_fingers));
	for (i = 0; i < touch_layout.count; i++)
	{
		touch_button_finger[i] = 0;
		touch_button_toggle[i] = 0;
	}
	touch_stick.button = 0;
	Touch_StickEnd ();
	touch_look_finger = -1;
	touch_ready = true;
}

void TouchInput_Frame (void)
{
	// the editor's own state is stepped by touch_edit.c; the controls need nothing here
}

/* The stick, added to the frame's usercmd by client/cl_input.c (CL_CreateCmd). Forward is -y (up on the screen), side
   is x; the speeds are the player's own (cl_forwardspeed / cl_sidespeed), so a phone's stick moves exactly as fast as
   the keys do. A slight dead zone keeps a resting thumb from creeping. */
void TouchInput_AddMove (int *forward, int *side, int *up)
{
	float	fx = touch_stick.dx, fy = touch_stick.dy;
	float	len, speed;

	if (!touch_stick.active || !forward || !side)
		return;
	len = sqrtf (fx * fx + fy * fy);
	if (len < 0.14f)
		return;
	if (len > 1)
		len = 1;
	// the dead zone is scaled away, so the first millimetre past it is slow, not a jump
	len = (len - 0.14f) / 0.86f;
	speed = cl_forwardspeed ? cl_forwardspeed->value : 200.0f;
	if (speed <= 0)
		speed = 200.0f;
	{
		float	nx = fx / (sqrtf (fx * fx + fy * fy) > 0 ? sqrtf (fx * fx + fy * fy) : 1);
		float	ny = fy / (sqrtf (fx * fx + fy * fy) > 0 ? sqrtf (fx * fx + fy * fy) : 1);

		*forward += (int)((-ny) * len * speed);
		*side += (int)(nx * len * speed);
	}
	if (up)
		*up += 0;
}

qboolean TouchInput_Editing (void)
{
	return TouchEdit_Open_ ();
}

void TouchInput_EditorChanged (void)
{
	// a finger on a control while the editor opens: let everything go, the editor takes the glass
	TouchInput_Reset ();
}
