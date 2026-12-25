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

	Result					Count(const char* path, Kind kind);
	Result					Erase(const char* path, Kind kind);
	// All that is in a folder on a disk that can be somebody else's work:
	// top is a folder above path, and from there every step has to be a real
	// folder on this device.
	Result					CountBelow(const char* top, const char* path,
								dev_t device);
	Result					EraseBelow(const char* top, const char* path,
								dev_t device);

protected:
	// For kFolderFiles: whether this file is one of them. The answer is 0, or
	// the error when it cannot be told.
	virtual	int				Accept(int folder, const char* name,
								bool& accepted);
	// After each file that was counted or erased.
	virtual	void			Progress(const Result& result);

private:
	Result					_Run(const char* path, Kind kind);
	Result					_RunBelow(const char* top, const char* path,
								dev_t device);
	int						_OpenBelow(const char* top, const char* path,
								dev_t device) const;
	void					_Folder(int folder, const std::string& path,
								Kind kind, Result& result);
	void					_Fail(Result& result, const std::string& path,
								int error);

	const uid_t				fOwner;
	const std::atomic<bool>& fStop;
	bool					fErase;
	dev_t					fDevice;
};


#endif	// ERASER_H
