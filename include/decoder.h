/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/*
 * decoder.h - decoding of the audio stream of a media file with FFmpeg.
 *
 * The audio is delivered as interleaved 32-bit float stereo frames at the
 * sample rate of the stream, whatever the format of the file. A decoder is
 * used by one thread at a time.
 */
#ifndef PLAYER_GPD_DECODER_H
#define PLAYER_GPD_DECODER_H

#include <stdbool.h>
#include <stddef.h>

#define PLAYER_GPD_CHANNELS 2 /* channels of the frames delivered */

typedef struct player_gpd_media_info {
	double duration; /* seconds, 0 when the container does not tell */
	bool has_audio;	 /* false for a file with a picture only */
	int sample_rate; /* frames per second delivered, 0 without audio */
	bool has_video;	 /* a video stream other than cover art exists */
	char title[256]; /* tags, empty when absent */
	char artist[256];
	char album[256];
} player_gpd_media_info;

typedef struct player_gpd_decoder player_gpd_decoder;

/* Opens the best audio stream of path; a file with video but no audio opens
 * too, and then delivers no frame. NULL on failure, with a message in error
 * (cap bytes, may be NULL). */
player_gpd_decoder *player_gpd_decoder_open(const char *path, char *error,
					    size_t cap);
void player_gpd_decoder_close(player_gpd_decoder *decoder);

const player_gpd_media_info *
player_gpd_decoder_info(const player_gpd_decoder *decoder);

/* Decodes up to frames frames into out (PLAYER_GPD_CHANNELS floats per
 * frame). Returns the frames written; fewer than asked only at the end of
 * the stream or on a decoding error, and 0 once nothing is left. */
size_t player_gpd_decoder_read(player_gpd_decoder *decoder, float *out,
			       size_t frames);

/* Moves to second `seconds` (clamped to the stream); the next read starts
 * there. False when the container cannot seek. */
bool player_gpd_decoder_seek(player_gpd_decoder *decoder, double seconds);

/* Seconds of the next frame player_gpd_decoder_read() will deliver. */
double player_gpd_decoder_position(const player_gpd_decoder *decoder);

#endif /* PLAYER_GPD_DECODER_H */
