/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/*
 * window.h - the picture of a video in a full screen window of the display.
 *
 * Next to the terminal, or without a terminal that can show a picture: an
 * SDL window on the screen of the machine, filled by the graphics card from
 * the pictures at their full size. The player may run in a terminal that is
 * somewhere else (ssh, tmux): the window is then opened on the display of the
 * machine it runs on, found from the environment or from the sockets of the
 * display servers, and ignoring a display forwarded by ssh.
 */
#ifndef PLAYER_GPD_WINDOW_H
#define PLAYER_GPD_WINDOW_H

#include "video.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct player_gpd_window player_gpd_window;

/* Open a full screen window on the local display. NULL, with the reason
 * in err, when there is no display or no way to use it. $PLAYER_GPD_DISPLAY
 * (":0" for X11, "wayland-0" for Wayland) names the display to use. */
player_gpd_window *player_gpd_window_open(const char *title, char *err,
					  size_t err_size);

/* Close the window and stop its thread. */
void player_gpd_window_close(player_gpd_window *window);

/* A player_gpd_video_sink: show the picture. The window is the argument. */
void player_gpd_window_sink(void *window, const player_gpd_yuv *picture);

/* The colour of the middle of the window as last presented, to check what
 * is really on screen. False when nothing is shown yet. */
bool player_gpd_window_centre(player_gpd_window *window, uint8_t rgb[3]);

/* Whether the user closed the window (the close button, Escape, f or q). */
bool player_gpd_window_closed(player_gpd_window *window);

#endif /* PLAYER_GPD_WINDOW_H */
