/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */

#include "Inode.h"
#include "exfat_update.h"

#include <file_systems/fs_ops_support.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <file_cache.h>
#include <thread.h>
#include <vm/PageWriteFailures.h>
#include <vm/vm_page.h>
#include <vm/VMCache.h>
// SPDX-SnippetEnd


extern fs_vnode_ops gExfatVnodeOps;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// exfat_transfer.cpp
status_t	exfat_device_transfer(Volume* volume, Inode* inode, off_t pos,
				const iovec* vecs, size_t count, size_t* numBytes, bool write);
// SPDX-SnippetEnd


static exfat_time
current_time()
{
	exfat_time time;
	memset(&time, 0, sizeof(time));
	time.unix_seconds = real_time_clock();
	int32 seconds = get_timezone_offset();
	if (seconds % (15 * 60) == 0) {
		time.offset_minutes = (int16)(seconds / 60);
		time.offset_valid = true;
	}
	return time;
}


static void
fill_node(Inode* inode, exfat_node* node, exfat_node* up)
{
	memset(node, 0, sizeof(*node));
	node->entry_cluster = inode->ID() == 1 ? 0 : (uint32)inode->Cluster();
	node->entry_index = inode->ID() == 1 ? 0 : inode->Offset();
	node->first_cluster = inode->StartCluster();
	node->data_length = (uint64)inode->Size();
	node->valid_length = inode->CommittedValid();
	node->attributes = inode->Attributes();
	node->name_hash = inode->NameHash();
	node->previous_cluster = inode->StartCluster();
	node->last_cluster = inode->LastCluster();
	node->last_index = inode->LastIndex();
	node->check_cluster = true;
	node->detached = inode->IsDeleted();
	node->flags = inode->StreamFlags();
	node->secondary_count = inode->ChunkCount();
	node->root = inode->ID() == 1;
	node->is_dir = inode->IsDirectory();
	node->up = up;
}


/*!	Takes over what was written to the disk. The caller has filled \a node since
	it got AllocLock(): a copy from before that would put back an old size.

	Data past the valid length on the disk can still be only in the file cache,
	or can have been written by the page writer since the last commit: the length
	in memory stays the larger one, or the next commit would write the old one
	and lose that data.
*/
static void
adopt(Inode* inode, const exfat_node* node, Inode* holder)
{
	uint64 memoryValid = (uint64)inode->ValidSize();
	if (memoryValid > node->data_length)
		memoryValid = node->data_length;
	ino_t parent = holder != NULL ? holder->ID() : inode->Parent();
	inode->AdoptStream(node->first_cluster, node->data_length,
		node->valid_length, node->flags, node->attributes,
		node->secondary_count, node->entry_cluster, node->entry_index,
		node->name_hash, false, node->primary);
	inode->SetLastCluster(node->last_cluster, node->last_index);
	if (memoryValid > node->valid_length)
		inode->SetValidLength(memoryValid);
	if (inode->ID() == 1)
		return;
	inode->GetVolume()->MoveNode(inode->ID(), node->entry_cluster,
		node->entry_index, parent);
	if (holder != NULL) {
		inode->GetVolume()->SetDir(inode->ID(), holder->StartCluster(),
			(uint64)holder->Size(), holder->StreamFlags(), holder->ID() == 1);
	}
}


static void
note_disk(Volume* volume, status_t status)
{
	if (status == B_BAD_DATA || !volume->Disk()->can_write)
		volume->StopWriting();
}


struct held_parent {
	Inode*		inode;
	exfat_node	node;
	bool		held;
};


static void
release_parent(Volume* volume, held_parent* held)
{
	if (held->held && held->inode != NULL)
		put_vnode(volume->FSVolume(), held->inode->ID());
	held->held = false;
	held->inode = NULL;
}


/*!	Gets the folder above \a child. A rename can give it another one at any time,
	and the old one can be removed before it is found here.
*/
static status_t
get_parent(Volume* volume, Inode* child, held_parent* parent)
{
	while (true) {
		const ino_t id = child->Parent();
		status_t status = get_vnode(volume->FSVolume(), id,
			(void**)&parent->inode);
		if (status == B_OK) {
			parent->held = true;
			return B_OK;
		}
		parent->inode = NULL;
		if (child->Parent() == id)
			return status;
	}
}


/*!	Gets the folder above \a directory, where a name is made, moved or removed.
	A program can still be in a folder that another one removed, and the one above
	it can be gone as well.
*/
static status_t
hold_folder_above(Volume* volume, Inode* directory, held_parent* above)
{
	memset(above, 0, sizeof(*above));
	if (directory->ID() == 1)
		return B_OK;
	status_t status = get_parent(volume, directory, above);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Akakor
	// SPDX-License-Identifier: MIT
	if (status != B_OK && directory->IsDeleted())
		return B_ENTRY_NOT_FOUND;
	// SPDX-SnippetEnd
	return status;
}


/*!	A file that is deleted has no entry in its folder, and is written without
	one: that folder can be gone, too.
*/
static status_t
hold_parent(Volume* volume, Inode* child, held_parent* parent,
	held_parent* grand)
{
	memset(parent, 0, sizeof(*parent));
	memset(grand, 0, sizeof(*grand));
	while (true) {
		if (child->ID() == 1 || child->IsDeleted())
			return B_OK;
		status_t status = get_parent(volume, child, parent);
		if (status != B_OK)
			return child->IsDeleted() ? B_OK : status;
		if (parent->inode->ID() == 1)
			return B_OK;
		status = get_parent(volume, parent->inode, grand);
		if (status == B_OK)
			return B_OK;
		// This folder can be removed, too, when the child is not in it any more.
		const bool moved = child->Parent() != parent->inode->ID();
		release_parent(volume, parent);
		if (!moved)
			return child->IsDeleted() ? B_OK : status;
	}
}


static bool
parents_current(Inode* child, const held_parent* parent,
	const held_parent* grand)
{
	if (parent->held && child->Parent() != parent->inode->ID())
		return false;
	if (grand->held && parent->held
		&& parent->inode->Parent() != grand->inode->ID())
		return false;
	return true;
}


/*!	Gets the folders again, and the locks, when parents_current() said no. Each
	new attempt means that another rename was done, so this comes to an end.
*/
static status_t
rehold_parent(Volume* volume, Inode* child, held_parent* parent,
	held_parent* grand, MutexLocker& allocation)
{
	while (true) {
		status_t status = hold_parent(volume, child, parent, grand);
		if (status != B_OK)
			return status;
		child->MetaLock();
		allocation.Lock();
		if (parents_current(child, parent, grand))
			return B_OK;
		allocation.Unlock();
		child->MetaUnlock();
		release_parent(volume, grand);
		release_parent(volume, parent);
	}
}


status_t
exfat_lookup_id(Volume* volume, Inode* directory, const char* name, ino_t* _id)
{
	if (strcmp(name, ".") == 0) {
		*_id = directory->ID();
		return B_OK;
	}
	if (strcmp(name, "..") == 0) {
		*_id = directory->ID() == 1 ? directory->ID() : directory->Parent();
		return B_OK;
	}
	if (directory->LookupCacheFind(name, _id)) {
		struct node_key key;
		ino_t parent;
		uint32 dirCluster;
		uint64 dirLength;
		uint8 dirFlags;
		bool dirRoot;
		if (volume->GetNode(*_id, key, parent, dirCluster, dirLength,
				dirFlags, dirRoot)) {
			return B_OK;
		}
	}
	exfat_node dir;
	exfat_node found;
	// Whoever writes to a file changes its entry with AllocLock(), not with the
	// lock of the folder. Half of that has a wrong checksum.
	MutexLocker allocation(volume->AllocLock());
	fill_node(directory, &dir, NULL);
	status_t status = exfat_lookup(volume->Store(), volume->Disk(), &dir, name,
		&found);
	allocation.Unlock();
	if (status != B_OK)
		return status;
	*_id = volume->GetIno(found.entry_cluster, found.entry_index,
		directory->ID(), directory->StartCluster(), (uint64)directory->Size(),
		directory->StreamFlags(), directory->ID() == 1);
	if (*_id == 0)
		return B_NO_MEMORY;
	directory->LookupCacheStore(name, *_id);
	return B_OK;
}


static status_t
publish_new(Volume* volume, Inode* directory, const exfat_node* created,
	int openMode, void** _cookie, ino_t* _id)
{
	ino_t id = volume->GetIno(created->entry_cluster, created->entry_index,
		directory->ID(), directory->StartCluster(), (uint64)directory->Size(),
		directory->StreamFlags(), directory->ID() == 1);
	if (id == 0)
		return B_NO_MEMORY;
	Inode* inode = new(std::nothrow) Inode(volume, id);
	if (inode == NULL)
		return B_NO_MEMORY;
	if (inode->InitCheck() != B_OK) {
		status_t status = inode->InitCheck();
		delete inode;
		return status;
	}
	status_t status = publish_vnode(volume->FSVolume(), id, inode,
		&gExfatVnodeOps, inode->Mode(), 0);
	if (status == B_OK)
		inode->EnsureCache();
	if (status != B_OK) {
		delete inode;
		return status;
	}
	if (_cookie != NULL) {
		file_cookie* cookie = new(std::nothrow) file_cookie;
		if (cookie == NULL) {
			volume->ForgetIno(id);
			remove_vnode(volume->FSVolume(), id);
			put_vnode(volume->FSVolume(), id);
			return B_NO_MEMORY;
		}
		cookie->open_mode = openMode & EXFAT_OPEN_MODE_USER_MASK;
		cookie->last_size = inode->Size();
		cookie->last_notification = system_time();
		// exfat_free_cookie() turns the cache on again.
		if ((openMode & O_NOCACHE) != 0 && (inode->FileCache() == NULL
				|| file_cache_disable(inode->FileCache()) != B_OK)) {
			cookie->open_mode &= ~O_NOCACHE;
		}
		*_cookie = cookie;
	}
	if (_id != NULL)
		*_id = id;
	return B_OK;
}


static status_t
create_entry(Volume* volume, Inode* directory, const char* name,
	bool asDirectory, uint16 attributes, int openMode, void** _cookie,
	ino_t* _id)
{
	status_t allowed = directory->CheckPermissions(W_OK);
	if (allowed != B_OK)
		return allowed;
	if (strchr(name, '/') != NULL)
		return B_BAD_VALUE;
	status_t chain = directory->CheckChain();
	if (chain != B_OK)
		return chain;

	held_parent grand;
	status_t held = hold_folder_above(volume, directory, &grand);
	if (held != B_OK)
		return held;
	exfat_node dir;
	exfat_time time = current_time();
	exfat_node created;
	MutexLocker allocation(volume->AllocLock());
	if (grand.held)
		fill_node(grand.inode, &grand.node, NULL);
	fill_node(directory, &dir, grand.held ? &grand.node : NULL);
	status_t status = B_ENTRY_NOT_FOUND;
	if (!directory->IsDeleted()) {
		status = exfat_create(volume->Store(), volume->Disk(),
			grand.held ? &grand.node : NULL, &dir, name, asDirectory,
			attributes, &time, &created);
		note_disk(volume, status);
		// Also after an error: the folder can have grown before that.
		adopt(directory, &dir, grand.held ? grand.inode : volume->RootNode());
	}
	allocation.Unlock();
	directory->ApplyCacheSize();
	if (status != B_OK) {
		release_parent(volume, &grand);
		return status;
	}
	status = publish_new(volume, directory, &created, openMode, _cookie, _id);
	if (status == B_OK) {
		notify_entry_created(volume->ID(), directory->ID(), name, *_id);
	} else {
		MutexLocker again(volume->AllocLock());
		status_t removed = exfat_deactivate(volume->Store(), volume->Disk(),
			&dir, created.entry_index, (uint32)created.secondary_count + 1);
		if (removed == B_NO_MEMORY && volume->Disk()->can_write) {
			// It stays, as an empty file or folder that the next lookup finds.
		} else if (removed != B_OK) {
			// The entry can still be there, with these clusters.
			volume->StopWriting();
		} else if (created.first_cluster >= 2) {
			exfat_free_allocation(volume->Store(), volume->Disk(),
				created.first_cluster, created.data_length, created.flags);
		}
	}
	release_parent(volume, &grand);
	return status;
}


status_t
exfat_create_file(fs_volume* _volume, fs_vnode* _directory, const char* name,
	int openMode, int perms, void** _cookie, ino_t* _newID)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* directory = (Inode*)_directory->private_node;
	if (!directory->IsDirectory())
		return B_NOT_A_DIRECTORY;
	uint16 attributes = 0;
	if ((perms & S_IWUSR) == 0)
		attributes = EXFAT_ENTRY_ATTRIB_READ_ONLY;
	rw_lock_write_lock(directory->Lock());
	status_t status = create_entry(volume, directory, name, false, attributes,
		openMode, _cookie, _newID);
	rw_lock_write_unlock(directory->Lock());
	return status;
}


status_t
exfat_create_dir(fs_volume* _volume, fs_vnode* _directory, const char* name,
	int perms)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* directory = (Inode*)_directory->private_node;
	(void)perms;
	rw_lock_write_lock(directory->Lock());
	ino_t id = 0;
	status_t status = create_entry(volume, directory, name, true, 0, 0, NULL,
		&id);
	rw_lock_write_unlock(directory->Lock());
	if (status == B_OK)
		put_vnode(volume->FSVolume(), id);
	return status;
}


static status_t
unlink_name(Volume* volume, Inode* directory, const char* name, bool directoryOnly)
{
	status_t allowed = directory->CheckPermissions(W_OK);
	if (allowed != B_OK)
		return allowed;
	if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
		return B_NOT_ALLOWED;
	status_t chain = directory->CheckChain();
	if (chain != B_OK)
		return chain;

	held_parent grand;
	status_t held = hold_folder_above(volume, directory, &grand);
	if (held != B_OK)
		return held;
	exfat_node dir;
	exfat_node found;
	MutexLocker allocation(volume->AllocLock());
	if (grand.held)
		fill_node(grand.inode, &grand.node, NULL);
	fill_node(directory, &dir, grand.held ? &grand.node : NULL);
	status_t status = exfat_lookup(volume->Store(), volume->Disk(), &dir, name,
		&found);
	allocation.Unlock();
	if (status != B_OK) {
		release_parent(volume, &grand);
		return status;
	}
	if (directoryOnly && !found.is_dir) {
		release_parent(volume, &grand);
		return B_NOT_A_DIRECTORY;
	}
	if (!directoryOnly && found.is_dir) {
		release_parent(volume, &grand);
		return B_IS_A_DIRECTORY;
	}
	ino_t id = volume->GetIno(found.entry_cluster, found.entry_index,
		directory->ID(), directory->StartCluster(), (uint64)directory->Size(),
		directory->StreamFlags(), directory->ID() == 1);
	if (id == 0) {
		release_parent(volume, &grand);
		return B_NO_MEMORY;
	}
	Inode* inode = NULL;
	status = get_vnode(volume->FSVolume(), id, (void**)&inode);
	if (status != B_OK) {
		release_parent(volume, &grand);
		return status;
	}
	if (inode->IsDamaged()) {
		release_parent(volume, &grand);
		put_vnode(volume->FSVolume(), id);
		return B_BAD_DATA;
	}
	allocation.Lock();
	if (grand.held)
		fill_node(grand.inode, &grand.node, NULL);
	fill_node(directory, &dir, grand.held ? &grand.node : NULL);
	status = exfat_remove_entry(volume->Store(), volume->Disk(),
		grand.held ? &grand.node : NULL, &dir, name, &found);
	note_disk(volume, status);
	if (status == B_OK) {
		adopt(directory, &dir, grand.held ? grand.inode
			: (directory->ID() != 1 ? volume->RootNode() : NULL));
		// Before others can go on: a write() to the file must not look for the
		// entry that is gone.
		inode->SetDeleted();
	}
	allocation.Unlock();
	if (status == B_OK)
		directory->ApplyCacheSize();
	release_parent(volume, &grand);
	if (status != B_OK) {
		put_vnode(volume->FSVolume(), id);
		return status;
	}
	volume->ForgetIno(id);
	notify_entry_removed(volume->ID(), directory->ID(), name, id);
	remove_vnode(volume->FSVolume(), id);
	put_vnode(volume->FSVolume(), id);
	return B_OK;
}


status_t
exfat_unlink(fs_volume* _volume, fs_vnode* _directory, const char* name)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* directory = (Inode*)_directory->private_node;
	rw_lock_write_lock(directory->Lock());
	status_t status = unlink_name(volume, directory, name, false);
	rw_lock_write_unlock(directory->Lock());
	return status;
}


status_t
exfat_remove_dir(fs_volume* _volume, fs_vnode* _directory, const char* name)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* directory = (Inode*)_directory->private_node;
	rw_lock_write_lock(directory->Lock());
	status_t status = unlink_name(volume, directory, name, true);
	rw_lock_write_unlock(directory->Lock());
	return status;
}


status_t
exfat_remove_vnode(fs_volume* _volume, fs_vnode* _node, bool /*reenter*/)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;
	volume->ForgetIno(inode->ID());
	if (inode->IsDeleted() && inode->ID() != 1) {
		MutexLocker allocation(volume->AllocLock());
		status_t freed = exfat_free_allocation(volume->Store(), volume->Disk(),
			inode->StartCluster(), (uint64)inode->Size(), inode->StreamFlags());
		if (freed == B_BAD_DATA)
			volume->StopWriting();
	}
	delete inode;
	return B_OK;
}


static status_t
unlock_pair(Inode* first, Inode* second, status_t status)
{
	if (first != second)
		rw_lock_write_unlock(second->Lock());
	rw_lock_write_unlock(first->Lock());
	return status;
}


//!	Reads the nodes of the two folders of a rename. The caller holds AllocLock().
static void
fill_rename_nodes(Inode* fromDir, Inode* toDir, held_parent* fromGrand,
	held_parent* toGrand, exfat_node* fromNode, exfat_node* toNode)
{
	if (fromGrand->held)
		fill_node(fromGrand->inode, &fromGrand->node, NULL);
	if (toGrand->held)
		fill_node(toGrand->inode, &toGrand->node, NULL);
	fill_node(fromDir, fromNode, fromGrand->held ? &fromGrand->node : NULL);
	if (fromDir != toDir)
		fill_node(toDir, toNode, toGrand->held ? &toGrand->node : NULL);
}


/*!	Whether \a child is \a parent or a folder above it, and cannot be moved
	there. Only a rename changes the parent of a folder, so the answer stays right
	as long as the caller holds RenameLock().
*/
static status_t
same_tree(Volume* volume, ino_t parent, ino_t child)
{
	ino_t cursor = parent;
	for (int guard = 0; guard < 256 && cursor > 1; guard++) {
		if (cursor == child)
			return B_BAD_VALUE;
		Inode* inode = NULL;
		status_t status = get_vnode(volume->FSVolume(), cursor, (void**)&inode);
		if (status != B_OK)
			return status;
		ino_t next = inode->Parent();
		put_vnode(volume->FSVolume(), cursor);
		cursor = next;
	}
	if (cursor > 1)
		return B_BAD_VALUE;
	return B_OK;
}


status_t
exfat_rename_vnode(fs_volume* _volume, fs_vnode* _fromDir, const char* fromName,
	fs_vnode* _toDir, const char* toName)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* fromDir = (Inode*)_fromDir->private_node;
	Inode* toDir = (Inode*)_toDir->private_node;
	status_t allowed = fromDir->CheckPermissions(W_OK);
	if (allowed == B_OK)
		allowed = toDir->CheckPermissions(W_OK);
	if (allowed != B_OK)
		return allowed;
	if (strcmp(fromName, ".") == 0 || strcmp(fromName, "..") == 0
		|| strcmp(toName, ".") == 0 || strcmp(toName, "..") == 0) {
		return B_NOT_ALLOWED;
	}

	// The order is: RenameLock(), the locks of the two folders, MetaLock() of
	// what is renamed, AllocLock(). The folders can be above each other, in any
	// order of their numbers, and only one rename at a time locks two of them.
	MutexLocker renaming(volume->RenameLock());
	Inode* first = fromDir->ID() <= toDir->ID() ? fromDir : toDir;
	Inode* second = first == fromDir ? toDir : fromDir;
	rw_lock_write_lock(first->Lock());
	first->LookupCacheClear();
	if (first != second) {
		rw_lock_write_lock(second->Lock());
		second->LookupCacheClear();
	}
	status_t chain = fromDir->CheckChain();
	if (chain == B_OK)
		chain = toDir->CheckChain();
	if (chain != B_OK)
		return unlock_pair(first, second, chain);

	held_parent fromGrand;
	held_parent toGrand;
	memset(&toGrand, 0, sizeof(toGrand));
	status_t held = hold_folder_above(volume, fromDir, &fromGrand);
	if (held == B_OK && toDir != fromDir)
		held = hold_folder_above(volume, toDir, &toGrand);
	if (held != B_OK) {
		release_parent(volume, &fromGrand);
		return unlock_pair(first, second, held);
	}
	exfat_node fromNode;
	exfat_node toNode;
	exfat_node source;
	exfat_node dest;
	bool replace = false;
	ino_t sourceID = 0;
	ino_t destID = 0;
	Inode* live = NULL;
	Inode* replaced = NULL;
	MutexLocker allocation(volume->AllocLock());
	fill_rename_nodes(fromDir, toDir, &fromGrand, &toGrand, &fromNode, &toNode);
	exfat_node* dirTo = fromDir != toDir ? &toNode : &fromNode;
	status_t status = exfat_lookup(volume->Store(), volume->Disk(), &fromNode,
		fromName, &source);
	if (status == B_OK) {
		sourceID = volume->GetIno(source.entry_cluster, source.entry_index,
			fromDir->ID(), fromDir->StartCluster(), (uint64)fromDir->Size(),
			fromDir->StreamFlags(), fromDir->ID() == 1);
		if (sourceID == 0)
			status = B_NO_MEMORY;
	}
	if (status == B_OK) {
		status = exfat_lookup(volume->Store(), volume->Disk(), dirTo, toName,
			&dest);
		if (status == B_ENTRY_NOT_FOUND)
			status = B_OK;
		else if (status == B_OK) {
			destID = volume->GetIno(dest.entry_cluster, dest.entry_index,
				toDir->ID(), toDir->StartCluster(), (uint64)toDir->Size(),
				toDir->StreamFlags(), toDir->ID() == 1);
			if (destID == 0)
				status = B_NO_MEMORY;
			else if (destID != sourceID) {
				if (source.is_dir != dest.is_dir)
					status = dest.is_dir ? B_IS_A_DIRECTORY : B_NOT_A_DIRECTORY;
				else
					replace = true;
			}
		}
	}
	// get_vnode() can wait for another thread that needs AllocLock(). The two
	// entries stay where they are: whoever makes, removes or moves an entry
	// holds the lock of its folder.
	allocation.Unlock();
	if (status == B_OK && source.is_dir)
		status = same_tree(volume, toDir->ID(), sourceID);
	if (status == B_OK) {
		status = get_vnode(volume->FSVolume(), sourceID, (void**)&live);
		if (status != B_OK)
			live = NULL;
	}
	if (status == B_OK && replace) {
		status = get_vnode(volume->FSVolume(), destID, (void**)&replaced);
		if (status != B_OK)
			replaced = NULL;
		else if (replaced->IsDamaged())
			status = B_BAD_DATA;
	}
	// Whoever changes the size or the entry of a node holds MetaLock() and
	// AllocLock(). MetaLock() is kept until the inode has its new entry: nobody
	// works with the old entry, and no size that changed meanwhile is replaced
	// by the one read here. A folder can only be locked when same_tree() has
	// made sure that it is not toDir or above it.
	if (live != NULL)
		live->MetaLock();

	// From here to the end AllocLock() is not given back: what is read now is
	// still right when it is adopted, and nobody finds the folders, the entries
	// and the inodes in between.
	allocation.Lock();
	fill_rename_nodes(fromDir, toDir, &fromGrand, &toGrand, &fromNode, &toNode);
	if (status == B_OK && toDir->IsDeleted())
		status = B_ENTRY_NOT_FOUND;
	exfat_time time = current_time();
	exfat_node moved;
	if (status == B_OK) {
		status = exfat_rename(volume->Store(), volume->Disk(),
			fromGrand.held ? &fromGrand.node : NULL, &fromNode, fromName,
			toDir == fromDir ? (fromGrand.held ? &fromGrand.node : NULL)
				: (toGrand.held ? &toGrand.node : NULL),
			dirTo, toName, &time, &moved);
		note_disk(volume, status);
		// Also after an error: the folder can have grown before that. Not the
		// folders one level up. A rename does not change their size, and one of
		// them can be toDir: the copy here still has the size from before.
		adopt(fromDir, &fromNode, fromGrand.held ? fromGrand.inode
			: volume->RootNode());
		if (fromDir != toDir) {
			adopt(toDir, dirTo, toGrand.held ? toGrand.inode
				: volume->RootNode());
		}
	}
	if (status == B_OK) {
		volume->MoveNode(sourceID, moved.entry_cluster, moved.entry_index,
			toDir->ID());
		volume->SetDir(sourceID, toDir->StartCluster(), (uint64)toDir->Size(),
			toDir->StreamFlags(), toDir->ID() == 1);
		if (replace) {
			replaced->SetDeleted();
			volume->ForgetIno(destID);
		}
		live->AdoptStream(moved.first_cluster, moved.data_length,
			moved.valid_length, moved.flags, moved.attributes,
			moved.secondary_count, moved.entry_cluster, moved.entry_index,
			moved.name_hash, true, moved.primary);
		live->SetParent(toDir->ID());
	}
	allocation.Unlock();
	fromDir->ApplyCacheSize();
	if (fromDir != toDir)
		toDir->ApplyCacheSize();
	if (live != NULL) {
		live->MetaUnlock();
		put_vnode(volume->FSVolume(), sourceID);
	}
	if (replaced != NULL) {
		if (status == B_OK)
			remove_vnode(volume->FSVolume(), destID);
		put_vnode(volume->FSVolume(), destID);
	}
	release_parent(volume, &fromGrand);
	release_parent(volume, &toGrand);
	if (status == B_OK) {
		notify_entry_moved(volume->ID(), fromDir->ID(), fromName, toDir->ID(),
			toName, sourceID);
	}
	return unlock_pair(first, second, status);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Writes back the part of the file cache before \a size.
	The caller must have a reference to the inode.
*/
static status_t
write_back_start(Inode* inode, off_t size)
{
	VMCache* cache = file_cache_vm_cache(inode->FileCache());
	inode->ReadLock();
	if (size > inode->ValidSize())
		size = inode->ValidSize();
	inode->ReadUnlock();
	if (cache == NULL || size == 0)
		return B_OK;

	cache->Lock();
	status_t status = vm_page_write_modified_page_range(cache, 0,
		(size + B_PAGE_SIZE - 1) / B_PAGE_SIZE);
	cache->Unlock();
	return status;
}
// SPDX-SnippetEnd


static bool
has_unwritten_pages(Inode* inode, off_t from, off_t to)
{
	VMCache* cache = file_cache_vm_cache(inode->FileCache());
	if (cache == NULL || from >= to)
		return false;
	cache->Lock();
	bool result = vm_page_has_unwritten_pages(cache, from / B_PAGE_SIZE,
		(to + B_PAGE_SIZE - 1) / B_PAGE_SIZE);
	cache->Unlock();
	return result;
}


//!	Whether something goes away when the inode is freed now.
bool
exfat_has_unsaved_data(Inode* inode)
{
	return inode->IsFile() && !inode->IsDeleted()
		&& (inode->NeedsCommit()
			|| has_unwritten_pages(inode, 0, inode->Size()));
}


static bool
is_interrupted()
{
	return thread_is_interrupted(thread_get_current_thread(), B_CAN_INTERRUPT);
}


/*!	Clears the rest of the page \a oldSize ends in, up to \a newSize, in the
	file cache. A program that mapped the file can have written there, and that
	must not become part of the file when it grows (POSIX, mmap()).

	The write makes the page a modified one. When it lies behind the valid
	length, everything before it is filled with zeros for that. So a page there
	is only cleared when a program changed it; the others hold zeros anyway.
*/
static status_t
clear_page_end(Inode* inode, off_t oldSize, off_t newSize)
{
	size_t used = (size_t)(oldSize % B_PAGE_SIZE);
	if (used == 0 || inode->FileCache() == NULL)
		return B_OK;
	inode->ReadLock();
	const bool pastValid = oldSize > inode->ValidSize();
	inode->ReadUnlock();
	if (pastValid && !has_unwritten_pages(inode, oldSize, oldSize + 1))
		return B_OK;
	size_t length = B_PAGE_SIZE - used;
	if ((off_t)length > newSize - oldSize)
		length = (size_t)(newSize - oldSize);
	size_t cleared;
	status_t status;
	do {
		// (with O_NOCACHE this goes to write_data() at once)
		cleared = length;
		status = file_cache_write(inode->FileCache(), oldSize, NULL, &cleared);
	} while (status == VM_PAGE_WRITTEN_IN_PART && !is_interrupted());
	if (status == VM_PAGE_WRITTEN_IN_PART)
		return B_INTERRUPTED;
	if (status == B_OK && cleared != length)
		status = B_IO_ERROR;
	return status;
}


/*!	\param writeBack Whether what stays of a file that gets shorter is written
		first. Not when a write that failed takes its new size back: a page
		that cannot be written must not keep it from doing that.
*/
static status_t
set_file_size(Inode* inode, off_t size, bool writeBack)
{
	Volume* volume = inode->GetVolume();
	if (volume->IsReadOnly())
		return B_READ_ONLY_DEVICE;
	if (inode->IsDamaged())
		return B_BAD_DATA;
	if (inode->IsDirectory())
		return B_IS_A_DIRECTORY;
	if (size < 0)
		return B_BAD_VALUE;
	inode->ReadLock();
	status_t chain = inode->CheckChain();
	inode->ReadUnlock();
	if (chain != B_OK)
		return chain;
	inode->WriteLock();
	held_parent parent;
	held_parent grand;
	status_t status = hold_parent(volume, inode, &parent, &grand);
	if (status != B_OK) {
		inode->WriteUnlock();
		return status;
	}
	off_t oldSize = inode->Size();
	uint64 valid = inode->CommittedValid();
	if (size < oldSize && (uint64)size < valid)
		valid = (uint64)size;
	if (writeBack && size < oldSize && inode->FileCache() != NULL) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Only what stays. The rest goes away with its clusters, and a page of
		// it that cannot be written must not keep the file from being cut.
		status = write_back_start(inode, size);
		// SPDX-SnippetEnd
		if (status != B_OK) {
			inode->WriteUnlock();
			release_parent(volume, &grand);
			release_parent(volume, &parent);
			return status;
		}
	}
	exfat_node node;
	exfat_time time = current_time();
	inode->MetaLock();
	MutexLocker allocation(volume->AllocLock());
	if (!parents_current(inode, &parent, &grand)) {
		allocation.Unlock();
		inode->MetaUnlock();
		release_parent(volume, &grand);
		release_parent(volume, &parent);
		status = rehold_parent(volume, inode, &parent, &grand, allocation);
		if (status != B_OK) {
			inode->WriteUnlock();
			return status;
		}
	}
	if (parent.held)
		fill_node(parent.inode, &parent.node, NULL);
	if (grand.held)
		fill_node(grand.inode, &grand.node, NULL);
	fill_node(inode, &node, parent.held ? &parent.node : NULL);
	status = exfat_set_size(volume->Store(), volume->Disk(),
		parent.held ? &parent.node : NULL, &node, (uint64)size, valid,
		&time, writeBack);
	note_disk(volume, status);
	if (status == B_OK) {
		adopt(inode, &node, parent.held ? parent.inode : volume->RootNode());
		if (parent.held)
			adopt(parent.inode, &parent.node, grand.held ? grand.inode
				: (parent.inode->ID() != 1 ? volume->RootNode() : NULL));
		if (grand.held)
			adopt(grand.inode, &grand.node, NULL);
	}
	allocation.Unlock();
	inode->MetaUnlock();
	if (status == B_OK) {
		inode->ApplyCacheSize(oldSize);
		inode->SetChanged();
		if (writeBack)
			inode->SetTimeKept(false);
		if (size < oldSize) {
			// The page writer can still have a page of the part that is gone.
			// It must be done before the file can grow again, or it writes the
			// old data over the new. It needs MetaLock() for that at most, so
			// waiting here with WriteLock() is safe.
			file_cache_wait_for_removed_pages(inode->FileCache());
		} else if (size > oldSize) {
			status = clear_page_end(inode, oldSize, size);
			if (status != B_OK) {
				// An ftruncate() that fails leaves the size as it was.
				set_file_size(inode, oldSize, false);
			}
		}
	}
	inode->WriteUnlock();
	release_parent(volume, &grand);
	release_parent(volume, &parent);
	if (status == B_OK)
		notify_stat_changed(volume->ID(), inode->Parent(), inode->ID(),
			B_STAT_SIZE | B_STAT_MODIFICATION_TIME);
	return status;
}


status_t
exfat_set_file_size(Inode* inode, off_t size)
{
	return set_file_size(inode, size, true);
}


/*!	exFAT has no owner and no mode for each file, only the read-only attribute
	of a file. A mode that leaves that as it is changes nothing, and anyone may
	ask for it: cp -p, tar and Tracker do that for every file, also on a stick
	that belongs to another person.
*/
static uint32
stat_changes(Inode* inode, const struct stat* stat, uint32 mask)
{
	if ((mask & B_STAT_MODE) != 0
		&& (inode->IsDirectory()
			|| ((stat->st_mode ^ inode->Mode()) & S_IWUSR) == 0)) {
		mask &= ~(uint32)B_STAT_MODE;
	}
	return mask;
}


status_t
exfat_write_stat(fs_volume* _volume, fs_vnode* _node, const struct stat* stat,
	uint32 mask)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;
	// The owner of the root directory is the owner of the whole volume. uid 0
	// may hand it to another person: the mount_server does that when someone
	// signs in while a USB stick belongs to nobody or to a person who signed out.
	if (inode == volume->RootNode() && geteuid() == 0
		&& (mask & (B_STAT_UID | B_STAT_GID)) != 0
		&& (mask & ~(B_STAT_UID | B_STAT_GID)) == 0) {
		volume->SetOwner((mask & B_STAT_UID) != 0
				? stat->st_uid : volume->OwnerUID(),
			(mask & B_STAT_GID) != 0 ? stat->st_gid : volume->OwnerGID());
		notify_stat_changed(volume->ID(), -1, inode->ID(), mask);
		return B_OK;
	}
	if (volume->IsReadOnly())
		return B_READ_ONLY_DEVICE;
	if (inode->IsDamaged())
		return B_BAD_DATA;
	status_t allowed = check_write_stat_permissions(inode->GroupID(),
		inode->UserID(), inode->Mode(), stat_changes(inode, stat, mask), stat);
	if (allowed != B_OK)
		return allowed;
	if ((mask & (B_STAT_SIZE | B_STAT_MODE | B_STAT_MODIFICATION_TIME
			| B_STAT_CREATION_TIME | B_STAT_ACCESS_TIME
			| B_STAT_CHANGE_TIME)) == 0) {
		return B_OK;
	}
	inode->WriteLock();
	status_t status = B_OK;
	if ((mask & B_STAT_SIZE) != 0)
		status = exfat_set_file_size(inode, stat->st_size);
	if (status == B_OK && !inode->IsDeleted() && (mask & (B_STAT_MODE
		| B_STAT_MODIFICATION_TIME
			| B_STAT_CREATION_TIME | B_STAT_ACCESS_TIME
			| B_STAT_CHANGE_TIME)) != 0) {
		// The commit of data that is still to be written sets both times. When
		// only the access time is given, the file gets the current time as the
		// modification time here, and the commit leaves both as they are.
		// (Looked up before MetaLock(): it locks the pages of the file.)
		const bool accessOnly = (mask & B_STAT_ACCESS_TIME) != 0
			&& (mask & B_STAT_MODIFICATION_TIME) == 0
			&& inode->IsFile() && !inode->IsTimeKept()
			&& (inode->NeedsCommit() || has_unwritten_pages(inode,
				inode->ValidSize(), inode->Size()));
		held_parent parent;
		held_parent grand;
		status = hold_parent(volume, inode, &parent, &grand);
		if (status != B_OK) {
			inode->WriteUnlock();
			return status;
		}
		exfat_node node;
		inode->MetaLock();
		MutexLocker allocation(volume->AllocLock());
		if (!parents_current(inode, &parent, &grand)) {
			allocation.Unlock();
			inode->MetaUnlock();
			release_parent(volume, &grand);
			release_parent(volume, &parent);
			status = rehold_parent(volume, inode, &parent, &grand, allocation);
			if (status != B_OK) {
				inode->WriteUnlock();
				return status;
			}
		}
		if (parent.held)
			fill_node(parent.inode, &parent.node, NULL);
		if (grand.held)
			fill_node(grand.inode, &grand.node, NULL);
		fill_node(inode, &node, parent.held ? &parent.node : NULL);
		// It can have been deleted meanwhile. There is no entry to change then.
		if (inode->IsDeleted())
			mask = 0;
		// The read-only attribute is only the write bits of a file
		// (Inode::Mode()). On a folder Windows uses it to mean "customised",
		// so a chmod of a folder leaves it as it is.
		if (status == B_OK && (mask & B_STAT_MODE) != 0
			&& !inode->IsDirectory()) {
			uint16 attributes = node.attributes;
			if ((stat->st_mode & S_IWUSR) == 0)
				attributes |= EXFAT_ENTRY_ATTRIB_READ_ONLY;
			else
				attributes = (uint16)(attributes & ~EXFAT_ENTRY_ATTRIB_READ_ONLY);
			status = exfat_set_attributes(volume->Store(), volume->Disk(),
				parent.held ? &parent.node : NULL, &node, attributes);
		}
		exfat_time accessTime = current_time();
		exfat_time modifyTime = accessTime;
		exfat_time createTime = accessTime;
		accessTime.unix_seconds = stat->st_atim.tv_sec;
		accessTime.nanoseconds = (uint32)stat->st_atim.tv_nsec;
		modifyTime.unix_seconds = stat->st_mtim.tv_sec;
		modifyTime.nanoseconds = (uint32)stat->st_mtim.tv_nsec;
		createTime.unix_seconds = stat->st_crtim.tv_sec;
		createTime.nanoseconds = (uint32)stat->st_crtim.tv_nsec;
		if (status == B_OK && (mask & B_STAT_MODIFICATION_TIME) != 0)
			status = exfat_set_times(volume->Store(), volume->Disk(),
				parent.held ? &parent.node : NULL, &node, EXFAT_TIME_MODIFY,
				&modifyTime);
		if (status == B_OK && (mask & B_STAT_ACCESS_TIME) != 0)
			status = exfat_set_times(volume->Store(), volume->Disk(),
				parent.held ? &parent.node : NULL, &node, EXFAT_TIME_ACCESS,
				&accessTime);
		if (status == B_OK && (mask & B_STAT_CREATION_TIME) != 0)
			status = exfat_set_times(volume->Store(), volume->Disk(),
				parent.held ? &parent.node : NULL, &node, EXFAT_TIME_CREATE,
				&createTime);
		if (status == B_OK && accessOnly) {
			const exfat_time now = current_time();
			status = exfat_set_times(volume->Store(), volume->Disk(),
				parent.held ? &parent.node : NULL, &node, EXFAT_TIME_MODIFY,
				&now);
		}
		note_disk(volume, status);
		if (status == B_OK) {
			// A copy sets the time on the open file, after the last write. The
			// commit at close must not replace it with the current time.
			if ((mask & B_STAT_MODIFICATION_TIME) != 0 || accessOnly)
				inode->SetTimeKept(true);
			adopt(inode, &node, parent.held ? parent.inode
				: volume->RootNode());
			if (parent.held)
				adopt(parent.inode, &parent.node, grand.held ? grand.inode
					: (parent.inode->ID() != 1 ? volume->RootNode() : NULL));
			if (grand.held)
				adopt(grand.inode, &grand.node, NULL);
		}
		allocation.Unlock();
		inode->MetaUnlock();
		if (status == B_OK)
			inode->ApplyCacheSize();
		release_parent(volume, &grand);
		release_parent(volume, &parent);
		if (status == B_OK)
			notify_stat_changed(volume->ID(), inode->Parent(), inode->ID(),
				mask);
	}
	inode->WriteUnlock();
	return status;
}


//!	Makes a file longer for a write(). The caller holds WriteLock().
static status_t
grow_file(Inode* inode, off_t oldSize, off_t size)
{
	Volume* volume = inode->GetVolume();
	held_parent parent;
	held_parent grand;
	status_t status = hold_parent(volume, inode, &parent, &grand);
	if (status == B_OK) {
		inode->MetaLock();
		MutexLocker allocation(volume->AllocLock());
		bool locked = true;
		if (!parents_current(inode, &parent, &grand)) {
			allocation.Unlock();
			inode->MetaUnlock();
			release_parent(volume, &grand);
			release_parent(volume, &parent);
			status = rehold_parent(volume, inode, &parent, &grand,
				allocation);
			locked = status == B_OK;
		}
		if (status == B_OK) {
			if (parent.held)
				fill_node(parent.inode, &parent.node, NULL);
			if (grand.held)
				fill_node(grand.inode, &grand.node, NULL);
			exfat_node node;
			fill_node(inode, &node, parent.held ? &parent.node : NULL);
			status = exfat_set_size(volume->Store(), volume->Disk(),
				parent.held ? &parent.node : NULL, &node, (uint64)size,
				inode->CommittedValid(), NULL, false);
			note_disk(volume, status);
			if (status == B_OK) {
				adopt(inode, &node, parent.held ? parent.inode
					: volume->RootNode());
				if (parent.held)
					adopt(parent.inode, &parent.node,
						grand.held ? grand.inode
						: (parent.inode->ID() != 1 ? volume->RootNode()
							: NULL));
				if (grand.held)
					adopt(grand.inode, &grand.node, NULL);
			}
		}
		if (locked) {
			allocation.Unlock();
			inode->MetaUnlock();
		}
	}
	if (status == B_OK) {
		inode->ApplyCacheSize(oldSize);
		inode->SetChanged();
	}
	release_parent(volume, &grand);
	release_parent(volume, &parent);
	return status;
}


/*!	Writes zeros to the disk from the valid length up to \a end, a part of it
	at most, and moves the valid length past them. The caller holds MetaLock().

	This does not go through the file cache: a page there that holds data of the
	file for this part (a program wrote it through mmap(), or past the valid
	length) stays modified, and is written over the zeros later.
*/
static status_t
zero_to(Volume* volume, Inode* inode, off_t end)
{
	static const uint8 kZeros[B_PAGE_SIZE] = {};
	const size_t kVecs = 64;
	iovec vecs[kVecs];
	off_t valid = inode->ValidSize();
	off_t left = end - valid;
	size_t bytes = 0;
	size_t count = 0;
	// Only the first vec is short, so that the others are whole sectors of the
	// disk.
	size_t piece = B_PAGE_SIZE - (size_t)(valid % B_PAGE_SIZE);
	while (count < kVecs && left > 0) {
		if ((off_t)piece > left)
			piece = (size_t)left;
		vecs[count].iov_base = (void*)kZeros;
		vecs[count].iov_len = piece;
		count++;
		bytes += piece;
		left -= (off_t)piece;
		piece = B_PAGE_SIZE;
	}
	size_t done = bytes;
	status_t status = exfat_device_transfer(volume, inode, valid, vecs, count,
		&done, true);
	if (status == B_OK && done == 0)
		status = B_IO_ERROR;
	if (status == B_OK)
		inode->SetValidLength((uint64)(valid + (off_t)done));
	return status;
}


/*!	Fills the part between the valid length and \a pos with zeros on the disk,
	before a write() at \a pos. That can take hours for a file of many GB, so
	the program that asked for it does the work, and a signal ends it.
	WriteLock() is given back between the parts, so that sync() and others do
	not wait for the end. The caller has to look afterwards what changed.

	Deleting the file ends it, too. Only when the file was deleted before the
	write() (\a wasDeleted), as temporary files are, the program still wants
	it.

	After B_INTERRUPTED the caller takes the new size back. A write() that is
	restarted after a signal begins again then.
*/
static status_t
fill_gap(Inode* inode, off_t pos, off_t end, bool wasDeleted)
{
	Volume* volume = inode->GetVolume();
	while (true) {
		inode->MetaLock();
		const bool done = inode->ValidSize() >= pos || inode->Size() < end;
		status_t status = B_OK;
		if (!done) {
			status = volume->IsReadOnly() ? B_READ_ONLY_DEVICE
				: zero_to(volume, inode, pos);
		}
		inode->MetaUnlock();
		if (done || status != B_OK)
			return status;
		if (is_interrupted())
			return B_INTERRUPTED;

		inode->WriteUnlock();
		inode->WriteLock();
		if (inode->IsDeleted() && !wasDeleted)
			return B_ENTRY_NOT_FOUND;
	}
}


status_t
exfat_write(fs_volume* _volume, fs_vnode* _node, void* _cookie, off_t pos,
	const void* buffer, size_t* length)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;
	file_cookie* cookie = (file_cookie*)_cookie;
	if (volume->IsReadOnly())
		return B_READ_ONLY_DEVICE;
	if (inode->IsDirectory())
		return B_IS_A_DIRECTORY;
	if (inode->FileCache() == NULL)
		return B_BAD_VALUE;
	// The open mode decides, not the read-only attribute: exfat_open()
	// checked the permissions, and a file created without write permission
	// (open(O_CREAT | O_WRONLY, 0444), as cp and tar do) is still written
	// through the descriptor that created it.
	if ((cookie->open_mode & O_RWMASK) == O_RDONLY)
		return B_NOT_ALLOWED;
	if (pos < 0)
		return B_BAD_VALUE;
	inode->ReadLock();
	status_t chain = inode->CheckChain();
	inode->ReadUnlock();
	if (chain != B_OK)
		return chain;
	inode->WriteLock();
	const size_t bytes = *length;
	const bool wasDeleted = inode->IsDeleted();
	off_t end;
	off_t oldData;
	status_t status = B_OK;
	bool grown;
	while (true) {
		if ((cookie->open_mode & O_APPEND) != 0)
			pos = inode->Size();
		uint64 limit = (uint64)volume->Disk()->cluster_count
			* volume->ClusterSize();
		if (pos > OFF_MAX - (off_t)bytes || (uint64)pos + bytes > limit) {
			inode->WriteUnlock();
			return B_DEVICE_FULL;
		}
		end = pos + (off_t)bytes;
		oldData = inode->Size();
		grown = false;
		if (end > oldData) {
			status = grow_file(inode, oldData, end);
			grown = status == B_OK;
		}
		if (grown && pos > oldData)
			status = clear_page_end(inode, oldData, pos);
		if (status != B_OK || bytes == 0)
			break;

		const uint32 changes = inode->Changes();
		status = fill_gap(inode, pos, end, wasDeleted);
		if (inode->Changes() != changes) {
			// Somebody else has used the file with its new size meanwhile: it
			// is not ours any more to take back.
			grown = false;
		}
		if (status != B_OK || inode->Size() >= end)
			break;
		// somebody made it shorter: once more
	}
	size_t written = bytes;
	if (status == B_OK && written > 0)
		status = file_cache_write(inode->FileCache(), pos, buffer, &written);
	if (status != B_OK)
		written = 0;
	if (written > 0) {
		inode->MetaLock();
		// (fill_gap() has moved the valid length up to pos)
		off_t valid = inode->ValidSize();
		if (pos <= valid && pos + (off_t)written > valid)
			inode->SetValidLength((uint64)(pos + (off_t)written));
		inode->SetDataDirty(true);
		inode->SetTimeKept(false);
		inode->MetaUnlock();
		inode->SetChanged();
	}
	if (grown && pos + (off_t)written < end) {
		// The file has its new size already, but not all of the data. What
		// got none is taken back, or the next append would start behind it.
		// That fails only when the entry cannot be written; the part then
		// reads as zeros.
		off_t keep = written > 0 && pos + (off_t)written > oldData
			? pos + (off_t)written : oldData;
		set_file_size(inode, keep, false);
	}
	inode->WriteUnlock();
	if (status != B_OK) {
		*length = 0;
		return status;
	}
	*length = written;
	notify_stat_changed(volume->ID(), inode->Parent(), inode->ID(),
		B_STAT_SIZE | B_STAT_MODIFICATION_TIME);
	return B_OK;
}


/*!	Writes data of the file, from kernel memory, to the disk.

	exFAT keeps one valid length for a file, and everything behind it reads as
	zeros. Data that is written behind it has to move it, and what lies between
	has to be zeros on the disk by then. A write() does that itself, see
	fill_gap(). What a program wrote through mmap() is only seen here, so here
	it is done for that, and not when the file grows: making a file of 8 GB
	costs nothing until something is written at its end.

	A large gap is not filled in one call: that would hold up the page writer of
	this disk, and nothing could stop it. After kMaxZeros the caller gets
	VM_PAGE_WRITTEN_IN_PART and calls again after other pages. It ends when the
	file is gone (deleted, and not open or mapped any more): then nobody calls.

	A bad sector in the gap keeps the data behind it from being written; there
	is no way in exFAT to leave out a part. close() and fsync() return that
	error.

	The new length goes to the disk with the
	next commit, after the data; a stick that is pulled before that still has
	the old one.
*/
static status_t
write_data(Volume* volume, Inode* inode, off_t pos, const iovec* vecs,
	size_t count, size_t* _numBytes)
{
	size_t bytes = *_numBytes;
	inode->ReadLock();
	off_t end = pos + (off_t)bytes;
	if (end > inode->Size())
		end = inode->Size();
	if (pos >= inode->Size()) {
		// The file was made shorter while this was on its way: nothing is left
		// to write.
		inode->ReadUnlock();
		return B_OK;
	}
	if (end <= inode->ValidSize()) {
		status_t status = exfat_device_transfer(volume, inode, pos, vecs,
			count, _numBytes, true);
		if (status == B_OK && pos + (off_t)*_numBytes >= inode->Size())
			*_numBytes = bytes;
		inode->ReadUnlock();
		return status;
	}
	inode->ReadUnlock();

	// The lock is given back between the parts, so that others can use the
	// file while a large part is zeroed.
	const off_t kMaxZeros = 1024 * 1024;
	status_t status = B_OK;
	off_t zeros = 0;
	while (true) {
		inode->MetaLock();
		const off_t valid = inode->ValidSize();
		if (valid >= pos || pos >= inode->Size())
			break;
		if (volume->IsReadOnly())
			status = B_READ_ONLY_DEVICE;
		else if (zeros >= kMaxZeros)
			status = VM_PAGE_WRITTEN_IN_PART;
		else
			status = zero_to(volume, inode, pos);
		if (status != B_OK)
			break;
		zeros += inode->ValidSize() - valid;
		inode->MetaUnlock();
	}
	if (status == B_OK && pos < inode->Size()) {
		status = exfat_device_transfer(volume, inode, pos, vecs, count,
			_numBytes, true);
		end = pos + (off_t)*_numBytes;
		if (end > inode->Size())
			end = inode->Size();
		if (status == B_OK && end > inode->ValidSize())
			inode->SetValidLength((uint64)end);
		if (status == B_OK && end >= inode->Size())
			*_numBytes = bytes;
	} else if (status != B_OK)
		*_numBytes = 0;
	inode->MetaUnlock();
	return status;
}


static void
zero_past_valid(Inode* inode, off_t pos, const iovec* vecs, size_t count,
	size_t bytes)
{
	off_t valid = inode->ValidSize();
	size_t skip = 0;
	if (pos < valid) {
		if (pos + (off_t)bytes <= valid)
			return;
		skip = (size_t)(valid - pos);
	}
	size_t left = bytes - skip;
	size_t index = 0;
	size_t offset = 0;
	while (index < count && skip > 0) {
		size_t room = vecs[index].iov_len - offset;
		if (skip < room) {
			offset += skip;
			skip = 0;
			break;
		}
		skip -= room;
		offset = 0;
		index++;
	}
	while (index < count && left > 0) {
		size_t room = vecs[index].iov_len - offset;
		size_t piece = room < left ? room : left;
		memset((uint8*)vecs[index].iov_base + offset, 0, piece);
		left -= piece;
		offset = 0;
		index++;
	}
}


static status_t
read_data(Volume* volume, Inode* inode, off_t pos, const iovec* vecs,
	size_t count, size_t* _numBytes)
{
	inode->ReadLock();
	status_t status = exfat_device_transfer(volume, inode, pos, vecs, count,
		_numBytes, false);
	if (status == B_OK)
		zero_past_valid(inode, pos, vecs, count, *_numBytes);
	inode->ReadUnlock();
	return status;
}


static bool
has_user_memory(const iovec* vecs, size_t count)
{
	for (size_t i = 0; i < count; i++) {
		if (IS_USER_ADDRESS(vecs[i].iov_base))
			return true;
	}
	return false;
}


/*!	The memory of a program gets here when the file cache is passed by: with
	O_NOCACHE, and for 64 KiB or more when memory is low. The kernel may only
	touch it with user_memcpy(), so the data goes through a buffer. It is
	copied while the inode is not locked for the transfer: that can read a page
	of this same file, when the program mapped it.
*/
static status_t
transfer_user(Volume* volume, Inode* inode, off_t pos, const iovec* vecs,
	size_t count, size_t* _numBytes, bool write)
{
	size_t todo = *_numBytes;
	*_numBytes = 0;
	size_t bufferSize = 64 * 1024;
	if (bufferSize > todo)
		bufferSize = todo;
	if (bufferSize == 0)
		return B_OK;
	uint8* buffer = (uint8*)malloc(bufferSize);
	if (buffer == NULL && bufferSize > B_PAGE_SIZE) {
		bufferSize = B_PAGE_SIZE;
		buffer = (uint8*)malloc(bufferSize);
	}
	if (buffer == NULL)
		return B_NO_MEMORY;

	status_t status = B_OK;
	size_t index = 0;
	size_t offset = 0;
	size_t total = 0;
	while (total < todo && index < count) {
		if (offset >= vecs[index].iov_len) {
			index++;
			offset = 0;
			continue;
		}
		size_t length = vecs[index].iov_len - offset;
		if (length > todo - total)
			length = todo - total;
		if (length > bufferSize)
			length = bufferSize;
		uint8* memory = (uint8*)vecs[index].iov_base + offset;
		bool user = IS_USER_ADDRESS(memory);
		if (write) {
			if (!user)
				memcpy(buffer, memory, length);
			else if (user_memcpy(buffer, memory, length) != B_OK)
				status = B_BAD_ADDRESS;
			if (status != B_OK)
				break;
		}
		iovec vec;
		vec.iov_base = buffer;
		vec.iov_len = length;
		size_t done = length;
		status = write
			? write_data(volume, inode, pos + (off_t)total, &vec, 1, &done)
			: read_data(volume, inode, pos + (off_t)total, &vec, 1, &done);
		if (status != B_OK)
			break;
		if (!write) {
			if (!user)
				memcpy(memory, buffer, done);
			else if (user_memcpy(memory, buffer, done) != B_OK)
				status = B_BAD_ADDRESS;
			if (status != B_OK)
				break;
		}
		total += done;
		offset += done;
		if (done < length)
			break;
	}
	free(buffer);
	*_numBytes = total;
	return status;
}


status_t
exfat_read_file(Volume* volume, Inode* inode, off_t pos, const iovec* vecs,
	size_t count, size_t* _numBytes)
{
	if (has_user_memory(vecs, count)) {
		return transfer_user(volume, inode, pos, vecs, count, _numBytes,
			false);
	}
	return read_data(volume, inode, pos, vecs, count, _numBytes);
}


status_t
exfat_write_pages(fs_volume* _volume, fs_vnode* _node, void*,
	off_t pos, const iovec* vecs, size_t count, size_t* _numBytes)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;
	if (volume->IsReadOnly())
		return B_READ_ONLY_DEVICE;
	if (inode->Map() == NULL)
		return B_BAD_VALUE;

	if (has_user_memory(vecs, count)) {
		return transfer_user(volume, inode, pos, vecs, count, _numBytes,
			true);
	}
	return write_data(volume, inode, pos, vecs, count, _numBytes);
}


/*!	Writes the data of a file to the disk, also what the page writer has in
	hand at this time. The caller holds WriteLock() and nothing else: writing a
	page needs MetaLock().

	What write() left is below the valid length. That comes second, and what
	was written through mmap() behind it first, because that moves the valid
	length, and may have to stop (a large gap, a bad sector in it). The rest of
	the file is committed all the same.

	\param behind When to give up on the part behind the valid length.
	\param failures When to give up on the other part.
	\param _valid Up to there the data is on the disk, when this returns B_OK.
	\param _behindStatus Whether the part behind the valid length is, too.
*/
static status_t
write_file_data(Inode* inode, PageWriteFailures* behind,
	PageWriteFailures* failures, uint64* _valid, status_t* _behindStatus)
{
	*_behindStatus = B_OK;
	inode->ReadLock();
	off_t valid = inode->ValidSize();
	const off_t size = inode->Size();
	inode->ReadUnlock();

	VMCache* cache = file_cache_vm_cache(inode->FileCache());
	if (cache == NULL) {
		*_valid = (uint64)valid;
		return B_OK;
	}

	const uint32 endPage = (size + B_PAGE_SIZE - 1) / B_PAGE_SIZE;
	cache->Lock();
	if (valid < size) {
		*_behindStatus = vm_page_write_back_range(cache, valid / B_PAGE_SIZE,
			endPage, behind);
		cache->Unlock();
		inode->ReadLock();
		valid = inode->ValidSize();
		inode->ReadUnlock();
		cache->Lock();
	}
	const uint32 validPage = (valid + B_PAGE_SIZE - 1) / B_PAGE_SIZE;
	status_t status = vm_page_write_back_range(cache, 0, validPage, failures);
	cache->Unlock();

	// The page writer can move the valid length at any time, after it wrote a
	// page. Only what is certainly on the disk counts: not a page that was
	// written after the drive's cache is flushed.
	inode->ReadLock();
	valid = inode->ValidSize();
	inode->ReadUnlock();
	if (valid > (off_t)validPage * B_PAGE_SIZE)
		valid = (off_t)validPage * B_PAGE_SIZE;
	*_valid = (uint64)valid;
	return status;
}


/*!	Writes the entry of a file whose data is on the disk up to \a valid. The
	caller holds WriteLock().
*/
static status_t
commit_entry(Inode* inode, uint64 valid)
{
	Volume* volume = inode->GetVolume();
	held_parent parent;
	held_parent grand;
	memset(&parent, 0, sizeof(parent));
	memset(&grand, 0, sizeof(grand));
	status_t status = hold_parent(volume, inode, &parent, &grand);
	if (status != B_OK)
		return status;
	inode->MetaLock();
	MutexLocker allocation(volume->AllocLock());
	if (!parents_current(inode, &parent, &grand)) {
		allocation.Unlock();
		inode->MetaUnlock();
		release_parent(volume, &grand);
		release_parent(volume, &parent);
		status = rehold_parent(volume, inode, &parent, &grand, allocation);
		if (status != B_OK)
			return status;
	}
	if (parent.held)
		fill_node(parent.inode, &parent.node, NULL);
	if (grand.held)
		fill_node(grand.inode, &grand.node, NULL);
	exfat_node node;
	fill_node(inode, &node, parent.held ? &parent.node : NULL);
	exfat_time time = current_time();
	status = exfat_set_size(volume->Store(), volume->Disk(),
		parent.held ? &parent.node : NULL, &node, (uint64)inode->Size(),
		valid, &time, !inode->IsTimeKept());
	note_disk(volume, status);
	if (status == B_OK) {
		adopt(inode, &node, parent.held ? parent.inode : volume->RootNode());
		inode->SetDataDirty(false);
		if (parent.held)
			adopt(parent.inode, &parent.node, grand.held ? grand.inode
				: (parent.inode->ID() != 1 ? volume->RootNode() : NULL));
	}
	allocation.Unlock();
	inode->MetaUnlock();
	release_parent(volume, &grand);
	release_parent(volume, &parent);
	return status;
}


/*!	For close() and sync().
	\param failures NULL: close(). It does not wait for a large gap behind the
		valid length to be filled. Only mmap() leaves one, and close() is not
		msync(): the page writer goes on with it, and the next sync() or the
		last close commits it.
*/
status_t
exfat_commit_inode(Inode* inode, PageWriteFailures* failures)
{
	// A file system does not see a write through mmap(). Behind the valid
	// length it has to: the data is not part of the file on the disk until the
	// entry says so.
	if (!inode->NeedsCommit()
		&& (!inode->IsFile() || inode->IsDeleted()
			|| !has_unwritten_pages(inode, inode->ValidSize(),
				inode->Size()))) {
		return B_OK;
	}
	if (inode->GetVolume()->IsReadOnly()) {
		// It became that while the file was open: what is left to do is lost,
		// and whoever closes the file or calls fsync() has to know.
		return B_READ_ONLY_DEVICE;
	}

	inode->WriteLock();
	PageWriteFailures closing(true);
	uint64 valid;
	status_t behind;
	status_t status = write_file_data(inode,
		failures != NULL ? failures : &closing, failures, &valid, &behind);
	if (status == B_OK && inode->NeedsCommit())
		status = commit_entry(inode, valid);
	inode->WriteUnlock();

	if (failures == NULL && (behind == B_TIMED_OUT || behind == B_INTERRUPTED))
		behind = B_OK;
	return status != B_OK ? status : behind;
}


status_t
exfat_commit(fs_volume* _volume, fs_vnode* _node)
{
	return exfat_commit_inode((Inode*)_node->private_node, NULL);
}


status_t
exfat_fsync(fs_volume* _volume, fs_vnode* _node, bool /*dataOnly*/)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;
	inode->WriteLock();
	uint64 valid;
	status_t behind;
	status_t status = write_file_data(inode, NULL, NULL, &valid, &behind);
	if (volume->IsReadOnly()) {
		inode->WriteUnlock();
		if (status == B_OK)
			status = behind;
		if (status == B_OK
			&& (inode->NeedsCommit() || volume->Disk()->dirty)) {
			status = B_READ_ONLY_DEVICE;
		}
		return status;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Akakor
	// SPDX-License-Identifier: MIT
	// The kernel calls this for every file and folder that it forgets, also when
	// it was only read. Everything that was written before the last flush is on
	// the disk already, and a flush of a stick can take long.
	if (status == B_OK && !inode->NeedsCommit()
		&& volume->Writes() == volume->FlushedWrites()) {
		inode->WriteUnlock();
		return behind;
	}
	// SPDX-SnippetEnd
	// The data has to be on the disk before the entry that says so. That entry
	// can be in the block cache already, from a close(). When nothing changed
	// since the last sync, the flush at the end is enough.
	if (status == B_OK && (inode->NeedsCommit() || volume->Disk()->dirty))
		status = volume->FlushDrive();
	if (status == B_OK && inode->NeedsCommit())
		status = commit_entry(inode, valid);
	inode->WriteUnlock();
	// (before the last flush: what is written from here on may miss it)
	const int64 writes = volume->Writes();
	if (status == B_OK)
		status = block_cache_sync(volume->BlockCache());
	if (status == B_OK)
		status = volume->FlushDrive();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Akakor
	// SPDX-License-Identifier: MIT
	if (status == B_OK)
		volume->SetFlushedWrites(writes);
	// SPDX-SnippetEnd
	return status != B_OK ? status : behind;
}


status_t
exfat_sync_volume(fs_volume* _volume)
{
	Volume* volume = (Volume*)_volume->private_volume;
	return volume->SyncDisk();
}
