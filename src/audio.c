/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "audio.h"

#include <SDL.h>
#include <alsa/asoundlib.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define DEVICE_FRAMES 2048	   /* frames of an SDL callback */
#define ALSA_PERIOD ((size_t)1024) /* frames written to ALSA at a time */
#define ALSA_LATENCY_US 100000

typedef enum output { OUTPUT_SILENT, OUTPUT_SDL, OUTPUT_ALSA } output;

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
	pthread_cond_t
	    wake;    /* the ALSA thread waits here while paused or ended */
	double base; /* second where the frames counted below start */
	unsigned long long played;
	unsigned long long
	    queued; /* frames written to the device but not heard yet (ALSA) */
	bool finished;
	bool decoder_done; /* ALSA: the decoder gave its last frames */
	bool flush;	   /* ALSA: drop what is queued, a seek happened */
	bool stop;
	_Atomic float volume;

	SDL_AudioDeviceID device;

	snd_pcm_t *pcm;
	pthread_t thread;

	/* A track without sound runs on the monotonic time spent playing. */
	double elapsed;	  /* seconds played before the current run */
	double run_start; /* monotonic second when the current run began */
};

static player_gpd_audio_backend g_backend = PLAYER_GPD_AUDIO_AUTO;

void player_gpd_audio_set_backend(player_gpd_audio_backend backend)
{
	g_backend = backend;
}

bool player_gpd_audio_backend_parse(const char *name,
				    player_gpd_audio_backend *out)
{
	static const struct {
		const char *name;
		player_gpd_audio_backend value;
	} NAMES[] = {
	    {"auto", PLAYER_GPD_AUDIO_AUTO},
	    {"sdl", PLAYER_GPD_AUDIO_SDL},
	    {"alsa", PLAYER_GPD_AUDIO_ALSA},
	};
	for (size_t i = 0; i < sizeof NAMES / sizeof NAMES[0]; i++)
		if (!strcmp(name, NAMES[i].name)) {
			*out = NAMES[i].value;
			return true;
		}
	return false;
}

static double now_seconds(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

/* The clock lock: the device's own for SDL, ours for the others. */
static void lock_clock(player_gpd_audio *audio)
{
	if (audio->output == OUTPUT_SDL)
		SDL_LockAudioDevice(audio->device);
	else
		pthread_mutex_lock(&audio->lock);
}

static void unlock_clock(player_gpd_audio *audio)
{
	if (audio->output == OUTPUT_SDL)
		SDL_UnlockAudioDevice(audio->device);
	else
		pthread_mutex_unlock(&audio->lock);
}

/* Seconds played by a silent track, the lock held. */
static double silent_played(const player_gpd_audio *audio)
{
	return audio->elapsed +
	       (audio->paused ? 0.0 : now_seconds() - audio->run_start);
}

static void apply_volume(player_gpd_audio *audio, float *out, size_t frames)
{
	float volume = atomic_load(&audio->volume);
	if (volume != 1.0f)
		for (size_t i = 0; i < frames * PLAYER_GPD_CHANNELS; i++)
			out[i] *= volume;
}

/* ---- SDL ------------------------------------------------------------- */

static void SDLCALL on_audio(void *userdata, Uint8 *stream, int length)
{
	player_gpd_audio *audio = userdata;
	float *out = (float *)stream;
	size_t want = (size_t)length / (PLAYER_GPD_CHANNELS * sizeof *out);
	size_t got = audio->finished
			 ? 0
			 : player_gpd_decoder_read(audio->decoder, out, want);
	if (got < want) {
		audio->finished = true;
		memset(out + got * PLAYER_GPD_CHANNELS, 0,
		       (want - got) * PLAYER_GPD_CHANNELS * sizeof *out);
	}
	apply_volume(audio, out, got);
	audio->played += got;
}

static bool open_sdl(player_gpd_audio *audio, char *err, size_t err_size)
{
	if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
		snprintf(err, err_size, "SDL: %s", SDL_GetError());
		return false;
	}
	SDL_AudioSpec want;
	SDL_zero(want);
	want.freq = audio->rate;
	want.format = AUDIO_F32SYS;
	want.channels = PLAYER_GPD_CHANNELS;
	want.samples = DEVICE_FRAMES;
	want.callback = on_audio;
	want.userdata = audio;
	SDL_AudioSpec have;
	/* No change allowed: SDL converts when the device wants something else.
	 */
	audio->device = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
	if (audio->device == 0) {
		snprintf(err, err_size, "SDL: %s", SDL_GetError());
		SDL_QuitSubSystem(SDL_INIT_AUDIO);
		return false;
	}
	audio->output = OUTPUT_SDL;
	return true;
}

/* ---- ALSA ------------------------------------------------------------ */

/* Feeds the ALSA device from the decoder. The device is the ALSA "default"
 * (or $PLAYER_GPD_ALSA_DEVICE), so whatever the machine routes applications
 * through, such as a mixing daemon, is honoured. */
static void *alsa_run(void *arg)
{
	player_gpd_audio *audio = arg;
	float *chunk =
	    malloc(ALSA_PERIOD * PLAYER_GPD_CHANNELS * sizeof *chunk);
	bool dropped = false;
	pthread_mutex_lock(&audio->lock);
	while (chunk && !audio->stop) {
		if (audio->flush || (audio->paused && !dropped)) {
			audio->flush = false;
			snd_pcm_drop(audio->pcm); /* nothing queued is heard
						     after a pause or a seek */
			audio->queued = 0;
			dropped = true;
		}
		if (audio->paused || audio->finished) {
			pthread_cond_wait(&audio->wake, &audio->lock);
			continue;
		}
		if (dropped) {
			snd_pcm_prepare(audio->pcm);
			dropped = false;
		}
		size_t got =
		    player_gpd_decoder_read(audio->decoder, chunk, ALSA_PERIOD);
		if (got < ALSA_PERIOD)
			audio->decoder_done = true;
		apply_volume(audio, chunk, got);
		pthread_mutex_unlock(&audio->lock);

		for (size_t done = 0; done < got;) {
			snd_pcm_sframes_t n = snd_pcm_writei(
			    audio->pcm, chunk + done * PLAYER_GPD_CHANNELS,
			    got - done);
			if (n < 0) {
				n = snd_pcm_recover(audio->pcm, (int)n, 1);
				if (n < 0)
					break; /* the device is gone: drop the
						  rest of the chunk */
				continue;
			}
			done += (size_t)n;
		}
		snd_pcm_sframes_t delay = 0;
		if (snd_pcm_delay(audio->pcm, &delay) < 0 || delay < 0)
			delay = 0;

		pthread_mutex_lock(&audio->lock);
		if (!audio->flush) { /* a seek during the write already reset
					the clock */
			audio->played += got;
			audio->queued = (unsigned long long)delay;
		}
		if (audio->decoder_done) {
			audio->finished = true;
			audio->decoder_done = false;
		}
	}
	pthread_mutex_unlock(&audio->lock);
	free(chunk);
	return NULL;
}

/* alsa-lib prints its complaints to stderr, which would draw over a curses
 * screen: the errors are returned to the caller instead. */
static void quiet_alsa(const char *file, int line, const char *function,
		       int err, const char *format, ...)
{
	(void)file, (void)line, (void)function, (void)err, (void)format;
}

static bool open_alsa(player_gpd_audio *audio, char *err, size_t err_size)
{
	snd_lib_error_set_handler(quiet_alsa);
	const char *device = getenv("PLAYER_GPD_ALSA_DEVICE");
	if (!device || !*device)
		device = "default";
	int rc = snd_pcm_open(&audio->pcm, device, SND_PCM_STREAM_PLAYBACK, 0);
	if (rc < 0) {
		snprintf(err, err_size, "ALSA %s: %s", device,
			 snd_strerror(rc));
		return false;
	}
	rc = snd_pcm_set_params(
	    audio->pcm, SND_PCM_FORMAT_FLOAT_LE, SND_PCM_ACCESS_RW_INTERLEAVED,
	    PLAYER_GPD_CHANNELS, (unsigned)audio->rate, 1, ALSA_LATENCY_US);
	if (rc < 0) {
		snprintf(err, err_size, "ALSA %s: %s", device,
			 snd_strerror(rc));
		snd_pcm_close(audio->pcm);
		audio->pcm = NULL;
		return false;
	}
	if (pthread_create(&audio->thread, NULL, alsa_run, audio) != 0) {
		snprintf(err, err_size, "ALSA: cannot start the output thread");
		snd_pcm_close(audio->pcm);
		audio->pcm = NULL;
		return false;
	}
	audio->output = OUTPUT_ALSA;
	return true;
}

/* ---- lifecycle ------------------------------------------------------- */

player_gpd_audio *player_gpd_audio_open(const char *path, char *err,
					size_t err_size)
{
	player_gpd_audio *audio = calloc(1, sizeof *audio);
	if (!audio) {
		if (err && err_size)
			snprintf(err, err_size, "out of memory");
		return NULL;
	}
	atomic_init(&audio->volume, 1.0f);
	pthread_mutex_init(&audio->lock, NULL);
	pthread_cond_init(&audio->wake, NULL);
	audio->paused = true;
	audio->decoder = player_gpd_decoder_open(path, err, err_size);
	if (!audio->decoder)
		goto error;
	const player_gpd_media_info *info =
	    player_gpd_decoder_info(audio->decoder);
	audio->rate = info->sample_rate;

	if (info->has_audio) {
		char sdl[160] = "", alsa[160] = "";
		bool ok = false;
		if (g_backend != PLAYER_GPD_AUDIO_ALSA)
			ok = open_sdl(audio, sdl, sizeof sdl);
		if (!ok && g_backend != PLAYER_GPD_AUDIO_SDL)
			ok = open_alsa(audio, alsa, sizeof alsa);
		if (!ok) {
			char why[330];
			snprintf(why, sizeof why, "no audio output (%s%s%s)",
				 sdl, sdl[0] && alsa[0] ? "; " : "", alsa);
			if (!info->has_video) {
				if (err && err_size)
					snprintf(err, err_size, "%s", why);
				goto error;
			}
			/* A video still plays, without its sound. */
			snprintf(audio->warning, sizeof audio->warning,
				 "%s: playing without sound", why);
		}
	}
	return audio;

error:
	player_gpd_decoder_close(audio->decoder);
	pthread_cond_destroy(&audio->wake);
	pthread_mutex_destroy(&audio->lock);
	free(audio);
	return NULL;
}

void player_gpd_audio_close(player_gpd_audio *audio)
{
	if (!audio)
		return;
	if (audio->output == OUTPUT_SDL) {
		SDL_CloseAudioDevice(
		    audio->device); /* waits for the callback */
		SDL_QuitSubSystem(SDL_INIT_AUDIO);
	} else if (audio->output == OUTPUT_ALSA) {
		pthread_mutex_lock(&audio->lock);
		audio->stop = true;
		pthread_cond_broadcast(&audio->wake);
		pthread_mutex_unlock(&audio->lock);
		pthread_join(audio->thread, NULL);
		snd_pcm_drop(audio->pcm);
		snd_pcm_close(audio->pcm);
	}
	player_gpd_decoder_close(audio->decoder);
	pthread_cond_destroy(&audio->wake);
	pthread_mutex_destroy(&audio->lock);
	free(audio);
}

const player_gpd_media_info *
player_gpd_audio_info(const player_gpd_audio *audio)
{
	return player_gpd_decoder_info(audio->decoder);
}

const char *player_gpd_audio_warning(const player_gpd_audio *audio)
{
	return audio->warning;
}

void player_gpd_audio_set_paused(player_gpd_audio *audio, bool paused)
{
	switch (audio->output) {
	case OUTPUT_SDL:
		audio->paused = paused;
		SDL_PauseAudioDevice(audio->device, paused ? 1 : 0);
		break;
	case OUTPUT_ALSA:
		pthread_mutex_lock(&audio->lock);
		audio->paused = paused;
		pthread_cond_broadcast(&audio->wake);
		pthread_mutex_unlock(&audio->lock);
		break;
	case OUTPUT_SILENT:
		pthread_mutex_lock(&audio->lock);
		if (paused != audio->paused) {
			if (paused)
				audio->elapsed = silent_played(audio);
			else
				audio->run_start = now_seconds();
			audio->paused = paused;
		}
		pthread_mutex_unlock(&audio->lock);
		break;
	}
}

bool player_gpd_audio_paused(const player_gpd_audio *audio)
{
	return audio->paused;
}

bool player_gpd_audio_seek(player_gpd_audio *audio, double seconds)
{
	if (audio->output == OUTPUT_SILENT) {
		double duration =
		    player_gpd_decoder_info(audio->decoder)->duration;
		if (seconds < 0)
			seconds = 0;
		if (duration > 0 && seconds > duration)
			seconds = duration;
		pthread_mutex_lock(&audio->lock);
		audio->base = 0;
		audio->elapsed = seconds;
		audio->run_start = now_seconds();
		pthread_mutex_unlock(&audio->lock);
		return true;
	}
	lock_clock(audio);
	bool ok = player_gpd_decoder_seek(audio->decoder, seconds);
	if (ok) {
		audio->base = player_gpd_decoder_position(audio->decoder);
		audio->played = 0;
		audio->queued = 0;
		audio->finished = false;
		audio->flush = true;
		if (audio->output == OUTPUT_ALSA)
			pthread_cond_broadcast(&audio->wake);
	}
	unlock_clock(audio);
	return ok;
}

double player_gpd_audio_position(player_gpd_audio *audio)
{
	if (audio->output == OUTPUT_SILENT) {
		pthread_mutex_lock(&audio->lock);
		double position = silent_played(audio);
		pthread_mutex_unlock(&audio->lock);
		double duration =
		    player_gpd_decoder_info(audio->decoder)->duration;
		return duration > 0 && position > duration ? duration
							   : position;
	}
	lock_clock(audio);
	unsigned long long heard =
	    audio->played > audio->queued ? audio->played - audio->queued : 0;
	double position = audio->base + (double)heard / audio->rate;
	unlock_clock(audio);
	return position;
}

bool player_gpd_audio_finished(player_gpd_audio *audio)
{
	if (audio->output == OUTPUT_SILENT) {
		double duration =
		    player_gpd_decoder_info(audio->decoder)->duration;
		return duration > 0 &&
		       player_gpd_audio_position(audio) >= duration;
	}
	lock_clock(audio);
	bool finished = audio->finished;
	unlock_clock(audio);
	return finished;
}

void player_gpd_audio_set_volume(player_gpd_audio *audio, float volume)
{
	if (volume < 0.0f)
		volume = 0.0f;
	if (volume > 1.0f)
		volume = 1.0f;
	atomic_store(&audio->volume, volume);
}

float player_gpd_audio_volume(player_gpd_audio *audio)
{
	return atomic_load(&audio->volume);
}
