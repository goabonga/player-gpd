/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "render.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>

#define POLL_MS 4 /* how often the thread looks for a new picture */

typedef struct placement {
	player_gpd_video *video;
	int y, x, w, h, lines, cols;
} placement;

struct player_gpd_render {
	pthread_t thread;
	pthread_mutex_t lock; /* guards the fields below */
	pthread_cond_t wake;
	pthread_mutex_t out; /* held while writing to the terminal */
	atomic_bool yield;   /* curses waits for the terminal */
	player_gpd_picture *drawer;
	FILE *file;
	bool stop;

	placement want;
	unsigned long refreshes; /* curses refreshes done */
	unsigned long
	    ready; /* the picture may be drawn once refreshes reaches this */
	unsigned long wipes;
	unsigned long written;

	/* owned by the thread */
	placement drawn;
	bool shown;
	unsigned long drawn_serial, drawn_wipes;
	uint8_t *rgb;
	size_t rgb_cap;
};

static bool same(const placement *a, const placement *b)
{
	return a->video == b->video && a->y == b->y && a->x == b->x &&
	       a->w == b->w && a->h == b->h && a->lines == b->lines &&
	       a->cols == b->cols;
}

static void nap_cond(player_gpd_render *r)
{
	struct timespec until;
	clock_gettime(CLOCK_REALTIME, &until);
	until.tv_nsec += POLL_MS * 1000000L;
	if (until.tv_nsec >= 1000000000L) {
		until.tv_sec++;
		until.tv_nsec -= 1000000000L;
	}
	pthread_cond_timedwait(&r->wake, &r->lock, &until);
}

static void *run(void *arg)
{
	player_gpd_render *r = arg;
	pthread_mutex_lock(&r->lock);
	while (!r->stop) {
		placement want = r->want;
		bool ready = want.video && r->refreshes >= r->ready &&
			     !atomic_load(&r->yield);
		if (!want.video)
			r->shown = false; /* whatever was there is gone or will
					     be repainted */
		bool geometry = !r->shown || !same(&want, &r->drawn);
		bool wiped = r->wipes != r->drawn_wipes;
		unsigned long wipes = r->wipes;
		bool fresh = false;
		int iw = 0, ih = 0;
		if (ready &&
		    (geometry || wiped ||
		     player_gpd_video_serial(want.video) != r->drawn_serial)) {
			int pw, ph;
			player_gpd_picture_pixels(r->drawer, want.w, want.h,
						  &pw, &ph);
			size_t cap = (size_t)pw * (size_t)ph * 3;
			if (cap > r->rgb_cap) {
				uint8_t *grown = realloc(r->rgb, cap);
				if (grown) {
					r->rgb = grown;
					r->rgb_cap = cap;
				}
			}
			/* the serial before the picture: a newer one is drawn
			 * next turn */
			unsigned long serial =
			    player_gpd_video_serial(want.video);
			if (cap <= r->rgb_cap &&
			    player_gpd_video_snapshot(want.video, r->rgb,
						      r->rgb_cap, &iw, &ih)) {
				fresh = true;
				r->drawn_serial = serial;
			}
		}
		if (!fresh) {
			nap_cond(r);
			continue;
		}
		placement old = r->drawn;
		bool clear_old = r->shown && !wiped && geometry;
		pthread_mutex_unlock(&r->lock);

		pthread_mutex_lock(&r->out);
		if (clear_old)
			player_gpd_picture_clear(r->drawer, r->file, old.y,
						 old.x, old.w, old.h);
		player_gpd_picture_draw(r->drawer, r->file, r->rgb, iw, ih,
					want.y, want.x, want.w, want.h);
		fflush(r->file);
		pthread_mutex_unlock(&r->out);

		pthread_mutex_lock(&r->lock);
		r->drawn = want;
		r->drawn_wipes = wipes;
		r->shown = true;
		r->written++;
	}
	pthread_mutex_unlock(&r->lock);
	return NULL;
}

player_gpd_render *player_gpd_render_start(player_gpd_picture *drawer,
					   FILE *out)
{
	player_gpd_render *r = calloc(1, sizeof *r);
	if (!r)
		return NULL;
	r->drawer = drawer;
	r->file = out;
	atomic_init(&r->yield, false);
	if (pthread_mutex_init(&r->lock, NULL) != 0)
		goto fail;
	if (pthread_mutex_init(&r->out, NULL) != 0)
		goto fail_lock;
	if (pthread_cond_init(&r->wake, NULL) != 0)
		goto fail_out;
	if (pthread_create(&r->thread, NULL, run, r) != 0) {
		pthread_cond_destroy(&r->wake);
		goto fail_out;
	}
	return r;

fail_out:
	pthread_mutex_destroy(&r->out);
fail_lock:
	pthread_mutex_destroy(&r->lock);
fail:
	free(r);
	return NULL;
}

void player_gpd_render_stop(player_gpd_render *r)
{
	if (!r)
		return;
	pthread_mutex_lock(&r->lock);
	r->stop = true;
	pthread_cond_broadcast(&r->wake);
	pthread_mutex_unlock(&r->lock);
	pthread_join(r->thread, NULL);
	pthread_cond_destroy(&r->wake);
	pthread_mutex_destroy(&r->out);
	pthread_mutex_destroy(&r->lock);
	free(r->rgb);
	free(r);
}

void player_gpd_render_place(player_gpd_render *r, player_gpd_video *video,
			     int y, int x, int w, int h, int lines, int cols)
{
	placement want = {video, y, x, w, h, lines, cols};
	if (!video)
		want = (placement){0};
	pthread_mutex_lock(&r->lock);
	if (!same(&want, &r->want)) {
		r->want = want;
		r->ready = r->refreshes + 1;
		pthread_cond_broadcast(&r->wake);
	}
	pthread_mutex_unlock(&r->lock);
}

void player_gpd_render_wipe(player_gpd_render *r)
{
	pthread_mutex_lock(&r->lock);
	r->wipes++;
	r->ready = r->refreshes + 1;
	pthread_mutex_unlock(&r->lock);
}

bool player_gpd_render_begin_refresh(player_gpd_render *r)
{
	if (pthread_mutex_trylock(&r->out) != 0) {
		atomic_store(
		    &r->yield,
		    true); /* the thread lets go before the next picture */
		return false;
	}
	atomic_store(&r->yield, false);
	return true;
}

void player_gpd_render_end_refresh(player_gpd_render *r)
{
	pthread_mutex_lock(&r->lock);
	r->refreshes++;
	pthread_cond_broadcast(&r->wake);
	pthread_mutex_unlock(&r->lock);
	pthread_mutex_unlock(&r->out);
}

unsigned long player_gpd_render_written(player_gpd_render *r)
{
	pthread_mutex_lock(&r->lock);
	unsigned long n = r->written;
	pthread_mutex_unlock(&r->lock);
	return n;
}
