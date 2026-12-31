/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "help.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static const player_gpd_config *bound;
static player_gpd_config defaults;
/* A line of the dialog: the keys of an action and what it does. */
typedef struct help_line {
	player_gpd_action action;
	const char *text;
} help_line;

static const help_line playback_lines[] = {
    {PLAYER_GPD_ACT_OPEN, "Open a file or a folder"},
    {PLAYER_GPD_ACT_PAUSE, "Pause or resume"},
    {PLAYER_GPD_ACT_SEEK_BACK, "Seek 1 second back"},
    {PLAYER_GPD_ACT_SEEK_FORWARD, "Seek 1 second forward"},
    {PLAYER_GPD_ACT_RESTART, "Restart the track"},
    {PLAYER_GPD_ACT_SEEK_BACK_LONG, "Seek 10 seconds back"},
    {PLAYER_GPD_ACT_SEEK_FORWARD_LONG, "Seek 10 seconds forward"},
    {PLAYER_GPD_ACT_NEXT, "Next track"},
    {PLAYER_GPD_ACT_PREVIOUS, "Previous track, or restart the track"},
    {PLAYER_GPD_ACT_VOLUME_UP, "Volume up"},
    {PLAYER_GPD_ACT_VOLUME_DOWN, "Volume down"},
    {PLAYER_GPD_ACT_MUTE, "Mute or unmute"},
};

static const help_line playlist_lines[] = {
    {PLAYER_GPD_ACT_PLAYLIST, "Show or hide the playlist"},
    {PLAYER_GPD_ACT_TRACK_UP, "Previous track of the playlist"},
    {PLAYER_GPD_ACT_TRACK_DOWN, "Next track of the playlist"},
    {PLAYER_GPD_ACT_PAGE_UP, "Previous page of the playlist"},
    {PLAYER_GPD_ACT_PAGE_DOWN, "Next page of the playlist"},
    {PLAYER_GPD_ACT_PLAY_SELECTED, "Play the chosen track"},
};

static const help_line view_lines[] = {
    {PLAYER_GPD_ACT_ZOOM_IN, "Zoom in"},
    {PLAYER_GPD_ACT_ZOOM_OUT, "Zoom out"},
    {PLAYER_GPD_ACT_WAVE_ZOOM_IN, "Zoom in on the waveform of a video"},
    {PLAYER_GPD_ACT_WAVE_ZOOM_OUT, "Zoom out on the waveform of a video"},
    {PLAYER_GPD_ACT_PAN_UP, "Move up in the zoomed picture"},
    {PLAYER_GPD_ACT_PAN_LEFT, "Move left in the zoomed picture"},
    {PLAYER_GPD_ACT_PAN_DOWN, "Move down in the zoomed picture"},
    {PLAYER_GPD_ACT_PAN_RIGHT, "Move right in the zoomed picture"},
    {PLAYER_GPD_ACT_ZOOM_RESET, "Show the whole picture"},
    {PLAYER_GPD_ACT_FULLSCREEN, "Full screen for a video"},
};

static ctui_help_entry general[3];
static ctui_help_entry playback[COUNT(playback_lines)];
static ctui_help_entry playlist[COUNT(playlist_lines)];
static ctui_help_entry view[COUNT(view_lines)];
static ctui_help_entry buttons[PLAYER_GPD_BUTTON_COUNT];
/* The last group is the one of the buttons, filled when the dialog opens. */
static ctui_help_group groups[] = {
    {"General", general, COUNT(general)},
    {"Playback", playback, COUNT(playback)},
    {"Playlist", playlist, COUNT(playlist)},
    {"View", view, COUNT(view)},
    {NULL, buttons, 0},
};
static player_gpd_help_remote remote;

/* The bound configuration, or the defaults. */
static const player_gpd_config *config(void)
{
	if (bound)
		return bound;
	if (!defaults.bindings[PLAYER_GPD_ACT_QUIT].count)
		player_gpd_config_default(&defaults);
	return &defaults;
}

void player_gpd_help_bind(const player_gpd_config *c)
{
	bound = c;
}

void player_gpd_help_set_remote(player_gpd_help_remote state)
{
	remote = state;
}

/* The buttons that have an action, each with what its action does; the
 * title of the group says whether a press is followed. */
static void fill_buttons(const player_gpd_config *c)
{
	static const char *const titles[] = {
	    [PLAYER_GPD_HELP_REMOTE_OFF] = "Bluetooth buttons (off)",
	    [PLAYER_GPD_HELP_REMOTE_WAITING] = "Bluetooth buttons (no daemon)",
	    [PLAYER_GPD_HELP_REMOTE_FOLLOWED] = "Bluetooth buttons (followed)",
	};
	ctui_help_group *group = &groups[COUNT(groups) - 1];

	group->title = titles[remote];
	group->count = 0;
	if (remote == PLAYER_GPD_HELP_REMOTE_OFF)
		return;
	for (int b = 0; b < PLAYER_GPD_BUTTON_COUNT; b++)
		for (size_t i = 0; i < COUNT(playback_lines); i++)
			if (playback_lines[i].action == c->remote.buttons[b])
				buttons[group->count++] = (ctui_help_entry){
				    player_gpd_config_button_name(
					(player_gpd_button)b),
				    playback_lines[i].text};
}

static void fill(ctui_help_entry *entries, const help_line *lines, size_t count,
		 const player_gpd_config *c)
{
	for (size_t i = 0; i < count; i++)
		entries[i] = (ctui_help_entry){
		    c->bindings[lines[i].action].label, lines[i].text};
}

void player_gpd_help_open(player_gpd_help *help)
{
	const player_gpd_config *c = config();

	general[0] = (ctui_help_entry){c->bindings[PLAYER_GPD_ACT_HELP].label,
				       "Show the keyboard shortcuts"};
	general[1] = (ctui_help_entry){"Esc", "Close the shortcuts"};
	general[2] =
	    (ctui_help_entry){c->bindings[PLAYER_GPD_ACT_QUIT].label, "Quit"};
	fill(playback, playback_lines, COUNT(playback_lines), c);
	fill(playlist, playlist_lines, COUNT(playlist_lines), c);
	fill(view, view_lines, COUNT(view_lines), c);
	fill_buttons(c);
	ctui_helpview_init(&help->view, groups, COUNT(groups));
	help->view.title = "Keyboard shortcuts";
	help->open = true;
}

void player_gpd_help_key(player_gpd_help *help, int key, int lines, int cols)
{
	if (!help->open)
		return;
	if (player_gpd_config_action(config(), key) == PLAYER_GPD_ACT_HELP ||
	    ctui_helpview_key(&help->view, key, lines, cols) !=
		CTUI_DIALOG_OPEN)
		help->open = false;
}

void player_gpd_help_mouse(player_gpd_help *help, int y, int x, mmask_t bstate,
			   int lines, int cols)
{
	if (!help->open)
		return;
	if (bstate & (BUTTON1_PRESSED | BUTTON1_CLICKED)) {
		if (ctui_helpview_click(&help->view, lines, cols, y, x) !=
		    CTUI_DIALOG_OPEN)
			help->open = false;
	} else if (bstate & BUTTON4_PRESSED) {
		ctui_helpview_wheel(&help->view, lines, cols, -1);
	} else if (bstate & BUTTON5_PRESSED) {
		ctui_helpview_wheel(&help->view, lines, cols, 1);
	}
}

void player_gpd_help_draw(const player_gpd_help *help)
{
	if (help->open)
		ctui_helpview_draw(&help->view);
}
