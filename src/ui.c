/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "audio.h"
#include "config.h"
#include "envelope.h"
#include "help.h"
#include "open.h"
#include "picture.h"
#include "player-gpd.h"
#include "playlist.h"
#include "remote.h"
#include "render.h"
#include "source.h"
#include "video.h"
#include "window.h"

#include <ctui/frame.h>
#include <ctui/list.h>
#include <ctui/statusbar.h>
#include <ctui/tabbar.h>
#include <ctui/text.h>
#include <ctui/theme.h>
#include <ctui/waveform.h>
#include <curses.h>
#include <locale.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define BRAND_UNICODE "\xef\x81\x8b" /* a play triangle (Nerd Fonts) */
#define BRAND_ASCII "[>]"

#define BUCKETS ((size_t)8192) /* resolution of the waveform */
#define SHAPE (BUCKETS * PLAYER_GPD_ENVELOPE_CHANNELS)
#define TICK_MS 100 /* how long a key is waited for */
#define KEYS_PER_TURN 64
#define MESSAGE_SECONDS 5
#define SEEK_STEP 1.0  /* seconds of a seek key, halved by each zoom level */
#define SEEK_LONG 10.0 /* seconds of a long seek key */
#define ZOOM_MAX 6     /* the waveform zooms from 1x to 64x */
#define VOLUME_START 0.8f
#define VOLUME_STEP 0.05f
#define RESTART_AFTER 3.0 /* seconds played before previous restarts */
#define MIN_LINES 12
#define MIN_COLS 40
#define PANE_WIDTH 40
#define PANE_MIN_COLS 80 /* a narrower terminal halves the panel */
#define PAGE_ROWS 10
#define WAVE_ROWS 6	  /* the waveform under a picture */
#define VIDEO_WAVE_ZOOM 4 /* under a picture it shows 1/16 of the track */
#define VIEW_SPAN 10000	  /* the centre of the view goes from 0 to this */
#define VIEW_CENTRE (VIEW_SPAN / 2)
#define WAVE_MIN_PEAK 0.005f /* the waveform is raised by 46 dB at most */
#define WAVE_FILL 0.7f	     /* height a typical loud point reaches */

/* Magnification of the picture, in percent, from one level to the next. */
static const int view_zoom[] = {100, 125, 150, 200, 300, 400, 600, 800};
#define VIEW_ZOOM_MAX ((int)(sizeof(view_zoom) / sizeof(view_zoom[0])) - 1)

typedef struct player {
	const player_gpd_config *config;
	player_gpd_help help;
	player_gpd_open open;
	player_gpd_playlist playlist;
	player_gpd_audio *audio;
	player_gpd_envelope *envelope;
	player_gpd_video *video;    /* the picture, NULL for audio only */
	player_gpd_picture *drawer; /* turns it into terminal sequences */
	player_gpd_render *render;  /* draws it, in a thread, outside curses */
	WINDOW *input;		    /* the keys are read here, see loop() */
	player_gpd_window *window;  /* the picture on the display */
	bool covered;		    /* a dialog was over the picture */
	float shape[SHAPE];
	char message[256];
	bool message_error;
	time_t message_until;
	bool seek_pending; /* keys moved the position: seek at the next tick */
	double seek_target;
	bool pane; /* the playlist panel is shown */
	ctui_list list;
	ctui_list_item *items; /* one per track, its text owned by labels */
	char **labels;
	size_t item_count;
	float volume;	    /* the gain of the player itself, 0 to 1 */
	bool muted;	    /* silent, the volume is kept for the next unmute */
	int zoom;	    /* the waveform shows BUCKETS >> zoom buckets */
	int video_zoom;	    /* the same under a picture */
	int view_level;	    /* index in view_zoom of the magnified picture */
	int view_x, view_y; /* centre of the part of the picture shown */
	bool fullscreen;    /* the picture alone, when there is one */
	bool window_wanted; /* kept open from a video to the next */
	bool window_allowed;	  /* the command line did not refuse it */
	bool window_failed;	  /* no display: the terminal does it */
	player_gpd_remote remote; /* the buttons of the Bluetooth devices */
	bool remote_there; /* the daemon that tells about them is there */
} player;

static volatile sig_atomic_t stop_requested;

static void on_signal(int number)
{
	(void)number;
	stop_requested = 1;
}

/* ---- playback --------------------------------------------------------- */

static void say(player *p, bool error, const char *format, const char *text)
{
	snprintf(p->message, sizeof(p->message), format, text ? text : "");
	p->message_error = error;
	p->message_until = time(NULL) + MESSAGE_SECONDS;
}

static void format_time(char *out, size_t size, double seconds)
{
	long s = 0;

	if (seconds > 0) /* under 100 hours */
		s = seconds < 359999 ? (long)seconds : 359999;
	if (s >= 3600)
		snprintf(out, size, "%ld:%02ld:%02ld", s / 3600, s / 60 % 60,
			 s % 60);
	else
		snprintf(out, size, "%02ld:%02ld", s / 60, s % 60);
}

static void free_items(player *p)
{
	for (size_t i = 0; p->labels && i < p->item_count; i++)
		free(p->labels[i]);
	free((void *)p->labels);
	free(p->items);
	p->labels = NULL;
	p->items = NULL;
	p->item_count = 0;
	ctui_list_init(&p->list, NULL, 0, false);
}

/* Rebuilds the list of the panel from the playlist, marking the track
 * being played. */
static void rebuild_list(player *p)
{
	size_t keep = p->list.selected, n = p->playlist.count;

	free_items(p);
	if (n == 0)
		return;
	p->items = calloc(n, sizeof(*p->items));
	p->labels = (char **)calloc(n, sizeof(*p->labels));
	if (!p->items || !p->labels) {
		free_items(p);
		return;
	}
	for (size_t i = 0; i < n; i++) {
		const char *name = player_gpd_playlist_basename(
		    player_gpd_playlist_path(&p->playlist, i));
		size_t size = strlen(name) + 3;
		bool playing = p->audio && i == p->playlist.current;

		p->labels[i] = malloc(size);
		if (!p->labels[i]) {
			free_items(p);
			return;
		}
		snprintf(p->labels[i], size, "%s%s", playing ? "> " : "  ",
			 name);
		p->items[i].text = p->labels[i];
		p->item_count = i + 1;
	}
	ctui_list_init(&p->list, p->items, n, false);
	ctui_list_select(&p->list, keep < n ? keep : 0);
}

/* The picture lives outside curses, which must paint again every cell it
 * believes unchanged, before the picture is drawn again. */
static void repaint(player *p)
{
	clearok(curscr, TRUE);
	player_gpd_render_wipe(p->render);
}

static double audio_clock(void *arg)
{
	return player_gpd_audio_position(arg);
}

/* The picture of the video goes to the window as well, when there is one. */
static void feed_window(player *p)
{
	if (p->video && p->window)
		player_gpd_video_set_sink(p->video, player_gpd_window_sink,
					  p->window);
}

static void close_window(player *p)
{
	/* before the window it feeds goes away */
	if (p->video)
		player_gpd_video_set_sink(p->video, NULL, NULL);
	player_gpd_window_close(p->window);
	p->window = NULL;
}

/* Opens the window on the display of the machine; false when it cannot
 * be. */
static bool open_window(player *p)
{
	char error[200];

	p->window = player_gpd_window_open("player-gpd", error, sizeof(error));
	if (!p->window) {
		p->window_failed = true;
		return false;
	}
	feed_window(p);
	return true;
}

static void stop_track(player *p)
{
	bool had_picture = p->video != NULL;

	p->seek_pending = false;
	/* the thread lets go of the video, which is closed before the audio
	 * whose clock it reads */
	player_gpd_render_place(p->render, NULL, 0, 0, 0, 0, 0, 0);
	player_gpd_video_close(p->video);
	p->video = NULL;
	if (had_picture)
		repaint(p);
	player_gpd_envelope_free(p->envelope);
	p->envelope = NULL;
	player_gpd_audio_close(p->audio);
	p->audio = NULL;
}

/* Moves the sound to a second of the track, and the picture with it. */
static void seek_to(player *p, double seconds)
{
	p->seek_pending = false;
	if (!player_gpd_audio_seek(p->audio, seconds))
		return;
	if (p->video)
		player_gpd_video_seek(p->video,
				      player_gpd_audio_position(p->audio));
}

/* Moves the playback by delta seconds. Keys pile up while the screen is
 * drawn: they are added up, and the seek happens once. */
static void seek_by(player *p, double delta)
{
	if (!p->audio)
		return;
	double duration = player_gpd_audio_info(p->audio)->duration;
	double target =
	    (p->seek_pending ? p->seek_target
			     : player_gpd_audio_position(p->audio)) +
	    delta;
	if (target < 0)
		target = 0;
	if (duration > 0 && target > duration)
		target = duration;
	p->seek_target = target;
	p->seek_pending = true;
}

/* Pauses or resumes; a track that ended is played again. */
static void toggle_pause(player *p)
{
	if (!p->audio)
		return;
	if (player_gpd_audio_finished(p->audio))
		seek_to(p, 0);
	player_gpd_audio_set_paused(p->audio,
				    !player_gpd_audio_paused(p->audio));
}

/* Plays the current track of the playlist; on failure says why. */
static bool play_current(player *p)
{
	char error[200];
	const char *path;

	stop_track(p);
	path = player_gpd_playlist_path(&p->playlist, p->playlist.current);
	if (!path)
		return false;
	p->audio = player_gpd_audio_open(path, error, sizeof(error));
	if (!p->audio) {
		say(p, true, "%s", error);
		rebuild_list(p);
		return false;
	}
	player_gpd_audio_set_volume(p->audio, p->muted ? 0.0f : p->volume);
	/* the waveform reads the whole file: not worth it from the network */
	p->envelope = player_gpd_source_is_url(path)
			  ? NULL
			  : player_gpd_envelope_start(path, BUCKETS);
	player_gpd_audio_set_paused(p->audio, false);
	if (player_gpd_audio_info(p->audio)->has_video)
		p->video = player_gpd_video_open(path, audio_clock, p->audio);
	p->view_level = 0;
	p->view_x = VIEW_CENTRE;
	p->view_y = VIEW_CENTRE;
	if (p->window_wanted && p->video && !p->window)
		open_window(p);
	else if (p->window && !p->video)
		close_window(p); /* nothing to show: back with a video */
	feed_window(p);
	if (player_gpd_audio_warning(p->audio)[0])
		say(p, true, "%s", player_gpd_audio_warning(p->audio));
	rebuild_list(p);
	ctui_list_select(&p->list, p->playlist.current);
	return true;
}

/* Plays from the current track on, skipping those that cannot be opened. */
static bool play_from_current(player *p)
{
	while (!play_current(p))
		if (!player_gpd_playlist_next(&p->playlist))
			return false;
	return true;
}

static void play_index(player *p, size_t i)
{
	if (player_gpd_playlist_select(&p->playlist, i))
		play_from_current(p);
}

/* Plays a file or an address, or the media files of a folder, whose
 * playlist is shown. False, with a message, when nothing can be played. */
static bool open_path(player *p, const char *path)
{
	struct stat st;

	if (player_gpd_source_is_url(path)) {
		if (!player_gpd_playlist_load_file(&p->playlist, path)) {
			say(p, true, "%s", "out of memory");
			rebuild_list(p);
			return false;
		}
		p->pane = false;
		return play_from_current(p);
	}
	if (stat(path, &st) != 0) {
		say(p, true, "cannot open %s", path);
		return false;
	}
	if (S_ISDIR(st.st_mode)) {
		if (!player_gpd_playlist_load_dir(&p->playlist, path) ||
		    p->playlist.count == 0) {
			say(p, true, "no media file in %s", path);
			rebuild_list(p);
			return false;
		}
	} else if (!player_gpd_playlist_load_file(&p->playlist, path)) {
		say(p, true, "%s", "out of memory");
		rebuild_list(p);
		return false;
	}
	p->pane = S_ISDIR(st.st_mode);
	return play_from_current(p);
}

static void change_volume(player *p, float delta)
{
	p->muted = false; /* changing the volume is hearing it */
	p->volume += delta;
	if (p->volume < 0.0f)
		p->volume = 0.0f;
	if (p->volume > 1.0f)
		p->volume = 1.0f;
	if (p->audio)
		player_gpd_audio_set_volume(p->audio, p->volume);
}

/* How many times the waveform is magnified. */
static int clamp(int n, int low, int high)
{
	return n < low ? low : n > high ? high : n;
}

/* Sends the magnified part of the picture to the video thread, keeping the
 * part inside the picture. */
static void apply_view(player *p)
{
	int percent = view_zoom[p->view_level];
	int half = VIEW_CENTRE * 100 / percent;

	p->view_x = clamp(p->view_x, half, VIEW_SPAN - half);
	p->view_y = clamp(p->view_y, half, VIEW_SPAN - half);
	if (p->video)
		player_gpd_video_set_view(p->video, percent, p->view_x,
					  p->view_y);
}

static void zoom_view(player *p, int delta)
{
	p->view_level = clamp(p->view_level + delta, 0, VIEW_ZOOM_MAX);
	apply_view(p);
}

/* Moves the magnified part by a tenth of what it shows. */
static void pan_view(player *p, int dx, int dy)
{
	int step = VIEW_SPAN * 10 / view_zoom[p->view_level];

	p->view_x += dx * step;
	p->view_y += dy * step;
	apply_view(p);
}

static void reset_view(player *p)
{
	p->view_level = 0;
	p->view_x = VIEW_CENTRE;
	p->view_y = VIEW_CENTRE;
	apply_view(p);
}

static int zoom_factor(const player *p)
{
	return (int)(1u << (unsigned)(p->video ? p->video_zoom : p->zoom));
}

/* The waveform under a picture has a zoom of its own. */
static void change_wave_zoom(player *p, int delta)
{
	int *zoom = p->video ? &p->video_zoom : &p->zoom;

	*zoom = clamp(*zoom + delta, 0, ZOOM_MAX);
}

/* The zoom keys act on what is looked at: the picture when there is one. */
static void change_zoom(player *p, int delta)
{
	if (p->video)
		zoom_view(p, delta);
	else
		change_wave_zoom(p, delta);
}

static void toggle_mute(player *p)
{
	p->muted = !p->muted;
	if (p->audio)
		player_gpd_audio_set_volume(p->audio,
					    p->muted ? 0.0f : p->volume);
}

/* Seconds of a seek key: each zoom level of the waveform halves them,
 * but not under a picture, which is what is being followed. */
static double seek_step(const player *p)
{
	return p->video ? SEEK_STEP : SEEK_STEP / zoom_factor(p);
}

static void next_track(player *p)
{
	if (player_gpd_playlist_next(&p->playlist))
		play_from_current(p);
}

/* Like most players: a track that played for a while restarts first. */
static void previous_track(player *p)
{
	if (p->audio && player_gpd_audio_position(p->audio) > RESTART_AFTER)
		seek_to(p, 0);
	else if (player_gpd_playlist_prev(&p->playlist))
		play_from_current(p);
}

/* What time brings: a window that was closed goes away, the keys that
 * moved the position take effect, the message expires, and the track that ended
 * gives way to the next one. */
static void tick(player *p)
{
	if (p->window && player_gpd_window_closed(p->window)) {
		close_window(p);
		p->window_wanted = false;
	}
	if (p->seek_pending && p->audio)
		seek_to(p, p->seek_target);
	if (p->message[0] && time(NULL) >= p->message_until)
		p->message[0] = '\0';
	if (p->audio && player_gpd_audio_finished(p->audio) &&
	    !player_gpd_audio_paused(p->audio)) {
		if (player_gpd_playlist_next(&p->playlist))
			play_from_current(p);
		else /* stays on the last track, ended */
			player_gpd_audio_set_paused(p->audio, true);
	}
}

/* ---- drawing ---------------------------------------------------------- */

/* The brand on green and its divider into the bar. */
static void draw_brand(const char *icon)
{
	const ctui_palette *palette = ctui_theme_palette();
	char text[32];

	snprintf(text, sizeof(text), " %s ", icon);
	int x = ctui_put(0, 0, COLS, text,
			 ctui_attr_color(palette->dark, palette->green));
	ctui_put(0, x, COLS - x, ctui_theme_glyphs()->hard_right,
		 ctui_attr_color(palette->green,
				 ctui_tone_background(CTUI_TONE_BAR)));
}

static int compare_floats(const void *a, const void *b)
{
	float x = *(const float *)a, y = *(const float *)b;

	return (x > y) - (x < y);
}

/* Raises the envelope so that a typical loud point (the 95th percentile of
 * what was read so far) fills most of the height, clipping the rare peaks
 * above: a quiet track, or one with a single spike, would else be a flat
 * line. A track that is loud already is left alone. */
static void normalise(float *shape)
{
	static float level[BUCKETS];
	size_t n = 0;

	for (size_t i = 0; i < SHAPE; i += PLAYER_GPD_ENVELOPE_CHANNELS) {
		float low = shape[i] < 0 ? -shape[i] : shape[i];
		float high = shape[i + 1] < 0 ? -shape[i + 1] : shape[i + 1];
		float v = low > high ? low : high;

		if (v > 0.0f) /* buckets not read yet are 0 */
			level[n++] = v;
	}
	if (n == 0)
		return;
	qsort(level, n, sizeof(level[0]), compare_floats);
	float typical = n < 16 ? level[n - 1] : level[n * 95 / 100];
	if (typical < WAVE_MIN_PEAK)
		typical = WAVE_MIN_PEAK;
	float gain = WAVE_FILL / typical;
	if (gain <= 1.0f)
		return;
	for (size_t i = 0; i < SHAPE; i++) {
		float v = shape[i] * gain;

		shape[i] = v > 1.0f ? 1.0f : v < -1.0f ? -1.0f : v;
	}
}

/* Whether the picture has the screen for itself. */
static bool is_full(const player *p)
{
	return p->fullscreen && p->video && LINES >= MIN_LINES &&
	       COLS >= MIN_COLS;
}

/* Columns of the playlist panel, 0 when it is hidden. */
static int pane_width(const player *p)
{
	if (!p->pane || is_full(p))
		return 0;
	return COLS >= PANE_MIN_COLS ? PANE_WIDTH : COLS / 2;
}

/* The bucket of the waveform that is being played. */
static size_t play_bucket(double position, double duration)
{
	size_t bucket = 0;

	if (duration > 0 && position > 0)
		bucket = (size_t)(position / duration * (double)BUCKETS);
	return bucket < BUCKETS ? bucket : BUCKETS - 1;
}

/* The part of the envelope on screen: the whole track, or a window centred
 * on the play position when zoomed in. */
static void wave_window(const player *p, double position, double duration,
			size_t *offset, size_t *span)
{
	size_t head = play_bucket(position, duration);

	*span = BUCKETS / (size_t)zoom_factor(p);
	*offset = head > *span / 2 ? head - *span / 2 : 0;
	if (*offset > BUCKETS - *span)
		*offset = BUCKETS - *span;
}

/* Rows of the main view. Row 0 is the header and the last row the status
 * bar; the frame fills the rows between. */
typedef struct layout {
	int frame_y, frame_h;
	int title_y;	      /* title, then artist and album */
	int video_y, video_h; /* the picture, 0 rows without one */
	int video_x, video_w;
	int wave_y, wave_h;
	int progress_y; /* then the levels */
} layout;

/* With a picture the waveform shrinks to a strip under it, or goes away on
 * a short screen. */
static layout make_layout(const player *p)
{
	layout l;

	if (is_full(p)) {
		/* every row but the last, which keeps the progress */
		l = (layout){.frame_h = LINES,
			     .video_h = LINES - 1,
			     .video_w = COLS,
			     .progress_y = LINES - 1};
		return l;
	}
	l.video_x = 2;
	l.video_w = COLS - pane_width(p) - 4;
	l.frame_y = 1;
	l.frame_h = LINES - 2;
	l.title_y = l.frame_y + 1;
	l.wave_y = l.title_y + 3;
	l.progress_y = l.frame_y + l.frame_h - 3;
	l.wave_h = l.progress_y - 1 - l.wave_y;
	l.video_y = l.wave_y;
	l.video_h = 0;
	if (p->video && l.wave_h >= WAVE_ROWS + 6) {
		l.video_h = l.wave_h - WAVE_ROWS - 1;
		l.wave_y += l.video_h + 1;
		l.wave_h = WAVE_ROWS;
	} else if (p->video) {
		l.video_h = l.wave_h;
		l.wave_h = 0;
	}
	return l;
}

static void draw_progress(int y, int x, int width, double position,
			  double duration)
{
	bool unicode = ctui_theme_unicode();
	const char *full = unicode ? "\xe2\x94\x81" : "=";
	const char *empty = unicode ? "\xe2\x94\x80" : "-";
	char left[16], right[16];

	format_time(left, sizeof(left), position);
	format_time(right, sizeof(right), duration);
	int lw = (int)strlen(left), rw = (int)strlen(right);
	ctui_put(y, x, lw, left, ctui_attr(CTUI_PAIR_BODY, false));
	ctui_put(y, x + width - rw, rw, right,
		 ctui_attr(CTUI_PAIR_BODY, false));
	int bar = width - lw - rw - 2;
	if (bar < 4)
		return;
	int filled = duration > 0 ? (int)(bar * position / duration) : 0;
	if (filled > bar)
		filled = bar;
	for (int i = 0; i < bar; i++)
		ctui_put(y, x + lw + 1 + i, 1, i < filled ? full : empty,
			 i < filled ? ctui_attr(CTUI_PAIR_CURSOR, true)
				    : ctui_attr(CTUI_PAIR_MUTED, false));
}

static void draw_waveform(player *p, const layout *l, int x, int width,
			  double position, double duration)
{
	ctui_waveform wave;

	if (l->wave_h < 3 || !p->envelope)
		return;
	player_gpd_envelope_snapshot(p->envelope, p->shape);
	normalise(p->shape);
	ctui_waveform_init(&wave, p->shape, BUCKETS,
			   PLAYER_GPD_ENVELOPE_CHANNELS);
	wave.filled = true; /* a shape, not a row of thin lines */
	wave_window(p, position, duration, &wave.offset, &wave.span);
	if (duration > 0) {
		wave.show_playhead = true;
		wave.playhead = play_bucket(position, duration);
	}
	ctui_waveform_draw(&wave, l->wave_y, x, width, l->wave_h);
}

/* What the main view says while nothing plays: the keys to start with. */
static void draw_idle(const player *p, int y, int x, int width)
{
	const player_gpd_binding *b = p->config->bindings;
	char line[200];

	ctui_put(y + 1, x, width, "Nothing playing",
		 ctui_attr(CTUI_PAIR_HEADING, true));
	snprintf(line, sizeof(line), "%s  open a file or a folder",
		 b[PLAYER_GPD_ACT_OPEN].label);
	ctui_put(y + 3, x, width, line, ctui_attr(CTUI_PAIR_MUTED, false));
	snprintf(line, sizeof(line), "%s  quit", b[PLAYER_GPD_ACT_QUIT].label);
	ctui_put(y + 4, x, width, line, ctui_attr(CTUI_PAIR_MUTED, false));
}

/* The settings of the playback, under the progress line. */
static void draw_levels(const player *p, int y, int x, int width)
{
	char line[128];

	char volume[16];

	if (p->muted)
		snprintf(volume, sizeof(volume), "muted");
	else
		snprintf(volume, sizeof(volume), "%d%%",
			 (int)(p->volume * 100.0f + 0.5f));
	if (p->video) {
		int percent = view_zoom[p->view_level];

		snprintf(line, sizeof(line),
			 "volume %s   zoom x%d.%02d   wave x%d", volume,
			 percent / 100, percent % 100, zoom_factor(p));
	} else {
		snprintf(line, sizeof(line), "volume %s   zoom x%d", volume,
			 zoom_factor(p));
	}
	ctui_put(y, x, width, line, ctui_attr(CTUI_PAIR_BODY, false));
}

static void draw_main(player *p)
{
	layout l = make_layout(p);
	int width = COLS - pane_width(p), x = 2, w = width - 4;

	ctui_frame_draw(l.frame_y, 0, l.frame_h, width, !p->pane, false,
			"Now playing");
	if (!p->audio) {
		draw_idle(p, l.title_y, x, w);
		return;
	}
	const player_gpd_media_info *info = player_gpd_audio_info(p->audio);
	const char *path =
	    player_gpd_playlist_path(&p->playlist, p->playlist.current);
	char sub[600] = "";

	ctui_put(l.title_y, x, w,
		 info->title[0] ? info->title
				: player_gpd_playlist_basename(path),
		 ctui_attr(CTUI_PAIR_HEADING, true));
	if (info->artist[0] && info->album[0])
		snprintf(sub, sizeof(sub), "%s - %s", info->artist,
			 info->album);
	else
		snprintf(sub, sizeof(sub), "%s%s", info->artist, info->album);
	ctui_put(l.title_y + 1, x, w, sub, ctui_attr(CTUI_PAIR_MUTED, false));

	double position = player_gpd_audio_position(p->audio);
	draw_waveform(p, &l, x, w, position, info->duration);
	draw_progress(l.progress_y, x, w, position, info->duration);
	draw_levels(p, l.progress_y + 1, x, w);
}

static void draw_pane(player *p)
{
	layout l = make_layout(p);
	int width = pane_width(p), x = COLS - width, height = l.frame_h - 2;

	if (!width)
		return;
	ctui_frame_draw(l.frame_y, x, l.frame_h, width, true, false,
			"Playlist");
	ctui_list_scroll(&p->list, height);
	ctui_list_draw(&p->list, l.frame_y + 1, x + 1, width - 2, height);
}

static const char *state_name(player *p)
{
	if (!p->audio)
		return "stopped";
	if (player_gpd_audio_finished(p->audio))
		return "ended";
	return player_gpd_audio_paused(p->audio) ? "paused" : "playing";
}

/* Tells the drawing thread where the picture goes, and the video what to
 * prepare for it. A dialog takes the screen for itself: the picture comes
 * back whole once it is closed. */
static void place_picture(player *p)
{
	layout l = make_layout(p);
	bool covered = p->help.open || p->open.open;
	int pw, ph;

	if (p->video && covered != p->covered)
		repaint(p);
	p->covered = covered;
	if (!p->video || covered || l.video_h < 2 || l.video_w < 2 ||
	    LINES < MIN_LINES || COLS < MIN_COLS) {
		player_gpd_render_place(p->render, NULL, 0, 0, 0, 0, 0, 0);
		return;
	}
	player_gpd_picture_pixels(p->drawer, l.video_w, l.video_h, &pw, &ph);
	player_gpd_video_set_area(p->video, pw, ph);
	player_gpd_render_place(p->render, p->video, l.video_y, l.video_x,
				l.video_w, l.video_h, LINES, COLS);
}

static void draw(player *p)
{
	bool unicode = ctui_theme_unicode();
	/* The trailing space keeps the cell of the divider. */
	ctui_tabbar bar = {.brand =
			       unicode ? BRAND_UNICODE " " : BRAND_ASCII " "};
	ctui_segment left[3] = {{"player-gpd", CTUI_TONE_DARK, true},
				{state_name(p), CTUI_TONE_IDLE, false}};
	size_t count = 2;
	const ctui_segment right[] = {
	    {PLAYER_GPD_VERSION, CTUI_TONE_DARK, false}};

	if (p->message[0])
		left[count++] = (ctui_segment){
		    p->message,
		    p->message_error ? CTUI_TONE_BAD : CTUI_TONE_INFO, false};
	ctui_style_begin(&p->config->style);
	erase();
	if (is_full(p)) {
		/* nothing but the picture and its progress under it */
		draw_progress(LINES - 1, 0, COLS,
			      player_gpd_audio_position(p->audio),
			      player_gpd_audio_info(p->audio)->duration);
	} else {
		if (LINES > 0) {
			ctui_tabbar_draw(0, &bar);
			draw_brand(unicode ? BRAND_UNICODE : BRAND_ASCII);
		}
		if (LINES >= MIN_LINES && COLS >= MIN_COLS) {
			draw_main(p);
			draw_pane(p);
		} else if (LINES > 2) {
			ctui_put(1, 0, COLS, "Resize the terminal",
				 ctui_attr(CTUI_PAIR_BODY, false));
		}
		if (LINES > 1)
			ctui_statusbar_draw(LINES - 1, left, count, right, 1);
	}
	player_gpd_open_draw(&p->open);
	player_gpd_help_draw(&p->help);
	ctui_style_end();
	place_picture(p);
	/* a picture is being written: the next turn refreshes */
	if (player_gpd_render_begin_refresh(p->render)) {
		refresh();
		player_gpd_render_end_refresh(p->render);
	}
}

/* ---- input ------------------------------------------------------------ */

/* The picture lives outside curses: leaving or entering the full screen
 * repaints everything, so that nothing of the other layout stays behind. */
static void set_fullscreen(player *p, bool on)
{
	if (p->fullscreen == on)
		return;
	p->fullscreen = on;
	repaint(p);
}

/* Full screen: on the display of the machine when there is one (the
 * terminal goes on showing the picture, so it works from an ssh session),
 * else the terminal shows the picture alone. */
static void toggle_fullscreen(player *p)
{
	if (!p->video)
		return;
	if (p->window) {
		close_window(p);
		p->window_wanted = false;
		return;
	}
	if (p->window_allowed && !p->window_failed) {
		if (open_window(p)) {
			p->window_wanted = true;
			say(p, false, "%s",
			    "full screen on the display of the machine");
			return;
		}
		say(p, false, "%s",
		    "no display on this machine: full screen in the terminal");
	}
	set_fullscreen(p, !p->fullscreen);
}

static void show_open(player *p)
{
	set_fullscreen(p, false); /* the dialog needs the screen */
	if (!player_gpd_open_show(&p->open))
		say(p, true, "%s", "cannot browse files");
}

/* Moves the choice of the playlist panel. */
static void move_choice(player *p, int key)
{
	if (p->pane)
		ctui_list_key(&p->list, key, PAGE_ROWS);
}

/* A click on a track of the panel plays it; a click on the waveform seeks
 * to that point of the track, zoomed or not. */
static void click(player *p, int y, int x)
{
	layout l = make_layout(p);
	int pane = pane_width(p), left = 2, width = COLS - pane - 4;

	if (LINES < MIN_LINES || COLS < MIN_COLS || is_full(p))
		return;
	if (pane && x >= COLS - pane) {
		int hit =
		    ctui_list_hit(&p->list, l.frame_h - 2, y - l.frame_y - 1);

		if (hit >= 0 && x > COLS - pane && x < COLS - 1)
			play_index(p, (size_t)hit);
		return;
	}
	if (!p->audio || l.wave_h < 3 || y < l.wave_y ||
	    y >= l.wave_y + l.wave_h || x < left || x >= left + width)
		return;
	double duration = player_gpd_audio_info(p->audio)->duration;
	if (duration > 0) {
		size_t offset, span;

		wave_window(p, player_gpd_audio_position(p->audio), duration,
			    &offset, &span);
		double bucket =
		    (double)offset + (double)(x - left) * (double)span / width;
		seek_to(p, duration * bucket / (double)BUCKETS);
	}
}

/* The wheel over the picture zooms it; over the panel it moves the choice. */
static void wheel(player *p, int y, int x, bool up)
{
	layout l = make_layout(p);
	int pane = pane_width(p);

	if (p->video && y >= l.video_y && y < l.video_y + l.video_h &&
	    x >= l.video_x && x < l.video_x + l.video_w)
		zoom_view(p, up ? 1 : -1);
	else if (pane && x >= COLS - pane)
		move_choice(p, up ? KEY_UP : KEY_DOWN);
}

static void mouse(player *p)
{
	MEVENT event;

	/* One KEY_MOUSE can stand for several queued events. */
	while (getmouse(&event) == OK) {
		if (p->help.open) {
			player_gpd_help_mouse(&p->help, event.y, event.x,
					      event.bstate, LINES, COLS);
		} else if (p->open.open) {
			if (player_gpd_open_mouse(&p->open, event.y, event.x,
						  event.bstate, LINES, COLS))
				open_path(p, p->open.chosen);
		} else if (event.bstate & BUTTON1_PRESSED) {
			click(p, event.y, event.x);
		} else if (event.bstate & (BUTTON4_PRESSED | BUTTON5_PRESSED)) {
			wheel(p, event.y, event.x,
			      event.bstate & BUTTON4_PRESSED);
		}
	}
}

/* What the shortcuts dialog tells of the buttons of the Bluetooth devices. */
static player_gpd_help_remote remote_state(const player *p)
{
	if (!p->remote.path[0])
		return PLAYER_GPD_HELP_REMOTE_OFF;
	return p->remote_there ? PLAYER_GPD_HELP_REMOTE_FOLLOWED
			       : PLAYER_GPD_HELP_REMOTE_WAITING;
}

/* Does what an action asks; false once the user asked to quit. */
static bool act(player *p, player_gpd_action action)
{
	switch (action) {
	case PLAYER_GPD_ACT_HELP:
		player_gpd_help_set_remote(remote_state(p));
		player_gpd_help_open(&p->help);
		break;
	case PLAYER_GPD_ACT_QUIT:
		return false;
	case PLAYER_GPD_ACT_OPEN:
		show_open(p);
		break;
	case PLAYER_GPD_ACT_PAUSE:
		toggle_pause(p);
		break;
	case PLAYER_GPD_ACT_SEEK_BACK:
		seek_by(p, -seek_step(p));
		break;
	case PLAYER_GPD_ACT_SEEK_FORWARD:
		seek_by(p, seek_step(p));
		break;
	case PLAYER_GPD_ACT_RESTART:
		seek_by(p, -1e9);
		break;
	case PLAYER_GPD_ACT_SEEK_BACK_LONG:
		seek_by(p, -SEEK_LONG);
		break;
	case PLAYER_GPD_ACT_SEEK_FORWARD_LONG:
		seek_by(p, SEEK_LONG);
		break;
	case PLAYER_GPD_ACT_NEXT:
		next_track(p);
		break;
	case PLAYER_GPD_ACT_PREVIOUS:
		previous_track(p);
		break;
	case PLAYER_GPD_ACT_PLAYLIST:
		p->pane = !p->pane;
		break;
	case PLAYER_GPD_ACT_TRACK_UP:
		move_choice(p, KEY_UP);
		break;
	case PLAYER_GPD_ACT_TRACK_DOWN:
		move_choice(p, KEY_DOWN);
		break;
	case PLAYER_GPD_ACT_PAGE_UP:
		move_choice(p, KEY_PPAGE);
		break;
	case PLAYER_GPD_ACT_PAGE_DOWN:
		move_choice(p, KEY_NPAGE);
		break;
	case PLAYER_GPD_ACT_PLAY_SELECTED:
		if (p->pane && p->item_count)
			play_index(p, p->list.selected);
		break;
	case PLAYER_GPD_ACT_VOLUME_UP:
		change_volume(p, VOLUME_STEP);
		break;
	case PLAYER_GPD_ACT_VOLUME_DOWN:
		change_volume(p, -VOLUME_STEP);
		break;
	case PLAYER_GPD_ACT_MUTE:
		toggle_mute(p);
		break;
	case PLAYER_GPD_ACT_ZOOM_IN:
		change_zoom(p, 1);
		break;
	case PLAYER_GPD_ACT_ZOOM_OUT:
		change_zoom(p, -1);
		break;
	case PLAYER_GPD_ACT_WAVE_ZOOM_IN:
		change_wave_zoom(p, 1);
		break;
	case PLAYER_GPD_ACT_WAVE_ZOOM_OUT:
		change_wave_zoom(p, -1);
		break;
	case PLAYER_GPD_ACT_PAN_UP:
		pan_view(p, 0, -1);
		break;
	case PLAYER_GPD_ACT_PAN_LEFT:
		pan_view(p, -1, 0);
		break;
	case PLAYER_GPD_ACT_PAN_DOWN:
		pan_view(p, 0, 1);
		break;
	case PLAYER_GPD_ACT_PAN_RIGHT:
		pan_view(p, 1, 0);
		break;
	case PLAYER_GPD_ACT_ZOOM_RESET:
		reset_view(p);
		break;
	case PLAYER_GPD_ACT_FULLSCREEN:
		toggle_fullscreen(p);
		break;
	default:
		break;
	}
	return true;
}

/* The buttons of the Bluetooth audio devices ask for the action the
 * configuration gives them, dialog open or not: they are not keys. The
 * daemon that tells about them coming or going is said once. */
static void follow_buttons(player *p)
{
	player_gpd_button button;
	bool there;

	player_gpd_remote_poll(&p->remote);
	there = player_gpd_remote_connected(&p->remote);
	if (there != p->remote_there) {
		p->remote_there = there;
		/* not over the report of a problem */
		if (!p->message[0] || !p->message_error)
			say(p, false, "%s",
			    there ? "Bluetooth buttons: followed"
				  : "Bluetooth buttons: bluetooth-daemon is "
				    "gone");
	}
	while (player_gpd_remote_take(&p->remote, &button)) {
		player_gpd_action action = p->config->remote.buttons[button];

		if (action != PLAYER_GPD_ACT_COUNT)
			act(p, action);
	}
}

/* Applies a key; false once the user asked to quit. */
static bool handle(player *p, int key)
{
	if (key == KEY_RESIZE) {
		repaint(p);
		return true;
	}
	if (key == KEY_MOUSE) {
		mouse(p);
		return true;
	}
	if (p->help.open) {
		player_gpd_help_key(&p->help, key, LINES, COLS);
		return true;
	}
	if (p->open.open) {
		if (player_gpd_open_key(&p->open, key, LINES, COLS))
			open_path(p, p->open.chosen);
		return true;
	}
	return act(p, player_gpd_config_action(p->config, key));
}

/* Keys are read through a window of their own: reading from the screen
 * refreshes it when it changed, and that output would not wait for the
 * thread that writes the picture. This window is never drawn in, so reading
 * never writes. */
static int loop(player *p)
{
	while (!stop_requested) {
		tick(p);
		follow_buttons(p);
		draw(p);
		wtimeout(p->input, TICK_MS);
		int key = wgetch(p->input);
		/* A held key repeats faster than the screen follows: every
		 * key already waiting is handled before the next drawing. */
		for (int n = 0; key != ERR && n < KEYS_PER_TURN; n++) {
			if (!handle(p, key))
				return 0;
			wtimeout(p->input, 0);
			key = wgetch(p->input);
		}
	}
	return 0;
}

static void catch_signals(void)
{
	struct sigaction action;

	memset(&action, 0, sizeof(action));
	action.sa_handler = on_signal;
	sigemptyset(&action.sa_mask);
	sigaction(SIGINT, &action, NULL);
	sigaction(SIGTERM, &action, NULL);
	sigaction(SIGHUP, &action, NULL);
}

/* How the pictures are drawn when nothing was asked. tmux tells a client
 * that has sixel that it does, but then draws nothing, so block characters
 * it is. And when the environment only offers characters, the terminal is
 * asked whether it has sixel graphics. */
static player_gpd_graphics choose_graphics(player_gpd_graphics asked)
{
	const char *tmux = getenv("TMUX");

	if (asked != PLAYER_GPD_GRAPHICS_AUTO)
		return asked;
	if (tmux && *tmux)
		return PLAYER_GPD_GRAPHICS_SYMBOLS;
	player_gpd_picture *probe =
	    player_gpd_picture_new(PLAYER_GPD_GRAPHICS_AUTO);
	bool plain = probe && !player_gpd_picture_is_graphic(probe);

	player_gpd_picture_free(probe);
	if (plain && player_gpd_graphics_probe_sixel())
		return PLAYER_GPD_GRAPHICS_SIXEL;
	return PLAYER_GPD_GRAPHICS_AUTO;
}

int player_gpd_run(const player_gpd_options *options)
{
	static player_gpd_config config;
	static player state;
	char error[512];

	if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
		fputs("player-gpd: an interactive terminal is required\n",
		      stderr);
		return 1;
	}
	if (!player_gpd_config_load(&config, error, sizeof(error))) {
		fprintf(stderr, "player-gpd: %s\n", error);
		return 1;
	}
	player_gpd_audio_set_backend(options->audio);
	/* before curses takes the terminal, which the choice may ask */
	player_gpd_graphics graphics = choose_graphics(options->graphics);
	setlocale(LC_ALL, "");
	catch_signals();
	SCREEN *screen = newterm(NULL, stdout, stdin);
	if (!screen) {
		fputs("player-gpd: cannot initialise the terminal\n", stderr);
		return 1;
	}
	state.input = newwin(1, 1, 0, 0);
	state.drawer = player_gpd_picture_new(graphics);
	state.render =
	    state.drawer ? player_gpd_render_start(state.drawer, stdout) : NULL;
	bool ready = state.input && state.render && raw() != ERR &&
		     noecho() != ERR && keypad(state.input, true) != ERR;
	int status = 1;
	if (ready) {
		/* once, before anything is drawn: nothing left to refresh */
		wnoutrefresh(state.input);
		state.video_zoom = VIDEO_WAVE_ZOOM;
		state.window_allowed = !options->no_window;
		curs_set(0);
		set_escdelay(25);
		mouseinterval(0);
		mousemask(ALL_MOUSE_EVENTS, NULL);
		player_gpd_config_apply(&config);
		player_gpd_help_bind(&config);
		state.config = &config;
		player_gpd_playlist_init(&state.playlist);
		player_gpd_open_init(&state.open);
		ctui_list_init(&state.list, NULL, 0, false);
		state.volume = VOLUME_START;
		player_gpd_remote_init(&state.remote);
		if (config.remote.enabled && !options->no_remote &&
		    player_gpd_remote_default_path(error, sizeof(error)))
			player_gpd_remote_start(&state.remote, error);
		if (options->path)
			open_path(&state, options->path);
		status = loop(&state);
		player_gpd_remote_stop(&state.remote);
		close_window(&state);
		stop_track(&state);
		free_items(&state);
		player_gpd_open_free(&state.open);
		player_gpd_playlist_free(&state.playlist);
		player_gpd_help_bind(NULL);
	}
	player_gpd_render_stop(state.render);
	player_gpd_picture_free(state.drawer);
	endwin();
	delscreen(screen);
	if (!ready)
		fputs("player-gpd: cannot configure the terminal\n", stderr);
	return status;
}
