/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * libr5archive.so, the Archive Kit (R5Archive.h, docs/LIBR5.md).
 */


#include "R5Archive.h"

#include <Autolock.h>
#include <ByteOrder.h>
#include <DataIO.h>
#include <Directory.h>
#include <File.h>
#include <FindDirectory.h>
#include <Locker.h>
#include <Messenger.h>
#include <NodeInfo.h>
#include <Path.h>
#include <PathFinder.h>
#include <String.h>
#include <StringList.h>
#include <SymLink.h>
#include <image.h>
#include <fs_attr.h>
#include <fs_info.h>

#include <FdIO.h>
#include <MountServer.h>
#include <R5Admin.h>

#include <errno.h>
#include <new>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/statvfs.h>
#include <syslog.h>
#include <unistd.h>

#include <vector>


using namespace BArchiveKit;


static const char* kSettingsName = "r5/archives";


namespace {


/*!	Hands a caller's stream to a writer add-on, which deletes what it gets:
	deleting this leaves the caller's stream alone. The caller keeps the
	stream passed to BArchiveWriter(BPositionIO*, ...), the way Haiku's
	BBitmapStream and BTranslatorRoster leave a stream to its owner.
*/
class CallerStream : public BPositionIO {
public:
	CallerStream(BPositionIO* target)
		:
		fTarget(target)
	{
	}

	virtual ssize_t Read(void* buffer, size_t size)
	{
		return fTarget->Read(buffer, size);
	}

	virtual ssize_t Write(const void* buffer, size_t size)
	{
		return fTarget->Write(buffer, size);
	}

	virtual ssize_t ReadAt(off_t position, void* buffer, size_t size)
	{
		return fTarget->ReadAt(position, buffer, size);
	}

	virtual ssize_t WriteAt(off_t position, const void* buffer, size_t size)
	{
		return fTarget->WriteAt(position, buffer, size);
	}

	virtual off_t Seek(off_t position, uint32 seekMode)
	{
		return fTarget->Seek(position, seekMode);
	}

	virtual off_t Position() const
	{
		return fTarget->Position();
	}

	virtual status_t SetSize(off_t size)
	{
		return fTarget->SetSize(size);
	}

	virtual status_t GetSize(off_t* size) const
	{
		return fTarget->GetSize(size);
	}

	virtual status_t Flush()
	{
		return fTarget->Flush();
	}

private:
	BPositionIO*	fTarget;
};


struct LoadedAddOn {
	image_id		image;
	BArchiveAddOn*	addOn;
};


struct LoadedFormat {
	BArchiveAddOn*		addOn;
	int32				index;
	archive_format_info	info;
};


BLocker sLock("archive kit");
std::vector<LoadedAddOn> sAddOns;
std::vector<LoadedFormat> sFormats;
bool sLoaded = false;


typedef BArchiveAddOn* (*instantiate_function)();


// The add-ons in every ArchiveReaders folder, system first, as
// BTranslatorRoster finds translators. The first of a name wins, so a user
// add-on does not replace the system's.
void
load_add_ons()
{
	if (sLoaded)
		return;
	sLoaded = true;

	BStringList paths;
	BPathFinder::FindPaths(B_FIND_PATH_ADD_ONS_DIRECTORY,
		B_ARCHIVE_ADD_ONS_DIRECTORY, B_FIND_PATH_EXISTING_ONLY, paths);
	BStringList seen;
	for (int32 i = 0; i < paths.CountStrings(); i++) {
		BDirectory directory(paths.StringAt(i).String());
		BEntry entry;
		while (directory.GetNextEntry(&entry, true) == B_OK) {
			char name[B_FILE_NAME_LENGTH];
			if (entry.GetName(name) != B_OK || seen.HasString(name))
				continue;
			BPath path;
			if (entry.GetPath(&path) != B_OK)
				continue;
			image_id image = load_add_on(path.Path());
			if (image < 0)
				continue;
			instantiate_function instantiate;
			if (get_image_symbol(image, "instantiate_archive_add_on",
					B_SYMBOL_TYPE_TEXT, (void**)&instantiate) != B_OK) {
				unload_add_on(image);
				continue;
			}
			BArchiveAddOn* addOn = instantiate();
			if (addOn == NULL) {
				unload_add_on(image);
				continue;
			}
			seen.Add(name);
			LoadedAddOn loaded = { image, addOn };
			sAddOns.push_back(loaded);
			int32 count = addOn->CountFormats();
			for (int32 index = 0; index < count; index++) {
				LoadedFormat format;
				memset(&format.info, 0, sizeof(format.info));
				if (addOn->GetFormatInfo(index, &format.info) != B_OK)
					continue;
				format.info.name[sizeof(format.info.name) - 1] = '\0';
				bool known = false;
				for (size_t k = 0; k < sFormats.size(); k++) {
					if (strcmp(sFormats[k].info.name, format.info.name) == 0)
						known = true;
				}
				if (known)
					continue;
				format.addOn = addOn;
				format.index = index;
				sFormats.push_back(format);
			}
		}
	}
}


const LoadedFormat*
find_format(const char* name)
{
	if (name == NULL)
		return NULL;
	load_add_ons();
	for (size_t i = 0; i < sFormats.size(); i++) {
		if (strcasecmp(sFormats[i].info.name, name) == 0)
			return &sFormats[i];
	}
	return NULL;
}


// The add-on and format that read "source" best.
const LoadedFormat*
identify(BPositionIO* source)
{
	load_add_ons();
	const LoadedFormat* best = NULL;
	float bestScore = 0;
	for (size_t i = 0; i < sAddOns.size(); i++) {
		source->Seek(0, SEEK_SET);
		int32 index = -1;
		float score = sAddOns[i].addOn->Identify(source, &index);
		if (score <= bestScore)
			continue;
		for (size_t k = 0; k < sFormats.size(); k++) {
			if (sFormats[k].addOn == sAddOns[i].addOn
				&& sFormats[k].index == index
				&& (sFormats[k].info.abilities & B_ARCHIVE_CAN_READ) != 0) {
				best = &sFormats[k];
				bestScore = score;
			}
		}
	}
	source->Seek(0, SEEK_SET);
	return best;
}


status_t
settings_path(BPath& path)
{
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path);
	if (status == B_OK)
		status = path.Append(kSettingsName);
	return status;
}


void
read_settings(BMessage& settings)
{
	settings.MakeEmpty();
	BPath path;
	if (settings_path(path) != B_OK)
		return;
	BFile file(path.Path(), B_READ_ONLY);
	if (file.InitCheck() != B_OK || settings.Unflatten(&file) != B_OK)
		settings.MakeEmpty();
}


// An entry larger than this is unpacked into a file, not into memory.
const off_t kMaxEntryInMemory = 32 * 1024 * 1024;
// What the disk of such a file must keep free after it: a small entry that
// says it unpacks to more than the disk holds is refused first.
const off_t kKeepFree = 512 * 1024 * 1024;


// A file in /tmp, already unlinked, so what is in it lives as long as the
// BFdIO; only when "needed" bytes stay free on its disk.
status_t
temporary_file(off_t needed, BPositionIO** _file)
{
	struct statvfs space;
	if (statvfs("/tmp", &space) != 0
		|| (off_t)space.f_bavail * (off_t)space.f_frsize < needed)
		return B_DEVICE_FULL;
	char path[] = "/tmp/archive-XXXXXX";
	int fd = mkstemp(path);
	if (fd < 0)
		return errno;
	unlink(path);
	*_file = new(std::nothrow) BFdIO(fd, true);
	if (*_file == NULL) {
		close(fd);
		return B_NO_MEMORY;
	}
	return B_OK;
}


}	// namespace


// #pragma mark - BArchiveReader, BArchiveWriterAddOn, BArchiveAddOn


BArchiveReader::~BArchiveReader()
{
}


status_t
BArchiveReader::ReadLink(int32 index, char* buffer, size_t size)
{
	(void)index;
	(void)buffer;
	(void)size;
	return B_NOT_SUPPORTED;
}


void BArchiveReader::_ReservedReader1() {}
void BArchiveReader::_ReservedReader2() {}
void BArchiveReader::_ReservedReader3() {}


BArchiveWriterAddOn::~BArchiveWriterAddOn()
{
}


void BArchiveWriterAddOn::_ReservedWriter1() {}
void BArchiveWriterAddOn::_ReservedWriter2() {}


BArchiveAddOn::~BArchiveAddOn()
{
}


status_t
BArchiveAddOn::NewWriter(int32 format, BPositionIO* target,
	const BMessage& options, BArchiveWriterAddOn** _writer)
{
	(void)format;
	(void)options;
	delete target;
	*_writer = NULL;
	return B_NOT_SUPPORTED;
}


void BArchiveAddOn::_ReservedAddOn1() {}
void BArchiveAddOn::_ReservedAddOn2() {}
void BArchiveAddOn::_ReservedAddOn3() {}


// #pragma mark - BArchiveEntry


BArchiveEntry::BArchiveEntry()
	:
	fArchive(NULL),
	fIndex(-1)
{
	memset(&fInfo, 0, sizeof(fInfo));
}


BArchiveEntry::~BArchiveEntry()
{
}


status_t
BArchiveEntry::InitCheck() const
{
	return fArchive != NULL ? B_OK : B_NO_INIT;
}


void
BArchiveEntry::Unset()
{
	fArchive = NULL;
	fIndex = -1;
	memset(&fInfo, 0, sizeof(fInfo));
}


const char*
BArchiveEntry::Path() const
{
	return fInfo.path;
}


const char*
BArchiveEntry::Name() const
{
	const char* slash = strrchr(fInfo.path, '/');
	return slash != NULL ? slash + 1 : fInfo.path;
}


int32
BArchiveEntry::Index() const
{
	return fIndex;
}


bool
BArchiveEntry::IsFile() const
{
	return S_ISREG(fInfo.mode);
}


bool
BArchiveEntry::IsDirectory() const
{
	return S_ISDIR(fInfo.mode);
}


bool
BArchiveEntry::IsSymLink() const
{
	return S_ISLNK(fInfo.mode);
}


mode_t
BArchiveEntry::Permissions() const
{
	return fInfo.mode & ~S_IFMT;
}


off_t
BArchiveEntry::Size() const
{
	return fInfo.size;
}


time_t
BArchiveEntry::ModificationTime() const
{
	return fInfo.modified;
}


status_t
BArchiveEntry::GetData(BPositionIO** _data) const
{
	if (_data == NULL)
		return B_BAD_VALUE;
	if (fArchive == NULL || fArchive->fReader == NULL)
		return B_NO_INIT;
	if (!IsFile())
		return IsDirectory() ? B_IS_A_DIRECTORY : B_BAD_TYPE;
	return fArchive->fReader->OpenEntry(fIndex, _data);
}


status_t
BArchiveEntry::ReadLink(char* buffer, size_t size) const
{
	if (fArchive == NULL || fArchive->fReader == NULL)
		return B_NO_INIT;
	if (!IsSymLink())
		return B_BAD_TYPE;
	return fArchive->fReader->ReadLink(fIndex, buffer, size);
}


// #pragma mark - BArchive


BArchive::BArchive()
	:
	fReader(NULL),
	fImage(-1),
	fStatus(B_NO_INIT),
	fNext(0)
{
	fFormat[0] = '\0';
}


BArchive::BArchive(const entry_ref* ref)
	:
	fReader(NULL),
	fImage(-1),
	fStatus(B_NO_INIT),
	fNext(0)
{
	fFormat[0] = '\0';
	SetTo(ref);
}


BArchive::BArchive(const char* path)
	:
	fReader(NULL),
	fImage(-1),
	fStatus(B_NO_INIT),
	fNext(0)
{
	fFormat[0] = '\0';
	SetTo(path);
}


BArchive::~BArchive()
{
	Unset();
}


status_t
BArchive::SetTo(const entry_ref* ref)
{
	Unset();
	if (ref == NULL)
		return fStatus = B_BAD_VALUE;
	BFile* file = new(std::nothrow) BFile(ref, B_READ_ONLY);
	if (file == NULL)
		return fStatus = B_NO_MEMORY;
	if (file->InitCheck() != B_OK) {
		fStatus = file->InitCheck();
		delete file;
		return fStatus;
	}
	return SetTo(file);
}


status_t
BArchive::SetTo(const char* path)
{
	Unset();
	if (path == NULL)
		return fStatus = B_BAD_VALUE;
	BFile* file = new(std::nothrow) BFile(path, B_READ_ONLY);
	if (file == NULL)
		return fStatus = B_NO_MEMORY;
	if (file->InitCheck() != B_OK) {
		fStatus = file->InitCheck();
		delete file;
		return fStatus;
	}
	return SetTo(file);
}


status_t
BArchive::SetTo(BPositionIO* source)
{
	Unset();
	if (source == NULL)
		return fStatus = B_BAD_VALUE;

	BAutolock _(sLock);
	const LoadedFormat* format = identify(source);
	if (format == NULL) {
		delete source;
		return fStatus = B_NOT_SUPPORTED;
	}
	BArchiveReader* reader = NULL;
	status_t status = format->addOn->NewReader(format->index, source, &reader);
	if (status != B_OK || reader == NULL)
		return fStatus = status != B_OK ? status : B_ERROR;
	fReader = reader;
	strlcpy(fFormat, format->info.name, sizeof(fFormat));
	fNext = 0;
	return fStatus = B_OK;
}


void
BArchive::Unset()
{
	delete fReader;
	fReader = NULL;
	fStatus = B_NO_INIT;
	fNext = 0;
	fFormat[0] = '\0';
}


status_t
BArchive::InitCheck() const
{
	return fStatus;
}


const char*
BArchive::FormatName() const
{
	return fFormat;
}


int32
BArchive::CountEntries() const
{
	return fReader != NULL ? fReader->CountEntries() : 0;
}


// An entry the kit does not give out, whatever the add-on says: a path
// that starts with '/' or climbs out with "..", and a link to an absolute
// path or to a place outside the archive. So nothing that unpacks entries
// of this kit (Extract all, a drag out, archivefs) writes outside the
// folder it unpacks in.
static bool
safe_path(const char* path)
{
	if (path[0] == '\0' || path[0] == '/' || path[0] == '\\')
		return false;
	const char* part = path;
	while (true) {
		const char* end = part;
		while (*end != '\0' && *end != '/' && *end != '\\')
			end++;
		if (end - part == 2 && part[0] == '.' && part[1] == '.')
			return false;
		if (*end == '\0')
			return true;
		part = end + 1;
	}
}


static bool
safe_link(const char* entryPath, const char* target)
{
	if (target[0] == '\0' || target[0] == '/' || target[0] == '\\')
		return false;
	// how deep the link's folder is in the archive
	int32 depth = 0;
	for (const char* p = entryPath; *p != '\0'; p++) {
		if (*p == '/')
			depth++;
	}
	const char* part = target;
	while (true) {
		const char* end = part;
		while (*end != '\0' && *end != '/' && *end != '\\')
			end++;
		size_t length = end - part;
		if (length == 2 && part[0] == '.' && part[1] == '.') {
			if (--depth < 0)
				return false;
		} else if (length > 0 && !(length == 1 && part[0] == '.'))
			depth++;
		if (*end == '\0')
			return true;
		part = end + 1;
	}
}


status_t
BArchive::GetEntryAt(int32 index, BArchiveEntry* entry)
{
	if (entry == NULL)
		return B_BAD_VALUE;
	entry->Unset();
	if (fReader == NULL)
		return B_NO_INIT;
	if (index < 0 || index >= fReader->CountEntries())
		return B_ENTRY_NOT_FOUND;
	status_t status = fReader->GetEntryInfo(index, &entry->fInfo);
	if (status != B_OK)
		return status;
	entry->fInfo.path[sizeof(entry->fInfo.path) - 1] = '\0';
	entry->fArchive = this;
	entry->fIndex = index;
	bool safe = safe_path(entry->fInfo.path);
	if (safe && entry->IsSymLink()) {
		char target[B_PATH_NAME_LENGTH];
		safe = entry->ReadLink(target, sizeof(target)) == B_OK
			&& safe_link(entry->fInfo.path, target);
	}
	if (!safe) {
		entry->Unset();
		return B_NOT_ALLOWED;
	}
	return B_OK;
}


status_t
BArchive::GetNextEntry(BArchiveEntry* entry)
{
	// skips the entries GetEntryAt() refuses
	status_t status;
	do {
		status = GetEntryAt(fNext, entry);
		if (status == B_OK || status == B_NOT_ALLOWED)
			fNext++;
	} while (status == B_NOT_ALLOWED);
	return status;
}


status_t
BArchive::Rewind()
{
	if (fReader == NULL)
		return B_NO_INIT;
	fNext = 0;
	return B_OK;
}


status_t
BArchive::FindEntry(const char* path, BArchiveEntry* entry)
{
	if (path == NULL || entry == NULL)
		return B_BAD_VALUE;
	while (path[0] == '/')
		path++;
	int32 count = CountEntries();
	for (int32 i = 0; i < count; i++) {
		if (GetEntryAt(i, entry) == B_OK && strcmp(entry->Path(), path) == 0)
			return B_OK;
	}
	entry->Unset();
	return B_ENTRY_NOT_FOUND;
}


// #pragma mark - BArchiveWriter


BArchiveWriter::BArchiveWriter(const entry_ref* directory, const char* name,
	const char* format, const BMessage* options)
	:
	fWriter(NULL),
	fImage(-1),
	fStatus(B_NO_INIT),
	fCreatedPath(NULL),
	fFinished(false),
	fFormat(-1),
	fAttributesLeftOut(0),
	fAttributes(false)
{
	BPath path;
	BEntry entry(directory);
	if (directory == NULL || name == NULL || entry.GetPath(&path) != B_OK
		|| path.Append(name) != B_OK) {
		fStatus = B_BAD_VALUE;
		return;
	}
	BFile* file = new(std::nothrow) BFile(path.Path(),
		B_READ_WRITE | B_CREATE_FILE | B_FAIL_IF_EXISTS);
	if (file == NULL || file->InitCheck() != B_OK) {
		fStatus = file != NULL ? file->InitCheck() : B_NO_MEMORY;
		delete file;
		return;
	}
	fCreatedPath = strdup(path.Path());
	_Init(file, format, options);
}


BArchiveWriter::BArchiveWriter(const char* path, const char* format,
	const BMessage* options)
	:
	fWriter(NULL),
	fImage(-1),
	fStatus(B_NO_INIT),
	fCreatedPath(NULL),
	fFinished(false),
	fFormat(-1),
	fAttributesLeftOut(0),
	fAttributes(false)
{
	if (path == NULL) {
		fStatus = B_BAD_VALUE;
		return;
	}
	BFile* file = new(std::nothrow) BFile(path,
		B_READ_WRITE | B_CREATE_FILE | B_FAIL_IF_EXISTS);
	if (file == NULL || file->InitCheck() != B_OK) {
		fStatus = file != NULL ? file->InitCheck() : B_NO_MEMORY;
		delete file;
		return;
	}
	fCreatedPath = strdup(path);
	_Init(file, format, options);
}


BArchiveWriter::BArchiveWriter(BPositionIO* target, const char* format,
	const BMessage* options)
	:
	fWriter(NULL),
	fImage(-1),
	fStatus(B_NO_INIT),
	fCreatedPath(NULL),
	fFinished(false),
	fFormat(-1),
	fAttributesLeftOut(0),
	fAttributes(false)
{
	// The caller keeps "target"; the add-on owns and deletes the wrapper.
	if (target == NULL) {
		fStatus = B_BAD_VALUE;
		return;
	}
	CallerStream* stream = new(std::nothrow) CallerStream(target);
	if (stream == NULL) {
		fStatus = B_NO_MEMORY;
		return;
	}
	_Init(stream, format, options);
}


BArchiveWriter::~BArchiveWriter()
{
	delete fWriter;
	if (!fFinished && fCreatedPath != NULL)
		unlink(fCreatedPath);
	free(fCreatedPath);
}


/*!	"target" is the writer's own (a BFile it made, or a CallerStream around
	the caller's stream): it goes to the add-on, or is deleted on failure.
*/
void
BArchiveWriter::_Init(BPositionIO* target, const char* format,
	const BMessage* options)
{
	if (target == NULL) {
		fStatus = B_BAD_VALUE;
		return;
	}
	BAutolock _(sLock);
	const LoadedFormat* loaded = find_format(format);
	if (loaded == NULL
		|| (loaded->info.abilities & B_ARCHIVE_CAN_WRITE) == 0) {
		delete target;
		fStatus = B_NOT_SUPPORTED;
		return;
	}
	// The choice from Settings, with what the program passed on top.
	BMessage complete;
	BArchiveRoster::Default()->GetDefaultOptions(loaded->info.name, &complete);
	if (options != NULL) {
		char* name;
		type_code type;
		int32 count;
		for (int32 i = 0; options->GetInfo(B_ANY_TYPE, i, &name, &type,
				&count) == B_OK; i++) {
			const void* data;
			ssize_t size;
			complete.RemoveName(name);
			for (int32 k = 0; k < count; k++) {
				if (options->FindData(name, type, k, &data, &size) == B_OK)
					complete.AddData(name, type, data, size);
			}
		}
	}
	// Asked for, attributes are not left out in silence.
	fAttributes = complete.GetBool(B_ARCHIVE_ATTRIBUTES_OPTION, false);
	if (fAttributes
		&& (loaded->info.options & B_ARCHIVE_OPTION_ATTRIBUTES) == 0) {
		delete target;
		fStatus = B_NOT_SUPPORTED;
		return;
	}
	BArchiveWriterAddOn* writer = NULL;
	status_t status = loaded->addOn->NewWriter(loaded->index, target,
		complete, &writer);
	if (status != B_OK || writer == NULL) {
		fStatus = status != B_OK ? status : B_ERROR;
		return;
	}
	fWriter = writer;
	fFormat = loaded - &sFormats[0];
	fStatus = B_OK;
}


status_t
BArchiveWriter::InitCheck() const
{
	return fStatus;
}


// The path a program gives for an entry it adds: without the '/' in
// front, cleaned as an add-on cleans what it reads, and never one that
// climbs out with "..", so the kit makes no archive that it would refuse
// to read.
static status_t
writer_path(const char* pathInArchive, char* path, size_t size)
{
	if (pathInArchive == NULL)
		return B_BAD_VALUE;
	while (*pathInArchive == '/')
		pathInArchive++;
	status_t status = r5_archive_clean_path(pathInArchive, path, size);
	if (status == B_OK && !safe_path(path))
		return B_NOT_ALLOWED;
	return status;
}


static const size_t kGatherBufferSize = 64 * 1024;


// Data of unknown size, read to its end, because an add-on needs the size
// first (a tar header holds it, miniz asks for it): in memory up to 32 MB,
// then in a file in /tmp.
static status_t
gather_data(BDataIO* data, BPositionIO** _gathered, off_t* _size)
{
	BMallocIO* memory = new(std::nothrow) BMallocIO;
	char* buffer = (char*)malloc(kGatherBufferSize);
	if (memory == NULL || buffer == NULL) {
		delete memory;
		free(buffer);
		return B_NO_MEMORY;
	}
	BPositionIO* target = memory;
	off_t size = 0;
	status_t status = B_OK;
	while (true) {
		ssize_t got = data->Read(buffer, kGatherBufferSize);
		if (got < 0) {
			status = (status_t)got;
			break;
		}
		if (got == 0)
			break;
		if (memory != NULL && size + got > kMaxEntryInMemory) {
			BPositionIO* file;
			status = temporary_file(kKeepFree, &file);
			if (status != B_OK)
				break;
			if (size > 0 && file->WriteAt(0, memory->Buffer(), size) != size) {
				delete file;
				status = B_DEVICE_FULL;
				break;
			}
			delete memory;
			memory = NULL;
			target = file;
		}
		if (target->WriteAt(size, buffer, got) != got) {
			status = B_DEVICE_FULL;
			break;
		}
		size += got;
	}
	free(buffer);
	if (status != B_OK) {
		delete target;
		return status;
	}
	target->Seek(0, SEEK_SET);
	*_gathered = target;
	*_size = size;
	return B_OK;
}


status_t
BArchiveWriter::AddData(BDataIO* data, const char* pathInArchive, off_t size,
	time_t modified, mode_t permissions)
{
	if (fWriter == NULL || fFinished)
		return B_NO_INIT;
	if (data == NULL || pathInArchive == NULL)
		return B_BAD_VALUE;
	archive_entry_info info;
	memset(&info, 0, sizeof(info));
	status_t status = writer_path(pathInArchive, info.path, sizeof(info.path));
	if (status != B_OK)
		return status;
	info.mode = S_IFREG | (permissions & ~S_IFMT);
	info.size = size;
	info.modified = modified != 0 ? modified : time(NULL);
	if (size >= 0)
		return fWriter->Add(info, data);

	// An add-on always gets the size (since 7 Dec 2026).
	BPositionIO* gathered;
	status = gather_data(data, &gathered, &info.size);
	if (status != B_OK)
		return status;
	status = fWriter->Add(info, gathered);
	delete gathered;
	return status;
}


status_t
BArchiveWriter::AddDirectory(const char* pathInArchive, time_t modified)
{
	if (fWriter == NULL || fFinished)
		return B_NO_INIT;
	archive_entry_info info;
	memset(&info, 0, sizeof(info));
	status_t status = writer_path(pathInArchive, info.path, sizeof(info.path));
	if (status != B_OK)
		return status;
	info.mode = S_IFDIR | 0755;
	info.modified = modified != 0 ? modified : time(NULL);
	return fWriter->Add(info, NULL);
}


// No format has room for an attribute of this size.
static const off_t kMaxAttributeSize = 1024 * 1024;

typedef std::vector<uint8> AttributeRecord;


static void
append_bytes(AttributeRecord& record, const void* data, size_t size)
{
	const uint8* bytes = (const uint8*)data;
	record.insert(record.end(), bytes, bytes + size);
}


/*!	The attributes of \a entry, each as archive_entry_info::attributes has
	it. \a leftOut counts those that are too large for any archive.
*/
static status_t
read_attributes(const BEntry& entry, std::vector<AttributeRecord>& records,
	int32& leftOut)
{
	BNode node(&entry);
	status_t status = node.InitCheck();
	if (status != B_OK)
		return status;

	char name[B_ATTR_NAME_LENGTH];
	while (node.GetNextAttrName(name) == B_OK) {
		attr_info info;
		status = node.GetAttrInfo(name, &info);
		if (status != B_OK)
			return status;
		if (info.size > kMaxAttributeSize) {
			leftOut++;
			continue;
		}
		AttributeRecord data(info.size);
		if (info.size > 0) {
			ssize_t length = node.ReadAttr(name, info.type, 0, &data[0],
				info.size);
			if (length < 0)
				return (status_t)length;
			data.resize(length);
		}

		AttributeRecord record;
		append_bytes(record, name, strlen(name) + 1);
		uint32 type = B_HOST_TO_BENDIAN_INT32(info.type);
		append_bytes(record, &type, sizeof(type));
		uint64 size = B_HOST_TO_BENDIAN_INT64((uint64)data.size());
		append_bytes(record, &size, sizeof(size));
		record.insert(record.end(), data.begin(), data.end());
		records.push_back(record);
	}
	return B_OK;
}


/*!	Gives one file or folder to the add-on, with its attributes when the
	program asked for them. When they do not fit, the largest one stays out
	and is counted, until the rest fits.
*/
status_t
BArchiveWriter::_Add(archive_entry_info& info, BDataIO* data,
	const BEntry& entry)
{
	if (!fAttributes)
		return fWriter->Add(info, data);

	std::vector<AttributeRecord> records;
	status_t status = read_attributes(entry, records, fAttributesLeftOut);
	if (status != B_OK)
		return status;
	while (true) {
		AttributeRecord all;
		size_t largest = 0;
		for (size_t i = 0; i < records.size(); i++) {
			all.insert(all.end(), records[i].begin(), records[i].end());
			if (records[i].size() > records[largest].size())
				largest = i;
		}
		info.attributes = all.empty() ? NULL : &all[0];
		info.attributes_size = all.size();
		status = fWriter->Add(info, data);
		info.attributes = NULL;
		info.attributes_size = 0;
		if (status != B_BUFFER_OVERFLOW || records.empty())
			return status;
		records.erase(records.begin() + largest);
		fAttributesLeftOut++;
	}
}


status_t
BArchiveWriter::AddFolder(const BEntry& entry, const char* pathInArchive)
{
	if (fWriter == NULL || fFinished)
		return B_NO_INIT;
	if (!entry.IsDirectory())
		return B_NOT_A_DIRECTORY;
	char path[B_PATH_NAME_LENGTH];
	status_t status = writer_path(pathInArchive, path, sizeof(path));
	if (status != B_OK)
		return status;
	return _AddTree(entry, path, false);
}


int32
BArchiveWriter::CountAttributesLeftOut() const
{
	return fAttributesLeftOut;
}


status_t
BArchiveWriter::_AddTree(const BEntry& entry, const char* path, bool contents)
{
	struct stat st;
	status_t status = entry.GetStat(&st);
	if (status != B_OK)
		return status;

	archive_entry_info info;
	memset(&info, 0, sizeof(info));
	if (strlcpy(info.path, path, sizeof(info.path)) >= sizeof(info.path))
		return B_NAME_TOO_LONG;
	info.mode = st.st_mode;
	info.modified = st.st_mtime;

	if (S_ISDIR(st.st_mode)) {
		status = _Add(info, NULL, entry);
		if (status != B_OK || !contents)
			return status;
		BDirectory directory(&entry);
		BEntry child;
		while (directory.GetNextEntry(&child) == B_OK) {
			char name[B_FILE_NAME_LENGTH];
			if (child.GetName(name) != B_OK)
				continue;
			BString childPath(path);
			childPath << "/" << name;
			status = _AddTree(child, childPath.String());
			if (status != B_OK)
				return status;
		}
		return B_OK;
	}
	if (S_ISLNK(st.st_mode)) {
		BSymLink link(&entry);
		char target[B_PATH_NAME_LENGTH];
		ssize_t length = link.ReadLink(target, sizeof(target));
		if (length < 0)
			return (status_t)length;
		info.size = length;
		BMemoryIO data(target, length);
		return fWriter->Add(info, &data);
	}
	if (!S_ISREG(st.st_mode))
		return B_OK;
	BFile file(&entry, B_READ_ONLY);
	if (file.InitCheck() != B_OK)
		return file.InitCheck();
	info.size = st.st_size;
	return _Add(info, &file, entry);
}


status_t
BArchiveWriter::AddEntry(const BEntry& entry, const char* pathInArchive)
{
	if (fWriter == NULL || fFinished)
		return B_NO_INIT;
	char name[B_FILE_NAME_LENGTH];
	if (pathInArchive == NULL) {
		status_t status = entry.GetName(name);
		if (status != B_OK)
			return status;
		pathInArchive = name;
	}
	char path[B_PATH_NAME_LENGTH];
	status_t status = writer_path(pathInArchive, path, sizeof(path));
	if (status != B_OK)
		return status;
	return _AddTree(entry, path);
}


status_t
BArchiveWriter::Finish()
{
	if (fWriter == NULL)
		return B_NO_INIT;
	if (fFinished)
		return B_OK;
	status_t status = fWriter->Finish();
	if (status != B_OK)
		return status;
	fFinished = true;

	// A file the writer made gets the format's type, so Tracker opens it
	// as a folder at once, without a sniff first (#5005). For a .tar.gz
	// that is the type of a .gz, which Tracker opens by its contents.
	if (fCreatedPath != NULL) {
		char type[B_MIME_TYPE_LENGTH] = "";
		{
			BAutolock _(sLock);
			if (fFormat >= 0 && (size_t)fFormat < sFormats.size()) {
				strlcpy(type, sFormats[fFormat].info.mime_type,
					sizeof(type));
			}
		}
		BNode node(fCreatedPath);
		BNodeInfo info(&node);
		if (type[0] != '\0' && info.InitCheck() == B_OK)
			info.SetType(type);
	}
	return B_OK;
}


// #pragma mark - BArchiveRoster


BArchiveRoster::BArchiveRoster()
	:
	fScanned(false)
{
}


BArchiveRoster::~BArchiveRoster()
{
}


BArchiveRoster*
BArchiveRoster::Default()
{
	static BArchiveRoster* sDefault = NULL;
	BAutolock _(sLock);
	if (sDefault == NULL)
		sDefault = new(std::nothrow) BArchiveRoster;
	return sDefault;
}


void
BArchiveRoster::_Scan()
{
	load_add_ons();
	fScanned = true;
}


int32
BArchiveRoster::CountFormats()
{
	BAutolock _(sLock);
	_Scan();
	return (int32)sFormats.size();
}


status_t
BArchiveRoster::GetFormatInfo(int32 index, archive_format_info* info)
{
	if (info == NULL)
		return B_BAD_VALUE;
	BAutolock _(sLock);
	_Scan();
	if (index < 0 || index >= (int32)sFormats.size())
		return B_BAD_INDEX;
	*info = sFormats[index].info;
	return B_OK;
}


status_t
BArchiveRoster::FindFormat(const char* name, archive_format_info* info)
{
	BAutolock _(sLock);
	const LoadedFormat* format = find_format(name);
	if (format == NULL)
		return B_ENTRY_NOT_FOUND;
	if (info != NULL)
		*info = format->info;
	return B_OK;
}


status_t
BArchiveRoster::Identify(const entry_ref* ref, archive_format_info* info)
{
	if (ref == NULL)
		return B_BAD_VALUE;
	BFile file(ref, B_READ_ONLY);
	if (file.InitCheck() != B_OK)
		return file.InitCheck();
	BAutolock _(sLock);
	const LoadedFormat* format = identify(&file);
	if (format == NULL)
		return B_NOT_SUPPORTED;
	if (info != NULL)
		*info = format->info;
	return B_OK;
}


// The choices of one format, with the factory values for what is not set.
static void
format_choices(const char* format, BMessage& choices)
{
	BMessage settings;
	read_settings(settings);
	choices.MakeEmpty();
	settings.FindMessage(format, &choices);
}


bool
BArchiveRoster::OpensAsFolder(const char* format)
{
	archive_format_info info;
	if (FindFormat(format, &info) != B_OK
		|| (info.abilities & B_ARCHIVE_CAN_READ) == 0)
		return false;
	BMessage choices;
	format_choices(info.name, choices);
	return choices.GetBool("open as folder", info.open_as_folder);
}


archive_level
BArchiveRoster::Level(const char* format)
{
	BMessage choices;
	format_choices(format, choices);
	int32 level = choices.GetInt32("level", B_ARCHIVE_LEVEL_NORMAL);
	if (level < B_ARCHIVE_LEVEL_FAST || level > B_ARCHIVE_LEVEL_MAXIMUM)
		level = B_ARCHIVE_LEVEL_NORMAL;
	return (archive_level)level;
}


bool
BArchiveRoster::Solid(const char* format)
{
	// A format that is always solid is solid whatever the file says.
	archive_format_info info;
	if (FindFormat(format, &info) == B_OK
		&& (info.options & B_ARCHIVE_OPTION_ALWAYS_SOLID) != 0)
		return true;
	BMessage choices;
	format_choices(format, choices);
	return choices.GetBool("solid", false);
}


static status_t
set_choice(const char* format, const char* field, type_code type,
	const void* data, ssize_t size)
{
	if (format == NULL || format[0] == '\0')
		return B_BAD_VALUE;
	BMessage settings;
	read_settings(settings);
	BMessage choices;
	settings.FindMessage(format, &choices);
	choices.RemoveName(field);
	choices.AddData(field, type, data, size);
	settings.RemoveName(format);
	settings.AddMessage(format, &choices);
	return BArchiveRoster::Default()->SetSettings(settings);
}


status_t
BArchiveRoster::SetOpensAsFolder(const char* format, bool asFolder)
{
	return set_choice(format, "open as folder", B_BOOL_TYPE, &asFolder,
		sizeof(asFolder));
}


status_t
BArchiveRoster::SetLevel(const char* format, archive_level level)
{
	int32 value = level;
	return set_choice(format, "level", B_INT32_TYPE, &value, sizeof(value));
}


status_t
BArchiveRoster::SetSolid(const char* format, bool solid)
{
	return set_choice(format, "solid", B_BOOL_TYPE, &solid, sizeof(solid));
}


status_t
BArchiveRoster::GetDefaultOptions(const char* format, BMessage* options)
{
	if (options == NULL)
		return B_BAD_VALUE;
	options->MakeEmpty();
	archive_format_info info;
	if (FindFormat(format, &info) != B_OK)
		return B_ENTRY_NOT_FOUND;
	if ((info.options & B_ARCHIVE_OPTION_LEVEL) != 0)
		options->AddInt32(B_ARCHIVE_LEVEL_OPTION, Level(info.name));
	if ((info.options
			& (B_ARCHIVE_OPTION_SOLID | B_ARCHIVE_OPTION_ALWAYS_SOLID)) != 0)
		options->AddBool(B_ARCHIVE_SOLID_OPTION, Solid(info.name));
	return B_OK;
}


status_t
BArchiveRoster::GetSettings(BMessage* settings)
{
	if (settings == NULL)
		return B_BAD_VALUE;
	read_settings(*settings);
	return B_OK;
}


status_t
BArchiveRoster::SetSettings(const BMessage& settings)
{
	BPath path;
	status_t status = settings_path(path);
	if (status != B_OK)
		return status;
	BPath parent;
	if (path.GetParent(&parent) == B_OK)
		create_directory(parent.Path(), 0755);
	// Written next to it and renamed, so a reader never sees half a file
	// (r5_admin_replace_file(), libr5admin.so).
	BMallocIO buffer;
	status = settings.Flatten(&buffer);
	if (status == B_OK) {
		status = r5_admin_replace_file(path.Path(), buffer.Buffer(),
			buffer.BufferLength(), 0644);
	}
	fSettings = settings;
	return status;
}


status_t
BArchiveRoster::_Write()
{
	return SetSettings(fSettings);
}


// #pragma mark - Archives as folders


static status_t
mount_server_request(BMessage& request, BMessage& reply)
{
	BMessenger server(kMountServerSignature);
	if (!server.IsValid())
		return B_NAME_NOT_FOUND;
	status_t status = r5_admin_send(server, &request, &reply, 30000000);
	if (status != B_OK)
		return status;
	return reply.GetInt32("error", B_ERROR);
}


status_t
r5_archive_mount(const entry_ref* archive, dev_t* _volume)
{
	if (archive == NULL || _volume == NULL)
		return B_BAD_VALUE;
	BPath path;
	BEntry entry(archive, true);
	status_t status = entry.GetPath(&path);
	if (status != B_OK)
		return status;
	BMessage request(kMountArchive);
	request.AddString("path", path.Path());
	BMessage reply;
	status = mount_server_request(request, reply);
	if (status != B_OK)
		return status;
	int32 device;
	if (reply.FindInt32("device", &device) != B_OK)
		return B_ERROR;
	*_volume = device;
	return B_OK;
}


status_t
r5_archive_release(dev_t volume)
{
	BMessage request(kReleaseArchive);
	request.AddInt32("device", volume);
	BMessage reply;
	return mount_server_request(request, reply);
}


bool
r5_archive_is_volume(dev_t volume)
{
	fs_info info;
	if (fs_stat_dev(volume, &info) != 0)
		return false;
	return strcmp(info.fsh_name, "userlandfs") == 0
		&& strcmp(info.device_name, "archivefs") == 0;
}


status_t
r5_archive_volume_source(dev_t volume, entry_ref* _archive)
{
	if (_archive == NULL)
		return B_BAD_VALUE;
	if (!r5_archive_is_volume(volume))
		return B_BAD_VALUE;
	BMessage request(kArchiveSource);
	request.AddInt32("device", volume);
	BMessage reply;
	status_t status = mount_server_request(request, reply);
	if (status != B_OK)
		return status;
	const char* path;
	if (reply.FindString("path", &path) != B_OK)
		return B_ERROR;
	return get_ref_for_path(path, _archive);
}


// #pragma mark - For add-ons


status_t
r5_archive_clean_path(const char* path, char* clean, size_t size)
{
	if (path == NULL || clean == NULL || size == 0)
		return B_BAD_VALUE;
	BString result;
	if (path[0] == '/' || path[0] == '\\')
		result = "/";
	const char* part = path;
	while (true) {
		const char* end = part;
		while (*end != '\0' && *end != '/' && *end != '\\')
			end++;
		int32 length = end - part;
		if (length > 0 && !(length == 1 && part[0] == '.')) {
			if (result.Length() > 0 && result != "/")
				result << '/';
			result.Append(part, length);
		}
		if (*end == '\0')
			break;
		part = end + 1;
	}
	if (result.IsEmpty() || result == "/")
		return B_BAD_VALUE;
	if ((size_t)result.Length() >= size)
		return B_NAME_TOO_LONG;
	strlcpy(clean, result.String(), size);
	return B_OK;
}


status_t
r5_archive_entry_data(off_t size, BPositionIO** _data)
{
	if (_data == NULL || size < 0)
		return B_BAD_VALUE;
	if (size <= kMaxEntryInMemory) {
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
	if (size > INT64_MAX - kKeepFree)
		return B_DEVICE_FULL;
	return temporary_file(size + kKeepFree, _data);
}
