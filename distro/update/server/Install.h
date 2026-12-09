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
	// list entry, and the file name of the active package it replaces.
			BObjectList<ChannelPackage> packages;
			BStringList			replaces;
			int32				unchanged;
			int32				notInstalled;
				// list entries whose package is not active here: skipped
			BString				buildId;
				// the list's build id, for a file name of its own
};


// sha256 of a file.
status_t	sha256_file(const char* path, uint8* digest, off_t* _size = NULL);

// The package state the system runs: empty for the newest, otherwise the
// name of an old state folder ("state_...") that the loader started.
status_t	active_state_name(BString& name, BString& error);

// Compares the list with the active system packages.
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


#endif	// INSTALL_H
