/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef PLAYER_GPD_CONFIG_H
#define PLAYER_GPD_CONFIG_H

#include <ctui/theme.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#define PLAYER_GPD_BINDING_KEYS 4

typedef enum player_gpd_action {
	PLAYER_GPD_ACT_HELP,
	PLAYER_GPD_ACT_QUIT,
	PLAYER_GPD_ACT_OPEN,
	PLAYER_GPD_ACT_PAUSE,
	PLAYER_GPD_ACT_SEEK_BACK,
	PLAYER_GPD_ACT_SEEK_FORWARD,
	PLAYER_GPD_ACT_RESTART,
	PLAYER_GPD_ACT_SEEK_BACK_LONG,
	PLAYER_GPD_ACT_SEEK_FORWARD_LONG,
	PLAYER_GPD_ACT_NEXT,
	PLAYER_GPD_ACT_PREVIOUS,
	PLAYER_GPD_ACT_PLAYLIST,
	PLAYER_GPD_ACT_TRACK_UP,
	PLAYER_GPD_ACT_TRACK_DOWN,
	PLAYER_GPD_ACT_PAGE_UP,
	PLAYER_GPD_ACT_PAGE_DOWN,
	PLAYER_GPD_ACT_PLAY_SELECTED,
	PLAYER_GPD_ACT_VOLUME_UP,
	PLAYER_GPD_ACT_VOLUME_DOWN,
	PLAYER_GPD_ACT_MUTE,
	PLAYER_GPD_ACT_ZOOM_IN,
	PLAYER_GPD_ACT_ZOOM_OUT,
	PLAYER_GPD_ACT_WAVE_ZOOM_IN,
	PLAYER_GPD_ACT_WAVE_ZOOM_OUT,
	PLAYER_GPD_ACT_PAN_UP,
	PLAYER_GPD_ACT_PAN_LEFT,
	PLAYER_GPD_ACT_PAN_DOWN,
	PLAYER_GPD_ACT_PAN_RIGHT,
	PLAYER_GPD_ACT_ZOOM_RESET,
	PLAYER_GPD_ACT_FULLSCREEN,
	PLAYER_GPD_ACT_COUNT
} player_gpd_action;

typedef struct player_gpd_binding {
	int keys[PLAYER_GPD_BINDING_KEYS];
	size_t count;
	char label[128]; /* "F1 / ?", or "Disabled" */
} player_gpd_binding;

typedef struct player_gpd_config {
	player_gpd_binding bindings[PLAYER_GPD_ACT_COUNT];
	ctui_palette palette;
	ctui_style style;
	int foreground, background;
	char path[4096]; /* the file that was read, empty for the defaults */
} player_gpd_config;

void player_gpd_config_default(player_gpd_config *config);

/*
 * The defaults, overridden by $XDG_CONFIG_HOME/player-gpd/config.toml (or
 * ~/.config/player-gpd/config.toml) when it exists. False with a message in
 * error when the file cannot be read or is invalid.
 */
bool player_gpd_config_load(player_gpd_config *config, char *error, size_t cap);

/* The action bound to key, or PLAYER_GPD_ACT_COUNT. */
player_gpd_action player_gpd_config_action(const player_gpd_config *config,
					   int key);

/* The key code of a shortcut name ("Ctrl+Q", "F1", "PageUp", "Shift+Left",
 * "q"), or -1. */
int player_gpd_config_key(const char *name);

/* Installs the palette and the colours; call after newterm(). */
void player_gpd_config_apply(player_gpd_config *config);

/* Writes the default configuration as TOML. */
void player_gpd_config_dump(FILE *out);

#endif /* PLAYER_GPD_CONFIG_H */
