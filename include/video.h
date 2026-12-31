/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/*
 * video.h - decoding of the picture of a media file, in step with a clock.
 *
 * A thread decodes the video stream with its own demuxer, waits until the
 * clock reaches the time of each frame (dropping the frames that are late),
 * scales it to fit the area asked for and publishes it as RGB24. The clock
 * is the playback position of the audio, so the picture follows the sound,
 * pauses with it and jumps with it.
 */
#ifndef PLAYER_GPD_VIDEO_H
#define PLAYER_GPD_VIDEO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct player_gpd_video player_gpd_video;

/* Seconds of the playback position. Called from the video thread. */
typedef double (*player_gpd_video_clock)(void *arg);

/* Starts showing the picture of path. NULL when the file has none (cover
 * art does not count) or cannot be opened. */
player_gpd_video *player_gpd_video_open(const char *path,
					player_gpd_video_clock clock,
					void *arg);

/* Stops the thread and frees everything. */
void player_gpd_video_close(player_gpd_video *video);

/* Pixels of the area to fill: the picture is scaled to fit inside it,
 * keeping its proportions, with an even height. Nothing is published until
 * an area is set. */
void player_gpd_video_set_area(player_gpd_video *video, int width, int height);

/* Shows only a part of the picture, magnified: zoom is a percentage (100
 * shows all of it, 200 half of each side) and x, y the centre of the part,
 * from 0 to 10000 across the picture. The part is kept inside the picture. */
void player_gpd_video_set_view(player_gpd_video *video, int zoom, int x, int y);

/* Shows the picture at `seconds` next; call it after the clock was moved. */
void player_gpd_video_seek(player_gpd_video *video, double seconds);

/* Number of pictures published so far: it changes with each new one. */
unsigned long player_gpd_video_serial(player_gpd_video *video);

/* Copies the last published picture into rgb (RGB24, at most cap bytes) and
 * gives its size. False when there is none yet or it does not fit. */
bool player_gpd_video_snapshot(player_gpd_video *video, uint8_t *rgb,
			       size_t cap, int *width, int *height);

#endif /* PLAYER_GPD_VIDEO_H */
