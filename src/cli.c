/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "config.h"
#include "player-gpd.h"

#include <string.h>

static const char usage[] =
    "Usage: player-gpd [PATH]\n"
    "       player-gpd --help | --version | --dump-config | --check-config\n";

static int check_config(FILE *out, FILE *err)
{
	player_gpd_config config;
	char error[512];

	if (!player_gpd_config_load(&config, error, sizeof(error))) {
		fprintf(err, "player-gpd: %s\n", error);
		return 1;
	}
	fprintf(out, "Configuration valid: %s\n",
		config.path[0] ? config.path : "defaults");
	return 0;
}

int player_gpd_cli(int argc, char **argv, player_gpd_options *options,
		   FILE *out, FILE *err)
{
	*options = (player_gpd_options){0};
	if (argc == 1)
		return -1;
	if (argc == 2 && strcmp(argv[1], "--version") == 0) {
		fputs(PLAYER_GPD_VERSION "\n", out);
		return 0;
	}
	if (argc == 2 &&
	    (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
		fputs(usage, out);
		fputs("\nTerminal player for audio and video, built on "
		      "ctui.\nPATH is a file to play, or a folder whose "
		      "media files are queued.\nDefaults: F1 or ? shows the "
		      "shortcuts; q or Ctrl+Q quits.\n",
		      out);
		return 0;
	}
	if (argc == 2 && strcmp(argv[1], "--dump-config") == 0) {
		player_gpd_config_dump(out);
		return 0;
	}
	if (argc == 2 && strcmp(argv[1], "--check-config") == 0)
		return check_config(out, err);
	if (argc == 2 && argv[1][0] != '-') {
		options->path = argv[1];
		return -1;
	}
	fputs(usage, err);
	return 2;
}
