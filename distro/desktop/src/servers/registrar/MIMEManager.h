// MIMEManager.h

/*
 * R5 Operating System modifications in this file are MIT, like the original
 * work. They are wrapped in SPDX-Snippet markers. The copyright and license
 * notice above still cover the original work.
 */

#ifndef MIME_MANAGER_H
#define MIME_MANAGER_H

#include <Looper.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <map>
#include <vector>

#include <Messenger.h>
#include <mime/DatabaseLocation.h>
// SPDX-SnippetEnd

#include <mime/Database.h>

#include "RegistrarThreadManager.h"


class MIMEManager : public BLooper,
	private BPrivate::Storage::Mime::Database::NotificationListener {
public:
	MIMEManager();
	virtual ~MIMEManager();

	virtual void MessageReceived(BMessage *message);

private:
	// Database::NotificationListener
	virtual status_t Notify(BMessage* message, const BMessenger& target);

private:
	class DatabaseLocker;

private:
	void HandleSetParam(BMessage *message);
	void HandleDeleteParam(BMessage *message);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	struct UserDatabase;
	bool _Sender(BMessage* message, uid_t& uid);
	BPrivate::Storage::Mime::Database* _DatabaseFor(uid_t uid);
	void _Refresh(uid_t uid, BMessage* message);
	void _Reply(BMessage* message, status_t result);
// SPDX-SnippetEnd

private:
	BPrivate::Storage::Mime::Database fDatabase;
	DatabaseLocker* fDatabaseLocker;
	RegistrarThreadManager fThreadManager;
	BMessenger fManagerMessenger;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	std::map<uid_t, UserDatabase*> fUserDatabases;
	std::map<uid_t, std::vector<BMessenger> > fUserWatchers;
// SPDX-SnippetEnd
};

#endif	// MIME_MANAGER_H
