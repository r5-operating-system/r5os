/*
 * Copyright 2001-2017, Axel Dörfler, axeld@pinc-software.de.
 * This file may be used under the terms of the MIT License.
 *
 * Roughly based on 'btlib' written by Marcus J. Ranum - it shares
 * no code but achieves binary compatibility with the on disk format.
 */


/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */


//! B+Tree implementation


#include "BPlusTree.h"

#include <file_systems/QueryParserUtils.h>

#include "Debug.h"
#include "Utility.h"

#if !_BOOT_MODE
#	include "Inode.h"
#else
#	include "Stream.h"

// BFS::Stream from the bootloader has the same API as Inode.
#	define Inode BFS::Stream

namespace BFS {
#endif


/*!	Simple array used for the duplicate handling in the B+Tree. This is an
	on disk structure.
*/
struct duplicate_array {
	off_t	count;
	off_t	values[0];

	inline bool IsEmpty() const
	{
		return count == 0;
	}

	inline int32 Count() const
	{
		return (int32)BFS_ENDIAN_TO_HOST_INT64(count);
	}

	inline off_t ValueAt(uint32 index) const
	{
		return BFS_ENDIAN_TO_HOST_INT64(values[index]);
	}

	inline void SetValueAt(uint32 index, off_t value)
	{
		values[index] = HOST_ENDIAN_TO_BFS_INT64(value);
	}

	inline int32 Find(off_t value) const
	{
		int32 i;
		return _FindInternal(value, i) ? i : -1;
	}

	void Insert(off_t value);
	bool Remove(off_t value);

private:
	bool _FindInternal(off_t value, int32& index) const;
} _PACKED;


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	Checks a duplicate link read from disk before its array is used.
	The fragment index of a link has 10 bits, but a node only holds
	MaxFragments() arrays, and FragmentAt() takes an int8: an index past that
	pointed before or far behind the node. The count of an array is a 64-bit
	value on disk, and the callers keep it in an int32 or uint16.
	Returns the number of values in the array, or -1 if the link or its
	array is invalid.
*/
static int32
r5_duplicate_count(const bplustree_node* node, off_t link, uint32 nodeSize)
{
	const duplicate_array* array;
	int64 maxCount;
	if (bplustree_node::LinkType(link) == BPLUSTREE_DUPLICATE_FRAGMENT) {
		uint32 index = bplustree_node::FragmentIndex(link);
		if (index >= bplustree_node::MaxFragments(nodeSize))
			return -1;
		array = node->FragmentAt((int8)index);
		maxCount = NUM_FRAGMENT_VALUES;
	} else {
		array = node->DuplicateArray();
		maxCount = NUM_DUPLICATE_VALUES;
	}

	int64 count = BFS_ENDIAN_TO_HOST_INT64(array->count);
	if (count < 0 || count > maxCount)
		return -1;

	return (int32)count;
}


/*!	The most nodes a walk from the root to a leaf can pass. Haiku keeps the
	height of the tree in the header (max_number_of_levels: one more on every
	split of the root, back to 1 when the root becomes a leaf again), and
	BPlusTree::_SeekDown() already refuses to go deeper than that for every
	insert and remove. A valid tree is exactly that deep (Validate() checks
	it); the margin of 2 is _SeekDown()'s. No walk passes more nodes than
	the tree has, whatever the header says.
*/
static off_t
r5_depth_limit(const bplustree_header& header, uint32 nodeSize)
{
	off_t limit = (off_t)header.MaxNumberOfLevels() + 2;
	off_t nodes = header.MaximumSize() / nodeSize;
	return limit < nodes ? limit : nodes;
}


#if !_BOOT_MODE
/*!	Whether a node can be changed safely: its keys, key lengths and values
	fit in it, the key lengths (each the end of its key) never go down or
	make a key longer than BPLUSTREE_MAX_KEY_LENGTH, and the last one does
	not pass the node's all_key_length, which _InsertKey(), _RemoveKey() and
	_SplitNode() move memory by. _FindKey() only looks at the keys its
	search meets; a change needs all of them right.
	Haiku writes all_key_length equal to the end of the last key. A smaller
	last end is not required for memory safety and is allowed, so that a
	folder written by BeOS or an older Haiku, which checkfs calls clean, can
	still be changed.
*/
static bool
r5_node_is_sound(const bplustree_node* node, uint32 nodeSize)
{
	const uint32 count = node->NumKeys();
	const uint32 allKeyLength = node->AllKeyLength();
	if (key_align(sizeof(bplustree_node) + allKeyLength)
			+ count * (sizeof(uint16) + sizeof(off_t)) > nodeSize) {
		return false;
	}

	Unaligned<uint16>* lengths = node->KeyLengths();
	uint32 previous = 0;
	for (uint32 i = 0; i < count; i++) {
		uint32 end = BFS_ENDIAN_TO_HOST_INT16(lengths[i]);
		if (end < previous || end - previous > BPLUSTREE_MAX_KEY_LENGTH)
			return false;
		previous = end;
	}
	return previous <= allKeyLength;
}


/*!	Whether a key of \a keyLength fits in \a node, as Insert() looks at it. */
static bool
r5_has_room(const bplustree_node* node, uint16 keyLength, uint32 nodeSize)
{
	return key_align(sizeof(bplustree_node) + node->AllKeyLength() + keyLength)
		+ (node->NumKeys() + 1) * (sizeof(uint16) + sizeof(off_t)) < nodeSize;
}


/*!	Whether the keys of \a node end exactly at its all_key_length, as Haiku
	writes them. _MergeLeaf() copies all_key_length bytes and moves the
	other leaf's key ends by it: with a shorter last key, junk would land in
	front of the first moved key.
*/
static bool
r5_keys_end_at_length(const bplustree_node* node)
{
	const uint16 count = node->NumKeys();
	const uint16 end = count > 0
		? BFS_ENDIAN_TO_HOST_INT16(node->KeyLengths()[count - 1]) : 0;
	return end == node->AllKeyLength();
}
#endif	// !_BOOT_MODE
// SPDX-SnippetEnd


#ifdef DEBUG
class NodeChecker {
public:
	NodeChecker(const bplustree_node* node, int32 nodeSize, const char* text)
		:
		fNode(node),
		fSize(nodeSize),
		fText(text)
	{
		Check("integrity check failed on construction.");
	}

	~NodeChecker()
	{
		Check("integrity check failed on destruction.");
	}

	void
	Check(const char* message)
	{
		if (fNode->CheckIntegrity(fSize) != B_OK) {
			dprintf("%s: %s\n", fText, message);
			DEBUGGER(("NodeChecker integrity check failed!"));
		}
	}

private:
	const bplustree_node*	fNode;
	int32					fSize;
	const char*				fText;
};
#endif // DEBUG


#if !_BOOT_MODE
class BitmapArray {
public:
								BitmapArray(size_t numBits);
								~BitmapArray();

			status_t			InitCheck() const;

			bool				IsSet(size_t index) const;
			void				Set(size_t index, bool set);

			size_t				CountSet() const { return fCountSet; }

private:
			uint8*				fBitmap;
			size_t				fSize;
			size_t				fCountSet;
};


struct TreeCheck {
	TreeCheck(BPlusTree* tree)
		:
		fLevelCount(0),
		fFreeCount(0),
		fNodeSize(tree->NodeSize()),
		fMaxLevels(tree->fHeader.MaxNumberOfLevels()),
		fFoundErrors(0),
		fVisited(tree->Stream()->Size() / tree->NodeSize()),
		fVisitedFragment(tree->Stream()->Size() / tree->NodeSize())
	{
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// (a damaged header can have any number of levels)
		fMaxLevels = min_c(fMaxLevels,
			(uint32)(tree->Stream()->Size() / tree->NodeSize()));
		fPreviousOffsets = (off_t*)malloc(sizeof(off_t) * fMaxLevels);
		// SPDX-SnippetEnd
		if (fPreviousOffsets != NULL) {
			for (size_t i = 0; i < fMaxLevels; i++)
				fPreviousOffsets[i] = BPLUSTREE_NULL;
		}
	}

	~TreeCheck()
	{
		free(fPreviousOffsets);
	}

	status_t InitCheck() const
	{
		if (fPreviousOffsets == NULL)
			return B_NO_MEMORY;

		status_t status = fVisited.InitCheck();
		if (status != B_OK)
			return status;

		return fVisitedFragment.InitCheck();
	}

	bool Visited(off_t offset) const
	{
		return fVisited.IsSet(offset / fNodeSize);
	}

	void SetVisited(off_t offset)
	{
		fVisited.Set(offset / fNodeSize, true);
	}

	size_t VisitedCount() const
	{
		return fVisited.CountSet();
	}

	bool VisitedFragment(off_t offset) const
	{
		return fVisitedFragment.IsSet(offset / fNodeSize);
	}

	void SetVisitedFragment(off_t offset)
	{
		fVisitedFragment.Set(offset / fNodeSize, true);
	}

	uint32 MaxLevels() const
	{
		return fLevelCount;
	}

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	uint32 LevelLimit() const
	{
		return fMaxLevels;
	}
	// SPDX-SnippetEnd

	void SetLevel(uint32 level)
	{
		if (fLevelCount < level)
			fLevelCount = level;
	}

	off_t PreviousOffset(uint32 level)
	{
		return fPreviousOffsets[level];
	}

	void SetPreviousOffset(uint32 level, off_t offset)
	{
		fPreviousOffsets[level] = offset;
	}

	void FoundError()
	{
		fFoundErrors++;
	}

	bool ErrorsFound()
	{
		return fFoundErrors != 0;
	}

private:
			uint32				fLevelCount;
			uint32				fFreeCount;
			uint32				fNodeSize;
			uint32				fMaxLevels;
			uint32				fFoundErrors;
			BitmapArray			fVisited;
			BitmapArray			fVisitedFragment;
			off_t*				fPreviousOffsets;
};


// #pragma mark -


// Node Caching for the BPlusTree class
//
// With write support, there is the need for a function that allocates new
// nodes by either returning empty nodes, or by growing the file's data stream
//
// !! The CachedNode class assumes that you have properly locked the stream
// !! before asking for nodes.
//
// Note: This code will fail if the block size is smaller than the node size!
// Since BFS supports block sizes of 1024 bytes or greater, and the node size
// is hard-coded to 1024 bytes, that's not an issue now.

void
CachedNode::UnsetUnchanged(Transaction& transaction)
{
	if (fTree == NULL || fTree->fStream == NULL)
		return;

	if (fNode != NULL) {
		void* cache = fTree->fStream->GetVolume()->BlockCache();

		block_cache_set_dirty(cache, fBlockNumber, false, transaction.ID());
		block_cache_put(cache, fBlockNumber);
		fBlock = NULL;
		fNode = NULL;
	}
}
#endif // !_BOOT_MODE


void
CachedNode::Unset()
{
	if (fTree == NULL || fTree->fStream == NULL)
		return;

	if (fNode != NULL) {
#if !_BOOT_MODE
		if (fWritable && fOffset == 0) {
			// The B+tree header has been updated - we need to update the
			// BPlusTrees copy of it, as well.
			memcpy(&fTree->fHeader, fNode, sizeof(bplustree_header));
		}

		block_cache_put(fTree->fStream->GetVolume()->BlockCache(),
			fBlockNumber);
		fBlock = NULL;
#endif // !_BOOT_MODE

		fNode = NULL;
	}
}


void
CachedNode::SetTree(BPlusTree* tree)
{
	if (fTree == tree)
		return;

	Unset();
	fTree = tree;
}


const bplustree_node*
CachedNode::SetTo(off_t offset, bool check)
{
	const bplustree_node* node;
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	fStatus = SetTo(offset, &node, check);
	if (fStatus == B_OK)
		return node;
	// SPDX-SnippetEnd

	return NULL;
}


status_t
CachedNode::SetTo(off_t offset, const bplustree_node** _node, bool check)
{
	if (fTree == NULL || fTree->fStream == NULL)
		RETURN_ERROR(B_BAD_VALUE);

	// You can only ask for nodes at valid positions - you can't
	// even access the b+tree header with this method (use SetToHeader()
	// instead)
	if (offset > fTree->fHeader.MaximumSize() - fTree->fNodeSize
		|| offset <= 0
		|| (offset % fTree->fNodeSize) != 0) {
		Unset();
		RETURN_ERROR(B_BAD_VALUE);
	}

	status_t status = InternalSetTo(NULL, offset);
	if (status != B_OK)
		return status;

	if (check) {
		// sanity checks (links, all_key_count)
		if (!fTree->fHeader.CheckNode(fNode)) {
			FATAL(("invalid node [%p] read from offset %" B_PRIdOFF " (block %"
				B_PRIdOFF "), inode at %" B_PRIdINO "\n", fNode, offset,
				fBlockNumber, fTree->fStream->ID()));
			Unset();
			return B_BAD_DATA;
		}
	}

	*_node = fNode;
	return B_OK;
}


#if !_BOOT_MODE
bplustree_node*
CachedNode::SetToWritable(Transaction& transaction, off_t offset, bool check)
{
	if (fTree == NULL || fTree->fStream == NULL) {
		REPORT_ERROR(B_BAD_VALUE);
		return NULL;
	}

	// You can only ask for nodes at valid positions - you can't
	// even access the b+tree header with this method (use SetToHeader()
	// instead)
	if (offset > fTree->fHeader.MaximumSize() - fTree->fNodeSize
		|| offset <= 0
		|| (offset % fTree->fNodeSize) != 0) {
		Unset();
		return NULL;
	}

	if (InternalSetTo(&transaction, offset) != B_OK)
		return NULL;

	if (check) {
		// sanity checks (links, all_key_count)
		if (!fTree->fHeader.CheckNode(fNode)) {
			FATAL(("invalid node [%p] read from offset %" B_PRIdOFF " (block %"
				B_PRIdOFF "), inode at %" B_PRIdINO "\n", fNode, offset,
				fBlockNumber, fTree->fStream->ID()));
			Unset();
			return NULL;
		}
	}

	return fNode;
}


bplustree_node*
CachedNode::MakeWritable(Transaction& transaction)
{
	if (fNode == NULL)
		return NULL;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t status = block_cache_make_writable(
		transaction.GetVolume()->BlockCache(), fBlockNumber, transaction.ID());
	if (status == B_OK)
		return fNode;

	// (the block is there, so it is not damaged)
	fTree->fPassingError = status;
	return NULL;
	// SPDX-SnippetEnd
}
#endif // !_BOOT_MODE


const bplustree_header*
CachedNode::SetToHeader()
{
	if (fTree == NULL || fTree->fStream == NULL) {
		REPORT_ERROR(B_BAD_VALUE);
		return NULL;
	}

	InternalSetTo(NULL, 0LL);
	return (bplustree_header*)fNode;
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	As SetToHeader(), with the reason when the header cannot be had. */
status_t
CachedNode::SetToHeader(const bplustree_header** _header)
{
	*_header = NULL;
	if (fTree == NULL || fTree->fStream == NULL)
		RETURN_ERROR(B_BAD_VALUE);

	status_t status = InternalSetTo(NULL, 0LL);
	if (status != B_OK)
		return status;
	if (fNode == NULL)
		RETURN_ERROR(B_IO_ERROR);

	*_header = (const bplustree_header*)fNode;
	return B_OK;
}
// SPDX-SnippetEnd


#if !_BOOT_MODE
bplustree_header*
CachedNode::SetToWritableHeader(Transaction& transaction)
{
	if (fTree == NULL || fTree->fStream == NULL) {
		REPORT_ERROR(B_BAD_VALUE);
		return NULL;
	}

	InternalSetTo(&transaction, 0LL);

	if (fNode != NULL && !fTree->fInTransaction) {
		transaction.AddListener(fTree);
		fTree->fInTransaction = true;

		if (!transaction.GetVolume()->IsInitializing()
				&& fTree->fStream != transaction.GetVolume()->IndicesNode()) {
			acquire_vnode(transaction.GetVolume()->FSVolume(),
				fTree->fStream->ID());
		}
	}

	return (bplustree_header*)fNode;
}
#endif // !_BOOT_MODE


status_t
CachedNode::InternalSetTo(Transaction* transaction, off_t offset)
{
	if (offset >= fTree->fStream->Size()) {
		Unset();
		RETURN_ERROR(B_BAD_VALUE);
	}

	off_t fileOffset;
	block_run run;
	status_t status = fTree->fStream->FindBlockRun(offset, run, fileOffset);
	if (status != B_OK) {
		Unset();
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#if !_BOOT_MODE
		if (status == B_NO_MEMORY)
			fTree->fPassingError = status;
#endif
		// The stream is shorter than its size. In a tree that error would say
		// that there is no such key.
		if (status == B_ENTRY_NOT_FOUND)
			status = B_BAD_DATA;
		// SPDX-SnippetEnd
		return status;
	}

#if !_BOOT_MODE
	Volume* volume = fTree->fStream->GetVolume();
#else
	Volume* volume = &fTree->fStream->GetVolume();
#endif

	const int32 blockOffset = (offset - fileOffset) / volume->BlockSize();
	const off_t newBlockNumber = volume->ToBlock(run) + blockOffset;

	uint8* block = NULL;
	if (transaction == NULL && fBlock != NULL && fBlockNumber == newBlockNumber) {
		// Same block as before, no need to re-fetch.
		block = fBlock;
	} else {
#if !_BOOT_MODE
		if (fBlock != NULL)
			Unset();

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		const void* readBlock = NULL;
		void* writableBlock = NULL;
		if (transaction != NULL) {
			status = block_cache_get_writable_etc(volume->BlockCache(),
				newBlockNumber, transaction->ID(), &writableBlock);
			readBlock = writableBlock;
		} else {
			status = block_cache_get_etc(volume->BlockCache(), newBlockNumber,
				&readBlock);
		}
		block = fBlock = status == B_OK ? (uint8*)readBlock : NULL;
		fWritable = transaction != NULL;
		if (status == B_NO_MEMORY) {
			// The others cannot be told from a damaged disk.
			fTree->fPassingError = status;
			fNode = NULL;
			return status;
		}
		// SPDX-SnippetEnd
#else // !_BOOT_MODE
		if (fBlock == NULL) {
			fBlock = (uint8*)malloc(volume->BlockSize());
			if (fBlock == NULL)
				RETURN_ERROR(B_NO_MEMORY);
		}
		fNode = NULL;

		ssize_t result = read_pos(volume->Device(),
			newBlockNumber << volume->BlockShift(),
			fBlock, volume->BlockSize());
		if (result < 0)
			RETURN_ERROR(result);
		if (result != (ssize_t)volume->BlockSize())
			RETURN_ERROR(B_IO_ERROR);

		block = fBlock;
		fWritable = false;
#endif // _BOOT_MODE
	}

	fOffset = offset;
	fBlockNumber = newBlockNumber;

	if (block != NULL) {
		// The node is somewhere in that block...
		// (confusing offset calculation)
		fNode = (bplustree_node*)(block + offset
			- (fileOffset + (blockOffset << volume->BlockShift())));
	} else {
		fNode = NULL;
		RETURN_ERROR(B_IO_ERROR);
	}

	return B_OK;
}


#if !_BOOT_MODE
status_t
CachedNode::Free(Transaction& transaction, off_t offset)
{
	if (fTree == NULL || fTree->fStream == NULL || offset == BPLUSTREE_NULL)
		RETURN_ERROR(B_BAD_VALUE);

	// TODO: scan the free nodes list and remove all nodes at the end
	// of the tree - perhaps that shouldn't be done everytime that
	// function is called, perhaps it should be done when the directory
	// inode is closed or based on some calculation or whatever...

	CachedNode cached(fTree);
	bplustree_header* header = cached.SetToWritableHeader(transaction);
	if (header == NULL)
		return B_IO_ERROR;

#if 0
	// TODO: temporarily disabled because CheckNode() doesn't like this...
	// 		Also, it's such an edge case that it's almost useless, anyway.
	// if the node is the last one in the tree, we shrink
	// the tree and file size by one node
	off_t lastOffset = header->MaximumSize() - fTree->fNodeSize;
	if (offset == lastOffset) {
		status_t status = fTree->fStream->SetFileSize(transaction, lastOffset);
		if (status != B_OK)
			return status;

		header->maximum_size = HOST_ENDIAN_TO_BFS_INT64(lastOffset);
		return B_OK;
	}
#endif

	// add the node to the free nodes list
	fNode->left_link = header->free_node_pointer;
	fNode->overflow_link = HOST_ENDIAN_TO_BFS_INT64((uint64)BPLUSTREE_FREE);

	header->free_node_pointer = HOST_ENDIAN_TO_BFS_INT64(offset);
	return B_OK;
}


status_t
CachedNode::Allocate(Transaction& transaction, bplustree_node** _node,
	off_t* _offset)
{
	if (fTree == NULL || fTree->fStream == NULL)
		RETURN_ERROR(B_BAD_VALUE);

	Unset();

	bplustree_header* header;
	status_t status;

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// Haiku's Free() marks every node it puts on the free list with
	// BPLUSTREE_FREE as overflow link. A node on the list without that mark
	// may still be in use: an inner node or a leaf of the tree, or a
	// duplicate node or fragment node that no search by key can find.
	// Handing it out again would zero up to a node full of entries. So such
	// a list is never used: it is dropped (its nodes stay unused, which
	// Validate() only logs), and the tree grows instead. The cost is a
	// little disk space in a folder or index that BeOS may have written.
	// A link outside the tree is dropped as well; a read that fails for
	// another reason (memory, I/O) keeps the list for a later try.
	off_t r5FreeNode = fTree->fHeader.FreeNode();
	bool r5Unmarked = false;
	if (r5FreeNode != BPLUSTREE_NULL) {
		const bplustree_node* r5Node;
		status = SetTo(r5FreeNode, &r5Node, false);
		if (status == B_BAD_VALUE)
			r5Unmarked = true;
		else if (status != B_OK)
			return status;
		else
			r5Unmarked = r5Node->OverflowLink() != BPLUSTREE_FREE;
	}
	Unset();
	if (r5Unmarked) {
		FATAL(("B+tree free list of inode %" B_PRIdINO " points at node %"
			B_PRIdOFF ", which is not marked free; the list is dropped\n",
			fTree->fStream->ID(), r5FreeNode));
		Unset();

		CachedNode cachedHeader(fTree);
		bplustree_header* freeHeader
			= cachedHeader.SetToWritableHeader(transaction);
		if (freeHeader == NULL)
			return B_IO_ERROR;

		freeHeader->free_node_pointer
			= HOST_ENDIAN_TO_BFS_INT64((uint64)BPLUSTREE_NULL);
	}
	Unset();
	// SPDX-SnippetEnd

	// if there are any free nodes, recycle them
	if (SetToWritable(transaction, fTree->fHeader.FreeNode(), false) != NULL) {
		CachedNode cached(fTree);
		header = cached.SetToWritableHeader(transaction);
		if (header == NULL)
			return B_IO_ERROR;

		*_offset = header->FreeNode();
		*_node = fNode;

		// set new free node pointer
		header->free_node_pointer = fNode->left_link;
		fNode->Initialize();
		return B_OK;
	}

	// allocate space for a new node
	Inode* stream = fTree->fStream;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status = stream->Append(transaction, fTree->fNodeSize);
	if (status != B_OK) {
		// (a full disk, for example)
		if (status != B_BAD_DATA)
			fTree->fPassingError = status;
		return status;
	}
	// SPDX-SnippetEnd

	CachedNode cached(fTree);
	header = cached.SetToWritableHeader(transaction);
	if (header == NULL)
		return B_IO_ERROR;

	// the maximum_size has to be changed before the call to SetTo() - or
	// else it will fail because the requested node is out of bounds
	off_t offset = header->MaximumSize();
	header->maximum_size = HOST_ENDIAN_TO_BFS_INT64(header->MaximumSize()
		+ fTree->fNodeSize);

	cached.Unset();
		// SetToWritable() below needs the new values in the tree's header

	if (SetToWritable(transaction, offset, false) == NULL)
		RETURN_ERROR(B_ERROR);

	fNode->Initialize();

	*_offset = offset;
	*_node = fNode;
	return B_OK;
}


//	#pragma mark -


BPlusTree::BPlusTree(Transaction& transaction, Inode* stream, int32 nodeSize)
	:
	fStream(NULL),
	fInTransaction(false)
{
	mutex_init(&fIteratorLock, "bfs b+tree iterator");
	SetTo(transaction, stream);
}
#endif // !_BOOT_MODE


BPlusTree::BPlusTree(Inode* stream)
	:
	fStream(NULL),
	fInTransaction(false)
{
#if !_BOOT_MODE
	mutex_init(&fIteratorLock, "bfs b+tree iterator");
#endif

	SetTo(stream);
}


BPlusTree::BPlusTree()
	:
	fStream(NULL),
	fNodeSize(BPLUSTREE_NODE_SIZE),
	fAllowDuplicates(true),
	fInTransaction(false),
	fStatus(B_NO_INIT)
{
#if !_BOOT_MODE
	mutex_init(&fIteratorLock, "bfs b+tree iterator");
#endif
}


BPlusTree::~BPlusTree()
{
#if !_BOOT_MODE
	// if there are any TreeIterators left, we need to stop them
	// (can happen when the tree's inode gets deleted while
	// traversing the tree - a TreeIterator doesn't lock the inode)
	mutex_lock(&fIteratorLock);

	SinglyLinkedList<TreeIterator>::ConstIterator iterator
		= fIterators.GetIterator();
	while (iterator.HasNext())
		iterator.Next()->Stop();

	mutex_destroy(&fIteratorLock);

	ASSERT(!fInTransaction);
#endif // !_BOOT_MODE
}


#if !_BOOT_MODE
/*! Create a new B+Tree on the specified stream */
status_t
BPlusTree::SetTo(Transaction& transaction, Inode* stream, int32 nodeSize)
{
	// initializes in-memory B+Tree

	fStream = stream;

	CachedNode cached(this);
	bplustree_header* header = cached.SetToWritableHeader(transaction);
	if (header == NULL) {
		// allocate space for new header + node!
		fStatus = stream->SetFileSize(transaction, nodeSize * 2);
		if (fStatus != B_OK)
			RETURN_ERROR(fStatus);

		header = cached.SetToWritableHeader(transaction);
		if (header == NULL)
			RETURN_ERROR(fStatus = B_ERROR);
	}

	fAllowDuplicates = stream->IsIndex()
		|| (stream->Mode() & S_ALLOW_DUPS) != 0;

	fNodeSize = nodeSize;

	// initialize b+tree header
 	header->magic = HOST_ENDIAN_TO_BFS_INT32(BPLUSTREE_MAGIC);
 	header->node_size = HOST_ENDIAN_TO_BFS_INT32(fNodeSize);
 	header->max_number_of_levels = HOST_ENDIAN_TO_BFS_INT32(1);
 	header->data_type = HOST_ENDIAN_TO_BFS_INT32(ModeToKeyType(stream->Mode()));
 	header->root_node_pointer = HOST_ENDIAN_TO_BFS_INT64(nodeSize);
 	header->free_node_pointer
 		= HOST_ENDIAN_TO_BFS_INT64((uint64)BPLUSTREE_NULL);
 	header->maximum_size = HOST_ENDIAN_TO_BFS_INT64(nodeSize * 2);

	cached.Unset();

	// initialize b+tree root node
	cached.SetToWritable(transaction, fHeader.RootNode(), false);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (cached.Node() == NULL) {
		// The creator looks at InitCheck(), and deletes this tree then: the
		// transaction must not know it anymore. (SetToWritableHeader() added it.)
		transaction.RemoveListener(this);
		RETURN_ERROR(fStatus = B_IO_ERROR);
	}
	// SPDX-SnippetEnd

	cached.Node()->Initialize();

	return fStatus = B_OK;
}
#endif // !_BOOT_MODE


status_t
BPlusTree::SetTo(Inode* stream)
{
	if (stream == NULL)
		RETURN_ERROR(fStatus = B_BAD_VALUE);

	fStream = stream;

	// get on-disk B+Tree header

	CachedNode cached(this);
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// The reason the header cannot be had: a stream too short for it
	// (B_BAD_VALUE) or one whose blocks cannot be found is a damaged
	// folder; only a block the cache cannot read is B_IO_ERROR, an error
	// that may pass (Inode::InitCheck() tells the two apart).
	const bplustree_header* header;
	status_t headerStatus = cached.SetToHeader(&header);
	if (headerStatus != B_OK)
		RETURN_ERROR(fStatus = headerStatus);
	memcpy(&fHeader, header, sizeof(bplustree_header));
	// SPDX-SnippetEnd

	// is header valid?

	if (fHeader.MaximumSize() != stream->Size()) {
		dprintf("B+tree header size %" B_PRIdOFF " doesn't fit file size %"
			B_PRIdOFF "!\n", fHeader.MaximumSize(), stream->Size());
		// we can't change the header since we don't have a transaction
		//fHeader.maximum_size = HOST_ENDIAN_TO_BFS_INT64(stream->Size());
	}
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// An index that is not whole has no magic number (IsLeftAlone()). It can
	// be read all the same, and fHeader has none either.
	bplustree_header checked = fHeader;
#if !_BOOT_MODE
	if (stream->IsIndex() && fHeader.magic == 0)
		checked.magic = HOST_ENDIAN_TO_BFS_INT32(BPLUSTREE_MAGIC);
#endif
	if (!checked.IsValid()) {
#if defined(DEBUG) && !defined(_BOOT_MODE)
		dump_bplustree_header(&fHeader);
		dump_block((const char*)&fHeader, 128);
#endif
		RETURN_ERROR(fStatus = B_BAD_DATA);
	}
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// CachedNode hands out a node as a pointer into one cached block, so a
	// node larger than a block would read and write past it.
#if !_BOOT_MODE
	if (fHeader.NodeSize() > stream->GetVolume()->BlockSize()) {
#else
	if (fHeader.NodeSize() > stream->GetVolume().BlockSize()) {
#endif
		dprintf("B+tree node size %" B_PRIu32 " is larger than a block\n",
			fHeader.NodeSize());
		RETURN_ERROR(fStatus = B_BAD_DATA);
	}
	// SPDX-SnippetEnd

	fNodeSize = fHeader.NodeSize();

	// validity check
	static const uint32 kToMode[] = {S_STR_INDEX, S_INT_INDEX, S_UINT_INDEX,
		S_LONG_LONG_INDEX, S_ULONG_LONG_INDEX, S_FLOAT_INDEX,
		S_DOUBLE_INDEX};
	uint32 mode = stream->Mode() & (S_STR_INDEX | S_INT_INDEX
		| S_UINT_INDEX | S_LONG_LONG_INDEX | S_ULONG_LONG_INDEX
		| S_FLOAT_INDEX | S_DOUBLE_INDEX);

	if (fHeader.DataType() > BPLUSTREE_DOUBLE_TYPE
		|| ((stream->Mode() & S_INDEX_DIR) != 0
			&& kToMode[fHeader.DataType()] != mode)
		|| !stream->IsContainer()) {
#ifndef _BOOT_MODE
		D(	dump_bplustree_header(&fHeader);
			dump_inode(&stream->Node());
		);
#endif
		RETURN_ERROR(fStatus = B_BAD_TYPE);
	}

	// although it's in stat.h, the S_ALLOW_DUPS flag is obviously unused
	// in the original BFS code - we will honour it nevertheless
	fAllowDuplicates = stream->IsIndex()
		|| (stream->Mode() & S_ALLOW_DUPS) != 0;

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// As with the header: a root node that could not be read, or for which
	// there is no memory, says nothing about the folder.
	const bplustree_node* root;
	status_t rootStatus = cached.SetTo(fHeader.RootNode(), &root, true);
	if (rootStatus != B_OK && rootStatus != B_IO_ERROR
		&& rootStatus != B_NO_MEMORY) {
		rootStatus = B_BAD_DATA;
	}
	RETURN_ERROR(fStatus = rootStatus);
	// SPDX-SnippetEnd
}


status_t
BPlusTree::InitCheck()
{
	return fStatus;
}


#if !_BOOT_MODE
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	Whether a walk through this tree meets every entry: the tree is checked
	again, without the list of free nodes. That list plays no part in a walk,
	but a mistake in it makes Validate() report an error, also when it only
	names a node that is in use.
*/
bool
BPlusTree::_LeadsToAllEntries()
{
	TreeCheck check(this);
	if (check.InitCheck() != B_OK)
		return false;

	check.SetVisited(0);

	CachedNode cached(this);
	const bplustree_node* root;
	if (cached.SetTo(fHeader.RootNode(), &root, true) != B_OK)
		return false;

	return _ValidateChildren(check, 0, fHeader.RootNode(), NULL, 0, root)
			== B_OK
		&& !check.ErrorsFound();
}


/*!	\a _entriesMissed is set to \c false only when the tree leads to all of its
	entries, even if errors were found elsewhere.
*/
status_t
BPlusTree::Validate(bool repair, bool& _errorsFound, bool* _entriesMissed)
// SPDX-SnippetEnd
{
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	if (_entriesMissed != NULL)
		*_entriesMissed = true;
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// There is one node per level at least. With too many a folder still works,
	// and that is only logged (below).
	const uint32 levels = fHeader.MaxNumberOfLevels();
	if (levels == 0
		|| (fStream->IsIndex() && levels > fStream->Size() / fNodeSize)) {
		dprintf("inode %" B_PRIdOFF ": the header says %" B_PRIu32
			" levels!\n", fStream->ID(), levels);
		_errorsFound = true;
		return B_OK;
	}
	if (fStream->IsIndex()
		&& (!fHeader.IsValid() || fNodeSize != BPLUSTREE_NODE_SIZE
			|| fHeader.MaximumSize() != fStream->Size())) {
		// The magic is missing when a rebuild did not get to its end
		// (MakeEmpty()).
		dprintf("inode %" B_PRIdOFF ": the header is damaged, or the index is "
			"not complete!\n", fStream->ID());
		_errorsFound = true;
	}
	// SPDX-SnippetEnd

	TreeCheck check(this);
	if (check.InitCheck() != B_OK)
		return B_NO_MEMORY;

	check.SetVisited(0);

	// Walk the free nodes

	CachedNode cached(this);
	off_t freeOffset = fHeader.FreeNode();
	while (freeOffset > 0) {
		const bplustree_node* node;
		status_t status = cached.SetTo(freeOffset, &node, false);
		if (status != B_OK) {
			if (status == B_IO_ERROR)
				return B_IO_ERROR;

			dprintf("inode %" B_PRIdOFF ": free node at %" B_PRIdOFF " could "
				"not be read: %s\n", fStream->ID(), freeOffset,
				strerror(status));
			check.FoundError();
			break;
		}

		if (check.Visited(freeOffset)) {
			dprintf("inode %" B_PRIdOFF ": free node at %" B_PRIdOFF
				" circular!\n", fStream->ID(), freeOffset);
			// TODO: if 'repair' is true, we could collect all unvisited nodes
			// at the end, and put the into the free list
			check.FoundError();
			break;
		}

		check.SetVisited(freeOffset);

		if (node->OverflowLink() != BPLUSTREE_FREE) {
			dprintf("inode %" B_PRIdOFF ": free node at %" B_PRIdOFF
				" misses free mark!\n", fStream->ID(), freeOffset);
		}
		freeOffset = node->LeftLink();
	}

	// Iterate over the complete tree recursively

	const bplustree_node* root;
	status_t status = cached.SetTo(fHeader.RootNode(), &root, true);
	if (status != B_OK)
		return status;

	status = _ValidateChildren(check, 0, fHeader.RootNode(), NULL, 0, root);

	if (check.ErrorsFound())
		_errorsFound = true;

	if (status != B_OK)
		return status;

	if (check.MaxLevels() + 1 != fHeader.MaxNumberOfLevels()) {
		dprintf("inode %" B_PRIdOFF ": found %" B_PRIu32 " max levels, "
			"declared %" B_PRIu32 "!\n", fStream->ID(), check.MaxLevels(),
			fHeader.MaxNumberOfLevels());
	}

	if ((off_t)check.VisitedCount() != fHeader.MaximumSize() / fNodeSize) {
		dprintf("inode %" B_PRIdOFF ": visited %" B_PRIuSIZE " from %" B_PRIdOFF
			" nodes.\n", fStream->ID(), check.VisitedCount(),
			fHeader.MaximumSize() / fNodeSize);
	}

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	if (_entriesMissed != NULL)
		*_entriesMissed = check.ErrorsFound() && !_LeadsToAllEntries();
	// SPDX-SnippetEnd

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	Forgets the list of free nodes, for when it is damaged but the tree is
	whole. Nothing is freed: the nodes of the list stay in the stream of the
	tree, whose blocks stay in use, and are only not used again (Validate()
	logs that it did not visit them). CachedNode::Allocate() does the same
	when it meets a list that starts at a node without the free mark. The
	header has its block already, so this allocates nothing either.
*/
status_t
BPlusTree::DropFreeList()
{
	Transaction transaction(fStream->GetVolume(), fStream->BlockNumber());
	if (!transaction.IsStarted())
		return B_NO_MEMORY;
	fStream->WriteLockInTransaction(transaction);

	{
		// The header is copied to its block when this goes out of scope.
		CachedNode cached(this);
		bplustree_header* header = cached.SetToWritableHeader(transaction);
		if (header == NULL)
			return B_IO_ERROR;

		header->free_node_pointer
			= HOST_ENDIAN_TO_BFS_INT64((uint64)BPLUSTREE_NULL);
	}

	return transaction.Done();
}
// SPDX-SnippetEnd


status_t
BPlusTree::MakeEmpty()
{
	// Put all nodes into the free list in order
	Transaction transaction(fStream->GetVolume(), fStream->BlockNumber());
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!transaction.IsStarted())
		return B_NO_MEMORY;
	// SPDX-SnippetEnd
	fStream->WriteLockInTransaction(transaction);

	// Reset the header, and root node
	CachedNode cached(this);
	bplustree_header* header = cached.SetToWritableHeader(transaction);
	if (header == NULL)
		return B_IO_ERROR;

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// All of it is written, whatever was wrong with it. There is no magic until
	// RebuildDone(): an index that is not filled to its end looks damaged, also
	// after a power cut, and the next checkfs makes it again.
	FillHeader(header, fStream);
	fInRebuild = true;
	cached.Unset();
		// now fHeader has it as well
	fNodeSize = BPLUSTREE_NODE_SIZE;
	// SPDX-SnippetEnd

	bplustree_node* node = cached.SetToWritable(transaction, NodeSize(), false);
	if (node == NULL)
		return B_IO_ERROR;

	node->left_link = HOST_ENDIAN_TO_BFS_INT64((uint64)BPLUSTREE_NULL);
	node->right_link = HOST_ENDIAN_TO_BFS_INT64((uint64)BPLUSTREE_NULL);
	node->overflow_link = HOST_ENDIAN_TO_BFS_INT64((uint64)BPLUSTREE_NULL);
	node->all_key_count = 0;
	node->all_key_length = 0;

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// The log of a small volume is not larger than 1 MB.
	Volume* volume = fStream->GetVolume();
	off_t perTransaction = 1024 * 1024;
	while (perTransaction > (off_t)NodeSize()
		&& perTransaction >> volume->BlockShift() > volume->Log().Length() / 4)
		perTransaction /= 2;
	// SPDX-SnippetEnd

	for (off_t offset = 2 * NodeSize(); offset < fStream->Size();
			offset += NodeSize()) {
		bplustree_node* node = cached.SetToWritable(transaction, offset, false);
		if (node == NULL) {
			dprintf("--> could not open %" B_PRIdOFF "\n", offset);
			return B_IO_ERROR;
		}
		if (offset < fStream->Size() - (off_t)NodeSize())
			node->left_link = HOST_ENDIAN_TO_BFS_INT64(offset + NodeSize());
		else
			node->left_link = HOST_ENDIAN_TO_BFS_INT64((uint64)BPLUSTREE_NULL);

		node->overflow_link = HOST_ENDIAN_TO_BFS_INT64((uint64)BPLUSTREE_FREE);

		// It's not important to write it out in a single transaction; just
		// make sure it doesn't get too large
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		if (offset % perTransaction == 0) {
			status_t status = transaction.Done();
			if (status == B_OK) {
				status = transaction.Start(fStream->GetVolume(),
					fStream->BlockNumber());
			}
			if (status != B_OK)
				return status;
			fStream->WriteLockInTransaction(transaction);
		}
		// SPDX-SnippetEnd
	}

	return transaction.Done();
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	All that belongs in the tree is in it again, after MakeEmpty(). */
status_t
BPlusTree::RebuildDone()
{
	Transaction transaction(fStream->GetVolume(), fStream->BlockNumber());
	if (!transaction.IsStarted())
		return B_NO_MEMORY;
	fStream->WriteLockInTransaction(transaction);

	CachedNode cached(this);
	bplustree_header* header = cached.SetToWritableHeader(transaction);
	if (header == NULL)
		return B_IO_ERROR;

	header->magic = HOST_ENDIAN_TO_BFS_INT32(BPLUSTREE_MAGIC);
	cached.Unset();
	status_t status = transaction.Done();
	if (status == B_OK)
		fInRebuild = false;
	return status;
}


/*!	A header for an empty tree in \a stream: after it comes the root node, and
	then the free nodes. It has no magic number until RebuildDone().
*/
/*static*/ void
BPlusTree::FillHeader(bplustree_header* header, Inode* stream)
{
	header->magic = 0;
	header->node_size = HOST_ENDIAN_TO_BFS_INT32(BPLUSTREE_NODE_SIZE);
	header->max_number_of_levels = HOST_ENDIAN_TO_BFS_INT32(1);
	header->data_type
		= HOST_ENDIAN_TO_BFS_INT32(ModeToKeyType(stream->Mode()));
	header->root_node_pointer = HOST_ENDIAN_TO_BFS_INT64(BPLUSTREE_NODE_SIZE);
	const off_t freeNode = stream->Size() > 2 * BPLUSTREE_NODE_SIZE
		? 2 * BPLUSTREE_NODE_SIZE : (off_t)BPLUSTREE_NULL;
	header->free_node_pointer = HOST_ENDIAN_TO_BFS_INT64((uint64)freeNode);
	header->maximum_size = HOST_ENDIAN_TO_BFS_INT64(stream->Size());
}
// SPDX-SnippetEnd


int32
BPlusTree::TypeCodeToKeyType(type_code code)
{
	switch (code) {
		case B_STRING_TYPE:
			return BPLUSTREE_STRING_TYPE;
		case B_SSIZE_T_TYPE:
		case B_INT32_TYPE:
			return BPLUSTREE_INT32_TYPE;
		case B_SIZE_T_TYPE:
		case B_UINT32_TYPE:
			return BPLUSTREE_UINT32_TYPE;
		case B_OFF_T_TYPE:
		case B_INT64_TYPE:
			return BPLUSTREE_INT64_TYPE;
		case B_UINT64_TYPE:
			return BPLUSTREE_UINT64_TYPE;
		case B_FLOAT_TYPE:
			return BPLUSTREE_FLOAT_TYPE;
		case B_DOUBLE_TYPE:
			return BPLUSTREE_DOUBLE_TYPE;
	}
	return -1;
}


int32
BPlusTree::ModeToKeyType(mode_t mode)
{
	switch (mode & (S_STR_INDEX | S_INT_INDEX | S_UINT_INDEX | S_LONG_LONG_INDEX
			| S_ULONG_LONG_INDEX | S_FLOAT_INDEX | S_DOUBLE_INDEX)) {
		case S_INT_INDEX:
			return BPLUSTREE_INT32_TYPE;
		case S_UINT_INDEX:
			return BPLUSTREE_UINT32_TYPE;
		case S_LONG_LONG_INDEX:
			return BPLUSTREE_INT64_TYPE;
		case S_ULONG_LONG_INDEX:
			return BPLUSTREE_UINT64_TYPE;
		case S_FLOAT_INDEX:
			return BPLUSTREE_FLOAT_TYPE;
		case S_DOUBLE_INDEX:
			return BPLUSTREE_DOUBLE_TYPE;
		case S_STR_INDEX:
		default:
			// default is for standard directories
			return BPLUSTREE_STRING_TYPE;
	}
}
#endif // !_BOOT_MODE


//	#pragma mark - TransactionListener implementation


#if !_BOOT_MODE
void
BPlusTree::TransactionDone(bool success)
{
	if (!success) {
		// update header from disk
		CachedNode cached(this);
		const bplustree_header* header = cached.SetToHeader();
		if (header != NULL)
			memcpy(&fHeader, header, sizeof(bplustree_header));
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// (MakeEmpty() can have changed it)
		if (header != NULL)
			fNodeSize = fHeader.NodeSize();
		// SPDX-SnippetEnd
	}
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	Called by the inode, before it is unlocked: a search may be waiting for
	that. The tree itself only hears of a transaction that changes its header.
*/
void
BPlusTree::IteratorsDone(bool success)
{
	MutexLocker _(fIteratorLock);
	SinglyLinkedList<TreeIterator>::ConstIterator iterator
		= fIterators.GetIterator();
	while (iterator.HasNext())
		iterator.Next()->TransactionDone(success);
}
// SPDX-SnippetEnd


void
BPlusTree::RemovedFromTransaction()
{
	fInTransaction = false;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!fStream->GetVolume()->IsInitializing()
		&& fStream != fStream->GetVolume()->IndicesNode()
		&& !fStream->IsVnodeGone())
		put_vnode(fStream->GetVolume()->FSVolume(), fStream->ID());
	// SPDX-SnippetEnd
}


//	#pragma mark -


void
BPlusTree::_UpdateIterators(off_t offset, off_t nextOffset, uint16 keyIndex,
	uint16 splitAt, int8 change)
{
	// Although every iterator which is affected by this update currently
	// waits on a semaphore, other iterators could be added/removed at
	// any time, so we need to protect this loop
	MutexLocker _(fIteratorLock);

	SinglyLinkedList<TreeIterator>::ConstIterator iterator
		= fIterators.GetIterator();
	while (iterator.HasNext())
		iterator.Next()->Update(offset, nextOffset, keyIndex, splitAt, change);
}


void
BPlusTree::_AddIterator(TreeIterator* iterator)
{
	MutexLocker _(fIteratorLock);
	fIterators.Add(iterator);
}


void
BPlusTree::_RemoveIterator(TreeIterator* iterator)
{
	MutexLocker _(fIteratorLock);
	fIterators.Remove(iterator);
}
#endif // !_BOOT_MODE


int32
BPlusTree::_CompareKeys(const void* key1, int keyLength1, const void* key2,
	int keyLength2)
{
	type_code type = 0;
	switch (fHeader.DataType()) {
	    case BPLUSTREE_STRING_TYPE:
	    	type = B_STRING_TYPE;
	    	break;
		case BPLUSTREE_INT32_TYPE:
	    	type = B_INT32_TYPE;
	    	break;
		case BPLUSTREE_UINT32_TYPE:
	    	type = B_UINT32_TYPE;
	    	break;
		case BPLUSTREE_INT64_TYPE:
	    	type = B_INT64_TYPE;
	    	break;
		case BPLUSTREE_UINT64_TYPE:
	    	type = B_UINT64_TYPE;
	    	break;
		case BPLUSTREE_FLOAT_TYPE:
	    	type = B_FLOAT_TYPE;
	    	break;
		case BPLUSTREE_DOUBLE_TYPE:
	    	type = B_DOUBLE_TYPE;
	    	break;
	}
	return QueryParser::compareKeys(type, key1, keyLength1, key2, keyLength2);
}


status_t
BPlusTree::_FindKey(const bplustree_node* node, const uint8* key,
	uint16 keyLength, uint16* _index, off_t* _next)
{
#ifdef DEBUG
	NodeChecker checker(node, fNodeSize, "find");
#endif

	if (node->all_key_count == 0) {
		if (_index)
			*_index = 0;
		if (_next)
			*_next = node->OverflowLink();
		return B_ENTRY_NOT_FOUND;
	}

	Unaligned<off_t>* values = node->Values();
	int16 saveIndex = -1;

	// binary search in the key array
	for (int16 first = 0, last = node->NumKeys() - 1; first <= last;) {
		uint16 i = (first + last) >> 1;

		uint16 searchLength = 0;
		uint8* searchKey = node->KeyAt(i, &searchLength);
		if (searchKey + searchLength + sizeof(off_t) + sizeof(uint16)
				> (uint8*)node + fNodeSize
			|| searchLength > BPLUSTREE_MAX_KEY_LENGTH) {
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// A key that runs past its node is an error of this tree: the caller
			// gets B_BAD_DATA, nothing is written into the tree, and checkfs can
			// still repair the tree. Haiku made the whole volume read-only here
			// (and stopped in the kernel debugger on a KDEBUG build).
			FATAL(("B+tree of inode %" B_PRIdINO ": key %u runs past node\n",
				fStream->ID(), (unsigned)i));
			if (_index != NULL)
				*_index = 0;
			if (_next != NULL)
				*_next = BPLUSTREE_NULL;
			// SPDX-SnippetEnd
			RETURN_ERROR(B_BAD_DATA);
		}

		int32 cmp = _CompareKeys(key, keyLength, searchKey, searchLength);
		if (cmp < 0) {
			last = i - 1;
			saveIndex = i;
		} else if (cmp > 0) {
			saveIndex = first = i + 1;
		} else {
			if (_index)
				*_index = i;
			if (_next)
				*_next = BFS_ENDIAN_TO_HOST_INT64(values[i]);
			return B_OK;
		}
	}

	if (_index)
		*_index = saveIndex;
	if (_next) {
		if (saveIndex == node->NumKeys())
			*_next = node->OverflowLink();
		else
			*_next = BFS_ENDIAN_TO_HOST_INT64(values[saveIndex]);
	}
	return B_ENTRY_NOT_FOUND;
}


#if !_BOOT_MODE
/*!	Prepares the stack to contain all nodes that were passed while
	following the key, from the root node to the leaf node that could
	or should contain that key.
*/
status_t
BPlusTree::_SeekDown(Stack<node_and_key>& stack, const uint8* key,
	uint16 keyLength)
{
	// set the root node to begin with
	node_and_key nodeAndKey;
	nodeAndKey.nodeOffset = fHeader.RootNode();

	CachedNode cached(this);
	const bplustree_node* node;
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// The level count in the header can itself be damaged: never pass more
	// nodes than the tree has.
	off_t depth = 0;
	// SPDX-SnippetEnd
	while ((node = cached.SetTo(nodeAndKey.nodeOffset)) != NULL) {
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		if (++depth > r5_depth_limit(fHeader, fNodeSize)) {
			FATAL(("B+tree of inode %" B_PRIdINO " links in a circle\n",
				fStream->ID()));
			RETURN_ERROR(B_BAD_DATA);
		}
		// SPDX-SnippetEnd

		// if we are already on leaf level, we're done
		if (node->OverflowLink() == BPLUSTREE_NULL) {
			// node that the keyIndex is not properly set here (but it's not
			// needed in the calling functions anyway)!
			nodeAndKey.keyIndex = 0;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			fPassingError = stack.Push(nodeAndKey);
			return fPassingError;
			// SPDX-SnippetEnd
		}

		off_t nextOffset;
		status_t status = _FindKey(node, key, keyLength, &nodeAndKey.keyIndex,
			&nextOffset);
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// A node whose keys run past it: stop here, never write into it or
		// follow one of its links.
		if (status != B_OK && status != B_ENTRY_NOT_FOUND)
			RETURN_ERROR(status);
		// SPDX-SnippetEnd

		if (status == B_ENTRY_NOT_FOUND && nextOffset == nodeAndKey.nodeOffset)
			RETURN_ERROR(B_ERROR);

		if ((uint32)stack.CountItems() > fHeader.MaxNumberOfLevels()) {
			dprintf("BPlusTree::_SeekDown() node walked too deep.\n");
			break;
		}

		// put the node offset & the correct keyIndex on the stack
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// (without it, the change would go into another node)
		fPassingError = stack.Push(nodeAndKey);
		if (fPassingError != B_OK)
			return fPassingError;
		// SPDX-SnippetEnd

		nodeAndKey.nodeOffset = nextOffset;
	}

	FATAL(("BPlusTree::_SeekDown() could not open node %" B_PRIdOFF ", inode %"
		B_PRIdOFF "\n", nodeAndKey.nodeOffset, fStream->ID()));
	return B_ERROR;
}


/*!	This will find a free duplicate fragment in the given bplustree_node.
	The CachedNode will be set to the writable fragment on success.
*/
status_t
BPlusTree::_FindFreeDuplicateFragment(Transaction& transaction,
	const bplustree_node* node, CachedNode& cached,
	off_t* _offset, bplustree_node** _fragment, uint32* _index)
{
	Unaligned<off_t>* values = node->Values();
	for (int32 i = 0; i < node->NumKeys(); i++) {
		off_t value = BFS_ENDIAN_TO_HOST_INT64(values[i]);

		// does the value link to a duplicate fragment?
		if (bplustree_node::LinkType(value) != BPLUSTREE_DUPLICATE_FRAGMENT)
			continue;

		const bplustree_node* fragment = cached.SetTo(
			bplustree_node::FragmentOffset(value), false);
		if (fragment == NULL) {
			FATAL(("Could not get duplicate fragment at %" B_PRIdOFF ", inode %"
				B_PRIdOFF "\n", value, fStream->ID()));
			continue;
		}

		// see if there is some space left for us
		uint32 num = bplustree_node::MaxFragments(fNodeSize);
		for (uint32 j = 0; j < num; j++) {
			duplicate_array* array = fragment->FragmentAt(j);

			if (array->IsEmpty()) {
				// found an unused fragment
				*_fragment = cached.MakeWritable(transaction);
				if (*_fragment == NULL)
					return B_IO_ERROR;

				*_offset = bplustree_node::FragmentOffset(value);
				*_index = j;
				return B_OK;
			}
		}
	}
	return B_ENTRY_NOT_FOUND;
}


status_t
BPlusTree::_InsertDuplicate(Transaction& transaction, CachedNode& cached,
	const bplustree_node* node, uint16 index, off_t value)
{
	CachedNode cachedDuplicate(this);
	Unaligned<off_t>* values = node->Values();
	off_t oldValue = BFS_ENDIAN_TO_HOST_INT64(values[index]);
	status_t status;
	off_t offset;

	if (bplustree_node::IsDuplicate(oldValue)) {
		// If it's a duplicate fragment, try to insert it into that, or if it
		// doesn't fit anymore, create a new duplicate node

		if (bplustree_node::LinkType(oldValue)
				== BPLUSTREE_DUPLICATE_FRAGMENT) {
			bplustree_node* duplicate = cachedDuplicate.SetToWritable(
				transaction, bplustree_node::FragmentOffset(oldValue), false);
			if (duplicate == NULL)
				return B_IO_ERROR;

			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			if (r5_duplicate_count(duplicate, oldValue, fNodeSize) < 0) {
				FATAL(("_InsertDuplicate: invalid fragment link %" B_PRIdOFF
					", inode %" B_PRIdINO "\n", oldValue, fStream->ID()));
				return B_BAD_DATA;
			}
			// SPDX-SnippetEnd

			duplicate_array* array = duplicate->FragmentAt(
				bplustree_node::FragmentIndex(oldValue));
			int32 arrayCount = array->Count();
			if (arrayCount > NUM_FRAGMENT_VALUES || arrayCount < 1) {
				FATAL(("_InsertDuplicate: Invalid array[%d] size in fragment "
					"%" B_PRIdOFF " == %" B_PRId32 ", inode %" B_PRIdOFF "!\n",
					(int)bplustree_node::FragmentIndex(oldValue),
					bplustree_node::FragmentOffset(oldValue), arrayCount,
					fStream->ID()));
				return B_BAD_DATA;
			}

			if (arrayCount < NUM_FRAGMENT_VALUES) {
				array->Insert(value);
			} else {
				// Test if the fragment will be empty if we remove this key's
				// values
				if (duplicate->FragmentsUsed(fNodeSize) < 2) {
					// The node will be empty without our values, so let us
					// reuse it as a duplicate node
					offset = bplustree_node::FragmentOffset(oldValue);

					memmove(duplicate->DuplicateArray(), array,
						(NUM_FRAGMENT_VALUES + 1) * sizeof(off_t));
					duplicate->left_link = duplicate->right_link
						= HOST_ENDIAN_TO_BFS_INT64((uint64)BPLUSTREE_NULL);

					array = duplicate->DuplicateArray();
					array->Insert(value);
				} else {
					// Create a new duplicate node

					cachedDuplicate.UnsetUnchanged(transaction);
						// The old duplicate has not been touched, so we can
						// reuse it

					bplustree_node* newDuplicate;
					status = cachedDuplicate.Allocate(transaction,
						&newDuplicate, &offset);
					if (status != B_OK)
						RETURN_ERROR(status);

					// Copy the array from the fragment node to the duplicate
					// node and free the old entry (by zero'ing all values)
					newDuplicate->overflow_link = array->count;
					memcpy(&newDuplicate->all_key_count, &array->values[0],
						array->Count() * sizeof(off_t));
					memset(array, 0, (NUM_FRAGMENT_VALUES + 1) * sizeof(off_t));

					array = newDuplicate->DuplicateArray();
					array->Insert(value);
				}

				// Update the main pointer to link to a duplicate node
				if (cached.MakeWritable(transaction) == NULL)
					return B_IO_ERROR;

				values[index]
					= HOST_ENDIAN_TO_BFS_INT64(bplustree_node::MakeLink(
						BPLUSTREE_DUPLICATE_NODE, offset));
			}

			return B_OK;
		}

		// Put the value into a dedicated duplicate node

		// search for free space in the duplicate nodes of that key
		duplicate_array* array;
		int32 arrayCount;
		const bplustree_node* duplicate;
		off_t duplicateOffset;
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// A chain that runs in a circle would keep this loop going.
		off_t r5Steps = 0;
		const off_t r5MaxSteps = fHeader.MaximumSize() / fNodeSize;
		// SPDX-SnippetEnd
		do {
			duplicateOffset = bplustree_node::FragmentOffset(oldValue);
			duplicate = cachedDuplicate.SetTo(duplicateOffset, false);
			if (duplicate == NULL)
				return B_IO_ERROR;

			array = duplicate->DuplicateArray();
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// The count is 64 bits on disk; Count() cuts it to 32.
			arrayCount = r5_duplicate_count(duplicate, bplustree_node::MakeLink(
				BPLUSTREE_DUPLICATE_NODE, duplicateOffset), fNodeSize);
			if (++r5Steps > r5MaxSteps)
				arrayCount = -1;
			// SPDX-SnippetEnd
			if (arrayCount > NUM_DUPLICATE_VALUES || arrayCount < 0) {
				FATAL(("_InsertDuplicate: Invalid array size in duplicate %"
					B_PRIdOFF " == %" B_PRId32 ", inode %" B_PRIdOFF "!\n",
					duplicateOffset, arrayCount, fStream->ID()));
				return B_BAD_DATA;
			}
		} while (arrayCount >= NUM_DUPLICATE_VALUES
				&& (oldValue = duplicate->RightLink()) != BPLUSTREE_NULL);

		bplustree_node* writableDuplicate
			= cachedDuplicate.MakeWritable(transaction);
		if (writableDuplicate == NULL)
			return B_IO_ERROR;

		if (arrayCount < NUM_DUPLICATE_VALUES) {
			array = writableDuplicate->DuplicateArray();
			array->Insert(value);
		} else {
			// no space left - add a new duplicate node

			bplustree_node* newDuplicate;
			status = cachedDuplicate.Allocate(transaction, &newDuplicate,
				&offset);
			if (status != B_OK)
				RETURN_ERROR(status);

			// link the two nodes together
			writableDuplicate->right_link = HOST_ENDIAN_TO_BFS_INT64(offset);
			newDuplicate->left_link = HOST_ENDIAN_TO_BFS_INT64(duplicateOffset);

			array = newDuplicate->DuplicateArray();
			array->count = 0;
			array->Insert(value);
		}
		return B_OK;
	}

	// Search for a free duplicate fragment or create a new one
	// to insert the duplicate value into

	uint32 fragmentIndex = 0;
	bplustree_node* fragment;
	if (_FindFreeDuplicateFragment(transaction, node, cachedDuplicate,
			&offset, &fragment, &fragmentIndex) != B_OK) {
		// allocate a new duplicate fragment node
		status = cachedDuplicate.Allocate(transaction, &fragment, &offset);
		if (status != B_OK)
			RETURN_ERROR(status);

		memset(fragment, 0, fNodeSize);
	}

	duplicate_array* array = fragment->FragmentAt(fragmentIndex);
	array->Insert(oldValue);
	array->Insert(value);

	if (cached.MakeWritable(transaction) == NULL)
		return B_IO_ERROR;

	values[index] = HOST_ENDIAN_TO_BFS_INT64(bplustree_node::MakeLink(
		BPLUSTREE_DUPLICATE_FRAGMENT, offset, fragmentIndex));

	return B_OK;
}


void
BPlusTree::_InsertKey(bplustree_node* node, uint16 index, uint8* key,
	uint16 keyLength, off_t value)
{
	// should never happen, but who knows?
	if (index > node->NumKeys())
		return;

	Unaligned<off_t>* values = node->Values();
	Unaligned<uint16>* keyLengths = node->KeyLengths();
	uint8* keys = node->Keys();

	node->all_key_count = HOST_ENDIAN_TO_BFS_INT16(node->NumKeys() + 1);
	node->all_key_length = HOST_ENDIAN_TO_BFS_INT16(node->AllKeyLength()
		+ keyLength);

	Unaligned<off_t>* newValues = node->Values();
	Unaligned<uint16>* newKeyLengths = node->KeyLengths();

	// move values and copy new value into them
	memmove(newValues + index + 1, values + index,
		sizeof(off_t) * (node->NumKeys() - 1 - index));
	memmove(newValues, values, sizeof(off_t) * index);

	newValues[index] = HOST_ENDIAN_TO_BFS_INT64(value);

	// move and update key length index
	for (uint16 i = node->NumKeys(); i-- > index + 1;) {
		newKeyLengths[i] = HOST_ENDIAN_TO_BFS_INT16(
			BFS_ENDIAN_TO_HOST_INT16(keyLengths[i - 1]) + keyLength);
	}
	memmove(newKeyLengths, keyLengths, sizeof(uint16) * index);

	int32 keyStart;
	newKeyLengths[index] = HOST_ENDIAN_TO_BFS_INT16(keyLength
		+ (keyStart = index > 0
			? BFS_ENDIAN_TO_HOST_INT16(newKeyLengths[index - 1]) : 0));

	// move keys and copy new key into them
	uint16 length = BFS_ENDIAN_TO_HOST_INT16(newKeyLengths[index]);
	int32 size = node->AllKeyLength() - length;
	if (size > 0)
		memmove(keys + length, keys + length - keyLength, size);

	memcpy(keys + keyStart, key, keyLength);
}


/*!	Splits the \a node into two halves - the other half will be put into
	\a other. It also takes care to create a new overflow link if the node
	to split is an index node.
*/
status_t
BPlusTree::_SplitNode(bplustree_node* node, off_t nodeOffset,
	bplustree_node* other, off_t otherOffset, uint16* _keyIndex, uint8* key,
	uint16* _keyLength, off_t* _value)
{
	if (*_keyIndex > node->NumKeys() + 1)
		return B_BAD_VALUE;

	Unaligned<uint16>* inKeyLengths = node->KeyLengths();
	Unaligned<off_t>* inKeyValues = node->Values();
	uint8* inKeys = node->Keys();
	uint8* outKeys = other->Keys();
	int32 keyIndex = *_keyIndex;	// can become less than zero!

	if (keyIndex > node->NumKeys()) {
		FATAL(("key index out of bounds: %d, num keys: %u, inode %" B_PRIdOFF
			"\n", (int)keyIndex, node->NumKeys(), fStream->ID()));
		return B_BAD_VALUE;
	}

	// How many keys will fit in one (half) page?
	// The following loop will find the answer to this question and
	// change the key lengths indices for their new home

	// "bytes" is the number of bytes written for the new key,
	// "bytesBefore" are the bytes before that key
	// "bytesAfter" are the bytes after the new key, if any
	int32 bytes = 0, bytesBefore = 0, bytesAfter = 0;

	size_t size = fNodeSize >> 1;
	int32 out, in;
	size_t keyLengths = 0;
	for (in = out = 0; in < node->NumKeys() + 1;) {
		keyLengths = BFS_ENDIAN_TO_HOST_INT16(inKeyLengths[in]);

		if (in == keyIndex && !bytes) {
			bytes = *_keyLength;
			bytesBefore = in > 0
				? BFS_ENDIAN_TO_HOST_INT16(inKeyLengths[in - 1]) : 0;
		} else {
			if (keyIndex < out)
				bytesAfter = keyLengths - bytesBefore;

			in++;
		}
		out++;

		if (key_align(sizeof(bplustree_node) + bytes + keyLengths)
				+ out * (sizeof(uint16) + sizeof(off_t)) >= size) {
			// we have found the number of keys in the new node!
			break;
		}
	}

	// if the new key was not inserted, set the length of the keys
	// that can be copied directly

	if (keyIndex >= out && in > 0)
		bytesBefore = BFS_ENDIAN_TO_HOST_INT16(inKeyLengths[in - 1]);
	else if (keyIndex + 1 < out)
		bytesAfter = keyLengths - bytesBefore;

	if (bytesBefore < 0 || bytesAfter < 0)
		return B_BAD_DATA;

	other->left_link = node->left_link;
	other->right_link = HOST_ENDIAN_TO_BFS_INT64(nodeOffset);
	other->all_key_length = HOST_ENDIAN_TO_BFS_INT16(bytes + bytesBefore
		+ bytesAfter);
	other->all_key_count = HOST_ENDIAN_TO_BFS_INT16(out);

	Unaligned<uint16>* outKeyLengths = other->KeyLengths();
	Unaligned<off_t>* outKeyValues = other->Values();
	int32 keys = out > keyIndex ? keyIndex : out;

	if (bytesBefore) {
		// copy the keys
		memcpy(outKeys, inKeys, bytesBefore);
		memcpy(outKeyLengths, inKeyLengths, keys * sizeof(uint16));
		memcpy(outKeyValues, inKeyValues, keys * sizeof(off_t));
	}
	if (bytes) {
		// copy the newly inserted key
		memcpy(outKeys + bytesBefore, key, bytes);
		outKeyLengths[keyIndex] = HOST_ENDIAN_TO_BFS_INT16(bytes + bytesBefore);
		outKeyValues[keyIndex] = HOST_ENDIAN_TO_BFS_INT64(*_value);

		if (bytesAfter) {
			// copy the keys after the new key
			memcpy(outKeys + bytesBefore + bytes, inKeys + bytesBefore,
				bytesAfter);
			keys = out - keyIndex - 1;
			for (int32 i = 0;i < keys;i++) {
				outKeyLengths[keyIndex + i + 1] = HOST_ENDIAN_TO_BFS_INT16(
					BFS_ENDIAN_TO_HOST_INT16(inKeyLengths[keyIndex + i])
						+ bytes);
			}
			memcpy(outKeyValues + keyIndex + 1, inKeyValues + keyIndex,
				keys * sizeof(off_t));
		}
	}

	// if the new key was already inserted, we shouldn't use it again
	if (in != out)
		keyIndex--;

	int32 total = bytesBefore + bytesAfter;

	// these variables are for the key that will be returned
	// to the parent node
	uint8* newKey = NULL;
	uint16 newLength = 0;
	bool newAllocated = false;

	// If we have split an index node, we have to drop the first key
	// of the next node (which can also be the new key to insert).
	// The dropped key is also the one which has to be inserted in
	// the parent node, so we will set the "newKey" already here.
	if (node->OverflowLink() != BPLUSTREE_NULL) {
		if (in == keyIndex) {
			newKey = key;
			newLength = *_keyLength;

			other->overflow_link = HOST_ENDIAN_TO_BFS_INT64(*_value);
			keyIndex--;
		} else {
			// If a key is dropped (is not the new key), we have to copy
			// it, because it would be lost if not.
			uint8* droppedKey = node->KeyAt(in, &newLength);
			if (droppedKey + newLength + sizeof(off_t) + sizeof(uint16)
					> (uint8*)node + fNodeSize
				|| newLength > BPLUSTREE_MAX_KEY_LENGTH) {
				fStream->GetVolume()->Panic();
				RETURN_ERROR(B_BAD_DATA);
			}
			newKey = (uint8*)malloc(newLength);
			if (newKey == NULL)
				return B_NO_MEMORY;

			newAllocated = true;
			memcpy(newKey, droppedKey, newLength);

			other->overflow_link = inKeyValues[in];
			total = BFS_ENDIAN_TO_HOST_INT16(inKeyLengths[in++]);
		}
	}

	// and now the same game for the other page and the rest of the keys
	// (but with memmove() instead of memcpy(), because they may overlap)

	bytesBefore = bytesAfter = bytes = 0;
	out = 0;
	int32 skip = in;
	while (in < node->NumKeys() + 1) {
		if (in == keyIndex && !bytes) {
			// it's enough to set bytesBefore once here, because we do
			// not need to know the exact length of all keys in this
			// loop
			bytesBefore = in > skip
				? BFS_ENDIAN_TO_HOST_INT16(inKeyLengths[in - 1]) : 0;
			bytes = *_keyLength;
			out++;
		} else {
			if (in < node->NumKeys()) {
				inKeyLengths[in] = HOST_ENDIAN_TO_BFS_INT16(
					BFS_ENDIAN_TO_HOST_INT16(inKeyLengths[in]) - total);

				if (bytes) {
					inKeyLengths[in] = HOST_ENDIAN_TO_BFS_INT16(
						BFS_ENDIAN_TO_HOST_INT16(inKeyLengths[in]) + bytes);

					bytesAfter = BFS_ENDIAN_TO_HOST_INT16(inKeyLengths[in])
						- bytesBefore - bytes;
				}
				out++;
			}
			in++;
		}
	}

	// adjust the byte counts (since we were a bit lazy in the loop)
	if (keyIndex < skip)
		bytesBefore = node->AllKeyLength() - total;

	if (bytesBefore < 0 || bytesAfter < 0) {
		if (newAllocated)
			free(newKey);
		return B_BAD_DATA;
	}

	node->left_link = HOST_ENDIAN_TO_BFS_INT64(otherOffset);
		// right link, and overflow link can stay the same
	node->all_key_length = HOST_ENDIAN_TO_BFS_INT16(bytes + bytesBefore
		+ bytesAfter);
	node->all_key_count = HOST_ENDIAN_TO_BFS_INT16(out);

	// array positions have changed
	outKeyLengths = node->KeyLengths();
	outKeyValues = node->Values();

	// move the keys in the old node: the order is important here,
	// because we don't want to overwrite any contents

	keys = keyIndex <= skip ? out : keyIndex - skip;
	keyIndex -= skip;
	in = out - keyIndex - 1;
		// Note: keyIndex and in will contain invalid values when the new key
		// went to the other node. But in this case bytes and bytesAfter are
		// 0 and subsequently we never use keyIndex and in.

	if (bytesBefore)
		memmove(inKeys, inKeys + total, bytesBefore);
	if (bytesAfter) {
		memmove(inKeys + bytesBefore + bytes, inKeys + total + bytesBefore,
			bytesAfter);
	}

	if (bytesBefore)
		memmove(outKeyLengths, inKeyLengths + skip, keys * sizeof(uint16));
	if (bytesAfter) {
		// if byteAfter is > 0, keyIndex is larger than skip
		memmove(outKeyLengths + keyIndex + 1, inKeyLengths + skip + keyIndex,
			in * sizeof(uint16));
	}

	if (bytesBefore)
		memmove(outKeyValues, inKeyValues + skip, keys * sizeof(off_t));
	if (bytesAfter) {
		memmove(outKeyValues + keyIndex + 1, inKeyValues + skip + keyIndex,
			in * sizeof(off_t));
	}

	if (bytes) {
		// finally, copy the newly inserted key (don't overwrite anything)
		memcpy(inKeys + bytesBefore, key, bytes);
		outKeyLengths[keyIndex] = HOST_ENDIAN_TO_BFS_INT16(bytes + bytesBefore);
		outKeyValues[keyIndex] = HOST_ENDIAN_TO_BFS_INT64(*_value);
	}

	// Prepare the key that will be inserted in the parent node which
	// is either the dropped key or the last of the other node.
	// If it's the dropped key, "newKey" was already set earlier.

	if (newKey == NULL)
		newKey = other->KeyAt(other->NumKeys() - 1, &newLength);

	memcpy(key, newKey, newLength);
	*_keyLength = newLength;
	*_value = otherOffset;

	if (newAllocated)
		free(newKey);

	return B_OK;
}


/*!	This inserts a key into the tree. The changes made to the tree will
	all be part of the \a transaction.
	You need to have the inode write locked.
*/
status_t
BPlusTree::Insert(Transaction& transaction, const uint8* key, uint16 keyLength,
	off_t value)
{
	if (keyLength < BPLUSTREE_MIN_KEY_LENGTH
		|| keyLength > BPLUSTREE_MAX_KEY_LENGTH)
		RETURN_ERROR(B_BAD_VALUE);
#ifdef DEBUG
	if (value < 0)
		panic("tried to insert invalid value %" B_PRId64 "!\n", value);
#endif

	ASSERT_WRITE_LOCKED_INODE(fStream);

	Stack<node_and_key> stack;
	if (_SeekDown(stack, key, keyLength) != B_OK)
		RETURN_ERROR(B_ERROR);

	uint8 keyBuffer[BPLUSTREE_MAX_KEY_LENGTH];
	memcpy(keyBuffer, key, keyLength);

	node_and_key nodeAndKey;
	const bplustree_node* node;

	CachedNode cached(this);
	while (stack.Pop(&nodeAndKey)
		&& (node = cached.SetTo(nodeAndKey.nodeOffset)) != NULL) {
#ifdef DEBUG
		NodeChecker checker(node, fNodeSize, "insert");
#endif
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// Every node this change may write is checked first: a wrong length
		// would make it move memory past the node. Nothing is written yet in
		// this node; the caller's transaction undoes what the levels below did.
		if (!r5_node_is_sound(node, fNodeSize)) {
			FATAL(("B+tree of inode %" B_PRIdINO ": node %" B_PRIdOFF " is "
				"damaged, not changed\n", fStream->ID(), nodeAndKey.nodeOffset));
			RETURN_ERROR(B_BAD_DATA);
		}
		// SPDX-SnippetEnd
		if (node->IsLeaf()) {
			// first round, check for duplicate entries
			status_t status = _FindKey(node, key, keyLength,
				&nodeAndKey.keyIndex);
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// A node whose keys run past it: stop here, never write into it or
			// follow one of its links.
			if (status != B_OK && status != B_ENTRY_NOT_FOUND)
				RETURN_ERROR(status);
			// SPDX-SnippetEnd

			// is this a duplicate entry?
			if (status == B_OK) {
				if (fAllowDuplicates) {
					status = _InsertDuplicate(transaction, cached, node,
						nodeAndKey.keyIndex, value);
					if (status != B_OK)
						RETURN_ERROR(status);
					return B_OK;
				}

				return B_NAME_IN_USE;
			}
		}

		bplustree_node* writableNode = cached.MakeWritable(transaction);
		if (writableNode == NULL)
			return B_IO_ERROR;

		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// A leaf that is split gives its parent a key. When the parent cannot
		// take it, the new leaf would hang loose in the tree.
		if (writableNode->IsLeaf()
			&& !r5_has_room(writableNode, keyLength, fNodeSize)) {
			status_t status = _PrepareParents(transaction, stack, writableNode,
				nodeAndKey.nodeOffset, true);
			if (status != B_OK)
				RETURN_ERROR(status);
		}
		// SPDX-SnippetEnd

		// is the node big enough to hold the pair?
		if (int32(key_align(sizeof(bplustree_node)
				+ writableNode->AllKeyLength() + keyLength)
				+ (writableNode->NumKeys() + 1) * (sizeof(uint16)
				+ sizeof(off_t))) < fNodeSize) {
			_InsertKey(writableNode, nodeAndKey.keyIndex,
				keyBuffer, keyLength, value);
			_UpdateIterators(nodeAndKey.nodeOffset, BPLUSTREE_NULL,
				nodeAndKey.keyIndex, 0, 1);

			return B_OK;
		} else {
			CachedNode cachedNewRoot(this);
			CachedNode cachedOther(this);

			// do we need to allocate a new root node? if so, then do
			// it now
			off_t newRoot = BPLUSTREE_NULL;
			if (nodeAndKey.nodeOffset == fHeader.RootNode()) {
				bplustree_node* root;
				status_t status = cachedNewRoot.Allocate(transaction, &root,
					&newRoot);
				if (status != B_OK) {
					// The tree is most likely corrupted!
					// But it's still sane at leaf level - we could set
					// a flag in the header that forces the tree to be
					// rebuild next time...
					// But since we will have journaling, that's not a big
					// problem anyway.
					RETURN_ERROR(status);
				}
			}

			// reserve space for the other node
			bplustree_node* other;
			off_t otherOffset;
			status_t status = cachedOther.Allocate(transaction, &other,
				&otherOffset);
			if (status != B_OK) {
				cachedNewRoot.Free(transaction, newRoot);
				RETURN_ERROR(status);
			}

			if (_SplitNode(writableNode, nodeAndKey.nodeOffset, other,
					otherOffset, &nodeAndKey.keyIndex, keyBuffer, &keyLength,
					&value) != B_OK) {
				// free root node & other node here
				cachedOther.Free(transaction, otherOffset);
				cachedNewRoot.Free(transaction, newRoot);

				RETURN_ERROR(B_ERROR);
			}
#ifdef DEBUG
			checker.Check("insert split");
			NodeChecker otherChecker(other, fNodeSize, "insert split other");
#endif

			_UpdateIterators(nodeAndKey.nodeOffset, otherOffset,
				nodeAndKey.keyIndex, writableNode->NumKeys(), 1);

			// update the right link of the node in the left of the new node
			if ((other = cachedOther.SetToWritable(transaction,
					other->LeftLink())) != NULL) {
				other->right_link = HOST_ENDIAN_TO_BFS_INT64(otherOffset);
			}

			// create a new root if necessary
			if (newRoot != BPLUSTREE_NULL) {
				bplustree_node* root = cachedNewRoot.Node();

				_InsertKey(root, 0, keyBuffer, keyLength,
					writableNode->LeftLink());
				root->overflow_link = HOST_ENDIAN_TO_BFS_INT64(
					nodeAndKey.nodeOffset);

				CachedNode cached(this);
				bplustree_header* header
					= cached.SetToWritableHeader(transaction);
				if (header == NULL)
					return B_IO_ERROR;

				// finally, update header to point to the new root
				header->root_node_pointer = HOST_ENDIAN_TO_BFS_INT64(newRoot);
				header->max_number_of_levels = HOST_ENDIAN_TO_BFS_INT32(
					header->MaxNumberOfLevels() + 1);

				return B_OK;
			}
		}
	}
	RETURN_ERROR(B_ERROR);
}


/*!	Removes the duplicate index/value pair from the tree.
	It's part of the private tree interface.
*/
status_t
BPlusTree::_RemoveDuplicate(Transaction& transaction,
	const bplustree_node* node, CachedNode& cached, uint16 index,
	off_t value)
{
	Unaligned<off_t>* values = node->Values();
	off_t oldValue = BFS_ENDIAN_TO_HOST_INT64(values[index]);

	CachedNode cachedDuplicate(this);
	off_t duplicateOffset = bplustree_node::FragmentOffset(oldValue);
	bplustree_node* duplicate = cachedDuplicate.SetToWritable(transaction,
		duplicateOffset, false);
	if (duplicate == NULL)
		return B_IO_ERROR;

	// if it's a duplicate fragment, remove the entry from there
	if (bplustree_node::LinkType(oldValue) == BPLUSTREE_DUPLICATE_FRAGMENT) {
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		if (r5_duplicate_count(duplicate, oldValue, fNodeSize) < 0) {
			FATAL(("_RemoveDuplicate: invalid fragment link %" B_PRIdOFF
				", inode %" B_PRIdINO "\n", oldValue, fStream->ID()));
			return B_BAD_DATA;
		}
		// SPDX-SnippetEnd
		duplicate_array* array = duplicate->FragmentAt(
			bplustree_node::FragmentIndex(oldValue));
		int32 arrayCount = array->Count();

		if (arrayCount > NUM_FRAGMENT_VALUES || arrayCount <= 1) {
			FATAL(("_RemoveDuplicate: Invalid array[%d] size in fragment %"
				B_PRIdOFF " == %" B_PRId32 ", inode %" B_PRIdOFF "!\n",
				(int)bplustree_node::FragmentIndex(oldValue), duplicateOffset,
				arrayCount, fStream->ID()));
			return B_BAD_DATA;
		}
		if (!array->Remove(value)) {
			FATAL(("Oh no, value %" B_PRIdOFF " not found in fragments of node "
				"%" B_PRIdOFF "..., inode %" B_PRIdOFF "\n", value,
				duplicateOffset, fStream->ID()));
			return B_ENTRY_NOT_FOUND;
		}

		// remove the array from the fragment node if it is empty
		if (--arrayCount == 1) {
			// set the link to the remaining value
			if (cached.MakeWritable(transaction) == NULL)
				return B_IO_ERROR;

			values[index] = array->values[0];

			// Remove the whole fragment node, if this was the only array,
			// otherwise free just the array
			if (duplicate->FragmentsUsed(fNodeSize) == 1) {
				status_t status = cachedDuplicate.Free(transaction,
					duplicateOffset);
				if (status != B_OK)
					return status;
			} else
				array->count = 0;
		}
		return B_OK;
	}

	// Remove value from a duplicate node!

	duplicate_array* array = NULL;
	int32 arrayCount = 0;

	if (duplicate->LeftLink() != BPLUSTREE_NULL) {
		FATAL(("invalid duplicate node: first left link points to %" B_PRIdOFF
			", inode %" B_PRIdOFF "!\n", duplicate->LeftLink(), fStream->ID()));
		return B_BAD_DATA;
	}

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// A chain that runs in a circle would keep this loop going.
	off_t r5Steps = 0;
	const off_t r5MaxSteps = fHeader.MaximumSize() / fNodeSize;
	// SPDX-SnippetEnd

	// Search the duplicate nodes until the entry could be found (and removed)
	while (duplicate != NULL) {
		array = duplicate->DuplicateArray();
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// The count is 64 bits on disk; Count() cuts it to 32.
		arrayCount = r5_duplicate_count(duplicate, bplustree_node::MakeLink(
			BPLUSTREE_DUPLICATE_NODE, duplicateOffset), fNodeSize);
		if (++r5Steps > r5MaxSteps)
			arrayCount = -1;
		// SPDX-SnippetEnd

		if (arrayCount > NUM_DUPLICATE_VALUES || arrayCount < 0) {
			FATAL(("_RemoveDuplicate: Invalid array size in duplicate %"
				B_PRIdOFF " == %" B_PRId32 ", inode %" B_PRIdOFF "!\n",
				duplicateOffset, arrayCount, fStream->ID()));
			return B_BAD_DATA;
		}

		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// Removing the last value frees this node and reads the counts of
		// its neighbours. Check them before anything changes: callers that
		// ignore an index error (Inode::RemoveAttribute()) would otherwise
		// commit a chain that is half changed.
		// A neighbour must hold at least one value (an empty one would put
		// a link to nothing into the leaf) and link back to this node.
		if (arrayCount == 1 && array->ValueAt(0) == value) {
			const off_t r5Links[2] = { duplicate->LeftLink(),
				duplicate->RightLink() };
			for (int32 i = 0; i < 2; i++) {
				if (r5Links[i] == BPLUSTREE_NULL)
					continue;
				CachedNode r5Cached(this);
				const bplustree_node* r5Node = r5Links[i] == duplicateOffset
						|| r5Links[i] == r5Links[1 - i]
					? NULL : r5Cached.SetTo(r5Links[i], false);
				if (r5Node == NULL || r5_duplicate_count(r5Node,
						bplustree_node::MakeLink(BPLUSTREE_DUPLICATE_NODE,
							r5Links[i]), fNodeSize) < 1
					|| (i == 0 ? r5Node->RightLink() : r5Node->LeftLink())
						!= duplicateOffset) {
					FATAL(("_RemoveDuplicate: bad duplicate neighbour %"
						B_PRIdOFF " of %" B_PRIdOFF ", inode %" B_PRIdINO
						"\n", r5Links[i], duplicateOffset, fStream->ID()));
					return B_BAD_DATA;
				}
			}
		}
		// SPDX-SnippetEnd

		if (array->Remove(value)) {
			arrayCount--;
			break;
		}

		if ((duplicateOffset = duplicate->RightLink()) == BPLUSTREE_NULL)
			RETURN_ERROR(B_ENTRY_NOT_FOUND);

		cachedDuplicate.UnsetUnchanged(transaction);
		duplicate = cachedDuplicate.SetToWritable(transaction, duplicateOffset,
			false);
	}
	if (duplicate == NULL)
		RETURN_ERROR(B_IO_ERROR);

	// The entry got removed from the duplicate node, but we might want to free
	// it now in case it's empty

	while (true) {
		off_t left = duplicate->LeftLink();
		off_t right = duplicate->RightLink();
		bool isLast = left == BPLUSTREE_NULL && right == BPLUSTREE_NULL;

		if ((isLast && arrayCount == 1) || arrayCount == 0) {
			// Free empty duplicate page, link their siblings together, and
			// update the duplicate link if needed (ie. when we either remove
			// the last duplicate node or have a new first one)

			if (left == BPLUSTREE_NULL) {
				// the duplicate link points to us
				if (cached.MakeWritable(transaction) == NULL)
					return B_IO_ERROR;

				if (arrayCount == 1) {
					// This is the last node, and there is only one value left;
					// replace the duplicate link with that value, it's no
					// duplicate anymore
					values[index] = array->values[0];
				} else {
					// Move the duplicate link to the next node
					values[index] = HOST_ENDIAN_TO_BFS_INT64(
						bplustree_node::MakeLink(
							BPLUSTREE_DUPLICATE_NODE, right));
				}
			}

			status_t status = cachedDuplicate.Free(transaction,
				duplicateOffset);
			if (status != B_OK)
				return status;

			if (left != BPLUSTREE_NULL
				&& (duplicate = cachedDuplicate.SetToWritable(transaction, left,
						false)) != NULL) {
				// SPDX-SnippetBegin
				// SPDX-License-Identifier: MIT
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// The count is 64 bits on disk; Count() cuts it to 32.
				arrayCount = r5_duplicate_count(duplicate,
					bplustree_node::MakeLink(BPLUSTREE_DUPLICATE_NODE, left),
					fNodeSize);
				if (arrayCount < 0)
					RETURN_ERROR(B_BAD_DATA);
				// SPDX-SnippetEnd
				duplicate->right_link = HOST_ENDIAN_TO_BFS_INT64(right);

				// If the next node is the last node, we need to free that node
				// and convert the duplicate entry back into a normal entry
				array = duplicate->DuplicateArray();
				if (right == BPLUSTREE_NULL
					&& duplicate->LeftLink() == BPLUSTREE_NULL
					&& arrayCount <= NUM_FRAGMENT_VALUES) {
					duplicateOffset = left;
					continue;
				}
			}
			if (right != BPLUSTREE_NULL
				&& (duplicate = cachedDuplicate.SetToWritable(transaction,
						right, false)) != NULL) {
				// SPDX-SnippetBegin
				// SPDX-License-Identifier: MIT
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				arrayCount = r5_duplicate_count(duplicate,
					bplustree_node::MakeLink(BPLUSTREE_DUPLICATE_NODE, right),
					fNodeSize);
				if (arrayCount < 0)
					RETURN_ERROR(B_BAD_DATA);
				// SPDX-SnippetEnd
				duplicate->left_link = HOST_ENDIAN_TO_BFS_INT64(left);

				// Again, we may need to turn the duplicate entry back into a
				// normal entry
				array = duplicate->DuplicateArray();
				if (left == BPLUSTREE_NULL
					&& duplicate->RightLink() == BPLUSTREE_NULL
					&& arrayCount <= NUM_FRAGMENT_VALUES) {
					duplicateOffset = right;
					continue;
				}
			}
			return B_OK;
		}
		if (isLast && arrayCount <= NUM_FRAGMENT_VALUES) {
			// If the number of entries fits in a duplicate fragment, then
			// either find a free fragment node, or convert this node to a
			// fragment node.
			CachedNode cachedOther(this);

			bplustree_node* fragment = NULL;
			uint32 fragmentIndex = 0;
			off_t offset;
			if (_FindFreeDuplicateFragment(transaction, node, cachedOther,
					&offset, &fragment, &fragmentIndex) == B_OK) {
				// move to other node
				duplicate_array* target = fragment->FragmentAt(fragmentIndex);
				memcpy(target, array,
					(NUM_FRAGMENT_VALUES + 1) * sizeof(off_t));

				cachedDuplicate.Free(transaction, duplicateOffset);
				duplicateOffset = offset;
			} else {
				// convert node
				memmove(duplicate, array,
					(NUM_FRAGMENT_VALUES + 1) * sizeof(off_t));
				memset((off_t*)duplicate + NUM_FRAGMENT_VALUES + 1, 0,
					fNodeSize - (NUM_FRAGMENT_VALUES + 1) * sizeof(off_t));
			}

			if (cached.MakeWritable(transaction) == NULL)
				return B_IO_ERROR;

			values[index] = HOST_ENDIAN_TO_BFS_INT64(bplustree_node::MakeLink(
				BPLUSTREE_DUPLICATE_FRAGMENT, duplicateOffset, fragmentIndex));
		}
		return B_OK;
	}
}


/*!	Removes the key with the given index from the specified node.
	Since it has to get the key from the node anyway (to obtain it's
	pointer), it's not needed to pass the key & its length, although
	the calling method (BPlusTree::Remove()) have this data.
*/
void
BPlusTree::_RemoveKey(bplustree_node* node, uint16 index)
{
	// should never happen, but who knows?
	if (index > node->NumKeys() && node->NumKeys() > 0) {
		FATAL(("Asked me to remove key outer limits: %u, inode %" B_PRIdOFF
			"\n", index, fStream->ID()));
		return;
	}
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// Only an inner node has a value at NumKeys() (its overflow link). In a
	// leaf, or an empty node, that index would read the key lengths as a key.
	if (index >= node->NumKeys() && (node->IsLeaf() || node->NumKeys() == 0)) {
		FATAL(("Asked to remove key %u of %u in a leaf, inode %" B_PRIdINO
			"\n", index, node->NumKeys(), fStream->ID()));
		return;
	}
	// SPDX-SnippetEnd

	Unaligned<off_t>* values = node->Values();

	// if we would have to drop the overflow link, drop
	// the last key instead and update the overflow link
	// to the value of that one
	if (!node->IsLeaf() && index == node->NumKeys())
		node->overflow_link = values[--index];

	uint16 length = 0;
	uint8* key = node->KeyAt(index, &length);
	if (key + length + sizeof(off_t) + sizeof(uint16) > (uint8*)node + fNodeSize
		|| length > BPLUSTREE_MAX_KEY_LENGTH) {
		FATAL(("Key length to long: %s, %u inode %" B_PRIdOFF "\n", key, length,
			fStream->ID()));
		fStream->GetVolume()->Panic();
		return;
	}

	Unaligned<uint16>* keyLengths = node->KeyLengths();
	uint8* keys = node->Keys();

	node->all_key_count = HOST_ENDIAN_TO_BFS_INT16(node->NumKeys() - 1);
	node->all_key_length = HOST_ENDIAN_TO_BFS_INT64(
		node->AllKeyLength() - length);

	Unaligned<off_t>* newValues = node->Values();
	Unaligned<uint16>* newKeyLengths = node->KeyLengths();

	// move key data
	memmove(key, key + length, node->AllKeyLength() - (key - keys));

	// move and update key lengths
	if (index > 0 && newKeyLengths != keyLengths)
		memmove(newKeyLengths, keyLengths, index * sizeof(uint16));
	for (uint16 i = index; i < node->NumKeys(); i++) {
		newKeyLengths[i] = HOST_ENDIAN_TO_BFS_INT16(
			BFS_ENDIAN_TO_HOST_INT16(keyLengths[i + 1]) - length);
	}

	// move values
	if (index > 0)
		memmove(newValues, values, index * sizeof(off_t));
	if (node->NumKeys() > index) {
		memmove(newValues + index, values + index + 1,
			(node->NumKeys() - index) * sizeof(off_t));
	}
}


/*!	Removes the specified key from the tree. The "value" parameter is only used
	for trees which allow duplicates, so you may safely ignore it.
	It's not an optional parameter, so at least you have to think about it.
	You need to have the inode write locked.
*/
status_t
BPlusTree::Remove(Transaction& transaction, const uint8* key, uint16 keyLength,
	off_t value)
{
	if (keyLength < BPLUSTREE_MIN_KEY_LENGTH
		|| keyLength > BPLUSTREE_MAX_KEY_LENGTH)
		RETURN_ERROR(B_BAD_VALUE);

	ASSERT_WRITE_LOCKED_INODE(fStream);

	Stack<node_and_key> stack;
	if (_SeekDown(stack, key, keyLength) != B_OK)
		RETURN_ERROR(B_ERROR);

	node_and_key nodeAndKey;
	const bplustree_node* node;

	CachedNode cached(this);
	while (stack.Pop(&nodeAndKey)
		&& (node = cached.SetTo(nodeAndKey.nodeOffset)) != NULL) {
#ifdef DEBUG
		NodeChecker checker(node, fNodeSize, "remove");
#endif
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// Every node this change may write is checked first: a wrong length
		// would make it move memory past the node. Nothing is written yet in
		// this node; the caller's transaction undoes what the levels below did.
		if (!r5_node_is_sound(node, fNodeSize)) {
			FATAL(("B+tree of inode %" B_PRIdINO ": node %" B_PRIdOFF " is "
				"damaged, not changed\n", fStream->ID(), nodeAndKey.nodeOffset));
			RETURN_ERROR(B_BAD_DATA);
		}
		// SPDX-SnippetEnd
		if (node->IsLeaf()) {
			// first round, check for duplicate entries
			status_t status = _FindKey(node, key, keyLength,
				&nodeAndKey.keyIndex);
			if (status != B_OK)
				RETURN_ERROR(status);

			// Is this a duplicate entry?
			if (bplustree_node::IsDuplicate(BFS_ENDIAN_TO_HOST_INT64(
					node->Values()[nodeAndKey.keyIndex]))) {
				if (fAllowDuplicates) {
					return _RemoveDuplicate(transaction, node, cached,
						nodeAndKey.keyIndex, value);
				}

				FATAL(("dupliate node found where no duplicates are "
					"allowed, inode %" B_PRIdOFF "!\n", fStream->ID()));
				RETURN_ERROR(B_ERROR);
			} else {
				if (node->Values()[nodeAndKey.keyIndex] != value)
					return B_ENTRY_NOT_FOUND;

				// SPDX-SnippetBegin
				// SPDX-License-Identifier: MIT
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// A leaf that loses its last key is freed, and its parent
				// loses a key as well. When the parent cannot, it would go
				// on pointing at a freed leaf.
				if (node->NumKeys() == 1
					&& nodeAndKey.nodeOffset != fHeader.RootNode()) {
					status = _PrepareParents(transaction, stack, node,
						nodeAndKey.nodeOffset, false);
					if (status != B_OK)
						RETURN_ERROR(status);
				}
				// SPDX-SnippetEnd

				// If we will remove the last key, the iterator will be set
				// to the next node after the current - if there aren't any
				// more nodes, we need a way to prevent the TreeIterators to
				// touch the old node again, we use BPLUSTREE_FREE for this
				off_t next = node->RightLink() == BPLUSTREE_NULL
					? BPLUSTREE_FREE : node->RightLink();
				_UpdateIterators(nodeAndKey.nodeOffset, node->NumKeys() == 1
					? next : BPLUSTREE_NULL, nodeAndKey.keyIndex, 0 , -1);
			}
		}

		bplustree_node* writableNode = cached.MakeWritable(transaction);
		if (writableNode == NULL)
			return B_IO_ERROR;

		// if it's an empty root node, we have to convert it
		// to a leaf node by dropping the overflow link, or,
		// if it's already a leaf node, just empty it
		if (nodeAndKey.nodeOffset == fHeader.RootNode()
			&& (node->NumKeys() == 0
				|| (node->NumKeys() == 1 && node->IsLeaf()))) {
			writableNode->overflow_link
				= HOST_ENDIAN_TO_BFS_INT64((uint64)BPLUSTREE_NULL);
			writableNode->all_key_count = 0;
			writableNode->all_key_length = 0;

			// if we've made a leaf node out of the root node, we need
			// to reset the maximum number of levels in the header
			if (fHeader.MaxNumberOfLevels() != 1) {
				CachedNode cached(this);
				bplustree_header* header
					= cached.SetToWritableHeader(transaction);
				if (header == NULL)
					return B_IO_ERROR;

				header->max_number_of_levels = HOST_ENDIAN_TO_BFS_INT32(1);
			}
			return B_OK;
		}

		// if there is only one key left, we don't have to remove
		// it, we can just dump the node (index nodes still have
		// the overflow link, so we have to drop the last key)
		if (writableNode->NumKeys() > 1
			|| (!writableNode->IsLeaf() && writableNode->NumKeys() == 1)) {
			_RemoveKey(writableNode, nodeAndKey.keyIndex);
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// A leaf that is now less than a quarter full is merged into its
			// neighbour under the same parent when both fit in half a node.
			// The parent then loses the key of the merged leaf, the same
			// step as for a leaf that became empty below.
			// The merge is optional: when it cannot be done, the key is still
			// removed.
			node_and_key parent;
			if (writableNode->IsLeaf() && stack.Pop(&parent)) {
				bool merged = false;
				status_t status = _MergeLeaf(transaction, writableNode,
					nodeAndKey.nodeOffset, parent, &merged);
				if (status != B_OK)
					return status;
			}
			// SPDX-SnippetEnd
			return B_OK;
		}

		// when we are here, we can just free the node, but
		// we have to update the right/left link of the
		// siblings first
		CachedNode otherCached(this);
		bplustree_node* other = otherCached.SetToWritable(transaction,
			writableNode->LeftLink());
		if (other != NULL)
			other->right_link = writableNode->right_link;

		if ((other = otherCached.SetToWritable(transaction, node->RightLink()))
				!= NULL) {
			other->left_link = writableNode->left_link;
		}

		cached.Free(transaction, nodeAndKey.nodeOffset);
	}
	RETURN_ERROR(B_ERROR);
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	Merges two neighbouring leaves under \a parent into one when the leaf
	at \a leafOffset has become small. The pair is that leaf and the child
	after it, or else the child before it, so the leaf itself may be either
	node of the pair. The left leaf of the pair goes into the right one
	(the right one stays, and the left one is freed), so that the parent's key for the left leaf can be removed
	the same way as for a leaf that became empty: when it was, \a parent's
	keyIndex is the key that was removed, and \a _merged is true.
	Nothing is changed when the pair does not fit in half a node, so that the
	next insertion does not split it again at once.
	Every block the merge and the parent's update write is made writable
	first, before anything changes: a failure leaves the tree as it was. A
	block that is already writable in this transaction is given again
	without a new allocation or read (block_cache's
	get_writable_cached_block()), so after the first change no step can
	fail. The parent's key is removed here too, through the block already
	held, not after reading the parent again. Iterators are moved last.
	A merge that cannot be done (a block cannot be had) is no error: the
	tree stays as it is, and B_OK is returned with \a _merged false.
*/
status_t
BPlusTree::_MergeLeaf(Transaction& transaction, bplustree_node* leaf,
	off_t leafOffset, node_and_key& parent, bool* _merged)
{
	*_merged = false;

	if (leaf->Used() >= (int32)fNodeSize / 4)
		return B_OK;

	CachedNode cachedParent(this);
	const bplustree_node* parentNode = cachedParent.SetTo(parent.nodeOffset);
	if (parentNode == NULL || parentNode->IsLeaf()
		|| !r5_node_is_sound(parentNode, fNodeSize))
		return B_OK;

	// The child at index i covers the keys up to key i; the overflow link is
	// the child at NumKeys().
	const uint16 count = parentNode->NumKeys();
	const uint16 childIndex = parent.keyIndex;
	if (count == 0 || childIndex > count)
		return B_OK;

	// The leaf is paired with the child after it first, then with the one
	// before it. When files go away in key order, the next leaf is still
	// full while this one runs empty, and only the one before it has run
	// empty too: trying one side only would leave every leaf small.
	Unaligned<off_t>* values = parentNode->Values();
	CachedNode cachedLeft(this);
	CachedNode cachedRight(this);
	const bplustree_node* left = NULL;
	const bplustree_node* right = NULL;
	uint16 leftIndex = 0;
	off_t leftOffset = BPLUSTREE_NULL;
	off_t rightOffset = BPLUSTREE_NULL;
	bool paired = false;
	for (int32 side = 0; side < 2 && !paired; side++) {
		if (side == 0) {
			if (childIndex >= count)
				continue;
			leftIndex = childIndex;
		} else {
			if (childIndex == 0)
				continue;
			leftIndex = childIndex - 1;
		}
		leftOffset = BFS_ENDIAN_TO_HOST_INT64(values[leftIndex]);
		rightOffset = leftIndex + 1 < count
			? BFS_ENDIAN_TO_HOST_INT64(values[leftIndex + 1])
			: parentNode->OverflowLink();
		if (leftOffset != leafOffset && rightOffset != leafOffset)
			continue;
		// Two different leaves, neither of them the parent: a broken tree
		// can name one node twice, and freeing it would leave a link to it
		// behind.
		if (leftOffset == rightOffset || leftOffset == parent.nodeOffset
			|| rightOffset == parent.nodeOffset)
			continue;

		left = cachedLeft.SetTo(leftOffset);
		right = cachedRight.SetTo(rightOffset);
		if (left == NULL || right == NULL || !left->IsLeaf()
			|| !right->IsLeaf()
			|| !r5_node_is_sound(left, fNodeSize)
			|| !r5_node_is_sound(right, fNodeSize)
			|| !r5_keys_end_at_length(left) || !r5_keys_end_at_length(right)
			|| left->RightLink() != rightOffset
			|| right->LeftLink() != leftOffset) {
			continue;
		}

		const int32 used = key_align(sizeof(bplustree_node)
				+ left->AllKeyLength() + right->AllKeyLength())
			+ (left->NumKeys() + right->NumKeys())
				* (sizeof(uint16) + sizeof(off_t));
		paired = used <= (int32)fNodeSize / 2;
	}
	if (!paired)
		return B_OK;

	// A duplicate link stays valid when it moves: it points to its own
	// node, not into the leaf.
	const uint16 leftKeys = left->NumKeys();
	const uint16 rightKeys = right->NumKeys();
	const uint16 leftLength = left->AllKeyLength();
	const uint16 rightLength = right->AllKeyLength();

	uint8* buffer = (uint8*)malloc(fNodeSize);
	if (buffer == NULL)
		return B_OK;
	MemoryDeleter bufferDeleter(buffer);
	memset(buffer, 0, fNodeSize);

	bplustree_node* merged = (bplustree_node*)buffer;
	merged->left_link = left->left_link;
	merged->right_link = right->right_link;
	merged->overflow_link = HOST_ENDIAN_TO_BFS_INT64((uint64)BPLUSTREE_NULL);
	merged->all_key_count = HOST_ENDIAN_TO_BFS_INT16(leftKeys + rightKeys);
	merged->all_key_length = HOST_ENDIAN_TO_BFS_INT16(leftLength
		+ rightLength);

	memcpy(merged->Keys(), left->Keys(), leftLength);
	memcpy(merged->Keys() + leftLength, right->Keys(), rightLength);

	Unaligned<uint16>* lengths = merged->KeyLengths();
	Unaligned<uint16>* leftLengths = left->KeyLengths();
	Unaligned<uint16>* rightLengths = right->KeyLengths();
	for (uint16 i = 0; i < leftKeys; i++)
		lengths[i] = leftLengths[i];
	for (uint16 i = 0; i < rightKeys; i++) {
		lengths[leftKeys + i] = HOST_ENDIAN_TO_BFS_INT16(
			BFS_ENDIAN_TO_HOST_INT16(rightLengths[i]) + leftLength);
	}

	Unaligned<off_t>* mergedValues = merged->Values();
	Unaligned<off_t>* leftValues = left->Values();
	Unaligned<off_t>* rightValues = right->Values();
	for (uint16 i = 0; i < leftKeys; i++)
		mergedValues[i] = leftValues[i];
	for (uint16 i = 0; i < rightKeys; i++)
		mergedValues[leftKeys + i] = rightValues[i];

	const off_t beforeLeft = left->LeftLink();
	if (beforeLeft == leftOffset || beforeLeft == rightOffset
		|| beforeLeft == parent.nodeOffset)
		return B_OK;

	// Get every block that changes, and change nothing yet. A block that
	// cannot be had leaves the tree as it is.
	bplustree_node* writableParent = cachedParent.MakeWritable(transaction);
	if (writableParent == NULL)
		return B_OK;

	CachedNode cachedHeader(this);
	if (cachedHeader.SetToWritableHeader(transaction) == NULL)
		return B_OK;

	bplustree_node* writableRight = cachedRight.MakeWritable(transaction);
	if (writableRight == NULL)
		return B_OK;

	CachedNode cachedBefore(this);
	bplustree_node* before = NULL;
	if (beforeLeft != BPLUSTREE_NULL) {
		before = cachedBefore.SetToWritable(transaction, beforeLeft);
		if (before == NULL || !before->IsLeaf()
			|| before->RightLink() != leftOffset)
			return B_OK;
	}

	if (cachedLeft.MakeWritable(transaction) == NULL)
		return B_OK;

	// From here on nothing can fail.
	memcpy(writableRight, buffer, fNodeSize);
	if (before != NULL)
		before->right_link = HOST_ENDIAN_TO_BFS_INT64(rightOffset);

	status_t status = cachedLeft.Free(transaction, leftOffset);
	if (status != B_OK)
		return status;

	// The parent loses the key of the left leaf; the right leaf, which now
	// holds both, keeps its place. The parent keeps at least its overflow
	// link (it had a key, so it is an inner node with two children).
	_RemoveKey(writableParent, leftIndex);

	// Iterators in the right leaf move behind the keys of the left one;
	// iterators in the left leaf keep their index in the merged leaf.
	_MoveIterators(rightOffset, rightOffset, leftKeys);
	_MoveIterators(leftOffset, rightOffset, 0);

	parent.keyIndex = leftIndex;
	*_merged = true;
	return B_OK;
}


/*!	Makes the node a link points to writable. A link that leads nowhere is
	no error: Insert() and Remove() leave it alone.
*/
status_t
BPlusTree::_PrepareLink(Transaction& transaction, off_t offset)
{
	if (offset == BPLUSTREE_NULL)
		return B_OK;

	CachedNode cached(this);
	const bplustree_node* node;
	status_t status = cached.SetTo(offset, &node, true);
	if (status == B_IO_ERROR || status == B_NO_MEMORY)
		return status;
	if (status != B_OK)
		return B_OK;

	return cached.MakeWritable(transaction) != NULL ? B_OK : B_IO_ERROR;
}


/*!	Looks at every node that changes when \a leaf is split (\a split) or
	freed, before anything is written: its parents up to the first one that
	has room for another key, or that keeps a child after it lost a key, the
	neighbours of each node on the way, and the header. All of them are made
	writable, so the change does not stop halfway. The callers of an index
	ignore its errors and finish their transaction.
	\a stack holds the parents, as _SeekDown() left them; it is not changed.
	What can still fail later is Allocate() of a second node, when the disk
	is full.
*/
status_t
BPlusTree::_PrepareParents(Transaction& transaction,
	Stack<node_and_key>& stack, const bplustree_node* leaf, off_t leafOffset,
	bool split)
{
	CachedNode cached(this);
	const bplustree_node* node = leaf;
	off_t offset = leafOffset;
	int32 index = stack.CountItems();

	while (offset != fHeader.RootNode()) {
		status_t status = _PrepareLink(transaction, node->LeftLink());
		if (status == B_OK && !split)
			status = _PrepareLink(transaction, node->RightLink());
		if (status != B_OK)
			return status;

		if (--index < 0)
			return B_BAD_DATA;

		offset = stack.Array()[index].nodeOffset;
		status = cached.SetTo(offset, &node, true);
		if (status != B_OK)
			return status;

		if (node->IsLeaf() || !r5_node_is_sound(node, fNodeSize)) {
			FATAL(("B+tree of inode %" B_PRIdINO ": node %" B_PRIdOFF " is "
				"damaged, not changed\n", fStream->ID(), offset));
			return B_BAD_DATA;
		}
		if (cached.MakeWritable(transaction) == NULL)
			return B_IO_ERROR;

		if (split ? r5_has_room(node, BPLUSTREE_MAX_KEY_LENGTH, fNodeSize)
				: node->NumKeys() > 0) {
			break;
		}
	}

	CachedNode cachedHeader(this);
	return cachedHeader.SetToWritableHeader(transaction) != NULL
		? B_OK : B_IO_ERROR;
}


void
BPlusTree::_MoveIterators(off_t oldOffset, off_t newOffset, int32 keyShift)
{
	MutexLocker _(fIteratorLock);

	SinglyLinkedList<TreeIterator>::ConstIterator iterator
		= fIterators.GetIterator();
	while (iterator.HasNext())
		iterator.Next()->Moved(oldOffset, newOffset, keyShift);
}
// SPDX-SnippetEnd


/*!	Replaces the value for the key in the tree.
	Returns B_OK if the key could be found and its value replaced,
	B_ENTRY_NOT_FOUND if the key couldn't be found, and other errors
	to indicate that something went terribly wrong.
	Note that this doesn't work with duplicates - it will just
	return B_BAD_TYPE if you call this function on a tree where
	duplicates are allowed.
	You need to have the inode write locked.
*/
status_t
BPlusTree::Replace(Transaction& transaction, const uint8* key, uint16 keyLength,
	off_t value)
{
	if (keyLength < BPLUSTREE_MIN_KEY_LENGTH
		|| keyLength > BPLUSTREE_MAX_KEY_LENGTH
		|| key == NULL)
		RETURN_ERROR(B_BAD_VALUE);

	if (fAllowDuplicates)
		RETURN_ERROR(B_BAD_TYPE);

	ASSERT_WRITE_LOCKED_INODE(fStream);

	off_t nodeOffset = fHeader.RootNode();
	CachedNode cached(this);
	const bplustree_node* node;
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// A child link that points back up the tree would make this loop run
	// forever, with the inode locked and a transaction open.
	off_t depth = 0;
	// SPDX-SnippetEnd

	while ((node = cached.SetTo(nodeOffset)) != NULL) {
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		if (++depth > r5_depth_limit(fHeader, fNodeSize)) {
			FATAL(("B+tree of inode %" B_PRIdINO " links in a circle\n",
				fStream->ID()));
			RETURN_ERROR(B_BAD_DATA);
		}
		// SPDX-SnippetEnd

		uint16 keyIndex = 0;
		off_t nextOffset;
		status_t status = _FindKey(node, key, keyLength, &keyIndex,
			&nextOffset);
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// A node whose keys run past it: stop here, never write into it or
		// follow one of its links.
		if (status != B_OK && status != B_ENTRY_NOT_FOUND)
			RETURN_ERROR(status);
		// SPDX-SnippetEnd

		if (node->OverflowLink() == BPLUSTREE_NULL) {
			if (status == B_OK) {
				bplustree_node* writableNode = cached.MakeWritable(transaction);
				if (writableNode != NULL) {
					writableNode->Values()[keyIndex]
						= HOST_ENDIAN_TO_BFS_INT64(value);
				} else
					status = B_IO_ERROR;
			}

			return status;
		} else if (nextOffset == nodeOffset)
			RETURN_ERROR(B_ERROR);

		nodeOffset = nextOffset;
	}
	RETURN_ERROR(B_ERROR);
}
#endif // !_BOOT_MODE


/*!	Searches the key in the tree, and stores the offset found in _value,
	if successful.
	It's very similar to BPlusTree::SeekDown(), but doesn't fill a stack
	while it descends the tree.
	Returns B_OK when the key could be found, B_ENTRY_NOT_FOUND if not.
	It can also return other errors to indicate that something went wrong.
	Note that this doesn't work with duplicates - it will just return
	B_BAD_TYPE if you call this function on a tree where duplicates are
	allowed.
	You need to have the inode read or write locked.
*/
status_t
BPlusTree::Find(const uint8* key, uint16 keyLength, off_t* _value)
{
	if (key == NULL || keyLength < BPLUSTREE_MIN_KEY_LENGTH)
		RETURN_ERROR(B_BAD_VALUE);

	if (keyLength > BPLUSTREE_MAX_KEY_LENGTH)
		RETURN_ERROR(B_NAME_TOO_LONG);

	if (fAllowDuplicates)
		RETURN_ERROR(B_BAD_TYPE);

#if !_BOOT_MODE
	ASSERT_READ_LOCKED_INODE(fStream);
#endif

	off_t nodeOffset = fHeader.RootNode();
	CachedNode cached(this);
	const bplustree_node* node;

#ifdef DEBUG
	int32 levels = 0;
#endif

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// A child link that points back up the tree would make this loop run
	// forever.
	off_t depth = 0;
	// SPDX-SnippetEnd

	while ((node = cached.SetTo(nodeOffset)) != NULL) {
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		if (++depth > r5_depth_limit(fHeader, fNodeSize)) {
			FATAL(("B+tree of inode %" B_PRIdINO " links in a circle\n",
				fStream->ID()));
			RETURN_ERROR(B_BAD_DATA);
		}
		// SPDX-SnippetEnd

		uint16 keyIndex = 0;
		off_t nextOffset;
		status_t status = _FindKey(node, key, keyLength, &keyIndex,
			&nextOffset);
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// A node whose keys run past it: stop here, never write into it or
		// follow one of its links.
		if (status != B_OK && status != B_ENTRY_NOT_FOUND)
			RETURN_ERROR(status);
		// SPDX-SnippetEnd

#ifdef DEBUG
		levels++;
#endif
		if (node->OverflowLink() == BPLUSTREE_NULL) {
			if (status == B_OK && _value != NULL)
				*_value = BFS_ENDIAN_TO_HOST_INT64(node->Values()[keyIndex]);

#ifdef DEBUG
			if (levels != (int32)fHeader.MaxNumberOfLevels())
				DEBUGGER(("levels don't match"));
#endif
			return status;
		} else if (nextOffset == nodeOffset)
			RETURN_ERROR(B_ERROR);

		nodeOffset = nextOffset;
	}
	FATAL(("b+tree node at %" B_PRIdOFF " could not be loaded, inode %"
		B_PRIdOFF "\n", nodeOffset, fStream->ID()));
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// No memory, or a block that was not read: only B_ENTRY_NOT_FOUND says that
	// the key is not there. A link to outside the tree is damage.
	RETURN_ERROR(cached.Status() == B_BAD_VALUE ? B_BAD_DATA : cached.Status());
	// SPDX-SnippetEnd
}


#if !_BOOT_MODE
status_t
BPlusTree::_ValidateChildren(TreeCheck& check, uint32 level, off_t offset,
	const uint8* largestKey, uint16 largestKeyLength,
	const bplustree_node* parent)
{
	if (parent->CheckIntegrity(fNodeSize) != B_OK) {
		dprintf("inode %" B_PRIdOFF ": node %" B_PRIdOFF " integrity check "
			"failed!\n", fStream->ID(), offset);
		check.FoundError();
		return B_OK;
	}
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	if (level >= check.LevelLimit()) {
		dprintf("inode %" B_PRIdOFF ": maximum level surpassed at %" B_PRIdOFF
			"!\n", fStream->ID(), offset);
		check.FoundError();
		return B_OK;
	}
	// SPDX-SnippetEnd

	check.SetLevel(level);

	if (check.Visited(offset)) {
		dprintf("inode %" B_PRIdOFF ": node %" B_PRIdOFF " already visited!\n",
			fStream->ID(), offset);
		check.FoundError();
		return B_OK;
	}

	check.SetVisited(offset);

	uint32 count = parent->NumKeys();
	Unaligned<off_t>* values = parent->Values();
	off_t lastOffset = check.PreviousOffset(level);
	CachedNode cached(this);

	for (uint32 i = 0; i < count; i++) {
		uint16 keyLength;
		uint8* key = parent->KeyAt(i, &keyLength);
		if (largestKey != NULL) {
			int result = _CompareKeys(key, keyLength, largestKey,
				largestKeyLength);
			if (result > 0 || (result == 0 && i != count - 1)) {
				dprintf("inode %" B_PRIdOFF ": node %" B_PRIdOFF " key %"
					B_PRIu32 " larger than it should!\n",
					fStream->ID(), offset, i);
				check.FoundError();
			}
		}

		off_t childOffset = BFS_ENDIAN_TO_HOST_INT64(values[i]);
		if (bplustree_node::IsDuplicate(childOffset)) {
			// Walk the duplicate nodes
			off_t duplicateOffset = bplustree_node::FragmentOffset(childOffset);
			off_t lastDuplicateOffset = BPLUSTREE_NULL;

			while (duplicateOffset != BPLUSTREE_NULL) {
				const bplustree_node* node;
				status_t status = cached.SetTo(duplicateOffset, &node, false);
				if (status != B_OK) {
					if (status == B_IO_ERROR)
						return B_IO_ERROR;

					dprintf("inode %" B_PRIdOFF ": duplicate node at %"
						B_PRIdOFF " could not be read: %s\n", fStream->ID(),
						duplicateOffset, strerror(status));
					check.FoundError();
					break;
				}

				bool isFragmentNode = bplustree_node::LinkType(childOffset)
					== BPLUSTREE_DUPLICATE_FRAGMENT;
				bool isKnownFragment = isFragmentNode
					&& check.VisitedFragment(duplicateOffset);

				if (!isKnownFragment && check.Visited(duplicateOffset)) {
					dprintf("inode %" B_PRIdOFF ": %s node at %"
						B_PRIdOFF " already visited, referenced from %"
						B_PRIdOFF "!\n", fStream->ID(),
						isFragmentNode ? "fragment" : "duplicate",
						duplicateOffset, offset);
					check.FoundError();
					break;
				}

				// Fragment nodes may be visited more than once from different
				// places
				if (!check.Visited(duplicateOffset))
					check.SetVisited(duplicateOffset);
				if (!isKnownFragment && isFragmentNode)
					check.SetVisitedFragment(duplicateOffset);

				duplicate_array* array;
				int32 minSize;
				int32 maxSize;
				if (isFragmentNode) {
					array = node->FragmentAt(
						bplustree_node::FragmentIndex(childOffset));
					minSize = 2;
					maxSize = NUM_FRAGMENT_VALUES;
				} else {
					array = node->DuplicateArray();
					minSize = 1;
					maxSize = NUM_DUPLICATE_VALUES;
				}
				int32 arrayCount = array->Count();

				if (arrayCount < minSize || arrayCount > maxSize) {
					dprintf("inode %" B_PRIdOFF ": duplicate at %" B_PRIdOFF
						" has invalid array size %" B_PRId32 "!\n",
						fStream->ID(), duplicateOffset, arrayCount);
					check.FoundError();
				} else {
					// Simple check if the values in the array may be valid
					for (int32 j = 0; j < arrayCount; j++) {
						if (!fStream->GetVolume()->IsValidInodeBlock(
								array->ValueAt(j))) {
							dprintf("inode %" B_PRIdOFF ": duplicate at %"
								B_PRIdOFF " contains invalid block %" B_PRIdOFF
								" at %" B_PRId32 "!\n", fStream->ID(),
								duplicateOffset, array->ValueAt(j), j);
							check.FoundError();
							break;
						}
					}
				}

				// A fragment node is not linked (and does not have valid links)
				if (isFragmentNode)
					break;

				if (node->LeftLink() != lastDuplicateOffset) {
					dprintf("inode %" B_PRIdOFF ": duplicate at %" B_PRIdOFF
						" has wrong left link %" B_PRIdOFF ", expected %"
						B_PRIdOFF "!\n", fStream->ID(), duplicateOffset,
						node->LeftLink(), lastDuplicateOffset);
					check.FoundError();
				}

				lastDuplicateOffset = duplicateOffset;
				duplicateOffset = node->RightLink();
			}
		} else if (!parent->IsLeaf()) {
			// Test a regular child node recursively
			off_t nextOffset = parent->OverflowLink();
			if (i < count - 1)
				nextOffset = BFS_ENDIAN_TO_HOST_INT64(values[i + 1]);

			if (i == 0 && lastOffset != BPLUSTREE_NULL) {
				// Test right link of the previous node
				const bplustree_node* previous = cached.SetTo(lastOffset, true);
				if (previous == NULL)
					return B_IO_ERROR;

				if (previous->RightLink() != childOffset) {
					dprintf("inode %" B_PRIdOFF ": node at %" B_PRIdOFF " has "
						"wrong right link %" B_PRIdOFF ", expected %" B_PRIdOFF
						"!\n", fStream->ID(), lastOffset, previous->RightLink(),
						childOffset);
					check.FoundError();
				}
			}

			status_t status = _ValidateChild(check, cached, level, childOffset,
				lastOffset, nextOffset, key, keyLength);
			if (status != B_OK)
				return status;
		} else if (!fStream->GetVolume()->IsValidInodeBlock(childOffset)) {
			dprintf("inode %" B_PRIdOFF ": node at %" B_PRIdOFF " contains "
				"invalid block %" B_PRIdOFF " at %" B_PRId32 "!\n",
				fStream->ID(), offset, childOffset, i);
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// Only in an index is that an error of the tree. A folder is whole
			// with it: the walk meets the entry, and reports and removes it
			// by itself (CheckVisitor::OpenInodeFailed()). It passes over "."
			// and ".." though, which nobody else would report.
			bool isDotEntry = (keyLength == 1 && key[0] == '.')
				|| (keyLength == 2 && key[0] == '.' && key[1] == '.');
			bool isIndex = fStream->IsIndex()
				&& fStream != fStream->GetVolume()->IndicesNode();
			if (isIndex || isDotEntry)
				check.FoundError();
			// SPDX-SnippetEnd
		}

		lastOffset = childOffset;
	}

	if (parent->OverflowLink() != BPLUSTREE_NULL) {
		off_t childOffset = parent->OverflowLink();
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// A node that lost all its keys: the right link of the node before
		// its only child was not looked at in the loop above.
		if (count == 0 && lastOffset != BPLUSTREE_NULL) {
			const bplustree_node* previous;
			status_t previousStatus = cached.SetTo(lastOffset, &previous, true);
			if (previousStatus != B_OK)
				return previousStatus;

			if (previous->RightLink() != childOffset) {
				dprintf("inode %" B_PRIdOFF ": node at %" B_PRIdOFF " has "
					"wrong right link %" B_PRIdOFF ", expected %" B_PRIdOFF
					"!\n", fStream->ID(), lastOffset, previous->RightLink(),
					childOffset);
				check.FoundError();
			}
		}
		// SPDX-SnippetEnd

		status_t status = _ValidateChild(check, cached, level, childOffset,
			lastOffset, 0, NULL, 0);
		if (status != B_OK)
			return status;

		lastOffset = childOffset;
	}

	check.SetPreviousOffset(level, lastOffset);
	return B_OK;
}


status_t
BPlusTree::_ValidateChild(TreeCheck& check, CachedNode& cached, uint32 level,
	off_t offset, off_t lastOffset, off_t nextOffset,
	const uint8* key, uint16 keyLength)
{
	const bplustree_node* node;
	status_t status = cached.SetTo(offset, &node, true);
	if (status != B_OK) {
		if (status == B_IO_ERROR)
			return B_IO_ERROR;

		dprintf("inode %" B_PRIdOFF ": node at %" B_PRIdOFF " could not be "
			"read: %s\n", fStream->ID(), offset, strerror(status));
		check.FoundError();
		return B_OK;
	}

	if (node->LeftLink() != lastOffset) {
		dprintf("inode %" B_PRIdOFF ": node at %" B_PRIdOFF " has "
			"wrong left link %" B_PRIdOFF ", expected %" B_PRIdOFF
			"!\n", fStream->ID(), offset, node->LeftLink(), lastOffset);
		check.FoundError();
	}

	if (nextOffset != 0 && node->RightLink() != nextOffset) {
		dprintf("inode %" B_PRIdOFF ": node at %" B_PRIdOFF " has "
			"wrong right link %" B_PRIdOFF ", expected %" B_PRIdOFF
			"!\n", fStream->ID(), offset, node->RightLink(), nextOffset);
		check.FoundError();
	}

	return _ValidateChildren(check, level + 1, offset, key, keyLength, node);
}
#endif // !_BOOT_MODE


//	#pragma mark -


TreeIterator::TreeIterator(BPlusTree* tree)
	:
	fTree(tree),
	fCurrentNodeOffset(BPLUSTREE_NULL)
{
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	fNodesPassed = 0;
	fBetweenKeys = false;
	fCurrentKey = 0;
	fDuplicateNode = BPLUSTREE_NULL;
	fDuplicate = 0;
	fNumDuplicates = 0;
	fIsFragment = false;
	fIsSaved = false;
	// SPDX-SnippetEnd
#if !_BOOT_MODE
	tree->_AddIterator(this);
#endif
}


TreeIterator::~TreeIterator()
{
#if !_BOOT_MODE
	if (fTree)
		fTree->_RemoveIterator(this);
#endif
}


status_t
TreeIterator::Goto(CachedNode& cached, int8 to)
{
	if (fTree == NULL || fTree->fStream == NULL)
		RETURN_ERROR(B_BAD_VALUE);
	cached.SetTree(fTree);

#if !_BOOT_MODE
	// lock access to stream
	InodeReadLocker locker(fTree->fStream);
#endif

	off_t nodeOffset = fTree->fHeader.RootNode();
	const bplustree_node* node;

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	off_t depth = 0;
	// SPDX-SnippetEnd

	while ((node = cached.SetTo(nodeOffset)) != NULL) {
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		if (++depth > r5_depth_limit(fTree->fHeader, fTree->fNodeSize))
			RETURN_ERROR(B_BAD_DATA);
		// SPDX-SnippetEnd

		// is the node a leaf node?
		if (node->OverflowLink() == BPLUSTREE_NULL) {
			fCurrentNodeOffset = nodeOffset;
			fCurrentKey = to == BPLUSTREE_BEGIN ? -1 : node->NumKeys();
			fDuplicateNode = BPLUSTREE_NULL;
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			fBetweenKeys = false;
			fIsSaved = false;
			// SPDX-SnippetEnd

			return B_OK;
		}

		// get the next node offset depending on the direction (and if there
		// are any keys in that node at all)
		off_t nextOffset;
		if (to == BPLUSTREE_END || node->all_key_count == 0)
			nextOffset = node->OverflowLink();
		else {
			if (node->AllKeyLength() > fTree->fNodeSize
				|| (addr_t)node->Values() > (addr_t)node + fTree->fNodeSize
					- 8 * node->NumKeys())
				RETURN_ERROR(B_ERROR);

			nextOffset = BFS_ENDIAN_TO_HOST_INT64(node->Values()[0]);
		}
		if (nextOffset == nodeOffset)
			break;

		nodeOffset = nextOffset;
	}
	FATAL(("%s fails\n", __FUNCTION__));

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	RETURN_ERROR(node == NULL ? cached.Status() : B_ERROR);
	// SPDX-SnippetEnd
}


/*!	Iterates through the tree in the specified direction.
	When it iterates through duplicates, the "key" is only updated for the
	first entry - if you need to know when this happens, use the "duplicate"
	parameter which is 0 for no duplicate, 1 for the first, and 2 for all
	the other duplicates.
	That's not too nice, but saves the 256 bytes that would be needed to
	store the last key - if this will ever become an issue, it will be
	easy to change.
	The other advantage of this is, that the queries can skip all duplicates
	at once when they are not relevant to them.
*/
status_t
TreeIterator::Traverse(CachedNode& cached, int8 direction, void* key, uint16* keyLength,
	uint16 maxLength, off_t* value, uint16* duplicate)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fIsPastDamage = false;
	// SPDX-SnippetEnd
	if (fTree == NULL)
		return B_INTERRUPTED;
	cached.SetTree(fTree);

	bool forward = direction == BPLUSTREE_FORWARD;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fCurrentNodeOffset == BPLUSTREE_NULL) {
		const status_t status
			= Goto(cached, forward ? BPLUSTREE_BEGIN : BPLUSTREE_END);
		if (status != B_OK)
			return status;
	}
	// SPDX-SnippetEnd

	// if the tree was emptied since the last call
	if (fCurrentNodeOffset == BPLUSTREE_FREE)
		return B_ENTRY_NOT_FOUND;

#if !_BOOT_MODE
	// lock access to stream
	InodeReadLocker locker(fTree->fStream);
#endif

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// After a merge the iterator stands between two keys: going forward,
	// the next key is the one after fCurrentKey; going backward, it is
	// fCurrentKey itself. Read under the lock: a merge sets it under the
	// write lock.
	if (fBetweenKeys) {
		fBetweenKeys = false;
		if (!forward)
			fCurrentKey++;
	}
	// (only the owner of an open transaction comes here with one)
	fIsSaved = false;
	// SPDX-SnippetEnd

	const bplustree_node* node;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// regardless of traverse direction the duplicates are always presented
	// in the same order; since they are all considered as equal, this
	// shouldn't cause any problems
	if (fDuplicateNode != BPLUSTREE_NULL
		&& (!fIsFragment || fDuplicate < fNumDuplicates)) {
		// When a part of the chain cannot be had, the error is told once, and
		// the next call goes on with the next key.
		status_t status = cached.SetTo(
			bplustree_node::FragmentOffset(fDuplicateNode), &node, false);
		if (status == B_OK && !fIsFragment && fDuplicate >= fNumDuplicates) {
			// If the node is out of duplicates, we go directly to the next one
			fDuplicateNode = node->RightLink();
			if (fDuplicateNode != BPLUSTREE_NULL) {
				status = cached.SetTo(fDuplicateNode, &node, false);
				// One duplicate chain cannot pass more nodes than the tree
				// has (twice that, as the chain may grow meanwhile), or it
				// runs in a circle; a count past the array reads behind
				// the node. The count starts with each chain.
				if (status == B_OK
					&& (++fNodesPassed > 2 * (fTree->fHeader.MaximumSize()
							/ fTree->fNodeSize) + 1
						|| r5_duplicate_count(node, fDuplicateNode,
							fTree->fNodeSize) < 0)) {
					status = B_BAD_DATA;
				}
				if (status == B_OK) {
					fNumDuplicates = node->CountDuplicates(fDuplicateNode,
						false);
					fDuplicate = 0;
				}
			}
		}
		if (status != B_OK) {
			fDuplicateNode = BPLUSTREE_NULL;
			fIsPastDamage = true;
			RETURN_ERROR(status);
		}
		if (fDuplicate < fNumDuplicates) {
			*value = node->DuplicateAt(fDuplicateNode, fIsFragment,
				fDuplicate++);
			if (duplicate)
				*duplicate = 2;
			return B_OK;
		}
	}
	fDuplicateNode = BPLUSTREE_NULL;
	// SPDX-SnippetEnd

	off_t savedNodeOffset = fCurrentNodeOffset;
	int32 savedKey = fCurrentKey;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	node = cached.SetTo(fCurrentNodeOffset);
	if (node == NULL)
		RETURN_ERROR(cached.Status());
	// SPDX-SnippetEnd

	if (duplicate)
		*duplicate = 0;

	fCurrentKey += direction;

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// A leaf only links to other leaves, and the keys of the leaf to the
	// right are all larger than the keys of the leaf to the left. Links that
	// run in a circle break that order, or (through leaves without keys)
	// make one call pass more leaves than the tree has nodes. Both are
	// checked per call: between calls the tree may change, and a long walk
	// may meet many new leaves.
	const off_t r5MaxSteps
		= 2 * (fTree->fHeader.MaximumSize() / fTree->fNodeSize) + 1;
	off_t r5Steps = 0;
	uint8 r5Bound[BPLUSTREE_MAX_KEY_LENGTH];
	uint16 r5BoundLength = 0;
	if (node->NumKeys() > 0) {
		uint16 length = 0;
		uint8* bound = node->KeyAt(forward ? node->NumKeys() - 1 : 0, &length);
		if (length <= BPLUSTREE_MAX_KEY_LENGTH
			&& bound + length <= (uint8*)node + fTree->fNodeSize) {
			memcpy(r5Bound, bound, length);
			r5BoundLength = length;
		}
	}
	// SPDX-SnippetEnd

	// is the current key in the current node?
	while ((forward && fCurrentKey >= node->NumKeys())
			|| (!forward && fCurrentKey < 0)) {
		fCurrentNodeOffset = forward ? node->RightLink() : node->LeftLink();

		// are there any more nodes?
		if (fCurrentNodeOffset != BPLUSTREE_NULL) {
			node = cached.SetTo(fCurrentNodeOffset);
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			if (node == NULL) {
				fCurrentNodeOffset = savedNodeOffset;
				fCurrentKey = savedKey;
				RETURN_ERROR(cached.Status());
			}
			bool r5OutOfOrder = false;
			if (r5BoundLength > 0 && node->IsLeaf() && node->NumKeys() > 0) {
				uint16 length = 0;
				uint8* first = node->KeyAt(forward ? 0 : node->NumKeys() - 1,
					&length);
				if (length > BPLUSTREE_MAX_KEY_LENGTH
					|| first + length > (uint8*)node + fTree->fNodeSize) {
					r5OutOfOrder = true;
				} else if (fTree->fHeader.DataType() != BPLUSTREE_FLOAT_TYPE
					&& fTree->fHeader.DataType() != BPLUSTREE_DOUBLE_TYPE) {
					// Not in float and double trees: a NaN has no order, and
					// a NaN in an inner node sends later keys to either side,
					// so their leaves need not be in order. The step limit
					// still holds there.
					int32 compare = fTree->_CompareKeys(first, length,
						r5Bound, r5BoundLength);
					r5OutOfOrder = forward ? compare <= 0 : compare >= 0;
				}
			}
			if (++r5Steps > r5MaxSteps || !node->IsLeaf() || r5OutOfOrder) {
				FATAL(("B+tree of inode %" B_PRIdINO ": the leaves do not "
					"end at node %" B_PRIdOFF "\n", fTree->fStream->ID(),
					fCurrentNodeOffset));
				fCurrentNodeOffset = savedNodeOffset;
				fCurrentKey = savedKey;
				RETURN_ERROR(B_BAD_DATA);
			}
			// SPDX-SnippetEnd

			// reset current key
			fCurrentKey = forward ? 0 : node->NumKeys() - 1;
		} else {
			// there are no nodes left, so turn back to the last key
			fCurrentNodeOffset = savedNodeOffset;
			fCurrentKey = savedKey;

			return B_ENTRY_NOT_FOUND;
		}
	}

	if (node->all_key_count == 0)
		RETURN_ERROR(B_ERROR);	// B_ENTRY_NOT_FOUND ?

	uint16 length = 0;
	uint8* keyStart = node->KeyAt(fCurrentKey, &length);
	if (keyStart + length + sizeof(off_t) + sizeof(uint16)
			> (uint8*)node + fTree->fNodeSize
		|| length > BPLUSTREE_MAX_KEY_LENGTH) {
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// As in _FindKey(): an error of this tree, not of the volume.
		FATAL(("B+tree of inode %" B_PRIdINO ": key %" B_PRId32 " of node %"
			B_PRIdOFF " runs past the node\n", fTree->fStream->ID(), fCurrentKey,
			fCurrentNodeOffset));
		fCurrentNodeOffset = savedNodeOffset;
		fCurrentKey = savedKey;
		// SPDX-SnippetEnd
		RETURN_ERROR(B_BAD_DATA);
	}

	// include the termination for string types
	bool needsTermination = fTree->fHeader.DataType() == BPLUSTREE_STRING_TYPE;
	if (length + (needsTermination ? 1 : 0) > maxLength) {
		if (!needsTermination || maxLength < INODE_FILE_NAME_LENGTH) {
			// The buffer is too small, restore the last key and return
			// an error
			fCurrentNodeOffset = savedNodeOffset;
			fCurrentKey = savedKey;
			return B_BUFFER_OVERFLOW;
		}

		// Always cut off strings at the maximum buffer size, and leave
		// room for a terminating null byte.
		// This allows to handle larger key sizes gracefully.
		length = maxLength - 1;
	}

	memcpy(key, keyStart, length);

	if (needsTermination)
		((char*)key)[length] = '\0';

	*keyLength = length;

	off_t offset = BFS_ENDIAN_TO_HOST_INT64(node->Values()[fCurrentKey]);

	// duplicate fragments?
	uint8 type = bplustree_node::LinkType(offset);
	if (type == BPLUSTREE_DUPLICATE_FRAGMENT
		|| type == BPLUSTREE_DUPLICATE_NODE) {
		fDuplicateNode = offset;

		node = cached.SetTo(bplustree_node::FragmentOffset(fDuplicateNode),
			false);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (node == NULL) {
			fDuplicateNode = BPLUSTREE_NULL;
			fIsPastDamage = true;
			RETURN_ERROR(cached.Status());
		}
		// SPDX-SnippetEnd

		fIsFragment = type == BPLUSTREE_DUPLICATE_FRAGMENT;

		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// A bad link is an error of this tree only: the caller (readdir, a
		// query, checkfs) gets B_BAD_DATA, and checkfs can still repair it.
		if (r5_duplicate_count(node, offset, fTree->fNodeSize) < 0) {
			fDuplicateNode = BPLUSTREE_NULL;
			fIsPastDamage = true;
			RETURN_ERROR(B_BAD_DATA);
		}
		fNodesPassed = 0;
		// SPDX-SnippetEnd

		fNumDuplicates = node->CountDuplicates(offset, fIsFragment);
		if (fNumDuplicates) {
			offset = node->DuplicateAt(offset, fIsFragment, 0);
			fDuplicate = 1;
			if (duplicate)
				*duplicate = 1;
		} else {
			// Shouldn't happen, but we're dealing here with potentially
			// corrupt disks...
			fDuplicateNode = BPLUSTREE_NULL;
			offset = 0;
		}
	}
	*value = offset;

	return B_OK;
}


/*!	This is more or less a copy of BPlusTree::Find() - but it just
	sets the current position in the iterator, regardless of if the
	key could be found or not.
*/
status_t
TreeIterator::Find(const uint8* key, uint16 keyLength)
{
	if (fTree == NULL)
		return B_INTERRUPTED;
	if (keyLength < BPLUSTREE_MIN_KEY_LENGTH
		|| keyLength > BPLUSTREE_MAX_KEY_LENGTH
		|| key == NULL)
		RETURN_ERROR(B_BAD_VALUE);

#if !_BOOT_MODE
	// lock access to stream
	InodeReadLocker locker(fTree->fStream);
#endif

	off_t nodeOffset = fTree->fHeader.RootNode();

	CachedNode cached(fTree);
	const bplustree_node* node;
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	off_t depth = 0;
	// SPDX-SnippetEnd
	while ((node = cached.SetTo(nodeOffset)) != NULL) {
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		if (++depth > r5_depth_limit(fTree->fHeader, fTree->fNodeSize))
			RETURN_ERROR(B_BAD_DATA);
		// SPDX-SnippetEnd
		uint16 keyIndex = 0;
		off_t nextOffset = 0;
		status_t status = fTree->_FindKey(node, key, keyLength, &keyIndex,
			&nextOffset);
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// A node whose keys run past it: stop here, never write into it or
		// follow one of its links.
		if (status != B_OK && status != B_ENTRY_NOT_FOUND)
			RETURN_ERROR(status);
		// SPDX-SnippetEnd

		if (node->OverflowLink() == BPLUSTREE_NULL) {
			fCurrentNodeOffset = nodeOffset;
			fCurrentKey = keyIndex - 1;
			fDuplicateNode = BPLUSTREE_NULL;
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			fBetweenKeys = false;
			fIsSaved = false;
			// SPDX-SnippetEnd

			return status;
		} else if (nextOffset == nodeOffset)
			RETURN_ERROR(B_ERROR);

		nodeOffset = nextOffset;
	}
	RETURN_ERROR(B_ERROR);
}


void
TreeIterator::SkipDuplicates()
{
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// The search does not have the inode locked here. When a change is taken
	// back after this, the duplicates must not come back with the position.
#if !_BOOT_MODE
	MutexLocker locker;
	if (fTree != NULL)
		locker.SetTo(fTree->fIteratorLock, false);
	fSaved.duplicate_node = BPLUSTREE_NULL;
#endif
	// SPDX-SnippetEnd
	fDuplicateNode = BPLUSTREE_NULL;
}


void
TreeIterator::Update(off_t offset, off_t nextOffset, uint16 keyIndex,
	uint16 splitAt, int8 change)
{
	if (offset != fCurrentNodeOffset)
		return;

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#if !_BOOT_MODE
	// The boot loader only reads, and has no transaction to take back.
	_SavePosition();
#endif
	// SPDX-SnippetEnd

	if (nextOffset != BPLUSTREE_NULL) {
		fCurrentNodeOffset = nextOffset;
		if (splitAt <= fCurrentKey) {
			fCurrentKey -= splitAt;
			keyIndex -= splitAt;
		}
	}

	// Adjust fCurrentKey to point to the same key as before.
	// Note, that if a key is inserted at the current position
	// it won't be included in this tree transition.
	if (keyIndex <= fCurrentKey)
		fCurrentKey += change;

	// TODO: duplicate handling!
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#if !_BOOT_MODE
/*!	Called by BPlusTree when the keys of the node this iterator is in moved
	to \a newOffset, \a keyShift places further on.
	fCurrentKey is the key the iterator returned last; -1 means "before the
	first key". Going forward, the next key is then key 0, which moves with
	the others. Going backward, the next key was the last key of the leaf to
	the left: when that leaf's keys came in front (\a keyShift > 0), it is
	the key just before the moved ones. Which way the next call goes is not
	known yet (after Find() it can be either), so the iterator is put
	between the two keys and Traverse() decides.
*/
void
TreeIterator::Moved(off_t oldOffset, off_t newOffset, int32 keyShift)
{
	if (fCurrentNodeOffset != oldOffset)
		return;

	_SavePosition();
	if (fCurrentKey == -1 && keyShift > 0)
		fBetweenKeys = true;
	fCurrentKey += keyShift;
	fCurrentNodeOffset = newOffset;
}


void
TreeIterator::_SavePosition()
{
	if (fIsSaved)
		return;

	fSaved.node = fCurrentNodeOffset;
	fSaved.key = fCurrentKey;
	fSaved.duplicate_node = fDuplicateNode;
	fSaved.duplicate = fDuplicate;
	fSaved.num_duplicates = fNumDuplicates;
	fSaved.is_fragment = fIsFragment;
	fSaved.between_keys = fBetweenKeys;
	fSaved.nodes_passed = fNodesPassed;
	fIsSaved = true;
}


/*!	The transaction that moved the iterator is over. When it was taken back, the
	tree has its old nodes again, and the iterator has to be where it was in
	them, or it would skip an entry or return one twice.
*/
void
TreeIterator::TransactionDone(bool success)
{
	if (fIsSaved && !success) {
		fCurrentNodeOffset = fSaved.node;
		fCurrentKey = fSaved.key;
		fDuplicateNode = fSaved.duplicate_node;
		fDuplicate = fSaved.duplicate;
		fNumDuplicates = fSaved.num_duplicates;
		fIsFragment = fSaved.is_fragment;
		fBetweenKeys = fSaved.between_keys;
		fNodesPassed = fSaved.nodes_passed;
	}
	fIsSaved = false;
}
#endif // !_BOOT_MODE
// SPDX-SnippetEnd


void
TreeIterator::Stop()
{
	fTree = NULL;
}


#ifdef DEBUG
void
TreeIterator::Dump()
{
	__out("TreeIterator at %p:\n", this);
	__out("\tfTree = %p\n", fTree);
	__out("\tfCurrentNodeOffset = %" B_PRId64 "\n", fCurrentNodeOffset);
	__out("\tfCurrentKey = %d\n", (int)fCurrentKey);
	__out("\tfDuplicateNode = %" B_PRId64 " (%" B_PRId64 ", 0x%" B_PRIx64 ")\n",
		bplustree_node::FragmentOffset(fDuplicateNode), fDuplicateNode,
		fDuplicateNode);
	__out("\tfDuplicate = %u\n", fDuplicate);
	__out("\tfNumDuplicates = %u\n", fNumDuplicates);
	__out("\tfIsFragment = %s\n", fIsFragment ? "true" : "false");
}
#endif


// #pragma mark -


bool
bplustree_header::IsValid() const
{
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// A corrupt header with node size 0 divided by zero below (GitHub #1719,
	// Haiku #14180). Every offset in the tree is a multiple of the node size
	// and a node lies inside one block, so it is a power of two; BFS writes
	// 1024.
	const uint32 nodeSize = NodeSize();
	if (nodeSize < 512 || nodeSize > 65536
		|| (nodeSize & (nodeSize - 1)) != 0) {
		return false;
	}
	// SPDX-SnippetEnd

	return Magic() == BPLUSTREE_MAGIC
		&& NodeSize() > sizeof(bplustree_node)
		&& MaximumSize() >= NodeSize()
		&& (RootNode() % NodeSize()) == 0
		&& IsValidLink(RootNode())
		&& IsValidLink(FreeNode());
}


// #pragma mark -


void
bplustree_node::Initialize()
{
	left_link = right_link = overflow_link
		= HOST_ENDIAN_TO_BFS_INT64((uint64)BPLUSTREE_NULL);
	all_key_count = 0;
	all_key_length = 0;
}


uint8*
bplustree_node::KeyAt(int32 index, uint16* keyLength) const
{
	if (index < 0 || index > NumKeys())
		return NULL;

	uint8* keyStart = Keys();
	Unaligned<uint16>* keyLengths = KeyLengths();

	*keyLength = BFS_ENDIAN_TO_HOST_INT16(keyLengths[index])
		- (index != 0 ? BFS_ENDIAN_TO_HOST_INT16(keyLengths[index - 1]) : 0);
	if (index > 0)
		keyStart += BFS_ENDIAN_TO_HOST_INT16(keyLengths[index - 1]);

	return keyStart;
}


uint8
bplustree_node::CountDuplicates(off_t offset, bool isFragment) const
{
	// the duplicate fragment handling is currently hard-coded to a node size
	// of 1024 bytes - with future versions of BFS, this may be a problem

	if (isFragment) {
		uint32 fragment = (NUM_FRAGMENT_VALUES + 1) * ((uint64)offset & 0x3ff);

		return ((off_t*)this)[fragment];
	}
	return OverflowLink();
}


off_t
bplustree_node::DuplicateAt(off_t offset, bool isFragment, int8 index) const
{
	uint32 start;
	if (isFragment)
		start = 8 * ((uint64)offset & 0x3ff);
	else
		start = 2;

	return ((off_t*)this)[start + 1 + index];
}


/*!	Although the name suggests it, this function doesn't return the real
	used fragment count; at least, it can only count to two: it returns
	0, if there is no fragment used, 1 if there is only one fragment
	used, and 2 if there are at least 2 fragments used.
*/
uint32
bplustree_node::FragmentsUsed(uint32 nodeSize) const
{
	uint32 used = 0;
	for (uint32 i = 0; i < MaxFragments(nodeSize); i++) {
		duplicate_array* array = FragmentAt(i);
		if (array->Count() > 0 && ++used > 1)
			return used;
	}
	return used;
}


status_t
bplustree_node::CheckIntegrity(uint32 nodeSize) const
{
	if (NumKeys() > nodeSize || AllKeyLength() > nodeSize)
		DEBUGGER(("invalid node: key/length count"));

	for (int32 i = 0; i < NumKeys(); i++) {
		uint16 length = 0;
		uint8* key = KeyAt(i, &length);
		if (key + length + sizeof(off_t) + sizeof(uint16)
				> (uint8*)this + nodeSize
			|| length > BPLUSTREE_MAX_KEY_LENGTH) {
			dprintf("invalid node %p, key %d: keys corrupted\n", this, (int)i);
			return B_BAD_DATA;
		}
		if (Values()[i] == -1) {
			dprintf("invalid node %p, value %d: %" B_PRIdOFF ": values "
				"corrupted\n", this, (int)i, Values()[i].value);
			return B_BAD_DATA;
		}
	}
	return B_OK;
}


// #pragma mark -


#if !_BOOT_MODE
BitmapArray::BitmapArray(size_t numBits)
{
	fSize = (numBits + 7) / 8;
	fBitmap = (uint8*)calloc(fSize, 1);
	fCountSet = 0;
}


BitmapArray::~BitmapArray()
{
	free(fBitmap);
}


status_t
BitmapArray::InitCheck() const
{
	return fBitmap != NULL ? B_OK : B_NO_MEMORY;
}


bool
BitmapArray::IsSet(size_t index) const
{
	uint32 byteIndex = index / 8;
	if (byteIndex >= fSize)
		return false;

	return (fBitmap[byteIndex] & (1UL << (index & 0x7))) != 0;
}


void
BitmapArray::Set(size_t index, bool set)
{
	uint32 byteIndex = index / 8;
	if (byteIndex >= fSize)
		return;

	if (set) {
		fBitmap[byteIndex] |= 1UL << (index & 0x7);
		fCountSet++;
	} else {
		fBitmap[byteIndex] &= ~(1UL << (index & 0x7));
		fCountSet--;
	}
}
#endif // !_BOOT_MODE


// #pragma mark -


bool
duplicate_array::_FindInternal(off_t value, int32& index) const
{
	int32 min = 0, max = Count() - 1;
	off_t cmp;
	while (min <= max) {
		index = (min + max) / 2;

		cmp = ValueAt(index) - value;
		if (cmp < 0)
			min = index + 1;
		else if (cmp > 0)
			max = index - 1;
		else
			return true;
	}
	return false;
}


void
duplicate_array::Insert(off_t value)
{
	// if there are more than 8 values in this array, use a
	// binary search, if not, just iterate linearly to find
	// the insertion point
	int32 size = Count();
	int32 i = 0;
	if (size > 8 ) {
		if (!_FindInternal(value, i) && ValueAt(i) <= value)
			i++;
	} else {
		for (i = 0; i < size; i++) {
			if (ValueAt(i) > value)
				break;
		}
	}

	memmove(&values[i + 1], &values[i], (size - i) * sizeof(off_t));
	values[i] = HOST_ENDIAN_TO_BFS_INT64(value);
	count = HOST_ENDIAN_TO_BFS_INT64(size + 1);
}


bool
duplicate_array::Remove(off_t value)
{
	int32 index = Find(value);
	if (index == -1)
		return false;

	int32 newSize = Count() - 1;
	memmove(&values[index], &values[index + 1],
		(newSize - index) * sizeof(off_t));
	count = HOST_ENDIAN_TO_BFS_INT64(newSize);

	return true;
}


#if _BOOT_MODE
} // namespace BFS
#endif
