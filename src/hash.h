/**
 * @file hash.h
 *
 * Hash table's header.
 *
 * @date 1998 - 2026
 * @author Richard Delorme
 * @version 4.5
 */

#ifndef EDAX_HASH_H
#define EDAX_HASH_H

#include "board.h"
#include "settings.h"
#include "util.h"
#include "stats.h"

#include <stdbool.h>
#include <stdio.h>

/** HashRecord : search result stored in the hash table */
typedef struct HashRecord {
	struct {
		signed char lower;        /*!< lower bound of the position score */
		signed char upper;        /*!< upper bound of the position score */
	} bounds;
	unsigned char move[2];    /*!< best moves */
} HashRecord;

/** HashData : data stored in the hash table */
typedef struct HashData {
	union {		// draft: search setting to discriminate between hash entries
#ifdef __BIG_ENDIAN__
		struct {
			unsigned char date;       /*!< dating technique */
			unsigned char cost;       /*!< search cost */
			unsigned char selectivity;/*!< selectivity */
			unsigned char depth;      /*!< depth */
		} c;
		struct {
			unsigned short date_cost;
			unsigned short selectivity_depth;
		} us;
#else
		struct {
			unsigned char depth;      /*!< depth */
			unsigned char selectivity;/*!< selectivity */
			unsigned char cost;       /*!< search cost */
			unsigned char date;       /*!< dating technique */
		} c;
		struct {
			unsigned short selectivity_depth;
			unsigned short date_cost;
		} us;
#endif
		unsigned int	ui;      /*!< as writable level */
	} draft;
	HashRecord	rec;
} HashData;

/** Hash  : item stored in the hash table */
typedef struct Hash {
	HASH_COLLISIONS(unsigned long long key;)
	Board board;
	HashData data;
} Hash;

/** HashTable: position storage */
typedef struct HashTable {
	void *memory;                 /*!< allocated memory */
	Hash *hash;                   /*!< hash table */
	SpinLock *lock;               /*!< table with locks */
	unsigned long long hash_mask; /*!< a bit mask for hash entries */
	HASH_STATS(unsigned long long n_try;)   /*!< number of probe attempt */
	HASH_STATS(unsigned long long n_found;) /*!< number of succesful probes */
	HASH_STATS(unsigned long long n_store;) /*!< number of stores */
	unsigned int lock_mask;       /*!< a bit mask for lock entries */
	unsigned int n_hash;          /*!< hash table size */
	int n_lock;                   /*!< number of locks */
	unsigned char date;           /*!< date */
} HashTable;

/** HashStoreData : data to store */
typedef struct HashStoreData {
	HashData data;
	HASH_COLLISIONS(unsigned long long hash_code;)
	int alpha;
	int beta;
	int newscore;
} HashStoreData;

/* declaration */

void hash_move_init(void);
void hash_init(HashTable*, const unsigned long long);
void hash_wipe(Hash *, unsigned int);
void hash_cleanup(HashTable*);
void hash_renew(HashTable*);
void hash_free(HashTable*);
void hash_feed(HashTable*, const Board *, const unsigned long long, HashStoreData *);
void hash_store(HashTable*, const Board *, const unsigned long long, HashStoreData *);
#ifdef hasSSE2
	bool vectorcall hash_get_or_reset_local(Hash*, __m128i);
	#define vhash_get_or_reset_local(hash,vboard)	hash_get_or_reset_local((hash), (vboard).v2)
#else
	bool hash_get_or_reset_local(Hash*, Board*);
	#define vhash_get_or_reset_local(hash,vboard)	hash_get_or_reset_local((hash), &(vboard).bb)
#endif
void hash_update_local(Hash*, int, int, int, int);
void hash_update_shallow(Hash*, int, int);
void hash_force(HashTable*, const Board *, const unsigned long long, HashStoreData *);
bool hash_get(HashTable*, const Board *, const unsigned long long, HashData *);
bool hash_get_from_board(HashTable*, const Board *, HashData *);
void hash_exclude_move(HashTable*, const Board *, const unsigned long long, const int);
void hash_copy(const HashTable*, HashTable*);
void hash_print(const HashData*, FILE*);
extern unsigned int writeable_level(HashData *data);

extern const HashData HASH_DATA_INIT;

// The hash entry may not be in the CPU cache and take long to read, so
// prefetch it as soon as the hash code is available.

#ifdef hasSSE2
	#define	PREFETCH(P)	_mm_prefetch((char const *)(P), _MM_HINT_T0)
#elif defined(__ARM_ACLE)
	#define	PREFETCH(P)	__pld(P)
#elif defined(__GNUC__)
	#define	PREFETCH(P)	__builtin_prefetch(P)
#elif defined(_M_ARM) || defined(_M_ARM64)
  	#define	PREFETCH(P)	__prefetch(P)
#else
	#define	PREFETCH(P)
#endif

inline void hash_prefetch(HashTable *hashtable, unsigned long long hashcode) {
	Hash *p = hashtable->hash + (hashcode & hashtable->hash_mask);
	PREFETCH(p);
	PREFETCH(p + HASH_N_WAY - 1);
}

#endif
