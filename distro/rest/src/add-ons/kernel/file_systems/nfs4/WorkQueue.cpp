/*
 * Copyright 2012 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Paweł Dziepak, pdziepak@quarnos.org
 */


#include "WorkQueue.h"

#include <io_requests.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <AutoDeleter.h>
#include <vfs.h>

#include "VnodeToInode.h"
// SPDX-SnippetEnd


#define	MAX_BUFFER_SIZE			(1024 * 1024)

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
NodeReference::NodeReference(dev_t device, ino_t node)
	:
	fVnode(NULL),
	fInode(NULL)
{
	if (vfs_get_vnode(device, node, false, &fVnode) != B_OK) {
		fVnode = NULL;
		return;
	}

	VnodeToInode* vti = reinterpret_cast<VnodeToInode*>(
		vfs_fsnode_for_vnode(fVnode)->private_node);
	VnodeToInodeLocker _(vti);
	fInode = vti->GetPointer();
}


NodeReference::~NodeReference()
{
	if (fVnode != NULL)
		vfs_put_vnode(fVnode);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
WorkQueueEntry::Dump(void (*xprintf)(const char*, ...)) const
{
	if (fType == DelegationRecall || fType == FileSystemMigration) {
		xprintf("\tType: %s\n", fType == DelegationRecall
			? "DelegationRecall" : "FileSystemMigration");
		NodeJobArgs* args = reinterpret_cast<NodeJobArgs*>(fArguments);
		xprintf("\t\tdev %" B_PRIdDEV ", ino %" B_PRIdINO ", truncate %d\n",
			args->fDevice, args->fNode, args->fTruncate);
	}

	if (fType == IORequest) {
		xprintf("\tType: IORequest\n");
		IORequestArgs* args = reinterpret_cast<IORequestArgs*>(fArguments);
		xprintf("\t\tFor Inode at %p (ino %" B_PRIdINO ")\n", args->fInode, args->fInode->ID());
		xprintf("\t\twrite %d, offset %" B_PRIdOFF ", length %" B_PRIdOFF "\n",
			io_request_is_write(args->fRequest), io_request_offset(args->fRequest),
			io_request_length(args->fRequest));
	}

	return;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
WorkQueue::WorkQueue(const char* name)
// SPDX-SnippetEnd
	:
	fQueueSemaphore(create_sem(0, NULL)),
	fThreadCancel(create_sem(0, NULL))
{
	mutex_init(&fQueueLock, NULL);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fStopped = false;
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fThread = spawn_kernel_thread(&WorkQueue::LaunchWorkingThread,
		name, B_NORMAL_PRIORITY, this);
	// SPDX-SnippetEnd
	if (fThread < B_OK) {
		fInitError = fThread;
		return;
	}

	status_t result = resume_thread(fThread);
	if (result != B_OK) {
		kill_thread(fThread);
		fInitError = result;
		return;
	}

	fInitError = B_OK;
}


WorkQueue::~WorkQueue()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	Stop();

	// All nodes of the volume are gone, so only jobs that would have found
	// nothing are left.
	while (WorkQueueEntry* entry = fQueue.RemoveHead()) {
		ASSERT(entry->fType != IORequest);
		if (entry->fType != IORequest)
			delete reinterpret_cast<NodeJobArgs*>(entry->fArguments);
		delete entry;
	}
	// SPDX-SnippetEnd

	mutex_destroy(&fQueueLock);
	delete_sem(fThreadCancel);
	delete_sem(fQueueSemaphore);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
WorkQueue::Stop()
{
	MutexLocker locker(fQueueLock);
	if (fStopped)
		return;
	fStopped = true;
	locker.Unlock();

	release_sem(fThreadCancel);
	status_t result;
	wait_for_thread(fThread, &result);
}
// SPDX-SnippetEnd


status_t
WorkQueue::EnqueueJob(JobType type, void* args)
{
	WorkQueueEntry* entry = new(std::nothrow) WorkQueueEntry;
	if (entry == NULL)
		return B_NO_MEMORY;

	entry->fType = type;
	entry->fArguments = args;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (type == IORequest) {
		IORequestArgs* request = reinterpret_cast<IORequestArgs*>(args);
		request->fInode->BeginAIOOp(request->Write());
	}
	// SPDX-SnippetEnd

	MutexLocker locker(fQueueLock);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fStopped) {
		locker.Unlock();
		if (type == IORequest) {
			IORequestArgs* request = reinterpret_cast<IORequestArgs*>(args);
			request->fInode->EndAIOOp(request->Write());
		}
		delete entry;
		return B_CANCELED;
	}
	// SPDX-SnippetEnd
	fQueue.InsertAfter(fQueue.Tail(), entry);
	locker.Unlock();

	release_sem(fQueueSemaphore);
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
WorkQueue::EnqueueNodeJob(JobType type, dev_t device, ino_t node, bool truncate)
{
	NodeJobArgs* args = new(std::nothrow) NodeJobArgs;
	if (args == NULL)
		return B_NO_MEMORY;

	args->fDevice = device;
	args->fNode = node;
	args->fTruncate = truncate;

	status_t result = EnqueueJob(type, args);
	if (result != B_OK)
		delete args;
	return result;
}
// SPDX-SnippetEnd


void
WorkQueue::Dump(void (*xprintf)(const char*, ...))
{
	xprintf("WorkQueue\n");

	if (xprintf != kprintf) {
		status_t status = mutex_trylock(&fQueueLock);
		if (status != B_OK) {
			xprintf("\t Locked\n");
			return;
		}
	}

	_DumpLocked(xprintf);

	if (xprintf != kprintf)
		mutex_unlock(&fQueueLock);

	return;
}


status_t
WorkQueue::LaunchWorkingThread(void* object)
{
	ASSERT(object != NULL);

	WorkQueue* queue = reinterpret_cast<WorkQueue*>(object);
	return queue->WorkingThread();
}


status_t
WorkQueue::WorkingThread()
{
	while (true) {
		object_wait_info object[2];
		object[0].object = fThreadCancel;
		object[0].type = B_OBJECT_TYPE_SEMAPHORE;
		object[0].events = B_EVENT_ACQUIRE_SEMAPHORE;

		object[1].object = fQueueSemaphore;
		object[1].type = B_OBJECT_TYPE_SEMAPHORE;
		object[1].events = B_EVENT_ACQUIRE_SEMAPHORE;

		status_t result = wait_for_objects(object, 2);

		if (result < B_OK
			|| (object[0].events & B_EVENT_ACQUIRE_SEMAPHORE) != 0) {
			return result;
		} else if ((object[1].events & B_EVENT_ACQUIRE_SEMAPHORE) == 0)
			continue;

		acquire_sem(fQueueSemaphore);

		DequeueJob();
	}

	return B_OK;
}


void
WorkQueue::DequeueJob()
{
	MutexLocker locker(fQueueLock);
	WorkQueueEntry* entry = fQueue.RemoveHead();
	locker.Unlock();
	ASSERT(entry != NULL);

	void* args = entry->fArguments;
	switch (entry->fType) {
		case DelegationRecall:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			JobRecall(reinterpret_cast<NodeJobArgs*>(args));
			break;
		case FileSystemMigration:
			JobMigrate(reinterpret_cast<NodeJobArgs*>(args));
			break;
			// SPDX-SnippetEnd
		case IORequest:
			JobIO(reinterpret_cast<IORequestArgs*>(args));
			break;
	}

	delete entry;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Gives a delegation back. That first writes what is in the cache, and waits
	for it: the jobs of FileSystem::IOQueue() do the writing, so this runs in
	FileSystem::RecallQueue().
*/
void
WorkQueue::JobRecall(NodeJobArgs* args)
{
	ASSERT(args != NULL);

	NodeReference node(args->fDevice, args->fNode);
	if (node.Get() != NULL) {
		node.Get()->DropLostDelegation();
		node.Get()->RecallDelegation(args->fTruncate);
	}

	delete args;
}


/*!	Moves a volume to its new server, when the thread that renews the lease
	hears of the move. That thread belongs to the old server, and the move ends
	with waiting for it.
*/
void
WorkQueue::JobMigrate(NodeJobArgs* args)
{
	ASSERT(args != NULL);

	NodeReference node(args->fDevice, args->fNode);
	if (node.Get() != NULL) {
		FileSystem* fileSystem = node.Get()->GetFileSystem();
		fileSystem->Migrate(fileSystem->Server());
	}

	delete args;
}
// SPDX-SnippetEnd


void
WorkQueue::JobIO(IORequestArgs* args)
{
	ASSERT(args != NULL);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	ObjectDeleter<IORequestArgs> argsDeleter(args);
	// not after the request is done: it is gone then
	QueuedWrite* write = args->Write();
	if (write != NULL)
		args->fInode->StartWrite(write);
	// SPDX-SnippetEnd

	uint64 offset = io_request_offset(args->fRequest);
	uint64 length = io_request_length(args->fRequest);

	size_t bufferLength = min_c(MAX_BUFFER_SIZE, length);
	char* buffer = reinterpret_cast<char*>(malloc(bufferLength));
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const bool isWrite = io_request_is_write(args->fRequest);
	if (buffer == NULL && isWrite)
		args->fInode->CacheWriteFailed();
	// SPDX-SnippetEnd
	if (buffer == NULL) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		args->fInode->EndAIOOp(write);
		notify_io_request(args->fRequest, B_NO_MEMORY);
		// SPDX-SnippetEnd
		return;
	}

	status_t result;
	if (io_request_is_write(args->fRequest)) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The file can be shorter by now, also shorter than where this begins:
		// then there is nothing to write, and the length must not wrap. While
		// the server is asked for a shorter file, WriteDirect() decides.
		const uint64 fileSize = args->fInode->WritableSize(false);
		if (offset >= fileSize) {
			free(buffer);
			args->fInode->EndAIOOp(write);
			notify_io_request(args->fRequest, B_BAD_VALUE);
			return;
		}
		if (length > fileSize - offset)
			length = fileSize - offset;
		// SPDX-SnippetEnd

		uint64 position = 0;
		do {
			size_t size = 0;
			size_t thisBufferLength = min_c(bufferLength, length - position);

			result = read_from_io_request(args->fRequest, buffer,
				thisBufferLength);

			while (size < thisBufferLength && result == B_OK) {
				size_t bytesWritten = thisBufferLength - size;
				result = args->fInode->WriteDirect(NULL,
					offset + position + size, buffer + size, &bytesWritten);
				size += bytesWritten;
			}

			position += thisBufferLength;
		} while (position < length && result == B_OK);
	} else {
		bool eof = false;
		uint64 position = 0;
		do {
			size_t size = 0;
			size_t thisBufferLength = min_c(bufferLength, length - position);

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			do {
				size_t bytesRead = thisBufferLength - size;
				result = args->fInode->ReadDirect(NULL,
					offset + position + size, buffer + size, &bytesRead, &eof);
				if (result != B_OK)
					break;

				result = write_to_io_request(args->fRequest, buffer + size,
					bytesRead);
				if (result != B_OK)
					break;

				size += bytesRead;
			} while (size < thisBufferLength && result == B_OK && !eof);
			// SPDX-SnippetEnd

			position += thisBufferLength;
		} while (position < length && result == B_OK && !eof);
	}

	free(buffer);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (isWrite && result != B_OK)
		args->fInode->CacheWriteFailed();

	// The node of a deleted file can go away as soon as the request is done.
	args->fInode->EndAIOOp(write);
	notify_io_request(args->fRequest, result);
	// SPDX-SnippetEnd
}


void
WorkQueue::_DumpLocked(void (*xprintf)(const char*, ...)) const
{
	uint64 entries = 0;
	for (DoublyLinkedList<WorkQueueEntry>::ConstIterator it = fQueue.GetIterator();
		const WorkQueueEntry* entry = it.Next(); ++entries) {
		entry->Dump(xprintf);
	}

	if (entries == 0)
		xprintf("\tEmpty\n");

	return;
}

