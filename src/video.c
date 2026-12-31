/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "video.h"
#include "source.h"

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/log.h>
#include <libswscale/swscale.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define LATE_SECONDS 0.1   /* a frame later than this is dropped */
#define POLL_SECONDS 0.005 /* sleep granularity while waiting */
#define FRAME_SECONDS 0.04 /* guess for a frame that has no duration */
#define VIEW_WHOLE 100	   /* percent: the whole picture */
#define VIEW_SPAN 10000	   /* the centre of the view goes from 0 to this */

struct player_gpd_video {
	pthread_t thread;
	pthread_mutex_t lock;
	player_gpd_video_clock clock;
	void *clock_arg;

	AVFormatContext *format;
	AVCodecContext *codec;
	AVPacket *packet;
	AVFrame *frame;
	AVFrame *last; /* the frame on screen, scaled again for a new area */
	struct SwsContext *sws;
	int stream;
	double time_base;
	double next_pts; /* pts guess for frames without one */

	atomic_bool stop;
	atomic_bool seek_flag;
	_Atomic double seek_to;
	atomic_int area_w, area_h;
	pthread_mutex_t sink_lock; /* guards sink and the conversion below */
	player_gpd_video_sink sink;
	void *sink_arg;
	atomic_bool sink_dirty; /* send the picture on screen to the sink */
	AVFrame *yuv; /* the picture converted to 4:2:0 for the sink */
	struct SwsContext *yuv_sws;
	atomic_int view_zoom;	   /* percent, 100 shows the whole picture */
	atomic_int view_x, view_y; /* centre of the part shown, of VIEW_SPAN */

	/* thread-owned: size and view of the published picture */
	int out_w, out_h;
	int out_zoom, out_x, out_y;
	uint8_t *work;
	size_t work_cap;

	/* published, guarded by lock */
	uint8_t *shared;
	size_t shared_cap;
	int shared_w, shared_h;
	bool has_frame;
	unsigned long serial; /* counts the published pictures */
};

static void nap(double seconds)
{
	struct timespec ts = {0, 0};

	if (seconds <= 0)
		return;
	ts.tv_sec = (time_t)seconds;
	ts.tv_nsec = (long)((seconds - (double)ts.tv_sec) * 1e9);
	nanosleep(&ts, NULL);
}

/* The size a w x h picture takes inside the area; false without an area. */
static bool fit(const player_gpd_video *v, int src_w, int src_h, int *out_w,
		int *out_h)
{
	int aw = atomic_load(&v->area_w), ah = atomic_load(&v->area_h);

	if (aw < 2 || ah < 2 || src_w < 1 || src_h < 1)
		return false;
	double scale = (double)aw / src_w;
	if ((double)ah / src_h < scale)
		scale = (double)ah / src_h;
	int w = (int)(src_w * scale), h = (int)(src_h * scale);
	h -= h % 2; /* two pixels per terminal row */
	*out_w = w < 1 ? 1 : w;
	*out_h = h < 2 ? 2 : h;
	return true;
}

static int even(int n)
{
	return n - n % 2;
}

static int clamp(int n, int low, int high)
{
	return n < low ? low : n > high ? high : n;
}

/* A part of a picture, and the view that chose it. */
typedef struct {
	int x, y, w, h;
	int zoom, cx, cy;
} part;

/* The part of a w x h picture the view shows: even numbers, so that
 * subsampled colour planes are cut on a sample. */
static part crop_rect(const player_gpd_video *v, int w, int h)
{
	part p;

	p.zoom = atomic_load(&v->view_zoom);
	p.cx = atomic_load(&v->view_x);
	p.cy = atomic_load(&v->view_y);
	p.w = even((int)((long)w * VIEW_WHOLE / p.zoom));
	p.h = even((int)((long)h * VIEW_WHOLE / p.zoom));
	if (p.w < 2 || p.h < 2) {
		p.w = w;
		p.h = h;
	}
	p.x = even(
	    clamp((int)((long)w * p.cx / VIEW_SPAN) - p.w / 2, 0, w - p.w));
	p.y = even(
	    clamp((int)((long)h * p.cy / VIEW_SPAN) - p.h / 2, 0, h - p.h));
	return p;
}

/* A reference to the part p of frame, or NULL. */
static AVFrame *cut(const AVFrame *frame, part p)
{
	AVFrame *cropped = av_frame_clone(frame);

	if (!cropped)
		return NULL;
	cropped->crop_left = (size_t)p.x;
	cropped->crop_top = (size_t)p.y;
	cropped->crop_right = (size_t)(frame->width - p.x - p.w);
	cropped->crop_bottom = (size_t)(frame->height - p.y - p.h);
	if (av_frame_apply_cropping(cropped, AV_FRAME_CROP_UNALIGNED) < 0)
		av_frame_free(&cropped);
	return cropped;
}

/* Grows a buffer to bytes bytes; false when out of memory. */
static bool reserve(uint8_t **buffer, size_t *cap, size_t bytes)
{
	if (bytes > *cap) {
		uint8_t *grown = realloc(*buffer, bytes);

		if (!grown)
			return false;
		*buffer = grown;
		*cap = bytes;
	}
	return true;
}

/* Scales a frame, already cut to the view p, to w x h and publishes it. */
static void publish_part(player_gpd_video *v, const AVFrame *frame, part p,
			 int w, int h)
{
	v->sws = sws_getCachedContext(v->sws, frame->width, frame->height,
				      (enum AVPixelFormat)frame->format, w, h,
				      AV_PIX_FMT_RGB24, SWS_BILINEAR, NULL,
				      NULL, NULL);
	size_t bytes = (size_t)w * (size_t)h * 3;
	if (!v->sws || !reserve(&v->work, &v->work_cap, bytes))
		return;
	uint8_t *dst[1] = {v->work};
	int stride[1] = {w * 3};
	sws_scale(v->sws, (const uint8_t *const *)frame->data, frame->linesize,
		  0, frame->height, dst, stride);
	pthread_mutex_lock(&v->lock);
	if (reserve(&v->shared, &v->shared_cap, bytes)) {
		memcpy(v->shared, v->work, bytes);
		v->shared_w = w;
		v->shared_h = h;
		v->has_frame = true;
		v->serial++;
		v->out_w = w;
		v->out_h = h;
		v->out_zoom = p.zoom;
		v->out_x = p.cx;
		v->out_y = p.cy;
	}
	pthread_mutex_unlock(&v->lock);
}

/* Scales the part of frame the view shows to the area and publishes it. */
static void publish(player_gpd_video *v, const AVFrame *frame)
{
	part p = crop_rect(v, frame->width, frame->height);
	int w, h;

	if (!fit(v, p.w, p.h, &w, &h))
		return;
	if (p.w == frame->width && p.h == frame->height) {
		publish_part(v, frame, p, w, h);
		return;
	}
	AVFrame *cropped = cut(frame, p);
	if (cropped)
		publish_part(v, cropped, p, w, h);
	av_frame_free(&cropped);
}

/* The frame as 4:2:0 planes: itself, or its conversion, or NULL. Called
 * with the sink lock held. */
static const AVFrame *as_yuv(player_gpd_video *v, const AVFrame *frame)
{
	if (frame->format == AV_PIX_FMT_YUV420P)
		return frame;
	if (!v->yuv || v->yuv->width != frame->width ||
	    v->yuv->height != frame->height) {
		av_frame_free(&v->yuv);
		v->yuv = av_frame_alloc();
		if (v->yuv) {
			v->yuv->format = AV_PIX_FMT_YUV420P;
			v->yuv->width = frame->width;
			v->yuv->height = frame->height;
			if (av_frame_get_buffer(v->yuv, 0) < 0)
				av_frame_free(&v->yuv);
		}
	}
	v->yuv_sws = sws_getCachedContext(
	    v->yuv_sws, frame->width, frame->height,
	    (enum AVPixelFormat)frame->format, frame->width, frame->height,
	    AV_PIX_FMT_YUV420P, SWS_BILINEAR, NULL, NULL, NULL);
	if (!v->yuv || !v->yuv_sws || av_frame_make_writable(v->yuv) < 0)
		return NULL;
	sws_scale(v->yuv_sws, (const uint8_t *const *)frame->data,
		  frame->linesize, 0, frame->height, v->yuv->data,
		  v->yuv->linesize);
	return v->yuv;
}

/* Gives the sink the picture at the size of the file. */
static void emit(player_gpd_video *v, const AVFrame *frame)
{
	pthread_mutex_lock(&v->sink_lock);
	const AVFrame *src = v->sink ? as_yuv(v, frame) : NULL;
	if (src) {
		player_gpd_yuv picture = {
		    src->width,
		    src->height,
		    {src->data[0], src->data[1], src->data[2]},
		    {src->linesize[0], src->linesize[1], src->linesize[2]}};

		v->sink(v->sink_arg, &picture);
	}
	pthread_mutex_unlock(&v->sink_lock);
}

/* Scales the picture on screen again when the area or the view changed. */
static void refit(player_gpd_video *v)
{
	int w, h;

	if (!v->last->data[0])
		return;
	if (atomic_exchange(&v->sink_dirty, false))
		emit(v, v->last);
	part p = crop_rect(v, v->last->width, v->last->height);
	if (!fit(v, p.w, p.h, &w, &h))
		return;
	if (w != v->out_w || h != v->out_h || p.zoom != v->out_zoom ||
	    p.cx != v->out_x || p.cy != v->out_y)
		publish(v, v->last);
}

/* Shows frame when the clock reaches its time. False when a seek or the end
 * of the thread interrupted the wait. */
static bool present(player_gpd_video *v, AVFrame *frame)
{
	double pts = v->next_pts;

	if (frame->best_effort_timestamp != AV_NOPTS_VALUE)
		pts = (double)frame->best_effort_timestamp * v->time_base;
	v->next_pts =
	    pts + (frame->duration > 0 ? (double)frame->duration * v->time_base
				       : FRAME_SECONDS);
	for (;;) {
		if (atomic_load(&v->stop) || atomic_load(&v->seek_flag))
			return false;
		double now = v->clock(v->clock_arg);
		if (pts < now - LATE_SECONDS)
			return true; /* late: drop it to catch up */
		if (pts <= now + POLL_SECONDS) {
			av_frame_unref(v->last);
			av_frame_ref(v->last, frame);
			publish(v, frame);
			emit(v, frame);
			return true;
		}
		refit(v);
		nap(pts - now < POLL_SECONDS ? pts - now : POLL_SECONDS);
	}
}

static void do_seek(player_gpd_video *v)
{
	double seconds = atomic_load(&v->seek_to);
	const AVStream *s = v->format->streams[v->stream];
	int64_t ts = (int64_t)(seconds / v->time_base);

	atomic_store(&v->seek_flag, false);
	if (s->start_time != AV_NOPTS_VALUE)
		ts += s->start_time;
	if (av_seek_frame(v->format, v->stream, ts, AVSEEK_FLAG_BACKWARD) >= 0)
		avcodec_flush_buffers(v->codec);
	v->next_pts = seconds;
}

/* Decodes and presents everything the decoder holds; false when
 * interrupted. */
static bool drain_frames(player_gpd_video *v)
{
	while (avcodec_receive_frame(v->codec, v->frame) == 0) {
		bool ok = present(v, v->frame);

		av_frame_unref(v->frame);
		if (!ok)
			return false;
	}
	return true;
}

/* The end of the file: flushes the decoder, then waits for a seek. */
static void finish(player_gpd_video *v)
{
	avcodec_send_packet(v->codec, NULL);
	if (!drain_frames(v))
		return;
	while (!atomic_load(&v->stop) && !atomic_load(&v->seek_flag)) {
		refit(v);
		nap(POLL_SECONDS * 4);
	}
}

static void *run(void *arg)
{
	player_gpd_video *v = arg;

	while (!atomic_load(&v->stop)) {
		if (atomic_load(&v->seek_flag)) {
			do_seek(v);
			continue;
		}
		if (av_read_frame(v->format, v->packet) < 0) {
			finish(v);
			continue;
		}
		bool ours = v->packet->stream_index == v->stream;
		if (ours)
			avcodec_send_packet(v->codec, v->packet);
		av_packet_unref(v->packet);
		if (ours)
			drain_frames(v);
	}
	return NULL;
}

/* Frees what open allocated, the thread being stopped or never started. */
static void release(player_gpd_video *v)
{
	sws_freeContext(v->sws);
	sws_freeContext(v->yuv_sws);
	av_frame_free(&v->yuv);
	av_frame_free(&v->last);
	av_frame_free(&v->frame);
	av_packet_free(&v->packet);
	avcodec_free_context(&v->codec);
	avformat_close_input(&v->format);
	free(v->work);
	free(v->shared);
	free(v);
}

void player_gpd_video_close(player_gpd_video *v)
{
	if (!v)
		return;
	atomic_store(&v->stop, true);
	pthread_join(v->thread, NULL);
	pthread_mutex_destroy(&v->lock);
	pthread_mutex_destroy(&v->sink_lock);
	release(v);
}

/* Opens the demuxer and the codec of the picture; false without one. */
static bool open_stream(player_gpd_video *v, const char *path)
{
	const AVCodec *codec = NULL;

	if (player_gpd_source_open(&v->format, path) < 0 ||
	    avformat_find_stream_info(v->format, NULL) < 0)
		return false;
	v->stream = av_find_best_stream(v->format, AVMEDIA_TYPE_VIDEO, -1, -1,
					&codec, 0);
	if (v->stream < 0)
		return false;
	const AVStream *s = v->format->streams[v->stream];
	if ((unsigned)s->disposition & (unsigned)AV_DISPOSITION_ATTACHED_PIC)
		return false;
	v->codec = avcodec_alloc_context3(codec);
	v->packet = av_packet_alloc();
	v->frame = av_frame_alloc();
	v->last = av_frame_alloc();
	if (!v->codec || !v->packet || !v->frame || !v->last)
		return false;
	if (avcodec_parameters_to_context(v->codec, s->codecpar) < 0)
		return false;
	v->codec->thread_count = 0; /* as many as useful */
	if (avcodec_open2(v->codec, codec, NULL) < 0)
		return false;
	v->time_base = av_q2d(s->time_base);
	return true;
}

player_gpd_video *player_gpd_video_open(const char *path,
					player_gpd_video_clock clock, void *arg)
{
	av_log_set_level(AV_LOG_QUIET);
	player_gpd_video *v = calloc(1, sizeof(*v));
	if (!v)
		return NULL;
	v->clock = clock;
	v->clock_arg = arg;
	atomic_init(&v->stop, false);
	atomic_init(&v->seek_flag, false);
	atomic_init(&v->seek_to, 0.0);
	atomic_init(&v->area_w, 0);
	atomic_init(&v->area_h, 0);
	atomic_init(&v->sink_dirty, false);
	atomic_init(&v->view_zoom, VIEW_WHOLE);
	atomic_init(&v->view_x, VIEW_SPAN / 2);
	atomic_init(&v->view_y, VIEW_SPAN / 2);
	v->out_zoom = VIEW_WHOLE;
	v->out_x = VIEW_SPAN / 2;
	v->out_y = VIEW_SPAN / 2;
	if (!open_stream(v, path) || pthread_mutex_init(&v->lock, NULL) != 0) {
		release(v);
		return NULL;
	}
	if (pthread_mutex_init(&v->sink_lock, NULL) != 0) {
		pthread_mutex_destroy(&v->lock);
		release(v);
		return NULL;
	}
	if (pthread_create(&v->thread, NULL, run, v) != 0) {
		pthread_mutex_destroy(&v->lock);
		pthread_mutex_destroy(&v->sink_lock);
		release(v);
		return NULL;
	}
	return v;
}

void player_gpd_video_set_area(player_gpd_video *v, int width, int height)
{
	atomic_store(&v->area_w, width);
	atomic_store(&v->area_h, height);
}

void player_gpd_video_set_sink(player_gpd_video *v, player_gpd_video_sink sink,
			       void *arg)
{
	pthread_mutex_lock(&v->sink_lock);
	v->sink = sink;
	v->sink_arg = arg;
	pthread_mutex_unlock(&v->sink_lock);
	atomic_store(&v->sink_dirty, sink != NULL);
}

void player_gpd_video_set_view(player_gpd_video *v, int zoom, int x, int y)
{
	atomic_store(&v->view_zoom, zoom < VIEW_WHOLE ? VIEW_WHOLE : zoom);
	atomic_store(&v->view_x, clamp(x, 0, VIEW_SPAN));
	atomic_store(&v->view_y, clamp(y, 0, VIEW_SPAN));
}

void player_gpd_video_seek(player_gpd_video *v, double seconds)
{
	atomic_store(&v->seek_to, seconds < 0 ? 0 : seconds);
	atomic_store(&v->seek_flag, true);
}

bool player_gpd_video_snapshot(player_gpd_video *v, uint8_t *rgb, size_t cap,
			       int *width, int *height)
{
	bool ok = false;

	pthread_mutex_lock(&v->lock);
	size_t bytes = (size_t)v->shared_w * (size_t)v->shared_h * 3;
	if (v->has_frame && bytes <= cap) {
		memcpy(rgb, v->shared, bytes);
		*width = v->shared_w;
		*height = v->shared_h;
		ok = true;
	}
	pthread_mutex_unlock(&v->lock);
	return ok;
}

unsigned long player_gpd_video_serial(player_gpd_video *v)
{
	pthread_mutex_lock(&v->lock);
	unsigned long serial = v->serial;
	pthread_mutex_unlock(&v->lock);
	return serial;
}
