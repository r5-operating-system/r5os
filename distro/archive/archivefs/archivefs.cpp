/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * archivefs: an archive as a read-only folder (docs/design/TRACKER-2027.md,
 * 3a). A userlandfs module with Haiku's own file system interface, not
 * FUSE, and a thin layer on the Archive Kit (R5Archive.h): it reads every
 * format an add-on reads.
 *
 * Only the mount_server mounts it (mounting needs uid 0), for the person
 * who asked:
 *
 *	mount -t userlandfs -p "archivefs:<uid> <uid> <gid> <dev> <ino> <path>"
 *
 * The instance name gives each person a userlandfs server of their own,
 * and the mount gives up uid 0 for that person's uid, groups included,
 * before it opens and reads the archive: an archive someone made is never
 * parsed as root, and the person's own rights decide what it can read.
 *
 * Everything in it belongs to that person and is closed to others
 * (folders 0700, files 0600, 0700 when they run): nobody else gets in, not
 * by a path and not by an entry_ref to a folder inside. The bit for writing
 * is there so that a copy dragged out or unpacked can be changed; the
 * volume itself is read-only, and access() and write() refuse it.
 *
 * The archive is read once at mount; a file's data is unpacked when it is
 * first opened and kept while it is open.
 */


#include <fs_attr.h>
#include <fs_info.h>
#include <fs_interface.h>
#include <KernelExport.h>
#include <NodeMonitor.h>

#include <DataIO.h>
#include <Mime.h>
#include <R5Archive.h>
#include <TypeConstants.h>

#include <dirent.h>
#include <grp.h>
#include <limits.h>
#include <pwd.h>
#include <errno.h>
#include <fcntl.h>
#include <new>
#include <pthread.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <map>
#include <string>
#include <vector>

#include "caller.h"


using namespace BArchiveKit;


static const char* kTypeAttribute = "BEOS:TYPE";
static const ino_t kRootID = 1;


struct Node {
	ino_t				id;
	ino_t				parent;
	std::string			name;
	mode_t				mode;
	off_t				size;
	time_t				modified;
	int32				entry;		// -1 for a folder the archive only implies
	std::vector<ino_t>	children;
	std::map<std::string, ino_t> byName;

	BPositionIO*		data;
	int32				openCount;
	std::string			type;
	bool				typeKnown;
	bool				loading;	// its data is being unpacked
};


struct Volume {
	fs_volume*			fsVolume;
	pthread_mutex_t		lock;
		// the node tree and the node fields; never held while the
		// archive is read
	pthread_mutex_t		archiveLock;
		// BArchive and its entries: one reader at a time. Taken after
		// `lock` is released, never the other way round.
	pthread_cond_t		loaded;
		// with `lock`: a node's data was unpacked (or failed)
	BArchive			archive;
	std::vector<Node*>	nodes;		// nodes[id - 1]
	uid_t				owner;
	gid_t				group;
	std::string			name;
	off_t				archiveSize;
	time_t				archiveTime;
};


struct DirCookie {
	int32				index;		// 0 ".", 1 "..", then the children
};


struct AttrDirCookie {
	int32				index;
};


struct AttrCookie {
	bool				type;
};


// The archive, read through the descriptor that was checked.
class ArchiveFileIO : public BPositionIO {
public:
	ArchiveFileIO(int fd, off_t size)
		:
		fFD(fd),
		fSize(size),
		fPosition(0)
	{
	}

	virtual ~ArchiveFileIO()
	{
		close(fFD);
	}

	virtual ssize_t ReadAt(off_t position, void* buffer, size_t size)
	{
		ssize_t done = pread(fFD, buffer, size, position);
		return done < 0 ? (ssize_t)errno : done;
	}

	virtual ssize_t WriteAt(off_t position, const void* buffer, size_t size)
	{
		(void)position;
		(void)buffer;
		(void)size;
		return B_NOT_ALLOWED;
	}

	virtual off_t Seek(off_t position, uint32 seekMode)
	{
		switch (seekMode) {
			case SEEK_SET:
				fPosition = position;
				break;
			case SEEK_CUR:
				fPosition += position;
				break;
			case SEEK_END:
				fPosition = fSize + position;
				break;
			default:
				return B_BAD_VALUE;
		}
		return fPosition;
	}

	virtual off_t Position() const
	{
		return fPosition;
	}

	virtual status_t GetSize(off_t* size) const
	{
		*size = fSize;
		return B_OK;
	}

private:
	int		fFD;
	off_t	fSize;
	off_t	fPosition;
};


static void
destroy_locks(Volume* volume)
{
	pthread_cond_destroy(&volume->loaded);
	pthread_mutex_destroy(&volume->archiveLock);
	pthread_mutex_destroy(&volume->lock);
}


class Locker {
public:
	Locker(Volume* volume) : fVolume(volume)
	{
		pthread_mutex_lock(&fVolume->lock);
	}

	~Locker()
	{
		pthread_mutex_unlock(&fVolume->lock);
	}

private:
	Volume*	fVolume;
};


class ArchiveLocker {
public:
	ArchiveLocker(Volume* volume) : fVolume(volume)
	{
		pthread_mutex_lock(&fVolume->archiveLock);
	}

	~ArchiveLocker()
	{
		pthread_mutex_unlock(&fVolume->archiveLock);
	}

private:
	Volume*	fVolume;
};


static fs_volume_ops sVolumeOps;
static fs_vnode_ops sVnodeOps;

static void init_ops();
static void init_ops_once();


// #pragma mark - The tree


static Node*
node_for(Volume* volume, ino_t id)
{
	if (id < 1 || id > (ino_t)volume->nodes.size())
		return NULL;
	return volume->nodes[id - 1];
}


static Node*
new_node(Volume* volume, ino_t parent, const std::string& name, mode_t mode)
{
	Node* node = new(std::nothrow) Node;
	if (node == NULL)
		return NULL;
	node->id = (ino_t)volume->nodes.size() + 1;
	node->parent = parent;
	node->name = name;
	node->mode = mode;
	node->size = 0;
	node->modified = volume->archiveTime;
	node->entry = -1;
	node->data = NULL;
	node->openCount = 0;
	node->typeKnown = false;
	node->loading = false;
	volume->nodes.push_back(node);
	Node* parentNode = node_for(volume, parent);
	if (parentNode != NULL && node->id != parent) {
		parentNode->children.push_back(node->id);
		parentNode->byName[name] = node->id;
	}
	return node;
}


// The folder at "path", made on the way when the archive has no entry
// for it.
static Node*
folder_for(Volume* volume, const std::string& path)
{
	Node* current = node_for(volume, kRootID);
	size_t start = 0;
	while (current != NULL && start < path.size()) {
		size_t end = path.find('/', start);
		if (end == std::string::npos)
			end = path.size();
		std::string part = path.substr(start, end - start);
		start = end + 1;
		if (part.empty())
			continue;
		std::map<std::string, ino_t>::iterator found
			= current->byName.find(part);
		if (found != current->byName.end()) {
			Node* next = node_for(volume, found->second);
			if (next == NULL || !S_ISDIR(next->mode))
				return NULL;
			current = next;
			continue;
		}
		current = new_node(volume, current->id, part, S_IFDIR | 0700);
	}
	return current;
}


static status_t
build_tree(Volume* volume)
{
	Node* root = new_node(volume, kRootID, "", S_IFDIR | 0700);
	if (root == NULL)
		return B_NO_MEMORY;

	BArchiveEntry entry;
	while (volume->archive.GetNextEntry(&entry) == B_OK) {
		std::string path(entry.Path());
		size_t slash = path.rfind('/');
		std::string folder = slash == std::string::npos
			? std::string() : path.substr(0, slash);
		std::string name = slash == std::string::npos
			? path : path.substr(slash + 1);
		if (name.empty() || name.size() >= B_FILE_NAME_LENGTH)
			continue;
		Node* parent = folder_for(volume, folder);
		if (parent == NULL)
			continue;

		// Only the person who opened it gets in; the bit for running
		// stays. Writing is refused by the volume, whatever the bits say.
		mode_t mode;
		if (entry.IsDirectory())
			mode = S_IFDIR | 0700;
		else if (entry.IsSymLink())
			mode = S_IFLNK | 0777;
		else
			mode = S_IFREG | (entry.Permissions() & 0100) | 0600;

		Node* node = NULL;
		std::map<std::string, ino_t>::iterator found
			= parent->byName.find(name);
		if (found != parent->byName.end()) {
			// A folder the archive named after what is in it, or the same
			// name twice: the last one is what an unzip would leave.
			node = node_for(volume, found->second);
			if (node == NULL)
				continue;
			if (S_ISDIR(node->mode) != entry.IsDirectory())
				continue;
			node->mode = mode;
		} else {
			node = new_node(volume, parent->id, name, mode);
			if (node == NULL)
				return B_NO_MEMORY;
		}
		node->entry = entry.Index();
		node->size = entry.IsFile() || entry.IsSymLink() ? entry.Size() : 0;
		if (entry.ModificationTime() != 0)
			node->modified = entry.ModificationTime();
	}
	root->mode = S_IFDIR | 0700;
	return B_OK;
}


// #pragma mark - Permissions


static bool
allowed(Volume* volume, Node* node, int mode)
{
	uid_t user;
	gid_t group;
	if (!archivefs_caller(&user, &group))
		return false;
	if (user == 0)
		return true;
	mode_t bits;
	if (user == volume->owner)
		bits = (node->mode >> 6) & 7;
	else if (group == volume->group)
		bits = (node->mode >> 3) & 7;
	else
		bits = node->mode & 7;
	return (bits & mode) == (mode_t)mode;
}


// #pragma mark - Volume


// Gives up uid 0 for the person's uid, gid and groups, once for this
// server. A server that already runs as someone else refuses.
static status_t
become(uid_t owner, gid_t group)
{
	if (geteuid() != 0)
		return geteuid() == owner ? B_OK : B_NOT_ALLOWED;
	if (owner == 0)
		return B_OK;
	gid_t groups[NGROUPS_MAX];
	int count = NGROUPS_MAX;
	struct passwd* entry = getpwuid(owner);
	if (entry == NULL
		|| getgrouplist(entry->pw_name, group, groups, &count) < 0) {
		groups[0] = group;
		count = 1;
	}
	if (setgroups(count, groups) != 0 || setgid(group) != 0
		|| setuid(owner) != 0 || geteuid() != owner || getuid() != owner)
		return B_NOT_ALLOWED;
	return B_OK;
}


static status_t
archivefs_mount(fs_volume* fsVolume, const char* device, uint32 flags,
	const char* args, ino_t* _rootID)
{
	(void)device;
	if (args == NULL)
		return B_BAD_VALUE;
	(void)flags;
		// read-only, whatever the flags say
	init_ops();

	unsigned int owner;
	unsigned int group;
	long long archiveDevice;
	long long archiveNode;
	int consumed = 0;
	if (sscanf(args, "%u %u %lld %lld %n", &owner, &group, &archiveDevice,
			&archiveNode, &consumed) < 4
		|| consumed <= 0 || args[consumed] != '/')
		return B_BAD_VALUE;
	const char* path = args + consumed;

	Volume* volume = new(std::nothrow) Volume;
	if (volume == NULL)
		return B_NO_MEMORY;
	volume->fsVolume = fsVolume;
	volume->owner = owner;
	volume->group = group;
	pthread_mutex_init(&volume->lock, NULL);
	pthread_mutex_init(&volume->archiveLock, NULL);
	pthread_cond_init(&volume->loaded, NULL);

	// From here on as the person: this server is theirs alone
	// ("archivefs:<uid>").
	status_t dropped = become(owner, group);
	if (dropped != B_OK) {
		destroy_locks(volume);
		delete volume;
		return dropped;
	}

	// The file the mount server checked for this person, and not one that
	// took its place since: the same node, opened without following a
	// link at the end.
	struct stat st;
	ArchiveFileIO* file = NULL;
	int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (fd >= 0 && (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)
			|| st.st_dev != (dev_t)archiveDevice
			|| st.st_ino != (ino_t)archiveNode)) {
		close(fd);
		fd = -1;
	}
	if (fd >= 0) {
		file = new(std::nothrow) ArchiveFileIO(fd, st.st_size);
		if (file == NULL)
			close(fd);
	}
	if (file == NULL) {
		destroy_locks(volume);
		delete volume;
		return B_ENTRY_NOT_FOUND;
	}
	volume->archiveSize = st.st_size;
	volume->archiveTime = st.st_mtime;
	const char* leaf = strrchr(path, '/');
	volume->name = leaf != NULL ? leaf + 1 : path;

	status_t status = volume->archive.SetTo(file);
	if (status == B_OK)
		status = build_tree(volume);
	if (status != B_OK) {
		for (size_t i = 0; i < volume->nodes.size(); i++)
			delete volume->nodes[i];
		destroy_locks(volume);
		delete volume;
		return status;
	}

	fsVolume->private_volume = volume;
	fsVolume->ops = &sVolumeOps;

	Node* root = node_for(volume, kRootID);
	status = publish_vnode(fsVolume, kRootID, root, &sVnodeOps,
		root->mode & S_IFMT, 0);
	if (status != B_OK) {
		for (size_t i = 0; i < volume->nodes.size(); i++)
			delete volume->nodes[i];
		destroy_locks(volume);
		delete volume;
		return status;
	}
	*_rootID = kRootID;
	return B_OK;
}


static status_t
archivefs_unmount(fs_volume* fsVolume)
{
	Volume* volume = (Volume*)fsVolume->private_volume;
	for (size_t i = 0; i < volume->nodes.size(); i++) {
		delete volume->nodes[i]->data;
		delete volume->nodes[i];
	}
	volume->archive.Unset();
	destroy_locks(volume);
	delete volume;
	return B_OK;
}


static status_t
archivefs_read_fs_info(fs_volume* fsVolume, struct fs_info* info)
{
	Volume* volume = (Volume*)fsVolume->private_volume;
	info->flags = B_FS_IS_READONLY | B_FS_IS_PERSISTENT | B_FS_HAS_ATTR
		| B_FS_HAS_MIME;
	info->block_size = 4096;
	info->io_size = 65536;
	info->total_blocks = (volume->archiveSize + 4095) / 4096;
	info->free_blocks = 0;
	info->total_nodes = volume->nodes.size();
	info->free_nodes = 0;
	strlcpy(info->device_name, "archivefs", sizeof(info->device_name));
	strlcpy(info->volume_name, volume->name.c_str(),
		sizeof(info->volume_name));
	return B_OK;
}


static status_t
archivefs_get_vnode(fs_volume* fsVolume, ino_t id, fs_vnode* vnode,
	int* _type, uint32* _flags, bool reenter)
{
	(void)reenter;
	Volume* volume = (Volume*)fsVolume->private_volume;
	Locker locker(volume);
	Node* node = node_for(volume, id);
	if (node == NULL)
		return B_ENTRY_NOT_FOUND;
	vnode->private_node = node;
	vnode->ops = &sVnodeOps;
	*_type = node->mode & S_IFMT;
	*_flags = 0;
	return B_OK;
}


// #pragma mark - Nodes


static status_t
archivefs_lookup(fs_volume* fsVolume, fs_vnode* dir, const char* name,
	ino_t* _id)
{
	Volume* volume = (Volume*)fsVolume->private_volume;
	Node* directory = (Node*)dir->private_node;
	ino_t id;
	{
		Locker locker(volume);
		if (!S_ISDIR(directory->mode))
			return B_NOT_A_DIRECTORY;
		if (!allowed(volume, directory, X_OK))
			return B_PERMISSION_DENIED;
		if (strcmp(name, ".") == 0)
			id = directory->id;
		else if (strcmp(name, "..") == 0)
			id = directory->parent;
		else {
			std::map<std::string, ino_t>::iterator found
				= directory->byName.find(name);
			if (found == directory->byName.end())
				return B_ENTRY_NOT_FOUND;
			id = found->second;
		}
	}
	status_t status = get_vnode(fsVolume, id, NULL);
	if (status != B_OK)
		return status;
	*_id = id;
	return B_OK;
}


static status_t
archivefs_get_vnode_name(fs_volume* fsVolume, fs_vnode* vnode, char* buffer,
	size_t bufferSize)
{
	(void)fsVolume;
	Node* node = (Node*)vnode->private_node;
	if (strlcpy(buffer, node->name.c_str(), bufferSize) >= bufferSize)
		return B_BUFFER_OVERFLOW;
	return B_OK;
}


static status_t
archivefs_put_vnode(fs_volume* fsVolume, fs_vnode* vnode, bool reenter)
{
	(void)fsVolume;
	(void)vnode;
	(void)reenter;
	return B_OK;
}


static status_t
archivefs_access(fs_volume* fsVolume, fs_vnode* vnode, int mode)
{
	Volume* volume = (Volume*)fsVolume->private_volume;
	Node* node = (Node*)vnode->private_node;
	if ((mode & W_OK) != 0)
		return B_READ_ONLY_DEVICE;
	Locker locker(volume);
	return allowed(volume, node, mode) ? B_OK : B_PERMISSION_DENIED;
}


static status_t
archivefs_read_stat(fs_volume* fsVolume, fs_vnode* vnode, struct stat* st)
{
	Volume* volume = (Volume*)fsVolume->private_volume;
	Node* node = (Node*)vnode->private_node;
	Locker locker(volume);
	memset(st, 0, sizeof(*st));
	st->st_dev = fsVolume->id;
	st->st_ino = node->id;
	st->st_mode = node->mode;
	st->st_nlink = S_ISDIR(node->mode) ? 2 : 1;
	st->st_uid = volume->owner;
	st->st_gid = volume->group;
	st->st_size = node->size;
	st->st_blksize = 65536;
	st->st_blocks = (node->size + 511) / 512;
	st->st_mtim.tv_sec = node->modified;
	st->st_atim.tv_sec = node->modified;
	st->st_ctim.tv_sec = node->modified;
	st->st_crtim.tv_sec = node->modified;
	st->st_type = 0;
	return B_OK;
}


static status_t
archivefs_read_symlink(fs_volume* fsVolume, fs_vnode* vnode, char* buffer,
	size_t* _bufferSize)
{
	Volume* volume = (Volume*)fsVolume->private_volume;
	Node* node = (Node*)vnode->private_node;
	if (!S_ISLNK(node->mode))
		return B_BAD_VALUE;
	{
		Locker locker(volume);
		if (!allowed(volume, node_for(volume, node->parent), X_OK))
			return B_PERMISSION_DENIED;
	}
	char target[B_PATH_NAME_LENGTH];
	status_t status;
	{
		ArchiveLocker archiveLocker(volume);
		BArchiveEntry entry;
		status = volume->archive.GetEntryAt(node->entry, &entry);
		if (status == B_OK)
			status = entry.ReadLink(target, sizeof(target));
	}
	if (status != B_OK)
		return status;
	size_t length = strlen(target);
	memcpy(buffer, target, min_c(length, *_bufferSize));
	*_bufferSize = length;
	return B_OK;
}


// #pragma mark - Files


static status_t
archivefs_open(fs_volume* fsVolume, fs_vnode* vnode, int openMode,
	void** _cookie)
{
	Volume* volume = (Volume*)fsVolume->private_volume;
	Node* node = (Node*)vnode->private_node;
	if ((openMode & O_RWMASK) != O_RDONLY
		|| (openMode & (O_TRUNC | O_CREAT)) != 0)
		return B_READ_ONLY_DEVICE;

	pthread_mutex_lock(&volume->lock);
	if (!allowed(volume, node, R_OK)) {
		pthread_mutex_unlock(&volume->lock);
		return B_PERMISSION_DENIED;
	}
	// The volume lock is not held while the file is unpacked, which can
	// take long for a large file: stat, lookup and reading folders go on.
	// A second open of the same file waits for the first.
	while (S_ISREG(node->mode) && node->data == NULL) {
		if (node->loading) {
			pthread_cond_wait(&volume->loaded, &volume->lock);
			continue;
		}
		node->loading = true;
		pthread_mutex_unlock(&volume->lock);

		BPositionIO* data = NULL;
		status_t status;
		{
			ArchiveLocker archiveLocker(volume);
			BArchiveEntry entry;
			status = volume->archive.GetEntryAt(node->entry, &entry);
			if (status == B_OK)
				status = entry.GetData(&data);
		}

		pthread_mutex_lock(&volume->lock);
		node->loading = false;
		pthread_cond_broadcast(&volume->loaded);
		if (status != B_OK) {
			pthread_mutex_unlock(&volume->lock);
			delete data;
			return status;
		}
		node->data = data;
	}
	node->openCount++;
	pthread_mutex_unlock(&volume->lock);
	*_cookie = NULL;
	return B_OK;
}


static status_t
archivefs_close(fs_volume* fsVolume, fs_vnode* vnode, void* cookie)
{
	(void)fsVolume;
	(void)vnode;
	(void)cookie;
	return B_OK;
}


static status_t
archivefs_free_cookie(fs_volume* fsVolume, fs_vnode* vnode, void* cookie)
{
	(void)cookie;
	Volume* volume = (Volume*)fsVolume->private_volume;
	Node* node = (Node*)vnode->private_node;
	Locker locker(volume);
	if (node->openCount > 0 && --node->openCount == 0) {
		delete node->data;
		node->data = NULL;
	}
	return B_OK;
}


static status_t
archivefs_read(fs_volume* fsVolume, fs_vnode* vnode, void* cookie, off_t pos,
	void* buffer, size_t* _length)
{
	(void)fsVolume;
	(void)cookie;
	Node* node = (Node*)vnode->private_node;
	if (S_ISDIR(node->mode))
		return B_IS_A_DIRECTORY;
	if (pos < 0)
		return B_BAD_VALUE;
	// The data stays while the file is open, and reading it needs no lock.
	if (node->data == NULL || pos >= node->size) {
		*_length = 0;
		return B_OK;
	}
	if ((off_t)*_length > node->size - pos)
		*_length = node->size - pos;
	ssize_t done = node->data->ReadAt(pos, buffer, *_length);
	if (done < 0)
		return (status_t)done;
	*_length = done;
	return B_OK;
}


static status_t
archivefs_write(fs_volume* fsVolume, fs_vnode* vnode, void* cookie,
	off_t pos, const void* buffer, size_t* _length)
{
	(void)fsVolume;
	(void)vnode;
	(void)cookie;
	(void)pos;
	(void)buffer;
	*_length = 0;
	return B_READ_ONLY_DEVICE;
}


// #pragma mark - Folders


static status_t
archivefs_open_dir(fs_volume* fsVolume, fs_vnode* vnode, void** _cookie)
{
	Volume* volume = (Volume*)fsVolume->private_volume;
	Node* node = (Node*)vnode->private_node;
	if (!S_ISDIR(node->mode))
		return B_NOT_A_DIRECTORY;
	{
		Locker locker(volume);
		if (!allowed(volume, node, R_OK))
			return B_PERMISSION_DENIED;
	}
	DirCookie* cookie = new(std::nothrow) DirCookie;
	if (cookie == NULL)
		return B_NO_MEMORY;
	cookie->index = 0;
	*_cookie = cookie;
	return B_OK;
}


static status_t
archivefs_close_dir(fs_volume* fsVolume, fs_vnode* vnode, void* cookie)
{
	(void)fsVolume;
	(void)vnode;
	(void)cookie;
	return B_OK;
}


static status_t
archivefs_free_dir_cookie(fs_volume* fsVolume, fs_vnode* vnode, void* cookie)
{
	(void)fsVolume;
	(void)vnode;
	delete (DirCookie*)cookie;
	return B_OK;
}


static status_t
fill_dirent(fs_volume* fsVolume, ino_t parent, ino_t id, const char* name,
	struct dirent* buffer, size_t bufferSize)
{
	size_t length = strlen(name);
	size_t needed = offsetof(struct dirent, d_name) + length + 1;
	if (needed > bufferSize)
		return B_BUFFER_OVERFLOW;
	buffer->d_dev = fsVolume->id;
	buffer->d_pdev = fsVolume->id;
	buffer->d_ino = id;
	buffer->d_pino = parent;
	buffer->d_reclen = needed;
	memcpy(buffer->d_name, name, length + 1);
	return B_OK;
}


static status_t
archivefs_read_dir(fs_volume* fsVolume, fs_vnode* vnode, void* _cookie,
	struct dirent* buffer, size_t bufferSize, uint32* _num)
{
	Volume* volume = (Volume*)fsVolume->private_volume;
	Node* node = (Node*)vnode->private_node;
	DirCookie* cookie = (DirCookie*)_cookie;
	Locker locker(volume);

	// As many entries as fit, up to *_num: one call per entry made the
	// kernel ask userlandfs once for every file of the archive. Each entry
	// starts on an 8-byte boundary, as struct dirent needs.
	uint32 wanted = *_num;
	uint32 count = 0;
	size_t used = 0;
	while (count < wanted) {
		ino_t id;
		const char* name;
		if (cookie->index == 0) {
			id = node->id;
			name = ".";
		} else if (cookie->index == 1) {
			id = node->parent;
			name = "..";
		} else {
			size_t child = cookie->index - 2;
			if (child >= node->children.size())
				break;
			Node* childNode = node_for(volume, node->children[child]);
			if (childNode == NULL) {
				cookie->index++;
				continue;
			}
			id = childNode->id;
			name = childNode->name.c_str();
		}
		struct dirent* entry = (struct dirent*)((uint8*)buffer + used);
		status_t status = fill_dirent(fsVolume, node->id, id, name, entry,
			bufferSize - used);
		if (status != B_OK) {
			if (count == 0)
				return status;
			break;
		}
		size_t aligned = (entry->d_reclen + 7) & ~(size_t)7;
		if (aligned <= bufferSize - used)
			entry->d_reclen = aligned;
		used += entry->d_reclen;
		cookie->index++;
		count++;
		if (bufferSize - used < offsetof(struct dirent, d_name) + 2)
			break;
	}
	*_num = count;
	return B_OK;
}


static status_t
archivefs_rewind_dir(fs_volume* fsVolume, fs_vnode* vnode, void* cookie)
{
	(void)fsVolume;
	(void)vnode;
	((DirCookie*)cookie)->index = 0;
	return B_OK;
}


// #pragma mark - Attributes


// The type, by the name, as the registrar would guess it. It saves Tracker
// from sniffing every file and trying to write the type to a read-only
// volume.
//
// The guess asks the registrar, so it is made without the volume lock:
// call ensure_node_type() first, then node_type() under the lock.
static void
ensure_node_type(Volume* volume, Node* node)
{
	std::string name;
	{
		Locker locker(volume);
		if (node->typeKnown)
			return;
		if (!S_ISREG(node->mode)) {
			node->typeKnown = true;
			return;
		}
		name = node->name;
	}

	std::string guessed;
	BMimeType type;
	if (BMimeType::GuessMimeType(name.c_str(), &type) == B_OK
		&& type.Type() != NULL
		&& strcmp(type.Type(), B_FILE_MIME_TYPE) != 0) {
		guessed = type.Type();
	}

	Locker locker(volume);
	if (!node->typeKnown) {
		node->type = guessed;
		node->typeKnown = true;
	}
}


// Called with the volume lock, after ensure_node_type().
static const char*
node_type(Node* node)
{
	if (!node->typeKnown)
		return NULL;
	return node->type.empty() ? NULL : node->type.c_str();
}


static status_t
archivefs_open_attr_dir(fs_volume* fsVolume, fs_vnode* vnode, void** _cookie)
{
	Volume* volume = (Volume*)fsVolume->private_volume;
	Node* node = (Node*)vnode->private_node;
	{
		Locker locker(volume);
		if (!allowed(volume, node, R_OK))
			return B_PERMISSION_DENIED;
	}
	AttrDirCookie* cookie = new(std::nothrow) AttrDirCookie;
	if (cookie == NULL)
		return B_NO_MEMORY;
	cookie->index = 0;
	*_cookie = cookie;
	return B_OK;
}


static status_t
archivefs_close_attr_dir(fs_volume* fsVolume, fs_vnode* vnode, void* cookie)
{
	(void)fsVolume;
	(void)vnode;
	(void)cookie;
	return B_OK;
}


static status_t
archivefs_free_attr_dir_cookie(fs_volume* fsVolume, fs_vnode* vnode,
	void* cookie)
{
	(void)fsVolume;
	(void)vnode;
	delete (AttrDirCookie*)cookie;
	return B_OK;
}


static status_t
archivefs_read_attr_dir(fs_volume* fsVolume, fs_vnode* vnode, void* _cookie,
	struct dirent* buffer, size_t bufferSize, uint32* _num)
{
	Volume* volume = (Volume*)fsVolume->private_volume;
	Node* node = (Node*)vnode->private_node;
	AttrDirCookie* cookie = (AttrDirCookie*)_cookie;
	ensure_node_type(volume, node);
	Locker locker(volume);
	if (cookie->index > 0 || node_type(node) == NULL) {
		*_num = 0;
		return B_OK;
	}
	status_t status = fill_dirent(fsVolume, node->parent, node->id,
		kTypeAttribute, buffer, bufferSize);
	if (status != B_OK)
		return status;
	cookie->index++;
	*_num = 1;
	return B_OK;
}


static status_t
archivefs_rewind_attr_dir(fs_volume* fsVolume, fs_vnode* vnode, void* cookie)
{
	(void)fsVolume;
	(void)vnode;
	((AttrDirCookie*)cookie)->index = 0;
	return B_OK;
}


static status_t
archivefs_open_attr(fs_volume* fsVolume, fs_vnode* vnode, const char* name,
	int openMode, void** _cookie)
{
	Volume* volume = (Volume*)fsVolume->private_volume;
	Node* node = (Node*)vnode->private_node;
	if ((openMode & O_RWMASK) != O_RDONLY)
		return B_READ_ONLY_DEVICE;
	ensure_node_type(volume, node);
	Locker locker(volume);
	if (!allowed(volume, node, R_OK))
		return B_PERMISSION_DENIED;
	if (strcmp(name, kTypeAttribute) != 0 || node_type(node) == NULL)
		return B_ENTRY_NOT_FOUND;
	AttrCookie* cookie = new(std::nothrow) AttrCookie;
	if (cookie == NULL)
		return B_NO_MEMORY;
	cookie->type = true;
	*_cookie = cookie;
	return B_OK;
}


static status_t
archivefs_close_attr(fs_volume* fsVolume, fs_vnode* vnode, void* cookie)
{
	(void)fsVolume;
	(void)vnode;
	(void)cookie;
	return B_OK;
}


static status_t
archivefs_free_attr_cookie(fs_volume* fsVolume, fs_vnode* vnode,
	void* cookie)
{
	(void)fsVolume;
	(void)vnode;
	delete (AttrCookie*)cookie;
	return B_OK;
}


static status_t
archivefs_read_attr(fs_volume* fsVolume, fs_vnode* vnode, void* cookie,
	off_t pos, void* buffer, size_t* _length)
{
	(void)cookie;
	Volume* volume = (Volume*)fsVolume->private_volume;
	Node* node = (Node*)vnode->private_node;
	ensure_node_type(volume, node);
	Locker locker(volume);
	const char* type = node_type(node);
	if (type == NULL)
		return B_ENTRY_NOT_FOUND;
	size_t size = strlen(type) + 1;
	if (pos < 0 || (size_t)pos >= size) {
		*_length = 0;
		return B_OK;
	}
	size_t length = min_c(*_length, size - (size_t)pos);
	memcpy(buffer, type + pos, length);
	*_length = length;
	return B_OK;
}


static status_t
archivefs_read_attr_stat(fs_volume* fsVolume, fs_vnode* vnode, void* cookie,
	struct stat* st)
{
	(void)cookie;
	Volume* volume = (Volume*)fsVolume->private_volume;
	Node* node = (Node*)vnode->private_node;
	ensure_node_type(volume, node);
	Locker locker(volume);
	const char* type = node_type(node);
	if (type == NULL)
		return B_ENTRY_NOT_FOUND;
	memset(st, 0, sizeof(*st));
	st->st_type = B_MIME_STRING_TYPE;
	st->st_size = strlen(type) + 1;
	return B_OK;
}


// #pragma mark - Module


static void
init_ops()
{
	static pthread_once_t sOnce = PTHREAD_ONCE_INIT;
	pthread_once(&sOnce, &init_ops_once);
}


static void
init_ops_once()
{
	memset(&sVolumeOps, 0, sizeof(sVolumeOps));
	sVolumeOps.unmount = &archivefs_unmount;
	sVolumeOps.read_fs_info = &archivefs_read_fs_info;
	sVolumeOps.get_vnode = &archivefs_get_vnode;

	memset(&sVnodeOps, 0, sizeof(sVnodeOps));
	sVnodeOps.lookup = &archivefs_lookup;
	sVnodeOps.get_vnode_name = &archivefs_get_vnode_name;
	sVnodeOps.put_vnode = &archivefs_put_vnode;
	sVnodeOps.read_symlink = &archivefs_read_symlink;
	sVnodeOps.access = &archivefs_access;
	sVnodeOps.read_stat = &archivefs_read_stat;
	sVnodeOps.open = &archivefs_open;
	sVnodeOps.close = &archivefs_close;
	sVnodeOps.free_cookie = &archivefs_free_cookie;
	sVnodeOps.read = &archivefs_read;
	sVnodeOps.write = &archivefs_write;
	sVnodeOps.open_dir = &archivefs_open_dir;
	sVnodeOps.close_dir = &archivefs_close_dir;
	sVnodeOps.free_dir_cookie = &archivefs_free_dir_cookie;
	sVnodeOps.read_dir = &archivefs_read_dir;
	sVnodeOps.rewind_dir = &archivefs_rewind_dir;
	sVnodeOps.open_attr_dir = &archivefs_open_attr_dir;
	sVnodeOps.close_attr_dir = &archivefs_close_attr_dir;
	sVnodeOps.free_attr_dir_cookie = &archivefs_free_attr_dir_cookie;
	sVnodeOps.read_attr_dir = &archivefs_read_attr_dir;
	sVnodeOps.rewind_attr_dir = &archivefs_rewind_attr_dir;
	sVnodeOps.open_attr = &archivefs_open_attr;
	sVnodeOps.close_attr = &archivefs_close_attr;
	sVnodeOps.free_attr_cookie = &archivefs_free_attr_cookie;
	sVnodeOps.read_attr = &archivefs_read_attr;
	sVnodeOps.read_attr_stat = &archivefs_read_attr_stat;
}


static status_t
archivefs_std_ops(int32 op, ...)
{
	switch (op) {
		case B_MODULE_INIT:
			init_ops();
			return B_OK;

		case B_MODULE_UNINIT:
			return B_OK;

		default:
			return B_ERROR;
	}
}


static file_system_module_info sArchiveFileSystem = {
	{
		"file_systems/archivefs/v1",
		0,
		archivefs_std_ops,
	},
	"archivefs",			// short_name
	"Archive",				// pretty_name
	0,						// DDM flags

	NULL,	// identify_partition
	NULL,	// scan_partition
	NULL,	// free_identify_partition_cookie
	NULL,	// free_partition_content_cookie

	&archivefs_mount,
};


extern "C" {
module_info* modules[] = {
	(module_info*)&sArchiveFileSystem,
	NULL,
};
}
