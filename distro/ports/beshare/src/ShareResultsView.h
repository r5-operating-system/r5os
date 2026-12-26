/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef SHARE_RESULTS_VIEW_H
#define SHARE_RESULTS_VIEW_H

#include <ColumnListView.h>

#include "util/Hashtable.h"
#include "util/Queue.h"
#include "util/String.h"

#include "BeShareNameSpace.h"

namespace beshare {

class RemoteFileItem;
class ShareColumn;

/* The list of files.  A column stands for one attribute, and the person
 * chooses which attributes to see, so columns come and go.  The list does not
 * own its files, nor its columns: ShareWindow keeps both.
 */
class ShareResultsView : public BColumnListView {
public:
	ShareResultsView(const char* name);
	virtual ~ShareResultsView();

	virtual void MessageReceived(BMessage* msg);

	void AddShareColumn(ShareColumn* column);
	void RemoveShareColumn(ShareColumn* column);
	bool HasShareColumn(const ShareColumn* column) const;

	/* From left to right as the person has placed them */
	int32 CountShareColumns() const { return CountColumns(); }
	ShareColumn* ShareColumnAt(int32 index) const;

	void AddFile(const RemoteFileItem* item);
	void AddFiles(const Queue<const RemoteFileItem*>& items);
	void RemoveFile(const RemoteFileItem* item);
	void RefreshFile(const RemoteFileItem* item);
	bool HasFile(const RemoteFileItem* item) const;
	void RemoveAllFiles();

	uint32 CountFiles() const { return fRows.GetNumItems(); }
	bool HasSelection() const { return (CurrentSelection(NULL) != NULL); }

	/* Adds the selected files to (retItems), from top to bottom */
	void GetSelectedFiles(Queue<const RemoteFileItem*>& retItems) const;

	/* The attributes that the list is sorted by, the main one first */
	void SaveSorting(BMessage& msg) const;
	void RestoreSorting(const BMessage& msg);

private:
	class FileRow;

	BRow* NewRow(const RemoteFileItem* item);
	void FillRow(BRow* row, const RemoteFileItem* item);
	float GetRowHeight() const;

	Hashtable<const RemoteFileItem*, FileRow*> fRows;
	Queue<ShareColumn*> fColumns;
	int32 fNumFields; // every row has this many fields, one for each field number in use
};

} // namespace beshare

#endif
