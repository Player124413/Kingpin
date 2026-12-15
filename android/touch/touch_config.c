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
 * touch_config.c: the control layouts on disk and the built-in ones.
 *
 * <home>/touch.cfg, one line per thing, everything in fractions of the screen so one layout fits every phone:
 *
 *   version 1
 *   profile default
 *   look 0.30 0.00 0.70 1.00
 *   button fire cmd 0.865 0.735 0.150 0.210 1.00 12 0 "" "+attack" "-attack"
 *
 * A control's fields are: name, action (cmd / key / toggle / stick / look), centre x, centre y, width, height, alpha,
 * icon number (touch.h TI_*), flags, label, the command (or the key number) and the release command. The editor writes
 * the same file, so a layout can also be edited by hand and shared.
 */
#include "touch.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

touch_layout_t	touch_layout;
touch_layout_t	touch_layout_saved;

#define TOUCH_CONFIG_NAME	"touch.cfg"
#define TOUCH_CONFIG_VERSION	3

static char	touch_config_path[MAX_OSPATH];

const char *TouchConfig_Path (void)
{
	if (!touch_config_path[0])
	{
		if (android_home_dir[0])
			Com_sprintf (touch_config_path, sizeof(touch_config_path), "%s/" TOUCH_CONFIG_NAME, android_home_dir);
		else
			Android_CopyString (touch_config_path, TOUCH_CONFIG_NAME, sizeof(touch_config_path));
	}
	return touch_config_path;
}

void TouchConfig_Copy (touch_layout_t *dst, const touch_layout_t *src)
{
	memcpy (dst, src, sizeof(*dst));
}

static const char *TouchConfig_ActionName (int act)
{
	switch (act)
	{
	case TA_CMD:	return "cmd";
	case TA_KEY:	return "key";
	case TA_TOGGLE:	return "toggle";
	case TA_STICK:	return "stick";
	case TA_LOOK:	return "look";
	default:		return "none";
	}
}

static int TouchConfig_ActionFromName (const char *name)
{
	if (!Q_stricmp ((char *)name, "cmd"))		return TA_CMD;
	if (!Q_stricmp ((char *)name, "key"))		return TA_KEY;
	if (!Q_stricmp ((char *)name, "toggle"))	return TA_TOGGLE;
	if (!Q_stricmp ((char *)name, "stick"))		return TA_STICK;
	if (!Q_stricmp ((char *)name, "look"))		return TA_LOOK;
	return TA_NONE;
}

/*
==========================================================================

The built-in layouts

==========================================================================
*/

/*
The jump: Kingpin's command is +moveup (client/cl_input.c), not +jump - the layout of the first Android builds said
+jump, and the engine answered "Unknown command" to every press of the button. The mapping stays, so a touch.cfg a
player already saved keeps working after the fix.
*/
static void TouchConfig_CopyCommand (char *dest, size_t size, const char *cmd)
{
	static const struct
	{
		const char	*was, *is;
	} fixed[] = {
		{ "+jump", "+moveup" }, { "-jump", "-moveup" },
		{ "+use", "+activate" }, { "-use", "-activate" }
	};
	int			 i;

	for (i = 0 ; i < (int)(sizeof (fixed) / sizeof (fixed[0])) ; i++)
		if (cmd && !Q_stricmp ((char *)cmd, (char *)fixed[i].was))
			cmd = fixed[i].is;
	Android_CopyString (dest, cmd ? cmd : "", size);
}

static touch_button_t *TouchConfig_Def (touch_layout_t *layout, const char *name, int act, int icon,
	float x, float y, float w, float h, const char *label, const char *cmd, const char *cmd2)
{
	touch_button_t	*b;

	if (layout->count >= TOUCH_MAX_BUTTONS)
		return NULL;
	b = &layout->button[layout->count++];
	memset (b, 0, sizeof(*b));
	Android_CopyString (b->name, name, sizeof(b->name));
	Android_CopyString (b->label, label ? label : "", sizeof(b->label));
	b->act = act;
	TouchConfig_CopyCommand (b->cmd, sizeof(b->cmd), cmd);
	TouchConfig_CopyCommand (b->cmd2, sizeof(b->cmd2), cmd2);
	b->x = x;
	b->y = y;
	b->w = w;
	b->h = h;
	b->alpha = 1.0f;
	b->icon = icon;
	b->flags = TF_NONE;
	return b;
}

/* The default layout of the port: the stick under the left thumb, fire under the right one (where the thumb rests),
   jump and crouch around it, the weapon keys on the inside, and the menu controls at the top right corner. */
static void TouchConfig_DefaultRight (touch_layout_t *layout, qboolean lefty)
{
	float	m = lefty ? -1.0f : 1.0f;		// mirrored around the middle for a left-handed layout
	float	cx = lefty ? 0.135f : 0.865f;

	TouchConfig_Def (layout, "fire", TA_CMD, TI_BULLET, cx, 0.735f, 0.150f, 0.210f, "", "+attack", "-attack");
	TouchConfig_Def (layout, "jump", TA_CMD, TI_UP, cx - m * 0.145f, 0.640f, 0.090f, 0.140f, "", "+moveup", "-moveup");
	TouchConfig_Def (layout, "crouch", TA_CMD, TI_DOWN, cx - m * 0.145f, 0.880f, 0.090f, 0.140f, "", "+movedown", "-movedown");
	TouchConfig_Def (layout, "use", TA_CMD, TI_HAND, cx - m * 0.270f, 0.760f, 0.080f, 0.130f, "", "+activate", "-activate");
	TouchConfig_Def (layout, "weapprev", TA_CMD, TI_CHEV_L, cx - m * 0.375f, 0.620f, 0.055f, 0.095f, "", "weapprev", NULL);
	TouchConfig_Def (layout, "weapnext", TA_CMD, TI_CHEV_R, cx - m * 0.375f, 0.880f, 0.055f, 0.095f, "", "weapnext", NULL);
}

/* Menu movement is a separate set of touch buttons: the game's +attack / +use controls do not navigate its menus. */
static void TouchConfig_MenuButtons (touch_layout_t *layout, qboolean lefty)
{
	float x = lefty ? 0.90f : 0.10f;
	touch_button_t *b;

	if (!TouchConfig_Find (layout, "menu_up"))
	{
		b = TouchConfig_Def (layout, "menu_up", TA_KEY, TI_UP, x, 0.715f, 0.095f, 0.150f, "", "", NULL);
		if (b) { b->key = 128; b->flags |= TF_MENU_ONLY; }	// K_UPARROW
	}
	if (!TouchConfig_Find (layout, "menu_down"))
	{
		b = TouchConfig_Def (layout, "menu_down", TA_KEY, TI_DOWN, x, 0.885f, 0.095f, 0.150f, "", "", NULL);
		if (b) { b->key = 129; b->flags |= TF_MENU_ONLY; }	// K_DOWNARROW
	}
	if (!TouchConfig_Find (layout, "menu_left"))
	{
		b = TouchConfig_Def (layout, "menu_left", TA_KEY, TI_LEFT, lefty ? 0.88f : 0.12f, 0.80f,
			0.070f, 0.120f, "", "", NULL);
		if (b) { b->key = 130; b->flags |= TF_MENU_ONLY; }	// K_LEFTARROW
	}
	if (!TouchConfig_Find (layout, "menu_right"))
	{
		b = TouchConfig_Def (layout, "menu_right", TA_KEY, TI_RIGHT, lefty ? 0.64f : 0.36f, 0.80f,
			0.070f, 0.120f, "", "", NULL);
		if (b) { b->key = 131; b->flags |= TF_MENU_ONLY; }	// K_RIGHTARROW
	}
	if (!TouchConfig_Find (layout, "menu_select"))
	{
		b = TouchConfig_Def (layout, "menu_select", TA_KEY, TI_CHECK, lefty ? 0.76f : 0.24f, 0.80f,
			0.16f, 0.17f, "", "", NULL);
		if (b) { b->key = 13; b->flags |= TF_MENU_ONLY; }	// K_ENTER
	}
}

static void TouchConfig_DefaultCommon (touch_layout_t *layout, qboolean lefty)
{
	// Escape and editor are icon-only; the editor itself has large, explicit text labels.
	TouchConfig_Def (layout, "menu", TA_KEY, TI_MENU, lefty ? 0.035f : 0.965f, 0.090f, 0.060f, 0.100f, "", "", NULL);
	TouchConfig_Def (layout, "editor", TA_CMD, TI_GEAR, lefty ? 0.035f : 0.965f, 0.230f, 0.075f, 0.095f, "", "touch_edit", NULL);
	{
		touch_button_t *b = TouchConfig_Find (layout, "menu");
		if (b) b->key = 27;	// K_ESCAPE (client/keys.h)
	}
	TouchConfig_MenuButtons (layout, lefty);
}

/* Essential actions beyond movement/aim/fire: reload, notebook/inventory, item select/use, flashlight, run and NPC
 * replies/orders. Keep them as pictograms, grouped left of the right-hand action cluster (mirrored for left-handed players). */
static void TouchConfig_GameButtons (touch_layout_t *layout, qboolean lefty)
{
	float x1 = lefty ? 0.615f : 0.385f;
	float x2 = lefty ? 0.700f : 0.300f;
	float w = 0.060f, h = 0.100f;

	if (!TouchConfig_Find (layout, "inven"))
		TouchConfig_Def (layout, "inven", TA_CMD, TI_HAND, x1, 0.590f, w, h, "", "inven", NULL);
	if (!TouchConfig_Find (layout, "invprev"))
		TouchConfig_Def (layout, "invprev", TA_CMD, TI_CHEV_L, x1, 0.735f, w, h, "", "invprev", NULL);
	if (!TouchConfig_Find (layout, "invuse"))
		TouchConfig_Def (layout, "invuse", TA_CMD, TI_CHECK, x1, 0.880f, w, h, "", "invuse", NULL);
	if (!TouchConfig_Find (layout, "reload"))
		TouchConfig_Def (layout, "reload", TA_CMD, TI_BULLET, x2, 0.590f, w, h, "", "reload", NULL);
	if (!TouchConfig_Find (layout, "invnext"))
		TouchConfig_Def (layout, "invnext", TA_CMD, TI_CHEV_R, x2, 0.735f, w, h, "", "invnext", NULL);
	if (!TouchConfig_Find (layout, "flashlight"))
		TouchConfig_Def (layout, "flashlight", TA_CMD, TI_EYE, x2, 0.880f, w, h, "", "flashlight", NULL);
	if (!TouchConfig_Find (layout, "run"))
	{
		touch_button_t *b = TouchConfig_Find (layout, "sneak");
		if (b)
		{
			Android_CopyString (b->name, "run", sizeof(b->name));
			Android_CopyString (b->cmd, "+speed", sizeof(b->cmd));
			Android_CopyString (b->cmd2, "-speed", sizeof(b->cmd2));
			b->icon = TI_RUN;
			b->label[0] = 0;
		}
		else
			TouchConfig_Def (layout, "run", TA_CMD, TI_RUN, 0.500f, 0.750f,
				0.055f, 0.090f, "", "+speed", "-speed");
	}
	// Kingpin's conversation and gang-order replies are server commands, not menu keys. Keep them available as icons.
	if (!TouchConfig_Find (layout, "reply_yes"))
		TouchConfig_Def (layout, "reply_yes", TA_CMD, TI_CHECK, lefty ? 0.615f : 0.385f, 0.430f,
			0.055f, 0.090f, "", "key1", NULL);
	if (!TouchConfig_Find (layout, "reply_order"))
		TouchConfig_Def (layout, "reply_order", TA_CMD, TI_HAND, 0.500f, 0.430f,
			0.055f, 0.090f, "", "key2", NULL);
	if (!TouchConfig_Find (layout, "reply_no"))
		TouchConfig_Def (layout, "reply_no", TA_CMD, TI_X, lefty ? 0.385f : 0.615f, 0.430f,
			0.055f, 0.090f, "", "key3", NULL);
}

void TouchConfig_Default (touch_layout_t *layout, const char *profile)
{
	qboolean	lefty = profile && !Q_stricmp ((char *)profile, "lefty");

	memset (layout, 0, sizeof(*layout));
	Android_CopyString (layout->name, lefty ? "lefty" : "default", sizeof(layout->name));
	layout->flags = TL_DEFAULT;

	// the look area: everything the right thumb can reach, minus the controls (they are tested first)
	layout->look_x = lefty ? 0.0f : 0.26f;
	layout->look_y = 0.0f;
	layout->look_w = 0.74f;
	layout->look_h = 1.0f;

	{
		float	cx = lefty ? 0.865f : 0.135f;

		TouchConfig_Def (layout, "stick", TA_STICK, TI_RING, cx, 0.740f, 0.230f, 0.380f, "", "", NULL)->flags = TF_RECENTER;
	}
	TouchConfig_DefaultRight (layout, lefty);
	TouchConfig_DefaultCommon (layout, lefty);
	TouchConfig_GameButtons (layout, lefty);

	if (profile && !Q_stricmp ((char *)profile, "classic"))
	{
		// the "classic" profile: no stick, four arrow buttons (for players who prefer them) and the same right side
		touch_button_t	*stick = TouchConfig_Find (layout, "stick");
		float			y;

		if (stick)
		{
			stick->act = TA_CMD;
			stick->icon = TI_DPAD;
			stick->flags = TF_NONE;
			Android_CopyString (stick->name, "dpad_forward", sizeof(stick->name));
			Android_CopyString (stick->cmd, "+forward", sizeof(stick->cmd));
			Android_CopyString (stick->cmd2, "-forward", sizeof(stick->cmd2));
			stick->x = lefty ? 0.865f : 0.135f;
			stick->y = 0.560f;
			stick->w = 0.080f;
			stick->h = 0.130f;
			stick->icon = TI_UP;
			stick->label[0] = 0;
		}
		for (y = 0; y < 4; y++)
		{
			const char	*name = y == 0 ? "dpad_left" : (y == 1 ? "dpad_right" : (y == 2 ? "dpad_back" : "dpad_extra"));
			const char	*cmd = y == 0 ? "+moveleft" : (y == 1 ? "+moveright" : (y == 2 ? "-forward" : "+movedown"));
			const char	*rel = y == 0 ? "-moveleft" : (y == 1 ? "-moveright" : (y == 2 ? "+forward" : "-movedown"));
			int			icon = y == 0 ? TI_LEFT : (y == 1 ? TI_RIGHT : (y == 2 ? TI_DOWN : TI_DOWN));
			float		dx = y == 0 ? -0.085f : (y == 1 ? 0.085f : 0.0f);
			float		dy = y == 2 ? -0.125f : (y == 3 ? 0.125f : 0.0f);

			if (y == 3)
				continue;
			TouchConfig_Def (layout, name, TA_CMD, icon, (lefty ? 0.865f : 0.135f) + (lefty ? -dx : dx),
				0.740f + dy, 0.070f, 0.115f, "", cmd, rel);
		}
		Android_CopyString (layout->name, "classic", sizeof(layout->name));
	}
}

/*
==========================================================================

Reading and writing

==========================================================================
*/

// the next token of a line: whitespace separated, "quoted" allowed; NULL at the end
static char *TouchConfig_Token (char **line)
{
	char	*p = *line, *start;

	while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
		p++;
	if (!*p)
	{
		*line = p;
		return NULL;
	}
	if (*p == '"')
	{
		start = ++p;
		while (*p && *p != '"')
			p++;
		if (*p)
			*p++ = 0;
		*line = p;
		return start;
	}
	start = p;
	while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n')
		p++;
	if (*p)
		*p++ = 0;
	*line = p;
	return start;
}

static float TouchConfig_Clamp (float v, float lo, float hi)
{
	return v < lo ? lo : (v > hi ? hi : v);
}

static void TouchConfig_Sanitise (touch_layout_t *layout)
{
	int		i;
	touch_button_t	*b;

	if (layout->count > TOUCH_MAX_BUTTONS)
		layout->count = TOUCH_MAX_BUTTONS;
	for (i = 0; i < layout->count; i++)
	{
		b = &layout->button[i];
		b->x = TouchConfig_Clamp (b->x, 0.0f, 1.0f);
		b->y = TouchConfig_Clamp (b->y, 0.0f, 1.0f);
		b->w = TouchConfig_Clamp (b->w, 0.02f, 0.60f);
		b->h = TouchConfig_Clamp (b->h, 0.02f, 0.90f);
		b->alpha = TouchConfig_Clamp (b->alpha, 0.05f, 1.0f);
		if (b->icon < TI_NONE || b->icon >= TI_COUNT)
			b->icon = TI_ROUND;
		if (!b->name[0])
			Com_sprintf (b->name, sizeof(b->name), "control%d", i);
	}
	layout->look_x = TouchConfig_Clamp (layout->look_x, 0.0f, 1.0f);
	layout->look_y = TouchConfig_Clamp (layout->look_y, 0.0f, 1.0f);
	layout->look_w = TouchConfig_Clamp (layout->look_w, 0.05f, 1.0f);
	layout->look_h = TouchConfig_Clamp (layout->look_h, 0.05f, 1.0f);
}

static void TouchConfig_ReadButton (touch_layout_t *layout, char **line)
{
	char			*fields[12];
	int				n = 0;
	char			*tok;
	touch_button_t	*b;

	while (n < 12 && (tok = TouchConfig_Token (line)) != NULL)
		fields[n++] = tok;
	if (n < 9 || layout->count >= TOUCH_MAX_BUTTONS)
		return;
	b = &layout->button[layout->count++];
	memset (b, 0, sizeof(*b));
	Android_CopyString (b->name, fields[0], sizeof(b->name));
	b->act = TouchConfig_ActionFromName (fields[1]);
	if (b->act == TA_NONE)
		b->act = TA_CMD;
	b->x = (float)atof (fields[2]);
	b->y = (float)atof (fields[3]);
	b->w = (float)atof (fields[4]);
	b->h = (float)atof (fields[5]);
	b->alpha = (float)atof (fields[6]);
	b->icon = atoi (fields[7]);
	b->flags = atoi (fields[8]);
	if (n > 9)
		Android_CopyString (b->label, fields[9], sizeof(b->label));
	if (n > 10)
	{
		if (b->act == TA_KEY)
			b->key = atoi (fields[10]);
		else
			TouchConfig_CopyCommand (b->cmd, sizeof(b->cmd), fields[10]);
	}
	if (n > 11)
	{
		if (b->act == TA_KEY)
			b->key2 = atoi (fields[11]);
		else
			TouchConfig_CopyCommand (b->cmd2, sizeof(b->cmd2), fields[11]);
	}
}

void TouchConfig_Load (void)
{
	char			line[512], *p;
	FILE			*fp;
	int				version = 0;
	qboolean		got_button = false, migrated = false;
	const char		*profile;
	touch_layout_t	fromFile;

	profile = Cvar_VariableString ("touch_profile");
	if (!profile || !profile[0])
		profile = "default";

	memset (&fromFile, 0, sizeof(fromFile));
	if ((fp = fopen (TouchConfig_Path (), "r")) == NULL)
	{
		TouchConfig_Default (&touch_layout, profile);
		TouchConfig_Copy (&touch_layout_saved, &touch_layout);
		return;
	}
	while (fgets (line, sizeof(line), fp) != NULL)
	{
		p = line;
		while (*p == ' ' || *p == '\t')
			p++;
		if (!*p || *p == '#' || *p == '\n' || *p == '\r' || *p == ';')
			continue;
		if (!Q_strncasecmp (p, "version", 7))
			version = atoi (p + 7);
		else if (!Q_strncasecmp (p, "profile", 7))
		{
			char	*l = p + 7;
			char	*t = TouchConfig_Token (&l);

			if (t && t[0])
				Android_CopyString (fromFile.name, t, sizeof(fromFile.name));
		}
		else if (!Q_strncasecmp (p, "look", 4))
		{
			char	*l = p + 4;
			char	*t;

			if ((t = TouchConfig_Token (&l)) != NULL)	fromFile.look_x = (float)atof (t);
			if ((t = TouchConfig_Token (&l)) != NULL)	fromFile.look_y = (float)atof (t);
			if ((t = TouchConfig_Token (&l)) != NULL)	fromFile.look_w = (float)atof (t);
			if ((t = TouchConfig_Token (&l)) != NULL)	fromFile.look_h = (float)atof (t);
		}
		else if (!Q_strncasecmp (p, "button", 6))
		{
			char	*l = p + 6;

			TouchConfig_ReadButton (&fromFile, &l);
			got_button = true;
		}
	}
	fclose (fp);

	if (version > TOUCH_CONFIG_VERSION)
		Com_Printf ("touch: %s is version %d, newer than this build (%d): reading what is known\n",
			TouchConfig_Path (), version, TOUCH_CONFIG_VERSION);
	if (!got_button || !fromFile.look_w)
	{
		// an empty or broken file: the built-in layout, saved again on the next Save
		Com_Printf ("touch: %s has no layout, using the built-in one\n", TouchConfig_Path ());
		TouchConfig_Default (&touch_layout, profile);
	}
	else
	{
		if (!fromFile.name[0])
			Android_CopyString (fromFile.name, profile, sizeof(fromFile.name));
		TouchConfig_Sanitise (&fromFile);
		TouchConfig_Copy (&touch_layout, &fromFile);
	}
	TouchConfig_MenuButtons (&touch_layout, !Q_stricmp (touch_layout.name, "lefty"));
	if (got_button && version < TOUCH_CONFIG_VERSION)
	{
		TouchConfig_GameButtons (&touch_layout, !Q_stricmp (touch_layout.name, "lefty"));
		migrated = true;
		Com_Printf ("touch: added missing gameplay actions while upgrading layout v%d to v%d\n",
			version, TOUCH_CONFIG_VERSION);
	}
	TouchConfig_Copy (&touch_layout_saved, &touch_layout);
	Com_Printf ("touch: layout \"%s\", %d controls\n", touch_layout.name, touch_layout.count);
	if (migrated)
		TouchConfig_Save ();
}

static void TouchConfig_WriteButton (FILE *fp, const touch_button_t *b)
{
	if (b->act == TA_KEY)
		fprintf (fp, "button %s %s %.4f %.4f %.4f %.4f %.3f %d %d \"%s\" %d %d\n", b->name,
			TouchConfig_ActionName (b->act), b->x, b->y, b->w, b->h, b->alpha, b->icon, b->flags, b->label,
			b->key, b->key2);
	else
		fprintf (fp, "button %s %s %.4f %.4f %.4f %.4f %.3f %d %d \"%s\" \"%s\" \"%s\"\n", b->name,
			TouchConfig_ActionName (b->act), b->x, b->y, b->w, b->h, b->alpha, b->icon, b->flags, b->label,
			b->cmd, b->cmd2);
}

qboolean TouchConfig_Save (void)
{
	char	path[MAX_OSPATH], temp[MAX_OSPATH];
	FILE	*fp;
	int		i;

	Com_sprintf (path, sizeof(path), "%s", TouchConfig_Path ());
	Com_sprintf (temp, sizeof(temp), "%s.tmp", path);
	if ((fp = fopen (temp, "w")) == NULL)
	{
		Com_Printf ("touch: %s could not be written\n", path);
		return false;
	}
	fprintf (fp, "# Kingpin: Life of Crime, Android on-screen controls\n");
	fprintf (fp, "# Written by the layout editor. Fractions of the screen: x y w h, centre first.\n");
	fprintf (fp, "# action: cmd | key | toggle | stick | look;  icon: see android/touch/touch.h (TI_*)\n");
	fprintf (fp, "version %d\n", TOUCH_CONFIG_VERSION);
	fprintf (fp, "profile \"%s\"\n", touch_layout.name);
	fprintf (fp, "look %.4f %.4f %.4f %.4f\n", touch_layout.look_x, touch_layout.look_y, touch_layout.look_w,
		touch_layout.look_h);
	for (i = 0; i < touch_layout.count; i++)
		TouchConfig_WriteButton (fp, &touch_layout.button[i]);
	if (fclose (fp) != 0)
		return false;
	remove (path);
	if (rename (temp, path) != 0)
		return false;
	TouchConfig_Copy (&touch_layout_saved, &touch_layout);
	Com_Printf ("touch: layout saved to %s (%d controls)\n", path, touch_layout.count);
	return true;
}

touch_button_t *TouchConfig_Find (touch_layout_t *layout, const char *name)
{
	int		i;

	for (i = 0; i < layout->count; i++)
		if (!Q_stricmp (layout->button[i].name, (char *)name))
			return &layout->button[i];
	return NULL;
}

touch_button_t *TouchConfig_Add (touch_layout_t *layout, int act)
{
	touch_button_t	*b;
	char			name[24];
	int				n = 1;

	if (layout->count >= TOUCH_MAX_BUTTONS)
		return NULL;
	do
	{
		Com_sprintf (name, sizeof(name), "extra%d", n++);
	} while (TouchConfig_Find (layout, name) && n < 100);
	b = &layout->button[layout->count++];
	memset (b, 0, sizeof(*b));
	Android_CopyString (b->name, name, sizeof(b->name));
	b->act = act;
	b->x = 0.5f;
	b->y = 0.5f;
	b->w = 0.08f;
	b->h = 0.13f;
	b->alpha = 1.0f;
	b->icon = TI_ROUND;
	b->flags = TF_NONE;
	Android_CopyString (b->cmd, "weapnext", sizeof(b->cmd));
	return b;
}
