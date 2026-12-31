/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "config.h"
#include "player-gpd.h"

#include <stdlib.h>
#include <string.h>

static const char usage[] =
    "Usage: player-gpd [--graphics MODE] [--audio OUTPUT] [--no-window]\n"
    "                  [--no-remote] [PATH]\n"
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

/* Reads what the interface is asked: the environment gives the defaults,
 * the arguments have the last word. -1 to start it, 2 on misuse. */
static int interface_options(int argc, char **argv, player_gpd_options *options,
			     FILE *err)
{
	const char *env = getenv("PLAYER_GPD_GRAPHICS");

	if (env && *env &&
	    !player_gpd_graphics_parse(env, &options->graphics)) {
		fprintf(err, "player-gpd: unknown PLAYER_GPD_GRAPHICS '%s'\n",
			env);
		return 2;
	}
	env = getenv("PLAYER_GPD_AUDIO");
	if (env && *env &&
	    !player_gpd_audio_backend_parse(env, &options->audio)) {
		fprintf(err, "player-gpd: unknown PLAYER_GPD_AUDIO '%s'\n",
			env);
		return 2;
	}
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--audio") == 0 && i + 1 < argc) {
			if (!player_gpd_audio_backend_parse(argv[++i],
							    &options->audio)) {
				fprintf(err,
					"player-gpd: unknown audio output "
					"'%s'\n",
					argv[i]);
				return 2;
			}
		} else if (strcmp(argv[i], "--graphics") == 0 && i + 1 < argc) {
			if (!player_gpd_graphics_parse(argv[++i],
						       &options->graphics)) {
				fprintf(err,
					"player-gpd: unknown graphics mode "
					"'%s'\n",
					argv[i]);
				return 2;
			}
		} else if (strcmp(argv[i], "--no-window") == 0) {
			options->no_window = true;
		} else if (strcmp(argv[i], "--no-remote") == 0) {
			options->no_remote = true;
		} else if (argv[i][0] != '-' && !options->path) {
			options->path = argv[i];
		} else {
			fputs(usage, err);
			return 2;
		}
	}
	return -1;
}

int player_gpd_cli(int argc, char **argv, player_gpd_options *options,
		   FILE *out, FILE *err)
{
	*options = (player_gpd_options){0};
	if (argc == 2 && strcmp(argv[1], "--version") == 0) {
		fputs(PLAYER_GPD_VERSION "\n", out);
		return 0;
	}
	if (argc == 2 &&
	    (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
		fputs(usage, out);
		fputs("\nTerminal player for audio and video, built on "
		      "ctui.\nPATH is a file or an address (https://...) "
		      "to play, or a folder whose\nmedia files are "
		      "queued.\n--graphics MODE draws the "
		      "pictures as auto (default), symbols, sixel,\n"
		      "sixel-tmux or kitty; PLAYER_GPD_GRAPHICS sets the "
		      "default.\n--audio OUTPUT plays the sound through auto "
		      "(SDL, then ALSA; default), sdl\nor alsa; "
		      "PLAYER_GPD_AUDIO sets the default and "
		      "PLAYER_GPD_ALSA_DEVICE the\nALSA device.\n--no-window "
		      "keeps "
		      "the full screen in the terminal instead of a window "
		      "on\nthe display of the machine; PLAYER_GPD_DISPLAY "
		      "names that display.\n--no-remote does not follow the "
		      "buttons of the Bluetooth audio devices\nthat "
		      "bluetooth-gpd connects.\nDefaults: F1 "
		      "or ? shows the "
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
	return interface_options(argc, argv, options, err);
}
