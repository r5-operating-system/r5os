/*
 * Copyright 2002-2012, Axel Dörfler, axeld@pinc-software.de.
 * Copyright 2012, Andreas Henriksson, sausageboy@gmail.com
 * This file may be used under the terms of the MIT License.
 */
#ifndef CHECK_VISITOR_H
#define CHECK_VISITOR_H

/*
 * R5 changes in this file are MIT, like the original work. They are wrapped
 * in SPDX-Snippet markers. The copyright and license notice above still cover
 * the original work.
 */


#include "system_dependencies.h"


#include "bfs_control.h"
#include "FileSystemVisitor.h"


class BlockAllocator;
class BPlusTree;
struct check_index;

typedef Stack<check_index*> IndexStack;

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
struct index_check;

typedef Stack<index_check*> IndexCheckStack;
// SPDX-SnippetEnd


class CheckVisitor : public FileSystemVisitor {
public:
								CheckVisitor(Volume* volume);
	virtual						~CheckVisitor();

			check_control&		Control() { return control; }
			IndexStack&			Indices() { return indices; }
			uint32				Pass() { return control.pass; }

			status_t			StartBitmapPass();
			status_t			WriteBackCheckBitmap();
			status_t			StartIndexPass();
			status_t			StopChecking();

			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// Hides FileSystemVisitor::Next() (not virtual): the ioctl and
			// StartIndexPass() call it on a CheckVisitor. It hands out a
			// folder that could not be read as a report of its own.
			// cppcheck-suppress duplInheritedMember
			status_t			Next();
			// SPDX-SnippetEnd

	virtual status_t			VisitDirectoryEntry(Inode* inode,
									Inode* parent, const char* treeName);
	virtual status_t			VisitInode(Inode* inode, const char* treeName);

	virtual status_t			OpenInodeFailed(status_t reason, ino_t id,
									Inode* parent, char* treeName,
									TreeIterator* iterator);
	virtual status_t			OpenBPlusTreeFailed(Inode* inode);
	virtual status_t			TreeIterationFailed(status_t reason,
									Inode* parent);

private:
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// A node that gets the name its folder has.
			struct name_fix {
				ino_t			id;
				char			name[B_FILE_NAME_LENGTH];
			};
			// SPDX-SnippetEnd

			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// A file in an index: the folder it names as its own, and a hash
			// of its name.
			struct known_file {
				ino_t			id;
				ino_t			parent;
				uint32			hash;
			};

			bool				_MayRemoveEntry(ino_t id, Inode* parent,
									const char* name);
			bool				_KnowsFile(ino_t parent, const char* name,
									Inode* folder = NULL);
			bool				_HasEntryFor(Inode* folder, ino_t id);
			void				_AddKnownFile(ino_t id, Inode* inode);
			void				_SortKnownFiles();
			void				_FindLostFile();
	static	uint32				_HashName(const char* name);
	static	int					_CompareKnownFiles(const void* _a,
									const void* _b);
			// SPDX-SnippetEnd

			status_t			_RemoveInvalidNode(Inode* parent,
									BPlusTree* tree, Inode* inode,
									const char* name);
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			status_t			_WriteCheckBitmap();
			// SPDX-SnippetEnd

			bool				_ControlValid();
			bool				_CheckBitmapIsUsedAt(off_t block) const;
			void				_SetCheckBitmapAt(off_t block);
			status_t			_CheckInodeBlocks(Inode* inode,
									const char* name);
			status_t			_CheckAllocated(block_run run,
									const char* type);

			size_t				_BitmapSize() const;

			status_t			_PrepareIndices();
			void				_FreeIndices();
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			status_t			_PrepareIndex(check_index* index);
			void				_LeaveIndex(check_index* index,
									status_t reason);
			void				_IndicesDone();
			status_t			_AddInodeToIndices(Inode* inode);
			// SPDX-SnippetEnd
			status_t			_AddInodeToIndex(Inode* inode);

			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			status_t			_OpenIndexChecks();
			status_t			_OpenIndexCheck(const char* name);
			void				_CloseIndexChecks();
			index_check*		_FindIndexCheck(const char* name);
			status_t			_IndexKeyOf(index_check* check, Inode* inode,
									uint8* key, uint16* _keyLength);
			bool				_RepairAllowed();
			status_t			_CheckIndexEntries(index_check* check,
									Inode* indexInode, bool* _again);
			status_t			_CheckIndexMembership(Inode* inode);
			void				_WalkIncomplete(Inode* inode,
									const char* reason);
			void				_DeferNameFix(Inode* inode,
									const char* treeName);
			bool				_HasDeferredRepairs();
			void				_RunDeferredRepairs();
			status_t			_FixName(const name_fix& fix);
			void				_AddMissingEntries(index_check* check);
			void				_ReplaceChangedEntries(index_check* check);
			status_t			_MarkIndexForRebuild(const char* name,
									block_run run, bool unusable = false);
			bool				_VisitUnusableIndex(ino_t id,
									const char* name);
			void				_NoteSharedBlocks(off_t first, off_t end);
			bool				_IsShared(off_t first, off_t end);
			status_t			_CheckIndexBlocks(Inode* inode);
			bool				_NameIndexIsUnread();
			status_t			_KeepUsedBlocks();
			status_t			_CheckSmallData(Inode* inode, bool report);
			bool				_FindBadSmallData(const bfs_inode* node,
									small_data** _item, int32* _index,
									bool* _cut);
			// SPDX-SnippetEnd

private:
			check_control		control;
			IndexStack			indices;
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			IndexCheckStack		fIndexChecks;
			Stack<ino_t>		fSmallDataRepaired;
				// nodes whose attributes were repaired while an index was
				// checked, before the node's own visit

			struct unread_folder {
				ino_t			id;
				int32			mode;
				uint32			errors;
				char			name[B_FILE_NAME_LENGTH];
			};
			Stack<unread_folder> fUnreadFolders;
				// not reported yet: folders whose tree could not be read, and
				// nodes that could not be opened, and files in no folder
			int32				fIncompleteCount = 0;
				// how often this run could not visit a node, or all that a
				// node leads to: what it knows of the volume is incomplete

			struct shared_blocks {
				off_t			first;
				off_t			end;
			};
			Stack<shared_blocks> fSharedBlocks;
				// that more than one node uses
			bool				fSharedBlocksComplete = true;
			bool*				fSharedFound = NULL;
				// while _CheckIndexBlocks() looks for them
			check_index*		fRefused = NULL;
				// the index that _AddInodeToIndex() failed for
			bool				fIndicesFilled = false;
				// the index pass has seen every file until now

			Stack<name_fix>		fNameFixes;
			bool				fBitmapReady = false;
				// the block bitmap on the disk is right: new blocks can be
				// allocated
			bool				fRepairFailed = false;
				// something this run was asked to repair is still wrong

			known_file*			fKnownFiles = NULL;
			int32				fKnownFileCount = 0;
			int32				fKnownFileCapacity = 0;
			int32				fNextKnownFile = 0;
				// where _FindLostFile() goes on
			bool				fKnownFilesComplete = false;
				// the name index was read to its end
			bool				fNameIndexDamaged = false;
				// its node could not be opened
			bool				fKnownFilesSorted = false;
			// SPDX-SnippetEnd

			uint32*				fCheckBitmap;
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t r5_open_index_inode(Volume* volume, ino_t id, const char* name,
	Inode** _inode);
// SPDX-SnippetEnd


#endif	// CHECK_VISITOR_H
