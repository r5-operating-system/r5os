/*
 * Copyright 2012 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Paweł Dziepak, pdziepak@quarnos.org
 */
#ifndef WORKQUEUE_H
#define WORKQUEUE_H


#include <io_requests.h>
#include <lock.h>
#include <SupportDefs.h>
#include <util/DoublyLinkedList.h>

#include "Delegation.h"
#include "Inode.h"


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
enum JobType {
	DelegationRecall,
	IORequest,
	FileSystemMigration
};

// For DelegationRecall and FileSystemMigration. The node can be gone before
// the job runs, so this has no pointer to it: see NodeReference.
struct NodeJobArgs {
	dev_t			fDevice;
	ino_t			fNode;
	bool			fTruncate;
};

/*!	Finds a node again and keeps it in memory. Get() returns NULL when it is
	gone, or is going: it then gives up its delegation itself.
*/
class NodeReference {
public:
						NodeReference(dev_t device, ino_t node);
						~NodeReference();

	inline	Inode*		Get() const { return fInode; }

private:
			struct vnode*	fVnode;
			Inode*			fInode;
};
// SPDX-SnippetEnd

struct IORequestArgs {
	io_request*		fRequest;
	Inode*			fInode;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	QueuedWrite		fWrite;

	// NULL for a read
	QueuedWrite*	Write()
		{ return io_request_is_write(fRequest) ? &fWrite : NULL; }
	// SPDX-SnippetEnd
};

struct WorkQueueEntry : public DoublyLinkedListLinkImpl<WorkQueueEntry> {
	JobType			fType;
	void*			fArguments;

	void			Dump(void (*xprintf)(const char*, ...)) const;
};

class WorkQueue {
public:
						// SPDX-SnippetBegin
						// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
						// SPDX-License-Identifier: MIT
						WorkQueue(const char* name);
						// SPDX-SnippetEnd
						~WorkQueue();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Finishes the job that is running, and accepts no new ones.
			void		Stop();
			// SPDX-SnippetEnd

	inline	status_t	InitStatus();

			status_t	EnqueueJob(JobType type, void* args);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t	EnqueueNodeJob(JobType type, dev_t device,
							ino_t node, bool truncate = false);
			// SPDX-SnippetEnd

			void		Dump(void (*xprintf)(const char*, ...) = dprintf);

protected:
	static	status_t	LaunchWorkingThread(void* object);
			status_t	WorkingThread();

			void		DequeueJob();

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			void		JobRecall(NodeJobArgs* args);
			void		JobMigrate(NodeJobArgs* args);
			// SPDX-SnippetEnd
			void		JobIO(IORequestArgs* args);

private:
			void		_DumpLocked(void (*xprintf)(const char*, ...)) const;

private:
			status_t	fInitError;

			sem_id		fQueueSemaphore;
			mutex		fQueueLock;
			DoublyLinkedList<WorkQueueEntry>	fQueue;

			sem_id		fThreadCancel;
			thread_id	fThread;	
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			bool		fStopped;
			// SPDX-SnippetEnd
};


inline status_t
WorkQueue::InitStatus()
{
	return fInitError;
}


#endif	// WORKQUEUE_H

