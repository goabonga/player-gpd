/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/*
 * Unit tests of the shortcuts dialog. `test_help --close LINES COLS` prints
 * the cell "y x" of its close button, for the pseudo-terminal tests.
 */

#include "help.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                            \
	do {                                                                   \
		if (!(cond)) {                                                 \
			fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, \
				__LINE__, #cond);                              \
			failures++;                                            \
		}                                                              \
	} while (0)

enum { LINES_ = 24, COLS_ = 80, ESC = 27 };

/* The cell of the close button of a dialog on a lines x cols screen. */
static bool close_cell(int lines, int cols, int *y, int *x)
{
	player_gpd_help help;
	ctui_rect box;
	int rows, columns;

	player_gpd_help_open(&help);
	if (!ctui_helpview_geometry(&help.view, lines, cols, &box, &rows,
				    &columns))
		return false;
	for (int cx = box.x; cx < box.x + box.width; cx++)
		if (ctui_helpview_click(&help.view, lines, cols, box.y, cx) !=
		    CTUI_DIALOG_OPEN) {
			*y = box.y;
			*x = cx;
			return true;
		}
	return false;
}

static void test_open(void)
{
	player_gpd_help help = {0};

	CHECK(!help.open);
	player_gpd_help_open(&help);
	CHECK(help.open);
	CHECK(strcmp(help.view.title, "Keyboard shortcuts") == 0);
	CHECK(ctui_helpview_lines(&help.view) > 0);
}

static void test_closing_keys(void)
{
	const int keys[] = {ESC, '\n', 'q', '?', KEY_F(1)};

	for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
		player_gpd_help help;

		player_gpd_help_open(&help);
		player_gpd_help_key(&help, keys[i], LINES_, COLS_);
		CHECK(!help.open);
	}
}

static void test_scrolling_keys_keep_it_open(void)
{
	player_gpd_help help;

	player_gpd_help_open(&help);
	player_gpd_help_key(&help, KEY_DOWN, LINES_, COLS_);
	player_gpd_help_key(&help, KEY_NPAGE, LINES_, COLS_);
	CHECK(help.open);
}

static void test_close_button(void)
{
	player_gpd_help help;
	int y, x;

	CHECK(close_cell(LINES_, COLS_, &y, &x));
	player_gpd_help_open(&help);
	player_gpd_help_mouse(&help, y, x, BUTTON1_PRESSED, LINES_, COLS_);
	CHECK(!help.open);
}

static void test_other_clicks_and_wheel_keep_it_open(void)
{
	player_gpd_help help;
	int y, x;

	CHECK(close_cell(LINES_, COLS_, &y, &x));
	player_gpd_help_open(&help);
	player_gpd_help_mouse(&help, y + 2, x - 4, BUTTON1_PRESSED, LINES_,
			      COLS_);
	player_gpd_help_mouse(&help, y, x, BUTTON5_PRESSED, LINES_, COLS_);
	player_gpd_help_mouse(&help, y, x, BUTTON4_PRESSED, LINES_, COLS_);
	CHECK(help.open);
}

static void test_bound_shortcuts(void)
{
	player_gpd_config config;
	player_gpd_help help;

	player_gpd_config_default(&config);
	config.bindings[PLAYER_GPD_ACT_HELP] =
	    (player_gpd_binding){.keys = {'h'}, .count = 1, .label = "h"};
	player_gpd_help_bind(&config);
	player_gpd_help_open(&help);
	CHECK(strcmp(help.view.groups[0].entries[0].keys, "h") == 0);
	CHECK(strcmp(help.view.groups[0].entries[2].keys, "q / Ctrl+Q") == 0);
	player_gpd_help_key(&help, KEY_F(1), LINES_, COLS_);
	CHECK(help.open);
	player_gpd_help_key(&help, 'h', LINES_, COLS_);
	CHECK(!help.open);
	player_gpd_help_bind(NULL);
	player_gpd_help_open(&help);
	CHECK(strcmp(help.view.groups[0].entries[0].keys, "F1 / ?") == 0);
}

/* The keys listed for the line of a group that has this description. */
static const char *keys_of(const player_gpd_help *help, const char *group,
			   const char *description)
{
	for (size_t g = 0; g < help->view.group_count; g++) {
		const ctui_help_group *entries = &help->view.groups[g];

		if (strcmp(entries->title, group) != 0)
			continue;
		for (size_t i = 0; i < entries->count; i++)
			if (!strcmp(entries->entries[i].description,
				    description))
				return entries->entries[i].keys;
	}
	return "(missing)";
}

static void test_playback_shortcuts(void)
{
	player_gpd_help help;

	player_gpd_help_open(&help);
	CHECK(strcmp(keys_of(&help, "Playback", "Open a file or a folder"),
		     "o") == 0);
	CHECK(strcmp(keys_of(&help, "Playback", "Pause or resume"), "Space") ==
	      0);
	CHECK(strcmp(keys_of(&help, "Playback", "Seek 1 second back"),
		     "Left") == 0);
	CHECK(strcmp(keys_of(&help, "Playback", "Seek 1 second forward"),
		     "Right") == 0);
	CHECK(strcmp(keys_of(&help, "Playback", "Restart the track"), "Home") ==
	      0);
	CHECK(strcmp(keys_of(&help, "Playback", "Seek 10 seconds back"),
		     "Shift+Left") == 0);
	CHECK(strcmp(keys_of(&help, "Playback", "Seek 10 seconds forward"),
		     "Shift+Right") == 0);
	CHECK(strcmp(keys_of(&help, "Playback", "Next track"), "n") == 0);
	CHECK(strcmp(keys_of(&help, "Playback",
			     "Previous track, or restart the track"),
		     "b") == 0);
	CHECK(strcmp(keys_of(&help, "Playlist", "Show or hide the playlist"),
		     "l") == 0);
	CHECK(
	    strcmp(keys_of(&help, "Playlist", "Previous track of the playlist"),
		   "k") == 0);
	CHECK(strcmp(keys_of(&help, "Playlist", "Next track of the playlist"),
		     "j") == 0);
	CHECK(
	    strcmp(keys_of(&help, "Playlist", "Previous page of the playlist"),
		   "PageUp") == 0);
	CHECK(strcmp(keys_of(&help, "Playlist", "Next page of the playlist"),
		     "PageDown") == 0);
	CHECK(strcmp(keys_of(&help, "Playlist", "Play the chosen track"),
		     "Enter") == 0);
	CHECK(strcmp(keys_of(&help, "Playback", "Volume up"), "Up") == 0);
	CHECK(strcmp(keys_of(&help, "Playback", "Volume down"), "Down") == 0);
	CHECK(strcmp(keys_of(&help, "Playback", "Mute or unmute"), "m") == 0);
	CHECK(strcmp(keys_of(&help, "View", "Zoom in"), "+ / =") == 0);
	CHECK(strcmp(keys_of(&help, "View", "Zoom out"), "-") == 0);
	CHECK(
	    strcmp(keys_of(&help, "View", "Zoom in on the waveform of a video"),
		   ">") == 0);
	CHECK(strcmp(
		  keys_of(&help, "View", "Zoom out on the waveform of a video"),
		  "<") == 0);
	CHECK(strcmp(keys_of(&help, "View", "Move up in the zoomed picture"),
		     "w") == 0);
	CHECK(strcmp(keys_of(&help, "View", "Move left in the zoomed picture"),
		     "a") == 0);
	CHECK(strcmp(keys_of(&help, "View", "Move down in the zoomed picture"),
		     "s") == 0);
	CHECK(strcmp(keys_of(&help, "View", "Move right in the zoomed picture"),
		     "d") == 0);
	CHECK(strcmp(keys_of(&help, "View", "Show the whole picture"), "0") ==
	      0);
	CHECK(strcmp(keys_of(&help, "View", "Full screen for a video"), "f") ==
	      0);
}

static void test_closed_dialog_ignores_events(void)
{
	player_gpd_help help = {0};

	player_gpd_help_key(&help, KEY_DOWN, LINES_, COLS_);
	player_gpd_help_mouse(&help, 0, 0, BUTTON1_PRESSED, LINES_, COLS_);
	CHECK(!help.open);
}

/* The group of the buttons of the Bluetooth devices, the last one. */
static const ctui_help_group *buttons_group(const player_gpd_help *help)
{
	return &help->view.groups[help->view.group_count - 1];
}

static void test_bluetooth_buttons(void)
{
	static player_gpd_config config;
	player_gpd_help help;

	/* Off unless told: the title says so and no button is listed. */
	player_gpd_help_open(&help);
	CHECK(strcmp(buttons_group(&help)->title, "Bluetooth buttons (off)") ==
	      0);
	CHECK(buttons_group(&help)->count == 0);

	/* Followed: each button with what its action does. */
	player_gpd_help_set_remote(PLAYER_GPD_HELP_REMOTE_FOLLOWED);
	player_gpd_help_open(&help);
	CHECK(strcmp(buttons_group(&help)->title,
		     "Bluetooth buttons (followed)") == 0);
	CHECK(buttons_group(&help)->count == PLAYER_GPD_BUTTON_COUNT);
	CHECK(strcmp(buttons_group(&help)->entries[0].keys, "play") == 0);
	CHECK(strcmp(buttons_group(&help)->entries[0].description,
		     "Pause or resume") == 0);
	CHECK(
	    strcmp(keys_of(&help, "Bluetooth buttons (followed)", "Next track"),
		   "next") == 0);
	CHECK(strcmp(keys_of(&help, "Bluetooth buttons (followed)",
			     "Seek 10 seconds back"),
		     "rewind") == 0);
	CHECK(strcmp(
		  keys_of(&help, "Bluetooth buttons (followed)", "Volume down"),
		  "volume_down") == 0);
	CHECK(strcmp(keys_of(&help, "Bluetooth buttons (followed)",
			     "Mute or unmute"),
		     "mute") == 0);

	/* Waiting for the daemon: the buttons are listed all the same. */
	player_gpd_help_set_remote(PLAYER_GPD_HELP_REMOTE_WAITING);
	player_gpd_help_open(&help);
	CHECK(strcmp(buttons_group(&help)->title,
		     "Bluetooth buttons (no daemon)") == 0);
	CHECK(buttons_group(&help)->count == PLAYER_GPD_BUTTON_COUNT);

	/* The configuration gives the actions; a button without one is not
	 * listed. */
	player_gpd_config_default(&config);
	config.remote.buttons[PLAYER_GPD_BUTTON_PLAY] = PLAYER_GPD_ACT_RESTART;
	config.remote.buttons[PLAYER_GPD_BUTTON_STOP] = PLAYER_GPD_ACT_COUNT;
	player_gpd_help_bind(&config);
	player_gpd_help_open(&help);
	CHECK(buttons_group(&help)->count == PLAYER_GPD_BUTTON_COUNT - 1);
	CHECK(strcmp(keys_of(&help, "Bluetooth buttons (no daemon)",
			     "Restart the track"),
		     "play") == 0);
	CHECK(strcmp(keys_of(&help, "Bluetooth buttons (no daemon)",
			     "Pause or resume"),
		     "pause") == 0);

	player_gpd_help_bind(NULL);
	player_gpd_help_set_remote(PLAYER_GPD_HELP_REMOTE_OFF);
	player_gpd_help_open(&help);
	CHECK(buttons_group(&help)->count == 0);
}

int main(int argc, char **argv)
{
	if (argc == 4 && strcmp(argv[1], "--close") == 0) {
		int y, x;

		if (!close_cell((int)strtol(argv[2], NULL, 10),
				(int)strtol(argv[3], NULL, 10), &y, &x))
			return 1;
		printf("%d %d\n", y, x);
		return 0;
	}
	test_open();
	test_closing_keys();
	test_scrolling_keys_keep_it_open();
	test_close_button();
	test_other_clicks_and_wheel_keep_it_open();
	test_bound_shortcuts();
	test_playback_shortcuts();
	test_closed_dialog_ignores_events();
	test_bluetooth_buttons();
	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}
	puts("all tests passed");
	return 0;
}
