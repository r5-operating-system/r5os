/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef SYSTEM_CHECKS_H
#define SYSTEM_CHECKS_H


#include <ObjectList.h>
#include <OS.h>
#include <String.h>
#include <StringList.h>

#include "DiskList.h"

class BMessage;
class BMessenger;


// What the check thread sends to the window: the answer for one disk, and
// that it is done.
enum {
	kMsgSystemsChecked	= 'r5sy',
	kMsgChecksDone		= 'r5sd'
};


// SystemCheck's answer for one disk layout (InstallDisk::layout).
struct install_system_names {
	partition_id		disk;
	BString				layout;
	BStringList			names;
	bool				asleep;
		// Windows is hibernated or was shut down with Fast Startup
	bool				started;
	bool				checked;
};


BString		install_system_list(const BStringList& names);


/*!	Which operating systems are on the disks. SystemCheck runs on a thread
	of its own, as it mounts read-only; its answer is kept per disk layout.
*/
class SystemChecks {
public:
								SystemChecks();
								~SystemChecks();

			void				Start(const DiskList& disks,
									const BMessenger& target, bool mayStart);
			void				Stop();
			void				SetResult(const BMessage* message);
			void				ThreadDone(const BMessage* message);
			void				Apply(DiskList& disks);

private:
	static	status_t			_Thread(void* data);

			BObjectList<install_system_names, true> fNames;
			thread_id			fThread;
			int32				fStop;
};


#endif	// SYSTEM_CHECKS_H
