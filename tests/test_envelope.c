/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/* The background envelope of a generated WAV file. */

#include "check.h"
#include "envelope.h"
#include "wav.h"

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#define RATE 8000
#define FRAMES ((size_t)RATE * 2)
#define BUCKETS 10

static char dir[64], wav[96];

/* A quiet first half (0.25) and a loud second half (0.75), square. */
static double steps(size_t i, void *arg)
{
	double level = i < FRAMES / 2 ? 0.25 : 0.75;

	(void)arg;
	return (i / 20) % 2 ? level : -level;
}

static void wait_done(player_gpd_envelope *e)
{
	for (int i = 0; i < 500 && !player_gpd_envelope_done(e); i++)
		check_sleep_ms(10);
}

static void test_shape(void)
{
	float shape[BUCKETS * PLAYER_GPD_ENVELOPE_CHANNELS];
	player_gpd_envelope *e = player_gpd_envelope_start(wav, BUCKETS);

	CHECK(e != NULL);
	if (!e)
		return;
	CHECK(player_gpd_envelope_buckets(e) == BUCKETS);
	wait_done(e);
	CHECK(player_gpd_envelope_done(e));
	CHECK(player_gpd_envelope_snapshot(e, shape) == BUCKETS);
	for (size_t b = 0; b < BUCKETS; b++) {
		float want = b < BUCKETS / 2 ? 0.25f : 0.75f;

		CHECK_NEAR(shape[b * 2], -want, 0.01);	  /* low */
		CHECK_NEAR(shape[b * 2 + 1], want, 0.01); /* high */
	}
	player_gpd_envelope_free(e);
}

static void test_stop_early(void)
{
	/* freeing straight after the start must not hang or leak */
	for (int i = 0; i < 20; i++) {
		player_gpd_envelope *e = player_gpd_envelope_start(wav, 64);

		CHECK(e != NULL);
		player_gpd_envelope_free(e);
	}
	player_gpd_envelope_free(NULL);
}

static void test_failures(void)
{
	CHECK(player_gpd_envelope_start("/does/not/exist.wav", BUCKETS) ==
	      NULL);
	CHECK(player_gpd_envelope_start(wav, 0) == NULL);
}

int main(void)
{
	snprintf(dir, sizeof(dir), "/tmp/player-gpd-envelope-XXXXXX");
	if (!mkdtemp(dir))
		abort();
	snprintf(wav, sizeof(wav), "%s/steps.wav", dir);
	write_wav(wav, RATE, FRAMES, steps, NULL);

	RUN(test_shape);
	RUN(test_stop_early);
	RUN(test_failures);

	remove(wav);
	rmdir(dir);
	return CHECK_DONE();
}
