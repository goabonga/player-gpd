/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/*
 * avi.h - writes uncompressed video-only AVI files for the tests that need a
 * picture, without any encoder.
 */
#ifndef PLAYER_GPD_TESTS_AVI_H
#define PLAYER_GPD_TESTS_AVI_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void avi_u32(FILE *f, uint32_t v)
{
	for (unsigned i = 0; i < 4; i++)
		fputc((int)((v >> (8 * i)) & 0xffu), f);
}

static void avi_u16(FILE *f, unsigned v)
{
	fputc((int)(v & 0xffu), f);
	fputc((int)((v >> 8u) & 0xffu), f);
}

/* Colour of pixel (x, y) of frame n. */
typedef void (*avi_source)(unsigned n, unsigned x, unsigned y, uint8_t rgb[3],
			   void *arg);

/* A width x height 24-bit video of frames frames at fps frames per second;
 * width must be a multiple of 4 so that rows need no padding. */
static void write_avi(const char *path, unsigned width, unsigned height,
		      unsigned fps, unsigned frames, avi_source source,
		      void *arg)
{
	FILE *f = fopen(path, "wb");
	uint32_t image = width * height * 3;
	uint32_t chunk = 8 + image;
	uint32_t movi = 4 + frames * chunk;
	uint32_t hdrl = 4 + (8 + 56) + (12 + (8 + 56) + (8 + 40));
	uint32_t idx = frames * 16;

	if (!f || width % 4)
		abort();
	fwrite("RIFF", 1, 4, f);
	avi_u32(f, 4 + (12 + hdrl - 8 + 8) + (8 + movi) + (8 + idx));
	fwrite("AVI LIST", 1, 8, f);
	avi_u32(f, hdrl);
	fwrite("hdrlavih", 1, 8, f);
	avi_u32(f, 56);
	avi_u32(f, 1000000 / fps); /* microseconds per frame */
	avi_u32(f, image * fps);
	avi_u32(f, 0);
	avi_u32(f, 0x10); /* has index */
	avi_u32(f, frames);
	avi_u32(f, 0);
	avi_u32(f, 1);
	avi_u32(f, image);
	avi_u32(f, width);
	avi_u32(f, height);
	for (int i = 0; i < 4; i++)
		avi_u32(f, 0);
	fwrite("LIST", 1, 4, f);
	avi_u32(f, 4 + (8 + 56) + (8 + 40));
	fwrite("strlstrh", 1, 8, f);
	avi_u32(f, 56);
	fwrite("vidsDIB ", 1, 8, f);
	avi_u32(f, 0);
	avi_u16(f, 0);
	avi_u16(f, 0);
	avi_u32(f, 0);
	avi_u32(f, 1);	 /* scale */
	avi_u32(f, fps); /* rate */
	avi_u32(f, 0);
	avi_u32(f, frames);
	avi_u32(f, image);
	avi_u32(f, 0xffffffffu);
	avi_u32(f, 0);
	avi_u16(f, 0);
	avi_u16(f, 0);
	avi_u16(f, width);
	avi_u16(f, height);
	fwrite("strf", 1, 4, f);
	avi_u32(f, 40);
	avi_u32(f, 40);
	avi_u32(f, width);
	avi_u32(f, height);
	avi_u16(f, 1);
	avi_u16(f, 24);
	avi_u32(f, 0); /* BI_RGB */
	avi_u32(f, image);
	for (int i = 0; i < 4; i++)
		avi_u32(f, 0);
	fwrite("LIST", 1, 4, f);
	avi_u32(f, movi);
	fwrite("movi", 1, 4, f);
	for (unsigned n = 0; n < frames; n++) {
		fwrite("00db", 1, 4, f);
		avi_u32(f, image);
		for (unsigned row = 0; row < height; row++) {
			unsigned y = height - 1 - row; /* stored bottom-up */

			for (unsigned x = 0; x < width; x++) {
				uint8_t rgb[3];

				source(n, x, y, rgb, arg);
				fputc(rgb[2], f); /* BGR */
				fputc(rgb[1], f);
				fputc(rgb[0], f);
			}
		}
	}
	fwrite("idx1", 1, 4, f);
	avi_u32(f, idx);
	for (unsigned n = 0; n < frames; n++) {
		fwrite("00db", 1, 4, f);
		avi_u32(f, 0x10);
		avi_u32(f, 4 + n * chunk);
		avi_u32(f, image);
	}
	fclose(f);
}

#endif /* PLAYER_GPD_TESTS_AVI_H */
