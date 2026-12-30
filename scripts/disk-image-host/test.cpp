/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Runs R5's KFileDiskDevice.cpp on a PC, against real files: what does the
 * check of the media say when the file is there, renamed, replaced or deleted,
 * and when a path cannot be looked up for lack of memory?
 */

#include "KFileDiskDevice.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

#include <string>


static int sFailures;
static bool sNoMemory;
static bool sMarkedRemoved;
static bool sUnmounted;
static std::string sReplaceWith;
static int sPublished;


#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			printf("FAIL line %d: %s\n", __LINE__, #condition); \
			sFailures++; \
		} \
	} while (false)


// The stat() of the tested file: the script gives it this name.
extern "C" int
host_stat(const char* path, struct stat* st) noexcept
{
	if (sNoMemory) {
		errno = EIO;
		return -1;
	}
	return ::stat(path, st);
}


// Like the kernel: it knows the files that are open, by volume and node.
status_t
get_vnode_removed(fs_volume* volume, ino_t node, bool* _removed)
{
	if (sUnmounted)
		return B_BAD_VALUE;
	for (int fd = 3; fd < 64; fd++) {
		struct stat st;
		if (fstat(fd, &st) == 0 && st.st_dev == volume->id
			&& st.st_ino == node) {
			*_removed = st.st_nlink == 0 || sMarkedRemoved;
			return B_OK;
		}
	}
	return B_BAD_VALUE;
}


status_t
devfs_publish_file_device(const char*, const char* file)
{
	sPublished++;
	if (!sReplaceWith.empty())
		rename(sReplaceWith.c_str(), file);
	return B_OK;
}


status_t
devfs_unpublish_file_device(const char*)
{
	sPublished--;
	return B_OK;
}


static void
make_file(const std::string& path, off_t size)
{
	int fd = open(path.c_str(), O_CREAT | O_TRUNC | O_RDWR, 0600);
	CHECK(fd >= 0 && ftruncate(fd, size) == 0);
	close(fd);
}


static int
count_open_files()
{
	int count = 0;
	for (int fd = 0; fd < 64; fd++)
		count += fcntl(fd, F_GETFD) >= 0;
	return count;
}




static bool
has_media(BPrivate::DiskDevice::KDiskDevice& device)
{
	status_t status = B_ERROR;
	CHECK(device.GetMediaStatus(&status) == B_OK);
	return status == B_OK;
}


int
main(int, char** argv)
{
	const std::string image = std::string(argv[1]) + "/image";
	const std::string other = std::string(argv[1]) + "/other";
	const int openFiles = count_open_files();
	struct stat st;
	device_geometry geometry;

	{
		// a short lack of memory is not a removed disk
		make_file(image, 1 << 20);
		KFileDiskDevice device(1);
		CHECK(device.SetTo(image.c_str()) == B_OK);
		sNoMemory = true;
		for (int i = 0; i < 5; i++)
			CHECK(has_media(device));
		sNoMemory = false;

		// a file system that marks the file and takes that back
		sMarkedRemoved = true;
		CHECK(has_media(device));
		sMarkedRemoved = false;
		CHECK(has_media(device));
		sMarkedRemoved = true;
		CHECK(has_media(device));
		sMarkedRemoved = false;

		// a renamed file is still the same, also with another one in its place
		CHECK(rename(image.c_str(), other.c_str()) == 0);
		make_file(image, 4096);
		CHECK(has_media(device) && has_media(device));
		CHECK(stat(other.c_str(), &st) == 0
			&& device.IsForFile(st.st_dev, st.st_ino));
		CHECK(stat(image.c_str(), &st) == 0
			&& !device.IsForFile(st.st_dev, st.st_ino));
		BPrivate::DiskDevice::KDiskDevice& base = device;
		CHECK(base.GetGeometry(&geometry) == B_OK
			&& geometry.cylinder_count == (1 << 20) / 512);

		// a deleted one is gone, seen the second time
		CHECK(unlink(other.c_str()) == 0);
		CHECK(device.IsFileRemoved());
		CHECK(has_media(device));
		CHECK(!has_media(device) && !has_media(device));
	}
	CHECK(sPublished == 0 && count_open_files() == openFiles);

	{
		// the volume of the image is gone
		KFileDiskDevice device(2);
		CHECK(device.SetTo(image.c_str()) == B_OK);
		sUnmounted = true;
		CHECK(has_media(device) && !has_media(device));
		sUnmounted = false;
	}
	CHECK(sPublished == 0 && count_open_files() == openFiles);

	{
		// another file takes the name while the device is made
		make_file(other, 8192);
		sReplaceWith = other;
		KFileDiskDevice device(3);
		CHECK(device.SetTo(image.c_str()) == B_ENTRY_NOT_FOUND);
		sReplaceWith.clear();
	}
	CHECK(sPublished == 0 && count_open_files() == openFiles);

	{
		// not a file, and no file at all
		KFileDiskDevice device(4);
		CHECK(device.SetTo(argv[1]) != B_OK);
		CHECK(symlink(image.c_str(), other.c_str()) == 0);
		CHECK(device.SetTo(other.c_str()) != B_OK);
		CHECK(!device.IsForFile(-1, -1));
		CHECK(device.SetTo("/nowhere/image") != B_OK);
	}
	CHECK(sPublished == 0 && count_open_files() == openFiles);

	printf("%d failures\n", sFailures);
	return sFailures == 0 ? 0 : 1;
}
