/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef PLAYER_GPD_H
#define PLAYER_GPD_H

#include <stdio.h>

#define PLAYER_GPD_VERSION "0.2.1"

/*
 * Handles the command line. Returns the exit status of an option that ran,
 * or -1 when the interface must start.
 */
int player_gpd_cli(int argc, char **argv, FILE *out, FILE *err);

/* Runs the interface; returns the exit status. */
int player_gpd_run(void);

#endif /* PLAYER_GPD_H */
