/**
 * @file search.h
 *
 * Search's header file.
 *
 * @date 1998 - 2026
 * @author Richard Delorme
 * @version 4.5
 */

#ifndef EDAX_SEARCH_H
#define EDAX_SEARCH_H

#include "bit.h"
#include "board.h"
#include "const.h"
#include "empty.h"
#include "eval.h"
#include "hash.h"
#include "move.h"
#include "util.h"

#include <stdio.h>

/** Selectivity probcut */
typedef struct Selectivity {
	double t;     /**< selectivity value */
	int level;    /**< level of selectivity */
	int percent;  /**< selectivity value as a percentage */
} Selectivity;

struct Task;
struct TaskQueue;

/** Bound */
typedef struct Bound {
	int lower;
	int upper;
} Bound;

/** Result */
typedef struct Result {
	int depth;                   /**< searched depth */
	int selectivity;             /**< searched selectivity */
	int move;                    /**< best move found */
	int score;                   /**< best score */
	Bound bound[BOARD_SIZE + 2]; /**< score bounds / move */
	Line pv;                     /**< principal variation */
	long long time;              /**< searched time */
	unsigned long long n_nodes;  /**< searched node count */
	bool book_move;              /**< book move origin */
	int n_moves;                 /**< total moves to search */
	int n_moves_left;            /**< left moves to search */
	SpinLock spin;
} Result;

/** levels */
extern struct Level {
	unsigned char depth;         /** search depth */
	unsigned char selectivity;   /** search selectivity level */
} LEVEL[61][61];

/** search state */
typedef struct Search {
	Board board;                                  /**< othello board (16) */

	volatile unsigned long long n_nodes;          /**< node counter (8) */
	volatile unsigned long long child_nodes;      /**< node counter (8) */

	Eval eval;                                    /**< eval */

	SquareList empties[BOARD_SIZE + 2];           /**< list of empty squares */
	int player;                                   /**< player color */
	int id;                                       /**< search id */

	HashTable hash_table;                         /**< hashtable */
	HashTable pv_table;                           /**< hashtable for the pv */
	HashTable shallow_table;                      /**< hashtable for short search */
	Hash *thread_hash;                            /**< thread local hash */
	Hash *thread_hash4;                           /**< thread local hash for 4 empties (ENDGAME_HASH4) */
	Hash *thread_hash56;                          /**< thread local hash for 5 and 6 empties (ENDGAME_HASH56) */
	Random random;                                /**< random generator */

	struct TaskStack *tasks;                      /**< available task queue */
	struct Task *task;                            /**< search task */
	SpinLock spin;                                /**< search lock */
	struct Search *parent;                        /**< parent search */
	struct Search *child[MAX_THREADS];            /**< child search */
	struct Search *master;                        /**< master search (parent of all searches)*/
	volatile int n_child;                         /**< search child number */

	int depth;                                    /**< depth level */
	int selectivity;                              /**< selectivity level */
	int probcut_level;                            /**< probcut recursivity level */
	int depth_pv_extension;                       /**< depth for pv_extension */
	ATOMIC Stop stop;                             /**< thinking status */
	bool allow_node_splitting;                    /**< allow parallelism */
	struct {
		long long  extra;                         /**< extra alloted time */
		volatile long long spent;                 /**< time spent thinking */
		bool extended;                            /**< flag to extend time only once */
		bool can_update;                          /**< flag allowing to extend time */
		long long  mini;                          /**< minimal alloted time */
		long long  maxi;                          /**< maximal alloted time */
		long long  base;                          /**< time of the move (time_ext: per-move time) */
		long long  start;                         /**< time when the thinking on this move began (time_ext) */
		long long  target;                        /**< no new iteration that does not fit in it (time_ext; 0: not set) */
		long long  last_iter, prev_iter;          /**< times of the last two iterations (time_ext) */
		long long  iter_start;                    /**< time when the current iteration began (time_ext) */
	} time;                                       /**< time */
	MoveList movelist;                            /**< list of moves */
	int height;                                   /**< search height from root */
	NodeType node_type[GAME_SIZE];                /**< node type (pv node, cut node, all node) */
	Bound stability_bound;                        /**< score bounds according to stable squares */

	struct {
		int depth;                                /**< depth */
		int selectivity;                          /**< final selectivity */
		long long time;                           /**< time in sec. */
		bool time_per_move;                       /**< time_per_move or per game ?*/
		long long time_left;                      /**< clock left when the time of a move is taken from it (0: not so) */
		long long time_least;                     /**< least time of a move in ms: 100, or less when the clock has less for each move left (search_least_time()) */
		long long time_max;                       /**< longest time of a move when it may stretch (0: fixed, as before) */
		int verbosity;                            /**< verbosity level */
		bool keep_date;                           /**< keep date */
		bool ponder_timed;                        /**< pondering in a timed game (lazy auto: midgame, though endless) */
		const char *header;                       /**< header for search output */
		const char *separator;                    /**< separator for search output */
		bool guess_pv;                            /**< guess PV (in cassio mode only) */
		int multipv_depth;                        /**< multi PV depth */
		int hash_size;                            /**< hashtable size */
	} options;                                    /**< local (threadable) options. */

	Result *result;                               /**< shared result */

	void (*observer)(Result*);                    /**< call back function to print search result */
	const ATOMIC bool *stop_pending;              /**< set: search_run() takes the least time (a stop that came before it began), or NULL */
	const ATOMIC bool *cancel_pending;            /**< when set, do not start a cancelled library search */

	/* search-b: after the fields of v4.5.5-nikque.32 */
	unsigned char pv_dev[GAME_SIZE];              /**< moves off the principal variation from the root (search-b, probcut) */
	struct Task *lazy[MAX_THREADS];               /**< lazy helpers at the root (search-b) */
	int n_lazy;                                   /**< number of lazy helpers */
	bool lazy_helper;                             /**< this search is a lazy helper: its root is not the result of the search */
	struct {
		int depth, selectivity;                   /**< level */
		int move, score;                          /**< best move and its score */
		bool known;                               /**< the score is exact at this level (else it is a bound, or nothing is read yet) */
	} whole;                                      /**< the last result with all the moves of the root read (of the master search, under the lock of the result) */
	struct {
		Lock lock;                                /**< taken by who sets the time of the move: the search itself, or play_go() when the pondering becomes the search of the move */
	} clock_set[1];
} Search;

struct Node;

extern const unsigned char QUADRANT_ID[];
extern const unsigned long long quadrant_mask[];
extern const V4DI X_TO_LINES[];
extern const Selectivity selectivity_table[];
extern const double probcut_refit_t[];
extern const int NO_SELECTIVITY;
extern const signed char NWS_STABILITY_THRESHOLD[];
// extern const signed char PVS_STABILITY_THRESHOLD[];
extern const unsigned char SQUARE_TYPE[];

/* function definition */
void search_global_init(void);
void search_init(Search*);
void search_init_with(Search*, const int, const int);
void search_free(Search*);
void search_cleanup(Search*);
void search_setup(Search*);
void search_clone(Search*, Search*);
void search_set_board(Search*, const Board*, const int);
void search_set_level(Search*, const int, const int);
void search_set_ponder_level(Search*, const int, const int);
void search_resize_hashtable(Search*);
void search_set_hash_size(Search*, const int);
void search_alloc_thread_hash(Search*);

void search_set_game_time(Search*, const long long);
void search_set_move_time(Search*, const long long);
void search_set_move_time_limit(Search*, const long long, const long long);
void search_iteration_done(Search*);
void search_iteration_timed(Search*);
bool search_time_ext_on(const Search*);
void search_time_init(Search*);
void search_time_reset(Search*, const Board*);
void search_adjust_time(Search*, const bool);
bool search_continue(Search *);
void search_check_timeout(Search *search);

void search_set_task_number(Search*, const int);

void search_swap_parity(Search*, const int);
// void search_get_movelist(const Search*, MoveList*);
#define search_get_movelist(search,movelist)	movelist_get_moves((movelist), &((search)->board))
// void search_update_endgame(Search*, const Move*);
// void search_restore_endgame(Search*, const Move*);
// void search_pass_endgame(Search*);
void search_update_midgame(Search*, const Move*);
void search_restore_midgame(Search*, int, const Eval*);
void search_update_pass_midgame(Search*, Eval*);
void search_restore_pass_midgame(Search*, const Eval*);
long long search_clock(Search*);
long long search_time(Search*);
unsigned long long search_count_nodes(Search*);
void search_print_pv(Search*, const int, const char*, FILE*);
void search_print(Search*, const int, const int, const char, FILE*);
int get_pv_extension(const int, const int);

void result_print(Result*, FILE*);

// bool search_SC_PVS(Search*, int*, int*, int*);
bool search_SC_NWS(Search*, const int, int*);
bool search_SC_NWS_4(Search*, const int, const int, int*);
// bool search_TC_PVS(HashData*, const int, const int, int*, int*, int*);
bool search_TC_NWS(HashData*, const int, const int, const int, int*);
bool search_TC_NWS_local(HashData*, const int, const int, int*);
// bool search_ETC_PVS(Search*, MoveList*, unsigned long long, const int, const int, int*, int*, int*);
bool search_ETC_NWS(Search*, MoveList*, unsigned long long, const int, const int, const int, int*);

NodeType next_node_type(const NodeType parent, const bool first_move);

int board_solve(const unsigned long long, const int);
int search_solve(const Search*);
int search_solve_0(const Search*);
int NWS_endgame(Search*, const int);

int search_eval_0(Search*);
int lmr_reduction(const Search*, const int, const int, const bool);
int search_eval_1_cpu(Search*, int, int, unsigned long long);
#ifdef __AVX2__
	int search_eval_1_gather(Search *, int, int, unsigned long long);
  #ifdef __AVX512VL__
	int search_eval_1_gather512(Search *, int, int, unsigned long long);
    #ifdef AVX512_PREFER512
	#define search_eval_1(search,alpha,beta,moves)	((options.use_gather) ? search_eval_1_gather512((search), (alpha), (beta), (moves)) : search_eval_1_cpu((search), (alpha), (beta), (moves)))
    #else
	#define search_eval_1(search,alpha,beta,moves)	((options.use_gather > 1) ? search_eval_1_gather512((search), (alpha), (beta), (moves)) :\
		((options.use_gather == 1) ? search_eval_1_gather((search), (alpha), (beta), (moves)) : search_eval_1_cpu((search), (alpha), (beta), (moves))))
    #endif
  #else
	#define search_eval_1(search,alpha,beta,moves)	((options.use_gather) ? search_eval_1_gather((search), (alpha), (beta), (moves)) : search_eval_1_cpu((search), (alpha), (beta), (moves)))
  #endif
#else
	#define search_eval_1(search,alpha,beta,moves)	search_eval_1_cpu((search), (alpha), (beta), (moves))
#endif
int search_eval_2(Search*, int, int, unsigned long long);
int NWS_midgame(Search*, const int, int, struct Node*);
int PVS_midgame(Search*, const int, const int, int, struct Node*);
// static int NWS_shallow(Search*, const int, int, HashTable*);
int PVS_shallow(Search*, int, int, int);

bool is_pv_ok(Search*, int, int);
void record_best_move(Search*, const Move*, const int, const int, const int, const bool);
void search_tell_progress(Search*);
int PVS_root(Search*, const int, const int, const int);
int aspiration_search(Search*, int, int, const int, int);
void iterative_deepening(Search*, int, int);
void search_again(Search*, const int, const int, const int);
void* search_run(void*);
int search_guess(Search*, const Board*);
void search_stop_all(Search*, const Stop);

#define search_set_state(search, stp)	ybwc_store_release(&(search)->stop, (stp))
#if defined(C11_ATOMICS) || defined(__GNUC__) || defined(__clang__) || defined(_M_IX86) || defined(_M_X64)
	#define	search_get_state(search)	ybwc_load_acquire(&(search)->stop)
#else
	static inline Stop search_get_state(const Search *search) { const Stop v = search->stop; MemoryBarrier(); return v; }
#endif

void search_observer(Result*);
void search_set_observer(Search*, void (*Observer)(Result*));

void search_share(const Search*, Search*);
int search_count_tasks(const Search *);

bool is_depth_solving(const int, const int);
int solvable_depth(const long long, int);
long long search_least_time(const long long, const int);
void search_edax_clock(const long long, const int, const int, long long*, long long*);
void search_update_speed(Search*);
void pv_debug(Search*, const Move*, FILE*);
int search_get_pv_cost(Search*);
void log_current_move(Log*, Search*, const Move*, const int, const int, const bool);
int search_bound(const Search*, int);

#if defined(hasSSE2) || defined(__ARM_NEON) || defined(USE_GAS_X86) || defined(USE_MSVC_X86) || defined(ANDROID)
  #ifdef __AVX2__
	#define	mm_malloc(s)	_mm_malloc((s), 32)
	#define	mm_free(p)	_mm_free(p)
  #elif defined(hasSSE2) && !defined(ANDROID)
	#define	mm_malloc(s)	_mm_malloc((s), 16)
	#define	mm_free(p)	_mm_free(p)
  #elif defined(_MSC_VER)
	#define	mm_malloc(s)	_aligned_malloc((s), 16)
	#define	mm_free(p)	_aligned_free(p)
  #else
	static inline void *mm_malloc(size_t s) {
		void *p = malloc(s + 16 + sizeof(void *));
		if (!p) return p;
		void **q = (void **)(((size_t) p + 15 + sizeof(void *)) & -16);
		*(q - 1) = p;
		return (void *) q;
	}
	#define mm_free(p)	free(*((void **)(p) - 1))
  #endif
#else
	#define	mm_malloc(s)	malloc(s)
	#define	mm_free(p)	free(p)
#endif

#ifdef hasSSE2	// search->board is aligned
	#define	search_pass(search)	_mm_store_si128((__m128i *) &(search)->board, _mm_shuffle_epi32(*(__m128i *) &(search)->board, 0x4e))
#else
	#define	search_pass(search)	board_pass(&(search)->board)
#endif

#endif
