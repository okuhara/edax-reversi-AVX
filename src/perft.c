/**
 * @file perft.c
 *
 * @brief Move generator test.
 *
 * @date 1998 - 2026
 * @author Richard Delorme
 * @version 4.5
 */

#include "perft.h"
#include "bit.h"
#include "board.h"
#include "move.h"
#include "util.h"
#include "perft.h"
#include "key_set.h"
#include "run.h"

#include <math.h>

/**
 * Gathered statistiscs
 */
typedef struct {
	unsigned long long n_moves;  /*< move number */
	unsigned long long n_draws;  /*< number of draws */
	unsigned long long n_losses; /*< number of losses */
	unsigned long long n_wins;   /*< number of wins */
	unsigned long long n_passes; /*< number of passes */
	unsigned int min_mobility;   /*< min mobility */
	unsigned int max_mobility;   /*< max mobility */
} GameStatistics;

/** initial statistics*/
const GameStatistics GAME_STATISTICS_INIT = {0ULL, 0ULL, 0ULL, 0ULL, 0ULL, 64, 0};

/**
 * @brief Accumulate statistics: add local data to global ones.
 * @param global Global statistics.
 * @param local Local statistics.
 */
void game_statistics_cumulate(GameStatistics *global, const GameStatistics *local)
{
	global->n_moves += local->n_moves;
	global->n_draws += local->n_draws;
	global->n_losses += local->n_losses;
	global->n_wins += local->n_wins;
	global->n_passes += local->n_passes;
	if (global->min_mobility > local->min_mobility) global->min_mobility = local->min_mobility;
	if (global->max_mobility < local->max_mobility) global->max_mobility = local->max_mobility;
}

/**
 * Return "discs" or "ply" according to the way counts are handle.
 *
 * @param count_pass  Count passes as a move.
 * @return a string with "discs" or "ply".
 */
static const char* ply_string(const bool count_pass) {
	static const char *(s[]) = {"discs", "ply"};
	return s[count_pass];
}

/**
 * Return ply as a halfmove number or a number of discs.
 *
 * @param ply to modify.
 * @param count_pass  Count passes as a move.
 * @return ply or disc count.
 */
static int ply_value(const int ply, const bool count_pass, const int increment) {
	return ply + (count_pass ? 0 : 3 + increment);
}

/**
 * @brief Move generator performance test function.
 *
 * @param board board to count moves from
 * @param depth depth up to count moves
 * @param count_pass Count passes as a move.
 * @param global_stats statistics
 */
static void count_game(const Board *board, const int depth, const bool count_pass, GameStatistics *global_stats)
{
	GameStatistics stats = GAME_STATISTICS_INIT;
	unsigned long long moves;
	int x;
	Board next;

	moves = board_get_moves(board);
	if (depth == 1) {
		stats.n_moves = stats.max_mobility = stats.min_mobility = bit_count(moves);
		if (moves == 0) {
			if (can_move(board->opponent, board->player)) {
				next = *board; board_pass(&next);
				if (can_move(next.player, next.opponent)) {
					stats.n_passes = 1;
					if (!count_pass) {
						stats.n_moves = stats.max_mobility = stats.min_mobility = bit_count(board_get_moves(&next));
					}
				}
			} else {
				const int n_player = bit_count(board->player);
				const int n_opponent = bit_count(board->opponent);
				if (n_player > n_opponent) stats.n_wins = 1;
				else if (n_player == n_opponent) stats.n_draws = 1;
				else stats.n_losses = 1;
			}
		}
	} else {
		if (moves) {
			foreach_bit (x, moves) {
				board_next(board, x, &next);
				count_game(&next, depth - 1, count_pass, &stats);
			}
		} else {
			board_next(board, PASS, &next);
			if (can_move(next.player, next.opponent)) {
				count_game(&next, depth - count_pass, count_pass, &stats);
			}
		}
	}
	game_statistics_cumulate(global_stats, &stats);
}

/** Boards after a move, at most */
enum { MAX_NEXT = 64 };

/**
 * @brief The boards after a move (or after the pass that is forced), with the moves of a board of 8 x 8 or 6 x 6 squares.
 * @param board Board.
 * @param size 8 or 6.
 * @param next Boards (out).
 * @param passed Set to true if the board after a pass is given: it has as many discs as the one before.
 * @return the number of boards.
 */
static int board_get_nexts(const Board *board, const int size, Board next[MAX_NEXT], bool *passed)
{
	unsigned long long moves = size == 6 ? get_moves_6x6(board->player, board->opponent) : board_get_moves(board);
	int x, n = 0;

	*passed = false;
	if (moves) {
		foreach_bit (x, moves) board_next(board, x, next + n++);
		return n;
	}
	board_next(board, PASS, next);
	*passed = size == 6 ? can_move_6x6(next->player, next->opponent) : can_move(next->player, next->opponent);
	return *passed;
}

/** What the threads that count games share. */
typedef struct CountShared {
	Board *board;                /**< the boards after some plies (as many times as there are ways to them) */
	int n, left;                 /**< their number; plies left from them */
	volatile int next;
	void (*count)(void*, const Board*, const int, const int, const bool, GameStatistics*);
	void *data;
	GameStatistics part[MAX_THREADS];
	bool count_pass;
} CountShared;

static void count_shared_run(void *v, const int t)
{
	CountShared *c = (CountShared*) v;
	GameStatistics s = GAME_STATISTICS_INIT; // (on the stack of the thread)
	int i;
	while ((i = atomic_add_int(&c->next, 1)) < c->n) c->count(c->data, c->board + i, c->left, t, c->count_pass, &s);
	c->part[t] = s;
}

/**
 * @brief Share the count of the games between threads: the boards after some plies, each one counted from there by
 * count(data, board, plies left, thread, statistics).
 *
 * @return false if there are too few plies, one thread only, or no memory: nothing is counted.
 */
static bool count_games_shared(const Board *board, const int depth, const int size, const bool count_pass, GameStatistics *stats,
	void (*count)(void*, const Board*, const int, const int, const bool, GameStatistics*), void *data)
{
	enum { ENOUGH = 512, LEFT = 5 };	// (plies left at least: less is done sooner than threads start)
	const int n_threads = MIN(options.n_task, MAX_THREADS);
	CountShared *c;
	Board *next;
	bool passed;
	int i, n;

	if (n_threads <= 1 || depth <= LEFT) return false;
	c = (CountShared*) malloc(sizeof *c);
	if (c == NULL) return false;
	c->board = (Board*) malloc(sizeof *c->board);
	if (c->board == NULL) { free(c); return false; }
	c->board[0] = *board;
	c->n = 1;
	c->count_pass = count_pass;
	for (c->left = depth; c->left > LEFT && c->n && c->n < ENOUGH; --c->left) {
		next = (Board*) malloc((size_t) c->n * MAX_NEXT * sizeof *next);
		if (next == NULL) { free(c->board); free(c); return false; }
		for (i = n = 0; i < c->n; ++i) n += board_get_nexts(c->board + i, size, next + n, &passed);
		free(c->board);
		c->board = next;
		c->n = n;
	}
	c->next = 0;
	c->count = count;
	c->data = data;
	run_each(n_threads, n_threads, count_shared_run, c);
	for (i = 0; i < n_threads; ++i) game_statistics_cumulate(stats, c->part + i);
	free(c->board);
	free(c);
	return true;
}

static void count_game_part(void *data, const Board *board, const int left, const int t, const bool count_pass, GameStatistics *stats)
{
	(void) data; (void) t;
	count_game(board, left, count_pass, stats);
}

/**
 * @brief Move generator performance test
 *
 * @param board
 * @param depth
 * @param count_pass Count passes as a move.
 */
void count_games(const Board *init_board, const int depth, const bool count_pass)
{
	int i;
	unsigned long long t, n;
	GameStatistics stats;
	Board board;
	bool is_initial_board;

	board_init(&board);
	is_initial_board = board_equal(&board, init_board);
	board = *init_board;

	board_print(&board, BLACK, stdout);
	printf("\n %s           moves        passes          wins         draws        losses    mobility        time   speed\n", ply_string(count_pass));
	puts("------------------------------------------------------------------------------------------------------------------");
	n = 1;
	for (i = 1; i <= depth; ++i) {
		stats = GAME_STATISTICS_INIT;
		t = -cpu_clock();
		if (!count_games_shared(&board, i, 8, count_pass, &stats, count_game_part, NULL)) count_game(&board, i, count_pass, &stats);
		if (is_initial_board) {
			if (i == 1) {
				board_next(init_board, F5, &board);
			} else {
				stats.n_moves *= 4;
		 		stats.n_passes *= 4;
				stats.n_wins *= 4;
				stats.n_draws *= 4;
			 	stats.n_losses *= 4;
			}
		}
		t += cpu_clock();
		printf("   %2d, %15llu, %12llu, %12llu, %12llu, %12llu, ", ply_value(i, count_pass, 0), stats.n_moves + count_pass * stats.n_passes, stats.n_passes, stats.n_wins, stats.n_draws, stats.n_losses);
		printf("  %2d - %2d, ", stats.min_mobility, stats.max_mobility);
		n += stats.n_moves + count_pass * stats.n_passes;
		time_print(t, true, stdout);	printf(", ");
		print_scientific(n / (0.001 * t + 0.001), "N/s\n", stdout);
		if (stats.n_moves + stats.n_passes == 0) break;
	}
	printf("Total %12llu\n", n);
	puts("------------------------------------------------------------------------------------------------------------------");
}

/**
 * @brief Move generator test for a single move
 *
 * @param x A move
 * @param board A board
 * @param depth A depth
 * @param count_pass Count passes as a move
 */
static void count_divide(int x, const Board *board, const int depth, const bool count_pass) {
	Board next;
	GameStatistics stats =  GAME_STATISTICS_INIT;
	unsigned long long t, n;
	char s[4];

	t = -cpu_clock();
		board_next(board, x, &next);
		if (depth >= 1) count_game(&next, depth, count_pass, &stats);
	t += cpu_clock();
	printf("%s   ", move_to_string(x, BLACK, s));
	printf("  %2d, %15llu, %12llu, %12llu, %12llu, %12llu, ", ply_value(depth, count_pass, 0), stats.n_moves + stats.n_passes, stats.n_passes, stats.n_wins, stats.n_draws, stats.n_losses);
	printf("  %2d - %2d, ", stats.min_mobility, stats.max_mobility);
	n = stats.n_moves + (count_pass ? stats.n_passes : 0);
	time_print(t, true, stdout);	printf(", ");
	print_scientific(n / (0.001 * t + 0.001), "N/s\n", stdout);
}

/**
 * @brief Move generator debug test
 *
 * @param board
 * @param depth
 * @param count_pass Count passes as a move.
 */
void divide(const Board *board, const int depth, const bool count_pass)
{
	unsigned long long moves;
	int x;

	board_print(board, BLACK, stdout);
	printf("divide %d %d\n", depth, count_pass);
	printf("\nmove %4s           moves        passes          wins         draws        losses    mobility        time   speed\n", ply_string(count_pass));
	puts("------------------------------------------------------------------------------------------------------------------");
	moves = board_get_moves(board);
	if (moves) {
		foreach_bit (x, moves) count_divide(x, board, depth - 1, count_pass);
	} else {
		count_divide(PASS, board, depth - count_pass, count_pass);
	}
	puts("------------------------------------------------------------------------------------------------------------------");
}

/**
 * @brief Estimate move counts from a single game.
 *
 * @param board Board
 * @param depth Depth.
 * @param count_pass Count passes as a move.
 * @param r random generator
 * @param n node counter array.
 */
static void estimate_game(const Board *board, const int depth, const bool count_pass, Random *r, double *n)
{
	unsigned long long moves;
	int x, i, j, k;
	Board next;

	moves = board_get_moves(board);
	i = bit_count(moves);
	if (i == 0 && !can_move(board->opponent, board->player)) {
		n[depth] = 0;
	} else {
		n[depth] = 1;
		if (i == 0) {
			board_next(board, PASS, &next);
			estimate_game(&next, depth + count_pass, count_pass, r, n);
		} else {
			j = random_get(r) % i;
			foreach_bit (x, moves) {
				if (j == 0) {
					board_next(board, x, &next);
					estimate_game(&next, depth + 1, count_pass, r, n);
					for (k = depth; n[k]; ++k) n[k] *= i;
					break;
				} else --j;
			}
		}
	}
}

/**
 * @brief Estimate move counts from a single game.
 *
 * @param board Board
 * @param depth Depth.
 * @param count_pass Count passes as a move.
 * @param r random generator
 * @param n node counter array.
 */
static void estimate_game_6x6(const Board *board, const int depth, const bool count_pass, Random *r, double *n)
{
	unsigned long long moves;
	int x, i, j, k;
	Board next;

	moves = get_moves_6x6(board->player, board->opponent);
	i = bit_count(moves);
	if (i == 0 && !can_move_6x6(board->opponent, board->player)) {
		n[depth] = 0;
	} else {
		n[depth] = 1;
		if (i == 0) {
			board_next(board, PASS, &next);
			estimate_game_6x6(&next, depth + count_pass, count_pass, r, n);
		} else {
			j = random_get(r) % i;
			foreach_bit (x, moves) {
				if (j == 0) {
					board_next(board, x, &next);
					estimate_game_6x6(&next, depth + 1, count_pass, r, n);
					for (k = depth; n[k]; ++k) n[k] *= i;
					break;
				} else --j;
			}
		}
	}
}

/**
 * @brief Move estimate games
 *
 * @param board
 * @param n Number of trials
 * @param count_pass Count passes as a move.
 */
void estimate_games(const Board *board, const long long n, const bool count_pass, const int size)
{
	int i, j;
	unsigned long long t;
	double x[128], m[128], s[128], em[128], es[128], en[128];
	double total_mean = 0.0, total_squared_deviations = 0.0;
	double EM, ES;
	Random r;
	const char *(bool_string[2]) = {"false", "true"};

	random_seed(&r, real_clock());
	EM = ES = 0.0;
	for (i = 0; i < 128; ++i) m[i] = s[i] = 0.0;
	for (i = 0; i < 128; ++i) em[i] = es[i] = en[i] = 0.0;

	board_print(board, BLACK, stdout);
	printf("estimate games: trials %lld, pass %s, size %dx%d\n", n, bool_string[count_pass], size, size);

	t = -cpu_clock();
	for (j = 1; j <= n; ++j) {
		double trial_total = 0.0;
		for (i = 0; i < 128; ++i) x[i] = 0.0;
		if (size == 6)  estimate_game_6x6(board, 1, count_pass, &r, x);
		else estimate_game(board, 1, count_pass, &r, x);
		for (i = 1; x[i]; ++i) {
			m[i] += x[i]; s[i] += x[i] * x[i];
			trial_total += x[i];
		}

		// Each trial contributes one sample to the total and its variance.
		{
			const double delta = trial_total - total_mean;
			total_mean += delta / j;
			total_squared_deviations += delta * (trial_total - total_mean);

			em[i] += x[i - 1]; es[i] += x[i - 1] * x[i - 1];
			EM += x[i - 1]; ES += x[i - 1] * x[i - 1];
			en[i]++;
		}
	}
	t += cpu_clock();

	printf("%5s           moves         accuracy         games         accuracy\n", ply_string(count_pass));
	puts("------------------------------------------------------------------");
	for (i = 1; m[i] || en[i]; ++i) {
		m[i] /= n;
		s[i] = sqrt((s[i] / n - m[i] * m[i])/ (n - 1));
		printf("%5d: %e +/- %e; ", i, m[i], s[i]);

		if (en[i]) {
			em[i] /= n;
			es[i] = sqrt((es[i] / n - em[i] * em[i]) / (n - 1));
			printf("%e +/- %e;", em[i], es[i]);
		}
		putchar('\n');
	}
	EM /= n;
	ES = sqrt((ES / n - EM * EM)/n);
	printf("Total %e +/- %e: %e +/- %e in", total_mean, sqrt(total_squared_deviations) / n, EM, ES);
	time_print(t, false, stdout); printf("\n");
}

/**
 * @brief Estimate move counts from a single game.
 *
 * @param board Board
 * @param ply Ply.
 * @param r random generator.
 * @param move move array.
 * @param max_mobility Highest mobility count.
 * @param max_empties Stage of highest mobility.
 * @param n test counter.
 */

static void test_mobility(const Board *board, const int ply, Random *r, int *move, int *max_mobility, int *max_empties, const unsigned long long n)
{
	unsigned long long moves;
	int x, i, k, e;
	Board next;

	e = board_count_empties(board);

	if (e > *max_mobility) {
		moves = board_get_moves(board);
		if (moves) {
			i = bit_count(moves);
			if (i > *max_mobility || (i == *max_mobility && e > *max_empties)) {
				*max_mobility = i;
				*max_empties = e;
				printf("\n after %llu trials:\n\n", n);
				board_print(board, ply % 2, stdout);
				for (k = 1; k < ply; ++k) {
					move_print(move[k], k % 2, stdout);
					putchar(' ');
				}
				putchar('\n');
			}
			moves &= 0x007e7e7e7e7e7e00ULL;
			if (moves) {
				i = random_get(r) % bit_count(moves);
				foreach_bit (x, moves) {
					if (i-- == 0) {
						move[ply] = x;
						board_next(board, x, &next);
						test_mobility(&next, ply + 1, r, move, max_mobility, max_empties, n);
						break;
					}
				}
			}
		} else {
			if (can_move(board->opponent, board->player)) {
				move[ply] = PASS;
				board_next(board, PASS, &next);
				test_mobility(&next, ply + 1, r, move, max_mobility, max_empties, n);
			}
		}
	}
}

/**
 * @brief Move estimate games
 *
 * @param board
 * @param t time to test
 */
void seek_highest_mobility(const Board *board, const unsigned long long t)
{
	int max_mobility = get_mobility(board->player, board->opponent);
	int max_empties = board_count_empties(board);
	const long long t_max = t * 1000 + cpu_clock();
	int i;
	unsigned long long n = 0;
	const int bucket = 10000;
	int x[128];
	Random r;

	random_seed(&r, real_clock());

	while (cpu_clock() < t_max) {
		i = bucket;
		while (i-- > 0) {
			test_mobility(board, 1, &r, x, &max_mobility, &max_empties, ++n);
		}
	}
}

/**
 * Hash entry;
 */
typedef struct {
	Board board;             /**< board */
	GameStatistics stats;    /**< statistics */
	int depth;               /**< depth */
} GameHash;

/** Hash entry initial value */
const GameHash GAME_HASH_INIT = {{0ULL, 0ULL}, {0ULL, 0ULL, 0ULL, 0ULL, 0ULL, 64, 0}, 0};

/** HashTable */
typedef struct {
	GameHash *array; /**< array of hash entries */
	int size;          /**< size */
	int mask;          /**< mask */
	unsigned long long n_tries; /**< n_tries */
	unsigned long long n_hits;  /**< n_tries */
	ShortLock *lock;            /**< for each 256 entries (NULL: one thread) */
} GameHashTable;

/** @brief Lock the entries of a position, when several threads count. */
static inline void gamehash_lock(const GameHashTable *hash, const int i)
{
	if (hash->lock) {
		short_lock(hash->lock + (i >> 8));
		if ((i + 3) >> 8 != i >> 8) short_lock(hash->lock + ((i + 3) >> 8));
	}
}

static inline void gamehash_unlock(const GameHashTable *hash, const int i)
{
	if (hash->lock) {
		if ((i + 3) >> 8 != i >> 8) short_unlock(hash->lock + ((i + 3) >> 8));
		short_unlock(hash->lock + (i >> 8));
	}
}

/**
 * @brief Hash table initialisation
 *
 * @param hash Hash table.
 * @param bitsize Hash table size (as log2(size)).
 */
static void gamehash_init(GameHashTable *hash, int bitsize)
{
	int i;

	hash->size = (1 << bitsize) + 3;
	hash->mask = (1 << bitsize) - 1;
	hash->array = (GameHash*) malloc((hash->size) * sizeof (GameHash));
	if (hash->array == NULL) fatal_error("Cannot allocate perft hashtable.\n");
	for (i = 0; i < hash->size; ++i) hash->array[i] = GAME_HASH_INIT;
	hash->n_tries = hash->n_hits = 0;
	hash->lock = NULL;
}

/**
 * @brief Hash table resource freeing.
 *
 * @param hash Hash table.
 */
static void gamehash_delete(GameHashTable *hash)
{
	free(hash->array);
}

/**
 * @brief Store a game position.
 *
 * @param  hash Hash table.
 * @param b position.
 * @param depth Depth.
 * @param stats position's statistics.
 */
static void gamehash_store(GameHashTable *hash, const Board *b, const int depth, const GameStatistics *stats)
{
	Board u;
	GameHash *i, *j;
	int k;

	if (depth > 2) {
		board_unique(b, &u);
		k = (int) (board_get_hash_code(&u) & hash->mask);
		gamehash_lock(hash, k);
		i = j = hash->array + k;

		i->board = u;
		i->stats = *stats;
		i->depth = depth;
		gamehash_unlock(hash, k);
	}
}

/**
 * @brief Seek for a position in the hash table.
 *
 * @param hash Hash table.
 * @param b position.
 * @param depth Depth.
 * @param stats position's statistics.
 * @return true if no position is found, false otherwise.
 */
static bool gamehash_fail(GameHashTable *hash, const Board *b, const int depth, GameStatistics *stats)
{
	Board u;
	GameHash *i, *j;
	bool fail = true;
	int k;

	if (depth > 2) {
		board_unique(b, &u);
		k = (int) (board_get_hash_code(&u) & hash->mask);
		gamehash_lock(hash, k);
		j = hash->array + k;
		++hash->n_tries;

		for (i = j; i < j + 4; ++i) {
			if (depth == i->depth && i->board.player == u.player && i->board.opponent == u.opponent) {
				*stats = i->stats;
				++hash->n_hits;
				fail = false;
				break;
			}
		}
		gamehash_unlock(hash, k);
	}

	return fail;
}


/**
 * @brief Count games recursively.
 *
 * @param hash Hash table.
 * @param board position.
 * @param depth Depth.
 * @param count_pass Count passes as a move.
 * @param global_stats Game's statistics.
 */
static void quick_count_game_6x6(GameHashTable *hash, const Board *board, const int depth, const bool count_pass, GameStatistics *global_stats)
{
	GameStatistics stats = GAME_STATISTICS_INIT;
	unsigned long long moves;
	int x;
	Board next;

	if (depth == 1) {
		moves = get_moves_6x6(board->player, board->opponent);
		stats.n_moves = stats.max_mobility = stats.min_mobility = bit_count(moves);
		if (moves == 0) {
			if (can_move_6x6(board->opponent, board->player)) {
				stats.n_passes = 1;
				if (!count_pass) {
					next = *board; board_pass(&next);
					stats.n_moves = stats.max_mobility = stats.min_mobility = bit_count(board_get_moves(&next));
				}
			} else {
				const int n_player = bit_count(board->player);
				const int n_opponent = bit_count(board->opponent);
				if (n_player > n_opponent) stats.n_wins = 1;
				else if (n_player == n_opponent) stats.n_draws = 1;
				else stats.n_losses = 1;
			}
		}
	} else if (gamehash_fail(hash, board, depth, &stats)) {
		moves = get_moves_6x6(board->player, board->opponent);
		if (moves) {
			foreach_bit (x, moves) {
				board_next(board, x, &next);
				quick_count_game_6x6(hash, &next, depth - 1, count_pass, &stats);
			}
		} else {
			board_next(board, PASS, &next);
			if (can_move_6x6(next.player, next.opponent)) {
				quick_count_game_6x6(hash, &next, depth - count_pass, count_pass, &stats);
			}
		}
		gamehash_store(hash, board, depth, &stats);
	}
	game_statistics_cumulate(global_stats, &stats);
}

/**
 * @brief Count games recursively.
 *
 * @param  hash Hash table.
 * @param board position.
 * @param depth Depth.
 * @param count_pass Count passes as a move.
 * @param global_stats Game's statistics.
 */
static void quick_count_game(GameHashTable *hash, const Board *board, const int depth, const bool count_pass, GameStatistics *global_stats)
{
	GameStatistics stats = GAME_STATISTICS_INIT;
	unsigned long long moves;
	int x;
	Board next;

	if (depth == 1) {
		moves = board_get_moves(board);
		stats.n_moves = stats.max_mobility = stats.min_mobility = bit_count(moves);
		if (moves == 0) {
			if (can_move(board->opponent, board->player)) {
				stats.n_passes = 1;
				if (!count_pass) {
					next = *board; board_pass(&next);
					stats.n_moves = stats.max_mobility = stats.min_mobility = bit_count(board_get_moves(&next));
				}
			} else {
				const int n_player = bit_count(board->player);
				const int n_opponent = bit_count(board->opponent);
				if (n_player > n_opponent) stats.n_wins = 1;
				else if (n_player == n_opponent) stats.n_draws = 1;
				else stats.n_losses = 1;
			}
		}
	} else if (gamehash_fail(hash, board, depth, &stats)) {
		moves = board_get_moves(board);
		if (moves) {
			foreach_bit (x, moves) {
				board_next(board, x, &next);
				quick_count_game(hash, &next, depth - 1, count_pass, &stats);
			}
		} else {
			board_next(board, PASS, &next);
			if (can_move(next.player, next.opponent)) {
				quick_count_game(hash, &next, depth - count_pass, count_pass, &stats);
			}
		}
		gamehash_store(hash, board, depth, &stats);
	}
	game_statistics_cumulate(global_stats, &stats);
}

/** What the threads that count games with a hash table share: the same table, and the numbers of tries and hits of each thread. */
typedef struct QuickCount {
	GameHashTable view[MAX_THREADS];
	int size;
	bool count_pass;
} QuickCount;

static void quick_count_part(void *data, const Board *board, const int left, const int t, const bool count_pass, GameStatistics *stats)
{
	QuickCount *q = (QuickCount*) data;
	if (q->size == 6) quick_count_game_6x6(q->view + t, board, left, count_pass, stats);
	else quick_count_game(q->view + t, board, left, count_pass, stats);
}

/**
 * @brief Count games.
 *
 * @param board position.
 * @param depth Depth.
 * @param count_pass Count passes as a move.
 * @param size Size of the board (6 or 8).
 */
void quick_count_games(const Board *board, const int depth, const bool count_pass, const int size)
{
	int i;
	long long t;
	GameHashTable hash;
	GameStatistics stats;
	unsigned long long n;

	board_print(board, BLACK, stdout);
	printf("\n%5s           moves        passes          wins         draws        losses    mobility        time   speed\n", ply_string(count_pass));
	puts("------------------------------------------------------------------------------------------------------------------");
	n = 1;
	t = 0;
	for (i = 1; i <= depth; ++i) {
		gamehash_init(&hash, options.hash_table_size);
		t -= cpu_clock();
		stats = GAME_STATISTICS_INIT;
		{
			QuickCount q;
			const int n_locks = (hash.size >> 8) + 1;
			ShortLock *lock = options.n_task > 1 ? (ShortLock*) calloc(n_locks, sizeof *lock) : NULL;
			int k;

			q.size = size;
			q.count_pass = count_pass;
			for (k = 0; k < MAX_THREADS; ++k) { q.view[k] = hash; q.view[k].lock = lock; }
			if (lock == NULL || !count_games_shared(board, i, size, count_pass, &stats, quick_count_part, &q)) quick_count_part(&q, board, i, 0, count_pass, &stats);
			for (k = 0; k < MAX_THREADS; ++k) { hash.n_tries += q.view[k].n_tries; hash.n_hits += q.view[k].n_hits; }
			free((void*) lock);
		}
		t += cpu_clock();
		printf("  %2d, %15llu, %12llu, %12llu, %12llu, %12llu, ", ply_value(i, count_pass, 0), stats.n_moves + stats.n_passes, stats.n_passes, stats.n_wins, stats.n_draws, stats.n_losses);
		printf("  %2d - %2d, ", stats.min_mobility, stats.max_mobility);
		time_print(t, true, stdout);	printf(", ");
		n += stats.n_moves + stats.n_passes;
		print_scientific(n / (0.001 * t + 0.001), "moves/s,", stdout);
		printf("  (h_tries = %lld, h_hits = %lld)\n", hash.n_tries, hash.n_hits);
		gamehash_delete(&hash);
		if (stats.n_moves + stats.n_passes == 0) break;
	}
	printf("Total %12llu\n", n);
	puts("------------------------------------------------------------------------------------------------------------------");
}

/** @brief Put a position in a set, whatever its symmetry. */
void position_set_add(KeySetBuffer *set, const Board *board)
{
	Board u;
	unsigned long long key[2];

	board_unique(board, &u);
	key[0] = u.player;
	key[1] = u.opponent;
	key_set_buffer_add(set, key);
}

unsigned long long shape_unique(unsigned long long);

/** What the threads that look for the positions after a ply more share. */
typedef struct NextPositions {
	const KeySet *now;         /**< the positions (as many discs in all of them) */
	KeySet *next, *shape;      /**< the positions after a ply, and their shapes (NULL: not kept) */
	int size;                  /**< 8 or 6 */
	bool count_pass;
	volatile int todo;
	RaisedFlag failed;         /**< not enough memory */
} NextPositions;

static void next_positions_run(void *v, const int t)
{
	NextPositions *p = (NextPositions*) v;
	KeySetBuffer *b = (KeySetBuffer*) malloc(2 * sizeof *b);
	Board next[MAX_NEXT];
	bool passed, of_next, of_shape;
	unsigned int k;
	int i, j, n;

	(void) t;
	of_next = b && p->next && key_set_buffer_open(b, p->next);
	of_shape = b && p->shape && key_set_buffer_open(b + 1, p->shape);
	if (of_next != (p->next != NULL) || of_shape != (p->shape != NULL)) flag_set(&p->failed);
	while (!flag_is_set(&p->failed) && (i = atomic_add_int(&p->todo, 1)) < KEY_SET_PARTS) {
		const KeySetPart *part = p->now->part + i;
		for (k = 0; k < part->size; ++k) {
			Board board;
			board.player = part->key[2 * (size_t) k];
			board.opponent = part->key[2 * (size_t) k + 1];
			if ((board.player | board.opponent) == 0) continue;
			n = board_get_nexts(&board, p->size, next, &passed);
			if (passed && !p->count_pass) { // (a pass is not a ply here)
				board = next[0];
				n = board_get_nexts(&board, p->size, next, &passed);
			}
			for (j = 0; j < n; ++j) {
				if (p->next) position_set_add(b, next + j);
				if (p->shape) {
					const unsigned long long shape = shape_unique(next[j].player | next[j].opponent);
					key_set_buffer_add(b + 1, &shape);
				}
			}
		}
	}
	if (of_next) key_set_buffer_close(b);
	if (of_shape) key_set_buffer_close(b + 1);
	free(b);
}

/**
 * @brief The positions after a ply more.
 *
 * @param now The positions.
 * @param size 8 or 6.
 * @param next Set to fill with the positions (NULL: they are not kept).
 * @param shape Set to fill with their shapes (NULL: they are not kept).
 * @return false if the memory cannot be allocated.
 */
static bool positions_get_next(const KeySet *now, const int size, const bool count_pass, KeySet *next, KeySet *shape)
{
	const int n_threads = key_set_count(now) < 4096 ? 1 : MIN(options.n_task, MAX_THREADS);
	NextPositions p;

	p.now = now;
	p.next = next;
	p.shape = shape;
	p.size = size;
	p.count_pass = count_pass;
	p.todo = 0;
	p.failed.set = 0;
	run_each(n_threads, n_threads, next_positions_run, &p);
	return !flag_is_set(&p.failed) && !(next && key_set_failed(next)) && !(shape && key_set_failed(shape));
}

/** @return a set with a position (NULL: the memory cannot be allocated). */
static KeySet* key_set_of_board(const Board *board)
{
	KeySet *set = key_set_new(2);
	KeySetBuffer *b = (KeySetBuffer*) malloc(sizeof *b);

	if (set && b && key_set_buffer_open(b, set)) {
		position_set_add(b, board);
		key_set_buffer_close(b);
	} else if (set) flag_set(&set->failed);
	free(b);
	if (set && key_set_failed(set)) { key_set_delete(set); set = NULL; }
	return set;
}

/**
 * @brief Count positions.
 * @param board position.
 * @param depth depth.
 * @param size board_size (8 or 6).
 */
void count_positions(const Board *board, const int depth, const bool count_pass, const int size)
{
	int i;
	unsigned long long n, c;
	long long t;
	KeySet *now, *next;	// the positions after i plies
	bool ok = true;

	board_print(board, BLACK, stdout);
	printf("\n %5s       nodes         total            time   speed\n", ply_string(count_pass));
	puts("----------------------------------------------------------");
	c = 0;
	t = 0;
	now = key_set_of_board(board);
	for (i = 1; i <= depth; ++i) {
		t -= real_clock();
		ok = (next = key_set_new(2)) != NULL && positions_get_next(now, size, count_pass, next, NULL);
		key_set_delete(now);
		now = next;
		if (!ok) break;
		c += (n = key_set_count(now));
		t += real_clock();
		printf("  %2d, %12llu, %12llu, ", ply_value(i, count_pass, 1), n, c);
		time_print(t, true, stdout);	printf(", ");
		print_scientific(c / (0.001 * t + 0.001), "N/s\n", stdout);
	}
	key_set_delete(now);
	puts("----------------------------------------------------------");
	if (!ok) error("not enough memory to count the positions of the next ply\n"); // (up to v4.5.5-nikque.37 the program ended)
}

/**
 * @brief unique shape.
 *
 * @param shape input Shape.
 * @return
 */
unsigned long long shape_unique(unsigned long long shape)
{
	unsigned long long sym, unique;
	int i;

	unique = shape;
	for (i = 1; i < 8; ++i) {
		sym = shape;
		if (i & 1) sym = horizontal_mirror(sym);
		if (i & 2) sym = vertical_mirror(sym);
		if (i & 4) sym = transpose(sym);
		if (unique > sym) unique = sym;
	}

	return unique;
}

/**
 * @brief Count shapes.
 * @param board Board.
 * @param depth depth.
 * @param size size (8 or 6).
 */
void count_shapes(const Board *board, const int depth, const bool count_pass, const int size)
{
	int i;
	unsigned long long n, c;
	long long t;
	KeySet *now, *next, *shape;	// now: the positions after i - 1 plies
	bool ok;

	board_print(board, BLACK, stdout);
	printf("\n %5s       nodes         total            time   speed\n", ply_string(count_pass));
	puts("----------------------------------------------------------");
	c = 0;
	t = 0;
	now = key_set_of_board(board);
	ok = now != NULL;
	for (i = 0; ok && i <= depth; ++i) {
		t -= real_clock();
		if (i == 0) n = 1;
		else { // (the positions after the last ply are not kept: only their shapes are counted)
			next = i < depth ? key_set_new(2) : NULL;
			shape = key_set_new(1);
			ok = shape && (next || i == depth) && positions_get_next(now, size, count_pass, next, shape);
			key_set_delete(now);
			now = next;
			n = ok ? key_set_count(shape) : 0;
			key_set_delete(shape);
			if (!ok) break;
		}
		c += n;
		t += real_clock();
		printf("  %2d, %12llu, %12llu, ", ply_value(i, count_pass, 1), n, c);
		time_print(t, true, stdout);	printf(", ");
		print_scientific(c / (0.001 * t + 0.001), "N/s\n", stdout);
	}
	key_set_delete(now);
	puts("----------------------------------------------------------");
	if (!ok) error("not enough memory to count the shapes of the next ply\n"); // (up to v4.5.5-nikque.37 the program ended)
}

/**
 * @brief seek a game that reach to a position
 *
 * @param target position seeked
 * @param board starting position.
 * @param line line to reach the target position
 */
bool seek_position(const Board *target, const Board *board, Line *line) {
	const unsigned long long mask = target->opponent | target->player;
	unsigned long long moves;
	int x;
	Board next;

	if (board_equal(board, target)) return true;

	moves = board_get_moves(board);
	if (moves) {
		moves &= mask;
		foreach_bit (x, moves) {
			if (!line_push(line, x)) return false; // (a full line)
			board_next(board, x, &next);
			if (seek_position(target, &next, line)) return true;
			line_pop(line);
		}
	} else {
		board_next(board, PASS, &next);
		if (can_move(next.player, next.opponent)) {
			// the pass is in the line, as in the other lines (up to v4.5.5-nikque.15 it was left out: the moves after it
			// were printed with the colors of the other player)
			if (!line_push(line, PASS)) return false;
			if (seek_position(target, &next, line)) return true;
			line_pop(line);
		}
	}

	return false;
}
