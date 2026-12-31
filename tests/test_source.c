/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/* Paths and addresses of media files. */

#include "check.h"
#include "source.h"
#include "wav.h"

#include <libavformat/avformat.h>
#include <stdio.h>
#include <stdlib.h>

static void test_is_url(void)
{
	CHECK(player_gpd_source_is_url("https://example.org/a.mp4"));
	CHECK(player_gpd_source_is_url("http://host:8080/dir/a.mp3?x=1"));
	CHECK(player_gpd_source_is_url("rtsp://camera/stream"));
	CHECK(player_gpd_source_is_url("hls+http://example.org/live.m3u8"));
	CHECK(!player_gpd_source_is_url("/home/me/a.mp4"));
	CHECK(!player_gpd_source_is_url("./a.mp4"));
	CHECK(!player_gpd_source_is_url("a.mp4"));
	CHECK(!player_gpd_source_is_url("dir/with://colon"));
	CHECK(!player_gpd_source_is_url("://nothing"));
	CHECK(!player_gpd_source_is_url("c:/windows"));
	CHECK(!player_gpd_source_is_url(""));
	CHECK(!player_gpd_source_is_url(NULL));
}

static double silence(size_t i, void *arg)
{
	(void)i, (void)arg;
	return 0.0;
}

static void test_open(void)
{
	char dir[64], path[96], url[128];
	snprintf(dir, sizeof dir, "/tmp/player-gpd-source-XXXXXX");
	if (!mkdtemp(dir))
		abort();
	snprintf(path, sizeof path, "%s/a.wav", dir);
	write_wav(path, 8000, 800, silence, NULL);

	AVFormatContext *format = NULL;
	CHECK(player_gpd_source_open(&format, path) >= 0);
	CHECK(format != NULL);
	avformat_close_input(&format);

	format = NULL;
	CHECK(player_gpd_source_open(&format, "/does/not/exist.wav") < 0);
	CHECK(player_gpd_source_open(&format, "nosuchscheme://host/a.wav") < 0);

	/* an address of the same file */
	snprintf(url, sizeof url, "file://%s", path);
	CHECK(player_gpd_source_is_url(url));
	CHECK(player_gpd_source_open(&format, url) >= 0);
	avformat_close_input(&format);
	remove(path);
	remove(dir);
}

int main(void)
{
	RUN(test_is_url);
	RUN(test_open);
	return CHECK_DONE();
}
