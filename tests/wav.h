/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/* wav.h - writes mono 16-bit WAV files for the tests that need audio. */
#ifndef PLAYER_GPD_TESTS_WAV_H
#define PLAYER_GPD_TESTS_WAV_H

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static void wav_put32(FILE *f, uint32_t v)
{
	for (unsigned i = 0; i < 4; i++)
		fputc((int)((v >> (8 * i)) & 0xffu), f);
}

static void wav_put16(FILE *f, unsigned v)
{
	fputc((int)(v & 0xffu), f);
	fputc((int)((v >> 8u) & 0xffu), f);
}

/* Sample i of the file, in [-1, 1]. */
typedef double (*wav_source)(size_t i, void *arg);

static void write_wav(const char *path, unsigned rate, size_t frames,
		      wav_source source, void *arg)
{
	FILE *f = fopen(path, "wb");
	uint32_t bytes = (uint32_t)(frames * 2);

	if (!f)
		abort();
	fwrite("RIFF", 1, 4, f);
	wav_put32(f, 36 + bytes);
	fwrite("WAVEfmt ", 1, 8, f);
	wav_put32(f, 16);
	wav_put16(f, 1); /* PCM */
	wav_put16(f, 1); /* mono */
	wav_put32(f, rate);
	wav_put32(f, rate * 2);
	wav_put16(f, 2);
	wav_put16(f, 16);
	fwrite("data", 1, 4, f);
	wav_put32(f, bytes);
	for (size_t i = 0; i < frames; i++) {
		long sample = lrint(source(i, arg) * 32768.0);

		wav_put16(f, (unsigned)sample & 0xffffu);
	}
	fclose(f);
}

#endif /* PLAYER_GPD_TESTS_WAV_H */
