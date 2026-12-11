/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */
#ifndef SENDAN_MAIL_STORE_H
#define SENDAN_MAIL_STORE_H


#include <Entry.h>
#include <Messenger.h>
#include <Node.h>
#include <ObjectList.h>
#include <OS.h>
#include <String.h>

#include <map>
#include <set>


class BMessage;
class BPath;
class BQuery;


// What the list shows of one message, read from its MAIL: attributes.
struct MailRecord {
	entry_ref		ref;
	node_ref		node;
	BString			from;
	BString			address;		// MAIL:from, for the search
	BString			to;				// MAIL:to, for the search
	BString			subject;
	BString			thread;
	BString			status;
	time_t			when;
	int32			read;
	int32			account;
	bool			attachment;
	bool			partial;

					MailRecord();
	bool			IsUnread() const { return read == 0; }
	bool			IsFlagged() const { return status == "Starred"; }
	// Reads the attributes again (after a change on disk).
	status_t		Load(const entry_ref& ref);
	// Adds the record to and reads it back from a message (the loader
	// thread hands records to the window this way).
	status_t		AddTo(BMessage* message) const;
	status_t		ReadFrom(const BMessage* message, int32 index);
};


// What a source in the folder column is: a folder of an account, a
// built-in query, or a saved query file in ~/mail/queries.
enum source_kind {
	kSourceFolder,
	kSourceQuery
};


struct MailSource {
					MailSource()
						:
						kind(kSourceQuery),
						attachmentsOnly(false),
						account(-1),
						rank(5)
					{
					}

	source_kind		kind;
	BString			id;
	BString			label;
	entry_ref		folder;			// kSourceFolder
	node_ref		folderNode;		// kSourceFolder, for the unread count
	BString			predicate;		// kSourceQuery
	bool			attachmentsOnly;	// the built-in "With attachments"
	int32			account;		// kSourceFolder: the account's ID
	int32			rank;			// kSourceFolder: 0 Inbox, 3 Junk, 5 other
};


// Fills a list in the background: the messages of a folder, or the result
// of a query. Each batch arrives at the target as kMsgLoaded with
// "generation" (int32), "record" messages and, at the end, "done". A
// query stays live: B_QUERY_UPDATE goes to the target.
class MailLoader {
public:
								MailLoader(BMessenger target);
								~MailLoader();

			// Stops what runs and starts on source. Returns the generation
			// the batches carry.
			int32				Load(const MailSource& source);
			void				Stop();
			int32				Generation() const { return fGeneration; }
			// For the built-in "With attachments": whether a message is
			// multipart/mixed, read from its header.
	static	bool				HasAttachments(const entry_ref& ref);

private:
	static	status_t			_Run(void* data);
			void				_RunFolder();
			void				_RunQuery();
			bool				_Send(BMessage* batch, bool done);

			BMessenger			fTarget;
			MailSource			fSource;
			BQuery*				fQuery;
			thread_id			fThread;
			int32				fGeneration;
			volatile bool		fCancel;
};


// The number of unread messages per folder, from one live query of the
// boot volume. The query's updates go to the target, which hands them to
// Update().
class UnreadCounter {
public:
								UnreadCounter(BMessenger target);
								~UnreadCounter();

			status_t			Start();
			// True when the message changed a count.
			bool				Update(const BMessage* message);
			int32				CountIn(const node_ref& folder) const;
			// Unread mail outside Junk and Trash.
			int32				Total() const;
			// The folders Total() leaves out: Junk, Trash.
			void				SetLeftOut(const std::set<node_ref>& folders);
			// A message went to another folder on the same disk, which the
			// query does not tell; true when a count changed.
			bool				Moved(const node_ref& message,
									const node_ref& folder);

private:
			BQuery*				fQuery;
			std::set<node_ref>	fLeftOut;
			BMessenger			fTarget;
			std::map<node_ref, int32> fCounts;
			std::set<node_ref>	fMessages;
			std::map<node_ref, node_ref> fFolderOf;
};


// The built-in queries and the query files in ~/mail/queries, which
// Sendan, Haiku Mail and Tracker share.
status_t	sendan_queries_directory(BPath* path);
void		sendan_saved_queries(BObjectList<MailSource, true>& sources);
// The predicate of a query file Tracker saved.
status_t	sendan_query_predicate(const entry_ref& ref, BString& predicate);


#endif	// SENDAN_MAIL_STORE_H
