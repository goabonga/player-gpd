/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "open.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WHEEL_ROWS 3

void player_gpd_open_init(player_gpd_open *d)
{
	const char *home = getenv("HOME");

	memset(d, 0, sizeof(*d));
	snprintf(d->folder, sizeof(d->folder), "%s",
		 home && *home ? home : ".");
}

bool player_gpd_open_show(player_gpd_open *d)
{
	if (d->open)
		return true;
	if (!ctui_picker_open(&d->picker, CTUI_PICKER_ANY, d->folder))
		return false;
	d->open = true;
	return true;
}

void player_gpd_open_free(player_gpd_open *d)
{
	if (!d->open)
		return;
	ctui_picker_free(&d->picker);
	d->open = false;
}

/* Closes the dialog once it has a result; true when a path was chosen. */
static bool finish(player_gpd_open *d, ctui_dialog_result result)
{
	bool accepted = result == CTUI_DIALOG_ACCEPTED;

	if (result == CTUI_DIALOG_OPEN)
		return false;
	memcpy(d->folder, d->picker.path, sizeof(d->folder));
	if (accepted)
		memcpy(d->chosen, d->picker.chosen, sizeof(d->chosen));
	player_gpd_open_free(d);
	return accepted;
}

bool player_gpd_open_key(player_gpd_open *d, int key, int lines, int cols)
{
	ctui_rect box;
	size_t rows = 1;

	if (!d->open)
		return false;
	if (ctui_picker_geometry_for(&d->picker, lines, cols, &box))
		rows = ctui_picker_rows(box.height);
	return finish(d, ctui_picker_key(&d->picker, key, rows));
}

bool player_gpd_open_mouse(player_gpd_open *d, int y, int x, mmask_t bstate,
			   int lines, int cols)
{
	if (!d->open)
		return false;
	if (bstate & (BUTTON1_PRESSED | BUTTON1_CLICKED))
		return finish(d,
			      ctui_picker_click(&d->picker, lines, cols, y, x));
	if (bstate & BUTTON4_PRESSED)
		ctui_picker_wheel(&d->picker, lines, cols, -WHEEL_ROWS);
	else if (bstate & BUTTON5_PRESSED)
		ctui_picker_wheel(&d->picker, lines, cols, WHEEL_ROWS);
	return false;
}

void player_gpd_open_draw(const player_gpd_open *d)
{
	if (d->open)
		ctui_picker_draw(&d->picker);
}
