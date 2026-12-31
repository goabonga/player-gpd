/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/*
 * envelope.h - the shape of a whole track, computed in the background.
 *
 * A second decoder reads the file in a thread and reduces it to a fixed
 * number of buckets, each holding the lowest and the highest sample found in
 * its slice of the track. The result is laid out as the interleaved samples
 * of a two-channel signal (low, high), which is what a waveform view draws:
 * the peaks of a window of buckets are the peaks of the track in that window.
 */
#ifndef PLAYER_GPD_ENVELOPE_H
#define PLAYER_GPD_ENVELOPE_H

#include <stdbool.h>
#include <stddef.h>

#define PLAYER_GPD_ENVELOPE_CHANNELS 2 /* low and high of every bucket */

typedef struct player_gpd_envelope player_gpd_envelope;

/* Starts computing the envelope of path in buckets buckets. NULL when the
 * file cannot be opened, has no known duration or memory runs out. */
player_gpd_envelope *player_gpd_envelope_start(const char *path,
					       size_t buckets);

/* Stops the thread if it still runs and frees everything. */
void player_gpd_envelope_free(player_gpd_envelope *envelope);

size_t player_gpd_envelope_buckets(const player_gpd_envelope *envelope);

/* Copies the envelope into dst (buckets * PLAYER_GPD_ENVELOPE_CHANNELS
 * floats); the buckets not computed yet are zero. Returns how many are
 * complete. */
size_t player_gpd_envelope_snapshot(player_gpd_envelope *envelope, float *dst);

/* Whether the whole file was read. */
bool player_gpd_envelope_done(player_gpd_envelope *envelope);

#endif /* PLAYER_GPD_ENVELOPE_H */
