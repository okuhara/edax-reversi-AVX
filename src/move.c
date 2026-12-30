/**
 * @file move.c
 *
 * @brief Move & list of moves management.
 *
 * @date 1998 - 2026
 * @author Richard Delorme
 * @author Toshihiko Okuhara
 * @version 4.5
 */

#include "move.h"

#include "bit.h"
#include "board.h"
#include "hash.h"
#include "search.h"
#include "settings.h"
#include "stats.h"
#include "options.h"

#include <limits.h>
#include <assert.h>
#include <ctype.h>
#include <string.h>

const Move MOVE_INIT = {NULL, 0, NOMOVE, -SCORE_INF, 0};
const Move MOVE_PASS = {NULL, 0, PASS, -SCORE_INF, 0};

const unsigned char SQUARE_VALUE[] = {
	// JCW's score:
	18,  4,  16, 12, 12, 16,  4, 18,
	 4,  2,   6,  8,  8,  6,  2,  4,
	16,  6,  14, 10, 10, 14,  6, 16,
	12,  8,  10,  0,  0, 10,  8, 12,
	12,  8,  10,  0,  0, 10,  8, 12,
	16,  6,  14, 10, 10, 14,  6, 16,
	 4,  2,   6,  8,  8,  6,  2,  4,
	18,  4,  16, 12, 12, 16,  4, 18
};

/**
 * @brief Get a symetric square coordinate
 *
 * @param x Square coordinate.
 * @param sym Symmetry.
 * @return Symmetric square coordinate.
 */
int symmetry(int x, const int sym)
{
	if (A1 <= x && x <= H8) {

		if (sym & 1) x ^= 7;
		if (sym & 2) x ^= 070; // 070 = 56
		if (sym & 4) x = ((x >> 3) | ((x & 7) << 3));

		assert(A1 <= x && x <= H8);
	}

	return x;
}


/**
 * @brief Print a move to string
 *
 * Print the move, using letter case to distinguish player's color,
 * to a string.
 * @param x Square coordinate to print.
 * @param player Player color.
 * @param s Output string.
 * @return the output string.
 */
char* move_to_string(const int x, const int player, char *s)
{
	if (x == NOMOVE) {
		s[0] = '-';
		s[1] = '-';
	} else if (x == PASS) {
		s[0] = 'p';
		s[1] = 'a';
	} else if (x >= A1 && x <= H8) {
		s[0] = x % 8 + 'a';
		s[1] = x / 8 + '1';
	} else {
		s[0] = '?';
		s[1] = '?';
	}

	if (player == BLACK) {
		s[0] = toupper((unsigned char) s[0]);
		s[1] = toupper((unsigned char) s[1]);
	}
	s[2] = '\0';

	return s;
}

/**
 * @brief Print out a move
 *
 * Print the move, using letter case to distinguish player's color,
 * to an output stream.
 * @param x      square coordinate to print.
 * @param player player color.
 * @param f      output stream.
 */
void move_print(const int x, const int player, FILE *f)
{
	char s[3];

	move_to_string(x, player, s);
	if (x == PASS) {
		s[1] += 's' - 'a';	// ps/PS instead of pa/PA
	}
	fputc(s[0], f);
	fputc(s[1], f);
}


#ifdef TUNE_EDAX
#include "solver.h"

static int w_hash = 1 << 15;
static int w_eval = 1 << 15;
static int w_mobility = 1 << 15;
static int w_corner_stability = 1 << 11;
static int w_edge_stability = 1 << 11;
static int w_potential_mobility = 1 << 5;
static int w_low_parity = 1 << 3;
static int w_mid_parity = 1 << 2;
static int w_high_parity = 1 << 1;

void tune_move_evaluate(Search *search, const char *filename, const char *w_name)
{
	int best_w;
	unsigned long long best_n_nodes;
	unsigned long long n_nodes, t;
	int i, *w;

	if (strcmp(w_name, "w_eval") == 0) w = &w_eval;
	else if (strcmp(w_name, "w_mobility") == 0) w = &w_mobility;
	else if (strcmp(w_name, "w_corner_stability") == 0) w = &w_corner_stability;
	else if (strcmp(w_name, "w_edge_stability") == 0) w = &w_edge_stability;
	else if (strcmp(w_name, "w_potential_mobility") == 0) w = &w_potential_mobility;
	else if (strcmp(w_name, "w_low_parity") == 0) w = &w_low_parity;
	else if (strcmp(w_name, "w_mid_parity") == 0) w = &w_mid_parity;
	else if (strcmp(w_name, "w_high_parity") == 0) w = &w_high_parity;
	else {
		warn("unknown parameter %s\n", w_name);
		return;
	}

	best_n_nodes = ULLONG_MAX;
	best_w = *w;

	for (i = -1; i <= 20; ++i) {
		*w = (i >= 0 ? 1 << i : 0);
		t = -time_clock();
		n_nodes = solver(search, filename);
		t += time_clock();
		printf("%s %d : nodes %llu : time %.3f\n", w_name, *w, n_nodes, 0.001 * t);
		if (n_nodes < best_n_nodes) {
			best_n_nodes = n_nodes;
			best_w = *w;
		}
	}
	printf("Best %s %d : %llu\n", w_name, best_w, best_n_nodes);
	*w = best_w;
}

#else
enum {
	w_hash = 1 << 15,
	w_eval = 1 << 15,
	w_mobility = 1 << 15,
	w_corner_stability = 1 << 11,
	w_edge_stability = 1 << 11,
	w_potential_mobility = 1 << 5,
	w_low_parity = 1 << 3,
	w_mid_parity = 1 << 2,
	w_high_parity = 1 << 1
};
#endif

/**
 * @brief Get moves from a position.
 *
 * Compute the complete list of legal moves and store it into a simple linked
 * list, to fasten ulterior move sorting.
 * Note: at this point the list is sorted from A1 to H8 (i.e. unsorted).
 *
 * @param movelist movelist.
 * @param board board.
 */
void movelist_get_moves(MoveList *movelist, const Board *board)
{
	Move *previous = movelist->move;
	Move *move = movelist->move + 1;
	vBoard vboard;
	unsigned long long moves;
	int x, n;

	MOVELIST_STATS(++statistics.n_movelist_get_moves;);
	MOVELIST_STATS(statistics.time_movelist_get_moves -= cpu_click(););
	vboard.bb = *board;
	moves = vboard_get_moves(vboard);
#ifdef AVX512_PREFER512	// use double_flip
	unsigned char wipeout = 0;
	__m512i PP = _mm512_broadcastq_epi64(vboard.v2);
	__m512i OO = _mm512_set1_epi64(board->opponent);
	movelist->n_moves = n = bit_count(moves);
	if (n & 1) {
		move->x = x = first_bit(moves);
		move->flipped = vboard_flip(vboard, x);
		wipeout = (move->flipped == vboard.bb.opponent);
		move->cost = 0;
		previous = previous->next = move++;
		moves &= moves - 1;
	}
	while (moves) {
		previous = previous->next = move++;
		previous->x = x = first_bit(moves);
		moves &= moves - 1;
		move->x = first_bit(moves);
		__m512i FF = double_flip(PP, OO, x, move->x);
		_mm_storel_epi64((__m128i *) &previous->flipped, _mm512_castsi512_si128(FF));
		// _mm512_extracti64x4_epi64 is faster than _mm512_extracti64x2_epi64 on Zen 4
		_mm_storel_epi64((__m128i *) &move->flipped, _mm256_castsi256_si128(_mm512_extracti64x4_epi64(FF, 1)));
		wipeout |= _mm512_cmpeq_epi64_mask(FF, OO);
		previous->cost = move->cost = 0;
		previous = previous->next = move++;
		moves &= moves - 1;
	}
	movelist->wipeout_exist = (wipeout != 0);

#else
	movelist->wipeout_exist = false;
	n = 0;
	foreach_bit (x, moves) {
		move->x = x;
		move->flipped = vboard_flip(vboard, x);
		movelist->wipeout_exist |= (move->flipped == vboard.bb.opponent);
		move->cost = 0;
		previous = previous->next = move++;
		++n;
	}
	movelist->n_moves = n;
#endif
	previous->next = NULL;
	MOVELIST_STATS(statistics.n_movelist_wipeout += (int) movelist->wipeout_exist;);
	MOVELIST_STATS(statistics.time_movelist_get_moves += cpu_click(););
	assert(movelist->n_moves == get_mobility(board->player, board->opponent));
}

/**
 * @brief Print out a movelist
 *
 * Print the moves, using letter case to distinguish player's color,
 * to an output stream.
 * @param movelist a list of moves.
 * @param player   player color.
 * @param f        output stream.
 */
void movelist_print(const MoveList *movelist, const int player, FILE *f)
{
	Move *iter;

	for (iter = movelist->move[0].next; iter != NULL; iter = iter->next) {
		move_print(iter->x, player, f);
		fprintf(f, "[%d] ", iter->score);
	}
}

/**
 * @brief Return the next best move from the list.
 *
 * @param previous_best Last best move.
 * @return the following best move in the list.
 */
#if defined(__INTEL_COMPILER) && defined(__linux__)	// ICC linux emits bogus code in NWS_endgame if inlined
__attribute__((noinline))
#endif
Move* move_next_best(Move *previous_best)
{
	Move *move = previous_best->next;
	if (move && move->next) {	// at least 2 elements
		Move *best = previous_best;
		do {
			if (move->next->score > best->next->score)
				best = move;
			move = move->next;
		} while (move->next);
		// if (previous_best != best) {
		move = best->next;
		best->next = move->next;
		move->next = previous_best->next;
		previous_best->next = move;
		// }
	}
	return previous_best->next;
}

/**
 * @brief Return the next best move from the list.
 *
 * @param previous_best Last best move.
 * @return the following best move in the list.
 */
static Move* move_next_most_expensive(Move *previous_best)
{
	Move *move = previous_best->next;
	if (move && move->next) {	// at least 2 elements
		Move *best = previous_best;
		do {
			if (move->next->cost > best->next->cost)
				best = move;
			move = move->next;
		} while (move->next);
		// if (previous_best != best) {
		move = best->next;
		best->next = move->next;
		move->next = previous_best->next;
		previous_best->next = move;
		// }
	}
	return previous_best->next;
}

/**
 * @brief Evaluate a list of move in order to sort it with depth 0.
 * (called from NWS_endgame and movelist_evaluate)
 *
 * @param movelist List of moves to sort.
 * @param search Position to evaluate.
 * @param hashmove Position (maybe) stored in the hashtable.
 */
#ifndef __AVX2__
static int movelist_mobility_score(unsigned long long moves, unsigned long long potential_moves)
{
  #if defined(hasSSE2) && !defined(POPCOUNT)
	__m128i MM = bit_weighted_count_sse(moves, potential_moves);
	int score = (36 - _mm_extract_epi16(MM, 4)) * w_potential_mobility; // potential mobility
	return score + (36 - _mm_cvtsi128_si32(MM)) * w_mobility; // real mobility
  #elif defined(__ARM_NEON)
	uint64x2_t MM = bit_weighted_count_neon(moves, potential_moves);
	int score = (36 - vgetq_lane_u32(vreinterpretq_u32_u64(MM), 2)) * w_potential_mobility; // potential mobility
	return score + (36 - vgetq_lane_u32(vreinterpretq_u32_u64(MM), 0)) * w_mobility; // real mobility
  #else
	int score = (36 - bit_weighted_count(potential_moves)) * w_potential_mobility; // potential mobility
	return score + (36 - bit_weighted_count(moves)) * w_mobility; // real mobility
  #endif
}
#endif

void movelist_evaluate_fast(MoveList *movelist, Search *search, const unsigned char hashmove[2])
{
	Move	*move;
	int	score, parity_weight;

	// if (search->eval.n_empties < 21)	// mostly true
		parity_weight = (search->eval.n_empties < 12) ? w_low_parity : w_mid_parity;
	// else	parity_weight = (search->eval.n_empties < 30) ? w_high_parity : 0;

	move = movelist->move[0].next;
	do {
		// move_evaluate(move, search, hash_data, sort_alpha, -1);
		if (move->x == hashmove[0]) score = (1 << 29);
		else if (move->x == hashmove[1]) score = (1 << 28);
		else {
#ifdef __AVX2__
			__m128i PO = _mm_xor_si128(*(__m128i *) &search->board,
				_mm_or_si128(_mm_broadcastq_epi64(*(__m128i *) &move->flipped), _mm_loadl_epi64((__m128i *) &X_TO_BIT[move->x])));
			__m128i MM = get_moves_and_potential(_mm256_broadcastq_epi64(_mm_unpackhi_epi64(PO, PO)), _mm256_broadcastq_epi64(PO));
  #if defined(__AVX512_VPOPCNTDQ__) && defined(__AVX512VL__)
			MM = _mm_add_epi64(_mm_popcnt_epi64(MM), _mm_popcnt_epi64(_mm_and_si128(MM, _mm_set1_epi64x(0x8100000000000081))));	// weighted count
			score = (36 - _mm_extract_epi32(MM, 2)) * w_potential_mobility + (36 - _mm_cvtsi128_si32(MM)) * w_mobility;
  #else
			score  = (36 - bit_weighted_count(_mm_extract_epi64(MM, 1))) * w_potential_mobility; // potential mobility
			score += (36 - bit_weighted_count(_mm_cvtsi128_si64(MM))) * w_mobility; // real mobility
  #endif
			score += get_corner_stability_sse(PO) * w_corner_stability; // corner stability

#else
			unsigned long long O = search->board.player ^ (move->flipped | x_to_bit(move->x));
			unsigned long long P = search->board.opponent ^ move->flipped;
			score  = movelist_mobility_score(get_moves(P, O), get_potential_moves(P, O));
			score += get_corner_stability(O) * w_corner_stability; // corner stability
#endif
			score += SQUARE_VALUE[move->x]; // square type
			score += (search->eval.parity & QUADRANT_ID[move->x]) ? parity_weight : 0; // parity
			SEARCH_UPDATE_ALL_NODES(search->n_nodes);
		}
		move->score = score;
	} while ((move = move->next));
}

/**
 * weight of the evaluation in the move sorting: right shifts of options.sort_eval_shift (search-b), or 2,1,0 (those of
 * Edax 4.5.5) in an exact search to the end
 */
static inline int sort_eval_weight(const int eval, const int i, const int eval_shift[3])
{
	return (eval * 16) >> (eval_shift[i] + 4);	// options.sort_eval_shift[i] = -4 .. 30
}

/**
 * @brief Evaluate a list of move in order to sort it.
 *
 * Evaluate the moves to sort them. Evaluation is based on, in order of importance:
 *   - first hash move : 1 << 29
 *   - second hash move: 1 << 28
 *   - shallow search  : 1 << 22 to 1 << 14
 *   - opponent mobility:                 1 << 15            32768...1048576
 *   - player stability near the corner:  1 << 11             2048...24576
 *   - opponent potential mobility:       1 << 5                32...1024
 *   - square value                       1 << 1:               2 ...18
 *   - parity:                            1 << 0:               0 ... 1
 *
 * @param movelist List of moves to sort.
 * @param search Position to evaluate.
 * @param hash_data   Position (maybe) stored in the hashtable.
 * @param alpha   Alpha bound to evaluate moves.
 * @param depth   depth for the shallow search
 */
void movelist_evaluate(MoveList *movelist, Search *search, const HashData *hash_data, const int alpha, const int depth)
{
	static const char min_depth_table[64] = {
		19, 18, 18, 18, 17, 17, 17, 16,	// (Never for empties < 14)
		16, 16, 15, 15, 15, 14, 14, 14,
		13, 13, 13, 12, 12, 12, 11, 11,
		11, 10, 10, 10,  9,  9,  9,  9,
		 9,  9,  9,  9,  9,  9,  9,  9,
		 9,  9,  9,  9,  9,  9,  9,  9,
		 9,  9,  9,  9,  9,  9,  9,  9,
		 9,  9,  9,  9,  9,  9,  9,  9
	};
	static const int shift_exact[3] = {2, 1, 0};
	Move *move;
	int sort_depth, sort_alpha, score, parity_weight;
	unsigned long long moves;
	HashData dummy;
	Eval eval0;
	Board board0;

	const int empties = search->eval.n_empties;
	// min_depth = 9;
	// if (empties <= 27) min_depth += (30 - empties) / 3;
	int min_depth = min_depth_table[empties];
	// an exact search to the end sorts as Edax 4.5.5 (search-b sorts the other searches): its depth here is up to 3
	// lower than the empties (options.inc_sort_depth), the probcut searches are shallower
	const bool exact = (depth + 3 >= empties && search->selectivity >= NO_SELECTIVITY);
	const int *eval_shift = exact ? shift_exact : options.sort_eval_shift;
	if (!exact && options.sort_min_depth > 0 && min_depth == 9) min_depth = options.sort_min_depth; // (search-b: the sorting with an evaluation from a lower depth)

	if (depth >= min_depth) {
		if (empties < 21)
			parity_weight = (empties < 12) ? w_low_parity : w_mid_parity;
		else	parity_weight = (empties < 30) ? w_high_parity : 0;

		sort_depth = (depth - 15) / 3;
		if (hash_data->rec.bounds.upper < alpha) sort_depth -= 2;
		if (empties >= 27) ++sort_depth;
		if (sort_depth < 0) sort_depth = 0;
		else if (sort_depth > 6) sort_depth = 6;

		board0 = search->board;
		eval0 = search->eval;
		sort_alpha = MAX(SCORE_MIN, alpha - SORT_ALPHA_DELTA);

		move = movelist->move[0].next;
		do {
			// move_evaluate(move, search, hash_data, sort_alpha, sort_depth);
			if (move->x == hash_data->rec.move[0] && hash_data->draft.c.depth > sort_depth - 3) score = (1 << 29);	// https://github.com/eukaryo/edax-reversi-AVX-v446mod2
			else if (move->x == hash_data->rec.move[1] && hash_data->draft.c.depth > sort_depth - 3) score = (1 << 28);
			else {
				search_update_midgame(search, move);
#ifdef __AVX2__
				__m128i MM =  get_moves_and_potential(_mm256_set1_epi64x(search->board.player), _mm256_set1_epi64x(search->board.opponent));
				moves = _mm_cvtsi128_si64(MM);
  #if defined(__AVX512_VPOPCNTDQ__) && defined(__AVX512VL__)
				MM = _mm_add_epi64(_mm_popcnt_epi64(MM), _mm_popcnt_epi64(_mm_and_si128(MM, _mm_set1_epi64x(0x8100000000000081))));	// weighted count
				score = (36 - _mm_extract_epi32(MM, 2)) * w_potential_mobility + (36 - _mm_cvtsi128_si32(MM)) * w_mobility;
  #else
				score  = (36 - bit_weighted_count(_mm_extract_epi64(MM, 1))) * w_potential_mobility; // potential mobility
				score += (36 - bit_weighted_count(moves)) * w_mobility; // real mobility
  #endif
#else
				moves = get_moves(search->board.player, search->board.opponent);
				score  = movelist_mobility_score(moves, get_potential_moves(search->board.player, search->board.opponent));
#endif
				score += get_edge_stability(search->board.opponent, search->board.player) * w_edge_stability; // edge stability
				switch (sort_depth) {
				case 0:
					score += sort_eval_weight((SCORE_MAX - search_eval_0(search)) * w_eval, 0, eval_shift);	// 1 level score bonus
					break;
				case 1:
					score += sort_eval_weight((SCORE_MAX + search_eval_1(search, sort_alpha, SCORE_MAX, moves)) * w_eval, 1, eval_shift);	// 2 level score bonus
					break;
				case 2:
					score += sort_eval_weight((SCORE_MAX - search_eval_2(search, SCORE_MIN, -sort_alpha, moves)) * w_eval, 1, eval_shift);	// 3 level score bonus
					break;
				default:	// 3 to 6
					if (hash_get_from_board(&search->hash_table, &search->board, &dummy)) score += w_hash;	// bonus if the position leads to a position stored in the hash-table
					// org_selectivity = search->selectivity;
					// search->selectivity = NO_SELECTIVITY;	// No probcut in PVS_shallow
					score += sort_eval_weight(((SCORE_MAX - PVS_shallow(search, SCORE_MIN, -sort_alpha, sort_depth))) * w_eval, 2, eval_shift);	// > 3 level bonus
					// search->selectivity = org_selectivity;
					break;
				}

				search_restore_midgame(search, move->x, &eval0);
				search->board = board0;
				score += SQUARE_VALUE[move->x]; // square type
				score += (search->eval.parity & QUADRANT_ID[move->x]) ? parity_weight : 0; // parity
				SEARCH_UPDATE_INTERNAL_NODES(search->n_nodes);
			}
			move->score = score;
		} while ((move = move->next));

	} else	// sort_depth = -1
		movelist_evaluate_fast(movelist, search, hash_data->rec.move);
}

/**
 * @brief Sort a move as best.
 *
 * Put the best move at the head of the list.
 *
 * @param movelist List of moves to sort.
 * @param move Best move to to set first.
 * @return A move, occasionally illegal, whose successor was the original successor of the new best move.
 */
Move* movelist_sort_bestmove(MoveList *movelist, const int move)
{
	Move *iter, *m;

	for (iter = &movelist->move[0]; (m = iter->next); iter = m) {
		if (m->x == move) {
			iter->next = m->next;
			m->next = movelist->move[0].next;
			movelist->move[0].next = m;
			break;
		}
	}
	return iter;
}

/**
 * @brief Sort all moves except the first, based on move cost & hash_table storage.
 *
 * @param movelist List of moves to sort.
 * @param hash_data  Data from the hash table.
 */
void movelist_sort_cost(MoveList *movelist, const HashData *hash_data)
{
	Move *iter, *prev, *m, *hashmove0, *hashmove1;

	hashmove0 = hashmove1 = NULL;
	prev = &movelist->move[0];
	while ((m = prev->next)) {
		if (m->x == hash_data->rec.move[0]) {
			hashmove0 = m;
			prev->next = m->next;
			if (hashmove1)
				break;

		} else if (m->x == hash_data->rec.move[1]) {
			hashmove1 = m;
			prev->next = m->next;
			if (hashmove0)
				break;
		} else
			prev = m;
	}

	iter = &movelist->move[0];
	if (hashmove0) {
		hashmove0->next = iter->next;
		iter = iter->next = hashmove0;
	}
	if (hashmove1) {
		hashmove1->next = iter->next;
		iter = iter->next = hashmove1;
	}

	while ((iter = move_next_most_expensive(iter)))
		;
}

/**
 * @brief Sort all moves.
 * @param movelist   List of moves to sort.
 */
void movelist_sort(MoveList *movelist)
{
	// foreach_best_move(move, *movelist) ;

	Move *previous_best = &movelist->move[0];
	while (previous_best->next && previous_best->next->next) {	// until last 2
		Move *best = previous_best;
		Move *move = previous_best->next;
		do {
			if (move->next->score > best->next->score)
				best = move;
			move = move->next;
		} while (move->next);
		// if (previous_best != best) {
		move = best->next;
		best->next = move->next;
		move->next = previous_best->next;
		previous_best->next = move;
		// }
		previous_best = previous_best->next;
	}
}

/**
 * @brief Exclude a move.
 * @param movelist   List of moves to sort.
 * @param move       Move to exclude.
 */
Move* movelist_exclude(MoveList *movelist, const int move)
{
	Move *iter, *m;

	for (iter = &movelist->move[0]; (m = iter->next); iter = m) {
		if (m->x == move) {
			iter->next = m->next;
			--movelist->n_moves;
			break;
		}
	}
	return m;
}

/**
 * @brief Initialize a sequence of moves.
 *
 * @param line the move sequence.
 * @param player color of the first player of the sequence.
 */
void line_init(Line *line, const int player)
{
	line->n_moves = 0;
	line->color = player;
}

/**
 * @brief Add a move to the sequence.
 *
 * A line holds GAME_SIZE moves and passes: a move is not added to a full line (up to
 * v4.5.5-nikque.15 it was written beyond it, a line of more than 20 passes or a damaged book).
 *
 * @param line the move sequence.
 * @param x move coordinate.
 * @return false if the line is full (the move is not added).
 */
bool line_push(Line* line, const int x)
{
	int i;

	if (line->n_moves >= GAME_SIZE) return false;

	for (i = 0; i < line->n_moves; ++i) {
		assert(line->move[i] != x || x == PASS);
	}
	line->move[line->n_moves++] = (char) x;
	return true;
}

/**
 * @brief Remove the last move from a sequence.
 *
 * @param line the move sequence.
 */
void line_pop(Line* line)
{
	assert(line->n_moves > 0);
	--line->n_moves;
}

/**
 * @brief Copy part of a sequence to another sequence.
 *
 * @param dest the destination move sequence.
 * @param src the source move sequence.
 * @param from the point to copy from.
 */
void line_copy(Line *dest, const Line *src, const int from)
{
	int i;

	for (i = from; i < src->n_moves; ++i) { // todo: replace by memcpy ?
		dest->move[i] = src->move[i];
	}
	dest->n_moves = src->n_moves;
	dest->color = src->color;
}

/**
 * @brief Print a move sequence.
 *
 * @param line the move sequence.
 * @param width width of the line to print (in characters).
 * @param separator a character to print between moves.
 * @param f output stream.
 */
void line_print(const Line *line, int width, const char separator, FILE *f)
{
	int i;
	int player = line->color;
	int w = 2 + (int)(separator != 0);
	int len = abs(width);

	for (i = 0; len > w; ++i, len -= w) {
		if (i < line->n_moves) {
			player = !player;
			if (separator && i) fputc(separator, f);
			move_print(line->move[i], player, f);
		} else if (width > 0) {
			if (separator) fputc(separator, f);
			fputc(' ', f); fputc(' ', f);
		} else break;
	}
}

/**
 * @brief Line to string.
 *
 * @param line the move sequence.
 * @param n number of moves to add.
 * @param separator a string to print between moves.
 * @param string output string receiving the line.
 */
char* line_to_string(const Line *line, int n, const char *separator, char *string)
{
	int i;
	int player = line->color;
	int w = 2 + (separator ? strlen(separator) : 0);

	for (i = 0; i < line->n_moves && i < n; ++i) {
		move_to_string(line->move[i], player, string + w * i);
		player = !player;
		if (separator) strcpy(string + w * i + 2, separator);
	}
	string[w * i] =  '\0';
	return string;
}

/**
 * A position and a move issued from it.
 */
typedef struct {
	Board board;
	int x;
} MBoard;

/**
 * Array of MBoard.
 */
typedef struct MoveArray {
	MBoard *item; /**< dynamic array */
	int n;       /**< number of items in the array */
	int size;    /**< capacity of the array */
} MoveArray;

/**
 * @brief array initialisation.
 * @param array Array of positions.
 */
static void movearray_init(MoveArray *array)
{
	array->item = NULL;
	array->n = array->size = 0;
}

/**
 * @brief array supression.
 * @param array Array of positions.
 */
static void movearray_delete(MoveArray *array)
{
	free(array->item);
}

/**
 * @brief Append a position.
 * @param array Array of positions.
 * @param b Position.
 * @param x Move.
 * @return true if a position is added to the array, false if it is already present.
 */
static bool movearray_append(MoveArray *array, const Board *b, const int x)
{
	int i;
	for (i = 0; i < array->n; ++i) {
		if (array->item[i].x == x && board_equal(b, &(array->item[i].board))) return false;
	}

	if (array->size < array->n + 1) {
		array->item = (MBoard*) realloc(array->item, (array->size = (array->size + 1)) * sizeof (MBoard));
		if (array->item == NULL) fatal_error("Cannot re-allocate board array.\n");
	}
	array->item[array->n].board = *b;
	array->item[array->n].x = x;
	++array->n;
	return true;
}

/**
 * @brief Initialisation of the hash table.
 * @param hash Hash table.
 * @param bitsize Hash table size (as log2(size)).
 */
void movehash_init(MoveHash *hash, int bitsize)
{
	int i;

	hash->size = (1 << bitsize);
	hash->mask = hash->size - 1;
	hash->array = (MoveArray*) malloc(hash->size * sizeof (MoveArray));
	if (hash->array == NULL) fatal_error("Cannot re-allocate board array.\n");
	for (i = 0; i < hash->size; ++i) movearray_init(hash->array + i);
}

/**
 * @brief Free the hash table.
 * @param hash Hash table.
 */
void movehash_delete(MoveHash *hash)
{
	int i;

	for (i = 0; i < hash->size; ++i) movearray_delete(hash->array + i);
	free(hash->array);
}

/**
 * @brief Append a position to the hash table.
 * @param hash Hash table.
 * @param b Position.
 * @param x Move.
 * @return true if a position is added to the hash table, false otherwise.
 */
bool movehash_append(MoveHash *hash, const Board *b, const int x)
{
	Board u;
	int y;
	unsigned long long h;

	y = symmetry(x, board_unique(b, &u));
	h = board_get_hash_code(&u);
	return movearray_append(hash->array + (h & hash->mask), &u, y);
}
