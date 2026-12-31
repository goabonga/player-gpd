/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef PLAYER_GPD_OPEN_H
#define PLAYER_GPD_OPEN_H

#include <ctui/picker.h>
#include <curses.h>
#include <stdbool.h>

/* The dialog that chooses a file or a folder to play. */
typedef struct player_gpd_open {
	ctui_picker picker;
	bool open;
	char folder[CTUI_PICKER_PATH]; /* where the dialog starts */
	char chosen[CTUI_PICKER_PATH]; /* the last path chosen */
} player_gpd_open;

/* Closed, and starting in the home folder. */
void player_gpd_open_init(player_gpd_open *dialog);

/* Opens the dialog in the folder browsed last; false when no folder can be
 * read. */
bool player_gpd_open_show(player_gpd_open *dialog);

/* Feeds a key to the open dialog. True when a path was chosen: it is in
 * dialog->chosen and the dialog is closed. Esc and q close it without a
 * choice. */
bool player_gpd_open_key(player_gpd_open *dialog, int key, int lines, int cols);

/* Feeds a mouse event at screen cell (y, x): a left press selects an entry,
 * chooses the selected one or, on the close button, closes the dialog; the
 * wheel scrolls. True when a path was chosen, as for a key. */
bool player_gpd_open_mouse(player_gpd_open *dialog, int y, int x,
			   mmask_t bstate, int lines, int cols);

void player_gpd_open_draw(const player_gpd_open *dialog);

/* Closes the dialog when it is open. */
void player_gpd_open_free(player_gpd_open *dialog);

#endif /* PLAYER_GPD_OPEN_H */
