/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "player-gpd.h"

#include <string.h>

int player_gpd_cli(int argc, char **argv, FILE *out, FILE *err)
{
	if (argc == 2 && strcmp(argv[1], "--version") == 0) {
		fputs(PLAYER_GPD_VERSION "\n", out);
		return 0;
	}
	fputs("Usage: player-gpd --version\n", err);
	return 2;
}
