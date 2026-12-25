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
#include <string>

#include <stdint.h>
#include <sys/types.h>


// What to erase, and what never to touch:
// - a folder itself always stays, only what is in it goes;
// - a link is erased as a link, what it points to is not touched;
// - nothing on another disk, and nothing of another person;
// - a path that is itself a link is not used at all.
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

	struct Result {
		int64_t		files;
		int64_t		bytes;
		int64_t		failed;
			// could not be read or erased, or is not this person's
		std::string	firstFailed;
		int			firstError;

					Result();
		void		Add(const Result& other);
	};

	// Owner: whose files. anyOwner is for a disk that knows no owners.
							Eraser(uid_t owner, const std::atomic<bool>& stop);
	virtual					~Eraser();

	Result					Count(const char* path, Kind kind,
								bool anyOwner = false);
	Result					Erase(const char* path, Kind kind,
								bool anyOwner = false);

protected:
	// For kFolderFiles: whether this file is one of them.
	virtual	bool			Accept(int folder, const char* name);
	// After each file that was counted or erased.
	virtual	void			Progress(const Result& result);

private:
	Result					_Run(const char* path, Kind kind, bool anyOwner,
								bool erase);
	void					_Folder(int folder, const std::string& path,
								Kind kind, Result& result);
	void					_Fail(Result& result, const std::string& path,
								int error);

	const uid_t				fOwner;
	const std::atomic<bool>& fStop;
	bool					fErase;
	bool					fAnyOwner;
	dev_t					fDevice;
};


#endif	// ERASER_H
