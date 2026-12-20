/**
 * @file eval.h
 *
 * Evaluation function's header.
 *
 * @date 1998 - 2025
 * @author Richard Delorme
 * @version 4.5
 */

#ifndef EDAX_EVAL_H
#define EDAX_EVAL_H

#include "bit.h"

/** number of features */
enum { EVAL_N_FEATURE = 47 };

/**
 * struct Eval
 * @brief evaluation function
 */
typedef union {
	unsigned short us[48];
	unsigned long long ull[12];	// SWAR
#ifdef __ARM_NEON
	int16x8_t v8[6];
#elif defined(hasSSE2) || defined(USE_MSVC_X86)
	__m128i	v8[6];
#endif
#ifdef __AVX2__
	__m256i	v16[3];
#endif
} EVAL_FEATURE_V;

typedef struct Eval {
	EVAL_FEATURE_V feature;                       /**!< discs' features (48*2) */
	V4DI full_lines;                              /**< full lines (4*8) (4.5.7) */
	int n_empties;                                /**< number of empty squares (4) */
	unsigned int parity;                          /**< parity (4) */
} Eval;

struct Board;
struct Move;

/** unpacked weights */
// enum { EVAL_N_WEIGHT = 226315 };
// [0] for even ply, [1] for odd, interleaved for aligned VPGATHERDD access (4.5.5)
// #define EVAL_WEIGHT_UNPACK
#ifdef EVAL_WEIGHT_UNPACK
#define	EVAL_WEIGHT_ELEMENT	int
#else
#define	EVAL_WEIGHT_ELEMENT	short
#endif
typedef struct Eval_weight {
	EVAL_WEIGHT_ELEMENT	S0[2];
	EVAL_WEIGHT_ELEMENT	C9[19683][2];
	EVAL_WEIGHT_ELEMENT	C10[59049][2];
	EVAL_WEIGHT_ELEMENT	S100[59049][2];
	EVAL_WEIGHT_ELEMENT	S101[59049][2];
	EVAL_WEIGHT_ELEMENT	S8x4[6561*4][2];
	EVAL_WEIGHT_ELEMENT	S7654[2187+729+243+81][2];
} Eval_weight;

/** number of plies */
#define EVAL_WEIGHT_REDUCTION
#ifdef EVAL_WEIGHT_REDUCTION
enum { EVAL_N_PLY = 54, EVAL_N_2PLY = 54 / 2, EVAL_2PLY_MIN = 1 };	// for 2..53, reduce 4.5MB
#else
enum { EVAL_N_PLY = 61, EVAL_N_2PLY = 62 / 2, EVAL_2PLY_MIN = 0 };
#endif
extern Eval_weight (*EVAL_WEIGHT)[EVAL_N_2PLY - EVAL_2PLY_MIN];	// interleaved


/* function declaration */
void eval_open(const char*);
void eval_close(void);
// void eval_init(Eval*);
// void eval_free(Eval*);
void eval_set(Eval*, const struct Board*);
void eval_restore(Eval*, const struct Move*);
void eval_pass(Eval*);

int accumulate_eval_cpu(int, Eval*);
#ifdef __AVX2__
	int accumulate_eval_gather(int, Eval*);
  #ifdef __AVX512VL__
	int accumulate_eval_gather512(int, Eval*);
	// #define accumulate_eval(ply,eval)	((options.use_gather > 1) ? accumulate_eval_gather512((ply), (eval)) :\
	//	((options.use_gather == 1) ? accumulate_eval_gather((ply), (eval)) : accumulate_eval_cpu((ply), (eval))))
  #else
	// #define accumulate_eval(ply,eval)	((options.use_gather >= 1) ? accumulate_eval_gather((ply), (eval)) : accumulate_eval_cpu((ply), (eval)))
  #endif
#else
	// #define accumulate_eval(ply,eval)	accumulate_eval_cpu((ply), (eval))
#endif

double eval_sigma(const int, const int, const int);
double probcut_sigma(const int, const int, const int);

#if defined(hasSSE2) || defined(__ARM_NEON) || defined(USE_MSVC_X86) || defined(ANDROID)
	void eval_update_sse(int, unsigned long long, Eval *, const Eval *);
#endif
#if defined(hasSSE2) || defined(__ARM_NEON)
	#define	eval_update(x, f, eval)	eval_update_sse(x, f, eval, eval)
	#define	eval_update_leaf(x, f, eval_out, eval_in)	eval_update_sse(x, f, eval_out, eval_in)
#else
	void eval_update(int, unsigned long long, Eval*);
	void eval_update_leaf(int, unsigned long long, Eval*, const Eval*);
#endif
#ifdef __AVX512VL__
	void eval_update_avx512(int, unsigned long long, Eval *, const Eval *);
#endif

#endif

