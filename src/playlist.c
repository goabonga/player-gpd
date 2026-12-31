/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "playlist.h"

#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static const char *const extensions[] = {
    "mp3", "flac", "ogg", "oga",  "opus", "wav", "m4a",	 "aac",
    "wma", "aiff", "ape", "mka",  "mp4",  "mkv", "webm", "avi",
    "mov", "m4v",  "mpg", "mpeg", "flv",  "wmv", "ts",
};

/* The names of a folder being read. */
typedef struct names {
	char **items;
	size_t count, capacity;
} names;

void player_gpd_playlist_init(player_gpd_playlist *p)
{
	*p = (player_gpd_playlist){0};
}

void player_gpd_playlist_clear(player_gpd_playlist *p)
{
	for (size_t i = 0; i < p->count; i++)
		free(p->paths[i]);
	p->count = 0;
	p->current = 0;
}

void player_gpd_playlist_free(player_gpd_playlist *p)
{
	player_gpd_playlist_clear(p);
	free((void *)p->paths);
	*p = (player_gpd_playlist){0};
}

bool player_gpd_playlist_is_media(const char *path)
{
	const char *dot = strrchr(player_gpd_playlist_basename(path), '.');

	if (!dot || !dot[1])
		return false;
	for (size_t i = 0; i < sizeof(extensions) / sizeof(extensions[0]); i++)
		if (!strcasecmp(dot + 1, extensions[i]))
			return true;
	return false;
}

/* Appends a copy of text to an array that grows by doubling. */
static bool append(char ***items, size_t *count, size_t *capacity,
		   const char *text)
{
	if (*count == *capacity) {
		size_t wider = *capacity ? *capacity * 2 : 16;
		char **grown =
		    (char **)realloc((void *)*items, wider * sizeof(*grown));

		if (!grown)
			return false;
		*items = grown;
		*capacity = wider;
	}
	char *copy = strdup(text);
	if (!copy)
		return false;
	(*items)[(*count)++] = copy;
	return true;
}

bool player_gpd_playlist_add(player_gpd_playlist *p, const char *path)
{
	return append(&p->paths, &p->count, &p->capacity, path);
}

static int compare_names(const void *a, const void *b)
{
	const char *x = *(const char *const *)a, *y = *(const char *const *)b;
	int c = strcasecmp(x, y);

	return c ? c : strcmp(x, y);
}

/* The visible names of dir, sorted; false when out of memory. */
static bool read_names(DIR *d, names *n)
{
	for (struct dirent *de; (de = readdir(d));) {
		if (de->d_name[0] == '.')
			continue;
		if (!append(&n->items, &n->count, &n->capacity, de->d_name))
			return false;
	}
	if (n->count)
		qsort((void *)n->items, n->count, sizeof(*n->items),
		      compare_names);
	return true;
}

/* Adds the media files below dir. A folder that cannot be read is skipped;
 * false only means out of memory. */
static bool scan(player_gpd_playlist *p, const char *dir, int depth)
{
	DIR *d = opendir(dir);
	names n = {0};

	if (!d)
		return true;
	bool ok = read_names(d, &n);
	closedir(d);

	/* Plain name order, sub-folders expanded in place. */
	for (size_t i = 0; ok && i < n.count; i++) {
		char full[PATH_MAX];
		struct stat st;

		if (snprintf(full, sizeof(full), "%s/%s", dir, n.items[i]) >=
			(int)sizeof(full) ||
		    stat(full, &st) != 0)
			continue;
		if (S_ISDIR(st.st_mode)) {
			if (depth > 1)
				ok = scan(p, full, depth - 1);
		} else if (S_ISREG(st.st_mode) &&
			   player_gpd_playlist_is_media(full)) {
			ok = player_gpd_playlist_add(p, full);
		}
	}
	for (size_t i = 0; i < n.count; i++)
		free(n.items[i]);
	free((void *)n.items);
	return ok;
}

bool player_gpd_playlist_load_dir(player_gpd_playlist *p, const char *dir)
{
	DIR *probe = opendir(dir);

	if (!probe)
		return false;
	closedir(probe);
	player_gpd_playlist_clear(p);
	return scan(p, dir, PLAYER_GPD_PLAYLIST_DEPTH);
}

bool player_gpd_playlist_load_file(player_gpd_playlist *p, const char *path)
{
	player_gpd_playlist_clear(p);
	return player_gpd_playlist_add(p, path);
}

const char *player_gpd_playlist_path(const player_gpd_playlist *p, size_t i)
{
	return i < p->count ? p->paths[i] : NULL;
}

const char *player_gpd_playlist_basename(const char *path)
{
	const char *slash = strrchr(path, '/');

	return slash ? slash + 1 : path;
}

bool player_gpd_playlist_next(player_gpd_playlist *p)
{
	if (p->current + 1 >= p->count)
		return false;
	p->current++;
	return true;
}

bool player_gpd_playlist_prev(player_gpd_playlist *p)
{
	if (p->count == 0 || p->current == 0)
		return false;
	p->current--;
	return true;
}

bool player_gpd_playlist_select(player_gpd_playlist *p, size_t i)
{
	if (i >= p->count)
		return false;
	p->current = i;
	return true;
}
