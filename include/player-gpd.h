/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef PLAYER_GPD_H
#define PLAYER_GPD_H

#include "audio.h"
#include "picture.h"

#include <stdio.h>

#define PLAYER_GPD_VERSION "0.4.0"

/* What the command line asks of the interface. */
typedef struct player_gpd_options {
	const char *path; /* the file or the folder to play, or NULL */
	player_gpd_graphics graphics;	/* how the pictures are drawn */
	player_gpd_audio_backend audio; /* what plays the sound */
	bool no_window; /* the full screen stays in the terminal */
	bool no_remote; /* the buttons of the Bluetooth devices are not followed
			 */
} player_gpd_options;

/*
 * Handles the command line. Returns the exit status of an option that ran,
 * or -1 when the interface must start, with what it must do in options.
 */
int player_gpd_cli(int argc, char **argv, player_gpd_options *options,
		   FILE *out, FILE *err);

/* Runs the interface; returns the exit status. */
int player_gpd_run(const player_gpd_options *options);

#endif /* PLAYER_GPD_H */
