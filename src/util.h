/**
 * @file util.h
 *
 * @brief Miscellaneous utilities header.
 *
 * @date 1998 - 2026
 * @author Richard Delorme
 * @version 4.5
 */

#ifndef EDAX_UTIL_H
#define EDAX_UTIL_H

#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <errno.h>
#include <string.h>
#include <time.h>

#if defined(_MSC_VER) && _MSC_VER < 1900
  #if !defined(inline) && !defined(__cplusplus)
	#define	inline	__inline
  #endif
	#define __func__ __FUNCTION__
	#include <stdarg.h>
	static __inline int snprintf(char *buffer, size_t size, const char *format, ...) {
		int count = -1;
		va_list args;
		va_start(args, format);
		if (size) count = _vsnprintf(buffer, size, format, args);
		if (count == -1) count = _vscprintf(format, args);
		else buffer[size - 1] = '\0';
		va_end(args);
		return count;
	}
#endif

#if defined(_MSC_VER) && _MSC_VER < 1800
	#define strtoll  _strtoi64
	#define strtoull _strtoui64
#endif

struct Board;
struct Move;
struct Line;

/*
 * Time management
 */
extern long long (*time_clock)(void);
long long real_clock(void);
long long cpu_clock(void);
void time_print(long long, bool, FILE*);
long long time_read(FILE*);
void date_print(const time_t, FILE*);
void time_stamp(FILE*);
void relax(int);

/*
 * Special printing function
 */
char* format_scientific(double, const char*, char*);
void print_scientific(double, const char*, FILE*);

/*
 * Strings
 */
char* string_duplicate(const char*);
long long string_to_time(const char*);
char* string_read_line(FILE*);
size_t text_read(char*, const size_t, FILE*);
size_t text_set_ends(char*, const size_t);
bool file_replace(const char*, const char*);
bool file_same(const char*, const char*);
char* string_copy_line(FILE*);
void string_to_lowercase(char*);
void string_to_uppercase(char*);
int string_to_coordinate(const char*);
char* string_to_word(char*);
bool string_to_boolean(const char*);
int string_to_int(const char*, const int);
double string_to_real(const char*, const double);
/*
 * Parsing
 */
char* parse_word(const char*, char*, unsigned int);
char* parse_field(const char*, char*, unsigned int, char);
char* parse_line(const char*, char*, unsigned int);
char* parse_board(const char*, struct Board*, int*);
char* parse_move(const char*, const struct Board*, struct Move*);
char* parse_game(const char*, const struct Board*, struct Line*);
char* parse_boolean(const char*, bool*);
char* parse_int(const char*, int*);
char* parse_longlong(const char*, long long *);
char* parse_real(const char*, double*);
char* parse_command(const char*, char*, char*, const unsigned int);
char* parse_find(const char*, const int);
char* parse_skip_spaces(const char*);
char* parse_skip_word(const char*);

/*
 * File.
 */
void path_get_dir(const char*, char*);
char* file_add_ext(const char*, const char*, char*);
bool is_stdin_keyboard(void);
FILE* fopen_wx(const char*);

/**
 * @brief strict random
 */
typedef struct Random {
	unsigned long long x;
} Random;

unsigned long long random_get(Random*);
void random_seed(Random*, const unsigned long long);

/*
 * Useful macros
 */
/** Maximum of two values */
#define MAX(a, b) ((a) > (b) ? (a) : (b))

/** Minimum of two values */
#define MIN(a, b) ((a) < (b) ? (a) : (b))

/** Constrain a variable to a range of values. */
#define BOUND(var, min, max, name) do {\
	if (var < min && min <= max) {\
		if (name) fprintf(stderr, "\nWARNING: %s = %lld is out of range. Set to %lld\n", name, (long long)var, (long long)min);\
		var = min;\
	} else if (var > max) {\
		if (name) fprintf(stderr, "\nWARNING: %s = %lld is out of range. Set to %lld\n", name, (long long)var, (long long)max);\
		var = max;\
	}\
} while (0)


/*
 *Threads
 */
#if defined(__unix__) || (defined(_WIN32) && defined(USE_PTHREAD)) || defined(__APPLE__)

	#include <pthread.h>

	/** Typedef thread to a personalized type for portability */
	typedef pthread_t Thread;

	/** Typedef mutex to a personalized type for portability */
	typedef pthread_mutex_t Lock;

	/** typedef conditional variable */
	typedef pthread_cond_t Condition;

	/** @macro to detach a thread */
	#define thread_detach(thread) pthread_detach(thread)

  #if DEBUG && defined(__unix__) && !defined(__APPLE__)
	/** @macro Lock a mutex with a macro for genericity */
	#define lock(c) if (pthread_mutex_lock(c)) { \
		error("lock"); \
	} else (void) 0

	/** @macro unlock a mutex with a macro for genericity */
	#define unlock(c) if (pthread_mutex_unlock(c)) { \
		error("unlock"); \
	} else (void) 0

	/** @macro Initialize a mutex with a macro for genericity. */
	#define lock_init(c) do {\
		pthread_mutexattr_t attr;\
		pthread_mutexattr_init(&attr);\
		pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_ERRORCHECK_NP);\
		pthread_mutex_init((c), &attr);\
	} while (0)

	/** @macro Free a mutex with a macro for genericity. */
	#define lock_free(c) if (pthread_mutex_destroy(c)) { \
		error("lock_free"); \
	} else (void) 0

  #else //NDEBUG

	/** @macro Lock a mutex with a macro for genericity */
	#define lock(c) pthread_mutex_lock(c)

	/** @macro unlock a mutex with a macro for genericity */
	#define unlock(c) pthread_mutex_unlock(c)

	/** @macro Initialize a mutex with a macro for genericity. */
	#define lock_init(c) pthread_mutex_init((c), NULL)

	/** @macro Free a mutex with a macro for genericity. */
	#define lock_free(c) pthread_mutex_destroy(c)

  #endif

  #ifdef __APPLE__ // Mac OS spinlock

#include <os/lock.h>

	/** Typedef spinlock (=fast mutex) to a personalized type for portability. (macOS 10.12: OSSpinLock, used before, is deprecated: a
	 *  thread that waits on it can keep the one that holds it from running, when they have different priorities, or cores.) */
	typedef os_unfair_lock SpinLock;

	/** @macro Lock a spinlock with a macro for genericity */
	#define spin_lock(c) os_unfair_lock_lock(&(c)->spin)

	/** @macro unlock a spinlock with a macro for genericity */
	#define spin_unlock(c) os_unfair_lock_unlock(&(c)->spin)

	/** @macro Initialize a spinlock with a macro for genericity. */
	#define spin_init(c)  do {(c)->spin = OS_UNFAIR_LOCK_INIT;} while (0)

	/** @macro Free a spinlock with a macro for genericity. */
	#define spin_free(c) ((void) 0) // (nothing to free)

  #elif defined(__USE_XOPEN2K) // Posix spinlock

	/** Typedef spinlock (=fast mutex) to a personalized type for portability */
	typedef pthread_spinlock_t SpinLock;

	/** @macro Lock a spinlock with a macro for genericity */
	#define spin_lock(c) pthread_spin_lock(c)

	/** @macro unlock a spinlock with a macro for genericity */
	#define spin_unlock(c) pthread_spin_unlock(c)

	/** @macro Initialize a spinlock with a macro for genericity. */
	#define spin_init(c) pthread_spin_init((c), PTHREAD_PROCESS_PRIVATE)

	/** @macro Free a spinlock with a macro for genericity. */
	#define spin_free(c) pthread_spin_destroy(c)

  #else // No spin lock available, use mutex instead

	/** Typedef spinlock (=fast mutex) to a personalized type for portability */
	typedef pthread_mutex_t SpinLock;

	/** @macro Lock a spinlock with a macro for genericity */
	#define spin_lock(c) pthread_mutex_lock(c)

	/** @macro unlock a mutex with a macro for genericity */
	#define spin_unlock(c) pthread_mutex_unlock(c)

	/** @macro Initialize a mutex with a macro for genericity. */
	#define spin_init(c) pthread_mutex_init((c), NULL)

	/** @macro Free a mutex with a macro for genericity. */
	#define spin_free(c) pthread_mutex_destroy(c)

  #endif

	/** init a condition */
	#define condition_init(c) pthread_cond_init((c), NULL)

	/** wait for a condition change */
	#define condition_wait(c,lock) pthread_cond_wait((c), (lock))

	/** signal a condition change */
	#define condition_signal(c) pthread_cond_signal(c)

	/** boardcast a condition change */
	#define condition_broadcast(c) pthread_cond_broadcast(c)

	/** free a condition */
	#define condition_free(c) pthread_cond_destroy(c)

#elif defined(_WIN32)

	#include <winsock2.h>
	#include <windows.h>

  /** Light locks like pthread spin lock / mutex on other systems (not recursive); CRITICAL_SECTION when unavailable. */
  #if !defined(EDAX_WIN_CRITICAL_SECTION) && (defined(_MSC_VER) || (defined(_WIN32_WINNT) && _WIN32_WINNT >= 0x0600))
	#define WIN_SPINLOCK
	#define WIN_SRWLOCK
  #endif

	/** Typedef to a personalized Thread type for portability */
	typedef HANDLE Thread;

	/** Typedef to a personalized Lock type for portability */
  #ifdef WIN_SRWLOCK
	typedef SRWLOCK Lock;
  #else
	typedef CRITICAL_SECTION Lock;
  #endif

	/** Typedef to a personalized SpinLock type for portability */
  #ifdef WIN_SPINLOCK
	typedef volatile long SpinLock;
  #else
	typedef CRITICAL_SECTION SpinLock;
  #endif

  /** Some buggy compilers need the following declarations */
  #if defined __MINGW32__ && (_WIN32_WINNT < 0x0600)

    #if (__MINGW64_VERSION_MAJOR < 3)
	typedef DWORD CONDITION_VARIABLE;
    #endif
	void InitializeConditionVariable(CONDITION_VARIABLE*);
	void WakeConditionVariable(CONDITION_VARIABLE*);
	void WakeAllConditionVariable(CONDITION_VARIABLE*);
	BOOL SleepConditionVariableCS(CONDITION_VARIABLE*, CRITICAL_SECTION*, DWORD);

  #endif

	/** Typedef to a personalized Condition type for portability */
	typedef CONDITION_VARIABLE Condition;

	/** init a condition */
	#define condition_init(c) InitializeConditionVariable(c)

	/** wait for a condition change */
  #ifdef WIN_SRWLOCK
	#define condition_wait(c,lock) SleepConditionVariableSRW((c), (lock), INFINITE, 0)
  #else
	#define condition_wait(c,clock) SleepConditionVariableCS((c), (lock), INFINITE)
  #endif

	/** signal a condition change */
	#define condition_signal(c) WakeConditionVariable(c)

	/** signal a condition change */
	#define condition_broadcast(c) WakeAllConditionVariable(c)

	/** free a condition */
	#define condition_free(c)

	/** @macro to detach a thread */
	#define thread_detach(thread) CloseHandle(thread)

  #ifdef WIN_SRWLOCK
	/** slim reader/writer lock used as a mutex (like pthread_mutex on other systems; not recursive) */
	#define lock(c) AcquireSRWLockExclusive(c)
	#define unlock(c) ReleaseSRWLockExclusive(c)
	#define lock_init(c) InitializeSRWLock(c)
	#define lock_free(c) ((void) 0)
  #else
	/** @macro Lock a spinlock with a macro for genericity */
	#define lock(c) EnterCriticalSection(c)

	/** @macro unlock a mutex with a macro for genericity */
	#define unlock(c) LeaveCriticalSection(c)

	/** @macro Initialize a mutex with a macro for genericity. */
	#define lock_init(c) InitializeCriticalSection(c)

	/** @macro Initialize a mutex with a macro for genericity. */
	#define lock_free(c) DeleteCriticalSection(c)
  #endif

  #ifdef WIN_SPINLOCK
	/** Test-and-test-and-set spin lock (like pthread_spin_lock on other systems; not recursive). */
	static inline void win_spin_lock(volatile long *s)
	{
		while (_InterlockedExchange(s, 1)) {
			do YieldProcessor(); while (*s);
		}
	}

	static inline void win_spin_unlock(volatile long *s)
	{
    #if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
		_ReadWriteBarrier();	// x86 stores have release semantics
		*s = 0;
    #else
		_InterlockedExchange(s, 0);
    #endif
	}

	#define spin_lock(c) win_spin_lock(c)
	#define spin_unlock(c) win_spin_unlock(c)
	#define spin_init(c) (*(c) = 0)
	#define spin_free(c) ((void) 0)
  #else

	/** @macro Lock a spinlock with a macro for genericity */
	#define spin_lock(c) EnterCriticalSection(c)

	/** @macro unlock a mutex with a macro for genericity */
	#define spin_unlock(c) LeaveCriticalSection(c)

	/** @macro Initialize a mutex with a macro for genericity. */
	#define spin_init(c) InitializeCriticalSection(c)

	/** @macro Initialize a mutex with a macro for genericity. */
	#define spin_free(c) DeleteCriticalSection(c)
  #endif

#endif

bool thread_create(Thread*, void* (*f)(void*), void*);
void thread_join(Thread);
void thread_run_workers(void* (*f)(void*), void*, const size_t, const int, const bool, const bool);
void thread_set_cpu(Thread, int);
bool thread_cpu_bound(void);
Thread thread_self(void);

/** atomic addition */
static inline void atomic_add(volatile unsigned long long *value, long long i)
{
#if defined(__GNUC__)
	// (up to v4.5.5-nikque.15 a "lock xaddq" whose register, written back by xadd, was declared as an input)
	__atomic_fetch_add(value, i, __ATOMIC_RELAXED);
#elif defined(_MSC_VER)
	// (up to v4.5.5-nikque.37 under a name that nothing defines: the threads lost additions; only the statistics use it)
	InterlockedExchangeAdd64((volatile LONG64*) value, i);
#else
	*value += i;
#endif
}

void cpu(void);
int get_cpu_number(void);
unsigned long long get_physical_memory(void);

/*
 * Error management
 */

/**
 * @brief Display an error message as "FATAL_ERROR : file name : function name : line number : ..."
 * and abort the program.
 */
#define fatal_error(...) \
	do { \
		fprintf(stderr, "\nFATAL ERROR: %s : %s : %d : ", __FILE__, __func__, __LINE__); \
		if (errno) fprintf(stderr, "\terror #%d : %s", errno, strerror(errno)); \
		fputc('\n', stderr); \
		fprintf(stderr, __VA_ARGS__); \
		abort(); \
	} while (0)

/**
 * @brief Display an error message as "ERROR : filename : funcname : line number : ..."
 */
#define error(...) \
	do { \
		fprintf(stderr, "\nERROR: %s : %s : %d :", __FILE__, __func__, __LINE__); \
		if (errno) fprintf(stderr, " error #%d : %s", errno, strerror(errno)); \
		fputc('\n', stderr); \
		fprintf(stderr, __VA_ARGS__); \
		errno = 0; \
	} while (0)

/**
 * @brief Display a warning message as "WARNING : ... "
 */
#define warn(...) \
	do { \
		fprintf(stderr, "\nWARNING: "); \
		fprintf(stderr, __VA_ARGS__); \
	} while (0)

/**
 * @brief Display a message.
 */
#define info(...) if (options.info) { \
	fprintf(stderr, __VA_ARGS__); \
} else (void) 0

/**
 * @brief Display a message in cassio's "fenetre de rapport" .
 */
#define cassio_debug(...) if (options.debug_cassio) { \
	extern Log engine_log; \
	printf("DEBUG: "); \
	printf(__VA_ARGS__); \
	log_print(&engine_log, "DEBUG: "); \
	log_print(&engine_log, __VA_ARGS__);\
} else (void) 0


#ifndef NDEBUG
/**
 * @brief trace indicate if a piece of code is visited
 */
#define trace(...) do {\
	fprintf(stderr, "trace %s : %s : %d : ", __FILE__, __func__, __LINE__); \
	fprintf(stderr, __VA_ARGS__); \
} while (0)

/**
 * @brief Display a debuging message as "DEBUG : ... "
 */
#define debug(...) do { \
	fprintf(stderr, "\nDEBUG : "); \
	fprintf(stderr, __VA_ARGS__); \
} while (0)

#else
#define trace(...)
#define debug(...)
#endif

/**
 * @brief LogFile.
 */
typedef struct Log {
	FILE *f;
	Lock lock;
} Log;

/** @brief open a log file if allowed. */
#define log_open(l, file) if ((l)->f == NULL && file != NULL) { \
	lock_init(&(l)->lock); \
	(l)->f = fopen(file, "w"); \
} else (void) 0

/** @brief Close an opened log file. */
#define log_close(l) if ((l)->f) { \
	lock_free(&(l)->lock); \
	fclose((l)->f); \
	(l)->f = NULL; \
} else (void) 0

/** @brief Print into the log file */
#define log_print(l, ...) if ((l)->f) { \
	fprintf((l)->f, __VA_ARGS__); \
	fflush((l)->f); \
} else (void) 0

/** @brief Check if the log stream can be used */
#define log_is_open(l) ((l)->f != NULL)

/** @brief log a reception */
#define log_receive(l, title, ...)  if ((l)->f) { \
	fprintf((l)->f, "%s", title); \
	time_stamp((l)->f); \
	fprintf((l)->f, " <== "); \
	fprintf((l)->f, __VA_ARGS__); \
	fflush((l)->f); \
} else (void) 0

/** @brief log a sending */
#define log_send(l, title, ...)  if ((l)->f) { \
	fprintf((l)->f, "%s", title); \
	time_stamp((l)->f); \
	fprintf((l)->f, " ==> "); \
	fprintf((l)->f, __VA_ARGS__); \
	fflush((l)->f); \
} else (void) 0

/** hint to the CPU inside a loop that waits */
#if defined(_WIN32)
	#define cpu_pause() YieldProcessor()
#elif defined(__x86_64__) || defined(__i386__)
	#define cpu_pause() __builtin_ia32_pause()
#elif defined(__aarch64__)
	#define cpu_pause() __asm__ __volatile__("yield")
#else
	#define cpu_pause() ((void) 0)
#endif

/*
 * @brief return a CPU clock tick.
 *
 * @return a CPU clock tick.
 */
static inline unsigned long long cpu_click(void)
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
#elif defined(_M_ARM64) || defined(_M_ARM64EC)
	#include <intrin.h>
	return _ReadStatusReg(ARM64_CNTVCT_EL0);
#else
	return cpu_clock();
#endif
}

/** ATOMIC */
#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L && !defined(__STDC_NO_ATOMICS__)
	#define C11_ATOMICS
	#include <stdatomic.h>
	#define	ATOMIC	_Atomic
#else
	#define	ATOMIC	volatile
#endif

/** vzeroupper */
// AVX to SSE transition points checked with VC 19.52 d2vzeroupper- build and sde -ast.
#if defined(__AVX__) // && defined(_MSC_VER) // && d2vzeroupper-
	#define	MSC_VZEROUPPER	_mm256_zeroupper()
#else
	#define	MSC_VZEROUPPER
#endif

#endif // EDAX_UTIL_H
