/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/* Decoding, seeking and failures on generated WAV and AVI files. */

#include "avi.h"
#include "check.h"
#include "decoder.h"
#include "wav.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define RATE 8000
#define SECONDS 2
#define FRAMES ((size_t)RATE * SECONDS)
#define FREQ 440.0

static char dir[64];
static char wav[96], text[96], avi[96];

static double tone(size_t i, void *arg)
{
	(void)arg;
	return 16000.0 / 32768.0 * sin(2 * M_PI * FREQ * (double)i / RATE);
}

static void grey(unsigned n, unsigned x, unsigned y, uint8_t rgb[3], void *arg)
{
	(void)arg;
	rgb[0] = rgb[1] = rgb[2] = (uint8_t)(n * 10 + x + y);
}

static void make_fixture(void)
{
	snprintf(dir, sizeof(dir), "/tmp/player-gpd-decoder-XXXXXX");
	if (!mkdtemp(dir))
		abort();
	snprintf(wav, sizeof(wav), "%s/sine.wav", dir);
	snprintf(text, sizeof(text), "%s/notes.txt", dir);
	snprintf(avi, sizeof(avi), "%s/picture.avi", dir);
	write_avi(avi, 16, 8, 10, 20, grey, NULL);
	write_wav(wav, RATE, FRAMES, tone, NULL);
	FILE *f = fopen(text, "w");
	if (!f)
		abort();
	fputs("this is not a media file\n", f);
	fclose(f);
}

static void remove_fixture(void)
{
	remove(wav);
	remove(text);
	remove(avi);
	rmdir(dir);
}

static double sine(size_t frame)
{
	return tone(frame, NULL);
}

static void test_info(void)
{
	char error[160];
	player_gpd_decoder *d =
	    player_gpd_decoder_open(wav, error, sizeof(error));

	CHECK(d != NULL);
	if (!d)
		return;
	const player_gpd_media_info *info = player_gpd_decoder_info(d);
	CHECK(info->sample_rate == RATE);
	CHECK_NEAR(info->duration, SECONDS, 0.01);
	CHECK(!info->has_video);
	CHECK_STR(info->title, "");
	player_gpd_decoder_close(d);
}

static void test_read_all(void)
{
	static float buf[1000 * PLAYER_GPD_CHANNELS];
	player_gpd_decoder *d = player_gpd_decoder_open(wav, NULL, 0);
	size_t total = 0, bad = 0;

	CHECK(d != NULL);
	if (!d)
		return;
	for (size_t n; (n = player_gpd_decoder_read(d, buf, 1000)) > 0;) {
		for (size_t i = 0; i < n; i++) {
			/* mono source: both channels carry the sine */
			if (fabs(buf[i * 2] - sine(total + i)) > 1e-3 ||
			    buf[i * 2] != buf[i * 2 + 1])
				bad++;
		}
		total += n;
	}
	CHECK(total == FRAMES);
	CHECK(bad == 0);
	CHECK_NEAR(player_gpd_decoder_position(d), SECONDS, 1e-6);
	CHECK(player_gpd_decoder_read(d, buf, 1000) == 0); /* stays there */
	player_gpd_decoder_close(d);
}

static void test_seek(void)
{
	float buf[100 * PLAYER_GPD_CHANNELS];
	player_gpd_decoder *d = player_gpd_decoder_open(wav, NULL, 0);

	CHECK(d != NULL);
	if (!d)
		return;
	CHECK(player_gpd_decoder_seek(d, 1.0));
	CHECK_NEAR(player_gpd_decoder_position(d), 1.0, 1e-6);
	CHECK(player_gpd_decoder_read(d, buf, 100) == 100);
	for (size_t i = 0; i < 100; i++)
		CHECK_NEAR(buf[i * 2], sine(RATE + i), 1e-3);
	CHECK_NEAR(player_gpd_decoder_position(d), 1.0 + 100.0 / RATE, 1e-6);

	/* back to the start after the end was reached */
	while (player_gpd_decoder_read(d, buf, 100) > 0)
		;
	CHECK(player_gpd_decoder_seek(d, 0.0));
	CHECK(player_gpd_decoder_read(d, buf, 100) == 100);
	CHECK_NEAR(buf[20], sine(10), 1e-3);

	/* beyond the end: clamped, nothing left to read */
	CHECK(player_gpd_decoder_seek(d, 100.0));
	CHECK_NEAR(player_gpd_decoder_position(d), SECONDS, 0.01);
	CHECK(player_gpd_decoder_read(d, buf, 100) <= 1);
	player_gpd_decoder_close(d);
}

static void test_video_only(void)
{
	char error[160] = "";
	float buf[10 * PLAYER_GPD_CHANNELS];
	player_gpd_decoder *d =
	    player_gpd_decoder_open(avi, error, sizeof(error));

	CHECK(d != NULL);
	if (!d)
		return;
	const player_gpd_media_info *info = player_gpd_decoder_info(d);
	CHECK(info->has_video);
	CHECK(!info->has_audio);
	CHECK_NEAR(info->duration, 2.0, 0.05);
	CHECK(player_gpd_decoder_read(d, buf, 10) == 0); /* nothing to hear */
	CHECK(player_gpd_decoder_seek(d, 1.0));
	CHECK_NEAR(player_gpd_decoder_position(d), 1.0, 1e-6);
	player_gpd_decoder_close(d);

	/* the audio file has no picture */
	d = player_gpd_decoder_open(wav, NULL, 0);
	CHECK(d != NULL);
	if (d) {
		info = player_gpd_decoder_info(d);
		CHECK(info->has_audio && !info->has_video);
		player_gpd_decoder_close(d);
	}
}

static void test_failures(void)
{
	char error[160] = "";

	CHECK(player_gpd_decoder_open("/does/not/exist.wav", error,
				      sizeof(error)) == NULL);
	CHECK(error[0] != '\0');
	error[0] = '\0';
	CHECK(player_gpd_decoder_open(text, error, sizeof(error)) == NULL);
	CHECK(error[0] != '\0');
	CHECK(player_gpd_decoder_open(text, NULL, 0) == NULL);
	player_gpd_decoder_close(NULL);
}

int main(void)
{
	make_fixture();
	RUN(test_info);
	RUN(test_read_all);
	RUN(test_seek);
	RUN(test_video_only);
	RUN(test_failures);
	remove_fixture();
	return CHECK_DONE();
}
