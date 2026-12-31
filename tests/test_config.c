/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "config.h"

#include <curses.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures;

#define CHECK(cond)                                                            \
	do {                                                                   \
		if (!(cond)) {                                                 \
			fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, \
				__LINE__, #cond);                              \
			failures++;                                            \
		}                                                              \
	} while (0)

static char home[] = "/tmp/player-gpd-config-XXXXXX";
static char folder[256], path[320];

static bool load(const char *text, player_gpd_config *c, char *error,
		 size_t cap)
{
	FILE *f = fopen(path, "w");

	player_gpd_config_default(c);
	if (!f)
		return false;
	fputs(text, f);
	fclose(f);
	return player_gpd_config_load(c, error, cap);
}

static void test_key_names(void)
{
	CHECK(player_gpd_config_key("Ctrl+Q") == 17);
	CHECK(player_gpd_config_key("ctrl+q") == 17);
	CHECK(player_gpd_config_key("F1") == KEY_F(1));
	CHECK(player_gpd_config_key("F24") == KEY_F(24));
	CHECK(player_gpd_config_key("PageDown") == KEY_NPAGE);
	CHECK(player_gpd_config_key("Shift+Left") == KEY_SLEFT);
	CHECK(player_gpd_config_key("shift+right") == KEY_SRIGHT);
	CHECK(player_gpd_config_key("Shift+Up") == -1);
	CHECK(player_gpd_config_key("Enter") == '\n');
	CHECK(player_gpd_config_key("?") == '?');
	CHECK(player_gpd_config_key("F25") == -1);
	CHECK(player_gpd_config_key("Hyper+X") == -1);
	CHECK(player_gpd_config_key("") == -1);
}

static void test_defaults(void)
{
	player_gpd_config c;

	player_gpd_config_default(&c);
	CHECK(player_gpd_config_action(&c, 'q') == PLAYER_GPD_ACT_QUIT);
	CHECK(player_gpd_config_action(&c, 17) == PLAYER_GPD_ACT_QUIT);
	CHECK(player_gpd_config_action(&c, KEY_F(1)) == PLAYER_GPD_ACT_HELP);
	CHECK(player_gpd_config_action(&c, '?') == PLAYER_GPD_ACT_HELP);
	CHECK(player_gpd_config_action(&c, 'x') == PLAYER_GPD_ACT_COUNT);
	CHECK(strcmp(c.bindings[PLAYER_GPD_ACT_HELP].label, "F1 / ?") == 0);
	CHECK(strcmp(c.bindings[PLAYER_GPD_ACT_QUIT].label, "q / Ctrl+Q") == 0);
	CHECK(c.foreground == -1 && c.background == -1);
}

static void test_missing_file(void)
{
	player_gpd_config c;
	char error[256] = "";

	unlink(path);
	CHECK(player_gpd_config_load(&c, error, sizeof(error)));
	CHECK(c.path[0] == '\0');
	CHECK(player_gpd_config_action(&c, 'q') == PLAYER_GPD_ACT_QUIT);
}

static void test_overrides(void)
{
	player_gpd_config c;
	char error[256] = "";

	CHECK(load("[keybindings]\nquit = \"x\"\nhelp = []\n"
		   "[theme]\nbar = 17\naccent = \"#ff0000\"\n"
		   "background = \"bright_blue\"\nforeground = \"default\"\n",
		   &c, error, sizeof(error)));
	CHECK(strcmp(c.path, path) == 0);
	CHECK(player_gpd_config_action(&c, 'x') == PLAYER_GPD_ACT_QUIT);
	CHECK(player_gpd_config_action(&c, 'q') == PLAYER_GPD_ACT_COUNT);
	CHECK(player_gpd_config_action(&c, KEY_F(1)) == PLAYER_GPD_ACT_COUNT);
	CHECK(strcmp(c.bindings[PLAYER_GPD_ACT_HELP].label, "Disabled") == 0);
	CHECK(c.palette.bar == 17);
	CHECK(c.palette.accent == 196);
	CHECK(c.background == 12);
	CHECK(c.foreground == -1);
}

static void test_errors(void)
{
	static const struct {
		const char *text, *message;
	} cases[] = {
	    {"[keybindings]\nfly = \"f\"\n", "fly: unknown action"},
	    {"[keybindings]\nquit = []\n", "quit: must have a shortcut"},
	    {"[keybindings]\nquit = \"Hyper+X\"\n", "quit: invalid shortcut"},
	    {"[keybindings]\nhelp = \"q\"\n",
	     "keybindings: conflict between help and quit"},
	    {"[keybindings]\nhelp = 1\n",
	     "expected a shortcut string or array"},
	    {"[keybindings]\nhelp = [\"a\", \"b\", \"c\", \"d\", \"e\"]\n",
	     "expected up to four distinct shortcut strings"},
	    {"[theme]\nbar = 256\n", "bar: expected -1..255"},
	    {"[theme]\nbar = \"#12345\"\n", "bar: expected -1..255"},
	    {"[theme]\nglow = 1\n", "glow: unknown theme color"},
	    {"[colours]\n", "colours: unknown configuration table"},
	    {"[keybindings\n", path},
	};

	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		player_gpd_config c;
		char error[512] = "";
		bool ok = load(cases[i].text, &c, error, sizeof(error));
		CHECK(!ok);
		CHECK(strstr(error, cases[i].message) != NULL);
		if (ok || !strstr(error, cases[i].message))
			fprintf(stderr, "  case %zu: %s\n", i, error);
	}
}

static void test_dump_is_valid(void)
{
	player_gpd_config c, defaults;
	char error[512] = "";
	FILE *f = fopen(path, "w");

	CHECK(f != NULL);
	if (!f)
		return;
	player_gpd_config_dump(f);
	fclose(f);
	CHECK(player_gpd_config_load(&c, error, sizeof(error)));
	player_gpd_config_default(&defaults);
	CHECK(memcmp(c.bindings, defaults.bindings, sizeof(c.bindings)) == 0);
	CHECK(memcmp(&c.palette, &defaults.palette, sizeof(c.palette)) == 0);
}

static void test_remote(void)
{
	static const struct {
		const char *text, *message;
	} cases[] = {
	    {"[remote]\nenabled = 1\n", "enabled: expected true or false"},
	    {"[remote]\neject = \"pause\"\n", "eject: unknown button"},
	    {"[remote]\nplay = true\n",
	     "play: expected an action name or \"\""},
	    {"[remote]\nplay = \"fly\"\n",
	     "play: expected a playback action or \"\""},
	    {"[remote]\nplay = \"quit\"\n",
	     "play: expected a playback action or \"\""},
	    {"[remote]\nnext = \"open\"\n",
	     "next: expected a playback action or \"\""},
	    {"remote = 1\n", "remote: expected a table"},
	};
	static const char *const names[PLAYER_GPD_BUTTON_COUNT] = {
	    "play",   "pause",	 "stop",      "next",	     "previous",
	    "rewind", "forward", "volume_up", "volume_down", "mute"};
	player_gpd_config c;
	char error[512] = "";

	/* The defaults: followed, play and pause being the same switch. */
	player_gpd_config_default(&c);
	CHECK(c.remote.enabled);
	CHECK(c.remote.buttons[PLAYER_GPD_BUTTON_PLAY] == PLAYER_GPD_ACT_PAUSE);
	CHECK(c.remote.buttons[PLAYER_GPD_BUTTON_PAUSE] ==
	      PLAYER_GPD_ACT_PAUSE);
	CHECK(c.remote.buttons[PLAYER_GPD_BUTTON_STOP] == PLAYER_GPD_ACT_PAUSE);
	CHECK(c.remote.buttons[PLAYER_GPD_BUTTON_NEXT] == PLAYER_GPD_ACT_NEXT);
	CHECK(c.remote.buttons[PLAYER_GPD_BUTTON_PREVIOUS] ==
	      PLAYER_GPD_ACT_PREVIOUS);
	CHECK(c.remote.buttons[PLAYER_GPD_BUTTON_REWIND] ==
	      PLAYER_GPD_ACT_SEEK_BACK_LONG);
	CHECK(c.remote.buttons[PLAYER_GPD_BUTTON_FORWARD] ==
	      PLAYER_GPD_ACT_SEEK_FORWARD_LONG);
	CHECK(c.remote.buttons[PLAYER_GPD_BUTTON_VOLUME_UP] ==
	      PLAYER_GPD_ACT_VOLUME_UP);
	CHECK(c.remote.buttons[PLAYER_GPD_BUTTON_VOLUME_DOWN] ==
	      PLAYER_GPD_ACT_VOLUME_DOWN);
	CHECK(c.remote.buttons[PLAYER_GPD_BUTTON_MUTE] == PLAYER_GPD_ACT_MUTE);

	/* The names of the buttons, both ways. */
	for (int i = 0; i < PLAYER_GPD_BUTTON_COUNT; i++) {
		CHECK(
		    strcmp(player_gpd_config_button_name((player_gpd_button)i),
			   names[i]) == 0);
		CHECK(player_gpd_config_button(names[i]) ==
		      (player_gpd_button)i);
	}
	CHECK(player_gpd_config_button("eject") == PLAYER_GPD_BUTTON_COUNT);
	CHECK(player_gpd_config_button("") == PLAYER_GPD_BUTTON_COUNT);
	CHECK(player_gpd_config_button_name(PLAYER_GPD_BUTTON_COUNT)[0] ==
	      '\0');

	/* A button gets another action, or none; the others keep theirs. */
	CHECK(load("[remote]\nplay = \"restart\"\nstop = \"\"\n"
		   "rewind = \"seek_back\"\n",
		   &c, error, sizeof(error)));
	CHECK(c.remote.enabled);
	CHECK(c.remote.buttons[PLAYER_GPD_BUTTON_PLAY] ==
	      PLAYER_GPD_ACT_RESTART);
	CHECK(c.remote.buttons[PLAYER_GPD_BUTTON_STOP] == PLAYER_GPD_ACT_COUNT);
	CHECK(c.remote.buttons[PLAYER_GPD_BUTTON_REWIND] ==
	      PLAYER_GPD_ACT_SEEK_BACK);
	CHECK(c.remote.buttons[PLAYER_GPD_BUTTON_NEXT] == PLAYER_GPD_ACT_NEXT);

	/* The buttons are turned off as a whole. */
	CHECK(load("[remote]\nenabled = false\n", &c, error, sizeof(error)));
	CHECK(!c.remote.enabled);
	CHECK(c.remote.buttons[PLAYER_GPD_BUTTON_PLAY] == PLAYER_GPD_ACT_PAUSE);
	CHECK(load("[remote]\n", &c, error, sizeof(error)));
	CHECK(c.remote.enabled);

	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		bool ok = load(cases[i].text, &c, error, sizeof(error));

		CHECK(!ok);
		CHECK(strstr(error, cases[i].message) != NULL);
		if (ok || !strstr(error, cases[i].message))
			fprintf(stderr, "  case %zu: %s\n", i, error);
	}
}

/* The dump gives back the defaults of the buttons too. */
static void test_dump_has_the_buttons(void)
{
	player_gpd_config c, defaults;
	char error[512] = "", text[4096] = "";
	FILE *f = fopen(path, "w+");
	size_t n;

	CHECK(f != NULL);
	if (!f)
		return;
	player_gpd_config_dump(f);
	CHECK(fseek(f, 0, SEEK_SET) == 0);
	n = fread(text, 1, sizeof(text) - 1, f);
	text[n] = '\0';
	fclose(f);
	CHECK(strstr(text, "\n[remote]\nenabled = true\nplay = \"pause\"\n") !=
	      NULL);
	CHECK(strstr(text, "\nmute = \"mute\"\n") != NULL);
	CHECK(player_gpd_config_load(&c, error, sizeof(error)));
	player_gpd_config_default(&defaults);
	CHECK(c.remote.enabled == defaults.remote.enabled);
	CHECK(memcmp(c.remote.buttons, defaults.remote.buttons,
		     sizeof(c.remote.buttons)) == 0);
}

int main(void)
{
	if (!mkdtemp(home))
		return 1;
	snprintf(folder, sizeof(folder), "%s/player-gpd", home);
	snprintf(path, sizeof(path), "%s/config.toml", folder);
	mkdir(folder, 0700);
	setenv("XDG_CONFIG_HOME", home, 1);
	test_key_names();
	test_defaults();
	test_missing_file();
	test_overrides();
	test_errors();
	test_dump_is_valid();
	test_remote();
	test_dump_has_the_buttons();
	unlink(path);
	rmdir(folder);
	rmdir(home);
	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}
	puts("all tests passed");
	return 0;
}
