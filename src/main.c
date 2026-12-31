/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "player-gpd.h"

#include <stdio.h>

int main(int argc, char **argv)
{
	player_gpd_options options;
	int status = player_gpd_cli(argc, argv, &options, stdout, stderr);

	return status < 0 ? player_gpd_run(&options) : status;
}
