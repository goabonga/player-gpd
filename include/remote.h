/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/*
 * remote.h - the playback buttons of the Bluetooth audio devices.
 *
 * bluetooth-daemon (bluetooth-gpd) connects the headsets and the speakers
 * and tells the programs that follow its control socket which of their
 * buttons was pressed last, in the "button" record of the snapshots of its
 * state it sends as text lines:
 *
 *   button<TAB>ADDRESS<TAB>NAME<TAB>COUNT
 *   ...
 *   end
 *
 * COUNT goes up with each press, so a snapshot whose count differs from the
 * one before is a press. The first snapshot of a connection only says where
 * the count is: what was pressed before is not played back.
 *
 * Nothing blocks and nothing is written to the daemon: the socket is read
 * when player_gpd_remote_poll() is called, and connected again later when
 * the daemon is not there or went away.
 */
#ifndef PLAYER_GPD_REMOTE_H
#define PLAYER_GPD_REMOTE_H

#include "config.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PLAYER_GPD_REMOTE_QUEUE 16	/* presses kept until they are taken */
#define PLAYER_GPD_REMOTE_LINE 512	/* longer lines are skipped */
#define PLAYER_GPD_REMOTE_RETRY_MS 2000 /* between two connection attempts */

typedef struct player_gpd_remote {
	int fd;		  /* the control socket, or -1 */
	char path[108];	  /* where the daemon listens, empty when stopped */
	int64_t retry_at; /* clock of the next connection attempt */
	char line[PLAYER_GPD_REMOTE_LINE]; /* start of the line being read */
	size_t used;
	bool skipping; /* the line being read is too long */
	bool synced;   /* a whole snapshot was read on this connection */
	unsigned long presses; /* the count of the last snapshot, 0 for none */
	bool seen;	       /* the snapshot being read has a button record */
	bool known;	       /* and its button is one of ours */
	unsigned long count;
	player_gpd_button button;
	player_gpd_button queue[PLAYER_GPD_REMOTE_QUEUE]; /* oldest first */
	size_t queued;
} player_gpd_remote;

void player_gpd_remote_init(player_gpd_remote *remote);

/*
 * Where the daemon listens: bluetooth.sock in $BLUETOOTH_RUNTIME_DIR (an
 * absolute path), else in /run/bluetooth. False when it does not fit.
 */
bool player_gpd_remote_default_path(char *buffer, size_t size);

/* Follows the daemon listening on path, from the next poll on. False when
 * the path is not one of a socket. */
bool player_gpd_remote_start(player_gpd_remote *remote, const char *path);

/* Connects when it is time to, and reads what the daemon sent. */
void player_gpd_remote_poll(player_gpd_remote *remote);

/* Reads a piece of what the daemon sends; poll does it with the socket. */
void player_gpd_remote_feed(player_gpd_remote *remote, const char *data,
			    size_t size);

/* Takes the oldest press that was not taken yet; false when there is none.
 */
bool player_gpd_remote_take(player_gpd_remote *remote,
			    player_gpd_button *button);

/* True while the daemon is there and has told its state. */
bool player_gpd_remote_connected(const player_gpd_remote *remote);

/* Leaves the daemon; the presses not taken are forgotten. */
void player_gpd_remote_stop(player_gpd_remote *remote);

#endif /* PLAYER_GPD_REMOTE_H */
