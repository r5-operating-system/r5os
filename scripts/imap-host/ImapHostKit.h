/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* Host stand-in for the Haiku kits, only what IMAPFolder.cpp uses, for
 * scripts/test-imap-deleted.cpp. The disk is in memory: nodes with entries,
 * attributes and data. It outlives an IMAPFolder, as a disk outlives
 * mail_daemon. A thread runs when it is resumed, so that every test goes the
 * same way every time.
 */
#pragma once

#include <arpa/inet.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>


typedef int8_t int8;
typedef uint8_t uint8;
typedef int16_t int16;
typedef uint16_t uint16;
typedef int32_t int32;
typedef uint32_t uint32;
typedef int64_t int64;
typedef uint64_t uint64;
typedef int32 status_t;
typedef int64 bigtime_t;
typedef int32 thread_id;
typedef uint32 type_code;

#define B_PRIu32	"u"
#define B_PRId32	"d"
#define _PACKED		__attribute__((packed))

static const status_t B_OK = 0;
static const status_t B_ERROR = -1;
static const status_t B_NO_MEMORY = 0x80000000;
static const status_t B_IO_ERROR = 0x80000001;
static const status_t B_BAD_VALUE = 0x80000005;
static const status_t B_TIMED_OUT = 0x80000009;
static const status_t B_NOT_ALLOWED = 0x8000000f;
static const status_t B_BAD_DATA = 0x80000010;
static const status_t B_FILE_EXISTS = 0x80006002;
static const status_t B_ENTRY_NOT_FOUND = 0x80006003;

enum {
	B_RAW_TYPE = 1,
	B_STRING_TYPE,
	B_INT32_TYPE,
	B_UINT32_TYPE,
	B_MESSAGE_TYPE
};

#define B_BENDIAN_TO_HOST_INT32(value)	ntohl(value)
#define B_HOST_TO_BENDIAN_INT32(value)	htonl(value)

#define B_READ_ONLY			0
#define B_READ_WRITE		2
#define B_CREATE_FILE		0x200
#define B_FAIL_IF_EXISTS	0x800
#define B_NORMAL_PRIORITY	10

#define B_MIME_TYPE_LENGTH		256
#define B_MAIL_TYPE				"text/x-email"
#define B_MAIL_ATTR_STATUS		"MAIL:status"
#define B_MAIL_ATTR_READ		"MAIL:read"
#define B_MAIL_ATTR_ACCOUNT_ID	"MAIL:account_id"

enum read_flags { B_UNREAD, B_SEEN, B_READ };

enum BMailFilterAction {
	B_NO_MAIL_ACTION = 0,
	B_MOVE_MAIL_ACTION,
	B_DELETE_MAIL_ACTION
};

enum directory_which { B_TRASH_DIRECTORY };


namespace __gnu_cxx {
	template<typename Key, typename Value>
	using hash_map = std::unordered_map<Key, Value>;
	template<typename Key>
	using hash_set = std::unordered_set<Key>;
}


// #pragma mark - locks and threads


struct mutex {
	bool	locked;
};


inline void
mutex_init(mutex* lock, const char*)
{
	lock->locked = false;
}


inline void
mutex_lock(mutex* lock)
{
	if (lock->locked) {
		printf("FAIL a lock is taken twice\n");
		abort();
	}
	lock->locked = true;
}


inline void
mutex_unlock(mutex* lock)
{
	if (!lock->locked) {
		printf("FAIL a lock is given back twice\n");
		abort();
	}
	lock->locked = false;
}


class MutexLocker {
public:
	MutexLocker(mutex& lock) : fLock(&lock), fLocked(true)
		{ mutex_lock(fLock); }
	~MutexLocker() { Unlock(); }

	void Unlock()
	{
		if (fLocked)
			mutex_unlock(fLock);
		fLocked = false;
	}

private:
	mutex*	fLock;
	bool	fLocked;
};


typedef status_t (*thread_func)(void*);
inline thread_func gHostThread;
inline void* gHostThreadData;


inline thread_id
spawn_thread(thread_func function, const char*, int32, void* data)
{
	gHostThread = function;
	gHostThreadData = data;
	return 1;
}


inline status_t
resume_thread(thread_id)
{
	return gHostThread(gHostThreadData);
}


inline status_t wait_for_thread(thread_id, status_t*) { return B_OK; }
inline status_t snooze(bigtime_t) { return B_OK; }


inline bigtime_t
system_time()
{
	static bigtime_t sTime = 0;
	return ++sTime;
}


inline int32
atomic_test_and_set(int32* value, int32 newValue, int32 testAgainst)
{
	int32 previous = *value;
	if (previous == testAgainst)
		*value = newValue;
	return previous;
}


// #pragma mark - BString


class BString {
public:
	BString() {}
	BString(const char* string) : fString(string != NULL ? string : "") {}

	const char* String() const { return fString.c_str(); }
	int32 Length() const { return fString.length(); }
	bool IsEmpty() const { return fString.empty(); }

	bool operator==(const BString& other) const
		{ return fString == other.fString; }
	bool operator!=(const BString& other) const
		{ return fString != other.fString; }
	bool operator==(const char* other) const { return fString == other; }
	bool operator!=(const char* other) const { return fString != other; }

	BString& operator<<(const char* string)
		{ fString += string; return *this; }
	BString& operator<<(uint32 value)
		{ fString += std::to_string(value); return *this; }
	BString& operator<<(int64 value)
		{ fString += std::to_string(value); return *this; }

private:
	std::string	fString;
};


// #pragma mark - the disk


struct HostNode {
	HostNode() : directory(false), mode(0600), parent(0), readError(B_OK) {}

	bool								directory;
	mode_t								mode;
	ino_t								parent;
	// What reading an attribute of it gives.
	status_t							readError;
	std::string							data;
	std::map<std::string, std::string>	attributes;
	std::map<std::string, ino_t>		entries;
};


struct HostDisk {
	HostDisk() : next(1)
	{
		root = Add(0, "", true);
		trash = Add(root, "trash", true);
	}

	ino_t Add(ino_t parent, const char* name, bool directory)
	{
		ino_t id = next++;
		nodes[id].directory = directory;
		nodes[id].parent = parent;
		if (parent != 0)
			nodes[parent].entries[name] = id;
		return id;
	}

	// 0 when there is none.
	ino_t Find(ino_t directory, const char* name)
	{
		if (name == NULL || nodes.find(directory) == nodes.end())
			return 0;
		std::map<std::string, ino_t>& entries = nodes[directory].entries;
		std::map<std::string, ino_t>::iterator found = entries.find(name);
		return found != entries.end() ? found->second : 0;
	}

	// As rename(): what has the new name already is gone. A test that names a
	// file that is not there is wrong.
	void Move(ino_t directory, const char* name, ino_t to,
		const char* newName)
	{
		ino_t id = Find(directory, name);
		if (id == 0 || name == NULL || newName == NULL) {
			printf("FAIL a file that is not there is moved\n");
			abort();
		}
		nodes[directory].entries.erase(name);
		nodes[to].entries[newName] = id;
		nodes[id].parent = to;
	}

	// An open file keeps its node.
	void Remove(ino_t directory, const char* name)
	{
		if (Find(directory, name) == 0 || name == NULL) {
			printf("FAIL a file that is not there is removed\n");
			abort();
		}
		nodes[directory].entries.erase(name);
	}

	ino_t						next;
	ino_t						root;
	ino_t						trash;
	std::map<ino_t, HostNode>	nodes;
};


inline HostDisk gDisk;
static const dev_t kHostDevice = 1;


struct entry_ref {
	entry_ref() : device(-1), directory(-1), name(NULL) {}
	entry_ref(dev_t _device, ino_t _directory, const char* _name)
		:
		device(_device),
		directory(_directory),
		name(_name != NULL ? strdup(_name) : NULL)
	{
	}
	entry_ref(const entry_ref& other)
		:
		device(other.device),
		directory(other.directory),
		name(other.name != NULL ? strdup(other.name) : NULL)
	{
	}
	~entry_ref() { free(name); }

	entry_ref& operator=(const entry_ref& other)
	{
		if (this == &other)
			return *this;
		free(name);
		device = other.device;
		directory = other.directory;
		name = other.name != NULL ? strdup(other.name) : NULL;
		return *this;
	}

	bool operator==(const entry_ref& other) const
	{
		return device == other.device && directory == other.directory
			&& (name == NULL || other.name == NULL
				? name == other.name : strcmp(name, other.name) == 0);
	}
	bool operator!=(const entry_ref& other) const
		{ return !(*this == other); }

	dev_t	device;
	ino_t	directory;
	char*	name;
};


struct node_ref {
	node_ref() : device(-1), node(-1) {}

	dev_t	device;
	ino_t	node;
};


struct attr_info {
	uint32	type;
	off_t	size;
};


inline status_t
get_ref_for_path(const char* path, entry_ref* ref)
{
	ino_t directory = gDisk.root;
	std::string rest(path);
	if (rest.empty() || rest[0] != '/')
		return B_BAD_VALUE;
	rest.erase(0, 1);
	size_t slash;
	while ((slash = rest.find('/')) != std::string::npos) {
		directory = gDisk.Find(directory, rest.substr(0, slash).c_str());
		if (directory == 0)
			return B_ENTRY_NOT_FOUND;
		rest.erase(0, slash + 1);
	}
	*ref = entry_ref(kHostDevice, directory, rest.c_str());
	return B_OK;
}


class BPath {
public:
	BPath() {}
	BPath(const entry_ref* ref) { SetTo(ref); }

	status_t SetTo(const entry_ref* ref)
	{
		fPath = std::string("/") + ref->name;
		ino_t directory = ref->directory;
		while (directory != gDisk.root) {
			ino_t parent = gDisk.nodes[directory].parent;
			std::map<std::string, ino_t>& entries
				= gDisk.nodes[parent].entries;
			std::map<std::string, ino_t>::iterator iterator = entries.begin();
			while (iterator != entries.end() && iterator->second != directory)
				iterator++;
			if (iterator == entries.end())
				return B_ENTRY_NOT_FOUND;
			fPath = "/" + iterator->first + fPath;
			directory = parent;
		}
		return B_OK;
	}
	status_t SetTo(const char* path) { fPath = path; return B_OK; }
	status_t Append(const char* leaf)
		{ fPath += std::string("/") + leaf; return B_OK; }
	status_t InitCheck() const { return fPath.empty() ? B_ERROR : B_OK; }
	const char* Path() const { return fPath.c_str(); }

private:
	std::string	fPath;
};


class BVolume {
public:
	BVolume(dev_t) {}
	status_t InitCheck() const { return B_OK; }
};


inline status_t
find_directory(directory_which, BPath* path, bool, BVolume*)
{
	return path->SetTo("/trash");
}


class BEntry;


class BNode {
public:
	BNode() : fNode(0) {}
	BNode(const entry_ref* ref) { SetTo(ref); }
	virtual ~BNode() {}

	status_t InitCheck() const
		{ return fNode != 0 ? B_OK : B_ENTRY_NOT_FOUND; }
	status_t SetTo(const entry_ref* ref)
	{
		fNode = gDisk.Find(ref->directory, ref->name);
		return InitCheck();
	}
	status_t SetTo(const BEntry* entry);
	void Unset() { fNode = 0; }
	bool IsFile() const { return fNode != 0 && !_Node().directory; }

	status_t GetNodeRef(node_ref* ref) const
	{
		if (fNode == 0)
			return B_ERROR;
		ref->device = kHostDevice;
		ref->node = fNode;
		return B_OK;
	}
	status_t GetStat(struct stat* stat) const;
	status_t GetPermissions(mode_t* mode) const
		{ *mode = _Node().mode; return B_OK; }
	status_t SetPermissions(mode_t mode)
		{ _Node().mode = mode; return B_OK; }

	ssize_t ReadAttr(const char* name, type_code, off_t, void* buffer,
		size_t size) const
	{
		std::string value;
		status_t status = _Attribute(name, value);
		if (status != B_OK)
			return status;
		size = std::min(size, value.length());
		memcpy(buffer, value.data(), size);
		return size;
	}
	ssize_t WriteAttr(const char* name, type_code, off_t, const void* buffer,
		size_t size)
	{
		if (fNode == 0)
			return B_ERROR;
		_Node().attributes[name] = std::string((const char*)buffer, size);
		return size;
	}
	status_t ReadAttrString(const char* name, BString* string) const
	{
		std::string value;
		status_t status = _Attribute(name, value);
		if (status == B_OK)
			*string = BString(value.c_str());
		return status;
	}
	status_t WriteAttrString(const char* name, const BString* string)
	{
		ssize_t written = WriteAttr(name, B_STRING_TYPE, 0, string->String(),
			string->Length() + 1);
		return written < 0 ? written : B_OK;
	}
	status_t GetAttrInfo(const char* name, attr_info* info) const
	{
		std::string value;
		status_t status = _Attribute(name, value);
		info->type = 0;
		info->size = value.length();
		return status;
	}
	status_t RemoveAttr(const char* name)
	{
		return fNode != 0 && _Node().attributes.erase(name) > 0
			? B_OK : B_ENTRY_NOT_FOUND;
	}

protected:
	HostNode& _Node() const { return gDisk.nodes[fNode]; }

	status_t _Attribute(const char* name, std::string& value) const
	{
		if (fNode == 0)
			return B_ERROR;
		if (_Node().readError != B_OK)
			return _Node().readError;
		std::map<std::string, std::string>::const_iterator found
			= _Node().attributes.find(name);
		if (found == _Node().attributes.end())
			return B_ENTRY_NOT_FOUND;
		value = found->second;
		return B_OK;
	}

	ino_t	fNode;
};


inline status_t
host_stat(ino_t id, struct stat* stat)
{
	if (id == 0)
		return B_ENTRY_NOT_FOUND;
	memset(stat, 0, sizeof(*stat));
	stat->st_mode = gDisk.nodes[id].mode
		| (gDisk.nodes[id].directory ? S_IFDIR : S_IFREG);
	stat->st_uid = geteuid();
	stat->st_ino = id;
	return B_OK;
}


inline status_t
BNode::GetStat(struct stat* stat) const
{
	return host_stat(fNode, stat);
}


class BDataIO {
public:
	virtual ~BDataIO() {}
	virtual ssize_t Read(void*, size_t) { return B_NOT_ALLOWED; }
	virtual ssize_t Write(const void*, size_t) { return B_NOT_ALLOWED; }
};


class BMallocIO : public BDataIO {
public:
	virtual ssize_t Write(const void* buffer, size_t size)
		{ fData.append((const char*)buffer, size); return size; }
	const void* Buffer() const { return fData.data(); }
	size_t BufferLength() const { return fData.length(); }

private:
	std::string	fData;
};


class BFile : public BNode, public BDataIO {
public:
	BFile() : fPosition(0) {}
	BFile(const entry_ref* ref, uint32 mode) { SetTo(ref, mode); }

	using BNode::SetTo;
	status_t SetTo(const entry_ref* ref, uint32)
		{ fPosition = 0; return BNode::SetTo(ref); }
	status_t SetTo(const char* path, uint32)
	{
		fPosition = 0;
		entry_ref ref;
		status_t status = get_ref_for_path(path, &ref);
		if (status != B_OK)
			return status;
		if (gDisk.Find(ref.directory, ref.name) != 0)
			return B_FILE_EXISTS;
		fNode = gDisk.Add(ref.directory, ref.name, false);
		return B_OK;
	}

	virtual ssize_t Write(const void* buffer, size_t size)
	{
		std::string& data = _Node().data;
		if (data.length() < fPosition + size)
			data.resize(fPosition + size);
		memcpy(&data[fPosition], buffer, size);
		fPosition += size;
		return size;
	}
	ssize_t ReadAt(off_t position, void* buffer, size_t size)
	{
		if (fNode == 0)
			return B_ERROR;
		const std::string& data = _Node().data;
		if ((size_t)position >= data.length())
			return 0;
		size = std::min(size, data.length() - (size_t)position);
		memcpy(buffer, data.data() + position, size);
		return size;
	}
	status_t ReadAtExactly(off_t position, void* buffer, size_t size)
	{
		return ReadAt(position, buffer, size) == (ssize_t)size
			? B_OK : B_ERROR;
	}
	status_t GetSize(off_t* size) const
		{ *size = _Node().data.length(); return B_OK; }
	status_t SetSize(off_t size) { _Node().data.resize(size); return B_OK; }
	// Only to the end.
	off_t Seek(off_t, uint32) { return fPosition = _Node().data.length(); }

private:
	size_t	fPosition;
};


class BDirectory : public BNode {
public:
	BDirectory(const entry_ref* ref) : BNode(ref) {}
	BDirectory(const char* path)
	{
		entry_ref ref;
		if (get_ref_for_path(path, &ref) == B_OK)
			SetTo(&ref);
	}

	status_t GetNextEntry(BEntry* entry);
	ino_t ID() const { return fNode; }

private:
	std::string	fLast;
};


class BEntry {
public:
	BEntry() {}
	BEntry(const entry_ref* ref) : fRef(*ref) {}
	BEntry(const char* path) { get_ref_for_path(path, &fRef); }

	bool Exists() const { return _ID() != 0; }
	status_t GetRef(entry_ref* ref) const { *ref = fRef; return B_OK; }
	status_t GetStat(struct stat* stat) const
		{ return host_stat(_ID(), stat); }
	status_t Remove()
	{
		if (!Exists())
			return B_ENTRY_NOT_FOUND;
		gDisk.Remove(fRef.directory, fRef.name);
		return B_OK;
	}
	status_t MoveTo(BDirectory* directory)
	{
		if (!Exists())
			return B_ENTRY_NOT_FOUND;
		if (gDisk.Find(directory->ID(), fRef.name) != 0)
			return B_FILE_EXISTS;
		gDisk.Move(fRef.directory, fRef.name, directory->ID(), fRef.name);
		fRef.directory = directory->ID();
		return B_OK;
	}

private:
	ino_t _ID() const { return gDisk.Find(fRef.directory, fRef.name); }

	entry_ref	fRef;
};


inline status_t
BNode::SetTo(const BEntry* entry)
{
	entry_ref ref;
	entry->GetRef(&ref);
	return SetTo(&ref);
}


inline status_t
BDirectory::GetNextEntry(BEntry* entry)
{
	if (fNode == 0)
		return B_ERROR;
	std::map<std::string, ino_t>& entries = _Node().entries;
	std::map<std::string, ino_t>::iterator next = entries.upper_bound(fLast);
	if (next == entries.end())
		return B_ENTRY_NOT_FOUND;
	fLast = next->first;
	entry_ref ref(kHostDevice, fNode, fLast.c_str());
	*entry = BEntry(&ref);
	return B_OK;
}


class BNodeInfo {
public:
	BNodeInfo(BNode* node) : fNode(node) {}
	status_t GetType(char* type) const
	{
		BString string;
		status_t status = fNode->ReadAttrString("BEOS:TYPE", &string);
		snprintf(type, B_MIME_TYPE_LENGTH, "%s", string.String());
		return status;
	}

private:
	BNode*	fNode;
};


// #pragma mark - messages


class BMessage {
public:
	status_t AddString(const char* name, const char* value)
		{ fStrings[name].push_back(value); return B_OK; }
	status_t AddString(const char* name, const BString& value)
		{ return AddString(name, value.String()); }
	status_t AddInt32(const char* name, int32 value)
		{ fNumbers[name].push_back(value); return B_OK; }

	status_t FindInt32(const char* name, int32 index, int32* value) const
	{
		Numbers::const_iterator found = fNumbers.find(name);
		if (found == fNumbers.end() || index >= (int32)found->second.size())
			return B_ENTRY_NOT_FOUND;
		*value = found->second[index];
		return B_OK;
	}
	int32 GetInt32(const char* name, int32 defaultValue) const
	{
		int32 value;
		return FindInt32(name, 0, &value) == B_OK ? value : defaultValue;
	}
	status_t FindString(const char* name, int32 index,
		const char** value) const
	{
		Strings::const_iterator found = fStrings.find(name);
		if (found == fStrings.end() || index >= (int32)found->second.size())
			return B_ENTRY_NOT_FOUND;
		*value = found->second[index].c_str();
		return B_OK;
	}
	status_t FindString(const char* name, int32 index, BString* value) const
	{
		const char* string;
		status_t status = FindString(name, index, &string);
		if (status == B_OK)
			*value = BString(string);
		return status;
	}

	// The flat form is the number of a copy.
	status_t Flatten(BDataIO* stream) const
	{
		uint32 index = Kept().size();
		Kept().push_back(*this);
		return stream->Write(&index, sizeof(index)) == sizeof(index)
			? B_OK : B_ERROR;
	}
	status_t Unflatten(const char* buffer, size_t)
	{
		uint32 index;
		memcpy(&index, buffer, sizeof(index));
		BMessage message = Kept()[index];
		*this = message;
		return B_OK;
	}

	void WriteTo(BNode& node) const
	{
		Strings::const_iterator string = fStrings.begin();
		for (; string != fStrings.end(); string++) {
			BString value(string->second[0].c_str());
			node.WriteAttrString(string->first.c_str(), &value);
		}
		Numbers::const_iterator number = fNumbers.begin();
		for (; number != fNumbers.end(); number++) {
			node.WriteAttr(number->first.c_str(), B_INT32_TYPE, 0,
				&number->second[0], sizeof(int32));
		}
	}

	uint32	what = 0;

private:
	typedef std::map<std::string, std::vector<std::string> > Strings;
	typedef std::map<std::string, std::vector<int32> > Numbers;

	static std::vector<BMessage>& Kept()
	{
		static std::vector<BMessage> sKept;
		return sKept;
	}

	Strings	fStrings;
	Numbers	fNumbers;
};


inline BNode&
operator<<(BNode& node, const BMessage& message)
{
	message.WriteTo(node);
	return node;
}


class BMessenger {
};


class BHandler {
public:
	BHandler(const char*) {}
	virtual ~BHandler() {}
	virtual void MessageReceived(BMessage*) {}
};


class BInboundMailProtocol {
public:
	static void ReplyBodyFetched(const BMessenger&, const entry_ref&,
		status_t)
	{
	}
};


// #pragma mark - mail accounts


class BMailAccountSettings {
public:
	BMailAccountSettings(int32 id) : fID(id) {}
	int32 AccountID() const { return fID; }

private:
	int32	fID;
};


// The accounts that exist.
inline std::vector<BMailAccountSettings> gAccounts;


class BMailAccounts {
public:
	BMailAccountSettings* AccountByID(int32 id)
	{
		for (size_t i = 0; i < gAccounts.size(); i++) {
			if (gAccounts[i].AccountID() == id)
				return &gAccounts[i];
		}
		return NULL;
	}
};
