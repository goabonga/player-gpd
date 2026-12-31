/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/* The picture drawing thread, writing to a temporary file. */

#include "avi.h"
#include "check.h"
#include "picture.h"
#include "render.h"
#include "video.h"

#include <stdio.h>
#include <stdlib.h>

#define W 64
#define H 48

static char dir[64], avi[96];

static double still_clock(void *arg)
{
	(void)arg;
	return 0.0; /* the first picture stays */
}

static void flat(unsigned n, unsigned x, unsigned y, uint8_t rgb[3], void *arg)
{
	(void)n, (void)x, (void)y, (void)arg;
	rgb[0] = 200;
	rgb[1] = 30;
	rgb[2] = 90;
}

static void pause_ms(int ms)
{
	check_sleep_ms(ms);
}

/* Wait for the number of pictures written to reach want. */
static bool wait_written(player_gpd_render *r, unsigned long want)
{
	for (int i = 0; i < 600 && player_gpd_render_written(r) < want; i++)
		pause_ms(5);
	return player_gpd_render_written(r) >= want;
}

static void refresh_once(player_gpd_render *r)
{
	CHECK(player_gpd_render_begin_refresh(r));
	player_gpd_render_end_refresh(r);
}

static void test_draws_after_a_refresh(void)
{
	char *env[] = {"TERM=xterm-256color", "COLORTERM=truecolor", NULL};
	player_gpd_picture *drawer =
	    player_gpd_picture_new_for(PLAYER_GPD_GRAPHICS_SYMBOLS, env);
	FILE *out = tmpfile();
	player_gpd_render *r = player_gpd_render_start(drawer, out);
	player_gpd_video *v = player_gpd_video_open(avi, still_clock, NULL);
	CHECK(drawer && out && r && v);
	if (!(drawer && out && r && v))
		return;
	int pw, ph;
	player_gpd_picture_pixels(drawer, 20, 10, &pw, &ph);
	player_gpd_video_set_area(v, pw, ph);

	player_gpd_render_place(r, v, 2, 3, 20, 10, 24, 80);
	pause_ms(100);
	CHECK(player_gpd_render_written(r) ==
	      0); /* curses has not refreshed since */

	refresh_once(r);
	CHECK(wait_written(r, 1));
	CHECK(ftell(out) > 0);

	/* nothing changes, so nothing is written again */
	pause_ms(100);
	CHECK(player_gpd_render_written(r) == 1);

	/* curses repainted the screen: the picture comes back after the refresh
	 */
	player_gpd_render_wipe(r);
	pause_ms(50);
	CHECK(player_gpd_render_written(r) == 1);
	refresh_once(r);
	CHECK(wait_written(r, 2));

	/* a new place is drawn too */
	player_gpd_render_place(r, v, 4, 5, 16, 8, 24, 80);
	refresh_once(r);
	CHECK(wait_written(r, 3));

	/* no video: nothing more, and the video may be closed */
	player_gpd_render_place(r, NULL, 0, 0, 0, 0, 0, 0);
	player_gpd_video_close(v);
	refresh_once(r);
	pause_ms(50);
	CHECK(player_gpd_render_written(r) == 3);

	player_gpd_render_stop(r);
	player_gpd_picture_free(drawer);
	fclose(out);
}

static void test_refresh_is_not_shared(void)
{
	player_gpd_picture *drawer =
	    player_gpd_picture_new(PLAYER_GPD_GRAPHICS_SYMBOLS);
	player_gpd_render *r = player_gpd_render_start(drawer, stdout);
	CHECK(r != NULL);
	if (!r)
		return;
	CHECK(player_gpd_render_begin_refresh(r));
	CHECK(!player_gpd_render_begin_refresh(r)); /* does not wait */
	player_gpd_render_end_refresh(r);
	CHECK(player_gpd_render_begin_refresh(r));
	player_gpd_render_end_refresh(r);
	player_gpd_render_stop(r);
	player_gpd_picture_free(drawer);
	player_gpd_render_stop(NULL);
}

int main(void)
{
	snprintf(dir, sizeof dir, "/tmp/player-gpd-render-XXXXXX");
	if (!mkdtemp(dir))
		abort();
	snprintf(avi, sizeof avi, "%s/flat.avi", dir);
	write_avi(avi, W, H, 10, 10, flat, NULL);

	RUN(test_draws_after_a_refresh);
	RUN(test_refresh_is_not_shared);

	remove(avi);
	remove(dir);
	return CHECK_DONE();
}
