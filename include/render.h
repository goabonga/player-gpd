/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/*
 * render.h - a thread that puts the picture of a video on the terminal.
 *
 * Turning a picture into escape sequences and writing them can take long,
 * especially a sixel image over a slow link. This thread does both, so the
 * thread that reads the keys and runs curses never waits for them. The
 * picture always shown is the latest one: those that came while a write was
 * still going on are skipped.
 *
 * Both threads write to the same terminal, so curses output goes through
 * player_gpd_render_begin_refresh() and player_gpd_render_end_refresh(), which
 * keep the two from interleaving. The picture is drawn after the curses refresh
 * that follows the placement, never before, since curses may paint over it.
 */
#ifndef PLAYER_GPD_RENDER_H
#define PLAYER_GPD_RENDER_H

#include "picture.h"
#include "video.h"

#include <stdbool.h>
#include <stdio.h>

typedef struct player_gpd_render player_gpd_render;

/* Start drawing with drawer on out. NULL on failure. */
player_gpd_render *player_gpd_render_start(player_gpd_picture *drawer,
					   FILE *out);

/* Stop the thread. The drawer is not freed. */
void player_gpd_render_stop(player_gpd_render *render);

/* Where the picture of video goes: cells y, x, w, h on a screen of
 * lines x cols. A NULL video shows nothing. Once it returns, video is no
 * longer used by the thread when it is NULL or has changed. The video
 * must have been given an area of player_gpd_picture_pixels(w, h). */
void player_gpd_render_place(player_gpd_render *render, player_gpd_video *video,
			     int y, int x, int w, int h, int lines, int cols);

/* Curses repainted (or will repaint) the whole screen: draw the picture
 * again after the next refresh. */
void player_gpd_render_wipe(player_gpd_render *render);

/* Take the terminal for a curses refresh. False when the picture is being
 * written: try again at the next turn, without waiting. */
bool player_gpd_render_begin_refresh(player_gpd_render *render);

/* Give the terminal back after the refresh. */
void player_gpd_render_end_refresh(player_gpd_render *render);

/* Number of pictures written so far. */
unsigned long player_gpd_render_written(player_gpd_render *render);

#endif /* PLAYER_GPD_RENDER_H */
