/*
 * Copyright 2026, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef NETWORK_SHARES_H
#define NETWORK_SHARES_H


#include <Locker.h>
#include <Message.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Messenger.h>
// SPDX-SnippetEnd
#include <ObjectList.h>
#include <String.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <R5Admin.h>
// SPDX-SnippetEnd


/*!	The shares of other machines that are mounted here: which there are, and
	mounting them, in particular when the system starts.

	Mounting means waiting for a server, which may not be there, and so does
	everything else that ends up asking the network. All of that is done by a
	thread of its own, and those who asked get their reply from there.
*/
class NetworkShares {
public:
								NetworkShares();
								~NetworkShares();

			status_t			Init();

			void				MountAtStartup();
			void				NetworkChanged();
			void				VolumeUnmounted(dev_t device);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A request from the mount server's admin port (MountServer.h).
			void				HandleRequest(BMessage* request,
									const r5_admin_sender& sender,
									BMessage* reply);
	// SPDX-SnippetEnd

private:
			struct Share;
			struct Job;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
			void				_GetShares(BMessage& reply, uid_t sender,
									bool elevated);
			status_t			_SetShare(const BMessage& message, int32& _id,
									uid_t sender, bool elevated);
			status_t			_RemoveShare(int32 id);

			status_t			_AddJob(uint32 what, int32 id,
									BMessage* request, uid_t sender = 0,
									bool elevated = true,
									const BMessenger& replyTo = BMessenger());
			void				_Reply(const Job& job, status_t error);
	static	bool				_MayUse(const Share& share, uid_t sender,
									bool elevated);
	static	BString				_MountPointFor(const Share& share);
	// SPDX-SnippetEnd

	static	status_t			_WorkerEntry(void* data);
			void				_Worker();
			void				_Retry();
			void				_CheckPasswords();
			status_t			_Mount(int32 id, bool byUser);
			status_t			_Unmount(int32 id);

			Share*				_ShareFor(int32 id) const;
			void				_ToMessage(const Share& share,
									BMessage& message) const;

			status_t			_ReadSettings();
			status_t			_WriteSettings();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			void				_ReadSettingsIfMoved();
// SPDX-SnippetEnd

	static	bool				_FindVolume(const Share& share, dev_t& _device,
									BString& _mountPoint);
	static	status_t			_CreateMountPoint(const Share& share,
									BString& _path);
	static	BString				_KeyIdentifier(const Share& share);
	static	status_t			_GetPassword(const Share& share,
									BString& _password);
	static	status_t			_HasPassword(const Share& share);
	static	status_t			_SetPassword(const Share& share,
									const char* password);
	static	bool				_IsWorthTryingAgain(status_t error);
	static	void				_Notify(const Share& share, status_t error);

private:
	mutable	BLocker				fLock;
			BObjectList<Share, true> fShares;
			BObjectList<Job, true> fJobs;
			int32				fNextID;
			thread_id			fWorker;
			sem_id				fWakeUp;
			bigtime_t			fRetryUntil;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			bool				fSettingsMissing;
// SPDX-SnippetEnd
};


#endif	// NETWORK_SHARES_H
