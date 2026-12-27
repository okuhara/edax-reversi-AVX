/**
 * @file base.c
 *
 * Header file for game base management.
 *
 * @date 1998 - 2026
 * @author Richard Delorme
 * @version 4.5
 */

#include "base.h"
#include "sort.h"
#include "options.h"
#include "search.h"
#include "perft.h"
#include "book.h"
#include "key_set.h"
#include "run.h"

#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <time.h>
#include <sys/stat.h>
#ifndef _WIN32
#include <sys/file.h>
#endif

#ifdef __unix__
	#include <unistd.h>
#elif defined(_WIN32)
	#include <process.h>
#endif

/**
 * @brief Set wthor header.
 *
 * @param wheader Wthor's file header.
 * @param n_games Game number.
 * @param n  Tourney/player number.
 * @param year Tournament year.
 */
static void wthor_header_set(WthorHeader *wheader, unsigned int n_games, unsigned int n, unsigned int year)
{
	time_t t;
	struct tm *date;

	t = time(NULL); date = localtime(&t);
	wheader->century = date->tm_year / 100 + 19;
	wheader->year = date->tm_year % 100;
	wheader->month = date->tm_mon + 1;
	wheader->day = date->tm_mday;
	wheader->n_games = n_games;
	wheader->n = n;
	if (year) wheader->game_year = year;
	else wheader->game_year = date->tm_year + 1900;
	wheader->board_size = 8;
	wheader->game_type = 0;
	wheader->depth = 1;
	wheader->reserved = 0;
}

/**
 * @brief Set a wthor header for a file whose games are kept: the year of its games and the depth of their
 * theoric scores are those of the file.
 *
 * @param wheader Wthor's file header (its game_year and depth are kept).
 * @param n_games Game number.
 */
static void wthor_header_set_kept(WthorHeader *wheader, unsigned int n_games)
{
	const unsigned short game_year = wheader->game_year;
	const char depth = wheader->depth;

	wthor_header_set(wheader, n_games, 0, 0);
	wheader->game_year = game_year;
	wheader->depth = depth;
}

/**
 * @brief Name of a file in the folder of a wthor file (WTHOR.JOU, WTHOR.TRN).
 *
 * @param file Wthor file.
 * @param name Name of the file in its folder.
 * @param path The name (at most size - 1 characters).
 * @param size Size of path.
 * @return false (said) if the name is too long: path is then not set.
 */
static bool wthor_companion_path(const char *file, const char *name, char *path, const size_t size)
{
	const char *c, *start = file;
	size_t n;

	for (c = file; *c; ++c) {
#ifdef _WIN32 // (also a backslash, or the colon of a drive, as path_get_dir)
		if (*c == '/' || *c == '\\' || *c == ':') start = c + 1;
#else
		if (*c == '/') start = c + 1;
#endif
	}
	n = (size_t) (start - file);
	if (n + strlen(name) >= size) {
		warn("The name of the folder of %s is too long for its file %s\n", file, name);
		return false;
	}
	memcpy(path, file, n);
	strcpy(path + n, name);
	return true;
}

/**
 * @brief Read wthor header.
 *
 * @param wheader Wthor's file header.
 * @param f Input stream.
 * @return false if a mistake occurred.
 */
static bool wthor_header_read(WthorHeader *wheader, FILE *f)
{
	int r;

	r = fread(&wheader->century, 1, 1, f);
	r += fread(&wheader->year, 1, 1, f);
	r += fread(&wheader->month, 1, 1, f);
	r += fread(&wheader->day, 1, 1, f);
	r += fread(&wheader->n_games, 4, 1, f); // ok only on intel-x86 endianness.
	r += fread(&wheader->n, 2, 1, f);
	r += fread(&wheader->game_year, 2, 1, f);
	r += fread(&wheader->board_size, 1, 1, f);
	r += fread(&wheader->game_type, 1, 1, f);
	r += fread(&wheader->depth, 1, 1, f);
	r += fread(&wheader->reserved, 1, 1, f);

	if (r != 11) {
		warn("Cannot read wthor header (r = %d)\n", r);
		return false;
	}

	return true;
}

/**
 * @brief Write wthor header.
 *
 * @param wheader Wthor's file header.
 * @param f Input stream .
 * @return false if a mistake occurred.
 */
static bool wthor_header_write(WthorHeader *wheader, FILE *f)
{
	int r;

	r = fwrite(&wheader->century, 1, 1, f);
	r += fwrite(&wheader->year, 1, 1, f);
	r += fwrite(&wheader->month, 1, 1, f);
	r += fwrite(&wheader->day, 1, 1, f);
	r += fwrite(&wheader->n_games, 4, 1, f); // ok only on intel-x86 endianness.
	r += fwrite(&wheader->n, 2, 1, f);
	r += fwrite(&wheader->game_year, 2, 1, f);
	r += fwrite(&wheader->board_size, 1, 1, f);
	r += fwrite(&wheader->game_type, 1, 1, f);
	r += fwrite(&wheader->depth, 1, 1, f);
	r += fwrite(&wheader->reserved, 1, 1, f);

	if (r != 11) {
		warn("Cannot write wthor header (r = %d)\n", r);
		return false;
	}

	return true;
}

/**
 * @brief Init wthor players.
 *
 * @param base Wthor base.
 */
static void wthor_players_init(WthorBase *base)
{
	base->n_players = 1;
	base->player = (char (*)[20]) malloc(sizeof (*base->player));
	if (base->player) {
	    strncpy(base->player[0], "?", 20); // used on purpose, as strncpy fills with '\0' the field name
	} else {
		warn("Cannot allocate Wthor players' array\n");
		base->n_players = 0;
	}
}

/**
 * @brief Load wthor players.
 *
 * @param base Wthor base.
 * @param file File name.
 */
static void wthor_players_load(WthorBase *base, const char *file, const char *new_games)
{
	FILE *f;
	WthorHeader header;
	int i, r;

	r = base->n_players = 0;

	if ((f = fopen(file, "rb")) == NULL) {
		// a new list only when the games are new too: the games that are there hold the numbers of another list
		if (new_games && errno == ENOENT) {
			FILE *old = fopen(new_games, "rb");
			if (old) fclose(old);
			else if (errno == ENOENT) {
				wthor_players_init(base);
				return;
			}
		}
		warn("Cannot open Wthor players' file %s\n", file);
		return;
	}

	if (wthor_header_read(&header, f)) {
		base->n_players = header.n;

		base->player = (char (*)[20]) malloc(base->n_players * sizeof (*base->player));
		if (base->player) {
			for (i = 0; i < base->n_players; ++i) {
				r += fread(base->player[i], 20, 1, f);
				base->player[i][19] = '\0'; // (a name of 20 characters has no end)
			}
		} else {
			warn("Cannot allocate Wthor players' array\n");
		}

		if (r != base->n_players) {
	        warn("Error while reading Wthor players' file %s %d/%d\n", file, r, base->n_players);
			base->n_players = 0;
		}
	}

	fclose(f);
}

/**
 * @brief Save wthor players.
 *
 * @param base Wthor base.
 * @param file File name.
 */
static bool wthor_players_save(WthorBase *base, const char *file, FILE *f)
{
	bool ok = false;
	WthorHeader header;
	int i, r;

	r = 0;

	wthor_header_set(&header, 0, base->n_players, 0);

	if (wthor_header_write(&header, f)) {
		for (i = 0; i < base->n_players; ++i) {
			r += fwrite(base->player[i], 20, 1, f);
		}

		if (r != base->n_players) {
	        warn("Error while reading Wthor players' file %s %d/%d\n", file, r, base->n_players);
			base->n_players = 0;
		} else {
			ok = true;
		}
	}

	if (ferror(f)) ok = false;
	if (fclose(f) != 0) ok = false;
	return ok;
}

/** The places of the players by name: the first one with each name (slot[k]: place + 1, 0: none) */
typedef struct WthorNames {
	int *slot;
	int size;                  /**< power of 2, more than twice the names */
	int n;                     /**< players seen */
} WthorNames;

static unsigned int wthor_name_hash(const char *name)
{
	unsigned int h = 2166136261u;
	while (*name) h = (h ^ (unsigned char) *name++) * 16777619u;
	return h ^ h >> 15;
}

static void wthor_names_free(WthorBase *base)
{
	if (base->names) free(base->names->slot);
	free(base->names);
	base->names = NULL;
}

/** @brief Put the players that were not seen yet in the table. @return false: no memory (the table is then not used) */
static bool wthor_names_update(WthorBase *base)
{
	WthorNames *t = base->names;

	if (t == NULL) base->names = t = (WthorNames*) calloc(1, sizeof *t);
	if (t == NULL) return false;
	if (t->size <= 2LL * base->n_players || t->n > base->n_players) {
		int size = MAX(t->size, 1024);

		while (size <= 4LL * base->n_players) size *= 2;
		free(t->slot);
		t->slot = (int*) calloc(size, sizeof *t->slot);
		t->size = t->slot ? size : 0;
		t->n = 0;
		if (t->slot == NULL) return false;
	}
	for (; t->n < base->n_players; ++t->n) {
		const char *name = base->player[t->n];
		unsigned int k = wthor_name_hash(name) & (t->size - 1);

		while (t->slot[k] && strcmp(name, base->player[t->slot[k] - 1]) != 0) k = (k + 1) & (t->size - 1);
		if (!t->slot[k]) t->slot[k] = t->n + 1;
	}
	return true;
}

/**
 * @brief Get a Wthor player's index.
 *
 * @param base Wthor base.
 * @param name Player's name.
 * @return the index of the player in the database.
 */
int wthor_player_get(WthorBase *base, const char *name)
{
	int i, n;
	char (*player)[20];

	assert(base != NULL && name != NULL);
	assert(base->player != NULL && base->n_players > 0);

	if (wthor_names_update(base)) {
		const WthorNames *t = base->names;

		unsigned int k;

		for (k = wthor_name_hash(name) & (t->size - 1); (i = t->slot[k] - 1) >= 0; k = (k + 1) & (t->size - 1)) {
			if (strcmp(name, base->player[i]) == 0) return i;
		}
		i = base->n_players;
	} else {
		for (i = 0; i < base->n_players; ++i) {
			if (strcmp(name, base->player[i]) == 0) return i;
		}
	}

	n = base->n_players + 1;
	player = (char (*)[20]) realloc(base->player, n * sizeof (*base->player));
	if (player) {
		base->player = player;
		base->n_players = n;
		strncpy(base->player[i], name, 20); // used on purpose, as strncpy fills with '\0' the field name
		base->player[i][19] = '\0'; // force null terminated string
	} else {
		warn("Cannot allocate Wthor players' array\n");
		return -1;
	}

	return i;
}

/**
 * @brief Load wthor tournaments.
 *
 * @param base Wthor base.
 * @param file File name.
 */
static void wthor_tournaments_load(WthorBase *base, const char *file)
{
	FILE *f;
	WthorHeader header;
	int i, r;

	r = 0;
	base->n_tournaments = 0;

	if ((f = fopen(file, "rb")) == NULL) {
		warn("Cannot open Wthor tournaments' file %s\n", file);
		return;
	}

	if (wthor_header_read(&header, f)) {
		base->n_tournaments = header.n;

		base->tournament = (char (*)[26]) malloc(base->n_tournaments * sizeof (*base->tournament));
		if (base->tournament) {
			for (i = r = 0; i < base->n_tournaments; ++i) {
				r += fread(base->tournament[i], 26, 1, f);
				base->tournament[i][25] = '\0'; // (a name of 26 characters has no end)
			}
		} else {
			warn("Cannot allocate Wthor tournaments' array\n");
		}

		if (r != base->n_tournaments) {
			warn("Error while reading %s %d/%d\n", file, r, base->n_tournaments);
			base->n_tournaments = 0;
		}
	}

	fclose(f);
}

#if 0 // Unused
/**
 * @brief Load wthor tournaments.
 *
 * @param base Wthor base.
 * @param file File name.
 */
static void wthor_tournaments_save(WthorBase *base, const char *file)
{
	FILE *f;
	WthorHeader header;
	int i, r;

	r = 0;

	if ((f = fopen(file, "rw")) == NULL) {
		warn("Cannot open Wthor tournaments' file %s\n", file);
		return;
	}
	wthor_header_set(&header, 0, base->n_tournaments, 0);
	if (wthor_header_write(&header, f)) {
		for (i = r = 0; i < base->n_tournaments; ++i) {
			r += fwrite(base->tournament[i], 26, 1, f);
		}
		if (r != base->n_tournaments) {
			warn("Error while writing %s %d/%d\n", file, r, base->n_tournaments);
		}
	}

	fclose(f);
}
#endif

/**
 * @brief Initialize a Wthor base.
 *
 * @param base Wthor's base.
 */
void wthor_init(WthorBase *base)
{
	base->n_tournaments = 0;
	base->n_players = 0;
	base->n_games = 0;
	base->tournament = NULL;
	base->player = NULL;
	base->game = NULL;
	base->names = NULL;
	wthor_header_set(&base->header, 0, 0, 0);
}

/**
 * @brief Load a wthor base.
 *
 * @param base Wthor game base.
 * @param file Game file.
 * @return true on success.
 */
bool wthor_load(WthorBase *base, const char *file)
{
	FILE *f;
	char path[FILENAME_MAX], players_path[FILENAME_MAX];
	int r = 0;

	wthor_init(base);

	if (!wthor_companion_path(file, "WTHOR.TRN", path, sizeof path) || !wthor_companion_path(file, "WTHOR.JOU", players_path, sizeof players_path)) return false;
	wthor_tournaments_load(base, path);
	wthor_players_load(base, players_path, NULL);

	if ((f = fopen(file, "rb")) != NULL) {
		if (wthor_header_read(&base->header, f) && base->header.board_size == 8 && (unsigned char) base->header.depth <= 60 && (int) base->header.n_games >= 0) {
			base->n_games = base->header.n_games;

			base->game = (WthorGame*) malloc((base->n_games ? base->n_games : 1) * sizeof (WthorGame));
			if (base->game) {
				r = (fread(base->game, sizeof (WthorGame), base->n_games, f) == (size_t) base->n_games);
				if (!r) warn("Error while reading %s\n", file);
			} else {
				warn("Cannot allocate wthor games\n");
			}
			// a file that could not be read completely holds no game (up to v4.5.5-nikque.15 the games that were
			// not read were kept as they were in memory, and saved with the next games)
			if (!r) {
				free(base->game);
				base->game = NULL;
				base->n_games = base->header.n_games = 0; // (foreach_wthorgame goes through header.n_games)
			}
		}
		fclose(f);
	} else {
		base->n_games = 0;
		base->game = NULL;
		warn("Cannot open file %s\n", file);
	}

	return r;
}

/**
 * @brief Free a wthor base.
 *
 * @param base Wthor game base.
 */
void wthor_free(WthorBase *base)
{
	free(base->player);
	free(base->tournament);
	free(base->game);
	wthor_names_free(base);
	wthor_init(base);
}

/**
 * @brief Save a wthor base.
 *
 * @param base Wthor game base.
 * @param file Game file name.
 * @return true on success.
 */
static FILE* base_temporary_create(const char*);

bool wthor_save(WthorBase *base, const char *file)
{
	FILE *f, *players;
	char path[FILENAME_MAX], tmp_file[FILENAME_MAX + 16], tmp_players[FILENAME_MAX + 16];
	bool ok;

	if (strlen(file) >= FILENAME_MAX || !wthor_companion_path(file, "WTHOR.JOU", path, sizeof path)) return false; // (nothing is written)
	if (!base->player || base->n_players <= 0) return false;

	// both files are written completely before they replace the ones that are there (up to v4.5.5-nikque.38 those were
	// emptied first: a write that failed lost the games)
	sprintf(tmp_file, "%s.writing", file);
	sprintf(tmp_players, "%s.writing", path);
	f = base_temporary_create(tmp_file);
	if (f == NULL) { warn("Cannot open file %s\n", tmp_file); return false; }
	players = base_temporary_create(tmp_players);
	if (players == NULL) {
		warn("Cannot open file %s\n", tmp_players);
		fclose(f);
		remove(tmp_file);
		return false;
	}
	// the header, then every game (up to v4.5.5-nikque.15 the count of the writes, at most 2, was compared
	// with the count of the games, and any write was taken for a success); the year of the games and the
	// depth of their theoric scores are kept
	wthor_header_set_kept(&base->header, base->n_games);
	ok = wthor_header_write(&base->header, f);
	if (ok && base->n_games > 0) {
		ok = (base->game != NULL && fwrite(base->game, sizeof (WthorGame), base->n_games, f) == (unsigned) base->n_games);
	}
	if (ferror(f)) ok = false;
	if (fclose(f) != 0) ok = false;
	if (!wthor_players_save(base, tmp_players, players)) ok = false;
	// the players first: their list only grows, so it also suits the games that are there
	if (ok) ok = file_replace(tmp_players, path) && file_replace(tmp_file, file);
	if (!ok) {
		warn("Cannot save the games to %s: it was not replaced\n", file);
		remove(tmp_file);
		remove(tmp_players);
	}
	return ok;
}

/**
 * @brief Convert to a wthor base.
 *
 * @param base Generic game base.
 * @param wthor Wthor Game base.
 * @return true on success.
 */
bool base_to_wthor(const Base *base, WthorBase *wthor)
{
	bool ok = true;
	int i, j;
	WthorGame *game;

	// (up to v4.5.5-nikque.15 the number of games was changed and the games lost when there was no memory)
	j = wthor->n_games;
	game = (WthorGame*) realloc(wthor->game, (j + base->n_games ? j + base->n_games : 1) * sizeof (WthorGame));
	if (game) {
		wthor->game = game;
		for (i = 0; i < base->n_games; ++i, ++j) {
			const int black = wthor_player_get(wthor, base->game[i].name[BLACK]);
			const int white = wthor_player_get(wthor, base->game[i].name[WHITE]);
			if (black < 0 || white < 0 || wthor->n_players > USHRT_MAX) return false;
			game_to_wthor(base->game + i, wthor->game + j);
			wthor->game[j].black = black;
			wthor->game[j].white = white;
		}
		wthor->n_games = j;
	} else {
		warn("Cannot allocate wthor games\n");
		ok = false;
	}

	return ok;
}

/**
 * @brief print a wthor game.
 *
 * @param base Wthor game base.
 * @param i game index
 * @param f output stream.
 */
void wthor_print_game(WthorBase *base, int i, FILE *f)
{
	Game game;

	if (0 <= i && i < base->n_games) {
		// the numbers of a damaged file may be beyond the names (or the names were not read)
		const WthorGame *g = base->game + i;
		const char *tournament = (base->tournament && 0 <= g->tournament && g->tournament < base->n_tournaments) ? base->tournament[g->tournament] : "?";
		const char *black = (base->player && 0 <= g->black && g->black < base->n_players) ? base->player[g->black] : "?";
		const char *white = (base->player && 0 <= g->white && g->white < base->n_players) ? base->player[g->white] : "?";

		fprintf(f, "Game #%d: %s: %4d - %s vs. %s: ",
			i, tournament, base->header.game_year, black, white);

		wthor_to_game(base->game + i, &game);
		game_export_text(&game, f);

		fprintf(f, "Theoric score %d empties : %+02d, ", base->header.depth, base->game[i].theoric_score);
		fprintf(f, "Score final : %+02d (as black disc count.)\n", base->game[i].score);
	}
}

/**
 * @brief Get a position from a Wthor game.
 *
 * @param game Wthor game.
 * @param n_empties number of empty square of the position to find.
 * @param board Board found.
 * @param player
 */
static void wthorgame_get_board(WthorGame *game, const int n_empties, Board *board, int *player)
{
	int i;
	Move move;
	char s_move[4];

	*player = BLACK; board_init(board);
	// (the depth of the header may be negative, and a move of a damaged file may be no square)
	for (i = 0; i < 60 && i < 60 - n_empties && game->x[i]; ++i) {
		const int x = move_from_wthor(game->x[i]);
		if (board_is_pass(board)) {
			board_pass(board); *player ^= 1;
		}
		if (x < A1 || x > H8) {
			warn("Illegal move %d\n", game->x[i]);
			break;
		}
		board_get_move_flip(board, x, &move);
		if (board_check_move(board, &move)) {
			board_update(board, &move); *player ^= 1;
		} else {
			warn("Illegal move %s\n", move_to_string(move.x, *player, s_move));
			break;
		}
	}
}

/**
 * @brief Verify that a PV does not contain errors.
 *
 * @param init_board Initial board.
 * @param pv PV to check
 * @param search Search engine.
 */
int pv_check(const Board *init_board, Line *pv, Search *search)
{
	Game game;

	line_to_game(init_board, pv, &game);
	return game_analyze(&game, search, board_count_empties(init_board), false);
}

/**
 * @brief Test Search with a wthor base.
 *
 * @param file Game File.
 * @param search Search.
 */
void wthor_test(const char *file, Search *search)
{
	WthorBase base;
	WthorGame *wthor;
	Board board;
	int player;
	int score;
	int n_empties;
	int n_failure;
	long long n_nodes;
	long long t;
	int n_err;

	if (wthor_load(&base, file)) {

		if (search->options.verbosity == 1) {
			if (search->options.header) puts(search->options.header);
			if (search->options.separator) puts(search->options.separator);
		}

		n_failure = 0;
		n_nodes = 0;
		t = 0;

		foreach_wthorgame(wthor, base) {
			wthorgame_get_board(wthor, base.header.depth, &board, &player);
			n_empties = board_count_empties(&board);
			if (n_empties != base.header.depth && !board_is_game_over(&board)) {
				warn("Incomplete or Illegal game: %d empties\n", n_empties);
				wthor_print_game(&base, wthor - base.game, stderr);
				continue;
			}

			if (player == WHITE) score = 64 - 2 * wthor->theoric_score;
			else score = 2 * wthor->theoric_score - 64;
			if (abs(score) > 64) {
				warn("Impossible theoric score:\n");
				wthor_print_game(&base, wthor - base.game, stderr);
				continue;
			}

			search_cleanup(search);
			search_set_board(search, &board, player);
			search_set_level(search, 60, board_count_empties(&board));
			search_run(search);
			if (search->options.verbosity) putchar('\n');
			n_nodes += search->result->n_nodes;
			t += search->result->time;
			if (score != search->result->score) {
				warn("Wrong theoric score: %+d (Wthor) instead of %+d (Edax)\n", score, search->result->score);
				wthor_print_game(&base, wthor - base.game, stderr);
				++n_failure;
				assert(false); // stop here when debug is on
			}

			if (options.pv_check) {
				Line pv;
				line_copy(&pv, &search->result->pv, 0);
				n_err = pv_check(&board, &pv, search);
				if (n_err) {
					char s[80];
					warn("Wrong pv:\n");
					board_print(&board, player, stderr);
					fprintf(stderr, "setboard %s\nplay ", board_to_string(&board, player, s));
					line_print(&pv, 200, ' ', stderr);
					putc('\n', stderr); putc('\n', stderr);
					assert(false); // stop here when debug is on
				}
			}

			if (search->options.verbosity == 0) {
				printf("%s  game: %4d, error: %2d ; ", file, (int)(wthor - base.game) + 1, n_failure);
				printf("%lld n, ", n_nodes); time_print(t, false, stdout); putchar('\r');
				fflush(stdout);
			}
		}
		if (search->options.verbosity == 1) {
			if (search->options.separator) puts(search->options.separator);
		}
		putchar('\n');

		wthor_free(&base);
	}
	return;
}

/**
 * @brief Test Eval with a wthor base.
 *
 * Given a wthor file, compare the result of a search to the theoretical scores.
 *
 * @param file Game File.
 * @param search Search.
 * @param histogram output array.
 */
void wthor_eval(const char *file, Search *search, unsigned long long histogram[129][65])
{
	WthorBase base;
	WthorGame *wthor;
	Board board;
	int player;
	int score;
	int n_empties;

	if (wthor_load(&base, file)) {
		foreach_wthorgame(wthor, base) {
			wthorgame_get_board(wthor, base.header.depth, &board, &player);
			n_empties = board_count_empties(&board);
			if (n_empties != base.header.depth && !board_is_game_over(&board)) {
				continue;
			}

			if (player == WHITE) score = 64 - 2 * wthor->theoric_score;
			else score = 2 * wthor->theoric_score - 64;
			if (abs(score) > 64) {
				continue;
			}

			search_cleanup(search);
			search_set_board(search, &board, player);
			search_set_level(search, options.level, board_count_empties(&board));
			search_run(search);
			++histogram[search->result->score + 64][(score + 64) / 2];
		}
		wthor_free(&base);
	}
	return;
}

/**
 * @brief Change players to "Edax (delorme)" and tourney to "Etudes"
 * in a wthor base.
 *
 * @param file Wthor game file.
 */
void wthor_edaxify(const char *file)
{
	WthorBase base;
	WthorGame *wthor;

	if (wthor_load(&base, file)) {
		foreach_wthorgame(wthor, base) {
			wthor->black = 1368; // "Edax (delorme)"
			wthor->white = 1368; // "Edax (delorme)"
			wthor->tournament = 157; // "Etudes"
		}
		wthor_save(&base, file);
		wthor_free(&base);
	}
}

/**
 * @brief Initialize a game database.
 *
 * @param base Game base.
 */
void base_init(Base *base)
{
	base->size = 0;
	base->n_games = 0;
	base->game = NULL;
}

/**
 * @brief Free resources of a game database.
 *
 * @param base Game base.
 */
void base_free(Base *base)
{
	free(base->game);
	base_init(base);
}

/**
 * @brief Add games to a game database.
 *
 * @return the number of games added: fewer than n if the memory is exhausted.
 */
static int base_append_games(Base *base, const Game *game, const int n)
{
	int done = 0, k;

	while (done < n) {
		if (base->n_games == base->size) {
			Game *ptr;
			int size = base->size;

			if (size == 0) size = 16384;
			else if (size < 1 << 20) size *= 2;
			else size += (int) MIN((long long) size / 2, INT_MAX - (long long) size);
			ptr = (Game*) realloc(base->game, size * sizeof (Game));
			if (ptr == NULL && base->size >= 1 << 14 && base->size < INT_MAX / 2) { // (a smaller step: twice the memory may be too much for a program of 32 bits)
				size = base->size + base->size / 16;
				ptr = (Game*) realloc(base->game, size * sizeof (Game));
			}
			if (ptr == NULL || size == base->size) {
				error("cannot reallocate base game");
				break;
			}
			base->game = ptr;
			base->size = size;
		}
		k = MIN(n - done, base->size - base->n_games);
		memcpy(base->game + base->n_games, game + done, k * sizeof (Game));
		base->n_games += k;
		done += k;
	}
	return done;
}

/**
 * @brief Add a game to a game database.
 *
 * @param base Game base.
 * @param game Game to add.
 * @return false if the memory is exhausted (the game is not added).
 */
bool base_append(Base *base, const Game *game)
{
	return base_append_games(base, game, 1) == 1;
}

/** A game and its place in the base, to sort the games (base_unique). */
typedef struct {
	const Game *game;
	int i;
} BaseGameRef;

/** @brief Order of the games, on what game_equals() compares; the place in the base last. */
static int base_game_compare(const void *a, const void *b)
{
	const BaseGameRef *ra = (const BaseGameRef*) a, *rb = (const BaseGameRef*) b;
	const Game *g1 = ra->game, *g2 = rb->game;
	int r;

	if (g1->hash != g2->hash) return g1->hash < g2->hash ? -1 : 1;
	if (g1->player != g2->player) return g1->player < g2->player ? -1 : 1;
	if (g1->initial_board.player != g2->initial_board.player) return g1->initial_board.player < g2->initial_board.player ? -1 : 1;
	if (g1->initial_board.opponent != g2->initial_board.opponent) return g1->initial_board.opponent < g2->initial_board.opponent ? -1 : 1;
	if (g1->date.year != g2->date.year) return g1->date.year < g2->date.year ? -1 : 1;
	if (g1->date.month != g2->date.month) return g1->date.month < g2->date.month ? -1 : 1;
	if (g1->date.day != g2->date.day) return g1->date.day < g2->date.day ? -1 : 1;
	if (g1->date.hour != g2->date.hour) return g1->date.hour < g2->date.hour ? -1 : 1;
	if (g1->date.minute != g2->date.minute) return g1->date.minute < g2->date.minute ? -1 : 1;
	if (g1->date.second != g2->date.second) return g1->date.second < g2->date.second ? -1 : 1;
	if ((r = strcmp(g1->name[0], g2->name[0])) != 0) return r;
	if ((r = strcmp(g1->name[1], g2->name[1])) != 0) return r;
	if ((r = memcmp(g1->move, g2->move, sizeof g1->move)) != 0) return r;
	return ra->i - rb->i;
}

#define GAME_LESS(a, b) (base_game_compare(&(a), &(b)) < 0)
// (the same games keep the order of the base: the order is total)
DEFINE_SORT(games_sort, BaseGameRef, GAME_LESS, base_game_compare)

/** What the threads that sort games share. */
typedef struct BaseSort {
	BaseGameRef *ref, *copy;
	int start[257];            /**< first game of each group */
} BaseSort;

static void base_sort_group(void *v, const int g)
{
	const BaseSort *s = (const BaseSort*) v;
	const int n = s->start[g + 1] - s->start[g];

	games_sort(s->copy + s->start[g], n);
	memcpy(s->ref + s->start[g], s->copy + s->start[g], n * sizeof *s->copy);
}

/** @return the group of a game (the hash of the moves has 32 bits). */
static inline int base_sort_group_of(const BaseGameRef *r)
{
	return r->game->hash >> 32 ? 255 : (int) (r->game->hash >> 24);
}

/**
 * @brief Sort games (base_unique).
 *
 * base_game_compare ends with the place in the base: a total order, any sort gives the same order. With several threads, the games are first
 * put in 256 groups by the start of their hash, which the order looks at first.
 */
static void base_sort(BaseGameRef *ref, const int n)
{
	BaseSort s;
	int i, next[256];

	s.copy = NULL;
	if (options.n_task > 1 && n >= 4096) s.copy = (BaseGameRef*) malloc(n * sizeof *s.copy);
	if (s.copy == NULL) {
		games_sort(ref, n);
		return;
	}
	s.ref = ref;
	memset(s.start, 0, sizeof s.start);
	for (i = 0; i < n; ++i) ++s.start[base_sort_group_of(ref + i) + 1];
	for (i = 0; i < 256; ++i) s.start[i + 1] += s.start[i];
	memcpy(next, s.start, sizeof next);
	for (i = 0; i < n; ++i) s.copy[next[base_sort_group_of(ref + i)]++] = ref[i];
	run_each(256, options.n_task, base_sort_group, &s);
	free(s.copy);
}

/** What the threads that look for the games that are there twice share. */
typedef struct BaseUnique {
	const BaseGameRef *ref;
	bool *keep;
	int n;
} BaseUnique;

static void base_unique_part(void *v, const int part)
{
	const BaseUnique *u = (const BaseUnique*) v;
	int i;
	for (i = part * 65536; i < MIN(u->n, (part + 1) * 65536); ++i) u->keep[u->ref[i].i] = (i == 0 || !game_equals(u->ref[i - 1].game, u->ref[i].game));
}

/**
 * @brief Make games unique in the game database.
 *
 * The first of the same games is kept, in the order of the base. The games are sorted to find the same ones
 * (up to v4.5.5-nikque.15 each game was compared with all the games kept before it: hours for a million games).
 *
 * @param base Game base.
 */
void base_unique(Base *base)
{
	int i, j, k;
	bool found;
	BaseGameRef *ref;
	bool *keep;

	ref = (BaseGameRef*) malloc((base->n_games ? base->n_games : 1) * sizeof (BaseGameRef));
	keep = (bool*) malloc((base->n_games ? base->n_games : 1) * sizeof (bool));
	if (ref && keep) {
		for (i = 0; i < base->n_games; ++i) {
			ref[i].game = base->game + i;
			ref[i].i = i;
		}
		BaseUnique u;
		u.ref = ref;
		u.keep = keep;
		u.n = base->n_games;
		base_sort(ref, base->n_games);
		run_each((base->n_games + 65535) / 65536, options.n_task, base_unique_part, &u);
		for (i = k = 0; i < base->n_games; ++i) {
			if (keep[i]) base->game[k++] = base->game[i];
		}
	} else { // no memory: as before
		for (i = k = 0; i < base->n_games; ++i) {
			for (j = 0, found = false; j < k && !found; ++j)
				found = game_equals(base->game + j, base->game + i);
			if (!found) base->game[k++] = base->game[i];
		}
	}
	free(ref);
	free(keep);

	base->n_games = k;
}

static bool base_edx_from(Game *game, const char *data) { return game_import_edx_from(game, data); }
static bool base_wthor_from(Game *game, const char *data)
{
	WthorGame thor;

	memcpy(&thor, data, sizeof thor);
	wthor_to_game(&thor, game);
	return true;
}

/** The games read from a part of a file by a thread */
typedef struct BasePart {
	const char *first, *last;  /**< the part: its games start there */
	const char *end;           /**< after the last game read */
	Game *game;
	int n, size;
	struct BaseTold { const char *p; int n; } *told; /**< the games that have a warning to write (their place, and the number of the others before them) */
	int n_told, told_size;
} BasePart;

/** @return the next character that is not a space: between two games, the parsers do not see them (in the text form, an empty line is a game) */
static const char* base_text_skip(const char *p, const char *end, int (*load)(Game*, GameText*))
{
	if (load != game_import_text_from) while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) ++p;
	return p;
}

/** @return what reads the games of a text. */
static GameText base_text(const char *p, const char *end, const char *start, const bool quiet)
{
	GameText t;

	memset(&t, 0, sizeof t);
	t.p = p;
	t.end = end;
	t.start = start;
	t.quiet = quiet;
	return t;
}

/** @brief Read quietly the games that start in a part. It stops before a game that is not whole; the ones that have a warning to write are to be read again. */
static void base_part_read(BasePart *part, int (*load)(Game*, GameText*), const char *end, const char *start)
{
	GameText t = base_text(part->first, end, start, true);

	part->n = part->n_told = 0;
	part->end = part->first;
	while (t.p < part->last) {
		const char *const p = t.p;
		int r;

		if (part->n == part->size) {
			const int size = part->size ? 2 * part->size : 1024;
			Game *game = (Game*) realloc(part->game, size * sizeof *game);

			if (game == NULL) return;
			part->game = game;
			part->size = size;
		}
		r = load(part->game + part->n, &t);
		if ((r != GAME_IMPORT_READ && r != GAME_IMPORT_SKIPPED) || t.at_end) return;
		if (t.warned || r == GAME_IMPORT_SKIPPED) {
			if (part->n_told == part->told_size) {
				const int size = 2 * part->told_size + 64;
				struct BaseTold *told = (struct BaseTold*) realloc(part->told, size * sizeof *told);

				if (told == NULL) return;
				part->told = told;
				part->told_size = size;
			}
			part->told[part->n_told].p = p;
			part->told[part->n_told++].n = part->n;
			t.warned = false;
		} else ++part->n;
		part->end = t.p = base_text_skip(t.p, part->last, load);
	}
}

/** @return a place after p where a game probably starts (base_read_text looks if one does), or end */
static const char* base_text_cut(const char *p, const char *end, int (*load)(Game*, GameText*))
{
	while ((p = (const char*) memchr(p, '\n', end - p)) != NULL && ++p < end) {
		if (load == game_import_text_from) return p;
		if (load == game_import_pgn_from) {
			if (end - p >= 7 && memcmp(p, "[Event ", 7) == 0) return p;
		} else if (end - p >= 2 && p[0] == '(' && p[1] == ';') return p;
	}
	return end;
}

/** What reads the games of a text file (see base_read_text). */
typedef struct BaseReader {
	int (*load)(Game*, GameText*);
	int (*take)(void*, const Game*, int);
	void *to;
	BasePart *part;
	const char *p;             /**< next game */
	const char *start, *end;   /**< start of the file (NULL: it is before the block), end of the block */
	int n_games;
	bool last;                 /**< the block is the last one */
	bool stop, ok;
} BaseReader;

static void base_reader_part(void *v, const int i)
{
	BaseReader *r = (BaseReader*) v;
	base_part_read(r->part + i, r->load, r->end, r->start);
}

/** @brief Give games to the caller. */
static void base_reader_give(BaseReader *r, const Game *game, const int count)
{
	const int most = MIN(count, INT_MAX - r->n_games), taken = r->take(r->to, game, most);

	r->n_games += taken;
	if (taken < count) { r->ok = false; r->stop = true; }
}

/** @brief Read one game, with its warnings. @return false if it goes on after the block. */
static bool base_reader_read(BaseReader *r)
{
	Game game;
	GameText t = base_text(r->p, r->end, r->start, true);
	int state = r->load(&game, &t);

	if (t.at_end && !r->last) return false;
	if (t.warned) {
		t = base_text(r->p, r->end, r->start, false);
		state = r->load(&game, &t);
	}
	r->p = base_text_skip(t.p, r->end, r->load);
	if (state == GAME_IMPORT_READ) base_reader_give(r, &game, 1);
	else if (state == GAME_IMPORT_SKIPPED) r->ok = false; // Collect subsequent valid games, but never replace a database read only in part.
	else {
		// a ggf or sgf game cut by the end of the file: the file is not complete (base correct does not replace it)
		if (state == GAME_IMPORT_INCOMPLETE) r->ok = false;
		r->stop = true;
	}
	return true;
}

/**
 * @brief Read the games of a text file.
 *
 * What a parser reads only depends on where it starts: the threads read the games from several places of a block at the same time, and the games of a
 * place are taken if the games before it end there. Else, and for the games that have a warning to write, they are read one by one in their order.
 *
 * @param f File (opened in binary mode).
 * @param load Parser.
 * @param take Given the games (their number too); it returns how many it took.
 * @param to Given to take.
 * @param ok Set to false if the file is not read to its end, or if a game was left out.
 * @return the number of games taken.
 */
static int base_read_text(FILE *f, int (*load)(Game*, GameText*), int (*take)(void*, const Game*, int), void *to, bool *ok)
{
	const int n_threads = options.n_task, n_parts = n_threads > 1 ? MIN(4 * n_threads, 128) : 1;
	size_t size = (size_t) MIN(n_parts, 64) << 18, n = 0;
	char *data = (char*) malloc(size), *more;
	const char *cut;
	bool first = true;
	BaseReader r;
	int i, j;

	memset(&r, 0, sizeof r);
	r.load = load;
	r.take = take;
	r.to = to;
	r.ok = true;
	r.part = (BasePart*) calloc(n_parts, sizeof *r.part);
	if (data == NULL || r.part == NULL) {
		warn("Cannot allocate the memory to read the games\n");
		r.ok = false;
		r.stop = true;
	}
	while (!r.stop) {
		if (!r.last) {
			const size_t want = size - n, got = text_read(data + n, want, f);
			n += got;
			r.last = got < want;
			if (ferror(f)) r.ok = false; // (the games before the error are read)
		}
		r.p = cut = data;
		r.end = data + n;
		r.start = first ? data : NULL;
		for (i = 0; i < n_parts; ++i) {
			r.part[i].first = cut;
			if (i + 1 == n_parts || cut == r.end) cut = r.end;
			else if (cut < data + n / n_parts * (i + 1)) cut = base_text_cut(data + n / n_parts * (i + 1), r.end, load);
			r.part[i].last = cut;
		}
		run_each(n_parts, n < 65536 ? 1 : n_threads, base_reader_part, &r);
		for (i = 0; !r.stop; ) {
			while (i < n_parts && (r.part[i].first < r.p || r.part[i].first == r.part[i].end)) ++i;
			if (i < n_parts && r.part[i].first == r.p) {
				const BasePart *const a = r.part + i++;
				int k = 0;

				for (j = 0; j < a->n_told && !r.stop; k = a->told[j++].n) {
					if (a->told[j].n > k) base_reader_give(&r, a->game + k, a->told[j].n - k);
					r.p = a->told[j].p;
					if (!r.stop) base_reader_read(&r);
				}
				if (!r.stop && a->n > k) base_reader_give(&r, a->game + k, a->n - k);
				r.p = a->end;
			} else if (!base_reader_read(&r)) break; // (with what comes after it)
		}
		if (r.stop) break;
		n = (size_t) (r.end - r.p);
		memmove(data, r.p, n);
		if (r.p > data) first = false;
		if (n == size) { // (a game longer than the block)
			more = (char*) realloc(data, 2 * size);
			if (more == NULL) {
				warn("Cannot allocate the memory to read the games\n");
				r.ok = false;
				break;
			}
			data = more;
			size *= 2;
		}
	}
	if (r.part) for (i = 0; i < n_parts; ++i) { free(r.part[i].game); free(r.part[i].told); }
	free(r.part);
	free(data);
	if (!r.ok) *ok = false;
	return r.n_games;
}

enum { RECORDS_PIECE = 1024, RECORDS_PARTS = 128 };

/** What the threads that read a file of records share. */
typedef struct BaseRecords {
	const char *data;
	size_t size;               /**< size of a record */
	bool (*load)(Game*, const char*);
	Game *game;
	int n;                     /**< records read */
	int sound[RECORDS_PARTS];  /**< games before the first record of each piece that is not one */
} BaseRecords;

static void base_records_load(void *v, const int i)
{
	BaseRecords *r = (BaseRecords*) v;
	const int end = MIN(r->n, (i + 1) * RECORDS_PIECE);
	int k = i * RECORDS_PIECE;

	while (k < end && r->load(r->game + k, r->data + k * r->size)) ++k;
	r->sound[i] = k - i * RECORDS_PIECE;
}

/**
 * @brief Read the games of a file of records of the same size.
 *
 * @param f File, at its first record.
 * @param size Size of a record.
 * @param load Reads a record: false if it does not hold a game (the reading stops).
 * @param take Given the games (their number too); it returns how many it took.
 * @param to Given to take.
 * @param ok Set to false if the file is not read to its end.
 * @param rest Bytes of the record cut by the end of the file.
 * @return the number of games taken.
 */
static int base_read_records(FILE *f, const size_t size, bool (*load)(Game*, const char*), int (*take)(void*, const Game*, int), void *to, bool *ok, size_t *rest)
{
	const int n_parts = options.n_task > 1 ? MIN(4 * options.n_task, RECORDS_PARTS) : 1;
	const size_t room = (size_t) n_parts * RECORDS_PIECE;
	char *data = (char*) malloc(room * size);
	BaseRecords r;
	int n_games = 0, n, taken, i;
	bool last = false;

	r.data = data;
	r.size = size;
	r.load = load;
	r.game = (Game*) malloc(room * sizeof *r.game);
	*rest = 0;
	if (data == NULL || r.game == NULL) {
		warn("Cannot allocate the memory to read the games\n");
		*ok = false;
	} else while (!last) {
		const size_t got = fread(data, 1, room * size, f);

		n = r.n = (int) (got / size);
		last = n < n_parts * RECORDS_PIECE;
		if (last) *rest = got % size;
		if (ferror(f)) *ok = false;
		run_each((n + RECORDS_PIECE - 1) / RECORDS_PIECE, options.n_task, base_records_load, &r);
		for (i = 0; i < (n + RECORDS_PIECE - 1) / RECORDS_PIECE; ++i) {
			if (r.sound[i] < MIN(RECORDS_PIECE, n - i * RECORDS_PIECE)) { // (a game that is not one)
				n = i * RECORDS_PIECE + r.sound[i];
				*ok = false;
				last = true;
			}
		}
		taken = take(to, r.game, MIN(n, INT_MAX - n_games));
		n_games += taken;
		if (taken < n) { *ok = false; last = true; }
	}
	free(data);
	free(r.game);
	return n_games;
}

/**
 * @brief Read the games of a file, one after the other.
 *
 * @param file Game filename.
 * @param take Given the games (their number too); it returns how many it took: fewer stops the reading.
 * @param to Given to take.
 * @param complete Set to true if the file was opened and read to its end, without any error.
 * @return the number of games taken.
 */
static int base_read_games(const char *file, int (*take)(void*, const Game*, int), void *to, bool *complete)
{
	int (*load)(Game*, GameText*) = NULL;
	FILE *f;
	char ext[8];
	int l, n_games = 0;
	bool ok = true, is_wthor, is_edx;
	size_t rest;

	*complete = false;
	l = strlen(file);
	if (l < 4) { warn("Unknown game format extension: %s\n", file); return 0; }
	strcpy(ext, file + l - 4); string_to_lowercase(ext);
	is_wthor = strcmp(ext, ".wtb") == 0;
	is_edx = strcmp(ext, ".edx") == 0;
	if (strcmp(ext, ".txt") == 0) load = game_import_text_from;
	else if (strcmp(ext, ".ggf") == 0) load = game_import_ggf_from;
	else if (strcmp(ext, ".sgf") == 0) load = game_import_sgf_from;
	else if (strcmp(ext, ".pgn") == 0) load = game_import_pgn_from;
	else if (!is_wthor && !is_edx) {
		warn("Unknown game format extension: %s\n", ext);
		return 0;
	}

	f = fopen(file, "rb"); // (see text_read)
	if (f == NULL) {
		warn("Cannot open file %s\n", file);
		return 0;
	}

	info("[loading games...");
	if (is_wthor) {
		WthorHeader header;

		if (!wthor_header_read(&header, f)) ok = false;
		n_games = base_read_records(f, sizeof (WthorGame), base_wthor_from, take, to, &ok, &rest);
		// a wthor file holds the count of its games in its header: fewer games is a truncated file
		if (ok && n_games < header.n_games) ok = false;
	} else if (is_edx) {
		n_games = base_read_records(f, sizeof (Game), base_edx_from, take, to, &ok, &rest);
		// a binary file ends after its last game: a truncated or damaged game stops before (up to v4.5.5-nikque.15
		// the games read until then were taken for the whole file)
		if (rest) ok = false;
	} else n_games = base_read_text(f, load, take, to, &ok);
	info("done (%d games loaded)]\n", n_games);
	if (!ok) warn("%s could not be read completely (%d games loaded)\n", file, n_games);

	fclose(f);
	*complete = ok;

	return n_games;
}

/** @brief Take games into a base (see base_read_games). */
static int base_take_games(void *to, const Game *game, const int n)
{
	return base_append_games((Base*) to, game, n);
}

/**
 * @brief Load a game database, telling whether the whole file was read.
 *
 * @param base Game base (the games are added to it).
 * @param file Game filename.
 * @param complete Set to true if the file was opened and read to its end, without any error.
 * @return true if the base holds games.
 */
static bool base_load_checked(Base *base, const char *file, bool *complete)
{
	base_read_games(file, base_take_games, base, complete);
	return base->n_games > 0;
}

/**
 * @brief Load a game database.
 *
 * @param base Game base.
 * @param file Game filename.
 * @return true if the base holds games, and the file was read to its end without any error.
 */
bool base_load(Base *base, const char *file)
{
	bool complete;
	return base_load_checked(base, file, &complete) && complete;
}

static int base_writer_add_games(BaseWriter*, const Game*, const int);

/**
 * @brief Save a game database.
 *
 * The games are added to the games the file already holds.
 *
 * @param base Game base.
 * @param file Game filename.
 * @return true if the games were written (false: the file could not be read completely, or written).
 */
static BaseWriter* base_writer_start(const char*, bool);

/**
 * @brief Create a temporary file that nobody else is writing.
 *
 * A file of that name left by a program that was stopped is removed; one that is still being written is not: Windows does
 * not remove an open file, and elsewhere the writer holds a lock. A file written within the last minute is left alone too:
 * its writer may just have closed it, to put it in the place of the games.
 *
 * @return the file, or NULL.
 */
static FILE* base_temporary_create(const char *name)
{
	FILE *f = fopen(name, "wbx");
	struct stat b;
	const bool stale = f == NULL && errno == EEXIST && stat(name, &b) == 0 && difftime(time(NULL), b.st_mtime) > 60;
#ifdef _WIN32
	if (stale && remove(name) == 0) f = fopen(name, "wbx");
#else
	struct stat a;
	if (stale) {
		FILE *old = fopen(name, "rb+");
		if (old != NULL) {
			if ((flock(fileno(old), LOCK_EX | LOCK_NB) == 0 || errno != EWOULDBLOCK) && remove(name) == 0) f = fopen(name, "wbx");
			fclose(old);
		}
	}
	// (locked, where files can be locked, and still the file of that name: another program may have removed it before the lock)
	if (f != NULL && ((flock(fileno(f), LOCK_EX | LOCK_NB) != 0 && errno == EWOULDBLOCK) || fstat(fileno(f), &a) != 0 || stat(name, &b) != 0
		|| a.st_dev != b.st_dev || a.st_ino != b.st_ino)) {
		fclose(f);
		f = NULL;
	}
#endif
	return f;
}

static bool base_write_games(const Base *base, const char *file, const bool append)
{
	// the games of the file, then the new ones, to another file that replaces it once they are all written
	// (up to v4.5.5-nikque.32 the file was written in place: a write that failed lost the games that it held)
	BaseWriter *w = base_writer_start(file, append);

	if (w == NULL) return false;
	if (base_writer_add_games(w, base->game, base->n_games) != base->n_games) {
		warn("Cannot save the games to %s: it was not replaced\n", file);
		base_writer_abort(w);
		return false;
	}
	return base_writer_close(w);
}

bool base_save(const Base *base, const char *file)
{
	return base_write_games(base, file, true);
}

/**
 * @brief Add the games of a file to another file (base convert, base append, base unique).
 *
 * Nothing is written if the input cannot be read to its end, or if the two names are of the same file (its
 * games would be there twice).
 *
 * @param from Input game file.
 * @param to Output game file (its games are kept).
 * @param unique Only once each game of the input (base unique).
 * @return true if the games were written.
 */
bool base_add_file(const char *from, const char *to, const bool unique)
{
	Base base;
	bool complete, ok = false;

	if (*to == '\0') {
		warn("The name of the output file is missing\n");
		return false;
	}
	if (file_same(from, to)) {
		warn("%s and %s are the same file: its games would be there twice; nothing is written\n", from, to);
		return false;
	}
	base_init(&base);
	base_load_checked(&base, from, &complete);
	if (!complete) {
		warn("Cannot read all the games of %s: nothing is written to %s\n", from, to);
	} else {
		if (unique) base_unique(&base);
		ok = base_save(&base, to);
	}
	base_free(&base);
	return ok;
}

/*
 * A game file written game by game.
 *
 * The games of the file are kept: they are copied to another file, read to their end, and the new games are
 * written after them; the file is only replaced when everything is written (a file that cannot be read to its
 * end, or a write that fails, leaves it as it was). The games are not held in memory.
 */
struct BaseWriter {
	FILE *f;
	enum { BASE_WRITER_TEXT, BASE_WRITER_EDX, BASE_WRITER_WTHOR } form;
	char* (*put)(const Game*, char*); /**< writes a game as a text */
	WthorBase wthor;                  /**< players, and the header */
	long long n_games;                /**< games of the file */
	Game *kept;                       /**< the games given one by one (base_writer_add), written together */
	int n_kept;
	Game *writing;                    /**< the ones that a thread is writing (see base_writer_flush) */
	int n_writing;
	Thread thread;
	bool running;
	bool ok;
	char file[FILENAME_MAX + 1];
	char tmp_file[FILENAME_MAX + 1];
	FILE *players;
	char players_file[FILENAME_MAX + 16];
	char tmp_players[FILENAME_MAX + 32];
};

enum { WRITER_KEPT = 16384, WRITER_PIECE = 256, WRITER_ROOM = WRITER_PIECE * 640 };

/** Games written to the memory by a thread */
typedef struct BasePiece {
	char *text;
	size_t n, size;
} BasePiece;

/** What the threads that write games to the memory share. */
typedef struct BaseWriting {
	const BaseWriter *w;
	const Game *game;
	int n;
	BasePiece *piece;
	WthorGame *thor;
	RaisedFlag failed;
} BaseWriting;

static void base_writing_text(void *v, const int i)
{
	BaseWriting *b = (BaseWriting*) v;
	BasePiece *const p = b->piece + i;
	int k;

	p->n = 0;
	for (k = i * WRITER_PIECE; k < MIN(b->n, (i + 1) * WRITER_PIECE); ++k) {
		char *text;
		if (p->size - p->n < 2 * GAME_TEXT_MAX) {
			const size_t size = MAX(2 * p->size, (size_t) WRITER_ROOM);
			text = (char*) realloc(p->text, size);
			if (text == NULL) { flag_set(&b->failed); return; }
			p->text = text;
			p->size = size;
		}
		text = p->text + p->n;
		p->n += text_set_ends(text, b->w->put(b->game + k, text) - text);
	}
}

static void base_writing_wthor(void *v, const int i)
{
	BaseWriting *b = (BaseWriting*) v;
	int k;
	for (k = i * WRITER_PIECE; k < MIN(b->n, (i + 1) * WRITER_PIECE); ++k) game_to_wthor(b->game + k, b->thor + k);
}

/**
 * @brief Write games to a file being written.
 *
 * The threads write the games to the memory, and the calling one writes them to the file in their order.
 *
 * @param w File being written.
 * @param game Games.
 * @param n Number of games.
 * @return the number of games written: fewer than n if they cannot be (the file will be left as it was).
 */
static int base_writer_add_games(BaseWriter *w, const Game *game, const int n)
{
	const int n_pieces = MIN(options.n_task > 1 ? MIN(4 * options.n_task, 256) : 1, (n + WRITER_PIECE - 1) / WRITER_PIECE);
	const long long room = INT_MAX - w->n_games;
	BaseWriting b;
	int done = 0, i, k;

	if (!w->ok || n <= 0) return 0;
	b.w = w;
	b.piece = (BasePiece*) calloc(MAX(n_pieces, 1), sizeof *b.piece);
	b.failed.set = 0;
	if (b.piece == NULL) w->ok = false;
	while (w->ok && done < n) {
		const int count = (int) MIN((long long) MIN(n - done, n_pieces * WRITER_PIECE), room - done);
		const int n_used = (count + WRITER_PIECE - 1) / WRITER_PIECE;

		if (count <= 0) {
			warn("%s cannot hold more than %d games\n", w->file, INT_MAX);
			w->ok = false;
			break;
		}
		b.game = game + done;
		b.n = count;
		if (w->form == BASE_WRITER_EDX) {
			fwrite(b.game, sizeof (Game), count, w->f);
		} else if (w->form == BASE_WRITER_TEXT) {
			run_each(n_used, options.n_task, base_writing_text, &b);
			if (flag_is_set(&b.failed)) { errno = ENOMEM; w->ok = false; }
			for (i = 0; w->ok && i < n_used; ++i) if (fwrite(b.piece[i].text, 1, b.piece[i].n, w->f) != b.piece[i].n) w->ok = false;
		} else {
			b.thor = (WthorGame*) malloc(count * sizeof *b.thor);
			if (b.thor == NULL) w->ok = false;
			else run_each(n_used, options.n_task, base_writing_wthor, &b);
			for (k = 0; w->ok && k < count; ++k) {
				const int black = wthor_player_get(&w->wthor, b.game[k].name[BLACK]);
				const int white = wthor_player_get(&w->wthor, b.game[k].name[WHITE]);
				if (black < 0 || white < 0) { w->ok = false; break; }
				b.thor[k].black = black;
				b.thor[k].white = white;
				if (w->wthor.n_players > USHRT_MAX) { // (a game holds the index of a player in 16 bits)
					warn("%s cannot hold more than %d players\n", w->file, USHRT_MAX);
					w->ok = false;
				}
			}
			if (!w->ok) {
				free(b.thor);
				break;
			}
			if (fwrite(b.thor, sizeof *b.thor, count, w->f) != (size_t) count) w->ok = false;
			free(b.thor);
		}
		if (ferror(w->f)) w->ok = false;
		if (!w->ok) warn("Error while writing %s\n", w->tmp_file);
		else {
			w->n_games += count;
			done += count;
		}
	}
	if (b.piece) for (i = 0; i < n_pieces; ++i) free(b.piece[i].text);
	free(b.piece);
	return done;
}

static bool base_writer_flush(BaseWriter*, const bool);

/**
 * @brief Write a game to a file being written (with some others: a game that cannot be written may be told by a later call, or by base_writer_close).
 *
 * @param w File being written.
 * @param game Game.
 * @return false if it cannot be written (the file will be left as it was).
 */
bool base_writer_add(BaseWriter *w, const Game *game)
{
	if (w->kept == NULL) {
		if (!w->ok) return false;
		if ((w->kept = (Game*) malloc(WRITER_KEPT * sizeof *w->kept)) == NULL) return base_writer_add_games(w, game, 1) == 1;
	}
	w->kept[w->n_kept++] = *game;
	return w->n_kept < WRITER_KEPT || base_writer_flush(w, true);
}

/** @brief The thread that writes the games kept by base_writer_add. */
static void* base_writer_run(void *v)
{
	BaseWriter *w = (BaseWriter*) v;

	base_writer_add_games(w, w->writing, w->n_writing);
	return NULL;
}

/**
 * @brief Write the games kept by base_writer_add, after the ones that are being written.
 *
 * @param w File being written.
 * @param more Other games follow: with several threads (n-tasks), another one writes these ones, while the caller looks for the next ones.
 * @return false if the games given before cannot be written.
 */
static bool base_writer_flush(BaseWriter *w, const bool more)
{
	const int n = w->n_kept;

	if (w->running) {
		thread_join(w->thread);
		w->running = false;
	}
	w->n_kept = 0;
	if (!w->ok || n == 0) return w->ok;
	if (more && options.n_task > 1) {
		if (w->writing == NULL) w->writing = (Game*) malloc(WRITER_KEPT * sizeof *w->writing);
		if (w->writing) {
			Game *game = w->kept;
			w->kept = w->writing;
			w->writing = game;
			w->n_writing = n;
			w->running = thread_create(&w->thread, base_writer_run, w);
			if (w->running) return true;
			w->writing = w->kept;
			w->kept = game;
		}
	}
	return base_writer_add_games(w, w->kept, n) == n;
}

/** @brief Take games of the file into the file being written (see base_read_games). */
static int base_writer_take(void *to, const Game *game, const int n)
{
	return base_writer_add_games((BaseWriter*) to, game, n);
}

/**
 * @brief Copy the games of a wthor file as they are (with their players, tournament and scores).
 *
 * @param w File being written.
 * @param f The file.
 * @return false if it cannot be read to the end of its games.
 */
static bool base_writer_copy_wthor(BaseWriter *w, FILE *f)
{
	WthorHeader header;
	WthorGame thor;
	int i;

	if (!wthor_header_read(&header, f) || header.board_size != 8 || header.n_games < 0) return false;
	for (i = 0; i < header.n_games; ++i) {
		if (fread(&thor, sizeof thor, 1, f) != 1) return false;
		if (fwrite(&thor, sizeof thor, 1, w->f) != 1) return false;
	}
	w->n_games = header.n_games;
	// the year of the games and the depth of their theoric scores of the file are kept (see base_writer_close)
	w->wthor.header.game_year = header.game_year;
	w->wthor.header.depth = header.depth;
	return true;
}

/**
 * @brief Release a file being written, without replacing the file.
 *
 * @param w File being written (released).
 */
void base_writer_abort(BaseWriter *w)
{
	if (w == NULL) return;
	if (w->running) thread_join(w->thread);
	if (w->f) {
		fclose(w->f);
		remove(w->tmp_file);
	}
	if (w->players) {
		fclose(w->players);
		remove(w->tmp_players);
	}
	wthor_free(&w->wthor);
	free(w->kept);
	free(w->writing);
	free(w);
}

/**
 * @brief Start to write games to a file, after the games it holds.
 *
 * @param file Game filename (txt, ggf, sgf, pgn, wtb, edx).
 * @return the file being written, or NULL (said; the file is left as it is).
 */
BaseWriter* base_writer_open(const char *file)
{
	return base_writer_start(file, true);
}

static BaseWriter* base_writer_start(const char *file, const bool append)
{
	const size_t l = strlen(file);
	BaseWriter *w;
	FILE *old;
	char ext[8];
	bool is_wthor = false, complete = true;

	if (l < 4) { warn("Unknown game format extension: %s\n", file); return NULL; }
	if (l + 16 > FILENAME_MAX) { warn("The file name is too long: %s\n", file); return NULL; }
	w = (BaseWriter*) calloc(1, sizeof *w);
	if (w == NULL) { warn("Cannot allocate the memory to write %s\n", file); return NULL; }
	wthor_init(&w->wthor);
	strcpy(w->file, file);
	sprintf(w->tmp_file, "%s.writing", file);
	strcpy(ext, file + l - 4); string_to_lowercase(ext);
	if (strcmp(ext, ".txt") == 0) w->put = game_put_text;
	else if (strcmp(ext, ".ggf") == 0) w->put = game_put_ggf;
	else if (strcmp(ext, ".sgf") == 0) w->put = game_put_sgf;
	else if (strcmp(ext, ".pgn") == 0) w->put = game_put_pgn;
	else if (strcmp(ext, ".edx") == 0) w->form = BASE_WRITER_EDX;
	else if (strcmp(ext, ".wtb") == 0) { w->form = BASE_WRITER_WTHOR; is_wthor = true; }
	else {
		warn("Unknown game format extension: %s\n", ext);
		base_writer_abort(w);
		return NULL;
	}
	// created before the games that are there are read: nobody else writes to the same file until it is replaced
	w->f = base_temporary_create(w->tmp_file);
	if (!w->f) {
		warn("Cannot open file %s\n", w->tmp_file);
		base_writer_abort(w);
		return NULL;
	}
	if (is_wthor) {
		if (!wthor_companion_path(file, "WTHOR.JOU", w->players_file, sizeof w->players_file)) {
			base_writer_abort(w);
			return NULL;
		}
		sprintf(w->tmp_players, "%s.writing", w->players_file);
		w->players = base_temporary_create(w->tmp_players);
		if (w->players) wthor_players_load(&w->wthor, w->players_file, file);
		if (!w->players || w->wthor.n_players <= 0 || w->wthor.player == NULL) {
			warn("Cannot read the players of %s: it was not replaced\n", file);
			base_writer_abort(w);
			return NULL;
		}
	}
	w->ok = true;
	if (is_wthor) { // (written again at the end, with the count of the games)
		wthor_header_set(&w->wthor.header, 0, 0, 0);
		w->ok = wthor_header_write(&w->wthor.header, w->f);
	}

	if (!append) return w;
	// the games of the file are kept: it must be read completely
	if ((old = fopen(file, "rb")) != NULL) {
		if (is_wthor) complete = base_writer_copy_wthor(w, old);
		fclose(old);
		if (!is_wthor) base_read_games(file, base_writer_take, w, &complete);
		if (!complete) {
			warn("Cannot read all the games of %s: it was not replaced\n", file);
			base_writer_abort(w);
			return NULL;
		}
	} else if (errno != ENOENT) { // (a file that is there, and cannot be read: it is not replaced)
		warn("Cannot open file %s: it was not replaced\n", file);
		base_writer_abort(w);
		return NULL;
	}
	return w;
}

/**
 * @brief End a file being written: it replaces the file.
 *
 * @param w File being written (released).
 * @return true if the file was replaced; else it is left as it was.
 */
bool base_writer_close(BaseWriter *w)
{
	bool ok = base_writer_flush(w, false) && w->ok;

	if (ok && w->form == BASE_WRITER_WTHOR) {
		wthor_header_set_kept(&w->wthor.header, (unsigned int) w->n_games); // (the year and depth of the file, if any)
		if (fseek(w->f, 0, SEEK_SET) != 0 || !wthor_header_write(&w->wthor.header, w->f)) ok = false;
	}
	if (ferror(w->f)) ok = false;
	if (fclose(w->f) != 0) ok = false;
	w->f = NULL;
	if (ok && w->players) {
		ok = wthor_players_save(&w->wthor, w->tmp_players, w->players);
		w->players = NULL;
		if (ok) ok = file_replace(w->tmp_players, w->players_file);
		if (!ok) remove(w->tmp_players);
	}
	if (ok && !file_replace(w->tmp_file, w->file)) ok = false;
	if (!ok) {
		warn("Cannot save the games to %s: it was not replaced\n", w->file);
		remove(w->tmp_file);
	}
	base_writer_abort(w);
	return ok;
}

/**
 * @brief Tell, before a long computation, whether base_replace() can write the games back.
 *
 * The games of a .wtb file hold the numbers of the players of WTHOR.JOU, next to it: without it they cannot be saved.
 *
 * @param file Game filename.
 * @return true if nothing is missing (false: said).
 */
bool base_can_replace(const char *file)
{
	char path[FILENAME_MAX];
	const int l = (int) strlen(file);
	FILE *f;

	if (l < 4 || !strcmp(file + l - 4, ".wtb") == 0) return true;
	if (!wthor_companion_path(file, "WTHOR.JOU", path, sizeof path)) return false;
	if ((f = fopen(path, "rb")) == NULL) {
		warn("Cannot open Wthor players' file %s: the games of %s could not be saved\n", path, file);
		return false;
	}
	fclose(f);
	return true;
}

/**
 * @brief Replace a game database by the games of a base (base correct, base complete).
 *
 * The games are saved to another file first: the file is only replaced once they are written.
 * Up to v4.5.5-nikque.15 the file was removed before the games were saved.
 *
 * @param base Game base.
 * @param file Game filename.
 * @return true if the file was replaced.
 */
bool base_replace(const Base *base, const char *file)
{
	return base_write_games(base, file, false);
}

/**
 * @brief Open the file of the problems of a game database (base_to_problem, base_to_FEN).
 *
 * @param n_empties Number of empties of the problems.
 * @param problem Problems filename.
 * @return the file; NULL (with a warning) if the number of empties is out of range or if the file cannot be opened.
 */
static FILE* base_problem_open(const int n_empties, const char *problem, char **tmp)
{
	FILE *f;

	if (n_empties < 0 || n_empties > 60) { // (a game holds 60 moves)
		warn("%s: %d empties is out of range\n", problem, n_empties);
		return NULL;
	}
	f = book_text_create(problem, tmp, "wx");
	if (f == NULL) warn("Cannot open file %s\n", problem); // (up to v4.5.5-nikque.15 a file that could not be opened stopped Edax)
	return f;
}

enum { POSITIONS_PIECE = 1024, POSITIONS_PARTS = 128, POSITIONS_LINE = 128 };

/** What the threads that write the positions of games to the memory share. */
typedef struct BasePositions {
	const Base *base;
	int first;                 /**< first game */
	int n_empties;
	char* (*write)(const Board*, const int, char*);
	char *text;
	int size[POSITIONS_PARTS]; /**< characters of each piece */
} BasePositions;

static void base_positions_run(void *v, const int p)
{
	BasePositions *b = (BasePositions*) v;
	char *const start = b->text + (size_t) p * POSITIONS_PIECE * POSITIONS_LINE, *s = start;
	int i, player;
	Board board;

	for (i = b->first + p * POSITIONS_PIECE; i < MIN(b->base->n_games, b->first + (p + 1) * POSITIONS_PIECE); ++i) {
		if (!game_get_board_at_empties(b->base->game + i, b->n_empties, &board, &player)) continue;
		b->write(&board, player, s);
		s += strlen(s);
		*s++ = '\n';
	}
	b->size[p] = (int) (s - start);
}

/**
 * @brief Write a position of each game, a line each: write(board, player, room) makes the line (the threads make them, the calling one
 * writes them in their order).
 */
static void base_write_positions(const Base *base, const int n_empties, const char *problem, char* (*write)(const Board*, const int, char*))
{
	int n_pieces = options.n_task > 1 ? MIN(4 * options.n_task, POSITIONS_PARTS) : 1;
	BasePositions b;
	int i, n, p, player;
	char *tmp;
	bool ok = true;
	FILE *f = base_problem_open(n_empties, problem, &tmp);

	if (f == NULL) return;
	b.base = base;
	b.n_empties = n_empties;
	b.write = write;
	for (b.text = NULL; n_pieces > 0; n_pieces >>= 1) {
		b.text = (char*) malloc((size_t) n_pieces * POSITIONS_PIECE * POSITIONS_LINE);
		if (b.text != NULL) break;
	}
	if (b.text != NULL) {
		for (b.first = 0; ok && b.first < base->n_games; b.first += n_pieces * POSITIONS_PIECE) {
			n = MIN(n_pieces, (base->n_games - b.first + POSITIONS_PIECE - 1) / POSITIONS_PIECE);
			run_each(n, options.n_task, base_positions_run, &b);
			for (p = 0; ok && p < n; ++p) if (b.size[p]) {
				const size_t size = b.size[p];
				ok = fwrite(b.text + (size_t) p * POSITIONS_PIECE * POSITIONS_LINE, 1, size, f) == size;
			}
		}
		free(b.text);
	} else { // not enough memory for a buffer: write one position at a time
		char line[POSITIONS_LINE];
		Board board;
		for (i = 0; i < base->n_games; ++i) {
			if (!game_get_board_at_empties(base->game + i, n_empties, &board, &player)) continue;
			write(&board, player, line);
			if (fputs(line, f) == EOF || fputc('\n', f) == EOF) { ok = false; break; }
		}
	}
	if (!book_text_commit(f, tmp, problem, ok)) warn("Cannot save the positions to %s: it was not replaced\n", problem);
}

/**
 * @brief Convert a game database to a set of problems.
 *
 * @param base Game base.
 * @param n_empties Number of empties.
 * @param problem Problems filename.
 */
void base_to_problem(Base *base, const int n_empties, const char *problem)
{
	base_write_positions(base, n_empties, problem, board_to_string);
}

/**
 * @brief Convert a game database to a set of problems.
 *
 * @param base Game base.
 * @param n_empties Number of empties.
 * @param problem Problems filename.
 */
void base_to_FEN(Base *base, const int n_empties, const char *problem)
{
	base_write_positions(base, n_empties, problem, board_to_FEN);
}

/**
 * @brief Base analysis.
 *
 * @param base Game base.
 * @param search Search engine.
 * @param n_empties Number of empties.
 * @param apply_correction Correct bad moves from the games.
 */
void base_analyze(Base *base, Search *search, const int n_empties, const bool apply_correction)
{
	int i;
	int n_error;

	for (i = 0; i < base->n_games; ++i) {
		if (game_score(base->game + i) == 0) continue;
		game_export_text(base->game + i, stdout);
		n_error = game_analyze(base->game + i, search, n_empties, apply_correction);
		if (n_error) {
			printf("Game #%d contains %d errors", i, n_error);
			if (apply_correction) {
				if (game_analyze(base->game + i, search, n_empties, false)) printf("... correction failed! ***BUG DETECTED!***\n");
				else printf("... corrected!\n");
			} else putchar('\n');
		}
		printf("%d/%d %.1f %% done.\r", i + 1, base->n_games, 100.0 * (i + 1) / base->n_games); fflush(stdout);
	}
}

/*
 * base complete: several games completed at the same time.
 *
 * A thread completes a copy of a game. The games are put back, and their searches reported to the observer of
 * the main search, in the order of the file, whatever the order they end in. A timed save (book-save-interval,
 * to <file>.completing.<ext>) is done between two games put back: it holds no game being completed. When no
 * game is left to start, the threads that end are given to the searches that still run, as for the planned
 * searches of the book (not with book-reproducible).
 */

#define COMPLETE_SLOTS 4   /**< games completed ahead of the next one to put back, for each thread */

/** a game completed ahead of its turn */
typedef struct CompleteSlot {
	Game game;
	Result *report;            /**< results to report */
	int n_report, report_size;
	int n;                     /**< searches done */
	int index;                 /**< game; -1: free */
	bool ready;
} CompleteSlot;

struct CompleteWorker;

/** state shared by the threads of base complete */
typedef struct CompleteShared {
	Base *base;
	Search *main_search;       /**< its observer gets the results */
	const char *save_file;     /**< file of the timed saves (NULL: none) */
	unsigned long long t;      /**< time of the last save */
	Lock lock;
	Condition cond;            /**< a slot is free */
	CompleteSlot *slot;
	int n_slot;
	int next, applied, n_completed;
	struct CompleteWorker *worker;
	int n_worker, n_threads;
} CompleteShared;

/** a thread of base complete */
typedef struct CompleteWorker {
	CompleteShared *shared;
	Search *search;
	CompleteSlot *current;
	int n_tasks;               /**< threads of its search */
	int want;                  /**< threads that its search should have */
	int run_tasks;             /**< threads of the search that runs (0: none) */
	bool busy;
} CompleteWorker;

/** @brief Give the threads of the workers without a game to the searches that still run (lock held). */
static void complete_share_threads(CompleteShared *s)
{
	int i, n_busy = 0, n;

	if (options.book_reproducible) return; // (one-thread searches)
	for (i = 0; i < s->n_worker; ++i) if (s->worker[i].busy) ++n_busy;
	if (n_busy == 0) return;
	n = MIN(s->n_threads / n_busy, MAX_THREADS - 1);
	for (i = 0; i < s->n_worker; ++i) {
		CompleteWorker *w = s->worker + i;

		if (w->busy && n >= 2 * w->want) w->want = n;
		if (w->busy && w->run_tasks > 0 && w->run_tasks < w->want) search_stop_all(w->search, STOP_ON_DEMAND);
	}
}

/** @brief A search of a game being completed (see game_complete_with). */
static void complete_run(void *v, Search *search, const Board *board, const int player)
{
	CompleteWorker *w = (CompleteWorker*) v;
	CompleteShared *s = w->shared;
	int n;

	for (;;) {
		for (;;) {
			lock(&s->lock);
			n = w->want;
			if (n == w->n_tasks) w->run_tasks = n; // (a stop is only asked while run_tasks is set)
			unlock(&s->lock);
			if (n == w->n_tasks) break;
			search_set_task_number(search, n);
			w->n_tasks = n;
		}
		search_set_board(search, board, player);
		search_set_level(search, options.level, search->eval.n_empties);
		search_run(search);
		lock(&s->lock);
		w->run_tasks = 0;
		n = w->want;
		unlock(&s->lock);
		if (search_get_state(search) != STOP_ON_DEMAND || n <= w->n_tasks) break; // the search ended by itself
		search->options.keep_date = true; // searched again with more threads, and what the hash tables kept
	}
	search->options.keep_date = false;
}

/** @brief Keep a result to report (see game_complete_with). */
static void complete_report(void *v, const Result *result)
{
	CompleteSlot *e = ((CompleteWorker*) v)->current;

	if (e->n_report == e->report_size) {
		const int size = e->report_size * 2 + 8;
		Result *report = (Result*) realloc((void*) e->report, size * sizeof *report);

		if (report == NULL) return; // (no memory: this result is not shown)
		e->report = report;
		e->report_size = size;
	}
	memcpy((void*) (e->report + e->n_report++), (const void*) result, sizeof *result);
}

/** @brief Save the games completed so far, when the interval of the timed saves is over. */
static void complete_save_timed(const Base *base, const char *save_file, unsigned long long *t)
{
	bool due;

	if (save_file == NULL) return;
	due = options.book_save_interval > 0 && real_clock() - (long long) *t >= (long long) options.book_save_interval * 60000LL;
#ifdef BOOK_TEST_COUNTS
	if (book_test_save_ms >= 0) due = real_clock() - (long long) *t >= book_test_save_ms;
#endif
	if (!due) return;
	base_replace(base, save_file);
#ifdef BOOK_TEST_COUNTS
	if (book_test_saved) book_test_saved(save_file);
#endif
	*t = real_clock();
}

/** @brief Put back the games that are ready, in their order (lock held). */
static void complete_apply_ready(CompleteShared *s)
{
	bool moved = false;
	int i;

	for (;;) {
		CompleteSlot *e = s->slot + s->applied % s->n_slot;

		if (e->index != s->applied || !e->ready) break;
		s->base->game[s->applied] = e->game;
		for (i = 0; i < e->n_report; ++i) {
			putchar('\n');
			s->main_search->observer(e->report + i);
		}
		if (e->n > 0) ++s->n_completed;
		if (e->n > 0 || (s->applied % 1000) == 0) {
			printf("%d/%d games completed (%.1f %% done).\r", s->n_completed, s->applied + 1, 100.0 * (s->applied + 1) / s->base->n_games);
			fflush(stdout);
		}
		e->index = -1;
		e->n_report = 0;
		++s->applied;
		moved = true;
		complete_save_timed(s->base, s->save_file, &s->t);
	}
	if (moved) condition_broadcast(&s->cond);
}

/** @brief A thread of base complete. */
static void* complete_worker_run(void *v)
{
	CompleteWorker *w = (CompleteWorker*) v;
	CompleteShared *s = w->shared;

	lock(&s->lock);
	for (;;) {
		CompleteSlot *e;

		while (s->next < s->base->n_games && s->next - s->applied >= s->n_slot)
			condition_wait(&s->cond, &s->lock);
		if (s->next >= s->base->n_games) {
			w->busy = false;
			complete_share_threads(s);
			break;
		}
		e = s->slot + s->next % s->n_slot;
		e->index = s->next++;
		e->ready = false;
		e->game = s->base->game[e->index];
		w->current = e;
		w->busy = true;
		if (s->next >= s->base->n_games) {
			complete_share_threads(s);
			condition_broadcast(&s->cond); // (the threads that wait for a slot have nothing left to start)
		}
		unlock(&s->lock);

		e->n = game_complete_with(&e->game, w->search, complete_run, complete_report, w);

		lock(&s->lock);
		w->busy = false;
		e->ready = true;
		complete_apply_ready(s);
	}
	unlock(&s->lock);
	return NULL;
}

/**
 * @brief Complete the games of a base at the same time.
 *
 * @return false if it was not done (one game at a time, or no memory): nothing was changed.
 */
static bool base_complete_parallel(Base *base, Search *search, const char *save_file)
{
	CompleteShared shared;
	CompleteWorker w[MAX_THREADS];
	Search **pool;
	const int n = MIN(MIN(book_store_task_count(), base->n_games), MAX_THREADS - 1);
	int i, n_tasks;

	if (n < 1 || (n == 1 && !options.book_reproducible)) return false; // (one game after the other, with the main search)
	n_tasks = options.book_reproducible ? 1 : MAX(1, MIN(book_store_thread_count() / n, MAX_THREADS - 1));
	pool = book_game_searches(n, n_tasks);
	if (pool == NULL) return false;
	shared.n_slot = COMPLETE_SLOTS * n;
	shared.slot = (CompleteSlot*) calloc(shared.n_slot, sizeof *shared.slot);
	if (shared.slot == NULL) return false;
	for (i = 0; i < shared.n_slot; ++i) shared.slot[i].index = -1;
	shared.base = base;
	shared.main_search = search;
	shared.save_file = save_file;
	shared.t = real_clock();
	shared.next = shared.applied = shared.n_completed = 0;
	shared.worker = w;
	shared.n_worker = n;
	shared.n_threads = book_store_thread_count();
	lock_init(&shared.lock);
	condition_init(&shared.cond);
	for (i = 0; i < n; ++i) {
		w[i].shared = &shared;
		w[i].search = pool[i];
		w[i].current = NULL;
		w[i].n_tasks = search_count_tasks(pool[i]);
		w[i].want = n_tasks;
		w[i].run_tasks = 0;
		w[i].busy = false;
		pool[i]->options.verbosity = 0;
		pool[i]->options.time = search->options.time;
		pool[i]->options.time_per_move = search->options.time_per_move;
	}
	thread_run_workers(complete_worker_run, w, sizeof *w, n, false, false);
	for (i = 0; i < n; ++i) { // back to the state of the pool
		if (w[i].n_tasks != 1) search_set_task_number(pool[i], 1);
		pool[i]->options.keep_date = false;
		pool[i]->options.time = TIME_MAX;
		pool[i]->options.time_per_move = true;
	}
	for (i = 0; i < shared.n_slot; ++i) free((void*) shared.slot[i].report);
	free(shared.slot);
	condition_free(&shared.cond);
	lock_free(&shared.lock);
	printf("%d/%d games completed (all done).          \n", shared.n_completed, base->n_games);
	return true;
}

/**
 * @brief Complete the games of a base.
 *
 * @param base Game base.
 * @param search Search engine (its observer gets the results).
 * @param save_file File of the timed saves (NULL: none).
 */
static void base_complete_saving(Base *base, Search *search, const char *save_file)
{
	unsigned long long t = real_clock();
	int i, n;
	int completed;

	if (!base_complete_parallel(base, search, save_file)) { // one game after the other
		for (i = n = 0; i < base->n_games; ++i) {
			completed = 0;
			if (game_complete(base->game + i, search) > 0) completed = 1;
			n += completed;
			if (completed || (i % 1000) == 0) {
				printf("%d/%d games completed (%.1f %% done).\r", n, i + 1, 100.0 * (i + 1) / base->n_games); fflush(stdout);
			}
			complete_save_timed(base, save_file, &t);
		}
		printf("%d/%d games completed (all done).          \n", n, base->n_games);
	}
	book_store_release(); // (the searches of the games: up to 57 MB each)
}

/**
 * @brief Base completion.
 *
 * Terminate the games in the database.
 *
 * @param base Game base.
 * @param search Search engine.
 */
void base_complete(Base *base, Search *search)
{
	base_complete_saving(base, search, NULL);
}

/**
 * @brief Complete the games of a file (base complete).
 *
 * The file is replaced once all its games are completed. While they are, they are saved by book-save-interval
 * to <file>.completing.<ext> (removed at the end): base complete on a copy of that file goes on from there.
 *
 * @param file Game filename.
 * @param search Search engine.
 * @return true if the file was replaced.
 */
bool base_complete_file(const char *file, Search *search)
{
	const size_t l = strlen(file);
	char save_file[FILENAME_MAX + 1];
	bool ok = false, can_save;
	Base base;
	FILE *f;

	base_init(&base);
	if (base_can_replace(file) && base_load(&base, file)) { // a file which was not loaded (or not completely) is kept as it is
		can_save = (l >= 4 && l + 32 <= FILENAME_MAX); // (room for the names of the files being written)
		if (can_save) sprintf(save_file, "%s.completing%s", file, file + l - 4);
		base_complete_saving(&base, search, can_save ? save_file : NULL);
		ok = base_replace(&base, file); // (the file is replaced once the games are saved to another file)
		if (ok && can_save && (f = fopen(save_file, "rb")) != NULL) {
			fclose(f);
			remove(save_file);
		}
		fflush(stdout);
	}
	base_free(&base);
	return ok;
}

/** What the threads that put the positions of games in a set share. */
typedef struct BaseAdd {
	const Base *base;
	KeySet *set;
	volatile int next;
} BaseAdd;

enum { ADD_PIECE = 256 };

static void base_add_run(void *v, const int t)
{
	BaseAdd *a = (BaseAdd*) v;
	KeySetBuffer *b = (KeySetBuffer*) malloc(sizeof *b);
	const Game *game;
	int first, j;

	(void) t;
	if (b == NULL || !key_set_buffer_open(b, a->set)) { flag_set(&a->set->failed); free(b); return; }
	while (!flag_is_set(&a->set->failed) && (first = atomic_add_int(&a->next, ADD_PIECE)) < a->base->n_games) {
		for (game = a->base->game + first; game < a->base->game + MIN(first + ADD_PIECE, a->base->n_games); ++game) {
			Board board = game->initial_board;
			for (j = 0; j < 60 && game->move[j] != NOMOVE; ++j) {
				if (!game_update_board(&board, game->move[j])) break; // BAD MOVE -> end of game
				position_set_add(b, &board);
			}
		}
	}
	key_set_buffer_close(b);
	free(b);
}

/** @brief Put the positions of the games (after each move) in a set. @return false if the memory cannot be allocated. */
static bool base_add_positions(const Base *base, KeySet *set)
{
	const int n_threads = base->n_games < ADD_PIECE ? 1 : MIN(options.n_task, MAX_THREADS);
	BaseAdd a;

	if (set == NULL) return false;
	a.base = base;
	a.set = set;
	a.next = 0;
	run_each(n_threads, n_threads, base_add_run, &a);
	return !key_set_failed(set);
}

/**
 * @brief Base Compare.
 *
 * Display the number of positions two base files have in common.
 *
 * @param file_1 Game base file.
 * @param file_2 Game base file.
 */
void base_compare(const char *file_1, const char *file_2)
{
	Base base_1, base_2;
	long long n_1 = 0, n_2 = 0, n_2_only = 0;
	KeySet *set = key_set_new(2);
	bool ok;

	base_init(&base_1);
	base_init(&base_2);

	base_load(&base_1, file_1);
	ok = base_add_positions(&base_1, set);
	if (ok) n_1 = (long long) key_set_count(set);
	base_free(&base_1);

	if (ok) {
		base_load(&base_2, file_2);
		ok = base_add_positions(&base_2, set);
	}
	if (ok) n_2_only = (long long) key_set_count(set) - n_1;
	key_set_delete(set);

	if (ok) {
		set = key_set_new(2);
		ok = base_add_positions(&base_2, set);
		if (ok) n_2 = (long long) key_set_count(set);
		key_set_delete(set);
	}
	base_free(&base_2);
	if (!ok) { // (up to v4.5.5-nikque.37 the program ended)
		error("not enough memory to compare %s and %s\n", file_1, file_2);
		return;
	}

	printf("%s : %lld positions - %lld original positions\n", file_1, n_1, n_1 - (n_2- n_2_only));
	printf("%s : %lld positions - %lld original positions\n", file_2, n_2, n_2_only);
	printf("%lld common positions\n", n_2-n_2_only);
}
