/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef EXFAT_HOST_VOLUME_H
#define EXFAT_HOST_VOLUME_H

#include "CachedClusters.h"
#include "exfat.h"

// exfat_update.cpp
bool exfat_repair_name(void* name, uint32 units);

// 512-byte sectors, one sector per cluster: every 16 entries of a directory
// cross a block and a cluster border.
class Volume {
public:
				Volume() { cached.Init(256, 0); }

	uint32		BlockSize() const { return 512; }
	uint32		EntriesPerBlock() const { return 16; }
	uint32		EntriesPerCluster() const { return 16; }
	int			Device() const { return 3; }
	void*		BlockCache() { return this; }
	const exfat_super_block& SuperBlock() const { return superBlock; }

	status_t	ClusterToBlock(cluster_t cluster, fsblock_t& block)
				{
					if (cluster < 2 || cluster >= superBlock.cluster_count + 2)
						return B_BAD_VALUE;
					block = cluster - 2;
					return B_OK;
				}

	ino_t		GetIno(cluster_t cluster, uint32 offset, ino_t, cluster_t,
					uint64, uint8, bool)
				{ return (ino_t)cluster * 1000 + offset; }

	void		CountWrite() {}
	mutex&		BounceLock() { return bounceLock; }
	uint8*		BounceBuffer() { return bounceBuffer; }
	CachedClusters&	Cached() { return cached; }

	exfat_super_block superBlock;
	mutex		bounceLock;
	uint8		bounceBuffer[512];
	CachedClusters	cached;
};

#endif
