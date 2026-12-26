/**
 * @file game.c
 *
 * Game management
 *
 * @date 1998 - 2026
 * @author Richard Delorme
 * @version 4.5
 */

#include "bit.h"
#include "board.h"
#include "const.h"
#include "game.h"
#include "options.h"
#include "search.h"
#include "util.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/** error values */
enum {
	PARSE_OK = 0,
	PARSE_END_OF_FILE = 1,
	PARSE_INVALID_TAG = 2,
	PARSE_INVALID_VALUE = 3,
	PARSE_TRUNCATED = 4
};

/*
 * What the parsers read: a file, or a text in the memory (see GameText). The same warnings for both, unless the text is read quietly.
 */
static inline int game_getc(GameText *t)
{
	if (t->p < t->end) return (unsigned char) *t->p++;
	if (t->f) return getc(t->f);
	t->at_end = true;
	return EOF;
}
static inline void game_ungetc(const int c, GameText *t)
{
	if (t->f) ungetc(c, t->f);
	else --t->p;
}
static inline bool game_text_ended(const GameText *t) { return t->f ? feof(t->f) && !ferror(t->f) : t->at_end; }
static inline bool game_can_warn(GameText *t)
{
	if (t == NULL) return true;
	t->warned = true;
	return !t->quiet;
}
#define game_warn(t, ...) do { if (game_can_warn(t)) warn(__VA_ARGS__); } while (0)

/** @return what reads a game from a file. */
static GameText game_text_of_file(FILE *f)
{
	GameText t;

	memset(&t, 0, sizeof t);
	t.f = f;
	return t;
}

/** @brief Set a name: at most 31 characters, and zeros after them (game_write() writes the whole structure). */
static void game_set_name(char *name, const char *value)
{
	int i;

	for (i = 0; i < 31 && value[i]; ++i) name[i] = value[i];
	memset(name + i, 0, 32 - i);
}

/**
 * @brief Hash of the moves of a game: the moves up to the first NOMOVE, from the first one.
 *
 * @param game Game.
 * @return The hash.
 */
unsigned long long game_moves_hash(const Game *game)
{
	unsigned long long hash = 0ULL;
	int i;

	for (i = 0; i < 60 && game->move[i] != NOMOVE; ++i) hash = crc32c_u8(hash, game->move[i]);
	return hash;
}

/**
 * @brief Read numbers written with given characters between them (a date, a time).
 *
 * Each number is made of 1 to 5 digits, after optional spaces. The text after the last number is not read.
 *
 * @param s Text.
 * @param sep The character after each number but the last.
 * @param n Count of numbers.
 * @param v The numbers read.
 * @return true if the n numbers were read.
 */
static bool parse_numbers(const char *s, const char *sep, const int n, int *v)
{
	int k, d;

	for (k = 0; k < n; ++k) {
		while (isspace((unsigned char) *s)) ++s;
		if (!isdigit((unsigned char) *s)) return false;
		for (v[k] = d = 0; isdigit((unsigned char) *s); ++s, ++d) {
			if (d == 5) return false;
			v[k] = v[k] * 10 + (*s - '0');
		}
		if (k + 1 < n && *s++ != sep[k]) return false;
	}
	return true;
}

/** @brief Tell whether a year, month and day can be the date of a game (0: unknown month or day). */
static bool date_is_valid(const int *v)
{
	return v[0] <= 9999 && v[1] <= 12 && v[2] <= 31;
}

/** @brief Tell whether an hour, minute and second can be the time of a game. */
static bool time_is_valid(const int *v)
{
	return v[0] <= 23 && v[1] <= 59 && v[2] <= 60;
}

/**
 * @brief Coordinates conversion from wthor to edax.
 *
 * @param x wthor coordinate.
 * @return edax coordinate.
 */
int move_from_wthor(int x)
{
	return 8 * ((x - 11) / 10) + ((x - 11) % 10);
}

/**
 * @brief Coordinates conversion from edax to wthor.
 *
 * @param x edax coordinate.
 * @return wthor coordinate.
 */
static int move_to_wthor(int x)
{
	return 10 * (x / 8) + (x % 8) + 11;
}

/**
 * @brief Coordinates conversion from oko
 *
 * allinf.oko is an old base of games between kitty & early logistello.
 *
 * @param x oko coordinate.
 * @return edax coordinate.
 */
static int move_from_oko(int x)
{
	static const char oko_to_edax[]={
		0,
		A1,B1,C1,D1,E1,F1,G1,H1,
		A2,B2,C2,D2,E2,F2,G2,H2,
		A3,B3,C3,D3,E3,F3,G3,H3,
		A4,B4,C4,      F4,G4,H4,
		A5,B5,C5,      F5,G5,H5,
		A6,B6,C6,D6,E6,F6,G6,H6,
		A7,B7,C7,D7,E7,F7,G7,H7,
		A8,B8,C8,D8,E8,F8,G8,H8
	};
	return oko_to_edax[x & 0x3f];
}

/**
 * @brief Create an empty game
 *
 * @param game Game.
 */
void game_init(Game *game)
{
	char name[2] = "?";
	memset(game, 0, sizeof *game); // (also the rest of the names and the padding: game_write() writes the whole structure)
	board_init(&game->initial_board);
	memset(game->move, NOMOVE, 60);
	game->player = BLACK;
	memcpy(game->name[0], name, 2);
	memcpy(game->name[1], name, 2);
	game->date.year = game->date.month = game->date.day = 0;;
	game->date.hour = -1; game->date.minute = game->date.second = 0;;
	game->hash = 0ULL;
}

/**
 * @brief Game copy.
 *
 * TODO: check if parameter's order is consistent all over the program
 * @param dest Destination Game.
 * @param src Source Game.
 */
void game_copy(Game *dest, const Game *src)
{
	*dest = *src;
}

/**
 * @brief  Test if two games are equal.
 *
 * @param game_1 First Game.
 * @param game_2 Second Game.
 */
bool game_equals(const Game *game_1, const Game *game_2)
{
	int i;
	// the initial board and player too: two games from other boards are not the same game (up to v4.5.5-nikque.15
	// they were not compared)
	if (game_1->hash == game_2->hash && game_1->player == game_2->player && board_equal(&game_1->initial_board, &game_2->initial_board)
	 && game_1->date.year == game_2->date.year && game_1->date.month == game_2->date.month && game_1->date.day == game_2->date.day
	 && game_1->date.hour == game_2->date.hour && game_1->date.minute == game_2->date.minute && game_1->date.second == game_2->date.second
	 && strcmp(game_1->name[0], game_2->name[0]) == 0 && strcmp(game_1->name[1], game_2->name[1]) == 0) {
		for (i = 0; i < 60; ++i) {
			if (game_1->move[i] != game_2->move[i]) return false;
		}
		return true;
	} else {
		return false;
	}
}

/**
 * @brief Test if two Wthor games are equal.
 *
 * @param game_1 First Game.
 * @param game_2 Second Game.
 */
bool wthor_equals(const WthorGame *game_1, const WthorGame *game_2)
{
	int i;
	if (game_1->black == game_2->black && game_1->white ==game_2->white && game_1->tournament == game_2->tournament) {
		for (i = 0; i < 60; ++i) {
			if (game_1->x[i] != game_2->x[i]) return false;
		}
		return true;
	} else {
		return false;
	}
}

/**
 * @brief Set the initial board of a game read from a file (GGF "BO", PGN "FEN").
 *
 * A board that is refused (no player to move, fewer than 4 discs, ...) leaves the initial board as it
 * is: up to v4.5.5-nikque.15 the player of the game became EMPTY, an index out of the clocks.
 *
 * @param game Game.
 * @param s Board text.
 * @param set board_set() or board_from_FEN().
 */
static void game_set_initial_board(Game *game, const char *s, int (*read)(Board*, const char*), GameText *f)
{
	Board board;
	const int player = read(&board, s);

	if (player == EMPTY && read == board_read) game_warn(f, "board_set: bad string input\n");
	if ((player == BLACK || player == WHITE) && board_is_usable(&board)) {
		game->initial_board = board;
		game->player = player;
	} else {
		game_warn(f, "unusable initial board: %s\n", s);
	}
}

/**
 * @brief update a board.
 *
 * @param board Board to update.
 * @param x Square to move on.
 * @return true on success.
 */
bool game_update_board(Board *board, int x)
{
	Move move;

	if (x < A1 || x > H8 || board_is_occupied(board, x)) return false;
	if (!can_move(board->player, board->opponent)) {
		board_pass(board);
	}
	if (board_get_move_flip(board, x, &move) == 0) return false;
	board_update(board, &move);

	return true;
}

/**
 * @brief update a player.
 *
 * The player to move changes with a pass, and with the move (a legal one: an illegal move stops the game).
 * Up to v4.5.5-nikque.15 it only changed with a pass, as the board changed with every move: the score of
 * a game of an odd number of moves had the wrong sign.
 *
 * @param board Board (passed if needed).
 * @param x Move.
 * @return true if the player to move after the move is the other one.
 */
static bool game_update_player(Board *board, int x)
{
	Move move;
	bool swap = false;

	if (A1 <= x && x <= H8 && !board_is_occupied(board, x)) {
		if (!can_move(board->player, board->opponent)) {
			board_pass(board);
			swap = !swap;
		}
		if (board_get_move_flip(board, x, &move) != 0) swap = !swap;
	}

	return swap;
}

/**
 * @brief Get the board after 'ply' move.
 *
 * @param game Game.
 * @param ply number of move.
 * @param board output board.
 * @return false if an error occurred.
 */
bool game_get_board(const Game *game, const int ply, Board *board)
{
	int i;

	*board = game->initial_board;
	for (i = 0; i < ply; i++) {
		if (!game_update_board(board, game->move[i])) return false;
	}

	return true;
}

bool game_get_board_at_empties(const Game *game, int n_empties, Board *board, int *player)
{
	int i;
	const int ply = board_count_empties(&game->initial_board) - n_empties;
	if (ply < 0 || ply > 60) return false;
	*board = game->initial_board;
	*player = game->player;
	for (i = 0; i < ply; ++i) {
		const bool passed = board_is_pass(board);
		if (!game_update_board(board, game->move[i])) return false;
		if (!passed) *player = !*player;
	}
	return true;
}

/**
 * @brief Check a game.
 *
 * @param game Game.
 * @return false if an error occurred.
 */
bool game_check(Game *game)
{
	Board board;
	int i;

	board = game->initial_board;
	for (i = 0; i < 60 && game->move[i] != NOMOVE; ++i) {
		if (!game_update_board(&board, game->move[i])) {
			return false;
		}
	}
	return true;
}

/**
 * @brief Compute the final score of the game, for the initial player.
 *
 * @param game An input game.
 * @return The score of the game.
 */
int game_score(const Game *game)
{
	int n_discs_p, n_discs_o, n_empties;
	int i, player, score;
	Board board;

	board = game->initial_board;
	player = game->player;
	for (i = 0; i < 60 && game->move[i] != NOMOVE; ++i) {
		player ^= game_update_player(&board, game->move[i]);
		if (!game_update_board(&board, game->move[i])) {
			return -SCORE_INF;
		}
	}

	if (!board_is_game_over(&board)) return -SCORE_INF;

	n_discs_p = bit_count(board.player);
	n_discs_o = bit_count(board.opponent);
	n_empties = 64 - n_discs_p - n_discs_o;
	score = n_discs_p - n_discs_o;

	if (score < 0) score -= n_empties;
	else if (score > 0) score += n_empties;

	if (player == game->player)	return score;
	else return -score;
}

/**
 * @brief Convert a text (ascii) game to a Game
 * @param line A move sequence in ascii.
 * @param game The output game.
 */
static bool text_to_game_checked(const char *line, Game *game, GameText *f)
{
	int i;
	Board board;
	Move move;
	char *s;

	const char *separator = strchr(line, ';');
	game_init(game);
	if (separator) {
		char initial[67];
		if (separator - line != 66) return false;
		memcpy(initial, line, 66);
		initial[66] = '\0';
		game->player = board_read(&game->initial_board, initial);
		if (game->player == EMPTY) game_warn(f, "board_set: bad string input\n");
		if (game->player == EMPTY || !board_is_usable(&game->initial_board)) return false;
		line = separator + 1;
	}
	board = game->initial_board;
	for (i = 0; i < 60 && *line;) {
		s = parse_move(line, &board, &move);
		if (s == line && move.x == NOMOVE) {
			// (the moves read so far are kept, as before; a line cut short used to be taken without a word)
			s = parse_skip_spaces(line);
			if (*s) game_warn(f, "game text: \"%.12s\" is not a move that can be played here: the rest of the line is not read\n", s);
			return *s == '\0';
		}
		if (move.x != PASS) {
			game->hash = crc32c_u8(game->hash, move.x);
			game->move[i++] = move.x;
		}
		board_update(&board, &move);
		line = s;
	}
	return *parse_skip_spaces(line) == '\0';
}

void text_to_game(const char *line, Game *game)
{
	text_to_game_checked(line, game, NULL);
}

/**
 * @brief Convert game to a text (ascii).
 * @param game The input game.
 * @param line A move sequence in ascii.
 */
void game_to_text(const Game *game, char *line)
{
	int i;

	for (i = 0; i < 60 && game->move[i] != NOMOVE; i++) {
		line = move_to_string(game->move[i], BLACK, line) + 2;
	}
	*line = '\0';
}

/**
 * @brief convert an allinf.oko game to a Game.
 *
 * This was a series of games played by early M. Buro's logistello
 * against I. Durdanovic's programs.
 *
 * @param oko A single input game.
 * @param game The output game.
 */
void oko_to_game(const OkoGame *oko, Game *game)
{
	int i;
	Board board;

	game_init(game);
	board = game->initial_board;
	for (i = 0; i < 60; i++) {
		game->move[i] = move_from_oko(oko->move[i]);
		if (!game_update_board(&board, game->move[i])) {
			game->move[i] = NOMOVE;
			break;
		}
		game->hash = crc32c_u8(game->hash, game->move[i]);
	}
}

/**
 * @brief convert a Wthor game to a Game.
 *
 * The Wthor format is famous as all main event
 * games are recorded into this format. Its name
 * comes from Sylvain Quin's program.
 *
 * @param thor A single input game.
 * @param game The output game.
 */
void wthor_to_game(const WthorGame *thor, Game *game)
{
	int i;
	Board board;

	game_init(game);
	board = game->initial_board;
	for (i = 0; i < 60; i++) {
		game->move[i] = move_from_wthor(thor->x[i]);
		if (!game_update_board(&board, game->move[i])) {
			game->move[i] = NOMOVE;
			break;
		}
		game->hash = crc32c_u8(game->hash, game->move[i]);
	}
}

/**
 * @brief convert a Game to a Wthor game.
 *
 * The wthor format is famous as all main event
 * games are recorded into this format.
 *
 * @param game An input game.
 * @param thor The wthor output game.
 */
void game_to_wthor(const Game *game, WthorGame *thor)
{
	int i;

	for (i = 0; i < 60; i++) {
		thor->x[i] = move_to_wthor(game->move[i]);
	}
	thor->black = 1368; // edax
	thor->white = 1368; // edax
	thor->tournament = 0;//g->tournament;
	thor->score = 32 + game_score(game) / 2;
	thor->theoric_score = thor->score; // may be wrong?
}

/**
 * @brief Build a game from an initial position and a move sequence.
 *
 * @param game Game.
 * @param line Move sequence.
 * @param from Game stage from where to append the line.
 */
void game_append_line(Game *game, const Line *line, const int from)
{
	int i, j;
	Board board;

	if (game_get_board(game, from, &board)) {
		for (i = 0, j = from; i < line->n_moves && j < 60; ++i) {
			if (line->move[i] != PASS) {
				if (game_update_board(&board, line->move[i])) {
					game->move[j++] = line->move[i];
				} else {
					break;
				}
			}
		}
		for (; j < 60; ++j) game->move[j] = NOMOVE;
		game->hash = game_moves_hash(game); // (the moves after 'from' are replaced: the hash of the new moves)
	}
}

/**
 * @brief Build a game from an initial position and a move sequence.
 *
 * @param initial_board Initial board.
 * @param line Move sequence.
 * @param game The output game.
 */
void line_to_game(const Board *initial_board, const Line *line, Game *game)
{
	game_init(game);
	game->initial_board = *initial_board;
	game->player = line->color;
	game_append_line(game, line, 0);
}

/**
 * @brief Read a game from a binary file
 *
 * @param game The output game.
 * @param f The file stream.
 */
void game_read(Game *game, FILE *f)
{
	game_read_checked(game, f);
}

/**
 * @brief Tell whether a game read from a binary file can be used.
 *
 * The player to move is an index (of the clocks...), the moves index the tables of the squares, the
 * names are printed: a damaged file could make them be read or written out of bounds (up to
 * v4.5.5-nikque.15 they were not checked). The board holds at least 4 discs, not on the same squares.
 *
 * @param game The game (the names are ended if needed).
 * @return true if the game can be used.
 */
static bool game_is_sound(Game *game)
{
	int i;

	game->name[BLACK][31] = game->name[WHITE][31] = '\0';
	if (game->player != BLACK && game->player != WHITE) return false;
	if (game->initial_board.player & game->initial_board.opponent) return false;
	if (bit_count(game->initial_board.player | game->initial_board.opponent) < 4) return false;
	for (i = 0; i < 60; ++i) {
		const int x = (unsigned char) game->move[i]; // (char is unsigned on arm: a negative move is above H8 here)
		if (x != NOMOVE && x > H8) return false;
	}
	return true;
}

/**
 * @brief Read a game from a binary file, reporting incomplete files.
 *
 * @param game The output game (initialized when the file is incomplete or the game is damaged).
 * @param f The file stream.
 * @return true if a complete game, that can be used, was read.
 */
bool game_read_checked(Game *game, FILE *f)
{
	if (fread(game, sizeof (Game), 1, f) == 1 && game_is_sound(game)) {
		game->hash = game_moves_hash(game); // (the hash of its moves, as for the other formats)
		return true;
	}
	game_init(game);
	return false;
}

/** @brief The same (game_read_checked), from the bytes of the game in the memory. */
bool game_import_edx_from(Game *game, const char *data)
{
	memcpy((void*) game, data, sizeof (Game));
	if (!game_is_sound(game)) return false;
	game->hash = game_moves_hash(game);
	return true;
}

/**
 * @brief Write a game to a binary file
 *
 * @param game The input game.
 * @param f The file stream.
 */
void game_write(const Game *game, FILE *f)
{
	fwrite(game, sizeof (Game), 1, f);
}

/**
 * @brief Read a game from a text file
 *
 * @param game The output game.
 * @param f The file stream.
 */
void game_import_text(Game *game, FILE *f)
{
	game_import_text_checked(game, f);
}

/**
 * @brief Read a game from a text file, telling whether a line was read.
 *
 * The last line of a file may have no end of line: it is read too (the end of the file is then
 * reached). base_load() used to stop at the end of the file without adding it.
 *
 * @param game The output game (initialized when there is no line left).
 * @param f The file stream.
 * @return true if a line was read.
 */
bool game_import_text_checked(Game *game, FILE *f)
{
	return game_import_text_status(game, f) == GAME_IMPORT_READ;
}

static void game_skip_utf8_bom(GameText *t)
{
	int first;

	if (t->f ? ftell(t->f) != 0 : t->p != t->start) return;
	first = game_getc(t);
	if (first != 0xef) {
		if (first != EOF) game_ungetc(first, t);
		return;
	}
	if (game_getc(t) != 0xbb || game_getc(t) != 0xbf) {
		if (t->f) fseek(t->f, 0, SEEK_SET);
		else t->p = t->start;
	}
}

int game_import_text_status(Game *game, FILE *f)
{
	GameText t = game_text_of_file(f);
	char *line;
	bool valid;

	game_skip_utf8_bom(&t);
	line = string_read_line(f);
	if (!line) {
		game_init(game);
		return ferror(f) ? GAME_IMPORT_INCOMPLETE : GAME_IMPORT_NONE;
	}
	valid = text_to_game_checked(line, game, &t);
	free(line);
	if (ferror(f)) return GAME_IMPORT_INCOMPLETE;
	if (!valid) warn("invalid game in text file\n");
	return valid ? GAME_IMPORT_READ : GAME_IMPORT_SKIPPED;
}

/** @brief The same (game_import_text_status), from a text in the memory. */
int game_import_text_from(Game *game, GameText *t)
{
	char room[512], *line = room;

	game_skip_utf8_bom(t);
	if (t->p == t->end) {
		t->at_end = true;
		game_init(game);
		return GAME_IMPORT_NONE;
	}
	const char *end = (const char*) memchr(t->p, '\n', t->end - t->p);
	const size_t n = (end ? end : t->end) - t->p;
	if (n >= sizeof room && (line = (char*) malloc(n + 1)) == NULL) fatal_error("Allocation error\n");
	memcpy(line, t->p, n);
	line[n] = '\0';
	if (end) t->p = end + 1;
	else {
		t->p = t->end;
		t->at_end = true;
	}
	const bool valid = text_to_game_checked(line, game, t);
	if (line != room) free(line);
	if (!valid) game_warn(t, "invalid game in text file\n");
	return valid ? GAME_IMPORT_READ : GAME_IMPORT_SKIPPED;
}

/** @brief Copy a string without its end. @return where the next character goes. */
static inline char* game_put_string(char *to, const char *s)
{
	while (*s) *to++ = *s++;
	return to;
}

/** @brief Write squares: [a1][b1]... */
static char* game_put_squares(char *to, unsigned long long squares)
{
	int x;

	foreach_bit(x, squares) {
		*to++ = '[';
		move_to_string(x, WHITE, to);
		to += strlen(to);
		*to++ = ']';
	}
	return to;
}

/** @brief The date of today (several threads may ask for it at the same time). */
static struct tm game_date_of_today(void)
{
	const time_t t = time(NULL);
	struct tm date;

#ifdef _WIN32
	date = *localtime(&t); // (a buffer for each thread)
#else
	localtime_r(&t, &date);
#endif
	return date;
}

/**
 * @brief Write a game to a text file
 *
 * @param game The input game.
 * @param f The file stream.
 */
char* game_put_text(const Game *game, char *to)
{
	Board board;

	board_init(&board);
	if (game->player != BLACK || !board_equal(&board, &game->initial_board)) {
		board_to_string(&game->initial_board, game->player, to);
		to += 66;
		*to++ = ';';
	}
	game_to_text(game, to);
	to += strlen(to);
	*to++ = '\n';
	return to;
}

/** @brief Write a game to a file, with one of the functions that write it to the memory. */
static void game_export(const Game *game, FILE *f, char* (*put)(const Game*, char*))
{
	char text[GAME_TEXT_MAX];

	fwrite(text, 1, put(game, text) - text, f);
}

/** @brief Write a game as a text. */
void game_export_text(const Game *game, FILE *f)
{
	game_export(game, f, game_put_text);
}

/**
 * @brief Read a game from a Wthor file
 *
 * @param game The output game.
 * @param f The file stream.
 */
void game_import_wthor(Game *game, FILE *f)
{
	WthorGame thor;
	if (fread(&thor, sizeof (WthorGame), 1, f) == 1) wthor_to_game(&thor, game);
	else game_init(game);
}

/**
 * @brief Write a game to a Wthor file
 *
 * @param game The input game.
 * @param f The file stream.
 */
void game_export_wthor(const Game *game, FILE *f)
{
	WthorGame thor;
	game_to_wthor(game, &thor);
	fwrite(&thor, sizeof (WthorGame), 1, f);
}

/**
 * @brief Read a game from the "allinf.oko" file
 *
 * @param game The output game.
 * @param f The file stream.
 */
void game_import_oko(Game *game, FILE *f)
{
	OkoGame oko;
	if (fread(&oko, sizeof (OkoGame), 1, f) == 1) oko_to_game(&oko, game);
	else game_init(game);
}

/**
 * @brief Parse a ggf game.
 *
 * From the current input stream, fill a tag/value pair.
 *
 * @param f The file stream.
 * @param tag The tag field.
 * @param value The value field.
 */
static int game_parse_ggf(GameText *f, char *tag, char *value)
{
	int i, c='\0';

	tag[0] = tag[1] = tag[2] = '\0';
	value[0] = '\0';

	for (i = 0; i < 3; i++) {
		c=game_getc(f);
		if (c==EOF) return PARSE_END_OF_FILE;
		else  if (c==' ' || c=='\n' || c=='\r' || c=='\t') {
			i--;
			continue;
		}
		else if (c == '[') break;
		else if ('A' <= c && c <= 'Z') tag[i] = (char)c;
		else if (i == 0 && (c == '(' || c == ';')) {
 			tag[0] = (char)c;
 			c = game_getc(f);
			if (c == EOF || (tag[0] == '(' && c != ';')) return PARSE_TRUNCATED;
			if ((tag[0] == '(' && c == ';') || (tag[0] == ';' && c == ')')) {
				tag[1] = (char)c;
				tag[2] = '\0';
				return PARSE_OK;
			} else return PARSE_INVALID_TAG;
		} else  return  PARSE_INVALID_TAG;
	}
	if (c != '[') return PARSE_INVALID_TAG;
	tag[i] = '\0';

	for (i = 0; i < 999; i++) {
		c = game_getc(f);
		if (c == EOF) return PARSE_END_OF_FILE;
		if (c == ']') break;
		value[i] = tolower(c);
	}
	value[i]='\0';

	if (i == 999) {
		for (i = 0; ; i++) {
			c = game_getc(f);
			if (c == EOF) return PARSE_END_OF_FILE;
			if (c == ']') break;
		}
	}
	return PARSE_OK;
}

/**
 * @brief Read a game from the Generic Game Format (ggf) file.
 *
 * @param game The output game.
 * @param f The file stream.
 */
void game_import_ggf(Game* game, FILE* f)
{
	game_import_ggf_checked(game, f);
}

/**
 * @brief Read a game from the Generic Game Format (ggf) file, telling whether a game was read.
 *
 * A game that the end of the file cuts (no ";)") is not a game: GAME_IMPORT_INCOMPLETE.
 *
 * @param game The output game.
 * @param f The file stream.
 * @return GAME_IMPORT_READ, GAME_IMPORT_NONE (no game left) or GAME_IMPORT_INCOMPLETE.
 */
static int game_read_ggf(Game *game, GameText *f)
{
	char tag[4], value[1000];
	int i = 0, r;

	game_init(game);
	while ((r = game_parse_ggf(f, tag, value)) != PARSE_END_OF_FILE && r != PARSE_TRUNCATED && strcmp(tag, "(;") != 0) ;
	if (r == PARSE_TRUNCATED) return GAME_IMPORT_INCOMPLETE;
	if (r == PARSE_END_OF_FILE) return GAME_IMPORT_NONE;

	while ((r = game_parse_ggf(f, tag, value)) == PARSE_OK) {
		if (strcmp(tag,";)")==0) {
			if (!game_check(game)) {
				game_warn(f, "error while importing a GGF game\n");
			}
			game->hash = game_moves_hash(game);
			return GAME_IMPORT_READ;
		}
		if (strcmp(tag,"GM") == 0 && strcmp(value, "othello") != 0) break;
		if (strcmp(tag, "BO") == 0) {
			if (value[0] != '8') break;
			game_set_initial_board(game, value + 2, board_read, f);
		} else if (strcmp(tag, "PB") == 0) {
			game_set_name(game->name[BLACK], value);
		} else if (strcmp(tag, "DT") == 0) {
			int v[6];
			// the whole date and time, in range; else the game has no date
			if (parse_numbers(value, ".._::", 6, v) && date_is_valid(v) && time_is_valid(v + 3)) {
				game->date.year = v[0]; game->date.month = v[1]; game->date.day = v[2];
				game->date.hour = v[3]; game->date.minute = v[4]; game->date.second = v[5];
			}
		} else if (strcmp(tag, "PW") == 0) {
			game_set_name(game->name[WHITE], value);
		} else if (i < 60 && (strcmp(tag, "B") == 0 || strcmp(tag, "W") == 0)) {
			if (strncmp("pa", value, 2) == 0) continue;
			game->move[i] = string_to_coordinate(value);
			i++;
		}
	}
	while (r != PARSE_END_OF_FILE && strcmp(tag, ";)") != 0) r = game_parse_ggf(f, tag, value);
	if (r == PARSE_END_OF_FILE) {
		game_warn(f, "a GGF game is cut by the end of the file\n");
		return GAME_IMPORT_INCOMPLETE;
	}
	game->hash = game_moves_hash(game);
	return GAME_IMPORT_READ;
}

int game_import_ggf_checked(Game *game, FILE *f)
{
	GameText t = game_text_of_file(f);
	return game_read_ggf(game, &t);
}

int game_import_ggf_from(Game *game, GameText *t) { return game_read_ggf(game, t); }

/**
 * @brief Parse a Tag/value ggf pair from a string.
 *
 * @param string An input string.
 * @param tag The tag field.
 * @param value The value field.
 * @return The unprocessed remaining part of the string.
 */
static const char* parse_tag(const char *string, char *tag, char *value)
{
	const char *s;
	int n;

	s = parse_skip_spaces(string);
	if ((s[0] == '(' && s[1] == ';') || (s[0] == ';' && s[1] == ')')) {
		tag[0] = *s++;
		tag[1] = *s++;
		tag[2] = *value = '\0';
	} else {
		n = 3; while (*s && *s != '[' && n--) *tag++ = toupper((unsigned char) *s++);
		*tag = '\0';
		if (*s == '[') {
			++s;
			n = 255; while (*s && *s != ']' && n--) *value++ = tolower((unsigned char) *s++);
			if (*s == ']') ++s;
			else s = string;
		} else s = string;
		*value = '\0';
	}

	return s;
}

/**
 * @brief Parse a ggf game from a string.
 *
 * @param game The output game.
 * @param string An input string.
 * @return The Last move played, -1 on error.
 */
int parse_ggf_board(Game *game, const char *string, Board *final_board)
{
	const char *s = string;
	const char *next;
	char tag[4], value[256];
	int i = 0;
	int lastmove = NOMOVE, player;
	Board board;

	game_init(game);
	board = game->initial_board;
	player = game->player;

	// the game is between "(;" and ";)", each tag read: else nothing of it is taken (-1)
	while ((next = parse_tag(s, tag, value)) != s && strcmp(tag, "(;") != 0) s = next;
	if (next == s || strcmp(tag, "(;") != 0) return -1;

	s = next;
	while ((next = parse_tag(s, tag, value)) != s && strcmp(tag, ";)") != 0) {
		s = next;

		if (strcmp(tag, "GM") == 0 && strcmp(value, "othello") != 0) {
			return -1;
		} else if (strcmp(tag, "BO") == 0) {
			if (lastmove != NOMOVE) return -1;
			player = (value[0] == '8') ? board_set(&board, value + 2) : EMPTY;

			if ((player != BLACK && player != WHITE) || !board_is_usable(&board)) return -1;
			game->initial_board = board;
			game->player = player;
		} else if (strcmp(tag, "PB") == 0) {
			memcpy(game->name[BLACK], value, 31);
			game->name[BLACK][31] = '\0';
		} else if (strcmp(tag, "PW") == 0) {
			memcpy(game->name[WHITE], value, 31);
			game->name[WHITE][31] = '\0';
		} else if (strcmp(tag, "B") == 0 || strcmp(tag, "W") == 0) {
			const int color = tag[0] == 'B' ? BLACK : WHITE;
			const int x = string_to_coordinate(value);
			if (color != player && x != PASS && board_is_pass(&board)) {
				board_pass(&board);
				player = !player;
			}
			if (color != player) return -1;
			if (x == PASS) {
				if (!board_is_pass(&board)) return -1;
				board_pass(&board);
			} else {
				Move move;
				if (i == 60 || x == NOMOVE || board_is_occupied(&board, x) || !board_get_move_flip(&board, x, &move)) return -1;
				board_update(&board, &move);
				game->move[i++] = x;
			}
			player = !player;
			lastmove = x;
		}
	}
	if (next == s || strcmp(tag, ";)") != 0) return -1;

	if (!game_check(game)) return -1;
	game->hash = game_moves_hash(game);

	if (final_board) *final_board = board;
	return lastmove;
}

int parse_ggf(Game *game, const char *string)
{
	return parse_ggf_board(game, string, NULL);
}

/**
 * @brief Write a game to the Generic Game Format (ggf) file.
 *
 * @param game The output game.
 * @param f The file stream.
 */
char* game_put_ggf(const Game *game, char *to)
{
	Board board;
	int player;
	unsigned long long bk, wh;
	static const char board_color[] = "*O-?";
	int i, x, square;
	static const char move_color[] = "BW";

	to = game_put_string(to, "(;GM[othello]PC[Edax]PB[");
	to = game_put_string(to, game->name[BLACK]);
	to = game_put_string(to, "]PW[");
	to = game_put_string(to, game->name[WHITE]);
	to += sprintf(to, "]RE[%+d.000]BO[8 ", game_score(game));

	if (game->player == BLACK) {
		bk = game->initial_board.player;
		wh = game->initial_board.opponent;
	} else {
		bk = game->initial_board.opponent;
		wh = game->initial_board.player;
	}
	for (x = 0; x < 64; ++x) {
		square = 2 - (wh & 1) - 2 * (bk & 1);
		*to++ = board_color[square];
		if ((x & 7) == 7) *to++ = ' ';
		bk >>= 1;
		wh >>= 1;
	}
	*to++ = board_color[(int) game->player];
	*to++ = ']';

	board = game->initial_board;
	player = game->player;
	for (i = 0; i < 60 && game->move[i] != NOMOVE; ++i) {
		if (!can_move(board.player, board.opponent)) {
			*to++ = move_color[player];
			to = game_put_string(to, "[PA]");
			player = !player;
		}
		if (game_update_board(&board, game->move[i])) {
			*to++ = move_color[player];
			*to++ = '[';
			move_to_string(game->move[i], 0, to);
			to += strlen(to);
			*to++ = ']';
			player = !player;
		}
	}
	return game_put_string(to, ";)\n");
}

/** @brief Write a game in the GGF format. */
void game_export_ggf(const Game *game, FILE *f)
{
	game_export(game, f, game_put_ggf);
}

/**
 * @brief Parse a Smart Game Format (sgf) game.
 *
 * From the current input stream, fill a tag/value pair.
 *
 * @param f The file stream.
 * @param tag The tag field.
 * @param value The value field.
 */
static int game_parse_sgf(GameText *f, char *tag, char *value)
{
	int i, c = '\0';

	tag[0] = tag[1] = tag[2] = '\0';
	value[0] = '\0';

	for (i = 0; i < 3; i++) {
		c = game_getc(f);
		if (c == EOF) return 0;
		else if (c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == ';') {
			i--;
			continue;
		}
		else if (c == '[') break;
		else if ('A' <= c && c <= 'Z') tag[i] = (char)c;
		else if (i == 0 && (c == '(' || c == ')')) {
 			tag[0] = (char)c;
 			tag[1] = '\0';
			return 1;
		}
		else return 0;

	}
	if (c != '[') return 0;
	tag[i] = '\0';

	for (i = 0; i < 999; i++) {
		c = game_getc(f);
		if (c == EOF) return 0;
		if (c == ']') break;
		if (c == '\\') {
			c = game_getc(f);
			if (c == EOF) return 0;
		}
		value[i] = (char)c;
	}
	value[i] = '\0';
	if (i == 999) {
		for (i = 0; ; i++) {
			c = game_getc(f);
			if (c == EOF) return 0;
			if (c == '\\') {
				c = game_getc(f);
				if (c == EOF) return 0;
			}
			if (c == ']') break;
		}
	}

	return 1;
}

/**
 * @brief Read a game from a sgf file.
 *
 * @param game The output game.
 * @param f The file stream.
 */
void game_import_sgf(Game *game, FILE *f)
{
	game_import_sgf_checked(game, f);
}

/**
 * @brief Set the initial board of a sgf game, from its setup (AB, AW, PL).
 *
 * @param game Game.
 * @param black Squares of the black discs.
 * @param white Squares of the white discs.
 * @param player Player to move.
 */
static void game_set_sgf_setup(Game *game, const unsigned long long black, const unsigned long long white, const int player, GameText *f)
{
	Board board;

	board.player = (player == BLACK) ? black : white;
	board.opponent = (player == BLACK) ? white : black;
	if (board_is_usable(&board)) {
		game->initial_board = board;
		game->player = player;
	} else {
		game_warn(f, "unusable initial board in a SGF game\n");
	}
}

/**
 * @brief Read a game from a sgf file, telling whether a game was read.
 *
 * The initial board is the one of AB, AW (the black and white discs) and PL (the player to move), given
 * before the first move: game_save_sgf() writes them. A game that the end of the file cuts (no ")") is
 * not a game: GAME_IMPORT_INCOMPLETE.
 *
 * @param game The output game.
 * @param f The file stream.
 * @return GAME_IMPORT_READ, GAME_IMPORT_NONE (no game left) or GAME_IMPORT_INCOMPLETE.
 */
static int game_read_sgf(Game *game, GameText *f)
{
	char tag[4], value[1000], property[4] = "";
	int i = 0, level = 1;
	bool main_line = true;
	unsigned long long black = 0, white = 0;
	int player = -1;
	bool setup = false;

	game_skip_utf8_bom(f);
	game_parse_sgf(f, tag, value);
	game_init(game);
	if (strcmp(tag, "(") != 0) return game_text_ended(f) ? GAME_IMPORT_NONE : GAME_IMPORT_INCOMPLETE;

	while (game_parse_sgf(f, tag, value)) {
		if (strcmp(tag, "(") == 0) { ++level; continue; }
		if (strcmp(tag, ")") == 0) {
			main_line = false;
			if (--level > 0) continue;
			if (setup || player >= 0) {
				if (!setup) {
					black = (game->player == BLACK) ? game->initial_board.player : game->initial_board.opponent;
					white = (game->player == BLACK) ? game->initial_board.opponent : game->initial_board.player;
				}
				game_set_sgf_setup(game, black, white, player >= 0 ? player : BLACK, f);
			}
			if (!game_check(game)) {
				game_warn(f, "error while importing a SGF game\n");
			}
			game->hash = game_moves_hash(game);
			return GAME_IMPORT_READ;
		}
		if (!main_line) continue;
		if (tag[0] != '\0') strcpy(property, tag); // An untagged value belongs to the previous property.
		if (strcmp(tag, "GM") == 0 && strcmp(value, "2") != 0) break;
		if (strcmp(tag, "SZ") == 0 && strcmp(value, "8") != 0) break;
		if (i == 0 && (strcmp(property, "AB") == 0 || strcmp(property, "AW") == 0)) {
			const int x = string_to_coordinate(value);
			if (A1 <= x && x <= H8) {
				if (property[1] == 'B') black |= x_to_bit(x);
				else white |= x_to_bit(x);
				setup = true;
			}
		} else if (i == 0 && strcmp(tag, "PL") == 0) {
			if (toupper((unsigned char) value[0]) == 'B') player = BLACK;
			else if (toupper((unsigned char) value[0]) == 'W') player = WHITE;
		} else if (strcmp(tag, "PB") == 0) {
			game_set_name(game->name[BLACK], value);
		} else if (strcmp(tag, "PW") == 0) {
			game_set_name(game->name[WHITE], value);
		} else if (i < 60 && (strcmp(tag,"B") == 0 || strcmp(tag, "W") == 0)) {
			const int x = string_to_coordinate(value);
			if (i == 0 && player < 0 && setup) player = (tag[0] == 'B') ? BLACK : WHITE; // (no PL: the first move tells)
			if (x != PASS) { // (a pass, that game_save_sgf() writes as B[PA], is not a move of the game)
				game->move[i] = (char) x;
				i++;
			}
		}
	}
	while (level > 0 && game_parse_sgf(f, tag, value)) {
		if (strcmp(tag,"(") == 0) level++;
		if (strcmp(tag,")") == 0) level--;
	}
	if (level > 0) {
		game_warn(f, "a SGF game is cut by the end of the file\n");
		return GAME_IMPORT_INCOMPLETE;
	}
	game->hash = game_moves_hash(game);
	return GAME_IMPORT_READ;
}

int game_import_sgf_checked(Game *game, FILE *f)
{
	GameText t = game_text_of_file(f);
	return game_read_sgf(game, &t);
}

int game_import_sgf_from(Game *game, GameText *t) { return game_read_sgf(game, t); }

/**
 * @brief Write a game to the Generic Game Format (ggf) file.
 *
 * @param game The output game.
 * @param multiline A flag to create a long text or a single line.
 * @param f The file stream.
 */
static char* game_put_sgf_lines(const Game *game, char *to, const bool multiline)
{
	Board board;
	int player;
	static const char color[2] = {'B', 'W'};
	int i;
	const struct tm date = game_date_of_today();
	unsigned long long black, white;
	const int score = game_score(game);

	// game info
	to += sprintf(to, "(;FF[4]GM[2]AP[edax:%s]", VERSION_STRING);
	if (multiline) *to++ = '\n';
	to += sprintf(to, "PC[Edax]DT[%04d-%02d-%02d]", 1900 + date.tm_year, 1 + date.tm_mon, date.tm_mday);
	if (multiline) *to++ = '\n';
	to = game_put_string(to, "PB[");
	to = game_put_string(to, game->name[BLACK]);
	to = game_put_string(to, "]PW[");
	to = game_put_string(to, game->name[WHITE]);
	*to++ = ']';
	if (multiline) *to++ = '\n';

	// initial board
	if (game->player == BLACK) {
		black = game->initial_board.player;
		white = game->initial_board.opponent;
	} else {
		white = game->initial_board.player;
		black = game->initial_board.opponent;
	}
	to = game_put_string(to, "SZ[8]");
	if (black) to = game_put_squares(game_put_string(to, "AB"), black);
	if (white) to = game_put_squares(game_put_string(to, "AW"), white);
	to = game_put_string(to, "PL[");
	*to++ = color[(int) game->player];
	*to++ = ']';
	if (multiline) *to++ = '\n';

	/* score */
	if (score >= SCORE_MIN) {
		if (score > 0) to += sprintf(to, "RE[%c%+d]", color[(int) game->player], score);
		else if (score < 0) to += sprintf(to, "RE[%c%+d]", color[(int) !game->player], -score);
		else to = game_put_string(to, "RE[0]");
	} else {
		to = game_put_string(to, "RE[Void]");
	}
	if (multiline) *to++ = '\n';

	/* moves */
	board = game->initial_board;
	player = game->player;
	for (i = 0; i < 60 && game->move[i] != NOMOVE; ++i) {
		if (!can_move(board.player, board.opponent)) {
			*to++ = color[player];
			to = game_put_string(to, "[PA];");
			player = !player;
			if (multiline && player == game->player) *to++ = '\n';
		}
		if (game_update_board(&board, game->move[i])) {
			*to++ = color[player];
			*to++ = '[';
			move_to_string(game->move[i], WHITE, to);
			to += strlen(to);
			to = game_put_string(to, "];");
			player = !player;
			if (multiline && player == game->player) *to++ = '\n';
		}
	}
	/*end */
	return game_put_string(to, ")\n");
}

char* game_put_sgf(const Game *game, char *to)
{
	return game_put_sgf_lines(game, to, false);
}

/** @brief Write a game in the SGF format, in one line or in several ones. */
void game_save_sgf(const Game *game, FILE *f, const bool multiline)
{
	char text[GAME_TEXT_MAX];

	fwrite(text, 1, game_put_sgf_lines(game, text, multiline) - text, f);
}

void game_export_sgf(const Game *game, FILE *f)
{
	game_save_sgf(game, f, false);
}

/**
 * @brief Read a game from a pgn file.
 *
 * @param game The output game.
 * @param f The file stream.
 */
void game_import_pgn(Game *game, FILE *f)
{
	game_import_pgn_checked(game, f);
}

/**
 * @brief Read a game from a pgn file, telling whether a game was read.
 *
 * A game ends at the start of the next one ('[') or at the end of the file: the last game of a
 * file is read when the end of the file is reached. base_load() used to stop at the end of the
 * file without adding it.
 *
 * @param game The output game.
 * @param f The file stream.
 * @return true if a game was read (false: only spaces or comments were left).
 */
static bool game_read_pgn(Game *game, GameText *f)
{
	int c, state, i, j, k, n = 0;
	bool found = false, number_in_range = true;
	char move[5] = "--\0\0";
	int score[2] = {0, 0};
	char info_tag[257] = "", info_value[257] = ""; // 256 is the maximal info size according to PGN standard
	int value[3];
	const int info_size = 256;

	enum {
		STATE_START,
		STATE_BEGIN_INFO,
		STATE_END_INFO,
		STATE_BEGIN_VALUE,
		STATE_END_VALUE,
		STATE_BEGIN_MOVE_N,
		STATE_END_MOVE_N,
		STATE_BEGIN_MOVE,
		STATE_END_MOVE,
		STATE_BEGIN_SCORE,
		STATE_END_SCORE,
		STATE_END_GAME
	};

	game_init(game);
	state = STATE_START;
	i = j = k = 0;
	while(state != STATE_END_GAME) {
		c = game_getc(f);
		if (state == STATE_BEGIN_MOVE && (c == EOF || c == '{' || c == '*' || isspace(c))) {
			// a word without a square that is a pass, as game_export_pgn() writes it: no move of a game (the passes
			// are implied). Up to v4.5.5-nikque.32 it was read with the number after it as one move: the rest of
			// the game was lost, and often the game after it.
			move[k] = '\0';
			if (string_to_coordinate(move) == PASS) state = STATE_END_MOVE;
		}
		if  (c == EOF) {
			state = STATE_END_GAME;
		}  else  if  (c == '{') { // skip comments
			do {
				c = game_getc(f);
			} while(c != EOF && c != '}');
		}  else  if  (c == '[') {
			switch(state) {
			case STATE_START:
			case STATE_END_INFO:
				state = STATE_BEGIN_INFO;
				j = 0;
				break;
			case STATE_END_MOVE:
			case STATE_END_SCORE:
				game_ungetc(c, f);
				state = STATE_END_GAME;
				break;
			default:
				game_warn(f, "unexpected '['");
			}
		}  else  if  (c == ']') {
			switch(state) {
			case STATE_END_VALUE:
				state = STATE_END_INFO;
				break;
			default:
				game_warn(f, "unmatched ']'");
				break;
			}
		}  else  if  (c == '"') {
			switch (state) {
				case STATE_BEGIN_INFO:
					state = STATE_BEGIN_VALUE;
					for (--j; j >= 0 && isspace((unsigned char) info_tag[j]); --j);
					info_tag[j + 1] = '\0';
					j = 0;
					string_to_lowercase(info_tag);
					break;
				case STATE_BEGIN_VALUE:
					state = STATE_END_VALUE;
					info_value[j] = '\0';
					j = 0;
					if (strcmp(info_tag, "black") == 0) {
						game_set_name(game->name[BLACK], info_value);
					} else if (strcmp(info_tag, "white") == 0) {
						game_set_name(game->name[WHITE], info_value);
					} else if (strcmp(info_tag, "date") == 0) {
						// (the whole date, in range: else the game has no date)
						if (parse_numbers(info_value, "..", 3, value) && date_is_valid(value)) {
							game->date.year = value[0]; game->date.month = value[1]; game->date.day = value[2];
						}
					} else if (strcmp(info_tag, "time") == 0) {
						if ((parse_numbers(info_value, "::", 3, value) || parse_numbers(info_value, "..", 3, value)) && time_is_valid(value)) {
							game->date.hour = value[0]; game->date.minute = value[1]; game->date.second = value[2];
						}
					} else if (strcmp(info_tag, "fen") == 0) {
						game_set_initial_board(game, info_value, board_from_FEN, f);
					}
					break;
			}
		}  else  if (isdigit(c)) {
			switch(state) {
			case STATE_BEGIN_SCORE:
				if (0 <= score[1] && score[1] <= 99999) score[1] = score[1] * 10 + (c - '0'); // (at most 6 digits: no overflow)
				else if (score[1] > 99999) number_in_range = false;
				break;
			case STATE_END_INFO:
			case STATE_END_MOVE:
				state = STATE_BEGIN_MOVE_N;
				n = c - '0';
				break;
			case STATE_BEGIN_MOVE_N:
				if (n <= 99999) n = 10 * n + (c - '0');
				else number_in_range = false;
				break;
			case STATE_BEGIN_MOVE:
				state = STATE_END_MOVE;
				move[k++] = c;
				if (i < 60) {
					game->move[i] = string_to_coordinate(move);
					i++;
				} else if (i == 60) {
					game_warn(f, "PGN contains more than 60 moves; excess moves ignored\n");
					i = 61;
				}
				break;
			case STATE_BEGIN_INFO:
				if (j >= info_size) game_warn(f, "info tag too long, will be truncated.");
				else info_tag[j++] = c;
				break;
			case STATE_BEGIN_VALUE:
				if (j >= info_size) game_warn(f, "info value too long, will be truncated.");
				else info_value[j++] = c;
				break;
			default:
				game_warn(f, "unexpected digit %c", c);
				break;
			}
		}  else  if  (c == '*') {
			switch(state) {
			case STATE_START:
			case STATE_END_INFO:
				state = STATE_END_SCORE;
				break;
			case STATE_END_MOVE:
				state = STATE_BEGIN_SCORE;
				score[0] = score[1] = -SCORE_INF; // (a game that is not finished: no warning, game_save_pgn() writes it this way)
				break;
			case STATE_BEGIN_VALUE:
				if (j >= info_size) game_warn(f, "info value too long, will be truncated.");
				else info_value[j++] = c;
				break;
			default:
				game_warn(f, "unexpected '*' %d", state);
				break;
			}
		}  else  if  (c == '.') {
			switch(state) {
			case STATE_BEGIN_MOVE_N:
				state = STATE_END_MOVE_N;
				break;
			case STATE_END_MOVE_N:
				break;
			case STATE_BEGIN_INFO:
				if (j >= info_size) game_warn(f, "info tag too long, will be truncated.");
				else info_tag[j++] = c;
				break;
			case STATE_BEGIN_VALUE:
				if (j >= info_size) game_warn(f, "info value too long, will be truncated.");
				else info_value[j++] = c;
				break;
			default:
				game_warn(f, "unexpected '.'");
				break;
			}
		}  else  if  (c == '-') {
			switch(state) {
			case STATE_BEGIN_MOVE_N:
				state = STATE_BEGIN_SCORE;
				score[0] = n;
				break;
			case STATE_BEGIN_INFO:
				if (j >= info_size) game_warn(f, "info tag too long, will be truncated.");
				else info_tag[j++] = c;
				break;
			case STATE_BEGIN_VALUE:
				if (j >= info_size) game_warn(f, "info value too long, will be truncated.");
				else info_value[j++] = c;
				break;
			case STATE_END_MOVE_N:
			case STATE_END_MOVE:
				break;
			default:
				game_warn(f, "unexpected '-'");
				break;
			}
		}  else  if  (isalpha(c) || c == '@') {
			switch(state) {
			case STATE_END_MOVE_N:
			case STATE_END_MOVE:
				state = STATE_BEGIN_MOVE;
				k = 0;
				move[k++] = c;
				break;
			case STATE_BEGIN_MOVE:
				if (k < 4) move[k++] = c;
				else game_warn(f, "unexpected %c", c);
				break;
			case STATE_BEGIN_INFO:
				if (j >= info_size) game_warn(f, "info tag too long, will be truncated.");
				else info_tag[j++] = c;
				break;
			case STATE_BEGIN_VALUE:
				if (j >= info_size) game_warn(f, "info value too long, will be truncated.");
				else info_value[j++] = c;
				break;
			default:
				game_warn(f, "unexpected %c", c);
				break;
			}
		}  else  if  (isspace(c)) {
			switch(state) {
			case STATE_BEGIN_SCORE:
			case STATE_END_SCORE:
				state = STATE_END_SCORE;
				break;
			case STATE_BEGIN_INFO:
				if (j >= info_size) game_warn(f, "info tag too long, will be truncated.");
				else info_tag[j++] = c;
				break;
			case STATE_BEGIN_VALUE:
				if (j >= info_size) game_warn(f, "info value too long, will be truncated.");
				else info_value[j++] = c;
				break;
			default:
				break;
			}
		} else {
			switch(state) {
			case STATE_BEGIN_INFO:
				if (j >= info_size) game_warn(f, "info tag too long, will be truncated.");
				else info_tag[j++] = c;
				break;
			case STATE_BEGIN_VALUE:
				if (j >= info_size) game_warn(f, "info value too long, will be truncated.");
				else info_value[j++] = c;
				break;
			default:
				game_warn(f, "unexpected %c", c);
				break;
			}
		}
		if (state != STATE_START && state != STATE_END_GAME) found = true;
	}

	if (found && !game_check(game)) {
		game_warn(f, "error while importing a PGN game\n");
	}
	if (!number_in_range) game_warn(f, "a move number or a score of a PGN game has more than 6 digits: it is not read\n");
	game->hash = game_moves_hash(game);
	return found;
}

bool game_import_pgn_checked(Game *game, FILE *f)
{
	GameText t = game_text_of_file(f);
	return game_read_pgn(game, &t);
}

int game_import_pgn_from(Game *game, GameText *t) { return game_read_pgn(game, t) ? GAME_IMPORT_READ : GAME_IMPORT_NONE; }

/**
 * @brief Write a game to a pgn file.
 *
 * @param game The input game.
 * @param f The file stream.
 */
char* game_put_pgn(const Game *game, char *to)
{
	const struct tm date = game_date_of_today();
	const int score = game_score(game);
	const bool finished = score != -SCORE_INF;
	const int half_score = finished ? (game->player == BLACK ? score : -score) / 2 : 0;
	const char *result = !finished ? "*" : (half_score < 0 ? "0-1" : (half_score > 0 ? "1-0" : "1/2-1/2"));
	const char *winner = (half_score < 0 ? game->name[WHITE] : (half_score > 0 ? game->name[BLACK] : NULL));
	Board board;
	char s[128] = "--"; // (a first move that is not legal: it used to print what the memory held)
	int i, j, k;
	int player;

	board_init(&board);

	to = game_put_string(to, "[Event \"?\"]\n[Site \"edax\"]\n");
	if (game->date.year == 0) to += sprintf(to, "[Date \"%d.??.??\"]\n", date.tm_year + 1900);
	else if (game->date.month == 0) to += sprintf(to, "[Date \"%d.??.??\"]\n", game->date.year);
	else if (game->date.day == 0) to += sprintf(to, "[Date \"%d.%d.??\"]\n", game->date.year, game->date.month);
	else to += sprintf(to, "[Date \"%d.%d.%d\"]\n", game->date.year, game->date.month, game->date.day);
	if (game->date.hour >= 0) to += sprintf(to, "[Time \"%d:%d:%d\"]\n", game->date.hour, game->date.minute, game->date.second);
	to = game_put_string(to, "[Round \"?\"]\n[Black \"");
	to = game_put_string(to, game->name[BLACK]);
	to = game_put_string(to, "\"]\n[White \"");
	to = game_put_string(to, game->name[WHITE]);
	to = game_put_string(to, "\"]\n[Result \"");
	to = game_put_string(to, result);
	to = game_put_string(to, "\"]\n");
	if (game->player != BLACK || !board_equal(&game->initial_board, &board)) {
		to = game_put_string(to, "[FEN \"");
		to = game_put_string(to, board_to_FEN(&game->initial_board, game->player, s));
		to = game_put_string(to, "\"]\n");
		board = game->initial_board;
	}
	*to++ = '\n';

	player = game->player;
	for (i = j = k = 0; i < 60 && game->move[i] != NOMOVE; ++i, ++k) {
		if (!can_move(board.player, board.opponent)) {
			if (!can_move(board.opponent, board.player)) break; // (the game is over: the moves left are not those of a game; this went on writing passes for ever)
			s[0] = 'p'; s[1] = 'a'; s[2] = 's'; s[3] = 's'; s[4] = '\0'; --i;
			board_pass(&board);
		} else if (game_update_board(&board, game->move[i])) {
			move_to_string(game->move[i], WHITE, s);
		}
		if ((j >= 78) || (player == game->player && j >= 74)) {
			*to++ = '\n';
			j = 0;
		} else {
			*to++ = ' ';
			++j;
		}
		if (player == game->player) {
			const int n = (k >> 1) + 1;	// (61 at most)
			const char *const from = to;
			if (n >= 10) *to++ = (char) ('0' + n / 10);
			*to++ = (char) ('0' + n % 10);
			*to++ = '.';
			*to++ = ' ';
			j += (int) (to - from);
		}
		to = game_put_string(to, s); j += 2;
		player = !player;
	}
	if (winner) {
		to = game_put_string(to, "\n{");
		to = game_put_string(to, winner);
		to += sprintf(to, " wins %d-%d}", 32 + half_score, 32 - half_score);
	} else if (finished) to = game_put_string(to, "\n{Draw 32-32}");
	*to++ = ' ';
	to = game_put_string(to, result);
	return game_put_string(to, "\n\n\n");
}

/** @brief Write a game in the PGN format. */
void game_export_pgn(const Game *game, FILE *f)
{
	game_export(game, f, game_put_pgn);
}

/**
 * @brief Write a game to an eps file.
 *
 * @param game The input game.
 * @param f The file stream.
 */
void game_export_eps(const Game *game, FILE *f)
{
	time_t t = time(NULL);
	struct tm *date = localtime(&t);
	Board board;
	int i, color, player;
	char s_player[2][8] = {"black", "white"};
	char s[8];

	fputs(	"%!PS-Adobe-3.0 EPSF-3.0\n"
		"%%Creator: Edax-" VERSION_STRING "\n", f);
	fprintf(f, "%%%%CreationDate:  %d/%d/%d %d:%d:%d\n", date->tm_year + 1900, date->tm_mon + 1, date->tm_mday, date->tm_hour, date->tm_min, date->tm_sec);
	fputs(	"%%BoundingBox: 0 0 200 200\n\n"
		"%%BeginProlog\n\n"
		"% othello coordinates\n"
		"/A1 {40 160} def /A2 {40 140} def /A3 {40 120} def /A4 {40 100} def /A5 {40 80} def /A6 {40 60} def /A7 {40 40} def /A8 {40 20} def\n"
		"/B1 {60 160} def /B2 {60 140} def /B3 {60 120} def /B4 {60 100} def /B5 {60 80} def /B6 {60 60} def /B7 {60 40} def /B8 {60 20} def\n"
		"/C1 {80 160} def /C2 {80 140} def /C3 {80 120} def /C4 {80 100} def /C5 {80 80} def /C6 {80 60} def /C7 {80 40} def /C8 {80 20} def\n"
		"/D1 {100 160} def /D2 {100 140} def /D3 {100 120} def /D4 {100 100} def /D5 {100 80} def /D6 {100 60} def /D7 {100 40} def /D8 {100 20} def\n"
		"/E1 {120 160} def /E2 {120 140} def /E3 {120 120} def /E4 {120 100} def /E5 {120 80} def /E6 {120 60} def /E7 {120 40} def /E8 {120 20} def\n"
		"/F1 {140 160} def /F2 {140 140} def /F3 {140 120} def /F4 {140 100} def /F5 {140 80} def /F6 {140 60} def /F7 {140 40} def /F8 {140 20} def\n"
		"/G1 {160 160} def /G2 {160 140} def /G3 {160 120} def /G4 {160 100} def /G5 {160 80} def /G6 {160 60} def /G7 {160 40} def /G8 {160 20} def\n"
		"/H1 {180 160} def /H2 {180 140} def /H3 {180 120} def /H4 {180 100} def /H5 {180 80} def /H6 {180 60} def /H7 {180 40} def /H8 {180 20} def\n\n"
		"% draw a black disc\n"
		"/disc_black{\n"
		"\tnewpath\n"
		"\t8.5 0 360 arc\n"
		"\tfill\n"
		"} def\n\n"
		"% draw a white disc\n"
		"/disc_white{\n"
		"\tnewpath\n"
		"\t0.5 setlinewidth\n"
		"\t8.5 0 360 arc\n"
		"\tstroke\n"
		"} def\n\n"
		"% draw a black move\n"
		"/move_black{\n"
		"\t/y exch def\n"
		"\t/x exch def\n"
		"\tnewpath\n"
		"\tx y 8.5 0 360 arc\n"
		"\tfill\n"
		"\t1 setgray\n"
		"\tx y moveto dup stringwidth pop 2 div neg -4.5 rmoveto\n"
		"\tshow\n"
		"\t0 setgray\n"
		"} def\n\n"
		"% draw a white move\n"
		"/move_white{\n"
		"\t/y exch def\n"
		"\t/x exch def\n"
		"\tnewpath\n"
		"\t0.5 setlinewidth\n"
		"\tx y 8.5 0 360 arc\n"
		"\tstroke\n"
		"\tx y moveto dup stringwidth pop 2 div neg -4.5 rmoveto\n"
		"\tshow\n"
		"} def\n\n"
		"% draw the grid\n"
		"/board_grid{\n"
		"\tnewpath\n\n"
		"\t%border\n"
		"\t1.5 setlinewidth\n"
		"\t  27   7 moveto\n"
		"\t 166   0 rlineto\n"
		"\t   0 166 rlineto\n"
		"\t-166   0 rlineto\n"
		"\tclosepath\n"
		"\tstroke\n\n"
		"\t%vertical lines\n"
		"\t0.5 setlinewidth\n"
		"\t30 10 moveto\n"
		"\t0 1 8{\n"
		"\t\t 0  160 rlineto\n"
		"\t\t20 -160 rmoveto\n"
		"\t}for\n\n"
		"\t%horizontal lines\n"
		"\t30 10 moveto\n"
		"\t0 1 8{\n"
		"\t\t 160  0 rlineto\n"
		"\t\t-160 20 rmoveto\n"
		"\t}for\n"
		"\tstroke\n\n"
		"\t%marks\n"
		"\t 70  50 2 0 360 arc fill\n"
		"\t150  50 2 0 360 arc fill\n"
		"\t 70 130 2 0 360 arc fill\n"
		"\t150 130 2 0 360 arc fill\n"
		"}def\n\n"
		"% draw coordinates\n"
		"/board_coord{\n"
		"\t/NewCenturySchoolbook-Roman findfont 15 scalefont setfont\n"
		"\tnewpath\n"
		"\t(a)  35 180 moveto show\n"
		"\t(b)  55 180 moveto show\n"
		"\t(c)  75 180 moveto show\n"
		"\t(d)  95 180 moveto show\n"
		"\t(e) 115 180 moveto show\n"
		"\t(f) 135 180 moveto show\n"
		"\t(g) 155 180 moveto show\n"
		"\t(h) 175 180 moveto show\n"
		"\t(1)  14 155 moveto show\n"
		"\t(2)  14 135 moveto show\n"
		"\t(3)  14 115 moveto show\n"
		"\t(4)  14  95 moveto show\n"
		"\t(5)  14  75 moveto show\n"
		"\t(6)  14  55 moveto show\n"
		"\t(7)  14  35 moveto show\n"
		"\t(8)  14  15 moveto show\n"
		"}def\n"
		"%%EndProlog\n\n"

		"% do the drawing\n"
		"gsave\n"
		"\n\t% draw an empty board\n"
		"\tboard_coord\n"
		"\tboard_grid\n"
		"\n\t% draw the discs\n", f);

	board = game->initial_board;
	for (i = A1; i <= H8; i++) {
		color = board_get_square_color(&board, i);
		if (color != EMPTY) {
			if (game->player == WHITE) color = !color;
			fprintf(f, "\t%s disc_%s\n", move_to_string(i, 0, s), s_player[color]);
		}
	}

	if (game->move[0]) {
		fputs( "\n\t% draw the moves\n"
		       "\t/Utopia-Bold findfont 12 scalefont setfont\n", f);
		player = game->player;
		for (i = 0; i < 60 && game->move[i] != NOMOVE; ++i) {
			if (!can_move(board.player, board.opponent)) {
				player = !player;
			}
			if (game_update_board(&board, game->move[i])) {
				fprintf(f, "\t(%d) %s move_%s\n", i + 1,  move_to_string(game->move[i], BLACK, s), s_player[player]);
				player = !player;
			}
		}
		fputc('\n', f);
	}
	fputs("grestore\n", f);
}

void game_export_svg(const Game *game, FILE *f)
{
	int i, color, player;
	char s_color[2][8] = {"black", "white"};
	Board board;
	const char *style = "font-size:22px;text-align:center;text-anchor:middle;font-family:Times New Roman;font-weight:bold";

	// prolog
	fputs(	"<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
		"<svg\n"
			"\txmlns=\"http://www.w3.org/2000/svg\"\n"
			"\tversion=\"1.1\"\n"
			"\twidth=\"440\"\n"
			"\theight=\"440\">\n"
		"\t<desc>Othello Game</desc>\n", f);

	// board
	fputs(	"\t<rect\n"
			"\t\twidth=\"332\" height=\"332\" "
			"x=\"54\" y=\"54\" "
			"stroke=\"black\" "
			"stroke-width=\"2\" "
			"fill=\"white\" />\n"
		"\t<rect\n"
			"\t\twidth=\"320\" height=\"320\" "
			"x=\"60\" y=\"60\" "
			"stroke=\"black\" "
			"fill=\"green\" />\n", f);
	for (i = 1; i < 8; ++i) {
		fputs("\t<line\n", f);
			fprintf(f, "\t\tx1=\"60\" y1=\"%d\" ", 60 + 40 * i);
			fprintf(f, "x2=\"380\" y2=\"%d\" ", 60 + 40 * i);
			fputs("stroke=\"black\" />\n", f);
		fputs("\t<line\n", f);
			fprintf(f, "\t\tx1=\"%d\" y1=\"60\" ", 60 + 40 * i);
			fprintf(f, "x2=\"%d\" y2=\"380\" ", 60 + 40 * i);
			fputs("stroke=\"black\" />\n", f);
	}
	fputs(	"\t<circle cx=\"140\" cy=\"140\" r=\"4\" fill=\"black\" />\n"
		"\t<circle cx=\"300\" cy=\"140\" r=\"4\" fill=\"black\" />\n"
		"\t<circle cx=\"140\" cy=\"300\" r=\"4\" fill=\"black\" />\n"
		"\t<circle cx=\"300\" cy=\"300\" r=\"4\" fill=\"black\" />\n", f);

	// coordinates
	for (i = 0; i < 8; ++i) {
		fprintf(f, "\t<text x=\"%d\" y=\"%d\" style = \"%s\" > %d </text>\n", 40, 85 + i * 40, style, i + 1);
		fprintf(f, "\t<text x=\"%d\" y=\"%d\" style = \"%s\" > %c </text>\n", 80 + i * 40, 50, style, i + 'a');
	}

	// discs
	for (i = A1; i <= H8; i++) {
		color = board_get_square_color(&game->initial_board, i);
		if (color != EMPTY) {
			if (game->player == WHITE) color = !color;
			fprintf(f, "\t<circle cx=\"%d\" cy=\"%d\"  r=\"17\" fill=\"%s\" stroke=\"%s\" />\n",
				 80 + 40 * (i % 8), 80 + 40 * (i / 8), s_color[color], s_color[!color]);
		}
	}

	// moves
	board = game->initial_board;
	player = game->player;
	for (i = 0; i < 60 && game->move[i] != NOMOVE; ++i) {
		if (!can_move(board.player, board.opponent)) {
			player = !player;
		}
		if (game_update_board(&board, game->move[i])) {
			fprintf(f, "\t<circle cx=\"%d\" cy=\"%d\" r=\"17\" fill=\"%s\" stroke=\"%s\" />\n",
				 80 + 40 * (game->move[i] % 8), 80 + 40 * (game->move[i] / 8), s_color[player], s_color[!player]);
			player = !player;
			fprintf(f, "\t<text x=\"%d\" y=\"%d\" fill=\"%s\" style=\"%s\"> %d </text>\n",
				83 + 40 * (game->move[i] % 8), 87 + 40 * (game->move[i] / 8), s_color[player], style, i + 1);
		}
	}
	fputc('\n',f);

	// end
	fputs("</svg>\n", f);
}


/**
 * @brief Fill a game with some random moves.
 *
 * @param game The output game.
 * @param n_ply The number of random move to generate.
 * @param r The random generator.
 */
void game_rand(Game *game, int n_ply, Random *r)
{
	Move move;
	unsigned long long moves;
	int ply;
	Board board;

	game_init(game);
	board_init(&board);
	for (ply = 0; ply < n_ply; ply++) {
		moves = board_get_moves(&board);
		if (!moves) {
			board_pass(&board);
			moves = board_get_moves(&board);
			if (!moves) {
				break;
			}
		}
		;
		board_get_move_flip(&board, get_rand_bit(moves, r), &move);
		game->move[ply] = move.x;
		board_update(&board, &move);
	}
}

/**
 * @brief Analyze an endgame.

 * Count how many mistakes occured in the last moves.
 *
 * @param game Game to analyze.
 * @param search Search analyzer.
 * @param n_empties Move stage to analyze.
 * @param apply_correction Flag to correct or not a game.
 */
int game_analyze(Game *game, Search *search, const int n_empties, const bool apply_correction)
{
	Board board;
	struct {
		Move played;
		Move best;
		Line pv;
		int n_empties;
	} stack[121];
	int n_error = 0;
	int n_move;
	const int verbosity = search->options.verbosity;
	int player;
	int score;
	int i;

	search->options.verbosity = 0;
	search_cleanup(search);
	board = game->initial_board;
	player = game->player;
	for (i = n_move = 0; i < 60 && game->move[i] != NOMOVE; ++i) {
		if (!can_move(board.player, board.opponent)) {
			stack[n_move].best = MOVE_INIT;
			line_init(&stack[n_move].pv, player);
			stack[n_move].n_empties = board_count_empties(&board);
			stack[n_move++].played = MOVE_PASS;
			board_pass(&board);
			player = !player;
		}
		if (!board_is_occupied(&board, game->move[i]) && board_get_move_flip(&board, game->move[i], &stack[n_move].played)) {
			stack[n_move].best = MOVE_INIT;
			line_init(&stack[n_move].pv, player);
			search_set_board(search, &board, player);
			search_set_level(search, 60, search->eval.n_empties);
			stack[n_move].n_empties = search->eval.n_empties;
			if (search->movelist.n_moves > 1 && search->eval.n_empties <= n_empties) {
				movelist_exclude(&search->movelist, game->move[i]);
				search_run(search);
				stack[n_move].best = *(movelist_first(&search->movelist));
				stack[n_move].pv = search->result->pv;
			}
			board_update(&board, &stack[n_move].played);
			player = !player;
			++n_move;
		} else {
			char s[4];
			warn("\nillegal move %s in game:\n", move_to_string(game->move[i], player, s));			
			game_export_text(game, stderr);
			board_print(&board, player, stderr);
			fprintf(stderr, "\n\n");
			search->options.verbosity = verbosity;
			return 1; // stop, illegal moves
		}
	}

	search_set_board(search, &board, player);
	if (search->eval.n_empties <= n_empties) {
		search_set_level(search, 60, search->eval.n_empties);
		search_run(search);
		score = search->result->score;

		for (i = n_move - 1; i >= 0 && stack[i].n_empties <= n_empties; --i) {
			stack[i].played.score = -score;
			score = MAX(stack[i].played.score, stack[i].best.score);
		}

		// backpropagate the score
		while (n_move > 0 && stack[--n_move].n_empties <= n_empties) {
			if (stack[n_move].played.score < stack[n_move].best.score) {
				++n_error;
				// correct the move?
				if (apply_correction && stack[n_move].best.x != NOMOVE) {
					for (i = 0; i < 60 && game->move[i] != NOMOVE; ++i) {
						if (game->move[i] == stack[n_move].played.x) {
							game_append_line(game, &stack[n_move].pv, i);
						}
					}
				}
			}
		}
	}

	search->options.verbosity = verbosity;

	return n_error;
}

/**
 * @brief Terminate an unfinished game.
 *
 *
 * @param game Game to analyze.
 * @param search Search analyzer.
 * @return number of iterations to terminate the game.
 */
int game_complete(Game *game, Search *search)
{
	return game_complete_with(game, search, NULL, NULL, NULL);
}

/**
 * @brief Terminate a game, with what does its searches and what reports them given (base complete, where
 * several games are completed at the same time).
 *
 * @param game Game.
 * @param search Search.
 * @param run Does a search of a position, at the level setting (NULL: search_run).
 * @param report Given the result of a search that was reported to the observer (NULL: the observer).
 * @param to Given to run and report.
 * @return number of iterations to terminate the game.
 */
int game_complete_with(Game *game, Search *search, void (*run)(void*, Search*, const Board*, const int), void (*report)(void*, const Result*), void *to)
{
	Board board;
	const int verbosity = search->options.verbosity;
	int i, n;
	int player;

	search->options.verbosity = 0;
	search_cleanup(search);

	for (n = 0; n < 60; ++n) {
		board = game->initial_board;
		player = game->player; // (up to v4.5.5-nikque.15 it was set once, before the first search)
		for (i = 0; i < 60 && game->move[i] != NOMOVE; ++i) {
			player ^= game_update_player(&board, game->move[i]);
			if (!game_update_board(&board, game->move[i])) {
				break;
			}
		}

		if (!can_move(board.player, board.opponent)) {
			if (!can_move(board.opponent, board.player)) break;
			player ^= 1;
			board_pass(&board);
		}

		if (run) {
			run(to, search, &board, player);
		} else {
			search_set_board(search, &board, player);
			// the level of the "level" setting, as a move of a game (up to v4.5.5-nikque.12 the level was not set:
			// the search kept the depth of whatever was searched before, which is 0, random moves, after base correct)
			search_set_level(search, options.level, search->eval.n_empties);
			search_run(search);
		}
		if (search->result->depth == search->eval.n_empties && search->result->selectivity == NO_SELECTIVITY) {
			game_append_line(game, &search->result->pv, i);
		} else {
			game->move[i] = search->result->move;
			game->hash = game_moves_hash(game);
		}
		if (search->result->score != 0) {
			if (report) {
				report(to, search->result);
			} else {
				putchar('\n'); search->observer(search->result);
			}
		}
	}

	search->options.verbosity = verbosity;

	return n;
}
