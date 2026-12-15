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
 * touch_edit.c: the layout editor.
 *
 * The gear control in the game (or `touch_edit 1`, or the launcher's "Настроить управление") opens this over the
 * running game, which is paused: every control of the layout is drawn in place, and the player can
 *
 *   - tap a control to select it, then drag it anywhere on the screen (it snaps to the edges and the middle);
 *   - drag the small square at its bottom-right corner to resize it;
 *   - use the bar at the bottom for its size, its transparency, its picture, a duplicate, or its removal;
 *   - add a new control, or select the look area (the translucent rectangle) and drag its edges;
 *   - SAVE (the tick) writes <home>/touch.cfg, RESET (the arrow) goes back to the built-in layout, and X closes
 *     without saving (the layout that was loaded comes back).
 *
 * Everything is drawn with the same quads as the controls (touch_draw.c), so the editor needs no pictures of its own.
 */
#include "touch.h"
#include "../../client/client.h"
#include "../../client/cl_sys.h"
#include "../../client/vid.h"
#include <math.h>
#include <SDL3/SDL.h>

#define EDIT_MAX_ITEMS	24
#define EDIT_SEL_NONE	(-1)
#define EDIT_SEL_LOOK	(-2)

enum
{
	EI_NONE = 0,
	EI_SAVE, EI_RESET, EI_CLOSE,
	EI_ADD, EI_DEL, EI_DUP, EI_SIZEM, EI_SIZEP, EI_ALPHAM, EI_ALPHAP, EI_ICON, EI_LOOK
};

typedef struct
{
	int		id;
	float	x, y, w, h;
} edit_item_t;

static qboolean	edit_open;
static int		edit_sel = EDIT_SEL_NONE;
static int		edit_drag;			// 0 none, 1 moving the control, 2 resizing it, 3 the look area
static float	edit_drag_dx, edit_drag_dy;	// where the finger went down inside the control
static float	edit_drag_w, edit_drag_h;
static qboolean	edit_paused_here;
static char		edit_message[64];
static float	edit_message_time;

static edit_item_t	edit_items[EDIT_MAX_ITEMS];
static int			edit_item_count;

static float Edit_PW (void) { return viddef.width > 0 ? (float)viddef.width : 1280.0f; }
static float Edit_PH (void) { return viddef.height > 0 ? (float)viddef.height : 720.0f; }

static float Edit_Clamp (float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

static void Edit_Message (const char *text)
{
	Android_CopyString (edit_message, text, sizeof(edit_message));
	edit_message_time = (float)Sys_Milliseconds () * 0.001f + 1.6f;
}

/*
==========================================================================

The editor's own bar (the same rectangles are drawn and hit-tested)

==========================================================================
*/

static void Edit_AddItem (int id, float x, float y, float w, float h)
{
	if (edit_item_count >= EDIT_MAX_ITEMS)
		return;
	edit_items[edit_item_count].id = id;
	edit_items[edit_item_count].x = x;
	edit_items[edit_item_count].y = y;
	edit_items[edit_item_count].w = w;
	edit_items[edit_item_count].h = h;
	edit_item_count++;
}

static void Edit_Layout (void)
{
	float	w = Edit_PW (), h = Edit_PH ();
	float	bar = h * 0.105f;			// the top bar
	float	bar2 = h * 0.115f;			// the bottom bar
	float	bs = bar * 0.68f;			// a button in a bar
	float	y;

	edit_item_count = 0;
	// top right: save, reset, close
	y = (bar - bs) * 0.5f;
	Edit_AddItem (EI_SAVE, w - bs * 1.4f, y, bs, bs);
	Edit_AddItem (EI_RESET, w - bs * 2.8f, y, bs, bs);
	Edit_AddItem (EI_CLOSE, w - bs * 4.2f, y, bs, bs);

	// the bottom bar: the selection's operations
	y = h - bar2 + (bar2 - bs) * 0.5f;
	Edit_AddItem (EI_ADD, w * 0.02f, y, bs, bs);
	Edit_AddItem (EI_DUP, w * 0.02f + bs * 1.3f, y, bs, bs);
	Edit_AddItem (EI_DEL, w * 0.02f + bs * 2.6f, y, bs, bs);
	Edit_AddItem (EI_SIZEM, w * 0.50f, y, bs, bs);
	Edit_AddItem (EI_SIZEP, w * 0.50f + bs * 1.3f, y, bs, bs);
	Edit_AddItem (EI_ALPHAM, w * 0.50f + bs * 2.6f, y, bs, bs);
	Edit_AddItem (EI_ALPHAP, w * 0.50f + bs * 3.9f, y, bs, bs);
	Edit_AddItem (EI_ICON, w * 0.50f + bs * 5.2f, y, bs, bs);
	Edit_AddItem (EI_LOOK, w * 0.02f + bs * 3.9f, y, bs * 2.2f, bs);
}

static int Edit_HitItem (float x, float y)
{
	int		i;

	for (i = edit_item_count - 1; i >= 0; i--)
		if (x >= edit_items[i].x && x <= edit_items[i].x + edit_items[i].w
			&& y >= edit_items[i].y && y <= edit_items[i].y + edit_items[i].h)
			return edit_items[i].id;
	return EI_NONE;
}

// the resize handle of the selected control: a square at its bottom-right corner
static qboolean Edit_HandleRect (float *x, float *y, float *s)
{
	float	bx, by, bw, bh;

	if (edit_sel < 0 || edit_sel == EDIT_SEL_LOOK)
		return false;
	TouchInput_ButtonRect (edit_sel, &bx, &by, &bw, &bh);
	*s = Edit_PH () * 0.060f;
	*x = bx + bw - *s * 0.5f;
	*y = by + bh - *s * 0.5f;
	return true;
}

/*
==========================================================================

Opening and closing

==========================================================================
*/

void TouchEdit_Open (void)
{
	if (edit_open)
		return;
	edit_open = true;
	edit_sel = EDIT_SEL_NONE;
	edit_drag = 0;
	edit_message[0] = 0;
	TouchConfig_Copy (&touch_layout_saved, &touch_layout);
	TouchInput_EditorChanged ();
	// a single-player game pauses (the player is not shot while moving the controls around)
	if ((Cvar_VariableValue ("paused") == 0) && (cls.state == ca_active))
	{
		Cbuf_ExecuteText (EXEC_NOW, "pause\n");
		edit_paused_here = true;
	}
	Com_Printf ("touch: editor open (%d controls)\n", touch_layout.count);
}

void TouchEdit_Close (qboolean save)
{
	if (!edit_open)
		return;
	if (save)
		TouchConfig_Save ();
	else
	{
		TouchConfig_Copy (&touch_layout, &touch_layout_saved);
		Com_Printf ("touch: editor closed, layout not saved\n");
	}
	edit_open = false;
	edit_drag = 0;
	edit_sel = EDIT_SEL_NONE;
	TouchInput_EditorChanged ();
	if (edit_paused_here && Cvar_VariableValue ("paused") != 0)
		Cbuf_ExecuteText (EXEC_NOW, "pause\n");
	edit_paused_here = false;
}

qboolean TouchEdit_Open_ (void)
{
	return edit_open;
}

/*
==========================================================================

Actions

==========================================================================
*/

static void Edit_Rescale (touch_button_t *b, float f)
{
	b->w = Edit_Clamp (b->w * f, 0.03f, 0.55f);
	b->h = Edit_Clamp (b->h * f, 0.03f, 0.75f);
}

static void Edit_RunAction (int id)
{
	touch_button_t	*b = edit_sel >= 0 ? &touch_layout.button[edit_sel] : NULL;

	switch (id)
	{
	case EI_SAVE:
		TouchEdit_Close (true);
		Edit_Message ("SAVED");
		break;
	case EI_CLOSE:
		TouchEdit_Close (false);
		break;
	case EI_RESET:
		TouchConfig_Default (&touch_layout, Cvar_VariableString ("touch_profile"));
		if (!touch_layout.count)
			TouchConfig_Default (&touch_layout, "default");
		edit_sel = EDIT_SEL_NONE;
		Edit_Message ("RESET");
		break;
	case EI_ADD:
	{
		touch_button_t	*nb = TouchConfig_Add (&touch_layout, TA_CMD);

		if (nb)
		{
			edit_sel = (int)(nb - touch_layout.button);
			Android_CopyString (nb->cmd, "+use", sizeof(nb->cmd));
			Android_CopyString (nb->cmd2, "-use", sizeof(nb->cmd2));
			Android_CopyString (nb->label, "USE", sizeof(nb->label));
			Edit_Message ("ADDED");
		}
		break;
	}
	case EI_DUP:
		if (b && touch_layout.count < TOUCH_MAX_BUTTONS)
		{
			touch_layout.button[touch_layout.count] = *b;
			Com_sprintf (touch_layout.button[touch_layout.count].name, sizeof(b->name), "copy%d", touch_layout.count);
			touch_layout.button[touch_layout.count].x += 0.04f;
			edit_sel = touch_layout.count;
			touch_layout.count++;
			Edit_Message ("COPY");
		}
		break;
	case EI_DEL:
		if (b)
		{
			int		i;

			for (i = edit_sel; i < touch_layout.count - 1; i++)
				touch_layout.button[i] = touch_layout.button[i + 1];
			touch_layout.count--;
			edit_sel = EDIT_SEL_NONE;
			Edit_Message ("DELETED");
		}
		break;
	case EI_SIZEM:	if (b) Edit_Rescale (b, 0.92f);	break;
	case EI_SIZEP:	if (b) Edit_Rescale (b, 1.08f);	break;
	case EI_ALPHAM:
		if (b)		b->alpha = Edit_Clamp (b->alpha - 0.1f, 0.05f, 1.0f);
		else		touch_alpha->value = Edit_Clamp (touch_alpha->value - 0.05f, 0.05f, 1.0f);
		break;
	case EI_ALPHAP:
		if (b)		b->alpha = Edit_Clamp (b->alpha + 0.1f, 0.05f, 1.0f);
		else		touch_alpha->value = Edit_Clamp (touch_alpha->value + 0.05f, 0.05f, 1.0f);
		break;
	case EI_ICON:
		if (b)
		{
			b->icon = b->icon + 1;
			if (b->icon >= TI_COUNT)
				b->icon = TI_ROUND;
			b->flags |= TF_NOLABEL;		// the picture was chosen on purpose: keep the label off it
		}
		break;
	case EI_LOOK:
		edit_sel = EDIT_SEL_LOOK;
		Edit_Message ("LOOK AREA");
		break;
	default:
		break;
	}
}

/*
==========================================================================

The fingers

==========================================================================
*/

void TouchEdit_Event_ (const void *finger_event)
{
	const SDL_TouchFingerEvent	*t = finger_event;
	float						x = t->x * Edit_PW (), y = t->y * Edit_PH ();
	int							id;

	switch (t->type)
	{
	case SDL_EVENT_FINGER_DOWN:
	{
		if ((id = Edit_HitItem (x, y)) != EI_NONE)
		{
			Edit_RunAction (id);
			return;
		}
		// the bar area never moves a control (it would be dragged by a tap)
		if (y < Edit_PH () * 0.11f || y > Edit_PH () * 0.88f)
			return;
		{
			float	hx, hy, hs;

			if (Edit_HandleRect (&hx, &hy, &hs) && x >= hx && x <= hx + hs && y >= hy && y <= hy + hs)
			{
				edit_drag = 2;
				edit_drag_w = touch_layout.button[edit_sel].w;
				edit_drag_h = touch_layout.button[edit_sel].h;
				return;
			}
		}
		{
			int		i;
			float	bx, by, bw, bh;

			for (i = touch_layout.count - 1; i >= 0; i--)
			{
				TouchInput_ButtonRect (i, &bx, &by, &bw, &bh);
				if (x >= bx && x <= bx + bw && y >= by && y <= by + bh)
				{
					edit_sel = i;
					edit_drag = 1;
					edit_drag_dx = x - bx;
					edit_drag_dy = y - by;
					return;
				}
			}
		}
		{
			float	lx = touch_layout.look_x * Edit_PW (), ly = touch_layout.look_y * Edit_PH ();
			float	lw = touch_layout.look_w * Edit_PW (), lh = touch_layout.look_h * Edit_PH ();

			if (x >= lx && x <= lx + lw && y >= ly && y <= ly + lh)
			{
				// the area's bottom-right corner resizes it; anywhere else selects it
				if (x >= lx + lw - 40 && y >= ly + lh - 40)
				{
					edit_sel = EDIT_SEL_LOOK;
					edit_drag = 3;
					edit_drag_w = (x - lx) / Edit_PW ();
					edit_drag_h = (y - ly) / Edit_PH ();
				}
				else
				{
					edit_sel = EDIT_SEL_LOOK;
					edit_drag = 0;
				}
				return;
			}
		}
		edit_sel = EDIT_SEL_NONE;
		edit_drag = 0;
		break;
	}
	case SDL_EVENT_FINGER_MOTION:
	{
		touch_button_t	*b = edit_sel >= 0 ? &touch_layout.button[edit_sel] : NULL;

		if (!edit_drag)
			return;
		if (edit_drag == 3)
		{
			touch_layout.look_w = Edit_Clamp ((x - touch_layout.look_x * Edit_PW ()) / Edit_PW (), 0.10f, 1.0f);
			touch_layout.look_h = Edit_Clamp ((y - touch_layout.look_y * Edit_PH ()) / Edit_PH (), 0.10f, 1.0f);
			return;
		}
		if (!b)
			return;
		if (edit_drag == 1)
		{
			b->x = (x - edit_drag_dx + b->w * Edit_PW () * 0.5f) / Edit_PW ();
			b->y = (y - edit_drag_dy + b->h * Edit_PH () * 0.5f) / Edit_PH ();
			b->x = Edit_Clamp (b->x, b->w * 0.5f, 1.0f - b->w * 0.5f);
			b->y = Edit_Clamp (b->y, b->h * 0.5f, 1.0f - b->h * 0.5f);
		}
		else if (edit_drag == 2)
		{
			float	bx, by, bw, bh;

			TouchInput_ButtonRect (edit_sel, &bx, &by, &bw, &bh);
			b->w = Edit_Clamp ((x - bx) / Edit_PW (), 0.03f, 0.55f);
			b->h = Edit_Clamp ((y - by) / Edit_PH (), 0.03f, 0.75f);
			(void)edit_drag_w;
			(void)edit_drag_h;
		}
		break;
	}
	case SDL_EVENT_FINGER_UP:
	case SDL_EVENT_FINGER_CANCELED:
		edit_drag = 0;
		break;
	default:
		break;
	}
}

qboolean TouchEdit_Event (const void *sdlevent)
{
	const SDL_Event	*ev = sdlevent;

	if (!edit_open)
		return false;
	if (ev->type == SDL_EVENT_FINGER_DOWN || ev->type == SDL_EVENT_FINGER_MOTION || ev->type == SDL_EVENT_FINGER_UP
		|| ev->type == SDL_EVENT_FINGER_CANCELED)
	{
		TouchEdit_Event_ (&ev->tfinger);
		return true;
	}
	return false;
}

/*
==========================================================================

Drawing

==========================================================================
*/
void TouchEdit_Draw (void)
{
	float	w = Edit_PW (), h = Edit_PH ();
	float	bar = h * 0.105f, bar2 = h * 0.115f;
	int		i;
	char	line[96];
	float	txt = h * 0.030f;

	Edit_Layout ();

	// the bars
	TD_Fill (0, 0, w, bar, (const float[4]){ 0.05f, 0.05f, 0.06f, 0.88f });
	TD_Fill (0, h - bar2, w, bar2, (const float[4]){ 0.05f, 0.05f, 0.06f, 0.88f });
	TD_Text ("CONTROLS", w * 0.02f, (bar - txt) * 0.5f, txt, touch_col_text);

	// the look area, always visible while editing
	TD_Fill (touch_layout.look_x * w, touch_layout.look_y * h, touch_layout.look_w * w, touch_layout.look_h * h,
		(const float[4]){ 0.30f, 0.55f, 0.95f, 0.10f });
	TD_Border (touch_layout.look_x * w, touch_layout.look_y * h, touch_layout.look_w * w, touch_layout.look_h * h, 2,
		(const float[4]){ 0.35f, 0.60f, 0.98f, edit_sel == EDIT_SEL_LOOK ? 0.9f : 0.35f });
	TD_TextCentered ("LOOK", (touch_layout.look_x + touch_layout.look_w * 0.5f) * w,
		(touch_layout.look_y + touch_layout.look_h) * h - txt * 2.0f, txt,
		(const float[4]){ 0.55f, 0.75f, 1.0f, 0.7f });

	// the selection
	if (edit_sel >= 0 && edit_sel < touch_layout.count)
	{
		float	bx, by, bw, bh, hx, hy, hs;
		char	info[64];

		TouchInput_ButtonRect (edit_sel, &bx, &by, &bw, &bh);
		TD_Border (bx - 3, by - 3, bw + 6, bh + 6, 3, touch_col_accent);
		if (Edit_HandleRect (&hx, &hy, &hs))
		{
			TD_Panel (hx, hy, hs, hs, hs * 0.3f, touch_col_accent);
			TD_Icon (TI_PLUS, hx + hs * 0.5f, hy + hs * 0.5f, hs * 0.7f, touch_col_white);
		}
		Com_sprintf (info, sizeof(info), "%s  %d%%", touch_layout.button[edit_sel].name,
			(int)(touch_layout.button[edit_sel].alpha * 100.0f));
		TD_TextCentered (info, bx + bw * 0.5f, by - txt * 1.35f, txt, touch_col_accent);
	}

	// the operation buttons
	for (i = 0; i < edit_item_count; i++)
	{
		const edit_item_t	*it = &edit_items[i];
		int					icon = TI_NONE;
		float				cx = it->x + it->w * 0.5f, cy = it->y + it->h * 0.5f;

		switch (it->id)
		{
		case EI_SAVE:	icon = TI_CHECK;	break;
		case EI_RESET:	icon = TI_UNDO;		break;
		case EI_CLOSE:	icon = TI_X;		break;
		case EI_ADD:	icon = TI_PLUS;		break;
		case EI_DUP:	icon = TI_SAVE;		break;
		case EI_DEL:	icon = TI_TRASH;	break;
		case EI_SIZEM:	icon = TI_MINUS;	break;
		case EI_SIZEP:	icon = TI_PLUS;		break;
		case EI_ALPHAM:	icon = TI_EYE;		break;
		case EI_ALPHAP:	icon = TI_EYE;		break;
		case EI_ICON:	icon = TI_GEAR;		break;
		case EI_LOOK:	icon = TI_CROSS;	break;
		default:		break;
		}
		TD_Panel (it->x, it->y, it->w, it->h, it->h * 0.28f,
			(it->id == EI_SAVE || it->id == EI_CLOSE) ? (const float[4]){ 0.30f, 0.10f, 0.08f, 0.95f }
			: (const float[4]){ 0.13f, 0.13f, 0.14f, 0.95f });
		if (it->id == EI_ALPHAM)
			TD_TextCentered ("-", cx, cy - txt * 0.45f, txt, touch_col_text);
		else if (it->id == EI_ALPHAP)
			TD_TextCentered ("+", cx, cy - txt * 0.45f, txt, touch_col_text);
		TD_Icon (icon, cx, cy, it->h * 0.62f, touch_col_text);
		if (it->id == EI_LOOK)
			TD_TextCentered ("LOOK", cx + it->w * 0.12f, cy - txt * 0.45f, txt * 0.8f, touch_col_text);
	}

	// hints: what the operations do, and the size numbers of the selection
	if (edit_sel >= 0 && edit_sel < touch_layout.count)
	{
		Com_sprintf (line, sizeof(line), "SIZE %d X %d   ALPHA %d", (int)(touch_layout.button[edit_sel].w * 1000),
			(int)(touch_layout.button[edit_sel].h * 1000), (int)(touch_layout.button[edit_sel].alpha * 100));
		TD_Text (line, w * 0.50f, h - bar2 - txt * 1.6f, txt * 0.85f, touch_col_dim);
	}
	else if (!edit_sel)
	{
		TD_Text ("TAP A CONTROL TO MOVE IT", w * 0.5f - TD_TextWidth ("TAP A CONTROL TO MOVE IT", txt * 0.9f) * 0.5f,
			h - bar2 - txt * 1.6f, txt * 0.9f, touch_col_dim);
	}

	if (edit_message[0] && (float)Sys_Milliseconds () * 0.001f < edit_message_time)
		TD_TextCentered (edit_message, w * 0.5f, bar * 1.3f, txt * 1.2f, touch_col_accent);
}
