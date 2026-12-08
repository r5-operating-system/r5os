/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The part the libarchive add-ons of the Archive Kit share (R5Archive.h,
 * docs/LIBR5.md, "Archive Kit"): an add-on is a table of formats and the
 * call that turns on libarchive's readers for them. tar (with tar.gz,
 * tar.bz2, tar.xz and tar.zst), 7z, rar and cab are add-ons of their own
 * that link this as a static library and libarchive.so as a shared one.
 *
 * Not a public interface: programs see only the Archive Kit.
 */
#ifndef _LIB_ARCHIVE_ADD_ON_H
#define _LIB_ARCHIVE_ADD_ON_H


#include <R5Archive.h>


struct archive;


namespace BArchiveKit {


// One format of an add-on.
struct libarchive_format {
	const char*	name;			// archive_format_info::name ("tar.gz")
	const char*	label;			// for people ("Tar.gz")
	const char*	mime_type;
	const char*	extensions;		// "tar.gz tgz"
	uint32		abilities;		// B_ARCHIVE_CAN_READ, B_ARCHIVE_CAN_WRITE
	uint32		options;		// B_ARCHIVE_OPTION_*
	int			formats[2];		// ARCHIVE_FORMAT_* base codes; 0 = unused
	int			filter;			// ARCHIVE_FILTER_*, the compression around it
	float		score;			// how sure Identify() is when it matches

	// Sets up a writer: the format, the compression and the options, with
	// "level" an archive_level. NULL for a format that is only read.
	int			(*set_up_writer)(struct archive* archive, int32 level,
					bool solid);
};


class LibArchiveAddOn : public BArchiveAddOn {
public:
	// "enableReading" turns on, in a new reader, the libarchive formats
	// and filters of every format in the table, and nothing else.
								LibArchiveAddOn(
									const libarchive_format* formats,
									int32 count,
									int (*enableReading)(struct archive*));

	virtual	int32				CountFormats();
	virtual	status_t			GetFormatInfo(int32 index,
									archive_format_info* info);
	virtual	float				Identify(BPositionIO* source, int32* _format);
	virtual	status_t			NewReader(int32 format, BPositionIO* source,
									BArchiveReader** _reader);
	virtual	status_t			NewWriter(int32 format, BPositionIO* target,
									const BMessage& options,
									BArchiveWriterAddOn** _writer);

private:
			const libarchive_format* fFormats;
			int32				fCount;
			int					(*fEnableReading)(struct archive*);
};


// The compression level as a number for libarchive's "compression-level":
// fast, normal and maximum for one compressor.
int32	libarchive_level(int32 level, int32 fast, int32 normal,
			int32 maximum);


}	// namespace BArchiveKit


#endif	// _LIB_ARCHIVE_ADD_ON_H
