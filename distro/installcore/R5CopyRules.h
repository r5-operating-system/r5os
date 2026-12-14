/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_COPY_RULES_H
#define _R5_COPY_RULES_H

/*!	What an install copies from the live medium: the rules of the R5
	installer's WorkerThread::EntryFilter (distro/rest/src/apps/installer/
	WorkerThread.cpp), in plain C++ so that R5 Setup for Windows
	(docs/design/WINDOWS-SETUP.md, section 5) copies exactly the same.

	The installer still has its own copy of these rules; until it uses this
	class (#5502), a change goes into both.

	Two of the installer's rules are not here, because they depend on the
	running system rather than on the path:
	the packagefs check (an entry on another device than the source is
	only copied at "system"), since a medium read as a plain BFS volume has
	no packagefs mounts; and issue #68, account files kept when the target
	already has them, since the caller adds those paths with Ignore() when
	its target has them.
*/

#include <set>
#include <string>


enum r5_copy_entry_type {
	R5_COPY_FILE,
	R5_COPY_DIRECTORY,
	R5_COPY_LINK,
	R5_COPY_SPECIAL		// block, character, FIFO, socket
};


class R5CopyRules {
public:
	/*!	Says whether a resolv.conf holds "# Static DNS Only" (servers the
		person typed); the caller reads the file.
	*/
	typedef bool		(*StaticDNSHook)(void* cookie);

								R5CopyRules();

			void				Ignore(const char* path);

	/*!	\a path is relative to the root of the medium, without a leading
		slash ("system/settings/etc/passwd"). \a linkTarget is the link's
		contents for R5_COPY_LINK, otherwise NULL.
	*/
			bool				ShouldCopy(const char* path,
									r5_copy_entry_type type,
									const char* linkTarget,
									StaticDNSHook isStaticDNS,
									void* cookie,
									const char** _reason = NULL) const;

private:
			bool				_IsKeptInHome(const std::string& path,
									r5_copy_entry_type type,
									const char* linkTarget) const;

			typedef std::set<std::string> StringSet;

			StringSet			fIgnorePaths;
			StringSet			fEmptyFolders;
			StringSet			fHomeKept;
};


#endif	// _R5_COPY_RULES_H
