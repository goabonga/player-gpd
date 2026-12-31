/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/*
 * picture.h - drawing an RGB picture on the terminal with libchafa.
 *
 * The picture is turned into the escape sequences that fit the terminal: true
 * colour block characters by default, or a real image (sixel, kitty) on a
 * terminal that has graphics. The sequences are written straight to the
 * output, next to what curses draws: the caller keeps the area free of
 * curses content and draws the picture again when curses may have painted
 * over it.
 */
#ifndef PLAYER_GPD_PICTURE_H
#define PLAYER_GPD_PICTURE_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

typedef enum player_gpd_graphics {
	PLAYER_GPD_GRAPHICS_AUTO = 0, /* what the terminal advertises */
	PLAYER_GPD_GRAPHICS_SYMBOLS,  /* block characters in true colour */
	PLAYER_GPD_GRAPHICS_SIXEL,
	PLAYER_GPD_GRAPHICS_SIXEL_TMUX, /* sixel wrapped for tmux to pass on
					   untouched (allow-passthrough on) */
	PLAYER_GPD_GRAPHICS_KITTY
} player_gpd_graphics;

/* Parse "auto", "symbols", "sixel", "sixel-tmux" or "kitty". */
bool player_gpd_graphics_parse(const char *name, player_gpd_graphics *out);

/* Whether a reply to the device attributes request (ESC [ c), such as
 * "\033[?1;2;4c", lists sixel graphics (attribute 4). */
bool player_gpd_graphics_reply_has_sixel(const char *reply);

/* Ask the terminal on the standard input and output whether it has sixel
 * graphics, waiting a fraction of a second for the answer. Call it before
 * curses takes the terminal. A terminal that does not answer, or no terminal,
 * gives false. Under tmux the answer is tmux's, from what its client has. */
bool player_gpd_graphics_probe_sixel(void);

typedef struct player_gpd_picture player_gpd_picture;

/* Detect the terminal from the environment of the process. */
player_gpd_picture *player_gpd_picture_new(player_gpd_graphics choice);

/* The same for an environment given as "NAME=value" strings, NULL ended. */
player_gpd_picture *player_gpd_picture_new_for(player_gpd_graphics choice,
					       char **environment);

void player_gpd_picture_free(player_gpd_picture *picture);

/* Whether pictures are real images rather than characters. */
bool player_gpd_picture_is_graphic(const player_gpd_picture *picture);

/* Size in pixels worth preparing for an area of cols x rows cells. */
void player_gpd_picture_pixels(const player_gpd_picture *picture, int cols,
			       int rows, int *width, int *height);

/* Draw an RGB24 picture of width x height pixels, centred and scaled to fit
 * the area of cols x rows cells at row y, column x. False on failure. */
bool player_gpd_picture_draw(player_gpd_picture *picture, FILE *out,
			     const uint8_t *rgb, int width, int height, int y,
			     int x, int cols, int rows);

/* Blank the area with spaces (erases a graphic too). */
void player_gpd_picture_clear(const player_gpd_picture *picture, FILE *out,
			      int y, int x, int cols, int rows);

#endif /* PLAYER_GPD_PICTURE_H */
