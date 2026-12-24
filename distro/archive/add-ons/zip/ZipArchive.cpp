/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The zip add-on of the Archive Kit (R5Archive.h, docs/LIBR5.md): reads
 * and writes zip archives with miniz. tar, 7z, rar and cab are add-ons of
 * their own on libarchive (add-ons/libarchive). A large entry is unpacked
 * where r5_archive_entry_data() puts it.
 */


#include <R5Archive.h>

#include <DataIO.h>
#include <File.h>
#include <String.h>

#include <new>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <vector>

#include "miniz_r5.h"


using namespace BArchiveKit;


static const mz_uint kMaxEntries = 100000;
static const mz_uint16 kMadeByUnix = (3 << 8) | 20;

// The "BeOS Extra Field" of Info-ZIP (proginfo/extrafld.txt), in which zip
// and unzip keep attributes: tag, size of what follows, size of the
// attributes, flags; when they are compressed also the method and the
// CRC-32. All of a file's extra fields together stay under 64 KB; miniz may
// add 28 bytes for a large file.
static const mz_uint16 kAttributesTag = 0x6542;
static const size_t kAttributesHeader = 2 + 2 + 4 + 1;
static const size_t kCompressedHeader = 2 + 4;
static const uint8 kAttributesNotCompressed = 0x01;
static const size_t kMaxExtraField = 65535 - 28;
// Above this the attributes are compressed.
static const size_t kMaxPlainAttributes = 32 * 1024;


// The unpacked data goes no further than the size the archive declares,
// whatever the compressed data holds.
struct WriteTarget {
	BPositionIO*	io;
	mz_uint64		limit;
};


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
		// Only cleaned here: the kit itself refuses a path that starts at
		// the root or climbs out with "..".
		char path[B_PATH_NAME_LENGTH];
		if (r5_archive_clean_path(stat.m_filename, path, sizeof(path)) != B_OK)
			continue;

		// A size that does not fit in off_t would turn negative and pass
		// every "too large" check after it: such an entry is left out.
		if (!stat.m_is_directory && stat.m_uncomp_size > (mz_uint64)INT64_MAX)
			continue;

		archive_entry_info info;
		memset(&info, 0, sizeof(info));
		strlcpy(info.path, path, sizeof(info.path));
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

	// In memory, or in a file in /tmp for a large entry (the kit).
	BPositionIO* data = NULL;
	status_t status = r5_archive_entry_data(info.size, &data);
	if (status != B_OK)
		return status;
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
	struct ReadSource {
		BDataIO*	data;
		mz_uint64	size;
		status_t	status;
	};
			typedef std::vector<uint8> ExtraField;
	static	void				_Append(ExtraField& field, uint32 value,
									int32 bytes);
	static	status_t			_MakeAttributeFields(
									const archive_entry_info& info,
									ExtraField& local, ExtraField& central);
			status_t			_WriteError() const;

	static	size_t				_ReadData(void* cookie, mz_uint64 offset,
									void* buffer, size_t size);

			BPositionIO*		fTarget;
			mz_zip_archive		fZip;
			bool				fOpen;
			mz_uint				fLevel;
			status_t			fWriteStatus;
};


ZipWriter::ZipWriter(BPositionIO* target, int32 level)
	:
	fTarget(target),
	fOpen(false),
	fWriteStatus(B_OK)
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
	ZipWriter* writer = (ZipWriter*)cookie;
	ssize_t done = writer->fTarget->WriteAt((off_t)offset, buffer, size);
	if (done != (ssize_t)size && writer->fWriteStatus == B_OK) {
		writer->fWriteStatus = done < 0 ? (status_t)done : B_DEVICE_FULL;
	}
	return done < 0 ? 0 : (size_t)done;
}


// miniz only says that it failed; the reason is the stream's.
status_t
ZipWriter::_WriteError() const
{
	return fWriteStatus != B_OK ? fWriteStatus : B_ERROR;
}


// Little-endian, as everything in a zip.
void
ZipWriter::_Append(ExtraField& field, uint32 value, int32 bytes)
{
	for (int32 i = 0; i < bytes; i++)
		field.push_back((uint8)(value >> (8 * i)));
}


// B_BUFFER_OVERFLOW when the attributes do not fit, also compressed.
status_t
ZipWriter::_MakeAttributeFields(const archive_entry_info& info,
	ExtraField& local, ExtraField& central)
{
	if (info.attributes == NULL || info.attributes_size == 0)
		return B_OK;

	const uint8* data = (const uint8*)info.attributes;
	size_t size = info.attributes_size;
	ExtraField compressed;
	bool compress = size > kMaxPlainAttributes;
	if (compress) {
		compressed.resize(kMaxExtraField - kAttributesHeader
			- kCompressedHeader);
		// A negative window: deflate without a zlib header, as in a zip.
		size = tdefl_compress_mem_to_mem(&compressed[0], compressed.size(),
			info.attributes, info.attributes_size,
			tdefl_create_comp_flags_from_zip_params(MZ_DEFAULT_LEVEL,
				-MZ_DEFAULT_WINDOW_BITS, MZ_DEFAULT_STRATEGY));
		if (size == 0)
			return B_BUFFER_OVERFLOW;
		data = &compressed[0];
	}

	uint8 flags = compress ? 0 : kAttributesNotCompressed;
	_Append(local, kAttributesTag, 2);
	_Append(local, 4 + 1 + (compress ? kCompressedHeader : 0) + size, 2);
	_Append(local, info.attributes_size, 4);
	_Append(local, flags, 1);
	if (compress) {
		_Append(local, MZ_DEFLATED, 2);
		_Append(local, mz_crc32(MZ_CRC32_INIT, (const uint8*)info.attributes,
			info.attributes_size), 4);
	}
	local.insert(local.end(), data, data + size);

	_Append(central, kAttributesTag, 2);
	_Append(central, 4 + 1, 2);
	_Append(central, info.attributes_size, 4);
	_Append(central, flags, 1);
	return B_OK;
}


size_t
ZipWriter::_ReadData(void* cookie, mz_uint64 offset, void* buffer,
	size_t size)
{
	// Never past the size the entry was added with: miniz refuses the
	// whole entry when it gets more (MZ_ZIP_FILE_READ_FAILED), which a file
	// that grows while it is read (a syslog) caused (QEMU, 11 Dec 2026).
	// The entry is the file as it was at that size.
	ReadSource* source = (ReadSource*)cookie;
	if (offset >= source->size)
		return 0;
	if ((mz_uint64)size > source->size - offset)
		size = (size_t)(source->size - offset);
	size_t total = 0;
	while (total < size) {
		ssize_t done = source->data->Read((uint8*)buffer + total,
			size - total);
		if (done < 0)
			source->status = (status_t)done;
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
	fZip.m_pIO_opaque = this;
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
	// The kit gives a clean path that stays in the archive.
	BString path(info.path);
	MZ_TIME_T modified = info.modified;
	ExtraField local;
	ExtraField central;
	status_t status = _MakeAttributeFields(info, local, central);
	if (status != B_OK)
		return status;
	const char* localData = local.empty() ? NULL : (const char*)&local[0];
	const char* centralData = central.empty() ? NULL
		: (const char*)&central[0];

	if (S_ISDIR(info.mode)) {
		path << '/';
		if (!mz_zip_writer_add_mem_ex_v2(&fZip, path.String(), NULL, 0, NULL,
				0, 0, 0, 0, &modified, localData, local.size(), centralData,
				central.size())) {
			return _WriteError();
		}
		r5_zip_set_last_attributes(&fZip, kMadeByUnix,
			((mz_uint32)(S_IFDIR | (info.mode & 0777)) << 16) | 0x10);
		return B_OK;
	}

	// The kit gathers data of unknown size itself and always gives the
	// size, which miniz needs.
	if (data == NULL || info.size < 0)
		return B_BAD_VALUE;
	ReadSource source = { data, (mz_uint64)info.size, B_OK };

	mz_uint level = S_ISLNK(info.mode) ? 0 : fLevel;
	if (!mz_zip_writer_add_read_buf_callback(&fZip, path.String(), &_ReadData,
			&source, source.size, &modified, NULL, 0, level, localData,
			local.size(), centralData, central.size())) {
		return source.status != B_OK ? source.status : _WriteError();
	}
	// miniz takes a read error for the end of the file.
	if (source.status != B_OK)
		return source.status;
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
		return _WriteError();
	// Only here a disk says that it did not take the data.
	BFile* file = dynamic_cast<BFile*>(fTarget);
	return file != NULL ? file->Sync() : B_OK;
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
	info->options = B_ARCHIVE_OPTION_LEVEL | B_ARCHIVE_OPTION_ATTRIBUTES;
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
