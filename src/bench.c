/**
 * @file bench.c
 *
 * @date 1998 - 2023
 * @author Richard Delorme
 * @version 4.5
 */

#include "bit.h"
#include "board.h"
#include "move.h"
#include "options.h"
#include "search.h"
#include "util.h"

#include <math.h>

/*
 * @brief return a CPU clock tick.
 *
 * @return a CPU clock tick.
 */
static unsigned long long click(void)
{
#if defined(USE_GAS_X64)

	unsigned int a, d;
	__asm__ volatile (
		"rdtsc" : "=a" (a), "=d" (d));
	return a | (((unsigned long long)d) << 32);

#elif defined(USE_GAS_X86)
	unsigned long long a;
	__asm__ volatile (
		"rdtsc" : "=A" (a));
	return a;
#elif defined(_WIN32) && (defined(__i386__) || defined(__x86_64__) || defined(_M_IX86) || defined(_M_X64))
	return __rdtsc();
#else
	return cpu_clock();
#endif
}

/*
 * @brief Move generator performance test.
 */
static int bench_move_generator(void)
{
	const char *b = "OOOOOOOOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOOOOOOOO O";
	char m[4];
	Board board0, board;
	Move move;
	int i, x, x1;
	volatile int v;
	const int N_REPEAT = 1000000;
	unsigned long long c, xb;
	double t, t_mean, t_var, t_min, t_max;

	board_set(&board0, b);
	v = 0;
	t_mean = t_var = 0.0;
	t_max = 0;
	t_min = 1e30;

	for (x = A1; x < PASS; ++x) {
		c = -click();
		for (i = 0; i < N_REPEAT; ++i) {
			x1 = x ^ (c & 0x3f);	// randomize x
			xb = x_to_bit(x1);
			board.player = board0.player & ~xb;
			board.opponent = board0.opponent & ~xb;
			v += board_get_move_flip(&board, x1, &move);
		}
		c += click();

		t = ((double) c) / N_REPEAT;
		t_mean += t;
		t_var += t * t;
		if (t < t_min) t_min = t;
		if (t > t_max) t_max = t;

		if (options.verbosity >= 2) printf("board_get_move_flip: %s %.1f clicks;\n", move_to_string(x, WHITE, m), t);

	}

	t_mean /= x;
	t_var = t_var / x - (t_mean * t_mean);
	if (t_var < 0.0) t_var = 0.0; // (below 0 by rounding)

	printf("board_get_move_flip:  %.2f < %.2f +/- %.2f < %.2f\n", t_min, t_mean, sqrt(t_var), t_max);
	return v;
}

/*
 * @brief Last Move performance test.
 */
static int bench_count_last_flip(void)
{
	const char *b = "OOOOOOOOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOOOOOOOO O";
	char m[4];
	Board board;
	int i, x, x1;
	volatile int v;
	const int N_REPEAT = 1000000;
	unsigned long long c;
	double t, t_mean, t_var, t_min, t_max;

	board_set(&board, b);
	v = 0;
	t_mean = t_var = 0.0;
	t_max = 0;
	t_min = 1e30;
	c = click();

	for (x = A1; x < PASS; ++x) {

		c = -click();
		for (i = 0; i < N_REPEAT; ++i) {
			x1 = x ^ (c & 0x3f);	// randomize x
			v += last_flip(x, board.player & ~x_to_bit(x1));
		}
		c += click();

		t = ((double) c) / N_REPEAT;
		t_mean += t;
		t_var += t * t;
		if (t < t_min) t_min = t;
		if (t > t_max) t_max = t;

		if (options.verbosity >= 2) printf("count_last_flip: %s %.1f clicks;\n", move_to_string(x, WHITE, m), t);

	}

	t_mean /= x;
	t_var = t_var / x - (t_mean * t_mean);
	if (t_var < 0.0) t_var = 0.0; // (below 0 by rounding)

	printf("count_last_flip:  %.2f < %.2f +/- %.2f < %.2f\n", t_min, t_mean, sqrt(t_var), t_max);
	return v;
}

/*
 * @brief Scoring performance test.
 */
static int bench_solve_1(void)
{
	const char *b = "OOOOOOOOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOOOOOOOO O";
	char m[4];
	Board board;
	int i, x, x1;
	volatile int v;
	const int N_REPEAT = 1000000;
	unsigned long long c;
	double t, t_mean, t_var, t_min, t_max;

	board_set(&board, b);
	v = 0;
	t_mean = t_var = 0.0;
	t_max = 0;
	t_min = 1e30;

	for (x = A1; x < PASS; ++x) {
		c = -click();
		for (i = 0; i < N_REPEAT; ++i) {
			x1 = x ^ (c & 0x3f);	// randomize x
			v += solve_1(board.player & ~x_to_bit(x1), SCORE_MAX - 1, x1);
		}
		c += click();

		t = ((double) c) / N_REPEAT;
		t_mean += t;
		t_var += t * t;
		if (t < t_min) t_min = t;
		if (t > t_max) t_max = t;

		if (options.verbosity >= 2) printf("solve_1: %s %.1f clicks;\n", move_to_string(x, WHITE, m), t);

	}

	t_mean /= x;
	t_var = t_var / x - (t_mean * t_mean);
	if (t_var < 0.0) t_var = 0.0; // (below 0 by rounding)

	printf("solve_1:  %.2f < %.2f +/- %.2f < %.2f\n", t_min, t_mean, sqrt(t_var), t_max);
	return v;
}

/*
 * @brief Mobility performance test.
 */
static int bench_mobility(void)
{
	const char *b = "OOOOOOOOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOOOOOOOO O";
	char m[4];
	Board board;
	int i, x, x1;
	volatile int v;
	const int N_REPEAT = 1000000;
	unsigned long long c, xb;
	double t, t_mean, t_var, t_min, t_max;

	board_set(&board, b);
	v = 0;
	t_mean = t_var = 0.0;
	t_max = 0;
	t_min = 1e30;

	for (x = A1; x < PASS; ++x) {
		v = 0;
		c = -click();
		for (i = 0; i < N_REPEAT; ++i) {
			x1 = x ^ (c & 0x3f);	// randomize x
			xb = x_to_bit(x1);
			v += get_mobility(board.player & ~xb, board.opponent & ~xb);
			v -= get_mobility(board.opponent & ~xb, board.player & ~xb);
		}
		c += click();

		t = ((double) c) / N_REPEAT / 2;
		t_mean += t;
		t_var += t * t;
		if (t < t_min) t_min = t;
		if (t > t_max) t_max = t;

		if (options.verbosity >= 2) printf("v = %llu\n", (unsigned long long) v);
		if (options.verbosity >= 2) printf("mobility: %s %.1f clicks;\n", move_to_string(x, WHITE, m), t);
	}

	t_mean /= x;
	t_var = t_var / x - (t_mean * t_mean);
	if (t_var < 0.0) t_var = 0.0; // (below 0 by rounding)

	printf("mobility:  %.2f < %.2f +/- %.2f < %.2f\n", t_min, t_mean, sqrt(t_var), t_max);
	return v;
}

/*
 * @brief Stability performance test.
 */
static int bench_stability(void)
{
	const char *b = "OOOOOOOOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOOOOOOOO O";
	char m[4];
	Board board;
	V4DI full;
	int i, x, x1;
	volatile int v;
	const int N_REPEAT = 1000000;
	unsigned long long c, xb;
	double t, t_mean, t_var, t_min, t_max;

	board_init(&board);
	v = click();
	t_mean = t_var = 0.0;
	t_max = 0;
	t_min = 1e30;

	for (x = A1; x < PASS; ++x) {
		board_set(&board, b);
		c = -click();
		for (i = 0; i < N_REPEAT; ++i) {
			x1 = x ^ (v & 0x3f);	// randomize x
			xb = x_to_bit(x1);
			get_full_lines(&full, (board.player | board.opponent) & ~xb);
			v += get_stability(board.player & ~xb, board.opponent & ~xb, &full);
		}
		c += click();

		t = ((double) c) / N_REPEAT;
		t_mean += t;
		t_var += t * t;
		if (t < t_min) t_min = t;
		if (t > t_max) t_max = t;

		if (options.verbosity >= 2) printf("v = %llu\n", (unsigned long long) v);
		if (options.verbosity >= 2) printf("stability: %s %.1f clicks;\n", move_to_string(x, WHITE, m), t);
	}

	t_mean /= x;
	t_var = t_var / x - (t_mean * t_mean);
	if (t_var < 0.0) t_var = 0.0; // (below 0 by rounding)
	
	printf("stability:  %.2f < %.2f +/- %.2f < %.2f\n", t_min, t_mean, sqrt(t_var), t_max);
	return v;
}

/*
 * @brief Eval accumulate performance test.
 */
static int bench_accumlate_eval(void)
{
	const char *b = "OOOOOOOOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOOOOOOOO O";
	Board board, board0;
	Eval eval0[64];
	int i, j, x, x1;
	volatile int v;
	const int N_REPEAT = 10000;
	unsigned long long c, xb;
	double t, t_mean, t_var, t_min, t_max;

	board_set(&board0, b);
	v = click();
	t_mean = t_var = 0.0;
	t_max = 0;
	t_min = 1e30;

	for (x = A1; x < PASS; ++x) {
		x1 = x ^ (v & 0x3f);	// randomize x
		xb = x_to_bit(x1);
		board.player = board0.player & ~xb;
		board.opponent = board0.opponent & ~xb;
		eval_set(eval0 + x, &board);
	}

	for (x = 0; x < 61; ++x) {
		c = -click();
		v = c & 0xffff;
		for (i = 0; i < N_REPEAT; ++i) {
			eval0[v & 0x3f].feature.us[((v & 0xff) * 46) >> 8] = 0;
			for (j = 0; j < 64; ++j)
				v ^= accumlate_eval(x, eval0 + j);
		}
		c += click();

		t = ((double) c) / (64 * N_REPEAT);
		t_mean += t;
		t_var += t * t;
		if (t < t_min) t_min = t;
		if (t > t_max) t_max = t;

	}

	t_mean /= x;
	t_var = t_var / x - (t_mean * t_mean);

	printf("accumlate eval:  %.2f < %.2f +/- %.2f < %.2f\n", t_min, t_mean, sqrt(t_var), t_max);
	return v;
}

/**
 * @brief perform various performance tests.
 */
void bench(void)
{
	int v;
	printf("The unit of the results is CPU cycles\n");
	v  = bench_move_generator();
	v += bench_count_last_flip();
	v += bench_solve_1();
	v += bench_mobility();
	v += bench_stability();
	v += bench_accumlate_eval();
	printf("(meaningless result = %d)\n", v);
}



