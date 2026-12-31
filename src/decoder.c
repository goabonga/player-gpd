/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "decoder.h"
#include "source.h"

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/dict.h>
#include <libavutil/error.h>
#include <libavutil/log.h>
#include <libavutil/mathematics.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct player_gpd_decoder {
	AVFormatContext *format;
	AVCodecContext *codec;
	AVPacket *packet;
	AVFrame *frame;
	SwrContext *swr;
	int stream;
	int rate;		  /* delivered sample rate */
	int swr_rate, swr_format; /* what the converter was built for */
	AVChannelLayout swr_layout;
	bool draining;	/* the demuxer is out of packets */
	bool finished;	/* the decoder is flushed */
	float *pending; /* converted frames not delivered yet */
	size_t pending_frames, pending_pos, pending_capacity;
	double drop_until; /* after a seek, earlier frames are dropped */
	double position;   /* seconds of the next frame delivered */
	player_gpd_media_info info;
};

static void fail(char *error, size_t cap, const char *what, int code)
{
	if (!error || !cap)
		return;
	if (code < 0) {
		char text[AV_ERROR_MAX_STRING_SIZE];

		av_strerror(code, text, sizeof(text));
		snprintf(error, cap, "%s: %s", what, text);
	} else {
		snprintf(error, cap, "%s", what);
	}
}

static void copy_tag(char *out, size_t size, const AVDictionary *a,
		     const AVDictionary *b, const char *key)
{
	const AVDictionaryEntry *e = av_dict_get(a, key, NULL, 0);

	if (!e || !*e->value)
		e = av_dict_get(b, key, NULL, 0);
	snprintf(out, size, "%s", e && *e->value ? e->value : "");
}

static bool is_picture_stream(const AVStream *s)
{
	return s->codecpar->codec_type == AVMEDIA_TYPE_VIDEO &&
	       !((unsigned)s->disposition &
		 (unsigned)AV_DISPOSITION_ATTACHED_PIC);
}

static bool has_picture(const AVFormatContext *format)
{
	for (unsigned i = 0; i < format->nb_streams; i++)
		if (is_picture_stream(format->streams[i]))
			return true;
	return false;
}

static void read_info(player_gpd_decoder *d)
{
	/* NULL for a file without audio, which only has its container tags */
	const AVStream *stream =
	    d->stream >= 0 ? d->format->streams[d->stream] : NULL;
	const AVDictionary *tags = stream ? stream->metadata : NULL;
	player_gpd_media_info *info = &d->info;

	info->has_audio = stream != NULL;
	info->sample_rate = d->rate;
	if (d->format->duration > 0)
		info->duration = (double)d->format->duration / AV_TIME_BASE;
	else if (stream && stream->duration > 0)
		info->duration =
		    (double)stream->duration * av_q2d(stream->time_base);
	copy_tag(info->title, sizeof(info->title), d->format->metadata, tags,
		 "title");
	copy_tag(info->artist, sizeof(info->artist), d->format->metadata, tags,
		 "artist");
	copy_tag(info->album, sizeof(info->album), d->format->metadata, tags,
		 "album");
	info->has_video = has_picture(d->format);
}

void player_gpd_decoder_close(player_gpd_decoder *d)
{
	if (!d)
		return;
	swr_free(&d->swr);
	av_channel_layout_uninit(&d->swr_layout);
	av_frame_free(&d->frame);
	av_packet_free(&d->packet);
	avcodec_free_context(&d->codec);
	avformat_close_input(&d->format);
	free(d->pending);
	free(d);
}

/* Opens the codec of the audio stream; false with a message. */
static bool open_codec(player_gpd_decoder *d, const AVCodec *codec, char *error,
		       size_t cap)
{
	d->codec = avcodec_alloc_context3(codec);
	d->packet = av_packet_alloc();
	d->frame = av_frame_alloc();
	if (!d->codec || !d->packet || !d->frame) {
		fail(error, cap, "out of memory", 0);
		return false;
	}
	int rc = avcodec_parameters_to_context(
	    d->codec, d->format->streams[d->stream]->codecpar);
	if (rc >= 0)
		rc = avcodec_open2(d->codec, codec, NULL);
	if (rc < 0) {
		fail(error, cap, "cannot open the audio codec", rc);
		return false;
	}
	d->rate = d->codec->sample_rate;
	if (d->rate <= 0) {
		fail(error, cap, "unknown sample rate", 0);
		return false;
	}
	return true;
}

player_gpd_decoder *player_gpd_decoder_open(const char *path, char *error,
					    size_t cap)
{
	/* FFmpeg logs to stderr, which would draw over a curses screen. */
	av_log_set_level(AV_LOG_QUIET);
	player_gpd_decoder *d = calloc(1, sizeof(*d));
	if (!d) {
		fail(error, cap, "out of memory", 0);
		return NULL;
	}
	const AVCodec *codec = NULL;
	int rc = player_gpd_source_open(&d->format, path);
	if (rc < 0) {
		fail(error, cap, path, rc);
		goto error;
	}
	rc = avformat_find_stream_info(d->format, NULL);
	if (rc < 0) {
		fail(error, cap, "stream info", rc);
		goto error;
	}
	d->stream = av_find_best_stream(d->format, AVMEDIA_TYPE_AUDIO, -1, -1,
					&codec, 0);
	if (d->stream < 0) {
		/* No audio: still a media file when it has a picture. */
		if (!has_picture(d->format)) {
			fail(error, cap, "no audio or video stream", 0);
			goto error;
		}
	} else if (!open_codec(d, codec, error, cap)) {
		goto error;
	}
	read_info(d);
	return d;

error:
	player_gpd_decoder_close(d);
	return NULL;
}

const player_gpd_media_info *
player_gpd_decoder_info(const player_gpd_decoder *d)
{
	return &d->info;
}

double player_gpd_decoder_position(const player_gpd_decoder *d)
{
	return d->position;
}

/* (Re)builds the converter when the frames change shape. */
static bool prepare_converter(player_gpd_decoder *d, const AVFrame *frame)
{
	if (d->swr && d->swr_rate == frame->sample_rate &&
	    d->swr_format == frame->format &&
	    !av_channel_layout_compare(&d->swr_layout, &frame->ch_layout))
		return true;
	swr_free(&d->swr);
	AVChannelLayout stereo;
	av_channel_layout_default(&stereo, PLAYER_GPD_CHANNELS);
	int rc = swr_alloc_set_opts2(
	    &d->swr, &stereo, AV_SAMPLE_FMT_FLT, d->rate, &frame->ch_layout,
	    (enum AVSampleFormat)frame->format, frame->sample_rate, 0, NULL);
	av_channel_layout_uninit(&stereo);
	/* A mono source is copied to both channels at full level, not -3 dB. */
	if (rc >= 0 && frame->ch_layout.nb_channels == 1) {
		const double both[PLAYER_GPD_CHANNELS] = {1.0, 1.0};

		swr_set_matrix(d->swr, both, 1);
	}
	if (rc < 0 || swr_init(d->swr) < 0) {
		swr_free(&d->swr);
		return false;
	}
	av_channel_layout_uninit(&d->swr_layout);
	av_channel_layout_copy(&d->swr_layout, &frame->ch_layout);
	d->swr_rate = frame->sample_rate;
	d->swr_format = frame->format;
	return true;
}

static bool reserve(player_gpd_decoder *d, size_t frames)
{
	if (frames <= d->pending_capacity)
		return true;
	float *grown =
	    realloc(d->pending, frames * PLAYER_GPD_CHANNELS * sizeof(*grown));
	if (!grown)
		return false;
	d->pending = grown;
	d->pending_capacity = frames;
	return true;
}

/* Seeking lands on the previous keyframe: skips the frames of the pending
 * buffer that come before the target. */
static void drop_early(player_gpd_decoder *d, const AVFrame *frame)
{
	double pts = d->drop_until;

	if (frame->best_effort_timestamp != AV_NOPTS_VALUE)
		pts = (double)frame->best_effort_timestamp *
		      av_q2d(d->format->streams[d->stream]->time_base);
	double skip = (d->drop_until - pts) * d->rate;
	if (skip <= 0) {
		d->drop_until = 0;
		return;
	}
	if (skip >= (double)d->pending_frames) {
		d->pending_pos = d->pending_frames;
		return;
	}
	d->pending_pos = (size_t)skip;
	d->drop_until = 0;
}

/* Converts frame (NULL flushes the converter) into the pending buffer. */
static bool convert(player_gpd_decoder *d, const AVFrame *frame)
{
	if (frame && !prepare_converter(d, frame))
		return false;
	if (!d->swr)
		return true;
	int in = frame ? frame->nb_samples : 0;
	int room = swr_get_out_samples(d->swr, in);
	if (room < 0 || !reserve(d, (size_t)room))
		return false;
	uint8_t *out[1] = {(uint8_t *)d->pending};
	int got = swr_convert(
	    d->swr, out, room,
	    frame ? (const uint8_t *const *)frame->extended_data : NULL, in);
	if (got < 0)
		return false;
	d->pending_frames = (size_t)got;
	d->pending_pos = 0;
	if (frame && d->drop_until > 0)
		drop_early(d, frame);
	return true;
}

/* Feeds the codec its next packet, or the end of the stream. */
static void feed(player_gpd_decoder *d)
{
	if (!d->draining && av_read_frame(d->format, d->packet) < 0)
		d->draining = true;
	if (d->draining) {
		avcodec_send_packet(d->codec, NULL);
		return;
	}
	if (d->packet->stream_index == d->stream)
		avcodec_send_packet(d->codec, d->packet);
	av_packet_unref(d->packet);
}

/* Fills the pending buffer with the next decoded frames; false at the end. */
static bool refill(player_gpd_decoder *d)
{
	while (!d->finished) {
		int rc = avcodec_receive_frame(d->codec, d->frame);

		if (rc == 0) {
			bool ok = convert(d, d->frame);

			av_frame_unref(d->frame);
			if (!ok) {
				d->finished = true;
				return false;
			}
			if (d->pending_pos < d->pending_frames)
				return true;
		} else if (rc == AVERROR_EOF) {
			d->finished = true;
			return convert(d, NULL) && d->pending_frames > 0;
		} else if (rc == AVERROR(EAGAIN)) {
			feed(d); /* the codec wants a packet */
		} else {
			d->finished = true;
		}
	}
	return false;
}

size_t player_gpd_decoder_read(player_gpd_decoder *d, float *out, size_t frames)
{
	if (!d->codec)
		return 0;
	size_t done = 0;
	while (done < frames) {
		if (d->pending_pos >= d->pending_frames) {
			d->pending_frames = d->pending_pos = 0;
			if (!refill(d))
				break;
		}
		size_t n = d->pending_frames - d->pending_pos;
		if (n > frames - done)
			n = frames - done;
		memcpy(out + done * PLAYER_GPD_CHANNELS,
		       d->pending + d->pending_pos * PLAYER_GPD_CHANNELS,
		       n * PLAYER_GPD_CHANNELS * sizeof(*out));
		d->pending_pos += n;
		done += n;
	}
	d->position += (double)done / d->rate;
	return done;
}

bool player_gpd_decoder_seek(player_gpd_decoder *d, double seconds)
{
	if (seconds < 0)
		seconds = 0;
	if (d->info.duration > 0 && seconds > d->info.duration)
		seconds = d->info.duration;
	if (!d->codec) { /* no audio: only the clock moves */
		d->position = seconds;
		return true;
	}
	const AVStream *stream = d->format->streams[d->stream];
	int64_t ts = (int64_t)(seconds / av_q2d(stream->time_base));
	if (stream->start_time != AV_NOPTS_VALUE)
		ts += stream->start_time;
	if (av_seek_frame(d->format, d->stream, ts, AVSEEK_FLAG_BACKWARD) < 0)
		return false;
	avcodec_flush_buffers(d->codec);
	swr_free(&d->swr);
	d->pending_frames = d->pending_pos = 0;
	d->draining = d->finished = false;
	d->drop_until = seconds;
	d->position = seconds;
	return true;
}
