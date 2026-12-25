/**
 * @file root.c
 *
 * Search near the end of the game.
 *
 * @date 1998 - 2026
 * @author Richard Delorme
 * @author Toshihiko Okuhara
 * @version 4.5
 */

#include "search.h"

#include "bit.h"
#include "options.h"
#include "stats.h"
#include "util.h"
#include "ybwc.h"
#include "settings.h"

#include <stdlib.h>
#include <assert.h>

extern Log search_log;
extern Log engine_log;

/**
 * @brief Debug PV.
 *
 * @param search Search.
 * @param bestmove Best move.
 * @param f Output stream.
 */
void pv_debug(Search *search, const Move *bestmove, FILE *f)
{
	Board board;
	Move move;
	int x;
	unsigned long long hash_code;
	HashData hash_data;
	char s[4];
	int player = BLACK;

	spin_lock(&search->result->spin);

	board = search->board;
	if (search->height == 1) { // hack to call this function from height 1 or 0
		board_restore(&board, bestmove);
	}

	x = bestmove->x;
	fprintf(f, "pv = %s ", move_to_string(x, player, s));
	if (hash_get_from_board(&search->pv_table, &board, &hash_data)) {
		fprintf(f, ":%02d@%d%%[%+03d,%+03d]; ", hash_data.draft.c.depth,
			selectivity_table[hash_data.draft.c.selectivity].percent, hash_data.rec.bounds.lower, hash_data.rec.bounds.upper);
	}
	while (x < NOMOVE) {
		board_get_move_flip(&board, x, &move);
		board_update(&board, &move);
		player ^= 1;

		hash_code = board_get_hash_code(&board);
		if (hash_get(&search->pv_table, &board, hash_code, &hash_data)) {
			x = hash_data.rec.move[0];
			fprintf(f, "%s:%02d@%d%%[%+03d,%+03d]; ", move_to_string(x, player, s), hash_data.draft.c.depth,
				selectivity_table[hash_data.draft.c.selectivity].percent, hash_data.rec.bounds.lower, hash_data.rec.bounds.upper);
		} else if (hash_get(&search->hash_table, &board, hash_code, &hash_data)) {
			x = hash_data.rec.move[0];
			fprintf(f, "{%s}:%2d@%d%%[%+03d,%+03d]; ", move_to_string(x, player, s), hash_data.draft.c.depth,
				selectivity_table[hash_data.draft.c.selectivity].percent, hash_data.rec.bounds.lower, hash_data.rec.bounds.upper);
		} else {
			x = board_pass_or_forced_move(&board);
			if (x < NOMOVE)
				fprintf(f, "(%s); ", move_to_string(x, player, s));
		}
	}
	fputc('\n', f);
	fflush(f);

	spin_unlock(&search->result->spin);
}

/**
 * @brief Check if PV is ok.
 *
 * @param search Search.
 * @param bestmove Best move.
 * @param search_depth Depth.
 * @return true if PV is ok.
 */
bool is_pv_ok(Search *search, int bestmove, int search_depth)
{
	Board board;
	Move move;
	int x;
	unsigned long long hash_code;
	HashData hash_data;

	board = search->board;

	x = bestmove;
	while (search_depth > 0 && x < NOMOVE) {
		if (x != PASS) --search_depth;
		board_get_move_flip(&board, x, &move);
		board_update(&board, &move);

		x = board_pass_or_forced_move(&board);
		if (x == NOMOVE) {
			hash_code = board_get_hash_code(&board);
			if (hash_get(&search->pv_table, &board, hash_code, &hash_data)
			 || hash_get(&search->hash_table, &board, hash_code, &hash_data)) {
				x = hash_data.rec.move[0];
			} else break;
			if (hash_data.draft.c.depth < search_depth || hash_data.draft.c.selectivity < search->selectivity
				|| hash_data.rec.bounds.lower != hash_data.rec.bounds.upper) return false;
			if (x == NOMOVE) return false;
		}
	}
	return true;
}


/**
 * @brief Guess a move.
 *
 * this function is used when no move is found in the position retrieved
 * from the hash table, meaning a fail-low search without a good move happened.
 * A move is guessed after a "shallow search".
 *
 * @param search Search.
 * @param board Board to guess move from.
 * @return a best move guessed from a shallow search (depth = 6).
 */
static int guess_move(Search *search, Board *board)
{
	HashData hash_data;
	Board saved = search->board;

	search->board = *board; search_setup(search);

	PVS_shallow(search, SCORE_MIN, SCORE_MAX, MIN(search->eval.n_empties, 6));
	hash_get_from_board(&search->shallow_table, board, &hash_data);

	search->board = saved; search_setup(search);
	return hash_data.rec.move[0];
}

/**
 * @brief Tell the observer what the search has found so far, while it goes on.
 *
 * The result has the depth and the selectivity of the stage that is being read as soon as its first move is, when
 * nothing is known of the other moves: a score was told as proven (100%) while a move not read yet was better. It is
 * told here with the level of the last stage of which all the moves have been read. (The result itself, that the
 * search uses, does not change; at the end of each stage it is told as it is: aspiration_search().)
 *
 * @param search Search.
 */
void search_tell_progress(Search *search)
{
	const Search *const master = search->master;
	Result now;

	spin_lock(&search->result->spin);
	now = *search->result;
	now.depth = master->whole.depth;
	now.selectivity = master->whole.selectivity;
	spin_unlock(&search->result->spin);
	spin_init(&now.spin);
	search->observer(&now);
	spin_free(&now.spin);
}

/**
 * @brief Record best move.
 *
 * @param search Search.
 * @param bestmove Best move.
 * @param alpha Alpha Bound.
 * @param beta Beta Bound.
 * @param depth Depth.
 * @param whole All the moves of the root have been read (false: other moves are not, and may be better).
 */
void record_best_move(Search *search, const Move *bestmove, const int alpha, const int beta, const int depth, const bool whole)
{
	Board board;
	Move move;
	Result *result = search->result;
	int x;
	unsigned long long hash_code;
	HashData hash_data;
	bool has_changed;
	Bound *bound = result->bound + bestmove->x;
	bool fail_low;
	bool guess_pv;
	int expected_depth, expected_selectivity, tmp;
	Bound expected_bound;

	board = search->board;

	spin_lock(&result->spin);

	has_changed = (result->move != bestmove->x || result->depth != depth || result->selectivity != search->selectivity);

	result->move = bestmove->x;
	result->score = bestmove->score;

	assert(search->stability_bound.lower <= result->score && result->score <= search->stability_bound.upper);

	if (result->score < beta && result->score < bound->upper) bound->upper = result->score;
	if (result->score > alpha && result->score > bound->lower) bound->lower = result->score;
	if (bound->lower > bound->upper) {
		if (result->score < beta) bound->upper = result->score; else bound->upper = search->stability_bound.upper;
		if (result->score > alpha) bound->lower = result->score; else bound->lower = search->stability_bound.lower;
	}

	expected_depth = result->depth = depth;
	expected_selectivity = result->selectivity = search->selectivity;
	expected_bound = *bound;

	line_init(&result->pv, search->player);
	x = bestmove->x;

	guess_pv = (search->options.guess_pv && depth == search->eval.n_empties && (bestmove->score <= alpha || bestmove->score >= beta));
	fail_low = (bestmove->score <= alpha);

	while (x < NOMOVE) {
		board_get_move_flip(&board, x, &move);
		if (board_check_move(&board, &move)) {
			board_update(&board, &move);
			if (move.x != PASS) --expected_depth; // a pass is searched at the same depth (as in is_pv_ok; up to v4.5.5-nikque.15 the depth went down)
			tmp = expected_bound.upper; expected_bound.upper = -expected_bound.lower; expected_bound.lower = -tmp;
			fail_low = !fail_low;
			line_push(&result->pv, move.x);

			// PVS_shallow() does not store a position with one move, or a pass (nor at depth 2...): its only move is
			// the guess (up to v4.5.5-nikque.15 the line stopped there, and a debug build failed its assertion)
			x = board_pass_or_forced_move(&board);
			if (x == NOMOVE) {
				hash_code = board_get_hash_code(&board);
				if ((hash_get(&search->pv_table, &board, hash_code, &hash_data) || hash_get(&search->hash_table, &board, hash_code, &hash_data))
				 && (hash_data.draft.c.depth >= expected_depth && hash_data.draft.c.selectivity >= expected_selectivity)
				 && (hash_data.rec.bounds.upper <= expected_bound.upper && hash_data.rec.bounds.lower >= expected_bound.lower)) {
					x = hash_data.rec.move[0];
 				}
 				if (guess_pv && x == NOMOVE && fail_low) x = guess_move(search, &board);
			}
		} else x = NOMOVE;
	}

	result->time = search_time(search->master);
	result->n_nodes = search_count_nodes(search->master); // (search may be a helper: its own count is not the search's)

	spin_unlock(&result->spin);
	MSC_VZEROUPPER;

	if (log_is_open(&search_log)) {
		lock(&search_log.lock);
			fprintf(search_log.f, "%2d> => BEST MOVE FOUND! ", search->id);
			fprintf(search_log.f, "level = %2d@%2d%% ; ", result->depth, selectivity_table[result->selectivity].percent);
			fprintf(search_log.f, "ab = [%+03d, %+03d], ", alpha, beta);
			fprintf(search_log.f, "stability bounds = [%+03d, %+03d]: ", search->stability_bound.lower, search->stability_bound.upper);
			fprintf(search_log.f, "%+03d ≤ score = %+03d ≤ %+03d; time = ", result->bound[result->move].lower, result->score, result->bound[result->move].upper);
			time_print(result->time, false, search_log.f);
			fprintf(search_log.f, "; nodes = %lld N;", result->n_nodes);
			if (result->time > 0) fprintf(search_log.f, " speed = %9.0f Nps", 1000.0 * result->n_nodes / result->time);
			fprintf(search_log.f, "\n%2d>   pv = ", search->id);
			line_print(&result->pv, (result->pv.n_moves + 1) * 3, ' ', search_log.f);
			fprintf(search_log.f, "\n%2d>   pv-debug = ", search->id);
			pv_debug(search, bestmove, search_log.f);
		unlock(&search_log.lock);
	}

	if (has_changed && options.noise <= depth && search->options.verbosity == 3) {
		if (whole) search->observer(search->result);
		else search_tell_progress(search);
	}
}

void log_current_move(Log *log, Search *search, const Move *move, const int alpha, const int beta, const bool parallel) {
	char s[4];

	if (log_is_open(log)) {
		lock(&log->lock);
		fprintf(log->f, "%2d> current move: %s [%+03d, %+03d], %s => %+03d; ", search->id, (parallel ? " // ":" -- "), alpha, beta, move_to_string(move->x, BLACK, s), move->score);
		pv_debug(search, move, log->f);
		unlock(&log->lock);
	}
}

/**
 * @brief bound root scores according to stable squares
 *
 * @param search Position to search.
 * @param score score to bound.
 * @return score;
 */
int search_bound(const Search *search, int score)
{
	if (score < search->stability_bound.lower) score = search->stability_bound.lower;
	if (score > search->stability_bound.upper) score = search->stability_bound.upper;
	return score;
}

/**
 * @brief Reroute the PVS between midgame,endgame or terminal PVS.
 *
 * @param search Search.
 * @param alpha Alpha bound.
 * @param beta Beta bound.
 * @param depth Depth.
 * @param node Node position.
 * @return A score, as a disc difference.
 */
static int search_route_PVS(Search *search, int alpha, int beta, const int depth, Node *node)
{
	int score;

	assert(alpha < beta);
	assert(SCORE_MIN <= alpha);
	assert(beta <= SCORE_MAX);
	assert(depth >= 0 && depth <= search->eval.n_empties);

	if (depth == search->eval.n_empties) {
		if (depth == 0) score = search_solve_0(search);
		else score = PVS_midgame(search, alpha, beta, depth, node);
	} else {
		if (depth == 0) score = search_eval_0(search);
		else if (depth == 1) score = -search_eval_1(search, -beta, -alpha, board_get_moves(&search->board));
		else if (depth == 2) score = search_eval_2(search, alpha, beta, board_get_moves(&search->board));
		else score = PVS_midgame(search, alpha, beta, depth, node);
	}

	score = -search_bound(search, -score);
	assert(SCORE_MIN <= score && score <= SCORE_MAX);

	return score;
}

/**
 * @brief Compute a cost as a combination of node count, depth, etc. from hash_table.
 *
 * The board is supposed to be updated by a move after the root position.
 *
 * @param search Search.
 * @return A search cost.
 */
int search_get_pv_cost(Search *search)
{
	HashTable *hash_table = &search->hash_table;
	HashTable *pv_table = &search->pv_table;
	HashTable *shallow_table = &search->shallow_table;
	HashData hash_data;
	const unsigned long long hash_code = board_get_hash_code(&search->board);

	if ((hash_get(pv_table, &search->board, hash_code, &hash_data) || hash_get(hash_table, &search->board, hash_code, &hash_data) || hash_get(shallow_table, &search->board, hash_code, &hash_data))) {
		return writable_level(&hash_data) & 0x00ffffff;	// ignore date, cost is most important
	}
	return 0;
}

/**
 * @brief Principal Variation Search algorithm at the root of the tree.
 *
 * this function solves the position provided within the limits set by the alpha
 * and beta score. The movelist parameter is updated so that the bestmove is the
 * first of the list when the search ended.
 *
 * @param search Search.
 * @param alpha Alpha bound.
 * @param beta Beta bound.
 * @param depth Remaining depth.
 * @return A score, as a disc difference.
 */
int PVS_root(Search *search, const int alpha, const int beta, const int depth)
{
	unsigned long long hash_code;
	HashStoreData hash_data;
	MoveList *const movelist = &search->movelist;
	Move *move;
	Node node;
	Eval eval0;
	Board board0;
	long long nodes_org = search_count_nodes(search);
	assert(alpha < beta);
	assert(SCORE_MIN <= alpha && alpha <= SCORE_MAX);
	assert(SCORE_MIN <= beta && beta <= SCORE_MAX);
	assert(depth > 0 && depth <= search->eval.n_empties);

	search->probcut_level = 0;
	search->result->n_moves_left = search->result->n_moves;

	cassio_debug("PVS_root [%d, %d], %d@%d%%\n", alpha, beta, depth, selectivity_table[search->selectivity].percent);
	if (search->options.verbosity == 4) printf("PVS_root [%d, %d], %d@%d%%\n", alpha, beta, depth, selectivity_table[search->selectivity].percent);
	SEARCH_STATS(++statistics.n_PVS_root);
	SEARCH_UPDATE_INTERNAL_NODES(search->n_nodes);

	node_init(&node, search, alpha, beta, depth, movelist->n_moves, NULL);
	node.pv_node = true;
	search->node_type[0] = PV_NODE;
	search->time.can_update = false;

	// special cases: pass or game over
	if (movelist_is_empty(movelist)) {
		move = movelist->move->next = movelist->move + 1;
		move->next = NULL; // (the list was left open: the next aspiration_search() followed a pointer that nothing had set)
		move->flipped = 0;
		if (can_move(search->board.opponent, search->board.player)) {
			search_update_pass_midgame(search, &eval0);
			node.bestscore = move->score = -search_route_PVS(search, -node.beta, -node.alpha, depth, &node);
			search_restore_pass_midgame(search, &eval0);
			node.bestmove =  move->x = PASS;
		} else  { // game over
			node.bestscore =  move->score = search_solve(search);
			move->x = NOMOVE;
		}

	} else {
		// first move
		board0 = search->board;
		eval0 = search->eval;
		if ((move = node_first_move(&node, movelist))) {
			assert(board_check_move(&search->board, move));
			search_update_midgame(search, move); search->node_type[search->height] = PV_NODE;
				move->score = -search_route_PVS(search, -beta, -alpha, depth - 1, &node);
				move->cost = search_get_pv_cost(search);
				assert(SCORE_MIN <= move->score && move->score <= SCORE_MAX);
				assert(search->stability_bound.lower <= move->score && move->score <= search->stability_bound.upper);
			search_restore_midgame(search, move->x, &eval0);
			search->board = board0;
			log_current_move(&search_log, search, move, alpha, beta, false);
			node_update(&node, move);
			if (search->options.verbosity == 4) pv_debug(search, move, stdout);

			search->time.can_update = true;

			// other moves : try to refute the first/best one
			while ((move = node_next_move(&node))) {
				const int shared_alpha = ybwc_load(&node.alpha);
				const int alpha = depth > search->options.multipv_depth ? shared_alpha : SCORE_MIN;
				if (shared_alpha >= node.beta) break;

				assert(board_check_move(&search->board, move));
				if (depth > search->options.multipv_depth && node_split(&node, move)) {
				} else {
					search_update_midgame(search, move);
					if (options.pc_dev_root) ++search->pv_dev[search->height];
						move->score = -search_route_PVS(search, -alpha - 1, -alpha, depth - 1, &node);
						if (alpha < move->score && move->score < beta) {
							if (options.pc_dev_root) --search->pv_dev[search->height]; // (searched again as the principal variation)
							search->node_type[search->height] = PV_NODE;
							move->score = -search_route_PVS(search, -beta, -alpha, depth - 1, &node);
						}
						move->cost = search_get_pv_cost(search);
					assert(SCORE_MIN <= move->score && move->score <= SCORE_MAX);
					search_restore_midgame(search, move->x, &eval0);
					search->board = board0;
					log_current_move(&search_log, search, move, alpha, beta, false);
					node_update(&node, move);
					assert(SCORE_MIN <= node.bestscore && node.bestscore <= SCORE_MAX);
				}
				if (search->options.verbosity == 4) pv_debug(search, move, stdout);
				if (search_time(search) > search->time.maxi && node.bestscore > alpha) search_set_state(search, STOP_TIMEOUT);
			}
			node_wait_slaves(&node);
		}
	}

	if (search_get_state(search) == RUNNING) {
		hash_code = board_get_hash_code(&search->board);
		hash_get(&search->pv_table, &search->board, hash_code, &hash_data.data);
		if (movelist->n_moves) {	// 4.5.1
			if (depth < search->options.multipv_depth) movelist_sort(movelist);
			else movelist_sort_cost(movelist, &hash_data.data);
			movelist_sort_bestmove(movelist, node.bestmove);
		}
		record_best_move(search, movelist_first(movelist), alpha, beta, depth, true);

		if (movelist->n_moves == get_mobility(search->board.player, search->board.opponent)) {
			hash_data.data.draft.c.depth = depth;
			hash_data.data.draft.c.selectivity = search->selectivity;
			hash_data.data.draft.c.cost = last_bit(search_count_nodes(search) - nodes_org);
			hash_data.data.rec.move[0] = node.bestmove;
			hash_data.alpha = alpha;
			hash_data.beta = beta;
			hash_data.newscore = node.bestscore;

			hash_store(&search->hash_table, &search->board, hash_code, &hash_data);
			if (search->options.guess_pv) hash_force(&search->pv_table, &search->board, hash_code, &hash_data);
			else hash_store(&search->pv_table, &search->board, hash_code, &hash_data);
		}

		assert(SCORE_MIN <= node.bestscore && node.bestscore <= SCORE_MAX);

	}

	MSC_VZEROUPPER;
	node_free(&node);

	return node.bestscore;
}

/** The result, as something known with all the moves of the root read (its lock is held). */
static void root_set_whole(Search *search)
{
	const Result *const result = search->result;

	search->whole.depth = MAX(0, result->depth);
	search->whole.selectivity = result->selectivity;
	search->whole.move = result->move;
	search->whole.score = result->score;
	search->whole.known = (result->bound[result->move].lower == result->score && result->bound[result->move].upper == result->score);
}

/** A window of a stage has been searched: when its score is known, the result is that of the whole stage (it may be searched again for its line of moves). */
static void root_end_window(Search *search)
{
	const Result *const result = search->result;

	if (search->stop != RUNNING) return;
	spin_lock(&search->result->spin);
	if (result->bound[result->move].lower == result->score && result->bound[result->move].upper == result->score) root_set_whole(search);
	spin_unlock(&search->result->spin);
}

/**
 * @brief The stage that goes to the end of the game at 100% has been stopped: tell what is known.
 *
 * The result is recorded each time a move becomes the best one, as soon as the first move is read. Its score is then
 * the exact one of this move, or a bound of it, and nothing is known of the others: it was told as the exact score of
 * the position, when the time ended or after a stop. Now 100% is told only when all the moves have been read and the
 * score is known; else the depth and the selectivity are those of the stage before. The move and the score stay the
 * best ones found, as they have always been.
 *
 * @param search Search.
 * @param depth Depth of the stage before.
 * @param selectivity Selectivity of the stage before.
 */
static void root_stopped(Search *search, const int depth, const int selectivity)
{
	Result *const result = search->result;

	if (search->stop == RUNNING) return;
	spin_lock(&result->spin);
	if (result->depth >= search->eval.n_empties && result->selectivity >= NO_SELECTIVITY
	&& !(search->whole.known && search->whole.depth >= search->eval.n_empties && search->whole.selectivity >= NO_SELECTIVITY
	  && search->whole.move == result->move && search->whole.score == result->score)) {
		result->depth = depth;
		result->selectivity = MIN(selectivity, NO_SELECTIVITY - 1);
	}
	spin_unlock(&result->spin);
}

/**
 * @brief Aspiration window.
 *
 * @param search Search.
 * @param alpha Alpha bound.
 * @param beta Beta bound.
 * @param depth Depth.
 * @param score Previous score.
 * @return A score.
 */
int aspiration_search(Search *search, int alpha, int beta, const int depth, int score)
{
	int low, high, left, right;
	int width;
	int i;
	int old_score;
	Move *move;
	int depth_before, selectivity_before;
	extern Log xboard_log;

	assert(alpha < beta);
	assert(SCORE_MIN <= alpha && alpha <= SCORE_MAX);
	assert(SCORE_MIN <= beta && beta <= SCORE_MAX);
	assert(SCORE_MIN <= score && score <= SCORE_MAX);
	assert(depth >= 0 && depth <= search->eval.n_empties);

	log_print(&xboard_log, "edax (search)> search [%d, %d] %d (%d)\n", alpha, beta, depth, score);

	if (is_depth_solving(depth, search->eval.n_empties)) {
		alpha -= (alpha & 1);
		beta += (beta & 1);
	}

	// at shallow depths always use a large window, for better move ordering
	if (depth <= search->options.multipv_depth) {
		alpha = SCORE_MIN;
		beta = SCORE_MAX;
	}

	high = MIN(SCORE_MAX, search->stability_bound.upper + 2);
	low = MAX(SCORE_MIN, search->stability_bound.lower - 2);
	// The window is narrowed to the scores the stable discs allow only when the two meet: a window wholly above
	// (or below) them is kept as it is, and the search fails low (or high) at it, as its bounds ask. (Up to
	// v4.5.5-nikque.33 such a window was turned upside down: alpha >= beta.)
	if (alpha < high && low < beta) {
		if (alpha < low) alpha = low;
		if (beta > high) beta = high;
	}
	assert(alpha < beta);
	if (score < low) score = low; else if (score > high) score = high;
	if (score < alpha) score = alpha; else if (score > beta) score = beta;
	if (log_is_open(&search_log)) {
		lock(&search_log.lock);
		fprintf(search_log.f, "%2d> initial aspiration window = [%+03d, %+03d]\n", search->id, low, high);
		fflush(search_log.f);
		unlock(&search_log.lock);
	}

	// what is told while the moves of this stage are read, or if it is stopped: the result of the stage before
	spin_lock(&search->result->spin);
	root_set_whole(search);
	depth_before = search->whole.depth;
	selectivity_before = search->whole.selectivity;
	spin_unlock(&search->result->spin);

	foreach_move(move, search->movelist) {
		search->result->bound[move->x].lower = low;
		search->result->bound[move->x].upper = high;
	}
	if (movelist_is_empty(&search->movelist)) {	// (a pass: the bounds of the stage before are not those of this one either)
		search->result->bound[PASS].lower = low;
		search->result->bound[PASS].upper = high;
	}

	width = 10 - depth; if (width < 1) width = 1;
	if ((width & 1) && depth == search->eval.n_empties) ++width;

	for (i = 0; i < 10; ++i) {
		old_score = score;

		// if in multipv mode or the alphabeta window is already small, search directly
		if (depth <= search->options.multipv_depth || beta - alpha <= 2 * width) {
			if (log_is_open(&search_log)) {
				lock(&search_log.lock);
				fprintf(search_log.f, "%2d> direct root_PVS [%+3d, %+3d]:\n", search->id, alpha, beta);
				fflush(search_log.f);
				unlock(&search_log.lock);
			}
			score = PVS_root(search, alpha, beta, depth);
			root_end_window(search);
		} else { // otherwise iterate search with small windows until the score is bounded by the window, or a cut
			left = right = (i <= 0 ? 1 : i) * width;
			for (;;) {
				low = score - left; if (low < alpha) low = alpha;
				high = score + right; if (high > beta) high = beta;
				if (low >= high) break;
				if (low >= SCORE_MAX) low = SCORE_MAX - 1;
				if (high <= SCORE_MIN) high = SCORE_MIN + 1;
				if (log_is_open(&search_log)) {
					lock(&search_log.lock);
					fprintf(search_log.f, "%2d> aspiration search [%+3d, %+3d]:\n", search->id, low, high);
					fflush(search_log.f);
					unlock(&search_log.lock);
				}

				score = PVS_root(search, low, high, depth);
				root_end_window(search);

				if (search_get_state(search) != RUNNING) break;

				if (score <= low && score > alpha && left > 0) {
					left *= 2;
					right = 0;
				} else if (score >= high && score < beta && right > 0) {
					left = 0;
					right *= 2;
				} else break;
			}
		}
		// emergency stop
		if (search_get_state(search) != RUNNING) break;

		// check PV if alpha < score < beta
		if (is_depth_solving(depth, search->eval.n_empties)
		&& ((alpha < score && score < beta) || (score == alpha && score == options.alpha) || (score == beta && score == options.beta))
		&& !is_pv_ok(search, search->result->move, depth)) {
			if (log_is_open(&search_log)) {
				lock(&search_log.lock);
				fprintf(search_log.f, "%2d> *** WRONG PV => re-research ***\n%2d> ", search->id, search->id);
				pv_debug(search, movelist_first(&search->movelist), search_log.f);
				putc('\n', search_log.f); fflush(search_log.f);
				unlock(&search_log.lock);
			}
			if (options.debug_cassio) {
				printf("DEBUG: Wrong PV: "); pv_debug(search, movelist_first(&search->movelist), stdout); putchar('\n'); fflush(stdout); 
				if (log_is_open(&engine_log)) {
					fprintf(engine_log.f, "DEBUG: Wrong PV: "); pv_debug(search, movelist_first(&search->movelist), engine_log.f);
					putc('\n', engine_log.f); fflush(engine_log.f);
				}
			}
			continue;
		}
		if (is_depth_solving(depth, search->eval.n_empties) && (score & 1)) {
			if (log_is_open(&search_log)) {
				lock(&search_log.lock);
				fprintf(search_log.f, "%2d> *** UNEXPECTED ODD SCORE (score=%+d) => re-research ***\n", search->id, score);
				fflush(search_log.f);
				unlock(&search_log.lock);
			}
			cassio_debug("wrong odd score => re-research.\n");
			continue;
		}
		if (score == old_score) break;
	}

	if (search_get_state(search) == RUNNING) record_best_move(search, movelist_first(&search->movelist), alpha, beta, depth, true);
	root_stopped(search, depth_before, selectivity_before);
	search->result->time = search_time(search);
	search->result->n_nodes = search_count_nodes(search);
	if (options.noise <= depth && search->options.verbosity >= 2) {
		search->observer(search->result);
	}
	log_print(&search_log, "\n");

	return score;
}

/**
 * @brief Retrieve the last level of the search.
 *
 * @param search Search.
 * @param depth Depth of the last search.
 * @param selectivity Selectivity of the last search.
 */
static bool get_last_level(Search *search, int *depth, int *selectivity)
{
	int i, d, s, x;
	Board board;
	Move move;
	unsigned long long hash_code;
	HashData hash_data;

	board = search->board;

	*depth = *selectivity = -1;

	for (i = 0; i < 4; ++i) {
		hash_code = board_get_hash_code(&board);
		if (hash_get(&search->pv_table, &board, hash_code, &hash_data)
		 || hash_get(&search->hash_table, &board, hash_code, &hash_data)) {
			x = hash_data.rec.move[0];
		} else break;

		d = hash_data.draft.c.depth + i;
		s = hash_data.draft.c.selectivity;

		if (d > *depth) *depth = d;
		if (s > *selectivity) *selectivity = s;

		board_get_move_flip(&board, x, &move);
		board_update(&board, &move);

		if (x == PASS) --i;
	}

	return *depth > -1 && *selectivity > -1;
}




/**
 * @brief Stop the lazy helpers of the root and wait for them (search-b).
 *
 * @param search Search.
 */
static void lazy_stop(Search *search)
{
	int i;
	for (i = 0; i < search->n_lazy; ++i) search_set_state(search->lazy[i]->search, STOP_PARALLEL_SEARCH);
	for (i = 0; i < search->n_lazy; ++i) while (ybwc_load_acquire(&search->lazy[i]->run)) cpu_pause();
	search->n_lazy = 0;
}

/**
 * @brief Number of lazy helpers of a search (option lazy).
 *
 * With auto: one helper for a midgame search of at least 4 threads, none else. The measures of 2026-11-22 (4 threads,
 * time of the same searches): one helper is the fastest in the midgame, a search to the end and one of 2 threads are
 * slower with it. A search that goes to the end is one whose depth reaches it and which has no time limit, or the
 * time to solve in this move; a timed search also gets no helper for its iterations of the selectivity at the
 * depth of the end (lazy_selective_helpers). Pondering in a timed game has no limit, but is judged by the time
 * of a move: in the midgame it has a helper. A search of some of the moves only (hint, analyze) has no helper: a helper searches
 * all the moves of the root.
 *
 * @param search Search, with the time of the move set.
 * @return number of helpers.
 */
static int lazy_helpers(const Search *search)
{
	const int n_tasks = search_count_tasks(search);
	if (options.lazy == LAZY_AUTO && (n_tasks < LAZY_AUTO_TASKS
	    || !search->allow_node_splitting || search->movelist.n_moves < 2)) return 0;
	if (search->movelist.n_moves != bit_count(board_get_moves(&search->board))) return 0;
	if (options.lazy != LAZY_AUTO) return options.lazy;
	if (search->options.depth >= search->eval.n_empties) {
		long long t = search->time.extra;
		if (search->options.time >= TIME_MAX) {
			if (!search->options.ponder_timed) return 0;
			// (pondering: about the time that the next move will have)
			t = options.play_type == EDAX_TIME_PER_MOVE ? options.time : options.time / 15;
		}
		if (solvable_depth(t, n_tasks) >= search->eval.n_empties) return 0;
	}
	return 1;
}

/**
 * @brief Number of lazy helpers of an iteration of the selectivity.
 *
 * With auto none when it searches to the end: a timed search is taken as midgame when it begins, and reaches the
 * end in its last iterations, which are slower with a helper.
 *
 * @param search Search, at the depth of the iteration.
 * @param n_helpers Number of helpers of the search (lazy_helpers()).
 * @return number of helpers.
 */
static int lazy_selective_helpers(const Search *search, const int n_helpers)
{
	return (options.lazy == LAZY_AUTO && search->depth >= search->eval.n_empties) ? 0 : n_helpers;
}

/**
 * @brief Start the lazy helpers of the root for an iteration (search-b, lazy k; after run/mklz.py of 2026-11-03).
 *
 * Idle tasks search the root, with no split, and only fill the shared hash table: during the iterative deepening
 * 2 or 4 plies deeper; during the iterative selectivity, at the same depth with 1 or 2 more selectivity levels
 * (a score of a higher selectivity is used by a lower one). The other tasks split the tree as before.
 *
 * @param search Search.
 * @param depth Depth of the iteration.
 * @param selective The iteration is one of the iterative selectivity.
 * @param n_helpers Number of helpers (lazy_helpers()).
 */
static void lazy_start(Search *search, const int depth, const bool selective, const int n_helpers)
{
	int i;
	Task *task;

	lazy_stop(search);
	if (n_helpers <= 0 || depth < options.lazy_min || !search->allow_node_splitting) return;
	if (selective && search->selectivity >= search->options.selectivity) return;
	for (i = 0; i < n_helpers && search->n_lazy < MAX_THREADS; ++i) {
		const int step = 1 + (i & 1);
		const int d = selective ? depth : depth + 2 * step;
		if (!selective && d >= search->eval.n_empties) break;
		if (selective && search->selectivity + step > search->options.selectivity) break;
		task = task_stack_get_idle_task(search->tasks);
		if (task == NULL) break;
		task->node = NULL;
		task->move = NULL;
		search_clone(task->search, search);
		task->search->allow_node_splitting = false;
		task->search->lazy_helper = true;
		spin_lock(&task->search->spin);
			if (task->search->stop == STOP_END) task->search->stop = RUNNING; // (unless stopped meanwhile with the master)
		spin_unlock(&task->search->spin);
		task->lazy_sel = selective ? search->selectivity + step : -1;
		task->lazy_depth = d;
		search->lazy[search->n_lazy++] = task;
		lock(&task->lock);
			task->run = true;
			condition_signal(&task->cond);
		unlock(&task->lock);
	}
}

/**
 * @brief An iteration ended: one more ?
 *
 * As search_continue(). With time_ext (search-b) the iteration is measured first.
 *
 * @param search Search.
 * @return true to go on.
 */
static bool root_continue(Search *search)
{
	bool ok;

	lock(&search->clock_set->lock); // (the time of the move may be set meanwhile: see search_run())
	if (search->stop == RUNNING) search_iteration_timed(search);
	if (search->stop == RUNNING && search_time_ext_on(search)) search_iteration_done(search);
	ok = search_continue(search);
	unlock(&search->clock_set->lock);
	return ok;
}

/**
 * @brief Iterative deepening.
 *
 * Search the current position at increasing depths, and once full depth
 * (equaling the number of empties) has been reached at decreasing selectivity ;
 * until the position is eventually solved.
 *
 * @param search Search.
 * @param alpha Alpha bound.
 * @param beta Beta bound.
 */
void iterative_deepening(Search *search, int alpha, int beta)
{
	Result *result = search->result;
	MoveList *movelist = &search->movelist;
	Move *bestmove, *move;
	HashData hash_data;
	int score, end, start, n_helpers;
	long long t;
	bool has_time;
	int old_depth, old_selectivity, tmp_selectivity;
	int first_depth, first_selectivity;
	int record_depth = -1, record_selectivity = -1; // depth and selectivity of the root record whose value is recorded before the first search (-1: none)
	bool record_exact = false; // (else the value recorded is that of the evaluation)

	assert(alpha < beta);
	assert(SCORE_MIN <= alpha && alpha <= SCORE_MAX);
	assert(SCORE_MIN <= beta && beta <= SCORE_MAX);

	// search-b (here, not only in search_run(): cassio calls this function itself)
	search->pv_dev[0] = 0;

	// initialize result
	result->move = NOMOVE;
	result->score = -SCORE_INF;
	result->depth = -1;
	result->selectivity = 0;
	result->time = 0;
	result->n_nodes = 0;
	line_init(&result->pv, search->player);
	search->whole.depth = search->whole.selectivity = 0;
	search->whole.known = false;

	// special case: game over...
	if (movelist_is_empty(movelist) && !can_move(search->board.opponent, search->board.player)) {
		result->move = NOMOVE;
		result->score = search_solve(search);
		result->depth = search->eval.n_empties;
		result->selectivity = NO_SELECTIVITY;
		result->time = search_time(search);
		result->n_nodes = search_count_nodes(search);
		result->bound[NOMOVE].lower = result->bound[NOMOVE].upper = result->score;
		line_init(&result->pv, search->player);
		return;
	}

	score = search_bound(search, search_eval_0(search));
	end = search->options.depth;
	if (end >= search->eval.n_empties) {
		end = search->eval.n_empties - ITERATIVE_MIN_EMPTIES + 2;
		if (end <= 0) end = 2 - (search->eval.n_empties & 1);
	}

	start = 6 - (end & 1);
	if (start > end - 2) start = end - 2;
	if (start <= 0) start = 2 - (end & 1);

	if (USE_PROBCUT && search->options.depth > 10) search->selectivity = 0;
	else search->selectivity = NO_SELECTIVITY;

	old_depth = 0; old_selectivity = search->selectivity;

	if (log_is_open(&search_log)) {
		lock(&search_log.lock);
		fprintf(search_log.f, "%2d> ", search->id);
		fflush(search_log.f);
	}

	// reuse last search ?
	if (hash_get_from_board(&search->pv_table, &search->board, &hash_data)) {
		char s[2][3];
		info("[hash: value = [%+02d, %+02d] ; bestmove = %s, %s ; level = %d@%d%% ; date = %d ; cost = %d]\n",
			hash_data.rec.bounds.lower, hash_data.rec.bounds.upper,
			move_to_string(hash_data.rec.move[0], search->player, s[0]),
			move_to_string(hash_data.rec.move[1], search->player, s[1]),
			hash_data.draft.c.depth, selectivity_table[hash_data.draft.c.selectivity].percent,
			hash_data.draft.c.date, hash_data.draft.c.cost);
		if (log_is_open(&search_log)) {
			fprintf(search_log.f, "--- Next Search (from hash) ---:\nHash = ");
			hash_print(&hash_data, search_log.f);
			fprintf(search_log.f, "\n");
		}
		if (log_is_open(&search_log)) {
			log_print(&search_log, "--- Next Search ---: ");
			hash_print(&hash_data, search_log.f);
		}
		old_depth = hash_data.draft.c.depth;
		old_selectivity = hash_data.draft.c.selectivity;
		record_depth = old_depth;
		record_selectivity = old_selectivity;
		record_exact = (USE_PREVIOUS_SEARCH && hash_data.rec.bounds.lower == hash_data.rec.bounds.upper);

		if (USE_PREVIOUS_SEARCH) {
			if (hash_data.rec.bounds.lower == hash_data.rec.bounds.upper) {
				if (get_last_level(search, &old_depth, &old_selectivity)) {
					start = old_depth;
					search->selectivity = old_selectivity;
				}
				score = hash_data.rec.bounds.lower;
			} else {
				search_adjust_time(search, true);
				log_print(&search_log, "--- New Search (unbounded score) ---:\n");
			}
		}

	} else {
		search_adjust_time(search, false);
		log_print(&search_log, "--- New Search ---:\n");
	}

	if (search->selectivity > search->options.selectivity) search->selectivity = search->options.selectivity;

	if (start > search->options.depth) start = search->options.depth;
	if (start > search->eval.n_empties) start = search->eval.n_empties;
	if (start < search->eval.n_empties) {
		start += ((start ^ end) & 1);
		if (start <= 0) start = 2 - (end & 1);
		if (start > end) start = end;
	}

	if (log_is_open(&search_log)) {
		fprintf(search_log.f,"%2d> date: pv = %d, main = %d %s\n", search->id, search->pv_table.date, search->hash_table.date, search->options.keep_date ? "(keep)":"");
		fprintf(search_log.f,"iterating from level %d@%d\n", start, selectivity_table[search->selectivity].percent);
		fprintf(search_log.f, "alloted time: mini=%.1fs maxi=%.1fs extra=%.1fs\n", 0.001 * search->time.mini, 0.001 * search->time.maxi, 0.001 * search->time.extra);
		fflush(search_log.f);
		unlock(&search_log.lock);
	}

	// The result recorded before the first search holds the value of the root record: its depth and selectivity are not to
	// be above those of that record. (get_last_level() takes the greatest of each along the line, which only chooses the
	// stage to start from: up to now a value not proven could be recorded as exact, and kept so if the search was stopped
	// at once.) Without an exact record the value is that of the evaluation, and with moves excluded (hint, analyze) it may
	// be that of an excluded move: no depth.
	first_depth = old_depth;
	first_selectivity = old_selectivity;
	if (record_depth >= 0) {
		first_depth = MIN(first_depth, record_depth);
		first_selectivity = MIN(first_selectivity, record_selectivity);
		if (!record_exact) {
			first_depth = 0;
			first_selectivity = search->selectivity;
		}
	}
	if (!movelist_is_empty(movelist) && movelist->n_moves < get_mobility(search->board.player, search->board.opponent)) first_depth = 0;

	// sort moves & display initial value
	tmp_selectivity = search->selectivity; search->selectivity = old_selectivity;
	if (!movelist_is_empty(movelist)) {
		if (end < 0) { // shuffle the movelist
			foreach_move(move, *movelist) move->score = (random_get(&search->random) & 0x7fffffff);
			// randomness is not perfect as several moves may share the same value, but this should be rare enough not to care about it.
		} else { // sort the moves
			movelist_evaluate(movelist, search, &hash_data, alpha, start);
		}
		movelist_sort(movelist);
		bestmove = movelist_first(movelist); bestmove->score = score;
		search->selectivity = first_selectivity;
		record_best_move(search, bestmove, alpha, beta, first_depth, true);
		assert(SCORE_MIN <= result->score  && result->score <= SCORE_MAX);
	} else {
		Move pass = MOVE_PASS;
		bestmove = &pass; bestmove->score = score;
		search->selectivity = first_selectivity;
		record_best_move(search, bestmove, alpha, beta, first_depth, true);
		assert(SCORE_MIN <= result->score  && result->score <= SCORE_MAX);
	}
	search->selectivity = tmp_selectivity;

	// display current search status
	if (options.noise <= start && search->options.verbosity >= 2) {
		search->result->time = search_time(search);
		search->result->n_nodes = search_count_nodes(search);
		search->observer(search->result);
	}

	// special case : level 0 & -1
	if (end <= 0) {
		return;
	}

	n_helpers = lazy_helpers(search); // (the time of the move is set: one choice for all the iterations)

	// midgame : iterative depth
	for (search->depth = start; search->depth < end; search->depth += 2) {
		if (log_is_open(&search_log)) {
			lock(&search_log.lock);
			fprintf(search_log.f, "%2d> iterative deepening: %d\n", search->id, search->depth);
			fflush(search_log.f);
			unlock(&search_log.lock);
		}
		search->depth_pv_extension = get_pv_extension(search->depth, search->eval.n_empties);
		lazy_start(search, search->depth, false, n_helpers);
		score = aspiration_search(search, SCORE_MIN, SCORE_MAX/*alpha, beta*/, search->depth, score);	// https://github.com/eukaryo/edax-reversi-AVX-v446mod2
		if (!root_continue(search)) {
			lazy_stop(search);
			return;
		}
		if (abs(score) >= SCORE_MAX - 1 && search->depth > end - ITERATIVE_MIN_EMPTIES && search->options.depth >= search->eval.n_empties) break;
	}
	lazy_stop(search);
	search->depth = end;

	// switch to endgame
	if (search->options.depth >= search->eval.n_empties) search->depth = end = search->eval.n_empties;

	// iterative selectivity
	t = ((search->options.time_left > 0 ? search->options.time_left : search->options.time) - search_time(search)); // (the clock, also when the move has a time of its own)
	has_time = (solvable_depth(t / 10, search_count_tasks(search)) > search->depth);
	for (; search->selectivity <= search->options.selectivity; ++search->selectivity) {
		if ((search->depth < 21 && search->selectivity >= 1)
		 || (search->depth < 24 && search->selectivity >= 2)
		 || (search->depth < 27 && search->selectivity >= 3)
		 || (search->depth < 30 && search->selectivity >= (has_time ? 2 : 4))
		 || (abs(score) >= SCORE_MAX)) { // jump to options.selectivity (usually exact endgame) (to solve faster) ?
			search->selectivity = search->options.selectivity;
		}
		if (search->selectivity == search->options.selectivity) search_adjust_time(search, true);
		lazy_start(search, search->depth, true, lazy_selective_helpers(search, n_helpers));
		score = aspiration_search(search, alpha, beta, search->depth, score);
		if (!root_continue(search)) {
			lazy_stop(search);
			return;
		}
	}
	lazy_stop(search);
	if (search->selectivity > search->options.selectivity) search->selectivity = search->options.selectivity;
}

/**
 * @brief Search a position again, at the depth and the selectivity of the search only (Cassio: another window, or a higher level).
 *
 * The result is set first, with what the hash tables say of this position: up to now it still held the result of the
 * search before, which may be of another position, and gave it back when the search was stopped at once.
 *
 * @param search Search. Its tables hold the search before of the position.
 * @param alpha Alpha bound.
 * @param beta Beta bound.
 * @param score Score of the search before.
 */
void search_again(Search *search, const int alpha, const int beta, const int score)
{
	MoveList *const movelist = &search->movelist;
	Result *const result = search->result;
	const int selectivity = search->selectivity, verbosity = search->options.verbosity;
	Move pass = MOVE_PASS, first;
	HashData found;
	bool known;

	// only the evaluation, or the end of the game
	if (search->depth <= 0 || (movelist_is_empty(movelist) && !can_move(search->board.opponent, search->board.player))) {
		iterative_deepening(search, alpha, beta);
		return;
	}

	search->pv_dev[0] = 0;
	result->move = NOMOVE;
	result->score = -SCORE_INF;
	result->depth = -1;
	result->selectivity = 0;
	line_init(&result->pv, search->player);

	first = movelist_is_empty(movelist) ? pass : *movelist_first(movelist);
	known = (hash_get_from_board(&search->pv_table, &search->board, &found) && found.rec.bounds.lower == found.rec.bounds.upper && found.rec.move[0] == first.x);
	first.score = search_bound(search, known ? found.rec.bounds.lower : score);
	search->selectivity = known ? MIN(found.draft.c.selectivity, NO_SELECTIVITY) : 0;
	search->options.verbosity = 0;	// (nothing new: it is not sent)
	record_best_move(search, &first, SCORE_MIN, SCORE_MAX, known ? MIN(found.draft.c.depth, search->eval.n_empties) : 0, true);
	search->options.verbosity = verbosity;
	search->selectivity = selectivity;

	aspiration_search(search, alpha, beta, search->depth, score);
}

/**
 * @brief Search the bestmove of a given board.
 *
 * this is a function runable within its own thread.
 * The board is supposed to have been set (by search_set_board()), and all
 * search options (level, time, etc.) too. this function proceeds to some
 * internal initialisations and then call the iterative deepening function, from
 * where the search is actually done. After the search ends, some finalizations
 * are done before the function returns.
 *
 * @param v Search cast as void.
 * @return The search result.
 */
void* search_run(void *v)
{
	Search *search = (Search*) v;
	Move *move;
	bool hurry, per_move;
	long long time_set, time_max, time_left;

	// The state is set under the lock of the search, then *stop_pending is read: a stop asked by another thread
	// (search_stop_all(), under the same lock) either comes after this line and stays, or came before it, and then
	// its *stop_pending, set before the stop, is seen. (Up to v4.5.5-nikque.33 the state was written without the
	// lock: the processor could read *stop_pending before its write of the state was seen, and both were lost.)
	search_set_state(search, RUNNING);
	if (search->cancel_pending && ybwc_load(search->cancel_pending)) {
		search_set_state(search, STOP_ON_DEMAND);
		return NULL;
	}
	search->pv_dev[0] = 0;
	// play_go() gives a pondering that begins the time of the move, from another thread: the options and the clock change
	// together (this thread could read the endless time of the pondering, and set its clock from it after the other one had
	// set the clock of the move: the search never ended by the time)
	lock(&search->clock_set->lock);
	hurry = (search->stop_pending && ybwc_load(search->stop_pending));
	per_move = search->options.time_per_move;
	time_set = search->options.time; time_max = search->options.time_max; time_left = search->options.time_left;
	if (hurry) search_set_move_time(search, 0);

	//initialisations
	search->n_nodes = 0;
	search->child_nodes = 0;
	search->time.spent = -search_clock(search);
	search_time_init(search);
	unlock(&search->clock_set->lock);
	if (!search->options.keep_date) {
		hash_renew(&search->hash_table);
		hash_renew(&search->pv_table);
		hash_renew(&search->shallow_table);
	}
	search->height = 0;
	search->node_type[search->height] = PV_NODE;
	search->depth_pv_extension = get_pv_extension(0, search->eval.n_empties);
	search->stability_bound.upper = SCORE_MAX - 2 * get_stability(search->board.opponent, search->board.player, &search->eval.full_lines);
	search->stability_bound.lower = 2 * get_stability(search->board.player, search->board.opponent, &search->eval.full_lines) - SCORE_MAX;
	search->result->score = search_bound(search, search_eval_0(search));
	search->result->n_moves_left = search->result->n_moves = search->movelist.n_moves;
	search->result->book_move = false;

	if (!movelist_is_empty(&search->movelist)) {
		foreach_move(move, search->movelist) {
			search->result->bound[move->x].lower = SCORE_MIN;
			search->result->bound[move->x].upper = SCORE_MAX;
		}
	} else {
		search->result->bound[PASS].lower = SCORE_MIN;
		search->result->bound[PASS].upper = SCORE_MAX;
	}

	// search using iterative deepening (& widening).
	search->n_lazy = 0;
	iterative_deepening(search, options.alpha, options.beta);
	lazy_stop(search);
	MSC_VZEROUPPER;

	// finalizations
	search->result->n_nodes = search_count_nodes(search);
	search_update_speed(search);
	if (search->options.verbosity) {
		if (search->options.verbosity == 1 || options.noise > search->result->depth) search->observer(search->result);
		if (search_get_state(search) == STOP_TIMEOUT) {info("[Search out of time]\n");}
		else if (search_get_state(search) == STOP_ON_DEMAND) {info("[Search stopped on user demand]\n");}
		else if (search_get_state(search) == STOP_PONDERING) {info("[Pondering stopped]\n");}
		else if (search_get_state(search) == RUNNING) {info("[Search completed]\n");}
	}

	if (log_is_open(&search_log)) {
		lock(&search_log.lock);
		fprintf(search_log.f, "*%d> *** ", search->id);
		if (search_get_state(search) == STOP_TIMEOUT) fprintf(search_log.f, "out of time");
		else if (search_get_state(search) == STOP_ON_DEMAND) fprintf(search_log.f, "stopped on user demand");
		else if (search_get_state(search) == STOP_PONDERING) fprintf(search_log.f, "stop pondering");
		else if (search_get_state(search) == STOP_PARALLEL_SEARCH) fprintf(search_log.f, "### BUG: stop parallel search reached root! ###");
		else if (search_get_state(search) == RUNNING) fprintf(search_log.f, "completed");
		else fprintf(search_log.f, "### BUG: unkwown stop condition %d ###", search_get_state(search));
		fprintf(search_log.f, " ***\n\n");
		fflush(search_log.f);
		unlock(&search_log.lock);
	}

	spin_lock(&search->spin); // (a stop asked meanwhile stays)
	if (search->stop == RUNNING) search->stop = STOP_END;
	spin_unlock(&search->spin);
	search->time.spent += search_clock(search);
	search->result->time = search->time.spent;

	statistics_sum_nodes(search);
	if (search->options.verbosity >= 3) statistics_print(stdout);

	assert(search->height == 0);

	if (hurry) { // (the time is the one of the caller again: the next search of the book may not set it)
		search->options.time_per_move = per_move;
		search->options.time = time_set;
		search->options.time_max = time_max;
		search->options.time_left = time_left;
	}
	return search->result;
}
