/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#include <algorithm>
#include <math.h>
#include <interface/Font.h>

#include "ShareResultsView.h"
#include "RemoteFileItem.h"
#include "ShareColumn.h"
#include "ShareUtils.h"

namespace beshare {


class ShareResultsView::FileRow : public BRow {
public:
	FileRow(const RemoteFileItem* item, float height) : BRow(height), fItem(item) {}

	const RemoteFileItem* GetItem() const { return fItem; }

private:
	const RemoteFileItem* fItem;
};


ShareResultsView::ShareResultsView(const char* name)
	:
	BColumnListView(name, B_NAVIGABLE, B_NO_BORDER, true), fNumFields(0)
{
	SetSelectionMode(B_MULTIPLE_SELECTION_LIST);
	SetSortingEnabled(true);
}


ShareResultsView::~ShareResultsView()
{
	// The columns are ShareWindow's, so ~BColumnListView() must not delete them
	for (int32 i = fColumns.GetNumItems() - 1; i >= 0; i--)
		RemoveColumn(fColumns[i]);
}


float
ShareResultsView::GetRowHeight() const
{
	font_height fh;
	be_plain_font->GetHeight(&fh);
	float unit = be_plain_font->Size() / 12.0f;
	return std::max(ceilf(fh.ascent + fh.descent) + roundf(4.0f * unit),
		GetFileIconSide() + roundf(5.0f * unit));
}


void
ShareResultsView::MessageReceived(BMessage* msg)
{
	BColumnListView::MessageReceived(msg);

	// The height of a row is fixed when it is made, so make the rows again
	if ((msg->what == B_FONTS_UPDATED) && (fRows.GetNumItems() > 0)) {
		Queue<const RemoteFileItem*> items;
		HashtableIterator<const RemoteFileItem*, FileRow*> iter = fRows.GetIterator();
		const RemoteFileItem* next;
		while (iter.GetNextKey(next) == B_NO_ERROR)
			items.AddTail(next);
		RemoveAllFiles();
		AddFiles(items);
	}
}


ShareColumn*
ShareResultsView::ShareColumnAt(int32 index) const
{
	return dynamic_cast<ShareColumn*>(ColumnAt(index));
}


bool
ShareResultsView::HasShareColumn(const ShareColumn* column) const
{
	for (int32 i = fColumns.GetNumItems() - 1; i >= 0; i--)
		if (fColumns[i] == column)
			return true;
	return false;
}


void
ShareResultsView::AddShareColumn(ShareColumn* column)
{
	if (HasShareColumn(column))
		return;

	// AddColumn() throws out a column with the same field number, so take the
	// first number that no column on screen has.
	int32 field = 0;
	for (bool isFree = false; isFree == false; ) {
		isFree = true;
		for (int32 i = fColumns.GetNumItems() - 1; i >= 0; i--) {
			if (fColumns[i]->LogicalFieldNum() == field) {
				field++;
				isFree = false;
				break;
			}
		}
	}

	if (field >= fNumFields) {
		fNumFields = field + 1;
		HashtableIterator<const RemoteFileItem*, FileRow*> iter = fRows.GetIterator();
		FileRow* row;
		while (iter.GetNextValue(row) == B_NO_ERROR)
			FillRow(row, row->GetItem());
	}

	fColumns.AddTail(column);
	AddColumn(column, field);
	// RemoveColumn() hides the column before it takes it out, and AddColumn()
	// leaves it hidden.
	column->SetVisible(true);
}


void
ShareResultsView::RemoveShareColumn(ShareColumn* column)
{
	for (int32 i = fColumns.GetNumItems() - 1; i >= 0; i--) {
		if (fColumns[i] == column) {
			fColumns.RemoveItemAt(i);
			RemoveColumn(column);
			return;
		}
	}
}


void
ShareResultsView::FillRow(BRow* row, const RemoteFileItem* item)
{
	for (int32 i = row->CountFields(); i < fNumFields; i++)
		row->SetField(new RemoteFileField(item), i);
}


BRow*
ShareResultsView::NewRow(const RemoteFileItem* item)
{
	FileRow* row = new FileRow(item, GetRowHeight());
	FillRow(row, item);
	fRows.Put(item, row);
	return row;
}


void
ShareResultsView::AddFile(const RemoteFileItem* item)
{
	if (fRows.ContainsKey(item) == false)
		AddRow(NewRow(item));
}


void
ShareResultsView::AddFiles(const Queue<const RemoteFileItem*>& items)
{
	// Sorted once at the end: a row at a time is far too slow for thousands
	bool sorting = SortingEnabled();
	BMessage sortState;
	if (items.GetNumItems() > 1) {
		SaveSorting(sortState);
		SetSortingEnabled(false);
	}
	for (uint32 i = 0; i < items.GetNumItems(); i++)
		AddFile(items[i]);
	if (items.GetNumItems() > 1) {
		SetSortingEnabled(sorting);
		RestoreSorting(sortState);
	}
}


void
ShareResultsView::RemoveFile(const RemoteFileItem* item)
{
	FileRow* row;
	if (fRows.Remove(item, row) == B_NO_ERROR) {
		RemoveRow(row);
		delete row;
	}
}


void
ShareResultsView::RefreshFile(const RemoteFileItem* item)
{
	FileRow* row;
	if (fRows.Get(item, row) == B_NO_ERROR)
		UpdateRow(row);
}


bool
ShareResultsView::HasFile(const RemoteFileItem* item) const
{
	return fRows.ContainsKey(item);
}


void
ShareResultsView::RemoveAllFiles()
{
	fRows.Clear();
	Clear(); // deletes the rows
}


void
ShareResultsView::GetSelectedFiles(Queue<const RemoteFileItem*>& retItems) const
{
	BRow* next = NULL;
	while ((next = const_cast<ShareResultsView*>(this)->CurrentSelection(next)) != NULL)
		retItems.AddTail(static_cast<FileRow*>(next)->GetItem());
}


void
ShareResultsView::SaveSorting(BMessage& msg) const
{
	msg.RemoveName("sortattrib");
	msg.RemoveName("sortup");

	BMessage state;
	const_cast<ShareResultsView*>(this)->SaveState(&state);

	int32 field;
	bool ascending;
	for (int32 i = 0; state.FindInt32("sortID", i, &field) == B_NO_ERROR
			&& state.FindBool("sortascending", i, &ascending) == B_NO_ERROR; i++) {
		for (uint32 j = 0; j < fColumns.GetNumItems(); j++) {
			if (fColumns[j]->LogicalFieldNum() == field) {
				msg.AddString("sortattrib", fColumns[j]->GetAttributeName());
				msg.AddBool("sortup", ascending);
				break;
			}
		}
	}
}


void
ShareResultsView::RestoreSorting(const BMessage& msg)
{
	const char* attrib;
	bool ascending, first = true;
	for (int32 i = 0; msg.FindString("sortattrib", i, &attrib) == B_NO_ERROR
			&& msg.FindBool("sortup", i, &ascending) == B_NO_ERROR; i++) {
		for (uint32 j = 0; j < fColumns.GetNumItems(); j++) {
			if (strcmp(fColumns[j]->GetAttributeName(), attrib) == 0) {
				SetSortColumn(fColumns[j], (first == false), ascending);
				first = false;
				break;
			}
		}
	}
}


} // namespace beshare
