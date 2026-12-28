/**
 * @file eval_sse.c
 *
 * SSE/AVX translation of some eval.c functions
 *
 * @date 2018 - 2026
 * @author Toshihiko Okuhara
 * @version 4.5
 */

#include <assert.h>

#include "bit.h"
#include "board.h"
#include "move.h"
#include "eval.h"
#include "search.h"

#if defined(__ARM_NEON) && defined(__ARM_FEATURE_SVE)
#include <arm_sve.h>
#endif

extern const EVAL_FEATURE_V EVAL_FEATURE[65];
extern const EVAL_FEATURE_V EVAL_FEATURE_all_opponent;

#ifdef __ARM_NEON
#define __m128i		int16x8_t
#define	_mm_add_epi16	vaddq_s16
#define _mm_sub_epi16	vsubq_s16
#define _mm_slli_epi16	vshlq_n_s16
#endif
#ifdef __ARM_FEATURE_SVE
#include "arm_sve.h"
#endif

#ifdef __AVX512VL__
void eval_update_avx512(int x, unsigned long long f, Eval *eval_out, const Eval *eval_in)
{
	__mmask32 even_empties = (eval_in->n_empties & 1) - 1;	// all set for even
	__m512i	ef01 = _mm512_loadu_si512(EVAL_FEATURE[x].v16);
	__m256i	ef2 = EVAL_FEATURE[x].v16[2];
	__m512i	f01 = _mm512_sub_epi16(_mm512_loadu_si512(eval_in->feature.v16), ef01);
	__m256i	f2 = _mm256_sub_epi16(eval_in->feature.v16[2], ef2);
	f01 = _mm512_mask_sub_epi16(f01, even_empties, f01, ef01);
	f2 = _mm256_mask_sub_epi16(f2, (__mmask16) even_empties, f2, ef2);

	f01 = _mm512_mask_sub_epi16(f01, even_empties, _mm512_setzero_si512(), f01);	// neg for even
	f2 = _mm256_mask_sub_epi16(f2, (__mmask16) even_empties, _mm256_setzero_si256(), f2);
	foreach_bit (x, f) {
		f01 = _mm512_add_epi16(f01, _mm512_loadu_si512(EVAL_FEATURE[x].v16));
		f2 = _mm256_add_epi16(f2, EVAL_FEATURE[x].v16[2]);
	}
	f01 = _mm512_mask_sub_epi16(f01, even_empties, _mm512_setzero_si512(), f01);
	f2 = _mm256_mask_sub_epi16(f2, (__mmask16) even_empties, _mm256_setzero_si256(), f2);

	_mm512_storeu_si512(eval_out->feature.v16, f01);
	eval_out->feature.v16[2] = f2;
}
#endif

#if defined(hasSSE2) || defined(__ARM_NEON) || defined(USE_MSVC_X86)
void eval_update_sse(int x, unsigned long long f, Eval *eval_out, const Eval *eval_in)
{
  #ifdef __AVX512VL__
    #ifdef AVX512_PREFER512
	eval_update_avx512(x, f, eval_out, eval_in);

    #else
	__mmask16 even_empties = (eval_in->n_empties & 1) - 1;	// all set for even
	__m256i	ef0 = EVAL_FEATURE[x].v16[0];
	__m256i	ef1 = EVAL_FEATURE[x].v16[1];
	__m256i	ef2 = EVAL_FEATURE[x].v16[2];
	__m256i	f0 = _mm256_sub_epi16(eval_in->feature.v16[0], ef0);
	__m256i	f1 = _mm256_sub_epi16(eval_in->feature.v16[1], ef1);
	__m256i	f2 = _mm256_sub_epi16(eval_in->feature.v16[2], ef2);
	f0 = _mm256_mask_sub_epi16(f0, even_empties, f0, ef0);
	f1 = _mm256_mask_sub_epi16(f1, even_empties, f1, ef1);
	f2 = _mm256_mask_sub_epi16(f2, even_empties, f2, ef2);

	f0 = _mm256_mask_sub_epi16(f0, even_empties, _mm256_setzero_si256(), f0);	// neg for even
	f1 = _mm256_mask_sub_epi16(f1, even_empties, _mm256_setzero_si256(), f1);
	f2 = _mm256_mask_sub_epi16(f2, even_empties, _mm256_setzero_si256(), f2);
	foreach_bit (x, f) {
		f0 = _mm256_add_epi16(f0, EVAL_FEATURE[x].v16[0]);
		f1 = _mm256_add_epi16(f1, EVAL_FEATURE[x].v16[1]);
		f2 = _mm256_add_epi16(f2, EVAL_FEATURE[x].v16[2]);
	}
	eval_out->feature.v16[0] = _mm256_mask_sub_epi16(f0, even_empties, _mm256_setzero_si256(), f0);
	eval_out->feature.v16[1] = _mm256_mask_sub_epi16(f1, even_empties, _mm256_setzero_si256(), f1);
	eval_out->feature.v16[2] = _mm256_mask_sub_epi16(f2, even_empties, _mm256_setzero_si256(), f2);
    #endif

  #elif defined(__AVX2__)
	static const unsigned short even_empties_tbl[2] = { 0xffff, 0 };
	__m256i even_empties_mask = _mm256_set1_epi16(even_empties_tbl[eval_in->n_empties & 1]);
	__m256i	ef0 = EVAL_FEATURE[x].v16[0];
	__m256i	ef1 = EVAL_FEATURE[x].v16[1];
	__m256i	ef2 = EVAL_FEATURE[x].v16[2];
	__m256i	f0 = _mm256_sub_epi16(eval_in->feature.v16[0], ef0);
	__m256i	f1 = _mm256_sub_epi16(eval_in->feature.v16[1], ef1);
	__m256i	f2 = _mm256_sub_epi16(eval_in->feature.v16[2], ef2);
	f0 = _mm256_sub_epi16(f0, _mm256_and_si256(ef0, even_empties_mask));
	f1 = _mm256_sub_epi16(f1, _mm256_and_si256(ef1, even_empties_mask));
	f2 = _mm256_sub_epi16(f2, _mm256_and_si256(ef2, even_empties_mask));

	f0 = _mm256_xor_si256(f0, even_empties_mask);	// 1's complement for even
	f1 = _mm256_xor_si256(f1, even_empties_mask);
	f2 = _mm256_xor_si256(f2, even_empties_mask);
	foreach_bit (x, f) {
		f0 = _mm256_add_epi16(f0, EVAL_FEATURE[x].v16[0]);
		f1 = _mm256_add_epi16(f1, EVAL_FEATURE[x].v16[1]);
		f2 = _mm256_add_epi16(f2, EVAL_FEATURE[x].v16[2]);
	}
	eval_out->feature.v16[0] = _mm256_xor_si256(f0, even_empties_mask);
	eval_out->feature.v16[1] = _mm256_xor_si256(f1, even_empties_mask);
	eval_out->feature.v16[2] = _mm256_xor_si256(f2, even_empties_mask);

  #else
    #ifdef __ARM_FEATURE_SVE
	if (svcnth() >= 16) {	// SVE256, use Neon if svcnth() < 16
		svbool_t	pg = svptrue_pat_b16(SV_VL16);
		svbool_t	pge = (eval_in->n_empties & 1) ? svpfalse_b() : svptrue_pat_b16(SV_VL16);
		svuint16_t	ef0 = svld1_u16(pg, EVAL_FEATURE[x].us);
		svuint16_t	ef1 = svld1_u16(pg, EVAL_FEATURE[x].us + 16);
		svuint16_t	ef2 = svld1_u16(pg, EVAL_FEATURE[x].us + 32);
		svuint16_t	f0 = svsub_u16_x(pg, svld1_u16(pg, eval_in->feature.us), ef0);
		svuint16_t	f1 = svsub_u16_x(pg, svld1_u16(pg, eval_in->feature.us + 16), ef1);
		svuint16_t	f2 = svsub_u16_x(pg, svld1_u16(pg, eval_in->feature.us + 32), ef2);
		f0 = svsub_u16_x(pge, f0, ef0);
		f1 = svsub_u16_x(pge, f1, ef1);
		f2 = svsub_u16_x(pge, f2, ef2);

		f0 = svreinterpret_u16_s16(svneg_s16_x(pge, svreinterpret_s16_u16(f0)));
		f1 = svreinterpret_u16_s16(svneg_s16_x(pge, svreinterpret_s16_u16(f1)));
		f2 = svreinterpret_u16_s16(svneg_s16_x(pge, svreinterpret_s16_u16(f2)));
		foreach_bit (x, f) {
			f0 = svadd_u16_x(pg, f0, svld1_u16(pg, EVAL_FEATURE[x].us));
			f1 = svadd_u16_x(pg, f1, svld1_u16(pg, EVAL_FEATURE[x].us + 16));
			f2 = svadd_u16_x(pg, f2, svld1_u16(pg, EVAL_FEATURE[x].us + 32));
		}
		f0 = svreinterpret_u16_s16(svneg_s16_x(pge, svreinterpret_s16_u16(f0)));
		f1 = svreinterpret_u16_s16(svneg_s16_x(pge, svreinterpret_s16_u16(f1)));
		f2 = svreinterpret_u16_s16(svneg_s16_x(pge, svreinterpret_s16_u16(f2)));

		svst1_u16(pg, eval_out->feature.us, f0);
		svst1_u16(pg, eval_out->feature.us + 16, f1);
		svst1_u16(pg, eval_out->feature.us + 32, f2);
		return;
	}
    #endif

	__m128i	f0 = eval_in->feature.v8[0];
	__m128i	f1 = eval_in->feature.v8[1];
	__m128i	f2 = eval_in->feature.v8[2];
	__m128i	f3 = eval_in->feature.v8[3];
	__m128i	f4 = eval_in->feature.v8[4];
	__m128i	f5 = eval_in->feature.v8[5];

	if (eval_in->n_empties & 1) {
		f0 = _mm_sub_epi16(f0, EVAL_FEATURE[x].v8[0]);
		f1 = _mm_sub_epi16(f1, EVAL_FEATURE[x].v8[1]);
		f2 = _mm_sub_epi16(f2, EVAL_FEATURE[x].v8[2]);
		f3 = _mm_sub_epi16(f3, EVAL_FEATURE[x].v8[3]);
		f4 = _mm_sub_epi16(f4, EVAL_FEATURE[x].v8[4]);
		f5 = _mm_sub_epi16(f5, EVAL_FEATURE[x].v8[5]);

		foreach_bit (x, f) {
			f0 = _mm_add_epi16(f0, EVAL_FEATURE[x].v8[0]);
			f1 = _mm_add_epi16(f1, EVAL_FEATURE[x].v8[1]);
			f2 = _mm_add_epi16(f2, EVAL_FEATURE[x].v8[2]);
			f3 = _mm_add_epi16(f3, EVAL_FEATURE[x].v8[3]);
			f4 = _mm_add_epi16(f4, EVAL_FEATURE[x].v8[4]);
			f5 = _mm_add_epi16(f5, EVAL_FEATURE[x].v8[5]);
		}

	} else {
		f0 = _mm_sub_epi16(f0, _mm_slli_epi16(EVAL_FEATURE[x].v8[0], 1));
		f1 = _mm_sub_epi16(f1, _mm_slli_epi16(EVAL_FEATURE[x].v8[1], 1));
		f2 = _mm_sub_epi16(f2, _mm_slli_epi16(EVAL_FEATURE[x].v8[2], 1));
		f3 = _mm_sub_epi16(f3, _mm_slli_epi16(EVAL_FEATURE[x].v8[3], 1));
		f4 = _mm_sub_epi16(f4, _mm_slli_epi16(EVAL_FEATURE[x].v8[4], 1));
		f5 = _mm_sub_epi16(f5, _mm_slli_epi16(EVAL_FEATURE[x].v8[5], 1));

		foreach_bit (x, f) {
			f0 = _mm_sub_epi16(f0, EVAL_FEATURE[x].v8[0]);
			f1 = _mm_sub_epi16(f1, EVAL_FEATURE[x].v8[1]);
			f2 = _mm_sub_epi16(f2, EVAL_FEATURE[x].v8[2]);
			f3 = _mm_sub_epi16(f3, EVAL_FEATURE[x].v8[3]);
			f4 = _mm_sub_epi16(f4, EVAL_FEATURE[x].v8[4]);
			f5 = _mm_sub_epi16(f5, EVAL_FEATURE[x].v8[5]);
		}
	}

	eval_out->feature.v8[0] = f0;
	eval_out->feature.v8[1] = f1;
	eval_out->feature.v8[2] = f2;
	eval_out->feature.v8[3] = f3;
	eval_out->feature.v8[4] = f4;
	eval_out->feature.v8[5] = f5;
  #endif
}

#else	// SSE dispatch (Eval may not be aligned)

#include <emmintrin.h>

/*
 * The SSE2 version of a build that does not assume SSE2 (USE_GAS_X86), chosen when the CPU has it.
 * Up to v4.5.5-nikque.15 it was written as separate asm statements that kept their values in xmm2-xmm7 from one
 * statement to the next, and stored eval_out through input operands: the compiler is told nothing of that, and
 * may use these registers, or the memory, in between. The intrinsics let it know.
 */
__attribute__((target("sse2")))
void eval_update_sse(int x, unsigned long long f, Eval *eval_out, const Eval *eval_in)
{
	__m128i	f0 = _mm_loadu_si128((const __m128i *) &eval_in->feature.us[0]);
	__m128i	f1 = _mm_loadu_si128((const __m128i *) &eval_in->feature.us[8]);
	__m128i	f2 = _mm_loadu_si128((const __m128i *) &eval_in->feature.us[16]);
	__m128i	f3 = _mm_loadu_si128((const __m128i *) &eval_in->feature.us[24]);
	__m128i	f4 = _mm_loadu_si128((const __m128i *) &eval_in->feature.us[32]);
	__m128i	f5 = _mm_loadu_si128((const __m128i *) &eval_in->feature.us[40]);
	#define	EVAL_FEATURE_SSE(x, i)	_mm_loadu_si128((const __m128i *) &EVAL_FEATURE[x].us[(i) * 8])

	if (eval_in->n_empties & 1) {
		f0 = _mm_sub_epi16(f0, EVAL_FEATURE_SSE(x, 0));
		f1 = _mm_sub_epi16(f1, EVAL_FEATURE_SSE(x, 1));
		f2 = _mm_sub_epi16(f2, EVAL_FEATURE_SSE(x, 2));
		f3 = _mm_sub_epi16(f3, EVAL_FEATURE_SSE(x, 3));
		f4 = _mm_sub_epi16(f4, EVAL_FEATURE_SSE(x, 4));
		f5 = _mm_sub_epi16(f5, EVAL_FEATURE_SSE(x, 5));

		foreach_bit (x, f) {
			f0 = _mm_add_epi16(f0, EVAL_FEATURE_SSE(x, 0));
			f1 = _mm_add_epi16(f1, EVAL_FEATURE_SSE(x, 1));
			f2 = _mm_add_epi16(f2, EVAL_FEATURE_SSE(x, 2));
			f3 = _mm_add_epi16(f3, EVAL_FEATURE_SSE(x, 3));
			f4 = _mm_add_epi16(f4, EVAL_FEATURE_SSE(x, 4));
			f5 = _mm_add_epi16(f5, EVAL_FEATURE_SSE(x, 5));
		}

	} else {
		f0 = _mm_sub_epi16(f0, _mm_slli_epi16(EVAL_FEATURE_SSE(x, 0), 1));
		f1 = _mm_sub_epi16(f1, _mm_slli_epi16(EVAL_FEATURE_SSE(x, 1), 1));
		f2 = _mm_sub_epi16(f2, _mm_slli_epi16(EVAL_FEATURE_SSE(x, 2), 1));
		f3 = _mm_sub_epi16(f3, _mm_slli_epi16(EVAL_FEATURE_SSE(x, 3), 1));
		f4 = _mm_sub_epi16(f4, _mm_slli_epi16(EVAL_FEATURE_SSE(x, 4), 1));
		f5 = _mm_sub_epi16(f5, _mm_slli_epi16(EVAL_FEATURE_SSE(x, 5), 1));

		foreach_bit (x, f) {
			f0 = _mm_sub_epi16(f0, EVAL_FEATURE_SSE(x, 0));
			f1 = _mm_sub_epi16(f1, EVAL_FEATURE_SSE(x, 1));
			f2 = _mm_sub_epi16(f2, EVAL_FEATURE_SSE(x, 2));
			f3 = _mm_sub_epi16(f3, EVAL_FEATURE_SSE(x, 3));
			f4 = _mm_sub_epi16(f4, EVAL_FEATURE_SSE(x, 4));
			f5 = _mm_sub_epi16(f5, EVAL_FEATURE_SSE(x, 5));
		}
	}
	#undef	EVAL_FEATURE_SSE

	_mm_storeu_si128((__m128i *) &eval_out->feature.us[0], f0);
	_mm_storeu_si128((__m128i *) &eval_out->feature.us[8], f1);
	_mm_storeu_si128((__m128i *) &eval_out->feature.us[16], f2);
	_mm_storeu_si128((__m128i *) &eval_out->feature.us[24], f3);
	_mm_storeu_si128((__m128i *) &eval_out->feature.us[32], f4);
	_mm_storeu_si128((__m128i *) &eval_out->feature.us[40], f5);
}

#endif // hasSSE2

#if defined(hasSSE2) || (defined(__ARM_NEON) && !defined(DISPATCH_NEON))

/**
 * @brief Set up evaluation features from a board.
 *
 * @param eval  Evaluation function.
 * @param board Board to setup features from.
 */
void eval_set(Eval *eval, const Board *board)
{
	int x;
	unsigned long long b = (eval->n_empties & 1) ? board->opponent : board->player;
  #if defined(__AVX512F__) && defined(AVX512_PREFER512)
	__m512i	f01 = _mm512_loadu_si512(EVAL_FEATURE_all_opponent.v16);
	__m256i	f2 = EVAL_FEATURE_all_opponent.v16[2];

	foreach_bit (x, b) {
		f01 = _mm512_sub_epi16(f01, _mm512_loadu_si512(EVAL_FEATURE[x].v16));
		f2 = _mm256_sub_epi16(f2, EVAL_FEATURE[x].v16[2]);
	}

	b = ~(board->opponent | board->player);
	foreach_bit (x, b) {
		f01 = _mm512_add_epi16(f01, _mm512_loadu_si512(EVAL_FEATURE[x].v16));
		f2 = _mm256_add_epi16(f2, EVAL_FEATURE[x].v16[2]);
	}
	_mm512_storeu_si512(eval->feature.v16, f01);
	eval->feature.v16[2] = f2;

  #elif defined(__AVX2__)
	__m256i	f0 = EVAL_FEATURE_all_opponent.v16[0];
	__m256i	f1 = EVAL_FEATURE_all_opponent.v16[1];
	__m256i	f2 = EVAL_FEATURE_all_opponent.v16[2];

	foreach_bit (x, b) {
		f0 = _mm256_sub_epi16(f0, EVAL_FEATURE[x].v16[0]);
		f1 = _mm256_sub_epi16(f1, EVAL_FEATURE[x].v16[1]);
		f2 = _mm256_sub_epi16(f2, EVAL_FEATURE[x].v16[2]);
	}

	b = ~(board->opponent | board->player);
	foreach_bit (x, b) {
		f0 = _mm256_add_epi16(f0, EVAL_FEATURE[x].v16[0]);
		f1 = _mm256_add_epi16(f1, EVAL_FEATURE[x].v16[1]);
		f2 = _mm256_add_epi16(f2, EVAL_FEATURE[x].v16[2]);
	}
	eval->feature.v16[0] = f0;
	eval->feature.v16[1] = f1;
	eval->feature.v16[2] = f2;

  #else
    #ifdef __ARM_FEATURE_SVE
	if (svcnth() >= 16) {	// SVE256, use Neon for svcnth() < 16
		svbool_t	pg = svptrue_pat_b16(SV_VL16);
		svuint16_t	f0 = svld1_u16(pg, EVAL_FEATURE_all_opponent.us);
		svuint16_t	f1 = svld1_u16(pg, EVAL_FEATURE_all_opponent.us + 16);
		svuint16_t	f2 = svld1_u16(pg, EVAL_FEATURE_all_opponent.us + 32);

		foreach_bit (x, b) {
			f0 = svsub_u16_x(pg, f0, svld1_u16(pg, EVAL_FEATURE[x].us));
			f1 = svsub_u16_x(pg, f1, svld1_u16(pg, EVAL_FEATURE[x].us + 16));
			f2 = svsub_u16_x(pg, f2, svld1_u16(pg, EVAL_FEATURE[x].us + 32));
		}

		b = ~(board->opponent | board->player);
		foreach_bit (x, b) {
			f0 = svadd_u16_x(pg, f0, svld1_u16(pg, EVAL_FEATURE[x].us));
			f1 = svadd_u16_x(pg, f1, svld1_u16(pg, EVAL_FEATURE[x].us + 16));
			f2 = svadd_u16_x(pg, f2, svld1_u16(pg, EVAL_FEATURE[x].us + 32));
		}

		svst1_u16(pg, eval->feature.us, f0);
		svst1_u16(pg, eval->feature.us + 16, f1);
		svst1_u16(pg, eval->feature.us + 32, f2);
		return;
	}
    #endif

	__m128i	f0 = EVAL_FEATURE_all_opponent.v8[0];
	__m128i	f1 = EVAL_FEATURE_all_opponent.v8[1];
	__m128i	f2 = EVAL_FEATURE_all_opponent.v8[2];
	__m128i	f3 = EVAL_FEATURE_all_opponent.v8[3];
	__m128i	f4 = EVAL_FEATURE_all_opponent.v8[4];
	__m128i	f5 = EVAL_FEATURE_all_opponent.v8[5];

	foreach_bit (x, b) {
		f0 = _mm_sub_epi16(f0, EVAL_FEATURE[x].v8[0]);
		f1 = _mm_sub_epi16(f1, EVAL_FEATURE[x].v8[1]);
		f2 = _mm_sub_epi16(f2, EVAL_FEATURE[x].v8[2]);
		f3 = _mm_sub_epi16(f3, EVAL_FEATURE[x].v8[3]);
		f4 = _mm_sub_epi16(f4, EVAL_FEATURE[x].v8[4]);
		f5 = _mm_sub_epi16(f5, EVAL_FEATURE[x].v8[5]);
	}

	b = ~(board->opponent | board->player);
	foreach_bit (x, b) {
		f0 = _mm_add_epi16(f0, EVAL_FEATURE[x].v8[0]);
		f1 = _mm_add_epi16(f1, EVAL_FEATURE[x].v8[1]);
		f2 = _mm_add_epi16(f2, EVAL_FEATURE[x].v8[2]);
		f3 = _mm_add_epi16(f3, EVAL_FEATURE[x].v8[3]);
		f4 = _mm_add_epi16(f4, EVAL_FEATURE[x].v8[4]);
		f5 = _mm_add_epi16(f5, EVAL_FEATURE[x].v8[5]);
	}

	eval->feature.v8[0] = f0;
	eval->feature.v8[1] = f1;
	eval->feature.v8[2] = f2;
	eval->feature.v8[3] = f3;
	eval->feature.v8[4] = f4;
	eval->feature.v8[5] = f5;
  #endif
}
#endif // hasSSE2
