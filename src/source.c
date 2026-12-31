/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "source.h"

#include <ctype.h>
#include <libavformat/avformat.h>
#include <libavutil/dict.h>
#include <string.h>

#define TIMEOUT_US "10000000" /* ten seconds without a byte */

bool player_gpd_source_is_url(const char *path)
{
	/* scheme "://": a letter, then letters, digits, + - . */
	if (!path || !isalpha((unsigned char)path[0]))
		return false;
	size_t i = 1;
	while (isalnum((unsigned char)path[i]) || path[i] == '+' ||
	       path[i] == '-' || path[i] == '.')
		i++;
	return i > 1 && !strncmp(path + i, "://", 3);
}

int player_gpd_source_open(AVFormatContext **format, const char *path)
{
	AVDictionary *options = NULL;
	if (player_gpd_source_is_url(path)) {
		av_dict_set(&options, "rw_timeout", TIMEOUT_US, 0);
		av_dict_set(&options, "reconnect", "1", 0);
		av_dict_set(&options, "reconnect_streamed", "1", 0);
		av_dict_set(&options, "reconnect_delay_max", "5", 0);
	}
	int rc = avformat_open_input(format, path, NULL, &options);
	av_dict_free(&options); /* what the protocol did not use */
	return rc;
}
