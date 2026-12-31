/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "remote.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define RUNTIME_DIR "/run/bluetooth"
#define SOCKET_NAME "bluetooth.sock"
#define PRESSES_MAX 999999999UL
#define READS_PER_POLL 64 /* of 4 KiB: the rest waits for the next poll */

static int64_t now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

void player_gpd_remote_init(player_gpd_remote *r)
{
	memset(r, 0, sizeof(*r));
	r->fd = -1;
}

bool player_gpd_remote_default_path(char *buffer, size_t size)
{
	const char *dir = getenv("BLUETOOTH_RUNTIME_DIR");
	int n;

	if (!dir || dir[0] != '/')
		dir = RUNTIME_DIR;
	n = snprintf(buffer, size, "%s/%s", dir, SOCKET_NAME);
	return n > 0 && (size_t)n < size &&
	       (size_t)n < sizeof(((struct sockaddr_un *)0)->sun_path);
}

/* Forgets the connection, not the presses already read. */
static void disconnect(player_gpd_remote *r)
{
	if (r->fd >= 0)
		close(r->fd);
	r->fd = -1;
	r->used = 0;
	r->skipping = r->synced = r->seen = false;
	r->presses = 0;
	r->retry_at = now_ms() + PLAYER_GPD_REMOTE_RETRY_MS;
}

bool player_gpd_remote_start(player_gpd_remote *r, const char *path)
{
	player_gpd_remote_stop(r);
	if (!path[0] || strlen(path) >= sizeof(r->path))
		return false;
	memcpy(r->path, path, strlen(path) + 1);
	r->retry_at = 0;
	return true;
}

void player_gpd_remote_stop(player_gpd_remote *r)
{
	disconnect(r);
	r->path[0] = '\0';
	r->queued = 0;
}

bool player_gpd_remote_connected(const player_gpd_remote *r)
{
	return r->fd >= 0 && r->synced;
}

bool player_gpd_remote_take(player_gpd_remote *r, player_gpd_button *button)
{
	if (r->queued == 0)
		return false;
	*button = r->queue[0];
	r->queued--;
	memmove(r->queue, r->queue + 1, r->queued * sizeof(r->queue[0]));
	return true;
}

/* The "button" record: the address of the device, the name of the button
 * and the count of the presses. One that cannot be read is left out. */
static void button_record(player_gpd_remote *r, char *fields)
{
	char *name = strchr(fields, '\t'), *count, *end;
	unsigned long n;

	if (!name)
		return;
	*name++ = '\0';
	count = strchr(name, '\t');
	if (!count)
		return;
	*count++ = '\0';
	if (count[0] < '0' || count[0] > '9')
		return;
	errno = 0;
	n = strtoul(count, &end, 10);
	if (errno != 0 || *end != '\0' || n == 0 || n > PRESSES_MAX)
		return;
	r->seen = true;
	r->count = n;
	r->button = player_gpd_config_button(name);
	r->known = r->button != PLAYER_GPD_BUTTON_COUNT;
}

/* The snapshot is whole: a count that moved is a press. A snapshot without
 * a record that can be read leaves the count where it was. */
static void end_of_snapshot(player_gpd_remote *r)
{
	if (r->seen) {
		if (r->synced && r->count != r->presses && r->known &&
		    r->queued < PLAYER_GPD_REMOTE_QUEUE)
			r->queue[r->queued++] = r->button;
		r->presses = r->count;
	}
	r->synced = true;
	r->seen = r->known = false;
}

static void line(player_gpd_remote *r)
{
	if (strcmp(r->line, "end") == 0)
		end_of_snapshot(r);
	else if (strncmp(r->line, "button\t", 7) == 0)
		button_record(r, r->line + 7);
}

void player_gpd_remote_feed(player_gpd_remote *r, const char *data, size_t size)
{
	for (size_t i = 0; i < size; i++) {
		if (data[i] == '\n') {
			r->line[r->used] = '\0';
			if (!r->skipping)
				line(r);
			r->used = 0;
			r->skipping = false;
		} else if (r->used + 1 < sizeof(r->line)) {
			r->line[r->used++] = data[i];
		} else {
			r->skipping = true; /* a name: not for us */
		}
	}
}

static void try_connect(player_gpd_remote *r)
{
	struct sockaddr_un address = {.sun_family = AF_UNIX};
	int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);

	r->retry_at = now_ms() + PLAYER_GPD_REMOTE_RETRY_MS;
	if (fd < 0)
		return;
	memcpy(address.sun_path, r->path, strlen(r->path) + 1);
	/* a local socket answers at once, there or not */
	if (connect(fd, (struct sockaddr *)&address, sizeof(address)) < 0) {
		close(fd);
		return;
	}
	r->fd = fd;
}

void player_gpd_remote_poll(player_gpd_remote *r)
{
	char buffer[4096];

	if (!r->path[0])
		return;
	if (r->fd < 0) {
		if (now_ms() < r->retry_at)
			return;
		try_connect(r);
	}
	for (int i = 0; i < READS_PER_POLL && r->fd >= 0; i++) {
		ssize_t n = read(r->fd, buffer, sizeof(buffer));

		if (n < 0 && errno == EINTR)
			continue;
		if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
			return;
		if (n <= 0) {
			disconnect(r);
			return;
		}
		player_gpd_remote_feed(r, buffer, (size_t)n);
	}
}
