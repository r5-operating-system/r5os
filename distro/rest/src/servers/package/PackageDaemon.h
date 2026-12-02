/*
 * Copyright 2013, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Ingo Weinhold <ingo_weinhold@gmx.de>
 */
#ifndef PACKAGE_DAEMON_H
#define PACKAGE_DAEMON_H


#include <fs_info.h>
#include <Node.h>
#include <ObjectList.h>
#include <VolumeRoster.h>

#include <Server.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <R5Admin.h>
// SPDX-SnippetEnd


class Root;
class Volume;


class PackageDaemon : public BServer {
public:
								PackageDaemon(status_t* _error);
	virtual						~PackageDaemon();

			status_t			Init();

	virtual	void				MessageReceived(BMessage* message);

private:
			typedef BObjectList<Root, true> RootList;

private:
			status_t			_RegisterVolume(dev_t device);
			void				_UnregisterVolume(Volume* volume);

			status_t			_GetOrCreateRoot(const node_ref& nodeRef,
									Root*& _root);
			Root*				_FindRoot(const node_ref& nodeRef) const;
			void				_PutRoot(Root* root);

			Volume*				_FindVolume(dev_t deviceID) const;

			void				_HandleVolumeMounted(const BMessage* message);
			void				_HandleVolumeUnmounted(const BMessage* message);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	static	void				_AdminRequest(BMessage* request,
									const r5_admin_sender& sender,
									BMessage* reply, void* cookie);
			void				_HandleAdminRequest(BMessage* request,
									const r5_admin_sender& sender,
									BMessage* reply);
// SPDX-SnippetEnd

private:
			Root*				fSystemRoot;
			RootList			fRoots;
			BVolumeRoster		fVolumeWatcher;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			port_id				fAdminPort;
// SPDX-SnippetEnd
};



#endif	// PACKAGE_DAEMON_H
