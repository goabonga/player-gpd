/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef PLAYER_GPD_HELP_H
#define PLAYER_GPD_HELP_H

#include "config.h"

#include <ctui/helpview.h>
#include <curses.h>
#include <stdbool.h>

/* The keyboard shortcuts dialog, opened with F1 or ?. */
typedef struct player_gpd_help {
	ctui_helpview view;
	bool open;
} player_gpd_help;

/* Lists the shortcuts of config from now on (NULL: the defaults); config
 * must outlive the dialog. */
void player_gpd_help_bind(const player_gpd_config *config);

/* What the dialog tells of the buttons of the Bluetooth audio devices. */
typedef enum player_gpd_help_remote {
	PLAYER_GPD_HELP_REMOTE_OFF,	 /* not followed */
	PLAYER_GPD_HELP_REMOTE_WAITING,	 /* no daemon to tell about them */
	PLAYER_GPD_HELP_REMOTE_FOLLOWED, /* a press does its action */
} player_gpd_help_remote;

/* Says it from now on; the dialog lists the buttons unless they are off. */
void player_gpd_help_set_remote(player_gpd_help_remote state);

/* Opens the dialog, scrolled to the top. */
void player_gpd_help_open(player_gpd_help *help);

/* Feeds a key to the open dialog: the help shortcuts, Esc, Enter, q, ? and
 * Ctrl-C close it, the others scroll it. */
void player_gpd_help_key(player_gpd_help *help, int key, int lines, int cols);

/* Feeds a mouse event at screen cell (y, x): a left press on the close
 * button closes the dialog, the wheel scrolls it. */
void player_gpd_help_mouse(player_gpd_help *help, int y, int x, mmask_t bstate,
			   int lines, int cols);

void player_gpd_help_draw(const player_gpd_help *help);

#endif /* PLAYER_GPD_HELP_H */
