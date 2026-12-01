/*
 * Copyright 2001-2010, Haiku.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Michael Pfeiffer
 */
#ifndef _JOB_LISTVIEW_H
#define _JOB_LISTVIEW_H


#include <Bitmap.h>
#include <ListItem.h>
#include <ListView.h>
#include <String.h>


class Job;
class JobItem;
class SpoolFolder;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
class Folder;
// SPDX-SnippetEnd


class JobListView : public BListView {
	typedef BListView Inherited;
public:
								JobListView(BRect frame);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
								// For a layout: the Settings page.
								JobListView(const char* name);
// SPDX-SnippetEnd
								~JobListView();

			void				AttachedToWindow();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// A SpoolFolder, or another Folder of libprintutils.
			void				SetSpoolFolder(Folder* folder);
// SPDX-SnippetEnd

			void				AddJob(Job* job);
			void				RemoveJob(Job* job);
			void				UpdateJob(Job* job);

			JobItem* 			SelectedItem() const;

			void				RestartJob();
			void				CancelJob();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// Cancels through print_server's admin request
			// (R5_PSRV_CANCEL_JOB), so a person who may not write the
			// printer folder can cancel their own job.
			status_t			CancelJob(JobItem* item);
			// A failed job tried again (R5_PSRV_RESTART_JOB). Its row
			// button says Restart instead of Cancel.
			status_t			RestartJob(JobItem* item);

			// A Cancel button at the right of every row; a click on it
			// sends kMsgCancelJob with "index" (int32) to the target.
			void				SetRowButtons(bool show);
			bool				HasRowButtons() const
									{ return fRowButtons; }

	virtual	void				MouseDown(BPoint where);
// SPDX-SnippetEnd

private:
			JobItem* 			FindJob(Job* job) const;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT

			bool				fRowButtons;
// SPDX-SnippetEnd
};


class JobItem : public BListItem {
public:
								JobItem(Job* job);
								~JobItem();

			void				Update();

			void				Update(BView *owner, const BFont *font);
			void				DrawItem(BView *owner, BRect bounds,
									bool complete);

			Job* 				GetJob() const { return fJob; }
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// The Cancel button of this row inside bounds, for a list
			// with row buttons.
			BRect				CancelFrame(BRect bounds) const;
			bool				CanCancel() const;
// SPDX-SnippetEnd

private:
			Job*				fJob;
			BBitmap*			fIcon;
			BString				fName;
			BString				fPages;
			BString				fStatus;
			BString				fSize;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			BString				fAccount;
// SPDX-SnippetEnd
};

#endif // _JOB_LISTVIEW_H
