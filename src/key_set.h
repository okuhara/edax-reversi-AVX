/**
 * @file key_set.h
 *
 * A set of keys that several threads fill at the same time: the unique positions of a game base, of an enumeration.
 *
 * The keys are shared out by their hash between 1,024 small tables that grow by themselves, each with its lock. A thread keeps the
 * keys of each table aside, and puts 32 of them at a time (KeySetBuffer): the lock and the waits for the memory are shared by them.
 *
 * A key is one number of 64 bits, two of them (a position) or three (a position and a move): the first two are never both 0.
 *
 * @date 2026
 * @author Nikque
 */

#ifndef EDAX_KEY_SET_H
#define EDAX_KEY_SET_H

#include "hash.h"
#include "run.h"

#define KEY_SET_PARTS 1024
#define KEY_SET_ROOM 32          /**< keys that a thread keeps aside for a table */

typedef struct KeySetPart {
	ShortLock busy;
	unsigned int n, size;    /**< keys; places */
	unsigned long long *key; /**< (0: a free place) */
	char other[40];          /**< (two threads do not write in the same cache line) */
} KeySetPart;

typedef struct KeySet {
	int words;               /**< numbers of a key: 1 to 3 */
	RaisedFlag failed;       /**< some keys could not be kept: not enough memory */
	KeySetPart part[KEY_SET_PARTS];
} KeySet;

/** The keys that a thread is going to put in a set */
typedef struct KeySetBuffer {
	KeySet *set;
	struct KeySetRoom { unsigned long long key[3 * KEY_SET_ROOM], hash[KEY_SET_ROOM]; } *room;
	unsigned char n[KEY_SET_PARTS];
} KeySetBuffer;

/** @brief Make an empty set of keys of 1 to 3 numbers. @return NULL if the memory cannot be allocated. */
static KeySet* key_set_new(const int words)
{
	KeySet *set = (KeySet*) calloc(1, sizeof *set);
	if (set) set->words = words;
	return set;
}

/** @return true if the set could not be made, or does not hold all its keys. */
static inline bool key_set_failed(const KeySet *set) { return set == NULL || flag_is_set(&set->failed); }

static void key_set_delete(KeySet *set)
{
	int i;
	if (set == NULL) return;
	for (i = 0; i < KEY_SET_PARTS; ++i) free(set->part[i].key);
	free(set);
}

/** @return the number of keys (no thread is putting some). */
static unsigned long long key_set_count(const KeySet *set)
{
	unsigned long long n = 0;
	int i;
	for (i = 0; i < KEY_SET_PARTS; ++i) n += set->part[i].n;
	return n;
}

/** @return the hash of a key (its high bits choose the table, the low ones the place in it). */
static inline unsigned long long key_set_hash(const unsigned long long *k, const int words)
{
	const unsigned long long a = k[0], b = words == 1 ? 0 : words == 2 ? k[1] : k[1] ^ k[2] << 58 ^ k[2];
	unsigned long long h = (a ^ (b << 32 | b >> 32) * 0xC2B2AE3D27D4EB4FULL) * 0x9E3779B97F4A7C15ULL;
	h = (h ^ h >> 32) * 0xD6E8FEB86659FD93ULL;
	return h ^ h >> 32;
}

/** @return the place of a key (the keys are nearly in the order of their hash: a table that grows is read and written from its start to its end). */
static inline unsigned int key_set_place(const unsigned long long h, const unsigned int size)
{
	return (unsigned int) ((h & 0xFFFFFFFFULL) * size >> 32);
}

/** @return true if a place holds no key. */
static inline bool key_set_is_free(const unsigned long long *place, const int words)
{
	return (words == 1 ? place[0] : place[0] | place[1]) == 0;
}

/** @return 1 if the key was not there, else 0. */
static inline unsigned int key_set_put(unsigned long long *key, const unsigned int size, const int words, const unsigned long long *k, const unsigned long long h)
{
	unsigned int s = key_set_place(h, size);
	unsigned long long *p;
	int i;

	for (p = key + (size_t) s * words; !key_set_is_free(p, words); p = key + (size_t) s * words) {
		if (p[0] == k[0] && (words == 1 || (p[1] == k[1] && (words == 2 || p[2] == k[2])))) return 0;
		if (++s == size) s = 0;
	}
	for (i = 0; i < words; ++i) p[i] = k[i];
	return 1;
}

/** @brief Make a table larger (a small step: from 3 to 4 fifths of the places are used). @return false if the memory cannot be allocated. */
static bool key_set_grow(KeySetPart *p, const int words)
{
	const unsigned int size = p->size + p->size / 3 + 64;
	unsigned long long *key = (unsigned long long*) calloc(size, words * sizeof *key);
	unsigned int s;

	if (key == NULL) return false;
	for (s = 0; s < p->size; ++s) {
		const unsigned long long *k = p->key + (size_t) s * words;
		if (!key_set_is_free(k, words)) key_set_put(key, size, words, k, key_set_hash(k, words));
	}
	free(p->key);
	p->key = key;
	p->size = size;
	return true;
}

/** @brief Put in a set keys that a thread kept aside for a table. @return the number of new keys added. */
static unsigned int key_set_add(KeySet *set, const int i, const unsigned long long *k, const unsigned long long *h, const int n)
{
	KeySetPart *p = set->part + i;
	const int words = set->words;
	unsigned int added = 0;
	int j;

	short_lock(&p->busy);
	while ((p->n + n) * 5ULL >= p->size * 4ULL) {
		if (!key_set_grow(p, words)) { flag_set(&set->failed); short_unlock(&p->busy); return 0; }
	}
	for (j = 0; j < n; ++j) PREFETCH(p->key + (size_t) key_set_place(h[j], p->size) * words);
	for (j = 0; j < n; ++j) added += key_set_put(p->key, p->size, words, k + j * words, h[j]);
	p->n += added;
	short_unlock(&p->busy);
	return added;
}

/** @return false if the memory cannot be allocated (the set is then marked as failed; the buffer is not to be used, nor closed). */
static bool key_set_buffer_open(KeySetBuffer *b, KeySet *set)
{
	b->set = set;
	b->room = (struct KeySetRoom*) malloc(KEY_SET_PARTS * sizeof *b->room);
	if (b->room == NULL) { flag_set(&set->failed); return false; }
	memset(b->n, 0, sizeof b->n);
	return true;
}

/** @brief Put in the set the keys that are still aside. */
static void key_set_buffer_close(KeySetBuffer *b)
{
	int i;
	for (i = 0; i < KEY_SET_PARTS; ++i) if (b->n[i]) key_set_add(b->set, i, b->room[i].key, b->room[i].hash, b->n[i]);
	free(b->room);
}

/** @brief Add a key. */
static inline void key_set_buffer_add(KeySetBuffer *b, const unsigned long long *k)
{
	const int words = b->set->words;
	const unsigned long long h = key_set_hash(k, words);
	const int i = (int) (h >> 54), n = b->n[i];
	struct KeySetRoom *r = b->room + i;
	int j;

	for (j = 0; j < words; ++j) r->key[n * words + j] = k[j];
	r->hash[n] = h;
	if ((b->n[i] = (unsigned char) (n + 1)) == KEY_SET_ROOM) {
		key_set_add(b->set, i, r->key, r->hash, KEY_SET_ROOM);
		b->n[i] = 0;
	}
}

#endif /* EDAX_KEY_SET_H */
