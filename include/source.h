/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/*
 * source.h - where a media file is read from: a path, or an address
 * (http, https, ...) that FFmpeg fetches itself, a piece at a time.
 */
#ifndef PLAYER_GPD_SOURCE_H
#define PLAYER_GPD_SOURCE_H

#include <stdbool.h>

struct AVFormatContext;

/* Whether path is an address such as https://host/file.mp4 rather than a
 * path on the disk. */
bool player_gpd_source_is_url(const char *path);

/* avformat_open_input() for path. An address is given timeouts, so that a
 * server that does not answer cannot freeze the player for good, and
 * reconnects when the connection drops. Same result as FFmpeg: negative on
 * failure. */
int player_gpd_source_open(struct AVFormatContext **format, const char *path);

#endif /* PLAYER_GPD_SOURCE_H */
