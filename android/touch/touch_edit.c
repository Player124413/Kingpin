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
	int			id;
	float		x, y, w, h;
	qboolean	on;			// usable with what is selected now
	int			icon;
	const char	*label;		// the caption beside the picture ("" for a square icon button)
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
static float Edit_BarH (void) { return Edit_PH () * 0.095f; }	// the bar of the title and the save buttons
static float Edit_Bar2H (void) { return Edit_PH () * 0.115f; }	// the bar of the selection's operations

static float Edit_Clamp (float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* 8x8 atlas type needs a dark keyline on top of the moving game image. Draw a small black shadow first, then the
 * snapped bone-white glyphs: this keeps the editor's labels legible over both bright walls and the translucent bars. */
static void Edit_Text (const char *text, float x, float y, float height, const float *ink)
{
	static const float shadow[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
	TD_Text (text, x + 2.0f, y + 2.0f, height, shadow);
	TD_Text (text, x, y, height, ink);
}

static void Edit_TextCentered (const char *text, float cx, float y, float height, const float *ink)
{
	Edit_Text (text, cx - TD_TextWidth (text, height) * 0.5f, y, height, ink);
}

static void Edit_TextRight (const char *text, float right, float y, float height, const float *ink)
{
	Edit_Text (text, right - TD_TextWidth (text, height), y, height, ink);
}

static void Edit_Message (const char *text)
{
	Android_CopyString (edit_message, text, sizeof(edit_message));
	edit_message_time = (float)Sys_Milliseconds () * 0.001f + 1.6f;
}

/*
==========================================================================

The editor's own bars (the same rectangles are drawn and hit-tested)

==========================================================================
*/

static void Edit_AddItem (int id, int icon, const char *label, float x, float y, float w, float h, qboolean on)
{
	if (edit_item_count >= EDIT_MAX_ITEMS)
		return;
	edit_items[edit_item_count].id = id;
	edit_items[edit_item_count].icon = icon;
	edit_items[edit_item_count].label = label;
	edit_items[edit_item_count].x = x;
	edit_items[edit_item_count].y = y;
	edit_items[edit_item_count].w = w;
	edit_items[edit_item_count].h = h;
	edit_items[edit_item_count].on = on;
	edit_item_count++;
}

// a caption button's width: its padding, its picture, the gap and the caption
static float Edit_ItemW (const char *label, float h, float th)
{
	if (!label || !label[0])
		return h;
	return h * 0.34f + h * 0.52f + th * 0.36f + TD_TextWidth (label, th) + h * 0.40f;
}

static void Edit_Layout (void)
{
	float	w = Edit_PW (), h = Edit_PH ();
	float	bar = Edit_BarH (), bar2 = Edit_Bar2H ();
	float	bs, gap, x, y, th, widths[9], total = 0.0f, available, scale = 1.0f;
	int		i;
	qboolean sel = (edit_sel >= 0 && edit_sel < touch_layout.count);
	static const char *labels[9] = { "ADD", "COPY", "DEL", "LOOK", "SIZE-", "SIZE+", "ICON", "FADE-", "FADE+" };
	static const int ids[9] = { EI_ADD, EI_DUP, EI_DEL, EI_LOOK, EI_SIZEM, EI_SIZEP, EI_ICON, EI_ALPHAM, EI_ALPHAP };
	static const int icons[9] = { TI_PLUS, TI_SAVE, TI_TRASH, TI_CROSS, TI_MINUS, TI_PLUS, TI_GEAR, TI_EYE, TI_EYE };
	static const qboolean needs_selection[9] = { false, true, true, false, true, true, true, false, false };

	edit_item_count = 0;

	// the top bar, right end: close without saving, back to the built-in layout, save
	bs = bar * 0.68f;
	gap = bs * 0.18f;
	y = (bar - bs) * 0.5f;
	x = w - bs - bar * 0.22f;
	Edit_AddItem (EI_SAVE, TI_CHECK, "", x, y, bs, bs, true);
	x -= bs + gap;
	Edit_AddItem (EI_RESET, TI_UNDO, "", x, y, bs, bs, true);
	x -= bs + gap;
	Edit_AddItem (EI_CLOSE, TI_X, "", x, y, bs, bs, true);

	// the bottom bar: a real button includes its caption in the drawing and in its hit rectangle
	bs = bar2 * 0.62f;
	gap = bs * 0.16f;
	th = TD_SnapText (bs * 0.38f);
	for (i = 0; i < 9; i++)
	{
		widths[i] = Edit_ItemW (labels[i], bs, th);
		total += widths[i];
		if (i == 2 || i == 6)
			total += gap * 2.5f;
		else if (i < 8)
			total += gap;
	}
	// reserve room for the explanatory line at the right; shrink the toolbar on narrow landscape screens
	available = w - bar2 * 0.36f - TD_TextWidth ("SIZE 100% X 100%", TD_SnapText (bar2 * 0.32f)) - bar2 * 0.55f;
	if (total > available && available > 0)
	{
		scale = available / total;
		bs *= scale;
		gap *= scale;
		th = TD_SnapText (bs * 0.38f);
		total = 0.0f;
		for (i = 0; i < 9; i++)
		{
			widths[i] = Edit_ItemW (labels[i], bs, th);
			total += widths[i];
			if (i == 2 || i == 6)
				total += gap * 2.5f;
			else if (i < 8)
				total += gap;
		}
	}
	y = h - bar2 + (bar2 - bs) * 0.5f;
	x = bar2 * 0.18f;
	for (i = 0; i < 9; i++)
	{
		Edit_AddItem (ids[i], icons[i], labels[i], x, y, widths[i], bs, !needs_selection[i] || sel);
		x += widths[i];
		if (i == 2 || i == 6)
			x += gap * 2.5f;
		else if (i < 8)
			x += gap;
	}
}

static int Edit_HitItem (float x, float y)
{
	int		i;
	float	h = Edit_PH (), top = Edit_BarH (), bottom = Edit_Bar2H ();

	for (i = edit_item_count - 1; i >= 0; i--)
	{
		const edit_item_t *it = &edit_items[i];
		float pad = it->h * 0.12f;
		qboolean in_top = it->y < top;
		qboolean band = in_top ? (y >= 0 && y <= top) : (y >= h - bottom && y <= h);

		// The finger's target is the whole height of the bar, not just the little painted plate. A small horizontal
		// cushion covers coordinate rounding on phones without making adjacent actions steal one another's taps.
		if (band && x >= it->x - pad && x <= it->x + it->w + pad)
			return it->on ? it->id : EI_NONE;
	}
	return EI_NONE;
}

// the editor's bars are not the layout's: a tap there never drags a control
static qboolean Edit_InBar (float y)
{
	return y <= Edit_BarH () + 2.0f || y >= Edit_PH () - Edit_Bar2H () - 2.0f;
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

	// A finger can arrive before the first editor frame is drawn, and after a selection changes the enabled actions.
	Edit_Layout ();
	switch (t->type)
	{
	case SDL_EVENT_FINGER_DOWN:
	{
		if ((id = Edit_HitItem (x, y)) != EI_NONE)
		{
			Edit_RunAction (id);
			return;
		}
		// the bars never move a control (it would be dragged by a tap on them)
		if (Edit_InBar (y))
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
/*
=================
Edit_Bar

A bar of the editor: black metal, a brass hairline on the edge that faces the game, and the darker line under it that
gives the metal a thickness.
=================
*/
static void Edit_Bar (float y, float h, qboolean top)
{
	float	w = Edit_PW ();
	float	bar[4], hair[4], shade[4];

	TD_Tint (bar, touch_col_bar, 1.0f);
	TD_Tint (hair, touch_col_edge, top ? 0.55f : 0.45f);
	TD_Tint (shade, touch_col_shadow, 0.55f);

	TD_Fill (0, y, w, h, bar);
	if (top)
	{
		TD_Fill (0, y + h - 2, w, 2, hair);
		TD_Fill (0, y + h, w, 2, shade);
	}
	else
	{
		TD_Fill (0, y, w, 2, hair);
		TD_Fill (0, y - 2, w, 2, shade);
	}
}

/*
=================
Edit_Button

One operation of a bar: a plate, its picture, and its caption when it has one. A button that cannot be used with what
is selected now is drawn dim and does not answer a tap.
=================
*/
static void Edit_Button (const edit_item_t *it)
{
	float	a = it->on ? 1.0f : 0.30f;
	float	edge[4], plate[4], ink[4];
	float	th = TD_SnapText (it->h * 0.38f);
	float	icon = it->h * 0.52f;
	float	tw = it->label && it->label[0] ? TD_TextWidth (it->label, th) : 0.0f;
	float	gap = th * 0.36f;
	float	pad = it->h * 0.34f;
	float	total = icon + (tw > 0 ? gap + tw : 0.0f);
	float	x = it->x + (tw > 0 ? pad : (it->w - total) * 0.5f), cy = it->y + it->h * 0.5f;
	const float	*rim = (it->id == EI_SAVE) ? touch_col_accent : touch_col_edge;
	const float	*base = (it->id == EI_SAVE) ? touch_col_pressed : touch_col_button;

	TD_Tint (edge, rim, a * 0.95f);
	TD_Tint (plate, base, a);
	TD_Tint (ink, it->on ? touch_col_ink : touch_col_dim, a);
	TD_Plate (it->x, it->y, it->w, it->h, it->h * 0.30f, edge, 2.0f, plate);
	TD_Icon (it->icon, x + icon * 0.5f, cy, icon, ink);
	if (tw > 0)
		Edit_Text (it->label, x + icon + gap, cy - th * 0.5f, th, ink);
}

/*
=================
Edit_Bracket

The four corners of the selection: an accent L at each corner, which reads as a mark on the layout rather than a frame
around it (and leaves the control itself visible while it is moved).
=================
*/
static void Edit_Bracket (float x, float y, float w, float h, const float *rgba)
{
	float	arm = (w < h ? w : h) * 0.24f, t = 3.0f;

	if (arm < 8.0f)
		arm = 8.0f;
	TD_Fill (x, y, arm, t, rgba);
	TD_Fill (x, y, t, arm, rgba);
	TD_Fill (x + w - arm, y, arm, t, rgba);
	TD_Fill (x + w - t, y, t, arm, rgba);
	TD_Fill (x, y + h - t, arm, t, rgba);
	TD_Fill (x, y + h - arm, t, arm, rgba);
	TD_Fill (x + w - arm, y + h - t, arm, t, rgba);
	TD_Fill (x + w - t, y + h - arm, t, arm, rgba);
}

/* a caption on a small plate: what the selection is, how big, how transparent */
static void Edit_Chip (const char *text, float cx, float y, float th, const float *ink)
{
	float	w = TD_TextWidth (text, th) + th * 1.10f, h = th * 1.65f;
	float	plate[4];

	TD_Tint (plate, touch_col_bar, 0.94f);
	TD_Plate (cx - w * 0.5f, y, w, h, h * 0.35f, NULL, 0, plate);
	Edit_TextCentered (text, cx, y + (h - th) * 0.5f, th, ink);
}

void TouchEdit_Draw (void)
{
	float	w = Edit_PW (), h = Edit_PH ();
	float	bar = Edit_BarH (), bar2 = Edit_Bar2H ();
	float	th = TD_SnapText (bar * 0.42f);
	float	foot = TD_SnapText (bar2 * 0.32f);
	int		i;
	char	line[96];
	qboolean sel = (edit_sel >= 0 && edit_sel < touch_layout.count);

	Edit_Layout ();

	// the game under the editor, taken down a step so the layout reads as a thing over it
	TD_Fill (0, 0, w, h, (const float[4]){ 0.0f, 0.0f, 0.0f, 0.35f });

	// the look area: where a drag turns the player; it is what is left of the screen for the thumb
	{
		float	lx = touch_layout.look_x * w, ly = touch_layout.look_y * h;
		float	lw = touch_layout.look_w * w, lh = touch_layout.look_h * h;
		float	fill[4], line2[4];

		TD_Tint (fill, touch_col_edge, 0.10f);
		TD_Tint (line2, edit_sel == EDIT_SEL_LOOK ? touch_col_accent : touch_col_edge,
			edit_sel == EDIT_SEL_LOOK ? 1.0f : 0.55f);
		TD_Fill (lx, ly, lw, lh, fill);
		TD_Border (lx, ly, lw, lh, 2, line2);

	}

	// the selection: its corners, its numbers, and the handle that resizes it
	if (sel)
	{
		float	bx, by, bw, bh, hx, hy, hs;

		TouchInput_ButtonRect (edit_sel, &bx, &by, &bw, &bh);
		Edit_Bracket (bx - 4, by - 4, bw + 8, bh + 8, touch_col_accent);
		Com_sprintf (line, sizeof(line), "%s  %d%%", touch_layout.button[edit_sel].name,
			(int)(touch_layout.button[edit_sel].alpha * 100.0f + 0.5f));
		Edit_Chip (line, bx + bw * 0.5f, by - foot * 2.4f, foot, touch_col_text);
		if (Edit_HandleRect (&hx, &hy, &hs))
		{
			float	edge[4], plate[4];

			TD_Tint (edge, touch_col_pressedge, 1.0f);
			TD_Tint (plate, touch_col_accent, 0.95f);
			TD_DiscPlate (hx + hs * 0.5f, hy + hs * 0.5f, hs, edge, 2.0f, plate);
			TD_Icon (TI_PLUS, hx + hs * 0.5f, hy + hs * 0.5f, hs * 0.62f, touch_col_white);
		}
	}

	// the bars and their operations
	Edit_Bar (0, bar, true);
	Edit_Bar (h - bar2, bar2, false);
	Edit_Text ("BUTTON LAYOUT", bar * 0.34f, (bar - th) * 0.5f, th, touch_col_text);
	for (i = 0; i < edit_item_count; i++)
		Edit_Button (&edit_items[i]);

	// what the bottom bar does to the selection, or how to start
	if (sel)
		Com_sprintf (line, sizeof(line), "DRAG TO MOVE");
	else if (edit_sel == EDIT_SEL_LOOK)
		Com_sprintf (line, sizeof(line), "DRAG TO LOOK");
	else
		Com_sprintf (line, sizeof(line), "TAP TO SELECT");
	Edit_TextRight (line, w - bar2 * 0.22f, h - bar2 * 0.5f - foot * 0.5f, foot, touch_col_text);

	if (edit_message[0] && (float)Sys_Milliseconds () * 0.001f < edit_message_time)
		Edit_Chip (edit_message, w * 0.5f, bar + foot * 0.8f, foot, touch_col_accent);
}
