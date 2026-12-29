/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef VIDEO_START_H
#define VIDEO_START_H


#include <SupportDefs.h>


/*!	Remembers that a start with something that can go wrong began, in a small file:
	the engines for video, or the maker's screen code. A card can give up over the
	firmware for video, a screen can stay black, or the computer can stop, and then
	the next start has to draw again without anybody changing a setting.

	The file has the versions of R5 and of the firmware. While both are the same, no
	such start is tried again.
*/
class VideoStart {
public:
	// The firmware is in "maker" in each of the folders. "driver" and
	// "what" are for the log. All text must stay where it is.
								VideoStart(const char* driver, const char* file,
									const char* const* folders, int32 folderCount,
									const char* maker, const char* version,
									const char* what = "video");

	// Before the start: whether it may have it. After true the file is on the
	// disk. When a person turned it off, the file goes, so that turning it on
	// again is a new try.
			bool				Begin(bool wanted);
	// The card is up and did a job on every engine, or nothing touched the card.
			void				Done();

private:
			uint64				_Firmware() const;
			bool				_IsThere(const char* text) const;
			status_t			_Write(const char* text) const;

			const char*			fDriver;
			const char*			fFile;
			const char* const*	fFolders;
			int32				fFolderCount;
			const char*			fMaker;
			const char*			fVersion;
			const char*			fWhat;
			bool				fBegan;
};


#endif	// VIDEO_START_H
