/*
 * SPDX-FileCopyrightText: 2026-2027 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef PRIVATE_NAMES_H
#define PRIVATE_NAMES_H


#include <String.h>

#include <utility>
#include <vector>


// Takes the names of people, folders and networks out of a report. Each is
// replaced by a word such as "[folder]". The names come from this computer:
// its accounts, its own name, the disks and the Wi-Fi networks it knows.
class PrivateNames {
public:
	typedef std::pair<int32, int32> Range;
		// the offset and the length of a replaced part, in the new text

								PrivateNames();

			void				AddWord(const char* word,
									const char* replacement);
			// A folder in which everything is somebody's own, with a slash at
			// the end.
			void				AddFolder(const char* path);
			void				AddThisComputer();

			void				Replace(const BString& text, BString& _out,
									std::vector<Range>* _ranges = NULL) const;

private:
			int32				_MatchFolder(const char* text) const;
			int32				_MatchWord(const char* text,
									const char** _replacement) const;

			std::vector<std::pair<BString, BString> > fWords;
			std::vector<BString> fFolders;
};


#endif	// PRIVATE_NAMES_H
