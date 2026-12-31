/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/*
 * audio.h - playback of the audio of a media file through SDL2 or ALSA.
 *
 * An audio object owns a decoder and an output device. The device callback
 * pulls frames from the decoder, so decoding never blocks the interface.
 * The playback clock counts the frames handed to the device. A file without
 * audio plays silently: it has no device and the clock follows the time.
 */
#ifndef PLAYER_GPD_AUDIO_H
#define PLAYER_GPD_AUDIO_H

#include "decoder.h"

#include <stdbool.h>
#include <stddef.h>

typedef struct player_gpd_audio player_gpd_audio;

/* Which output plays the sound: auto tries SDL, then ALSA. */
typedef enum player_gpd_audio_backend {
	PLAYER_GPD_AUDIO_AUTO = 0,
	PLAYER_GPD_AUDIO_SDL,
	PLAYER_GPD_AUDIO_ALSA /* "default", or $PLAYER_GPD_ALSA_DEVICE */
} player_gpd_audio_backend;

/* Parses "auto", "sdl" or "alsa". */
bool player_gpd_audio_backend_parse(const char *name,
				    player_gpd_audio_backend *out);

/* Chooses the output of the tracks opened from now on. */
void player_gpd_audio_set_backend(player_gpd_audio_backend backend);

/* Opens path and its output device, paused at the start. A video whose sound
 * cannot be played opens anyway, silently; player_gpd_audio_warning() says
 * why. NULL on failure, with a message in error (cap bytes, may be NULL). */
player_gpd_audio *player_gpd_audio_open(const char *path, char *error,
					size_t cap);
void player_gpd_audio_close(player_gpd_audio *audio);

const player_gpd_media_info *player_gpd_audio_info(const player_gpd_audio *a);

/* Why a video plays without sound, empty when it does not. */
const char *player_gpd_audio_warning(const player_gpd_audio *audio);

void player_gpd_audio_set_paused(player_gpd_audio *audio, bool paused);
bool player_gpd_audio_paused(const player_gpd_audio *audio);

/* Moves to second `seconds`; false when the file cannot seek. */
bool player_gpd_audio_seek(player_gpd_audio *audio, double seconds);

/* Seconds of the track being heard. */
double player_gpd_audio_position(player_gpd_audio *audio);

/* Whether the whole track was handed to the device. */
bool player_gpd_audio_finished(player_gpd_audio *audio);

/* Linear gain, 0 (mute) to 1 (full). */
void player_gpd_audio_set_volume(player_gpd_audio *audio, float volume);
float player_gpd_audio_volume(player_gpd_audio *audio);

#endif /* PLAYER_GPD_AUDIO_H */
