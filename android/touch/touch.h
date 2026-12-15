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
 * touch.h: the on-screen controls of the Android port.
 *
 * A layout is a list of controls in fractions of the screen (so it holds its shape from a 5" phone to a tablet, in
 * both landscape orientations) plus the rectangle that turns the view (the "look area"). Each control is one of:
 *
 *   TA_CMD     a console command while the finger is down: "+attack" / "-attack", "+moveup", "weapnext" (the game's own
 *              commands, so the control does what the key it stands for does, whatever the player's binds are);
 *   TA_KEY     a key number (client/keys.h): Escape for the menu, Tab for the scores;
 *   TA_TOGGLE  a tap command that alternates with a second one (crouch held or toggle, walk);
 *   TA_STICK   the movement stick: analog forward/side (client/cl_input.c) with a digital fallback;
 *   TA_LOOK    the look area (a control with no picture).
 *
 * Files: android/touch/:
 *   touch.c         Touch_* (the entry points android_local.h declares): state, the frame, the dispatch
 *   touch_config.c  the layouts on disk (<home>/touch.cfg), the defaults, profiles ("default", "lefty", "classic")
 *   touch_input.c   fingers: hit tests, the stick, the look drag, the key and command bookkeeping
 *   touch_edit.c    the layout editor: move, resize, alpha, delete, add, save, reset
 *   touch_draw.c    quads: rounded panels, circles, icons and text, handed to the renderer (ref_gl/gl_overlay.c)
 *   touch_atlas.c   the texture atlas those quads sample: the icons drawn here, the 8x8 font of touch_font8.h
 */
#ifndef TOUCH_H
#define TOUCH_H

#include "../../qcommon/qcommon.h"
#include "../platform/android_local.h"

#define TOUCH_MAX_BUTTONS	40
#define TOUCH_MAX_PROFILES	4
#define TOUCH_MAX_FINGERS	10

// ---- actions ----
enum
{
	TA_NONE = 0,
	TA_CMD,			// cmd while down, cmd2 on release ("-attack")
	TA_KEY,			// key while down
	TA_TOGGLE,		// cmd on the first tap, cmd2 on the next
	TA_STICK,
	TA_LOOK
};

// ---- pictures (the tiles touch_atlas.c draws into the atlas) ----
enum
{
	TI_NONE = 0,
	TI_ROUND,		// rounded square: the 9-patch every panel and wide button is made of
	TI_CIRCLE,
	TI_RING,
	TI_DOT,
	TI_UP,
	TI_DOWN,
	TI_LEFT,
	TI_RIGHT,
	TI_CROSS,		// crosshair
	TI_MENU,		// three bars
	TI_GEAR,
	TI_BULLET,
	TI_HAND,
	TI_PLUS,
	TI_MINUS,
	TI_CHECK,
	TI_X,
	TI_TRASH,
	TI_EYE,
	TI_SAVE,
	TI_UNDO,
	TI_CHEV_L,
	TI_CHEV_R,
	TI_DPAD,
	TI_WHITE,		// a solid tile (1x1 stretched: bars, fills)
	TI_RUN,			// running person, for the speed/run modifier
	TI_COUNT
};

// ---- control flags ----
#define TF_NONE			0
#define TF_HIDDEN		(1 << 0)	// in the layout but not drawn or touched (the editor shows it)
#define TF_RECENTER		(1 << 1)	// the stick: back to the middle when the finger lifts
#define TF_NOLABEL		(1 << 2)	// only the picture, never the text
#define TF_MENU_ONLY	(1 << 3)	// menu navigation: shown and hit-tested only while a menu is open

// ---- layout flags ----
#define TL_NONE			0
#define TL_DEFAULT		(1 << 0)	// the built-in layout of this name (Reset goes back to it)

typedef struct
{
	char	name[24];					// the id the layout file stores it under
	char	label[20];					// text under/over the picture ("" = none)
	int		act;
	char	cmd[72], cmd2[72];			// TA_CMD, TA_TOGGLE
	int		key, key2;					// TA_KEY
	float	x, y;						// centre: fractions of the screen (0..1)
	float	w, h;						// size: fraction of the screen width / height
	float	alpha;						// 0..1, multiplied by touch_alpha
	int		icon;
	int		flags;
} touch_button_t;

typedef struct
{
	char	name[24];
	int		count;
	touch_button_t	button[TOUCH_MAX_BUTTONS];
	float	look_x, look_y, look_w, look_h;	// the look area (fractions)
	int		flags;
} touch_layout_t;

// the layout being played and the one the editor started from (Cancel goes back to it)
extern touch_layout_t	touch_layout;
extern touch_layout_t	touch_layout_saved;

/*
==========================================================================
touch_config.c
==========================================================================
*/
void	TouchConfig_Load (void);						// <home>/touch.cfg, else the default profile
qboolean TouchConfig_Save (void);						// writes it back (the editor's Save)
void	TouchConfig_Default (touch_layout_t *layout, const char *profile);	// "default", "lefty", "classic"
const char *TouchConfig_Path (void);
void	TouchConfig_Copy (touch_layout_t *dst, const touch_layout_t *src);
touch_button_t *TouchConfig_Find (touch_layout_t *layout, const char *name);
touch_button_t *TouchConfig_Add (touch_layout_t *layout, int act);	// a new control (the editor's "+")

/*
==========================================================================
touch_input.c
==========================================================================
*/
void	TouchInput_Init (void);
qboolean TouchInput_Event (const void *sdlevent);		// true: the touch layer used it
void	TouchInput_Frame (void);
void	TouchInput_Reset (void);						// every key and command released
qboolean TouchInput_Editing (void);						// the editor has the fingers
void	TouchInput_AddMove (int *forward, int *side, int *up);	// the stick, from client/cl_input.c
void	TouchInput_EditorChanged (void);				// the editor opened or closed: fingers let go

/* what the drawing code (touch.c) and the editor need to see */
void	TouchInput_ButtonRect (int index, float *x, float *y, float *w, float *h);	// pixels
qboolean TouchInput_IsPressed (int index);
qboolean TouchInput_StickState (float *px, float *py, float *radius, float *dx, float *dy, qboolean *active);
extern cvar_t	*touch_enabled, *touch_scale, *touch_alpha, *touch_look_speed, *touch_edit;
extern qboolean	touch_ready;

/*
==========================================================================
touch_edit.c
==========================================================================
*/
void	TouchEdit_Open (void);
void	TouchEdit_Close (qboolean save);
qboolean TouchEdit_Open_ (void);						// is the editor open
qboolean TouchEdit_Event (const void *sdlevent);		// true: the editor used it
void	TouchEdit_Event_ (const void *finger_event);	// the finger the touch layer took for it (SDL_TouchFingerEvent)
void	TouchEdit_Draw (void);							// its panels, over the controls

/*
==========================================================================
touch_draw.c  (a frame's quads; they go to the renderer at TD_Flush)
==========================================================================
*/
typedef struct
{
	float	x, y, w, h;			// pixels, origin top left
	float	u0, v0, u1, v1;		// the atlas
	float	r, g, b, a;
} touch_quad_t;

void	TD_Begin (void);
int		TD_Flush (void);								// hands the list to the renderer, true when it drew them
void	TD_Push (float x, float y, float w, float h, int tile, const float *rgba);	// a whole tile of the atlas
void	TD_TilePart (float x, float y, float w, float h, int tile, float su0, float sv0, float su1, float sv1,
				const float *rgba);
void	TD_Fill (float x, float y, float w, float h, const float *rgba);
void	TD_Panel (float x, float y, float w, float h, float radius, const float *rgba);
void	TD_Circle (float cx, float cy, float diameter, const float *rgba);
void	TD_Ring (float cx, float cy, float diameter, const float *rgba);
void	TD_Icon (int icon, float cx, float cy, float size, const float *rgba);
void	TD_Tint (float *out, const float *c, float a);				// the colour at a scaled alpha
void	TD_Plate (float x, float y, float w, float h, float radius, const float *edge, float rim, const float *plate);
void	TD_DiscPlate (float cx, float cy, float diameter, const float *edge, float rim, const float *plate);
float	TD_SnapText (float want);						// the font's 8x8 cells at a whole multiple of 8: crisp labels
void	TD_Text (const char *text, float x, float y, float height, const float *rgba);
float	TD_TextWidth (const char *text, float height);
void	TD_TextCentered (const char *text, float cx, float y, float height, const float *rgba);
void	TD_TextRight (const char *text, float right, float y, float height, const float *rgba);
void	TD_Border (float x, float y, float w, float h, float thickness, const float *rgba);
int		TD_QuadCount (void);

/*
==========================================================================
touch_atlas.c
==========================================================================
*/
void	TouchAtlas_Build (void);						// makes both textures once (re.Overlay*)
qboolean TouchAtlas_Ready (void);
void	TouchAtlas_TileUV (int tile, float *u0, float *v0, float *u1, float *v1);
void	TouchAtlas_GlyphUV (int c, float *u0, float *v0, float *u1, float *v1);
#define TOUCH_ATLAS_SIZE	512

// colours (r, g, b, a) the controls use
extern const float	touch_col_white[4];
extern const float	touch_col_text[4];
extern const float	touch_col_dim[4];
extern const float	touch_col_accent[4];
extern const float	touch_col_panel[4];
extern const float	touch_col_bar[4];
extern const float	touch_col_button[4];
extern const float	touch_col_edge[4];
extern const float	touch_col_pressed[4];
extern const float	touch_col_pressedge[4];
extern const float	touch_col_ink[4];
extern const float	touch_col_shadow[4];

#endif	// TOUCH_H
