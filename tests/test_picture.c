/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/* The escape sequences drawn for a picture, in a memory file. */

#include "check.h"
#include "picture.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *TRUECOLOR_ENV[] = {"TERM=xterm-256color", "COLORTERM=truecolor",
				NULL};

/* A width x height picture of one colour. */
static uint8_t *flat(int width, int height, uint8_t r, uint8_t g, uint8_t b)
{
	size_t count = (size_t)width * (size_t)height;
	uint8_t *rgb = malloc(count * 3);
	if (!rgb)
		abort();
	for (size_t i = 0; i < count; i++) {
		rgb[i * 3] = r;
		rgb[i * 3 + 1] = g;
		rgb[i * 3 + 2] = b;
	}
	return rgb;
}

/* Draw into memory and return what was written. */
static char *render(player_gpd_picture *p, const uint8_t *rgb, int w, int h,
		    int y, int x, int cols, int rows)
{
	char *buffer = NULL;
	size_t size = 0;
	FILE *out = open_memstream(&buffer, &size);
	if (!out)
		abort();
	bool ok = player_gpd_picture_draw(p, out, rgb, w, h, y, x, cols, rows);
	fclose(out);
	if (!ok) {
		free(buffer);
		return NULL;
	}
	return buffer;
}

static void test_parse(void)
{
	player_gpd_graphics g;
	CHECK(player_gpd_graphics_parse("auto", &g) &&
	      g == PLAYER_GPD_GRAPHICS_AUTO);
	CHECK(player_gpd_graphics_parse("symbols", &g) &&
	      g == PLAYER_GPD_GRAPHICS_SYMBOLS);
	CHECK(player_gpd_graphics_parse("sixel", &g) &&
	      g == PLAYER_GPD_GRAPHICS_SIXEL);
	CHECK(player_gpd_graphics_parse("sixel-tmux", &g) &&
	      g == PLAYER_GPD_GRAPHICS_SIXEL_TMUX);
	CHECK(player_gpd_graphics_parse("kitty", &g) &&
	      g == PLAYER_GPD_GRAPHICS_KITTY);
	CHECK(!player_gpd_graphics_parse("pixels", &g));
}

static void test_sixel_reply(void)
{
	CHECK(player_gpd_graphics_reply_has_sixel("\033[?1;2;4c"));
	CHECK(player_gpd_graphics_reply_has_sixel("\033[?62;4;9;22c"));
	CHECK(player_gpd_graphics_reply_has_sixel("\033[?4c"));
	CHECK(!player_gpd_graphics_reply_has_sixel("\033[?1;2c"));
	CHECK(!player_gpd_graphics_reply_has_sixel(
	    "\033[?61;1;21;22;28c")); /* 21, 22 and 28 are not 4 */
	CHECK(!player_gpd_graphics_reply_has_sixel("\033[?14;24c"));
	CHECK(!player_gpd_graphics_reply_has_sixel("\033[?1;2;44c"));
	CHECK(!player_gpd_graphics_reply_has_sixel(""));
	CHECK(!player_gpd_graphics_reply_has_sixel("garbage"));
	CHECK(!player_gpd_graphics_reply_has_sixel("\033[?"));
	CHECK(!player_gpd_graphics_probe_sixel()); /* the tests run without a
						      terminal */
}

static void test_symbols_in_true_colour(void)
{
	player_gpd_picture *p = player_gpd_picture_new_for(
	    PLAYER_GPD_GRAPHICS_SYMBOLS, TRUECOLOR_ENV);
	CHECK(p != NULL);
	if (!p)
		return;
	CHECK(!player_gpd_picture_is_graphic(p));
	uint8_t *rgb = flat(64, 64, 255, 0, 0);
	char *out = render(p, rgb, 64, 64, 4, 10, 20, 10);
	CHECK(out != NULL);
	if (out) {
		CHECK(strstr(out, "2;255;0;0") != NULL); /* true colour red */
		CHECK(strstr(out, "\033[5;") !=
		      NULL); /* first row: y = 4, so line 5 */
		CHECK(strstr(out, "\033P") == NULL); /* no sixel */
		free(out);
	}
	/* a square of pixels is twice as wide in cells as high with 10 x 20
	 * pixel cells: in 40 x 10 cells it takes 20 x 10, centred at column 11
	 */
	out = render(p, rgb, 64, 64, 0, 0, 40, 10);
	CHECK(out != NULL);
	if (out) {
		CHECK(strstr(out, "\033[1;11H") != NULL);
		CHECK(strstr(out, "\033[10;11H") != NULL);
		CHECK(strstr(out, "\033[11;") == NULL);
		free(out);
	}
	free(rgb);
	player_gpd_picture_free(p);
}

static void test_sixel_when_forced(void)
{
	player_gpd_picture *p = player_gpd_picture_new_for(
	    PLAYER_GPD_GRAPHICS_SIXEL, TRUECOLOR_ENV);
	CHECK(p != NULL);
	if (!p)
		return;
	CHECK(player_gpd_picture_is_graphic(p));
	uint8_t *rgb = flat(32, 32, 0, 200, 0);
	char *out = render(p, rgb, 32, 32, 2, 3, 20, 10);
	CHECK(out != NULL);
	if (out) {
		CHECK(strstr(out, "\033P") !=
		      NULL); /* device control string of a sixel image */
		free(out);
	}
	free(rgb);
	player_gpd_picture_free(p);
}

static void test_sixel_for_tmux(void)
{
	player_gpd_picture *p = player_gpd_picture_new_for(
	    PLAYER_GPD_GRAPHICS_SIXEL_TMUX, TRUECOLOR_ENV);
	CHECK(p != NULL);
	if (!p)
		return;
	CHECK(player_gpd_picture_is_graphic(p));
	uint8_t *rgb = flat(32, 32, 0, 0, 200);
	char *out = render(p, rgb, 32, 32, 2, 3, 20, 10);
	CHECK(out != NULL);
	if (out) {
		CHECK(strstr(out, "\033Ptmux;") !=
		      NULL); /* wrapped for tmux to pass on */
		free(out);
	}
	free(rgb);
	player_gpd_picture_free(p);
}

static void test_pixels_and_failures(void)
{
	player_gpd_picture *p = player_gpd_picture_new_for(
	    PLAYER_GPD_GRAPHICS_SYMBOLS, TRUECOLOR_ENV);
	CHECK(p != NULL);
	if (!p)
		return;
	int w = 0, h = 0;
	player_gpd_picture_pixels(p, 10, 5, &w, &h);
	CHECK(w >= 10 && h >= 5);
	uint8_t px[3] = {0, 0, 0};
	CHECK(player_gpd_picture_draw(p, stderr, px, 0, 0, 0, 0, 10, 5) ==
	      false); /* no picture */
	CHECK(player_gpd_picture_draw(p, stderr, px, 1, 1, 0, 0, 0, 0) ==
	      false); /* no area */
	char *buffer = NULL;
	size_t size = 0;
	FILE *out = open_memstream(&buffer, &size);
	if (!out)
		abort();
	player_gpd_picture_clear(p, out, 2, 3, 4, 2);
	fclose(out);
	CHECK(strstr(buffer, "\033[3;4H\033[4X") != NULL);
	CHECK(strstr(buffer, "\033[4;4H\033[4X") != NULL);
	free(buffer);
	player_gpd_picture_free(p);
	player_gpd_picture_free(NULL);
}

int main(void)
{
	RUN(test_parse);
	RUN(test_sixel_reply);
	RUN(test_symbols_in_true_colour);
	RUN(test_sixel_when_forced);
	RUN(test_sixel_for_tmux);
	RUN(test_pixels_and_failures);
	return CHECK_DONE();
}
