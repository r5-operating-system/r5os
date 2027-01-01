/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef CACHED_CLUSTERS_H
#define CACHED_CLUSTERS_H


#include "system_dependencies.h"


/*!	Remembers which clusters were in the block cache at some time since the
	volume was mounted. File data goes past that cache. Only where one of these
	clusters was does the cache have to be told first, and telling it waits for
	every block that is being written.

	A bit never goes back to zero. On a large volume more than one cluster uses
	the same bit. Both can only make Contains() true too often, which costs time
	and nothing else.
*/
class CachedClusters {
public:
								CachedClusters()
									:
									fBits(NULL),
									fMask(0),
									fShift(0)
								{
								}

								~CachedClusters()
								{
									free(fBits);
								}

			status_t			Init(uint64 blocks, uint32 clusterShift)
								{
									uint64 clusters = (blocks >> clusterShift)
										+ 1;
									uint32 bits = 32;
									while (bits < clusters && bits < kMaxBits)
										bits <<= 1;
									fBits = (int32*)calloc(bits / 32,
										sizeof(int32));
									if (fBits == NULL)
										return B_NO_MEMORY;
									fMask = bits - 1;
									fShift = clusterShift;
									return B_OK;
								}

			//!	Before the block is asked from the block cache.
			void				Add(off_t block)
								{
									uint32 bit = (uint32)(block >> fShift)
										& fMask;
									int32 flag = (int32)(1U << (bit % 32));
									int32* word = &fBits[bit / 32];
									if ((atomic_get(word) & flag) == 0)
										atomic_or(word, flag);
								}

			bool				Contains(off_t block, size_t count) const
								{
									off_t last = (block + (off_t)count - 1)
										>> fShift;
									for (off_t cluster = block >> fShift;
											cluster <= last; cluster++) {
										uint32 bit = (uint32)cluster & fMask;
										int32 flag = (int32)(1U << (bit % 32));
										if ((atomic_get(&fBits[bit / 32]) & flag)
												!= 0) {
											return true;
										}
									}
									return false;
								}

private:
			// 128 KiB of memory at most, for one million clusters.
			static const uint32	kMaxBits = 1024 * 1024;

			int32*				fBits;
			uint32				fMask;
			uint32				fShift;
};


#endif	// CACHED_CLUSTERS_H
