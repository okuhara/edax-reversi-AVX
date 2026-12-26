/**
 * @file run.h
 *
 * Work shared out between threads: values that several threads change, short locks, and
 *
 * run_each(n, n_threads, f, data): f(data, 0) ... f(data, n - 1).
 *
 * @date 2026
 * @author Nikque
 */

#ifndef EDAX_RUN_H
#define EDAX_RUN_H

#include "bit.h"
#include "const.h"
#include "util.h"

#include <stdint.h>
#ifndef _WIN32
#include <sched.h>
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
/** Read or write a byte that another thread may write or read at the same time (nothing is said about the other bytes). */
static inline unsigned char atomic_peek_uchar(const unsigned char *p) { return *(volatile const unsigned char*) p; }
static inline void atomic_poke_uchar(unsigned char *p, const unsigned char v) { *(volatile unsigned char*) p = v; }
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
/** Read or write a byte that another thread may write or read at the same time (nothing is said about the other bytes). */
static inline unsigned char atomic_peek_uchar(const unsigned char *p) { return __atomic_load_n(p, __ATOMIC_RELAXED); }
static inline void atomic_poke_uchar(unsigned char *p, const unsigned char v) { __atomic_store_n(p, v, __ATOMIC_RELAXED); }
static inline void* atomic_load_pointer(void *const *p) { return __atomic_load_n(p, __ATOMIC_ACQUIRE); }
static inline void atomic_store_pointer(void **p, void *v) { __atomic_store_n(p, v, __ATOMIC_RELEASE); }
#endif

/** Something that only becomes true (a failure seen by one of the threads). */
typedef struct RaisedFlag { unsigned char set; } RaisedFlag;

static inline bool flag_is_set(const RaisedFlag *flag) { return atomic_load_uchar(&flag->set) != 0; }
static inline void flag_set(RaisedFlag *flag) { atomic_store_uchar(&flag->set, 1); }

/**
 * @brief Wait a moment for another thread: a pause of the processor, and at every 64th call
 * the turn is given to another thread.
 *
 * @param spin Count of the calls (kept by the caller: 0 before the first call).
 */
static inline void spin_wait(int *spin)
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
typedef volatile int ShortLock;

static inline void short_lock(ShortLock *l)
{
	int spin = 0;
	while (atomic_swap_int(l, 1)) spin_wait(&spin);
}

static inline void short_unlock(ShortLock *l)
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

/** Total of what several threads count (each of them adds its part at once, not one by one). */
typedef volatile unsigned long long SharedTotal;

static inline void total_add(SharedTotal *total, const long long n)
{
	atomic_add(total, n);
}

typedef struct RunEach {
	void (*f)(void*, const int);
	void *data;
	volatile int *next;
	int n;
} RunEach;

static void* run_each_worker(void *v)
{
	const RunEach *w = (const RunEach*) v;
	int i;
	while ((i = atomic_add_int(w->next, 1)) < w->n) w->f(w->data, i);
	return NULL;
}

/**
 * @brief Run f(data, 0), f(data, 1)... f(data, n - 1): each thread takes the next number when it is done with one.
 *
 * What the calls do must not depend on their order, nor on the thread that runs them. With one thread, all is done by the
 * calling thread, in order.
 *
 * @param n Number of calls.
 * @param n_threads Number of threads (the calling one is one of them).
 * @param bind Give each thread its own cpu (see thread_run_workers).
 * @param f Function.
 * @param data What the function needs.
 */
static void run_each_bound(const int n, int n_threads, const bool bind, void (*f)(void*, const int), void *data)
{
	RunEach w[MAX_THREADS];
	volatile int next = 0;
	int i;

	n_threads = MIN(MIN(n, n_threads), MAX_THREADS);
	if (n_threads <= 1) {
		for (i = 0; i < n; ++i) f(data, i);
		return;
	}
	for (i = 0; i < n_threads; ++i) { w[i].f = f; w[i].data = data; w[i].next = &next; w[i].n = n; }
	thread_run_workers(run_each_worker, w, sizeof *w, n_threads, true, bind);
}

/** @brief The same, without a cpu for each thread. */
static inline void run_each(const int n, const int n_threads, void (*f)(void*, const int), void *data)
{
	run_each_bound(n, n_threads, false, f, data);
}

#endif /* EDAX_RUN_H */
