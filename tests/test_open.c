/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/*
 * Unit tests of the dialog that chooses what to play. `test_open --close
 * LINES COLS` prints the cell "y x" of its close button, for the
 * pseudo-terminal tests.
 */

#include "check.h"
#include "open.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum { LINES_ = 24, COLS_ = 80, ESC = 27 };

static char home[64], album[96], track[128], song[96];

static void make_fixture(void)
{
	snprintf(home, sizeof(home), "/tmp/player-gpd-open-XXXXXX");
	if (!mkdtemp(home))
		abort();
	snprintf(album, sizeof(album), "%s/album", home);
	snprintf(track, sizeof(track), "%s/track.wav", album);
	snprintf(song, sizeof(song), "%s/song.wav", home);
	if (mkdir(album, 0755) != 0)
		abort();
	FILE *f = fopen(track, "w");
	if (!f)
		abort();
	fclose(f);
	f = fopen(song, "w");
	if (!f)
		abort();
	fclose(f);
	setenv("HOME", home, 1);
}

static void remove_fixture(void)
{
	remove(track);
	remove(song);
	rmdir(album);
	rmdir(home);
}

/* The cell of the close button of the dialog on a lines x cols screen. */
static bool close_cell(int lines, int cols, int *y, int *x)
{
	ctui_rect box;

	if (!ctui_picker_geometry(lines, cols, &box))
		return false;
	for (int cx = box.x; cx < box.x + box.width; cx++) {
		player_gpd_open dialog;

		player_gpd_open_init(&dialog);
		if (!player_gpd_open_show(&dialog))
			return false;
		player_gpd_open_mouse(&dialog, box.y, cx, BUTTON1_PRESSED,
				      lines, cols);
		if (!dialog.open) {
			*y = box.y;
			*x = cx;
			return true;
		}
		player_gpd_open_free(&dialog);
	}
	return false;
}

static void test_starts_in_the_home_folder(void)
{
	player_gpd_open dialog;

	player_gpd_open_init(&dialog);
	CHECK(!dialog.open);
	CHECK_STR(dialog.folder, home);
	CHECK(player_gpd_open_show(&dialog));
	CHECK(dialog.open);
	CHECK_STR(dialog.picker.path, home);
	player_gpd_open_free(&dialog);
	CHECK(!dialog.open);
	player_gpd_open_free(&dialog); /* closed already */
}

static void test_closing_keys(void)
{
	const int keys[] = {ESC, 'q'};

	for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
		player_gpd_open dialog;

		player_gpd_open_init(&dialog);
		CHECK(player_gpd_open_show(&dialog));
		CHECK(!player_gpd_open_key(&dialog, keys[i], LINES_, COLS_));
		CHECK(!dialog.open);
		CHECK_STR(dialog.chosen, "");
	}
}

static void test_close_button(void)
{
	player_gpd_open dialog;
	int y, x;

	CHECK(close_cell(LINES_, COLS_, &y, &x));
	player_gpd_open_init(&dialog);
	CHECK(player_gpd_open_show(&dialog));
	CHECK(!player_gpd_open_mouse(&dialog, y, x, BUTTON1_PRESSED, LINES_,
				     COLS_));
	CHECK(!dialog.open);
}

static void test_other_clicks_and_wheel_keep_it_open(void)
{
	player_gpd_open dialog;
	int y, x;

	CHECK(close_cell(LINES_, COLS_, &y, &x));
	player_gpd_open_init(&dialog);
	CHECK(player_gpd_open_show(&dialog));
	CHECK(!player_gpd_open_mouse(&dialog, y, x - 8, BUTTON1_PRESSED, LINES_,
				     COLS_));
	CHECK(!player_gpd_open_mouse(&dialog, y, x, BUTTON5_PRESSED, LINES_,
				     COLS_));
	CHECK(!player_gpd_open_mouse(&dialog, y, x, BUTTON4_PRESSED, LINES_,
				     COLS_));
	CHECK(dialog.open);
	player_gpd_open_free(&dialog);
}

static void test_chooses_a_file(void)
{
	player_gpd_open dialog;

	player_gpd_open_init(&dialog);
	CHECK(player_gpd_open_show(&dialog));
	/* the folder comes first, then the file */
	CHECK(!player_gpd_open_key(&dialog, KEY_DOWN, LINES_, COLS_));
	CHECK(player_gpd_open_key(&dialog, '\n', LINES_, COLS_));
	CHECK(!dialog.open);
	CHECK_STR(dialog.chosen, song);
}

static void test_chooses_a_folder_and_remembers_it(void)
{
	player_gpd_open dialog;

	player_gpd_open_init(&dialog);
	CHECK(player_gpd_open_show(&dialog));
	CHECK(player_gpd_open_key(&dialog, ' ', LINES_, COLS_));
	CHECK_STR(dialog.chosen, album);

	/* entered, then left: the next dialog starts there */
	CHECK(player_gpd_open_show(&dialog));
	CHECK(!player_gpd_open_key(&dialog, '\n', LINES_, COLS_));
	CHECK(dialog.open);
	CHECK(!player_gpd_open_key(&dialog, ESC, LINES_, COLS_));
	CHECK_STR(dialog.folder, album);
	CHECK(player_gpd_open_show(&dialog));
	CHECK_STR(dialog.picker.path, album);
	player_gpd_open_free(&dialog);
}

static void test_clicks_choose_an_entry(void)
{
	player_gpd_open dialog;
	int y = -1, x = COLS_ / 2;

	player_gpd_open_init(&dialog);
	CHECK(player_gpd_open_show(&dialog));
	for (int row = 0; row < LINES_ && y < 0; row++) {
		int hit =
		    ctui_picker_hit(&dialog.picker, LINES_, COLS_, row, x);

		if (hit >= 0 &&
		    !strcmp(dialog.picker.entries[hit].name, "song.wav"))
			y = row;
	}
	CHECK(y >= 0);
	/* a first click selects, a second one chooses */
	CHECK(!player_gpd_open_mouse(&dialog, y, x, BUTTON1_PRESSED, LINES_,
				     COLS_));
	CHECK(dialog.open);
	CHECK(player_gpd_open_mouse(&dialog, y, x, BUTTON1_PRESSED, LINES_,
				    COLS_));
	CHECK_STR(dialog.chosen, song);
}

static void test_closed_dialog_ignores_events(void)
{
	player_gpd_open dialog;

	player_gpd_open_init(&dialog);
	CHECK(!player_gpd_open_key(&dialog, '\n', LINES_, COLS_));
	CHECK(!player_gpd_open_mouse(&dialog, 0, 0, BUTTON1_PRESSED, LINES_,
				     COLS_));
	CHECK(!dialog.open);
}

static void test_missing_folder(void)
{
	player_gpd_open dialog;

	player_gpd_open_init(&dialog);
	snprintf(dialog.folder, sizeof(dialog.folder), "/does/not/exist");
	/* falls back on a folder that can be read, or says it cannot */
	if (player_gpd_open_show(&dialog)) {
		CHECK(dialog.picker.path[0] == '/');
		player_gpd_open_free(&dialog);
	}
	CHECK(!dialog.open);
}

int main(int argc, char **argv)
{
	int status;

	make_fixture();
	if (argc == 4 && strcmp(argv[1], "--close") == 0) {
		int y, x;
		bool found = close_cell((int)strtol(argv[2], NULL, 10),
					(int)strtol(argv[3], NULL, 10), &y, &x);

		remove_fixture();
		if (!found)
			return 1;
		printf("%d %d\n", y, x);
		return 0;
	}
	RUN(test_starts_in_the_home_folder);
	RUN(test_closing_keys);
	RUN(test_close_button);
	RUN(test_other_clicks_and_wheel_keep_it_open);
	RUN(test_chooses_a_file);
	RUN(test_chooses_a_folder_and_remembers_it);
	RUN(test_clicks_choose_an_entry);
	RUN(test_closed_dialog_ignores_events);
	RUN(test_missing_folder);
	status = CHECK_DONE();
	remove_fixture();
	return status;
}
