/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The list with a box, a name and a sentence for each item.
 */
#ifndef CLEAN_LIST_H
#define CLEAN_LIST_H


#include <ListItem.h>
#include <ListView.h>
#include <String.h>


// The name of a group. It cannot be chosen.
class GroupRow : public BListItem {
public:
							GroupRow(const char* name);

	virtual	void			DrawItem(BView* owner, BRect frame,
								bool complete);
	virtual	void			Update(BView* owner, const BFont* font);

private:
			BString			fName;
};


class CleanRow : public BListItem {
public:
							CleanRow(int32 item);

			int32			Item() const { return fItem; }

			void			SetChecked(bool checked);
			bool			IsChecked() const { return fChecked; }
			// What was found. Failed is what could not be read, or belongs
			// to somebody else.
			void			SetCount(int64 files, int64 folders, int64 bytes,
								int64 failed);
			// The disks it is on, "" when that is only the start disk.
			void			SetDisks(const char* disks) { fDisks = disks; }
			const BString&	Disks() const { return fDisks; }
			int64			Files() const { return fFiles; }
			int64			Folders() const { return fFolders; }
			int64			Bytes() const { return fBytes; }
			// The program to close first, "" for none.
			void			SetBlockedBy(const char* program);
			bool			IsBlocked() const
								{ return fProgram.Length() > 0; }
			// Checked, something to erase and nothing in the way.
			bool			WillErase() const;

	virtual	void			DrawItem(BView* owner, BRect frame,
								bool complete);
	virtual	void			Update(BView* owner, const BFont* font);

private:
			int32			fItem;
			BString			fName;
			BString			fText;
			BString			fProgram;
			BString			fDisks;
			BString			fSize;
			int64			fFiles;
			int64			fFolders;
			int64			fBytes;
			int64			fFailed;
			bool			fChecked;
};


// A click, the space bar or Enter changes a box, and sends kMsgRowToggled.
enum { kMsgRowToggled = 'fwrt' };

class CleanList : public BListView {
public:
							CleanList();

	virtual	void			MessageReceived(BMessage* message);
	virtual	void			MouseDown(BPoint where);
	virtual	void			KeyDown(const char* bytes, int32 numBytes);
	virtual	void			MakeFocus(bool focus);
	virtual	BSize			MinSize();
	virtual	BSize			PreferredSize();

			CleanRow*		RowAt(int32 index) const;
			CleanRow*		RowFor(int32 item) const;

			// Boxes do not change while the files go.
			void			SetFrozen(bool frozen) { fFrozen = frozen; }

private:
			void			_Toggle(int32 index);

			bool			fFrozen;
};


#endif	// CLEAN_LIST_H
