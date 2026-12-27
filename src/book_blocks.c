/**
 * @file book_blocks.c
 *
 * Book files read and written by several threads (included by book.c, which it needs the positions of).
 *
 * A file is read by blocks of whole records: one thread, or a few, read the next blocks, that one of them cuts at the end of a
 * record (BookReader), while the threads of the book functions decode the blocks already read, each one its own block
 * (book_run_each, see book_run.h). The number of the first position of each block is known, so what the threads do with
 * the positions does not depend on which thread takes which block. The blocks come by batches: a function that changes
 * the book with what it read (book merge) does it between two batches, bucket by bucket, in the order of the file.
 *
 * A file is written in the same way: the threads encode ranges of buckets, one thread writes them in their order.
 *
 * Everything that is not a sound file is left to the functions that read a position after the other, which tell what
 * is wrong: the functions of this file only tell that they could not do it.
 *
 * @date 2026
 * @author Nikque
 */

/** Fewest positions read or written by blocks (below, starting threads takes longer than what they do). */
#define BOOK_BLOCKS_LEAST 2048

/*
 * Reading
 */
#define BOOK_BLOCK_SIZE (1u << 20)   /**< bytes read for a block */
#define BOOK_BATCH_BLOCKS 96         /**< blocks of a batch, at most */
#define BOOK_RECORD_ROOM 1024        /**< more than the largest record */
#define BOOK_READ_THREADS 8          /**< threads that read a file at the same time, at most (each one its own blocks), while it comes fast: see book_batch_read */
#define BOOK_READ_FAST 1             /**< blocks read in a millisecond (1 GB a second) by a file that comes fast */

typedef struct BookBlock {
	unsigned char *data;       /**< whole records */
	size_t size;               /**< bytes of the records */
	unsigned char *raw;        /**< bytes read (the start of the record cut by the end of the block before is put just before them) */
	size_t n_raw;
	unsigned int first;        /**< number of the first position in the file */
	int n;                     /**< number of positions */
	unsigned long long hash;   /**< hash of the records, if the caller needs it (set by the thread that decodes them: see record_hash) */
} BookBlock;

typedef struct BookBatch {
	BookBlock block[BOOK_BATCH_BLOCKS];
	int n;                     /**< number of blocks */
	unsigned int first;        /**< number of the first position */
	unsigned int n_positions;
	bool ok;                   /**< false: a record is cut by the end of the file */
} BookBatch;

typedef struct BookReader {
	FILE *f[BOOK_READ_THREADS];/**< the file, opened once for each thread that reads it */
	int n_files;
	int n_threads;             /**< threads that read the next batch */
	long long start, end;      /**< places of the first position and of the end of the file */
	long long next_raw;        /**< place of the next block to read */
	long long n_used;          /**< bytes of the positions of the blocks cut so far */
	unsigned int n_positions;  /**< positions of the file */
	unsigned int n_cut;        /**< positions in the batches read so far */
	int n_blocks;              /**< blocks of a full batch */
	BookBatch batch[2];
	int next;                  /**< batch being read (or read) */
	BookBatch *given;          /**< last batch given to the caller */
	Thread thread;             /**< reads batch[next] */
	bool reading, failed;
	unsigned char carry[BOOK_RECORD_ROOM]; /**< start of a record cut by the end of a block */
	size_t n_carry;
	unsigned long long hash;   /**< hash of the positions of the batches given before the last one */
	unsigned char *memory;
} BookReader;

typedef struct BookReadWorker {
	BookReader *r;
	volatile int *next;
	int id;
} BookReadWorker;

/** @brief Read the raw blocks of a batch: each thread takes the next one when it is done with one. */
static void* book_raw_read(void *v)
{
	BookReadWorker *w = (BookReadWorker*) v;
	BookReader *r = w->r;
	BookBatch *b = r->batch + r->next;
	int i;

	while ((i = atomic_add_int(w->next, 1)) < r->n_blocks) {
		const long long place = r->next_raw + (long long) i * BOOK_BLOCK_SIZE;
		const long long left = MIN((long long) BOOK_BLOCK_SIZE, r->end - place);
		b->block[i].n_raw = left > 0 && book_file_seek(r->f[w->id], place) ? fread(b->block[i].raw, 1, (size_t) left, r->f[w->id]) : 0;
	}
	return NULL;
}

/**
 * @brief Read a batch: its raw blocks, that are then cut at the end of a record.
 *
 * One thread reads the first batch from its start to its end. The next ones are read by several threads if the file comes fast (it is
 * in the memory of the system, or on a fast disk): the threads share the copy. On a hard disk, threads that read here and there make
 * the disk go back and forth: a file that comes slowly is read by one thread, in order.
 */
static void* book_batch_read(void *v)
{
	BookReader *r = (BookReader*) v;
	BookBatch *b = r->batch + r->next;
	BookReadWorker w[BOOK_READ_THREADS];
	const long long t = real_clock();
	volatile int next = 0;
	int i;

	for (i = 0; i < r->n_threads; ++i) { w[i].r = r; w[i].next = &next; w[i].id = i; }
	thread_run_workers(book_raw_read, w, sizeof *w, r->n_threads, true, false);
	r->next_raw += (long long) r->n_blocks * BOOK_BLOCK_SIZE;
	r->n_threads = r->n_blocks >= (real_clock() - t) * BOOK_READ_FAST ? r->n_files : 1;

	b->n = 0;
	b->first = r->n_cut;
	b->ok = true;
	while (b->n < r->n_blocks && r->n_cut < r->n_positions) {
		BookBlock *k = b->block + b->n;
		const unsigned int n_left = r->n_positions - r->n_cut;
		const size_t have = r->n_carry + k->n_raw;
		unsigned int n = 0;
		size_t pos = 0;

		k->data = k->raw - r->n_carry;
		memcpy(k->data, r->carry, r->n_carry);
		while (n < n_left && have - pos >= POSITION_FIXED_SIZE) {
			const size_t size = POSITION_RECORD_SIZE(k->data[pos + 38]);
			if (size > have - pos) break;
			pos += size;
			++n;
		}
		if (n == 0 || (n < n_left && have - pos > sizeof r->carry)) { b->ok = false; break; } // (the end of the file)
		k->size = pos;
		k->first = r->n_cut;
		k->n = (int) n;
		r->n_cut += n;
		r->n_used += (long long) pos;
		++b->n;
		if (n < n_left) {
			r->n_carry = have - pos;
			memcpy(r->carry, k->data + pos, r->n_carry);
		}
	}
	b->n_positions = r->n_cut - b->first;
	return NULL;
}

/** Open the file again for another thread; not if another file has taken its name since its header was read. */
static FILE* book_reopen(FILE *source, const char *file)
{
	FILE *f = fopen(file, "rb");
	if (f == NULL) return NULL;
#ifdef _WIN32
	BY_HANDLE_FILE_INFORMATION a, b;
	if (GetFileInformationByHandle((HANDLE) _get_osfhandle(_fileno(source)), &a)
		&& GetFileInformationByHandle((HANDLE) _get_osfhandle(_fileno(f)), &b)
		&& a.dwVolumeSerialNumber == b.dwVolumeSerialNumber
		&& a.nFileIndexHigh == b.nFileIndexHigh && a.nFileIndexLow == b.nFileIndexLow) return f;
#else
	struct stat a, b;
	if (fstat(fileno(source), &a) == 0 && fstat(fileno(f), &b) == 0
		&& a.st_dev == b.st_dev && a.st_ino == b.st_ino) return f;
#endif
	fclose(f);
	return NULL;
}

/**
 * @brief Start to read the positions of a book file by blocks.
 *
 * @param r Reader (to be ended with book_reader_close).
 * @param file File name.
 * @param start Place of the first position in the file.
 * @param n_positions Number of positions (from the header).
 * @return false if the memory is exhausted, or the file cannot be opened.
 */
static bool book_reader_open(BookReader *r, FILE *source, const char *file, const long long start, const unsigned int n_positions)
{
	const size_t room = (size_t) BOOK_BLOCK_SIZE + BOOK_RECORD_ROOM;
	int i, k;

	memset(r, 0, sizeof *r);
	r->failed = true;
	r->n_positions = n_positions;
	r->f[0] = book_reopen(source, file);
	if (r->f[0] == NULL) return false;
	setvbuf(r->f[0], NULL, _IONBF, 0); // (whole blocks are read)
	r->n_files = 1;
	r->start = r->next_raw = start;
	if (!book_file_seek(r->f[0], start)) return false;
	r->end = start + book_file_remaining(r->f[0]);
	{	// (fewer blocks for a file that is not large: the memory of the blocks is needed on top of that of the book)
		const long long n = (r->end - r->start) / BOOK_BLOCK_SIZE + 1;
		r->n_blocks = (int) MIN(MIN((long long) BOOK_BATCH_BLOCKS, n / 32 + 16), n);
	}
	while (r->n_files < MIN(MIN(BOOK_READ_THREADS, book_walk_threads()), r->n_blocks)) {
		FILE *f = book_reopen(source, file);
		if (f == NULL) break;
		setvbuf(f, NULL, _IONBF, 0);
		r->f[r->n_files++] = f;
	}
	r->n_threads = 1;
	r->memory = (unsigned char*) malloc(2 * r->n_blocks * room);
	if (r->memory == NULL) return false;
	for (k = 0; k < 2; ++k) for (i = 0; i < r->n_blocks; ++i) r->batch[k].block[i].raw = r->memory + (k * r->n_blocks + i) * room + BOOK_RECORD_ROOM;
	r->failed = false;
	return true;
}

/**
 * @brief Get the next blocks of the file, and start to read those that follow.
 *
 * The blocks given before are no longer used. The hashes of their positions are added to the one of the file.
 *
 * @param r Reader.
 * @return the blocks, NULL after the last one or if the file cannot be read (r->failed).
 */
static BookBatch* book_reader_next(BookReader *r)
{
	BookBatch *b = r->batch + r->next;
	int i;

	if (r->given) for (i = 0; i < r->given->n; ++i) r->hash = hash_mix(r->hash ^ r->given->block[i].hash);
	if (r->reading) { thread_join(r->thread); r->reading = false; }
	else if (r->given == NULL) book_batch_read(r); // (the first one)
	r->given = NULL;
	if (!b->ok) r->failed = true;
	if (r->failed || b->n == 0) return NULL;
	r->next ^= 1;
	if (r->n_cut < r->n_positions) {
		r->reading = thread_create(&r->thread, book_batch_read, r);
		if (!r->reading) book_batch_read(r);
	} else {
		r->batch[r->next].n = 0;
		r->batch[r->next].ok = true;
	}
	r->given = b;
	return b;
}

/**
 * @brief End of the reading.
 *
 * @param r Reader (it may be one that book_reader_open could not start, or that is closed).
 * @return true if all the positions were read (book_reader_next gave NULL), and nothing follows them.
 */
static bool book_reader_close(BookReader *r)
{
	bool ok = false;

	if (r->reading) { thread_join(r->thread); r->reading = false; }
	if (!r->failed && r->given == NULL && r->n_cut == r->n_positions) {
		ok = r->end - r->start == r->n_used
			&& book_file_seek(r->f[0], r->start) && book_file_remaining(r->f[0]) == r->end - r->start; // (the file did not grow)
	}
	while (r->n_files > 0) if (fclose(r->f[--r->n_files]) != 0) ok = false;
	free(r->memory);
	r->memory = NULL;
	r->failed = true;
	return ok;
}

/*
 * Loading
 */
/** What the threads that load a book share. */
typedef struct BookLoad {
	Book *book;                /**< book being loaded */
	Position *pool;
	unsigned int n;            /**< number of positions */
	int n_parts;               /**< the positions of the pool are shared out in parts */
	BookBatch *b;              /**< blocks to decode */
	struct { unsigned long long first, last; int n; bool ordered; } done[BOOK_BATCH_BLOCKS]; /**< buckets of the first and of the last position of each block; positions decoded */
	int *places;               /**< places of each bucket in the pool */
	Position *part;            /**< positions of the blocks, and their buckets */
	unsigned int *bucket;
	int n_owners;              /**< each thread fills its own buckets */
	RaisedFlag wrong;
} BookLoad;

#define LOAD_PARTS(n) ((int) ((n) / 65536) + 1)
#define LOAD_PART(l, i) ((unsigned int) ((unsigned long long) (l)->n * (unsigned int) (i) / (unsigned int) (l)->n_parts))

static void load_free_links(void *v, const int i)
{
	const BookLoad *l = (const BookLoad*) v;
	Position *p = l->pool + LOAD_PART(l, i), *end = l->pool + LOAD_PART(l, i + 1);
	for (; p < end; ++p) position_free(p);
}

/** @brief Release the links of positions that are not in a book yet. */
static void book_pool_free_links(Position *pool, const unsigned int n)
{
	BookLoad l;

	l.pool = pool;
	l.n = n;
	l.n_parts = LOAD_PARTS(n);
	book_run_each(l.n_parts, load_free_links, &l);
}

/** @brief Decode a block into its places in the pool. */
static void load_decode(void *v, const int i)
{
	BookLoad *l = (BookLoad*) v;
	const BookBlock *k = l->b->block + i;
	const unsigned long long mask = (unsigned long long) (l->book->n - 1);
	const unsigned char state = l->book->epoch | POSITION_DONE;
	const unsigned char *h = k->data;
	Position *p = l->pool + k->first;
	unsigned long long before = 0;
	int j;

	l->done[i].ordered = true;
	l->done[i].first = 0;
	for (j = 0; j < k->n; ++j, ++p) {
		unsigned long long c;
		h = position_decode(p, h, l->book);
		if (h == NULL) break;
		p->state = state;
		c = board_get_hash_code(&p->board) & mask;
		if (j == 0) l->done[i].first = c;
		else if (c < before) l->done[i].ordered = false;
		before = c;
	}
	l->done[i].last = before;
	l->done[i].n = j;
}

/** @brief Make the buckets of a part of the pool (see book_index_pool). */
static void load_index(void *v, const int t)
{
	BookLoad *l = (BookLoad*) v;
	Position *pool = l->pool;
	const unsigned long long mask = (unsigned long long) (l->book->n - 1);
	unsigned int i = LOAD_PART(l, t);
	const unsigned int end = LOAD_PART(l, t + 1);

	if (i > 0 && i < end) { // (the bucket of the position before belongs to the part before)
		const unsigned long long b = board_get_hash_code(&pool[i - 1].board) & mask;
		while (i < end && (board_get_hash_code(&pool[i].board) & mask) == b) ++i;
	}
	while (i < end) {
		unsigned long long code = board_get_hash_code(&pool[i].board);
		const unsigned long long b = code & mask;
		PositionArray *a = l->book->array + b;
		int k = 0;
		a->positions = pool + i;
		a->in_pool = 1;
		do {
			if (position_array_find(a, &pool[i].board, position_tag(code)) >= 0) { flag_set(&l->wrong); return; }
			if (k < POSITION_TAGS) a->tag[k] = position_tag(code);
			a->n = ++k;
			if (++i == l->n) break;
			code = board_get_hash_code(&pool[i].board);
		} while ((code & mask) == b);
	}
}

/**
 * @brief Make the buckets of a book whose positions are in its pool in the order of the buckets.
 * @return false if a position is there twice.
 */
static bool book_index_pool(Book *loaded, Position *pool, const unsigned int n)
{
	BookLoad l;

	l.book = loaded;
	l.pool = pool;
	l.n = n;
	l.n_parts = LOAD_PARTS(n);
	l.wrong.set = 0;
	book_run_each(l.n_parts, load_index, &l);
	return !flag_is_set(&l.wrong);
}

/** @brief Count the positions of each bucket, for a part of the pool. */
static void load_count(void *v, const int i)
{
	const BookLoad *l = (const BookLoad*) v;
	const unsigned long long mask = (unsigned long long) (l->book->n - 1);
	const Position *p = l->pool + LOAD_PART(l, i), *end = l->pool + LOAD_PART(l, i + 1);
	for (; p < end; ++p) atomic_add_int(l->places + (board_get_hash_code(&p->board) & mask), 1);
}

/** @brief Decode a block, and find the buckets of its positions. */
static void load_decode_part(void *v, const int i)
{
	BookLoad *l = (BookLoad*) v;
	const BookBlock *k = l->b->block + i;
	const unsigned long long mask = (unsigned long long) (l->book->n - 1);
	const unsigned char *h = k->data;
	unsigned int j = k->first - l->b->first;
	const unsigned int end = j + (unsigned int) k->n;

	for (; j < end && h; ++j) {
		h = position_decode(l->part + j, h, l->book);
		if (h == NULL) { flag_set(&l->wrong); position_init(l->part + j); }
		l->bucket[j] = (unsigned int) (board_get_hash_code(&l->part[j].board) & mask);
	}
	for (; j < end; ++j) { position_init(l->part + j); l->bucket[j] = 0; }
}

/** @brief Put the positions of the blocks in the buckets of a thread, in the order of the file. */
static void load_place(void *v, const int w)
{
	BookLoad *l = (BookLoad*) v;
	const unsigned int n = l->b->n_positions;
	const unsigned int *bucket = l->bucket;
	unsigned int j;

	for (j = 0; j < n; ++j) {
		PositionArray *a;
		if (j + 16 < n && (int) ((bucket[j + 16] >> 4) % (unsigned int) l->n_owners) == w) PREFETCH(l->book->array + bucket[j + 16]);
		if ((int) ((bucket[j] >> 4) % (unsigned int) l->n_owners) != w) continue;
		a = l->book->array + bucket[j];
		if (a->n == l->places[bucket[j]]) { position_free(l->part + j); flag_set(&l->wrong); continue; } // (the file changed)
		position_array_append(a, l->part + j, position_tag(board_get_hash_code(&l->part[j].board)), l->book);
	}
}

/** @brief Look for a position that is twice in a bucket. */
static void load_check_twice(void *v, const int first, const int last)
{
	BookLoad *l = (BookLoad*) v;
	int i, k;

	for (i = first; i < last && !flag_is_set(&l->wrong); ++i) {
		const PositionArray *a = l->book->array + i;
		for (k = 1; k < a->n; ++k) if (position_array_find(a, &a->positions[k].board, position_tag(board_get_hash_code(&a->positions[k].board))) != k) flag_set(&l->wrong);
	}
}

/**
 * @brief Load the positions of a book file by blocks (see book_load: same book as a position after the other).
 *
 * The positions go to the pool in the order of the file, which is most often the one of the buckets. If it is not (a
 * book saved with other buckets), they are counted by bucket, then the file is read again and each position is put in
 * the place of its bucket, in the order of the file.
 *
 * @param loaded Book being loaded: its buckets, empty, and its pool.
 * @param file File name.
 * @param start Place of the first position in the file.
 * @param n Number of positions of the file.
 * @return false if it was not done: the file has to be read a position after the other (nothing is kept of what was read).
 */
static bool book_load_blocks(Book *loaded, FILE *source, const char *file, const long long start, const unsigned int n)
{
	BookReader *r = (BookReader*) malloc(sizeof *r);
	BookLoad *l = (BookLoad*) calloc(1, sizeof *l);
	bool ordered = true, ok = true;
	unsigned long long last = 0;
	unsigned int n_read = 0;
	size_t room = 0;
	PositionArray *a;
	int i;

	if (r == NULL || l == NULL) { free(r); free(l); return false; }
	l->book = loaded;
	l->pool = book_pool_start(loaded->pool);
	l->n = n;
	l->n_parts = LOAD_PARTS(n);
	l->n_owners = book_walk_threads();
	if (!book_reader_open(r, source, file, start, n)) { book_reader_close(r); free(r); free(l); return false; }
	{
		BOOK_TIMER(timer);
		while (ok && (l->b = book_reader_next(r)) != NULL) {
			BOOK_LAP(timer, 0);
			book_run_each(l->b->n, load_decode, l);
			BOOK_LAP(timer, 1);
			for (i = 0; i < l->b->n; ++i) {
				if (l->done[i].n < l->b->block[i].n) ok = false;
				else if (!l->done[i].ordered || l->done[i].first < last) ordered = false;
				last = l->done[i].last;
			}
			if (ok) n_read += l->b->n_positions;
			else for (i = 0; i < l->b->n; ++i) book_pool_free_links(l->pool + l->b->block[i].first, (unsigned int) l->done[i].n);
		}
		ok = book_reader_close(r) && ok && n_read == n;

		if (ok && ordered) {
			ok = book_index_pool(loaded, l->pool, n);
			if (ok) { loaded->n_nodes = n; loaded->stats.n_nodes = n; }
			BOOK_LAP(timer, 2);
		} else if (ok) { // the number of positions of each bucket
			unsigned int used = 0;
			l->places = (int*) calloc((size_t) loaded->n, sizeof *l->places);
			ok = l->places != NULL;
			if (ok) {
				book_run_each(l->n_parts, load_count, l);
				for (i = 0; i < loaded->n; ++i) if (l->places[i] > 0) {
					loaded->array[i].positions = l->pool + used;
					loaded->array[i].in_pool = 1;
					used += (unsigned int) l->places[i];
				}
			}
		}
		BOOK_LAP(timer, 3);
		BOOK_TIMER_END(timer, "load 0=wait 1=decode 2=index 3=count");
	}
	if (ok && ordered) { free(r); free(l); return true; }

	// not in order (or not a sound file): nothing is kept of the first reading
	if (ordered) memset(loaded->array, 0, (size_t) loaded->n * sizeof *loaded->array);
	book_pool_free_links(l->pool, n_read);
	book_counts_free(loaded);
	ok = ok && book_reader_open(r, source, file, start, n);
	if (ok) { // the positions, in their places
		BOOK_TIMER(timer);
		n_read = 0;
		while (ok && (l->b = book_reader_next(r)) != NULL) {
			BOOK_LAP(timer, 0);
			if (l->b->n_positions > room) {
				free(l->part); free(l->bucket);
				room = (size_t) l->b->n_positions + l->b->n_positions / 8;
				l->part = (Position*) malloc(room * sizeof *l->part);
				l->bucket = (unsigned int*) malloc(room * sizeof *l->bucket);
				if (l->part == NULL || l->bucket == NULL) { ok = false; break; }
			}
			book_run_each(l->b->n, load_decode_part, l);
			if (flag_is_set(&l->wrong)) { // (it was read before: the file changed)
				book_pool_free_links(l->part, l->b->n_positions);
				ok = false;
				break;
			}
			BOOK_LAP(timer, 1);
			book_run_each(l->n_owners, load_place, l); // (each thread has its own buckets)
			if (flag_is_set(&l->wrong)) ok = false;
			n_read += l->b->n_positions;
			BOOK_LAP(timer, 2);
		}
		ok = book_reader_close(r) && ok && n_read == n;
		if (ok) { // (a position that is there twice: told by the functions that read a position after the other)
			book_run_buckets(loaded, load_check_twice, l);
			if (flag_is_set(&l->wrong)) ok = false;
		}
		if (ok) { loaded->n_nodes = n; loaded->stats.n_nodes = n; }
		BOOK_LAP(timer, 3);
		BOOK_TIMER_END(timer, "load again 0=wait 1=decode 2=place 3=check");
	}
	free(l->places); free(l->part); free(l->bucket);
	free(l);
	book_reader_close(r); // (if it was not)
	free(r);
	if (!ok) {
		for (a = loaded->array; a < loaded->array + loaded->n; ++a) {
			position_array_free(a);
			position_array_init(a);
		}
		book_counts_free(loaded);
	}
	return ok;
}

/*
 * Saving
 */
#define BOOK_WRITE_BLOCKS 32         /**< blocks encoded at the same time */
#define BOOK_WRITE_ALIGN 65536       /**< places and sizes of the writes that do not go through the cache of the system */

typedef struct BookWriteBlock {
	unsigned char *data;
	size_t size, room;
	size_t place;              /**< place in the batch */
	bool ok;
} BookWriteBlock;

typedef struct BookWriteBuffer {
	unsigned char *memory, *data; /**< (data is aligned) */
	size_t size, room;
} BookWriteBuffer;

/** Bytes to write one after the other: a buffer is written while the next one is filled. */
typedef struct BookWriter {
	FILE *f;
	void *direct;              /**< Windows: the same file, written without the cache of the system (NULL: f is written) */
	BookWriteBuffer buffer[2];
	int now;                   /**< buffer to fill */
	size_t n_carry;            /**< bytes at the start of buffer[now], left by the one before */
	long long place;           /**< place in the file of the start of buffer[now] */
	Thread thread;
	bool writing, ok, oom;
} BookWriter;

#ifdef _WIN32
/** @return the file of f, to be written without the cache of the system; NULL if it cannot. */
static void* book_direct_open(FILE *f)
{
	const HANDLE h = ReOpenFile((HANDLE) _get_osfhandle(_fileno(f)), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_FLAG_NO_BUFFERING);
	return h == INVALID_HANDLE_VALUE ? NULL : (void*) h;
}

/** @brief Write bytes at a place of the file. */
static bool book_direct_write(void *direct, const unsigned char *data, size_t size, long long place)
{
#ifdef BOOK_TEST_DIRECT_FAIL // test builds: the nth write fails (the rest goes through the cache)
	static int n_write = 0;
	if (++n_write == BOOK_TEST_DIRECT_FAIL) return false;
#endif
	while (size) {
		OVERLAPPED at;
		DWORD n = 0;
		const DWORD part = (DWORD) MIN(size, (size_t) 1 << 26);
		memset(&at, 0, sizeof at);
		at.Offset = (DWORD) place;
		at.OffsetHigh = (DWORD) (place >> 32);
		if (!WriteFile((HANDLE) direct, data, part, &n, &at) || n != part) return false;
		data += n; size -= n; place += n;
	}
	return true;
}
#endif

/** @brief Write the other buffer (the one just filled). */
static void* book_writer_run(void *v)
{
	BookWriter *w = (BookWriter*) v;
	const BookWriteBuffer *b = w->buffer + (w->now ^ 1);

#ifdef _WIN32
	if (w->direct) {
		const long long place = w->place - (long long) b->size;
		if (book_direct_write(w->direct, b->data, b->size, place)) return NULL;
		CloseHandle((HANDLE) w->direct); // (it cannot be written so: through the cache, from there)
		w->direct = NULL;
		if (!book_file_seek(w->f, place)) { w->ok = false; return NULL; }
	}
#endif
	if (fwrite(b->data, 1, b->size, w->f) != b->size) w->ok = false;
	return NULL;
}

/** @brief Get room for more bytes in the buffer to fill, after those that the one before left. @return where to put them, NULL if the memory is exhausted. */
static unsigned char* book_writer_room(BookWriter *w, const size_t size)
{
	BookWriteBuffer *b = w->buffer + w->now;
	const size_t room = w->n_carry + size;

	if (b->room < room) {
		unsigned char *memory = (unsigned char*) malloc(room + room / 8 + BOOK_WRITE_ALIGN), *data;
		if (memory == NULL) return NULL;
		data = (unsigned char*) (((uintptr_t) memory + BOOK_WRITE_ALIGN - 1) & ~(uintptr_t) (BOOK_WRITE_ALIGN - 1));
		if (w->n_carry) memcpy(data, b->data, w->n_carry);
		free(b->memory);
		b->memory = memory;
		b->data = data;
		b->room = room + room / 8;
	}
	return b->data + w->n_carry;
}

/**
 * @brief Write the bytes put in the buffer: all of them, or, where they do not go through the cache of the system, those
 * before the last multiple of BOOK_WRITE_ALIGN (the others start the next buffer).
 */
static void book_writer_next(BookWriter *w, const size_t size)
{
	BookWriteBuffer *b = w->buffer + w->now;
	size_t n = w->n_carry + size, left;

	if (w->writing) { thread_join(w->thread); w->writing = false; }
	left = w->direct ? n % BOOK_WRITE_ALIGN : 0;
	n -= left;
	b->size = n;
	w->now ^= 1;
	w->n_carry = 0;
	if (left) {
		if (book_writer_room(w, left) == NULL) { w->oom = true; w->ok = false; return; }
		memcpy(w->buffer[w->now].data, b->data + n, left);
	}
	w->n_carry = left;
	w->place += (long long) n;
	if (w->ok && n) {
		w->writing = thread_create(&w->thread, book_writer_run, w);
		if (!w->writing) book_writer_run(w);
	}
}

/** What the threads that encode the positions of a book share. */
typedef struct BookEncode {
	const Book *book;
	BookWriteBlock *block;
	long long first, n_blocks; /**< first block encoded, number of blocks of the book */
	unsigned char *to;         /**< buffer to fill */
} BookEncode;

static void write_encode(void *v, const int i)
{
	const BookEncode *e = (const BookEncode*) v;
	const Book *book = e->book;
	BookWriteBlock *k = e->block + i;
	const PositionArray *a = book->array + (long long) book->n * (e->first + i) / e->n_blocks;
	const PositionArray *end = book->array + (long long) book->n * (e->first + i + 1) / e->n_blocks;
	const Position *p;

	k->size = 0;
	k->ok = true;
	for (; a < end; ++a) for (p = a->positions; p < a->positions + a->n; ++p) {
		if (k->room - k->size < BOOK_RECORD_ROOM) {
			const size_t room = k->room + k->room / 4 + BOOK_BLOCK_SIZE + BOOK_BLOCK_SIZE / 4;
			unsigned char *data = (unsigned char*) realloc(k->data, room);
			if (data == NULL) { k->ok = false; return; }
			k->data = data;
			k->room = room;
		}
		k->size += position_encode(p, book, k->data + k->size);
	}
}

static void write_copy(void *v, const int i)
{
	const BookEncode *e = (const BookEncode*) v;
	memcpy(e->to + e->block[i].place, e->block[i].data, e->block[i].size);
}

/**
 * @brief Write the positions of a book, as position_write() for each of them, by blocks.
 *
 * With Windows, the bytes go straight to the disk: a save waits for the disk at its end in any case (the data must be
 * there before the new file replaces the book), and copying them to the cache of the system takes longer than a fast
 * disk to write them. The start and the end of the file, that are not aligned, go through the cache.
 *
 * @param book Book.
 * @param f File, after the header.
 * @param oom Set to true if the failure was caused by memory exhaustion (the caller can fall back to BookStream).
 * @return false if they could not all be written (or if the memory is exhausted).
 */
static bool book_write_blocks(const Book *book, FILE *f, bool *oom)
{
	const long long n_blocks = MIN((long long) book->n, (long long) book->n_nodes * 44 / BOOK_BLOCK_SIZE + 1);
	const long long header = BOOK_HEADER_SIZE;
	BookEncode e;
	BookWriter w;
	size_t lead = 0;           // bytes before the first aligned place
	bool ok, io_err = false;
	int i;
	BOOK_TIMER(timer);

	*oom = false;
	memset(&w, 0, sizeof w);
	w.f = f;
	w.ok = true;
	w.place = header;
	e.book = book;
	e.block = (BookWriteBlock*) calloc(BOOK_WRITE_BLOCKS, sizeof *e.block);
	e.n_blocks = n_blocks;
	e.to = NULL;
	ok = e.block != NULL;
	if (!ok) *oom = true;
#ifdef _WIN32
	if (ok && n_blocks >= BOOK_WRITE_BLOCKS) {
		if (fflush(f) != 0) ok = false;
		else w.direct = book_direct_open(f);
	}
	if (w.direct) lead = BOOK_WRITE_ALIGN - (size_t) header;
#endif
	for (e.first = 0; ok && e.first < n_blocks; e.first += BOOK_WRITE_BLOCKS) {
		const int n = (int) MIN((long long) BOOK_WRITE_BLOCKS, n_blocks - e.first);
		BookWriteBlock *block = e.block;
		size_t size = 0;

		book_run_each(n, write_encode, &e);
		BOOK_LAP(timer, 0);
		for (i = 0; i < n; ++i) {
			if (!block[i].ok) { *oom = true; ok = false; }
			block[i].place = size;
			size += block[i].size;
		}
		if (!ok) break;
#ifdef _WIN32
		if (lead && block[0].size <= lead) { // (hardly any position in the first buckets)
			CloseHandle((HANDLE) w.direct);
			w.direct = NULL;
			lead = 0;
		}
#endif
		if (lead) { // the start of the file, up to the first aligned place
			ok = fwrite(block[0].data, 1, lead, f) == lead && fflush(f) == 0;
			if (!ok) { io_err = true; break; }
			memmove(block[0].data, block[0].data + lead, block[0].size - lead);
			block[0].size -= lead;
			for (i = 1; i < n; ++i) block[i].place -= lead;
			size -= lead;
			w.place += (long long) lead;
			lead = 0;
		}
		e.to = book_writer_room(&w, size);
		if (e.to == NULL) { *oom = true; ok = false; break; }
		book_run_each(n, write_copy, &e);
		BOOK_LAP(timer, 1);
		book_writer_next(&w, size);
		ok = w.ok;
		BOOK_LAP(timer, 2);
	}
	if (w.writing) { thread_join(w.thread); w.writing = false; }
	if (w.oom) *oom = true;
	if (!w.ok && !w.oom) io_err = true;
	ok = ok && w.ok;
#ifdef _WIN32
	if (w.direct) {
		CloseHandle((HANDLE) w.direct);
		if (ok) {
			ok = book_file_seek(f, w.place);
			if (!ok) io_err = true;
		}
	}
#endif
	if (ok && w.n_carry) {
		ok = fwrite(w.buffer[w.now].data, 1, w.n_carry, f) == w.n_carry;
		if (!ok) io_err = true;
	}
	if (io_err) *oom = false;
	if (e.block) for (i = 0; i < BOOK_WRITE_BLOCKS; ++i) free(e.block[i].data);
	free(e.block);
	free(w.buffer[0].memory); free(w.buffer[1].memory);
	BOOK_TIMER_END(timer, "write 0=encode 1=copy 2=wait");
	return ok;
}
