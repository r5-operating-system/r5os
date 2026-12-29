/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * libr5archive.so: the Archive Kit (docs/LIBR5.md, "Archive Kit"; R5Book
 * archive-kit.html). One way for every program to read and make archives,
 * with one add-on per format, as the Translation Kit has one translator per
 * picture format.
 *
 * The shape follows the Storage Kit: BArchive opens an archive and walks it
 * like BDirectory (GetNextEntry()), BArchiveEntry gives the name, size and
 * date like BEntry and reads the data as a BPositionIO. BArchiveWriter makes
 * a new archive. BArchiveRoster finds the add-ons the way BTranslatorRoster
 * finds translators, and keeps the choices of Settings, Archives.
 *
 * Not "Archiver": Haiku's BArchivable and BArchiver store objects, which is
 * something else.
 *
 * A function or class that shipped does not change. New ones go at the end.
 */
#ifndef _R5_ARCHIVE_H
#define _R5_ARCHIVE_H


#include <Entry.h>
#include <Message.h>
#include <Mime.h>
#include <OS.h>
#include <image.h>
#include <SupportDefs.h>
#include <sys/stat.h>
#include <time.h>


class BDataIO;
class BPositionIO;


namespace BArchiveKit {


// What an add-on can do with a format (archive_format_info::abilities).
enum {
	B_ARCHIVE_CAN_READ		= 0x01,
	B_ARCHIVE_CAN_WRITE		= 0x02
};

// Which options a format knows (archive_format_info::options).
enum {
	B_ARCHIVE_OPTION_LEVEL	= 0x01,	// int32 "level", an archive_level
	B_ARCHIVE_OPTION_SOLID	= 0x02,	// bool "solid"
	// Added 7 Dec 2026 (#4974): the format is always solid, and "solid"
	// cannot be turned off (libarchive's 7z writer). Settings shows the
	// choice on and gray; the kit always passes "solid" true.
	B_ARCHIVE_OPTION_ALWAYS_SOLID = 0x04,
	// Added 23 Dec 2026: the format can keep the attributes of files and
	// folders, bool "attributes". Off unless a program asks for it.
	B_ARCHIVE_OPTION_ATTRIBUTES = 0x08
};

// The compression level: Fast, Normal or Maximum on the Archives page.
enum archive_level {
	B_ARCHIVE_LEVEL_FAST	= 0,
	B_ARCHIVE_LEVEL_NORMAL	= 1,
	B_ARCHIVE_LEVEL_MAXIMUM	= 2
};

// The names of the option fields in an options BMessage.
#define B_ARCHIVE_LEVEL_OPTION	"level"
#define B_ARCHIVE_SOLID_OPTION	"solid"
#define B_ARCHIVE_ATTRIBUTES_OPTION	"attributes"

#define B_ARCHIVE_ADD_ONS_DIRECTORY	"ArchiveReaders"


struct archive_format_info {
	char		name[32];			// "zip": the id, also in the settings
	char		label[64];			// "Zip archive", for people
	char		mime_type[B_MIME_TYPE_LENGTH];
	char		extensions[64];		// "zip", several separated by spaces
	uint32		abilities;			// B_ARCHIVE_CAN_READ | B_ARCHIVE_CAN_WRITE
	uint32		options;			// B_ARCHIVE_OPTION_*
	bool		open_as_folder;		// the factory choice of "Open as folder"
	uint8		_reserved0[3];
	uint32		_reserved[8];
};


// What an add-on knows about one entry. Paths use '/' and never start
// with one; a folder has no '/' at the end.
struct archive_entry_info {
	char		path[B_PATH_NAME_LENGTH];
	mode_t		mode;				// S_IFREG, S_IFDIR or S_IFLNK and the bits
	off_t		size;
	time_t		modified;
	// Added 23 Dec 2026, only for a writer with the option "attributes": the
	// attributes one after the other, each as its name with the 0 at the
	// end, its type (uint32), its size (uint64) and its data, the numbers
	// big-endian. NULL and 0 when there are none. An add-on that has no room
	// for them answers B_BUFFER_OVERFLOW before it writes anything.
	const void*	attributes;
	uint32		attributes_size;
	uint32		_reserved[5];
};


// #pragma mark - For add-ons


// An add-on's reader of one archive. Entries are numbered from 0. The kit
// calls one reader from one thread at a time.
class BArchiveReader {
public:
	virtual						~BArchiveReader();

	virtual	int32				CountEntries() = 0;
	virtual	status_t			GetEntryInfo(int32 index,
									archive_entry_info* info) = 0;
	// The data of an entry, from its start; the caller deletes it. It may
	// be read after the reader is gone.
	virtual	status_t			OpenEntry(int32 index,
									BPositionIO** _data) = 0;
	// For a link: where it points.
	virtual	status_t			ReadLink(int32 index, char* buffer,
									size_t size);

private:
	virtual	void				_ReservedReader1();
	virtual	void				_ReservedReader2();
	virtual	void				_ReservedReader3();
			uint32				_reserved[4];
};


// An add-on's writer of one new archive. Add() is called once per entry,
// folders before what is in them; Finish() once at the end.
class BArchiveWriterAddOn {
public:
	virtual						~BArchiveWriterAddOn();

	// "data" is NULL for a folder. Since 7 Dec 2026 the kit always gives the
	// size of a file and a link: it gathers data of unknown size itself.
	virtual	status_t			Add(const archive_entry_info& info,
									BDataIO* data) = 0;
	virtual	status_t			Finish() = 0;

private:
	virtual	void				_ReservedWriter1();
	virtual	void				_ReservedWriter2();
			uint32				_reserved[4];
};


// What an add-on in ArchiveReaders makes with instantiate_archive_add_on().
class BArchiveAddOn {
public:
	virtual						~BArchiveAddOn();

	virtual	int32				CountFormats() = 0;
	virtual	status_t			GetFormatInfo(int32 index,
									archive_format_info* info) = 0;
	// How sure the add-on is that "source" is one of its formats: 0 for
	// no, 1 for certain. "_format" gets the index of the format.
	virtual	float				Identify(BPositionIO* source,
									int32* _format) = 0;
	// The reader takes over "source".
	virtual	status_t			NewReader(int32 format, BPositionIO* source,
									BArchiveReader** _reader) = 0;
	// The writer takes over "target". "options" are always complete: the
	// kit fills in the choice from Settings for what the program left out.
	virtual	status_t			NewWriter(int32 format, BPositionIO* target,
									const BMessage& options,
									BArchiveWriterAddOn** _writer);

private:
	virtual	void				_ReservedAddOn1();
	virtual	void				_ReservedAddOn2();
	virtual	void				_ReservedAddOn3();
			uint32				_reserved[4];
};


// #pragma mark - For programs


class BArchive;


class BArchiveEntry {
public:
								BArchiveEntry();
								~BArchiveEntry();

			status_t			InitCheck() const;
			void				Unset();

			// The path inside the archive ("Photos/Lake.jpg") and its last
			// part ("Lake.jpg").
			const char*			Path() const;
			const char*			Name() const;
			int32				Index() const;

			bool				IsFile() const;
			bool				IsDirectory() const;
			bool				IsSymLink() const;
			mode_t				Permissions() const;
			off_t				Size() const;
			time_t				ModificationTime() const;

			// The data, as a stream of its own; the caller deletes it.
			status_t			GetData(BPositionIO** _data) const;
			status_t			ReadLink(char* buffer, size_t size) const;

private:
			friend class BArchive;

			BArchive*			fArchive;
			int32				fIndex;
			archive_entry_info	fInfo;
			uint32				_reserved[4];
};


class BArchive {
public:
								BArchive();
								BArchive(const entry_ref* ref);
								BArchive(const char* path);
	virtual						~BArchive();

			status_t			SetTo(const entry_ref* ref);
			status_t			SetTo(const char* path);
			// Takes over "source".
			status_t			SetTo(BPositionIO* source);
			void				Unset();
			status_t			InitCheck() const;

			// The format, as in archive_format_info::name ("zip").
			const char*			FormatName() const;

			int32				CountEntries() const;
			status_t			GetNextEntry(BArchiveEntry* entry);
			status_t			Rewind();
			status_t			GetEntryAt(int32 index, BArchiveEntry* entry);
			status_t			FindEntry(const char* path,
									BArchiveEntry* entry);

private:
			friend class BArchiveEntry;

								BArchive(const BArchive&);
			BArchive&			operator=(const BArchive&);

			BArchiveReader*		fReader;
			image_id			fImage;
			status_t			fStatus;
			int32				fNext;
			char				fFormat[32];
			uint32				_reserved[8];
};


class BArchiveWriter {
public:
	// "format" is a name such as "zip". Without options the writer uses the
	// choice from Settings, Archives; options a program passes win.
								BArchiveWriter(const entry_ref* directory,
									const char* name, const char* format,
									const BMessage* options = NULL);
								BArchiveWriter(const char* path,
									const char* format,
									const BMessage* options = NULL);
								// The caller keeps "target": delete it
								// after the writer, not before.
								BArchiveWriter(BPositionIO* target,
									const char* format,
									const BMessage* options = NULL);
	virtual						~BArchiveWriter();

			status_t			InitCheck() const;

			// A file, link or folder (with what is in it). "pathInArchive"
			// NULL means the entry's name. A file that grows while it is
			// added is stored as it was at its size when it was added.
			status_t			AddEntry(const BEntry& entry,
									const char* pathInArchive = NULL);
			status_t			AddData(BDataIO* data, const char* pathInArchive,
									off_t size = -1, time_t modified = 0,
									mode_t permissions = 0644);
			status_t			AddDirectory(const char* pathInArchive,
									time_t modified = 0);
			// Added 23 Dec 2026. The folder itself, with its date and
			// permissions, without what is in it.
			status_t			AddFolder(const BEntry& entry,
									const char* pathInArchive);
			// Added 23 Dec 2026. With the option "attributes": how many
			// did not fit in the archive (zip has room for 64 KB per file,
			// compressed; the largest go first).
			int32				CountAttributesLeftOut() const;
			// Writes the end of the archive. A writer deleted without it
			// leaves no archive behind when it made the file itself.
			status_t			Finish();

private:
								BArchiveWriter(const BArchiveWriter&);
			BArchiveWriter&		operator=(const BArchiveWriter&);

			void				_Init(BPositionIO* target, const char* format,
									const BMessage* options);
			status_t			_AddTree(const BEntry& entry, const char* path,
									bool contents = true);
			status_t			_Add(archive_entry_info& info, BDataIO* data,
									const BEntry& entry);

			BArchiveWriterAddOn* fWriter;
			image_id			fImage;
			status_t			fStatus;
			char*				fCreatedPath;
			bool				fFinished;
			// Index of the format in the kit's list, for its type at
			// Finish() (#5005); was one of the reserved words.
			int32				fFormat;
			// Two more of them, 23 Dec 2026.
			int32				fAttributesLeftOut;
			bool				fAttributes;
			uint32				_reserved[5];
};


// The installed formats and the choices of Settings, Archives
// (~/config/settings/r5/archives).
class BArchiveRoster {
public:
	static	BArchiveRoster*		Default();

			int32				CountFormats();
			status_t			GetFormatInfo(int32 index,
									archive_format_info* info);
			status_t			FindFormat(const char* name,
									archive_format_info* info);
			// The format of a file, by its contents. B_NOT_SUPPORTED when
			// no add-on reads it.
			status_t			Identify(const entry_ref* ref,
									archive_format_info* info);

			// Settings, Archives.
			bool				OpensAsFolder(const char* format);
			status_t			SetOpensAsFolder(const char* format,
									bool asFolder);
			archive_level		Level(const char* format);
			status_t			SetLevel(const char* format,
									archive_level level);
			bool				Solid(const char* format);
			status_t			SetSolid(const char* format, bool solid);
			// The options a writer of this format uses when a program
			// passes none.
			status_t			GetDefaultOptions(const char* format,
									BMessage* options);
			// All choices at once, as the Archives page reverts them.
			status_t			GetSettings(BMessage* settings);
			status_t			SetSettings(const BMessage& settings);

private:
								BArchiveRoster();
								~BArchiveRoster();
			void				_Scan();
			status_t			_Write();

			BMessage			fSettings;
			bool				fScanned;
			uint32				_reserved[8];
};


}	// namespace BArchiveKit


// #pragma mark - Archives as folders (archivefs)


// The mount_server mounts an archive as a read-only folder for the person
// who asks, if that person may read it. "_volume" is the new volume, or the
// one already mounted for the same archive.
status_t	r5_archive_mount(const entry_ref* archive, dev_t* _volume);
// The volume is no longer shown: the mount_server unmounts it as soon as no
// file in it is open.
status_t	r5_archive_release(dev_t volume);
// True for a volume of archivefs.
bool		r5_archive_is_volume(dev_t volume);
// The archive a volume of archivefs shows.
status_t	r5_archive_volume_source(dev_t volume, entry_ref* _archive);


// #pragma mark - For add-ons (added 7 Dec 2026, #4973 to #4976)


// A path from an archive as the kit gives it: '/' between the parts ('\'
// counts as one too), no empty or "." parts and no '/' at the end. A path
// that starts at the root keeps one '/' in front, and ".." stays: BArchive
// refuses such an entry itself. B_BAD_VALUE when nothing is left,
// B_NAME_TOO_LONG when it does not fit in "size".
status_t	r5_archive_clean_path(const char* path, char* clean, size_t size);
// A place for the unpacked data of an entry of "size" bytes, which the
// caller deletes: memory up to 32 MB, else a file in /tmp that is gone when
// it is deleted, and only when 512 MB of the disk stay free after it
// (B_DEVICE_FULL).
status_t	r5_archive_entry_data(off_t size, BPositionIO** _data);


#endif	// _R5_ARCHIVE_H
