/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "envelope.h"

#include "decoder.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#define CHUNK ((size_t)4096) /* frames decoded at a time */
#define PUBLISH_EVERY 16     /* buckets between two publications */
#define WIDTH ((size_t)PLAYER_GPD_ENVELOPE_CHANNELS)

struct player_gpd_envelope {
	pthread_t thread;
	pthread_mutex_t lock;
	player_gpd_decoder *decoder; /* owned by the thread once started */
	size_t buckets;
	double total_frames;
	float *shared; /* published buckets, guarded by lock */
	size_t ready;  /* complete buckets in shared, guarded by lock */
	bool done;     /* guarded by lock */
	atomic_bool stop;
};

static void publish(player_gpd_envelope *e, const float *work, size_t ready,
		    bool done)
{
	pthread_mutex_lock(&e->lock);
	if (work)
		memcpy(e->shared, work, e->buckets * WIDTH * sizeof(*work));
	e->ready = ready;
	e->done = done;
	pthread_mutex_unlock(&e->lock);
}

/* Widens the buckets of work with n frames, the first being frame number
 * first of the track. Returns the bucket of the last one: the buckets below
 * it are final. */
static size_t reduce(const player_gpd_envelope *e, float *work,
		     const float *chunk, size_t n, size_t first)
{
	size_t b = 0;

	for (size_t i = 0; i < n; i++) {
		b = (size_t)((double)(first + i) * (double)e->buckets /
			     e->total_frames);
		if (b >= e->buckets)
			b = e->buckets - 1;
		float *low = &work[b * WIDTH], *high = low + 1;
		for (size_t c = 0; c < PLAYER_GPD_CHANNELS; c++) {
			float v = chunk[i * PLAYER_GPD_CHANNELS + c];

			if (v < *low)
				*low = v;
			if (v > *high)
				*high = v;
		}
	}
	return b;
}

static void *run(void *arg)
{
	player_gpd_envelope *e = arg;
	float *work = calloc(e->buckets * WIDTH, sizeof(*work));
	float *chunk = malloc(CHUNK * PLAYER_GPD_CHANNELS * sizeof(*chunk));
	size_t frame = 0, published = 0, n;

	if (!work || !chunk) {
		free(work);
		free(chunk);
		publish(e, NULL, 0, true); /* nothing to show */
		return NULL;
	}
	while (!atomic_load(&e->stop) &&
	       (n = player_gpd_decoder_read(e->decoder, chunk, CHUNK)) > 0) {
		size_t complete = reduce(e, work, chunk, n, frame);

		frame += n;
		if (complete >= published + PUBLISH_EVERY) {
			publish(e, work, complete, false);
			published = complete;
		}
	}
	if (!atomic_load(&e->stop))
		publish(e, work, e->buckets, true);
	free(work);
	free(chunk);
	return NULL;
}

player_gpd_envelope *player_gpd_envelope_start(const char *path, size_t buckets)
{
	if (buckets == 0)
		return NULL;
	player_gpd_envelope *e = calloc(1, sizeof(*e));
	if (!e)
		return NULL;
	e->buckets = buckets;
	atomic_init(&e->stop, false);
	e->decoder = player_gpd_decoder_open(path, NULL, 0);
	if (!e->decoder)
		goto fail;
	const player_gpd_media_info *info = player_gpd_decoder_info(e->decoder);
	e->total_frames = info->duration * info->sample_rate;
	e->shared = calloc(buckets * WIDTH, sizeof(*e->shared));
	if (e->total_frames < 1 || !e->shared)
		goto fail;
	if (pthread_mutex_init(&e->lock, NULL) != 0)
		goto fail;
	if (pthread_create(&e->thread, NULL, run, e) != 0) {
		pthread_mutex_destroy(&e->lock);
		goto fail;
	}
	return e;

fail:
	player_gpd_decoder_close(e->decoder);
	free(e->shared);
	free(e);
	return NULL;
}

void player_gpd_envelope_free(player_gpd_envelope *e)
{
	if (!e)
		return;
	atomic_store(&e->stop, true);
	pthread_join(e->thread, NULL);
	pthread_mutex_destroy(&e->lock);
	player_gpd_decoder_close(e->decoder);
	free(e->shared);
	free(e);
}

size_t player_gpd_envelope_buckets(const player_gpd_envelope *e)
{
	return e->buckets;
}

size_t player_gpd_envelope_snapshot(player_gpd_envelope *e, float *dst)
{
	pthread_mutex_lock(&e->lock);
	memcpy(dst, e->shared, e->buckets * WIDTH * sizeof(*dst));
	size_t ready = e->ready;
	pthread_mutex_unlock(&e->lock);
	return ready;
}

bool player_gpd_envelope_done(player_gpd_envelope *e)
{
	pthread_mutex_lock(&e->lock);
	bool done = e->done;
	pthread_mutex_unlock(&e->lock);
	return done;
}
