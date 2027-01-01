/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef EXFAT_HOST_INODE_H
#define EXFAT_HOST_INODE_H

#include <map>

#include "DirectoryIterator.h"
#include "Volume.h"

// A directory is a chain of clusters in chain. A file maps its sectors one by
// one to device sectors in sectors.
class Inode {
public:
	Volume*		GetVolume() { return volume; }
	ino_t		ID() const { return 1; }
	ino_t		Parent() const { return 1; }
	cluster_t	Cluster() const { return first; }
	cluster_t	StartCluster() const { return first; }
	uint32		Offset() const { return 0; }
	off_t		Size() const { return size; }
	uint8		StreamFlags() const { return 1; }

	// The kernel checks once that the chain does not loop.
	status_t	CheckChain() { return B_OK; }

	status_t	NextCluster(cluster_t cluster, cluster_t& _next)
				{
					_next = chain.count(cluster) != 0
						? chain[cluster] : EXFAT_CLUSTER_END;
					return B_OK;
				}

	status_t	FindBlock(off_t pos, off_t& physical, off_t* _length,
					off_t maxRun)
				{
					uint64 index = (uint64)pos / 512;
					uint64 within = (uint64)pos % 512;
					if (sectors.count(index) == 0)
						return B_ENTRY_NOT_FOUND;
					physical = (off_t)(sectors[index] * 512 + within);
					off_t run = (off_t)(512 - within);
					for (uint64 next = index + 1; run < maxRun
							&& sectors.count(next) != 0
							&& sectors[next] == sectors[next - 1] + 1; next++)
						run += 512;
					*_length = run;
					return B_OK;
				}

	Volume*		volume;
	cluster_t	first;
	off_t		size;
	std::map<cluster_t, cluster_t> chain;
	std::map<uint64, uint64> sectors;
};

status_t exfat_device_transfer(Volume* volume, Inode* inode, off_t pos,
	const iovec* vecs, size_t count, size_t* _numBytes, bool write);

#endif
