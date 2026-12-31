/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/* Pictures of a generated AVI, followed with a test clock. */

#include "avi.h"
#include "check.h"
#include "video.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

#define W 64
#define H 48
#define FPS 10
#define FRAMES 10
#define PIXELS ((size_t)W * H * 3)
#define TRIES 400

static char dir[64], avi[96], notes[96];
static _Atomic double test_time;

static double test_clock(void *arg)
{
	(void)arg;
	return atomic_load(&test_time);
}

/* Frame n is a flat colour whose red value tells which frame it is. */
static void flat(unsigned n, unsigned x, unsigned y, uint8_t rgb[3], void *arg)
{
	(void)x, (void)y, (void)arg;
	rgb[0] = (uint8_t)(n * 20);
	rgb[1] = 7;
	rgb[2] = 9;
}

/* Waits for a picture whose red value is want; returns the one found. */
static int wait_red(player_gpd_video *v, int want, uint8_t *rgb, int *w, int *h)
{
	int red = -1;

	for (int i = 0; i < TRIES; i++) {
		if (player_gpd_video_snapshot(v, rgb, PIXELS, w, h)) {
			red = rgb[0];
			if (red == want)
				break;
		}
		check_sleep_ms(5);
	}
	return red;
}

static void test_follows_the_clock(void)
{
	static uint8_t rgb[PIXELS];
	int w = 0, h = 0;

	atomic_store(&test_time, 0.0);
	player_gpd_video *v = player_gpd_video_open(avi, test_clock, NULL);
	CHECK(v != NULL);
	if (!v)
		return;
	/* no area yet */
	CHECK(!player_gpd_video_snapshot(v, rgb, PIXELS, &w, &h));
	CHECK(player_gpd_video_serial(v) == 0);
	player_gpd_video_set_area(v, 32, 32);

	/* 64x48 fits 32x32 as 32x24 */
	CHECK(wait_red(v, 0, rgb, &w, &h) == 0);
	CHECK(w == 32 && h == 24);
	CHECK(rgb[1] == 7 && rgb[2] == 9); /* RGB order, not BGR */
	CHECK(player_gpd_video_serial(v) > 0);

	atomic_store(&test_time, 0.5);
	CHECK(wait_red(v, 100, rgb, &w, &h) == 100);

	/* a jump drops the frames in between */
	atomic_store(&test_time, 0.9);
	CHECK(wait_red(v, 180, rgb, &w, &h) == 180);

	/* a new area scales the picture on screen again */
	player_gpd_video_set_area(v, 16, 16);
	for (int i = 0; i < TRIES && w != 16; i++) {
		check_sleep_ms(5);
		player_gpd_video_snapshot(v, rgb, PIXELS, &w, &h);
	}
	CHECK(w == 16 && h == 12);

	/* a picture that does not fit is refused */
	CHECK(!player_gpd_video_snapshot(v, rgb, 16, &w, &h));
	player_gpd_video_close(v);
}

static void test_seek(void)
{
	static uint8_t rgb[PIXELS];
	int w = 0, h = 0;

	atomic_store(&test_time, 0.8);
	player_gpd_video *v = player_gpd_video_open(avi, test_clock, NULL);
	CHECK(v != NULL);
	if (!v)
		return;
	player_gpd_video_set_area(v, 32, 32);
	CHECK(wait_red(v, 160, rgb, &w, &h) == 160);
	/* the sound went back, so the picture too */
	atomic_store(&test_time, 0.2);
	player_gpd_video_seek(v, 0.2);
	CHECK(wait_red(v, 40, rgb, &w, &h) == 40);
	player_gpd_video_close(v);
}

static void test_no_picture(void)
{
	CHECK(player_gpd_video_open("/does/not/exist.avi", test_clock, NULL) ==
	      NULL);
	/* not a video */
	CHECK(player_gpd_video_open(notes, test_clock, NULL) == NULL);
	player_gpd_video_close(NULL);
}

int main(void)
{
	snprintf(dir, sizeof(dir), "/tmp/player-gpd-video-XXXXXX");
	if (!mkdtemp(dir))
		abort();
	snprintf(avi, sizeof(avi), "%s/flat.avi", dir);
	snprintf(notes, sizeof(notes), "%s/notes.txt", dir);
	write_avi(avi, W, H, FPS, FRAMES, flat, NULL);
	FILE *f = fopen(notes, "w");
	if (!f)
		abort();
	fputs("text\n", f);
	fclose(f);

	RUN(test_follows_the_clock);
	RUN(test_seek);
	RUN(test_no_picture);

	remove(avi);
	remove(notes);
	remove(dir);
	return CHECK_DONE();
}
