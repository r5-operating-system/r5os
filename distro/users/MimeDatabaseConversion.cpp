/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Takes what a person changed out of the old file type database of an account
 * (docs/design/MIME-OWN-CHANGES.md, section 3). It had whole copies of types;
 * the new folder has only the changes, and the Storage Kit
 * (distro/user-paths/storage/mime/DatabaseLocation.cpp) reads everything else
 * from the system.
 *
 * What the person changed is found by comparing three states of every
 * attribute of a type: the system's at the last sign-in of an R5 that brought
 * the copies up to date (the base, kept as hashes in kBasePath), the system's
 * now, and the account's. A value that equals the base or the system is not a
 * change. When in doubt a value is kept.
 *
 * An account that never had a base has a copy of the whole system database,
 * made when it first signed in. A base is made for it here: a type of that
 * copy that nothing wrote to later counts as not changed by the person. In an
 * application's own type, which its first start writes to, only the values
 * that no person sets and the icons that R5 shipped count as such. Everything
 * else counts as changed.
 *
 * Each type goes over as a whole or not at all. One that cannot be read or
 * written keeps a mark on the new folder (kTodoPrefix), and only the marked
 * types are tried again at the next sign-in: what the person did since with
 * the others stays.
 *
 * After a power cut an attribute can have its size but not its contents: BFS
 * logs only the first for a larger one. So each value is marked in its file
 * (kUnsavedPrefix) until everything is on the disk, and a value that still has
 * the mark at the next sign-in is written again.
 */


#include "MimeDatabaseConversion.h"

#include <DataIO.h>
#include <Mime.h>
#include <R5Admin.h>
#include <TypeConstants.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fs_attr.h>
#include <fs_info.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <syslog.h>
#include <unistd.h>

#include <algorithm>
#include <map>
#include <new>
#include <set>
#include <string>
#include <vector>

#include <r5_sha256.h>

#include "ShippedIcons.h"


namespace {


struct Attribute {
	uint32		type;
	std::string	data;

	bool operator==(const Attribute& other) const
	{
		return type == other.type && data == other.data;
	}
};

typedef std::map<std::string, Attribute> AttributeMap;
typedef std::map<std::string, AttributeMap> TypeMap;
	// by "supertype" or "supertype/subtype"
typedef std::map<std::string, std::string> HashMap;
	// attribute name to hash
typedef std::map<std::string, HashMap> BaseMap;
typedef std::set<std::string> NameSet;


const char* const kOldDatabase = "config/settings/mime_db";
// distro/user-paths/storage/mime/database_support.cpp has the same name.
const char* const kNewDatabase = "config/settings/mime_db_changes";
// On the new folder, once it is known which types have to go over. From then
// on only the types that have a mark are left to do: this and the type, or
// this, a supertype and a slash for all types in it.
const char* const kConvertedAttribute = "R5:converted";
const char* const kTodoPrefix = "R5:todo:";
// On a file with changes to a type of the system; DatabaseLocation.cpp has the
// same name.
const char* const kChangesAttribute = "R5:changes";
// On a file, with the name of a value without its prefix: Login wrote that value
// and it is not known to be on the disk. DatabaseLocation.cpp has the same name;
// it takes the mark away when a program changes the value.
const char* const kUnsavedPrefix = "R5:new:";
const char* const kBasePath = "config/settings/system/mime_db_base";
const char* const kBaseHeader = "R5 mime_db base 1";
const char* const kTypeAttribute = "META:TYPE";
const char* const kPreferredAppAttribute = "META:PREF_APP";
const char* const kMiniIconAttribute = "META:M:STD_ICON";
const char* const kLargeIconAttribute = "META:L:STD_ICON";
const char* const kIconAttribute = "META:ICON";
const char* const kAppHintAttribute = "META:PPATH";
const char* const kSupportedTypesAttribute = "META:FILE_TYPES";
// What the Storage Kit reads has the first; the second in its place says that
// the account removed the value (DatabaseLocation.cpp).
const char* const kAttributePrefix = "META:";
const char* const kRemovedPrefix = "GONE:";

const size_t kMaxBaseSize = 8 * 1024 * 1024;
// The first-sign-in copy wrote a type and its attributes in one go, and the
// types right after each other; a slow disk may have paused in between.
const time_t kCopySeconds = 2;
const time_t kCopyPause = 30;

// The person controls what is in the home: the values of one type, which Login
// holds in memory, and what one sign-in reads have a limit. The system's whole
// database is about 1 % of the second.
const off_t kMaxTypeSize = 4 * 1024 * 1024;
const off_t kMaxTotalSize = 64 * 1024 * 1024;
const int32 kMaxEntries = 100000;
// Lines in the syslog about things that are left out.
const int32 kMaxLogged = 20;

// Until 23 Dec 2026 every sign-in wrote these two from the system database:
// an account that has both is from then.
const char* const kFolderTypes[] = {
	"application/x-vnd.be-directory",
	"application/x-vnd.haiku-virtual-directory"
};

// Until 23 Dec 2026 the system had no icon for four types, and Tracker wrote
// its own into the account (issue #5778). These are the hashes, as in the
// base, of every icon R5 shipped for them: one of these is not a choice of
// the person. The list is complete; a later icon is in the system.
const struct {
	const char*	type;
	const char*	hash;
} kTrackerIcons[] = {
	{ "application/octet-stream", "ca445e9d1bfe0a0b" },
	{ "application/x-vnd.be-root", "7c3d27d38a89e1fe" },
	{ "application/x-vnd.be-root", "e32e6702e4e008ff" },
	{ "application/x-vnd.be.printer", "be375da657f15152" },
	{ "application/x-vnd.be.printer", "55013677526415cc" },
	{ "application/x-vnd.be.printer-spool", "0a9e99274f8a76cf" }
};


class FileDescriptor {
public:
	FileDescriptor(int fd) : fFD(fd) {}
	~FileDescriptor() { if (fFD >= 0) close(fFD); }

	int Get() const { return fFD; }
	bool IsSet() const { return fFD >= 0; }

private:
	FileDescriptor(const FileDescriptor&);
	FileDescriptor& operator=(const FileDescriptor&);

	int fFD;
};


class Directory {
public:
	Directory(DIR* dir) : fDir(dir) {}
	~Directory() { if (fDir != NULL) closedir(fDir); }

	DIR* Get() const { return fDir; }

private:
	Directory(const Directory&);
	Directory& operator=(const Directory&);

	DIR* fDir;
};


//!	What one reading of a database may take.
class Budget {
public:
	Budget() : fSize(0), fEntries(0) {}

	bool Take(off_t size)
	{
		fSize += size;
		return ++fEntries <= kMaxEntries && fSize <= kMaxTotalSize;
	}

private:
	off_t	fSize;
	int32	fEntries;
};


//!	Logs what is left out for good, but not without end.
class SkipLog {
public:
	SkipLog() : fCount(0) {}
	~SkipLog()
	{
		if (fCount > kMaxLogged) {
			syslog(LOG_WARNING, "Login: and %" B_PRId32 " more file types that "
				"are left out", fCount - kMaxLogged);
		}
	}

	void Skip(const std::string& type, const char* why)
	{
		if (++fCount <= kMaxLogged) {
			syslog(LOG_WARNING, "Login: the file type %s is left out: %s",
				type.c_str(), why);
		}
	}

private:
	int32	fCount;
};


std::string
hash_of(const Attribute& attribute)
{
	std::string value((const char*)&attribute.type, sizeof(attribute.type));
	value += attribute.data;
	uint8 digest[32];
	r5_sha256((const uint8_t*)value.data(), value.size(), digest);

	// 64 bits are plenty to see that a value changed.
	char text[17];
	for (int32 i = 0; i < 8; i++)
		snprintf(text + 2 * i, 3, "%02x", digest[i]);
	return text;
}


// False when an attribute could not be read, or when the type is too large, so
// that a type is never judged by half of its attributes.
bool
read_attributes(int fd, AttributeMap& attributes, Budget& budget)
{
	// fs_close_attr_dir() is closedir()
	Directory dir(fs_fopen_attr_dir(fd));
	if (dir.Get() == NULL)
		return false;

	off_t left = kMaxTypeSize;
	errno = 0;
	while (struct dirent* entry = fs_read_attr_dir(dir.Get())) {
		attr_info info;
		if (fs_stat_attr(fd, entry->d_name, &info) != 0 || info.size < 0
			|| info.size > left
			|| !budget.Take(info.size + (off_t)strlen(entry->d_name)))
			return false;
		left -= info.size;
		Attribute& attribute = attributes[entry->d_name];
		attribute.type = info.type;
		attribute.data.resize((size_t)info.size);
		if (info.size > 0
			&& fs_read_attr(fd, entry->d_name, info.type, 0,
				&attribute.data[0], (size_t)info.size) != info.size)
			return false;
		errno = 0;
	}
	return errno == 0;
}


int
open_entry(int directory, const char* name, int flags)
{
	return openat(directory, name,
		flags | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
}


// After a failed open_entry(): it is a link or another kind of file. Login
// does not follow one in a home.
bool
is_other_kind(int error)
{
	return error == ELOOP || error == ENOTDIR;
}


// A name with a control character cannot be in the base. No type has one.
bool
is_plain_name(const char* name)
{
	for (; *name != '\0'; name++) {
		if ((uint8)*name < ' ')
			return false;
	}
	return true;
}


// False when the directory could not be read to its end.
bool
names_in(int directory, NameSet& names, Budget& budget)
{
	int fd = open_entry(directory, ".", O_RDONLY | O_DIRECTORY);
	if (fd < 0)
		return false;
	// fdopendir() takes the descriptor over
	Directory dir(fdopendir(fd));
	if (dir.Get() == NULL) {
		close(fd);
		return false;
	}
	errno = 0;
	while (struct dirent* entry = readdir(dir.Get())) {
		if (!budget.Take(strlen(entry->d_name)))
			return false;
		if (strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0
			&& is_plain_name(entry->d_name))
			names.insert(entry->d_name);
		errno = 0;
	}
	return errno == 0;
}


// In a home only the person's own files and those of a package count, as in
// DatabaseLocation::IsAcceptedNode().
bool
is_accepted(const struct stat& st, bool inHome, uid_t uid)
{
	if (!inHome || st.st_uid == uid)
		return true;
	fs_info info;
	return fs_stat_dev(st.st_dev, &info) == 0
		&& strcmp(info.fsh_name, "packagefs") == 0;
}


//!	The databases below the account's own, as the Storage Kit looks them up.
struct SystemTypes {
	TypeMap	types;
	NameSet	unreadable;
		// types, and "supertype/" when it is not known which types are in it

	// Nothing can be said about an account's copy of such a type.
	bool IsUnreadable(const std::string& type) const
	{
		return unreadable.find(type) != unreadable.end()
			|| unreadable.find(type.substr(0, type.find('/')) + "/")
				!= unreadable.end();
	}

	void Read(int fd, const std::string& type, Budget& budget)
	{
		if (types.find(type) != types.end() || IsUnreadable(type))
			return;
		AttributeMap attributes;
		if (read_attributes(fd, attributes, budget))
			types[type].swap(attributes);
		else
			Unreadable(type);
	}

	void Unreadable(const std::string& type)
	{
		if (types.find(type) != types.end())
			return;
		if (unreadable.insert(type).second) {
			syslog(LOG_ERR, "Login: cannot read the system's file type %s",
				type.c_str());
		}
	}
};


// Adds the types of one database that an earlier one does not have. False when
// it is not known which supertypes there are.
bool
read_database(int directory, bool inHome, uid_t uid, SystemTypes& system,
	SkipLog& log)
{
	Budget budget;
	NameSet supertypes;
	if (!names_in(directory, supertypes, budget))
		return false;
	for (NameSet::iterator super = supertypes.begin();
			super != supertypes.end(); super++) {
		FileDescriptor superFD(open_entry(directory, super->c_str(),
			O_RDONLY | O_DIRECTORY));
		struct stat st;
		if (!superFD.IsSet() || fstat(superFD.Get(), &st) != 0) {
			if (is_other_kind(errno))
				log.Skip(*super, "not a folder");
			else if (errno != ENOENT)
				system.Unreadable(*super + "/");
			continue;
		}
		if (is_accepted(st, inHome, uid))
			system.Read(superFD.Get(), *super, budget);

		NameSet subtypes;
		if (!names_in(superFD.Get(), subtypes, budget)) {
			system.Unreadable(*super + "/");
			continue;
		}
		for (NameSet::iterator sub = subtypes.begin(); sub != subtypes.end();
				sub++) {
			std::string type = *super + "/" + *sub;
			FileDescriptor fd(open_entry(superFD.Get(), sub->c_str(),
				O_RDONLY));
			if (!fd.IsSet() || fstat(fd.Get(), &st) != 0) {
				if (is_other_kind(errno))
					log.Skip(type, "a link");
				else if (errno != ENOENT)
					system.Unreadable(type);
				continue;
			}
			if (S_ISREG(st.st_mode) && is_accepted(st, inHome, uid))
				system.Read(fd.Get(), type, budget);
		}
	}
	return true;
}


// The databases below the account's own, in the Storage Kit's order
// (kBaseDirectoryConstants in distro/user-paths/storage/mime/
// database_support.cpp). False when one of them cannot be read at all.
bool
read_system_types(const char* home, uid_t uid, SystemTypes& system,
	SkipLog& log)
{
	static const struct {
		bool		inHome;
		const char*	path;
	} kDatabases[] = {
		{ true, "config/non-packaged/data/mime_db" },
		{ true, "config/data/mime_db" },
		{ false, "/boot/system/non-packaged/data/mime_db" },
		{ false, "/boot/system/data/mime_db" }
	};

	for (size_t i = 0; i < B_COUNT_OF(kDatabases); i++) {
		FileDescriptor directory(kDatabases[i].inHome
			? r5_admin_open_nofollow(home, kDatabases[i].path,
				O_RDONLY | O_DIRECTORY)
			: open(kDatabases[i].path, O_RDONLY | O_DIRECTORY | O_CLOEXEC));
		if (!directory.IsSet()) {
			// Without the system's own database nothing can be compared.
			if (i == B_COUNT_OF(kDatabases) - 1)
				return false;
			if (kDatabases[i].inHome && is_other_kind(errno)) {
				syslog(LOG_WARNING, "Login: %s is a link or not a folder; its "
					"file types are not compared", kDatabases[i].path);
			} else if (errno != ENOENT)
				return false;
			continue;
		}
		if (!read_database(directory.Get(), kDatabases[i].inHome, uid, system,
				log))
			return false;
	}
	return true;
}


// One line for a type, then one line for each of its attributes:
//	application/x-vnd.be-trak
//		<tab>0123456789abcdef META:ICON
bool
parse_base(const char* text, size_t size, BaseMap& base)
{
	const char* end = text + size;
	HashMap* current = NULL;
	bool first = true;
	while (text < end) {
		const char* newline = (const char*)memchr(text, '\n', end - text);
		if (newline == NULL)
			return false;
		std::string line(text, newline - text);
		text = newline + 1;
		if (first) {
			if (line != kBaseHeader)
				return false;
			first = false;
		} else if (!line.empty() && line[0] == '\t') {
			if (current == NULL || line.size() < 19 || line[17] != ' ')
				return false;
			(*current)[line.substr(18)] = line.substr(1, 16);
		} else if (!line.empty())
			current = &base[line];
		else
			return false;
	}
	return !first;
}


bool
is_folder_type(const std::string& type)
{
	for (size_t i = 0; i < B_COUNT_OF(kFolderTypes); i++) {
		if (type == kFolderTypes[i])
			return true;
	}
	return false;
}


// The type of an application itself: it opens itself.
bool
is_application_type(const std::string& type, const AttributeMap& attributes)
{
	AttributeMap::const_iterator found
		= attributes.find(kPreferredAppAttribute);
	return found != attributes.end()
		&& strcasecmp(found->second.data.c_str(), type.c_str()) == 0;
}


// An icon that Tracker wrote into the account, see kTrackerIcons.
bool
is_tracker_icon(const std::string& type, const std::string& attribute,
	const Attribute& value)
{
	if (attribute != kIconAttribute)
		return false;
	std::string hash = hash_of(value);
	for (size_t i = 0; i < B_COUNT_OF(kTrackerIcons); i++) {
		if (type == kTrackerIcons[i].type && hash == kTrackerIcons[i].hash)
			return true;
	}
	return false;
}


// An icon that R5 shipped before 23 Dec 2026 for the application \a type.
bool
is_shipped_icon(const std::string& type, const Attribute& value)
{
	std::string hash = hash_of(value);
	for (size_t i = 0; i < B_COUNT_OF(kShippedIcons); i++) {
		if (hash == kShippedIcons[i].hash
			&& strcasecmp(type.c_str(), kShippedIcons[i].signature) == 0)
			return true;
	}
	return false;
}


// A value of an application's own type that a person does not set: programs
// and packages write these from the program's file.
bool
is_program_value(const std::string& type, const std::string& name,
	const Attribute& value)
{
	return name == kSupportedTypesAttribute || name == kAppHintAttribute
		|| name.find('/') != std::string::npos
			// its icon for files of another type
		|| (name == kIconAttribute && is_shipped_icon(type, value));
}


bool
has_prefix(const std::string& name, const char* prefix)
{
	return name.compare(0, strlen(prefix), prefix) == 0;
}


std::string
removed_marker(const std::string& attribute)
{
	return kRemovedPrefix + attribute.substr(strlen(kAttributePrefix));
}


std::string
unsaved_mark(const std::string& attribute)
{
	return kUnsavedPrefix + attribute.substr(strlen(kAttributePrefix));
}


bool
equals_base(const AttributeMap& user, const HashMap& base)
{
	if (user.size() != base.size())
		return false;
	for (AttributeMap::const_iterator own = user.begin(); own != user.end();
			own++) {
		HashMap::const_iterator before = base.find(own->first);
		if (before == base.end() || before->second != hash_of(own->second))
			return false;
	}
	return true;
}


bool
has_value(const AttributeMap& attributes, const char* name)
{
	AttributeMap::const_iterator found = attributes.find(name);
	return found != attributes.end() && !found->second.data.empty();
}


/*!	What the account keeps of one type: \a values, and the names of the values
	that were \a removed. \a system is NULL when the system does not have the
	type, \a base when it is not known what the system had before. \a untouched
	says that nothing changed the file after it was made. Values are compared by
	their bytes: Login does not unflatten what a person wrote.
*/
void
find_changes(const std::string& type, bool untouched, const AttributeMap& user,
	const AttributeMap* system, const HashMap* base, AttributeMap& values,
	NameSet& removed)
{
	// Without its name the Storage Kit does not see a type.
	if (user.find(kTypeAttribute) == user.end())
		return;
	// The system had this type and dropped it, and the person did not change
	// it: an application that is gone.
	if (system == NULL && base != NULL && equals_base(user, *base))
		return;

	// The old bitmaps of an application were made from its vector icon.
	bool dropBitmaps = is_application_type(type, user)
		&& (has_value(user, kIconAttribute)
			|| (system != NULL && has_value(*system, kIconAttribute)));

	for (AttributeMap::const_iterator own = user.begin(); own != user.end();
			own++) {
		const std::string& name = own->first;
		const Attribute& value = own->second;
		// Tracker's window places and the like are not of the type. An empty
		// value is what a full disk or a power cut left.
		if (name == kTypeAttribute || !has_prefix(name, kAttributePrefix)
			|| value.data.empty()) {
			continue;
		}
		if (dropBitmaps
			&& (name == kMiniIconAttribute || name == kLargeIconAttribute))
			continue;
		if (system != NULL) {
			AttributeMap::const_iterator now = system->find(name);
			if (now != system->end() && now->second == value)
				continue;
			if (is_tracker_icon(type, name, value))
				continue;
			if (base != NULL) {
				HashMap::const_iterator before = base->find(name);
				if (before != base->end() && before->second == hash_of(value))
					continue;
			}
		}
		values[name] = value;
	}

	// A value that is missing in a file nobody changed was never there: a copy
	// that a full disk cut short.
	if (system == NULL || base == NULL || untouched)
		return;
	for (AttributeMap::const_iterator now = system->begin();
			now != system->end(); now++) {
		// These go without the person: see is_program_value() and dropBitmaps.
		if (now->first == kAppHintAttribute
			|| now->first == kSupportedTypesAttribute
			|| now->first.find('/') != std::string::npos
			|| (dropBitmaps && (now->first == kMiniIconAttribute
				|| now->first == kLargeIconAttribute)))
			continue;
		if (now->first != kTypeAttribute
			&& has_prefix(now->first, kAttributePrefix)
			&& user.find(now->first) == user.end()
			&& base->find(now->first) != base->end())
			removed.insert(now->first);
	}
}


bool
has_attribute(int fd, const std::string& name)
{
	attr_info info;
	return fs_stat_attr(fd, name.c_str(), &info) == 0 && info.size > 0;
}


// False when it could not be written; there is no half value then.
bool
write_attribute(int fd, const std::string& name, const Attribute& attribute)
{
	ssize_t size = (ssize_t)attribute.data.size();
	if (fs_write_attr(fd, name.c_str(), attribute.type, 0,
			attribute.data.data(), attribute.data.size()) == size) {
		return true;
	}
	int error = errno;
	fs_remove_attr(fd, name.c_str());
	errno = error;
	return false;
}


// A file that is older than its own creation was put back by a tool, and its
// times say nothing about what was changed.
bool
is_untouched(const struct stat& st)
{
	return st.st_ctime - st.st_crtime <= kCopySeconds
		&& st.st_crtime - st.st_mtime <= kCopySeconds;
}


/*!	Whether some type was changed after it was made. The first start of any
	program does that, so without one the whole database was put back by a tool
	that does not restore the times, and is_untouched() says nothing. The same
	when it cannot be read.
*/
bool
has_touched_type(int database, uid_t uid)
{
	Budget budget;
	NameSet supertypes;
	if (!names_in(database, supertypes, budget))
		return false;
	for (NameSet::iterator super = supertypes.begin();
			super != supertypes.end(); super++) {
		FileDescriptor superFD(open_entry(database, super->c_str(),
			O_RDONLY | O_DIRECTORY));
		NameSet subtypes;
		if (!superFD.IsSet() || !names_in(superFD.Get(), subtypes, budget))
			continue;
		for (NameSet::iterator sub = subtypes.begin(); sub != subtypes.end();
				sub++) {
			struct stat st;
			if (fstatat(superFD.Get(), sub->c_str(), &st, AT_SYMLINK_NOFOLLOW)
					== 0
				&& S_ISREG(st.st_mode) && st.st_uid == uid
				&& st.st_ctime - st.st_crtime > kCopySeconds)
				return true;
		}
	}
	return false;
}


// What is done with each type of the account's database.
class TypeVisitor {
public:
	virtual ~TypeVisitor() {}

	virtual void Visit(const struct stat& st, const std::string& type,
		const AttributeMap& user) = 0;
	// The type could not be read, or with a slash at the end the names of the
	// types in a supertype.
	virtual void Failed(const std::string& type) = 0;
};


// Whether \a only, or without it everything, has something of a supertype.
bool
wants_supertype(const NameSet* only, const std::string& super)
{
	if (only == NULL || only->find(super) != only->end())
		return true;
	NameSet::const_iterator first = only->lower_bound(super + "/");
	return first != only->end() && has_prefix(*first, (super + "/").c_str());
}


// Visits the types of the account's database, or only the ones in \a only.
// False when it is not known which supertypes there are.
bool
visit_types(int database, uid_t uid, const NameSet* only, TypeVisitor& visitor,
	SkipLog& log)
{
	Budget budget;
	NameSet supertypes;
	if (!names_in(database, supertypes, budget))
		return false;
	for (NameSet::iterator super = supertypes.begin();
			super != supertypes.end(); super++) {
		if (!wants_supertype(only, *super))
			continue;
		std::string all = *super + "/";
		FileDescriptor superFD(open_entry(database, super->c_str(),
			O_RDONLY | O_DIRECTORY));
		struct stat st;
		if (!superFD.IsSet() || fstat(superFD.Get(), &st) != 0) {
			if (is_other_kind(errno))
				log.Skip(all, "a link, or not a folder");
			else if (errno != ENOENT) {
				visitor.Failed(*super);
				visitor.Failed(all);
			}
			continue;
		}
		if (st.st_uid != uid) {
			log.Skip(all, "of another account");
			continue;
		}
		if (only == NULL || only->find(*super) != only->end()) {
			AttributeMap attributes;
			if (read_attributes(superFD.Get(), attributes, budget))
				visitor.Visit(st, *super, attributes);
			else
				visitor.Failed(*super);
		}

		NameSet subtypes;
		if (!names_in(superFD.Get(), subtypes, budget)) {
			visitor.Failed(all);
			continue;
		}
		for (NameSet::iterator sub = subtypes.begin(); sub != subtypes.end();
				sub++) {
			std::string type = all + *sub;
			if (only != NULL && only->find(type) == only->end()
				&& only->find(all) == only->end())
				continue;
			// No BMimeType can have such a type.
			if (type.size() >= B_MIME_TYPE_LENGTH) {
				log.Skip(type, "its name is too long");
				continue;
			}
			FileDescriptor fd(open_entry(superFD.Get(), sub->c_str(),
				O_RDONLY));
			if (!fd.IsSet() || fstat(fd.Get(), &st) != 0) {
				if (is_other_kind(errno))
					log.Skip(type, "a link");
				else if (errno != ENOENT)
					visitor.Failed(type);
				continue;
			}
			if (!S_ISREG(st.st_mode)) {
				log.Skip(type, "not a file");
				continue;
			}
			if (st.st_uid != uid) {
				log.Skip(type, "of another account");
				continue;
			}
			if (st.st_nlink != 1) {
				// It could be a file of the system.
				log.Skip(type, "it has a second name");
				continue;
			}
			AttributeMap attributes;
			if (read_attributes(fd.Get(), attributes, budget))
				visitor.Visit(st, type, attributes);
			else
				visitor.Failed(type);
		}
	}
	return true;
}


// Makes the base of an account that has none.
class BaseMaker : public TypeVisitor {
public:
	BaseMaker(const TypeMap& system, bool trustTimes)
		:
		fSystem(system),
		fTrustTimes(trustTimes),
		fIsUseless(false)
	{
	}

	virtual void Visit(const struct stat& st, const std::string& type,
		const AttributeMap& user)
	{
		TypeMap::const_iterator now = fSystem.find(type);
		if (now == fSystem.end())
			return;

		Entry& entry = fEntries[type];
		entry.created = st.st_crtime;
		entry.untouched = fTrustTimes && is_untouched(st);
		entry.always = is_folder_type(type);
		bool isApplication = is_application_type(type, now->second);
		// An attribute only the account has stays.
		for (AttributeMap::const_iterator own = user.begin();
				own != user.end(); own++) {
			if (now->second.find(own->first) == now->second.end())
				continue;
			std::string hash = hash_of(own->second);
			entry.hashes[own->first] = hash;
			if (isApplication
				&& is_program_value(type, own->first, own->second))
				entry.programHashes[own->first] = hash;
		}
		if (S_ISREG(st.st_mode))
			fTimes.push_back(st.st_crtime);
	}

	virtual void Failed(const std::string& type)
	{
		// One type is not converted now, and says nothing about the others.
		// Without a whole supertype or the folder types it would look like an
		// account without the copy, and old values would count as changes.
		if (type[type.size() - 1] == '/' || is_folder_type(type))
			fIsUseless = true;
	}

	bool IsUseless() const
	{
		return fIsUseless;
	}

	// Stays empty for an account that is not from before the base but lost
	// it: nothing says what the person changed, and all of it stays.
	void GetBase(BaseMap& base)
	{
		for (size_t i = 0; i < B_COUNT_OF(kFolderTypes); i++) {
			if (fEntries.find(kFolderTypes[i]) == fEntries.end())
				return;
		}

		// The copy is the longest run of types made right after each other.
		// Programs also make a few dozen in one go; the copy had them all.
		std::sort(fTimes.begin(), fTimes.end());
		time_t copyStart = 0;
		time_t copyEnd = 0;
		size_t longest = 0;
		for (size_t i = 0; i < fTimes.size();) {
			size_t end = i + 1;
			while (end < fTimes.size()
				&& fTimes[end] - fTimes[end - 1] <= kCopyPause)
				end++;
			if (end - i > longest) {
				longest = end - i;
				copyStart = fTimes[i];
				copyEnd = fTimes[end - 1];
			}
			i = end;
		}
		// The image's own account can be without that copy.
		bool haveCopy = fTrustTimes && longest >= fSystem.size() / 2;

		std::map<std::string, Entry>::const_iterator it = fEntries.begin();
		for (; it != fEntries.end(); it++) {
			const Entry& entry = it->second;
			if (entry.always || (haveCopy && entry.untouched
					&& entry.created >= copyStart && entry.created <= copyEnd))
				base[it->first] = entry.hashes;
			else if (!entry.programHashes.empty())
				base[it->first] = entry.programHashes;
		}
	}

private:
	struct Entry {
		time_t	created;
		bool	untouched;
		bool	always;
		HashMap	hashes;
		HashMap	programHashes;
	};

	const TypeMap&					fSystem;
	bool							fTrustTimes;
	std::map<std::string, Entry>	fEntries;
	std::vector<time_t>				fTimes;
	bool							fIsUseless;
};


/*!	Gives a folder that Login made, or one that is the person's already, to the
	person. Any other folder of uid 0 has something in it, and one of another
	account can only have been moved here: those are not touched.
*/
bool
take_folder(int fd, uid_t uid, gid_t gid, mode_t mode)
{
	struct stat st;
	if (fstat(fd, &st) != 0)
		return false;
	if (st.st_uid != uid) {
		Budget budget;
		NameSet names;
		if (st.st_uid != 0 || !names_in(fd, names, budget) || !names.empty()) {
			errno = B_NOT_ALLOWED;
			return false;
		}
	}
	status_t status = r5_admin_set_owner(fd, uid, gid, mode);
	if (status != B_OK)
		errno = status;
	return status == B_OK;
}


// The file of a type in the new folder, only when it is the person's.
int
open_type(int database, const std::string& type, uid_t uid)
{
	size_t slash = type.find('/');
	int fd = open_entry(database, type.substr(0, slash).c_str(),
		O_RDONLY | O_DIRECTORY);
	if (fd >= 0 && slash != std::string::npos) {
		FileDescriptor super(fd);
		fd = open_entry(super.Get(), type.c_str() + slash + 1, O_RDWR);
	}
	if (fd < 0)
		return -1;
	struct stat st;
	if (fstat(fd, &st) == 0 && st.st_uid == uid
		&& (S_ISDIR(st.st_mode) || st.st_nlink == 1))
		return fd;
	close(fd);
	errno = B_NOT_ALLOWED;
	return -1;
}


/*!	Takes back what an earlier sign-in wrote and did not see on the disk. A
	value that a program changed since has no mark any more, and stays.
*/
class Cleaner : public TypeVisitor {
public:
	Cleaner(int database, uid_t uid)
		:
		fDatabase(database),
		fUser(uid)
	{
	}

	virtual void Visit(const struct stat& st, const std::string& type,
		const AttributeMap& own)
	{
		NameSet unsaved;
		bool hasOthers = false;
		for (AttributeMap::const_iterator it = own.begin(); it != own.end();
				it++) {
			if (has_prefix(it->first, kUnsavedPrefix))
				unsaved.insert(it->first.substr(strlen(kUnsavedPrefix)));
		}
		if (unsaved.empty())
			return;
		for (AttributeMap::const_iterator it = own.begin(); it != own.end();
				it++) {
			if ((has_prefix(it->first, kAttributePrefix)
					|| has_prefix(it->first, kRemovedPrefix))
				&& it->first != kTypeAttribute
				&& unsaved.find(it->first.substr(strlen(kAttributePrefix)))
					== unsaved.end())
				hasOthers = true;
		}
		if (!_Clean(type, own, unsaved, hasOthers)) {
			syslog(LOG_ERR, "Login: cannot clean the file type %s: %s",
				type.c_str(), strerror(errno));
			Failed(type);
		}
	}

	virtual void Failed(const std::string& type)
	{
		fFailed.insert(type);
	}

	// The types that must not be converted now.
	const NameSet& FailedTypes() const
	{
		return fFailed;
	}

private:
	bool _Clean(const std::string& type, const AttributeMap& own,
		const NameSet& unsaved, bool hasOthers)
	{
		FileDescriptor fd(open_type(fDatabase, type, fUser));
		if (!fd.IsSet())
			return false;

		// The value goes before its mark.
		const std::string typeName = kTypeAttribute + strlen(kAttributePrefix);
		for (NameSet::const_iterator it = unsaved.begin(); it != unsaved.end();
				it++) {
			// With values of the person the type keeps its name, and the mark
			// that says to write it again.
			if (*it == typeName && hasOthers)
				continue;
			if (!_Remove(fd.Get(), own, kAttributePrefix + *it)
				|| !_Remove(fd.Get(), own, kRemovedPrefix + *it)
				|| !_Remove(fd.Get(), own, kUnsavedPrefix + *it))
				return false;
		}
		return true;
	}

	bool _Remove(int fd, const AttributeMap& own, const std::string& name)
	{
		return own.find(name) == own.end()
			|| fs_remove_attr(fd, name.c_str()) == 0 || errno == ENOENT;
	}

	int		fDatabase;
	uid_t	fUser;
	NameSet	fFailed;
};


// Finds what the person changed in each type. Without a new folder it only
// collects the types that have something to go over; with one it writes them.
class Converter : public TypeVisitor {
public:
	Converter(const SystemTypes& system, const BaseMap& base, bool trustTimes,
		const NameSet& blocked, int database, uid_t uid, gid_t gid)
		:
		fSystem(system),
		fBase(base),
		fTrustTimes(trustTimes),
		fBlocked(blocked),
		fDatabase(database),
		fUser(uid),
		fGroup(gid)
	{
	}

	virtual void Visit(const struct stat& st, const std::string& type,
		const AttributeMap& user)
	{
		if (fSystem.IsUnreadable(type) || fBlocked.find(type) != fBlocked.end()
			|| fBlocked.find(type.substr(0, type.find('/')) + "/")
				!= fBlocked.end()) {
			fLeft.insert(type);
			return;
		}
		TypeMap::const_iterator now = fSystem.types.find(type);
		const AttributeMap* system
			= now != fSystem.types.end() ? &now->second : NULL;
		BaseMap::const_iterator before = fBase.find(type);
		const HashMap* base = before != fBase.end() ? &before->second : NULL;

		AttributeMap values;
		NameSet removed;
		find_changes(type, fTrustTimes && is_untouched(st), user, system, base,
			values, removed);
		// A type of the person's own can have nothing but its name.
		bool isOwnType = system == NULL && base == NULL
			&& user.find(kTypeAttribute) != user.end();
		if (values.empty() && removed.empty() && !isOwnType)
			return;
		if (fDatabase < 0) {
			fLeft.insert(type);
			return;
		}

		Attribute name = user.find(kTypeAttribute)->second;
		if (system != NULL && system->find(kTypeAttribute) != system->end())
			name = system->find(kTypeAttribute)->second;
		if (!_Write(type, name, system != NULL, values, removed)) {
			syslog(LOG_ERR, "Login: cannot write the file type %s: %s",
				type.c_str(), strerror(errno));
			fLeft.insert(type);
		}
	}

	virtual void Failed(const std::string& type)
	{
		if (fDatabase >= 0) {
			syslog(LOG_ERR, "Login: cannot read the file type %s",
				type.c_str());
		}
		fLeft.insert(type);
	}

	// The types that did not go over.
	const NameSet& Left() const
	{
		return fLeft;
	}

	// Everything is on the disk now. A mark that stays does no harm: only a
	// type that is left to do is looked at again.
	void RemoveUnsavedMarks() const
	{
		std::map<std::string, NameSet>::const_iterator it = fUnsaved.begin();
		for (; it != fUnsaved.end(); it++) {
			FileDescriptor fd(open_type(fDatabase, it->first, fUser));
			if (!fd.IsSet())
				continue;
			for (NameSet::const_iterator mark = it->second.begin();
					mark != it->second.end(); mark++)
				fs_remove_attr(fd.Get(), mark->c_str());
		}
	}

private:
	// Opens the file of a type in the folder of its supertype, or makes it.
	int _OpenFile(int super, const char* name, bool& _made)
	{
		for (int32 i = 0; i < 2; i++) {
			int fd = openat(super, name, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW
				| O_NONBLOCK | O_CLOEXEC, 0600);
			if (fd >= 0) {
				_made = true;
				status_t status
					= r5_admin_set_owner(fd, fUser, fGroup, (mode_t)-1);
				if (status == B_OK)
					return fd;
				close(fd);
				unlinkat(super, name, 0);
				errno = status;
				return -1;
			}
			if (errno != EEXIST)
				return -1;

			fd = open_entry(super, name, O_RDWR);
			if (fd < 0)
				return -1;
			struct stat st;
			bool known = fstat(fd, &st) == 0 && S_ISREG(st.st_mode);
			if (known && st.st_uid == fUser && st.st_nlink == 1)
				return fd;
			close(fd);
			// One of uid 0 is what a power cut left between making the file
			// and giving it away, or a second name of a file of the system.
			// Only the name goes.
			if (!known || st.st_uid != 0 || unlinkat(super, name, 0) != 0)
				break;
		}
		errno = B_NOT_ALLOWED;
		return -1;
	}

	// All of it or nothing.
	bool _Write(const std::string& type, const Attribute& name, bool isShipped,
		const AttributeMap& values, const NameSet& removed)
	{
		size_t slash = type.find('/');
		std::string super = type.substr(0, slash);
		if (mkdirat(fDatabase, super.c_str(), 0700) != 0 && errno != EEXIST)
			return false;
		FileDescriptor superFD(open_entry(fDatabase, super.c_str(),
			O_RDONLY | O_DIRECTORY));
		if (!superFD.IsSet()
			|| !take_folder(superFD.Get(), fUser, fGroup, (mode_t)-1))
			return false;

		bool made = false;
		FileDescriptor fd(slash == std::string::npos
			? open_entry(superFD.Get(), ".", O_RDONLY | O_DIRECTORY)
			: _OpenFile(superFD.Get(), type.c_str() + slash + 1, made));
		if (!fd.IsSet())
			return false;

		NameSet written;
		NameSet marks;
		if (_WriteValues(fd.Get(), name, isShipped, values, removed, written,
				marks)) {
			fUnsaved[type].swap(marks);
			return true;
		}

		int error = errno;
		if (made)
			unlinkat(superFD.Get(), type.c_str() + slash + 1, 0);
		else {
			for (NameSet::iterator it = written.begin(); it != written.end();
					it++)
				fs_remove_attr(fd.Get(), it->c_str());
		}
		errno = error;
		return false;
	}

	bool _WriteValues(int fd, const Attribute& name, bool isShipped,
		const AttributeMap& values, const NameSet& removed, NameSet& written,
		NameSet& marks)
	{
		Attribute mark;
		mark.type = B_BOOL_TYPE;
		mark.data.assign(1, '\1');

		// The name before the values: a file with only that says nothing about
		// the type.
		bool hasName = has_attribute(fd, kTypeAttribute);
		if (!hasName) {
			if (isShipped && !_WriteOne(fd, kChangesAttribute, mark, written))
				return false;
			if (!_WriteMarked(fd, kTypeAttribute, kTypeAttribute, name, written,
					marks))
				return false;
		} else if (has_attribute(fd, unsaved_mark(kTypeAttribute))) {
			// Cleaner left it for the values of the person: it is not taken
			// back when something else fails.
			if (!write_attribute(fd, kTypeAttribute, name))
				return false;
			marks.insert(unsaved_mark(kTypeAttribute));
		}

		// What is there already is newer: the last try was cut short, and
		// programs wrote here since.
		for (AttributeMap::const_iterator value = values.begin();
				value != values.end(); value++) {
			if (has_attribute(fd, value->first)
				|| has_attribute(fd, removed_marker(value->first)))
				continue;
			if (!_WriteMarked(fd, value->first, value->first, value->second,
					written, marks))
				return false;
		}
		for (NameSet::const_iterator gone = removed.begin();
				gone != removed.end(); gone++) {
			std::string marker = removed_marker(*gone);
			if (!has_attribute(fd, *gone) && !has_attribute(fd, marker)
				&& !_WriteMarked(fd, *gone, marker, mark, written, marks))
				return false;
		}
		return true;
	}

	// The mark goes first: BFS logs both in this order.
	bool _WriteMarked(int fd, const std::string& value, const std::string& name,
		const Attribute& attribute, NameSet& written, NameSet& marks)
	{
		Attribute mark;
		mark.type = B_BOOL_TYPE;
		mark.data.assign(1, '\1');
		std::string unsaved = unsaved_mark(value);
		if (!_WriteOne(fd, unsaved, mark, written))
			return false;
		marks.insert(unsaved);
		return _WriteOne(fd, name, attribute, written);
	}

	bool _WriteOne(int fd, const std::string& name, const Attribute& attribute,
		NameSet& written)
	{
		if (!write_attribute(fd, name, attribute))
			return false;
		written.insert(name);
		return true;
	}

	const SystemTypes&				fSystem;
	const BaseMap&					fBase;
	bool							fTrustTimes;
	const NameSet&					fBlocked;
	int								fDatabase;
	uid_t							fUser;
	gid_t							fGroup;
	NameSet							fLeft;
	std::map<std::string, NameSet>	fUnsaved;
};


// The types that have a mark on the new folder.
bool
read_todo(int changes, NameSet& todo)
{
	Directory dir(fs_fopen_attr_dir(changes));
	if (dir.Get() == NULL)
		return false;
	errno = 0;
	while (struct dirent* entry = fs_read_attr_dir(dir.Get())) {
		if (strncmp(entry->d_name, kTodoPrefix, strlen(kTodoPrefix)) == 0)
			todo.insert(entry->d_name + strlen(kTodoPrefix));
		errno = 0;
	}
	return errno == 0;
}


bool
mark_folder(int changes, const std::string& name)
{
	Attribute mark;
	mark.type = B_BOOL_TYPE;
	mark.data.assign(1, '\1');
	if (write_attribute(changes, name, mark))
		return true;
	syslog(LOG_ERR, "Login: cannot mark %s: %s", kNewDatabase, strerror(errno));
	return false;
}


// Makes the marks on the new folder those of \a left. The new ones first.
bool
update_todo(int changes, const NameSet& marked, const NameSet& left,
	const Converter* converter = NULL)
{
	for (NameSet::const_iterator it = left.begin(); it != left.end(); it++) {
		if (marked.find(*it) == marked.end()
			&& !mark_folder(changes, kTodoPrefix + *it))
			return false;
	}
	// The values and the new marks are on the disk before the old marks go.
	sync();
	if (converter != NULL)
		converter->RemoveUnsavedMarks();
	for (NameSet::const_iterator it = marked.begin(); it != marked.end();
			it++) {
		if (left.find(*it) == left.end())
			fs_remove_attr(changes, (kTodoPrefix + *it).c_str());
	}
	return true;
}


// What the system had before, by type. An error when that cannot be known now.
status_t
read_base(const char* home, int old, uid_t uid, const TypeMap& system,
	bool trustTimes, BaseMap& base, SkipLog& log)
{
	BMallocIO file;
	status_t status = r5_admin_read_home_file(home, kBasePath, file,
		kMaxBaseSize);
	if (status == B_ENTRY_NOT_FOUND) {
		BaseMaker maker(system, trustTimes);
		if (!visit_types(old, uid, NULL, maker, log) || maker.IsUseless()) {
			// With half a base old values would count as changes.
			syslog(LOG_ERR, "Login: the file types of an account cannot be "
				"read; tried again at the next sign-in");
			return B_ERROR;
		}
		maker.GetBase(base);
		return B_OK;
	}
	if (status != B_OK && status != B_BAD_DATA && status != B_NOT_ALLOWED) {
		syslog(LOG_ERR, "Login: cannot read %s: %s", kBasePath,
			strerror(status));
		return status;
	}
	// A base that is damaged says nothing: what differs is kept.
	if (status != B_OK || !parse_base((const char*)file.Buffer(),
			file.BufferLength(), base)) {
		syslog(LOG_ERR, "Login: %s is damaged", kBasePath);
		base.clear();
	}
	return B_OK;
}


}	// unnamed namespace


status_t
convert_user_mime_db(const char* home, uid_t uid, gid_t gid)
{
	if (home == NULL)
		return B_BAD_VALUE;

	try {
		FileDescriptor changes(r5_admin_open_nofollow(home, kNewDatabase,
			O_RDONLY | O_DIRECTORY, 0700));
		if (!changes.IsSet()
			|| !take_folder(changes.Get(), uid, gid, 0700)) {
			status_t status = errno;
			syslog(LOG_ERR, "Login: cannot use %s: %s", kNewDatabase,
				strerror(status));
			return status;
		}
		bool isMarked = has_attribute(changes.Get(), kConvertedAttribute);
		NameSet todo;
		if (!read_todo(changes.Get(), todo))
			return B_ERROR;
		if (isMarked && todo.empty())
			return B_OK;

		FileDescriptor old(r5_admin_open_nofollow(home, kOldDatabase,
			O_RDONLY | O_DIRECTORY));
		if (!old.IsSet()) {
			status_t status = errno;
			if (status == B_ENTRY_NOT_FOUND) {
				// A new account, or an old folder that the person removed.
				return update_todo(changes.Get(), todo, NameSet())
					&& (isMarked
						|| mark_folder(changes.Get(), kConvertedAttribute))
					? B_OK : B_ERROR;
			}
			syslog(LOG_ERR, "Login: cannot open %s, the account's file types "
				"are not taken over: %s", kOldDatabase, strerror(status));
			return status;
		}

		SkipLog log;
		SystemTypes system;
		if (!read_system_types(home, uid, system, log)) {
			syslog(LOG_ERR, "Login: the system's file types cannot be read; "
				"an account's changes are taken over at the next sign-in");
			return B_ERROR;
		}
		BaseMap base;
		SkipLog baseLog;
		bool trustTimes = has_touched_type(old.Get(), uid);
		status_t status = read_base(home, old.Get(), uid, system.types,
			trustTimes, base, baseLog);
		if (status != B_OK)
			return status;

		Cleaner cleaner(changes.Get(), uid);
		if (isMarked) {
			SkipLog cleanLog;
			if (!visit_types(changes.Get(), uid, &todo, cleaner, cleanLog))
				return B_ERROR;
		} else {
			// Which types there are to do goes on the disk before the first of
			// them goes over.
			Converter finder(system, base, trustTimes, cleaner.FailedTypes(), -1,
				uid, gid);
			if (!visit_types(old.Get(), uid, NULL, finder, log)
				|| !update_todo(changes.Get(), todo, finder.Left())
				|| !mark_folder(changes.Get(), kConvertedAttribute))
				return B_ERROR;
			sync();
			todo = finder.Left();
			if (todo.empty())
				return B_OK;
		}

		Converter converter(system, base, trustTimes, cleaner.FailedTypes(),
			changes.Get(), uid, gid);
		if (!visit_types(old.Get(), uid, &todo, converter, log)
			|| !update_todo(changes.Get(), todo, converter.Left(), &converter))
			return B_ERROR;
		if (!converter.Left().empty()) {
			syslog(LOG_ERR, "Login: %" B_PRIuSIZE " changed file types of an "
				"account were not taken over; tried again at the next sign-in",
				converter.Left().size());
			return B_ERROR;
		}
		return B_OK;
	} catch (std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}
