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

/** A small function called for each position of a walk, with functions as parameters: it must be compiled in its caller. */
#if defined(_MSC_VER)
	#define BOOK_INLINE static __forceinline
	#define BOOK_PER_THREAD __declspec(thread)
	#define BOOK_ALIGN(n) __declspec(align(n))
#elif defined(__GNUC__)
	#define BOOK_INLINE static inline __attribute__((always_inline))
	#define BOOK_PER_THREAD __thread
	#define BOOK_ALIGN(n) __attribute__((aligned(n)))
#else
	#define BOOK_INLINE static inline
	#define BOOK_PER_THREAD _Thread_local
	#define BOOK_ALIGN(n) _Alignas(n)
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

/*
 * Values that several threads change.
 */
#if defined(_MSC_VER)
#include <intrin.h>
static inline bool atomic_cas_uchar(unsigned char *p, const unsigned char from, const unsigned char to)
{
	return (unsigned char) _InterlockedCompareExchange8((volatile char*) p, (char) to, (char) from) == from;
}
#if defined(_M_X64) || defined(_M_IX86)
// x86 loads/stores already have acquire/release ordering: only stop the compiler
static inline unsigned char atomic_load_uchar(const unsigned char *p)
{
	const unsigned char v = *(volatile const unsigned char*) p;
	_ReadWriteBarrier();
	return v;
}
static inline void atomic_store_uchar(unsigned char *p, const unsigned char v)
{
	_ReadWriteBarrier();
	*(volatile unsigned char*) p = v;
}
#else // ARM64: use interlocked (full barrier) operations
static inline unsigned char atomic_load_uchar(const unsigned char *p)
{
	return (unsigned char) _InterlockedOr8((volatile char*) p, 0);
}
static inline void atomic_store_uchar(unsigned char *p, const unsigned char v)
{
	_InterlockedExchange8((volatile char*) p, (char) v);
}
#endif
/** @brief Add a number to a count. @return the count before. */
static inline int atomic_add_int(volatile int *count, const int n) { return (int) _InterlockedExchangeAdd((volatile long*) count, n); }
static inline int atomic_swap_int(volatile int *p, const int v) { return (int) _InterlockedExchange((volatile long*) p, v); }
static inline void* atomic_load_pointer(void *const *p) { return InterlockedCompareExchangePointer((void* volatile*) p, NULL, NULL); }
static inline void atomic_store_pointer(void **p, void *v) { InterlockedExchangePointer((void* volatile*) p, v); }
#else
static inline bool atomic_cas_uchar(unsigned char *p, unsigned char from, const unsigned char to)
{
	return __atomic_compare_exchange_n(p, &from, to, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}
static inline unsigned char atomic_load_uchar(const unsigned char *p) { return __atomic_load_n(p, __ATOMIC_ACQUIRE); }
static inline void atomic_store_uchar(unsigned char *p, const unsigned char v) { __atomic_store_n(p, v, __ATOMIC_RELEASE); }
/** @brief Add a number to a count. @return the count before. */
static inline int atomic_add_int(volatile int *count, const int n) { return __atomic_fetch_add(count, n, __ATOMIC_RELAXED); }
static inline int atomic_swap_int(volatile int *p, const int v) { return __atomic_exchange_n(p, v, __ATOMIC_ACQUIRE); }
static inline void* atomic_load_pointer(void *const *p) { return __atomic_load_n(p, __ATOMIC_ACQUIRE); }
static inline void atomic_store_pointer(void **p, void *v) { __atomic_store_n(p, v, __ATOMIC_RELEASE); }
#endif

/** Something that only becomes true (a failure seen by one of the threads). */
typedef struct BookFlag { unsigned char set; } BookFlag;

static inline bool flag_is_set(const BookFlag *flag) { return atomic_load_uchar(&flag->set) != 0; }
static inline void flag_set(BookFlag *flag) { atomic_store_uchar(&flag->set, 1); }

/**
 * @brief Wait a moment for another thread: a pause of the processor, and at every 64th call
 * the turn is given to another thread.
 *
 * @param spin Count of the calls (kept by the caller: 0 before the first call).
 */
static inline void book_spin_wait(int *spin)
{
	if (++*spin < 64) {
#if defined(_M_X64) || defined(_M_IX86)
		_mm_pause();
#elif defined(__GNUC__) && (defined(__x86_64__) || defined(__i386__))
		__builtin_ia32_pause(); // same as _mm_pause(), also without SSE headers (-march=i386)
#endif
	} else {
		*spin = 0;
#ifdef _WIN32
		Sleep(0);
#else
		sched_yield();
#endif
	}
}

/** A lock held for a short time (0: free; no need to initialize or to release it): the threads that wait for it give their turn after a while. */
typedef volatile int BookLock;

static inline void book_lock(BookLock *l)
{
	int spin = 0;
	while (atomic_swap_int(l, 1)) book_spin_wait(&spin);
}

static inline void book_unlock(BookLock *l)
{
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
	_ReadWriteBarrier(); // x86 stores have release semantics
	*l = 0;
#elif defined(_MSC_VER)
	_InterlockedExchange((volatile long*) l, 0);
#else
	__atomic_store_n(l, 0, __ATOMIC_RELEASE);
#endif
}

/** @return the number of the lowest bit set (of a value that is not 0). */
static inline int lowest_bit(const unsigned int b)
{
#if defined(_MSC_VER)
	unsigned long i;
	_BitScanForward(&i, b);
	return (int) i;
#else
	return __builtin_ctz(b);
#endif
}

/** @return the number of bits that a value needs (0 for 0). */
static inline int bit_width(const unsigned int b)
{
	return 32 - lzcnt_u32(b);
}

/*
 * Pieces of a function shared out between the threads.
 */
typedef struct BookEach {
	void (*f)(void*, const int);
	void *data;
	volatile int *next;
	int n;
} BookEach;

static void* book_each_worker(void *v)
{
	const BookEach *w = (const BookEach*) v;
	int i;
	while ((i = atomic_add_int(w->next, 1)) < w->n) w->f(w->data, i);
	return NULL;
}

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
	const int n_threads = MIN(n, book_walk_threads());
	BookEach w[MAX_THREADS];
	volatile int next = 0;
	int i;

	if (n_threads <= 1) {
		for (i = 0; i < n; ++i) f(data, i);
		return;
	}
	for (i = 0; i < n_threads; ++i) { w[i].f = f; w[i].data = data; w[i].next = &next; w[i].n = n; }
	book_run_workers(book_each_worker, w, sizeof *w, n_threads);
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

/** Total of what the threads count (each of them adds its part at once, not for each position). */
typedef volatile unsigned long long BookTotal;

static inline void total_add(BookTotal *total, const long long n)
{
	atomic_add(total, n);
}

#endif /* EDAX_BOOK_RUN_H */
