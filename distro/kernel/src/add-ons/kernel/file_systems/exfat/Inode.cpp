/*
 * Copyright 2011, Jérôme Duval, korli@users.berlios.de.
 * Copyright 2008-2014, Axel Dörfler, axeld@pinc-software.de.
 * This file may be used under the terms of the MIT License.
 */


#include "Inode.h"
#include "CachedBlock.h"
#include "DataStream.h"
#include "Utility.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "exfat_update.h"
// SPDX-SnippetEnd


#undef ASSERT
//#define TRACE_EXFAT
#ifdef TRACE_EXFAT
#	define TRACE(x...) dprintf("\33[34mexfat:\33[0m " x)
#	define ASSERT(x) { if (!(x)) kernel_debugger("exfat: assert failed: " #x "\n"); }
#else
#	define TRACE(x...) ;
#	define ASSERT(x) ;
#endif
#define ERROR(x...) dprintf("\33[34mexfat:\33[0m " x)


Inode::Inode(Volume* volume, cluster_t cluster, uint32 offset)
	:
	fVolume(volume),
	fID(volume->GetIno(cluster, offset, 0)),
	fCluster(cluster),
	fOffset(offset),
	fCache(NULL),
	fMap(NULL)
{
	TRACE("Inode::Inode(%" B_PRIu32 ", %" B_PRIu32 ") inode %" B_PRIdINO "\n",
		Cluster(), Offset(), ID());
	_Init();

	if (ID() == 1) {
		fFileEntry.file.SetAttribs(EXFAT_ENTRY_ATTRIB_SUBDIR);
		fFileEntry.file_info.SetStartCluster(Cluster());
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		fFileInfoEntry.file_info.SetStartCluster(Cluster());
		// SPDX-SnippetEnd
		fFileInfoEntry.file_info.SetFlag(0);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		uint64 bytes;
		fInitStatus = fVolume->ChainBytes(Cluster(), bytes);
		fFileInfoEntry.file_info.size1 = B_HOST_TO_LENDIAN_INT64(bytes);
		fFileInfoEntry.file_info.size2 = fFileInfoEntry.file_info.size1;
		fCommittedValid = bytes;
		// SPDX-SnippetEnd
	} else {
		fInitStatus = UpdateNodeFromDisk();
		if (fInitStatus == B_OK && !IsDirectory() && !IsSymLink()) {
			fCache = file_cache_create(fVolume->ID(), ID(), Size());
			fMap = file_map_create(fVolume->ID(), ID(), Size());
		}
	}
	TRACE("Inode::Inode(%" B_PRIdINO ") end\n", ID());
}


Inode::Inode(Volume* volume, ino_t ino)
	:
	fVolume(volume),
	fID(ino),
	fCluster(0),
	fOffset(0),
	fCache(NULL),
	fMap(NULL),
	fInitStatus(B_NO_INIT)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_Init();
	struct node_key key;
	if (volume->GetNode(ino, key, fParent, fDirCluster, fDirLength, fDirFlags,
			fDirRoot)) {
		fCluster = key.cluster;
		fOffset = key.offset;
		fInitStatus = B_OK;
	}
	// SPDX-SnippetEnd
	TRACE("Inode::Inode(%" B_PRIdINO ") cluster %" B_PRIu32 "\n", ID(),
		Cluster());

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (fInitStatus == B_OK && ID() != 1) {
		fInitStatus = UpdateNodeFromDisk();
		if (fInitStatus == B_OK && !IsDirectory() && !IsSymLink()) {
			fCache = file_cache_create(fVolume->ID(), ID(), Size());
			fMap = file_map_create(fVolume->ID(), ID(), Size());
		}
	} else if (fInitStatus == B_OK && ID() == 1) {
		fFileEntry.file.SetAttribs(EXFAT_ENTRY_ATTRIB_SUBDIR);
		fFileInfoEntry.file_info.SetStartCluster(Cluster());
		fFileInfoEntry.file_info.SetFlag(0);
		uint64 bytes;
		fInitStatus = fVolume->ChainBytes(Cluster(), bytes);
		fFileInfoEntry.file_info.size1 = B_HOST_TO_LENDIAN_INT64(bytes);
		fFileInfoEntry.file_info.size2 = fFileInfoEntry.file_info.size1;
		fCommittedValid = bytes;
	}
	if (fInitStatus == B_OK && ID() != 0)
		fVolume->RegisterInode(this);
	// SPDX-SnippetEnd
}


Inode::Inode(Volume* volume)
	:
	fVolume(volume),
	fID(0),
	fCache(NULL),
	fMap(NULL),
	fInitStatus(B_NO_INIT)
{
	_Init();
}


Inode::~Inode()
{
	TRACE("Inode destructor\n");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (fVolume != NULL && fID != 0)
		fVolume->UnregisterInode(this);
	// SPDX-SnippetEnd
	file_cache_delete(FileCache());
	file_map_delete(Map());
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	free(fLookupCache);
	fLookupCache = NULL;
	mutex_destroy(&fLookupCacheLock);
	mutex_destroy(&fWriterLock);
	rw_lock_destroy(&fLock);
	// SPDX-SnippetEnd
	TRACE("Inode destructor: Done\n");
}


status_t
Inode::InitCheck()
{
	return fInitStatus;
}


status_t
Inode::UpdateNodeFromDisk()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (ID() == 1)
		return B_OK;
	exfat_node dir;
	memset(&dir, 0, sizeof(dir));
	dir.first_cluster = fDirCluster;
	dir.data_length = fDirLength;
	dir.valid_length = fDirLength;
	dir.flags = fDirFlags;
	dir.root = fDirRoot;
	dir.is_dir = true;
	if (!dir.root && (dir.first_cluster < 2 || dir.data_length == 0))
		return B_BAD_DATA;
	exfat_node found;
	status_t status = exfat_read_entry(fVolume->Store(), fVolume->Disk(), &dir,
		fOffset, &found);
	if (status != B_OK) {
		TRACE("exfat: load ino %" B_PRIdINO " index %" B_PRIu32
			" dir cluster %" B_PRIu32 ": %s\n", ID(), fOffset, fDirCluster,
			strerror(status));
		return status;
	}
	if ((int64)found.data_length < 0) {
		// off_t cannot have this length. It is damaged.
		return B_BAD_DATA;
	}
	// What seems to be in a damaged folder can be the entry of a file in another
	// folder, which has an inode of its own.
	fDamaged = !exfat_length_ok(fVolume->Disk(), &found)
		|| (!dir.root && !exfat_length_ok(fVolume->Disk(), &dir));
	memcpy(&fFileEntry, found.primary, 32);
	fFileInfoEntry.file_info.SetStartCluster(found.first_cluster);
	fFileInfoEntry.file_info.SetFlag(found.flags);
	fFileInfoEntry.file_info.size1 = B_HOST_TO_LENDIAN_INT64(found.valid_length);
	fFileInfoEntry.file_info.size2 = B_HOST_TO_LENDIAN_INT64(found.data_length);
	fFileInfoEntry.file_info.name_hash = B_HOST_TO_LENDIAN_INT16(found.name_hash);
	fCommittedValid = found.valid_length;
	// SPDX-SnippetEnd
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
void
Inode::WriteLock()
{
	thread_id self = find_thread(NULL);
	if (atomic_get(&fWriter) == self) {
		fWriteDepth++;
		return;
	}
	mutex_lock(&fWriterLock);
	atomic_set(&fWriter, self);
	fWriteDepth = 1;
	LookupCacheClear();
}


void
Inode::WriteUnlock()
{
	if (fWriteDepth > 1) {
		fWriteDepth--;
		return;
	}
	fWriteDepth = 0;
	atomic_set(&fWriter, -1);
	mutex_unlock(&fWriterLock);
}


void
Inode::MetaLock()
{
	rw_lock_write_lock(&fLock);
}


void
Inode::MetaUnlock()
{
	rw_lock_write_unlock(&fLock);
}


void
Inode::ReadLock()
{
	rw_lock_read_lock(&fLock);
}


void
Inode::ReadUnlock()
{
	rw_lock_read_unlock(&fLock);
}


void
Inode::ClearChainHint()
{
	atomic_set64(&fChainHint, -1);
}


bool
Inode::RecallChain(uint64 index, cluster_t& cluster, uint64& from)
{
	if (index > 0xffffffff)
		return false;
	int64 hint = atomic_get64(&fChainHint);
	if (hint < 0)
		return false;
	uint64 hintIndex = (uint64)(uint32)(hint >> 32);
	cluster_t hintCluster = (cluster_t)(uint32)hint;
	if (hintIndex > index || hintCluster < 2)
		return false;
	cluster = hintCluster;
	from = hintIndex;
	return true;
}


void
Inode::RememberChain(uint64 index, cluster_t cluster)
{
	if (index > 0xffffffff)
		return;
	int64 packed = ((int64)(uint32)index << 32) | (uint32)cluster;
	atomic_set64(&fChainHint, packed);
}


/*!	Checks once that the FAT chain of this node does not come back to one of
	its own clusters before the end of its data. A chain that loops would
	otherwise be read and written round and round, to its full length, with
	no error. Chains that this driver extends later take free clusters from
	the bitmap, so the answer is kept for the life of the node. The caller
	holds Lock(), for reading or writing, so the chain does not change under
	the walk.
*/
status_t
Inode::CheckChain()
{
	int32 state = atomic_get(&fChainState);
	if (state != 0)
		return state > 0 ? B_OK : B_BAD_DATA;
	if (IsContiguous() || Size() <= 0)
		return B_OK;
	bool loops = false;
	status_t status = exfat_chain_loops(fVolume->Store(), fVolume->Disk(),
		StartCluster(), (uint64)Size(), StreamFlags(), &loops);
	if (status != B_OK)
		return status;
	if (loops) {
		static int32 sLoopReport = 0;
		if (atomic_add(&sLoopReport, 1) == 0) {
			dprintf("exfat: ino %" B_PRIdINO " has a FAT chain that loops\n",
				ID());
		}
		// Not in the middle of what another thread changes on the disk. It
		// can wait for this one, so without the lock nothing more is written.
		MutexTryLocker allocation(fVolume->AllocLock());
		if (allocation.IsLocked())
			fVolume->StopWriting();
		else
			fVolume->MarkReadOnly();
	}
	atomic_set(&fChainState, loops ? -1 : 1);
	return loops ? B_BAD_DATA : B_OK;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
Inode::NextCluster(cluster_t cluster, cluster_t& _next) const
{
	if (!IsContiguous())
		return GetVolume()->NextCluster(cluster, _next);
	_next = cluster + 1;
	return B_OK;
}
// SPDX-SnippetEnd


mode_t
Inode::Mode() const
{
	mode_t mode = S_IRUSR | S_IRGRP | S_IROTH;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The read-only attribute counts for files only. Windows sets it on a
	// folder it has customised (desktop.ini), and that folder stays writable.
	uint16 attributes = fFileEntry.file.Attribs();
	if (!fVolume->IsReadOnly()
		&& ((attributes & EXFAT_ENTRY_ATTRIB_SUBDIR) != 0
			|| (attributes & EXFAT_ENTRY_ATTRIB_READ_ONLY) == 0)) {
		mode |= S_IWUSR | S_IWGRP | S_IWOTH;
	}
	// SPDX-SnippetEnd
	if (fFileEntry.file.Attribs() & EXFAT_ENTRY_ATTRIB_SUBDIR)
		mode |= S_IFDIR | S_IXUSR | S_IXGRP | S_IXOTH;
	else
		mode |= S_IFREG;
	return mode;
}


status_t
Inode::CheckPermissions(int accessMode) const
{
	// you never have write access to a read-only volume
	if ((accessMode & W_OK) != 0 && fVolume->IsReadOnly())
		return B_READ_ONLY_DEVICE;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if ((accessMode & W_OK) != 0 && IsDamaged())
		return B_BAD_DATA;
	// SPDX-SnippetEnd

	return check_access_permissions(accessMode, Mode(), (gid_t)GroupID(),
		(uid_t)UserID());
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
status_t
Inode::FindBlock(off_t pos, off_t& physical, off_t *_length, off_t maxRun)
{
	DataStream stream(fVolume, this, Size());
	return stream.FindBlock(pos, physical, _length, maxRun);
}


void
Inode::EnsureCache()
{
	if (fCache != NULL || IsDirectory() || IsSymLink() || ID() == 1)
		return;
	fCache = file_cache_create(fVolume->ID(), ID(), Size());
	if (fMap == NULL)
		fMap = file_map_create(fVolume->ID(), ID(), Size());
}


/*!	False for a file whose cache or map could not be made, without memory. The
	kernel must not get such an inode.
*/
bool
Inode::HasCaches() const
{
	return IsDirectory() || IsSymLink() || ID() == 1
		|| (fCache != NULL && fMap != NULL);
}
// SPDX-SnippetEnd


status_t
Inode::ReadAt(off_t pos, uint8* buffer, size_t* _length)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (FileCache() == NULL)
		return B_BAD_VALUE;
	// SPDX-SnippetEnd
	return file_cache_read(FileCache(), pos, buffer, _length);
}


bool
Inode::VisitFile(struct exfat_entry* entry)
{
	fFileEntry = *entry;
	return false;
}


bool
Inode::VisitFileInfo(struct exfat_entry* entry)
{
	fFileInfoEntry = *entry;
	return false;
}


void
Inode::_Init()
{
	memset(&fFileEntry, 0, sizeof(fFileEntry));
	memset(&fFileInfoEntry, 0, sizeof(fFileInfoEntry));
	rw_lock_init(&fLock, "exfat inode");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	fDamaged = false;
	fDeleted = false;
	fDataDirty = false;
	fKeptTimes = 0;
	fChanges = 0;
	mutex_init(&fWriterLock, "exfat writer");
	atomic_set(&fWriter, -1);
	fWriteDepth = 0;
	fCommittedValid = 0;
	atomic_set64(&fChainHint, -1);
	fLastCluster = 0;
	fLastIndex = 0;
	fDirCluster = 0;
	fDirLength = 0;
	fDirFlags = 0;
	fDirRoot = false;
	mutex_init(&fLookupCacheLock, "exfat lookup cache");
	fLookupCache = NULL;
	fLookupCacheNext = 0;
	atomic_set(&fChainState, 0);
	// SPDX-SnippetEnd
}


// If divisible by 4, but not divisible by 100, but divisible by 400, it's a leap year
// 1996 is leap, 1900 is not, 2000 is, 2100 is not
#define IS_LEAP_YEAR(y) ((((y) % 4) == 0) && (((y) % 100) || ((((y)) % 400) == 0)))

/* returns leap days since 1970 */
static int leaps(int yr, int mon)
{
	// yr is 1970-based, mon 0-based
	int result = (yr+2)/4 - (yr + 70) / 100;
	if((yr+70) >= 100) result++; // correct for 2000
	if (IS_LEAP_YEAR(yr + 1970))
		if (mon < 2) result--;
	return result;
}

static int daze[] = { 0,0,31,59,90,120,151,181,212,243,273,304,334,0,0,0 };

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
void
Inode::_GetTimespec(uint16 date, uint16 time, uint8 tenMs, uint8 utcOffset,
	struct timespec &timespec) const
{
	int32 tzoffset = 0;
	if ((utcOffset & EXFAT_UTC_OFFSET_VALID) != 0) {
		int32 quarters = (int8)(utcOffset << 1) >> 1;
		tzoffset = quarters * 15 * 60;
	} else {
#ifdef _KERNEL_MODE
		tzoffset = static_cast<int32>(get_timezone_offset());
#elif defined USER
		time_t localTime;
		::time(&localTime);

		struct tm localTm;
		localtime_r(&localTime, &localTm);
		tzoffset = localTm.tm_gmtoff;
#endif
	}

	time_t days = daze[(date >> 5) & 15] + ((date >> 9) + 10) * 365
		+ leaps((date >> 9) + 10, ((date >> 5) & 15) - 1) + (date & 31) -1;

	if (tenMs > 199)
		tenMs = 0;
	timespec.tv_sec = ((days * 24 + (time >> 11)) * 60 + ((time >> 5) & 63))
		* 60 + 2 * (time & 31) + (tenMs / 100) - tzoffset;
	timespec.tv_nsec = (long)(tenMs % 100) * 10000000L;
}


void
Inode::AdoptStream(uint32 first, uint64 dataLength, uint64 validLength,
	uint8 flags, uint16 attributes, uint8 chunks, cluster_t entryCluster,
	uint32 entryOffset, uint16 nameHash, bool keepValid, const uint8* primary)
{
	if (primary != NULL && primary[0] == EXFAT_ENTRY_TYPE_FILE)
		memcpy(&fFileEntry, primary, 32);
	fFileInfoEntry.file_info.SetStartCluster(first);
	fFileInfoEntry.file_info.SetFlag(flags);
	fFileInfoEntry.file_info.size2 = B_HOST_TO_LENDIAN_INT64(dataLength);
	fFileInfoEntry.file_info.name_hash = B_HOST_TO_LENDIAN_INT16(nameHash);
	fFileEntry.file.SetAttribs(attributes);
	fFileEntry.file.chunkCount = chunks;
	if (!keepValid) {
		fFileInfoEntry.file_info.size1 = B_HOST_TO_LENDIAN_INT64(validLength);
		fCommittedValid = validLength;
	}
	ClearChainHint();
	if (ID() != 1) {
		fCluster = entryCluster;
		fOffset = entryOffset;
	}
}


void
Inode::ApplyCacheSize(off_t invalidateFrom)
{
	if (FileCache() == NULL)
		return;
	off_t bytes = Size();
	file_cache_set_size(FileCache(), bytes);
	file_map_set_size(Map(), bytes);
	off_t from = 0;
	off_t span = bytes;
	if (invalidateFrom >= 0) {
		from = invalidateFrom < bytes ? invalidateFrom : bytes;
		off_t to = invalidateFrom > bytes ? invalidateFrom : bytes;
		span = to - from;
	}
	if (span > 0)
		file_map_invalidate(Map(), from, span);
}


static bool
exfat_ascii_fold_hash(const char* name, uint32* hashOut, uint8* lenOut)
{
	uint32 h = 2166136261u;
	uint32 len = 0;
	for (; name[len] != '\0'; len++) {
		unsigned char c = (unsigned char)name[len];
		if (c >= 0x80 || len >= 63)
			return false;
		if (c >= 'A' && c <= 'Z')
			c = (unsigned char)(c - 'A' + 'a');
		h ^= c;
		h *= 16777619u;
	}
	*hashOut = h;
	*lenOut = (uint8)len;
	return len > 0;
}


static bool
exfat_ascii_ieq(const char* a, const char* b, uint8 len)
{
	for (uint8 i = 0; i < len; i++) {
		unsigned char ca = (unsigned char)a[i];
		unsigned char cb = (unsigned char)b[i];
		if (ca >= 'A' && ca <= 'Z')
			ca = (unsigned char)(ca - 'A' + 'a');
		if (cb >= 'A' && cb <= 'Z')
			cb = (unsigned char)(cb - 'A' + 'a');
		if (ca != cb)
			return false;
	}
	return true;
}


bool
Inode::LookupCacheFind(const char* name, ino_t* idOut) const
{
	uint32 hash = 0;
	uint8 len = 0;
	if (!exfat_ascii_fold_hash(name, &hash, &len))
		return false;
	MutexLocker locker(fLookupCacheLock);
	if (fLookupCache == NULL)
		return false;
	for (uint32 i = 0; i < kLookupCacheSize; i++) {
		const LookupCacheEntry& e = fLookupCache[i];
		if (e.id != 0 && e.hash == hash && e.len == len
			&& exfat_ascii_ieq(e.name, name, len)) {
			*idOut = e.id;
			return true;
		}
	}
	return false;
}


void
Inode::LookupCacheStore(const char* name, ino_t id)
{
	uint32 hash = 0;
	uint8 len = 0;
	if (id == 0 || !exfat_ascii_fold_hash(name, &hash, &len))
		return;
	MutexLocker locker(fLookupCacheLock);
	if (fLookupCache == NULL) {
		fLookupCache = (LookupCacheEntry*)calloc(kLookupCacheSize,
			sizeof(LookupCacheEntry));
		if (fLookupCache == NULL)
			return;
	}
	for (uint32 i = 0; i < kLookupCacheSize; i++) {
		LookupCacheEntry& e = fLookupCache[i];
		if (e.id != 0 && e.hash == hash && e.len == len
			&& exfat_ascii_ieq(e.name, name, len)) {
			e.id = id;
			return;
		}
	}
	LookupCacheEntry& slot = fLookupCache[fLookupCacheNext % kLookupCacheSize];
	fLookupCacheNext = (fLookupCacheNext + 1) % kLookupCacheSize;
	slot.id = id;
	slot.hash = hash;
	slot.len = len;
	memcpy(slot.name, name, len);
	slot.name[len] = '\0';
}


void
Inode::LookupCacheClear()
{
	MutexLocker locker(fLookupCacheLock);
	if (fLookupCache != NULL)
		memset(fLookupCache, 0, sizeof(LookupCacheEntry) * kLookupCacheSize);
}
// SPDX-SnippetEnd
