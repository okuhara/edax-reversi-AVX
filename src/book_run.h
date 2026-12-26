/**
 * @file book_run.h
 *
 * What the functions that go through a whole book share out between their threads (included by book.c).
 *
 * - book_run_each(n, f, data): f(data, 0) ... f(data, n - 1).
 * - book_run_buckets(book, f, data): f(data, first, last) on ranges of buckets that cover the book.
 * - book_sum(book, f, data): the sum of f(p, data) for each position (see book.c).
 *
 * Each thread takes the next piece when it is done with one: a piece must not depend on another one. With n-tasks 1, all
 * is done by the calling thread, in order.
 *
 * @date 2026
 * @author Nikque
 */

#ifndef EDAX_BOOK_RUN_H
#define EDAX_BOOK_RUN_H

#include "run.h"

/** A small function called for each position of a walk, with functions as parameters: it must be compiled in its caller. */
#if defined(_MSC_VER)
	#define BOOK_INLINE static __forceinline
	#define BOOK_PER_THREAD __declspec(thread)
#elif defined(__GNUC__)
	#define BOOK_INLINE static inline __attribute__((always_inline))
	#define BOOK_PER_THREAD __thread
#else
	#define BOOK_INLINE static inline
	#define BOOK_PER_THREAD _Thread_local
#endif

#ifdef BOOK_TEST_TIME /* test builds: time of the parts of the long functions */
typedef struct BookTimer { double t[8]; long long last; } BookTimer;
static void book_timer_lap(BookTimer *t, const int i) { const long long now = real_clock(); t->t[i] += 0.001 * (now - t->last); t->last = now; }
static void book_timer_end(const BookTimer *t, const char *name)
{
	int i;
	fprintf(stderr, "<time %s:", name);
	for (i = 0; i < 8; ++i) if (t->t[i] > 0) fprintf(stderr, " %d=%.3f", i, t->t[i]);
	fprintf(stderr, ">\n");
}
	#define BOOK_TIMER(t) BookTimer t = {{0}, real_clock()}
	#define BOOK_LAP(t, i) book_timer_lap(&t, i)
	#define BOOK_TIMER_END(t, name) book_timer_end(&t, name)
#else
	#define BOOK_TIMER(t) ((void) 0)
	#define BOOK_LAP(t, i) ((void) 0)
	#define BOOK_TIMER_END(t, name) ((void) 0)
#endif

/**
 * @brief Run f(data, 0), f(data, 1)... f(data, n - 1) with the threads of the book functions: each thread takes the next
 * number when it is done with one.
 *
 * What the calls do must not depend on their order, nor on the thread that runs them.
 *
 * @param n Number of calls.
 * @param f Function.
 * @param data What the function needs.
 */
static void book_run_each(const int n, void (*f)(void*, const int), void *data)
{
	run_each_bound(n, book_walk_threads(), options.cpu_affinity, f, data);
}

typedef struct BookRanges {
	const Book *book;
	void (*f)(void*, const int, const int);
	void *data;
	int n;
} BookRanges;

static void book_range_run(void *v, const int i)
{
	const BookRanges *r = (const BookRanges*) v;
	r->f(r->data, (int) ((long long) r->book->n * i / r->n), (int) ((long long) r->book->n * (i + 1) / r->n));
}

/** @brief Run f(data, first bucket, last bucket (excluded)) on ranges that cover all the buckets of a book (see book_run_each). */
static void book_run_buckets(const Book *book, void (*f)(void*, const int, const int), void *data)
{
	BookRanges r;

	r.book = book;
	r.f = f;
	r.data = data;
	r.n = MIN(book->n, book_walk_threads() * 16);
	book_run_each(r.n, book_range_run, &r);
}

#endif /* EDAX_BOOK_RUN_H */
