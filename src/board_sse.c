/**
 * @file board_sse.c
 *
 * SSE/AVX translation of some board.c functions
 *
 * @date 2014 - 2026
 * @author Toshihiko Okuhara
 * @version 4.5
 */

#include "bit.h"
#include "hash.h"
#include "board.h"

#if defined(ANDROID) && !defined(HAS_CPU_64) && !defined(hasSSE2)
bool	hasSSE2 = false;

void init_neon (void)
{
  #ifdef __arm__
	// Current Android NDK builds require NEON for armeabi-v7a.
	#ifdef __ARM_NEON
	#if (MOVE_GENERATOR == MOVE_GENERATOR_BITSCAN)
		extern unsigned long long (*flip_neon[66])(const unsigned long long, const unsigned long long);
		memcpy(flip, flip_neon, sizeof(flip_neon));
	#endif
		hasSSE2 = true;	// for eval_update_sse
	#endif
  #elif defined(__i386__)	// android x86 w/o SSE2 - uncommon and not tested
	int	cpuid_edx, cpuid_ecx;
	__asm__ (
		"movl	$1, %%eax\n\t"
		"cpuid"
	: "=d" (cpuid_edx), "=c" (cpuid_ecx) :: "%eax", "%ebx" );
	if ((cpuid_edx & 0x04000000u) != 0)
		hasSSE2 = true;
  #endif
}
#endif

/**
 * @brief SSE2 translation of board_symmetry
 *
 * @param board input board
 * @param sym symetric output board
 */
#ifdef hasSSE2

static __m128i vectorcall board_horizontal_mirror_sse(__m128i bb)
{
  #ifdef __GFNI__	// gfni (https://builders.intel.com/docs/networkbuilders/galois-field-new-instructions-gfni-technology-guide-1-1639042826.pdf)
	bb = _mm_gf2p8affine_epi64_epi8(bb, _mm_set1_epi64x(0x8040201008040201), 0);

  #elif defined(__SSSE3__) || defined(__AVX__)	// pshufb (cf. http://wm.ite.pl/articles/sse-popcount.html)
	const __m128i mask0F0F = _mm_set1_epi16(0x0F0F);
	const __m128i mbitrev  = _mm_set_epi8(15, 7, 11, 3, 13, 5, 9, 1, 14, 6, 10, 2, 12, 4, 8, 0);
	bb = _mm_or_si128(_mm_shuffle_epi8(mbitrev, _mm_and_si128(_mm_srli_epi64(bb, 4), mask0F0F)),
		_mm_slli_epi64(_mm_shuffle_epi8(mbitrev, _mm_and_si128(bb, mask0F0F)), 4));

  #else
	const __m128i mask0F0F = _mm_set1_epi16(0x0F0F);
	const __m128i mask5555 = _mm_set1_epi16(0x5555);
	const __m128i mask3333 = _mm_set1_epi16(0x3333);
	bb = _mm_or_si128(_mm_and_si128(_mm_srli_epi64(bb, 1), mask5555), _mm_slli_epi64(_mm_and_si128(bb, mask5555), 1));
	bb = _mm_or_si128(_mm_and_si128(_mm_srli_epi64(bb, 2), mask3333), _mm_slli_epi64(_mm_and_si128(bb, mask3333), 2));
	bb = _mm_or_si128(_mm_and_si128(_mm_srli_epi64(bb, 4), mask0F0F), _mm_slli_epi64(_mm_and_si128(bb, mask0F0F), 4));
  #endif
	return bb;
}

void board_horizontal_mirror(const Board *board, Board *sym)
{
	_mm_storeu_si128((__m128i *) sym, board_horizontal_mirror_sse(_mm_loadu_si128((__m128i *) board)));
}

static __m128i vectorcall board_vertical_mirror_sse(__m128i bb)
{
  #if defined(__SSSE3__) || defined(__AVX__)	// pshufb
	return _mm_shuffle_epi8(bb, _mm_set_epi8(8, 9, 10, 11, 12, 13, 14, 15, 0, 1, 2, 3, 4, 5, 6, 7));
  #else
	bb = _mm_or_si128(_mm_srli_epi16(bb, 8), _mm_slli_epi16(bb, 8));
	return _mm_shufflehi_epi16(_mm_shufflelo_epi16(bb, 0x1b), 0x1b);
  #endif
}

void board_vertical_mirror(const Board *board, Board *sym)
{
  #if defined(__SSSE3__) || defined(__AVX__) || !defined(HAS_CPU_64)
	_mm_storeu_si128((__m128i *) sym, board_vertical_mirror_sse(_mm_loadu_si128((__m128i *) board)));
  #else	// use BSWAP64
	sym->player = vertical_mirror(board->player);
	sym->opponent = vertical_mirror(board->opponent);
  #endif
}

static __m128i vectorcall board_transpose_sse(__m128i bb)
{
	const __m128i mask00AA = _mm_set1_epi16(0x00AA);
	const __m128i maskCCCC = _mm_set1_epi32(0x0000CCCC);
	const __m128i mask00F0 = _mm_set1_epi64x(0x00000000F0F0F0F0);
	__m128i tt = _mm_and_si128(_mm_xor_si128(bb, _mm_srli_epi64(bb, 7)), mask00AA);
	bb = _mm_xor_si128(_mm_xor_si128(bb, tt), _mm_slli_epi64(tt, 7));
	tt = _mm_and_si128(_mm_xor_si128(bb, _mm_srli_epi64(bb, 14)), maskCCCC);
	bb = _mm_xor_si128(_mm_xor_si128(bb, tt), _mm_slli_epi64(tt, 14));
	tt = _mm_and_si128(_mm_xor_si128(bb, _mm_srli_epi64(bb, 28)), mask00F0);
	bb = _mm_xor_si128(_mm_xor_si128(bb, tt), _mm_slli_epi64(tt, 28));
	return bb;
}

void board_transpose(const Board *board, Board *sym)
{
	_mm_storeu_si128((__m128i *) sym, board_transpose_sse(_mm_loadu_si128((__m128i *) board)));
}

void board_symmetry(const Board *board, const int s, Board *sym)
{
	__m128i	bb = _mm_loadu_si128((__m128i *) board);
	if (s & 1)
		bb = board_horizontal_mirror_sse(bb);
	if (s & 2)
		bb = board_vertical_mirror_sse(bb);
	if (s & 4)
		bb = board_transpose_sse(bb);

	_mm_storeu_si128((__m128i *) sym, bb);
	board_check(sym);
}

#elif defined(__ARM_NEON) && !defined(DISPATCH_NEON)

static uint64x2_t board_horizontal_mirror_neon(uint64x2_t bb)
{
  #ifdef HAS_CPU_64
	bb = vreinterpretq_u64_u8(vrbitq_u8(vreinterpretq_u8_u64(bb)));
  #else
	bb = vbslq_u64(vdupq_n_u64(0x5555555555555555), vshrq_n_u64(bb, 1), vshlq_n_u64(bb, 1));
	bb = vbslq_u64(vdupq_n_u64(0x3333333333333333), vshrq_n_u64(bb, 2), vshlq_n_u64(bb, 2));
	bb = vreinterpretq_u64_u8(vsliq_n_u8(vshrq_n_u8(vreinterpretq_u8_u64(bb), 4), vreinterpretq_u8_u64(bb), 4));
  #endif
	return bb;
}

void board_horizontal_mirror(const Board *board, Board *sym)
{
	vst1q_u64((uint64_t *) sym, board_horizontal_mirror_neon(vld1q_u64((uint64_t *) board)));
}

static uint64x2_t board_vertical_mirror_neon(uint64x2_t bb)
{
	return vreinterpretq_u64_u8(vrev64q_u8(vreinterpretq_u8_u64(bb)));
}

void board_vertical_mirror(const Board *board, Board *sym)
{
	vst1q_u64((uint64_t *) sym, board_vertical_mirror_neon(vld1q_u64((uint64_t *) board)));
}

static uint64x2_t board_transpose_neon(uint64x2_t bb)
{
	uint64x2_t tt = vandq_u64(veorq_u64(bb, vshrq_n_u64(bb, 7)), vdupq_n_u64(0x00AA00AA00AA00AA));
	bb = veorq_u64(veorq_u64(bb, tt), vshlq_n_u64(tt, 7));
	tt = vandq_u64(veorq_u64(bb, vshrq_n_u64(bb, 14)), vdupq_n_u64(0x0000CCCC0000CCCC));
	bb = veorq_u64(veorq_u64(bb, tt), vshlq_n_u64(tt, 14));
	tt = vandq_u64(veorq_u64(bb, vshrq_n_u64(bb, 28)), vdupq_n_u64(0x00000000F0F0F0F0));
	bb = veorq_u64(veorq_u64(bb, tt), vshlq_n_u64(tt, 28));
	return bb;
}

void board_transpose(const Board *board, Board *sym)
{
	vst1q_u64((uint64_t *) sym, board_transpose_neon(vld1q_u64((uint64_t *) board)));
}

void board_symmetry(const Board *board, const int s, Board *sym)
{
	uint64x2_t bb = vld1q_u64((uint64_t *) board);
	if (s & 1)
		bb = board_horizontal_mirror_neon(bb);
	if (s & 2)
		bb = board_vertical_mirror_neon(bb);
	if (s & 4)
		bb = board_transpose_neon(bb);

	vst1q_u64((uint64_t *) sym, bb);
	board_check(sym);
}

#endif // hasSSE2/Neon

#ifdef __AVX2__
/**
 * @brief unique board
 *
 * Compute a board unique from all its possible symertries.
 *
 * @param board input board
 * @param unique output board
 */
static void board_horizontal_mirror_avx(const __m256i *bb, __m256i *sym)
{
  #ifdef __GFNI__	// gfni (https://builders.intel.com/docs/networkbuilders/galois-field-new-instructions-gfni-technology-guide-1-1639042826.pdf)
	*sym = _mm256_gf2p8affine_epi64_epi8(*bb, _mm256_set1_epi64x(0x8040201008040201), 0);

  #else
	const __m256i mask0F0F = _mm256_set1_epi16(0x0F0F);
	const __m256i mbitrev  = _mm256_set_epi8(	//cf. http://wm.ite.pl/articles/sse-popcount.html
		15, 7, 11, 3, 13, 5, 9, 1, 14, 6, 10, 2, 12, 4, 8, 0,
		15, 7, 11, 3, 13, 5, 9, 1, 14, 6, 10, 2, 12, 4, 8, 0);
	*sym = _mm256_or_si256(_mm256_shuffle_epi8(mbitrev, _mm256_and_si256(_mm256_srli_epi64(*bb, 4), mask0F0F)),
		_mm256_slli_epi64(_mm256_shuffle_epi8(mbitrev, _mm256_and_si256(*bb, mask0F0F)), 4));
  #endif
}

static void board_vertical_mirror_avx(const __m256i *bb, __m256i *sym)
{
	*sym = _mm256_shuffle_epi8(*bb, _mm256_set_epi8(
		8, 9, 10, 11, 12, 13, 14, 15, 0, 1, 2, 3, 4, 5, 6, 7,
		8, 9, 10, 11, 12, 13, 14, 15, 0, 1, 2, 3, 4, 5, 6, 7));
}

int board_unique(const Board *board, Board *unique)
{
	Board sym[8];
	int i, j, s = 0;
	static const char reorder[8] = { 0, 2, 4, 6, 1, 5, 3, 7 };

	sym[0] = *board;
	board_transpose(board, &sym[1]);	// was sym[4]
	board_horizontal_mirror_avx((__m256i *) &sym[0], (__m256i *) &sym[2]);	// were sym[1] & sym[6]
	board_vertical_mirror_avx((__m256i *) &sym[0], (__m256i *) &sym[4]);	// were sym[2] & sym[5]
	board_vertical_mirror_avx((__m256i *) &sym[2], (__m256i *) &sym[6]);	// were sym[3] & sym[7]

	*unique = *board;
	for (i = 1; i < 8; ++i) {
		j = reorder[i];
		if (board_lesser(&sym[j], unique)) {
			*unique = sym[j];
			s = i;
		}
	}

	board_check(unique);
	MSC_VZEROUPPER;
	return s;
}
#endif

/**
 * @brief Compute a board resulting of a move played on a previous board.
 *
 * @param OP board to play the move on.
 * @param x move to play.
 * @param next resulting board.
 * @return flipped discs.
 */
#if (MOVE_GENERATOR >= MOVE_GENERATOR_SSE) && (MOVE_GENERATOR <= MOVE_GENERATOR_AVX512)

unsigned long long vectorcall board_next_sse(__m128i OP, const int x, Board *next)
{
	__m128i flipped = reduce_vflip(mm_Flip(OP, x));

	OP = _mm_xor_si128(OP, _mm_or_si128(flipped, _mm_loadl_epi64((__m128i *) &X_TO_BIT[x])));
	_mm_storeu_si128((__m128i *) next, _mm_shuffle_epi32(OP, 0x4e));

	return _mm_cvtsi128_si64(flipped);
}

#elif MOVE_GENERATOR == MOVE_GENERATOR_NEON

unsigned long long board_next_neon(uint64x2_t OP, const int x, Board *next)
{
	uint64x2_t flipped = mm_Flip(OP, x);
  #if !defined(_MSC_VER) && !defined(__clang__)	// MSVC-arm32 does not have vld1q_lane_u64
	// arm64-gcc-13: 21, armv8a-clang-16: 23, msvc-arm64-19: 22, gcc-arm-13: 18, clang-armv7-11: 29 // https://godbolt.org/z/cvhns39rK
	OP = veorq_u64(OP, vorrq_u64(flipped, vld1q_lane_u64((uint64_t *) &X_TO_BIT[x], flipped, 0)));
	vst1q_u64((uint64_t *) next, vextq_u64(OP, OP, 1));
  #else	// arm64-gcc-13: 21, armv8a-clang-16: 22, msvc-arm64-19: 21, gcc-arm-13: 23, clang-armv7-11: 27
	OP = veorq_u64(OP, flipped);
	vst1q_u64((uint64_t *) next, vcombine_u64(vget_high_u64(OP), vorr_u64(vget_low_u64(OP), vld1_u64((uint64_t *) &X_TO_BIT[x]))));
  #endif
	return vgetq_lane_u64(flipped, 0);
}
#endif

/**
 * @brief X64 optimized get_moves
 *
 * Diag-7 is converted to diag-9 (v.v.) using vertical mirroring
 * in SSE versions.
 *
 * @param P bitboard with player's discs.
 * @param O bitboard with opponent's discs.
 * @return all legal moves in a 64-bit unsigned integer.
 */
#ifdef __AVX2__	// 4 AVX

unsigned long long vectorcall get_moves_avx(__m256i PP, __m256i OO)
{
	__m256i MM, flip_l, flip_r, pre_l, pre_r, shift2;
	__m128i M;
	const __m256i shift1897 = _mm256_set_epi64x(7, 9, 8, 1);
	__m256i mOO = _mm256_and_si256(OO, _mm256_set_epi64x(0x007E7E7E7E7E7E00, 0x007E7E7E7E7E7E00, 0x00FFFFFFFFFFFF00, 0x7E7E7E7E7E7E7E7E));
	__m128i occupied = _mm_or_si128(_mm256_castsi256_si128(PP), _mm256_castsi256_si128(OO));

	flip_l = _mm256_and_si256(mOO, _mm256_sllv_epi64(PP, shift1897));
	flip_r = _mm256_and_si256(mOO, _mm256_srlv_epi64(PP, shift1897));
	flip_l = _mm256_or_si256(flip_l, _mm256_and_si256(mOO, _mm256_sllv_epi64(flip_l, shift1897)));
	flip_r = _mm256_or_si256(flip_r, _mm256_and_si256(mOO, _mm256_srlv_epi64(flip_r, shift1897)));
	pre_l = _mm256_and_si256(mOO, _mm256_sllv_epi64(mOO, shift1897));
	pre_r = _mm256_srlv_epi64(pre_l, shift1897);
	shift2 = _mm256_add_epi64(shift1897, shift1897);
	flip_l = _mm256_or_si256(flip_l, _mm256_and_si256(pre_l, _mm256_sllv_epi64(flip_l, shift2)));
	flip_r = _mm256_or_si256(flip_r, _mm256_and_si256(pre_r, _mm256_srlv_epi64(flip_r, shift2)));
	flip_l = _mm256_or_si256(flip_l, _mm256_and_si256(pre_l, _mm256_sllv_epi64(flip_l, shift2)));
	flip_r = _mm256_or_si256(flip_r, _mm256_and_si256(pre_r, _mm256_srlv_epi64(flip_r, shift2)));
	MM = _mm256_or_si256(_mm256_sllv_epi64(flip_l, shift1897), _mm256_srlv_epi64(flip_r, shift1897));

	M = _mm_or_si128(_mm256_castsi256_si128(MM), _mm256_extracti128_si256(MM, 1));
	return _mm_cvtsi128_si64(_mm_andnot_si128(occupied, _mm_or_si128(M, _mm_unpackhi_epi64(M, M))));	// mask with empties
}

#elif defined(__x86_64__) || defined(_M_X64)	// 4 SSE by acepck, https://github.com/okuhara/edax-reversi-AVX/issues/4

unsigned long long get_moves(const unsigned long long P, const unsigned long long O)
{
	__m128i PP, OO, mOO, MM, r1, occupied, flip, pre;

	PP  = _mm_set_epi64x(vertical_mirror(P), P);
	OO = _mm_set_epi64x(vertical_mirror(O), O);
	mOO = _mm_and_si128(OO, _mm_set1_epi64x(0x7e7e7e7e7e7e7e7eULL));
	occupied = _mm_or_si128(PP, OO);

		// shift=+1
	MM = _mm_add_epi32(_mm_and_si128(_mm_add_epi8(PP, PP), mOO), mOO);
		// shift=-1: pick O whose right next is empty
	r1 = _mm_andnot_si128(_mm_add_epi8(occupied, occupied), mOO);
		// split them into bit 1 - 3 and bit 4 - 6
	r1 = _mm_and_si128(r1, _mm_set_epi64x(0x7070707070707070ULL, 0x0e0e0e0e0e0e0e0eULL));
		// erase lower empty in case of E-O-E sequence
	r1 = _mm_min_epu8(r1, _mm_set_epi64x(0x4040404040404040ULL, 0x0808080808080808ULL));
		// get flip with carry propagation and saturate subtract
	flip = _mm_subs_epu8(_mm_and_si128(_mm_add_epi8(mOO, r1), PP), r1);
	MM = _mm_or_si128(MM, _mm_srli_epi64(flip, 1));

		// shift=-8:+8
	flip = _mm_and_si128(OO, _mm_slli_epi64(PP, 8));
	flip = _mm_or_si128(flip, _mm_and_si128(OO, _mm_slli_epi64(flip, 8)));
	pre  = _mm_and_si128(OO, _mm_slli_epi64(OO, 8));
	flip = _mm_or_si128(flip, _mm_and_si128(pre, _mm_slli_epi64(flip, 16)));
	flip = _mm_or_si128(flip, _mm_and_si128(pre, _mm_slli_epi64(flip, 16)));
	MM = _mm_or_si128(MM, _mm_slli_epi64(flip, 8));
		// shift=-9:+7
	flip = _mm_and_si128(mOO, _mm_slli_epi64(PP, 7));
	flip = _mm_or_si128(flip, _mm_and_si128(mOO, _mm_slli_epi64(flip, 7)));
	pre  = _mm_and_si128(mOO, _mm_slli_epi64(mOO, 7));
	flip = _mm_or_si128(flip, _mm_and_si128(pre, _mm_slli_epi64(flip, 14)));
	flip = _mm_or_si128(flip, _mm_and_si128(pre, _mm_slli_epi64(flip, 14)));
	MM = _mm_or_si128(MM, _mm_slli_epi64(flip, 7));
		// shift=+9:-7
	flip = _mm_and_si128(mOO, _mm_srli_epi64(PP, 7));
	flip = _mm_or_si128(flip, _mm_and_si128(mOO, _mm_srli_epi64(flip, 7)));
	pre = _mm_srli_epi64(pre, 7);
	flip = _mm_or_si128(flip, _mm_and_si128(pre, _mm_srli_epi64(flip, 14)));
	flip = _mm_or_si128(flip, _mm_and_si128(pre, _mm_srli_epi64(flip, 14)));
	MM = _mm_or_si128(MM, _mm_srli_epi64(flip, 7));

	MM = _mm_andnot_si128(occupied, MM);	// mask with empties
	return _mm_cvtsi128_si64(MM) | vertical_mirror(_mm_cvtsi128_si64(_mm_unpackhi_epi64(MM, MM)));
}

#elif 0	// 2 SSE, 2 CPU

unsigned long long get_moves(const unsigned long long P, const unsigned long long O)
{
	unsigned long long moves, mO, flip1, pre1, flip8, pre8;
	__m128i PP, mOO, MM, flip, pre;

	mO = O & 0x7e7e7e7e7e7e7e7eULL;
	PP  = _mm_set_epi64x(vertical_mirror(P), P);
	mOO = _mm_set_epi64x(vertical_mirror(mO), mO);
	    /* shift=-9:+7 */                                                   	    /* shift=+8 */            	    /* shift=+1 */
	flip = _mm_and_si128(mOO, _mm_slli_epi64(PP, 7));                       	flip8  = O & (P << 8);        	flip1  = mO & (P << 1);
	flip = _mm_or_si128(flip, _mm_and_si128(mOO, _mm_slli_epi64(flip, 7))); 	flip8 |= O & (flip8 << 8);    	moves  = mO + flip1;
	pre  = _mm_and_si128(mOO, _mm_slli_epi64(mOO, 7));                      	pre8   = O & (O << 8);
	flip = _mm_or_si128(flip, _mm_and_si128(pre, _mm_slli_epi64(flip, 14)));	flip8 |= pre8 & (flip8 << 16);
	flip = _mm_or_si128(flip, _mm_and_si128(pre, _mm_slli_epi64(flip, 14)));	flip8 |= pre8 & (flip8 << 16);
	MM = _mm_slli_epi64(flip, 7);                                           	moves |= flip8 << 8;
	    /* shift=+9:-7 */                                                   	    /* shift=-8 */            	    /* shift=-1 */
	flip = _mm_and_si128(mOO, _mm_srli_epi64(PP, 7));                       	flip8  = O & (P >> 8);        	flip1  = mO & (P >> 1);
	flip = _mm_or_si128(flip, _mm_and_si128(mOO, _mm_srli_epi64(flip, 7))); 	flip8 |= O & (flip8 >> 8);    	flip1 |= mO & (flip1 >> 1);
	pre = _mm_srli_epi64(pre, 7);                                           	pre8 >>= 8;                   	pre1   = mO & (mO >> 1);
	flip = _mm_or_si128(flip, _mm_and_si128(pre, _mm_srli_epi64(flip, 14)));	flip8 |= pre8 & (flip8 >> 16);	flip1 |= pre1 & (flip1 >> 2);
	flip = _mm_or_si128(flip, _mm_and_si128(pre, _mm_srli_epi64(flip, 14)));	flip8 |= pre8 & (flip8 >> 16);	flip1 |= pre1 & (flip1 >> 2);
	MM = _mm_or_si128(MM, _mm_srli_epi64(flip, 7));                         	moves |= flip8 >> 8;          	moves |= flip1 >> 1;

	moves |= _mm_cvtsi128_si64(MM) | vertical_mirror(_mm_cvtsi128_si64(_mm_unpackhi_epi64(MM, MM)));
	return moves & ~(P|O);	// mask with empties
}

#elif defined(__aarch64__) || defined(_M_ARM64)	// 4 CPU

unsigned long long get_moves(const unsigned long long P, const unsigned long long O)
{
	unsigned long long moves, mO;
	unsigned long long flip1, flip7, flip9, flip8, pre1, pre7, pre9, pre8;

	mO = O & 0x7e7e7e7e7e7e7e7eULL;
	flip7  = mO & (P << 7);       	flip9  = mO & (P << 9);       	flip8  = O & (P << 8);        	flip1  = mO & (P << 1);
	flip7 |= mO & (flip7 << 7);   	flip9 |= mO & (flip9 << 9);   	flip8 |= O & (flip8 << 8);    	moves  = mO + flip1;
	pre7 = mO & (mO << 7);        	pre9 = mO & (mO << 9);        	pre8 = O & (O << 8);
	flip7 |= pre7 & (flip7 << 14);	flip9 |= pre9 & (flip9 << 18);	flip8 |= pre8 & (flip8 << 16);
	flip7 |= pre7 & (flip7 << 14);	flip9 |= pre9 & (flip9 << 18);	flip8 |= pre8 & (flip8 << 16);
	moves |= flip7 << 7;          	moves |= flip9 << 9;          	moves |= flip8 << 8;
	flip7  = mO & (P >> 7);       	flip9  = mO & (P >> 9);       	flip8  = O & (P >> 8);        	flip1  = mO & (P >> 1);
	flip7 |= mO & (flip7 >> 7);   	flip9 |= mO & (flip9 >> 9);   	flip8 |= O & (flip8 >> 8);    	flip1 |= mO & (flip1 >> 1);
	pre7 >>= 7;                   	pre9 >>= 9;                   	pre8 >>= 8;                   	pre1 = mO & (mO >> 1);
	flip7 |= pre7 & (flip7 >> 14);	flip9 |= pre9 & (flip9 >> 18);	flip8 |= pre8 & (flip8 >> 16);	flip1 |= pre1 & (flip1 >> 2);
	flip7 |= pre7 & (flip7 >> 14);	flip9 |= pre9 & (flip9 >> 18);	flip8 |= pre8 & (flip8 >> 16);	flip1 |= pre1 & (flip1 >> 2);
	moves |= flip7 >> 7;          	moves |= flip9 >> 9;          	moves |= flip8 >> 8;          	moves |= flip1 >> 1;

	return moves & ~(P|O);	// mask with empties
}

#elif defined(__ARM_NEON)	// 3 Neon, 1 CPU(32)

  #ifndef DISPATCH_NEON
	#define	get_moves_sse	get_moves	// no dispatch
  #endif

unsigned long long get_moves_sse(unsigned long long P, unsigned long long O)
{
	unsigned int	mO, movesL, movesH, flip1, pre1;
	uint64x1_t	rP, rO;
	uint64x2_t	PP, OO, MM, flip, pre;

		/* vertical_mirror in PP[1], OO[1] */
	rP = vreinterpret_u64_u8(vrev64_u8(vcreate_u8(P)));           		mO = (unsigned int) O & 0x7e7e7e7e;
	PP = vcombine_u64(vcreate_u64(P), rP);                        		flip1  = mO & ((unsigned int) P << 1);
	rO = vreinterpret_u64_u8(vrev64_u8(vcreate_u8(O)));           		movesL = mO + flip1;
	OO = vcombine_u64(vcreate_u64(O), rO);

	flip = vandq_u64(OO, vshlq_n_u64(PP, 8));                     		flip1  = mO & ((unsigned int) P >> 1);
	flip = vorrq_u64(flip, vandq_u64(OO, vshlq_n_u64(flip, 8)));  		flip1 |= mO & (flip1 >> 1);
	pre  = vandq_u64(OO, vshlq_n_u64(OO, 8));                     		pre1   = mO & (mO >> 1);
	flip = vorrq_u64(flip, vandq_u64(pre, vshlq_n_u64(flip, 16)));		flip1 |= pre1 & (flip1 >> 2);
	flip = vorrq_u64(flip, vandq_u64(pre, vshlq_n_u64(flip, 16)));		flip1 |= pre1 & (flip1 >> 2);
	MM = vshlq_n_u64(flip, 8);                                    		movesL |= flip1 >> 1;

	OO = vandq_u64(OO, vdupq_n_u64(0x7e7e7e7e7e7e7e7e));          		mO = (unsigned int) (O >> 32) & 0x7e7e7e7e;
	flip = vandq_u64(OO, vshlq_n_u64(PP, 7));                     		flip1  = mO & ((unsigned int) (P >> 32) << 1);
	flip = vorrq_u64(flip, vandq_u64(OO, vshlq_n_u64(flip, 7)));  		movesH = mO + flip1;
	pre  = vandq_u64(OO, vshlq_n_u64(OO, 7));
	flip = vorrq_u64(flip, vandq_u64(pre, vshlq_n_u64(flip, 14)));
	flip = vorrq_u64(flip, vandq_u64(pre, vshlq_n_u64(flip, 14)));
	MM = vorrq_u64(MM, vshlq_n_u64(flip, 7));

	flip = vandq_u64(OO, vshrq_n_u64(PP, 7));                     		flip1  = mO & ((unsigned int) (P >> 32) >> 1);
	flip = vorrq_u64(flip, vandq_u64(OO, vshrq_n_u64(flip, 7)));  		flip1 |= mO & (flip1 >> 1);
	pre  = vshrq_n_u64(pre, 7);                                   		pre1   = mO & (mO >> 1);
	flip = vorrq_u64(flip, vandq_u64(pre, vshrq_n_u64(flip, 14)));		flip1 |= pre1 & (flip1 >> 2);
	flip = vorrq_u64(flip, vandq_u64(pre, vshrq_n_u64(flip, 14)));		flip1 |= pre1 & (flip1 >> 2);
	MM = vorrq_u64(MM, vshrq_n_u64(flip, 7));                     		movesH |= flip1 >> 1;

	movesL |= vgetq_lane_u32(vreinterpretq_u32_u64(MM), 0) | bswap_int(vgetq_lane_u32(vreinterpretq_u32_u64(MM), 3));
	movesH |= vgetq_lane_u32(vreinterpretq_u32_u64(MM), 1) | bswap_int(vgetq_lane_u32(vreinterpretq_u32_u64(MM), 2));
	return (movesL | ((unsigned long long) movesH << 32)) & ~(P|O);	// mask with empties
}

#else // AVX/x86_64/arm
/**
 * @brief SSE optimized get_moves for x86 - 3 SSE, 1 CPU(32)
 *
 */
  #if defined(hasSSE2) || defined(USE_MSVC_X86) || defined(ANDROID)

    #ifdef hasSSE2
	#define	get_moves_sse	get_moves	// no dispatch
    #endif

unsigned long long get_moves_sse(const unsigned long long P, const unsigned long long O)
{
	unsigned int mO, movesL, movesH, flip1, pre1;
	__m128i OP, rOP, PP, OO, MM, flip, pre;

		// vertical_mirror in PP[1], OO[1]
	OP  = _mm_unpacklo_epi64(_mm_cvtsi64_si128(P), _mm_cvtsi64_si128(O));   	mO = (unsigned int) O & 0x7e7e7e7eU;
	rOP = _mm_shufflelo_epi16(OP, 0x1B);                                    	flip1  = mO & ((unsigned int) P << 1);
	rOP = _mm_shufflehi_epi16(rOP, 0x1B);                                   	movesL = mO + flip1;
	rOP = _mm_or_si128(_mm_srli_epi16(rOP, 8), _mm_slli_epi16(rOP, 8));
	PP  = _mm_unpacklo_epi64(OP, rOP);
	OO  = _mm_unpackhi_epi64(OP, rOP);

	flip = _mm_and_si128(OO, _mm_slli_epi64(PP, 8));                        	flip1  = mO & ((unsigned int) P >> 1);
	flip = _mm_or_si128(flip, _mm_and_si128(OO, _mm_slli_epi64(flip, 8)));  	flip1 |= mO & (flip1 >> 1);
	pre = _mm_and_si128(OO, _mm_slli_epi64(OO, 8));                         	pre1   = mO & (mO >> 1);
	flip = _mm_or_si128(flip, _mm_and_si128(pre, _mm_slli_epi64(flip, 16)));	flip1 |= pre1 & (flip1 >> 2);
	flip = _mm_or_si128(flip, _mm_and_si128(pre, _mm_slli_epi64(flip, 16)));	flip1 |= pre1 & (flip1 >> 2);
	MM = _mm_slli_epi64(flip, 8);                                           	movesL |= flip1 >> 1;

	OO = _mm_and_si128(OO, _mm_set1_epi8(0x7e));                            	mO = (unsigned int) (O >> 32) & 0x7e7e7e7eU;
	flip = _mm_and_si128(OO, _mm_slli_epi64(PP, 7));                        	flip1  = mO & ((unsigned int) (P >> 32) << 1);
	flip = _mm_or_si128(flip, _mm_and_si128(OO, _mm_slli_epi64(flip, 7)));  	movesH = mO + flip1;
	pre = _mm_and_si128(OO, _mm_slli_epi64(OO, 7));
	flip = _mm_or_si128(flip, _mm_and_si128(pre, _mm_slli_epi64(flip, 14)));
	flip = _mm_or_si128(flip, _mm_and_si128(pre, _mm_slli_epi64(flip, 14)));
	MM = _mm_or_si128(MM, _mm_slli_epi64(flip, 7));

	flip = _mm_and_si128(OO, _mm_srli_epi64(PP, 7));                        	flip1  = mO & ((unsigned int) (P >> 32) >> 1);
	flip = _mm_or_si128(flip, _mm_and_si128(OO, _mm_srli_epi64(flip, 7)));  	flip1 |= mO & (flip1 >> 1);
	pre = _mm_srli_epi64(pre, 7);                                           	pre1   = mO & (mO >> 1);
	flip = _mm_or_si128(flip, _mm_and_si128(pre, _mm_srli_epi64(flip, 14)));	flip1 |= pre1 & (flip1 >> 2);
	flip = _mm_or_si128(flip, _mm_and_si128(pre, _mm_srli_epi64(flip, 14)));	flip1 |= pre1 & (flip1 >> 2);
	MM = _mm_or_si128(MM, _mm_srli_epi64(flip, 7));                         	movesH |= flip1 >> 1;

	movesL |= _mm_cvtsi128_si32(MM);	MM = _mm_srli_si128(MM, 4);
	movesH |= _mm_cvtsi128_si32(MM);	MM = _mm_srli_si128(MM, 4);
	movesH |= bswap_int(_mm_cvtsi128_si32(MM));
	movesL |= bswap_int(_mm_cvtsi128_si32(_mm_srli_si128(MM, 4)));
	return (movesL | ((unsigned long long) movesH << 32)) & ~(P|O);	// mask with empties
}

  #else // non-VEX asm

unsigned long long get_moves_sse(const unsigned long long P, const unsigned long long O)
{
	unsigned long long moves;
	static const V2DI mask7e = {{ 0x7e7e7e7e7e7e7e7eULL, 0x7e7e7e7e7e7e7e7eULL }};

	__asm__ (
		"movl	%1, %%ebx\n\t"
		"movl	%3, %%edi\n\t"
		"andl	$0x7e7e7e7e, %%edi\n\t"
		     	/* shift=-1 */   		/* vertical mirror in PP[1], OO[1] */
		"movl	%%ebx, %%eax\n\t"	"movd   %1, %%xmm4\n\t"		// (movd for store-forwarding)
		"shrl	$1, %%eax\n\t"   	"movd   %2, %%xmm0\n\t"
		"andl	%%edi, %%eax\n\t"	"movd   %3, %%xmm5\n\t"
		"movl	%%eax, %%edx\n\t"	"movd   %4, %%xmm1\n\t"
		"shrl	$1, %%eax\n\t"   	"punpckldq %%xmm0, %%xmm4\n\t"	// P
		"movl	%%edi, %%ecx\n\t"	"punpckldq %%xmm1, %%xmm5\n\t"	// O
		"andl	%%edi, %%eax\n\t"	"punpcklqdq %%xmm5, %%xmm4\n\t"	// OP
		"shrl	$1, %%ecx\n\t"   	"pshuflw $0x1b, %%xmm4, %%xmm0\n\t"
		"orl 	%%edx, %%eax\n\t"	"pshufhw $0x1b, %%xmm0, %%xmm0\n\t"
		"andl	%%edi, %%ecx\n\t"	"movdqa %%xmm0, %%xmm1\n\t"
		"movl	%%eax, %%edx\n\t"	"psllw  $8, %%xmm0\n\t"
		"shrl	$2, %%eax\n\t"   	"psrlw  $8, %%xmm1\n\t"
		"andl	%%ecx, %%eax\n\t"	"por    %%xmm1, %%xmm0\n\t"	// rOP
		"orl 	%%eax, %%edx\n\t"
		"shrl	$2, %%eax\n\t"   	"movdqa	%%xmm4, %%xmm5\n\t"
		"andl	%%ecx, %%eax\n\t"	"punpcklqdq %%xmm0, %%xmm4\n\t"	// PP
		"orl 	%%edx, %%eax\n\t"	"punpckhqdq %%xmm0, %%xmm5\n\t"	// OO
		"shrl	$1, %%eax\n\t"
		     	/* shift=+1 */   		/* shift=-8:+8 */
		     	                 	"movdqa %%xmm4, %%xmm0\n\t"
		"addl	%%ebx, %%ebx\n\t"	"psllq  $8, %%xmm0\n\t"
		"andl	%%edi, %%ebx\n\t"	"pand   %%xmm5, %%xmm0\n\t"	// 0 m7&o6 m6&o5 .. m1&o0
		     	                 	"movdqa %%xmm0, %%xmm1\n\t"
		"addl	%%edi, %%ebx\n\t"	"psllq  $8, %%xmm0\n\t"
		"orl 	%%eax, %%ebx\n\t"	"movdqa %%xmm5, %%xmm3\n\t"
		     	                 	"pand   %%xmm5, %%xmm0\n\t"	// 0 0 m7&o6&o5 .. m2&o1&o0
		     	                 	"psllq  $8, %%xmm3\n\t"
		     	                 	"por    %%xmm1, %%xmm0\n\t"	// 0 m7&o6 (m6&o5)|(m7&o6&o5) .. (m1&o0)
		     	                 	"pand   %%xmm5, %%xmm3\n\t"	// 0 o7&o6 o6&o5 o5&o4 o4&o3 ..
		     	                 	"movdqa %%xmm0, %%xmm2\n\t"
		     	                 	"psllq  $16, %%xmm0\n\t"
		     	                 	"pand   %%xmm3, %%xmm0\n\t"	// 0 0 0 m7&o6&o5&o4 (m6&o5&o4&o3)|(m7&o6&o5&o4&o3) ..
		     	                 	"por    %%xmm0, %%xmm2\n\t"
		     	                 		"psllq  $16, %%xmm0\n\t"
		     	                 	"pand   %%xmm3, %%xmm0\n\t"	// 0 0 0 0 0 m7&o6&..&o2 (m6&o5&..&o1)|(m7&o6&..&o1) ..
		"movl	%2, %%esi\n\t"   	"por    %%xmm0, %%xmm2\n\t"
		"movl	%4, %%edi\n\t"   	"psllq  $8, %%xmm2\n\t"

		     	/* shift=-1 */   		/* shift=-9:+7 */
		"andl	$0x7e7e7e7e, %%edi\n\t" "pand   %5, %%xmm5\n\t"
		"movl	%%esi, %%eax\n\t"	"movdqa %%xmm4, %%xmm0\n\t"
		"shrl	$1, %%eax\n\t"   	"psllq  $7, %%xmm0\n\t"
		"andl	%%edi, %%eax\n\t"	"pand   %%xmm5, %%xmm0\n\t"
		"movl	%%eax, %%edx\n\t"	"movdqa %%xmm0, %%xmm1\n\t"
		"shrl	$1, %%eax\n\t"   	"psllq  $7, %%xmm0\n\t"
		"andl	%%edi, %%eax\n\t"	"pand   %%xmm5, %%xmm0\n\t"
		"movl	%%edi, %%ecx\n\t"	"movdqa	%%xmm5, %%xmm3\n\t"
		"orl 	%%edx, %%eax\n\t"	"por    %%xmm1, %%xmm0\n\t"
		"shrl	$1, %%ecx\n\t"   	"psllq $7, %%xmm3\n\t"
		"movl	%%eax, %%edx\n\t"	"movdqa	%%xmm0, %%xmm1\n\t"
		"andl	%%edi, %%ecx\n\t"	"pand   %%xmm5, %%xmm3\n\t"
		"shrl	$2, %%eax\n\t"   	"psllq  $14, %%xmm0\n\t"
		"andl	%%ecx, %%eax\n\t"	"pand   %%xmm3, %%xmm0\n\t"
		"orl 	%%eax, %%edx\n\t"	"por    %%xmm0, %%xmm1\n\t"
		"shrl	$2, %%eax\n\t"   	"psllq  $14, %%xmm0\n\t"
		"andl	%%ecx, %%eax\n\t"	"pand   %%xmm3, %%xmm0\n\t"
		"orl	%%edx, %%eax\n\t"	"por    %%xmm1, %%xmm0\n\t"
		"shrl	$1, %%eax\n\t"   	"psllq  $7, %%xmm0\n\t"
		     	                 	"por    %%xmm0, %%xmm2\n\t"
		     	/* shift=+1 */   		/* shift=-7:+9 */
		     	                 	"movdqa %%xmm4, %%xmm0\n\t"
		"addl	%%esi, %%esi\n\t"	"psllq  $9, %%xmm0\n\t"
		"andl	%%edi, %%esi\n\t"	"pand   %%xmm5, %%xmm0\n\t"
		     	                 	"movdqa %%xmm0, %%xmm1\n\t"
		"addl	%%edi, %%esi\n\t"	"psllq  $9, %%xmm0\n\t"
		"orl 	%%eax, %%esi\n\t"	"pand   %%xmm5, %%xmm0\n\t"
		     	                 	"movdqa	%%xmm5, %%xmm3\n\t"
		     	                 	"por	%%xmm1, %%xmm0\n\t"
		     	                 	"psllq  $9, %%xmm3\n\t"
		     	                 	"movdqa %%xmm0, %%xmm1\n\t"
		     	                 	"pand   %%xmm5, %%xmm3\n\t"
		     	                 	"psllq  $18, %%xmm0\n\t"
		     	                 	"pand   %%xmm3, %%xmm0\n\t"
		     	                 	"por    %%xmm0, %%xmm1\n\t"
		     	                 		"psllq	$18, %%xmm0\n\t"
		     	                 	"pand   %%xmm3, %%xmm0\n\t"
		     	                 	"por    %%xmm1, %%xmm0\n\t"
		     	                 	"psllq  $9, %%xmm0\n\t"
		     	                 	"por    %%xmm0, %%xmm2\n\t"

		"movl	%1, %%eax\n\t"   	"movhlps %%xmm2, %%xmm3\n\t"
		"movl	%2, %%edx\n\t"   	"movd   %%xmm3, %%edi\n\t"	"movd   %%xmm2, %%ecx\n\t"
		     	                 	"psrlq  $32, %%xmm3\n\t"  	"psrlq  $32, %%xmm2\n\t"
		     	                 	"bswapl %%edi\n\t"        	"orl    %%ecx, %%ebx\n\t"
		"orl	%3, %%eax\n\t"   	"orl    %%edi, %%esi\n\t"
		"orl	%4, %%edx\n\t"   	"movd   %%xmm3, %%edi\n\t"	"movd   %%xmm2, %%ecx\n\t"
		"notl	%%eax\n\t"       	"bswapl %%edi\n\t"
		"notl	%%edx\n\t"       	"orl    %%edi, %%ebx\n\t" 	"orl    %%ecx, %%esi\n\t"
		"andl	%%esi, %%edx\n\t"
		"andl	%%ebx, %%eax"
	: "=&A" (moves)
	: "m" (P), "m" (((unsigned int *)&P)[1]), "m" (O), "m" (((unsigned int *)&O)[1]), "m" (mask7e)
	: "ebx", "ecx", "esi", "edi" );

	return moves;
}

  #endif // hasSSE2
#endif // x86

/**
 * @brief get 2 board moves simultaneously.
 *
 * @param OP1_OP0 bitboard0 in lane 0-1, bitboard1 in lane 2-3.
 * @return all legal moves for board0 in lane 0-1, for board1 in lane 2-3.
 */
#if defined(__AVX512VL__) && defined(AVX512_PREFER512)
__m256i vectorcall double_get_moves(__m256i OP1_OP0)
{
	__m512i MM, flip_l, flip_r, pre_l, pre_r, shift2;
	const __m512i shift1897 = _mm512_set_epi64(7, 9, 7, 9, 8, 1, 8, 1);
	__m256i P1P1P0P0 = _mm256_unpacklo_epi64(OP1_OP0, OP1_OP0);
	__m256i O1O1O0O0 = _mm256_unpackhi_epi64(OP1_OP0, OP1_OP0);
	__m512i PP = _mm512_inserti64x4(_mm512_castsi256_si512(P1P1P0P0), P1P1P0P0, 1);
	__m512i OO = _mm512_inserti64x4(_mm512_castsi256_si512(O1O1O0O0), O1O1O0O0, 1);
	__m512i mOO = _mm512_and_si512(OO, _mm512_set_epi64(0x007E7E7E7E7E7E00, 0x007E7E7E7E7E7E00, 0x007E7E7E7E7E7E00, 0x007E7E7E7E7E7E00,
		0x00FFFFFFFFFFFF00, 0x7E7E7E7E7E7E7E7E, 0x00FFFFFFFFFFFF00, 0x7E7E7E7E7E7E7E7E));
	__m256i occupied = _mm256_or_si256(_mm512_castsi512_si256(PP), _mm512_castsi512_si256(OO));

	flip_l = _mm512_and_si512(mOO, _mm512_sllv_epi64(PP, shift1897));
	flip_r = _mm512_and_si512(mOO, _mm512_srlv_epi64(PP, shift1897));
	flip_l = _mm512_or_si512(flip_l, _mm512_and_si512(mOO, _mm512_sllv_epi64(flip_l, shift1897)));
	flip_r = _mm512_or_si512(flip_r, _mm512_and_si512(mOO, _mm512_srlv_epi64(flip_r, shift1897)));
	pre_l = _mm512_and_si512(mOO, _mm512_sllv_epi64(mOO, shift1897));
	pre_r = _mm512_srlv_epi64(pre_l, shift1897);
	shift2 = _mm512_add_epi64(shift1897, shift1897);
	flip_l = _mm512_or_si512(flip_l, _mm512_and_si512(pre_l, _mm512_sllv_epi64(flip_l, shift2)));
	flip_r = _mm512_or_si512(flip_r, _mm512_and_si512(pre_r, _mm512_srlv_epi64(flip_r, shift2)));
	flip_l = _mm512_or_si512(flip_l, _mm512_and_si512(pre_l, _mm512_sllv_epi64(flip_l, shift2)));
	flip_r = _mm512_or_si512(flip_r, _mm512_and_si512(pre_r, _mm512_srlv_epi64(flip_r, shift2)));
	MM = _mm512_or_si512(_mm512_sllv_epi64(flip_l, shift1897), _mm512_srlv_epi64(flip_r, shift1897));

	__m256i M = _mm256_or_si256(_mm512_castsi512_si256(MM), _mm512_extracti64x4_epi64(MM, 1));
	return _mm256_andnot_si256(occupied, _mm256_or_si256(M, _mm256_shuffle_epi32(M, 0x4e)));	// mask with empties
}
#endif

#if defined(hasSSE2) || (defined(__ARM_NEON) && !defined(DISPATCH_NEON))

/**
 * @brief SSE/neon optimized get_stable_edge
 *
 * @param P bitboard with player's discs.
 * @param O bitboard with opponent's discs.
 * @return a bitboard with (some of) player's stable discs.
 *
 */
  #if defined(__aarch64__) || defined(_M_ARM64)	// for vaddvq
unsigned long long get_stable_edge(unsigned long long P, unsigned long long O)
{	// compute the exact stable edges (from precomputed tables)
	// const int16x8_t shiftv = { 0, 1, 2, 3, 4, 5, 6, 7 };	// error on MSVC
	const uint64x2_t shiftv = { 0x0003000200010000, 0x0007000600050004 };
	uint8x16_t PO = vzip1q_u8(vreinterpretq_u8_u64(vdupq_n_u64(O)), vreinterpretq_u8_u64(vdupq_n_u64(P)));
	unsigned int a1a8 = edge_stability[vaddvq_u16(vshlq_u16(vreinterpretq_u16_u8(vandq_u8(PO, vdupq_n_u8(1))), vreinterpretq_s16_u64(shiftv)))];
	unsigned int h1h8 = edge_stability[vaddvq_u16(vshlq_u16(vreinterpretq_u16_u8(vshrq_n_u8(PO, 7)), vreinterpretq_s16_u64(shiftv)))];
	return edge_stability[vgetq_lane_u16(vreinterpretq_u16_u8(PO), 0)]
	    |  (unsigned long long) edge_stability[vgetq_lane_u16(vreinterpretq_u16_u8(PO), 7)] << 56
	    |  unpackA2A7(a1a8) | unpackH2H7(h1h8);
}

  #elif defined(__ARM_NEON)	// Neon kindergarten
unsigned long long get_stable_edge(unsigned long long P, unsigned long long O)
{	// compute the exact stable edges (from precomputed tables)
	const uint64x2_t kMul  = { 0x1020408001020408, 0x1020408001020408 };
	uint64x2_t PP = vcombine_u64(vshl_n_u64(vcreate_u64(P), 7), vcreate_u64(P));
	uint64x2_t OO = vcombine_u64(vshl_n_u64(vcreate_u64(O), 7), vcreate_u64(O));
	uint32x4_t QP = vmulq_u32(vreinterpretq_u32_u64(kMul), vreinterpretq_u32_u8(vshrq_n_u8(vreinterpretq_u8_u64(PP), 7)));
	uint32x4_t QO = vmulq_u32(vreinterpretq_u32_u64(kMul), vreinterpretq_u32_u8(vshrq_n_u8(vreinterpretq_u8_u64(OO), 7)));
	uint32x2_t DP = vpadd_u32(vget_low_u32(QP), vget_high_u32(QP));	// P_h1h8 * * * P_a1a8 * * *
	uint32x2_t DO = vpadd_u32(vget_low_u32(QO), vget_high_u32(QO));	// O_h1h8 * * * O_a1a8 * * *
	uint8x8_t DB = vtrn_u8(vreinterpret_u8_u32(DO), vreinterpret_u8_u32(DP)).val[1];	// P_h1h8 O_h1h8 * * P_a1a8 O_a1a8 * *
	unsigned int a1a8 = edge_stability[vget_lane_u16(vreinterpret_u16_u8(DB), 1)];
	unsigned int h1h8 = edge_stability[vget_lane_u16(vreinterpret_u16_u8(DB), 3)];
	uint8x16_t PO = vzipq_u8(vreinterpretq_u8_u64(OO), vreinterpretq_u8_u64(PP)).val[1];
	return edge_stability[vgetq_lane_u16(vreinterpretq_u16_u8(PO), 0)]
	    |  (unsigned long long) edge_stability[vgetq_lane_u16(vreinterpretq_u16_u8(PO), 7)] << 56
	    |  unpackA2A7(a1a8) | unpackH2H7(h1h8);
}

  #elif defined(hasSSE2)
unsigned long long get_stable_edge(const unsigned long long P, const unsigned long long O)
{
	// compute the exact stable edges (from precomputed tables)
	unsigned int a1a8, h1h8;
	unsigned long long stable_edge;

	__m128i	P0 = _mm_cvtsi64_si128(P);
	__m128i	O0 = _mm_cvtsi64_si128(O);
	__m128i	PO = _mm_unpacklo_epi8(O0, P0);
	stable_edge = edge_stability[_mm_extract_epi16(PO, 0)]
		| ((unsigned long long) edge_stability[_mm_extract_epi16(PO, 7)] << 56);

	PO = _mm_unpacklo_epi64(O0, P0);
	a1a8 = edge_stability[_mm_movemask_epi8(_mm_slli_epi64(PO, 7))];
	h1h8 = edge_stability[_mm_movemask_epi8(PO)];
	stable_edge |= unpackA2A7(a1a8) | unpackH2H7(h1h8);

	return stable_edge;
}
  #endif

/**
 * @brief SSE/neon optimized get_opp_edge_stability
 *
 * Count the number (in fact a lower estimate) of stable discs on the edges.
 *
 * @param board bitboard to evaluate.
 * @return the number of stable discs on the edges.
 *
 */
  #if defined(__aarch64__) || defined(_M_ARM64)	// for vaddvq
int get_edge_stability(const unsigned long long P, const unsigned long long O)
{
	const uint64x2_t shiftv = { 0x0003000200010000, 0x0007000600050004 };
	uint8x16_t PO = vzip1q_u8(vreinterpretq_u8_u64(vdupq_n_u64(O)), vreinterpretq_u8_u64(vdupq_n_u64(P)));
	uint8x8_t packedstable = vcreate_u8((edge_stability[vgetq_lane_u16(vreinterpretq_u16_u8(PO), 0)]
	  | edge_stability[vgetq_lane_u16(vreinterpretq_u16_u8(PO), 7)] << 8) & 0x7e7e);
	packedstable = vset_lane_u8(edge_stability[vaddvq_u16(vshlq_u16(vreinterpretq_u16_u8(vandq_u8(PO, vdupq_n_u8(1))), vreinterpretq_s16_u64(shiftv)))], packedstable, 2);
	packedstable = vset_lane_u8(edge_stability[vaddvq_u16(vshlq_u16(vreinterpretq_u16_u8(vshrq_n_u8(PO, 7)), vreinterpretq_s16_u64(shiftv)))], packedstable, 3);
	return vaddv_u8(vcnt_u8(packedstable));
}

  #elif defined(__ARM_NEON)	// Neon kindergarten
int get_edge_stability(const unsigned long long P, const unsigned long long O)
{
	const uint64x2_t kMul  = { 0x1020408001020408, 0x1020408001020408 };
	uint64x2_t PP = vcombine_u64(vshl_n_u64(vcreate_u64(P), 7), vcreate_u64(P));
	uint64x2_t OO = vcombine_u64(vshl_n_u64(vcreate_u64(O), 7), vcreate_u64(O));
	uint32x4_t QP = vmulq_u32(vreinterpretq_u32_u64(kMul), vreinterpretq_u32_u8(vshrq_n_u8(vreinterpretq_u8_u64(PP), 7)));
	uint32x4_t QO = vmulq_u32(vreinterpretq_u32_u64(kMul), vreinterpretq_u32_u8(vshrq_n_u8(vreinterpretq_u8_u64(OO), 7)));
	uint32x2_t DP = vpadd_u32(vget_low_u32(QP), vget_high_u32(QP));	// P_h1h8 * * * P_a1a8 * * *
	uint32x2_t DO = vpadd_u32(vget_low_u32(QO), vget_high_u32(QO));	// O_h1h8 * * * O_a1a8 * * *
	uint8x8_t DB = vtrn_u8(vreinterpret_u8_u32(DO), vreinterpret_u8_u32(DP)).val[1];	// P_h1h8 O_h1h8 * * P_a1a8 O_a1a8 * *
	uint8x16_t PO = vzipq_u8(vreinterpretq_u8_u64(OO), vreinterpretq_u8_u64(PP)).val[1];
	uint8x8_t packedstable = vcreate_u8((edge_stability[vgetq_lane_u16(vreinterpretq_u16_u8(PO), 0)]
	  | edge_stability[vgetq_lane_u16(vreinterpretq_u16_u8(PO), 7)] << 8) & 0x7e7e);
	packedstable = vset_lane_u8(edge_stability[vget_lane_u16(vreinterpret_u16_u8(DB), 1)], packedstable, 2);
	packedstable = vset_lane_u8(edge_stability[vget_lane_u16(vreinterpret_u16_u8(DB), 3)], packedstable, 3);
	return vget_lane_u32(vpaddl_u16(vpaddl_u8(vcnt_u8(packedstable))), 0);
}

  #elif defined(hasSSE2)
int get_edge_stability(const unsigned long long P, const unsigned long long O)
{
	__m128i	P0 = _mm_cvtsi64_si128(P);
	__m128i	O0 = _mm_cvtsi64_si128(O);
	__m128i	PO = _mm_unpacklo_epi8(O0, P0);
	unsigned int packedstable = edge_stability[_mm_extract_epi16(PO, 0)] | edge_stability[_mm_extract_epi16(PO, 7)] << 8;
	PO = _mm_unpacklo_epi64(O0, P0);
	packedstable |= edge_stability[_mm_movemask_epi8(_mm_slli_epi64(PO, 7))] << 16 | edge_stability[_mm_movemask_epi8(PO)] << 24;
	return bit_count_32(packedstable & 0xffff7e7e);
}
  #endif

/**
 * @brief AVX2/SSE/neon optimized get_full_lines.
 *
 * SSE pcmpeqb for horizontal get_full_lines.
 * CPU (or AVX2) rotate for vertical get_full_lines.
 * Diag-7 is converted to diag-9 using vertical mirroring.
 * 
 * @param full all 1 if full line, otherwise all 0.
 * @param disc all discs on the board.
 */
  #ifdef __AVX2__

// returns v4_full in __m256i, reduced in caller
void get_full_lines(V4DI *full, const unsigned long long disc)
{
	__m128i l1, l79, l8;
	__m256i v4_disc, lr79;

    #if 0 // PCMPEQQ
	static const V4DI m791 = {{ 0x0402010000804020, 0x2040800000010204, 0x0804020180402010, 0x1020408001020408 }};	// V8SI
	static const V4DI m792 = {{ 0x0000008040201008, 0x0000000102040810, 0x1008040201000000, 0x0810204080000000 }};
	static const V4DI m793 = {{ 0x0000804020100804, 0x0000010204081020, 0x2010080402010000, 0x0408102040800000 }};
	static const V4DI m794 = {{ 0x0080402010080402, 0x0001020408102040, 0x4020100804020100, 0x0204081020408000 }};
	static const V2DI m795 = {{ 0x8040201008040201, 0x0102040810204080 }};

      #ifdef __AVX512VL__
	v4_disc = _mm256_set1_epi64x(disc);                   	__m256i v4_empty = _mm256_ternarylogic_epi64(v4_disc, v4_disc, v4_disc, 0x55);	// bit not
        l8 = _mm256_castsi256_si128(v4_disc);                 	lr79 = _mm256_maskz_mov_epi32(_mm256_testn_epi32_mask(v4_empty, m791.v4), m791.v4);
	l8 = _mm_and_si128(l8, _mm_srli_si128(l8, 1));        	lr79 = _mm256_mask_or_epi64(lr79, _mm256_testn_epi64_mask(v4_empty, m792.v4), lr79, m792.v4);
	l8 = _mm_and_si128(l8, _mm_shufflelo_epi16(l8, 0x39));	lr79 = _mm256_mask_or_epi64(lr79, _mm256_testn_epi64_mask(v4_empty, m793.v4), lr79, m793.v4);
	l8 = _mm_and_si128(l8, _mm_shufflelo_epi16(l8, 0x4e));	lr79 = _mm256_mask_or_epi64(lr79, _mm256_testn_epi64_mask(v4_empty, m794.v4), lr79, m794.v4);
	                                                      	l79 = _mm_or_si128(_mm256_extracti128_si256(lr79, 1), _mm256_castsi256_si128(lr79));
	l1 = _mm_cmpeq_epi8(_mm256_castsi256_si128(v4_empty), _mm_setzero_si128());
	                                                      	l79 = _mm_mask_or_epi64(l79, _mm_testn_epi64_mask(_mm256_castsi256_si128(v4_empty), m795.v2), l79, m795.v2);

      #else
	v4_disc = _mm256_set1_epi64x(disc);                   	lr79 = _mm256_and_si256(_mm256_cmpeq_epi32(_mm256_and_si256(v4_disc, m791.v4), m791.v4), m791.v4);
	l8 = _mm256_castsi256_si128(v4_disc);                 	lr79 = _mm256_or_si256(lr79, _mm256_and_si256(_mm256_cmpeq_epi64(_mm256_and_si256(v4_disc, m792.v4), m792.v4), m792.v4));
	l1 = _mm_cmpeq_epi8(l8, _mm_set1_epi8(-1));           	lr79 = _mm256_or_si256(lr79, _mm256_and_si256(_mm256_cmpeq_epi64(_mm256_and_si256(v4_disc, m793.v4), m793.v4), m793.v4));
	l8 = _mm_and_si128(l8, _mm_srli_si128(l8, 1));        	lr79 = _mm256_or_si256(lr79, _mm256_and_si256(_mm256_cmpeq_epi64(_mm256_and_si256(v4_disc, m794.v4), m794.v4), m794.v4));
	l8 = _mm_and_si128(l8, _mm_shufflelo_epi16(l8, 0x39));	l79 = _mm_and_si128(_mm_cmpeq_epi64(_mm_and_si128(_mm256_castsi256_si128(v4_disc), m795.v2), m795.v2), m795.v2);
	l8 = _mm_and_si128(l8, _mm_shufflelo_epi16(l8, 0x4e));	l79 = _mm_or_si128(l79, _mm_or_si128(_mm256_extracti128_si256(lr79, 1), _mm256_castsi256_si128(lr79)));
      #endif

    #elif 0 // PCMPEQD
	__m256i lm79;
	static const V4DI m790 = {{ 0x80c0e0f0783c1e0f, 0x0103070f1e3c78f0, 0x70381c0e07030100, 0x0e1c3870e0c08000 }};
		// ++++**** ****++++ ....+++. .+++....
		// +++****. .****+++ ...+++.* *.+++...
		// ++****.. ..****++ ..+++.** **.+++..
		// +****... ...****+ .+++.*** ***.+++.
		// ****.... ....**** ....***. .***....
		// ***..... .....*** ...***.. ..***...
		// **...... ......** ..***... ...***..
		// *....... .......* .***.... ....***.
	static const V4DI m791 = {{ 0x0402010000804020, 0x2040800000010204, 0x0804020180402010, 0x1020408001020408 }};	// V8SI
	static const V4DI m792 = {{ 0x2010884440201088, 0x0408112202040811, 0x2211080411080402, 0x4488102088102040 }};	// V8SI
	static const V4DI m793 = {{ 0x8844221110884422, 0x1122448808112244, 0x0000000044221108, 0x0000000022448810 }};	// V8SI

	v4_disc = _mm256_set1_epi64x(disc);                   	lm79 = _mm256_and_si256(v4_disc, m790.v4);
	l8 = _mm256_castsi256_si128(v4_disc);                 	lm79 = _mm256_or_si256(lm79, _mm256_shuffle_epi32(lm79, 0xb1));	// pack diag lines into V8SI
	l1 = _mm_cmpeq_epi8(l8, _mm_set1_epi8(-1));           	lr79 = _mm256_and_si256(_mm256_cmpeq_epi32(_mm256_and_si256(lm79, m792.v4), m792.v4), m792.v4);
	l8 = _mm_and_si128(l8, _mm_srli_si128(l8, 1));        	lr79 = _mm256_or_si256(lr79, _mm256_and_si256(_mm256_cmpeq_epi32(_mm256_and_si256(lm79, m793.v4), m793.v4), m793.v4));
	l8 = _mm_and_si128(l8, _mm_shufflelo_epi16(l8, 0x39));	lr79 = _mm256_and_si256(_mm256_or_si256(lr79, _mm256_shuffle_epi32(lr79, 0xb1)), m790.v4);	// unpack
	l8 = _mm_and_si128(l8, _mm_shufflelo_epi16(l8, 0x4e));	lr79 = _mm256_or_si256(lr79, _mm256_and_si256(_mm256_cmpeq_epi32(_mm256_and_si256(v4_disc, m791.v4), m791.v4), m791.v4));
	                                                      	l79 = _mm_or_si128(_mm256_extracti128_si256(lr79, 1), _mm256_castsi256_si128(lr79));

    #else // Kogge-Stone
	const __m256i mcpyswap = _mm256_set_epi8(0, 1, 2, 3, 4, 5, 6, 7, 0, 1, 2, 3, 4, 5, 6, 7, 7, 6, 5, 4, 3, 2, 1, 0, 7, 6, 5, 4, 3, 2, 1, 0);
	const __m128i mbswapll = _mm_set_epi8(8, 9, 10, 11, 12, 13, 14, 15, 0, 1, 2, 3, 4, 5, 6, 7);
	static const V4DI shiftlr = {{ 9, 7, 7, 9 }};
	static const V4DI e790 = {{ 0xff80808080808080, 0xff01010101010101, 0xff01010101010101, 0xff80808080808080 }};
	static const V4DI e791 = {{ 0xffffc0c0c0c0c0c0, 0xffff030303030303, 0xffff030303030303, 0xffffc0c0c0c0c0c0 }};
	static const V4DI e792 = {{ 0xfffffffff0f0f0f0, 0xffffffff0f0f0f0f, 0xffffffff0f0f0f0f, 0xfffffffff0f0f0f0 }};

	v4_disc = _mm256_shuffle_epi8(_mm256_set1_epi64x(disc), mcpyswap);	// disc, disc, rdisc, rdisc
	l8 = _mm256_castsi256_si128(v4_disc);                 	lr79 = _mm256_and_si256(v4_disc, _mm256_or_si256(e790.v4, _mm256_srlv_epi64(v4_disc, shiftlr.v4)));
	l1 = _mm_cmpeq_epi8(l8, _mm_set1_epi8(-1));           	lr79 = _mm256_and_si256(lr79, _mm256_or_si256(e791.v4, _mm256_srlv_epi64(lr79, _mm256_slli_epi64(shiftlr.v4, 1))));
	l8 = _mm_and_si128(l8, _mm_srli_si128(l8, 1));        	lr79 = _mm256_and_si256(lr79, _mm256_or_si256(e792.v4, _mm256_srlv_epi64(lr79, _mm256_slli_epi64(shiftlr.v4, 2))));
	l8 = _mm_and_si128(l8, _mm_shufflelo_epi16(l8, 0x39));	l79 = _mm_shuffle_epi8(_mm256_extracti128_si256(lr79, 1), mbswapll);
	l8 = _mm_and_si128(l8, _mm_shufflelo_epi16(l8, 0x4e));	l79 = _mm_and_si128(l79, _mm256_castsi256_si128(lr79));
    #endif

	full->v2[0] = _mm_unpacklo_epi64(l1, l8);
	full->v2[1] = l79;
}

  #elif defined(__ARM_NEON)
void get_full_lines(V4DI *full, const unsigned long long disc)
{
	unsigned long long l8;
	uint8x8_t l01;
	uint64x2_t l79, r79;
	const uint64x2_t el790 = { 0x01010101010101ff, 0x80808080808080ff }, er790 = { 0xff80808080808080, 0xff01010101010101 };
	const uint64x2_t el791 = { 0x030303030303ffff, 0xc0c0c0c0c0c0ffff }, er791 = { 0xffffc0c0c0c0c0c0, 0xffff030303030303 };
	const uint64x2_t el792 = { 0x0f0f0f0fffffffff, 0xf0f0f0f0ffffffff }, er792 = { 0xfffffffff0f0f0f0, 0xffffffff0f0f0f0f };
	const int64x2_t sl79 = { 9, 7 }, sr79 = { -9, -7 };

	l01 = vcreate_u8(disc);             	l79 = r79 = vdupq_lane_u64(vreinterpret_u64_u8(l01), 0);
	l01 = vceq_u8(l01, vdup_n_u8(0xff));	l79 = vandq_u64(l79, vorrq_u64(vshlq_u64(l79, sl79), el790));
	full->ull[0] = vget_lane_u64(vreinterpret_u64_u8(l01), 0);
	                                    	r79 = vandq_u64(r79, vorrq_u64(vshlq_u64(r79, sr79), er790));
	l8 = disc;                          	l79 = vandq_u64(l79, vorrq_u64(vshlq_u64(l79, vshlq_n_u64(sl79, 1)), el791));
	l8 &= (l8 >> 8) | (l8 << 56);       	r79 = vandq_u64(r79, vorrq_u64(vshlq_u64(r79, vshlq_n_u64(sr79, 1)), er791));
	l8 &= (l8 >> 16) | (l8 << 48);      	l79 = vandq_u64(l79, vorrq_u64(vshlq_u64(l79, vshlq_n_u64(sl79, 2)), el792));
	l8 &= (l8 >> 32) | (l8 << 32);      	r79 = vandq_u64(r79, vorrq_u64(vshlq_u64(r79, vshlq_n_u64(sr79, 2)), er792));
	full->ull[1] = l8;                  	full->v2[1] = vandq_u64(l79, r79);
}

  #else	// 1 CPU, 3 SSE

void get_full_lines(V4DI *full, const unsigned long long disc)
{
	unsigned long long rdisc = vertical_mirror(disc);
	unsigned long long l8;
	__m128i l01, l79, r79;	// full lines
	const __m128i kff  = _mm_set1_epi8(-1);
	const __m128i e790 = _mm_set1_epi64x(0xff80808080808080);
	const __m128i e791 = _mm_set1_epi64x(0x01010101010101ff);
	const __m128i e792 = _mm_set1_epi64x(0x00003f3f3f3f3f3f);
	const __m128i e793 = _mm_set1_epi64x(0x0f0f0f0ff0f0f0f0);

	l01 = _mm_cvtsi64_si128(disc);      	l79 = r79 = _mm_unpacklo_epi64(l01, _mm_cvtsi64_si128(rdisc));
	l01 = _mm_cmpeq_epi8(kff, l01);     	l79 = _mm_and_si128(l79, _mm_or_si128(e790, _mm_srli_epi64(l79, 9)));
	_mm_storel_epi64(&full->v2[0], l01);	r79 = _mm_and_si128(r79, _mm_or_si128(e791, _mm_slli_epi64(r79, 9)));
	l8 = disc;                          	l79 = _mm_andnot_si128(_mm_andnot_si128(_mm_srli_epi64(l79, 18), e792), l79);	// De Morgan
	l8 &= (l8 >> 8) | (l8 << 56);       	r79 = _mm_andnot_si128(_mm_slli_epi64(_mm_andnot_si128(r79, e792), 18), r79);
	l8 &= (l8 >> 16) | (l8 << 48);      	l79 = _mm_and_si128(_mm_and_si128(l79, r79), _mm_or_si128(e793, _mm_or_si128(_mm_srli_epi64(l79, 36), _mm_slli_epi64(r79, 36))));
	l8 &= (l8 >> 32) | (l8 << 32);      	_mm_storel_epi64(&full->v2[1], l79);
	full->ull[1] = l8;                  	full->ull[3] = vertical_mirror(_mm_cvtsi128_si64(_mm_unpackhi_epi64(l79, l79)));
}

  #endif
#endif // hasSSE2/__ARM_NEON

/**
 * @brief AVX2 optimized get_stability
 *
 * @param P bitboard with player's discs.
 * @param O bitboard with opponent's discs.
 * @return the number of stable discs.
 */

#ifdef __AVX2__
int get_stability(const unsigned long long P, const unsigned long long O, const V4DI *full)
{
	unsigned long long stable = get_stable_edge(P, O);	// compute the exact stable edges
	unsigned long long P_central = P & 0x007e7e7e7e7e7e00;
	__m128i	v2_stable, v2_old_stable, v2_P_central;
	__m256i	v4_stable;
	const __m256i shift1897 = _mm256_set_epi64x(7, 9, 8, 1);

	stable |= (P_central & full->ull[0] & full->ull[1] & full->ull[2] & full->ull[3]);

	if (stable == 0)
		return 0;

	v2_stable = _mm_cvtsi64_si128(stable);	// compute the other stable discs
	v2_P_central = _mm_cvtsi64_si128(P_central);
	do {
		v2_old_stable = v2_stable;
		v4_stable = _mm256_broadcastq_epi64(v2_stable);
		v4_stable = _mm256_or_si256(_mm256_or_si256(_mm256_srlv_epi64(v4_stable, shift1897), _mm256_sllv_epi64(v4_stable, shift1897)), full->v4);
		v2_stable = _mm_and_si128(_mm256_castsi256_si128(v4_stable), _mm256_extracti128_si256(v4_stable, 1));
		v2_stable = _mm_and_si128(v2_stable, _mm_unpackhi_epi64(v2_stable, v2_stable));
		v2_stable = _mm_or_si128(v2_old_stable, _mm_and_si128(v2_stable, v2_P_central));
	} while (!_mm_testc_si128(v2_old_stable, v2_stable));

	return bit_count(_mm_cvtsi128_si64(v2_stable));
}

/**
 * @brief AVX2 optimized get_moves + get_potential_moves.
 *
 * Get the bitboard of empty squares in contact of a player square, as well as real mobility.
 *
 * @param PP broadcasted bitboard with player's discs.
 * @param OO broadcasted bitboard with opponent's discs.
 * @return potential moves in a higner 64-bit, real moves in a lower 64-bit.
 */
__m128i vectorcall get_moves_and_potential(__m256i PP, __m256i OO)
{
	__m256i	MM, potmob, flip_l, flip_r, pre_l, pre_r, shift2;
	const __m256i shift1897 = _mm256_set_epi64x(7, 9, 8, 1);
	__m256i	mOO = _mm256_and_si256(OO, _mm256_set_epi64x(0x007E7E7E7E7E7E00, 0x007E7E7E7E7E7E00, 0x00FFFFFFFFFFFF00, 0x7E7E7E7E7E7E7E7E));
	__m128i occupied = _mm_or_si128(_mm256_castsi256_si128(PP), _mm256_castsi256_si128(OO));

	flip_l = _mm256_and_si256(mOO, _mm256_sllv_epi64(PP, shift1897));
	flip_r = _mm256_and_si256(mOO, _mm256_srlv_epi64(PP, shift1897));
	flip_l = _mm256_or_si256(flip_l, _mm256_and_si256(mOO, _mm256_sllv_epi64(flip_l, shift1897)));
	flip_r = _mm256_or_si256(flip_r, _mm256_and_si256(mOO, _mm256_srlv_epi64(flip_r, shift1897)));
	pre_l = _mm256_sllv_epi64(mOO, shift1897);	pre_r = _mm256_srlv_epi64(mOO, shift1897);
	potmob = _mm256_or_si256(pre_l, pre_r);
	pre_l = _mm256_and_si256(mOO, pre_l);		pre_r = _mm256_and_si256(mOO, pre_r);
	shift2 = _mm256_add_epi64(shift1897, shift1897);
	flip_l = _mm256_or_si256(flip_l, _mm256_and_si256(pre_l, _mm256_sllv_epi64(flip_l, shift2)));
	flip_r = _mm256_or_si256(flip_r, _mm256_and_si256(pre_r, _mm256_srlv_epi64(flip_r, shift2)));
	flip_l = _mm256_or_si256(flip_l, _mm256_and_si256(pre_l, _mm256_sllv_epi64(flip_l, shift2)));
	flip_r = _mm256_or_si256(flip_r, _mm256_and_si256(pre_r, _mm256_srlv_epi64(flip_r, shift2)));
	MM = _mm256_or_si256(_mm256_sllv_epi64(flip_l, shift1897), _mm256_srlv_epi64(flip_r, shift1897));

	MM = _mm256_or_si256(_mm256_unpacklo_epi64(MM, potmob), _mm256_unpackhi_epi64(MM, potmob));
	return _mm_andnot_si128(occupied, _mm_or_si128(_mm256_castsi256_si128(MM), _mm256_extracti128_si256(MM, 1)));	// mask with empties
}

#elif defined(hasSSE2) && !defined(HAS_CPU_64)
// 32bit SSE optimized get_stability
int get_stability(const unsigned long long P, const unsigned long long O, const V4DI *full)
{
	unsigned long long stable = get_stable_edge(P, O);	// compute the exact stable edges
	unsigned long long P_central = P & 0x007e7e7e7e7e7e00;
	__m128i v_stable, stable_vh, stable_d79, old_stable;

	stable |= (P_central & full->ull[0] & full->ull[1] & full->ull[2] & full->ull[3]);

	if (stable == 0)	// (2%)
		return 0;

	v_stable = _mm_cvtsi64_si128(stable);
	do {
		old_stable = v_stable;
		stable_vh = full->v2[0];
		stable_vh = _mm_or_si128(stable_vh, _mm_unpacklo_epi64(_mm_srli_epi64(v_stable, 1), _mm_srli_epi64(v_stable, 8)));
		stable_vh = _mm_or_si128(stable_vh, _mm_unpacklo_epi64(_mm_slli_epi64(v_stable, 1), _mm_slli_epi64(v_stable, 8)));
		stable_d79 = full->v2[1];
		stable_d79 = _mm_or_si128(stable_d79, _mm_unpacklo_epi64(_mm_srli_epi64(v_stable, 9), _mm_srli_epi64(v_stable, 7)));
		stable_d79 = _mm_or_si128(stable_d79, _mm_unpacklo_epi64(_mm_slli_epi64(v_stable, 9), _mm_slli_epi64(v_stable, 7)));
		v_stable = _mm_and_si128(stable_vh, stable_d79);
		v_stable = _mm_and_si128(v_stable, _mm_unpackhi_epi64(v_stable, v_stable));
		v_stable = _mm_or_si128(old_stable, _mm_and_si128(v_stable, _mm_loadl_epi64((__m128i *) &P_central)));
	} while (_mm_movemask_epi8(_mm_cmpeq_epi8(v_stable, old_stable)) != 0xffff);	// (44%)

	return bit_count_si64(v_stable);
}
#endif

#ifdef hasSSE2
/**
 * @brief Estimate corner stability.
 *
 * Count the number of stable discs around the corner. Limiting the count
 * to the corner keep the function fast but still get this information,
 * particularly important at Othello. Corner stability will be used for
 * move sorting.
 *
 * @param OP bitboard with player's discs in lane 0.
 * @return the number of stable discs around the corner.
 */
int vectorcall get_corner_stability_sse(__m128i OP)
{
	__m128i PP = _mm_shufflelo_epi16(OP, 0xcc);	// P87:P21:P87:P21
	const __m128i corner = _mm_set_epi16(0, 0, 0, 0, 0x8000, 0x0080, 0x0100, 0x0001);	// H8:H1:A8:A1
  #if defined(__AVX512VL__) && defined(__AVX512BW__)
	__mmask8 mask = _mm_test_epi16_mask(PP, corner);
	PP = _mm_and_si128(PP, _mm_maskz_mov_epi16(mask, _mm_set_epi16(0, 0, 0, 0, 0xc080, 0x80c0, 0x0301, 0x0103)));
  #else
	__m128i mask = _mm_cmpeq_epi16(_mm_and_si128(PP, corner), corner);
	PP = _mm_and_si128(_mm_and_si128(PP, _mm_set_epi16(0, 0, 0, 0, 0xc080, 0x80c0, 0x0301, 0x0103)), mask);
  #endif
  #if defined(POPCOUNT) && defined(HAS_CPU_64)
	return bit_count_si64(PP);
  #else
	return bit_count_32(_mm_cvtsi128_si32(_mm_or_si128(PP, _mm_shufflelo_epi16(PP, 0x4e))));
  #endif
}
#endif
