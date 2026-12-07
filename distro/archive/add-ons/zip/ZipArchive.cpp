/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The zip add-on of the Archive Kit (R5Archive.h, docs/LIBR5.md): reads
 * and writes zip archives with miniz. Zip is the first format; tar, 7z and
 * rar come later as add-ons of their own (docs/design/TRACKER-2027.md, 3a).
 */


#include <R5Archive.h>

#include <DataIO.h>
#include <File.h>
#include <String.h>

#include <errno.h>
#include <fcntl.h>
#include <new>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <vector>

#include "miniz_r5.h"


using namespace BArchiveKit;


// An entry bigger than this is unpacked into a file in /tmp that is gone
// as soon as it is closed, not into memory.
static const off_t kMaxInMemory = 32 * 1024 * 1024;
// What an entry must leave free on the disk of its temporary file: a zip
// bomb, a small entry that says it unpacks to more than the disk holds, is
// refused before it is unpacked.
static const off_t kKeepFree = 512 * 1024 * 1024;
static const mz_uint kMaxEntries = 100000;
static const mz_uint16 kMadeByUnix = (3 << 8) | 20;


// The unpacked data goes no further than the size the archive declares,
// whatever the compressed data holds.
struct WriteTarget {
	BPositionIO*	io;
	mz_uint64		limit;
};


// #pragma mark - FileDescriptorIO


// A temporary file, already unlinked: what is in it lives as long as the
// descriptor.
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


// #pragma mark - Paths


// The path of an entry as the kit gives it: no '/' at the end, no "."
// and no "//". False for one that starts at the root ("/" or a backslash) or
// climbs out with "..": such an entry is not given out at all.
static bool
clean_path(const char* raw, BString& clean)
{
	clean = "";
	if (raw[0] == '/' || raw[0] == '\\')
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


// #pragma mark - ZipReader


class ZipReader : public BArchiveReader {
public:
								ZipReader(BPositionIO* source);
	virtual						~ZipReader();

			status_t			Init();

	virtual	int32				CountEntries();
	virtual	status_t			GetEntryInfo(int32 index,
									archive_entry_info* info);
	virtual	status_t			OpenEntry(int32 index, BPositionIO** _data);
	virtual	status_t			ReadLink(int32 index, char* buffer,
									size_t size);

private:
	static	size_t				_Read(void* cookie, mz_uint64 offset,
									void* buffer, size_t size);
	static	size_t				_WriteTo(void* cookie, mz_uint64 offset,
									const void* buffer, size_t size);

			BPositionIO*		fSource;
			mz_zip_archive		fZip;
			bool				fOpen;
			std::vector<archive_entry_info> fEntries;
			std::vector<mz_uint> fIndices;
};


ZipReader::ZipReader(BPositionIO* source)
	:
	fSource(source),
	fOpen(false)
{
	mz_zip_zero_struct(&fZip);
}


ZipReader::~ZipReader()
{
	if (fOpen)
		mz_zip_reader_end(&fZip);
	delete fSource;
}


size_t
ZipReader::_Read(void* cookie, mz_uint64 offset, void* buffer, size_t size)
{
	BPositionIO* source = (BPositionIO*)cookie;
	ssize_t done = source->ReadAt((off_t)offset, buffer, size);
	return done < 0 ? 0 : (size_t)done;
}


status_t
ZipReader::Init()
{
	off_t size;
	status_t status = fSource->GetSize(&size);
	if (status != B_OK)
		return status;
	fZip.m_pRead = &_Read;
	fZip.m_pIO_opaque = fSource;
	if (!mz_zip_reader_init(&fZip, (mz_uint64)size, 0))
		return B_BAD_DATA;
	fOpen = true;

	// miniz has checked the central directory against the size of the file
	// (offsets, sizes, names); a list of entries larger than this is taken
	// for an attack on memory.
	mz_uint count = mz_zip_reader_get_num_files(&fZip);
	if (count > kMaxEntries)
		return B_BAD_DATA;
	for (mz_uint i = 0; i < count; i++) {
		mz_zip_archive_file_stat stat;
		if (!mz_zip_reader_file_stat(&fZip, i, &stat))
			continue;
		BString path;
		if (!clean_path(stat.m_filename, path))
			continue;

		// A size that does not fit in off_t would turn negative and pass
		// every "too large" check after it: such an entry is left out.
		if (!stat.m_is_directory && stat.m_uncomp_size > (mz_uint64)INT64_MAX)
			continue;

		archive_entry_info info;
		memset(&info, 0, sizeof(info));
		strlcpy(info.path, path.String(), sizeof(info.path));
		mode_t unixMode = 0;
		if ((stat.m_version_made_by >> 8) == 3)
			unixMode = (mode_t)(stat.m_external_attr >> 16);
		if (stat.m_is_directory)
			info.mode = S_IFDIR | 0755;
		else if (S_ISLNK(unixMode))
			info.mode = S_IFLNK | 0777;
		else
			info.mode = S_IFREG | 0644;
		if (unixMode != 0 && !S_ISLNK(unixMode))
			info.mode = (info.mode & S_IFMT) | (unixMode & 0777);
		info.size = stat.m_is_directory ? 0 : (off_t)stat.m_uncomp_size;
		info.modified = stat.m_time;
		fEntries.push_back(info);
		fIndices.push_back(i);
	}
	return B_OK;
}


int32
ZipReader::CountEntries()
{
	return (int32)fEntries.size();
}


status_t
ZipReader::GetEntryInfo(int32 index, archive_entry_info* info)
{
	if (index < 0 || index >= (int32)fEntries.size() || info == NULL)
		return B_BAD_INDEX;
	*info = fEntries[index];
	return B_OK;
}


size_t
ZipReader::_WriteTo(void* cookie, mz_uint64 offset, const void* buffer,
	size_t size)
{
	WriteTarget* target = (WriteTarget*)cookie;
	if (offset > target->limit || size > target->limit - offset)
		return 0;
	ssize_t done = target->io->WriteAt((off_t)offset, buffer, size);
	return done < 0 ? 0 : (size_t)done;
}


status_t
ZipReader::OpenEntry(int32 index, BPositionIO** _data)
{
	if (index < 0 || index >= (int32)fEntries.size() || _data == NULL)
		return B_BAD_INDEX;
	const archive_entry_info& info = fEntries[index];
	if (S_ISDIR(info.mode))
		return B_IS_A_DIRECTORY;

	mz_zip_archive_file_stat stat;
	if (!mz_zip_reader_file_stat(&fZip, fIndices[index], &stat))
		return B_BAD_DATA;
	if (stat.m_is_encrypted || !stat.m_is_supported)
		return B_NOT_SUPPORTED;

	BPositionIO* data;
	if (info.size <= kMaxInMemory) {
		BMallocIO* memory = new(std::nothrow) BMallocIO;
		if (memory == NULL)
			return B_NO_MEMORY;
		if (info.size > 0 && memory->SetSize(info.size) != B_OK) {
			delete memory;
			return B_NO_MEMORY;
		}
		data = memory;
	} else {
		struct statvfs space;
		if (statvfs("/tmp", &space) != 0
			|| (off_t)space.f_bavail * (off_t)space.f_frsize
				< info.size + kKeepFree)
			return B_DEVICE_FULL;
		char path[] = "/tmp/archive-XXXXXX";
		int fd = mkstemp(path);
		if (fd < 0)
			return errno;
		unlink(path);
		data = new(std::nothrow) FileDescriptorIO(fd);
		if (data == NULL) {
			close(fd);
			return B_NO_MEMORY;
		}
	}
	WriteTarget target = { data, stat.m_uncomp_size };
	if (!mz_zip_reader_extract_to_callback(&fZip, fIndices[index], &_WriteTo,
			&target, 0)) {
		delete data;
		return B_BAD_DATA;
	}
	data->Seek(0, SEEK_SET);
	*_data = data;
	return B_OK;
}


status_t
ZipReader::ReadLink(int32 index, char* buffer, size_t size)
{
	if (index < 0 || index >= (int32)fEntries.size() || buffer == NULL
		|| size == 0)
		return B_BAD_INDEX;
	if (!S_ISLNK(fEntries[index].mode))
		return B_BAD_TYPE;
	if (fEntries[index].size < 0
		|| fEntries[index].size >= (off_t)B_PATH_NAME_LENGTH) {
		return B_NAME_TOO_LONG;
	}
	char target[B_PATH_NAME_LENGTH];
	if (!mz_zip_reader_extract_to_mem(&fZip, fIndices[index], target,
			sizeof(target) - 1, 0))
		return B_BAD_DATA;
	target[fEntries[index].size] = '\0';
	strlcpy(buffer, target, size);
	return B_OK;
}


// #pragma mark - ZipWriter


class ZipWriter : public BArchiveWriterAddOn {
public:
								ZipWriter(BPositionIO* target, int32 level);
	virtual						~ZipWriter();

			status_t			Init();

	virtual	status_t			Add(const archive_entry_info& info,
									BDataIO* data);
	virtual	status_t			Finish();

private:
	static	size_t				_Write(void* cookie, mz_uint64 offset,
									const void* buffer, size_t size);
	static	size_t				_ReadData(void* cookie, mz_uint64 offset,
									void* buffer, size_t size);

			BPositionIO*		fTarget;
			mz_zip_archive		fZip;
			bool				fOpen;
			mz_uint				fLevel;
};


ZipWriter::ZipWriter(BPositionIO* target, int32 level)
	:
	fTarget(target),
	fOpen(false)
{
	mz_zip_zero_struct(&fZip);
	switch (level) {
		case B_ARCHIVE_LEVEL_FAST:
			fLevel = MZ_BEST_SPEED;
			break;
		case B_ARCHIVE_LEVEL_MAXIMUM:
			fLevel = MZ_BEST_COMPRESSION;
			break;
		default:
			fLevel = MZ_DEFAULT_LEVEL;
			break;
	}
}


ZipWriter::~ZipWriter()
{
	if (fOpen)
		mz_zip_writer_end(&fZip);
	delete fTarget;
}


size_t
ZipWriter::_Write(void* cookie, mz_uint64 offset, const void* buffer,
	size_t size)
{
	BPositionIO* target = (BPositionIO*)cookie;
	ssize_t done = target->WriteAt((off_t)offset, buffer, size);
	return done < 0 ? 0 : (size_t)done;
}


size_t
ZipWriter::_ReadData(void* cookie, mz_uint64 offset, void* buffer,
	size_t size)
{
	(void)offset;
	BDataIO* data = (BDataIO*)cookie;
	size_t total = 0;
	while (total < size) {
		ssize_t done = data->Read((uint8*)buffer + total, size - total);
		if (done <= 0)
			break;
		total += done;
	}
	return total;
}


status_t
ZipWriter::Init()
{
	fZip.m_pWrite = &_Write;
	fZip.m_pIO_opaque = fTarget;
	if (!mz_zip_writer_init_v2(&fZip, 0, 0))
		return B_ERROR;
	fOpen = true;
	return B_OK;
}


status_t
ZipWriter::Add(const archive_entry_info& info, BDataIO* data)
{
	if (!fOpen)
		return B_NO_INIT;
	BString path;
	if (!clean_path(info.path, path))
		return B_BAD_VALUE;
	MZ_TIME_T modified = info.modified;

	if (S_ISDIR(info.mode)) {
		path << '/';
		if (!mz_zip_writer_add_mem_ex_v2(&fZip, path.String(), NULL, 0, NULL,
				0, 0, 0, 0, &modified, NULL, 0, NULL, 0))
			return B_ERROR;
		r5_zip_set_last_attributes(&fZip, kMadeByUnix,
			((mz_uint32)(S_IFDIR | (info.mode & 0777)) << 16) | 0x10);
		return B_OK;
	}

	if (data == NULL)
		return B_BAD_VALUE;

	// Without a known size the data is gathered first: miniz needs it.
	BMallocIO gathered;
	BDataIO* source = data;
	off_t size = info.size;
	if (size < 0) {
		char buffer[65536];
		ssize_t done;
		while ((done = data->Read(buffer, sizeof(buffer))) > 0)
			gathered.Write(buffer, done);
		if (done < 0)
			return (status_t)done;
		size = gathered.BufferLength();
		gathered.Seek(0, SEEK_SET);
		source = &gathered;
	}

	mz_uint level = S_ISLNK(info.mode) ? 0 : fLevel;
	if (!mz_zip_writer_add_read_buf_callback(&fZip, path.String(), &_ReadData,
			source, (mz_uint64)size, &modified, NULL, 0, level, NULL, 0,
			NULL, 0))
		return B_ERROR;
	mode_t type = S_ISLNK(info.mode) ? S_IFLNK : S_IFREG;
	r5_zip_set_last_attributes(&fZip, kMadeByUnix,
		(mz_uint32)(type | (info.mode & 0777)) << 16);
	return B_OK;
}


status_t
ZipWriter::Finish()
{
	if (!fOpen)
		return B_NO_INIT;
	bool done = mz_zip_writer_finalize_archive(&fZip);
	mz_zip_writer_end(&fZip);
	fOpen = false;
	if (!done)
		return B_ERROR;
	BFile* file = dynamic_cast<BFile*>(fTarget);
	if (file != NULL)
		file->Sync();
	return B_OK;
}


// #pragma mark - ZipAddOn


class ZipAddOn : public BArchiveAddOn {
public:
	virtual	int32				CountFormats();
	virtual	status_t			GetFormatInfo(int32 index,
									archive_format_info* info);
	virtual	float				Identify(BPositionIO* source, int32* _format);
	virtual	status_t			NewReader(int32 format, BPositionIO* source,
									BArchiveReader** _reader);
	virtual	status_t			NewWriter(int32 format, BPositionIO* target,
									const BMessage& options,
									BArchiveWriterAddOn** _writer);
};


int32
ZipAddOn::CountFormats()
{
	return 1;
}


status_t
ZipAddOn::GetFormatInfo(int32 index, archive_format_info* info)
{
	if (index != 0 || info == NULL)
		return B_BAD_INDEX;
	memset(info, 0, sizeof(*info));
	strlcpy(info->name, "zip", sizeof(info->name));
	strlcpy(info->label, "Zip", sizeof(info->label));
	strlcpy(info->mime_type, "application/zip", sizeof(info->mime_type));
	strlcpy(info->extensions, "zip", sizeof(info->extensions));
	info->abilities = B_ARCHIVE_CAN_READ | B_ARCHIVE_CAN_WRITE;
	info->options = B_ARCHIVE_OPTION_LEVEL;
	info->open_as_folder = true;
	return B_OK;
}


float
ZipAddOn::Identify(BPositionIO* source, int32* _format)
{
	uint8 magic[4];
	if (source == NULL || source->ReadAt(0, magic, sizeof(magic))
			!= (ssize_t)sizeof(magic))
		return 0;
	// A local file header, or the end of an empty archive.
	if (magic[0] != 'P' || magic[1] != 'K')
		return 0;
	if ((magic[2] == 3 && magic[3] == 4) || (magic[2] == 5 && magic[3] == 6)) {
		if (_format != NULL)
			*_format = 0;
		return 0.8f;
	}
	return 0;
}


status_t
ZipAddOn::NewReader(int32 format, BPositionIO* source,
	BArchiveReader** _reader)
{
	if (format != 0 || source == NULL || _reader == NULL) {
		delete source;
		return B_BAD_VALUE;
	}
	ZipReader* reader = new(std::nothrow) ZipReader(source);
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
ZipAddOn::NewWriter(int32 format, BPositionIO* target,
	const BMessage& options, BArchiveWriterAddOn** _writer)
{
	if (format != 0 || target == NULL || _writer == NULL) {
		delete target;
		return B_BAD_VALUE;
	}
	ZipWriter* writer = new(std::nothrow) ZipWriter(target,
		options.GetInt32(B_ARCHIVE_LEVEL_OPTION, B_ARCHIVE_LEVEL_NORMAL));
	if (writer == NULL) {
		delete target;
		return B_NO_MEMORY;
	}
	status_t status = writer->Init();
	if (status != B_OK) {
		delete writer;
		return status;
	}
	*_writer = writer;
	return B_OK;
}


extern "C" _EXPORT BArchiveAddOn*
instantiate_archive_add_on()
{
	return new(std::nothrow) ZipAddOn;
}
