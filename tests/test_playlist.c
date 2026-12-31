/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/* Loading, ordering and moving through a playlist. */

#include "check.h"
#include "playlist.h"

#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

static char root[64];

static const char *const folders[] = {"CD2", "CD1", ".hidden-dir", "empty"};
static const char *const files[] = {
    "b-track.MP3", "A-track.flac", "notes.txt",	   "clip.mkv",
    ".secret.mp3", "CD1/one.ogg",  "CD2/two.opus", ".hidden-dir/skip.mp3",
};

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static void make_fixture(void)
{
	char path[160];

	snprintf(root, sizeof(root), "/tmp/player-gpd-playlist-XXXXXX");
	if (!mkdtemp(root))
		abort();
	for (size_t i = 0; i < COUNT(folders); i++) {
		snprintf(path, sizeof(path), "%s/%s", root, folders[i]);
		if (mkdir(path, 0755) != 0)
			abort();
	}
	for (size_t i = 0; i < COUNT(files); i++) {
		snprintf(path, sizeof(path), "%s/%s", root, files[i]);
		FILE *f = fopen(path, "w");
		if (!f)
			abort();
		fclose(f);
	}
}

static void remove_fixture(void)
{
	char path[160];

	for (size_t i = 0; i < COUNT(files); i++) {
		snprintf(path, sizeof(path), "%s/%s", root, files[i]);
		remove(path);
	}
	for (size_t i = 0; i < COUNT(folders); i++) {
		snprintf(path, sizeof(path), "%s/%s", root, folders[i]);
		rmdir(path);
	}
	rmdir(root);
}

static const char *tail(const player_gpd_playlist *p, size_t i)
{
	const char *path = player_gpd_playlist_path(p, i);

	return path ? player_gpd_playlist_basename(path) : "(none)";
}

static void test_is_media(void)
{
	CHECK(player_gpd_playlist_is_media("song.mp3"));
	CHECK(player_gpd_playlist_is_media("/a/b/Song.FLAC"));
	CHECK(player_gpd_playlist_is_media("movie.mkv"));
	CHECK(!player_gpd_playlist_is_media("notes.txt"));
	CHECK(!player_gpd_playlist_is_media("mp3"));
	CHECK(!player_gpd_playlist_is_media("dir.mp3/readme"));
	CHECK(!player_gpd_playlist_is_media("trailing."));
}

static void test_basename(void)
{
	CHECK_STR(player_gpd_playlist_basename("/a/b/c.mp3"), "c.mp3");
	CHECK_STR(player_gpd_playlist_basename("c.mp3"), "c.mp3");
}

static void test_load_dir(void)
{
	player_gpd_playlist p;

	player_gpd_playlist_init(&p);
	CHECK(player_gpd_playlist_load_dir(&p, root));
	/* names sorted case-insensitively, folders expanded in place, no
	 * hidden entry and no file of another kind */
	CHECK(p.count == 5);
	CHECK_STR(tail(&p, 0), "A-track.flac");
	CHECK_STR(tail(&p, 1), "b-track.MP3");
	CHECK_STR(tail(&p, 2), "one.ogg");
	CHECK_STR(tail(&p, 3), "two.opus");
	CHECK_STR(tail(&p, 4), "clip.mkv");
	CHECK(p.current == 0);
	player_gpd_playlist_free(&p);
}

static void test_load_errors(void)
{
	player_gpd_playlist p;
	char empty[96];

	player_gpd_playlist_init(&p);
	CHECK(!player_gpd_playlist_load_dir(&p, "/does/not/exist"));
	snprintf(empty, sizeof(empty), "%s/empty", root);
	CHECK(player_gpd_playlist_load_dir(&p, root));
	/* an empty folder is not an error */
	CHECK(player_gpd_playlist_load_dir(&p, empty));
	CHECK(p.count == 0);
	player_gpd_playlist_free(&p);
}

static void test_single_file(void)
{
	player_gpd_playlist p;

	player_gpd_playlist_init(&p);
	CHECK(player_gpd_playlist_load_file(&p, "/tmp/whatever.bin"));
	CHECK(p.count == 1);
	CHECK_STR(player_gpd_playlist_path(&p, 0), "/tmp/whatever.bin");
	CHECK(player_gpd_playlist_path(&p, 1) == NULL);
	CHECK(!player_gpd_playlist_next(&p));
	CHECK(!player_gpd_playlist_prev(&p));
	player_gpd_playlist_free(&p);
}

static void test_moves(void)
{
	player_gpd_playlist p;

	player_gpd_playlist_init(&p);
	CHECK(!player_gpd_playlist_next(&p)); /* empty */
	CHECK(!player_gpd_playlist_prev(&p));
	CHECK(!player_gpd_playlist_select(&p, 0));
	for (int i = 0; i < 40; i++) { /* grows past the first allocation */
		char name[32];

		snprintf(name, sizeof(name), "t%02d.mp3", i);
		CHECK(player_gpd_playlist_add(&p, name));
	}
	CHECK(p.count == 40);
	CHECK(!player_gpd_playlist_prev(&p));
	CHECK(player_gpd_playlist_next(&p) && p.current == 1);
	CHECK(player_gpd_playlist_select(&p, 39) && p.current == 39);
	CHECK(!player_gpd_playlist_next(&p) && p.current == 39);
	CHECK(!player_gpd_playlist_select(&p, 40) && p.current == 39);
	CHECK(player_gpd_playlist_prev(&p) && p.current == 38);
	player_gpd_playlist_clear(&p);
	CHECK(p.count == 0 && p.current == 0);
	player_gpd_playlist_free(&p);
}

int main(void)
{
	make_fixture();
	RUN(test_is_media);
	RUN(test_basename);
	RUN(test_load_dir);
	RUN(test_load_errors);
	RUN(test_single_file);
	RUN(test_moves);
	remove_fixture();
	return CHECK_DONE();
}
