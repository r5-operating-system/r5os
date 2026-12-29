/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef VIDEO_START_H
#define VIDEO_START_H


#include <SupportDefs.h>


/*!	Remembers that a start with the engines for video began, in a small file. A
	card can give up over the firmware for video, or the computer can stop, and then
	the next start has to draw again without anybody changing a setting.

	The file has the versions of R5 and of the firmware. While both are the same, no
	start with video is tried again.
*/
class VideoStart {
public:
	// The firmware is in "maker" in each of the folders. "driver" is for the log.
	// All text must stay where it is.
								VideoStart(const char* driver, const char* file,
									const char* const* folders, int32 folderCount,
									const char* maker, const char* version);

	// Before the start: whether it may have video. After true the file is on the
	// disk. When a person turned video off, the file goes, so that turning it on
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
			bool				fBegan;
};


#endif	// VIDEO_START_H
