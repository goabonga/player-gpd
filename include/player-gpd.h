/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef PLAYER_GPD_H
#define PLAYER_GPD_H

#include <stdio.h>

#define PLAYER_GPD_VERSION "0.0.0"

/* Handles the command line; returns the exit status. */
int player_gpd_cli(int argc, char **argv, FILE *out, FILE *err);

#endif /* PLAYER_GPD_H */
