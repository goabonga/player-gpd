/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "player-gpd.h"

#include <stdio.h>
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

typedef struct run {
	int status;
	player_gpd_options options;
	char out[4096], err[4096];
} run;

static void slurp(FILE *f, char *buf, size_t cap)
{
	size_t n = 0;

	if (fseek(f, 0, SEEK_SET) == 0)
		n = fread(buf, 1, cap - 1, f);
	buf[n] = '\0';
	fclose(f);
}

static run cli(int argc, const char *const *args)
{
	run r;
	char *argv[8];
	FILE *out = tmpfile(), *err = tmpfile();

	if (!out || !err) {
		perror("tmpfile");
		exit(1);
	}
	for (int i = 0; i < argc; i++)
		argv[i] = (char *)args[i];
	argv[argc] = NULL;
	r.status = player_gpd_cli(argc, argv, &r.options, out, err);
	slurp(out, r.out, sizeof(r.out));
	slurp(err, r.err, sizeof(r.err));
	return r;
}

static void test_version(void)
{
	const char *args[] = {"player-gpd", "--version"};
	run r = cli(2, args);

	CHECK(r.status == 0);
	CHECK(strcmp(r.out, PLAYER_GPD_VERSION "\n") == 0);
	CHECK(r.err[0] == '\0');
}

static void test_interface(void)
{
	const char *args[] = {"player-gpd"};
	run r = cli(1, args);

	CHECK(r.status == -1);
	CHECK(r.options.path == NULL);
	CHECK(r.out[0] == '\0');
	CHECK(r.err[0] == '\0');
}

static void test_path(void)
{
	const char *args[] = {"player-gpd", "music/song.flac"};
	const char *two[] = {"player-gpd", "a.flac", "b.flac"};
	run r = cli(2, args);

	CHECK(r.status == -1);
	CHECK(r.options.path && !strcmp(r.options.path, "music/song.flac"));
	CHECK(r.out[0] == '\0');
	CHECK(r.err[0] == '\0');
	r = cli(3, two);
	CHECK(r.status == 2);
	CHECK(strncmp(r.err, "Usage: player-gpd", 17) == 0);
}

static void test_graphics(void)
{
	const char *sixel[] = {"player-gpd", "--graphics", "sixel", "a.mkv"};
	const char *after[] = {"player-gpd", "a.mkv", "--graphics", "kitty"};
	const char *bad[] = {"player-gpd", "--graphics", "pixels"};
	const char *none[] = {"player-gpd", "--graphics"};
	const char *plain[] = {"player-gpd"};
	run r = cli(4, sixel);

	CHECK(r.status == -1);
	CHECK(r.options.graphics == PLAYER_GPD_GRAPHICS_SIXEL);
	CHECK(r.options.path && !strcmp(r.options.path, "a.mkv"));
	r = cli(4, after);
	CHECK(r.status == -1);
	CHECK(r.options.graphics == PLAYER_GPD_GRAPHICS_KITTY);
	CHECK(r.options.path && !strcmp(r.options.path, "a.mkv"));
	r = cli(1, plain);
	CHECK(r.status == -1);
	CHECK(r.options.graphics == PLAYER_GPD_GRAPHICS_AUTO);
	r = cli(3, bad);
	CHECK(r.status == 2);
	CHECK(strstr(r.err, "unknown graphics mode 'pixels'") != NULL);
	r = cli(2, none);
	CHECK(r.status == 2);
	CHECK(strncmp(r.err, "Usage: player-gpd", 17) == 0);

	/* the environment gives the default, the option has the last word */
	setenv("PLAYER_GPD_GRAPHICS", "symbols", 1);
	r = cli(1, plain);
	CHECK(r.status == -1);
	CHECK(r.options.graphics == PLAYER_GPD_GRAPHICS_SYMBOLS);
	r = cli(4, sixel);
	CHECK(r.options.graphics == PLAYER_GPD_GRAPHICS_SIXEL);
	setenv("PLAYER_GPD_GRAPHICS", "", 1);
	r = cli(1, plain);
	CHECK(r.status == -1);
	CHECK(r.options.graphics == PLAYER_GPD_GRAPHICS_AUTO);
	setenv("PLAYER_GPD_GRAPHICS", "pixels", 1);
	r = cli(1, plain);
	CHECK(r.status == 2);
	CHECK(strstr(r.err, "unknown PLAYER_GPD_GRAPHICS 'pixels'") != NULL);
	unsetenv("PLAYER_GPD_GRAPHICS");
}

static void test_audio(void)
{
	const char *alsa[] = {"player-gpd", "--audio", "alsa", "a.flac"};
	const char *both[] = {"player-gpd", "--graphics", "kitty", "--audio",
			      "sdl"};
	const char *bad[] = {"player-gpd", "--audio", "pulse"};
	const char *none[] = {"player-gpd", "--audio"};
	const char *plain[] = {"player-gpd"};
	run r = cli(4, alsa);

	CHECK(r.status == -1);
	CHECK(r.options.audio == PLAYER_GPD_AUDIO_ALSA);
	CHECK(r.options.path && !strcmp(r.options.path, "a.flac"));
	r = cli(5, both);
	CHECK(r.status == -1);
	CHECK(r.options.audio == PLAYER_GPD_AUDIO_SDL);
	CHECK(r.options.graphics == PLAYER_GPD_GRAPHICS_KITTY);
	r = cli(1, plain);
	CHECK(r.options.audio == PLAYER_GPD_AUDIO_AUTO);
	r = cli(3, bad);
	CHECK(r.status == 2);
	CHECK(strstr(r.err, "unknown audio output 'pulse'") != NULL);
	r = cli(2, none);
	CHECK(r.status == 2);
	CHECK(strncmp(r.err, "Usage: player-gpd", 17) == 0);

	/* the environment gives the default, the option has the last word */
	setenv("PLAYER_GPD_AUDIO", "sdl", 1);
	r = cli(1, plain);
	CHECK(r.status == -1);
	CHECK(r.options.audio == PLAYER_GPD_AUDIO_SDL);
	r = cli(4, alsa);
	CHECK(r.options.audio == PLAYER_GPD_AUDIO_ALSA);
	setenv("PLAYER_GPD_AUDIO", "pulse", 1);
	r = cli(1, plain);
	CHECK(r.status == 2);
	CHECK(strstr(r.err, "unknown PLAYER_GPD_AUDIO 'pulse'") != NULL);
	unsetenv("PLAYER_GPD_AUDIO");
}

static void test_no_window(void)
{
	const char *args[] = {"player-gpd", "--no-window", "a.mkv"};
	const char *plain[] = {"player-gpd", "a.mkv"};
	const char *bad[] = {"player-gpd", "--window"};
	run r = cli(3, args);

	CHECK(r.status == -1);
	CHECK(r.options.no_window);
	CHECK(r.options.path && !strcmp(r.options.path, "a.mkv"));
	r = cli(2, plain);
	CHECK(r.status == -1);
	CHECK(!r.options.no_window);
	r = cli(2, bad);
	CHECK(r.status == 2);
	CHECK(strncmp(r.err, "Usage: player-gpd", 17) == 0);
}

static void test_no_remote(void)
{
	const char *args[] = {"player-gpd", "--no-remote", "a.mkv"};
	const char *both[] = {"player-gpd", "--no-window", "--no-remote"};
	const char *plain[] = {"player-gpd", "a.mkv"};
	const char *bad[] = {"player-gpd", "--remote"};
	const char *help[] = {"player-gpd", "--help"};
	run r = cli(3, args);

	CHECK(r.status == -1);
	CHECK(r.options.no_remote && !r.options.no_window);
	CHECK(r.options.path && !strcmp(r.options.path, "a.mkv"));
	r = cli(3, both);
	CHECK(r.status == -1);
	CHECK(r.options.no_remote && r.options.no_window);
	CHECK(!r.options.path);
	r = cli(2, plain);
	CHECK(r.status == -1);
	CHECK(!r.options.no_remote);
	r = cli(2, bad);
	CHECK(r.status == 2);
	CHECK(strncmp(r.err, "Usage: player-gpd", 17) == 0);
	CHECK(strstr(r.err, "[--no-remote]") != NULL);
	r = cli(2, help);
	CHECK(r.status == 0);
	CHECK(strstr(r.out, "[--no-remote] [PATH]") != NULL);
	CHECK(strstr(r.out, "--no-remote does not follow the buttons") != NULL);
}

static void test_help(void)
{
	const char *args[] = {"player-gpd", "--help"};
	run r = cli(2, args);

	CHECK(r.status == 0);
	CHECK(strncmp(r.out,
		      "Usage: player-gpd [--graphics MODE] [--audio OUTPUT] "
		      "[--no-window]",
		      66) == 0);
	CHECK(r.err[0] == '\0');
}

static void test_dump_config(void)
{
	const char *args[] = {"player-gpd", "--dump-config"};
	run r = cli(2, args);

	CHECK(r.status == 0);
	CHECK(strncmp(r.out, "# player-gpd configuration", 26) == 0);
	CHECK(strstr(r.out, "[keybindings]\nhelp = [\"F1\", \"?\"]\n") != NULL);
	CHECK(strstr(r.out, "[theme]\n") != NULL);
	CHECK(r.err[0] == '\0');
}

static void test_check_config(void)
{
	char home[] = "/tmp/player-gpd-cli-XXXXXX", folder[256], path[320];
	const char *args[] = {"player-gpd", "--check-config"};

	if (!mkdtemp(home)) {
		CHECK(!"mkdtemp");
		return;
	}
	snprintf(folder, sizeof(folder), "%s/player-gpd", home);
	snprintf(path, sizeof(path), "%s/config.toml", folder);
	setenv("XDG_CONFIG_HOME", home, 1);
	run r = cli(2, args);
	CHECK(r.status == 0);
	CHECK(strcmp(r.out, "Configuration valid: defaults\n") == 0);

	mkdir(folder, 0700);
	FILE *f = fopen(path, "w");
	if (f) {
		fputs("[keybindings]\nquit = \"x\"\n", f);
		fclose(f);
	}
	r = cli(2, args);
	CHECK(r.status == 0);
	CHECK(strstr(r.out, path) != NULL);

	f = fopen(path, "w");
	if (f) {
		fputs("[colours]\n", f);
		fclose(f);
	}
	r = cli(2, args);
	CHECK(r.status == 1);
	CHECK(strncmp(r.err, "player-gpd: ", 12) == 0);
	CHECK(strstr(r.err, "unknown configuration table") != NULL);
	unlink(path);
	rmdir(folder);
	rmdir(home);
	unsetenv("XDG_CONFIG_HOME");
}

static void test_invalid_arguments(void)
{
	const char *unknown[] = {"player-gpd", "--unknown"};
	const char *extra[] = {"player-gpd", "--version", "extra"};
	run r = cli(2, unknown);

	CHECK(r.status == 2);
	CHECK(strncmp(r.err, "Usage: player-gpd", 17) == 0);
	CHECK(r.out[0] == '\0');
	r = cli(3, extra);
	CHECK(r.status == 2);
	CHECK(strncmp(r.err, "Usage: player-gpd", 17) == 0);
}

int main(void)
{
	test_version();
	test_interface();
	test_path();
	test_graphics();
	test_audio();
	test_no_window();
	test_no_remote();
	test_help();
	test_dump_config();
	test_check_config();
	test_invalid_arguments();
	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}
	puts("all tests passed");
	return 0;
}
