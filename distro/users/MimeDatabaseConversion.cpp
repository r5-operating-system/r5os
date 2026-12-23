/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Brings an account's file type database up to date with the system's.
 *
 * What the person changed is found by comparing three states of every
 * attribute of a type: the system's at the previous sign-in (the base, kept
 * as hashes in kBasePath), the system's now, and the account's. An attribute
 * that still equals the base was not changed by the person and gets the
 * system's value; any other is kept.
 *
 * An account from before this file has no base. Its database was a copy of
 * the whole system database, made when the account first signed in. A base is
 * made for it once: an application's own type, and a type of that copy that
 * nothing wrote to later, count as not changed by the person; everything else
 * counts as changed. That base is on the disk before the first type is
 * written, so a sign-in that is cut short goes on where it was.
 */


#include "MimeDatabaseRefresh.h"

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


const char* const kUserDatabase = "config/settings/mime_db";
const char* const kBasePath = "config/settings/system/mime_db_base";
const char* const kBaseHeader = "R5 mime_db base 1";
const char* const kPreferredAppAttribute = "META:PREF_APP";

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

// Before this file, every sign-in wrote these two from the system database:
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


std::string
format_base(const BaseMap& base)
{
	std::string text(kBaseHeader);
	text += '\n';
	for (BaseMap::const_iterator type = base.begin(); type != base.end();
			type++) {
		text += type->first + '\n';
		for (HashMap::const_iterator attribute = type->second.begin();
				attribute != type->second.end(); attribute++) {
			if (is_plain_name(attribute->first.c_str()))
				text += '\t' + attribute->second + ' ' + attribute->first + '\n';
		}
	}
	return text;
}


status_t
write_base(const char* home, const BaseMap& base)
{
	std::string text = format_base(base);
	status_t status = r5_admin_replace_home_file(home, kBasePath, text.data(),
		text.size(), 0600);
	if (status != B_OK) {
		syslog(LOG_ERR, "Login: cannot write %s: %s", kBasePath,
			strerror(status));
	}
	return status;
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
write_attribute(int fd, const std::string& name, const Attribute& attribute)
{
	ssize_t size = (ssize_t)attribute.data.size();
	return fs_write_attr(fd, name.c_str(), attribute.type, 0,
		attribute.data.data(), attribute.data.size()) == size;
}


// Brings one type of the account up to date. "base" is NULL when it is not
// known what the system had before: then every value that differs is kept.
// False when something could not be written.
bool
refresh_type(int fd, const std::string& type, const AttributeMap& user,
	const AttributeMap& system, const HashMap* base)
{
	bool written = true;

	for (AttributeMap::const_iterator it = system.begin(); it != system.end();
			it++) {
		AttributeMap::const_iterator own = user.find(it->first);
		if (own != user.end() && own->second == it->second)
			continue;

		// A write empties an attribute first: an empty one is what a full
		// disk or a power cut left behind, not a choice.
		bool unchanged = own != user.end() && (own->second.data.empty()
			|| is_tracker_icon(type, it->first, own->second));
		if (!unchanged && base != NULL) {
			HashMap::const_iterator before = base->find(it->first);
			unchanged = own == user.end()
				? before == base->end()
				: before != base->end()
					&& before->second == hash_of(own->second);
		}
		if (!unchanged || write_attribute(fd, it->first, it->second))
			continue;

		written = false;
		if (own == user.end())
			fs_remove_attr(fd, it->first.c_str());
		else
			write_attribute(fd, own->first, own->second);
	}

	if (base == NULL)
		return written;

	// what the system no longer has
	for (AttributeMap::const_iterator own = user.begin(); own != user.end();
			own++) {
		if (system.find(own->first) != system.end())
			continue;
		HashMap::const_iterator before = base->find(own->first);
		if (before != base->end() && before->second == hash_of(own->second)
			&& fs_remove_attr(fd, own->first.c_str()) != 0)
			written = false;
	}
	return written;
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


// What is done with each type of the account's database.
class TypeVisitor {
public:
	virtual ~TypeVisitor() {}

	// "directory" and "name" are of the file; "name" is NULL for a
	// supertype, which is a directory.
	virtual void Visit(int fd, const struct stat& st, const std::string& type,
		const AttributeMap& user, int directory, const char* name) = 0;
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
		visitor.Visit(superFD.Get(), st, *super, superAttributes, -1, NULL);

		for (NameSet::iterator sub = subtypes.begin(); sub != subtypes.end();
				sub++) {
			std::string type = *super + "/" + *sub;
			FileDescriptor fd(open_entry(superFD.Get(), sub->c_str(), O_RDWR));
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
			visitor.Visit(fd.Get(), st, type, attributes, superFD.Get(),
				sub->c_str());
		}
	}
}


// Makes the base of an account from before this file.
class BaseMaker : public TypeVisitor {
public:
	BaseMaker(const TypeMap& system)
		:
		fSystem(system),
		fHasFailed(false)
	{
	}

	virtual void Visit(int fd, const struct stat& st, const std::string& type,
		const AttributeMap& user, int directory, const char* name)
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
		if (name != NULL)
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

	// Stays empty for an account that is not from before this file but lost
	// its base: nothing says what the person changed, and all of it stays.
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


class Refresher : public TypeVisitor {
public:
	Refresher(const TypeMap& system, const BaseMap& base)
		:
		fSystem(system),
		fBase(base)
	{
	}

	virtual void Visit(int fd, const struct stat& st, const std::string& type,
		const AttributeMap& user, int directory, const char* name)
	{
		BaseMap::const_iterator found = fBase.find(type);
		const HashMap* before = found != fBase.end() ? &found->second : NULL;

		TypeMap::const_iterator now = fSystem.find(type);
		if (now != fSystem.end()) {
			if (!refresh_type(fd, type, user, now->second, before))
				fNotWritten.insert(type);
			return;
		}
		// The system had this type and dropped it, and the person did not
		// change it: an application that is gone.
		if (name != NULL && before != NULL && equals_base(user, *before)
			&& unlinkat(directory, name, 0) != 0)
			fNotWritten.insert(type);
	}

	virtual void Failed(const std::string& type)
	{
		fFailed.insert(type);
	}

	bool HasFailed() const
	{
		return !fFailed.empty() || !fNotWritten.empty();
	}

	// What the system has now. A type that failed keeps its old entry, or the
	// next sign-in would take its old values for the person's.
	void GetNewBase(BaseMap& base) const
	{
		for (TypeMap::const_iterator type = fSystem.begin();
				type != fSystem.end(); type++) {
			if (_IsFailed(type->first))
				continue;
			HashMap& hashes = base[type->first];
			for (AttributeMap::const_iterator attribute = type->second.begin();
					attribute != type->second.end(); attribute++)
				hashes[attribute->first] = hash_of(attribute->second);
		}
		for (BaseMap::const_iterator type = fBase.begin(); type != fBase.end();
				type++) {
			if (_IsFailed(type->first))
				base[type->first] = type->second;
		}
	}

private:
	bool _IsFailed(const std::string& type) const
	{
		if (fNotWritten.find(type) != fNotWritten.end())
			return true;
		return fFailed.find("") != fFailed.end()
			|| fFailed.find(type) != fFailed.end()
			|| fFailed.find(type.substr(0, type.find('/'))) != fFailed.end();
	}

	const TypeMap&	fSystem;
	const BaseMap&	fBase;
	NameSet			fFailed;
		// also everything in a supertype, "" is the whole database
	NameSet			fNotWritten;
};


}	// unnamed namespace


status_t
refresh_user_mime_db(const char* home, uid_t uid, gid_t gid)
{
	if (home == NULL)
		return B_BAD_VALUE;

	try {
		FileDescriptor database(r5_admin_open_nofollow(home, kUserDatabase,
			O_RDONLY | O_DIRECTORY, 0700));
		if (!database.IsSet())
			return errno;
		r5_admin_set_owner(database.Get(), uid, gid, 0700);

		TypeMap system;
		if (!read_system_types(home, uid, system)) {
			syslog(LOG_ERR, "Login: the system's file types cannot be read; "
				"the account's are left as they are");
			return B_ERROR;
		}

		BMallocIO oldBase;
		BaseMap base;
		status_t status = r5_admin_read_home_file(home, kBasePath, oldBase,
			kMaxBaseSize);
		if (status == B_ENTRY_NOT_FOUND) {
			BaseMaker maker(system);
			visit_types(database.Get(), uid, maker);
			if (maker.HasFailed()) {
				// a base that misses a type would keep its old values for good
				syslog(LOG_ERR, "Login: not all file types of an account can be "
					"read; tried again at the next sign-in");
				return B_ERROR;
			}
			maker.GetBase(base);
			if (!base.empty()) {
				status = write_base(home, base);
				if (status != B_OK)
					return status;
			}
		} else if (status == B_OK || status == B_BAD_DATA
			|| status == B_NOT_ALLOWED) {
			// A base that is damaged says nothing: what differs is kept.
			if (status != B_OK || !parse_base((const char*)oldBase.Buffer(),
					oldBase.BufferLength(), base)) {
				syslog(LOG_ERR, "Login: %s is damaged; made again", kBasePath);
				base.clear();
			}
		} else {
			syslog(LOG_ERR, "Login: cannot read %s: %s", kBasePath,
				strerror(status));
			return status;
		}

		Refresher refresher(system, base);
		visit_types(database.Get(), uid, refresher);
		if (refresher.HasFailed()) {
			syslog(LOG_ERR, "Login: not all file types of an account could be "
				"brought up to date");
		}

		BaseMap newBase;
		refresher.GetNewBase(newBase);
		if (status == B_OK && newBase == base)
			return B_OK;
		return write_base(home, newBase);
	} catch (TooMuchData&) {
		syslog(LOG_ERR, "Login: the file types in %s are too large to compare; "
			"left as they are", home);
		return B_NO_MEMORY;
	} catch (std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}
