/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The part the libarchive add-ons of the Archive Kit share (LibArchiveAddOn.h).
 *
 * libarchive reads an archive as a stream, from the start. A reader walks
 * the headers once when it opens, and keeps one libarchive handle open
 * after that: an entry after the last one read is reached by reading on,
 * an earlier one by starting again. Tracker and archivefs read entries in
 * order, so a solid 7z or rar archive is unpacked once, not once per file.
 *
 * The limits are those of the zip add-on: at most 100000 entries, no more
 * data than an entry declares, an entry above 32 MB unpacked into a file in
 * /tmp that is gone when it is closed, and only when that leaves 512 MB
 * free. An encrypted entry is shown but not opened (B_NOT_SUPPORTED): no
 * crypto library is linked.
 */


#include "LibArchiveAddOn.h"

#include <DataIO.h>
#include <File.h>
#include <String.h>

#include <archive.h>
#include <archive_entry.h>

#include <errno.h>
#include <new>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <map>
#include <vector>


using namespace BArchiveKit;


namespace {


static const off_t kMaxInMemory = 32 * 1024 * 1024;
static const off_t kKeepFree = 512 * 1024 * 1024;
static const size_t kMaxEntries = 100000;
static const size_t kBufferSize = 64 * 1024;


// #pragma mark - FileDescriptorIO


// A temporary file, already unlinked: what is in it lives as long as the
// descriptor. The same as in the zip add-on.
class FileDescriptorIO : public BPositionIO {
public:
	FileDescriptorIO(int fd)
		:
		fFD(fd),
		fPosition(0)
	{
	}

	virtual ~FileDescriptorIO()
	{
		close(fFD);
	}

	virtual ssize_t ReadAt(off_t position, void* buffer, size_t size)
	{
		ssize_t done = pread(fFD, buffer, size, position);
		return done < 0 ? (ssize_t)errno : done;
	}

	virtual ssize_t WriteAt(off_t position, const void* buffer, size_t size)
	{
		ssize_t done = pwrite(fFD, buffer, size, position);
		return done < 0 ? (ssize_t)errno : done;
	}

	virtual off_t Seek(off_t position, uint32 seekMode)
	{
		off_t size;
		switch (seekMode) {
			case SEEK_SET:
				fPosition = position;
				break;
			case SEEK_CUR:
				fPosition += position;
				break;
			case SEEK_END:
				if (GetSize(&size) != B_OK)
					return B_ERROR;
				fPosition = size + position;
				break;
			default:
				return B_BAD_VALUE;
		}
		return fPosition;
	}

	virtual off_t Position() const
	{
		return fPosition;
	}

	virtual status_t GetSize(off_t* size) const
	{
		struct stat st;
		if (fstat(fFD, &st) != 0)
			return errno;
		*size = st.st_size;
		return B_OK;
	}

private:
	int		fFD;
	off_t	fPosition;
};


// A place for "size" bytes: memory up to 32 MB, else a file in /tmp, and
// only when the disk keeps 512 MB free after it.
static status_t
new_data(off_t size, BPositionIO** _data)
{
	if (size <= kMaxInMemory) {
		BMallocIO* memory = new(std::nothrow) BMallocIO;
		if (memory == NULL)
			return B_NO_MEMORY;
		if (size > 0 && memory->SetSize(size) != B_OK) {
			delete memory;
			return B_NO_MEMORY;
		}
		*_data = memory;
		return B_OK;
	}

	struct statvfs space;
	if (statvfs("/tmp", &space) != 0
		|| (off_t)space.f_bavail * (off_t)space.f_frsize < size + kKeepFree)
		return B_DEVICE_FULL;
	char path[] = "/tmp/archive-XXXXXX";
	int fd = mkstemp(path);
	if (fd < 0)
		return errno;
	unlink(path);
	*_data = new(std::nothrow) FileDescriptorIO(fd);
	if (*_data == NULL) {
		close(fd);
		return B_NO_MEMORY;
	}
	return B_OK;
}


// #pragma mark - Paths


// The path of an entry as the kit gives it: no '/' at the end, no "."
// and no "//". False for one that starts at the root ("/" or a backslash)
// or climbs out with "..": such an entry is not given out at all. The same
// as in the zip add-on.
static bool
clean_path(const char* raw, BString& clean)
{
	clean = "";
	if (raw == NULL || raw[0] == '/' || raw[0] == '\\')
		return false;
	BString part;
	const char* p = raw;
	while (true) {
		char c = *p;
		if (c == '/' || c == '\\' || c == '\0') {
			if (part == "..")
				return false;
			if (part.Length() > 0 && part != ".") {
				if (clean.Length() > 0)
					clean << '/';
				clean << part;
			}
			part = "";
			if (c == '\0')
				break;
		} else
			part << c;
		p++;
	}
	return clean.Length() > 0 && clean.Length() < B_PATH_NAME_LENGTH;
}


// UTF-8 when libarchive knows the name's character set, else the bytes as
// they are in the archive.
static const char*
entry_path(struct archive_entry* entry)
{
	const char* path = archive_entry_pathname_utf8(entry);
	return path != NULL ? path : archive_entry_pathname(entry);
}


static const char*
entry_symlink(struct archive_entry* entry)
{
	const char* link = archive_entry_symlink_utf8(entry);
	return link != NULL ? link : archive_entry_symlink(entry);
}


static const char*
entry_hardlink(struct archive_entry* entry)
{
	const char* link = archive_entry_hardlink_utf8(entry);
	return link != NULL ? link : archive_entry_hardlink(entry);
}


// #pragma mark - The source


// libarchive reads the archive through these callbacks, from a position of
// its own, so the BPositionIO is never moved under another reader.
struct Source {
	BPositionIO*	io;
	off_t			position;
	off_t			size;
	char			buffer[kBufferSize];
};


static la_ssize_t
read_source(struct archive* archive, void* cookie, const void** _buffer)
{
	Source* source = (Source*)cookie;
	ssize_t done = source->io->ReadAt(source->position, source->buffer,
		sizeof(source->buffer));
	if (done < 0) {
		archive_set_error(archive, EIO, "The archive could not be read");
		return ARCHIVE_FATAL;
	}
	source->position += done;
	*_buffer = source->buffer;
	return done;
}


static la_int64_t
skip_source(struct archive* archive, void* cookie, la_int64_t request)
{
	(void)archive;
	Source* source = (Source*)cookie;
	if (request <= 0 || source->position >= source->size)
		return 0;
	off_t skip = source->size - source->position;
	if (request < skip)
		skip = request;
	source->position += skip;
	return skip;
}


static la_int64_t
seek_source(struct archive* archive, void* cookie, la_int64_t offset,
	int whence)
{
	(void)archive;
	Source* source = (Source*)cookie;
	off_t base;
	switch (whence) {
		case SEEK_SET:
			base = 0;
			break;
		case SEEK_CUR:
			base = source->position;
			break;
		case SEEK_END:
			base = source->size;
			break;
		default:
			return ARCHIVE_FATAL;
	}
	if ((offset > 0 && base > INT64_MAX - offset) || base + offset < 0)
		return ARCHIVE_FATAL;
	source->position = base + offset;
	return source->position;
}


// A new libarchive reader on "source", with only the formats and filters
// "enable" turns on. NULL when libarchive refuses.
static struct archive*
open_reader(Source* source, int (*enable)(struct archive*))
{
	source->position = 0;
	struct archive* archive = archive_read_new();
	if (archive == NULL)
		return NULL;
	if (enable(archive) < ARCHIVE_WARN
		|| archive_read_set_read_callback(archive, &read_source) != ARCHIVE_OK
		|| archive_read_set_skip_callback(archive, &skip_source) != ARCHIVE_OK
		|| archive_read_set_seek_callback(archive, &seek_source) != ARCHIVE_OK
		|| archive_read_set_callback_data(archive, source) != ARCHIVE_OK
		|| archive_read_open1(archive) != ARCHIVE_OK) {
		archive_read_free(archive);
		return NULL;
	}
	return archive;
}


static Source*
new_source(BPositionIO* io)
{
	off_t size;
	if (io == NULL || io->GetSize(&size) != B_OK || size < 0)
		return NULL;
	Source* source = new(std::nothrow) Source;
	if (source == NULL)
		return NULL;
	source->io = io;
	source->position = 0;
	source->size = size;
	return source;
}


// Whether the archive libarchive found is "format": the same format and
// the same compression around it. Valid after the first header.
static bool
is_format(struct archive* archive, const libarchive_format& format)
{
	int base = archive_format(archive) & ARCHIVE_FORMAT_BASE_MASK;
	if (base == 0 || (base != format.formats[0] && base != format.formats[1]))
		return false;
	return archive_filter_code(archive, 0) == format.filter;
}


// #pragma mark - LibArchiveReader


struct Entry {
	archive_entry_info	info;
	int32				header;		// the header's number in the archive
	int32				data;		// the entry whose data this is (hard links)
	bool				encrypted;
	BString				link;
};


class LibArchiveReader : public BArchiveReader {
public:
								LibArchiveReader(BPositionIO* source,
									const libarchive_format& format,
									int (*enable)(struct archive*));
	virtual						~LibArchiveReader();

			status_t			Init();

	virtual	int32				CountEntries();
	virtual	status_t			GetEntryInfo(int32 index,
									archive_entry_info* info);
	virtual	status_t			OpenEntry(int32 index, BPositionIO** _data);
	virtual	status_t			ReadLink(int32 index, char* buffer,
									size_t size);

private:
			status_t			_Open();
			void				_Close();
			status_t			_MoveTo(int32 header);
			status_t			_Count(off_t* _size);

			BPositionIO*		fIO;
			Source*				fSource;
			const libarchive_format& fFormat;
			int					(*fEnable)(struct archive*);
			struct archive*		fArchive;
			int32				fHeader;
			bool				fDataRead;
			char*				fBuffer;
			std::vector<Entry>	fEntries;
};


LibArchiveReader::LibArchiveReader(BPositionIO* source,
	const libarchive_format& format, int (*enable)(struct archive*))
	:
	fIO(source),
	fSource(NULL),
	fFormat(format),
	fEnable(enable),
	fArchive(NULL),
	fHeader(-1),
	fDataRead(false),
	fBuffer(NULL)
{
}


LibArchiveReader::~LibArchiveReader()
{
	_Close();
	free(fBuffer);
	delete fSource;
	delete fIO;
}


status_t
LibArchiveReader::_Open()
{
	_Close();
	fArchive = open_reader(fSource, fEnable);
	fHeader = -1;
	fDataRead = false;
	return fArchive != NULL ? B_OK : B_BAD_DATA;
}


void
LibArchiveReader::_Close()
{
	if (fArchive != NULL)
		archive_read_free(fArchive);
	fArchive = NULL;
	fHeader = -1;
	fDataRead = false;
}


// Makes "header" the current header, its data not read yet: by reading on
// when it comes later, else from the start.
status_t
LibArchiveReader::_MoveTo(int32 header)
{
	if (fArchive == NULL || header < fHeader
		|| (header == fHeader && fDataRead)) {
		status_t status = _Open();
		if (status != B_OK)
			return status;
	}
	while (fHeader < header) {
		struct archive_entry* entry;
		int result = archive_read_next_header(fArchive, &entry);
		if (result == ARCHIVE_EOF || result < ARCHIVE_WARN) {
			_Close();
			return B_BAD_DATA;
		}
		fHeader++;
		fDataRead = false;
	}
	return B_OK;
}


// The size of the current entry's data, by reading it: for an entry whose
// header does not say.
status_t
LibArchiveReader::_Count(off_t* _size)
{
	off_t size = 0;
	while (true) {
		la_ssize_t done = archive_read_data(fArchive, fBuffer, kBufferSize);
		if (done < 0)
			return B_BAD_DATA;
		if (done == 0)
			break;
		if (size > INT64_MAX - done)
			return B_BAD_DATA;
		size += done;
	}
	fDataRead = true;
	*_size = size;
	return B_OK;
}


status_t
LibArchiveReader::Init()
{
	fSource = new_source(fIO);
	fBuffer = (char*)malloc(kBufferSize);
	if (fSource == NULL || fBuffer == NULL)
		return B_NO_MEMORY;
	status_t status = _Open();
	if (status != B_OK)
		return status;

	// The last entry of a path wins, as when tar unpacks an archive that
	// has a file twice; a hard link points to the entry before it.
	std::map<BString, int32> byPath;
	while (true) {
		struct archive_entry* header;
		int result = archive_read_next_header(fArchive, &header);
		if (result == ARCHIVE_EOF)
			break;
		if (result < ARCHIVE_WARN) {
			// A broken or cut-off archive shows what came before the break.
			if (fHeader < 0) {
				_Close();
				return B_BAD_DATA;
			}
			break;
		}
		fHeader++;
		fDataRead = false;
		if (fHeader == 0 && !is_format(fArchive, fFormat)) {
			_Close();
			return B_BAD_DATA;
		}
		if (fEntries.size() >= kMaxEntries) {
			_Close();
			return B_BAD_DATA;
		}

		BString path;
		if (!clean_path(entry_path(header), path))
			continue;

		Entry entry;
		memset(&entry.info, 0, sizeof(entry.info));
		strlcpy(entry.info.path, path.String(), sizeof(entry.info.path));
		entry.header = fHeader;
		entry.data = (int32)fEntries.size();
		entry.encrypted = false;
		mode_t permissions = archive_entry_perm(header) & 0777;
		mode_t type = archive_entry_filetype(header);
		const char* hardLink = entry_hardlink(header);

		if (hardLink != NULL) {
			BString target;
			if (!clean_path(hardLink, target))
				continue;
			std::map<BString, int32>::iterator found = byPath.find(target);
			if (found == byPath.end())
				continue;
			const Entry& linked = fEntries[found->second];
			if (!S_ISREG(linked.info.mode))
				continue;
			entry.info.mode = S_IFREG
				| (permissions != 0 ? permissions : linked.info.mode & 0777);
			entry.info.size = linked.info.size;
			entry.data = linked.data;
			entry.encrypted = linked.encrypted;
		} else if (type == AE_IFDIR) {
			entry.info.mode = S_IFDIR | (permissions != 0 ? permissions : 0755);
		} else if (type == AE_IFLNK) {
			const char* link = entry_symlink(header);
			if (link == NULL || link[0] == '\0'
				|| strlen(link) >= B_PATH_NAME_LENGTH)
				continue;
			entry.link = link;
			entry.info.mode = S_IFLNK | 0777;
			entry.info.size = entry.link.Length();
		} else if (type == AE_IFREG) {
			entry.info.mode = S_IFREG | (permissions != 0 ? permissions : 0644);
			entry.encrypted = archive_entry_is_data_encrypted(header) != 0;
			if (archive_entry_size_is_set(header)
				&& archive_entry_size(header) >= 0) {
				entry.info.size = archive_entry_size(header);
			} else if (!entry.encrypted) {
				off_t size;
				if (_Count(&size) != B_OK)
					break;
				entry.info.size = size;
			}
		} else {
			// Devices, pipes and sockets are not shown.
			continue;
		}
		entry.info.modified = archive_entry_mtime(header);

		byPath[path] = (int32)fEntries.size();
		fEntries.push_back(entry);
	}
	_Close();
	return B_OK;
}


int32
LibArchiveReader::CountEntries()
{
	return (int32)fEntries.size();
}


status_t
LibArchiveReader::GetEntryInfo(int32 index, archive_entry_info* info)
{
	if (index < 0 || index >= (int32)fEntries.size() || info == NULL)
		return B_BAD_INDEX;
	*info = fEntries[index].info;
	return B_OK;
}


status_t
LibArchiveReader::OpenEntry(int32 index, BPositionIO** _data)
{
	if (index < 0 || index >= (int32)fEntries.size() || _data == NULL)
		return B_BAD_INDEX;
	const Entry& entry = fEntries[index];
	if (S_ISDIR(entry.info.mode))
		return B_IS_A_DIRECTORY;
	if (!S_ISREG(entry.info.mode))
		return B_BAD_TYPE;
	const Entry& source = fEntries[entry.data];
	if (source.encrypted)
		return B_NOT_SUPPORTED;

	off_t size = entry.info.size;
	BPositionIO* data = NULL;
	status_t status = new_data(size, &data);
	if (status != B_OK)
		return status;
	if (data == NULL)
		return B_NO_MEMORY;
	status = _MoveTo(source.header);
	if (status != B_OK) {
		delete data;
		return status;
	}

	// No more than the size the archive declares, whatever the compressed
	// data holds; less is a broken archive.
	off_t done = 0;
	while (done < size) {
		size_t chunk = kBufferSize;
		if ((off_t)chunk > size - done)
			chunk = (size_t)(size - done);
		la_ssize_t got = archive_read_data(fArchive, fBuffer, chunk);
		if (got <= 0) {
			_Close();
			delete data;
			return B_BAD_DATA;
		}
		ssize_t written = data->WriteAt(done, fBuffer, got);
		if (written != got) {
			_Close();
			delete data;
			return written < 0 ? (status_t)written : B_DEVICE_FULL;
		}
		done += got;
	}
	fDataRead = true;
	data->Seek(0, SEEK_SET);
	*_data = data;
	return B_OK;
}


status_t
LibArchiveReader::ReadLink(int32 index, char* buffer, size_t size)
{
	if (index < 0 || index >= (int32)fEntries.size() || buffer == NULL
		|| size == 0)
		return B_BAD_INDEX;
	if (!S_ISLNK(fEntries[index].info.mode))
		return B_BAD_TYPE;
	strlcpy(buffer, fEntries[index].link.String(), size);
	return B_OK;
}


// #pragma mark - LibArchiveWriter


class LibArchiveWriter : public BArchiveWriterAddOn {
public:
								LibArchiveWriter(BPositionIO* target);
	virtual						~LibArchiveWriter();

			status_t			Init(const libarchive_format& format,
									int32 level, bool solid);

	virtual	status_t			Add(const archive_entry_info& info,
									BDataIO* data);
	virtual	status_t			Finish();

private:
	static	la_ssize_t			_Write(struct archive* archive, void* cookie,
									const void* buffer, size_t length);

			status_t			_AddFile(struct archive_entry* entry,
									off_t size, BDataIO* data);

			BPositionIO*		fTarget;
			struct archive*		fArchive;
			char*				fBuffer;
};


LibArchiveWriter::LibArchiveWriter(BPositionIO* target)
	:
	fTarget(target),
	fArchive(NULL),
	fBuffer(NULL)
{
}


LibArchiveWriter::~LibArchiveWriter()
{
	if (fArchive != NULL) {
		// Not finished: nothing more is written. The kit removes the file.
		archive_write_fail(fArchive);
		archive_write_free(fArchive);
	}
	free(fBuffer);
	delete fTarget;
}


la_ssize_t
LibArchiveWriter::_Write(struct archive* archive, void* cookie,
	const void* buffer, size_t length)
{
	BPositionIO* target = (BPositionIO*)cookie;
	ssize_t done = target->Write(buffer, length);
	if (done < 0 || (size_t)done != length) {
		archive_set_error(archive, EIO, "The archive could not be written");
		return ARCHIVE_FATAL;
	}
	return done;
}


status_t
LibArchiveWriter::Init(const libarchive_format& format, int32 level,
	bool solid)
{
	if (format.set_up_writer == NULL)
		return B_NOT_SUPPORTED;
	fBuffer = (char*)malloc(kBufferSize);
	fArchive = archive_write_new();
	if (fBuffer == NULL || fArchive == NULL)
		return B_NO_MEMORY;
	if (format.set_up_writer(fArchive, level, solid) < ARCHIVE_WARN)
		return B_ERROR;
	if (archive_write_open2(fArchive, fTarget, NULL, &_Write, NULL, NULL)
			!= ARCHIVE_OK)
		return B_ERROR;
	return B_OK;
}


status_t
LibArchiveWriter::_AddFile(struct archive_entry* entry, off_t size,
	BDataIO* data)
{
	archive_entry_set_size(entry, size);
	if (archive_write_header(fArchive, entry) < ARCHIVE_WARN)
		return B_ERROR;
	off_t left = size;
	while (left > 0) {
		size_t chunk = kBufferSize;
		if ((off_t)chunk > left)
			chunk = (size_t)left;
		ssize_t got = data->Read(fBuffer, chunk);
		if (got < 0)
			return (status_t)got;
		// Shorter than the size it was given: the header already says
		// more, so the archive would be broken.
		if (got == 0)
			return B_BAD_DATA;
		if (archive_write_data(fArchive, fBuffer, got) < 0)
			return B_ERROR;
		left -= got;
	}
	return B_OK;
}


status_t
LibArchiveWriter::Add(const archive_entry_info& info, BDataIO* data)
{
	if (fArchive == NULL)
		return B_NO_INIT;
	BString path;
	if (!clean_path(info.path, path))
		return B_BAD_VALUE;
	if (!S_ISDIR(info.mode) && data == NULL)
		return B_BAD_VALUE;

	struct archive_entry* entry = archive_entry_new();
	if (entry == NULL)
		return B_NO_MEMORY;
	archive_entry_set_pathname_utf8(entry, path.String());
	archive_entry_set_mtime(entry, info.modified, 0);
	archive_entry_set_perm(entry, info.mode & 0777);

	status_t status = B_OK;
	if (S_ISDIR(info.mode)) {
		archive_entry_set_filetype(entry, AE_IFDIR);
		archive_entry_set_size(entry, 0);
		if (archive_write_header(fArchive, entry) < ARCHIVE_WARN)
			status = B_ERROR;
	} else if (S_ISLNK(info.mode)) {
		// The data of a link is where it points.
		char target[B_PATH_NAME_LENGTH];
		size_t length = 0;
		while (length < sizeof(target) - 1) {
			ssize_t got = data->Read(target + length,
				sizeof(target) - 1 - length);
			if (got < 0) {
				status = (status_t)got;
				break;
			}
			if (got == 0)
				break;
			length += got;
		}
		target[length] = '\0';
		if (status == B_OK && length == 0)
			status = B_BAD_VALUE;
		if (status == B_OK) {
			archive_entry_set_filetype(entry, AE_IFLNK);
			archive_entry_set_symlink_utf8(entry, target);
			archive_entry_set_size(entry, 0);
			if (archive_write_header(fArchive, entry) < ARCHIVE_WARN)
				status = B_ERROR;
		}
	} else {
		archive_entry_set_filetype(entry, AE_IFREG);
		off_t size = info.size;
		if (size >= 0)
			status = _AddFile(entry, size, data);
		else {
			// The header comes before the data and holds its size: data
			// of unknown size is gathered in a file in /tmp first.
			char spillPath[] = "/tmp/archive-XXXXXX";
			int fd = mkstemp(spillPath);
			if (fd < 0)
				status = errno;
			else {
				unlink(spillPath);
				FileDescriptorIO spill(fd);
				size = 0;
				while (true) {
					ssize_t got = data->Read(fBuffer, kBufferSize);
					if (got < 0) {
						status = (status_t)got;
						break;
					}
					if (got == 0)
						break;
					if (spill.WriteAt(size, fBuffer, got) != got) {
						status = B_DEVICE_FULL;
						break;
					}
					size += got;
				}
				if (status == B_OK) {
					spill.Seek(0, SEEK_SET);
					status = _AddFile(entry, size, &spill);
				}
			}
		}
	}
	archive_entry_free(entry);
	return status;
}


status_t
LibArchiveWriter::Finish()
{
	if (fArchive == NULL)
		return B_NO_INIT;
	int result = archive_write_close(fArchive);
	archive_write_free(fArchive);
	fArchive = NULL;
	if (result != ARCHIVE_OK)
		return B_ERROR;
	BFile* file = dynamic_cast<BFile*>(fTarget);
	if (file != NULL)
		file->Sync();
	return B_OK;
}


}	// namespace


// #pragma mark - LibArchiveAddOn


LibArchiveAddOn::LibArchiveAddOn(const libarchive_format* formats,
	int32 count, int (*enableReading)(struct archive*))
	:
	fFormats(formats),
	fCount(count),
	fEnableReading(enableReading)
{
}


int32
LibArchiveAddOn::CountFormats()
{
	return fCount;
}


status_t
LibArchiveAddOn::GetFormatInfo(int32 index, archive_format_info* info)
{
	if (index < 0 || index >= fCount || info == NULL)
		return B_BAD_INDEX;
	const libarchive_format& format = fFormats[index];
	memset(info, 0, sizeof(*info));
	strlcpy(info->name, format.name, sizeof(info->name));
	strlcpy(info->label, format.label, sizeof(info->label));
	strlcpy(info->mime_type, format.mime_type, sizeof(info->mime_type));
	strlcpy(info->extensions, format.extensions, sizeof(info->extensions));
	info->abilities = format.abilities;
	info->options = format.options;
	// Owner's choice 16 (7 Dec 2026): on for every new format.
	info->open_as_folder = true;
	return B_OK;
}


float
LibArchiveAddOn::Identify(BPositionIO* source, int32* _format)
{
	Source* reading = new_source(source);
	if (reading == NULL)
		return 0;
	float score = 0;
	struct archive* archive = open_reader(reading, fEnableReading);
	if (archive != NULL) {
		struct archive_entry* entry;
		int result = archive_read_next_header(archive, &entry);
		// An empty archive has a format too.
		if (result == ARCHIVE_OK || result == ARCHIVE_WARN
			|| result == ARCHIVE_EOF) {
			for (int32 i = 0; i < fCount; i++) {
				if ((fFormats[i].abilities & B_ARCHIVE_CAN_READ) != 0
					&& is_format(archive, fFormats[i])) {
					score = fFormats[i].score;
					if (_format != NULL)
						*_format = i;
					break;
				}
			}
		}
		archive_read_free(archive);
	}
	delete reading;
	return score;
}


status_t
LibArchiveAddOn::NewReader(int32 format, BPositionIO* source,
	BArchiveReader** _reader)
{
	if (format < 0 || format >= fCount || source == NULL || _reader == NULL
		|| (fFormats[format].abilities & B_ARCHIVE_CAN_READ) == 0) {
		delete source;
		return B_BAD_VALUE;
	}
	LibArchiveReader* reader = new(std::nothrow) LibArchiveReader(source,
		fFormats[format], fEnableReading);
	if (reader == NULL) {
		delete source;
		return B_NO_MEMORY;
	}
	status_t status = reader->Init();
	if (status != B_OK) {
		delete reader;
		return status;
	}
	*_reader = reader;
	return B_OK;
}


status_t
LibArchiveAddOn::NewWriter(int32 format, BPositionIO* target,
	const BMessage& options, BArchiveWriterAddOn** _writer)
{
	if (format < 0 || format >= fCount || target == NULL || _writer == NULL) {
		delete target;
		return B_BAD_VALUE;
	}
	if ((fFormats[format].abilities & B_ARCHIVE_CAN_WRITE) == 0) {
		delete target;
		return B_NOT_SUPPORTED;
	}
	LibArchiveWriter* writer = new(std::nothrow) LibArchiveWriter(target);
	if (writer == NULL) {
		delete target;
		return B_NO_MEMORY;
	}
	int32 level = options.GetInt32(B_ARCHIVE_LEVEL_OPTION,
		B_ARCHIVE_LEVEL_NORMAL);
	if (level < B_ARCHIVE_LEVEL_FAST || level > B_ARCHIVE_LEVEL_MAXIMUM)
		level = B_ARCHIVE_LEVEL_NORMAL;
	status_t status = writer->Init(fFormats[format], level,
		options.GetBool(B_ARCHIVE_SOLID_OPTION, false));
	if (status != B_OK) {
		delete writer;
		return status;
	}
	*_writer = writer;
	return B_OK;
}


int32
BArchiveKit::libarchive_level(int32 level, int32 fast, int32 normal,
	int32 maximum)
{
	switch (level) {
		case B_ARCHIVE_LEVEL_FAST:
			return fast;
		case B_ARCHIVE_LEVEL_MAXIMUM:
			return maximum;
		default:
			return normal;
	}
}
