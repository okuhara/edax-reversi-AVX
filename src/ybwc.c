/**
 * @file ybwc.c
 *
 * @brief Parallel search.
 *
 * The Young Brother Wait Concept [1, 2] is an efficient technique to search a
 * position with several cpu/core working in parallel. At an inner nodes, this
 * technique always evaluates the first move using a sequential approach, but
 * try to evaluate the siblings in parallel, once the first move has been
 * computed. The YBWC has some nice properties: low search overhead, good scalability,
 * easy implementation, etc.
 *
 * This file holds the function definition to manipulate structures used in our
 * implementation of parallelism:
 *  - Node describes a position shared between different threads.
 *  - Task describes a search running in parallel within a thread.
 *  - TaskStack is a FIFO providing task available for a new search.
 *
 * References:
 *
 * -# Feldmann R., Monien B., Mysliwietz P. Vornberger O. (1989) Distributed Game-Tree Search.
 * ICCA Journal, Vol. 12, No. 2, pp. 65-73.
 * -# Feldmann R. (1993) Game-Tree Search on Massively Parallel System - PhD Thesis, Paderborn (English version).
 *
 * @date 1998 - 2026
 * @author Richard Delorme
 * @version 4.5
 */

#include "ybwc.h"

#include "move.h"
#include "util.h"
#include "search.h"
#include "stats.h"
#include "settings.h"

#include <assert.h>
#include <stdlib.h>

extern Log search_log;

/**
 * @brief Initialize a node
 *
 * Initialize the various members of the node structure. The important part of
 * the initialization establishes a master-slave relashionship between this
 * node (the slave) and its parent (the master).
 *
 * @param node A potentially shared position.
 * @param search The position searched
 * @param alpha lower score bound.
 * @param beta upper score bound.
 * @param depth depth.
 * @param n_moves Move count.
 * @param parent The parent node.
 */
void node_init(Node* node, Search *search, const int alpha, const int beta, const int depth, const int n_moves, Node* parent)
{
	int i;

	assert(node != NULL);
	assert(SCORE_MIN <= alpha && alpha <= SCORE_MAX);
	assert(SCORE_MIN <= beta && beta <= SCORE_MAX);
	assert(alpha < beta);

	lock_init(&node->lock);
	condition_init(&node->cond);

	node->alpha = alpha;
	node->beta = beta;
	node->depth = depth;
	// node->height = search->height;
	node->move = NULL;
	node->pv_node = false;
	node->ESC_done = false;
	node->bestmove = NOMOVE;
	node->bestscore = -SCORE_INF;
	node->n_moves_todo = n_moves;
	node->n_moves_done = 0;
	node->parent = parent;
	node->search = search;
	for (i = 0; i < SPLIT_MAX_SLAVES; ++i) node->slave[i] = NULL;
	node->n_slave = 0;
	node->is_waiting = false;
	node->is_helping = false;
	node->stop_point = false;
}

/**
 * @brief Free Resources allocated by a node
 *
 * @param node Node.
 */
void node_free(Node *node)
{
	lock_free(&node->lock);
	condition_free(&node->cond);
}

/**
 * @brief Seek for & use an helper node.
 *
 * When asking for an idle task, this function look if a parent node is waiting
 * and has a task available to help the current search.
 *
 * @param parent A parent node.
 * @param node Searched node.
 * @param move Searched move.
 * @return helper if an helper task has been launch, NULL otherwise.
 */
static bool get_helper(Node *parent, Node *node, Move *move)
{
	Task *task = NULL;
	bool found = false;

	if (parent) {
		if (ybwc_load(&parent->is_waiting) && !ybwc_load(&parent->is_helping)) { // (tested again under the lock)
			lock(&parent->lock);
			if (parent->n_slave && parent->is_waiting && !parent->is_helping && !parent->search->stop) { // (stopped: what is below this node is not needed any more)
				parent->is_helping = true;
				task = &parent->help;
				task_init(task) ;
				task->is_helping = true;
				task_set(task, node, move);
				task->run = true;
				found = true;

				condition_broadcast(&parent->cond);
			}
			unlock(&parent->lock);
		} else {
			// if parent node is not available seek for an helper node from grand-parent node
			found = get_helper(parent->parent, node, move);
		}
	}

	return found;
}

/**
 * @brief Node split.
 *
 * Here is the heart of the YBWC algorithm. It splits a node into two tasks.
 * Splitting occurs if the following conditions are met:
 *   -# <b> the first move has been already searched</b>. The main principle of the
 * YBWC algorithm. It avoids to split a cut-type node, for which searching a
 * single move is enough, and thus diminish search-overhead.
 *   -# search to do is deep enough. In order to diminish the overhead of the
 * parallelism. Can be tuned through SPLIT_MIN_DEPTH.
 *   -# the node has not been splitted yet. For a single position, only two tasks
 * can run in parallel. The idea is to favor splitting elsewhere in the tree.
 *   -# This is not the last move. The idea is to lose less time in
 * waiting for the parallel task to terminate. Can be tuned through SPLIT_MIN_MOVES_TODO.
 * If these conditions are met, an idle task is requested, first from an idle task of a
 * parent node; then, if none is available, from the idle task stack storage. If no idle task
 * is found, the node splitting fails.
 *
 * @param node Master node to split.
 * @param move move to search.
 * @return true if the split was a success, false otherwise.
 */
bool node_split(Node *node, Move *move)
{
	Task *task;
	Search *search = node->search;

	if (search->allow_node_splitting // split only if parallelism is on
	 && node->depth >= SPLIT_MIN_DEPTH // split if we are deep enough
	 && ybwc_load(&node->n_moves_done) // do not split first move (ybwc main principle).
	 && ybwc_load(&node->n_slave) < SPLIT_MAX_SLAVES // do not split too much at the same point.
	 && ybwc_load(&node->n_moves_todo) >=  SPLIT_MIN_MOVES_TODO  // do not split the last move(s), to diminish waiting time
	 && (options.split_probe || search->probcut_level == 0)) {  // (search-b: split-probe off, no split inside probcut searches)
		YBWC_STATS(atomic_add(&statistics.n_split_try, 1);)

		if (get_helper(node->parent, node, move)) {
			YBWC_STATS(atomic_add(&statistics.n_master_helper, 1);)
			return true;
		} else if ((task = task_stack_get_idle_task(search->tasks)) != NULL) {
			task->node = node;
			task->move = move;
			search_clone(task->search, search);
			lock(&node->lock);
				node->slave[node->n_slave++] = task->search;
			unlock(&node->lock);
			YBWC_STATS(atomic_add(&statistics.n_split_success, 1);)

			lock(&task->lock);
				task->run = true;
				condition_signal(&task->cond);
			unlock(&task->lock);

			return true;
		}
	}
	return false;
}

/** Stop the slaves of a node whose scores are not needed any more: a cut was found, or its search is stopped (node locked). */
static void node_stop_unneeded_slaves(Node *node)
{
	int i;

	if ((node->alpha >= node->beta || node->search->stop) && node->n_slave) {
		for (i = 0; i < node->n_slave; ++i) {
			search_stop_all(node->slave[i], STOP_PARALLEL_SEARCH);
			YBWC_STATS(atomic_add(&statistics.n_stopped_slave, 1);)
		}
	}
}

/**
 * @brief Wait for slaves termination.
 *
 * Actually, three steps are performed here:
 *   -# Stop slaves node in case their scores are unneeded.
 *   -# Wait for slaves' termination.
 *   -# Wake-up the master thread that may have been stopped.
 *
 * @param node Node.
 */
void node_wait_slaves(Node* node)
{
	MSC_VZEROUPPER;
	lock(&node->lock);
	// stop slaves ?
	node_stop_unneeded_slaves(node);

	// wait slaves
	YBWC_STATS(atomic_add(&statistics.n_waited_slave, node->n_slave > 0);)
	while (node->n_slave) {
		node->is_waiting = true;
		assert(node->is_helping == false);
		condition_wait(&node->cond, &node->lock);

		if (node->is_helping) {
			assert(node->help.run);
			// The node is not locked during the help task, which may be long: its slaves can end their moves meanwhile
			// (at the root they record a better move: it was lost when the time ended before the end of the help task).
			// is_helping stays set, so no other help task is lent, and the slave that is helped cannot leave the node
			// before the end of the help task.
			unlock(&node->lock);
			task_search(&node->help);
			lock(&node->lock);
			task_free(&node->help);
			node->is_helping = false;
		} else {
			node->is_waiting = false;
		}
		// a slave may have found a cut, or the search have been stopped, since the last test: the search of this thread
		// is at this node, so whatever stops it makes the other slaves of the node useless
		node_stop_unneeded_slaves(node);
	}

	// wake-up master thread!
	// (the stop state is tested and changed under the lock of the search, as search_stop_all() does: without
	// it, a stop asked by another thread between the test and the change was lost, the search went on
	// while its slaves had been stopped, and could end "normally" with moves that were never searched)
	// Only the stop by the cut of this node is undone (STOP_PARALLEL_CUT): a stop that came meanwhile from
	// a node above (STOP_PARALLEL_SEARCH), or from search_stop_all(), stays.
	if (node->stop_point) {
		spin_lock(&node->search->spin);
		if (node->search->stop == STOP_PARALLEL_CUT) {
			node->search->stop = RUNNING;
			YBWC_STATS(atomic_add(&statistics.n_wake_up, 1);)
		}
		node->stop_point = false; // (under the lock of the search: the tasks that start read it, see task_search)
		spin_unlock(&node->search->spin);
	}
	unlock(&node->lock);
}


/**
 * @brief Update a node.
 *
 * Update bestmove, bestscore and alpha value of the node, in case the move is the bestmove found so far.
 * The function is thread-safe although it updates a shared resource. Double check lock is used as an optimization.
 *
 * @param node current node.
 * @param move last evaluated move.
 */
void node_update(Node* node, Move *move)
{
	Search *search = node->search;
	const int score = move->score;
	int i;

	MSC_VZEROUPPER;
	lock(&node->lock);
	if (search_get_state(search) == RUNNING && score > node->bestscore) {
		node->bestscore = score;
		node->bestmove = move->x;
		if (search->height == 0 && !search->lazy_helper) { // (a helper searches the root too, but only for the hash table)
			record_best_move(search, move, node->alpha, node->beta, node->depth, false);
			search->result->n_moves_left--;
		}
		if (score > node->alpha) ybwc_store(&node->alpha, score);
	}
	if (node->alpha >= node->beta && node->n_slave) { // stop slave ?
		for (i = 0; i < node->n_slave; ++i) {
			search_stop_all(node->slave[i], STOP_PARALLEL_SEARCH);
			YBWC_STATS(atomic_add(&statistics.n_stopped_slave, 1);)
		}
	}
	unlock(&node->lock);
}

/**
 * @brief Rank of a move in its node (1 = first), for the late move reductions.
 *
 * Counted on the list, whose order is fixed while the node is searched: n_moves_done may have been raised by
 * another thread since the move was handed out.
 */
int node_move_rank(const Node *node, const Move *move)
{
	int rank = 1;
	const Move *m;
	for (m = node->first; m && m != move; m = m->next) ++rank;
	return rank;
}

/**
 * @brief Get the first move of the move list.
 *
 * This is thread/safe getter of the first move. If the search is stopped,
 * or an alphabeta cut has been found or no move is available the function
 * returns NULL.
 *
 * @param node Node data.
 * @param movelist List of moves.
 * @return the first move of the list or NULL if none is available.
 */
Move* node_first_move(Node *node, MoveList *movelist)
{
	Move *move;
	lock(&node->lock);
		node->n_moves_todo = movelist->n_moves;
		node->n_moves_done = 0;
		node->move = movelist_first(movelist);
		node->first = node->move;
		if (node->move && !node->search->stop) {
			assert(node->alpha < node->beta);
			move = node->move;
		} else {
			move = NULL;
		}
	unlock(&node->lock);
	return move;
}

/**
 * @brief Get the next move of the move list.
 *
 * This is a thread unsafe getter of the next move. If the search is stopped,
 * or an alphabeta cut has been found or no move is available the function
 * returns NULL.
 *
 * @param node Node data.
 * @return the next move of the list or NULL if none is available.
 */
static Move* node_next_move_lockless(Node *node)
{
	Move *move;
	if (node->move && node->alpha < node->beta && search_get_state(node->search) == RUNNING) {
		++node->n_moves_done; --node->n_moves_todo;
		move = node->move = move_next(node->move);
	} else {
		move = NULL;
	}

	return move;
}

/**
 * @brief Get the next move of the move list.
 *
 * This is a thread safe getter of the next move.
 *
 * @param node Node data.
 * @return the next move of the list.
 */
Move* node_next_move(Node *node)
{
	Move *move;
	lock(&node->lock);
		move = node_next_move_lockless(node);
	unlock(&node->lock);

	return move;
}

/**
 * @brief task_set copy the search state to the task.
 *
 * @param task The task to setup.
 * @param node The node to attach to the task.
 * @param move The movelist to attach to the task.
 */
void task_set(Task *task, Node *node, Move *move)
{
	task->node = node;
	task->move = move;
	search_clone(task->search, node->search);
	lock(&node->lock);
	node->slave[node->n_slave++] = task->search;
	unlock(&node->lock);
}

/**
 * @brief A parallel search within a Task structure.
 *
 * Here we share the search with a main parent task.
 *
 * @param task The task to search with.
 */
void task_search(Task *task)
{

	Node *node = task->node;
	Search *search = task->search;
	Move *move = task->move;
	Eval eval0;
	Board board0;
	Stop stop;
	int i, s, d;

	if (task->lazy_depth) { // a lazy helper (search-b): deeper or more selective searches of the root, for the hash table only
		if (task->lazy_sel >= 0) {
			for (s = task->lazy_sel; !search->stop && s <= search->options.selectivity; ++s) {
				search->selectivity = s;
				PVS_midgame(search, SCORE_MIN, SCORE_MAX, task->lazy_depth, NULL);
			}
		} else {
			for (d = task->lazy_depth; !search->stop && d < search->eval.n_empties; d += 2) {
				PVS_midgame(search, SCORE_MIN, SCORE_MAX, d, NULL);
			}
		}
		MSC_VZEROUPPER;
		task->lazy_depth = 0;
		task->lazy_sel = -1;
		search_set_state(search, STOP_END);
		spin_lock(&search->parent->spin);
			for (i = 0; i < search->parent->n_child; ++i) {
				if (search->parent->child[i] == search) {
					search->parent->n_child = search->parent->n_child - 1;
					search->parent->child[i] = search->parent->child[search->parent->n_child];
					break;
				}
			}
			search->parent->child_nodes += search_count_nodes(search);
		spin_unlock(&search->parent->spin);
		ybwc_store_release(&task->run, false); // (lazy_stop() waits for it, without a lock)
		return;
	}

	// The task takes the stop state of the search of its node, with two exceptions:
	// - STOP_PARALLEL_CUT: that search only goes back to one of its nodes, where a cut was found, and runs
	//   again from there. If the node of the task is above the node of the cut, it goes on: the move of the
	//   task must be searched (the task used to end at once, and the move was never searched). Else (the node
	//   of the cut, or a node below it) the task ends at once, as before.
	// - the task was stopped (search_stop_all) between its creation and now: it stays stopped (it used to
	//   take the state read just before, and to run although the search above it was stopped).
	spin_lock(&node->search->spin); // (its stop state and the stop points of its nodes do not change meanwhile)
	stop = node->search->stop;
	if (stop == STOP_PARALLEL_CUT) {
		const Node *n;
		stop = RUNNING;
		for (n = node; n && n->search == node->search; n = n->parent) {
			if (n->stop_point) { // the cut is at this node or above it
				stop = STOP_PARALLEL_SEARCH;
				break;
			}
		}
	}
	spin_unlock(&node->search->spin);
	spin_lock(&search->spin);
	if (search->stop == STOP_END) search->stop = stop;
	spin_unlock(&search->spin);

	YBWC_STATS(++task->n_calls;)

	while (move && search_get_state(search) == RUNNING) {
		const int alpha = ybwc_load(&node->alpha); // (read without the lock: a smaller alpha than the last one is only a wider window)
		if (alpha >= node->beta) break;

		board0 = search->board;
		eval0 = search->eval;
		search_update_midgame(search, move);
		if (search->height || options.pc_dev_root) ++search->pv_dev[search->height]; // (a split move is never the first one)
		{	const int r = (options.lmr && !node->pv_node) ? lmr_reduction(search, node->depth, node_move_rank(node, move), false) : 0; // (search-b)
			move->score = -NWS_midgame(search, -alpha - 1, node->depth - 1 - r, node);
			if (r && move->score > alpha && !search->stop) move->score = -NWS_midgame(search, -alpha - 1, node->depth - 1, node);
		}
			if (alpha < move->score && move->score < node->beta) {
				if (search->height || options.pc_dev_root) --search->pv_dev[search->height]; // (searched again as the principal variation)
				move->score = -PVS_midgame(search, -node->beta, -alpha, node->depth - 1, node);
				assert(node->pv_node == true);
			}
		search_restore_midgame(search, move->x, &eval0);
		search->board = board0;
		if (search->height == 0) {
			move->cost = search_get_pv_cost(search);
			move->score = search_bound(search, move->score);
			log_current_move(&search_log, search, move, alpha, node->beta, true);
		}
		MSC_VZEROUPPER;

		lock(&node->lock);
		if (search_get_state(search) == RUNNING && move->score > node->bestscore) {
			node->bestscore = move->score;
			node->bestmove = move->x;
			if (search->height == 0) {
				record_best_move(search, move, alpha, node->beta, node->depth, false);
				search->result->n_moves_left--;
				if (search->options.verbosity == 4) pv_debug(search, move, stdout);
			}
			if (node->bestscore > node->alpha) {
				ybwc_store(&node->alpha, node->bestscore);
				if (node->alpha >= node->beta && search_get_state(node->search) == RUNNING) { // stop the master thread?
					spin_lock(&node->search->spin); // (see node_wait_slaves)
					if (node->search->stop == RUNNING) {
						node->stop_point = true;
						node->search->stop = STOP_PARALLEL_CUT;
						YBWC_STATS(atomic_add(&statistics.n_stopped_master, 1);)
					}
					spin_unlock(&node->search->spin);
				}
			}
		}
		move = node_next_move_lockless(node);
		unlock(&node->lock);
	}

	search_set_state(search, STOP_END);

	spin_lock(&search->parent->spin);
		for (i = 0; i < search->parent->n_child; ++i) {
			if (search->parent->child[i] == search) {
				--search->parent->n_child;
				search->parent->child[i] = search->parent->child[search->parent->n_child];
				break;
			}
		}
		search->parent->child_nodes += search_count_nodes(search);
		YBWC_STATS(task->n_nodes += search->n_nodes;)
	spin_unlock(&search->parent->spin);

	lock(&node->lock);
		task->run = false;
		for (i = 0; i < node->n_slave; ++i) {
			if (node->slave[i] == search) {
				--node->n_slave;
				node->slave[i] = node->slave[node->n_slave];
				break;
			}
		}
		condition_broadcast(&node->cond);
	unlock(&node->lock);
}

/**
 * @brief The main loop run by a task.
 *
 * When task->run is set to true, the task starts a parallel search.
 * In order to diminish the parallelism overhead, we do not launch a new
 * thread at each new splitted node. Instead the threads are created at the
 * beginning of the program and run a waiting loop who enters/quits a
 * parallel search when requested.
 *
 * @param param The task.
 * @return NULL.
 */
void* task_loop(void *param)
{
	Task *task = (Task*) param;

	lock(&task->lock);
	// task->loop is set before the thread is created (task_stack_init), so that
	// task_free() always stops and joins it, even before it has started.

	while (task->loop) {
		if (!task->run) {
			condition_wait(&task->cond, &task->lock);
		}
		if (task->run) {
			task_search(task);
			task_stack_put_idle_task(task->container, task);
		}
	}

	unlock(&task->lock);

	return NULL;
}

/**
 * @brief Create a search structure for a task.
 *
 * @param task The task.
 * @return a search structure.
 */
static Search* task_search_create(Task *task)
{
	Search *search;

	search = (Search*) mm_malloc(sizeof (Search)); // allocate the search attached to this task
	if (search == NULL) {
		fatal_error("task_init: cannot allocate the search position.\n");
	}
	search_alloc_thread_hash(search);

	search->n_nodes = 0;
	search->n_child = 0;
	search->parent = NULL;
	// eval_init(search->eval);
	spin_init(&search->spin);
	search->task = task;
	search_set_state(search, STOP_END);

	return search;
}

/**
 * @brief Free a search structure of a task.
 *
 * @param search The search structure.
 */
static void task_search_destroy(Search *search)
{
	mm_free(search->thread_hash);
	// eval_free(search->eval);
	spin_free(&search->spin);
	mm_free(search);
}

/**
 * @brief Initialize a task.
 *
 * Initialize task data members and start the task
 * main loop task_loop() within a thread.
 *
 * @param task The task.
 */
void task_init(Task *task)
{
	lock_init(&task->lock);
	condition_init(&task->cond);

	task->loop = false;
	task->run = false;
	task->node = NULL;
	task->move = NULL;
	task->lazy_depth = 0;
	task->lazy_sel = -1;
	task->n_calls = 0;
	task->n_nodes = 0;
	task->search = task_search_create(task);
}


/**
 * @brief Free resources used by a task.
 *
 * @param task The task.
 */
void task_free(Task *task)
{
	assert(task->run == false);
	if (task->loop) {
		lock(&task->lock); // the thread holds the lock except while waiting: the signal cannot be lost
		task->loop = false; // stop the main loop
		condition_signal(&task->cond);
		unlock(&task->lock);
		thread_join(task->thread);
	}
	lock_free(&task->lock);
	condition_free(&task->cond);
	task_search_destroy(task->search); // free other resources
	task->search = NULL;
}

/**
 * @brief Initialize the stack of tasks
 *
 * @param stack The stack of tasks.
 * @param n Stack size (number of tasks).
 */
void task_stack_init(TaskStack *stack, const int n)
{
	int i;

	spin_init(&stack->spin);

	stack->n = n; // number of additional task
	stack->n_idle = 0;

	if (stack->n) {
		// allocate the tasks
		stack->task = (Task*) malloc(stack->n * sizeof (Task));
		stack->stack = (Task**) malloc(stack->n * sizeof (Task*));
		if (stack->task == NULL) {
			fatal_error("Cannot allocate an array of %d tasks\n", stack->n);
		}
		if (stack->stack == NULL) {
			fatal_error("Cannot allocate a stack of %d entries\n", stack->n);
		}

		// init the tasks.
		for (i = 0; i < stack->n; ++i) {
			if (i == 0) { // the task of the search that owns the stack: search_init() or search_set_task_number() binds it
				Task *task = stack->task;
				task->loop = false;
				task->run = false;
				task->is_helping = false;
				task->search = NULL;
				task->node = NULL;
				task->move = NULL;
				task->lazy_depth = 0;
				task->lazy_sel = -1;
				task->n_calls = 0;
				task->n_nodes = 0;
			} else {
				task_init(stack->task + i);
				stack->task[i].loop = true;
				if (!thread_create(&stack->task[i].thread, task_loop, stack->task + i)) {
					// no thread for this task (memory exhausted): the search works with the tasks created so far.
					// (The task used to be given moves to search, and its master waited for it for ever.)
					warn("cannot create a thread: the search uses %d threads instead of %d\n", i, stack->n);
					stack->task[i].loop = false; // (there is no thread to join)
					task_free(stack->task + i);
					stack->n = i;
					break;
				}
				if (options.cpu_affinity) thread_set_cpu(stack->task[i].thread, i); /* CPU 0 to n - 1 */
			}
			stack->task[i].container = stack;
			stack->stack[i] = NULL;
		}

		// put the tasks onto stack;
		for (i = 1; i < stack->n; ++i) {
			task_stack_put_idle_task(stack, stack->task + i);
		}

	} else { // No parallel search
		stack->task = NULL;
		stack->stack = NULL;
	}
}

/**
 * @brief Free resources used by the stack of tasks
 *
 * @param stack The stack of tasks.
 */
void task_stack_free(TaskStack *stack)
{
	int i;
	for (i = 1; i < stack->n; ++i) {
		task_free(stack->task + i);
	}
	free(stack->task); stack->task = NULL;
	free(stack->stack); stack->stack = NULL;
	stack->n = 0;
	stack->n_idle = 0;
	spin_free(&stack->spin);
}

/**
 * @brief Resize the stack of tasks
 *
 * @param stack Stack to resize.
 * @param n New stack size.
 */
void task_stack_resize(TaskStack *stack, const int n)
{
	task_stack_free(stack);
	task_stack_init(stack, n);
}

/**
 * @brief Return, if available, an idle task.
 *
 * @param stack The stack of tasks.
 * @return An idle task.
 */
Task* task_stack_get_idle_task(TaskStack *stack)
{
	Task *task;

	spin_lock(&stack->spin);

	if (stack->n_idle) {
		task = stack->stack[--stack->n_idle];
	} else {
		task = NULL;
	}

	spin_unlock(&stack->spin);

	return task;
}

/**
 * @brief Put back an idle task after using it.
 *
 * @param stack The stack of tasks.
 * @param task An idle task.
 */
void task_stack_put_idle_task(TaskStack *stack, Task *task)
{
	spin_lock(&stack->spin);

	stack->stack[stack->n_idle++] = task;

	spin_unlock(&stack->spin);
}
