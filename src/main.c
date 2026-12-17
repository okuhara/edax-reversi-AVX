/**
 * @file main.c
 *
 * @brief Main file.
 *
 * @date 1998 - 2026
 * @author Richard Delorme
 * @author Toshihiko Okuhara
 * @version 4.5
 */

#include "board.h"
#include "cassio.h"
#include "obftest.h"
#include "options.h"
#include "perft.h"
#include "search.h"
#include "stats.h"
#include "ui.h"

bool ui_book_save_failed(void);
#include "util.h"

#include <locale.h>
#include <stdio.h>
#include <string.h>

/**
 * @brief Build the path of config.ini next to the executable.
 *
 * @param executable Executable path from argv[0].
 * @param config_file Output path (empty when the name of the folder is too long).
 * @return false if the name of the folder of the executable is too long for the path (up to v4.5.5-nikque.26 the
 * config.ini of the current folder was then read, with the warning of a program started without its folder name).
 */
static bool get_config_file_path(const char *executable, char *config_file)
{
	const char *slash = strrchr(executable, '/');
	const char *backslash = strrchr(executable, '\\');
	const char *separator = slash;
	size_t directory_length;

	if (backslash && (!separator || backslash > separator)) separator = backslash;
	directory_length = separator ? (size_t)(separator - executable + 1) : 0;
	if (directory_length + sizeof("config.ini") > FILENAME_MAX + 1) {
		*config_file = '\0';
		return false;
	}
	memcpy(config_file, executable, directory_length);
	strcpy(config_file + directory_length, "config.ini");
	return true;
}

/**
 * @brief Print version & copyright.
 */
void version(void)
{
	printf("Edax version " VERSION_STRING " " __DATE__ " " __TIME__
#if defined(__linux__)
		" for Linux"
#elif defined(_WIN32)
		" for Windows"
#elif defined(__APPLE__)
		" for Apple"
#endif
		"\ncopyright 1998 - 2026 Richard Delorme, Toshihiko Okuhara\n\n");
}

/**
 * @brief Programme usage.
 */
void usage(void)
{
	fprintf(stderr, "Usage: edax <protocol> <options>\n"
		"User Interface Protocols:\n"
		" -edax     Edax's user interface (default)\n"
		" -ggs      Generic Game Server interface (play through internet)\n"
		" -gtp      Go Text Protocol.\n"
		" -xboard xboard/winboard protocol.\n"
		" -nboard NBoard protocol.\n"
		" -cassio Cassio protocol.\n"
		" -solve <problem_file>    Automatic problem solver/checker.\n"
		" -wtest <wthor_file>      Test edax using WThor's theoric score.\n"
		" -count <level>           Count positions up to <level>.\n"
		" -complete <in> <out>     Complete a database.\n");
	options_usage();
}

/**
 * @brief edax main function.
 *
 * Do a global initialization and choose a User Interface protocol.
 *
 * @param argc Number of arguments.
 * @param argv Command line arguments.
 */
int main(int argc, char **argv)
{
	UI *ui;
	Search search;
	Base base;
	bool ui_freed = true, inifile_read;
	int i, r, level = 0, size = 8;
	char config_file[FILENAME_MAX + 1];
	char *problem_file = NULL;
	char *wthor_file = NULL;
	char *count_type = NULL;
	char *base_in = NULL;
	char *base_out = NULL;
	bool count_pass = true;
	int n_bench = 0;

	// options.n_task default to system cpu number
	options.n_task = get_cpu_number();

	// options from edax.ini, config.ini
	inifile_read = options_parse("edax.ini");
	if (!get_config_file_path(argv[0], config_file)) {
		warn("the name of the folder of Edax is too long: its config.ini is not read, default settings are used\n");
	} else {
		inifile_read |= options_parse(config_file);
	}
	if (!inifile_read) fprintf(stderr, "config.ini or edax.ini was not found in the current folder: default settings are used\n");

	// allocate ui
	ui = (UI*) mm_malloc(sizeof *ui);	// Eval in Search in Play in UI
	if (ui == NULL) fatal_error("Cannot allocate a user interface.\n");
	ui->type = UI_EDAX;
	ui->init = ui_init_edax;
	ui->free = ui_free_edax;
	ui->loop = ui_loop_edax;

	// parse arguments
	for (i = 1; i < argc; i++) {
		char *arg = argv[i];
		while (*arg == '-') ++arg;
		if (strcmp(arg, "v") == 0 || strcmp(arg, "version") == 0) version();
		else if (ui_switch(ui, arg)) ;
		else if ((r = (options_read(arg, argv[i + 1], false))) > 0) i += r - 1;
		else if (strcmp(arg, "solve") == 0 && argv[i + 1]) problem_file = argv[++i];
		else if (strcmp(arg, "complete") == 0 && argv[i + 1] && argv[i + 2]) { base_in = argv[++i]; base_out = argv[++i]; }
		else if (strcmp(arg, "wtest") == 0 && argv[i + 1]) wthor_file = argv[++i];
		else if (strcmp(arg, "bench") == 0 && argv[i + 1]) n_bench = atoi(argv[++i]);
		else if (strcmp(arg, "count") == 0 && argv[i + 1]) {
			count_type = argv[++i];
			if (argv[i + 1]) level = string_to_int(argv[++i], 0);
			if (argv[i + 1] && strcmp(argv[i + 1], "6x6") == 0) {
				size = 6;
				++i;
			}
			if (argv[i + 1] && strcmp(argv[i + 1], "skip-pass") == 0) {
				count_pass = false;
				++i;
			}
		}
		else usage();
	}
	options_bound();

	// initialize
	bit_init();
	edge_stability_init();
	statistics_init();
	eval_open(options.eval_file);
	search_global_init();

	bool solve_failed = false;
	// solver & tester
	if (problem_file || wthor_file || n_bench) {
		search_init(&search);
		search.options.header = " depth|score|       time   |  nodes (N)  |   N/s    | principal variation";
		search.options.separator = "------+-----+--------------+-------------+----------+---------------------";
		if (options.verbosity) version();
		if (problem_file) solve_failed = !obf_test(&search, problem_file, NULL);
		if (!solve_failed && wthor_file) wthor_test(wthor_file, &search);
		if (!solve_failed && n_bench) obf_speed(&search, n_bench);
		HASH_STATS(printf("pv_table     : %12llu probes %12llu found probes %12llu stores\n", search.pv_table.n_try, search.pv_table.n_found, search.pv_table.n_store);)
		HASH_STATS(printf("hash_table   : %12llu probes %12llu found probes %12llu stores\n", search.hash_table.n_try, search.hash_table.n_found, search.hash_table.n_store);)
		HASH_STATS(printf("shallow_table: %12llu probes %12llu found probes %12llu stores\n", search.shallow_table.n_try, search.shallow_table.n_found, search.shallow_table.n_store);)
		HASH_STATS(printf("local hash   : %12llu probes %12llu found probes\n", statistics.n_local_hash_try, statistics.n_local_hash_found);)
		search_free(&search);

	} else if (base_in && base_out){
		search_init(&search);
		base_init(&base);
		base_load(&base, base_in);
		base_complete(&base, &search);
		base_save(&base, base_out);
		base_free(&base);
		search_free(&search);

	} else if (count_type){
		Board board;
		board_init(&board);
		if (strcmp(count_type, "games") == 0) quick_count_games(&board, level, count_pass, size);
		else if (strcmp(count_type, "positions") == 0) count_positions(&board, level, count_pass, size);
		else if (strcmp(count_type, "shapes") == 0) count_shapes(&board, level, count_pass, size);

	} else if (ui->type == UI_CASSIO) {
		engine_loop();

	// other protocols
	} else {
		// initialize the engine (and load the book) before the input thread may
		// call play_stop() on a not yet initialized search (piped "quit" crash)
		ui->init(ui);
		ui_event_init(ui);
		ui->loop(ui);
		ui_event_close(ui); // (before the play is freed: see ui_read_input)
		if (ui->free) ui->free(ui);
		ui_freed = ui_event_free(ui);
	}

	// display statistics
	statistics_print(stdout);

	// free;
	eval_close();
	options_free();
	if (ui_freed) mm_free(ui); // (else the input thread still uses it: it ends with the process)

	return (solve_failed || ui_book_save_failed()) ? EXIT_FAILURE : EXIT_SUCCESS; // (the book could not be saved at the end: "@save ok=0" was written)
}
