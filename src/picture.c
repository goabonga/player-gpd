/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "picture.h"

#include <chafa.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#define DEFAULT_CELL_W                                                         \
	10 /* pixels of a cell when the terminal does not tell                 \
	    */
#define DEFAULT_CELL_H 20
#define WORK_FACTOR                                                            \
	0.3f /* speed over quality: a frame must be ready in a few ms */
#define PIXELS_PER_CELL_W                                                      \
	4 /* source pixels prepared per cell in character mode */
#define PIXELS_PER_CELL_H 8

#define PROBE_MS 300 /* how long a terminal gets to answer */

extern char **environ;

struct player_gpd_picture {
	bool tmux_passthrough; /* wrap the image for tmux to pass on */
	ChafaTermInfo *term_info;
	ChafaCanvasMode canvas_mode;
	ChafaPixelMode pixel_mode;
	ChafaSymbolMap *symbols;
};

bool player_gpd_graphics_parse(const char *name, player_gpd_graphics *out)
{
	static const struct {
		const char *name;
		player_gpd_graphics value;
	} NAMES[] = {
	    {"auto", PLAYER_GPD_GRAPHICS_AUTO},
	    {"symbols", PLAYER_GPD_GRAPHICS_SYMBOLS},
	    {"sixel", PLAYER_GPD_GRAPHICS_SIXEL},
	    {"sixel-tmux", PLAYER_GPD_GRAPHICS_SIXEL_TMUX},
	    {"kitty", PLAYER_GPD_GRAPHICS_KITTY},
	};
	for (size_t i = 0; i < sizeof NAMES / sizeof NAMES[0]; i++)
		if (!strcmp(name, NAMES[i].name)) {
			*out = NAMES[i].value;
			return true;
		}
	return false;
}

bool player_gpd_graphics_reply_has_sixel(const char *reply)
{
	const char *start = strstr(reply, "\033[?");
	if (!start)
		return false;
	for (const char *c = start + 3; *c && *c != 'c';) {
		char *end;
		long attribute = strtol(c, &end, 10);
		if (end != c && attribute == 4)
			return true;
		c = end == c ? c + 1 : end;
		if (*c == ';')
			c++;
	}
	return false;
}

bool player_gpd_graphics_probe_sixel(void)
{
	struct termios saved, raw;
	if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO) ||
	    tcgetattr(STDIN_FILENO, &saved) != 0)
		return false;
	raw = saved;
	cfmakeraw(&raw);
	raw.c_cc[VMIN] = 0;
	raw.c_cc[VTIME] = 0;
	if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0)
		return false;
	char reply[128];
	size_t length = 0;
	if (write(STDOUT_FILENO, "\033[c", 3) == 3) {
		struct pollfd wait = {.fd = STDIN_FILENO, .events = POLLIN};
		while (length < sizeof reply - 1 &&
		       poll(&wait, 1, PROBE_MS) > 0) {
			ssize_t n = read(STDIN_FILENO, reply + length,
					 sizeof reply - 1 - length);
			if (n <= 0)
				break;
			length += (size_t)n;
			reply[length] = '\0';
			if (strchr(reply, 'c') && strstr(reply, "\033[?"))
				break;
		}
	}
	reply[length] = '\0';
	tcflush(STDIN_FILENO, TCIFLUSH);
	tcsetattr(STDIN_FILENO, TCSANOW, &saved);
	return player_gpd_graphics_reply_has_sixel(reply);
}

player_gpd_picture *player_gpd_picture_new_for(player_gpd_graphics choice,
					       char **environment)
{
	player_gpd_picture *p = calloc(1, sizeof *p);
	if (!p)
		return NULL;
	ChafaTermDb *db = chafa_term_db_get_default();
	p->term_info = chafa_term_db_detect(db, environment);
	p->canvas_mode = chafa_term_info_get_best_canvas_mode(p->term_info);
	p->pixel_mode = CHAFA_PIXEL_MODE_SYMBOLS;
	if (choice == PLAYER_GPD_GRAPHICS_AUTO) {
		p->pixel_mode =
		    chafa_term_info_get_best_pixel_mode(p->term_info);
	} else if (choice != PLAYER_GPD_GRAPHICS_SYMBOLS) {
		/* Forced: the terminal may not say it can, so add the
		 * sequences. */
		ChafaTermInfo *fallback = chafa_term_db_get_fallback_info(db);

		chafa_term_info_supplement(p->term_info, fallback);
		chafa_term_info_unref(fallback);
		p->pixel_mode = choice == PLAYER_GPD_GRAPHICS_KITTY
				    ? CHAFA_PIXEL_MODE_KITTY
				    : CHAFA_PIXEL_MODE_SIXELS;
		p->tmux_passthrough = choice == PLAYER_GPD_GRAPHICS_SIXEL_TMUX;
		p->canvas_mode = CHAFA_CANVAS_MODE_TRUECOLOR;
	}
	/* Block characters that every font has: no sextants, wide or ambiguous
	 * glyphs. */
	p->symbols = chafa_symbol_map_new();
	chafa_symbol_map_add_by_tags(p->symbols, CHAFA_SYMBOL_TAG_BLOCK);
	chafa_symbol_map_add_by_tags(p->symbols, CHAFA_SYMBOL_TAG_SPACE);
	chafa_symbol_map_remove_by_tags(p->symbols, CHAFA_SYMBOL_TAG_WIDE);
	chafa_symbol_map_remove_by_tags(p->symbols, CHAFA_SYMBOL_TAG_AMBIGUOUS);
	chafa_symbol_map_remove_by_tags(p->symbols, CHAFA_SYMBOL_TAG_LEGACY);
	chafa_symbol_map_remove_by_tags(p->symbols, CHAFA_SYMBOL_TAG_UGLY);
	return p;
}

player_gpd_picture *player_gpd_picture_new(player_gpd_graphics choice)
{
	return player_gpd_picture_new_for(choice, environ);
}

void player_gpd_picture_free(player_gpd_picture *p)
{
	if (!p)
		return;
	chafa_symbol_map_unref(p->symbols);
	chafa_term_info_unref(p->term_info);
	free(p);
}

bool player_gpd_picture_is_graphic(const player_gpd_picture *p)
{
	return p->pixel_mode != CHAFA_PIXEL_MODE_SYMBOLS;
}

/* Pixels of a cell, from the terminal when it knows. */
static void cell_pixels(int *w, int *h)
{
	struct winsize ws;
	*w = DEFAULT_CELL_W;
	*h = DEFAULT_CELL_H;
	if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 &&
	    ws.ws_row > 0 && ws.ws_xpixel > 0 && ws.ws_ypixel > 0) {
		*w = ws.ws_xpixel / ws.ws_col;
		*h = ws.ws_ypixel / ws.ws_row;
	}
}

void player_gpd_picture_pixels(const player_gpd_picture *p, int cols, int rows,
			       int *width, int *height)
{
	if (player_gpd_picture_is_graphic(p)) {
		int cw, ch;
		cell_pixels(&cw, &ch);
		*width = cols * cw;
		*height = rows * ch;
	} else {
		*width = cols * PIXELS_PER_CELL_W;
		*height = rows * PIXELS_PER_CELL_H;
	}
}

bool player_gpd_picture_draw(player_gpd_picture *p, FILE *out,
			     const uint8_t *rgb, int width, int height, int y,
			     int x, int cols, int rows)
{
	if (width < 1 || height < 1 || cols < 1 || rows < 1)
		return false;
	int cw, ch;
	cell_pixels(&cw, &ch);
	int used_cols = cols, used_rows = rows;
	chafa_calc_canvas_geometry(width, height, &used_cols, &used_rows,
				   (gfloat)cw / (gfloat)ch, TRUE, FALSE);
	if (used_cols < 1 || used_rows < 1)
		return false;

	ChafaCanvasConfig *config = chafa_canvas_config_new();
	chafa_canvas_config_set_geometry(config, used_cols, used_rows);
	chafa_canvas_config_set_cell_geometry(config, cw, ch);
	chafa_canvas_config_set_canvas_mode(config, p->canvas_mode);
	chafa_canvas_config_set_pixel_mode(config, p->pixel_mode);
	chafa_canvas_config_set_symbol_map(config, p->symbols);
	chafa_canvas_config_set_work_factor(config, WORK_FACTOR);
	if (p->tmux_passthrough)
		chafa_canvas_config_set_passthrough(config,
						    CHAFA_PASSTHROUGH_TMUX);
	else if (p->pixel_mode == CHAFA_PIXEL_MODE_KITTY)
		chafa_canvas_config_set_passthrough(
		    config, chafa_term_info_get_passthrough_type(p->term_info));
	ChafaCanvas *canvas = chafa_canvas_new(config);
	chafa_canvas_draw_all_pixels(canvas, CHAFA_PIXEL_RGB8, rgb, width,
				     height, width * 3);
	gchar **lines = chafa_canvas_print_rows_strv(canvas, p->term_info);

	int top = y + (rows - used_rows) / 2, left = x + (cols - used_cols) / 2;
	fputs("\0337", out); /* save the cursor curses expects */
	for (int i = 0; lines && lines[i]; i++) {
		fprintf(out, "\033[%d;%dH", top + i + 1, left + 1);
		fputs(lines[i], out);
	}
	fputs("\033[0m\0338", out);
	fflush(out);

	g_strfreev(lines);
	chafa_canvas_unref(canvas);
	chafa_canvas_config_unref(config);
	return true;
}

void player_gpd_picture_clear(const player_gpd_picture *p, FILE *out, int y,
			      int x, int cols, int rows)
{
	(void)p;
	fputs("\0337\033[0m", out);
	for (int row = 0; row < rows; row++)
		fprintf(out, "\033[%d;%dH\033[%dX", y + row + 1, x + 1,
			cols); /* erase characters */
	fputs("\0338", out);
	fflush(out);
}
