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

/* A picture at the size of the file, as the planes of a YUV 4:2:0 image
 * (Y, then U and V at half the width and height, rounded up). */
typedef struct player_gpd_yuv {
	int width, height;
	const uint8_t *plane[3];
	int pitch[3]; /* bytes from a row to the next, per plane */
} player_gpd_yuv;

/* Receives each picture on time, from the video thread. The planes are
 * valid during the call only: copy what is needed. */
typedef void (*player_gpd_video_sink)(void *arg, const player_gpd_yuv *picture);

/* Stops the thread and frees everything. */
void player_gpd_video_close(player_gpd_video *video);

/* Pixels of the area to fill: the picture is scaled to fit inside it,
 * keeping its proportions, with an even height. Nothing is published until
 * an area is set. */
void player_gpd_video_set_area(player_gpd_video *video, int width, int height);

/* Also hands every picture, in full size and without the zoom, to sink (for
 * a window of the display); the picture on screen is sent again right away.
 * NULL stops it. Once this returns with NULL, the old sink is not called. */
void player_gpd_video_set_sink(player_gpd_video *video,
			       player_gpd_video_sink sink, void *arg);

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
