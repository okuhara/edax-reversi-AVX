/**
 * @file board.h
 *
 * Board management header file.
 *
 * @date 1998 - 2026
 * @author Richard Delorme
 * @author Toshihiko Okuhara
 * @version 4.5
 */

#ifndef EDAX_BOARD_H
#define EDAX_BOARD_H

#include "const.h"
#include "settings.h"
#include "bit.h"
#include "move.h"

#include <stdio.h>
#include <stdbool.h>

/** Board : board representation */
typedef struct Board {
	unsigned long long player, opponent;     /**< bitboard representation */
} Board;

// MSVC can allocate vBoard var to SSE reg
typedef union {
	Board	bb;
  #ifdef hasSSE2
	__m128i	v2;
  #elif defined(__ARM_NEON)
	uint64x2_t	v2;
  #endif
} vBoard;

struct Move;
struct Random;

/* function declarations */
void board_init(Board*);
int board_set(Board*, const char*);
int board_read(Board*, const char*);
int board_from_FEN(Board*, const char*);
bool board_lesser(const Board*, const Board*);
void board_horizontal_mirror(const Board *, Board *);
void board_vertical_mirror(const Board *, Board *);
void board_transpose(const Board *, Board *);
void board_symmetry(const Board*, const int, Board*);
int board_unique(const Board*, Board*);
void board_check(const Board*);
void board_rand(Board*, int, struct Random*);

// Compare two board for equality
#define	board_equal(b1,b2)	((b1)->player == (b2)->player && (b1)->opponent == (b2)->opponent)

int board_count_last_flips(const Board*, const int);
unsigned long long board_get_move_flip(const Board*, const int, struct Move*);
bool board_check_move(const Board*, struct Move*);
bool board_is_usable(const Board*);
void board_swap_players(Board*);
void board_update(Board*, const struct Move*);
void board_restore(Board*, const struct Move*);
void board_pass(Board*);

bool can_move(const unsigned long long, const unsigned long long);
unsigned long long get_moves_6x6(const unsigned long long, const unsigned long long);
bool can_move_6x6(const unsigned long long, const unsigned long long);
int get_mobility(const unsigned long long, const unsigned long long);
#ifdef __AVX2__
	__m128i vectorcall get_moves_and_potential(__m256i, __m256i);
#else
	unsigned long long get_potential_moves(const unsigned long long, const unsigned long long);
#endif

void update_full_lines(V4DI*, unsigned long long, int);
// void restore_full_lines(V4DI*, int);

#ifdef USE_INCREMENTAL_FULL_LINES
	#define	incremental_update_full_lines(full,disc,pos)	update_full_lines((full), (disc), (pos))
	#define	incremental_restore_full_lines(full,full0)	(*(full) = (full0))
	#define	get_full_lines_on_demand(full,disc)
#else
	#define	incremental_update_full_lines(full,disc,pos)
	#define	incremental_restore_full_lines(full,full0)	((void) (full0))
	#define	get_full_lines_on_demand(full,disc)	get_full_lines((full), (disc))
#endif

void edge_stability_init(void);
unsigned long long get_stable_edge(const unsigned long long, const unsigned long long);
void get_full_lines(V4DI*, const unsigned long long);
int get_stability(const unsigned long long, const unsigned long long, const V4DI*);
int get_edge_stability(const unsigned long long, const unsigned long long);
#ifdef hasSSE2
	int vectorcall get_corner_stability_sse(__m128i);
	#define get_corner_stability(P)	get_corner_stability_sse(_mm_cvtsi64_si128(P))
#else
	int get_corner_stability(const unsigned long long);
#endif
unsigned long long board_get_hash_code(const Board*);
int board_get_square_color(const Board*, const int);
bool board_is_occupied(const Board*, const int);
void board_print(const Board*, const int, FILE*);
char* board_to_string(const Board*, const int, char *);
void board_print_FEN(const Board*, const int, FILE*);
char* board_to_FEN(const Board*, const int, char*);
bool board_is_pass(const Board*);
bool board_is_game_over(const Board*);
int board_pass_or_forced_move(const Board*);
int board_count_empties(const Board *board);
#if defined(USE_GAS_X86) || defined(USE_MSVC_X86)
	void init_mmx (void);
	unsigned long long get_moves_mmx(const unsigned long long, const unsigned long long);
	unsigned long long get_moves_sse(const unsigned long long, const unsigned long long);

#elif defined(ANDROID) && !defined(__ARM_NEON) && !defined(hasSSE2)
	void init_neon (void);
	unsigned long long get_moves_sse(unsigned long long, unsigned long long);
#endif
#if defined(__AVX512VL__) && defined(AVX512_PREFER512)
	__m256i vectorcall double_get_moves(__m256i);
#endif

extern unsigned char edge_stability[256 * 256];

// a1/a8/h1/h8 are already stable in horizontal line, so omit them in vertical line to ease kindergarten for CPU_64
#if 0 // defined(__BMI2__) && defined(HAS_CPU_64) && !defined(__bdver4__) && !defined(__znver1__) && !defined(__znver2__) // pdep is slow on AMD before Zen3
	#define	unpackA2A7(x)	_pdep_u64((x), 0x0101010101010101)
	#define	unpackH2H7(x)	_pdep_u64((x), 0x8080808080808080)
#else
	#define	unpackA2A7(x)	((((x) & 0x7e) * 0x0000040810204080) & 0x0001010101010100)
	#define	unpackH2H7(x)	((((x) & 0x7e) * 0x0002040810204000) & 0x0080808080808000)
#endif

#if COUNT_LAST_FLIP > COUNT_LAST_FLIP_BITSCAN
	extern int last_flip(int pos, unsigned long long P);
#elif COUNT_LAST_FLIP > COUNT_LAST_FLIP_32
	extern int (*count_last_flip[BOARD_SIZE + 1])(const unsigned long long);
	#define	last_flip(x,P)	count_last_flip[x](P)
#else
	extern unsigned short (*count_last_flip[BOARD_SIZE + 1])(const unsigned long long);
	#define	last_flip(x,P)	(count_last_flip[x](P) & 0xff)
#endif

#if COUNT_LAST_FLIP == COUNT_LAST_FLIP_NEON
  #ifdef LASTFLIP_LOWCUT
	extern int mm_solve_1(uint64x1_t P, int alpha, int pos);
	#define solve_1(P,alpha,pos)	mm_solve_1(vcreate_u64(P), (alpha), (pos))	// (P: "player" up to v4.5.5-nikque.15)
  #else // SIMULLASTFLIP
	extern int mm_solve_exact_1(uint64x1_t P, int pos);
	#define mm_solve_1(P,alpha,pos)	mm_solve_exact_1((P), (pos))
	#define solve_1(P,alpha,pos)	mm_solve_exact_1(vcreate_u64(P), (pos))
  #endif

#elif COUNT_LAST_FLIP == COUNT_LAST_FLIP_SVE
  #ifdef LASTFLIP_LOWCUT
	extern int solve_1(unsigned long long P, int alpha, int pos);
	#define mm_solve_1(P,alpha,pos)	solve_1(vget_lane_u64((P), 0), (alpha), (pos))
  #else // SIMULLASTFLIP
	extern int solve_exact_1(unsigned long long P, int pos);
	#define solve_1(P,alpha,pos)	solve_exact_1((P), (pos))
	#define mm_solve_1(P,alpha,pos)	solve_exact_1(vget_lane_u64((P), 0), (pos))
  #endif

#elif (COUNT_LAST_FLIP >= COUNT_LAST_FLIP_SSE)
  #if defined(LASTFLIP_LOWCUT) || defined(LASTFLIP_HIGHCUT) || (COUNT_LAST_FLIP == COUNT_LAST_FLIP_AVX_PPFILL)
	extern int vectorcall mm_solve_1(__m128i OP, int alpha, int pos);
	#define solve_1(P,alpha,pos)	mm_solve_1(_mm_cvtsi64_si128(P), (alpha), (pos))
  #else // SIMULLASTFLIP
	extern int vectorcall mm_solve_exact_1(__m128i OP, int pos);
	#define solve_1(P,alpha,pos)	mm_solve_exact_1(_mm_cvtsi64_si128(P), (pos))
	#define mm_solve_1(OP,alpha,pos)	mm_solve_exact_1((OP), (pos))
  #endif

#else // no vectorcall
  #ifdef __ARM_NEON
	#define	EXTRACT_P(OP)	vget_lane_u64((OP), 0)
  #else
	#define	EXTRACT_P(OP)	_mm_cvtsi128_si64(OP)
  #endif
  #if (COUNT_LAST_FLIP >= COUNT_LAST_FLIP_CARRY) && (COUNT_LAST_FLIP <= COUNT_LAST_FLIP_BMI)
	extern int solve_1(const unsigned long long player, const int alpha, const int x);
	#define mm_solve_1(OP,alpha,pos)	solve_1(EXTRACT_P(OP), (alpha), (pos))
  #else // SIMULLASTFLIP
	extern int solve_exact_1(const unsigned long long player, int x);
	#define solve_1(P,alpha,pos)	solve_exact_1((P), (pos))
	#define mm_solve_1(OP,alpha,pos)	solve_exact_1(EXTRACT_P(OP), (pos))
  #endif
#endif

#if (MOVE_GENERATOR >= MOVE_GENERATOR_AVX) && (MOVE_GENERATOR <= MOVE_GENERATOR_AVX512)
	extern __m128i vectorcall mm_Flip(const __m128i OP, int pos);
	static inline __m128i vectorcall reduce_vflip(__m128i flip) { return _mm_or_si128(flip, _mm_shuffle_epi32(flip, 0x4e)); }
	#define	Flip(x,P,O)	((unsigned long long) _mm_cvtsi128_si64(reduce_vflip(mm_Flip(_mm_set_epi64x((O), (P)), (x)))))
	#define	board_flip(board,x)	((unsigned long long) _mm_cvtsi128_si64(reduce_vflip(mm_Flip(_mm_loadu_si128((__m128i *) (board)), (x)))))
	#define	vboard_flip(board,x)	((unsigned long long) _mm_cvtsi128_si64(reduce_vflip(mm_Flip((board).v2, (x)))))

#elif MOVE_GENERATOR == MOVE_GENERATOR_SSE_ACEPCK
	extern __m128i vectorcall mm_Flip(const __m128i OP, int pos);
	#define reduce_vflip(x)	(x)
	#define	Flip(x,P,O)	((unsigned long long) _mm_cvtsi128_si64(mm_Flip(_mm_set_epi64x((O), (P)), (x))))
	#define	board_flip(board,x)	((unsigned long long) _mm_cvtsi128_si64(mm_Flip(_mm_loadu_si128((__m128i *) (board)), (x))))
	#define	vboard_flip(board,x)	((unsigned long long) _mm_cvtsi128_si64(mm_Flip((board).v2, (x))))

#elif MOVE_GENERATOR == MOVE_GENERATOR_SSE
	extern __m128i (vectorcall *mm_flip[BOARD_SIZE + 2])(const __m128i);
	#define	Flip(x,P,O)	((unsigned long long) _mm_cvtsi128_si64(mm_flip[x](_mm_set_epi64x((O), (P)))))
	#define mm_Flip(OP,x)	mm_flip[x](OP)
	#define reduce_vflip(x)	(x)
	#define	board_flip(board,x)	((unsigned long long) _mm_cvtsi128_si64(mm_flip[x](_mm_loadu_si128((__m128i *) (board)))))
	#define	vboard_flip(board,x)	((unsigned long long) _mm_cvtsi128_si64(mm_flip[x]((board).v2)))

#elif MOVE_GENERATOR == MOVE_GENERATOR_NEON
	extern uint64x2_t mm_Flip(uint64x2_t OP, int pos);
	#define	Flip(x,P,O)	vgetq_lane_u64(mm_Flip(vcombine_u64(vcreate_u64(P), vcreate_u64(O)), (x)), 0)
	#define	board_flip(board,x)	vgetq_lane_u64(mm_Flip(vld1q_u64((uint64_t *) (board)), (x)), 0)
	#define	vboard_flip(board,x)	vgetq_lane_u64(mm_Flip((board).v2, (x)), 0)

#elif MOVE_GENERATOR == MOVE_GENERATOR_SVE
	extern uint64_t Flip(int pos, uint64_t P, uint64_t O);
	#define mm_Flip(OP,x)	vdupq_n_u64(Flip((x), vgetq_lane_u64((OP), 0), vgetq_lane_u64((OP), 1)))
	#define	board_flip(board,x)	Flip((x), (board)->player, (board)->opponent)
	#define	vboard_flip(board,x)	Flip((x), vgetq_lane_u64((board).v2, 0), vgetq_lane_u64((board).v2, 1))

#elif MOVE_GENERATOR == MOVE_GENERATOR_32
	extern unsigned long long (*flip[BOARD_SIZE + 2])(unsigned int, unsigned int, unsigned int, unsigned int);
	#define Flip(x,P,O)	flip[x]((unsigned int)(P), (unsigned int)((P) >> 32), (unsigned int)(O), (unsigned int)((O) >> 32))
  #ifdef __BIG_ENDIAN__
	#define	board_flip(board,x)	flip[x]((unsigned int)((board)->player), ((unsigned int *) &(board)->player)[0], (unsigned int)((board)->opponent), ((unsigned int *) &(board)->opponent)[0])
  #else
	#define	board_flip(board,x)	flip[x]((unsigned int)((board)->player), ((unsigned int *) &(board)->player)[1], (unsigned int)((board)->opponent), ((unsigned int *) &(board)->opponent)[1])
  #endif
  #if !defined(hasSSE2) && (defined(USE_GAS_X86) || defined(USE_MSVC_X86))
	extern void init_flip_sse(void);
  #endif

#elif MOVE_GENERATOR == MOVE_GENERATOR_LZCNT
	extern unsigned long long Flip(int, unsigned long long, unsigned long long);
	#define	board_flip(board,x)	Flip((x), (board)->player, (board)->opponent)

#else
	extern unsigned long long (*flip[BOARD_SIZE + 2])(const unsigned long long, const unsigned long long);
	#define	Flip(x,P,O)	flip[x]((P), (O))
	#define	board_flip(board,x)	Flip((x), (board)->player, (board)->opponent)
#endif
#if MOVE_GENERATOR == MOVE_GENERATOR_AVX512
	__m512i vectorcall double_flip(__m512i, __m512i, int, int);
#endif

#ifndef vboard_flip
	#define	vboard_flip(vboard,x)	board_flip(&(vboard).bb, (x))
#endif

// Use backup copy of search->board in a vector register if available (assume *pboard == vboard on entry)
#ifdef hasSSE2
	#define	vboard_update(pboard,vboard,move)	_mm_storeu_si128((__m128i *) (pboard), _mm_shuffle_epi32(_mm_xor_si128((vboard).v2, _mm_or_si128(_mm_set1_epi64x((move)->flipped), _mm_loadl_epi64((__m128i *) &X_TO_BIT[move->x]))), 0x4e))
#else
	#define	vboard_update(pboard,vboard,move)	board_update((pboard), (move))
#endif

// Pass Board in a vector register to Flip
#if (MOVE_GENERATOR >= MOVE_GENERATOR_SSE) && (MOVE_GENERATOR <= MOVE_GENERATOR_AVX512)
	unsigned long long vectorcall board_next_sse(__m128i OP, const int x, Board *next);
	#define	board_next(board,x,next)	board_next_sse(_mm_loadu_si128((__m128i *) (board)), (x), (next))
	#define vboard_next(vboard,x,next)	board_next_sse((vboard).v2, (x), (next))
#elif MOVE_GENERATOR == MOVE_GENERATOR_NEON
	unsigned long long board_next_neon(uint64x2_t OP, const int x, Board *next);
	#define	board_next(board,x,next)	board_next_neon(vld1q_u64((uint64_t *) (board)), (x), (next))
	#define vboard_next(vboard,x,next)	board_next_neon((vboard).v2, (x), (next))
#else
	unsigned long long board_next(const Board *board, const int x, Board *next);
	#define	vboard_next(vboard,x,next)	board_next(&(vboard).bb, (x), (next))
#endif

// Pass vboard to get_moves if vectorcall available, otherwise board
#ifdef __AVX2__
	unsigned long long vectorcall get_moves_avx(__m256i PP, __m256i OO);
	#define	get_moves(P,O)	get_moves_avx(_mm256_set1_epi64x(P), _mm256_set1_epi64x(O))
	#define	board_get_moves(board)	get_moves_avx(_mm256_set1_epi64x((board)->player), _mm256_set1_epi64x((board)->opponent))
	#define	vboard_get_moves(vboard)	get_moves_avx(_mm256_broadcastq_epi64((vboard).v2), _mm256_broadcastq_epi64(_mm_unpackhi_epi64((vboard).v2, (vboard).v2)))
#else
	unsigned long long get_moves(const unsigned long long, const unsigned long long);
	#define	board_get_moves(board)	get_moves((board)->player, (board)->opponent)
	#define	vboard_get_moves(vboard)	get_moves((vboard).bb.player, (vboard).bb.opponent)
#endif

#ifdef hasSSE2
	#define	vboard_equal(v,b)	(_mm_movemask_epi8(_mm_cmpeq_epi8((v).v2, _mm_loadu_si128((__m128i *) (b)))) == 0xFFFF)
#else
	#define	vboard_equal(v,b)	board_equal(&(v).bb, (b))
#endif

#endif // EDAX_BOARD_H
