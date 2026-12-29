/**
 * @file settings.h
 *
 * Various macro / constants to control algorithm usage.
 *
 * @date 1998 - 2026
 * @author Richard Delorme
 * @version 4.5
 */


#ifndef EDAX_SETTINGS_H
#define EDAX_SETTINGS_H

#include <stdbool.h>

#define MOVE_GENERATOR_KINDERGARTEN 1	// 31.1Mnps
#define MOVE_GENERATOR_32 2		// 31.3Mnps	// best for 32bit X86
#define MOVE_GENERATOR_ROXANE 3		// 29.0Mnps
#define MOVE_GENERATOR_CARRY 4		// 32.6Mnps
#define MOVE_GENERATOR_BITSCAN 5	// 32.7Mnps	// 12.8Mnps@Graviton3
#define MOVE_GENERATOR_LZCNT 6				// 12.5Mnps@Graviton3
#define MOVE_GENERATOR_SSE 7		// 34.4Mnps	// best for generic X86-64
#define MOVE_GENERATOR_SSE_ACEPCK 8
#define MOVE_GENERATOR_AVX 9		// 34.7Mnps	// best for X86-64-v3
#define MOVE_GENERATOR_AVXGFNI	10
#define MOVE_GENERATOR_AVX512 11
#define MOVE_GENERATOR_NEON 12				// 12.4Mnps@Graviton3
#define MOVE_GENERATOR_SVE 13				// 12.2Mnps@Graviton3

#define COUNT_LAST_FLIP_KINDERGARTEN 1	// SIMULLASTFLIP	// 33.5Mnps
#define COUNT_LAST_FLIP_32 2		// SIMULLASTFLIP	// 33.1Mnps
#define COUNT_LAST_FLIP_CARRY 3		// LASTFLIP_LOWCUT	// 33.8Mnps
#define COUNT_LAST_FLIP_BITSCAN 4	// LASTFLIP_LOWCUT	// 33.9Mnps	// 36.7Mnps@armv8
#define COUNT_LAST_FLIP_BMI 5		// LASTFLIP_LOWCUT
#define COUNT_LAST_FLIP_PLAIN 6		// SIMULLASTFLIP	// 33.3Mnps
#define COUNT_LAST_FLIP_BMI2 7		// SIMULLASTFLIP	// 34.7Mnps	// slow on old AMD
#define COUNT_LAST_FLIP_SSE 8		// SIMULLASTFLIP [LASTFLIP_HIGHCUT] [LASTFLIP_LOWCUT] [AVX512_PREFER512]	// 34.7Mnps
#define COUNT_LAST_FLIP_AVX_PPFILL 9	// LASTFLIP_LOWCUT [LASTFLIP_HIGHCUT]
#define COUNT_LAST_FLIP_AVX512 10	// SIMULLASTFLIP [LASTFLIP_HIGHCUT] [LASTFLIP_LOWCUT] [AVX512_PREFER512]
#define COUNT_LAST_FLIP_NEON 11		// SIMULLASTFLIP [LASTFLIP_LOWCUT]	// 31.0Mnps@armv8
#define COUNT_LAST_FLIP_SVE 12		// SIMULLASTFLIP [LASTFLIP_LOWCUT]

/**move generation. */
#ifndef MOVE_GENERATOR
  #ifdef __AVX512VL__
	#define MOVE_GENERATOR MOVE_GENERATOR_AVX512
  #elif defined(__AVX2__)
	#define MOVE_GENERATOR MOVE_GENERATOR_AVX
  #elif defined(__SSE2__) || defined(_M_X64) || defined(hasSSE2)
	#define MOVE_GENERATOR MOVE_GENERATOR_SSE
  #elif defined(__ARM_FEATURE_SVE) && (__ARM_FEATURE_SVE_BITS > 128)
	#define MOVE_GENERATOR MOVE_GENERATOR_SVE
  #elif defined(__aarch64__) || defined(_M_ARM64)
	#define MOVE_GENERATOR MOVE_GENERATOR_BITSCAN
  #else
	#define MOVE_GENERATOR MOVE_GENERATOR_32
  #endif
#endif
#ifndef COUNT_LAST_FLIP
  #ifdef __AVX512VL__
    #if defined(LASTFLIP_HIGHCUT) || defined(LASTFLIP_LOWCUT)
	#define COUNT_LAST_FLIP COUNT_LAST_FLIP_AVX512
    #else
	#define COUNT_LAST_FLIP COUNT_LAST_FLIP_BMI2
    #endif
  #elif defined(__SSE2__) || defined(_M_X64) || defined(hasSSE2)
	#define COUNT_LAST_FLIP COUNT_LAST_FLIP_SSE
  #elif defined(__aarch64__) || defined(_M_ARM64)
	#define COUNT_LAST_FLIP COUNT_LAST_FLIP_BITSCAN
  #else
	#define COUNT_LAST_FLIP COUNT_LAST_FLIP_32
  #endif
#endif

/** SOLID usage */
// Node decrease is just 0.1% in this implementation.
// #define USE_SOLID

/** transposition cutoff usage. */
#define USE_TC true

/** stability cutoff usage. */
#define USE_SC true

/** enhanced transposition cutoff usage. */
#define USE_ETC true

/** skip enhanced stability cutoff if edges and full lines are same. */
// #define USE_ESC_SKIP

/** probcut usage. */
#define USE_PROBCUT true

/** Use recursive probcut */
#define USE_RECURSIVE_PROBCUT true

/** limit recursive probcut level */
#define LIMIT_RECURSIVE_PROBCUT(x) x

/** kogge-stone parallel prefix algorithm usage.
 *  0 -> none, 1 -> move generator, 2 -> stability, 3 -> both.
 */
#define KOGGE_STONE 2

/** 1 stage parallel prefix algorithm usage.
 *  0 -> none, 1 -> move generator, 2 -> stability, 3 -> both.
 */
#define PARALLEL_PREFIX 1

#if (KOGGE_STONE & PARALLEL_PREFIX)
	#error "usage of 2 incompatible algorithms"
#endif

/** Internal Iterative Deepening. */
#define USE_IID false

/** Use previous search result */
#define USE_PREVIOUS_SEARCH true

/** Allow type puning */
#define USE_TYPE_PUNING

/** Hash-n-way. */
#define HASH_N_WAY 4

/** PV extension (solve PV alone sooner) */
#define USE_PV_EXTENSION true

/** hash align */
#define HASH_ALIGNED 1

/** Thread local hash table size per thread (in number of bits) */
#ifdef THREAD_LOCAL_HASH_BITS
#define THREAD_LOCAL_HASH_SIZE THREAD_LOCAL_HASH_BITS
#else
#define THREAD_LOCAL_HASH_SIZE 9
#endif

/** Endgame search at 5 and 6 empties (v4.5.5-nikque.32, ideas from KUROOBI, MIT): a quadrant's only empty is played
 * first, and a thread-local 1-way hash is probed */
#ifndef ENDGAME_LONE_FIRST
#define ENDGAME_LONE_FIRST 1
#endif
#ifndef ENDGAME_HASH56
#define ENDGAME_HASH56 1
#endif

/** Thread local hash size per thread for 4 empties (in number of bits; with ENDGAME_HASH4) */
#ifdef THREAD_LOCAL_HASH4_BITS
#define THREAD_LOCAL_HASH4_SIZE THREAD_LOCAL_HASH4_BITS
#else
#define THREAD_LOCAL_HASH4_SIZE 9
#endif

/** Thread local hash size per thread for 5 and 6 empties (in number of bits; with ENDGAME_HASH56) */
#ifdef THREAD_LOCAL_HASH56_BITS
#define THREAD_LOCAL_HASH56_SIZE THREAD_LOCAL_HASH56_BITS
#else
#define THREAD_LOCAL_HASH56_SIZE 9
#endif

/** Swith from endgame to shallow search (faster but less node efficient) at this depth. */
#define DEPTH_TO_SHALLOW_SEARCH 6

/** Use lock-free thread local hash (before DEPTH_TO_SHALLOW_SEARCH) */
#define DEPTH_TO_USE_LOCAL_HASH 10

/** Switch from midgame to endgame search (faster but less node efficient) at this depth. */
#define DEPTH_MIDGAME_TO_ENDGAME 15

/** Switch from midgame result (evaluated score) to endgame result (exact score) at this number of empties. */
#define ITERATIVE_MIN_EMPTIES 10

/** Store bestmoves in the pv_hash up to this height. */
#define PV_HASH_HEIGHT 5

/** Try ETC down to this depth. */
#define ETC_MIN_DEPTH 5

/** bound for usefull move sorting */
#define SORT_ALPHA_DELTA 8

/** Try Node splitting (for parallel search) down to that depth. */
#define SPLIT_MIN_DEPTH 8

/** Stop Node splitting (for parallel search) when few move remains.  */
#define SPLIT_MIN_MOVES_TODO 4

/** Stop Node splitting (for parallel search) after a few splitting.  */
#define SPLIT_MAX_SLAVES 3

/** Branching factor (to adjust alloted time). */
#define BRANCHING_FACTOR 2.0

/** Parallelisable work. */
#define SMP_W 49.0

/** Critical time. */
#define SMP_C 1.0

/** Fast perft */
#define  FAST_PERFT true

/** multi_pv depth */
#define MULTIPV_DEPTH 10

#endif /* EDAX_SETTINGS_H */
