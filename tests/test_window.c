/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/* The full screen window, on the SDL dummy display. */

#include "check.h"
#include "window.h"

#include <stdlib.h>
#include <string.h>

static void pause_ms(int ms)
{
	check_sleep_ms(ms);
}

static void test_no_display(void)
{
	char err[200] = "";
	setenv("SDL_VIDEODRIVER", "nosuchdriver", 1);
	CHECK(player_gpd_window_open("player", err, sizeof err) == NULL);
	CHECK(err[0] != '\0');
}

/* What the window shows for a picture of one colour (Y, U, V). */
static bool shows(player_gpd_window *w, uint8_t y, uint8_t u, uint8_t v,
		  uint8_t rgb[3])
{
	static uint8_t py[64 * 48], pu[32 * 24], pv[32 * 24];
	memset(py, y, sizeof py);
	memset(pu, u, sizeof pu);
	memset(pv, v, sizeof pv);
	player_gpd_yuv picture = {64, 48, {py, pu, pv}, {64, 32, 32}};
	player_gpd_window_sink(w, &picture);
	for (int i = 0; i < 100; i++) {
		pause_ms(5);
		if (player_gpd_window_centre(w, rgb) &&
		    !(rgb[0] == 0 && rgb[1] == 0 && rgb[2] == 0))
			return true;
	}
	return false;
}

static void test_colours(void)
{
	char err[200] = "";
	setenv("SDL_VIDEODRIVER", "dummy", 1);
	player_gpd_window *w =
	    player_gpd_window_open("player", err, sizeof err);
	CHECK(w != NULL);
	if (!w)
		return;
	uint8_t rgb[3] = {0, 0, 0};
	CHECK(!player_gpd_window_centre(w, rgb)); /* nothing shown yet */
	CHECK(shows(w, 81, 90, 240, rgb));	  /* red */
	CHECK(rgb[0] > 200 && rgb[1] < 60 && rgb[2] < 60);
	CHECK(shows(w, 145, 54, 34, rgb)); /* green */
	CHECK(rgb[1] > 200 && rgb[0] < 60 && rgb[2] < 60);
	CHECK(shows(w, 41, 240, 110, rgb)); /* blue */
	CHECK(rgb[2] > 200 && rgb[0] < 60 && rgb[1] < 60);
	player_gpd_window_close(w);
}

static void test_shows_pictures(void)
{
	char err[200] = "";
	setenv("SDL_VIDEODRIVER", "dummy", 1);
	player_gpd_window *w =
	    player_gpd_window_open("player", err, sizeof err);
	CHECK(w != NULL);
	if (!w)
		return;
	CHECK(!player_gpd_window_closed(w));

	/* 5x3 grey pictures, with odd sizes and rows wider than the picture */
	uint8_t luma[8 * 3], u[4 * 2], v[4 * 2];
	for (size_t i = 0; i < sizeof luma; i++)
		luma[i] = 128;
	for (size_t i = 0; i < sizeof u; i++)
		u[i] = v[i] = 128;
	player_gpd_yuv picture = {5, 3, {luma, u, v}, {8, 4, 4}};
	for (int i = 0; i < 20; i++) {
		player_gpd_window_sink(w, &picture);
		pause_ms(5);
	}
	/* and a size change */
	player_gpd_yuv bigger = {64, 48, {NULL, NULL, NULL}, {64, 32, 32}};
	static uint8_t big_y[64 * 48], big_u[32 * 24], big_v[32 * 24];
	bigger.plane[0] = big_y;
	bigger.plane[1] = big_u;
	bigger.plane[2] = big_v;
	player_gpd_window_sink(w, &bigger);
	pause_ms(100);
	CHECK(!player_gpd_window_closed(w));
	player_gpd_window_close(w);
	player_gpd_window_close(NULL);
}

int main(void)
{
	RUN(test_no_display);
	RUN(test_colours);
	RUN(test_shows_pictures);
	return CHECK_DONE();
}
