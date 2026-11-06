/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "player-gpd.h"

#include <stdio.h>

int main(int argc, char **argv)
{
	return player_gpd_cli(argc, argv, stdout, stderr);
}
