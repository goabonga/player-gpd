/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/* One thread owns everything of SDL video: the window, the renderer and
 * the texture. Pictures arrive from the video thread into a buffer; the
 * thread uploads the last one as a YUV texture and presents it, scaled by
 * the graphics card with black bars to keep the proportions. */

#include "window.h"

#include <SDL.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define IDLE_MS                                                                \
	30 /* how long the thread sleeps without a picture before looking at   \
	      the events */

struct player_gpd_window {
	pthread_t thread;
	pthread_mutex_t lock;
	pthread_cond_t wake;
	char title[64];

	bool stop;
	bool ready;    /* the thread tried to open the window */
	char err[200]; /* why it could not, when it could not */
	atomic_bool closed;
	bool probe; /* the thread reads the middle of the window */
	bool probed;
	uint8_t centre[3];

	/* the last picture, as packed planes */
	uint8_t *buffer;
	size_t capacity;
	int width, height;
	bool fresh;
};

/* ---- finding the display of the machine ------------------------------ */

/* The first of prefix0, prefix1... that is a socket of dir: the lowest
 * number is the display of the session on the screen of the machine. */
static bool find_socket(const char *dir, const char *prefix, char *found,
			size_t size)
{
	for (int n = 0; n < 32; n++) {
		char name[64], path[512];
		struct stat st;
		snprintf(name, sizeof name, "%s%d", prefix, n);
		snprintf(path, sizeof path, "%s/%s", dir, name);
		if (strlen(name) < size && stat(path, &st) == 0 &&
		    S_ISSOCK(st.st_mode)) {
			snprintf(found, size, "%s", name);
			return true;
		}
	}
	return false;
}

/* Point the environment at the display of this machine. A session over ssh
 * has none of its own; X forwarded by ssh would show the picture on the
 * other side, so it is dropped. */
static void local_display(void)
{
	const char *want = getenv("PLAYER_GPD_DISPLAY");
	if (want && *want) {
		if (want[0] == ':')
			setenv("DISPLAY", want, 1);
		else
			setenv("WAYLAND_DISPLAY", want, 1);
	} else if (getenv("SSH_CONNECTION") || getenv("SSH_CLIENT")) {
		const char *x = getenv("DISPLAY");
		if (x && x[0] != ':')
			unsetenv("DISPLAY");
	}
	const char *x = getenv("DISPLAY"), *w = getenv("WAYLAND_DISPLAY");
	if ((x && *x) || (w && *w))
		return;
	char runtime[128], name[64];
	const char *dir = getenv("XDG_RUNTIME_DIR");
	if (!dir || !*dir) {
		snprintf(runtime, sizeof runtime, "/run/user/%u",
			 (unsigned)getuid());
		dir = runtime;
	}
	if (find_socket(dir, "wayland-", name, sizeof name)) {
		setenv("XDG_RUNTIME_DIR", dir, 0);
		setenv("WAYLAND_DISPLAY", name, 1);
	} else if (find_socket("/tmp/.X11-unix", "X", name, sizeof name)) {
		char display[80];
		snprintf(display, sizeof display, ":%s", name + 1);
		setenv("DISPLAY", display, 1);
	}
}

/* ---- the thread ------------------------------------------------------ */

static void *run(void *arg)
{
	player_gpd_window *w = arg;
	SDL_Window *window = NULL;
	SDL_Renderer *renderer = NULL;
	SDL_Texture *texture = NULL;
	int tex_w = 0, tex_h = 0;
	bool video = false;

	if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
		snprintf(w->err, sizeof w->err, "no display: %s",
			 SDL_GetError());
		goto done;
	}
	video = true;
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
	window = SDL_CreateWindow(w->title, SDL_WINDOWPOS_UNDEFINED,
				  SDL_WINDOWPOS_UNDEFINED, 1280, 720,
				  (Uint32)SDL_WINDOW_FULLSCREEN_DESKTOP |
				      (Uint32)SDL_WINDOW_SHOWN);
	if (!window) {
		snprintf(w->err, sizeof w->err, "window: %s", SDL_GetError());
		goto done;
	}
	renderer = SDL_CreateRenderer(window, -1,
				      (Uint32)SDL_RENDERER_ACCELERATED |
					  (Uint32)SDL_RENDERER_PRESENTVSYNC);
	if (!renderer)
		renderer = SDL_CreateRenderer(window, -1, 0);
	if (!renderer) {
		snprintf(w->err, sizeof w->err, "renderer: %s", SDL_GetError());
		goto done;
	}
	SDL_ShowCursor(SDL_DISABLE);
	SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
	SDL_RenderClear(renderer);
	SDL_RenderPresent(renderer);

	pthread_mutex_lock(&w->lock);
	w->ready = true;
	pthread_cond_broadcast(&w->wake);
	while (!w->stop) {
		if (!w->fresh) {
			struct timespec until;
			clock_gettime(CLOCK_REALTIME, &until);
			until.tv_nsec += IDLE_MS * 1000000L;
			if (until.tv_nsec >= 1000000000L) {
				until.tv_sec++;
				until.tv_nsec -= 1000000000L;
			}
			pthread_cond_timedwait(&w->wake, &w->lock, &until);
		}
		bool show = false;
		if (w->fresh && !w->stop) {
			if (!texture || tex_w != w->width ||
			    tex_h != w->height) {
				if (texture)
					SDL_DestroyTexture(texture);
				texture = SDL_CreateTexture(
				    renderer, SDL_PIXELFORMAT_IYUV,
				    SDL_TEXTUREACCESS_STREAMING, w->width,
				    w->height);
				tex_w = w->width;
				tex_h = w->height;
				SDL_RenderSetLogicalSize(
				    renderer, tex_w,
				    tex_h); /* keeps the proportions */
			}
			if (texture) {
				int cw = (w->width + 1) / 2,
				    ch = (w->height + 1) / 2;
				const uint8_t *y = w->buffer,
					      *u = y + (size_t)w->width *
							   (size_t)w->height,
					      *v = u + (size_t)cw * (size_t)ch;
				SDL_UpdateYUVTexture(texture, NULL, y, w->width,
						     u, cw, v, cw);
				show = true;
			}
			w->fresh = false;
		}
		pthread_mutex_unlock(&w->lock);

		SDL_Event event;
		while (SDL_PollEvent(&event)) {
			if (event.type == SDL_QUIT ||
			    (event.type == SDL_WINDOWEVENT &&
			     event.window.event == SDL_WINDOWEVENT_CLOSE) ||
			    (event.type == SDL_KEYDOWN &&
			     (event.key.keysym.sym == SDLK_ESCAPE ||
			      event.key.keysym.sym == SDLK_f ||
			      event.key.keysym.sym == SDLK_q)))
				atomic_store(&w->closed, true);
			else if (event.type == SDL_WINDOWEVENT &&
				 event.window.event == SDL_WINDOWEVENT_EXPOSED)
				show = texture != NULL;
		}
		if (show) {
			SDL_RenderClear(renderer);
			SDL_RenderCopy(renderer, texture, NULL, NULL);
			SDL_RenderPresent(renderer);
		}
		pthread_mutex_lock(&w->lock);
		if (w->probe) {
			int ow, oh;
			SDL_GetRendererOutputSize(renderer, &ow, &oh);
			SDL_Rect middle = {ow / 2, oh / 2, 1, 1};
			w->probed = texture &&
				    SDL_RenderReadPixels(renderer, &middle,
							 SDL_PIXELFORMAT_RGB24,
							 w->centre, 3) == 0;
			w->probe = false;
			pthread_cond_broadcast(&w->wake);
		}
	}
	pthread_mutex_unlock(&w->lock);

done:
	if (texture)
		SDL_DestroyTexture(texture);
	if (renderer)
		SDL_DestroyRenderer(renderer);
	if (window)
		SDL_DestroyWindow(window);
	if (video)
		SDL_QuitSubSystem(SDL_INIT_VIDEO);
	SDL_TLSCleanup(); /* what SDL keeps for this thread */
	pthread_mutex_lock(&w->lock);
	w->ready = true; /* also when it failed: open() is waiting */
	pthread_cond_broadcast(&w->wake);
	pthread_mutex_unlock(&w->lock);
	return NULL;
}

player_gpd_window *player_gpd_window_open(const char *title, char *err,
					  size_t err_size)
{
	player_gpd_window *w = calloc(1, sizeof *w);
	if (!w) {
		snprintf(err, err_size, "out of memory");
		return NULL;
	}
	snprintf(w->title, sizeof w->title, "%s", title);
	atomic_init(&w->closed, false);
	if (pthread_mutex_init(&w->lock, NULL) != 0 ||
	    pthread_cond_init(&w->wake, NULL) != 0) {
		free(w);
		snprintf(err, err_size, "cannot start a thread");
		return NULL;
	}
	local_display();
	if (pthread_create(&w->thread, NULL, run, w) != 0) {
		snprintf(err, err_size, "cannot start a thread");
		pthread_cond_destroy(&w->wake);
		pthread_mutex_destroy(&w->lock);
		free(w);
		return NULL;
	}
	pthread_mutex_lock(&w->lock);
	while (!w->ready)
		pthread_cond_wait(&w->wake, &w->lock);
	bool failed = w->err[0] != '\0';
	pthread_mutex_unlock(&w->lock);
	if (failed) {
		snprintf(err, err_size, "%s", w->err);
		pthread_join(w->thread, NULL);
		pthread_cond_destroy(&w->wake);
		pthread_mutex_destroy(&w->lock);
		free(w);
		return NULL;
	}
	return w;
}

void player_gpd_window_close(player_gpd_window *w)
{
	if (!w)
		return;
	pthread_mutex_lock(&w->lock);
	w->stop = true;
	pthread_cond_broadcast(&w->wake);
	pthread_mutex_unlock(&w->lock);
	pthread_join(w->thread, NULL);
	pthread_cond_destroy(&w->wake);
	pthread_mutex_destroy(&w->lock);
	free(w->buffer);
	free(w);
}

void player_gpd_window_sink(void *window, const player_gpd_yuv *picture)
{
	player_gpd_window *w = window;
	int cw = (picture->width + 1) / 2, ch = (picture->height + 1) / 2;
	size_t luma = (size_t)picture->width * (size_t)picture->height,
	       chroma = (size_t)cw * (size_t)ch;
	pthread_mutex_lock(&w->lock);
	if (luma + 2 * chroma > w->capacity) {
		uint8_t *grown = realloc(w->buffer, luma + 2 * chroma);
		if (!grown) {
			pthread_mutex_unlock(&w->lock);
			return;
		}
		w->buffer = grown;
		w->capacity = luma + 2 * chroma;
	}
	uint8_t *out = w->buffer;
	for (int p = 0; p < 3; p++) {
		int columns = p ? cw : picture->width,
		    rows = p ? ch : picture->height;
		for (int row = 0; row < rows; row++) {
			memcpy(out,
			       picture->plane[p] +
				   (size_t)row * (size_t)picture->pitch[p],
			       (size_t)columns);
			out += columns;
		}
	}
	w->width = picture->width;
	w->height = picture->height;
	w->fresh = true;
	pthread_cond_broadcast(&w->wake);
	pthread_mutex_unlock(&w->lock);
}

bool player_gpd_window_centre(player_gpd_window *w, uint8_t rgb[3])
{
	pthread_mutex_lock(&w->lock);
	w->probe = true;
	w->probed = false;
	while (w->probe && !w->stop)
		pthread_cond_wait(&w->wake, &w->lock);
	bool ok = w->probed;
	if (ok)
		memcpy(rgb, w->centre, 3);
	pthread_mutex_unlock(&w->lock);
	return ok;
}

bool player_gpd_window_closed(player_gpd_window *w)
{
	return atomic_load(&w->closed);
}
