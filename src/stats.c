/**
 * @file stats.c
 *
 * @brief Statistics.
 *
 * The purpose of these functions is to gather performance
 * statistics on some algorithms or code.
 *
 * @date 1998 - 2026
 * @author Richard Delorme
 * @version 4.5
 */

#include "stats.h"
#include "options.h"
#include "search.h"
#include "ybwc.h"

#include <stdio.h>

Statistics statistics;

/**
 * @brief Initialization of the statistics.
 */
void statistics_init(void)
{
	memset(&statistics, 0, sizeof(statistics));
}

/**
 * @brief Cumulate node counts from the last search.
 *
 * @param search Last search.
 */
void statistics_sum_nodes(Search *search)
{
	int i;

	statistics.n_parallel_nodes += search->child_nodes;
	statistics.n_nodes += search->n_nodes;
	for (i = 0; i < search->tasks->n; ++i) {
		statistics.n_task_nodes[i] = search->tasks->task[i].n_nodes;
		statistics.n_task[i] = search->tasks->task[i].n_calls;
	}
	for (; i < MAX_THREADS; ++i) { // (tasks that no longer exist: fewer tasks than before)
		statistics.n_task_nodes[i] = 0;
		statistics.n_task[i] = 0;
	}
}

/**
 * @brief Print statistics.
 */
void statistics_print(FILE *f)
{
	int i, j, d;

	statistics.n_split_success += statistics.n_master_helper;

	if (statistics.n_split_success) {
		unsigned long long n_helper_nodes = statistics.n_parallel_nodes;
		fprintf(f, "YBWC:\n"
		           "nodes splitted:      %12llu (%6.2f%%)\n", statistics.n_split_success, 100.0 * statistics.n_split_success / statistics.n_split_try);
		fprintf(f, "master helper tasks: %12llu (%6.2f%%)\n", statistics.n_master_helper, 100.0 * statistics.n_master_helper / statistics.n_split_success);
		fprintf(f, "slave nodes stopped: %12llu (%6.2f%%)\n", statistics.n_stopped_slave, 100.0 * statistics.n_stopped_slave / statistics.n_split_success);
		fprintf(f, "slave master stopped:%12llu (%6.2f%%) = %12llu\n", statistics.n_stopped_master, 100.0 * statistics.n_stopped_master / statistics.n_split_success, statistics.n_wake_up);
		fprintf(f, "slave nodes waited:  %12llu (%6.2f%%)\n", statistics.n_waited_slave, 100.0 * statistics.n_waited_slave / statistics.n_split_success);
		fprintf(f, "main thread (%llu nodes)\n", statistics.n_nodes);
		for (i = 1; i < options.n_task; ++i) {
			fprintf(f, "task %d called %llu times (%llu nodes)\n", i, statistics.n_task[i], statistics.n_task_nodes[i]);
			n_helper_nodes -= statistics.n_task_nodes[i];
		}
		fprintf(f, "helper (%llu nodes)\n\n\n", n_helper_nodes);
	}

	if (statistics.n_PVS_root) {
		fprintf(f,   "Search:\n"
		             "PVS_root          = %12llu\n", statistics.n_PVS_root);
		fprintf(f,   "PVS+NWS_midgame   = %12llu + %llu\n", statistics.n_PVS_midgame, statistics.n_NWS_midgame);
		fprintf(f,   "PVS_shallow       = %12llu\n", statistics.n_PVS_shallow);
		fprintf(f,   "search_eval_2     = %12llu", statistics.n_search_eval_2);
		if (options.n_task == 1 && statistics.time_search_eval_2)
			fprintf(f, "  (%llu clk avg)", statistics.time_search_eval_2 / statistics.n_search_eval_2);
		fprintf(f, "\nsearch_eval_1     = %12llu\n", statistics.n_search_eval_1);
		fprintf(f,   "search_eval_0     = %12llu\n\n", statistics.n_search_eval_0);
		fprintf(f,   "NWS_endgame       = %12llu\n", statistics.n_NWS_endgame);
		fprintf(f,   "NWS_end_local     = %12llu\n", statistics.n_NWS_end_local);
		fprintf(f,   "NWS_shallow_end   = %12llu\n", statistics.n_NWS_shallow);
		fprintf(f,   "NWS_solve_4       = %12llu", statistics.n_search_solve_4);
		if (options.n_task == 1 && statistics.time_search_solve_4)
			fprintf(f, "  (%llu clk avg)", statistics.time_search_solve_4 / statistics.n_search_solve_4);
		fprintf(f, "\nNWS_solve_3       = %12llu\n", statistics.n_search_solve_3);
		fprintf(f,   "NWS_solve_2       = %12llu\n", statistics.n_board_solve_2);
		fprintf(f,   "NWS_solve_1       = %12llu\n", statistics.n_solve_1);
		fprintf(f,   "search_solve_0    = %12llu\n", statistics.n_search_solve_0);
		fprintf(f,   "search_solve      = %12llu\n\n", statistics.n_search_solve);
	}

	if (statistics.n_movelist_get_moves) {
		fprintf(f,   "Movelist:\n"
		             "movelist_get_moves = %11llu", statistics.n_movelist_get_moves);
		if (options.n_task == 1 && statistics.time_movelist_get_moves)
			fprintf(f, "  (%llu clk avg)", statistics.time_movelist_get_moves / statistics.n_movelist_get_moves);
		fprintf(f, "\nlist has wipeout   = %11u\n\n", statistics.n_movelist_wipeout);
		fputs("\n\n", f);
	}

	if (statistics.n_hash_found) {
		const char *table_name[4] = { "hash_table", "pv_table", "shallow_table", "thread local" };
		for (i = 0; i < 4; ++i) {
			printf("\n%-13s %10d entries %12llu probes %12llu found (%6.2f%%)", table_name[i], statistics.hs[i].hashsize,
				statistics.hs[i].n_try, statistics.hs[i].n_found, 100.0 * statistics.hs[i].n_found / statistics.hs[i].n_try);
			if (statistics.hs[i].n_store) printf(" %12llu stores", statistics.hs[i].n_store);
		}
		fprintf(f, "\n\nHashTable (all global):\n"
		           "Probe: %llu   found: %llu (%6.2f%%)\n", statistics.n_hash_search, statistics.n_hash_found, 100.0 * statistics.n_hash_found / statistics.n_hash_search);
		fprintf(f, "New: %llu   Update: %llu   Ugrade: %llu   Remove: %llu\n",
			statistics.n_hash_new, statistics.n_hash_update, statistics.n_hash_upgrade, statistics.n_hash_remove);
	}

	if (statistics.n_hash_n) {
		fprintf(f, "HashTable collision:\n"
		           "Probes: %llu   Collisions: %llu (%6.2fppb)\n", statistics.n_hash_n, statistics.n_hash_collision, 10e9 * statistics.n_hash_collision / statistics.n_hash_n);
	}

	if (SQUARE_STATS(1) +0) {
		for (j = 1; j < BOARD_SIZE; ++j) {
			fprintf(f, "\n%2d: ", j);
			for (i = 0; i < 9; ++i) {
				if (statistics.n_played_square[j][i])
					fprintf(f, "[%d] = %.1f, ", i, 100.0 * statistics.n_good_square[j][i]/statistics.n_played_square[j][i]);
			}
		}
		fprintf(f, "\n\n");
	}

	if (CUTOFF_STATS(1) +0) {
		if (statistics.n_hash_try) {
			fprintf(f, "Transposition cutoff:\n"
			           "try = %llu, low cutoff = %llu (%6.2f%%), high cutoff = %llu (%6.2f%%)\n",
				statistics.n_hash_try,
				statistics.n_hash_low_cutoff, 100.0 * statistics.n_hash_low_cutoff / statistics.n_hash_try,
				statistics.n_hash_high_cutoff, 100.0 * statistics.n_hash_high_cutoff / statistics.n_hash_try);
		}
		if (statistics.n_stability_try) {
			fprintf(f, "Stability cutoff:\n"
			           "try = %llu, low cutoff = %llu (%6.2f%%)\n",
				statistics.n_stability_try,
				statistics.n_stability_low_cutoff, 100.0 * statistics.n_stability_low_cutoff / statistics.n_stability_try);
		}
		if (statistics.n_etc_try) {
			fprintf(f, "(E)nhance (T)ransposition & (S)tability (C)utoff:\n"
			           "try = %llu, high ETC = %llu (%6.2f%%), high ESC = %llu (%6.2f%%)",
				statistics.n_etc_try,
				statistics.n_etc_high_cutoff, 100.0 * statistics.n_etc_high_cutoff / statistics.n_etc_try,
				statistics.n_esc_high_cutoff, 100.0 * statistics.n_esc_high_cutoff / statistics.n_etc_try);
#ifdef USE_ESC_SKIP
			fprintf(f, ", SC try = %llu, SC skip = %llu", statistics.n_esc_try, statistics.n_esc_skip);
#endif
			fputc('\n', f);
		}
		fprintf(f, "\n\n");
	}

	if (statistics.n_probcut_try) {
		fprintf(f, "Probcut:\n"
		           "\ttry = %llu,\n\tlow cutoff = %llu try (%6.2f%%) %llu success (%6.2f%% (%6.2f%%)),\n\thigh cutoff = %llu try (%6.2f%%) %llu success (%6.2f%% (%6.2f%%))\n",
			statistics.n_probcut_try,
			statistics.n_probcut_low_try, 100.0 * statistics.n_probcut_low_try / statistics.n_probcut_try,
			statistics.n_probcut_low_cutoff, 100.0 * statistics.n_probcut_low_cutoff / statistics.n_probcut_try, 100.0 * statistics.n_probcut_low_cutoff / statistics.n_probcut_low_try,
			statistics.n_probcut_high_try, 100.0 * statistics.n_probcut_high_try / statistics.n_probcut_try,
			statistics.n_probcut_high_cutoff, 100.0 * statistics.n_probcut_high_cutoff / statistics.n_probcut_try, 100.0 * statistics.n_probcut_high_cutoff / statistics.n_probcut_high_try);
		for (d = 0; d < 16; ++d) if (statistics.n_probcut_dev_try[d]) {
			fprintf(f, "\toff the PV by %2d: %llu try, margin changed %llu (%6.2f%%)\n", d, statistics.n_probcut_dev_try[d],
				statistics.n_probcut_dev_changed[d], 100.0 * statistics.n_probcut_dev_changed[d] / statistics.n_probcut_dev_try[d]);
		}
	}

	if (statistics.n_NWS_candidate) {
		fprintf(f, "NWS candidate as best root move:\n"
		           "Candidate: %llu, Best Move: %llu (%6.2f%%), Bad Candidate: %llu (%6.2f%%)\n",
			statistics.n_NWS_candidate,
			statistics.n_NWS_candidate - statistics.n_NWS_bad_candidate, (100.0 * (statistics.n_NWS_candidate - statistics.n_NWS_bad_candidate) / statistics.n_NWS_candidate),
			statistics.n_NWS_bad_candidate, (100.0 * statistics.n_NWS_bad_candidate / statistics.n_NWS_candidate)
		);
	}
}
