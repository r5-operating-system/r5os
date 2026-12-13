/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Archives as read-only folders (archivefs, docs/design/TRACKER-2027.md,
 * 3a). Mounting needs uid 0, so the mount server mounts an archive for the
 * person who asks through its admin port, where the kernel names the
 * sender, and only an archive that person may read.
 */
#ifndef ARCHIVE_MOUNTS_H
#define ARCHIVE_MOUNTS_H


#include <Locker.h>
#include <OS.h>
#include <ObjectList.h>
#include <String.h>

#include <R5Admin.h>

#include <sys/stat.h>


class BMessage;


// Whether the person "uid" (with "gid" and their other groups) may read the
// regular file at "path", which has no link in it: every folder on the way
// can be entered and the file read. "file" gets its stat.
status_t	check_readable(const char* path, uid_t uid, gid_t gid,
				struct stat& file);


class ArchiveMounts {
public:
								ArchiveMounts();
								~ArchiveMounts();

			// From the admin port's thread.
			void				HandleRequest(BMessage* request,
									const r5_admin_sender& sender,
									BMessage* reply);
			// Every few seconds, on a thread of its own: unmounts what
			// is released or whose program is gone, as soon as nothing
			// in it is open.
			void				Pulse();

private:
			struct Mount;

			status_t			_Mount(const char* path,
									const r5_admin_sender& sender,
									dev_t* _device);
			status_t			_Release(dev_t device,
									const r5_admin_sender& sender);
			status_t			_Source(dev_t device,
									const r5_admin_sender& sender,
									BString& path);
			status_t			_MountSlot(Mount* slot,
									const char* resolved,
									const struct stat& file,
									const r5_admin_sender& sender);
			Mount*				_Find(dev_t device);
			bool				_TryUnmount(Mount* mount);
			void				_CleanUp();
	static	status_t			_PulseThread(void* data);

			BLocker				fLock;
			BObjectList<Mount, true> fMounts;
			int32				fNextNumber;
			sem_id				fQuitSem;
			thread_id			fPulseThread;
};


#endif	// ARCHIVE_MOUNTS_H
