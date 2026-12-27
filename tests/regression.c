/* the memory of the program: a piece larger than test_memory is refused (the cases "nomemory", "feedmemory") */
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#ifdef _WIN32
#include <malloc.h>
#endif
#ifdef _MSC_VER
#include <intrin.h>
#endif
#include <errno.h>
#ifdef _WIN32
#include <sys/utime.h>
#else
#include <utime.h>
#endif
#include <string.h>
static int fail_header, fail_write, fail_close, fail_jou, fail_player, swap_open;
static FILE *fault_open(const char *path,const char *mode)
{
 if(fail_jou && !strcmp(path,"WTHOR.JOU") && !strcmp(mode,"rb")){fail_jou=0;errno=EACCES;return NULL;}
 if(swap_open && !strcmp(path,"audit-first.dat") && !strcmp(mode,"rb") && --swap_open==0)
  return fopen("audit-second.dat",mode);
 return fopen(path,mode);
}
static int fault_flush(FILE *f)
{
 if(fail_header && f && f!=stdout && f!=stderr && ftell(f)==42){fail_header=0;return EOF;}
 return fflush(f);
}
static int fault_close(FILE *f)
{
 int rc=fclose(f);
 if(fail_close){fail_close=0;return EOF;}
 return rc;
}
#define fopen(path,mode) fault_open(path,mode)
#define fflush(f) fault_flush(f)
#define fclose(f) fault_close(f)
static size_t test_memory=(size_t)-1;
static volatile long test_alloc_fail=-1;
static int test_fwrite_null=0;
static bool test_alloc_denied(void){
#ifdef _MSC_VER
 long v=test_alloc_fail;
 while(v>=0){if(_InterlockedCompareExchange(&test_alloc_fail,v-1,v)==v)return v==0;v=test_alloc_fail;}
 return false;
#else
 long v=__atomic_load_n(&test_alloc_fail,__ATOMIC_RELAXED);
 while(v>=0){if(__atomic_compare_exchange_n(&test_alloc_fail,&v,v-1,false,__ATOMIC_ACQ_REL,__ATOMIC_RELAXED))return v==0;}
 return false;
#endif
}
static void *test_malloc(size_t n){return test_alloc_denied()||n>test_memory?NULL:malloc(n);}
static void *test_calloc(size_t n,size_t size){return test_alloc_denied()||(size&&n>test_memory/size)?NULL:calloc(n,size);}
static void *test_realloc(void *p,size_t n){if(fail_player && n==40){fail_player=0;return NULL;}return test_alloc_denied()||n>test_memory?NULL:realloc(p,n);}
static size_t test_fwrite(const void *p,size_t size,size_t n,FILE *f){if(fail_write){fail_write=0;return 0;}if(p==NULL)++test_fwrite_null;return fwrite(p,size,n,f);}
#define malloc(n) test_malloc(n)
#define calloc(n,size) test_calloc(n,size)
#define realloc(p,n) test_realloc(p,n)
#define fwrite(p,size,n,f) test_fwrite(p,size,n,f)
#define main edax_original_main
#include "../src/all.c"
#undef main
#include "stabwindow-reference.h"
static unsigned rng=0x651197;
static unsigned rr(void){rng^=rng<<13;rng^=rng>>17;return rng^=rng<<5;}
static unsigned long long ref_flip(Board b,int x){
 if((b.player|b.opponent)&(1ULL<<x))return 0;
 unsigned long long ans=0;int r=x/8,c=x%8;
 for(int dr=-1;dr<=1;++dr)for(int dc=-1;dc<=1;++dc)if(dr||dc){int y=r+dr,z=c+dc;unsigned long long run=0;
 while(y>=0&&y<8&&z>=0&&z<8){unsigned long long q=1ULL<<(y*8+z);if(b.opponent&q)run|=q;else{if(b.player&q)ans|=run;break;}y+=dr;z+=dc;}}
 return ans;
}
static unsigned long long ref_moves(Board b)
{
 unsigned long long empty = ~(b.player | b.opponent), moves = 0;
 while (empty) {
  const int x = first_bit(empty);
  empty &= empty - 1;
  if (ref_flip(b, x)) moves |= 1ULL << x;
 }
 return moves;
}
static Board ref_next(Board b,int x){unsigned long long f=ref_flip(b,x);Board q={b.opponent^f,b.player^f^(1ULL<<x)};return q;}
/* Test-only transposition cache. A hit requires both complete bitboards. */
enum { REF_CACHE_BITS = 18 };
enum RefKind { REF_EMPTY, REF_EXACT, REF_LOWER, REF_UPPER };
typedef struct RefEntry {
 Board board;
 int score;
 enum RefKind kind;
} RefEntry;
static RefEntry *ref_cache;

static int ref_solve(Board board, int alpha, int beta)
{
 const int initial_alpha = alpha;
 RefEntry *entry = NULL;
 int best = -65;
 if (ref_cache) {
  const unsigned long long key = (board.player * 0x9e3779b97f4a7c15ULL)
                               ^ (board.opponent * 0xbf58476d1ce4e5b9ULL);
  entry = ref_cache + (key >> (64 - REF_CACHE_BITS));
  if (entry->board.player == board.player && entry->board.opponent == board.opponent
      && (entry->kind == REF_EXACT || (entry->kind == REF_LOWER && entry->score >= beta)
          || (entry->kind == REF_UPPER && entry->score <= alpha))) return entry->score;
 }

 unsigned long long moves = ref_moves(board);
 if (!moves) {
  Board passed = {board.opponent, board.player};
  if (ref_moves(passed)) best = -ref_solve(passed, -beta, -alpha);
  else {
   const int discs = bit_count(board.player) - bit_count(board.opponent);
   const int empty = 64 - bit_count(board.player | board.opponent);
   best = discs > 0 ? discs + empty : discs < 0 ? discs - empty : 0;
  }
 }
 while (moves) {
  const unsigned long long corners = moves & 0x8100000000000081ULL;
  const unsigned long long other = moves & ~0x42c300000000c342ULL;
  const int x = first_bit(corners ? corners : other ? other : moves);
  moves ^= 1ULL << x;
  const int score = -ref_solve(ref_next(board, x), -beta, -alpha);
  if (score > best) best = score;
  if (score > alpha) alpha = score;
  if (alpha >= beta) break;
 }
 if (entry) {
  entry->board = board;
  entry->score = best;
  entry->kind = best <= initial_alpha ? REF_UPPER : best >= beta ? REF_LOWER : REF_EXACT;
 }
 return best;
}
static const char *eval_path(void) { const char *p = getenv("EDAX_EVAL_FILE"); return p ? p : "data/eval.dat"; }
/* the engine of the cases: threads, a small hash table, no output, the evaluation of eval_path() */
static void init_engine(int tasks){options.n_task=tasks;options.hash_table_size=10;options.verbosity=0;options.cpu_affinity=false;eval_open(eval_path());search_global_init();}
static void init_search(Search *s,int tasks){init_engine(tasks);search_init(s);}
/* one of the moves m, at random (rr) */
static int random_move(unsigned long long m){int k=rr()%bit_count(m);while(k--)m&=m-1;return first_bit(m);}
/* a file of a case: the case fails (exit 2) when it cannot be opened (up to v4.5.5-nikque.26 the null FILE was used: a crash) */
#define OPEN(f,name,mode) do{if(((f)=fopen((name),(mode)))==NULL){printf("FAIL: cannot open %s\n",(name));return 2;}}while(0)
#define TMPFILE(f) do{if(((f)=tmpfile())==NULL){puts("FAIL: cannot create a temporary file");return 2;}}while(0)
/* the book of some cases, read from the root of the repository */
#define FIXTURE "tests/merge-complete-fixture.dat"
/* a copy of a file without its last byte; returns the size of the file, -1 if a file cannot be opened (said) */
static long copy_cut(const char *from,const char *to){FILE *in=fopen(from,"rb"),*out=in?fopen(to,"wb"):NULL;if(!in||!out){if(in)fclose(in);printf("FAIL: cannot copy %s to %s\n",from,to);return -1;}fseek(in,0,SEEK_END);long n=ftell(in);rewind(in);for(long i=0;i<n-1;++i)fputc(fgetc(in),out);fclose(in);fclose(out);return n;}
static bool file_exists(const char *path){FILE *f=fopen(path,"rb");if(!f)return false;fclose(f);return true;}
/* false (said) when the book of the cases is not in the current folder */
static bool have_fixture(void){if(file_exists(FIXTURE))return true;printf("FAIL: %s is not in the current folder (run the cases from the root of the repository)\n",FIXTURE);return false;}
/* what is written to stdout (fd 1) or stderr (fd 2) between capture_begin and capture_end, which gives it back (to be freed) */
#ifdef _WIN32
#include <io.h>
#define fd_dup _dup
#define fd_dup2 _dup2
#define fd_close _close
#define fd_of _fileno
#else
#include <unistd.h>
#define fd_dup dup
#define fd_dup2 dup2
#define fd_close close
#define fd_of fileno
#endif
static int capture_fd=-1,capture_saved=-1;
static bool capture_begin(int fd){FILE *f;fflush(stdout);fflush(stderr);if((f=fopen("audit-capture.txt","wb"))==NULL)return false;capture_saved=fd_dup(fd);fd_dup2(fd_of(f),fd);fclose(f);capture_fd=fd;return true;}
static char *capture_end(void){FILE *f;long n;char *s;fflush(stdout);fflush(stderr);fd_dup2(capture_saved,capture_fd);fd_close(capture_saved);if((f=fopen("audit-capture.txt","rb"))==NULL)return NULL;fseek(f,0,SEEK_END);n=ftell(f);rewind(f);s=malloc(n+1);n=(long)fread(s,1,n,f);s[n]=0;fclose(f);remove("audit-capture.txt");return s;}
/* a user interface of a protocol, without its input thread: the messages are added to its event */
static UI *ui_new(void){UI *ui=mm_malloc(sizeof *ui);memset(ui,0,sizeof *ui);event_init(&ui->event);return ui;}
static void ui_delete(UI *ui){event_free(&ui->event);mm_free(ui);}
static Board late_board(int empties){Board b;board_init(&b);while(board_count_empties(&b)>empties){unsigned long long m=ref_moves(b);if(!m){board_pass(&b);m=ref_moves(b);if(!m)break;}b=ref_next(b,random_move(m));}return b;}
static int test_solid_hash(void)
{
	/* These boards differ only in solid disc colors. Seven empties remain at
	 * the search entry, and the old normalized key matches for both boards. */
	const Board first = {0xe07f00466cf0988dULL, 0x1b007fb9130f6702ULL};
	const Board second = {0xe07f004e6cf39b8dULL, 0x1b007fb1130c6402ULL};
	const int alpha = 8;
	const int expected_first = ref_solve(first, SCORE_MIN, SCORE_MAX);
	const int expected_second = ref_solve(second, SCORE_MIN, SCORE_MAX);
	Search search;

	init_search(&search, 1);
	memset(search.thread_hash.hash, 0, search.thread_hash.n_hash * sizeof(Hash));
	search.stop = RUNNING;
	search_set_board(&search, &first, BLACK);
	const int first_bound = NWS_endgame_local(&search, alpha);

	/* Keep the same thread-local table when searching the second board. */
	search_set_board(&search, &second, BLACK);
	const int second_bound = NWS_endgame_local(&search, alpha);
	search_free(&search);

	printf("SOLID hash alpha=%d first exact=%d bound=%d second exact=%d bound=%d\n",
	       alpha, expected_first, first_bound, expected_second, second_bound);
	return first_bound < expected_first || first_bound > alpha ||
	       second_bound <= alpha || second_bound > expected_second ? 2 : 0;
}

#if COUNT_LAST_FLIP == COUNT_LAST_FLIP_BMI2
static int test_last_empty_diagonals(void)
{
	int checked = 0;
	for (int x = 0; x < BOARD_SIZE; ++x) {
		const unsigned long long occupied = ~(1ULL << x);
		unsigned long long diagonals = 0;
		for (int y = 0; y < BOARD_SIZE; ++y) {
			if (y != x && abs(y / 8 - x / 8) == abs(y % 8 - x % 8)) diagonals |= 1ULL << y;
		}
		unsigned long long player = diagonals;
		do {
			const Board board = {player, occupied ^ player};
			const Board swapped = {board.opponent, board.player};
			const int expected = ref_solve(board, SCORE_MIN, SCORE_MAX);
			if (last_flip(x, board.player) != 2 * bit_count(ref_flip(board, x)) ||
			    last_flip(x, board.opponent) != 2 * bit_count(ref_flip(swapped, x)) ||
			    solve_exact_1(board.player, x) != expected) {
				printf("FAIL last empty square=%d player=%016llx exact=%d\n", x, board.player, expected);
				return 2;
			}
			++checked;
			player = (player - 1) & diagonals;
		} while (player != diagonals);
	}
	printf("PASS last empty diagonals: %d positions\n", checked);
	return 0;
}
#endif

#if defined(hasSSE2) || defined(__ARM_NEON)
static int test_eval_vectors(void)
{
	int checked = 0;
	for (int i = 0; i < 256; ++i) {
		const Board board = late_board(i % 61);
		const unsigned long long empty = ~(board.player | board.opponent);
		Eval eval = {0};
		eval.n_empties = bit_count(empty);
		const unsigned long long side = (eval.n_empties & 1) ? board.opponent : board.player;
		eval_set(&eval, &board);
		for (int lane = 0; lane < 48; ++lane) {
			unsigned int expected = EVAL_FEATURE_all_opponent.us[lane];
			for (int x = 0; x < BOARD_SIZE; ++x) {
				const unsigned long long square = 1ULL << x;
				if (side & square) expected -= EVAL_FEATURE[x].us[lane];
				if (empty & square) expected += EVAL_FEATURE[x].us[lane];
			}
			if (eval.feature.us[lane] != (unsigned short) expected) {
				printf("FAIL initial evaluation features at position %d lane %d\n", i, lane);
				return 2;
			}
		}
		unsigned long long moves = ref_moves(board);
		int x;
		foreach_bit (x, moves) {
			const unsigned long long flipped = ref_flip(board, x);
			const Board child = ref_next(board, x);
			Eval inplace = eval, separate = {0}, expected = {0};
			expected.n_empties = eval.n_empties - 1;
			eval_set(&expected, &child);
			eval_update(x, flipped, &inplace);
			eval_update_leaf(x, flipped, &separate, &eval);
			if (memcmp(inplace.feature.us, expected.feature.us, sizeof expected.feature.us) ||
			    memcmp(separate.feature.us, expected.feature.us, sizeof expected.feature.us)) {
				printf("FAIL incremental evaluation features at position %d move %d\n", i, x);
				return 2;
			}
			++checked;
		}
	}
	printf("PASS evaluation vectors: 256 setups, %d moves\n", checked);
	return 0;
}
#endif

static void core(int tasks){Search s;init_search(&s,tasks);unsigned long long checks=0;int exact=0,passes=0;for(int g=0;g<300;++g){Board b;board_init(&b);for(int ply=0;ply<120;++ply){unsigned long long m=ref_moves(b);if(m!=board_get_moves(&b)){puts("FAIL moves");exit(2);}for(int x=0;x<64;++x)if(!((b.player|b.opponent)&(1ULL<<x))){Move mv;unsigned long long f=board_get_move_flip(&b,x,&mv);++checks;if(f!=ref_flip(b,x)){puts("FAIL flips");exit(2);}}
 Board unique;board_unique(&b,&unique);for(int sym=0;sym<8;++sym){Board transformed,u;board_symmetry(&b,sym,&transformed);board_unique(&transformed,&u);if(!board_equal(&unique,&u)){puts("FAIL symmetry");exit(2);}}
 if(!m){board_pass(&b);++passes;if(!ref_moves(b))break;continue;}int x=random_move(m);Board next=ref_next(b,x),actual;board_next(&b,x,&actual);if(!board_equal(&next,&actual)){puts("FAIL next");exit(2);}Eval e={0},fresh={0};e.n_empties=board_count_empties(&b);eval_set(&e,&b);eval_update(x,ref_flip(b,x),&e);fresh.n_empties=board_count_empties(&next);eval_set(&fresh,&next);if(memcmp(&e.feature,&fresh.feature,sizeof e.feature)){puts("FAIL incremental eval");exit(2);}b=next;}}
 for(int i=0;i<96;++i){Board b=late_board(1+i%12);int want=ref_solve(b,-65,65);search_cleanup(&s);search_set_board(&s,&b,BLACK);search_set_level(&s,60,board_count_empties(&b));search_run(&s);if(s.result->score!=want){printf("FAIL exact tasks=%d empty=%d expected=%d actual=%d\n",tasks,board_count_empties(&b),want,s.result->score);exit(2);}++exact;}
 printf("PASS core tasks=%d games=300 flip_checks=%llu symmetries=all8 exact_positions=%d empties=1..12 pass_events=%d\n",tasks,checks,exact,passes);search_free(&s);}
/*
 * The cases of the version after v4.5.5-nikque.37 (the level told by a search that is stopped, the clock, the hash records,
 * pondering, Cassio, GGS). With -DBEFORE_38 they also build with the sources of v4.5.5-nikque.37, where they fail.
 */
#ifdef BEFORE_38
#define record_best_move_of(s,m,a,b,d) record_best_move(s,m,a,b,d)
#define play_is_pondered(p,b) board_equal((b),&(p)->ponder.board)
#else
#define record_best_move_of(s,m,a,b,d) record_best_move(s,m,a,b,d,false)
#endif
/* a book of every position of the first plies (12822 positions with 7 plies), linked */
static bool all_moves_book(Book *k,Search *s,const int plies)
{
 Board *cur=(Board*)malloc(sizeof(Board)),*next;int n_cur=1,n_next;Position *p;PositionArray *a;
 book_init(k);k->search=s;board_init(cur);{Position q;position_init(&q);board_unique(cur,&q.board);q.level=18;if(book_add(k,&q)<=0)return false;}
 for(int ply=1;ply<=plies;++ply){next=(Board*)malloc((size_t)n_cur*MAX_MOVE*sizeof(Board));n_next=0;
  for(int i=0;i<n_cur;++i){unsigned long long m=board_get_moves(cur+i);int x;foreach_bit(x,m){Board nb,u;Position q;board_next(cur+i,x,&nb);board_unique(&nb,&u);if(book_probe(k,&u))continue;
   position_init(&q);q.board=u;q.leaf.move=(unsigned char)first_bit(board_get_moves(&u));q.leaf.score=(signed char)(rr()%9-4);q.level=18;if(book_add(k,&q)<=0)return false;next[n_next++]=u;}}
  free(cur);cur=next;n_cur=n_next;}
 free(cur);foreach_position(p,a,k)position_link(p,k);
 book_negamax(k);return true;
}
/* a clock that gives the times of a list, then the last one for ever */
static long long clock_list[4];static int clock_i,clock_n;
static long long clock_of_list(void){return clock_list[clock_i<clock_n-1?clock_i++:clock_i];}
/* a clock that goes on by 1 ms each time it is read */
static long long clock_of_calls(void){static long long now;return ++now;}
static int case_result_seen,case_result_wrong,case_expected,case_empties;
static void case_observer(Result *r){
 ++case_result_seen;
 if(r->depth>=case_empties&&r->selectivity>=NO_SELECTIVITY&&r->bound[r->move].lower==r->score&&r->bound[r->move].upper==r->score&&r->score!=case_expected)++case_result_wrong;
}
/* a thread that waits for the helpers of a node */
static void *case_wait(void *v){node_wait_slaves((Node*)v);return NULL;}
static int case_after_38(const char *t);
static int case_after_37(const char *t)
{
 /* a search stopped by its time never tells a wrong score at 100%, at its end or (verbosity 3) on the way. The clock is the count of the nodes: the same with every computer */
 if(!strcmp(t,"stoplevel")){
  static const struct{const char *board;int score;}q[]={{"-O-----X-OOO-X-X-OXOOXOX-OXXOOOXOOOOOOOO-OXXX-O--OXXXO--OOOXO--- X",30},{"-X-O-OX-OOOOOX--OX-OXOX-XXXXOO-XXXXXXO--O-XOXX--OOO-X---OOO--X-- X",0},{"---X-O---OO-XOX-OOOO-O-XOXXOOOXXOXXOOO-X-XXOOOX---OOOO------OO-- X",28}};
  Search s;init_search(&s,1);options.hash_table_size=18;options.nps=100;options.noise=0;search_resize_hashtable(&s);search_set_observer(&s,case_observer);int n=0,full=0,wrong=0;
  for(int i=0;i<3;++i)for(long long ms=110;ms<400000;ms+=ms/12){
   Board b;const int turn=board_set(&b,q[i].board);const int e=board_count_empties(&b);case_expected=q[i].score;case_empties=e;
   search_cleanup(&s);search_set_board(&s,&b,turn);search_set_level(&s,60,e);search_set_move_time(&s,ms);s.options.verbosity=3;search_run(&s);++n;
   const Result *r=s.result;const int lo=r->bound[r->move].lower,up=r->bound[r->move].upper;
   if(r->depth>=e&&r->selectivity>=NO_SELECTIVITY){++full;if((lo==r->score&&r->score>q[i].score)||(up==r->score&&r->score<q[i].score))++wrong;}
   if(r->depth>=e&&r->selectivity>=NO_SELECTIVITY&&s.stop==STOP_END)break;}
  printf("STOPLEVEL %d searches: %d at 100%%, wrong at the end %d, wrong of %d messages %d (0 expected)\n",n,full,wrong,case_result_seen,case_result_wrong);
  search_free(&s);if(wrong||case_result_wrong||!full)return 2;}
 /* the record of the root found before the first search: its level is told only with the score of an exact record, and never above it */
 else if(!strcmp(t,"firstlevel")){
  Search s;init_search(&s,1);options.nps=1;int bad=0;Board b;const int turn=board_set(&b,"-O-----X-OOO-X-X-OXOOXOX-OXXOOOXOOOOOOOO-OXXX-O--OXXXO--OOOXO--- X");
  for(int k=0;k<2;++k){
   search_cleanup(&s);search_set_board(&s,&b,turn);const int e=s.eval.n_empties;const unsigned long long h=board_get_hash_code(&b);
   HashStoreData d;memset(&d,0,sizeof d);d.data.wl.c.depth=e;d.data.wl.c.selectivity=k?2:NO_SELECTIVITY;d.data.lower=k?6:-SCORE_MAX;d.data.upper=k?6:40;d.data.move[0]=movelist_first(&s.movelist)->x;d.data.move[1]=NOMOVE;hash_feed(&s.pv_table,&b,h,&d);
   if(k){Board n;board_next(&b,d.data.move[0],&n);d.data.wl.c.depth=e-1;d.data.wl.c.selectivity=NO_SELECTIVITY;d.data.lower=-SCORE_MAX;d.data.upper=SCORE_MAX;d.data.move[0]=NOMOVE;hash_feed(&s.pv_table,&n,board_get_hash_code(&n),&d);}
   s.options.keep_date=true;search_set_level(&s,60,e);search_set_move_time(&s,1);search_run(&s);
   printf("FIRSTLEVEL %s: told %d@%d%%\n",k?"record at 87%, its line at 100%":"record of bounds only at 100%",s.result->depth,selectivity_table[s.result->selectivity].percent);
   bad+=(s.result->depth>=e&&s.result->selectivity>=NO_SELECTIVITY);}
  search_free(&s);if(bad)return 2;}
 /* the time is over between two readings of the clock: a helper does not stop alone */
 else if(!strcmp(t,"timeoutalone")){
  Search s,h;init_search(&s,1);search_init(&h);Board b;board_init(&b);search_set_board(&s,&b,BLACK);search_set_move_time(&s,1000);
  long long (*const clock0)(void)=time_clock;clock_list[0]=0;clock_i=0;clock_n=1;time_clock=clock_of_list;s.stop=RUNNING;s.time.spent=0;search_time_init(&s);
  HashTable own[3]={h.hash_table,h.pv_table,h.shallow_table};struct TaskStack *tasks=h.tasks;Result *result=h.result;
  search_clone(&h,&s);h.stop=RUNNING;
  clock_list[0]=s.time.extra;clock_list[1]=s.time.extra+1;clock_i=0;clock_n=2;search_check_timeout(&h);
  const bool alone=(h.stop!=RUNNING&&s.stop==RUNNING);
  search_check_timeout(&h);const bool both=(h.stop==STOP_TIMEOUT&&s.stop==STOP_TIMEOUT);
  /* the search above has stopped, the helper has not been reached yet */
  h.stop=RUNNING;search_check_timeout(&h);const bool follows=(h.stop==STOP_TIMEOUT);
  time_clock=clock0;s.n_child=0;h.hash_table=own[0];h.pv_table=own[1];h.shallow_table=own[2];h.tasks=tasks;h.result=result;h.master=&h;
  printf("TIMEOUTALONE the helper stops alone: %d (0 expected); then all stop: %d, it follows: %d (1 expected)\n",alone,both,follows);
  search_free(&h);search_free(&s);if(alone||!both||!follows)return 2;}
 /* the end of the time while the search goes back to a cut found by a helper: nothing on the standard output */
 else if(!strcmp(t,"timeoutline")){
  Search s;init_search(&s,1);Board b;board_init(&b);search_set_board(&s,&b,BLACK);search_set_move_time(&s,1000);
  long long (*const clock0)(void)=time_clock;clock_list[0]=0;clock_i=0;clock_n=1;time_clock=clock_of_list;s.stop=RUNNING;s.time.spent=0;search_time_init(&s);
  if(!capture_begin(1))return 2;clock_list[0]=s.time.extra+1;s.stop=STOP_PARALLEL_CUT;search_check_timeout(&s);s.stop=STOP_ON_DEMAND;search_check_timeout(&s);
  char *out=capture_end();time_clock=clock0;if(!out)return 2;const int n=(int)strlen(out);printf("TIMEOUTLINE %d characters on the standard output (0 expected)\n",n);free(out);search_free(&s);if(n)return 2;}
 /* a node that passed is not stored at 100% when the depth of 4 was searched with a selectivity */
 else if(!strcmp(t,"passdepth4")){
  Search s;init_search(&s,1);int n=0,bad=0;
  for(int i=0;i<200000&&n<50;++i){
   Board b=late_board(20+i%16);if(ref_moves(b)==0||board_count_empties(&b)<20)continue;
   Board p={b.opponent,b.player};if(ref_moves(p)!=0)continue; /* p must pass */
   search_cleanup(&s);search_set_board(&s,&p,BLACK);search_time_init(&s);s.stop=RUNNING;s.height=1;s.node_type[1]=CUT_NODE;s.selectivity=0;s.probcut_level=0;s.pv_dev[1]=0;Node parent;node_init(&parent,&s,0,1,5,1,NULL);
   NWS_midgame(&s,0,4,&parent);node_free(&parent);
   HashData d;if(!hash_get_from_board(&s.hash_table,&p,&d)||d.wl.c.depth!=4)continue;
   ++n;bad+=(d.wl.c.selectivity>=NO_SELECTIVITY);}
  printf("PASSDEPTH4 %d passes searched at 4@73%%: stored at 100%%: %d (0 expected)\n",n,bad);search_free(&s);if(bad||n<10)return 2;}
 /* book feed-hash stores no score at 100% */
 else if(!strcmp(t,"feedhash")){
  if(!have_fixture())return 2;Search s;init_search(&s,1);Book b={0};if(!book_load(&b,FIXTURE))return 2;b.search=&s;Position *p;PositionArray *a;Book *bp=&b;int n=0,bad=0;
  foreach_position(p,a,bp)p->level=60;
  Board root=book_root(&b)->board;book_feed_hash(&b,&root,&s);
  foreach_position(p,a,bp){HashData d;if(hash_get_from_board(&s.hash_table,&p->board,&d)){++n;bad+=(d.wl.c.selectivity>=NO_SELECTIVITY);}}
  printf("FEEDHASH %d positions of level 60 in the hash table, at 100%%: %d (0 expected)\n",n,bad);book_free(&b);search_free(&s);if(bad||!n)return 2;}
 /* the nodes told by a helper are those of the whole search */
 else if(!strcmp(t,"helpernodes")){
  Search s,h;init_search(&s,1);search_init(&h);Board b;board_init(&b);search_set_board(&s,&b,BLACK);search_time_init(&s);s.stop=RUNNING;s.stability_bound.lower=SCORE_MIN;s.stability_bound.upper=SCORE_MAX;
  HashTable own[3]={h.hash_table,h.pv_table,h.shallow_table};struct TaskStack *tasks=h.tasks;Result *result=h.result;Move *m;
  foreach_move(m,s.movelist){s.result->bound[m->x].lower=SCORE_MIN;s.result->bound[m->x].upper=SCORE_MAX;}
  search_clone(&h,&s);s.n_nodes=5000;h.n_nodes=7;m=movelist_first(&s.movelist);m->score=0;record_best_move_of(&h,m,-1,1,4);
  const unsigned long long told=s.result->n_nodes;s.n_child=0;h.hash_table=own[0];h.pv_table=own[1];h.shallow_table=own[2];h.tasks=tasks;h.result=result;h.master=&h;
  printf("HELPERNODES told %llu (5000 expected)\n",told);search_free(&h);search_free(&s);if(told!=5000)return 2;}
 /* a node is not locked while the thread that waits for its helpers helps another one: they can give their scores meanwhile */
 else if(!strcmp(t,"helplock")){
  Search s,f;init_search(&s,1);search_init(&f);Board b=late_board(34);while(ref_moves(b)==0)b=late_board(34);
  search_set_board(&s,&b,BLACK);search_time_init(&s);s.stop=RUNNING;s.height=1;s.selectivity=0;s.probcut_level=0;s.allow_node_splitting=false;s.node_type[1]=ALL_NODE;s.pv_dev[1]=0;s.stability_bound.lower=SCORE_MIN;s.stability_bound.upper=SCORE_MAX;
  search_set_board(&f,&b,BLACK);search_time_init(&f);f.stop=RUNNING;f.height=2;f.selectivity=NO_SELECTIVITY;f.probcut_level=0;f.allow_node_splitting=false;f.node_type[2]=ALL_NODE;f.pv_dev[2]=0;f.stability_bound=s.stability_bound;
  Node n,m;node_init(&n,&s,0,1,18,2,NULL);n.height=1;n.slave[0]=&f;n.n_slave=1;
  node_init(&m,&f,20,21,17,f.movelist.n_moves,&n);m.height=2;Move *move=node_first_move(&m,&f.movelist);
  Thread w;if(!thread_create(&w,case_wait,&n))return 2;while(!ybwc_load(&n.is_waiting))relax(1);
  const bool lent=get_helper(&n,&m,move);relax(5);lock(&n);const bool during=(ybwc_load(&m.n_slave)>0);unlock(&n);
  while(ybwc_load(&m.n_slave)>0)relax(1);
  relax(20);lock(&n);n.n_slave=0;condition_broadcast(&n);unlock(&n);thread_join(w);node_free(&n);node_free(&m);s.n_child=f.n_child=0;
  printf("HELPLOCK lent %d, the node is free during the help: %d (1 expected)\n",lent,during);search_free(&f);search_free(&s);if(!lent||!during)return 2;}
 /* the list of the options: the depths of the sort under their names */
 else if(!strcmp(t,"dumpsort")){
  options.inc_sort_depth[PV_NODE]=1;options.inc_sort_depth[CUT_NODE]=2;options.inc_sort_depth[ALL_NODE]=3;if(!capture_begin(1))return 2;options_dump(stdout);char *out=capture_end();if(!out)return 2;
  const bool ok=strstr(out,"pv = 1, all = 3, cut = 2")!=NULL;free(out);printf("DUMPSORT names right: %d (1 expected)\n",ok);if(!ok)return 2;}
 /* the pondering searches the position it was launched for, also when its thread starts late */
 else if(!strcmp(t,"ponderlate")){
  init_engine(1);options.can_ponder=true;options.level=2;UI *ui=ui_new();Play *play=ui->play;play_init(play,&ui->book);play_new(play);Board b0=play->board,b1;board_next(&b0,37,&b1);
  search_cleanup(&play->search);lock(&play->ponder);play_ponder(play);relax(50);play->board=b1;play->player=WHITE;unlock(&play->ponder);thread_join(play->ponder.thread);play->ponder.launched=false;
  const bool right=board_equal(&play->ponder.board,&b0);printf("PONDERLATE the position of the start is searched: %d (1 expected)\n",right);play_free(play);ui_delete(ui);if(!right)return 2;}
 /* the position pondered is told when its search is set, not before */
 else if(!strcmp(t,"ponderready")){
  init_engine(1);options.can_ponder=true;options.level=20;UI *ui=ui_new();Play *play=ui->play;play_init(play,&ui->book);play_new(play);
  static const char *const game[2]={"--------------------------XXX------OX------X-------------------- O","--O-----OOOO-O--OOOXXO--OOXXXO--OXOXXO---XXXXO----XXX----------- X"};int early=0,seen=0;
  for(int i=0;i<300;++i){
   Board b;const int turn=board_set(&b,game[i&1]);play->board=b;play->player=turn;search_cleanup(&play->search); /* (no move is guessed: the position itself is pondered) */
   play_ponder(play);while(play->state==IS_PONDERING&&!play_is_pondered(play,&b))cpu_pause();
   if(play->state==IS_PONDERING){++seen;const int n=board_count_empties(&b);early+=!(play->search.movelist.n_moves==get_mobility(b.player,b.opponent)&&play->search.options.depth==MIN(LEVEL[20][n-1].depth+1,n));}
   play_stop_pondering(play);}
  printf("PONDERREADY position seen %d times of 300, before its search was set: %d (0 expected)\n",seen,early);play_free(play);ui_delete(ui);if(early||!seen)return 2;}
 /* the time lost to stop the pondering */
 else if(!strcmp(t,"ponderstop")){
  init_engine(1);options.can_ponder=true;options.level=60;UI *ui=ui_new();Play *play=ui->play;play_init(play,&ui->book);play_new(play);clock_t c0;long long least=1000;
  for(int i=0;i<40;++i){search_cleanup(&play->search);play_ponder(play);relax(30);c0=clock();play_stop_pondering(play);const long long lost=(long long)(clock()-c0)*1000/CLOCKS_PER_SEC;if(lost<least)least=lost;}
  printf("PONDERSTOP the fastest of 40 stops: %lld ms (less than 8 expected)\n",least);play_free(play);ui_delete(ui);if(least>=8)return 2;}
 /* a move does not take longer than what the clock has left; with 120 ms or more for each move left, 100 ms at least as before */
 else if(!strcmp(t,"lateclock")){
  init_engine(1);UI *ui=ui_new();Play *play=ui->play;play_init(play,&ui->book);play_new(play);options.play_type=EDAX_TIME_PER_GAME;options.time_ext=1;int bad=0;
  static const struct{int left,empties;long long least,most;}q[]={{40,20,1,20},{1,20,1,1},{150,1,40,140},{300,20,10,140},{1000,40,30,120},{1000,20,80,490},{3000,20,100,1490},{20000,40,100,5000}};
  for(int k=0;k<8;++k){
   play->board=late_board(q[k].empties);play->player=BLACK;play_adjust_time(play,q[k].left,0);search_set_board(&play->search,&play->board,BLACK);
#ifdef BEFORE_38
   play_set_search_time(play,&play->search);
#else
   play_set_search_time(play,&play->search,0);
#endif
   search_time_init(&play->search);const long long ms=play->search.time.extra;const bool good=q[k].least<=ms&&ms<=q[k].most;bad+=!good;
   printf("LATECLOCK %d ms left, %d empties: a search of %lld ms at most (%lld to %lld expected)\n",q[k].left,q[k].empties,ms,q[k].least,q[k].most);}
  play_free(play);ui_delete(ui);if(bad)return 2;}
 /* not enough memory: the command says so and ends, the book in memory and the file written before are kept */
 else if(!strcmp(t,"nomemory")){
  Search s;init_search(&s,1);Book k={0};if(!all_moves_book(&k,&s,7))return 2;
  Board start;board_init(&start);const unsigned nodes=k.n_nodes;Base games;char *e;char text[8]={0};long long n;int told=0;FILE *f=fopen("audit-nomemory.txt","wb");if(!f)return 2;
  fputs("F5D6C3D3C4F4F6\nF5F6E6F4E3C5C4\n",f);fclose(f);base_init(&games);if(!base_load(&games,"audit-nomemory.txt")||games.n_games!=2)return 2;
  if(!capture_begin(2))return 2;
  test_memory=20000;book_check_base(&k,&games);count_positions(&start,3,8);count_shapes(&start,3,8);
  test_memory=500000;book_check_base(&k,&games);count_positions(&start,3,8);count_shapes(&start,3,8);base_compare("audit-nomemory.txt","audit-nomemory.txt");
  test_memory=(size_t)-1;e=capture_end();for(const char *c=e;c&&(c=strstr(c,"not enough memory"))!=NULL;++c)++told;free(e);
  test_memory=1000000;n=book_deviate_export(&k,&start,NULL,3,2,30,"audit-nomemory.txt",BOOK_EXPORT_ALL);test_memory=(size_t)-1;
  f=fopen("audit-nomemory.txt","rb");if(f){if(fread(text,1,7,f)!=7)text[0]=0;fclose(f);}
  const bool kept=!strcmp(text,"F5D6C3D");const long long all=book_deviate_export(&k,&start,NULL,3,2,30,"audit-nomemory.txt",BOOK_EXPORT_ALL);
  printf("NOMEMORY told %d times of 7; book kept=%d; export without memory: %lld lines, the former file kept=%d (with memory: %lld lines)\n",told,k.n_nodes==nodes&&!k.failed,n,kept,all);
  base_free(&games);book_free(&k);search_free(&s);remove("audit-nomemory.txt");if(told!=7||n!=-1||!kept||all<100)return 2;}
 /* book feed-hash on a damaged book, where a pass follows a pass without end */
 else if(!strcmp(t,"feedcycle")){
  Search s;init_search(&s,1);Book k={0};if(!all_moves_book(&k,&s,3))return 2;
  Position *r=book_root(&k);Board root=r->board;Link pass={(signed char)r->score.value,PASS};if(position_add_link(r,&pass)==LINK_FAILED)return 2;
  book_feed_hash(&k,&root,&s);puts("FEEDCYCLE ended");book_free(&k);search_free(&s);}
#ifndef BEFORE_38
 /* book feed-hash on a large book: without memory for its marks, the book may still be learned; the nearest positions are in the hash table even if it is full */
 else if(!strcmp(t,"feedmemory")){
  Search s;init_search(&s,1);Book k={0};if(!all_moves_book(&k,&s,7))return 2;Board root=book_root(&k)->board;
  test_memory=1000;book_feed_hash_nearest(&k,&root,&s);test_memory=(size_t)-1;const bool usable=!k.failed;
  Position full;memset(&full,0,sizeof full);full.level=60;for(int i=0;i<40000;++i){full.board.player=(unsigned long long)rr()<<32|rr();full.board.opponent=((unsigned long long)rr()<<32|rr())&~full.board.player;position_feed_hash(&full,&full.board,NOMOVE,true,&s);}
  book_feed_hash_nearest(&k,&root,&s);
  static Board near_board[4096];int n=1,first=0,found=0;near_board[0]=root;
  for(int ply=0;ply<4;++ply){const int last=n;for(int i=first;i<last;++i){Position *p=book_probe(&k,near_board+i);MoveList l;Move *m;position_get_moves(p,near_board+i,&l);
   foreach_move(m,l){Board q=near_board[i];int j;board_update(&q,m);if(!book_probe(&k,&q))continue;for(j=0;j<n&&!board_equal(&q,near_board+j);++j);if(j==n&&n<4096)near_board[n++]=q;}}first=last;}
  for(int i=0;i<n;++i){HashData d;found+=hash_get_from_board(&s.hash_table,near_board+i,&d);}
  printf("FEEDMEMORY book usable=%d; %d of the %d nearest positions are in the hash table (%llu entries)\n",usable,found,n,(unsigned long long)s.hash_table.n_hash);
  book_free(&k);search_free(&s);if(!usable||n<30||found*10<n*9)return 2;} /* (a small table: how the positions share its places varies a little with the build) */
 /* GGS: a match that goes on after a new connection (no "+ match" line before its board), with moves that do not lead to its board */
 else if(!strcmp(t,"ggsjoin")){
  init_engine(1);options.can_ponder=false;UI *ui=ui_new();play_init(ui->play,&ui->book);play_init(ui->play+1,&ui->book);play_new(ui->play);play_new(ui->play+1);
  GGSClient *c=(GGSClient*)calloc(1,sizeof *c);if(!c)return 2;ui->ggs=c;c->me="edax";c->send_failed=true;GGSBoard *g=c->board;g->id=(char*)".12.0";g->player[0].name=(char*)"edax";g->player[1].name=(char*)"opp";g->match_type->is_rand=1;g->match_type->is_synchro=1;
  g->is_join=true;memset(g->board_init,'-',64);memcpy(g->board_init+27,"O*",2);memcpy(g->board_init+35,"*O",2);memcpy(g->board,g->board_init,64);g->turn_init='*';
  g->move_list_n=1;g->move_list[0]=0; /* a1: it cannot be played */
  memcpy(g->board+35,"***",3);g->turn='O'; /* after f5 */
  ui_ggs_join(ui);Board e;char b[80];sprintf(b,"%.64s O",g->board);board_set(&e,b);
  const bool same=board_equal(&e,&ui->play->board)&&ui->play->player==WHITE,known=c->is_playing&&!strcmp(c->playing_id,".12")&&c->match_on->match_type->is_rand;
  printf("GGSJOIN the board of GGS is played=%d; the match is known=%d (playing \"%s\")\n",same,known,c->playing_id);
  play_free(ui->play);play_free(ui->play+1);free(c);ui_delete(ui);if(!same||!known)return 2;}
#endif
 /* Cassio: a position that must pass, found again in the hash table; a search stopped at once gives no result of the position before */
 else if(!strcmp(t,"cassiopass")){
  init_engine(1);Engine *e=calloc(1,sizeof *e);e->search=engine_create_search();int n=0;
  for(int i=0;i<200000&&n<20;++i){
   Board b=late_board(4+i%6);if(ref_moves(b)==0)continue;Board p={b.opponent,b.player};if(ref_moves(p)!=0)continue;++n;
   char text[80];const int want=ref_solve(p,-65,65);Board o=late_board(6);while(ref_moves(o)==0)o=late_board(6);
   for(int k=0;k<3;++k){const int got=engine_endgame_search(e,board_to_string(&p,BLACK,text),-64,64,100);if(got!=want){printf("FAIL Cassio pass expected=%d actual=%d\n",want,got);return 2;}
    engine_endgame_search(e,board_to_string(&o,BLACK,text),-64,64,100);}}
  engine_free(e->search);free(e);printf("CASSIOPASS %d positions x 3 searches\n",n);if(!n)return 2;}
 else if(!strcmp(t,"cassiostop")){
  init_engine(1);Engine *e=calloc(1,sizeof *e);Search *s=e->search=engine_create_search();char text[80];Board a=late_board(12),b=late_board(20);int stale=0,n=0;long long (*const clock0)(void)=time_clock;time_clock=clock_of_calls;
  for(int i=0;i<20;++i){
   do{a=late_board(12);b=late_board(20);}while(ref_moves(a)==0||bit_count(ref_moves(b))<2);
   search_set_move_time(s,TIME_MAX);engine_midgame_search(e,board_to_string(&b,BLACK,text),-64,64,6,73);search_set_move_time(s,TIME_MAX);engine_endgame_search(e,board_to_string(&a,BLACK,text),-64,64,100);
   search_set_move_time(s,1);engine_endgame_search(e,board_to_string(&b,BLACK,text),-64,64,100);++n; /* (stopped after 100 readings of the clock) */
   stale+=(!(ref_moves(b)&x_to_bit(s->result->move))||(s->result->selectivity>=NO_SELECTIVITY&&s->result->depth>=12));}
  time_clock=clock0;engine_free(e->search);free(e);printf("CASSIOSTOP %d searches stopped at once: the result of the position before %d times (0 expected)\n",n,stale);if(stale)return 2;}
 /* GGS: a board whose rest comes late is not given up; a line that is no board still is */
 else if(!strcmp(t,"ggscut")){
  int ok=1;static const char *const who="|edax (1500) * 1:00/0:00/0:20\n|opp (1500) O 1:00/0:00/0:20\n",
   *const grid="|\n|   A B C D E F G H\n| 1 - - - - - - - - 1 \n| 2 - - - - - - - - 2 \n| 3 - - - - - - - - 3 \n| 4 - - - O * - - - 4 \n| 5 - - - * O - - - 5 \n| 6 - - - - - - - - 6 \n| 7 - - - - - - - - 7 \n| 8 - - - - - - - - 8 \n|   A B C D E F G H\n|\n|* to move\n";
  char text[3][2048];
  sprintf(text[0],"/os: update .7.0 s8r14 K?\n| 1: F5/0.00/1.00\n%s%s",who,grid);
  sprintf(text[1],"/os: join .7.0 s8r14 K?\n|0\n|move 0 --\n%s%s",who,grid);
  sprintf(text[2],"/os: join .7.0 s8r14 K?\n|2\n%s%s|  1: F5/0.00/1.00\n|  2: D6/0.00/1.00\n%s%s",who,grid,who,grid);
  for(int k=0;k<3;++k){
   GGSEvent e={0};Text x;GGSBoard board={0};lock_init(&e);e.loop=true;e.time=real_clock()-60000;
   e.buffer=(char*)calloc(1,4096);strcpy(e.buffer,text[k]);strcpy(e.buffer+strlen(e.buffer)-1,"  \t\r\n");
   text_init(&x);
   if(!ggs_event_peek(&e,&x)||!ggs_board(&board,&x)){printf("GGSCUT %d not taken with blanks at its end\n",k);ok=0;}
   text_free(&x);free(e.buffer);lock_free(&e);
  }
  for(int k=0;k<3;++k){
   const int size=(int)strlen(text[k]);int lines=0,early=0,lost=0;
   for(int cut=1;cut<size;++cut){
    if(text[k][cut-1]!='\n')continue; /* cut after each line */
    ++lines;GGSEvent e;memset(&e,0,sizeof e);lock_init(&e);e.loop=true;e.time=real_clock()-60000;e.buffer=(char*)calloc(1,4096);memcpy(e.buffer,text[k],cut);
    Text x;text_init(&x);GGSBoard board;memset(&board,0,sizeof board);
    if(ggs_event_peek(&e,&x)){++early;text_free(&x);}
    strcat(e.buffer,text[k]+cut);strcat(e.buffer,"READY\n");
    if(!ggs_event_peek(&e,&x)||!ggs_board(&board,&x))++lost;
    text_free(&x);free(e.buffer);lock_free(&e);}
   printf("GGSCUT board %d cut after each of %d lines: given up %d, not read %d (0 expected)\n",k,lines,early,lost);ok=ok&&!early&&!lost;}
  {GGSEvent e;memset(&e,0,sizeof e);lock_init(&e);e.loop=true;e.time=real_clock()-60000;e.buffer=(char*)calloc(1,4096);strcpy(e.buffer,"/os: open 1\n");Text x;text_init(&x);
   const bool told=ggs_event_peek(&e,&x);printf("GGSCUT another message without a next line: told=%d (1 expected)\n",told);ok=ok&&told;text_free(&x);free(e.buffer);lock_free(&e);}
  if(!ok)return 2;}
 else return case_after_38(t);
 return 0;
}

/*
 * oldbook: book files as the former versions wrote them, made here byte by byte (not by the functions of the book), with the values
 * at the ends of what each field holds: counts around 8, 16 and 32 bits, scores and link scores of a whole byte, levels 0 to 60 with
 * the progress marks, 0 to 34 links. Each one is read as it is and saved again with the same bytes (but the date), with 1 and 8 threads,
 * whatever the order of its positions; merged into another book, it gives the same book with 1 and 8 threads.
 */
typedef struct OldPosition { Board board; unsigned int count[4]; signed char value,lower,upper; unsigned char level,marks,n_link; unsigned char links[2*34],leaf[2]; } OldPosition;
#ifdef BEFORE_38
static void position_get_counts_n(const Position *p,const Book *b,unsigned int n[4]){(void)b;n[0]=p->n_wins;n[1]=p->n_draws;n[2]=p->n_losses;n[3]=p->n_lines;}
#endif
static bool old_write(const char *name,const OldPosition *p,const unsigned int n,const int twist)
{
	const unsigned char date[8]={0xEA,0x07,3,4,5,6,7,0}; /* (2026, March 4, 5:06:07) */
	const int settings[5]={18,22,2,1,1};
	unsigned char *o=(unsigned char*)malloc(64+(size_t)n*(40+2*35)),*q=o;
	unsigned int i;
	FILE *f;
	bool ok;
#define OLD(v,size) (memcpy(q,v,size),q+=(size))
	if(!o)return false;
	OLD("XADEKOOB\4\4",10);OLD(date,8);OLD(settings,20);OLD(&n,4); /* (release 4: Edax 4.4) */
	for(i=0;i<n;++i,++p){
		const unsigned char level=(unsigned char)(p->level|p->marks<<6);
		const short v[3]={p->value,p->lower,p->upper};
		OLD(&p->board.player,8);OLD(&p->board.opponent,8);OLD(p->count,16);OLD(v,6);OLD(&p->n_link,1);OLD(&level,1);OLD(p->links,2*(size_t)p->n_link);OLD(p->leaf,2);
	}
#undef OLD
	if(twist==1)--q; /* cut */
	if(twist==2)*q++=0; /* a byte more */
	f=fopen(name,"wb");
	ok=f&&fwrite(o,1,(size_t)(q-o),f)==(size_t)(q-o);
	if(f&&fclose(f)!=0)ok=false;
	free(o);
	return ok;
}
/* the same bytes, but the release and the date (those of the save) */
static bool old_same(const char *a,const char *b)
{
	FILE *f=fopen(a,"rb"),*g=fopen(b,"rb");
	long i=0;
	int x=0,y=0;
	if(f&&g)do{x=getc(f);y=getc(g);if(x!=y&&(i<9||i>17))break;++i;}while(x!=EOF&&y!=EOF);
	if(f)fclose(f);
	if(g)fclose(g);
	return f&&g&&x==EOF&&y==EOF;
}
static bool files_equal(const char *a,const char *b)
{
	FILE *f=fopen(a,"rb"),*g=fopen(b,"rb");
	int x=0,y=0;
	if(f&&g)do{x=getc(f);y=getc(g);if(x!=y)break;}while(x!=EOF&&y!=EOF);
	if(f)fclose(f);
	if(g)fclose(g);
	return f&&g&&x==EOF&&y==EOF;
}
typedef struct ExtractStackArg { Book *book; const char *file; bool ok; } ExtractStackArg;
#ifdef _WIN32
static DWORD WINAPI extract_stack_worker(LPVOID v)
{
	ExtractStackArg *a=(ExtractStackArg*)v;
	a->ok=book_extract_all(a->book,a->file);
	return 0;
}
#endif
static int case_after_38(const char *t)
{
 if(!strcmp(t,"badpass")){
  int line[]={F5,F4,C3,D6,PASS,D3};Board b;Book k={0};Base games;
  board_init(&b);book_init(&k);board_next(&b,F5,&b);
  for(int i=1;i<=5;i++){
   Position p;position_init(&p);p.board=b;p.level=10;
   if(i==5){p.leaf.move=D3;p.leaf.score=0;}
   else {Link l={0,(unsigned char)line[i]};position_add_link(&p,&l);}
   position_unique(&p);if(book_add(&k,&p)<=0)return 2;
   if(line[i]==PASS)board_pass(&b);else board_next(&b,line[i],&b);
  }
  remove("audit-badpass.txt");base_init(&games);
  int ok=book_extract_all(&k,"audit-badpass.txt")&&base_load(&games,"audit-badpass.txt")&&games.n_games==1;
  for(int i=0;ok&&i<5;i++)ok=games.game[0].move[i]==(i<4?line[i]:NOMOVE);
  base_free(&games);book_free(&k);remove("audit-badpass.txt");return ok?0:2;
 }
 if(!strcmp(t,"poswrite")){
  Game g;Base b;int ok=1;FILE *f;game_init(&g);text_to_game("f5d6",&g);base_init(&b);base_append(&b,&g);
  options.n_task=1;
  for(int i=0;i<2;i++){
   OPEN(f,"audit-position","wb");fputs("keep",f);fclose(f);
   if(i){test_memory=1000;fail_close=1;base_to_FEN(&b,59,"audit-position");test_memory=(size_t)-1;}
   else {fail_write=1;base_to_problem(&b,59,"audit-position");}
   if(fail_close||fail_write)ok=0;
   OPEN(f,"audit-position","rb");if(fgetc(f)!='k')ok=0;fclose(f);remove("audit-position");
  }
  base_free(&b);return ok?0:2;
 }
 if(!strcmp(t,"jouread")||!strcmp(t,"playeroom")){
  Base b;Game g;int ok;game_init(&g);text_to_game("f5d6",&g);strcpy(g.name[0],"alpha");strcpy(g.name[1],"beta");
  base_init(&b);base_append(&b,&g);remove("WTHOR.JOU");remove("audit-j.wtb");
  if(!strcmp(t,"jouread")){
   if(!base_save(&b,"audit-j.wtb"))return 2;
   fail_jou=1;ok=!base_save(&b,"audit-j.wtb")&&!fail_jou;
   remove("WTHOR.JOU");if(base_replace(&b,"audit-j.wtb")||file_exists("WTHOR.JOU"))ok=0;
  }else{
   fail_player=1;ok=!base_save(&b,"audit-j.wtb")&&!fail_player&&!file_exists("audit-j.wtb")&&!file_exists("WTHOR.JOU");
  }
  base_free(&b);remove("WTHOR.JOU");remove("audit-j.wtb");return ok?0:2;
 }
 if(!strcmp(t,"canreplace")){ /* before a long computation: games of a .wtb file cannot be written back without WTHOR.JOU */
  FILE *f;int ok;remove("WTHOR.JOU");ok=!base_can_replace("audit-c.wtb")&&base_can_replace("audit-c.ggf");
  f=fopen("WTHOR.JOU","wb");if(!f)return 2;fclose(f);ok=ok&&base_can_replace("audit-c.wtb");
  remove("WTHOR.JOU");return ok?0:2;
 }
 if(!strcmp(t,"stalewriter")){ /* a temporary file left by a program that was stopped does not keep the games from being saved; one being written does */
  Base b;Game g;FILE *f;int ok;game_init(&g);text_to_game("f5d6",&g);base_init(&b);base_append(&b,&g);remove("audit-stale.txt");
  f=fopen("audit-stale.txt.writing","wb");if(!f)return 2;fputs("left",f);fclose(f);
  ok=!base_save(&b,"audit-stale.txt")&&file_exists("audit-stale.txt.writing"); /* written just now: perhaps by another program */
  {struct utimbuf u;u.actime=u.modtime=time(NULL)-3600;if(utime("audit-stale.txt.writing",&u)!=0)return 2;}
  ok=ok&&base_save(&b,"audit-stale.txt")&&file_exists("audit-stale.txt")&&!file_exists("audit-stale.txt.writing");
  BaseWriter *w=base_writer_open("audit-stale.txt");
  if(!w||base_save(&b,"audit-stale.txt")||!file_exists("audit-stale.txt.writing"))ok=0;
  if(w)base_writer_abort(w);
  if(file_exists("audit-stale.txt.writing")||!base_save(&b,"audit-stale.txt"))ok=0;
  base_free(&b);remove("audit-stale.txt");remove("audit-stale.txt.writing");return ok?0:2;
 }
 if(!strcmp(t,"edaxifykeep")){ /* base edaxify: a write that fails leaves both files as they were */
  Base b;Game g;int ok=1;long n[2]={0,0};char *was[2]={NULL,NULL};const char *name[2]={"audit-e.wtb","WTHOR.JOU"};
  game_init(&g);text_to_game("f5d6",&g);strcpy(g.name[0],"alpha");strcpy(g.name[1],"beta");base_init(&b);base_append(&b,&g);
  remove(name[0]);remove(name[1]);if(!base_save(&b,name[0]))return 2;
  for(int round=0;round<3;++round){
   if(round){WthorBase w;if(!wthor_load(&w,name[0]))ok=0;if(round==1)fail_write=1; else fail_close=1;if(wthor_save(&w,name[0]))ok=0;wthor_free(&w);} /* (what edaxify does: the read, then the write) */
   if(fail_write||fail_close){ok=0;fail_write=fail_close=0;}
   for(int i=0;i<2;++i){
    FILE *f;OPEN(f,name[i],"rb");fseek(f,0,SEEK_END);const long m=ftell(f);rewind(f);char *now=(char*)malloc(m+1);if(fread(now,1,m,f)!=(size_t)m)ok=0;fclose(f);
    if(!round){n[i]=m;was[i]=now;}else{if(m!=n[i]||memcmp(now,was[i],m))ok=0;free(now);}
   }
   if(file_exists("audit-e.wtb.writing")||file_exists("WTHOR.JOU.writing"))ok=0;
  }
  wthor_edaxify(name[0]);
  {Base c;base_init(&c);if(!base_load(&c,name[0])||c.n_games!=1)ok=0;base_free(&c);}
  free(was[0]);free(was[1]);base_free(&b);remove(name[0]);remove(name[1]);return ok?0:2;
 }
 if(!strcmp(t,"samewriter")){
  Base b;int ok=1;base_init(&b);
  const char *names[]={"audit-s.txt","audit-s.wtb"};
  for(int i=0;i<2;i++){
   const char *name=names[i];remove(name);
   BaseWriter *a=base_writer_open(name),*second=base_writer_open(name);
   if(!a||second||base_replace(&b,name))ok=0;
   base_writer_abort(second);
   if(i && base_save(&b,"audit-other.wtb"))ok=0;
   base_writer_abort(a);
   if(!base_save(&b,name))ok=0;remove(name);
  }
  remove("audit-other.wtb");remove("WTHOR.JOU");base_free(&b);return ok?0:2;
 }
 if(!strcmp(t,"bookswap")){
  Book a={0},b={0};Search search;init_search(&search,1);
  if(!all_moves_book(&a,&search,7)||!book_save(&a,"audit-first.dat"))return 2;
  const unsigned long long before=book_fingerprint(&a);
  book_root(&a)->score.value=55;
  if(!book_save(&a,"audit-second.dat")||before==book_fingerprint(&a))return 2;
  options.n_task=4;swap_open=2;
  int ok=book_load(&b,"audit-first.dat")&&!swap_open&&book_fingerprint(&b)==before;
  book_free(&a);book_free(&b);search_free(&search);remove("audit-first.dat");remove("audit-second.dat");return ok?0:2;
 }
#ifdef _WIN32
 if(!strcmp(t,"headerflush")){
  Book b={0};FILE *f;book_init(&b);options.n_task=4;
  OPEN(f,"audit-flush.dat","wb");fputs("keep",f);fclose(f);
  b.n_nodes=BOOK_WRITE_BLOCKS*BOOK_BLOCK_SIZE/44;fail_header=1;
  int ok=!book_save(&b,"audit-flush.dat")&&!fail_header;
  OPEN(f,"audit-flush.dat","rb");if(fgetc(f)!='k')ok=0;fclose(f);
  b.n_nodes=0;book_free(&b);remove("audit-flush.dat");return ok?0:2;
 }
#endif
 /* 1. book save with several threads falls back to BookStream when block buffers cannot be allocated */
 if(!strcmp(t,"saveoom")){
  Search s;init_search(&s,1);Book k={0};if(!all_moves_book(&k,&s,7))return 2;
  options.n_task=1;if(!book_save(&k,"audit-saveoom-ref.dat"))return 2;
  options.n_task=4;
  test_memory=1000000;const bool ok_mem=book_save(&k,"audit-saveoom-mem.dat");test_memory=(size_t)-1;
  const bool same_mem=ok_mem&&old_same("audit-saveoom-ref.dat","audit-saveoom-mem.dat");
  int ok_fail=1,tested=0;
  for(int fail=2;fail<=5;++fail){
   remove("audit-saveoom-fail.dat");
   test_alloc_fail=fail;const bool ok=book_save(&k,"audit-saveoom-fail.dat");const bool hit=(test_alloc_fail<0);test_alloc_fail=-1;
   if(!hit)break;
   ++tested;if(!ok||!old_same("audit-saveoom-ref.dat","audit-saveoom-fail.dat"))ok_fail=0;
  }
  options.n_task=1;
  printf("SAVEOOM nodes=%u low_mem=%d same=%d alloc_fail_points=%d ok=%d\n",k.n_nodes,ok_mem,same_mem,tested,ok_fail);
  book_free(&k);search_free(&s);
  remove("audit-saveoom-ref.dat");remove("audit-saveoom-mem.dat");remove("audit-saveoom-fail.dat");
  if(!same_mem||!ok_fail||!tested)return 2;}
 /* 2. book_counts_put out of memory does not terminate the process (book_load, book_negamax, book_fix_unique_boards) */
 else if(!strcmp(t,"countsoom")){
  Search s;init_search(&s,1);int ok=1;
  /* book_load with counts >= 255: failing each allocation in turn returns false instead of fatal_error */
  OldPosition op={0};board_init(&op.board);op.count[0]=300;op.count[3]=300;op.level=10;op.leaf[1]=F5;
  if(!old_write("audit-countsoom.dat",&op,1,0))return 2;
  int load_tested=0;
  for(int fail=0;fail<60;++fail){
   Book b={0};options.n_task=1;
   if(!capture_begin(2))return 2;
   test_alloc_fail=fail;const bool loaded=book_load(&b,"audit-countsoom.dat");const bool hit=(test_alloc_fail<0);test_alloc_fail=-1;
   char *err=capture_end();free(err);
   book_free(&b);
   if(!hit)break;
   ++load_tested;
   if(loaded)ok=0; /* at least one allocation failed; loaded book would be incomplete unless optional alloc failed */
  }
  /* note: book_load may still succeed if an optional allocation (pool) failed; verify no crash and last normal load works */
  ok=1;
  {Book b={0};if(!book_load(&b,"audit-countsoom.dat")||b.n_nodes!=1)ok=0;book_free(&b);}
  remove("audit-countsoom.dat");
  /* book_negamax (1 and 4 threads): OOM on BookCounts and on CountsTable.entry */
  Book k={0};if(!all_moves_book(&k,&s,5))return 2;
  unsigned int root_c[4];position_get_counts_n(book_root(&k),&k,root_c);
  if(root_c[3]<255){printf("COUNTSOOM root lines %u < 255\n",root_c[3]);book_free(&k);search_free(&s);return 2;}
  for(int mode=0;mode<3;++mode){
   Position *p;PositionArray *a;Book *bp=&k;
   book_counts_free(&k);foreach_position(p,a,bp)memset(p->count,0,4);
   if(mode==2){/* BookCounts already allocated (all tables empty), fail CountsTable.entry */
    unsigned int dummy[4]={300,0,0,300};Board b0={1,2};
    if(!book_counts_put(&k,&b0,dummy))return 2;
    book_counts_erase(&k,&b0);
    for(int ti=0;ti<BOOK_COUNTS_TABLES;++ti){free(k.counts->table[ti].entry);k.counts->table[ti].entry=NULL;k.counts->table[ti].size=k.counts->table[ti].n=0;}
   }
   k.failed=false;options.n_task=(mode==1?4:1);
   if(!capture_begin(2))return 2;
   test_memory=100;book_negamax(&k);test_memory=(size_t)-1;
   char *err=capture_end();free(err);
   int bad_get=0;
   foreach_position(p,a,bp){unsigned int c[4];position_get_counts_n(p,&k,c);if(position_counts_in_table(p))++bad_get;}
   printf("COUNTSOOM negamax mode=%d failed=%d bad_get=%d\n",mode,k.failed,bad_get);
   if(!k.failed||bad_get)ok=0;
   k.failed=false;
   FILE *f;OPEN(f,"audit-countsoom.dat","wb");fputs("keep",f);fclose(f);
   if(book_save(&k,"audit-countsoom.dat")||book_save_to(&k,"audit-countsoom.dat",true))ok=0;
   OPEN(f,"audit-countsoom.dat","rb");if(fgetc(f)!='k')ok=0;fclose(f);remove("audit-countsoom.dat");
  }
  options.n_task=1;book_free(&k);search_free(&s);
  printf("COUNTSOOM load_tested=%d ok=%d\n",load_tested,ok);
  if(!ok||load_tested<3)return 2;}
 /* 3. ggs_next_match_told stops at end of line and only compares the two player names */
 else if(!strcmp(t,"ggsnext")){
  GGSEvent e;memset(&e,0,sizeof e);e.playing_id=".11";
  static const struct{const char *me,*buf;bool want;}c[]={
   {"edax","/os: + match .12 1800 alice 1900 bob 8 R  \r\nedax\r\n",false},
   {"edax","/os: + match .12 1800 alice  \r\nedax\r\n",false},
   {"edax","/os: + match  \r\n.12 1800 edax 1900 bob 8 R\r\n",false},
   {"R","/os: + match .12 1800 alice 1900 bob 8 R\r\n",false},
   {"8","/os: + match .12 1800 alice 1900 bob 8 R\r\n",false},
   {"1800","/os: + match .12 1800 alice 1900 bob 8 R\r\n",false},
   {"edax","/os: + match .11 1800 edax 1900 bob 8 R\r\n",false},
   {"edax","/os: + match .12 1800 edax 1900 bob 8 R\r\n",true},
   {"edax","/os: + match .12 1800 alice 1900 edax 8 R\r\n",true},
  };
  int bad=0;
  for(int i=0;i<(int)(sizeof c/sizeof *c);++i){
   e.me=c[i].me;e.buffer=(char*)c[i].buf;
   const bool got=ggs_next_match_told(&e);
   if(got!=c[i].want){printf("GGSNEXT case %d me=%s got=%d want=%d\n",i,c[i].me,got,c[i].want);++bad;}
  }
  printf("GGSNEXT checked %d cases, bad=%d (0 expected)\n",(int)(sizeof c/sizeof *c),bad);
  if(bad)return 2;}
 /* 4. book_export on an empty or sparse book must not call fwrite(NULL, 1, 0, f) */
 else if(!strcmp(t,"exportempty")){
  Book b={0};book_init(&b);options.n_task=4;
  test_fwrite_null=0;
  book_export(&b,"audit-exportempty.txt");
  const int null_empty=test_fwrite_null;
  /* sparse book with 1 position */
  Position p;position_init(&p);board_init(&p.board);p.level=10;p.leaf.move=F5;p.leaf.score=0;
  if(book_add(&b,&p)<=0)return 2;
  test_fwrite_null=0;
  book_export(&b,"audit-exportempty.txt");
  const int null_one=test_fwrite_null;
  FILE *f=fopen("audit-exportempty.txt","rb");char buf[256]={0};
  if(f){fread(buf,1,sizeof buf-1,f);fclose(f);}
  const bool has_depth=strstr(buf,"% depth ")!=NULL;
  options.n_task=1;book_free(&b);remove("audit-exportempty.txt");
  printf("EXPORTEMPTY fwrite_null empty=%d one=%d has_depth=%d\n",null_empty,null_one,has_depth);
  if(null_empty||null_one||!has_depth)return 2;}
 /* 5. lzcnt_u32(0) / lzcnt_u64(0) defined for 0, including ARM __ARM_FEATURE_CLZ without __ARM_ACLE >= 110 */
 else if(!strcmp(t,"armclz")){
  int ok=(lzcnt_u32(0)==32&&lzcnt_u32(1)==31&&lzcnt_u32(0x80000000u)==0
   &&lzcnt_u64(0)==64&&lzcnt_u64(1)==63&&lzcnt_u64(1ULL<<63)==0
   &&bit_width(0)==0&&bit_width(1)==1&&bit_width(0x80000000u)==32);
  /* check the actual src/bit.h ARM_FEATURE_CLZ branch: must not expand lzcnt_u32/64 directly to __builtin_clz(x) without zero guard */
  FILE *f=fopen("src/bit.h","rb");
  if(!f){puts("ARMCLZ cannot open src/bit.h");return 2;}
  fseek(f,0,SEEK_END);long sz=ftell(f);rewind(f);char *src=(char*)malloc((size_t)sz+1);
  if(!src){fclose(f);return 2;}
  sz=(long)fread(src,1,(size_t)sz,f);src[sz]=0;fclose(f);
  const char *arm=strstr(src,"defined(__ARM_FEATURE_CLZ)");
  bool arm_unsafe=true,has_safe_else=false;
  if(arm){
   const char *end=strstr(arm,"#if defined(__BMI__)");
   if(end){
    char *blk=(char*)malloc((size_t)(end-arm)+1);
    memcpy(blk,arm,(size_t)(end-arm));blk[end-arm]=0;
    const bool direct_clz32=strstr(blk,"#define\tlzcnt_u32(x)\t__builtin_clz(x)")!=NULL||strstr(blk,"#define lzcnt_u32(x) __builtin_clz(x)")!=NULL;
    const bool direct_clz64=strstr(blk,"#define\tlzcnt_u64(x)\t__builtin_clzll(x)")!=NULL||strstr(blk,"#define lzcnt_u64(x) __builtin_clzll(x)")!=NULL;
    arm_unsafe=direct_clz32||direct_clz64;
    has_safe_else=strstr(blk,"x ? __builtin_clz(x) : 32")!=NULL&&strstr(blk,"x ? __builtin_clzll(x) : 64")!=NULL;
    free(blk);
   }
  }
  free(src);
  printf("ARMCLZ runtime_ok=%d arm_unsafe=%d safe_else=%d\n",ok,arm_unsafe,has_safe_else);
  if(!ok||arm_unsafe||!has_safe_else)return 2;}
 /* 6. book extract all: illegal PASS link caught, and small-stack / heap frame */
 else if(!strcmp(t,"extractpass")){
  int ok=1;
  /* A: illegal PASS from a position that has legal moves (after F5, white can move, so PASS is illegal) */
  {Book k={0};book_init(&k);Board b0,b1,b2;board_init(&b0);board_next(&b0,F5,&b1);b2=b1;board_pass(&b2);
   /* pick a move legal in b2 (black) that is NOT legal in b1 (white) */
   unsigned long long m1=board_get_moves(&b1),m2=board_get_moves(&b2),only2=m2&~m1;
   if(!only2)return 2;
   const int bad_x=first_bit(only2);
   Position p;position_init(&p);p.board=b1;p.level=10;Link pl={0,PASS};position_add_link(&p,&pl);position_unique(&p);
   if(book_add(&k,&p)<=0)return 2;
   position_init(&p);p.board=b2;p.level=10;p.leaf.move=(unsigned char)bad_x;p.leaf.score=0;position_unique(&p);
   if(book_add(&k,&p)<=0)return 2;
   remove("audit-extractpass.txt");
   if(!book_extract_all(&k,"audit-extractpass.txt"))ok=0;
   Base base;base_init(&base);
   if(!base_load(&base,"audit-extractpass.txt")||base.n_games!=1||base.game[0].move[0]!=F5||base.game[0].move[1]!=NOMOVE){
    printf("EXTRACTPASS A: games=%d move0=%d move1=%d (expected 1, F5=%d, NOMOVE=%d)\n",base.n_games,base.n_games?base.game[0].move[0]:-1,base.n_games?base.game[0].move[1]:-1,F5,NOMOVE);
    ok=0;
   }
   base_free(&base);book_free(&k);remove("audit-extractpass.txt");}
  /* B: deep line (55+ plies) on a 64 KB stack thread + OOM when allocating ExtractFrame */
  {Book k={0};book_init(&k);Board b;board_init(&b);board_next(&b,F5,&b);
   int depth=0;
   for(int ply=0;ply<58;++ply){
    unsigned long long m=board_get_moves(&b);int x;
    if(!m){Board pb=b;board_pass(&pb);if(!board_get_moves(&pb))break;x=PASS;}
    else x=first_bit(m);
    Position p;position_init(&p);p.board=b;p.level=10;Link l={0,(unsigned char)x};position_add_link(&p,&l);position_unique(&p);
    if(book_add(&k,&p)<=0)break;
    board_next(&b,x,&b);++depth;
   }
   /* OOM for ExtractFrame must return false and keep the existing file */
   FILE *f=fopen("audit-extractpass.txt","wb");if(!f)return 2;fputs("KEEP\n",f);fclose(f);
   if(!capture_begin(2))return 2;
   test_memory=10000;const bool oom_ok=book_extract_all(&k,"audit-extractpass.txt");test_memory=(size_t)-1;
   char *err=capture_end();free(err);
   char keep[16]={0};f=fopen("audit-extractpass.txt","rb");if(f){fread(keep,1,5,f);fclose(f);}
   if(oom_ok||strcmp(keep,"KEEP\n")!=0){printf("EXTRACTPASS OOM ok=%d keep=\"%s\"\n",oom_ok,keep);ok=0;}
   remove("audit-extractpass.txt");
   /* small stack thread (64 KB) */
#ifdef _WIN32
   ExtractStackArg arg={&k,"audit-extractpass.txt",false};
   HANDLE th=CreateThread(NULL,65536,extract_stack_worker,&arg,STACK_SIZE_PARAM_IS_A_RESERVATION,NULL);
   if(!th)return 2;
   WaitForSingleObject(th,INFINITE);CloseHandle(th);
   if(!arg.ok){printf("EXTRACTPASS small stack failed (depth=%d)\n",depth);ok=0;}
#else
   if(!book_extract_all(&k,"audit-extractpass.txt"))ok=0;
#endif
   Base base;base_init(&base);
   if(!base_load(&base,"audit-extractpass.txt")||base.n_games!=1){printf("EXTRACTPASS deep games=%d\n",base.n_games);ok=0;}
   base_free(&base);book_free(&k);remove("audit-extractpass.txt");
   printf("EXTRACTPASS depth=%d ok=%d\n",depth,ok);}
  if(!ok)return 2;}
 /* 7a. book_check_base OOM on even (symmetric) boards must not fatal_error */
 else if(!strcmp(t,"checkbaseoom")){
  Search s;init_search(&s,1);Book k={0};if(!all_moves_book(&k,&s,3))return 2;
  Base games;Game g;base_init(&games);
  game_init(&g);text_to_game("f5d6c3d3c4",&g);base_append(&games,&g);
  game_init(&g);text_to_game("f5f6e6f4e3",&g);base_append(&games,&g);
  const unsigned nodes=k.n_nodes;int tested=0;
  for(int fail=0;fail<200;++fail){
   if(!capture_begin(2))return 2;
   test_alloc_fail=fail;book_check_base(&k,&games);const bool hit=(test_alloc_fail<0);test_alloc_fail=-1;
   char *err=capture_end();free(err);
   if(!hit)break;
   ++tested;
  }
  /* normal run still prints expected counts */
  book_verbose=true;
  if(!capture_begin(1))return 2;
  book_check_base(&k,&games);
  char *out=capture_end();
  book_verbose=false;
  const bool good_out=out&&strstr(out,"Positions :")!=NULL;
  free(out);
  printf("CHECKBASEOOM tested=%d nodes_kept=%d good_out=%d\n",tested,k.n_nodes==nodes&&!k.failed,good_out);
  base_free(&games);book_free(&k);search_free(&s);
  if(tested<4||k.n_nodes!=nodes||!good_out)return 2;}
 /* 7b. base_to_problem / base_to_FEN OOM must fall back without fatal_error */
 else if(!strcmp(t,"baseposoom")){
  Base games;Game g;base_init(&games);
  game_init(&g);text_to_game("f5d6c3d3c4f4f6f3e6",&g);base_append(&games,&g);
  game_init(&g);text_to_game("f5f6e6f4e3c5c4e7f7",&g);base_append(&games,&g);
  options.n_task=1;
  base_to_problem(&games,54,"audit-pos-ref.obf");
  base_to_FEN(&games,54,"audit-fen-ref.fen");
  int ok=1;
  for(int tasks=1;tasks<=4;tasks+=3){
   options.n_task=tasks;
   test_memory=1000;
   base_to_problem(&games,54,"audit-pos-oom.obf");
   base_to_FEN(&games,54,"audit-fen-oom.fen");
   test_memory=(size_t)-1;
   if(!files_equal("audit-pos-ref.obf","audit-pos-oom.obf")||!files_equal("audit-fen-ref.fen","audit-fen-oom.fen"))ok=0;
  }
  options.n_task=1;base_free(&games);
  remove("audit-pos-ref.obf");remove("audit-pos-oom.obf");remove("audit-fen-ref.fen");remove("audit-fen-oom.fen");
  printf("BASEPOSOOM ok=%d\n",ok);
  if(!ok)return 2;}
 else return 1;
 return 0;
}
static int old_book_test(void)
{
	static const unsigned int edge[]={0,1,2,127,128,253,254,255,256,257,16383,16384,65533,65534,65535,65536,65537,2097151,2097152,0x7fffffff,0x80000000u,0xfffffffeu,0xffffffffu};
	const int n_edge=(int)(sizeof edge/sizeof *edge);
	int bad=0,n_cur=1,n_next,refused=0,ply,i,k,order,threads;
	unsigned int n=0,j,*first=(unsigned int*)calloc(65537,sizeof *first);
	Board *cur=(Board*)malloc(sizeof(Board)),*next;
	OldPosition *p=(OldPosition*)calloc(200000,sizeof *p),*sorted;
	Book seen={0};
	unsigned long long print[2]={0};
	options.verbosity=0;
	/* every position up to ply 8 (unique boards) */
	book_init(&seen);board_init(cur);
	for(ply=0;ply<=8;++ply){next=(Board*)malloc((size_t)n_cur*MAX_MOVE*sizeof(Board));n_next=0;
		for(i=0;i<n_cur;++i){Board u;Position q;board_unique(cur+i,&u);if(book_probe(&seen,&u))continue;position_init(&q);q.board=u;if(book_add(&seen,&q)<=0||n==200000)return 2;p[n++].board=u;
			if(ply<8){unsigned long long m=board_get_moves(&u);int x;foreach_bit(x,m)board_next(&u,x,next+n_next++);}}
		free(cur);cur=next;n_cur=n_next;}
	free(cur);book_free(&seen);
	for(j=0;j<n;++j){OldPosition *q=p+j;
		for(k=0;k<4;++k)q->count[k]=j%5==4?rr()%200:edge[(j*(2*k+1)+j/n_edge*k)%n_edge];
		q->value=(signed char)((int)(j%255)-127);q->lower=(signed char)((int)(j*7%255)-127);q->upper=(signed char)((int)(j*11%255)-127);
		q->level=(unsigned char)(j%61);q->marks=(unsigned char)(j/61%4);q->n_link=(unsigned char)(j%3?j%6:j%35);
		q->leaf[1]=q->n_link==34?NOMOVE:(unsigned char)(j%66);q->leaf[0]=(unsigned char)(j%256);
		for(k=0;k<q->n_link;++k){q->links[2*k]=(unsigned char)rr();q->links[2*k+1]=(unsigned char)((j+k*3)%65);}}
	/* in the order of the buckets of the book (the one that a save gives), then in another one */
	sorted=(OldPosition*)malloc(n*sizeof *p);
	for(j=0;j<n;++j)++first[(board_get_hash_code(&p[j].board)&65535)+1];
	for(i=0;i<65536;++i)first[i+1]+=first[i];
	for(j=0;j<n;++j)sorted[first[board_get_hash_code(&p[j].board)&65535]++]=p[j];
	if(!old_write("audit-old-a.dat",sorted,n,0)||!old_write("audit-old-b.dat",p,n,0))return 2;
	for(order=0;order<2;++order)for(threads=1;threads<=8;threads+=7){Book b={0};
		options.n_task=threads;
		if(!book_load(&b,order?"audit-old-b.dat":"audit-old-a.dat")){printf("OLDBOOK order %d threads %d: not loaded\n",order,threads);++bad;continue;}
		if(b.n_nodes!=n||b.options.level!=18||b.options.n_empties!=22)++bad;
		for(j=0;j<n;++j){const OldPosition *q=p+j;const Position *r=book_probe(&b,&q->board);unsigned int c[4];
			if(!r){++bad;continue;}
			position_get_counts_n(r,&b,c);
			if(memcmp(c,q->count,16)||r->score.value!=q->value||r->score.lower!=q->lower||r->score.upper!=q->upper||r->level!=q->level||r->marks!=q->marks||r->n_link!=q->n_link
			 ||(q->n_link&&memcmp(position_links(r),q->links,2*(size_t)q->n_link))||(unsigned char)r->leaf.score!=q->leaf[0]||r->leaf.move!=q->leaf[1])++bad;}
		if(!book_save(&b,"audit-old-c.dat"))++bad;
		book_free(&b);
		if(order==0){if(!old_same("audit-old-c.dat","audit-old-a.dat")){printf("OLDBOOK threads %d: saved with other bytes\n",threads);++bad;}}
		else{Book c={0},d={0};if(!book_load(&c,"audit-old-c.dat")||c.n_nodes!=n||!book_load(&d,"audit-old-a.dat")||book_fingerprint(&c)!=book_fingerprint(&d))++bad;book_free(&c);book_free(&d);}
	}
	/* merged into a book that holds a part of its positions */
	if(!old_write("audit-old-c.dat",sorted,n/3,0))return 2;
	for(k=0;k<2;++k){Book b={0};options.n_task=k?8:1;if(!book_load(&b,"audit-old-c.dat")||!book_merge_file(&b,"audit-old-b.dat")||b.n_nodes!=n){++bad;continue;}
		print[k]=book_fingerprint(&b);book_save(&b,k?"audit-old-e.dat":"audit-old-d.dat");merge_hint_free();book_free(&b);}
	if(print[0]!=print[1]||!old_same("audit-old-d.dat","audit-old-e.dat")){printf("OLDBOOK: another merge with threads\n");++bad;}
	/* what no version reads: level 61, a move 66, 35 moves, a byte less, a byte more */
	if(!old_write("audit-old-d.dat",sorted,1000,0))return 2;
	for(k=0;k<5;++k)for(threads=1;threads<=8;threads+=7){Book b={0},d={0};OldPosition keep=sorted[n/2],*q=sorted+n/2;unsigned long long before;options.n_task=threads;
		if(k==0)q->level=61;
		if(k==1)q->leaf[1]=66;
		if(k==2){q->n_link=34;q->leaf[1]=5;}
		if(!old_write("audit-old-c.dat",sorted,n,k==3?1:k==4?2:0))return 2;
		*q=keep;
		if(book_load(&b,"audit-old-c.dat"))++bad;else ++refused;
		book_free(&b);
		if(!book_load(&d,"audit-old-d.dat"))return 2;
		before=book_fingerprint(&d);
		if(book_merge_file(&d,"audit-old-c.dat")||d.n_nodes!=1000||book_fingerprint(&d)!=before)++bad;else ++refused;
		book_free(&d);}
	options.n_task=1;
	printf("OLDBOOK positions=%u differences=%d damaged files refused=%d (20 expected)\n",n,bad,refused);
	free(p);free(sorted);free(first);
	remove("audit-old-a.dat");remove("audit-old-b.dat");remove("audit-old-c.dat");remove("audit-old-d.dat");remove("audit-old-e.dat");
	return bad||refused!=20?2:0;
}
#ifndef BEFORE_38
/* bookcounts: the counts that do not fit in a position, in the tables of the book: put, changed and removed at random, against a plain copy. */
static int book_counts_test(void)
{
	enum { N = 20000 };
	Position *p=(Position*)calloc(N,sizeof *p);
	unsigned int (*ref)[4]=(unsigned int(*)[4])calloc(N,sizeof *ref),c[4],in=0,kept=0;
	Book b={0};
	int i,k,step,bad=0;
	for(i=0;i<N;++i){p[i].board.player=(unsigned long long)rr()<<32|rr();p[i].board.opponent=((unsigned long long)rr()<<32|rr())&~p[i].board.player;}
	for(step=0;step<600000;++step){
		const unsigned int shift=rr()%32,mode=rr()%4;
		i=(int)(rr()%N);
		if(mode==3){if(position_counts_in_table(p+i))book_counts_erase(&b,&p[i].board);for(k=0;k<4;++k){p[i].count[k]=0;ref[i][k]=0;}continue;}
		for(k=0;k<4;++k)ref[i][k]=rr()>>shift;
		position_set_counts_n(p+i,&b,ref[i]);
		position_get_counts_n(p+(i=(int)(rr()%N)),&b,c);
		if(memcmp(c,ref[i],16))++bad;
	}
	for(i=0;i<N;++i){position_get_counts_n(p+i,&b,c);if(memcmp(c,ref[i],16))++bad;if(position_counts_in_table(p+i)){++in;if(ref[i][0]<255&&ref[i][1]<255&&ref[i][2]<255&&ref[i][3]<255)++bad;}}
	for(k=0;k<BOOK_COUNTS_TABLES;++k)kept+=b.counts->table[k].n;
	printf("BOOKCOUNTS differences=%d positions in the tables=%u entries=%u\n",bad,in,kept);
	if(kept!=in||in<1000)++bad;
	book_counts_free(&b);free(p);free(ref);
	return bad?2:0;
}
/* mergehint: the leaves of the merged book, kept for the positions that are in both books: sorted, each one is found at the place of its position. */
static int merge_hint_test(void)
{
	Book s={0},d={0};
	Board *cur=(Board*)malloc(sizeof(Board)),*next;
	long long unsorted=0,missing=0,n=0,j;
	int n_cur=1,n_next,ply,i,l,pass,bad=0;
	options.verbosity=0;
	book_init(&s);book_init(&d);board_init(cur);
	for(ply=1;ply<=7;++ply){next=(Board*)malloc((size_t)n_cur*MAX_MOVE*sizeof(Board));n_next=0;
		for(i=0;i<n_cur;++i){unsigned long long m=board_get_moves(cur+i);int x;foreach_bit(x,m){Board nb,u;Position q;board_next(cur+i,x,&nb);board_unique(&nb,&u);if(book_probe(&s,&u))continue;
			position_init(&q);q.board=u;q.leaf.move=(unsigned char)first_bit(board_get_moves(&u));q.leaf.score=(signed char)(rr()%129-64);q.level=10;if(book_add(&s,&q)<=0)return 2;
			if(rr()%3){position_init(&q);q.board=u;q.level=10;if(book_add(&d,&q)<=0)return 2;}
			next[n_next++]=u;}}
		free(cur);cur=next;n_cur=n_next;}
	free(cur);
	if(!book_save(&s,"audit-hint-src.dat")||!book_save(&d,"audit-hint-dst.dat"))return 2;
	for(pass=0;pass<2;++pass){ /* one thread, then several */
		options.n_task=pass?4:1;
		book_free(&d);memset(&d,0,sizeof d);
		if(!book_load(&d,"audit-hint-dst.dat")||!book_merge_file(&d,"audit-hint-src.dat"))return 2;
		unsorted=missing=n=0;
		for(l=0;l<MERGE_HINT_LISTS;++l)for(j=0;j<merge_hint[l].n;++j){
			const MergeHint h=merge_hint[l].hint[j];
			const unsigned long long key=((unsigned long long)l<<merge_hint_shift|h>>44)<<32|(h>>21&0x7fffff);
			const Position *q=book_probe(&s,&book_position(&d,key)->board);
			Link leaf;
			++n;
			if(j&&merge_hint[l].hint[j-1]>>21>=h>>21)++unsorted;
			if(!q||!merge_hint_find(key,10,&leaf)||leaf.move!=q->leaf.move||leaf.score!=q->leaf.score||merge_hint_find(key,11,&leaf))++missing;
		}
		printf("MERGE threads=%d hints=%lld (source %u positions, destination %u after the merge) unsorted=%lld missing=%lld\n",options.n_task,n,s.n_nodes,d.n_nodes,unsorted,missing);
		if(n<1000||unsorted||missing||d.n_nodes!=s.n_nodes)++bad;
		merge_hint_free();
	}
	options.n_task=1;
	book_free(&s);book_free(&d);
	remove("audit-hint-src.dat");remove("audit-hint-dst.dat");
	return bad?2:0;
}
static unsigned long long any_seed=1234567;
static int any_number(const int n){any_seed^=any_seed<<13;any_seed^=any_seed>>7;any_seed^=any_seed<<17;return (int)(any_seed%(unsigned)n);}
/* textfile: text_read() and text_set_ends(): the same as fread and fwrite with a file opened as a text, whatever the ends of line, the lengths, a character 26 */
static int text_file_test(void)
{
	const char *const name="audit-textfile.tmp";
	static char data[70000],a1[80000],b1[80000],w1[150000],c[150000];
	int bad=0,n=0,i,k;
	FILE *f;
	for(i=0;i<400;++i){
		const int len=any_number(i%3?600:60000),kind=any_number(4),step=1+any_number(i%2?700:9000);
		size_t na=0,nb=0,got;
		for(k=0;k<len;++k)data[k]=kind==0?"\r\n"[any_number(2)]:kind==1?"ab\r\nc"[any_number(5)]:any_number(40)?(char)('a'+any_number(26)):"\r\n"[any_number(2)];
		if(any_number(3)==0&&len)data[any_number(len)]=26;
		if(any_number(4)==0&&len)data[len-1]='\r';
		if(!(f=fopen(name,"wb")))return 2;
		fwrite(data,1,len,f);fclose(f);
		if(!(f=fopen(name,"r")))return 2;
		while((got=fread(a1+na,1,step,f))>0)na+=got;
		fclose(f);
		if(!(f=fopen(name,"rb")))return 2;
		while((got=text_read(b1+nb,step,f))>0){nb+=got;if(got<(size_t)step)break;}
		bad+=text_read(b1+nb,step,f)!=0;fclose(f);
		bad+=na!=nb||memcmp(a1,b1,na)!=0;
		if(!(f=fopen(name,"w")))return 2;
		fwrite(data,1,len,f);fclose(f);
		if(!(f=fopen(name,"rb")))return 2;
		na=fread(w1,1,sizeof w1,f);fclose(f);
		memcpy(c,data,len);nb=text_set_ends(c,len);
		bad+=na!=nb||memcmp(w1,c,na)!=0;++n;}
	remove(name);
	printf("TEXTFILE %d files, %d wrong: %s\n",n,bad,bad?"FAIL":"PASS");
	return bad?2:0;
}
static int import_pgn_one(Game *g,FILE *f){return game_import_pgn_checked(g,f)?1:0;}
static int board_order(const void *a,const void *b){const Board *x=(const Board*)a,*y=(const Board*)b;return x->player!=y->player?(x->player<y->player?-1:1):(x->opponent>y->opponent)-(x->opponent<y->opponent);}
/* basefast: the games of a file: the same with 1, 4 and 12 threads, by blocks or one by one with the parser of a file; the positions counted by several threads */
static int base_fast_test(void)
{
	static const char *const ext[6]={"txt","ggf","sgf","pgn","edx","wtb"};
	static const int threads[3]={1,4,12};
	int (*const one[4])(Game*,FILE*)={game_import_text_status,game_import_ggf_checked,game_import_sgf_checked,import_pgn_one};
	unsigned long long n[3];
	long long want=0,n_board=0,q;
	int bad=0,i,j,k;
	Board *board;
	Base b,c;
	Game g;
	Random r;
	FILE *f;
	base_init(&b);random_seed(&r,3);
	for(i=0;i<30000;++i){game_rand(&g,i%7?60:i%60,&r);sprintf(g.name[0],"p%d",i%500);sprintf(g.name[1],"q%d",i%77);g.hash=game_moves_hash(&g);if(i%5==4)g=b.game[i/2];base_append(&b,&g);}
	for(k=0;k<6;++k){char name[64];unsigned char *bytes[3];long size[3];const int skip=k==5?16:0;
		sprintf(name,"audit-basefast.%s",ext[k]);
		for(j=0;j<3;++j){options.n_task=threads[j];remove(name);remove("WTHOR.JOU");bad+=!base_save(&b,name);
			if(!(f=fopen(name,"rb")))return 2;
			fseek(f,0,SEEK_END);size[j]=ftell(f);rewind(f);bytes[j]=(unsigned char*)malloc(size[j]);if(fread(bytes[j],1,size[j],f)!=(size_t)size[j])return 2;
			fclose(f);
			if(j)bad+=size[j]!=size[0]||memcmp(bytes[j]+skip,bytes[0]+skip,size[0]-skip);
			base_init(&c);bad+=!base_load(&c,name)||c.n_games!=b.n_games;
			if(k<4){i=0;if(!(f=fopen(name,"r")))return 2;while(one[k](&g,f)==1&&i<c.n_games){bad+=!game_equals(&g,c.game+i)||g.hash!=c.game[i].hash;++i;}fclose(f);bad+=i!=c.n_games;}
			else for(i=0;i<c.n_games;++i)bad+=memcmp(c.game[i].move,b.game[i].move,60)!=0;
			if(k==4){base_unique(&c);printf("BASEFAST %d games, %d without the same ones\n",b.n_games,c.n_games);bad+=c.n_games>=b.n_games;}
			base_free(&c);}
		for(j=0;j<3;++j)free(bytes[j]);
		remove(name);printf("BASEFAST %s %d wrong\n",ext[k],bad);}
	remove("WTHOR.JOU");
	for(j=0;j<3;++j){KeySet *set=key_set_new(2);options.n_task=threads[j];base_add_positions(&b,set);n[j]=key_set_count(set);key_set_delete(set);}
	board=(Board*)malloc((size_t)b.n_games*60*sizeof *board);
	for(i=0;i<b.n_games;++i){Board p=b.game[i].initial_board;for(j=0;j<60&&b.game[i].move[j]!=NOMOVE&&game_update_board(&p,b.game[i].move[j]);++j)board_unique(&p,board+n_board++);}
	qsort(board,(size_t)n_board,sizeof *board,board_order);
	for(q=0;q<n_board;++q)want+=q==0||!board_equal(board+q,board+q-1);
	free(board);
	printf("BASEFAST %llu positions, %lld wanted\n",n[0],want);bad+=n[0]!=(unsigned long long)want||n[1]!=n[0]||n[2]!=n[0];
	options.n_task=1;base_free(&b);printf("BASEFAST %s\n",bad?"FAIL":"PASS");
	return bad?2:0;
}
#endif
int main(int argc,char **argv){if(argc<2)return 1;setbuf(stdout,NULL);bit_init();edge_stability_init();const char *t=argv[1];
 if(!strcmp(t,"bool")){bool b=false;options_read("book-usage","abcdef");printf("value=%d\n",b);}
 else if(!strcmp(t,"short")){Base b;base_init(&b);char *p=malloc(2);p[0]='x';p[1]=0;base_load(&b,p);free(p);base_free(&b);}
 else if(!strcmp(t,"ggf")){Game g;FILE *f;TMPFILE(f);fputs("(;GM[Othello]PB[",f);for(int i=0;i<1000;++i)fputc('a',f);fputs("];)",f);rewind(f);game_import_ggf(&g,f);fclose(f);}
 else if(!strcmp(t,"edx")){Game g;Base b,c;remove("audit-roundtrip.edx");game_init(&g);g.move[0]=26;g.date.month=10;base_init(&b);base_init(&c);base_append(&b,&g);base_save(&b,"audit-roundtrip.edx");base_load(&c,"audit-roundtrip.edx");printf("EDX roundtrip expected_games=1 actual=%d expected_firstmove=26 actual=%d\n",c.n_games,c.n_games?c.game[0].move[0]:-1);if(c.n_games!=1||c.game[0].move[0]!=26)return 2;base_free(&b);base_free(&c);}
 else if(!strcmp(t,"savefail")){Book b={0};book_init(&b);int ok=book_save(&b,"audit-directory-does-not-exist/book.dat");book_free(&b);printf("BOOK save to missing directory accepted=%d\n",ok);if(ok)return 2;}
 else if(!strcmp(t,"deviatesave")){
  const char *path="audit-deviate-save.dat";Book b={0};book_init(&b);int rounds=0;
  remove(path);options_read("book-deviate-save-rounds","0");
  book_deviate_save_progress(&b,path,1,&rounds);book_deviate_save_progress(&b,path,1,&rounds);
  if(file_exists(path))return 2;
  book_deviate_save_progress(&b,path,0,&rounds);
  if(!file_exists(path))return 2;remove(path);
  options_read("book-deviate-save-rounds","10");rounds=0;
  for(int i=0;i<9;++i)book_deviate_save_progress(&b,path,1,&rounds);
  if(file_exists(path))return 2;
  book_deviate_save_progress(&b,path,1,&rounds);
  if(!file_exists(path))return 2;remove(path);
  book_deviate_save_progress(&b,path,1,&rounds);book_deviate_save_progress(&b,path,0,&rounds);
  if(!file_exists(path))return 2;remove(path);
  options_read("book-deviate-save-rounds","1");rounds=0;
  book_deviate_save_progress(&b,path,1,&rounds);
  if(!file_exists(path))return 2;remove(path);
  book_free(&b);puts("PASS deviate save cadence: final-only, every 10 rounds, final remainder, and every round");
 }
 else if(!strcmp(t,"reproducible")){
  /* book-seed: the random numbers of a book start from the seed; auto and a wrong value leave it to the clock */
  Book r={0};Random want;options_read("book-seed","12345");book_init(&r);random_seed(&want,12345);int ok=options.book_seed_set&&r.random.x==want.x;book_free(&r);
  options_read("book-seed","auto");ok=ok&&!options.book_seed_set;options_read("book-seed","-1");ok=ok&&!options.book_seed_set;options_read("book-seed","1x");ok=ok&&!options.book_seed_set;
  printf("REPRODUCIBLE seed option ok=%d\n",ok);if(!ok)return 2;
  /* the links of a new position are checked against the book before its expansion is applied */
  Search s;init_search(&s,4);Book b={0};b.search=&s;book_init(&b);Board start;board_init(&start);
  Position c,d;position_init(&c);c.board=start;position_link(&c,&b);int fresh=position_links_current(&c,&b);
  position_init(&d);board_next(&start,F5,&d.board);d.score.value=3;position_unique(&d);if(book_add(&b,&d)<=0)return 2;
  int stale_new=!position_links_current(&c,&b);position_link(&c,&b);int relinked=position_links_current(&c,&b)&&c.n_link==4; /* (the 4 first moves give the same position) */
  for(int i=0;i<c.n_link;++i)relinked=relinked&&position_links(&c)[i].score==-3;
  Board after;board_next(&start,F5,&after);book_probe(&b,&after)->score.value=5;int stale_score=!position_links_current(&c,&b);position_free(&c);book_free(&b);
  printf("REPRODUCIBLE links check: fresh=%d new_position=%d relinked=%d new_score=%d\n",fresh,stale_new,relinked,stale_score);if(!fresh||!stale_new||!relinked||!stale_score)return 2;
  /* the same book with 4 threads (expansions applied in the order of the list) and with 1 (one after the other) */
  options_read("book-reproducible","on");options.book_file="audit-repro.dat";
  const char *out[3]={"audit-repro-4a.dat","audit-repro-4b.dat","audit-repro-1.dat"};const int tasks[3]={4,4,1};unsigned char *bytes[3];long size[3];
  /* (a shallow book: positions down to 52 empties, 8 moves; with 36 empties the book grew to hundreds of MB) */
  for(int k=0;k<3;++k){options.n_task=tasks[k];book_new(&b,2,52);book_deviate(&b,&start,2,4);if(!book_save(&b,out[k]))return 2;printf("REPRODUCIBLE n_task=%d positions=%d\n",tasks[k],b.n_nodes);book_free(&b);
   FILE *f=fopen(out[k],"rb");if(!f)return 2;fseek(f,0,SEEK_END);size[k]=ftell(f);rewind(f);bytes[k]=malloc(size[k]);if(fread(bytes[k],1,size[k],f)!=(size_t)size[k])return 2;fclose(f);remove(out[k]);}
  remove("audit-repro.dat.dev");
  for(int k=1;k<3;++k){int same=size[k]==size[0]&&!memcmp(bytes[k],bytes[0],10)&&!memcmp(bytes[k]+18,bytes[0]+18,size[0]-18);
   printf("REPRODUCIBLE %s against %s: same except the date=%d (%ld, %ld bytes)\n",out[k],out[0],same,size[k],size[0]);if(!same)return 2;}
  printf("REPRODUCIBLE expansions searched again (their links changed): %lld\n",book_test_expand_redo);
  for(int k=0;k<3;++k)free(bytes[k]);options_read("book-reproducible","off");search_free(&s);
  puts("PASS reproducible: book-seed, links check, the same book with 4 threads (twice) and 1 thread");
 }
 else if(!strcmp(t,"expandredo")){
  /* book-reproducible: the expansion 1 is searched before the expansion 0, whose new position is a move of the new position of 1:
     when 0 is applied, 1 has old links, is searched again, then applied; the book is the one of position_expand (0, then 1) */
  Search s;init_search(&s,1);options_read("book-reproducible","on");
  Board x0=late_board(40),x,c0;unsigned long long m0=board_get_moves(&x0);if(!m0)return 2;int a=first_bit(m0);board_next(&x0,a,&x);
  unsigned long long m1=board_get_moves(&x);if(!m1)return 2;int m=first_bit(m1);board_next(&x,m,&c0);
  Book b[2]={{0}};
  for(int k=0;k<2;++k){b[k].search=&s;book_init(b+k);b[k].options.level=2;b[k].options.n_empties=20;
   Position p;position_init(&p);p.board=x;p.level=2;p.leaf.move=(unsigned char)m;p.leaf.score=0;p.score.value=0;position_unique(&p);if(book_add(b+k,&p)<=0)return 2;
   position_init(&p);p.board=x0;p.level=2;p.leaf.move=(unsigned char)a;p.leaf.score=0;p.score.value=0;position_unique(&p);if(book_add(b+k,&p)<=0)return 2;}
  /* the reference: one after the other */
  position_expand(book_probe(b+1,&x),b+1);position_expand(book_probe(b+1,&x0),b+1);
  /* the same expansions, applied in their order after being searched in the other order */
  ExpandShared sh;memset(&sh,0,sizeof sh);sh.book=b;sh.action="Expand test";sh.tmp_file="audit-expandredo.tmp";sh.t=real_clock();sh.n_slot=4;sh.slot=calloc(4,sizeof *sh.slot);for(int i=0;i<4;++i)sh.slot[i].index=-1;
  lock_init(&sh.lock);condition_init(&sh.cond);
  b[0].todo_list.item=malloc(2*sizeof *b[0].todo_list.item);b[0].todo_list.n=b[0].todo_list.size=2;b[0].todo_list.valid=true;
  b[0].todo_list.item[0]=position_key(b,book_probe(b,&x));b[0].todo_list.item[1]=position_key(b,book_probe(b,&x0));
  Search *search=book_search(b);ExpandSlot *e0=sh.slot,*e1=sh.slot+1;
  for(int i=0;i<2;++i){ExpandSlot *e=sh.slot+i;e->index=i;e->skip=false;e->ready=false;if(!book_expand_take(&sh,book_position(b,b[0].todo_list.item[i]),&e->parent,&e->child))return 2;}sh.next=2;
  int links_before=e1->child.n_link;
  e1->r=book_expand_search(search,&e1->parent,&e1->child,&e1->leaf);e1->ready=true;Link stale_leaf=e1->leaf,stale_parent=e1->parent.leaf;book_expand_apply_ready(&sh);int waited=sh.applied==0&&sh.redo==NULL;
  e0->r=book_expand_search(search,&e0->parent,&e0->child,&e0->leaf);e0->ready=true;book_expand_apply_ready(&sh);int redo=sh.applied==1&&sh.redo==e1&&e1->child.n_link==links_before+1;
  sh.redo=NULL;e1->r=book_expand_search(search,&e1->parent,&e1->child,&e1->leaf);e1->ready=true;
  printf("EXPANDREDO expansion 1 with the old links: link %d:%d, next leaf %d:%d; searched again: link %d:%d, next leaf %d:%d\n",stale_leaf.move,stale_leaf.score,stale_parent.move,stale_parent.score,e1->leaf.move,e1->leaf.score,e1->parent.leaf.move,e1->parent.leaf.score);
  book_expand_apply_ready(&sh);int applied=sh.applied==2;
  printf("EXPANDREDO waited_for_0=%d searched_again=%d (links %d -> %d) applied=%d positions=%d/%d\n",waited,redo,links_before,links_before+1,applied,b[0].n_nodes,b[1].n_nodes);
  int same=b[0].n_nodes==b[1].n_nodes;const Board *boards[3]={&x0,&x,&c0};
  for(int i=0;i<3;++i){Position *p=book_probe(b,boards[i]),*q=book_probe(b+1,boards[i]);if(!p||!q){same=0;continue;}
   int eq=p->leaf.move==q->leaf.move&&p->leaf.score==q->leaf.score&&p->score.value==q->score.value&&p->n_link==q->n_link;
   for(int j=0;eq&&j<p->n_link;++j){int f=0;for(int k=0;k<q->n_link;++k)f|=position_links(p)[j].move==position_links(q)[k].move&&position_links(p)[j].score==position_links(q)[k].score;eq=f;}
   printf("EXPANDREDO position %d: leaf %d:%d / %d:%d, score %d / %d, links %d / %d, same=%d\n",i,p->leaf.move,p->leaf.score,q->leaf.move,q->leaf.score,p->score.value,q->score.value,p->n_link,q->n_link,eq);same=same&&eq;}
  free(sh.slot);condition_free(&sh.cond);lock_free(&sh.lock);book_free(b);book_free(b+1);options_read("book-reproducible","off");search_free(&s);remove("audit-expandredo.tmp");
  if(!waited||!redo||!applied||!same)return 2;
  puts("PASS expandredo: an expansion whose links changed is searched again, and the book is the one of position_expand");
 }
 else if(!strcmp(t,"analyze")){Search s;init_search(&s,1);Game g;game_init(&g);g.initial_board=late_board(4);printf("ANALYZE custom initial empty=%d moves=0\n",board_count_empties(&g.initial_board));fflush(stdout);game_analyze(&g,&s,4,false);search_free(&s);}
 else if(!strcmp(t,"enhance")){Search s;init_search(&s,1);Book b={0};b.search=&s;book_init(&b);b.options.level=0;b.options.n_empties=58;options.book_file="audit-enhance.dat";Board start;board_init(&start);book_add_board(&b,&start);book_enhance(&b,&start,64,64);printf("ENHANCE nodes_after=%d\n",b.n_nodes);book_clean(&b);position_negamax(book_probe(&b,&start),&b);book_clean(&b);position_enhance(book_probe(&b,&start),&b);int pending=0;Position *p;PositionArray *a;Book *bp=&b;foreach_position(p,a,bp)pending+=position_is_todo(p,bp);printf("ENHANCE pending_after_finished=%d\n",pending);book_free(&b);search_free(&s);}
 else if(!strcmp(t,"core")){core(argc>2?atoi(argv[2]):1);}
 else if(!strcmp(t,"taskzero")){ /* the first task of the stack, after the number of tasks changed: bound to its search, its counts from 0 */
  Search s;init_search(&s,2);int bad=0;for(int n=1;n<=4;++n){search_set_task_number(&s,n);Task *t0=s.tasks->task;
   if(s.task!=t0||t0->search!=&s||t0->n_calls!=0||t0->n_nodes!=0||t0->loop)++bad;
   Board b=late_board(10);search_cleanup(&s);search_set_board(&s,&b,BLACK);search_set_level(&s,60,board_count_empties(&b));search_run(&s);
   for(int i=s.tasks->n;i<MAX_THREADS;++i)if(statistics.n_task_nodes[i]||statistics.n_task[i])++bad;}
  search_free(&s);printf("TASK ZERO bad=%d\n",bad);if(bad)return 2;}
 else if(!strcmp(t,"stabwindow")){ /* the window of the options alpha and beta against the scores the stable discs allow [lo, hi] (as search_run computes them): above, touching, overlapping, below; the result keeps the contract of the window */
  Search s;init_search(&s,argc>2?atoi(argv[2]):1);int n_case[4]={0},checked=0;
  const bool verify_reference = argc > 3 && strcmp(argv[3], "--verify-reference") == 0;
  if (verify_reference) {
   ref_cache = (RefEntry*) calloc(1U << REF_CACHE_BITS, sizeof *ref_cache);
   if (!ref_cache) {search_free(&s); fputs("FAIL: cannot allocate reference search cache\n", stderr); return 2;}
  }
  const int n_positions = sizeof stabwindow_reference / sizeof stabwindow_reference[0];
  for(int i=0;i<n_positions;++i){
   Board b=late_board(6+i%9);
   int n=board_count_empties(&b),want=stabwindow_reference[i].score;
   if (b.player != stabwindow_reference[i].player || b.opponent != stabwindow_reference[i].opponent
       || (verify_reference && want != ref_solve(b,-65,65))) {
    fprintf(stderr, "FAIL: reference position %d changed\n", i + 1);
    search_free(&s);free(ref_cache);return 2;
   }
   int hi=MIN(SCORE_MAX,SCORE_MAX-2*get_stability(b.opponent,b.player)+2),lo=MAX(SCORE_MIN,2*get_stability(b.player,b.opponent)-SCORE_MAX-2);
   int win[6][3]={{hi+2,hi+6,0},{hi,hi+2,1},{hi-2,hi+2,2},{lo-2,lo+2,2},{lo-2,lo,1},{lo-6,lo-2,3}}; /* kind: 0 above, 1 touching, 2 overlapping, 3 below */
   for(int k=0;k<6;++k){int a=win[k][0],z=win[k][1];if(a<SCORE_MIN||z>SCORE_MAX||a>=z)continue;
    options.alpha=a;options.beta=z;search_cleanup(&s);search_set_board(&s,&b,BLACK);search_set_level(&s,60,n);search_run(&s);int r=s.result->score;
    bool ok=want<=a?(r<=a&&r>=want):want>=z?(r>=z&&r<=want):r==want;
    if(!ok){printf("FAIL stability window [%d, %d] stable scores [%d, %d] empty=%d expected=%d actual=%d\n",a,z,lo,hi,n,want,r);search_free(&s);free(ref_cache);return 2;}
    ++n_case[win[k][2]];++checked;}}
  options.alpha=SCORE_MIN;options.beta=SCORE_MAX;search_free(&s);free(ref_cache);ref_cache = NULL;
  printf("PASS stability window checks=%d above=%d touching=%d overlapping=%d below=%d\n",checked,n_case[0],n_case[1],n_case[2],n_case[3]);if(!n_case[0]||!n_case[1]||!n_case[2]||!n_case[3])return 2;}
 else if(!strcmp(t,"solid-hash")){return test_solid_hash();}
#if COUNT_LAST_FLIP == COUNT_LAST_FLIP_BMI2
 else if(!strcmp(t,"last-empty-diagonals")){return test_last_empty_diagonals();}
#endif
#if defined(hasSSE2) || defined(__ARM_NEON)
 else if(!strcmp(t,"eval-vectors")){return test_eval_vectors();}
#endif
 else if(!strcmp(t,"nboard")){Result result={0};result.n_nodes=1234;result.time=12345;nboard_observer(&result);}
 else if(!strcmp(t,"gtp")||!strcmp(t,"gtptime")||!strcmp(t,"gtpreg")||!strcmp(t,"xboard")){
 if(!have_fixture())return 2;options.book_file=FIXTURE;init_engine(1);UI *ui=ui_new();
 if(!strcmp(t,"xboard")){ui->type=UI_XBOARD;ui_init_xboard(ui);event_add_message(&ui->event,string_duplicate("level 0 5 1"));event_add_message(&ui->event,string_duplicate("quit"));ui_loop_xboard(ui);ui_free_xboard(ui);}
 else {ui->type=UI_GTP;ui_init_gtp(ui);if(!strcmp(t,"gtp")){event_add_message(&ui->event,string_duplicate("42 play white d3"));event_add_message(&ui->event,string_duplicate("7 name"));event_add_message(&ui->event,string_duplicate("name"));}
 else if(!strcmp(t,"gtpreg")){options.level=0;event_add_message(&ui->event,string_duplicate("reg_genmove black"));} else{ui->play->force.real[0].opponent=0x12345678;printf("GTP before forced_board=%llx\n",ui->play->force.real[0].opponent);event_add_message(&ui->event,string_duplicate("time_left banana 99 0"));}
 event_add_message(&ui->event,string_duplicate("quit"));ui_loop_gtp(ui);if(!strcmp(t,"gtptime"))printf("GTP after forced_board=%llx\n",ui->play->force.real[0].opponent);ui_free_gtp(ui);}
 ui_delete(ui);
 }
 else if(!strcmp(t,"formats")){Game src,dst;Random random;random_seed(&random,1234);game_rand(&src,20,&random);src.date.year=2026;src.date.month=9;src.date.day=27;src.date.hour=1;src.date.minute=2;src.date.second=3;
 void (*exports[4])(const Game*,FILE*)={game_export_text,game_export_ggf,game_export_sgf,game_export_pgn};void (*imports[4])(Game*,FILE*)={game_import_text,game_import_ggf,game_import_sgf,game_import_pgn};const char *names[]={"txt","ggf","sgf","pgn"};
 for(int j=0;j<4;++j){FILE *f;TMPFILE(f);exports[j](&src,f);rewind(f);imports[j](&dst,f);printf("FORMAT %s board_equal=%d moves_equal=%d date=%d/%d/%d %d:%d:%d\n",names[j],board_equal(&src.initial_board,&dst.initial_board),memcmp(src.move,dst.move,60)==0,dst.date.year,dst.date.month,dst.date.day,dst.date.hour,dst.date.minute,dst.date.second);fclose(f);}
 game_init(&src);src.initial_board=late_board(4);FILE *f;TMPFILE(f);game_export_pgn(&src,f);rewind(f);game_import_pgn(&dst,f);printf("PGN_CUSTOM expected_empty=%d actual_empty=%d board_equal=%d\n",board_count_empties(&src.initial_board),board_count_empties(&dst.initial_board),board_equal(&src.initial_board,&dst.initial_board));fclose(f);
 }
 else if(!strcmp(t,"pgnlong")){Game g;FILE *f;TMPFILE(f);fputs("[Event \"audit\"]\n",f);for(int i=0;i<300;++i)fprintf(f,"%d. d3 c3 ",i+1);rewind(f);game_import_pgn(&g,f);fclose(f);}
 else if(!strcmp(t,"pgnfen")){Game g;Board want=late_board(12);char fen[128];FILE *f;TMPFILE(f);fprintf(f,"[FEN \"%s\"]\n*\n",board_to_FEN(&want,BLACK,fen));rewind(f);game_import_pgn(&g,f);printf("PGN FEN expected_empty=%d actual_empty=%d\n",board_count_empties(&want),board_count_empties(&g.initial_board));fclose(f);}
 else if(!strcmp(t,"unsupported")){FILE *f;OPEN(f,"audit-sentinel.xyz","wb");fputs("KEEP THIS FILE",f);fclose(f);Play *p=mm_malloc(sizeof *p);memset(p,0,sizeof *p);board_init(&p->initial_board);p->initial_player=BLACK;play_save(p,"audit-sentinel.xyz");OPEN(f,"audit-sentinel.xyz","rb");fseek(f,0,SEEK_END);printf("UNSUPPORTED SAVE bytes_before=14 bytes_after=%ld\n",ftell(f));fclose(f);mm_free(p);}
 else if(!strcmp(t,"bookio")){Book b={0},c={0};FILE *f;if(!have_fixture())return 2;OPEN(f,"audit-book-saved.dat","wb");fputs("KEEP",f);fclose(f);if(!book_load(&b,FIXTURE)||b.n_nodes!=2)return 2;if(!book_save(&b,"audit-book-saved.dat"))return 2;if(!book_load(&c,"audit-book-saved.dat")||c.n_nodes!=2)return 2;printf("BOOK save and reload nodes=%d\n",c.n_nodes);book_free(&b);book_free(&c);}
 else if(!strcmp(t,"truncated")){if(copy_cut(FIXTURE,"audit-truncated.dat")<0)return 2;Book b={0};int ok=book_load(&b,"audit-truncated.dat");printf("TRUNCATED accepted=%d nodes=%d original_expected=2\n",ok,b.n_nodes);book_free(&b);if(ok)return 2;}
 else if(!strcmp(t,"corruptstartup")){long n=copy_cut(FIXTURE,"audit-truncated.dat");if(n<0)return 2;options.book_file="audit-truncated.dat";init_engine(1);UI *ui=ui_new();ui->type=UI_GTP;ui_init_gtp(ui);int safe=!ui->book.need_saving;ui_free_gtp(ui);ui_delete(ui);FILE *in;OPEN(in,"audit-truncated.dat","rb");fseek(in,0,SEEK_END);long after=ftell(in);fclose(in);printf("CORRUPT STARTUP autosave_disabled=%d original_bytes=%ld after_bytes=%ld\n",safe,n-1,after);if(!safe||after!=n-1)return 2;}
 else if(!strcmp(t,"ggsclock")){GGSClock c;char input[WORD_SIZE+1];memset(input,'1',WORD_SIZE);input[WORD_SIZE]=0;ggs_parse_clock(&c,input);}
 else if(!strcmp(t,"cassio")){init_engine(1);Engine *e=calloc(1,sizeof *e);e->search=engine_create_search();for(int i=0;i<24;++i){Board b=late_board(3+i%7);char text[80];int want=ref_solve(b,-65,65);for(int repeat=0;repeat<2;++repeat){int got=engine_endgame_search(e,board_to_string(&b,BLACK,text),-64,64,100);if(got!=want){printf("FAIL Cassio expected=%d actual=%d\n",want,got);return 2;}}}engine_free(e->search);free(e);puts("PASS Cassio endgame API 24 positions x 2 repeated searches");}
 else if(!strcmp(t,"events")){Event ev;event_init(&ev);int expected=0;for(int i=0;i<10000;++i){char b[32];sprintf(b,"%d",i);event_add_message(&ev,string_duplicate(b));if(i%3==0){char *s=event_peek_message(&ev);if(!s||atoi(s)!=expected++)return 2;free(s);}}char *s;while((s=event_peek_message(&ev))){if(atoi(s)!=expected++)return 2;free(s);}printf("PASS event FIFO %d messages with wrap and growth\n",expected);event_free(&ev);}
 else if(!strcmp(t,"missinglink")){if(!have_fixture())return 2;Search s;init_search(&s,1);Book b={0};if(!book_load(&b,FIXTURE)||b.n_nodes!=2)return 2;b.search=&s;Position *root=book_root(&b),*child=NULL,*p;PositionArray *a;Book *bp=&b;foreach_position(p,a,bp)if(p!=root)child=p;if(!root||!child||root->n_link==0)return 2;{PositionArray *ca=b.array+(board_get_hash_code(&child->board)&(b.n-1));book_remove_at(&b,ca,(int)(child-ca->positions));}book_clean(&b);position_negamax(book_root(&b),&b);book_fix(&b);root=book_root(&b);printf("MISSING LINK nodes=%d root_links_after_fix=%d\n",b.n_nodes,root->n_link);if(b.n_nodes!=1||root->n_link!=0)return 2;book_free(&b);search_free(&s);}
 else if(!strcmp(t,"oldbook"))return old_book_test();
#ifndef BEFORE_38
 else if(!strcmp(t,"bookcounts"))return book_counts_test();
 else if(!strcmp(t,"mergehint"))return merge_hint_test();
 else if(!strcmp(t,"textfile"))return text_file_test();
 else if(!strcmp(t,"basefast"))return base_fast_test();
#endif
 else if(!strcmp(t,"mergefile")){if(copy_cut(FIXTURE,"audit-merge-truncated.dat")<0)return 2;Book d={0};book_init(&d);int ok=book_merge_file(&d,"audit-merge-truncated.dat");printf("MERGE truncated_source accepted=%d destination_nodes=%d\n",ok,d.n_nodes);if(ok||d.n_nodes!=0)return 2;ok=book_merge_file(&d,FIXTURE);printf("MERGE complete_source accepted=%d destination_nodes=%d\n",ok,d.n_nodes);if(!ok||d.n_nodes!=2)return 2;book_free(&d);}
 else if(!strcmp(t,"linkstore")){Position p;Link l;int i,ok;position_init(&p);for(i=0;i<7;++i){l.move=(unsigned char)i;l.score=(signed char)i;position_add_link(&p,&l);}ok=p.n_link==7&&position_links(&p)[6].move==6;{Link keep[3]={{1,1},{3,3},{5,5}};position_set_links(&p,keep,3);}ok=ok&&p.n_link==3&&position_links(&p)[2].move==5;for(i=10;i<13;++i){l.move=(unsigned char)i;l.score=0;position_add_link(&p,&l);}ok=ok&&p.n_link==6&&position_links(&p)[0].move==1&&position_links(&p)[5].move==12;position_free(&p);printf("LINK storage inline/heap ok=%d\n",ok);if(!ok)return 2;}
 else if(!strcmp(t,"mergetwice")){ /* a second merge must not take the positions of the first one for duplicated positions; a merge that fails must only remove what it added */
  Book s={0},d={0};Position p;Board b;FILE *f;long n;unsigned char *data;unsigned int count=2;int ok;
  book_init(&s);board_init(&b);position_init(&p);board_unique(&b,&p.board);p.level=1;if(book_add(&s,&p)<=0)return 2;
  b=late_board(40);position_init(&p);board_unique(&b,&p.board);p.level=1;if(book_add(&s,&p)<=0)return 2; /* a position out of reach from the root */
  if(!book_save(&s,"audit-merge-a.dat"))return 2;book_free(&s);
  book_init(&s);b=late_board(38);position_init(&p);board_unique(&b,&p.board);p.level=1;if(book_add(&s,&p)<=0)return 2;if(!book_save(&s,"audit-merge-one.dat"))return 2;book_free(&s);
  OPEN(f,"audit-merge-one.dat","rb");fseek(f,0,SEEK_END);n=ftell(f);rewind(f);data=malloc(n);if(fread(data,1,n,f)!=(size_t)n)return 2;fclose(f);
  memcpy(data+38,&count,4);OPEN(f,"audit-merge-dup.dat","wb");fwrite(data,1,n,f);fwrite(data+42,1,n-42,f);fclose(f);free(data); /* the same position twice */
  book_init(&d);
  ok=book_merge_file(&d,"audit-merge-a.dat");printf("MERGE first accepted=%d nodes=%u\n",ok,d.n_nodes);if(!ok||d.n_nodes!=2)return 2;
  ok=book_merge_file(&d,"audit-merge-a.dat");printf("MERGE same book again accepted=%d nodes=%u\n",ok,d.n_nodes);if(!ok||d.n_nodes!=2)return 2;
  ok=book_merge_file(&d,"audit-merge-dup.dat");printf("MERGE book with a duplicated position accepted=%d nodes=%u\n",ok,d.n_nodes);if(ok||d.n_nodes!=2)return 2;
  book_free(&d);remove("audit-merge-a.dat");remove("audit-merge-one.dat");remove("audit-merge-dup.dat");}
 else if(!strcmp(t,"negamaxloop")){ /* damaged book: a link that leads back to its own position must not make the negamax with threads endless */
  Book b={0};Position p;Board board;Link l={0,PASS};
  book_init(&b);board_init(&board);position_init(&p);board_unique(&board,&p.board);p.level=1;position_add_link(&p,&l);if(book_add(&b,&p)<=0)return 2;
  options.n_task=4;book_negamax(&b);printf("NEGAMAX with a link that leads back: done, nodes=%u\n",b.n_nodes);book_free(&b);}
 else if(!strcmp(t,"learnline")){ /* the first moves of a game to learn are copied without their spaces: a long line is not cut between two moves */
  char line[400],copy[LEARN_MOVES_SIZE];int i,ok;
  strcpy(line,"F5d6");for(i=4;i<253;++i)line[i]=' ';strcpy(line+253,"c3g5");
  learn_moves_copy(copy,line);ok=!strcmp(copy,"f5d6c3g5");printf("LEARN line of %d bytes copied as \"%s\" ok=%d\n",(int)strlen(line),copy,ok);if(!ok)return 2;}
 else if(!strcmp(t,"hashlock")){ /* v4.5.5-nikque.16: the hash codes of the same entries take the same lock (the lock was hash_code & lock_mask) */
  HashTable h={0};int bad=0;hash_init(&h,1024);
  for(unsigned long long k=0;k<100000;++k){unsigned long long c=k*0x9E3779B97F4A7C15ULL;for(int d=1;d<HASH_N_WAY;++d)if(hash_lock(&h,c)!=hash_lock(&h,c^(unsigned long long)d))++bad;}
  printf("HASH lock of the same entries: n_lock=%d hash_mask=%llu different=%d\n",h.n_lock,h.hash_mask,bad);hash_cleanup(&h);free(h.memory);if(bad)return 2;}
 else if(!strcmp(t,"lastgame")){ /* v4.5.5-nikque.16: the last game of a file without an end of line, and of a pgn file, is loaded */
  const char *ext[]={".txt",".pgn",".ggf",".sgf",".edx"};const char *line[]={"f5d6c3d3c4f4f6f3e6e7d7g6g5f7e8","f5f6e6f4e3c5c4","f5d6c5f4e3"};int ok=1;
  for(int e=0;e<5;++e){char name[32];Base b;Game g;FILE *f;long n;char *buf;sprintf(name,"audit-lastgame%s",ext[e]);remove(name);base_init(&b);
   for(int i=0;i<3;++i){game_init(&g);text_to_game(line[i],&g);base_append(&b,&g);}base_save(&b,name);base_free(&b);
   OPEN(f,name,"rb");fseek(f,0,SEEK_END);n=ftell(f);rewind(f);buf=malloc(n);if(fread(buf,1,n,f)!=(size_t)n)n=0;fclose(f);if(e<4)while(n>0&&(buf[n-1]=='\n'||buf[n-1]=='\r'))--n;
   OPEN(f,name,"wb");fwrite(buf,1,n,f);fclose(f);free(buf);base_init(&b);int loaded=base_load(&b,name);printf("BASE %s without the final end of line: loaded=%d games=%d (expected 3)\n",ext[e],loaded,b.n_games);
   if(!loaded||b.n_games!=3||b.game[2].move[4]!=g.move[4]){ok=0;}base_free(&b);remove(name);}
  if(!ok)return 2;}
 else if(!strcmp(t,"basereplace")){ /* v4.5.5-nikque.16: base correct/complete save to another file first, then replace the file */
  Base b;Game g;FILE *f;int ok;remove("audit-replace.txt");remove("audit-replace.txt.saving.txt");OPEN(f,"audit-replace.txt","w");fputs("f5d6\nf5f6\nf5d6c3",f);fclose(f);
  base_init(&b);ok=base_load(&b,"audit-replace.txt")&&b.n_games==3;game_init(&g);text_to_game("f5f4",&g);b.game[0]=g;ok=ok&&base_replace(&b,"audit-replace.txt");base_free(&b);
  base_init(&b);ok=ok&&base_load(&b,"audit-replace.txt")&&b.n_games==3&&b.game[0].move[1]==g.move[1];base_free(&b);if(file_exists("audit-replace.txt.saving.txt"))ok=0;
  printf("BASE replace: 3 games, first one changed, no file left aside ok=%d\n",ok);remove("audit-replace.txt");if(!ok)return 2;}
 else if(!strcmp(t,"keepunread")){ /* v4.5.5-nikque.16: a book file that could not be loaded is kept as .damaged before a book saved to another file replaces it */
  Search s;init_search(&s,1);Book b={0};FILE *f;int ok,kept;remove("audit-unread.dat");remove("audit-unread.dat.damaged");remove("audit-unread.dat.saving");
  OPEN(f,"audit-unread.dat","wb");for(int i=0;i<300;++i)fputc(i*7,f);fclose(f);b.search=&s;ok=!book_load(&b,"audit-unread.dat");book_free(&b);
  book_init(&b);b.search=&s;book_new(&b,2,36);ok=ok&&book_save(&b,"audit-unread.dat.saving");ok=ok&&book_keep_unread_file("audit-unread.dat");
  f=fopen("audit-unread.dat.damaged","rb");kept=f!=NULL;if(f){fseek(f,0,SEEK_END);kept=ftell(f)==300;fclose(f);}ok=ok&&kept&&rename("audit-unread.dat.saving","audit-unread.dat")==0;
  ok=ok&&book_keep_unread_file("audit-unread.dat");if(file_exists("audit-unread.dat.damaged.1"))ok=0; /* (once kept, the file is no longer the one that could not be loaded) */
  printf("BOOK unread file kept as .damaged (300 bytes)=%d ok=%d\n",kept,ok);book_free(&b);remove("audit-unread.dat");remove("audit-unread.dat.damaged");search_free(&s);if(!ok)return 2;}
 else if(!strcmp(t,"statsrange")){ /* v4.5.5-nikque.16: book stats counts apart the scores out of -64..64 (a book file holds up to +/-127) */
  Search s;init_search(&s,1);Book b={0};Board init;Position *p;b.search=&s;book_new(&b,2,36);board_init(&init);p=book_probe(&b,&init);if(!p)return 2;p->score.value=127;
  book_stats(&b);p->score.value=-127;book_stats(&b);printf("BOOK stats with scores +/-127 done\n");book_free(&b);search_free(&s);}
 else if(!strcmp(t,"gamescore")){ /* v4.5.5-nikque.16: the score of a game of an odd number of moves had the wrong sign */
  int bad[2]={0,0},total[2]={0,0};
  for(int k=0;k<4000;++k){Game g;Board b;int n=0,black=1;game_init(&g);board_init(&b);
   for(;;){unsigned long long m=board_get_moves(&b);if(!m){board_pass(&b);black^=1;m=board_get_moves(&b);if(!m)break;}int x=random_move(m);g.move[n++]=x;board_next(&b,x,&b);black^=1;}
   int p=bit_count(b.player),o=bit_count(b.opponent),e=64-p-o,d=p-o;if(d>0)d+=e;else if(d<0)d-=e;++total[n&1];if(game_score(&g)!=(black?d:-d))++bad[n&1];}
  printf("GAME score: even moves %d games %d wrong, odd moves %d games %d wrong\n",total[0],bad[0],total[1],bad[1]);if(bad[0]||bad[1]||!total[1])return 2;}
 else if(!strcmp(t,"badinput")){ /* v4.5.5-nikque.16: FEN rows, edx games, boards of fewer than 4 discs, book depth */
  Board b;Game g;FILE *f;int ok=1;
  if(board_from_FEN(&b,"9p b")!=EMPTY||board_from_FEN(&b,"8/8/8/8/8/8/8/8/8/p b")!=EMPTY||board_from_FEN(&b,"8/8/8/3Pp3/3pP3/8/8 b")!=EMPTY)ok=0;
  if(board_from_FEN(&b,"8/8/8/3Pp3/3pP3/8/8/8 b")!=BLACK||board_count_empties(&b)!=60)ok=0;
  b.player=1;b.opponent=2;if(board_is_usable(&b))ok=0;board_init(&b);if(!board_is_usable(&b))ok=0;
  game_init(&g);g.move[0]=100;OPEN(f,"audit-bad.edx","wb");fwrite(&g,sizeof g,1,f);fclose(f);OPEN(f,"audit-bad.edx","rb");if(game_read_checked(&g,f))ok=0;fclose(f);
  game_init(&g);g.player=7;OPEN(f,"audit-bad.edx","wb");fwrite(&g,sizeof g,1,f);fclose(f);OPEN(f,"audit-bad.edx","rb");if(game_read_checked(&g,f))ok=0;fclose(f);
  {Base base;base_init(&base);if(base_load(&base,"audit-bad.edx"))ok=0;base_free(&base);}remove("audit-bad.edx");
  {Line l;line_init(&l,BLACK);for(int i=0;i<GAME_SIZE;++i)line_push(&l,PASS);if(line_push(&l,PASS)||l.n_moves!=GAME_SIZE)ok=0;}
  printf("BAD input refused ok=%d\n",ok);if(!ok)return 2;}
 else if(!strcmp(t,"wthortrunc")){ /* v4.5.5-nikque.16: a wthor file that cannot be read completely is not loaded, and no game is added to it */
  Base b;Game g;FILE *f;long n;char buf[1024];int ok;remove("audit-trunc.wtb");base_init(&b);for(int i=0;i<3;++i){game_init(&g);text_to_game(i?"f5f6e6f4":"f5d6c3",&g);base_append(&b,&g);}
  ok=base_save(&b,"audit-trunc.wtb");base_free(&b);{Base c;base_init(&c);ok=ok&&base_load(&c,"audit-trunc.wtb")&&c.n_games==3;base_free(&c);}
  OPEN(f,"audit-trunc.wtb","rb");n=fread(buf,1,sizeof buf,f);fclose(f);OPEN(f,"audit-trunc.wtb","wb");fwrite(buf,1,n-30,f);fclose(f);{Base c;base_init(&c);ok=ok&&!base_load(&c,"audit-trunc.wtb");base_free(&c);} /* (a truncated wthor file is not loaded) */
  base_init(&b);game_init(&g);text_to_game("f5f4",&g);base_append(&b,&g);ok=ok&&!base_save(&b,"audit-trunc.wtb");base_free(&b);OPEN(f,"audit-trunc.wtb","rb");fseek(f,0,SEEK_END);ok=ok&&ftell(f)==n-30;fclose(f);
  printf("WTHOR truncated file kept ok=%d\n",ok);remove("audit-trunc.wtb");remove("WTHOR.JOU");if(!ok)return 2;}
 else if(!strcmp(t,"cassiolist")){ /* v4.5.5-nikque.16: the list of the positions of Cassio keeps every position */
  init_engine(1);
  Engine *e=calloc(1,sizeof *e);Board b[3];int ok;e->search=engine_create_search();e->last_position.n=0;
  for(int i=0;i<3;++i){b[i]=late_board(20+i);is_position_new(e,b+i);}
  ok=e->last_position.n==3&&board_equal(e->last_position.board,b+2)&&board_equal(e->last_position.board+1,b+1)&&board_equal(e->last_position.board+2,b);
  ok=ok&&!is_position_new(e,b);printf("CASSIO position list of 3 ok=%d\n",ok);engine_free(e->search);free(e);if(!ok)return 2;}
 else if(!strcmp(t,"parsers")){ /* v4.5.5-nikque.16: D:HH:MM:SS times, "P@" alone, option files that read themselves, mode */
  int ok=string_to_time("0:1:0:0")==3600000&&string_to_time("1:0:0:0")==86400000&&string_to_time("1:00:00")==3600000&&string_to_time("1:30")==90000&&string_to_time("2:03.5")==123500;
  /* an empty field is 0 (up to v4.5.5-nikque.26 the field before it: "5:" was 5 minutes 5 seconds) */
  printf("PARSERS times with an empty field: 5: %lld ms, 1:: %lld ms, 2:3: %lld ms\n",string_to_time("5:"),string_to_time("1::"),string_to_time("2:3:"));
  ok=ok&&string_to_time("5:")==300000&&string_to_time("1::")==3600000&&string_to_time("2:3:")==7380000;
  char *p=malloc(3);strcpy(p,"P@");ok=ok&&string_to_coordinate(p)==NOMOVE;free(p);p=malloc(2);strcpy(p,"@");ok=ok&&string_to_coordinate(p)==NOMOVE;free(p);
  ok=ok&&string_to_coordinate("P@d3")==D3&&string_to_coordinate("@@@@")==PASS;
  FILE *f;OPEN(f,"audit-loop.ini","w");fputs("option-file audit-loop.ini\nmode 9\n",f);fclose(f);options_parse("audit-loop.ini");options_bound();ok=ok&&options.mode==3;remove("audit-loop.ini");
  printf("PARSERS times, coordinates, option-file loop, mode ok=%d\n",ok);if(!ok)return 2;}
 else if(!strcmp(t,"tools")){ /* v4.5.5-nikque.16: opening names, shapes after a pass, the moves of an OBF line */
  int ok=1;const char *l;Board b;unsigned seed=3;int found=0;OBF obf;FILE *f;
  l=opening_get_line("tigre centrale");ok=ok&&l&&!strcmp(l,"f5d6c3d3c4f4c5");l=opening_get_line("tigre");ok=ok&&l&&!strcmp(l,"f5d6c3d3c4");
  while(!found){board_init(&b);for(;;){unsigned long long m=board_get_moves(&b);if(!m){Board p=b;board_pass(&p);if(board_get_moves(&p)&&board_count_empties(&b)>3)found=1;break;}int k=(int)((seed=seed*1103515245+12345)>>16);k%=bit_count(m);while(k--)m&=m-1;board_next(&b,first_bit(m),&b);}}
<<<<<<< HEAD
  {Board p=b;board_pass(&p);shapehash_init(&sh,12);boardcache_init(&bc,12);ok=ok&&count_shape(&sh,&bc,&b,1,false)==(unsigned long long)bit_count(board_get_moves(&p));shapehash_delete(&sh);boardcache_delete(&bc);}
=======
  {Board p=b;board_pass(&p);
#ifdef BEFORE_38
   ShapeHash sh;BoardCache bc;shapehash_init(&sh,12);boardcache_init(&bc,12);ok=ok&&count_shape(&sh,&bc,&b,1)==(unsigned long long)bit_count(board_get_moves(&p));shapehash_delete(&sh);boardcache_delete(&bc);}
#else
   KeySet *now=key_set_of_board(&b),*shape=key_set_new(1);positions_get_next(now,8,NULL,shape);ok=ok&&key_set_count(shape)==(unsigned long long)bit_count(board_get_moves(&p));key_set_delete(now);key_set_delete(shape);}
#endif
>>>>>>> d7c5984 (base のコマンドと count・perft を、何本ものスレッドで行う)
  OPEN(f,"audit-moves.obf","w");fputs("---------------------------OX------XO--------------------------- X",f);for(int i=0;i<40;++i)fputs(";f5:+1",f);fputs(";\n",f);fclose(f);
  OPEN(f,"audit-moves.obf","r");memset(&obf,0,sizeof obf);obf_read(&obf,f);fclose(f);ok=ok&&obf.n_moves==MAX_MOVE;obf_free(&obf);remove("audit-moves.obf");
  printf("TOOLS opening names, shapes after a pass, OBF moves ok=%d\n",ok);if(!ok)return 2;}
 else if(!strcmp(t,"unique")){ /* v4.5.5-nikque.16: base unique sorts the games (the first ones kept, in order); games from other boards differ */
  Base b;Game g,c;int ok;base_init(&b);
  for(int i=0;i<300;++i){game_init(&g);text_to_game(i%3?"f5d6c3":"f5f6e6f4",&g);sprintf(g.name[0],"p%d",i%50);base_append(&b,&g);}
  c=g;c.initial_board.player^=1ULL<<A1;base_append(&b,&c);base_unique(&b);
  ok=b.n_games==101&&!strcmp(b.game[0].name[0],"p0")&&b.game[0].move[1]==F6&&!strcmp(b.game[1].name[0],"p1")&&b.game[1].move[1]==D6&&!board_equal(&b.game[100].initial_board,&b.game[99].initial_board);
  printf("BASE unique: %d games kept (101 expected) ok=%d\n",b.n_games,ok);base_free(&b);if(!ok)return 2;}
 else if(!strcmp(t,"importscore")){ /* a line of a text book whose leaf score is out of -64..64 holds no position (up to v4.5.5-nikque.26 300 was read as 44) */
  Board b[3];char s[80],m[4];FILE *f;Book k={0};const int score[3]={6,300,-65};int ok;board_init(b);board_next(b,F5,b+1);board_next(b+1,(int)first_bit(board_get_moves(b+1)),b+2);
  OPEN(f,"audit-import.txt","w");for(int i=0;i<3;++i){move_to_string((int)first_bit(board_get_moves(b+i)),BLACK,m);fprintf(f,"%s,10,%s,%d\n",board_to_string(b+i,BLACK,s),m,score[i]);}fclose(f);
  ok=book_import(&k,"audit-import.txt");Position *p=ok?book_probe(&k,b):NULL;
  printf("IMPORT leaf scores 6, 300, -65: imported=%d positions=%u (1 expected), leaf score of the first %d\n",ok,ok?k.n_nodes:0,p?p->leaf.score:-999);
  for(int i=1;ok&&i<3;++i){Position *q=book_probe(&k,b+i);if(q)printf("IMPORT line %d imported with the leaf score %d\n",i+1,q->leaf.score);}
  ok=ok&&k.n_nodes==1&&p&&p->leaf.score==6;if(k.array)book_free(&k);remove("audit-import.txt");if(!ok)return 2;}
 else if(!strcmp(t,"mergeorient")){ /* book merge of a position written in another orientation (a book file of another tool): the merge links it
   (up to v4.5.5-nikque.26 it was put in the bucket of its board as written, linked to nothing, then moved by book fix) */
  Search s;init_search(&s,1);Book src={0},d={0};Position p;Board b,x,u;int m=NOMOVE,ok;const int first[4]={F5,D3,C4,E6};board_init(&b);
  for(int i=0;i<4&&m==NOMOVE;++i){board_next(&b,first[i],&x);board_unique(&x,&u);if(!board_equal(&x,&u))m=first[i];}
  if(m==NOMOVE)return 2;
  book_init(&src);position_init(&p);p.board=x;p.level=1;p.leaf.move=(unsigned char)first_bit(board_get_moves(&x));p.leaf.score=0;p.score.value=0;if(book_add(&src,&p)<=0||!book_save(&src,"audit-merge-orient.dat"))return 2;book_free(&src);
  d.search=&s;book_new(&d,1,49);ok=book_merge_file(&d,"audit-merge-orient.dat");
  if(ok){book_link_parallel(&d);book_fix(&d);book_negamax(&d);} /* (as play_book_merge) */
  Position *r=book_probe(&d,&b),*c=book_probe(&d,&x);
  printf("MERGE a position in another orientation: merged=%d positions=%u, links of the root %d, position found=%d\n",ok,d.n_nodes,r?r->n_link:-1,c!=NULL);
  ok=ok&&d.n_nodes==2&&r&&r->n_link>0&&c;
  /* the same position twice, in two orientations: a duplicated position, as the same board twice (the merge is refused) */
  book_init(&src);position_init(&p);p.board=x;p.level=1;if(book_add(&src,&p)<=0)return 2;position_init(&p);p.board=u;p.level=1;if(book_add(&src,&p)<=0||!book_save(&src,"audit-merge-orient.dat"))return 2;book_free(&src);
  book_free(&d);d.search=&s;book_new(&d,1,49);int twice=book_merge_file(&d,"audit-merge-orient.dat");
  printf("MERGE the same position in two orientations to a new book: merged=%d positions=%u\n",twice,d.n_nodes);ok=ok&&!twice&&d.n_nodes==1;
  book_free(&d);search_free(&s);remove("audit-merge-orient.dat");if(!ok)return 2;}
 else if(!strcmp(t,"deviate254")){ /* book deviate2/3 export with a cumulative loss above 254: reduced with the warning of book deviate2/3, in book_deviate_export
   (up to v4.5.5-nikque.26 edax.c and libedax.c each had their own: libedax said "cumulative loss = 300 is out of range") */
  if(!have_fixture())return 2;Search s;init_search(&s,1);Book k={0};Board b;char *e;long long n;int ok;
  if(!book_load(&k,FIXTURE))return 2;k.search=&s;board_init(&b);
  if(!capture_begin(2))return 2;n=book_deviate_export(&k,&b,NULL,3,2,300,"audit-dev254.txt",BOOK_EXPORT_ALL);e=capture_end();
  ok=e&&strstr(e,"WARNING: total loss 300 reduced to 254")!=NULL;
  printf("DEVIATE export with the cumulative loss 300: %lld lines, the warning \"total loss 300 reduced to 254\"=%d\n",n,ok);
  free(e);remove("audit-dev254.txt");book_free(&k);search_free(&s);if(!ok)return 2;}
 else if(!strcmp(t,"deviateexport")){ /* the words after the numbers of book deviate, deviate2, deviate3: a file name between quotes may hold spaces; a name too long,
   a quote not closed and a word other than export are errors, and the book is not expanded (up to v4.5.5-nikque.26 the name was cut, and another word skipped) */
  if(!have_fixture())return 2;options.book_file=FIXTURE;init_engine(1);UI *ui=ui_new();ui->type=UI_EDAX;ui_init_edax(ui);Play *play=ui->play;
  static char long_name[FILENAME_MAX+64];strcpy(long_name,"export ");memset(long_name+7,'a',FILENAME_MAX+5);long_name[7+FILENAME_MAX+5]=0;
  static const struct{const char *param;bool handled;const char *file,*said;}c[]={
   {"",false,NULL,NULL},{"   ",false,NULL,NULL},{"export audit-dev-a.txt ends",true,"audit-dev-a.txt","lines written"},
   {"export \"audit dev b.txt\" all",true,"audit dev b.txt","lines written"},{"EXPORT \"audit dev c.txt\"",true,"audit dev c.txt","lines written"},
   {"exprot audit-dev-d.txt",true,NULL,"unknown word exprot"},{"7",true,NULL,"unknown word 7"},{"export \"audit dev e.txt",true,NULL,"quote"},
   {"export",true,NULL,"no file"},{"export \"\" all",true,NULL,"no file"},{long_name,true,NULL,"too long"}};
  int ok=1;
  for(int i=0;i<(int)(sizeof c/sizeof *c);++i){char *said;bool handled;if(c[i].file)remove(c[i].file);
   if(!capture_begin(1))return 2;handled=deviate_export(play,c[i].param,3,2,4);said=capture_end();
   const bool written=c[i].file?file_exists(c[i].file):true,told=!c[i].said||(said&&strstr(said,c[i].said));
   printf("DEVIATE \"%.40s\": handled=%d (%d expected), file written=%d, told \"%s\"=%d\n",c[i].param,handled,c[i].handled,written,c[i].said?c[i].said:"",told);
   ok=ok&&handled==c[i].handled&&written&&told;free(said);if(c[i].file)remove(c[i].file);}
  ok=ok&&!file_exists("audit-dev-d.txt")&&!file_exists("audit dev e.txt")&&!file_exists("\"audit");
  ui_free_edax(ui);ui_delete(ui);if(!ok)return 2;}
 else if(!strcmp(t,"configpath")){ /* config.ini next to the program; with a name of its folder too long, none (up to v4.5.5-nikque.26 the one of the current folder, with the warning of a program started without its folder) */
  static char exe[FILENAME_MAX+64];char c[FILENAME_MAX+1];int ok;
  get_config_file_path("C:\\x\\edax.exe",c);ok=!strcmp(c,"C:\\x\\config.ini");get_config_file_path("bin/edax",c);ok=ok&&!strcmp(c,"bin/config.ini");get_config_file_path("edax",c);ok=ok&&!strcmp(c,"config.ini");
  printf("CONFIG next to the program ok=%d\n",ok);
  memset(exe,'a',FILENAME_MAX);exe[FILENAME_MAX-6]='\\';strcpy(exe+FILENAME_MAX-5,"edax");strcpy(c,"x");get_config_file_path(exe,c);
  printf("CONFIG of a program in a folder of %d characters: \"%s\" (none expected)\n",FILENAME_MAX-6,c);ok=ok&&c[0]==0;if(!ok)return 2;}
 else if(!strcmp(t,"histogram")){ /* histogram_print (weval) with rows and columns of 0 and 1 position: no division by 0 (up to v4.5.5-nikque.26 nan and inf were printed) */
  static unsigned long long h[129][65];char *out;int ok;histogram_init(h);
  if(!capture_begin(1))return 2;histogram_print(h);h[64][32]=1;h[70][40]=1;h[70][41]=1;histogram_print(h);out=capture_end();if(!out)return 2;
  for(char *c=out;*c;++c)*c=(char)tolower((unsigned char)*c);
  ok=!strstr(out,"nan")&&!strstr(out,"inf")&&!strstr(out,"ind");printf("HISTOGRAM of 0, then 3 positions: %d characters, without nan nor inf=%d\n",(int)strlen(out),ok);free(out);
  /* histogram_stats of no position: no division by 0 (up to v4.5.5-nikque.26 nan was printed) */
  histogram_init(h);if(!capture_begin(1))return 2;histogram_stats(h);out=capture_end();if(!out)return 2;
  for(char *c=out;*c;++c)*c=(char)tolower((unsigned char)*c);
  {const int ok0=!strstr(out,"nan")&&!strstr(out,"inf")&&!strstr(out,"ind");printf("HISTOGRAM stats of 0 position: without nan nor inf=%d\n",ok0);ok=ok&&ok0;}free(out);
  /* histogram_stats of 1 position, then of 3 positions of the same evaluation: no variance, no division by 0 */
  histogram_init(h);h[64][32]=1;if(!capture_begin(1))return 2;histogram_stats(h);h[70][40]=2;h[70][41]=1;h[64][32]=0;histogram_stats(h);out=capture_end();if(!out)return 2;
  for(char *c=out;*c;++c)*c=(char)tolower((unsigned char)*c);
  {const int ok1=!strstr(out,"nan")&&!strstr(out,"inf")&&!strstr(out,"ind")&&strstr(out,"undefined");printf("HISTOGRAM stats of 1 position, of 1 evaluation: without nan nor inf=%d\n",ok1);ok=ok&&ok1;}free(out);
  /* every row and column of many positions: the text, as before (its hash) */
  for(int i=0;i<129;++i)for(int j=0;j<65;++j)h[i][j]=1+rr()%5;
  if(!capture_begin(1))return 2;histogram_print(h);out=capture_end();if(!out)return 2;{unsigned long long x=1469598103934665603ULL;for(char *c=out;*c;++c)x=(x^(unsigned char)*c)*1099511628211ULL;printf("HISTOGRAM of random counts: %d characters, hash %016llx\n",(int)strlen(out),x);}
  free(out);
  if(!capture_begin(1))return 2;histogram_stats(h);out=capture_end();if(!out)return 2;{unsigned long long x=1469598103934665603ULL;for(char *c=out;*c;++c)x=(x^(unsigned char)*c)*1099511628211ULL;printf("HISTOGRAM stats of random counts: %d characters, hash %016llx\n",(int)strlen(out),x);}
  free(out);if(!ok)return 2;}
 else if(!strcmp(t,"gameio")){ /* game files: a ggf or sgf game cut by the end of the file, dates and numbers, sgf of a game from a position, the hash of a corrected
   game, the nboard game command, the names of the files of a wthor base, the year and depth of a wthor file, OBF boards and output, opening names */
  int ok=1,r;Base b;FILE *f;Game g,h;char s[256];long n0,n1;
  static const char *ggf[2]={"(;GM[othello]PB[a]PW[b]B[f5]W[d6];)\n(;GM[othello]PB[c]PW[d]B[f5]W[f6];)\n","(;GM[othello]PB[e]B[f5]W["};
  static const char *sgf[2]={"(;FF[4]GM[2]SZ[8]PB[a]PW[b];B[f5];W[d6])\n(;FF[4]GM[2]SZ[8]PB[c]PW[d];B[f5];W[f6])\n","(;FF[4]GM[2]SZ[8];B[f5];W["};
  for(int k=0;k<2;++k){const char *name=k?"audit-cut.sgf":"audit-cut.ggf";const char **x=k?sgf:ggf;
   OPEN(f,name,"wb");fputs(x[0],f);fclose(f);base_init(&b);r=base_load(&b,name);printf("GAMEIO %s of 2 complete games: loaded=%d games=%d\n",name,r,b.n_games);ok=ok&&r&&b.n_games==2;base_free(&b);
   OPEN(f,name,"wb");fputs(x[0],f);fputs(x[1],f);n0=ftell(f);fclose(f);base_init(&b);r=base_load(&b,name);if(r)base_replace(&b,name); /* (as base correct) */
   base_free(&b);OPEN(f,name,"rb");fseek(f,0,SEEK_END);n1=ftell(f);fclose(f);
   printf("GAMEIO %s with a game cut by its end: loaded=%d (0 expected), size %ld -> %ld\n",name,r,n0,n1);ok=ok&&!r&&n0==n1;remove(name);}
  {static const struct{const char *dt;int y,mo,d,h;}c[]={{"DT[2003.11.21_17:32:51.met]",2003,11,21,17},{"DT[2003.11]",0,0,0,-1},{"DT[2003.13.21_17:32:51]",0,0,0,-1},{"DT[1069432371]",0,0,0,-1}};
   for(int i=0;i<4;++i){sprintf(s,"(;GM[othello]%sB[f5];)\n",c[i].dt);OPEN(f,"audit-date.ggf","wb");fputs(s,f);fclose(f);OPEN(f,"audit-date.ggf","r");game_import_ggf(&g,f);fclose(f);
    printf("GAMEIO GGF %s: %d.%d.%d %d h\n",c[i].dt,g.date.year,g.date.month,g.date.day,g.date.hour);ok=ok&&g.date.year==c[i].y&&g.date.month==c[i].mo&&g.date.day==c[i].d&&g.date.hour==c[i].h&&g.move[0]==F5;}
   remove("audit-date.ggf");}
  OPEN(f,"audit-num.pgn","wb");fputs("[Date \"2003.01.05\"]\n[Time \"10:20:30\"]\n\n1. f5 d6 99999999999999999999. c3 1-99999999999999999999\n\n[Date \"99999.01.01\"]\n\n1. f5 *\n",f);fclose(f);
  OPEN(f,"audit-num.pgn","r");game_import_pgn(&g,f);game_import_pgn(&h,f);fclose(f);remove("audit-num.pgn");
  printf("GAMEIO PGN date %d.%d.%d %d:%d:%d, moves %d %d %d; date 99999.01.01 read as year %d (0 expected)\n",g.date.year,g.date.month,g.date.day,g.date.hour,g.date.minute,g.date.second,g.move[0],g.move[1],g.move[2],h.date.year);
  ok=ok&&g.date.year==2003&&g.date.month==1&&g.date.day==5&&g.date.hour==10&&g.date.minute==20&&g.date.second==30&&g.move[0]==F5&&g.move[1]==D6&&g.move[2]==C3&&h.date.year==0;
  {Line line;Board pos,e1,e2;game_init(&g);text_to_game("f5d6c3",&g);game_get_board(&g,3,&pos);line_init(&line,WHITE);line_push(&line,D3);line_push(&line,C4);line_to_game(&pos,&line,&h);strcpy(h.name[0],"x");
   game_init(&g);text_to_game("f5d6c3d3c4",&g);OPEN(f,"audit-pos.sgf","wb");game_export_sgf(&h,f);game_export_sgf(&g,f);fclose(f);base_init(&b);r=base_load(&b,"audit-pos.sgf");remove("audit-pos.sgf");
   const int same=r&&b.n_games==2&&board_equal(&b.game[0].initial_board,&pos)&&b.game[0].player==WHITE&&b.game[0].move[0]==D3&&b.game[0].move[1]==C4&&b.game[0].move[2]==NOMOVE
    &&game_get_board(b.game,2,&e1)&&game_get_board(&h,2,&e2)&&board_equal(&e1,&e2)&&board_equal(&b.game[1].initial_board,&g.initial_board)&&b.game[1].player==BLACK&&!memcmp(b.game[1].move,g.move,60);
   printf("GAMEIO SGF of a game from a position (white to move) and of a game from the start, saved and read: the same=%d\n",same);ok=ok&&same;base_free(&b);
   /* a game whose end is replaced (base correct): the hash of its new moves, the hash of the same game read from a text */
   game_init(&g);text_to_game("f5d6c3d3c4f4",&g);line_init(&line,WHITE);line_push(&line,B3);line_push(&line,C5);game_append_line(&g,&line,5);game_init(&h);text_to_game("f5d6c3d3c4b3c5",&h);
   base_init(&b);base_append(&b,&g);base_append(&b,&h);base_unique(&b);
   printf("GAMEIO hash of a game whose end is replaced %08llx, of the same game read %08llx, games after base unique %d (1 expected)\n",g.hash,h.hash,b.n_games);ok=ok&&g.hash==h.hash&&b.n_games==1;base_free(&b);}
  {static const struct{const char *s;int r;}c[]={{"(;GM[Othello]PB[a]PW[b]B[F5]W[D6];)",D6},{"(;GM[Othello]PB[a]B[F5]",-1},{"nothing",-1},{"(;GM[Othello]BO[8 x]B[F5];)",-1},{"(;GM[Othello]B[F5]W[Z9];)",-1},{"(;GM[Othello]B[F5]W[D6]XYZW[1];)",-1}};
   for(int i=0;i<(int)(sizeof c/sizeof *c);++i){r=parse_ggf(&g,c[i].s);printf("GAMEIO nboard game \"%s\": %d (%d expected)\n",c[i].s,r,c[i].r);ok=ok&&r==c[i].r;}}
  {static char longname[FILENAME_MAX*2+16];WthorBase w;memset(longname,'a',sizeof longname-1);longname[FILENAME_MAX+8]='/';strcpy(longname+FILENAME_MAX+9,"x.wtb");
   r=wthor_load(&w,longname);wthor_free(&w);const int saved=wthor_save(&w,longname);printf("GAMEIO wthor base in a folder of %d characters: loaded=%d saved=%d (0 expected)\n",FILENAME_MAX+8,r,saved);ok=ok&&!r&&!saved;}
  {WthorHeader hd;WthorGame wg,w0;WthorBase w;
#ifdef _WIN32
   CreateDirectoryA("audit-wthor",NULL);
#else
   mkdir("audit-wthor",0777);
#endif
   wthor_header_set(&hd,0,1,1999);OPEN(f,"audit-wthor/WTHOR.JOU","wb");wthor_header_write(&hd,f);char name[20]="?";fwrite(name,1,20,f);fclose(f);
   wthor_header_set(&hd,1,0,1999);hd.depth=22;OPEN(f,"audit-wthor/a.wtb","wb");wthor_header_write(&hd,f);game_init(&g);text_to_game("f5d6c3d3c4",&g);game_to_wthor(&g,&wg);wg.black=wg.white=0;fwrite(&wg,sizeof wg,1,f);fclose(f);
   base_init(&b);game_init(&g);text_to_game("f5f6",&g);base_append(&b,&g);r=base_save(&b,"audit-wthor/a.wtb");base_free(&b);
   OPEN(f,"audit-wthor/a.wtb","rb");wthor_header_read(&hd,f);n0=(long)fread(&w0,sizeof w0,1,f);fclose(f);
   printf("GAMEIO a game added to a wthor file of 1999, depth 22: saved=%d games=%d year %d depth %d, first game kept=%d\n",r,hd.n_games,hd.game_year,hd.depth,n0==1&&!memcmp(&w0,&wg,sizeof wg));
   ok=ok&&r&&hd.n_games==2&&hd.game_year==1999&&hd.depth==22&&n0==1&&!memcmp(&w0,&wg,sizeof wg);
   r=wthor_load(&w,"audit-wthor/a.wtb")&&wthor_save(&w,"audit-wthor/a.wtb");wthor_free(&w);OPEN(f,"audit-wthor/a.wtb","rb");wthor_header_read(&hd,f);fclose(f);
   printf("GAMEIO wthor file loaded and saved: %d, year %d depth %d\n",r,hd.game_year,hd.depth);ok=ok&&r&&hd.game_year==1999&&hd.depth==22;
   remove("audit-wthor/a.wtb");remove("audit-wthor/WTHOR.JOU");remove("audit-wthor/WTHOR.TRN");
#ifdef _WIN32
   RemoveDirectoryA("audit-wthor");
#else
   rmdir("audit-wthor");
#endif
  }
  {OBF obf;char *tmp;FILE *in,*out;OPEN(f,"audit-obf.obf","wb");fputs("--------------------------XO------------------------------------- X;\n---------------------------OX------XO--------------------------- X;\n",f);fclose(f);
   OPEN(in,"audit-obf.obf","r");memset(&obf,0,sizeof obf);r=obf_read(&obf,in);obf_free(&obf);const int r2=obf_read(&obf,in);obf_free(&obf);fclose(in);
   printf("GAMEIO OBF board of 2 discs: %d (skipped %d expected), of 4 discs: %d\n",r,OBF_PARSE_SKIP,r2);ok=ok&&r==OBF_PARSE_SKIP&&r2==OBF_PARSE_OK;
   /* an output is only replaced once the input is read to its end */
   OPEN(f,"audit-out.obf","wb");fputs("old\n",f);fclose(f);OPEN(in,"audit-obf.obf","r");out=obf_output_open("audit-out.obf",&tmp);if(!out)return 2;fputs("new\n",out);
   r=obf_output_close(out,"audit-out.obf",tmp,in);OPEN(f,"audit-out.obf","rb");n0=(long)fread(s,1,sizeof s-1,f);s[n0]=0;fclose(f);printf("GAMEIO OBF output of an input not read to its end: replaced=%d, \"%.3s\"\n",r,s);ok=ok&&!r&&!strcmp(s,"old\n");
   OPEN(in,"audit-obf.obf","r");while(fgets(s,sizeof s,in));out=obf_output_open("audit-out.obf",&tmp);if(!out)return 2;fputs("new\n",out);r=obf_output_close(out,"audit-out.obf",tmp,in);
   OPEN(f,"audit-out.obf","rb");n0=(long)fread(s,1,sizeof s-1,f);s[n0]=0;fclose(f);printf("GAMEIO OBF output of an input read to its end: replaced=%d, \"%.3s\"\n",r,s);ok=ok&&r&&!strncmp(s,"new",3); /* (written as text) */
   remove("audit-out.obf");remove("audit-obf.obf");}
  {const char *l1=opening_get_line("heath"),*l2=opening_get_line("heath #2"),*l3=opening_get_line("ganglion #2"),*l4=opening_get_line("ganglion #3"),*l5=opening_get_line("tigre");Board x;Move m;const char *e;int bad=0,same=0;
   printf("GAMEIO opening heath: %s, heath #2: %s, ganglion #2: %s, ganglion #3: %s\n",l1?l1:"-",l2?l2:"-",l3?l3:"-",l4?l4:"-");
   ok=ok&&l1&&!strcmp(l1,"f5f6e6f4g5")&&l2&&!strcmp(l2,"f5f6e6d6e7")&&l3&&!strcmp(l3,"f5d6c4g5")&&!l4&&l5&&!strcmp(l5,"f5d6c3d3c4");
   board_init(&x);e="f5f6e6d6e7f4";while(*e){const char *n=parse_move(e,&x,&m);if(n==e)break;board_update(&x,&m);e=n;}e=opening_get_english_name(&x);
   printf("GAMEIO english name of f5f6e6d6e7f4: %s\n",e?e:"-");ok=ok&&e&&!strcmp(e,"heath-chimney, \"mass-turning\"");
   for(const OpeningName *o=OPENING_NAME;o->name;++o){board_init(&x);e=o->line;while(*e){const char *n=parse_move(e,&x,&m);if(n==e||m.x==PASS)break;board_update(&x,&m);e=n;}if(*e)++bad;}
   for(const PositionName *p=POSITION_NAME;p->name;++p)for(const PositionName *q=POSITION_NAME;q<p;++q)same+=board_equal(&p->board,&q->board);
   for(const PositionName *p=NOM_POSITION;p->name;++p)for(const PositionName *q=NOM_POSITION;q<p;++q)same+=board_equal(&p->board,&q->board);
   printf("GAMEIO opening lines that are not legal: %d, boards of two names: %d (0 expected)\n",bad,same);ok=ok&&!bad&&!same;}
  if(!ok)return 2;}
 /* GTP: time_settings in ms without overflow, a time out of range keeps the clock; reg_genmove keeps the game (also a forced pass) */
 else if(!strcmp(t,"gtpclock")||!strcmp(t,"gtpregpass")){
  if(!have_fixture())return 2;options.book_file=(char*)FIXTURE;init_engine(1);options.level=1;UI *ui=ui_new();ui->type=UI_GTP;ui_init_gtp(ui);int ok=1;Play *p=ui->play;
  if(!strcmp(t,"gtpclock")){
   event_add_message(&ui->event,string_duplicate("time_settings 3000000 0 0"));event_add_message(&ui->event,string_duplicate("quit"));ui_loop_gtp(ui);long long t1=options.time;ok&=(t1==3000000000LL);
   event_add_message(&ui->event,string_duplicate("time_settings 3000000000 0 0"));event_add_message(&ui->event,string_duplicate("time_settings -5 0 0"));event_add_message(&ui->event,string_duplicate("quit"));ui_loop_gtp(ui);ok&=(options.time==3000000000LL);
   printf("GTP CLOCK 3000000 s=%lld ms, after out of range=%lld ms\n",t1,options.time);
  } else {
   char s[80];memset(s,'-',64);memcpy(s,"OXXX",4);strcpy(s+64," X");play_set_board(p,s); /* black to move, no black move, white has e1 */
   Board b0=p->board;int p0=p->player,i0=p->i_game,n0=p->n_game;long long l0=p->time[BLACK].left,l1=p->time[WHITE].left;
   event_add_message(&ui->event,string_duplicate("reg_genmove white"));event_add_message(&ui->event,string_duplicate("quit"));ui_loop_gtp(ui);
   int same=board_equal(&b0,&p->board)&&p0==p->player&&i0==p->i_game&&n0==p->n_game&&l0==p->time[BLACK].left&&l1==p->time[WHITE].left;ok&=same;
   event_add_message(&ui->event,string_duplicate("genmove white"));event_add_message(&ui->event,string_duplicate("quit"));ui_loop_gtp(ui);
   ok&=(p->i_game==i0+2);printf("GTP REG_GENMOVE game kept=%d, genmove then: %d moves (pass and e1)\n",same,p->i_game-i0);
  }
  ui_free_gtp(ui);ui_delete(ui);if(!ok)return 2;}
 /* GGS: a board update with a bad player on turn keeps the game; a good one updates it */
 else if(!strcmp(t,"ggsturn")){
  init_engine(1);options.can_ponder=false;UI *ui=ui_new();play_init(ui->play,&ui->book);play_init(ui->play+1,&ui->book);play_new(ui->play);play_new(ui->play+1);
  GGSClient *c=(GGSClient*)calloc(1,sizeof *c);if(!c)return 2;ui->ggs=c;c->me="edax";c->board->id=(char*)"1.2";c->board->player[0].name=(char*)"edax";c->board->player[1].name=(char*)"opp";
  c->board->move=37;memset(c->board->board,'-',64);memcpy(c->board->board+27,"O*",2);memcpy(c->board->board+35,"***",3);c->board->board[64]=0; /* after f5 */
  c->board->turn='?';ui_ggs_update(ui);int bad=(ui->play->player==BLACK&&ui->play->i_game==0);
  c->board->turn='O';ui_ggs_update(ui);Board e;char s2[80];sprintf(s2,"%s O",c->board->board);board_set(&e,s2);int good=(ui->play->player==WHITE&&ui->play->i_game==1&&board_equal(&e,&ui->play->board));
  printf("GGS TURN bad turn: game kept=%d; good turn: game updated=%d\n",bad,good);
  play_free(ui->play);play_free(ui->play+1);free(c);ui_delete(ui);if(!bad||!good)return 2;}
 else return case_after_37(t);
 return 0;
}
