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
 * android_perf.c: the frame governor and the readout.
 *
 * Kingpin's renderer is from 1999 and its work per frame grows with the screen's pixel count. A phone's screen is
 * 2.5 million pixels; a mid-range GPU fills that at 60 FPS with this renderer only if the view is drawn below the
 * screen's resolution (ref_gl's r_render_scale) and the expensive extras stay off. The port therefore:
 *
 *   - applies the Android defaults once (a capped frame rate with non-blocking EGL swaps, bloom and the post pipeline
 *     off, no multisampling: the picture is the game's, without a slow swap queue);
 *   - watches the frame times and moves r_render_scale inside [r_dyn_res_min, r_dyn_res_max] so the frame rate stays
 *     at the display's (r_dyn_res 1, the default; the launcher exposes it as "Адаптивное разрешение"). The scale only
 *     ever moves a step at a time and only when the frame rate is off its target for a moment, so the picture does not
 *     breathe;
 *   - draws an FPS readout and a frame-time graph (r_showfps, r_perfgrap), for the player who wants the numbers.
 */
#include "../platform/android_local.h"
#include "../touch/touch.h"
#include "../../client/client.h"
#include "../../client/cl_sys.h"
#include "../../client/vid.h"
#include <math.h>

#define PERF_HISTORY	120

static cvar_t	*r_showfps, *r_perfgrap, *r_dyn_res, *r_dyn_res_min, *r_dyn_res_max, *r_render_scale;

static struct
{
	float	ms[PERF_HISTORY];		// the last frames, oldest first
	int		count, next;
	double	last_us;
	double	last_adjust;			// when r_render_scale last moved
	float	fps;					// the last whole second's average
	double	fps_time;
	int		fps_frames;
	float	scale_shown;			// the scale the readout shows
} perf;

/*
=================
Android_PerfInit

The Android defaults of the performance cvars, then the port's own.
=================
*/
void Android_PerfInit (void)
{
	// Keep the original, sharp game image on Android. The launcher's per-user config must not re-enable the post
	// pipeline or glow: on a phone both bloom and the extra resolve soften the already scaled scene.
	Cvar_Set ("r_post", "0");
	Cvar_Set ("r_bloom", "0");
	Cvar_Set ("gl_multisample", "0");
	Cvar_Set ("vid_fullscreen", "1");
	Cvar_Set ("vid_nativefs", "1");
	// The engine owns the 60 FPS cap (cl_maxfps / r_maxfps). Do not block every frame in the EGL swap as well:
	// on Android's SurfaceFlinger/compatibility-wrapper combination a swap interval of 1 can pace the menu at ~10 Hz while the
	// engine's own frame clock still reports 60. Let the compositor present the capped frames instead.
	Cvar_Set ("gl_swapinterval", "0");
	// the 2D layers: the community patch's HUD sizes at the phone's resolution
	Cvar_Set ("hudsize", "5");

	r_showfps = Cvar_Get ("r_showfps", "0", 0);
	r_perfgrap = Cvar_Get ("r_perfgrap", "0", 0);
	r_dyn_res = Cvar_Get ("r_dyn_res", "1", 0);			// the adaptive resolution: on by default on a phone
	r_dyn_res_min = Cvar_Get ("r_dyn_res_min", "0.55", 0);
	r_dyn_res_max = Cvar_Get ("r_dyn_res_max", "1.0", 0);
	r_render_scale = Cvar_Get ("r_render_scale", "1", 0);	// ref_gl owns it; touching it here only makes sure it exists

	memset (&perf, 0, sizeof(perf));
	perf.last_us = Sys_MicroSeconds ();
	perf.scale_shown = r_render_scale->value;
}

/*
=================
Perf_Target

The frame rate the governor aims at: the player's cap (cl_maxfps) or, when it is 0, the display's rate (60
on the phones that cannot say), and never above the display's own rate (a phone at 120 Hz would never reach a 144 target).
=================
*/
static float Perf_Target (void)
{
	float	fps = 0, refresh;

	if (cl_maxfps && cl_maxfps->value > 0)
		fps = cl_maxfps->value;
	refresh = Android_RefreshRate ();
	if (refresh < 30 || refresh > 240)
		refresh = 60;
	if (fps <= 0 || fps > refresh)
		fps = refresh;
	if (fps < 30)
		fps = 30;
	return fps;
}

void Android_PerfFrame (void)
{
	double	now = Sys_MicroSeconds ();
	float	dt = (float)((now - perf.last_us) * 0.001), avg = 0;
	int		i, n;

	perf.last_us = now;
	if (dt <= 0 || dt > 1000)
		return;						// a hitch the governor must not read as a frame rate (a load, a pause)

	perf.ms[perf.next] = dt;
	perf.next = (perf.next + 1) % PERF_HISTORY;
	if (perf.count < PERF_HISTORY)
		perf.count++;

	perf.fps_frames++;
	if (now - perf.fps_time >= 1000000.0)
	{
		perf.fps = (float)perf.fps_frames * 1000000.0f / (float)(now - perf.fps_time);
		perf.fps_time = now;
		perf.fps_frames = 0;
	}

	if (!r_dyn_res || !r_dyn_res->value || !r_render_scale || perf.count < 20)
		return;
	if (now - perf.last_adjust < 900000.0)
		return;						// twice a second at most: the picture settles between moves

	// the average of the last 30 frames (half a second at 60)
	n = perf.count < 30 ? perf.count : 30;
	for (i = 1; i <= n; i++)
		avg += perf.ms[(perf.next - i + PERF_HISTORY) % PERF_HISTORY];
	avg /= (float)n;

	{
		float	target = 1000.0f / Perf_Target ();
		float	scale = r_render_scale->value;
		float	lo = r_dyn_res_min->value > 0.3f ? r_dyn_res_min->value : 0.55f;
		float	hi = r_dyn_res_max->value < 1.0f ? r_dyn_res_max->value : 1.0f;
		float	want = scale;

		if (lo > hi)
			lo = hi;
		if (avg > target * 1.08f && scale > lo)
			want = scale - 0.05f;					// below the target: fewer pixels
		else if (avg < target * 0.82f && scale < hi)
			want = scale + 0.03f;					// well above it: give the pixels back
		if (want < lo)	want = lo;
		if (want > hi)	want = hi;
		if (fabsf (want - scale) >= 0.001f)
		{
			Cvar_SetValue ("r_render_scale", want);
			perf.scale_shown = want;
			perf.last_adjust = now;
		}
	}
}

/*
=================
Android_PerfWanted / Android_PerfDraw

The readout, drawn with the touch layer's quads (it has the font): "60 FPS" at the top left, and with r_perfgrap a
graph of the last 120 frames (a line at the target's frame time; bars above it are frames that missed).
=================
*/
qboolean Android_PerfWanted (void)
{
	return (r_showfps && r_showfps->value) || (r_perfgrap && r_perfgrap->value);
}

void Android_PerfDraw (void)
{
	float	w, h, txt, x, y;
	char	line[64];
	int		i;

	if (!Android_PerfWanted () || viddef.width <= 0 || viddef.height <= 0)
		return;
	w = (float)viddef.width;
	h = (float)viddef.height;
	txt = h * 0.032f;
	x = w * 0.012f;
	y = h * 0.012f;

	if (r_showfps && r_showfps->value)
	{
		const float	*col = perf.fps >= 55.0f ? (const float[4]){ 0.55f, 0.95f, 0.55f, 0.9f }
			: (perf.fps >= 45.0f ? (const float[4]){ 0.95f, 0.85f, 0.45f, 0.9f } : (const float[4]){ 0.95f, 0.45f, 0.40f, 0.9f });

		Com_sprintf (line, sizeof(line), "%d FPS  %d%%", (int)(perf.fps + 0.5f),
			(int)(r_render_scale ? r_render_scale->value * 100.0f + 0.5f : 100));
		TD_Panel (x - txt * 0.3f, y - txt * 0.25f, TD_TextWidth (line, txt) + txt * 0.6f, txt * 1.5f, txt * 0.4f,
			touch_col_panel);
		TD_Text (line, x, y, txt, col);
	}

	if (r_perfgrap && r_perfgrap->value)
	{
		float	gx = x, gy = y + txt * 2.2f, gw = w * 0.22f, gh = h * 0.10f;
		float	target = 1000.0f / Perf_Target (), scale = gh / (target * 2.2f);

		TD_Fill (gx, gy, gw, gh, (const float[4]){ 0.03f, 0.03f, 0.04f, 0.55f });
		// the target's line
		TD_Fill (gx, gy + gh - target * scale, gw, 1.0f, (const float[4]){ 0.45f, 0.45f, 0.50f, 0.7f });
		for (i = 0; i < perf.count; i++)
		{
			int		idx = (perf.next - perf.count + i + PERF_HISTORY * 2) % PERF_HISTORY;
			float	ms = perf.ms[idx], bh = ms * scale;
			float	bx = gx + gw * (float)i / (float)PERF_HISTORY;
			float	bw = gw / (float)PERF_HISTORY;
			const float	*col = ms <= target * 1.05f ? (const float[4]){ 0.40f, 0.85f, 0.45f, 0.85f }
				: (ms <= target * 1.5f ? (const float[4]){ 0.90f, 0.80f, 0.35f, 0.85f } : (const float[4]){ 0.90f, 0.35f, 0.30f, 0.85f });

			if (bh > gh)
				bh = gh;
			TD_Fill (bx, gy + gh - bh, bw > 1 ? bw - 0.5f : bw, bh, col);
		}
	}
}
