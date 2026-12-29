/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_BFS_CHECK_H
#define R5_BFS_CHECK_H


#include "fssh_types.h"


namespace FSShell {


struct BFSCheckResult {
	uint64_t	nodes;
	uint64_t	nodesWithErrors;
	uint64_t	missing;		// blocks in use but not allocated
	uint64_t	alreadySet;		// blocks allocated twice
	uint64_t	freed;			// blocks allocated but not in use
};


/*!	Runs BFS's check on the volume mounted at \a mountPoint without fixing
	anything. A sound volume returns B_OK with every count except nodes at
	zero.
*/
fssh_status_t	r5_bfs_check(const char* mountPoint,
					BFSCheckResult& result);


}	// namespace FSShell


#endif	// R5_BFS_CHECK_H
