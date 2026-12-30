/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef NETWORK_SHARE_PASSWORD_H
#define NETWORK_SHARE_PASSWORD_H


#include <String.h>
#include <SupportDefs.h>

#include <sys/types.h>


/*!	Gets the password of a network share from its person's own key store to
	smbfs (#5151).

	The key store only answers the person, and may ask them first whether it
	is to tell. The kernel mounts and unmounts nothing else while it mounts a
	volume, so smbfs cannot be the one that waits for that. Before the mount,
	this program is started once more. That one becomes the person, asks the
	key store, and writes the password to a FIFO that only uid 0 can open.
	smbfs reads it there and then becomes the person too. The password is
	never an argument, in a file or in a log, and this server does not read it.
*/
class NetworkSharePassword {
public:
								NetworkSharePassword();
								~NetworkSharePassword();

			// Waits for the person's answer if there is a question.
			// B_NO_INIT: their key store is not open (yet).
			// B_CANCELED: it is not in there, or they said no.
			status_t			Fetch(uid_t owner, int32 id, const char* key,
									const char* user);

			// where smbfs reads it, as long as this object is there
			const char*			Path() const
									{ return fPath.String(); }

	// the program that Fetch() starts, "mount_server --share-password"
	static	bool				IsHelper(int argc, char** argv);
	static	int					RunHelper();

private:
			BString				fPath;
			int					fFD;
};


// The folder with the mount points, made if it is not there.
status_t	make_network_share_folder();


#endif	// NETWORK_SHARE_PASSWORD_H
