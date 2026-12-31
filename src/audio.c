/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "audio.h"

#include <SDL.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define DEVICE_FRAMES 2048 /* frames of an SDL callback */

typedef enum output { OUTPUT_SILENT, OUTPUT_SDL } output;

struct player_gpd_audio {
	player_gpd_decoder *decoder;
	output output;
	int rate;
	bool paused;
	char warning[400];

	/* The clock: written by whoever feeds the output, read by the
	 * interface. Guarded by the SDL device lock for SDL and by `lock`
	 * otherwise. */
	pthread_mutex_t lock;
	double base; /* second where the frames counted below start */
	unsigned long long played;
	bool finished;
	_Atomic float volume;

	SDL_AudioDeviceID device;

	/* A track without sound runs on the monotonic time spent playing. */
	double elapsed;	  /* seconds played before the current run */
	double run_start; /* monotonic second when the current run began */
};

static double now_seconds(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

/* The clock lock: the device's own for SDL, ours for the others. */
static void lock_clock(player_gpd_audio *a)
{
	if (a->output == OUTPUT_SDL)
		SDL_LockAudioDevice(a->device);
	else
		pthread_mutex_lock(&a->lock);
}

static void unlock_clock(player_gpd_audio *a)
{
	if (a->output == OUTPUT_SDL)
		SDL_UnlockAudioDevice(a->device);
	else
		pthread_mutex_unlock(&a->lock);
}

/* Seconds played by a silent track, the lock held. */
static double silent_played(const player_gpd_audio *a)
{
	return a->elapsed + (a->paused ? 0.0 : now_seconds() - a->run_start);
}

static void apply_volume(player_gpd_audio *a, float *out, size_t frames)
{
	float volume = atomic_load(&a->volume);

	if (volume != 1.0f)
		for (size_t i = 0; i < frames * PLAYER_GPD_CHANNELS; i++)
			out[i] *= volume;
}

static void SDLCALL on_audio(void *userdata, Uint8 *stream, int length)
{
	player_gpd_audio *a = userdata;
	float *out = (float *)stream;
	size_t want = (size_t)length / (PLAYER_GPD_CHANNELS * sizeof(*out));
	size_t got =
	    a->finished ? 0 : player_gpd_decoder_read(a->decoder, out, want);

	if (got < want) {
		a->finished = true;
		memset(out + got * PLAYER_GPD_CHANNELS, 0,
		       (want - got) * PLAYER_GPD_CHANNELS * sizeof(*out));
	}
	apply_volume(a, out, got);
	a->played += got;
}

static bool open_sdl(player_gpd_audio *a, char *error, size_t cap)
{
	SDL_AudioSpec want, have;

	if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
		snprintf(error, cap, "SDL: %s", SDL_GetError());
		return false;
	}
	SDL_zero(want);
	want.freq = a->rate;
	want.format = AUDIO_F32SYS;
	want.channels = PLAYER_GPD_CHANNELS;
	want.samples = DEVICE_FRAMES;
	want.callback = on_audio;
	want.userdata = a;
	/* No change allowed: SDL converts when the device wants another. */
	a->device = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
	if (a->device == 0) {
		snprintf(error, cap, "SDL: %s", SDL_GetError());
		SDL_QuitSubSystem(SDL_INIT_AUDIO);
		return false;
	}
	a->output = OUTPUT_SDL;
	return true;
}

/* Opens the output of a track that has sound. False, with the reason in
 * error, when a track without picture has none; a video goes on silently. */
static bool open_output(player_gpd_audio *a, bool has_video, char *error,
			size_t cap)
{
	char sdl[160] = "", why[200];

	if (open_sdl(a, sdl, sizeof(sdl)))
		return true;
	snprintf(why, sizeof(why), "no audio output (%s)", sdl);
	if (!has_video) {
		if (error && cap)
			snprintf(error, cap, "%s", why);
		return false;
	}
	snprintf(a->warning, sizeof(a->warning), "%s: playing without sound",
		 why);
	return true;
}

player_gpd_audio *player_gpd_audio_open(const char *path, char *error,
					size_t cap)
{
	player_gpd_audio *a = calloc(1, sizeof(*a));

	if (!a) {
		if (error && cap)
			snprintf(error, cap, "out of memory");
		return NULL;
	}
	atomic_init(&a->volume, 1.0f);
	pthread_mutex_init(&a->lock, NULL);
	a->paused = true;
	a->decoder = player_gpd_decoder_open(path, error, cap);
	if (!a->decoder)
		goto error;
	const player_gpd_media_info *info = player_gpd_decoder_info(a->decoder);
	a->rate = info->sample_rate;
	if (info->has_audio && !open_output(a, info->has_video, error, cap))
		goto error;
	return a;

error:
	player_gpd_decoder_close(a->decoder);
	pthread_mutex_destroy(&a->lock);
	free(a);
	return NULL;
}

void player_gpd_audio_close(player_gpd_audio *a)
{
	if (!a)
		return;
	if (a->output == OUTPUT_SDL) {
		SDL_CloseAudioDevice(a->device); /* waits for the callback */
		SDL_QuitSubSystem(SDL_INIT_AUDIO);
	}
	player_gpd_decoder_close(a->decoder);
	pthread_mutex_destroy(&a->lock);
	free(a);
}

const player_gpd_media_info *player_gpd_audio_info(const player_gpd_audio *a)
{
	return player_gpd_decoder_info(a->decoder);
}

const char *player_gpd_audio_warning(const player_gpd_audio *a)
{
	return a->warning;
}

void player_gpd_audio_set_paused(player_gpd_audio *a, bool paused)
{
	if (a->output == OUTPUT_SDL) {
		a->paused = paused;
		SDL_PauseAudioDevice(a->device, paused ? 1 : 0);
		return;
	}
	pthread_mutex_lock(&a->lock);
	if (paused != a->paused) {
		if (paused)
			a->elapsed = silent_played(a);
		else
			a->run_start = now_seconds();
		a->paused = paused;
	}
	pthread_mutex_unlock(&a->lock);
}

bool player_gpd_audio_paused(const player_gpd_audio *a)
{
	return a->paused;
}

bool player_gpd_audio_seek(player_gpd_audio *a, double seconds)
{
	if (a->output == OUTPUT_SILENT) {
		double duration = player_gpd_decoder_info(a->decoder)->duration;

		if (seconds < 0)
			seconds = 0;
		if (duration > 0 && seconds > duration)
			seconds = duration;
		pthread_mutex_lock(&a->lock);
		a->base = 0;
		a->elapsed = seconds;
		a->run_start = now_seconds();
		pthread_mutex_unlock(&a->lock);
		return true;
	}
	lock_clock(a);
	bool ok = player_gpd_decoder_seek(a->decoder, seconds);
	if (ok) {
		a->base = player_gpd_decoder_position(a->decoder);
		a->played = 0;
		a->finished = false;
	}
	unlock_clock(a);
	return ok;
}

double player_gpd_audio_position(player_gpd_audio *a)
{
	if (a->output == OUTPUT_SILENT) {
		double duration = player_gpd_decoder_info(a->decoder)->duration;

		pthread_mutex_lock(&a->lock);
		double position = silent_played(a);
		pthread_mutex_unlock(&a->lock);
		return duration > 0 && position > duration ? duration
							   : position;
	}
	lock_clock(a);
	double position = a->base + (double)a->played / a->rate;
	unlock_clock(a);
	return position;
}

bool player_gpd_audio_finished(player_gpd_audio *a)
{
	if (a->output == OUTPUT_SILENT) {
		double duration = player_gpd_decoder_info(a->decoder)->duration;

		return duration > 0 && player_gpd_audio_position(a) >= duration;
	}
	lock_clock(a);
	bool finished = a->finished;
	unlock_clock(a);
	return finished;
}

void player_gpd_audio_set_volume(player_gpd_audio *a, float volume)
{
	if (volume < 0.0f)
		volume = 0.0f;
	if (volume > 1.0f)
		volume = 1.0f;
	atomic_store(&a->volume, volume);
}

float player_gpd_audio_volume(player_gpd_audio *a)
{
	return atomic_load(&a->volume);
}
