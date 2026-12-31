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

static char dir[64], avi[96], halves[96], notes[96];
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

/* Red on the left half of the picture, green on the right half. */
static void split(unsigned n, unsigned x, unsigned y, uint8_t rgb[3], void *arg)
{
	(void)n, (void)y, (void)arg;
	rgb[0] = x < W / 2 ? 255 : 0;
	rgb[1] = x < W / 2 ? 0 : 255;
	rgb[2] = 0;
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

/* Waits until the middle row of the picture is `want` (1: red only, 2:
 * green only, 3: both); returns what was seen. */
static int wait_side(player_gpd_video *v, int want, int *w, int *h)
{
	static uint8_t rgb[PIXELS];
	int seen = 0;

	for (int i = 0; i < TRIES; i++) {
		if (player_gpd_video_snapshot(v, rgb, PIXELS, w, h)) {
			size_t width = (size_t)*w;
			const uint8_t *row = rgb + (size_t)(*h / 2) * width * 3;

			seen = (row[0] > 128 ? 1 : 0) +
			       (row[(width - 1) * 3 + 1] > 128 ? 2 : 0);
			if (seen == want)
				break;
		}
		check_sleep_ms(5);
	}
	return seen;
}

static void test_view(void)
{
	int w = 0, h = 0;

	atomic_store(&test_time, 0.0);
	player_gpd_video *v = player_gpd_video_open(halves, test_clock, NULL);
	CHECK(v != NULL);
	if (!v)
		return;
	player_gpd_video_set_area(v, 32, 32);
	/* the whole picture: red then green */
	CHECK(wait_side(v, 3, &w, &h) == 3);

	/* twice as close, centred on the left half: only red is left, and
	 * it is scaled to the same area */
	player_gpd_video_set_view(v, 200, 2500, 5000);
	CHECK(wait_side(v, 1, &w, &h) == 1);
	CHECK(w == 32 && h == 24);

	/* panned to the right half */
	player_gpd_video_set_view(v, 200, 7500, 5000);
	CHECK(wait_side(v, 2, &w, &h) == 2);

	/* a corner: kept inside the picture */
	player_gpd_video_set_view(v, 200, -5, 20000);
	CHECK(wait_side(v, 1, &w, &h) == 1);

	/* less than the whole picture is the whole picture */
	player_gpd_video_set_view(v, 50, 5000, 5000);
	CHECK(wait_side(v, 3, &w, &h) == 3);
	player_gpd_video_close(v);
}

static struct {
	atomic_int calls, width, height, left, right;
} seen;

static void on_picture(void *arg, const player_gpd_yuv *picture)
{
	size_t row = (size_t)(picture->height / 2) * (size_t)picture->pitch[0];

	(void)arg;
	atomic_store(&seen.width, picture->width);
	atomic_store(&seen.height, picture->height);
	atomic_store(&seen.left, picture->plane[0][row + 2]);
	atomic_store(&seen.right,
		     picture->plane[0][row + (size_t)picture->width - 3]);
	atomic_fetch_add(&seen.calls, 1);
}

static void test_sink(void)
{
	atomic_store(&test_time, 0.0);
	player_gpd_video *v = player_gpd_video_open(halves, test_clock, NULL);
	CHECK(v != NULL);
	if (!v)
		return;
	player_gpd_video_set_area(v, 8, 8); /* small on the terminal... */
	player_gpd_video_set_sink(v, on_picture, NULL);
	for (int i = 0; i < TRIES && atomic_load(&seen.calls) == 0; i++)
		check_sleep_ms(5);
	CHECK(atomic_load(&seen.calls) > 0);
	/* ...full size here */
	CHECK(atomic_load(&seen.width) == W && atomic_load(&seen.height) == H);
	/* red is not green */
	CHECK(atomic_load(&seen.left) != atomic_load(&seen.right));

	/* once the sink is removed, nothing more arrives */
	player_gpd_video_set_sink(v, NULL, NULL);
	int calls = atomic_load(&seen.calls);
	atomic_store(&test_time, 0.5);
	check_sleep_ms(100);
	CHECK(atomic_load(&seen.calls) == calls);
	player_gpd_video_close(v);
}

static void test_address(void)
{
	static uint8_t rgb[PIXELS];
	char url[128];
	int w = 0, h = 0;

	snprintf(url, sizeof(url), "file://%s", avi);
	atomic_store(&test_time, 0.0);
	player_gpd_video *v = player_gpd_video_open(url, test_clock, NULL);
	CHECK(v != NULL);
	if (!v)
		return;
	player_gpd_video_set_area(v, 32, 32);
	CHECK(wait_red(v, 0, rgb, &w, &h) == 0);
	player_gpd_video_close(v);
	CHECK(player_gpd_video_open("nosuchscheme://host/a.avi", test_clock,
				    NULL) == NULL);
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
	snprintf(halves, sizeof(halves), "%s/halves.avi", dir);
	write_avi(avi, W, H, FPS, FRAMES, flat, NULL);
	write_avi(halves, W, H, FPS, FRAMES, split, NULL);
	FILE *f = fopen(notes, "w");
	if (!f)
		abort();
	fputs("text\n", f);
	fclose(f);

	RUN(test_follows_the_clock);
	RUN(test_seek);
	RUN(test_view);
	RUN(test_sink);
	RUN(test_address);
	RUN(test_no_picture);

	remove(avi);
	remove(halves);
	remove(notes);
	remove(dir);
	return CHECK_DONE();
}
