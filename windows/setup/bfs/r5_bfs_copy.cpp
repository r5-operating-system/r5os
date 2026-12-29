/*
 * SPDX-FileCopyrightText: 2007-2008 Ingo Weinhold, ingo_weinhold@gmx.de
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	r5-bfs-copy: the first step of R5 Setup for Windows (docs/design/
	WINDOWS-SETUP.md, section 5). It runs Haiku's BFS add-on inside
	fs_shell on Windows, mounts two BFS volumes at once, and copies one into
	the other with Haiku's own copier (fs_shell's command_cp, attributes
	included), then puts back owner, group, mode and times, and compares
	the two volumes: every directory, file, link and attribute.

	r5-bfs-copy [--install <login> <real name>] <source> <target file>
		<size in MiB>
	r5-bfs-copy [--install <login> <real name>] <source>
		\\.\PhysicalDriveN <offset> <size>

	--install does what the installer does to R5's partition: the copy
	with the installer's rules (distro/installcore/R5CopyRules.h), the
	account with the password read from standard input
	(R5InstallAccount.h, R5InstallHash.h), and the finish. The comparison
	then expects exactly those differences, and checks the account and its
	password hash on the disk.

	<source> is an R5 image (the anyboot image: its BFS partition is found
	in the MBR) or a bare BFS volume. The target is a new file of that size,
	or the partition of a disk from <offset> for <size> bytes (both whole
	sectors); nothing outside it is read or written (win_disk.cpp). It
	becomes a BFS volume named "R5" with a block size of 2048 (4096 on
	a disk with sectors of 4096 bytes), as the installer makes
	R5's partition (PartitionTools.cpp, r5_bfs_parameters()).

	After the copy the target is unmounted and mounted again read-only;
	the comparison and BFS's own check (bfs_check.cpp) then read what is
	on the disk, not what is still in the block cache.

	init_kernel() follows fssh.cpp's.
*/


#include "compatibility.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bfs_check.h"
#include "command_cp.h"
#include "driver_settings.h"
#include "fd.h"
#include "fssh_dirent.h"
#include "fssh_errno.h"
#include "fssh_errors.h"
#include "fssh_fcntl.h"
#include "fssh_fs_attr.h"
#include "fssh_fs_info.h"
#include "fssh_fs_volume.h"
#include "fssh_module.h"
#include "fssh_node_monitor.h"
#include "fssh_stat.h"
#include "fssh_string.h"
#include "module.h"
#include "partition_support.h"
#include "syscalls.h"
#include "vfs.h"

#include <time.h>

#include <string>
#include <vector>

#include "R5CopyRules.h"
#include "R5InstallAccount.h"
#include "R5InstallHash.h"
#include "R5InstallLayout.h"
#include "R5SetupChoices.h"


extern fssh_module_info* modules[];
extern fssh_file_system_module_info gRootFileSystem;

extern "C" int r5_win_create_image(const char* path, int64_t size);
extern "C" int r5_win_set_disk_window(const char* path, int64_t start,
	int64_t end);
extern "C" int r5_win_disk_guard_test(const char* path);
extern "C" uint32_t r5_win_disk_sector_size(void);


using namespace FSShell;


// File-local, also the types: R5Setup.exe links every tool into one program
// (app/Tools.cpp), where two tools' types of the same name must not meet.
namespace {


static const char* kSourceMount = "/source";
static const char* kTargetMount = "/target";
static const uint8_t kMBRTypeBFS = 0xeb;
static const int kCopyChunk = 256 * 1024;


struct Counts {
	Counts()
		:
		directories(0),
		files(0),
		links(0),
		attributes(0),
		bytes(0),
		fixed(0),
		problems(0)
	{
	}

	int64_t	directories;
	int64_t	files;
	int64_t	links;
	int64_t	attributes;
	int64_t	bytes;
	int64_t	fixed;
	int64_t	problems;
};


static fssh_status_t
init_kernel()
{
	fssh_status_t error = module_init(NULL);
	if (error != FSSH_B_OK) {
		fprintf(stderr, "module_init() failed: %s\n", fssh_strerror(error));
		return error;
	}

	error = driver_settings_init();
	if (error != FSSH_B_OK) {
		fprintf(stderr, "driver settings: %s\n", fssh_strerror(error));
		return error;
	}

	register_builtin_module(&gRootFileSystem.info);
	for (int i = 0; modules[i] != NULL; i++)
		register_builtin_module(modules[i]);

	error = vfs_init(NULL);
	if (error != FSSH_B_OK) {
		fprintf(stderr, "vfs_init() failed: %s\n", fssh_strerror(error));
		return error;
	}

	gKernelIOContext = (io_context*)vfs_new_io_context(NULL);
	if (gKernelIOContext == NULL) {
		fprintf(stderr, "creating the IO context failed\n");
		return FSSH_B_NO_MEMORY;
	}

	fssh_dev_t rootDevice = _kern_mount("/", NULL, "rootfs", 0, NULL, 0);
	if (rootDevice < 0) {
		fprintf(stderr, "mounting rootfs failed: %s\n",
			fssh_strerror(rootDevice));
		return rootDevice;
	}

	error = _kern_setcwd(-1, "/");
	if (error == FSSH_B_OK)
		error = _kern_create_dir(-1, kSourceMount, 0775);
	if (error == FSSH_B_OK)
		error = _kern_create_dir(-1, kTargetMount, 0775);
	if (error != FSSH_B_OK)
		fprintf(stderr, "making the mount points failed: %s\n",
			fssh_strerror(error));
	return error;
}


/*!	Finds the BFS partition of an anyboot image in its MBR. Without one the
	whole file is the volume.
*/
static void
find_bfs_partition(const char* path, int64_t& start, int64_t& end)
{
	start = 0;
	end = -1;

	FILE* file = fopen(path, "rb");
	if (file == NULL)
		return;

	uint8_t sector[512];
	size_t bytesRead = fread(sector, 1, sizeof(sector), file);
	fclose(file);
	if (bytesRead != sizeof(sector) || sector[510] != 0x55
		|| sector[511] != 0xaa) {
		return;
	}

	for (int i = 0; i < 4; i++) {
		const uint8_t* entry = sector + 446 + i * 16;
		if (entry[4] != kMBRTypeBFS)
			continue;

		uint32_t firstSector = entry[8] | (entry[9] << 8) | (entry[10] << 16)
			| ((uint32_t)entry[11] << 24);
		uint32_t sectorCount = entry[12] | (entry[13] << 8)
			| (entry[14] << 16) | ((uint32_t)entry[15] << 24);
		start = (int64_t)firstSector * 512;
		end = start + (int64_t)sectorCount * 512;
		printf("BFS partition in the MBR: entry %d, bytes %lld to %lld\n", i,
			(long long)start, (long long)end);
		return;
	}
}


static void
problem(Counts& counts, const char* path, const char* what)
{
	counts.problems++;
	if (counts.problems <= 50)
		fprintf(stderr, "DIFFERENT: %s: %s\n", path, what);
}


static bool
same_contents(int sourceFD, int targetFD, fssh_off_t size, char* bufferA,
	char* bufferB)
{
	for (fssh_off_t pos = 0; pos < size; pos += kCopyChunk) {
		fssh_size_t chunk = size - pos < kCopyChunk
			? (fssh_size_t)(size - pos) : kCopyChunk;
		if (_kern_read(sourceFD, pos, bufferA, chunk) != (fssh_ssize_t)chunk
			|| _kern_read(targetFD, pos, bufferB, chunk)
				!= (fssh_ssize_t)chunk
			|| memcmp(bufferA, bufferB, chunk) != 0) {
			return false;
		}
	}

	return true;
}


static fssh_status_t
attribute_info(int fd, const char* name, fssh_attr_info& info)
{
	int attrFD = _kern_open_attr(fd, name, FSSH_O_RDONLY);
	if (attrFD < 0)
		return attrFD;

	struct fssh_stat st;
	fssh_status_t error = _kern_read_stat(attrFD, NULL, false, &st,
		sizeof(st));
	if (error == FSSH_B_OK) {
		info.type = st.fssh_st_type;
		info.size = st.fssh_st_size;
	}
	_kern_close(attrFD);
	return error;
}


static fssh_ssize_t
read_attribute(int fd, const char* name, void* buffer, fssh_size_t size)
{
	int attrFD = _kern_open_attr(fd, name, FSSH_O_RDONLY);
	if (attrFD < 0)
		return attrFD;

	fssh_ssize_t bytesRead = _kern_read(attrFD, 0, buffer, size);
	_kern_close(attrFD);
	return bytesRead;
}


static int
count_attributes(int fd)
{
	int dirFD = _kern_open_attr_dir(fd, NULL);
	if (dirFD < 0)
		return -1;

	char entryBuffer[sizeof(struct fssh_dirent) + FSSH_B_ATTR_NAME_LENGTH];
	struct fssh_dirent* entry = (struct fssh_dirent*)entryBuffer;
	int count = 0;
	while (_kern_read_dir(dirFD, entry, sizeof(entryBuffer), 1) == 1)
		count++;
	_kern_close(dirFD);
	return count;
}


static void
compare_attributes(const char* sourcePath, const char* targetPath,
	Counts& counts, char* bufferA, char* bufferB)
{
	int sourceFD = _kern_open(-1, sourcePath,
		FSSH_O_RDONLY | FSSH_O_NOTRAVERSE, 0);
	int targetFD = _kern_open(-1, targetPath,
		FSSH_O_RDONLY | FSSH_O_NOTRAVERSE, 0);
	if (sourceFD < 0 || targetFD < 0) {
		problem(counts, sourcePath, "cannot open for the attributes");
		if (sourceFD >= 0)
			_kern_close(sourceFD);
		if (targetFD >= 0)
			_kern_close(targetFD);
		return;
	}

	int dirFD = _kern_open_attr_dir(sourceFD, NULL);
	if (dirFD >= 0) {
		char entryBuffer[sizeof(struct fssh_dirent)
			+ FSSH_B_ATTR_NAME_LENGTH];
		struct fssh_dirent* entry = (struct fssh_dirent*)entryBuffer;
		while (_kern_read_dir(dirFD, entry, sizeof(entryBuffer), 1) == 1) {
			// Every volume has an identity of its own.
			if (strcmp(sourcePath, kSourceMount) == 0
				&& strcmp(entry->d_name, "be:volume_id") == 0) {
				continue;
			}
			counts.attributes++;
			fssh_attr_info sourceInfo;
			fssh_attr_info targetInfo;
			if (attribute_info(sourceFD, entry->d_name, sourceInfo)
					!= FSSH_B_OK) {
				problem(counts, sourcePath, "cannot read an attribute");
				continue;
			}
			if (attribute_info(targetFD, entry->d_name, targetInfo)
					!= FSSH_B_OK
				|| sourceInfo.type != targetInfo.type
				|| sourceInfo.size != targetInfo.size) {
				problem(counts, targetPath, entry->d_name);
				continue;
			}

			// Attributes are small; a larger one is compared by type and
			// size only.
			if (sourceInfo.size > kCopyChunk)
				continue;
			fssh_ssize_t sizeA = read_attribute(sourceFD, entry->d_name,
				bufferA, (fssh_size_t)sourceInfo.size);
			fssh_ssize_t sizeB = read_attribute(targetFD, entry->d_name,
				bufferB, (fssh_size_t)targetInfo.size);
			if (sizeA < 0 || sizeA != sizeB
				|| memcmp(bufferA, bufferB, (size_t)sizeA) != 0) {
				problem(counts, targetPath, entry->d_name);
			}
		}
		_kern_close(dirFD);
	}

	if (count_attributes(sourceFD) != count_attributes(targetFD))
		problem(counts, targetPath, "a different number of attributes");

	_kern_close(sourceFD);
	_kern_close(targetFD);
}


// #pragma mark - install (docs/design/WINDOWS-SETUP.md, section 5)


/*!	The install: what the installer does to R5's partition after the
	format (WorkerThread::_InstallOnto()): the copy with its rules
	(R5CopyRules, EntryFilter), the account (R5InstallAccount,
	kMsgSudoInstallAccount) and the finish (_LaunchFinishScript()). Without
	--install the medium is copied whole.
*/
struct Install {
	Install()
		:
		active(false),
		recovery(false),
		location(false),
		leftOut(0)
	{
	}

	bool			active;
	bool			recovery;	// the recovery partition: no account
	bool			location;	// --location: Windows' choices
	std::string		timeZone;
	std::string		keymap;
	std::string		language;
	// What write_location() added, and the folders it wrote into, as paths
	// of the medium (home/users/user for the login's home).
	std::vector<std::string> added;
	std::vector<std::string> touched;
	R5CopyRules		rules;
	std::string		login;
	std::string		realName;
	std::string		password;
	int64_t			leftOut;
};

static Install sInstall;

static const char* kFirstBootPath
	= "system/packages/administrative/FirstBootProcessingNeeded";
static const char* kFirstBootText = "First Boot written by Installer.\n";


static void
wipe_string(std::string& text)
{
	if (!text.empty()) {
		volatile char* bytes = &text[0];
		for (size_t i = 0; i < text.size(); i++)
			bytes[i] = 0;
	}
	text.clear();
}


/*!	The path below the mount point, without a leading slash; "" for the
	root.
*/
static std::string
relative_path(const char* path)
{
	const char* rest = path;
	if (strncmp(path, kSourceMount, strlen(kSourceMount)) == 0)
		rest = path + strlen(kSourceMount);
	else if (strncmp(path, kTargetMount, strlen(kTargetMount)) == 0)
		rest = path + strlen(kTargetMount);
	if (rest[0] == '/')
		rest++;
	return rest;
}


static bool
is_account_file(const std::string& path)
{
	return path == R5_INSTALL_PASSWD_PATH || path == R5_INSTALL_GROUP_PATH
		|| path == R5_INSTALL_SHADOW_PATH
		|| (sInstall.recovery && path == R5_RECOVERY_SERVICES_PATH);
}


static bool
contains(const std::vector<std::string>& list, const std::string& value)
{
	for (size_t i = 0; i < list.size(); i++) {
		if (list[i] == value)
			return true;
	}
	return false;
}


static bool
read_text(const char* path, std::string& text)
{
	text.clear();
	int fd = _kern_open(-1, path, FSSH_O_RDONLY | FSSH_O_NOTRAVERSE, 0);
	if (fd < 0)
		return false;
	char buffer[4096];
	fssh_off_t pos = 0;
	fssh_ssize_t bytesRead;
	while ((bytesRead = _kern_read(fd, pos, buffer, sizeof(buffer))) > 0) {
		text.append(buffer, (size_t)bytesRead);
		pos += bytesRead;
	}
	// The file may be the shadow file; the compiler may leave out a memset()
	// of a buffer that is not used again.
	volatile char* bytes = buffer;
	for (size_t i = 0; i < sizeof(buffer); i++)
		bytes[i] = 0;
	_kern_close(fd);
	return bytesRead == 0;
}


static bool
static_dns(void* cookie)
{
	std::string text;
	if (!read_text((const char*)cookie, text))
		return false;
	R5Lines lines;
	r5_install_split_lines(text, lines);
	for (size_t i = 0; i < lines.size(); i++) {
		if (lines[i].compare(0, 17, "# Static DNS Only") == 0)
			return true;
	}
	return false;
}


/*!	Whether the install copies \a path (on the source) per the installer's
	rules. Always true without --install.
*/
static bool
should_copy(const char* path, const struct fssh_stat& st,
	const char** _reason = NULL)
{
	if (!sInstall.active)
		return true;
	std::string relative = relative_path(path);
	if (relative.empty())
		return true;

	r5_copy_entry_type type = R5_COPY_SPECIAL;
	if (FSSH_S_ISREG(st.fssh_st_mode))
		type = R5_COPY_FILE;
	else if (FSSH_S_ISDIR(st.fssh_st_mode))
		type = R5_COPY_DIRECTORY;
	else if (FSSH_S_ISLNK(st.fssh_st_mode))
		type = R5_COPY_LINK;

	char link[FSSH_B_PATH_NAME_LENGTH] = "";
	if (type == R5_COPY_LINK) {
		fssh_size_t size = sizeof(link) - 1;
		if (_kern_read_link(-1, path, link, &size) == FSSH_B_OK)
			link[size] = '\0';
		else
			link[0] = '\0';
	}
	return sInstall.rules.ShouldCopy(relative.c_str(), type,
		type == R5_COPY_LINK ? link : NULL, static_dns, (void*)path,
		_reason);
}


/*!	The target's name of a path: the image's home has the new login. */
static std::string
target_name(const std::string& relative, const char* name)
{
	if (sInstall.active && !sInstall.login.empty()
		&& relative == R5_INSTALL_USERS_PATH "/" R5_INSTALL_IMAGE_ACCOUNT) {
		return sInstall.login;
	}
	return name;
}


static fssh_status_t
copy_attributes(int sourceFD, int targetFD, bool volumeRoot, char* buffer)
{
	int dirFD = _kern_open_attr_dir(sourceFD, NULL);
	if (dirFD < 0)
		return dirFD;

	fssh_status_t result = FSSH_B_OK;
	char entryBuffer[sizeof(struct fssh_dirent) + FSSH_B_ATTR_NAME_LENGTH];
	struct fssh_dirent* entry = (struct fssh_dirent*)entryBuffer;
	while (_kern_read_dir(dirFD, entry, sizeof(entryBuffer), 1) == 1) {
		// Every volume has an identity of its own.
		if (volumeRoot && strcmp(entry->d_name, "be:volume_id") == 0)
			continue;
		fssh_attr_info info;
		fssh_status_t error = attribute_info(sourceFD, entry->d_name, info);
		char* data = buffer;
		if (error == FSSH_B_OK && info.size > kCopyChunk) {
			data = (char*)malloc((size_t)info.size);
			if (data == NULL)
				error = FSSH_B_NO_MEMORY;
		}
		if (error == FSSH_B_OK) {
			fssh_ssize_t bytesRead = read_attribute(sourceFD, entry->d_name,
				data, (fssh_size_t)info.size);
			int attrFD = _kern_create_attr(targetFD, entry->d_name, info.type,
				FSSH_O_WRONLY | FSSH_O_TRUNC);
			if (bytesRead != (fssh_ssize_t)info.size)
				error = bytesRead < 0 ? bytesRead : FSSH_B_IO_ERROR;
			else if (attrFD < 0)
				error = attrFD;
			else if (_kern_write(attrFD, 0, data, (fssh_size_t)info.size)
					!= (fssh_ssize_t)info.size) {
				error = FSSH_B_IO_ERROR;
			}
			if (attrFD >= 0)
				_kern_close(attrFD);
		}
		if (data != buffer)
			free(data);
		if (error != FSSH_B_OK) {
			fprintf(stderr, "attribute %s: %s\n", entry->d_name,
				fssh_strerror(error));
			result = error;
		}
	}
	_kern_close(dirFD);
	return result;
}


static fssh_status_t
copy_attributes(const char* sourcePath, const char* targetPath,
	bool volumeRoot, char* buffer)
{
	int sourceFD = _kern_open(-1, sourcePath,
		FSSH_O_RDONLY | FSSH_O_NOTRAVERSE, 0);
	if (sourceFD < 0)
		return sourceFD;
	int targetFD = _kern_open(-1, targetPath,
		FSSH_O_RDONLY | FSSH_O_NOTRAVERSE, 0);
	if (targetFD < 0) {
		_kern_close(sourceFD);
		return targetFD;
	}
	fssh_status_t error = copy_attributes(sourceFD, targetFD, volumeRoot,
		buffer);
	_kern_close(sourceFD);
	_kern_close(targetFD);
	return error;
}


/*!	One file's data. The shadow file of an install is written with every
	empty password locked, so the disk never holds an account without
	one that opens without asking (installer security audit L6,
	r5_write_locked_shadow()).
*/
static fssh_status_t
copy_file_data(const char* sourcePath, const char* targetPath,
	const struct fssh_stat& st, char* buffer)
{
	int sourceFD = _kern_open(-1, sourcePath, FSSH_O_RDONLY, 0);
	if (sourceFD < 0)
		return sourceFD;
	int targetFD = _kern_open(-1, targetPath,
		FSSH_O_WRONLY | FSSH_O_CREAT | FSSH_O_EXCL, st.fssh_st_mode & 07777);
	if (targetFD < 0) {
		_kern_close(sourceFD);
		return targetFD;
	}

	fssh_status_t error = FSSH_B_OK;
	if (sInstall.active && !sInstall.recovery
		&& relative_path(sourcePath) == R5_INSTALL_SHADOW_PATH) {
		std::string text;
		if (!read_text(sourcePath, text))
			error = FSSH_B_IO_ERROR;
		R5Lines lines;
		r5_install_split_lines(text, lines);
		wipe_string(text);
		r5_install_lock_empty_lines(lines);
		text = r5_install_join_lines(lines);
		for (size_t i = 0; i < lines.size(); i++)
			wipe_string(lines[i]);
		if (error == FSSH_B_OK && _kern_write(targetFD, 0, text.data(),
				text.size()) != (fssh_ssize_t)text.size()) {
			error = FSSH_B_IO_ERROR;
		}
		wipe_string(text);
	} else {
		for (fssh_off_t pos = 0; error == FSSH_B_OK && pos < st.fssh_st_size;
				pos += kCopyChunk) {
			fssh_size_t chunk = st.fssh_st_size - pos < kCopyChunk
				? (fssh_size_t)(st.fssh_st_size - pos) : kCopyChunk;
			if (_kern_read(sourceFD, pos, buffer, chunk) != (fssh_ssize_t)chunk
				|| _kern_write(targetFD, pos, buffer, chunk)
					!= (fssh_ssize_t)chunk) {
				error = FSSH_B_IO_ERROR;
			}
		}
	}
	if (error == FSSH_B_OK)
		error = copy_attributes(sourceFD, targetFD, false, buffer);
	_kern_close(sourceFD);
	_kern_close(targetFD);
	return error;
}


/*!	The copy of an install, entry by entry with the installer's rules;
	data, links and attributes. Owner, mode and times follow in walk().
*/
static void
copy_tree(const char* sourcePath, const char* targetPath, Counts& counts,
	char* buffer)
{
	struct fssh_stat st;
	if (_kern_read_stat(-1, sourcePath, false, &st, sizeof(st))
			!= FSSH_B_OK) {
		problem(counts, sourcePath, "cannot read the source");
		return;
	}
	std::string relative = relative_path(sourcePath);
	const char* reason = NULL;
	if (!should_copy(sourcePath, st, &reason)) {
		printf("leaving out %s: %s\n", relative.c_str(), reason);
		sInstall.leftOut++;
		return;
	}

	fssh_status_t error = FSSH_B_OK;
	if (relative.empty())
		error = copy_attributes(sourcePath, targetPath, true, buffer);
	else if (FSSH_S_ISDIR(st.fssh_st_mode)) {
		error = _kern_create_dir(-1, targetPath, st.fssh_st_mode & 07777);
		if (error == FSSH_B_OK)
			error = copy_attributes(sourcePath, targetPath, false, buffer);
	} else if (FSSH_S_ISREG(st.fssh_st_mode))
		error = copy_file_data(sourcePath, targetPath, st, buffer);
	else if (FSSH_S_ISLNK(st.fssh_st_mode)) {
		char link[FSSH_B_PATH_NAME_LENGTH];
		fssh_size_t size = sizeof(link) - 1;
		error = _kern_read_link(-1, sourcePath, link, &size);
		if (error == FSSH_B_OK) {
			link[size] = '\0';
			error = _kern_create_symlink(-1, targetPath, link,
				st.fssh_st_mode & 07777);
		}
		if (error == FSSH_B_OK)
			error = copy_attributes(sourcePath, targetPath, false, buffer);
	}
	if (error != FSSH_B_OK) {
		problem(counts, targetPath, fssh_strerror(error));
		return;
	}
	if (!FSSH_S_ISDIR(st.fssh_st_mode))
		return;

	if (relative.empty())
		printf("Copying with the installer's rules\n");
	int dirFD = _kern_open_dir(-1, sourcePath);
	if (dirFD < 0) {
		problem(counts, sourcePath, "cannot open the directory");
		return;
	}
	char entryBuffer[sizeof(struct fssh_dirent) + FSSH_B_FILE_NAME_LENGTH];
	struct fssh_dirent* entry = (struct fssh_dirent*)entryBuffer;
	while (_kern_read_dir(dirFD, entry, sizeof(entryBuffer), 1) == 1) {
		if (strcmp(entry->d_name, ".") == 0
			|| strcmp(entry->d_name, "..") == 0) {
			continue;
		}
		std::string source = std::string(sourcePath) + "/" + entry->d_name;
		std::string target = std::string(targetPath) + "/" + entry->d_name;
		if (source.size() >= FSSH_B_PATH_NAME_LENGTH
			|| target.size() >= FSSH_B_PATH_NAME_LENGTH) {
			problem(counts, source.c_str(), "the path is too long");
			continue;
		}
		copy_tree(source.c_str(), target.c_str(), counts, buffer);
	}
	_kern_close(dirFD);
}


/*!	_CreateDefaultIndices() and _MirrorIndices(): the installer's indices
	and every index of the medium. With \a check, says whether the target
	has them all, with the same types.
*/
static bool
indices(fssh_dev_t source, fssh_dev_t target, bool check)
{
	struct IndexInfo {
		const char*	name;
		uint32_t	type;
	};
	static const IndexInfo kDefaultIndices[] = {
		{ "BEOS:APP_SIG", 'CSTR' },
		{ "BEOS:LOCALE_LANGUAGE", 'CSTR' },
		{ "BEOS:LOCALE_SIGNATURE", 'CSTR' },
		{ "_trk/qrylastchange", 'LONG' },
		{ "_trk/recentQuery", 'LONG' },
		{ "be:deskbar_item_status", 'CSTR' }
	};

	std::vector<IndexInfo> wanted(kDefaultIndices, kDefaultIndices
		+ sizeof(kDefaultIndices) / sizeof(kDefaultIndices[0]));
	std::vector<std::string> names;
	int dirFD = _kern_open_index_dir(source);
	if (dirFD >= 0) {
		char entryBuffer[sizeof(struct fssh_dirent) + FSSH_B_FILE_NAME_LENGTH];
		struct fssh_dirent* entry = (struct fssh_dirent*)entryBuffer;
		while (_kern_read_dir(dirFD, entry, sizeof(entryBuffer), 1) == 1)
			names.push_back(entry->d_name);
		_kern_close(dirFD);
	}
	std::vector<uint32_t> types;
	for (size_t i = 0; i < names.size(); i++) {
		struct fssh_stat st;
		types.push_back(_kern_read_index_stat(source, names[i].c_str(), &st)
			== FSSH_B_OK ? st.fssh_st_type : 0);
	}

	bool complete = true;
	size_t count = wanted.size() + names.size();
	for (size_t i = 0; i < count; i++) {
		const char* name = i < wanted.size() ? wanted[i].name
			: names[i - wanted.size()].c_str();
		uint32_t type = i < wanted.size() ? wanted[i].type
			: types[i - wanted.size()];
		if (strcmp(name, "name") == 0 || strcmp(name, "size") == 0
			|| strcmp(name, "last_modified") == 0 || type == 0) {
			continue;
		}
		if (check) {
			struct fssh_stat st;
			if (_kern_read_index_stat(target, name, &st) != FSSH_B_OK
				|| st.fssh_st_type != type) {
				fprintf(stderr, "DIFFERENT: index %s missing\n", name);
				complete = false;
			}
			continue;
		}
		fssh_status_t error = _kern_create_index(target, name, type, 0);
		if (error != FSSH_B_OK && error != FSSH_B_FILE_EXISTS) {
			fprintf(stderr, "index %s: %s\n", name, fssh_strerror(error));
			complete = false;
		}
	}
	if (!check) {
		printf("Indices: %zu of the installer, %zu of the medium\n",
			wanted.size(), names.size());
	}
	return complete;
}


/*!	A file under the target written whole, then renamed over the old one,
	owned by root (sudo_server's write_lines()).
*/
static fssh_status_t
write_text(const char* relative, const std::string& text, int mode)
{
	std::string path = std::string(kTargetMount) + "/" + relative;
	std::string temp = path + ".r5-installer";
	_kern_unlink(-1, temp.c_str());
	int fd = _kern_open(-1, temp.c_str(), FSSH_O_WRONLY | FSSH_O_CREAT
		| FSSH_O_EXCL | FSSH_O_NOTRAVERSE, mode);
	if (fd < 0)
		return fd;
	fssh_status_t error = FSSH_B_OK;
	if (_kern_write(fd, 0, text.data(), text.size())
			!= (fssh_ssize_t)text.size()) {
		error = FSSH_B_IO_ERROR;
	}
	// fs_shell has no fsync; the unmount at the end writes the cache out.
	_kern_close(fd);

	struct fssh_stat st;
	memset(&st, 0, sizeof(st));
	st.fssh_st_mode = mode;
	if (error == FSSH_B_OK) {
		error = _kern_write_stat(-1, temp.c_str(), false, &st, sizeof(st),
			FSSH_B_STAT_MODE | FSSH_B_STAT_UID | FSSH_B_STAT_GID);
	}
	if (error == FSSH_B_OK)
		error = _kern_rename(-1, temp.c_str(), -1, path.c_str());
	if (error != FSSH_B_OK)
		_kern_unlink(-1, temp.c_str());
	return error;
}


static bool
read_lines(const char* relative, R5Lines& lines, bool& exists)
{
	std::string path = std::string(kTargetMount) + "/" + relative;
	struct fssh_stat st;
	exists = _kern_read_stat(-1, path.c_str(), false, &st, sizeof(st))
		== FSSH_B_OK;
	lines.clear();
	if (!exists)
		return true;
	std::string text;
	if (!read_text(path.c_str(), text))
		return false;
	r5_install_split_lines(text, lines);
	wipe_string(text);
	return true;
}


static void
wipe_lines(R5Lines& lines)
{
	for (size_t i = 0; i < lines.size(); i++)
		wipe_string(lines[i]);
	lines.clear();
}


/*!	kMsgSudoInstallAccount on the target: the account files, then the
	image's home gets the new name; a folder with that name is set aside,
	never deleted (rename_image_home()).
*/
static int
create_account()
{
	R5Lines passwd;
	R5Lines group;
	R5Lines shadow;
	bool passwdExists;
	bool groupExists;
	bool shadowExists;
	if (!read_lines(R5_INSTALL_PASSWD_PATH, passwd, passwdExists)
		|| !read_lines(R5_INSTALL_GROUP_PATH, group, groupExists)
		|| !read_lines(R5_INSTALL_SHADOW_PATH, shadow, shadowExists)
		|| !passwdExists) {
		fprintf(stderr, "The account files of the new disk could not be "
			"read.\n");
		return 1;
	}

	uint8_t salt[R5_HASH_SALT_SIZE];
	std::string hash;
	if (r5_win_random(salt, sizeof(salt)) != 0
		|| r5_install_hash_password(sInstall.password.c_str(),
			sInstall.password.size(), salt, hash) != 0) {
		fprintf(stderr, "Could not encrypt the password.\n");
		return 1;
	}

	bool imageHome;
	std::string oldLogin;
	std::string error;
	int result = r5_install_account(passwd, group, shadow,
		sInstall.login.c_str(), sInstall.realName.c_str(), hash,
		(int32_t)(time(NULL) / 86400), imageHome, oldLogin, error);
	wipe_string(hash);
	if (result != 0) {
		fprintf(stderr, "%s\n", error.c_str());
		wipe_lines(shadow);
		return 1;
	}

	// The shadow file first: an account with a name but no password
	// would ask for a first password again, which is safe.
	std::string text = r5_install_join_lines(shadow);
	wipe_lines(shadow);
	fssh_status_t status = write_text(R5_INSTALL_SHADOW_PATH, text, 0600);
	wipe_string(text);
	if (status == FSSH_B_OK && !group.empty()) {
		status = write_text(R5_INSTALL_GROUP_PATH,
			r5_install_join_lines(group), 0644);
	}
	if (status == FSSH_B_OK) {
		status = write_text(R5_INSTALL_PASSWD_PATH,
			r5_install_join_lines(passwd), 0644);
	}
	if (status != FSSH_B_OK) {
		fprintf(stderr, "The account could not be written to the new disk: "
			"%s\n", fssh_strerror(status));
		return 1;
	}

	if (imageHome && sInstall.login != R5_INSTALL_IMAGE_ACCOUNT) {
		std::string users = std::string(kTargetMount) + "/"
			R5_INSTALL_USERS_PATH;
		std::string home = users + "/" + sInstall.login;
		struct fssh_stat st;
		if (_kern_read_stat(-1, home.c_str(), false, &st, sizeof(st))
				== FSSH_B_OK) {
			status = FSSH_B_FILE_EXISTS;
			for (int i = 1; i < 100 && status != FSSH_B_OK; i++) {
				char aside[64];
				snprintf(aside, sizeof(aside), "/.%s.old-%d",
					sInstall.login.c_str(), i);
				std::string asidePath = users + aside;
				if (_kern_read_stat(-1, asidePath.c_str(), false, &st,
						sizeof(st)) != FSSH_B_OK
					&& _kern_rename(-1, home.c_str(), -1, asidePath.c_str())
						== FSSH_B_OK) {
					status = FSSH_B_OK;
				}
			}
		}
		if (status == FSSH_B_OK) {
			status = _kern_rename(-1, (users + "/"
				R5_INSTALL_IMAGE_ACCOUNT).c_str(), -1, home.c_str());
		}
		if (status != FSSH_B_OK) {
			fprintf(stderr, "The home folder could not be given the new "
				"name: %s\n", fssh_strerror(status));
			return 1;
		}
	}
	printf("Account %s (was %s), home %s\n", sInstall.login.c_str(),
		oldLogin.c_str(), imageHome ? "renamed" : "kept");
	return 0;
}


/*!	_LaunchFinishScript(): the package daemon does its first-boot work on
	the copied packages.
*/
static int
finish_install()
{
	std::string cache = std::string(kTargetMount) + "/system/cache/tmp";
	std::string administrative = std::string(kTargetMount)
		+ "/system/packages/administrative";
	fssh_status_t error = _kern_create_dir(-1, cache.c_str(), 0755);
	if (error == FSSH_B_FILE_EXISTS)
		error = FSSH_B_OK;
	if (error == FSSH_B_OK) {
		error = _kern_create_dir(-1, administrative.c_str(), 0755);
		if (error == FSSH_B_FILE_EXISTS)
			error = FSSH_B_OK;
	}
	if (error == FSSH_B_OK)
		error = write_text(kFirstBootPath, kFirstBootText, 0644);
	if (error != FSSH_B_OK) {
		fprintf(stderr, "finishing failed: %s\n", fssh_strerror(error));
		return 1;
	}
	return 0;
}


static int
field_count(const std::string& line)
{
	int count = 1;
	for (size_t i = 0; i < line.size(); i++) {
		if (line[i] == ':')
			count++;
	}
	return count;
}


static std::string
field(const std::string& line, int index)
{
	std::string::size_type start = 0;
	for (int i = 0; i < index; i++) {
		start = line.find(':', start);
		if (start == std::string::npos)
			return std::string();
		start++;
	}
	std::string::size_type end = line.find(':', start);
	return line.substr(start, end == std::string::npos ? std::string::npos
		: end - start);
}


/*!	What the install wrote, read back from the disk: the account, its
	password, the home, the finish file.
*/
static bool
check_install(Counts& counts)
{
	R5Lines passwd;
	R5Lines group;
	R5Lines shadow;
	bool exists;
	read_lines(R5_INSTALL_PASSWD_PATH, passwd, exists);
	read_lines(R5_INSTALL_GROUP_PATH, group, exists);
	read_lines(R5_INSTALL_SHADOW_PATH, shadow, exists);
	const std::string& login = sInstall.login;
	std::string home = std::string(R5_INSTALL_USERS_PREFIX) + login;

	int accounts = 0;
	for (size_t i = 0; i < passwd.size(); i++) {
		std::string home5 = field(passwd[i], 5);
		if (field(passwd[i], 0) == login) {
			accounts++;
			if (field_count(passwd[i]) != 7 || field(passwd[i], 1) != "x"
				|| field(passwd[i], 4) != sInstall.realName
				|| home5 != home) {
				problem(counts, R5_INSTALL_PASSWD_PATH, "the account line");
			}
		} else if (home5.compare(0, strlen(R5_INSTALL_USERS_PREFIX),
				R5_INSTALL_USERS_PREFIX) == 0 || home5 == R5_INSTALL_USERS) {
			problem(counts, R5_INSTALL_PASSWD_PATH,
				"a person of the medium is still there");
		}
	}
	if (accounts != 1)
		problem(counts, R5_INSTALL_PASSWD_PATH, "not one account line");

	int passwords = 0;
	for (size_t i = 0; i < shadow.size(); i++) {
		std::string hash = field(shadow[i], 1);
		if (hash.empty())
			problem(counts, R5_INSTALL_SHADOW_PATH, "an empty password");
		if (field(shadow[i], 0) == login) {
			passwords++;
			if (!r5_install_check_password(sInstall.password.c_str(),
					sInstall.password.size(), hash)) {
				problem(counts, R5_INSTALL_SHADOW_PATH,
					"the password does not match its hash");
			}
		}
		wipe_string(hash);
	}
	if (passwords != 1)
		problem(counts, R5_INSTALL_SHADOW_PATH, "not one password line");
	wipe_lines(shadow);

	for (size_t i = 0; i < group.size(); i++) {
		std::string members = "," + field(group[i], 3) + ",";
		if (field(group[i], 0) == R5_INSTALL_IMAGE_ACCOUNT
			|| members.find("," R5_INSTALL_IMAGE_ACCOUNT ",")
				!= std::string::npos) {
			problem(counts, R5_INSTALL_GROUP_PATH, "the old name is there");
		}
	}

	struct fssh_stat st;
	std::string shadowPath = std::string(kTargetMount) + "/"
		R5_INSTALL_SHADOW_PATH;
	if (_kern_read_stat(-1, shadowPath.c_str(), false, &st, sizeof(st))
			!= FSSH_B_OK || (st.fssh_st_mode & 0777) != 0600
		|| st.fssh_st_uid != 0) {
		problem(counts, R5_INSTALL_SHADOW_PATH, "not 0600 for root");
	}
	std::string homePath = std::string(kTargetMount) + home.substr(5);
		// "/boot" off
	std::string oldHome = std::string(kTargetMount) + "/"
		R5_INSTALL_USERS_PATH "/" R5_INSTALL_IMAGE_ACCOUNT;
	if (_kern_read_stat(-1, homePath.c_str(), false, &st, sizeof(st))
			!= FSSH_B_OK || !FSSH_S_ISDIR(st.fssh_st_mode)) {
		problem(counts, homePath.c_str(), "the home is missing");
	}
	if (_kern_read_stat(-1, oldHome.c_str(), false, &st, sizeof(st))
			== FSSH_B_OK) {
		problem(counts, oldHome.c_str(), "the image's home is still there");
	}

	std::string firstBoot;
	if (!read_text((std::string(kTargetMount) + "/" + kFirstBootPath).c_str(),
			firstBoot) || firstBoot != kFirstBootText) {
		problem(counts, kFirstBootPath, "missing or different");
	}
	return counts.problems == 0;
}


/*!	Makes \a relative (a path on the new volume) and the folders on its way,
	remembering each as \a mediumPath's part (the same path on the medium).
	The two end the same and may start differently, also in length; what comes
	before the same end has no path on the medium.
*/
static fssh_status_t
make_folders(const std::string& relative, const std::string& mediumPath)
{
	std::string::size_type start = 0;
	while (start <= relative.size()) {
		std::string::size_type slash = relative.find('/', start);
		if (slash == std::string::npos)
			slash = relative.size();
		std::string part = relative.substr(0, slash);
		std::string::size_type rest = relative.size() - slash;
		std::string mediumPart;
		if (rest < mediumPath.size()
			&& mediumPath.compare(mediumPath.size() - rest, rest, relative,
				slash, rest) == 0) {
			mediumPart = mediumPath.substr(0, mediumPath.size() - rest);
		}
		std::string path = std::string(kTargetMount) + "/" + part;
		fssh_status_t error = _kern_create_dir(-1, path.c_str(), 0755);
		if (error == FSSH_B_OK && !mediumPart.empty()) {
			sInstall.added.push_back(mediumPart);
			std::string::size_type parent = mediumPart.rfind('/');
			sInstall.touched.push_back(parent == std::string::npos
				? std::string() : mediumPart.substr(0, parent));
		} else if (error != FSSH_B_OK && error != FSSH_B_FILE_EXISTS)
			return error;
		start = slash + 1;
	}
	return FSSH_B_OK;
}


static fssh_status_t
write_added(const std::string& relative, const std::string& mediumPath,
	const std::string& text, int mode)
{
	fssh_status_t error = write_text(relative.c_str(), text, mode);
	if (error == FSSH_B_OK) {
		sInstall.added.push_back(mediumPath);
		sInstall.touched.push_back(mediumPath.substr(0,
			mediumPath.rfind('/')));
	}
	return error;
}


static std::string
person_settings(const std::string& login)
{
	return std::string(R5_INSTALL_USERS_PATH) + "/" + login
		+ "/config/settings";
}


/*!	Location, keyboard and language (docs/design/WINDOWS-SETUP.md, S10):
	the hardware clock keeps local time, as _SetClock() writes it for
	root and the person, and the rest goes into R5_SETUP_CHOICES_PATH for
	FirstBootPrompt.
*/
static int
write_location()
{
	std::string root = R5_ROOT_SETTINGS_PATH;
	std::string person = person_settings(sInstall.login);
	std::string mediumPerson = person_settings(R5_INSTALL_IMAGE_ACCOUNT);
	fssh_status_t error = make_folders(root, root);
	if (error == FSSH_B_OK)
		error = make_folders(person, mediumPerson);
	if (error == FSSH_B_OK) {
		error = write_added(root + "/" R5_RTC_TIME_SETTINGS_NAME,
			root + "/" R5_RTC_TIME_SETTINGS_NAME, R5_RTC_LOCAL_TEXT, 0644);
	}
	if (error == FSSH_B_OK) {
		error = write_added(person + "/" R5_RTC_TIME_SETTINGS_NAME,
			mediumPerson + "/" R5_RTC_TIME_SETTINGS_NAME, R5_RTC_LOCAL_TEXT,
			0644);
	}
	if (error == FSSH_B_OK) {
		error = write_added(R5_SETUP_CHOICES_PATH, R5_SETUP_CHOICES_PATH,
			r5_setup_choices_text(sInstall.timeZone, sInstall.keymap,
				sInstall.language, sInstall.login), 0600);
	}
	if (error != FSSH_B_OK) {
		fprintf(stderr, "location, keyboard and language: %s\n",
			fssh_strerror(error));
		return 1;
	}
	printf("Location: time zone %s, keymap %s, language %s; hardware clock "
		"local\n", sInstall.timeZone.empty() ? "(R5's)"
			: sInstall.timeZone.c_str(), sInstall.keymap.c_str(),
		sInstall.language.empty() ? "(R5's)" : sInstall.language.c_str());
	return 0;
}


/*!	What write_location() wrote, read back. */
static void
check_location(Counts& counts)
{
	struct Expected {
		std::string	path;
		std::string	text;
		int			mode;
	};
	const Expected expected[] = {
		{ R5_ROOT_SETTINGS_PATH "/" R5_RTC_TIME_SETTINGS_NAME,
			R5_RTC_LOCAL_TEXT, 0644 },
		{ person_settings(sInstall.login) + "/" R5_RTC_TIME_SETTINGS_NAME,
			R5_RTC_LOCAL_TEXT, 0644 },
		{ R5_SETUP_CHOICES_PATH, r5_setup_choices_text(sInstall.timeZone,
			sInstall.keymap, sInstall.language, sInstall.login), 0600 },
	};
	for (size_t i = 0; i < sizeof(expected) / sizeof(expected[0]); i++) {
		std::string path = std::string(kTargetMount) + "/"
			+ expected[i].path;
		std::string text;
		struct fssh_stat st;
		if (!read_text(path.c_str(), text) || text != expected[i].text
			|| _kern_read_stat(-1, path.c_str(), false, &st, sizeof(st))
				!= FSSH_B_OK
			|| (st.fssh_st_mode & 07777) != expected[i].mode
			|| st.fssh_st_uid != 0 || st.fssh_st_gid != 0) {
			problem(counts, expected[i].path.c_str(),
				"not what was written, or not root's with its mode");
		}
	}
}


/*!	With --install, the target may have what the install adds, and nothing
	the medium does not have or the rules leave out.
*/
static void
check_extras(const char* sourcePath, const char* targetPath, Counts& counts)
{
	std::string relative = relative_path(sourcePath);
	int dirFD = _kern_open_dir(-1, targetPath);
	if (dirFD < 0)
		return;
	char entryBuffer[sizeof(struct fssh_dirent) + FSSH_B_FILE_NAME_LENGTH];
	struct fssh_dirent* entry = (struct fssh_dirent*)entryBuffer;
	while (_kern_read_dir(dirFD, entry, sizeof(entryBuffer), 1) == 1) {
		if (strcmp(entry->d_name, ".") == 0
			|| strcmp(entry->d_name, "..") == 0) {
			continue;
		}
		std::string name = entry->d_name;
		if (relative == R5_INSTALL_USERS_PATH && name == sInstall.login)
			name = R5_INSTALL_IMAGE_ACCOUNT;
		std::string child = relative.empty() ? name : relative + "/" + name;
		if (sInstall.recovery ? (child == R5_RECOVERY_KEPT_SERVICES_PATH
					|| child == R5_RECOVERY_MARKER)
				: (child == "system/packages/administrative"
					|| child == kFirstBootPath
					|| contains(sInstall.added, child))) {
			continue;
		}
		std::string source = std::string(sourcePath) + "/" + name;
		struct fssh_stat st;
		if (_kern_read_stat(-1, source.c_str(), false, &st, sizeof(st))
				!= FSSH_B_OK || !should_copy(source.c_str(), st)) {
			problem(counts, (std::string(targetPath) + "/"
				+ entry->d_name).c_str(),
				"not on the medium, or left out by the rules");
		}
	}
	_kern_close(dirFD);
}


/*!	_SetUpRecovery() after the copy: the image's accounts, no network
	services (the installed file kept next to it), the marker.
*/
static int
set_up_recovery()
{
	R5Lines passwd;
	R5Lines group;
	R5Lines shadow;
	bool passwdExists;
	bool groupExists;
	bool shadowExists;
	if (!read_lines(R5_INSTALL_PASSWD_PATH, passwd, passwdExists)
		|| !read_lines(R5_INSTALL_GROUP_PATH, group, groupExists)
		|| !read_lines(R5_INSTALL_SHADOW_PATH, shadow, shadowExists)) {
		fprintf(stderr, "the account files cannot be read\n");
		return 1;
	}
	fssh_status_t status = FSSH_B_OK;
	if (passwdExists) {
		r5_install_reset_recovery_accounts(passwd, group, shadow);
		status = write_text(R5_INSTALL_PASSWD_PATH,
			r5_install_join_lines(passwd), 0644);
		if (status == FSSH_B_OK && groupExists) {
			status = write_text(R5_INSTALL_GROUP_PATH,
				r5_install_join_lines(group), 0644);
		}
		if (status == FSSH_B_OK && shadowExists) {
			std::string text = r5_install_join_lines(shadow);
			status = write_text(R5_INSTALL_SHADOW_PATH, text, 0600);
			wipe_string(text);
		}
	}
	wipe_lines(shadow);
	if (status != FSSH_B_OK) {
		fprintf(stderr, "the image's accounts: %s\n", fssh_strerror(status));
		return 1;
	}

	std::string services = std::string(kTargetMount) + "/"
		R5_RECOVERY_SERVICES_PATH;
	std::string kept = std::string(kTargetMount) + "/"
		R5_RECOVERY_KEPT_SERVICES_PATH;
	struct fssh_stat st;
	if (_kern_read_stat(-1, services.c_str(), false, &st, sizeof(st))
			== FSSH_B_OK) {
		status = _kern_rename(-1, services.c_str(), -1, kept.c_str());
	}
	if (status == FSSH_B_OK) {
		status = write_text(R5_RECOVERY_SERVICES_PATH,
			R5_RECOVERY_SERVICES_TEXT, 0644);
	}
	if (status == FSSH_B_OK)
		status = write_text(R5_RECOVERY_MARKER, R5_RECOVERY_MARKER_TEXT, 0644);
	if (status != FSSH_B_OK) {
		fprintf(stderr, "the services file or the marker: %s\n",
			fssh_strerror(status));
		return 1;
	}
	printf("Recovery: the image's accounts, no network services, the "
		"marker\n");
	return 0;
}


/*!	What _SetUpRecovery() wrote, read back. */
static bool
check_recovery(Counts& counts)
{
	R5Lines passwd;
	R5Lines shadow;
	bool exists;
	read_lines(R5_INSTALL_PASSWD_PATH, passwd, exists);
	read_lines(R5_INSTALL_SHADOW_PATH, shadow, exists);
	std::string admin;
	for (size_t i = 0; i < passwd.size(); i++) {
		std::string home = field(passwd[i], 5);
		if (home == R5_INSTALL_IMAGE_HOME)
			admin = field(passwd[i], 0);
		else if (home == R5_INSTALL_USERS
			|| home.compare(0, strlen(R5_INSTALL_USERS_PREFIX),
				R5_INSTALL_USERS_PREFIX) == 0) {
			problem(counts, R5_INSTALL_PASSWD_PATH,
				"a person of the medium is still there");
		}
	}
	if (admin != R5_INSTALL_IMAGE_ACCOUNT)
		problem(counts, R5_INSTALL_PASSWD_PATH, "not the image's account");
	bool adminFound = false;
	for (size_t i = 0; i < shadow.size(); i++) {
		if (field(shadow[i], 0) == admin) {
			adminFound = true;
			if (!field(shadow[i], 1).empty()) {
				problem(counts, R5_INSTALL_SHADOW_PATH,
					"the image's account has a password");
			}
		}
	}
	wipe_lines(shadow);
	if (!adminFound)
		problem(counts, R5_INSTALL_SHADOW_PATH, "no line of the account");

	std::string text;
	if (!read_text((std::string(kTargetMount) + "/"
				R5_RECOVERY_SERVICES_PATH).c_str(), text)
			|| text != R5_RECOVERY_SERVICES_TEXT) {
		problem(counts, R5_RECOVERY_SERVICES_PATH, "not the recovery one");
	}
	std::string original;
	if (read_text((std::string(kSourceMount) + "/"
				R5_RECOVERY_SERVICES_PATH).c_str(), original)
			&& (!read_text((std::string(kTargetMount) + "/"
				R5_RECOVERY_KEPT_SERVICES_PATH).c_str(), text)
				|| text != original)) {
		problem(counts, R5_RECOVERY_KEPT_SERVICES_PATH,
			"not the installed file");
	}
	if (!read_text((std::string(kTargetMount) + "/" R5_RECOVERY_MARKER)
				.c_str(), text)
			|| text != R5_RECOVERY_MARKER_TEXT) {
		problem(counts, R5_RECOVERY_MARKER, "missing or different");
	}
	return counts.problems == 0;
}


/*!	With \a fix, puts back what command_cp does not copy (owner, group,
	mode, times) on the target, which is mounted writable. Without, compares
	one entry of the two volumes, both mounted read-only, and changes
	nothing.
*/
static void
walk(const char* sourcePath, const char* targetPath, bool fix,
	Counts& counts, char* bufferA, char* bufferB)
{
	struct fssh_stat sourceStat;
	struct fssh_stat targetStat;
	if (_kern_read_stat(-1, sourcePath, false, &sourceStat, sizeof(sourceStat))
			!= FSSH_B_OK) {
		problem(counts, sourcePath, "cannot read the source");
		return;
	}
	if (_kern_read_stat(-1, targetPath, false, &targetStat, sizeof(targetStat))
			!= FSSH_B_OK) {
		problem(counts, targetPath, "missing");
		return;
	}

	if ((sourceStat.fssh_st_mode & FSSH_S_IFMT)
			!= (targetStat.fssh_st_mode & FSSH_S_IFMT)) {
		problem(counts, targetPath, "a different type");
		return;
	}

	// The account step and write_location() write these;
	// check_install() reads them.
	if (sInstall.active && (is_account_file(relative_path(sourcePath))
			|| contains(sInstall.added, relative_path(sourcePath)))) {
		if (!fix)
			counts.files++;
		return;
	}

	// The folders the account step and the finish write into have the
	// time of the install, as after the installer.
	std::string relative = relative_path(sourcePath);
	bool written = sInstall.active && !fix
		&& (relative == "system/settings/etc"
			|| contains(sInstall.touched, relative)
			|| (sInstall.recovery ? (relative == "system/settings"
					|| relative == "system/settings/network")
				: (relative == R5_INSTALL_USERS_PATH
					|| relative == "system/packages")));
	bool statDiffers = sourceStat.fssh_st_mode != targetStat.fssh_st_mode
		|| sourceStat.fssh_st_uid != targetStat.fssh_st_uid
		|| sourceStat.fssh_st_gid != targetStat.fssh_st_gid
		|| (!written && sourceStat.fssh_st_mtime != targetStat.fssh_st_mtime)
		|| sourceStat.fssh_st_crtime != targetStat.fssh_st_crtime;
	if (statDiffers && !fix)
		problem(counts, targetPath, "owner, mode or times differ");
	else if (statDiffers) {
		fssh_status_t error = _kern_write_stat(-1, targetPath, false,
			&sourceStat, sizeof(sourceStat), FSSH_B_STAT_MODE | FSSH_B_STAT_UID
				| FSSH_B_STAT_GID | FSSH_B_STAT_MODIFICATION_TIME
				| FSSH_B_STAT_CREATION_TIME);
		if (error != FSSH_B_OK) {
			problem(counts, targetPath, "cannot set owner, mode or times");
			return;
		}
		counts.fixed++;
		_kern_read_stat(-1, targetPath, false, &targetStat, sizeof(targetStat));
		if (sourceStat.fssh_st_mode != targetStat.fssh_st_mode
			|| sourceStat.fssh_st_uid != targetStat.fssh_st_uid
			|| sourceStat.fssh_st_gid != targetStat.fssh_st_gid
			|| sourceStat.fssh_st_mtime != targetStat.fssh_st_mtime) {
			problem(counts, targetPath, "owner, mode or times differ");
		}
	}

	if (!fix)
		compare_attributes(sourcePath, targetPath, counts, bufferA, bufferB);

	if (fix && !FSSH_S_ISDIR(sourceStat.fssh_st_mode))
		return;

	if (FSSH_S_ISLNK(sourceStat.fssh_st_mode)) {
		counts.links++;
		char linkA[FSSH_B_PATH_NAME_LENGTH];
		char linkB[FSSH_B_PATH_NAME_LENGTH];
		fssh_size_t sizeA = sizeof(linkA);
		fssh_size_t sizeB = sizeof(linkB);
		if (_kern_read_link(-1, sourcePath, linkA, &sizeA) != FSSH_B_OK
			|| _kern_read_link(-1, targetPath, linkB, &sizeB) != FSSH_B_OK
			|| sizeA != sizeB || memcmp(linkA, linkB, sizeA) != 0) {
			problem(counts, targetPath, "a different link");
		}
	} else if (FSSH_S_ISREG(sourceStat.fssh_st_mode)) {
		counts.files++;
		counts.bytes += sourceStat.fssh_st_size;
		if (sourceStat.fssh_st_size != targetStat.fssh_st_size) {
			problem(counts, targetPath, "a different size");
			return;
		}
		int sourceFD = _kern_open(-1, sourcePath, FSSH_O_RDONLY, 0);
		int targetFD = _kern_open(-1, targetPath, FSSH_O_RDONLY, 0);
		if (sourceFD < 0 || targetFD < 0
			|| !same_contents(sourceFD, targetFD, sourceStat.fssh_st_size,
				bufferA, bufferB)) {
			problem(counts, targetPath, "different contents");
		}
		if (sourceFD >= 0)
			_kern_close(sourceFD);
		if (targetFD >= 0)
			_kern_close(targetFD);
	} else if (FSSH_S_ISDIR(sourceStat.fssh_st_mode)) {
		if (!fix)
			counts.directories++;
		int dirFD = _kern_open_dir(-1, sourcePath);
		if (dirFD < 0) {
			problem(counts, sourcePath, "cannot open the directory");
			return;
		}
		char entryBuffer[sizeof(struct fssh_dirent) + FSSH_B_FILE_NAME_LENGTH];
		struct fssh_dirent* entry = (struct fssh_dirent*)entryBuffer;
		while (_kern_read_dir(dirFD, entry, sizeof(entryBuffer), 1) == 1) {
			if (strcmp(entry->d_name, ".") == 0
				|| strcmp(entry->d_name, "..") == 0) {
				continue;
			}
			char* source = (char*)malloc(FSSH_B_PATH_NAME_LENGTH);
			char* target = (char*)malloc(FSSH_B_PATH_NAME_LENGTH);
			if (source == NULL || target == NULL) {
				free(source);
				free(target);
				problem(counts, sourcePath, "out of memory");
				break;
			}
			snprintf(source, FSSH_B_PATH_NAME_LENGTH, "%s/%s", sourcePath,
				entry->d_name);
			// What the rules leave out is not on the target; check_extras()
			// sees to that. The image's home has the new name once the
			// account step ran.
			struct fssh_stat childStat;
			if (sInstall.active
				&& (_kern_read_stat(-1, source, false, &childStat,
						sizeof(childStat)) != FSSH_B_OK
					|| !should_copy(source, childStat))) {
				free(source);
				free(target);
				continue;
			}
			std::string name = fix ? std::string(entry->d_name)
				: target_name(relative_path(source), entry->d_name);
			snprintf(target, FSSH_B_PATH_NAME_LENGTH, "%s/%s", targetPath,
				name.c_str());
			walk(source, target, fix, counts, bufferA, bufferB);
			free(source);
			free(target);
		}
		_kern_close(dirFD);
		if (!fix && sInstall.active)
			check_extras(sourcePath, targetPath, counts);
	}
}


static int
copy_volume(Counts& counts)
{
	int dirFD = _kern_open_dir(-1, kSourceMount);
	if (dirFD < 0) {
		fprintf(stderr, "cannot open %s: %s\n", kSourceMount,
			fssh_strerror(dirFD));
		return 1;
	}

	char entryBuffer[sizeof(struct fssh_dirent) + FSSH_B_FILE_NAME_LENGTH];
	struct fssh_dirent* entry = (struct fssh_dirent*)entryBuffer;
	int result = 0;
	while (_kern_read_dir(dirFD, entry, sizeof(entryBuffer), 1) == 1) {
		if (strcmp(entry->d_name, ".") == 0
			|| strcmp(entry->d_name, "..") == 0) {
			continue;
		}
		char source[FSSH_B_PATH_NAME_LENGTH];
		snprintf(source, sizeof(source), "%s/%s", kSourceMount, entry->d_name);
		printf("Copying %s\n", source);
		// -d: links are copied as links.
		const char* argv[] = { "cp", "-r", "-d", source, kTargetMount, NULL };
		fssh_status_t error = command_cp(5, argv);
		if (error != FSSH_B_OK) {
			fprintf(stderr, "copying %s failed: %s\n", source,
				fssh_strerror(error));
			result = 1;
		}
	}
	_kern_close(dirFD);

	return result;
}


static int
walk_volumes(bool fix, Counts& counts)
{
	char* bufferA = (char*)malloc(kCopyChunk);
	char* bufferB = (char*)malloc(kCopyChunk);
	if (bufferA == NULL || bufferB == NULL) {
		free(bufferA);
		free(bufferB);
		return 1;
	}
	walk(kSourceMount, kTargetMount, fix, counts, bufferA, bufferB);
	free(bufferA);
	free(bufferB);
	return 0;
}


static fssh_dev_t
mount(const char* mountPoint, const char* device, bool readOnly)
{
	fssh_dev_t volume = _kern_mount(mountPoint, device, "bfs",
		readOnly ? FSSH_B_MOUNT_READ_ONLY : 0, NULL, 0);
	if (volume < 0) {
		fprintf(stderr, "mounting %s failed: %s\n", device,
			fssh_strerror(volume));
	}
	return volume;
}


static bool
check_volume(const char* mountPoint)
{
	BFSCheckResult check;
	fssh_status_t error = r5_bfs_check(mountPoint, check);
	printf("checkfs %s: %llu nodes, %llu with errors, blocks: %llu not "
		"allocated, %llu allocated twice, %llu could be freed: %s\n",
		mountPoint, (unsigned long long)check.nodes,
		(unsigned long long)check.nodesWithErrors,
		(unsigned long long)check.missing,
		(unsigned long long)check.alreadySet,
		(unsigned long long)check.freed, fssh_strerror(error));
	return error == FSSH_B_OK && check.nodes > 0
		&& check.nodesWithErrors == 0 && check.missing == 0
		&& check.alreadySet == 0 && check.freed == 0;
}


}	// namespace


/*!	Clears the password on every way out of main(). */
struct PasswordWiper {
	~PasswordWiper()
	{
		wipe_string(sInstall.password);
	}
};


int
main(int argc, const char* const* argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	PasswordWiper wiper;

	// --install <login> <real name>: the installer's rules, the account
	// and the finish. The password comes on standard input, never on the
	// command line.
	const char* program = argv[0];
	if (argc == 3 && strcmp(argv[1], "--used") == 0) {
		// What the medium uses, for r5-check's room check: the installer's
		// "Capacity() - FreeBytes()" of the volume it runs from.
		const char* source = argv[2];
		if (init_kernel() != FSSH_B_OK)
			return 1;
		int64_t start;
		int64_t end;
		find_bfs_partition(source, start, end);
		if (end > start)
			add_file_restriction(source, start, end);
		fssh_dev_t device = mount(kSourceMount, source, true);
		if (device < 0)
			return 1;
		struct fssh_fs_info info;
		fssh_status_t error = _kern_read_fs_info(device, &info);
		_kern_unmount(kSourceMount, 0);
		if (error != FSSH_B_OK) {
			fprintf(stderr, "%s: %s\n", source, fssh_strerror(error));
			return 1;
		}
		printf("R5_MEDIUM_USED=%lld\n", (long long)((info.total_blocks
			- info.free_blocks) * info.block_size));
		return 0;
	}
	if (argc > 1 && strcmp(argv[1], "--recovery") == 0) {
		sInstall.active = true;
		sInstall.recovery = true;
		argc -= 1;
		argv += 1;
	} else if (argc > 3 && strcmp(argv[1], "--install") == 0) {
		sInstall.active = true;
		sInstall.login = argv[2];
		sInstall.realName = argv[3];
		argc -= 3;
		argv += 3;
		if (argc > 4 && strcmp(argv[1], "--location") == 0) {
			sInstall.location = true;
			sInstall.timeZone = argv[2];
			sInstall.keymap = argv[3];
			sInstall.language = argv[4];
			argc -= 4;
			argv += 4;
		}
	}

	bool disk = argc == 5;
	if (argc != 4 && argc != 5) {
		fprintf(stderr, "Usage: %s [--install <login> <real name> "
			"[--location <time zone> <keymap> <language>] | --recovery] "
			"<source image> <target file> <size in MiB>\n"
			"       %s [--install ... | --recovery] "
			"<source image> \\\\.\\PhysicalDriveN <offset> <size>\n"
			"With --install the password is read from standard input.\n",
			program, program);
		return 2;
	}

	if (sInstall.active && !sInstall.recovery) {
		if (r5_install_check_login_name(sInstall.login.c_str())
				!= R5_LOGIN_OK
			|| !r5_install_valid_real_name(sInstall.realName.c_str())) {
			fprintf(stderr, "the username or the name is not allowed\n");
			return 2;
		}
		if (sInstall.location
			&& (!r5_setup_choice_usable(sInstall.keymap)
				|| (!sInstall.timeZone.empty()
					&& !r5_setup_choice_usable(sInstall.timeZone))
				|| (!sInstall.language.empty()
					&& !r5_setup_choice_usable(sInstall.language)))) {
			fprintf(stderr, "the time zone, keymap or language is not "
				"usable\n");
			return 2;
		}
		char line[1024];
		if (fgets(line, sizeof(line), stdin) == NULL) {
			fprintf(stderr, "no password on standard input\n");
			return 2;
		}
		size_t length = strcspn(line, "\r\n");
		// Without its line end it may be only the first part of one.
		bool whole = line[length] != '\0';
		sInstall.password.assign(line, length);
		volatile char* bytes = line;
		for (size_t i = 0; i < sizeof(line); i++)
			bytes[i] = 0;
		if (!whole) {
			fprintf(stderr, "the password did not arrive whole\n");
			return 2;
		}
		if (sInstall.password.empty()) {
			fprintf(stderr, "Please enter a password.\n");
			return 2;
		}
	}

	const char* source = argv[1];
	const char* target = argv[2];
	int64_t targetStart = 0;
	int64_t targetSize;
	if (disk) {
		targetStart = atoll(argv[3]);
		targetSize = atoll(argv[4]);
	} else
		targetSize = atoll(argv[3]) * 1024 * 1024;
	if (targetSize <= 0 || targetStart < 0) {
		fprintf(stderr, "bad target offset or size\n");
		return 2;
	}

	if (disk) {
		if (r5_win_set_disk_window(target, targetStart,
				targetStart + targetSize) != 0) {
			fprintf(stderr, "%s is not a disk, or the window is wrong\n",
				target);
			return 2;
		}
		if (r5_win_disk_guard_test(target) != 0) {
			fprintf(stderr, "the disk window does not hold: not writing\n");
			return 1;
		}
		printf("Disk window: bytes %lld to %lld of %s; reads outside it "
			"are refused\n", (long long)targetStart,
			(long long)(targetStart + targetSize), target);
	} else if (r5_win_create_image(target, targetSize) != 0) {
		fprintf(stderr, "cannot create %s\n", target);
		return 1;
	}

	if (init_kernel() != FSSH_B_OK)
		return 1;

	int64_t start;
	int64_t end;
	find_bfs_partition(source, start, end);
	if (end > start)
		add_file_restriction(source, start, end);
	if (disk)
		add_file_restriction(target, targetStart, targetStart + targetSize);

	// As the installer (r5_bfs_parameters()): R5 cannot mount a volume with
	// blocks smaller than the disk's sectors.
	fssh_status_t error = _kern_initialize_volume("bfs", target,
		sInstall.recovery ? R5_RECOVERY_VOLUME_NAME : R5_VOLUME_NAME,
		disk && r5_win_disk_sector_size() > 2048
			? "block_size 4096" : "block_size 2048");
	if (error != FSSH_B_OK) {
		fprintf(stderr, "initializing %s failed: %s\n", target,
			fssh_strerror(error));
		return 1;
	}

	fssh_dev_t sourceDevice = mount(kSourceMount, source, true);
	fssh_dev_t targetDevice = sourceDevice < 0 ? -1
		: mount(kTargetMount, target, false);
	if (sourceDevice < 0 || targetDevice < 0)
		return 1;
	printf("Mounted two BFS volumes: %s and %s\n", source, target);

	Counts fixCounts;
	int result = indices(sourceDevice, targetDevice, false) ? 0 : 1;
	if (result == 0 && sInstall.active) {
		char* buffer = (char*)malloc(kCopyChunk);
		if (buffer == NULL)
			result = 1;
		else {
			copy_tree(kSourceMount, kTargetMount, fixCounts, buffer);
			free(buffer);
			printf("Left out by the installer's rules: %lld\n",
				(long long)sInstall.leftOut);
		}
	} else if (result == 0)
		result = copy_volume(fixCounts);
	if (result == 0 && fixCounts.problems == 0)
		result = walk_volumes(true, fixCounts);
	if (result == 0 && fixCounts.problems == 0 && sInstall.recovery)
		result = set_up_recovery();
	else if (result == 0 && fixCounts.problems == 0 && sInstall.active) {
		result = create_account();
		if (result == 0)
			result = finish_install();
		if (result == 0 && sInstall.location)
			result = write_location();
	}

	_kern_setcwd(-1, "/");
	if (_kern_unmount(kTargetMount, 0) != FSSH_B_OK) {
		fprintf(stderr, "unmounting %s failed\n", target);
		return 1;
	}
	if (result != 0 || fixCounts.problems > 0) {
		fprintf(stderr, "the copy failed\n");
		return 1;
	}

	// What is on the disk now, read back.
	targetDevice = mount(kTargetMount, target, true);
	if (targetDevice < 0)
		return 1;

	Counts counts;
	result = walk_volumes(false, counts);
	if (!indices(sourceDevice, targetDevice, true))
		counts.problems++;
	if (sInstall.recovery && check_recovery(counts))
		printf("Recovery checked: the image's account without a password, "
			"no network services, the marker\n");
	if (sInstall.location) {
		int64_t before = counts.problems;
		check_location(counts);
		if (counts.problems == before) {
			printf("Location checked: the hardware clock local for root and "
				"the person, the choices for FirstBootPrompt\n");
		}
	}
	if (sInstall.active && !sInstall.recovery && check_install(counts))
		printf("Account %s checked: its password matches its hash\n",
			sInstall.login.c_str());
	bool sourceSound = check_volume(kSourceMount);
	bool targetSound = check_volume(kTargetMount);

	_kern_setcwd(-1, "/");
	if (_kern_unmount(kSourceMount, 0) != FSSH_B_OK
		|| _kern_unmount(kTargetMount, 0) != FSSH_B_OK) {
		fprintf(stderr, "unmounting failed\n");
		result = 1;
	}

	printf("Directories %lld, files %lld, links %lld, attributes %lld, "
		"%lld bytes; owner/mode/times put back on %lld; differences %lld\n",
		(long long)counts.directories, (long long)counts.files,
		(long long)counts.links, (long long)counts.attributes,
		(long long)counts.bytes, (long long)fixCounts.fixed,
		(long long)counts.problems);

	if (counts.problems > 0 || !targetSound)
		result = 1;
	if (!sourceSound)
		printf("note: the source volume itself does not check clean\n");
	return result;
}
