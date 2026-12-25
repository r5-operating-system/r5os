/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Counts and erases the files of one person. Plain POSIX, so tests/run.sh
 * can test it on the build computer.
 */
#ifndef ERASER_H
#define ERASER_H


#include <atomic>
#include <set>
#include <string>
#include <utility>

#include <stdint.h>
#include <sys/types.h>


// What to erase, and what never to touch:
// - a folder itself always stays, only what is in it goes;
// - a link is erased as a link, what it points to is not touched;
// - nothing on another disk, and nothing of another person;
// - nothing that Count() did not find;
// - a path that is itself a link is not used at all, and with a top folder
//   no step below that may be a link either.
class Eraser {
public:
	enum Kind {
		kFile,
			// one file
		kFolder,
			// all that is in a folder
		kFolderFiles
			// the files in a folder that Accept() takes, not its folders
	};

	// A file or folder to erase. With a top, which is a folder above path,
	// every step from there has to be a real folder on this device: another
	// disk can be somebody else's work.
	struct Place {
		std::string	path;
		Kind		kind;
		std::string	top;
		dev_t		device;

		bool		counted;
			// Count() found it
		std::set<std::pair<std::string, ino_t> > found;
			// and what was in it, not deeper

					Place(const std::string& path, Kind kind);
	};

	struct Result {
		int64_t		files;
		int64_t		folders;
			// the folders inside, not the folder itself
		int64_t		bytes;
		int64_t		failed;
			// could not be read or erased, or is not this person's
		std::string	firstFailed;
		int			firstError;

					Result();
		void		Add(const Result& other);
	};

	// Owner: whose files. Everything else is left and counted as failed.
							Eraser(uid_t owner, const std::atomic<bool>& stop);
	virtual					~Eraser();

	Result					Count(Place& place);
	// What came into the place since Count() stays, and is no failure.
	Result					Erase(const Place& place);

protected:
	// For kFolderFiles: whether this file is one of them. The answer is 0, or
	// the error when it cannot be told.
	virtual	int				Accept(int folder, const char* name,
								bool& accepted);
	// After each file that was counted or erased.
	virtual	void			Progress(const Result& result);

private:
	Result					_File(const Place& place);
	Result					_Run(const Place& place, Place* counting);
	int						_Open(const Place& place) const;
	void					_Folder(int folder, const std::string& path,
								const Place& place, Place* counting,
								bool inside, Result& result);
	void					_Fail(Result& result, const std::string& path,
								int error);

	const uid_t				fOwner;
	const std::atomic<bool>& fStop;
	bool					fErase;
	dev_t					fDevice;
};


#endif	// ERASER_H
