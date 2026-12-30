/*
 * Copyright 2007-2009, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef _MOUNT_SERVER_H
#define _MOUNT_SERVER_H

#include <SupportDefs.h>


const uint32 kMountVolume 			= 'mntv';
const uint32 kMountAllNow			= 'mntn';
const uint32 kSetAutomounterParams 	= 'pmst';
const uint32 kGetAutomounterParams 	= 'gpms';
const uint32 kVolumeMounted			= 'vmtd';
const uint32 kUnmountVolume			= 'umnt';

// Network shares, which the mount server keeps a list of and mounts when the
// system starts. The password of a share is in the key store, and never in a
// request or a reply.
//
// A share is a message with these fields:
//	"id"				int32	what the others below tell the share by
//	"name"				string	what the volume is called
//	"server"			string	host name or address, ":port" if not 445
//	"share"				string
//	"path"				string	the directory of the share to mount, if not
//								all of it
//	"user"				string	a guest if empty
//	"domain"			string
//	"mount at startup"	bool
//	"read only"			bool
//	"encrypt"			bool	SMB3 only
// and, in replies:
//	"has password"		bool
//	"mounted"			bool
//	"device"			int32	if mounted
//	"mount point"		string	if mounted
//	"error"				int32	what the last try to mount it ended with
//
// kGetNetworkShares is answered with all shares, as "share" messages.
// kSetNetworkShare takes the fields of a share: with an "id" that share is
// changed, without one it is added. With "mount" (bool) the share is mounted
// then; one that is mounted and no longer is what it was mounted as is
// mounted anew in any case.
// The other three take an "id".
//
// All are answered with a kNetworkShareReply that has the "request" (int32)
// it answers and, but for kGetNetworkShares, the "id" and "name" of the share
// and an "error" (int32). The answer comes when all is done, which for
// mounting is when the server has answered or was given up on.
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Since 9 Dec 2026 (root services audit R11) the requests above, and
// kMountVolume, kUnmountVolume, kMountAllNow and kSetAutomounterParams, are
// only taken on the server's admin port (r5_admin_send()), where the kernel
// names who asks; the normal messenger ignores them. kGetAutomounterParams
// is still answered there too.
// On the admin port, kGetNetworkShares is answered at once, with the shares
// and an "error". The others are answered at once with an "error" (B_OK when
// the request was taken), and the kNetworkShareReply above goes to the
// messenger "reply to" (BMessenger), if the request has one; it must be a
// messenger of the sender's own team, or the request gets B_NOT_ALLOWED.
// Each person has their own shares: they see, change and mount only the
// ones they added. A share of a person is mounted in a folder only they can
// open. A share from before 9 Dec 2026 has no owner: only an administrator
// (r5_admin_sender_allowed()) sees it, and it becomes theirs when they save
// it; until then it is not mounted.
// Since 30 Dec 2026 (#5151) the password is in the key store of the person,
// who puts it there themself before they send kSetNetworkShare: in the
// keyring kNetworkShareKeyring, under network_share_key() and the user name
// (NetworkShareRules.h). The request says "has password" (bool) when that
// changed, and "new password" (bool) when it is another one now, so that a
// share that is mounted is mounted anew. "mount at startup" is when its person
// signs in, and all of a person's shares are unmounted when they log out. The
// errors of mounting B_NO_INIT and B_CANCELED are about the password: the key
// store is not open, and the password is not in there or was not allowed out.
// kReleaseNetworkShares, only from uid 0, unmounts the shares of the person
// "uid" (int32), who logs out. It is answered at once; when it is done,
// nothing is mounted in the folders "<uid>-<id>" of kNetworkShareFolder.
// kSetAutomounterParams and kMountAllNow need r5_admin_sender_elevated().
// kMountVolume and kUnmountVolume do too, but for a USB stick or memory card
// of the person whose desktop is shown, and a volume of theirs.
// SPDX-SnippetEnd
const uint32 kGetNetworkShares		= 'gnsh';
const uint32 kSetNetworkShare		= 'snsh';
const uint32 kRemoveNetworkShare	= 'rnsh';
const uint32 kMountNetworkShare		= 'mnsh';
const uint32 kUnmountNetworkShare	= 'unsh';
const uint32 kNetworkShareReply		= 'nsrp';
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
const uint32 kReleaseNetworkShares	= 'rlsh';

#define kNetworkShareFolder "/boot/system/var/r5-shares"
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Archives as read-only folders (archivefs, R5Archive.h). Only on the
// server's admin port (r5_admin_send()), where the kernel names who asks.
// kMountArchive takes a "path" (string) and answers with a "device"
// (int32); kReleaseArchive and kArchiveSource take a "device", and
// kArchiveSource answers with the "path". Each reply has an "error".
const uint32 kMountArchive			= 'mnar';
const uint32 kReleaseArchive		= 'rlar';
const uint32 kArchiveSource			= 'srar';
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// A disk image (.iso) opened by someone who is not root (#4977, mountvolume).
// Only on the admin port. kMountDiskImage takes a "path" (string) of an
// ISO 9660 or UDF image the sender may read, registers it as a disk and
// mounts it read-only as the sender's, and answers with the "device"
// (int32, the dev_t of the volume) and an "error": B_BAD_TYPE when it holds
// neither, B_BUSY when the sender has 8 open or the file is registered by
// someone else. The Unmount menu (kUnmountVolume) unmounts it and the
// image is unregistered then.
const uint32 kMountDiskImage		= 'mndi';
// SPDX-SnippetEnd

#define kMountServerSignature "application/x-vnd.Haiku-mount_server"


#endif // _MOUNT_SERVER_H
