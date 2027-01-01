/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A disk image (.iso) a person opens (#4977, owner's choice A, 13 Dec 2026):
 * registering a file as a disk needs uid 0, so the mount server does it
 * for the person who asks on its admin port, where the kernel names the
 * sender, and only for an image that person may read. The image is mounted
 * read-only with "uid <n> gid <n>", as a USB stick of theirs: every file is
 * theirs, nobody else may open one, and no setuid bit is honoured
 * (fs/r5_fs_owner.h in iso9660 and UDF). The normal Unmount unmounts it,
 * and then the image is unregistered.
 */
#ifndef DISK_IMAGES_H
#define DISK_IMAGES_H


#include <DiskDeviceDefs.h>
#include <Locker.h>
#include <ObjectList.h>
#include <OS.h>
#include <String.h>

#include <R5Admin.h>

#include <sys/stat.h>


class BMessage;


class DiskImages {
public:
								DiskImages();
								~DiskImages();

	static	DiskImages*			Default();

			// From the admin port's thread.
			void				HandleRequest(BMessage* request,
									const r5_admin_sender& sender,
									BMessage* reply);

			// True for a disk device this server registered for a person:
			// only HandleRequest() mounts it, nothing else does.
			bool				IsImageDevice(partition_id device);

			// After the volume of an image was unmounted (the Unmount
			// menu): the image is unregistered.
			void				Unmounted(partition_id device);

			// Images whose volume is gone (unmounted elsewhere) are
			// unregistered.
			void				CleanUp();

			// After a sign-in, a switch or a log out (owner's choice, 13 Dec
			// 2026): the image of someone who is no longer signed in is
			// unmounted and unregistered. While its owner is signed in but
			// hidden it stays theirs, as a USB stick does. True when one is
			// still in use: ask again later.
			bool				KeepSignedIn(const uid_t* signedIn,
									int32 count);

private:
			struct Image;

			status_t			_Mount(const char* path,
									const r5_admin_sender& sender,
									dev_t* _volume);
			status_t			_MountRegistered(Image* image,
									const char* resolved,
									const struct stat& file,
									const r5_admin_sender& sender);
			status_t			_Unmount(Image* image);
			Image*				_FindDevice(partition_id device);
			void				_Forget(Image* image);

			BLocker				fLock;
			BObjectList<Image, true> fImages;
};


#endif	// DISK_IMAGES_H
