/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/*
 * playlist.h - the queue of media files.
 *
 * A playlist holds absolute or relative paths in play order and a current
 * position. It is filled with one file, or with the media files of a folder
 * and its sub-folders, each folder sorted by name.
 */
#ifndef PLAYER_GPD_PLAYLIST_H
#define PLAYER_GPD_PLAYLIST_H

#include <stdbool.h>
#include <stddef.h>

#define PLAYER_GPD_PLAYLIST_DEPTH 4 /* levels of folders read */

typedef struct player_gpd_playlist {
	char **paths;
	size_t count, capacity;
	size_t current; /* meaningful when count > 0 */
} player_gpd_playlist;

void player_gpd_playlist_init(player_gpd_playlist *p);
void player_gpd_playlist_free(player_gpd_playlist *p);

/* Empties the playlist, keeping its storage. */
void player_gpd_playlist_clear(player_gpd_playlist *p);

/* Whether the extension of path is one of a known audio or video format. */
bool player_gpd_playlist_is_media(const char *path);

/* Appends a copy of path; false when out of memory. */
bool player_gpd_playlist_add(player_gpd_playlist *p, const char *path);

/* Replaces the content with the media files of dir and the folders below it
 * (at most PLAYER_GPD_PLAYLIST_DEPTH levels), hidden entries skipped. False
 * when dir cannot be read; an empty folder gives an empty playlist and
 * true. */
bool player_gpd_playlist_load_dir(player_gpd_playlist *p, const char *dir);

/* Replaces the content with a single file, whatever its extension. */
bool player_gpd_playlist_load_file(player_gpd_playlist *p, const char *path);

/* Path of item i, or NULL when out of range. */
const char *player_gpd_playlist_path(const player_gpd_playlist *p, size_t i);

/* The file name part of a path. */
const char *player_gpd_playlist_basename(const char *path);

/* Moves to the next / previous item; false (and no move) at the ends. */
bool player_gpd_playlist_next(player_gpd_playlist *p);
bool player_gpd_playlist_prev(player_gpd_playlist *p);

/* Moves to item i; false when out of range. */
bool player_gpd_playlist_select(player_gpd_playlist *p, size_t i);

#endif /* PLAYER_GPD_PLAYLIST_H */
