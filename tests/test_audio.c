/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/* Playback of generated files on the dummy driver of SDL. */

#include "audio.h"
#include "avi.h"
#include "check.h"
#include "wav.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define RATE 8000
#define FRAMES (RATE / 2) /* half a second */

static char dir[64], wav[96], avi[96];

static double tone(size_t i, void *arg)
{
	(void)arg;
	return 0.5 * sin(2 * M_PI * 440.0 * (double)i / RATE);
}

static bool wait_finished(player_gpd_audio *a)
{
	for (int i = 0; i < 300; i++) {
		if (player_gpd_audio_finished(a))
			return true;
		check_sleep_ms(10);
	}
	return false;
}

static void test_play_to_the_end(void)
{
	char error[160] = "";
	player_gpd_audio *a = player_gpd_audio_open(wav, error, sizeof(error));

	CHECK(a != NULL);
	if (!a) {
		fprintf(stderr, "%s\n", error);
		return;
	}
	CHECK(player_gpd_audio_paused(a));
	CHECK_NEAR(player_gpd_audio_info(a)->duration, 0.5, 0.01);
	CHECK_NEAR(player_gpd_audio_position(a), 0.0, 1e-9);
	check_sleep_ms(100);
	/* paused: the clock stands still */
	CHECK_NEAR(player_gpd_audio_position(a), 0.0, 1e-9);
	CHECK(!player_gpd_audio_finished(a));
	CHECK_STR(player_gpd_audio_warning(a), "");

	player_gpd_audio_set_paused(a, false);
	CHECK(!player_gpd_audio_paused(a));
	CHECK(wait_finished(a));
	CHECK_NEAR(player_gpd_audio_position(a), 0.5, 0.01);
	player_gpd_audio_close(a);
}

static void test_seek_and_volume(void)
{
	player_gpd_audio *a = player_gpd_audio_open(wav, NULL, 0);

	CHECK(a != NULL);
	if (!a)
		return;
	CHECK_NEAR(player_gpd_audio_volume(a), 1.0, 1e-9);
	player_gpd_audio_set_volume(a, 2.0f);
	CHECK_NEAR(player_gpd_audio_volume(a), 1.0, 1e-9);
	player_gpd_audio_set_volume(a, -1.0f);
	CHECK_NEAR(player_gpd_audio_volume(a), 0.0, 1e-9);
	player_gpd_audio_set_volume(a, 0.25f);
	CHECK_NEAR(player_gpd_audio_volume(a), 0.25, 1e-9);

	CHECK(player_gpd_audio_seek(a, 0.25));
	CHECK_NEAR(player_gpd_audio_position(a), 0.25, 1e-6);
	player_gpd_audio_set_paused(a, false);
	CHECK(wait_finished(a));
	CHECK_NEAR(player_gpd_audio_position(a), 0.5, 0.01);

	/* seeking after the end plays the track again */
	CHECK(player_gpd_audio_seek(a, 0.0));
	CHECK(!player_gpd_audio_finished(a));
	CHECK(wait_finished(a));
	player_gpd_audio_close(a);
}

static void black(unsigned n, unsigned x, unsigned y, uint8_t rgb[3], void *arg)
{
	(void)n, (void)x, (void)y, (void)arg;
	rgb[0] = rgb[1] = rgb[2] = 0;
}

static void test_silent_video(void)
{
	/* 1 second, no audio */
	player_gpd_audio *a = player_gpd_audio_open(avi, NULL, 0);

	CHECK(a != NULL);
	if (!a)
		return;
	CHECK(!player_gpd_audio_info(a)->has_audio);
	CHECK_NEAR(player_gpd_audio_position(a), 0.0, 1e-9);
	check_sleep_ms(100);
	CHECK_NEAR(player_gpd_audio_position(a), 0.0, 1e-9); /* paused */

	player_gpd_audio_set_paused(a, false);
	check_sleep_ms(300);
	double running = player_gpd_audio_position(a);
	CHECK(running > 0.25 && running < 0.6);
	player_gpd_audio_set_paused(a, true);
	double stopped = player_gpd_audio_position(a);
	check_sleep_ms(100);
	CHECK_NEAR(player_gpd_audio_position(a), stopped, 1e-9);

	CHECK(player_gpd_audio_seek(a, 0.5));
	CHECK_NEAR(player_gpd_audio_position(a), 0.5, 1e-6);
	CHECK(!player_gpd_audio_finished(a));
	CHECK(player_gpd_audio_seek(a, 100.0)); /* clamped to the duration */
	CHECK(player_gpd_audio_finished(a));
	player_gpd_audio_close(a);
}

static void test_alsa_output(void)
{
	char error[200] = "";

	/* the ALSA "null" PCM takes everything at once */
	setenv("PLAYER_GPD_ALSA_DEVICE", "null", 1);
	player_gpd_audio_set_backend(PLAYER_GPD_AUDIO_ALSA);
	player_gpd_audio *a = player_gpd_audio_open(wav, error, sizeof(error));
	CHECK(a != NULL);
	if (!a) {
		fprintf(stderr, "%s\n", error);
		player_gpd_audio_set_backend(PLAYER_GPD_AUDIO_AUTO);
		return;
	}
	CHECK(player_gpd_audio_paused(a));
	check_sleep_ms(100);
	/* paused: nothing is played */
	CHECK_NEAR(player_gpd_audio_position(a), 0.0, 1e-9);
	CHECK(!player_gpd_audio_finished(a));
	player_gpd_audio_set_volume(a, 0.5f);
	CHECK_NEAR(player_gpd_audio_volume(a), 0.5, 1e-9);

	player_gpd_audio_set_paused(a, false);
	CHECK(wait_finished(a));
	CHECK_NEAR(player_gpd_audio_position(a), 0.5, 0.02);

	CHECK(player_gpd_audio_seek(a, 0.25)); /* plays again from there */
	CHECK(wait_finished(a));
	CHECK_NEAR(player_gpd_audio_position(a), 0.5, 0.02);
	player_gpd_audio_close(a);

	/* a device that does not exist is an error that names ALSA */
	setenv("PLAYER_GPD_ALSA_DEVICE", "no-such-device", 1);
	CHECK(player_gpd_audio_open(wav, error, sizeof(error)) == NULL);
	CHECK(strstr(error, "ALSA") != NULL);
	unsetenv("PLAYER_GPD_ALSA_DEVICE");
	player_gpd_audio_set_backend(PLAYER_GPD_AUDIO_AUTO);
}

static void test_backend_names(void)
{
	player_gpd_audio_backend b;

	CHECK(player_gpd_audio_backend_parse("auto", &b) &&
	      b == PLAYER_GPD_AUDIO_AUTO);
	CHECK(player_gpd_audio_backend_parse("sdl", &b) &&
	      b == PLAYER_GPD_AUDIO_SDL);
	CHECK(player_gpd_audio_backend_parse("alsa", &b) &&
	      b == PLAYER_GPD_AUDIO_ALSA);
	CHECK(!player_gpd_audio_backend_parse("pulse", &b));
}

static void test_failures(void)
{
	char error[160] = "";

	CHECK(player_gpd_audio_open("/does/not/exist.wav", error,
				    sizeof(error)) == NULL);
	CHECK(error[0] != '\0');
	player_gpd_audio_close(NULL);
}

int main(void)
{
	setenv("SDL_AUDIODRIVER", "dummy", 1);
	snprintf(dir, sizeof(dir), "/tmp/player-gpd-audio-XXXXXX");
	if (!mkdtemp(dir))
		abort();
	snprintf(wav, sizeof(wav), "%s/tone.wav", dir);
	write_wav(wav, RATE, FRAMES, tone, NULL);
	snprintf(avi, sizeof(avi), "%s/picture.avi", dir);
	write_avi(avi, 16, 8, 10, 10, black, NULL);

	RUN(test_play_to_the_end);
	RUN(test_seek_and_volume);
	RUN(test_silent_video);
	RUN(test_alsa_output);
	RUN(test_backend_names);
	RUN(test_failures);

	remove(wav);
	remove(avi);
	rmdir(dir);
	return CHECK_DONE();
}
