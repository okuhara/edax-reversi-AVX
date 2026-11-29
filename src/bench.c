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
static void bench_move_generator(void)
{
	const char *b = "OOOOOOOOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOOOOOOOO O";
	char m[4];
	Board board0, board;
	Move move;
	int i, x, x1;
	volatile int v;
	const int N_REPEAT = 1000000;
	unsigned long long c;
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
			board.player = board0.player & ~x_to_bit(x1);
			board.opponent = board0.opponent & ~x_to_bit(x1);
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

	printf("board_get_move_flip:  %.2f < %.2f +/- %.2f < %.2f\n", t_min, t_mean, sqrt(t_var), t_max);
}

/*
 * @brief Last Move performance test.
 */
static void bench_count_last_flip(void)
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

	printf("count_last_flip:  %.2f < %.2f +/- %.2f < %.2f\n", t_min, t_mean, sqrt(t_var), t_max);
}

/*
 * @brief Scoring performance test.
 */
static void bench_solve_1(void)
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

	printf("solve_1:  %.2f < %.2f +/- %.2f < %.2f\n", t_min, t_mean, sqrt(t_var), t_max);
}

/*
 * @brief Mobility performance test.
 */
static void bench_mobility(void)
{
	const char *b = "OOOOOOOOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOOOOOOOO O";
	char m[4];
	Board board0, board;
	int i, x, x1;
	volatile int v;
	const int N_REPEAT = 1000000;
	unsigned long long c;
	double t, t_mean, t_var, t_min, t_max;

	board_set(&board0, b);
	v = 0;
	t_mean = t_var = 0.0;
	t_max = 0;
	t_min = 1e30;

	for (x = A1; x < PASS; ++x) {
		v = 0;
		c = -click();
		for (i = 0; i < N_REPEAT; ++i) {
			x1 = x ^ (c & 0x3f);	// randomize x
			board.player &= ~x_to_bit(x1);
			board.opponent &= ~x_to_bit(x1);
			v += get_mobility(board.player, board.opponent);
			v -= get_mobility(board.opponent, board.player);
		}
		c += click();

		t = ((double) c) / N_REPEAT / 2;
		t_mean += t;
		t_var += t * t;
		if (t < t_min) t_min = t;
		if (t > t_max) t_max = t;

		if (options.verbosity >= 2) printf("v = %d\n", v);
		if (options.verbosity >= 2) printf("mobility: %s %.1f clicks;\n", move_to_string(x, WHITE, m), t);
	}

	t_mean /= x;
	t_var = t_var / x - (t_mean * t_mean);

	printf("mobility:  %.2f < %.2f +/- %.2f < %.2f\n", t_min, t_mean, sqrt(t_var), t_max);
}

/*
 * @brief Stability performance test.
 */
static void bench_stability(void)
{
	const char *b = "OOOOOOOOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOXXXXXXOOOOOOOOO O";
	char m[4];
	Board board;
	V4DI full;
	int i, x0, x;
	volatile int v;
	const int N_WARMUP = 1000;
	const int N_REPEAT = 1000000;
	unsigned long long c;
	double t, t_mean, t_var, t_min, t_max;

	board_init(&board);
	v = 0;
	x = A1;
	t_mean = t_var = 0.0;
	t_max = 0;
	t_min = 1e30;
	c = click();

	for (x = A1; x < PASS; ++x) {
		board_set(&board, b);
		board.player &= ~x_to_bit(c & 0x3f);
		board.opponent &= ~x_to_bit(c & 0x3f);
		v = 0;
		for (i = 0; i < N_WARMUP; ++i) {
			board.player &= ~x_to_bit(x);
			board.opponent &= ~x_to_bit(x);
			get_full_lines(&full, board.player | board.opponent);
			v += get_stability(board.player, board.opponent, &full);
		}

		board_set(&board, b);
		board.player &= ~x_to_bit(c & 0x3f);
		board.opponent &= ~x_to_bit(c & 0x3f);
		c = -click();
		for (i = 0; i < N_REPEAT; ++i) {
			board.player &= ~x_to_bit(x);
			board.opponent &= ~x_to_bit(x);
			get_full_lines(&full, board.player | board.opponent);
			v += get_stability(board.player, board.opponent, &full);
		}
		c += click();

		t = ((double) c) / N_REPEAT;
		t_mean += t;
		t_var += t * t;
		if (t < t_min) t_min = t;
		if (t > t_max) t_max = t;

		if (options.verbosity >= 2) printf("v = %d\n", v);
		if (options.verbosity >= 2) printf("stability: %s %.1f clicks;\n", move_to_string(x, WHITE, m), t);
	}

	t_mean /= x;
	t_var = t_var / x - (t_mean * t_mean);
	
	printf("stability:  %.2f < %.2f +/- %.2f < %.2f\n", t_min, t_mean, sqrt(t_var), t_max);
}

/*
 * @brief Eval accumulate performance test.
 */
static void bench_accumlate_eval(void)
{
	Eval eval0;
	int i, x;
	volatile int v;
	const int N_WARMUP = 1000;
	const int N_REPEAT = 1000000;
	unsigned long long c;
	double t, t_mean, t_var, t_min, t_max;

	v = 0;
	t_mean = t_var = 0.0;
	t_max = 0;
	t_min = 1e30;
	for (i = 0; i < 46; ++i)
		eval0.feature.us[i] = 0;

	for (x = 0; x < 61; ++x) {
		v = click() & 0xffff;
		for (i = 0; i < N_WARMUP; ++i) {
			eval0.feature.us[v & 0x1f] = v & 0x3f;
			v ^= accumlate_eval(x, &eval0);
		}

		c = -click();
		for (i = 0; i < N_REPEAT; ++i) {
			eval0.feature.us[v & 0x1f] = v & 0x3f;
			v ^= accumlate_eval(x, &eval0);
		}
		c += click();

		t = ((double) c) / N_REPEAT;
		t_mean += t;
		t_var += t * t;
		if (t < t_min) t_min = t;
		if (t > t_max) t_max = t;

	}

	t_mean /= x;
	t_var = t_var / x - (t_mean * t_mean);

	printf("accumlate eval:  %.2f < %.2f +/- %.2f < %.2f\n", t_min, t_mean, sqrt(t_var), t_max);
}

/**
 * @brief perform various performance tests.
 */
void bench(void)
{
	printf("The unit of the results is CPU cycles\n");
	bench_move_generator();
	bench_count_last_flip();
	bench_solve_1();
	bench_mobility();
	bench_stability();
	bench_accumlate_eval();
}



