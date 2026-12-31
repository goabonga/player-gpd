/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/*
 * check.h - the test harness of the tests of the player modules.
 *
 *   static void test_something(void) { CHECK(1 + 1 == 2); }
 *   int main(void) { RUN(test_something); return CHECK_DONE(); }
 *
 * A failed check prints its file, line and expression and the test goes on;
 * CHECK_DONE() prints a summary and gives the exit status of the program.
 */
#ifndef PLAYER_GPD_TESTS_CHECK_H
#define PLAYER_GPD_TESTS_CHECK_H

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static int check_failures;
static int check_count;

/* Lets the threads of the module under test work for ms milliseconds. */
static inline void check_sleep_ms(long ms)
{
	struct timespec ts = {ms / 1000, ms % 1000 * 1000000L};

	nanosleep(&ts, NULL);
}

#define CHECK(expr)                                                            \
	do {                                                                   \
		check_count++;                                                 \
		if (!(expr)) {                                                 \
			check_failures++;                                      \
			fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, \
				__LINE__, #expr);                              \
		}                                                              \
	} while (0)

#define CHECK_STR(got, want)                                                   \
	do {                                                                   \
		const char *check_g = (got), *check_w = (want);                \
		check_count++;                                                 \
		if (!check_g || !check_w || strcmp(check_g, check_w) != 0) {   \
			check_failures++;                                      \
			fprintf(stderr,                                        \
				"%s:%d: check failed: %s\n  got:  \"%s\"\n  "  \
				"want: \"%s\"\n",                              \
				__FILE__, __LINE__, #got,                      \
				check_g ? check_g : "(null)",                  \
				check_w ? check_w : "(null)");                 \
		}                                                              \
	} while (0)

#define CHECK_NEAR(got, want, eps)                                             \
	do {                                                                   \
		double check_g = (double)(got), check_w = (double)(want);      \
		check_count++;                                                 \
		if (!(fabs(check_g - check_w) <= (eps))) {                     \
			check_failures++;                                      \
			fprintf(stderr,                                        \
				"%s:%d: check failed: %s = %.17g, want "       \
				"%.17g\n",                                     \
				__FILE__, __LINE__, #got, check_g, check_w);   \
		}                                                              \
	} while (0)

#define RUN(fn)                                                                \
	do {                                                                   \
		int check_before = check_failures;                             \
		fn();                                                          \
		fprintf(stderr, "%s %s\n",                                     \
			check_failures == check_before ? "ok  " : "FAIL",      \
			#fn);                                                  \
	} while (0)

#define CHECK_DONE()                                                           \
	(fprintf(stderr, "%d checks, %d failed\n", check_count,                \
		 check_failures),                                              \
	 check_failures ? 1 : 0)

#endif /* PLAYER_GPD_TESTS_CHECK_H */
