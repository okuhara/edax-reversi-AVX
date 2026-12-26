/**
 * @file game.h
 *
 * Header file for game management
 *
 * @date 1998 - 2026
 * @author Richard Delorme
 * @version 4.5
 */

#ifndef EDAX_GAME_H
#define EDAX_GAME_H

#include "board.h"
#include "move.h"

#include <stdio.h>

/* structures */
struct Random;

typedef struct Game {
	Board initial_board;
	struct {
		short year;
		signed char month;
		signed char day;
		signed char hour;
		signed char minute;
		signed char second;
	} date;
	char name[2][32];
	char move[60];
	char player;
	unsigned long long hash;
} Game;

typedef struct WthorGame {
	short tournament, black, white;
	signed char score, theoric_score;
	char x[60];
} WthorGame;

typedef struct OkoGame {
	char n;
	signed char score;
	char flag;
	char move[61];
} OkoGame;

/** What a parser of games reads: a file, or a text in the memory (see base_read_games) */
typedef struct GameText {
	FILE *f;                   /**< file (NULL: a text in the memory; the fields below are for it) */
	const char *p, *end;       /**< next character, end of the text */
	const char *start;         /**< start of the file (the text after it does not have it: NULL) */
	bool at_end;               /**< a character after the end was asked for */
	bool quiet;                /**< no warning is written */
	bool warned;               /**< there was a warning, written or not */
} GameText;

/** Characters of a game in a file, at most */
enum { GAME_TEXT_MAX = 16384 };

/* function declarations */
void game_init(Game*);
unsigned long long game_moves_hash(const Game*);
void game_copy(Game*, const Game*);
bool game_get_board(const Game*, const int, Board*);
bool game_get_board_at_empties(const Game*, int, Board*, int*);
bool game_update_board(Board *board, int x);
bool game_check(Game*);
bool game_equals(const Game*, const Game*);
void wthor_to_game(const WthorGame*, Game*);
void game_to_wthor(const Game*, WthorGame*);
void game_read(Game*, FILE*);
bool game_read_checked(Game*, FILE*);
void game_write(const Game*, FILE*);
void game_import_text(Game*, FILE*);
bool game_import_text_checked(Game*, FILE*);
int game_import_text_status(Game*, FILE*);
void game_import_wthor(Game*, FILE*);
void game_import_ggf(Game*, FILE*);
void game_import_sgf(Game*, FILE *);
/** what game_import_ggf_checked and game_import_sgf_checked read */
enum { GAME_IMPORT_INCOMPLETE = -1, GAME_IMPORT_NONE = 0, GAME_IMPORT_READ = 1, GAME_IMPORT_SKIPPED = 2 };
int game_import_ggf_checked(Game*, FILE*);
int game_import_sgf_checked(Game*, FILE *);
int game_import_text_from(Game*, GameText*);
int game_import_ggf_from(Game*, GameText*);
int game_import_sgf_from(Game*, GameText*);
int game_import_pgn_from(Game*, GameText*);
bool game_import_edx_from(Game*, const char*);
int parse_ggf(Game*, const char*);
int parse_ggf_board(Game*, const char*, Board*);
void game_import_pgn(Game*, FILE *);
bool game_import_pgn_checked(Game*, FILE *);
char* game_put_text(const Game*, char*);
char* game_put_ggf(const Game*, char*);
char* game_put_sgf(const Game*, char*);
char* game_put_pgn(const Game*, char*);
void game_export_text(const Game*, FILE*);
void game_export_ggf(const Game*, FILE*);
void game_save_sgf(const Game*, FILE *, const bool);
void game_export_sgf(const Game*, FILE *);
void game_export_pgn(const Game*, FILE *);
void game_export_wthor(const Game*, FILE*);
void game_export_eps(const Game*, FILE *);
void game_export_svg(const Game*, FILE *);
void game_import_oko(Game*, FILE*);
void game_import_gam(Game*, FILE *);
void game_rand(Game*, int, struct Random*);
int game_analyze(Game*, struct Search*, const int, const bool);
int game_complete(Game*, struct Search*);
struct Result;
int game_complete_with(Game*, struct Search*, void (*)(void*, struct Search*, const struct Board*, const int), void (*)(void*, const struct Result*), void*);
void line_to_game(const Board*, const Line*, Game*);
int game_score(const Game*);
int move_from_wthor(int);

#endif /* EDAX_GAME_H */
