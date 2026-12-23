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
 * made when it first signed in. A base is made for it here: an application's
 * own type, and a type of that copy that nothing wrote to later, count as not
 * changed by the person; everything else counts as changed.
 */


#include "MimeDatabaseConversion.h"

#include <DataIO.h>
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
// On the new folder, once everything is in it.
const char* const kConvertedAttribute = "R5:converted";
const char* const kBasePath = "config/settings/system/mime_db_base";
const char* const kBaseHeader = "R5 mime_db base 1";
const char* const kTypeAttribute = "META:TYPE";
const char* const kPreferredAppAttribute = "META:PREF_APP";
const char* const kMiniIconAttribute = "META:M:STD_ICON";
const char* const kLargeIconAttribute = "META:L:STD_ICON";
// What the Storage Kit reads has the first; the second in its place says that
// the account removed the value (DatabaseLocation.cpp).
const char* const kAttributePrefix = "META:";
const char* const kRemovedPrefix = "GONE:";

const off_t kMaxAttributeSize = 1024 * 1024;
const size_t kMaxBaseSize = 8 * 1024 * 1024;
// The first-sign-in copy wrote a type and its attributes in one go, and the
// types right after each other; a slow disk may have paused in between.
const time_t kCopySeconds = 2;
const time_t kCopyPause = 30;

// Stands for an attribute of the account that is too large to compare.
const char* const kTooLarge = "too large";

// The person controls what is in the home, and Login holds it in memory: what
// one sign-in reads has a limit. The system's database is about 1 % of it.
const size_t kMaxTotalSize = 64 * 1024 * 1024;
const int32 kMaxEntries = 100000;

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
const char* const kIconAttribute = "META:ICON";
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


struct TooMuchData {
};


class Budget {
public:
	Budget() : fSize(0), fEntries(0) {}

	// throws TooMuchData
	void Take(size_t size)
	{
		fSize += size;
		if (++fEntries > kMaxEntries || fSize > kMaxTotalSize)
			throw TooMuchData();
	}

private:
	size_t	fSize;
	int32	fEntries;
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


// False when an attribute could not be read, so that a type is never judged
// by half of its attributes. One that is too large counts as such only in the
// system; in the account ("own") it is a value nothing equals, and stays.
bool
read_attributes(int fd, AttributeMap& attributes, bool own, Budget& budget)
{
	// fs_close_attr_dir() is closedir()
	Directory dir(fs_fopen_attr_dir(fd));
	if (dir.Get() == NULL)
		return false;

	bool complete = true;
	errno = 0;
	while (struct dirent* entry = fs_read_attr_dir(dir.Get())) {
		budget.Take(strlen(entry->d_name));
		attr_info info;
		if (fs_stat_attr(fd, entry->d_name, &info) != 0 || info.size < 0
			|| (info.size > kMaxAttributeSize && !own)) {
			complete = false;
			errno = 0;
			continue;
		}
		Attribute attribute;
		attribute.type = info.type;
		if (info.size > kMaxAttributeSize) {
			attribute.data = kTooLarge;
			attributes[entry->d_name] = attribute;
			errno = 0;
			continue;
		}
		budget.Take((size_t)info.size);
		attribute.data.resize((size_t)info.size);
		if (info.size > 0
			&& fs_read_attr(fd, entry->d_name, info.type, 0,
				&attribute.data[0], (size_t)info.size) != info.size) {
			complete = false;
			errno = 0;
			continue;
		}
		attributes[entry->d_name] = attribute;
		errno = 0;
	}
	return complete && errno == 0;
}


int
open_entry(int directory, const char* name, int flags)
{
	return openat(directory, name,
		flags | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
}


// After a failed open_entry(): there is no such entry, or it is a link or
// another kind of file. The Storage Kit does not use it either.
bool
is_no_entry(int error)
{
	return error == ENOENT || error == ELOOP || error == ENOTDIR;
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
		budget.Take(strlen(entry->d_name));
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


// Adds the types of one database that an earlier one does not have, as the
// Storage Kit looks them up. False when a type could not be read.
bool
read_database(int directory, bool inHome, uid_t uid, TypeMap& types,
	Budget& budget)
{
	NameSet supertypes;
	bool complete = names_in(directory, supertypes, budget);
	for (NameSet::iterator super = supertypes.begin();
			super != supertypes.end(); super++) {
		FileDescriptor superFD(open_entry(directory, super->c_str(),
			O_RDONLY | O_DIRECTORY));
		struct stat st;
		if (!superFD.IsSet() || fstat(superFD.Get(), &st) != 0) {
			if (!is_no_entry(errno))
				complete = false;
			continue;
		}
		if (is_accepted(st, inHome, uid) && types.find(*super) == types.end()
			&& !read_attributes(superFD.Get(), types[*super], false, budget))
			complete = false;

		NameSet subtypes;
		if (!names_in(superFD.Get(), subtypes, budget))
			complete = false;
		for (NameSet::iterator sub = subtypes.begin(); sub != subtypes.end();
				sub++) {
			std::string type = *super + "/" + *sub;
			if (types.find(type) != types.end())
				continue;
			FileDescriptor fd(open_entry(superFD.Get(), sub->c_str(),
				O_RDONLY));
			if (!fd.IsSet() || fstat(fd.Get(), &st) != 0) {
				if (!is_no_entry(errno))
					complete = false;
				continue;
			}
			if (!S_ISREG(st.st_mode) || !is_accepted(st, inHome, uid))
				continue;
			if (!read_attributes(fd.Get(), types[type], false, budget))
				complete = false;
		}
	}
	return complete;
}


// The databases below the account's own, in the Storage Kit's order
// (kBaseDirectoryConstants in distro/user-paths/storage/mime/
// database_support.cpp).
bool
read_system_types(const char* home, uid_t uid, TypeMap& types)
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

	bool complete = true;
	Budget budget;
	for (size_t i = 0; i < B_COUNT_OF(kDatabases); i++) {
		FileDescriptor directory(kDatabases[i].inHome
			? r5_admin_open_nofollow(home, kDatabases[i].path,
				O_RDONLY | O_DIRECTORY)
			: open(kDatabases[i].path, O_RDONLY | O_DIRECTORY | O_CLOEXEC));
		if (!directory.IsSet()) {
			// Without the system's own database nothing can be compared.
			if (i == B_COUNT_OF(kDatabases) - 1 || !is_no_entry(errno))
				return false;
			continue;
		}
		if (!read_database(directory.Get(), kDatabases[i].inHome, uid, types,
				budget))
			complete = false;
	}
	return complete;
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


/*!	What the account keeps of one type: \a values, and the names of the values
	that were \a removed. \a system is NULL when the system does not have the
	type, \a base when it is not known what the system had before. Values are
	compared by their bytes: Login does not unflatten what a person wrote.
*/
void
find_changes(const std::string& type, const AttributeMap& user,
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
		&& (user.find(kIconAttribute) != user.end()
			|| (system != NULL
				&& system->find(kIconAttribute) != system->end()));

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

	if (system == NULL || base == NULL)
		return;
	for (AttributeMap::const_iterator now = system->begin();
			now != system->end(); now++) {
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


// What is done with each type of the account's database.
class TypeVisitor {
public:
	virtual ~TypeVisitor() {}

	virtual void Visit(const struct stat& st, const std::string& type,
		const AttributeMap& user) = 0;
	// The type, or with a supertype everything in it, could not be read.
	virtual void Failed(const std::string& type) = 0;
};


void
visit_types(int database, uid_t uid, TypeVisitor& visitor)
{
	Budget budget;
	NameSet supertypes;
	if (!names_in(database, supertypes, budget))
		visitor.Failed("");
	for (NameSet::iterator super = supertypes.begin();
			super != supertypes.end(); super++) {
		FileDescriptor superFD(open_entry(database, super->c_str(),
			O_RDONLY | O_DIRECTORY));
		struct stat st;
		if (!superFD.IsSet() || fstat(superFD.Get(), &st) != 0) {
			if (!is_no_entry(errno))
				visitor.Failed(*super);
			continue;
		}
		if (st.st_uid != uid)
			continue;
		AttributeMap superAttributes;
		NameSet subtypes;
		if (!read_attributes(superFD.Get(), superAttributes, true, budget)
			|| !names_in(superFD.Get(), subtypes, budget)) {
			visitor.Failed(*super);
			continue;
		}
		visitor.Visit(st, *super, superAttributes);

		for (NameSet::iterator sub = subtypes.begin(); sub != subtypes.end();
				sub++) {
			std::string type = *super + "/" + *sub;
			FileDescriptor fd(open_entry(superFD.Get(), sub->c_str(),
				O_RDONLY));
			if (!fd.IsSet() || fstat(fd.Get(), &st) != 0) {
				if (!is_no_entry(errno))
					visitor.Failed(type);
				continue;
			}
			// A hard link could be a file of the system.
			if (!S_ISREG(st.st_mode) || st.st_uid != uid || st.st_nlink != 1)
				continue;
			AttributeMap attributes;
			if (!read_attributes(fd.Get(), attributes, true, budget)) {
				visitor.Failed(type);
				continue;
			}
			visitor.Visit(st, type, attributes);
		}
	}
}


// Makes the base of an account that has none.
class BaseMaker : public TypeVisitor {
public:
	BaseMaker(const TypeMap& system)
		:
		fSystem(system),
		fHasFailed(false)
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
		entry.untouched = st.st_ctime - st.st_crtime <= kCopySeconds;
		entry.always = is_folder_type(type)
			|| is_application_type(type, now->second);
		// An attribute only the account has stays.
		for (AttributeMap::const_iterator own = user.begin();
				own != user.end(); own++) {
			if (now->second.find(own->first) != now->second.end()
				&& own->second.data != kTooLarge)
				entry.hashes[own->first] = hash_of(own->second);
		}
		if (S_ISREG(st.st_mode))
			fTimes.push_back(st.st_crtime);
	}

	virtual void Failed(const std::string& type)
	{
		fHasFailed = true;
	}

	bool HasFailed() const
	{
		return fHasFailed;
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
		bool haveCopy = longest >= fSystem.size() / 2;

		std::map<std::string, Entry>::const_iterator it = fEntries.begin();
		for (; it != fEntries.end(); it++) {
			const Entry& entry = it->second;
			if (entry.always || (haveCopy && entry.untouched
					&& entry.created >= copyStart && entry.created <= copyEnd))
				base[it->first] = entry.hashes;
		}
	}

private:
	struct Entry {
		time_t	created;
		bool	untouched;
		bool	always;
		HashMap	hashes;
	};

	const TypeMap&					fSystem;
	std::map<std::string, Entry>	fEntries;
	std::vector<time_t>				fTimes;
	bool							fHasFailed;
};


// Writes what the person changed into the new folder.
class Converter : public TypeVisitor {
public:
	Converter(const TypeMap& system, const BaseMap& base, int database,
		uid_t uid, gid_t gid)
		:
		fSystem(system),
		fBase(base),
		fDatabase(database),
		fUser(uid),
		fGroup(gid),
		fHasFailed(false)
	{
	}

	virtual void Visit(const struct stat& st, const std::string& type,
		const AttributeMap& user)
	{
		TypeMap::const_iterator now = fSystem.find(type);
		const AttributeMap* system = now != fSystem.end() ? &now->second : NULL;
		BaseMap::const_iterator before = fBase.find(type);
		const HashMap* base = before != fBase.end() ? &before->second : NULL;

		AttributeMap values;
		NameSet removed;
		find_changes(type, user, system, base, values, removed);
		// A type of the person's own can have nothing but its name.
		bool isOwnType = system == NULL && base == NULL
			&& user.find(kTypeAttribute) != user.end();
		if (values.empty() && removed.empty() && !isOwnType)
			return;

		Attribute name = user.find(kTypeAttribute)->second;
		if (system != NULL && system->find(kTypeAttribute) != system->end())
			name = system->find(kTypeAttribute)->second;
		if (!_Write(type, name, values, removed)) {
			syslog(LOG_ERR, "Login: cannot write the file type %s: %s",
				type.c_str(), strerror(errno));
			fHasFailed = true;
		}
	}

	virtual void Failed(const std::string& type)
	{
		syslog(LOG_ERR, "Login: cannot read the file type %s", type.c_str());
		fHasFailed = true;
	}

	bool HasFailed() const
	{
		return fHasFailed;
	}

private:
	// Opens the file of a type, or the directory of a supertype, in the new
	// folder and makes it when it is not there.
	int _Open(const std::string& type)
	{
		size_t slash = type.find('/');
		std::string super = type.substr(0, slash);
		if (mkdirat(fDatabase, super.c_str(), 0700) != 0 && errno != EEXIST)
			return -1;
		FileDescriptor superFD(open_entry(fDatabase, super.c_str(),
			O_RDONLY | O_DIRECTORY));
		if (!superFD.IsSet() || !_Own(superFD.Get()))
			return -1;
		if (slash == std::string::npos)
			return open_entry(superFD.Get(), ".", O_RDONLY | O_DIRECTORY);

		int fd = openat(superFD.Get(), type.c_str() + slash + 1,
			O_RDWR | O_CREAT | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0600);
		if (fd < 0)
			return -1;
		struct stat st;
		if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || !_Own(fd)) {
			int error = errno;
			close(fd);
			errno = error;
			return -1;
		}
		return fd;
	}

	// Only what is the person's already or was just made by Login. A file with
	// a second name could be one of the system.
	bool _Own(int fd)
	{
		struct stat st;
		if (fstat(fd, &st) != 0)
			return false;
		status_t status = st.st_uid == fUser || st.st_uid == 0
			? r5_admin_set_owner(fd, fUser, fGroup, (mode_t)-1)
			: B_NOT_ALLOWED;
		if (status != B_OK)
			errno = status;
		return status == B_OK;
	}

	bool _Write(const std::string& type, const Attribute& name,
		const AttributeMap& values, const NameSet& removed)
	{
		FileDescriptor fd(_Open(type));
		if (!fd.IsSet())
			return false;
		// The name first: a file with only that says nothing about the type.
		if (!has_attribute(fd.Get(), kTypeAttribute)
			&& !write_attribute(fd.Get(), kTypeAttribute, name))
			return false;

		// What is there already is newer: the last try was cut short, and
		// programs wrote here since.
		for (AttributeMap::const_iterator value = values.begin();
				value != values.end(); value++) {
			if (has_attribute(fd.Get(), value->first)
				|| has_attribute(fd.Get(), removed_marker(value->first)))
				continue;
			if (value->second.data == kTooLarge) {
				syslog(LOG_ERR, "Login: %s of the file type %s is too large; "
					"not taken over", value->first.c_str(), type.c_str());
				continue;
			}
			if (!write_attribute(fd.Get(), value->first, value->second))
				return false;
		}
		Attribute marker;
		marker.type = B_BOOL_TYPE;
		marker.data.assign(1, '\1');
		for (NameSet::const_iterator gone = removed.begin();
				gone != removed.end(); gone++) {
			if (!has_attribute(fd.Get(), *gone)
				&& !write_attribute(fd.Get(), removed_marker(*gone), marker))
				return false;
		}
		return true;
	}

	const TypeMap&	fSystem;
	const BaseMap&	fBase;
	int				fDatabase;
	uid_t			fUser;
	gid_t			fGroup;
	bool			fHasFailed;
};


}	// unnamed namespace


status_t
convert_user_mime_db(const char* home, uid_t uid, gid_t gid)
{
	if (home == NULL)
		return B_BAD_VALUE;

	try {
		FileDescriptor changes(r5_admin_open_nofollow(home, kNewDatabase,
			O_RDONLY | O_DIRECTORY, 0700));
		if (!changes.IsSet()) {
			status_t status = errno;
			syslog(LOG_ERR, "Login: cannot open %s: %s", kNewDatabase,
				strerror(status));
			return status;
		}
		status_t status = r5_admin_set_owner(changes.Get(), uid, gid, 0700);
		if (status != B_OK)
			return status;
		if (has_attribute(changes.Get(), kConvertedAttribute))
			return B_OK;

		FileDescriptor old(r5_admin_open_nofollow(home, kOldDatabase,
			O_RDONLY | O_DIRECTORY));
		if (!old.IsSet() && !is_no_entry(errno))
			return errno;
		// Without an old folder it is a new account.
		if (old.IsSet()) {
			TypeMap system;
			if (!read_system_types(home, uid, system)) {
				syslog(LOG_ERR, "Login: the system's file types cannot be read; "
					"an account's changes are taken over at the next sign-in");
				return B_ERROR;
			}

			BMallocIO oldBase;
			BaseMap base;
			status = r5_admin_read_home_file(home, kBasePath, oldBase,
				kMaxBaseSize);
			if (status == B_ENTRY_NOT_FOUND) {
				BaseMaker maker(system);
				visit_types(old.Get(), uid, maker);
				if (maker.HasFailed()) {
					// With half a base old values would count as changes.
					syslog(LOG_ERR, "Login: not all file types of an account "
						"can be read; tried again at the next sign-in");
					return B_ERROR;
				}
				maker.GetBase(base);
			} else if (status == B_OK || status == B_BAD_DATA
				|| status == B_NOT_ALLOWED) {
				// A base that is damaged says nothing: what differs is kept.
				if (status != B_OK || !parse_base((const char*)oldBase.Buffer(),
						oldBase.BufferLength(), base)) {
					syslog(LOG_ERR, "Login: %s is damaged", kBasePath);
					base.clear();
				}
			} else {
				syslog(LOG_ERR, "Login: cannot read %s: %s", kBasePath,
					strerror(status));
				return status;
			}

			Converter converter(system, base, changes.Get(), uid, gid);
			visit_types(old.Get(), uid, converter);
			if (converter.HasFailed()) {
				syslog(LOG_ERR, "Login: not all changed file types of an "
					"account were taken over; tried again at the next sign-in");
				return B_ERROR;
			}
			// The values are on the disk before the mark that says so.
			sync();
		}

		Attribute converted;
		converted.type = B_BOOL_TYPE;
		converted.data.assign(1, '\1');
		if (!write_attribute(changes.Get(), kConvertedAttribute, converted)) {
			syslog(LOG_ERR, "Login: cannot mark %s", kNewDatabase);
			return B_ERROR;
		}
		return B_OK;
	} catch (TooMuchData&) {
		syslog(LOG_ERR, "Login: the file types in %s are too large to compare; "
			"the account has the system's", home);
		return B_NO_MEMORY;
	} catch (std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}
