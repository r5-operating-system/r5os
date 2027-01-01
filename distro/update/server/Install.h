/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Installing a channel build on the running system through package_daemon
 * (docs/design/X1-TEST-UPDATER.md, "What travels and how it is applied").
 */
#ifndef INSTALL_H
#define INSTALL_H


#include <ObjectList.h>
#include <String.h>
#include <StringList.h>

#include "Channel.h"


class ChannelClient;


// Where downloads wait until they are checked and committed. Root only.
#define UPDATE_CACHE_DIRECTORY \
	"/boot/system/packages/administrative/r5-update"


struct UpdatePlan {
	// For every package of the list that differs from the active one: the
	// list entry, and the file name of the active package it replaces. A
	// package that comes new has an empty name there.
			BObjectList<ChannelPackage> packages;
			BStringList			replaces;
			int32				unchanged;
			int32				notInstalled;
				// list entries whose package is not active here and that
				// nothing asks for: skipped
			BString				buildId;
				// the list's build id, for a file name of its own
};


// sha256 of a file.
status_t	sha256_file(const char* path, uint8* digest, off_t* _size = NULL);

// The package state the system runs: empty for the newest, otherwise the
// name of an old state folder ("state_...") that the loader started.
status_t	active_state_name(BString& name, BString& error);

// Compares the list with the active system packages. A package that is not
// active here comes along when it is new since the build that runs, or when a
// package of the update requires it; one that was there before was removed by
// somebody and stays away. B_NAME_NOT_FOUND when a requirement of the update
// cannot be met: installing it would leave programs that do not start.
status_t	plan_update(const ChannelList& list, UpdatePlan& plan,
				BString& error);

// Downloads every planned package into UPDATE_CACHE_DIRECTORY and checks
// its size and sha256. A file already there with the right hash is kept.
// Fetches each package from <channel URL>/<packagesPath>/<file>.
status_t	download_packages(ChannelClient& client,
				const BString& packagesPath, const UpdatePlan& plan,
				BString& error);

// One package_daemon transaction: activates the downloaded files and
// deactivates the packages they replace. A new file never has the name of
// the one it replaces (packagefs refuses that): it keeps the list's file
// name, or becomes "<name>-<build id>.hpkg" when that name is in use.
// package_daemon keeps the old ones
// in a state folder. Nothing is changed when it fails.
status_t	commit_update(const UpdatePlan& plan, BString& oldState,
				BString& error);

// Removes the oldest state folders so that at most "keep" remain. Only the
// oldest may go: the loader builds an old state from the newer ones.
status_t	prune_old_states(int32 keep, int32* _removed = NULL);

// Removes downloads that are no longer needed.
void		clean_update_cache();

// Restarts the computer without asking (the registrar quits the programs).
status_t	restart_computer();


// Added 13 Dec 2026 (step 4 and the Software update page).

class BMessage;

// The signed list of the build the service installed last: its packages'
// names, files, sizes and sha256, kept by the service (root, 0600) so that
// the recovery copy checks the running packages against the list they were
// installed from, without the network.
#define INSTALLED_LIST_FILE "/boot/system/settings/r5-update/installed-list"

status_t	save_installed_list(const ChannelList& list);
status_t	load_installed_list(ChannelList& list);

// The active system package of each name: its file in
// /boot/system/packages. B_ENTRY_NOT_FOUND for a name that is not active.
status_t	active_package_file(const BString& name, BString& file,
				BString& error);

// The earlier package states for R5_UPDATE_GET_HISTORY (fields in
// <R5Update.h>, r5_update_get_history()).
status_t	get_history(BMessage& reply, BString& error);

// "Go back to before <date>": one package_daemon transaction that activates
// copies of the packages that were active in "stateName", for every package
// name that is active now with another file, and deactivates those. Packages
// added since then stay. The state folders are not changed (the loader
// builds every state from them). "_count" gets the number of packages put
// back; 0 means nothing to do.
status_t	commit_go_back(const char* stateName, BString& oldState,
				int32* _count, BString& error);


#endif	// INSTALL_H
