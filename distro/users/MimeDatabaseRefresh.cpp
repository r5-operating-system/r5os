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
 * the whole system database, made when the account first signed in. There an
 * application's own type, and a type that nothing wrote to after that copy,
 * get the system's values; the others are kept.
 */


#include "MimeDatabaseRefresh.h"

#include <DataIO.h>
#include <R5Admin.h>
#include <TypeConstants.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fs_attr.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <syslog.h>
#include <unistd.h>

#include <map>
#include <new>
#include <set>
#include <string>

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


const char* const kUserDatabase = "config/settings/mime_db";
const char* const kBasePath = "config/settings/system/mime_db_base";
const char* const kBaseHeader = "R5 mime_db base 1";
const char* const kPreferredAppAttribute = "META:PREF_APP";

const off_t kMaxAttributeSize = 1024 * 1024;
const size_t kMaxBaseSize = 8 * 1024 * 1024;
// The first-sign-in copy wrote a type and its attributes in one go.
const time_t kCopySeconds = 2;

// Before this file, every sign-in wrote these two from the system database.
const char* const kFolderTypes[] = {
	"application/x-vnd.be-directory",
	"application/x-vnd.haiku-virtual-directory"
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
// by half of its attributes.
bool
read_attributes(int fd, AttributeMap& attributes)
{
	DIR* dir = fs_fopen_attr_dir(fd);
	if (dir == NULL)
		return false;

	bool complete = true;
	while (struct dirent* entry = fs_read_attr_dir(dir)) {
		attr_info info;
		if (fs_stat_attr(fd, entry->d_name, &info) != 0 || info.size < 0
			|| info.size > kMaxAttributeSize) {
			complete = false;
			continue;
		}
		Attribute attribute;
		attribute.type = info.type;
		attribute.data.resize((size_t)info.size);
		if (info.size > 0
			&& fs_read_attr(fd, entry->d_name, info.type, 0,
				&attribute.data[0], (size_t)info.size) != info.size) {
			complete = false;
			continue;
		}
		attributes[entry->d_name] = attribute;
	}
	fs_close_attr_dir(dir);
	return complete;
}


int
open_entry(int directory, const char* name, int flags)
{
	return openat(directory, name,
		flags | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
}


std::set<std::string>
names_in(int directory)
{
	std::set<std::string> names;
	// fdopendir() takes the descriptor over
	int fd = open_entry(directory, ".", O_RDONLY | O_DIRECTORY);
	DIR* dir = fd >= 0 ? fdopendir(fd) : NULL;
	if (dir == NULL) {
		if (fd >= 0)
			close(fd);
		return names;
	}
	while (struct dirent* entry = readdir(dir)) {
		if (strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0)
			names.insert(entry->d_name);
	}
	closedir(dir);
	return names;
}


// Adds the types of one database that an earlier one does not have, as the
// Storage Kit looks them up. False when a type could not be read.
bool
read_database(int directory, TypeMap& types)
{
	bool complete = true;
	std::set<std::string> supertypes = names_in(directory);
	std::set<std::string>::iterator super = supertypes.begin();
	for (; super != supertypes.end(); super++) {
		FileDescriptor superFD(open_entry(directory, super->c_str(),
			O_RDONLY | O_DIRECTORY));
		if (!superFD.IsSet())
			continue;
		if (types.find(*super) == types.end()
			&& !read_attributes(superFD.Get(), types[*super]))
			complete = false;

		std::set<std::string> subtypes = names_in(superFD.Get());
		std::set<std::string>::iterator sub = subtypes.begin();
		for (; sub != subtypes.end(); sub++) {
			std::string type = *super + "/" + *sub;
			if (types.find(type) != types.end())
				continue;
			FileDescriptor fd(open_entry(superFD.Get(), sub->c_str(),
				O_RDONLY));
			struct stat st;
			if (!fd.IsSet() || fstat(fd.Get(), &st) != 0
				|| !S_ISREG(st.st_mode))
				continue;
			if (!read_attributes(fd.Get(), types[type]))
				complete = false;
		}
	}
	return complete;
}


// The databases below the account's own, in the Storage Kit's order
// (kBaseDirectoryConstants in distro/user-paths/storage/mime/
// database_support.cpp).
bool
read_system_types(const char* home, TypeMap& types)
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
	for (size_t i = 0; i < B_COUNT_OF(kDatabases); i++) {
		FileDescriptor directory(kDatabases[i].inHome
			? r5_admin_open_nofollow(home, kDatabases[i].path,
				O_RDONLY | O_DIRECTORY)
			: open(kDatabases[i].path, O_RDONLY | O_DIRECTORY | O_CLOEXEC));
		if (!directory.IsSet()) {
			// Without the system's own database nothing can be compared.
			if (i == B_COUNT_OF(kDatabases) - 1)
				return false;
			continue;
		}
		if (!read_database(directory.Get(), types))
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
format_base(const TypeMap& types)
{
	std::string text(kBaseHeader);
	text += '\n';
	for (TypeMap::const_iterator type = types.begin(); type != types.end();
			type++) {
		text += type->first + '\n';
		for (AttributeMap::const_iterator attribute = type->second.begin();
				attribute != type->second.end(); attribute++) {
			text += '\t' + hash_of(attribute->second) + ' ' + attribute->first
				+ '\n';
		}
	}
	return text;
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


bool
write_attribute(int fd, const std::string& name, const Attribute& attribute)
{
	ssize_t size = (ssize_t)attribute.data.size();
	return fs_write_attr(fd, name.c_str(), attribute.type, 0,
		attribute.data.data(), attribute.data.size()) == size;
}


// Brings one type of the account up to date. "base" is NULL when it is not
// known what the system had before; "refresh" then says whether the account's
// values are the system's old ones. False when something could not be written.
bool
refresh_type(int fd, const AttributeMap& user, const AttributeMap& system,
	const HashMap* base, bool refresh)
{
	bool written = true;

	for (AttributeMap::const_iterator it = system.begin(); it != system.end();
			it++) {
		AttributeMap::const_iterator own = user.find(it->first);
		if (own != user.end() && own->second == it->second)
			continue;

		bool unchanged = refresh;
		if (base != NULL) {
			HashMap::const_iterator before = base->find(it->first);
			unchanged = own == user.end()
				? before == base->end()
				: before != base->end()
					&& before->second == hash_of(own->second);
		}
		if (unchanged && !write_attribute(fd, it->first, it->second))
			written = false;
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


// "directory" and "name" are only used to remove a type; NULL keeps it. A
// type that cannot be read is left alone.
bool
refresh_node(int fd, const struct stat& st, const std::string& type,
	const TypeMap& system, const BaseMap* base, int directory,
	const char* name)
{
	AttributeMap user;
	if (!read_attributes(fd, user))
		return true;

	const HashMap* before = NULL;
	if (base != NULL) {
		BaseMap::const_iterator found = base->find(type);
		if (found != base->end())
			before = &found->second;
	}

	TypeMap::const_iterator now = system.find(type);
	if (now == system.end()) {
		// The system had this type and dropped it, and the person did not
		// change it: an application that is gone.
		if (name != NULL && before != NULL && equals_base(user, *before))
			return unlinkat(directory, name, 0) == 0;
		return true;
	}

	// Without a base for this type. The time and the folder types only say
	// something about the copy that was made before this file.
	bool refresh = is_application_type(type, now->second)
		|| (base == NULL && (is_folder_type(type)
			|| st.st_ctime - st.st_crtime <= kCopySeconds));
	return refresh_type(fd, user, now->second, before, refresh);
}


bool
refresh_types(int database, uid_t uid, const TypeMap& system,
	const BaseMap* base)
{
	bool complete = true;
	std::set<std::string> supertypes = names_in(database);
	std::set<std::string>::iterator super = supertypes.begin();
	for (; super != supertypes.end(); super++) {
		FileDescriptor superFD(open_entry(database, super->c_str(),
			O_RDONLY | O_DIRECTORY));
		struct stat st;
		if (!superFD.IsSet() || fstat(superFD.Get(), &st) != 0
			|| st.st_uid != uid)
			continue;
		if (!refresh_node(superFD.Get(), st, *super, system, base, -1, NULL))
			complete = false;

		std::set<std::string> subtypes = names_in(superFD.Get());
		std::set<std::string>::iterator sub = subtypes.begin();
		for (; sub != subtypes.end(); sub++) {
			FileDescriptor fd(open_entry(superFD.Get(), sub->c_str(), O_RDWR));
			// A hard link could be a file of the system.
			if (!fd.IsSet() || fstat(fd.Get(), &st) != 0
				|| !S_ISREG(st.st_mode) || st.st_uid != uid
				|| st.st_nlink != 1)
				continue;
			if (!refresh_node(fd.Get(), st, *super + "/" + *sub, system, base,
					superFD.Get(), sub->c_str()))
				complete = false;
		}
	}
	return complete;
}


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
		if (!read_system_types(home, system)) {
			syslog(LOG_ERR, "Login: the system's file types cannot be read; "
				"the account's are left as they are");
			return B_ERROR;
		}

		BMallocIO oldBase;
		BaseMap base;
		status_t status = r5_admin_read_home_file(home, kBasePath, oldBase,
			kMaxBaseSize);
		bool haveBase = status == B_OK
			&& parse_base((const char*)oldBase.Buffer(),
				oldBase.BufferLength(), base);

		// With a type that could not be brought up to date the old base has
		// to stay, or the next sign-in takes its old values for the person's.
		if (!refresh_types(database.Get(), uid, system,
				haveBase ? &base : NULL)) {
			syslog(LOG_ERR, "Login: not all file types of an account could be "
				"brought up to date");
			return B_ERROR;
		}

		std::string text = format_base(system);
		if (haveBase && text.size() == oldBase.BufferLength()
			&& memcmp(text.data(), oldBase.Buffer(), text.size()) == 0)
			return B_OK;
		status = r5_admin_replace_home_file(home, kBasePath, text.data(),
			text.size(), 0600);
		if (status != B_OK) {
			syslog(LOG_ERR, "Login: cannot write %s: %s", kBasePath,
				strerror(status));
		}
		return status;
	} catch (std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}
