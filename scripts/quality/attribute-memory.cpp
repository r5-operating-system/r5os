/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	The checks of attribute_memory.py. Memory of malloc() is full of 'M' here,
	and a read may never show one.
*/


#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include <malloc.h>
#include <new>
#include <string>


typedef int8_t int8;
typedef uint8_t uint8;
typedef uint16_t uint16;
typedef int32_t int32;
typedef uint32_t uint32;
typedef int64_t int64;
typedef uint64_t uint64;
typedef int32 status_t;
typedef uint32 type_code;
typedef uint64 phys_addr_t;

enum {
	B_OK = 0,
	B_ERROR = -1,
	B_NO_MEMORY = -2,
	B_BAD_VALUE = -3,
	B_BAD_ADDRESS = -4,
	B_BUSY = -5,
	B_NO_INIT = -6,
	B_NAME_TOO_LONG = -7,
	B_FILE_TOO_LARGE = -8,
	B_NOT_SUPPORTED = -9,
	B_UNSUPPORTED = -10,
	B_ATTR_CHANGED = 1
};

#define _PACKED __attribute__((packed))
#define B_PAGE_SIZE 4096
#define PRINT(...)
#define min_c(a, b) ((a) > (b) ? (b) : (a))
#define max_c(a, b) ((a) > (b) ? (a) : (b))
#define ROUNDDOWN(a, b) (((a) / (b)) * (b))
#define ROUNDUP(a, b) ROUNDDOWN((a) + (b) - 1, b)
#define PAGE_ALIGN(a) ROUNDUP(a, B_PAGE_SIZE)
#define VM_PRIORITY_USER 0
#define B_READ_DEVICE 1
#define DEV_BSIZE 512
#define S_ATTR 0


static void*
dirty_realloc(void* old, size_t size)
{
	size_t oldSize = old != NULL ? malloc_usable_size(old) : 0;
	uint8* buffer = (uint8*)malloc(size);
	if (buffer == NULL)
		return NULL;
	memset(buffer, 'M', size);
	if (old != NULL)
		memcpy(buffer, old, min_c(oldSize, size));
	free(old);
	return buffer;
}


#define realloc dirty_realloc
#define malloc(size) dirty_realloc(NULL, size)


// A program can give an address that is not there.
static const void* const kNotThere = (const void*)16;


static status_t
user_memcpy(void* to, const void* from, size_t size)
{
	if (from == kNotThere || to == kNotThere)
		return B_BAD_ADDRESS;
	memcpy(to, from, size);
	return B_OK;
}


#define IS_USER_ADDRESS(address) true
#define user_memset(to, value, size) (memset(to, value, size), B_OK)


// #pragma mark - ramfs


template<typename A, typename B>
static inline A
min(A a, B b)
{
	return a < (A)b ? a : (A)b;
}


static size_t
next_power_of_2(size_t value)
{
	size_t result = 1;
	while (result < value)
		result *= 2;
	return result;
}


struct vnode;
struct object_cache;
// Only told that a size changed, for searches.
struct Volume {
	void DataSizeChanged(off_t, off_t) {}
};
static object_cache* gVnodeCacheObjectCache;
static off_t sCacheSize;


struct vm_page {
	uint64	physical_page_number;
	bool	modified;
};


struct Thread {
	int32	page_fault_waits_allowed;
};


static Thread*
thread_get_current_thread()
{
	static Thread sThread;
	return &sThread;
}


static void vfs_acquire_vnode(vnode*) {}
static void vfs_put_vnode(vnode*) {}
static status_t lock_memory(void*, size_t, uint32) { return B_OK; }
static status_t unlock_memory(void*, size_t, uint32) { return B_OK; }
static void object_cache_delete(object_cache*, void*) {}
static status_t vm_memcpy_to_physical(phys_addr_t, const void*, size_t, bool)
	{ return B_OK; }
static status_t vm_memcpy_from_physical(void*, phys_addr_t, size_t, bool)
	{ return B_OK; }


// Only its size: large attributes and all files go here, and their pages are
// empty when they are new.
class VMCache {
public:
	virtual						~VMCache() {}
			void				Delete() { delete this; }
			void				Lock() {}
			void				ReleaseRefAndUnlock() { delete this; }
			status_t			Resize(off_t size, int)
									{ sCacheSize = size; return B_OK; }
			status_t			Commit(off_t, int) { return B_OK; }
			off_t				Commitment() { return 0; }
	virtual	status_t			AcquireUnreferencedStoreRef()
									{ return B_OK; }
	virtual	void				AcquireStoreRef() {}
	virtual	void				ReleaseStoreRef() {}

			bool				temporary;
			int					type;
			off_t				virtual_end;
			uint32				page_count;
};


class VMAnonymousNoSwapCache : public VMCache {
public:
			status_t			Init(bool, int, int, int) { return B_OK; }
	virtual	void				DeleteObject() {}
};


struct VMVnodeCache {
	char						space[1024];
};


template<typename Lockable>
struct AutoLocker {
	AutoLocker(Lockable*) {}
	void Lock() {}
	void Unlock() {}
	void Detach() {}
};


template<typename Type, int kCount>
struct BStackOrHeapArray {
	BStackOrHeapArray(size_t count) : fArray(new Type[count]()) {}
	~BStackOrHeapArray() { delete[] fArray; }
	BStackOrHeapArray(const BStackOrHeapArray&) = delete;
	BStackOrHeapArray& operator=(const BStackOrHeapArray&) = delete;
	bool IsValid() { return true; }
	operator Type*() { return fArray; }
	Type* fArray;
};


static void
cache_get_pages(VMCache*, off_t, off_t length, bool isWrite, vm_page** pages)
{
	static vm_page sPage;
	for (off_t i = 0; isWrite && i < length / B_PAGE_SIZE; i++)
		pages[i] = &sPage;
}


static void
cache_put_pages(VMCache*, off_t, off_t, vm_page**, bool)
{
}


inline void*
operator new(size_t size, object_cache*, uint32)
{
	return ::operator new(size);
}


#include "DataContainer.cpp"


// #pragma mark - attribute_overlay and cdda


#define TRACE(x...)
static const off_t kMaxAttributeSize = 65536;


template<typename Type>
struct DoublyLinkedListLinkImpl {
};


struct BReferenceable {
	virtual ~BReferenceable() {}
	void AcquireReference() { fCount++; }
	void ReleaseReference() { if (--fCount == 0) delete this; }
	int fCount = 1;
};


struct AttributeFile {
	dev_t	VolumeID() { return 1; }
	ino_t	FileInode() { return 1; }
};


static void notify_attribute_changed(dev_t, ino_t, ino_t, const char*, int32)
{
}


namespace overlay {
// (Haiku's have more fields)
struct dirent : ::dirent {
	dev_t	d_dev;
	dev_t	d_pdev;
	ino_t	d_pino;
};
struct stat : ::stat {
	time_t		st_crtime;
	type_code	st_type;
};
#define st_atime st_atim.tv_sec
#include "overlay.inc"
}


namespace cdda {
#include "cdda.inc"
}


// #pragma mark - tests


struct Ramfs {
	Ramfs() : data((Volume*)this) {}
	status_t Write(off_t at, const void* buffer, size_t size)
		{ size_t done; return data.WriteAt(at, buffer, size, &done); }
	std::string Read()
	{
		char buffer[70000];
		size_t size = 0;
		data.ReadAt(0, buffer, sizeof(buffer), &size);
		return std::string(buffer, size);
	}
	status_t Cut(off_t size) { return data.Resize(size); }
	DataContainer data;
};


struct Overlay {
	Overlay() : data(&file, "name", 1) {}
	status_t Write(off_t at, const void* buffer, size_t size)
		{ return data.Write(at, buffer, &size); }
	std::string Read()
	{
		char buffer[70000];
		size_t size = sizeof(buffer);
		if (data.Read(0, buffer, &size) != B_OK)
			return "error";
		return std::string(buffer, size);
	}
	status_t Cut(off_t size) { return data.SetSize(size); }
	AttributeFile file;
	overlay::AttributeEntry data;
};


struct Cdda {
	Cdda() : data("name", 1) {}
	status_t Write(off_t at, const void* buffer, size_t size)
		{ return data.WriteAt(at, (const uint8*)buffer, &size); }
	std::string Read()
	{
		char buffer[70000];
		size_t size = sizeof(buffer);
		if (data.ReadAt(0, (uint8*)buffer, &size) != B_OK)
			return "error";
		return std::string(buffer, size);
	}
	status_t Cut(off_t size) { return data.SetSize(size); }
	cdda::Attribute data;
};


static int sFailed;


static void
expect(const char* what, const std::string& is, const std::string& should)
{
	if (is == should)
		return;
	size_t at = 0;
	while (at < is.size() && at < should.size() && is[at] == should[at])
		at++;
	printf("%s: %zu bytes instead of %zu, the first wrong one is %zu (%d)\n",
		what, is.size(), should.size(), at, at < is.size() ? is[at] : -1);
	sFailed = 1;
}


static void
expect(const char* what, bool right)
{
	if (right)
		return;
	printf("%s\n", what);
	sFailed = 1;
}


template<typename Type>
static void
test()
{
	const std::string zeros(4096, '\0');

	for (int size : {2, 32, 33, 100, 1000, 1024}) {
		Type data;
		expect("write behind the end of a new one",
			data.Write(size - 1, "x", 1) == B_OK);
		expect("one byte behind the end of a new one", data.Read(),
			zeros.substr(0, size - 1) + "x");
	}

	{
		Type data;
		data.Write(0, "abc", 3);
		data.Write(10, "d", 1);
		data.Write(600, "e", 1);
		expect("two holes", data.Read(), "abc" + zeros.substr(0, 7) + "d"
			+ zeros.substr(0, 589) + "e");
	}

	{
		Type data;
		data.Write(0, std::string(100, 'o').data(), 100);
		data.Cut(90);
		data.Write(99, "x", 1);
		expect("longer again after it was cut", data.Read(),
			std::string(90, 'o') + zeros.substr(0, 9) + "x");
	}

	{
		Type data;
		data.Write(0, "abc", 3);
		data.Cut(800);
		expect("another size", data.Read(), "abc" + zeros.substr(0, 797));
	}

	{
		Type data;
		data.Write(0, "abc", 3);
		expect("a buffer that is not there gives an error",
			data.Write(5, kNotThere, 500) != B_OK);
		std::string is = data.Read();
		expect("after a buffer that is not there", is,
			"abc" + zeros.substr(0, is.size() < 3 ? 0 : is.size() - 3));
	}
}


//! What only attribute_overlay has: a limit, and entries that come from a disk.
static void
testOverlay()
{
	const size_t limit = 1024 * 1024;
	Overlay data;
	data.Write(0, "abc", 3);
	expect("the largest size", data.Cut(limit) == B_OK);
	expect("one more", data.Cut(limit + 1) == E2BIG);
	expect("a write behind the limit", data.Write(limit, "x", 1) == E2BIG);
	expect("a write far behind the limit",
		data.Write(INT64_MAX - 3, "0123456789", 10) == E2BIG);
	expect("a write before the start", data.Write(-4, "x", 1) == B_BAD_VALUE);
	expect("still the largest size", data.data.Size() == limit);

	data.Cut(3);
	char buffer[8];
	size_t length = sizeof(buffer);
	expect("a read at the end", data.data.Read(3, buffer, &length) == B_OK
		&& length == 0);
	length = sizeof(buffer);
	expect("a read behind the end",
		data.data.Read(1000, buffer, &length) == B_OK && length == 0);
	length = sizeof(buffer);
	expect("a read before the start",
		data.data.Read(-1, buffer, &length) == B_BAD_VALUE);

	// As generate_attribute_stores writes them: type, size, length of the name
	// with its 0, name, data.
	std::string disk("TYPE\3\0\0\0\2a\0xyzTYPE\1\0\0\0\4bcd\0w", 28);
	uint8* start = (uint8*)&disk[0];
	expect("the first entry", overlay::AttributeEntry::IsValid(start, 28));
	AttributeFile file;
	overlay::AttributeEntry first(&file, start);
	size_t next = first.EntrySize() + first.DataSize();
	expect("the first entry's length", next == 14);
	expect("the second entry",
		overlay::AttributeEntry::IsValid(start + next, 14));
	overlay::AttributeEntry second(&file, start + next);
	expect("the second entry's name", second.Name(), "bcd");
	expect("the second entry's data",
		std::string((char*)second.Data(), second.DataSize()), "w");
	for (size_t size = 0; size < 14; size++) {
		if (overlay::AttributeEntry::IsValid(start + next, size))
			expect("an entry that is cut off is refused", false);
	}

	// A copy stays right when the buffer from the disk is gone.
	second.CopyData();
	expect("a longer name", second.SetName("a longer name") == B_OK);
	expect("a name that is too long",
		second.SetName(std::string(255, 'n').c_str()) == B_NAME_TOO_LONG);
	disk.assign(28, '?');
	expect("the name of the copy", second.Name(), "a longer name");
	expect("the data of the copy",
		std::string((char*)second.Data(), second.DataSize()), "w");
}


int
main(int argc, char** argv)
{
	std::string name = argc > 1 ? argv[1] : "";
	if (name == "ramfs") {
		test<Ramfs>();

		Ramfs data;
		data.Write(0, "abc", 3);
		// (the end of the write is behind the largest number)
		expect("a write at the largest position is refused",
			data.Write(INT64_MAX - 10, "0123456789abcdef", 16)
				== B_FILE_TOO_LARGE);
		expect("a negative size is refused", data.Cut(-4096) == B_BAD_VALUE);
		expect("a size that cannot be rounded up is refused",
			data.Cut(INT64_MAX - 10) == B_FILE_TOO_LARGE);
		expect("after what was refused", data.Read(), "abc");
		expect("a large size", data.Cut(1024 * 1024) == B_OK
			&& sCacheSize == 1024 * 1024);
	} else if (name == "attribute_overlay") {
		test<Overlay>();
		testOverlay();
	} else if (name == "cdda")
		test<Cdda>();
	else
		return 2;

	return sFailed;
}
