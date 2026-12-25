/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Thumbnails of files: one store for Tracker, its helper and any program
 * (docs/design/TRACKER-2027.md, section 4; docs/ICONS.md, "Thumbnails").
 *
 * On a disk that keeps attributes the thumbnail is the Media:Thumbnail
 * attribute, a WebP picture of at most 128 pixels, with
 * Media:Thumbnail:CreationTime, as Haiku's Tracker writes it. On a disk
 * without attributes (NTFS, FAT, exFAT, a read-only disk) it is a WebP file
 * in ~/config/cache/thumbnails, named after the path, size and modification
 * time of the file. A network share gets none.
 */


#include "R5Icons.h"

#include <Bitmap.h>
#include <BitmapStream.h>
#include <DataIO.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <Node.h>
#include <Path.h>
#include <TranslationUtils.h>
#include <TranslatorFormats.h>
#include <TranslatorRoster.h>

#include <fs_attr.h>
#include <fs_info.h>
#include <OS.h>

#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <vector>


static const char* kThumbnailAttribute = "Media:Thumbnail";
static const char* kThumbnailTimeAttribute
	= "Media:Thumbnail:CreationTime";
static const int32 kStoredSide = 128;
static const off_t kCacheLimit = 512LL * 1024 * 1024;


enum thumbnail_place {
	THUMBNAIL_ATTRIBUTE,
	THUMBNAIL_CACHE,
	THUMBNAIL_NONE
};


static thumbnail_place
place_for(dev_t device)
{
	fs_info info;
	if (fs_stat_dev(device, &info) != 0)
		return THUMBNAIL_NONE;

	static const char* kRemote[] = {
		"smbfs", "nfs", "nfs4", "netfs", "cifs", "websearchfs", NULL
	};
	for (int32 i = 0; kRemote[i] != NULL; i++) {
		if (strcmp(info.fsh_name, kRemote[i]) == 0)
			return THUMBNAIL_NONE;
	}

	if ((info.flags & B_FS_HAS_ATTR) != 0
		&& (info.flags & B_FS_IS_READONLY) == 0)
		return THUMBNAIL_ATTRIBUTE;
	return THUMBNAIL_CACHE;
}


static status_t
cache_directory(BPath& path, bool create)
{
	return r5_thumbnail_cache_directory(path, create);
}


static status_t
cache_file(const char* path, const struct stat& st, BPath& file, bool create)
{
	status_t status = cache_directory(file, create);
	if (status != B_OK)
		return status;

	// FNV-1a over the path, the size and the modification time: a changed
	// file gets a new name, so an old picture is never found again.
	char key[B_PATH_NAME_LENGTH + 64];
	snprintf(key, sizeof(key), "%s\n%lld\n%lld", path, (long long)st.st_size,
		(long long)st.st_mtime);
	uint64 hash = 14695981039346656037ULL;
	for (const char* c = key; *c != '\0'; c++) {
		hash ^= (uint8)*c;
		hash *= 1099511628211ULL;
	}
	char name[32];
	snprintf(name, sizeof(name), "%016llx.webp", (unsigned long long)hash);
	return file.Append(name);
}


static BBitmap*
to_rgba32(const BBitmap* source)
{
	if (source == NULL || source->InitCheck() != B_OK)
		return NULL;
	BBitmap* bitmap = new BBitmap(source->Bounds(), B_RGBA32);
	if (bitmap->InitCheck() != B_OK) {
		delete bitmap;
		return NULL;
	}
	if (source->ColorSpace() == B_RGBA32)
		memcpy(bitmap->Bits(), source->Bits(), source->BitsLength());
	else if (bitmap->ImportBits(source) != B_OK) {
		delete bitmap;
		return NULL;
	}
	if (source->ColorSpace() == B_RGB32) {
		// B_RGB32 leaves the fourth byte undefined: make it opaque
		uint8* row = (uint8*)bitmap->Bits();
		int32 width = bitmap->Bounds().IntegerWidth() + 1;
		int32 height = bitmap->Bounds().IntegerHeight() + 1;
		for (int32 y = 0; y < height; y++, row += bitmap->BytesPerRow()) {
			for (int32 x = 0; x < width; x++)
				row[x * 4 + 3] = 255;
		}
	}
	return bitmap;
}


// Scales an B_RGBA32 bitmap so that its longer edge is `side`, keeping its
// shape, by averaging the source pixels under each target pixel (enlarging
// picks the nearest pixel). With `square`, the result is `side` by `side`
// with the picture centred on transparent pixels, the way an icon is.
static BBitmap*
scale_rgba32(const BBitmap* source, int32 side, bool square)
{
	int32 sw = source->Bounds().IntegerWidth() + 1;
	int32 sh = source->Bounds().IntegerHeight() + 1;
	if (sw < 1 || sh < 1 || side < 1)
		return NULL;

	float factor = (float)side / std::max(sw, sh);
	int32 tw = std::max((int32)1, (int32)roundf(sw * factor));
	int32 th = std::max((int32)1, (int32)roundf(sh * factor));
	int32 bw = square ? side : tw;
	int32 bh = square ? side : th;
	int32 ox = (bw - tw) / 2;
	int32 oy = (bh - th) / 2;

	BBitmap* target = new BBitmap(BRect(0, 0, bw - 1, bh - 1), B_RGBA32);
	if (target->InitCheck() != B_OK) {
		delete target;
		return NULL;
	}
	memset(target->Bits(), 0, target->BitsLength());

	const uint8* sbits = (const uint8*)source->Bits();
	int32 sbpr = source->BytesPerRow();
	uint8* tbits = (uint8*)target->Bits();
	int32 tbpr = target->BytesPerRow();

	for (int32 y = 0; y < th; y++) {
		int32 y0 = (int32)floorf(y / factor);
		int32 y1 = std::max(y0 + 1, std::min(sh, (int32)floorf((y + 1) / factor)));
		for (int32 x = 0; x < tw; x++) {
			int32 x0 = (int32)floorf(x / factor);
			int32 x1 = std::max(x0 + 1,
				std::min(sw, (int32)floorf((x + 1) / factor)));
			// premultiplied average, so transparent pixels do not darken
			uint32 sum[4] = { 0, 0, 0, 0 };
			uint32 count = 0;
			for (int32 sy = y0; sy < y1 && sy < sh; sy++) {
				const uint8* p = sbits + sy * sbpr + x0 * 4;
				for (int32 sx = x0; sx < x1 && sx < sw; sx++, p += 4) {
					sum[0] += p[0] * p[3];
					sum[1] += p[1] * p[3];
					sum[2] += p[2] * p[3];
					sum[3] += p[3];
					count++;
				}
			}
			uint8* t = tbits + (y + oy) * tbpr + (x + ox) * 4;
			if (count == 0 || sum[3] == 0)
				continue;
			t[0] = sum[0] / sum[3];
			t[1] = sum[1] / sum[3];
			t[2] = sum[2] / sum[3];
			t[3] = sum[3] / count;
		}
	}
	return target;
}


// `source` as an icon of `side` pixels, with the sharp picture for a scaled
// desktop when `source` has more pixels than the icon.
static BBitmap*
icon_from_rgba32(const BBitmap* source, int32 side)
{
	BBitmap* icon = scale_rgba32(source, side, true);
	int32 longer = std::max(source->Bounds().IntegerWidth(),
		source->Bounds().IntegerHeight()) + 1;
	int32 sharpSide = std::min(longer, (int32)(side * r5_sharp_scale()));
	if (icon == NULL || sharpSide <= side)
		return icon;
	BBitmap* sharp = scale_rgba32(source, sharpSide, true);
	if (sharp != NULL)
		r5_bitmap_set_sharp(icon, sharp);
	return icon;
}


static BBitmap*
decode(const void* data, size_t size)
{
	BMemoryIO stream(data, size);
	return BTranslationUtils::GetBitmap(&stream);
}


static BBitmap*
read_attribute(BNode& node, const struct stat& st)
{
	// Haiku's rule (Tracker's GetThumbnailFromAttr()): the thumbnail counts
	// only when it was made after the last change of the file
	int64 created = 0;
	if (node.ReadAttr(kThumbnailTimeAttribute, B_TIME_TYPE, 0, &created,
			sizeof(created)) != sizeof(created)
		|| created <= st.st_mtime)
		return NULL;

	attr_info info;
	if (node.GetAttrInfo(kThumbnailAttribute, &info) != B_OK
		|| info.size <= 0 || info.size > 4 * 1024 * 1024)
		return NULL;

	std::vector<uint8> data(info.size);
	if (node.ReadAttr(kThumbnailAttribute, info.type, 0, data.data(),
			info.size) != info.size)
		return NULL;
	return decode(data.data(), data.size());
}


static BBitmap*
read_cache(const char* path, const struct stat& st)
{
	BPath file;
	if (cache_file(path, st, file, false) != B_OK)
		return NULL;

	BFile cached(file.Path(), B_READ_ONLY);
	off_t size;
	if (cached.InitCheck() != B_OK || cached.GetSize(&size) != B_OK
		|| size <= 0 || size > 4 * 1024 * 1024)
		return NULL;
	std::vector<uint8> data(size);
	if (cached.Read(data.data(), size) != size)
		return NULL;
	return decode(data.data(), data.size());
}


static void
prune_cache()
{
	// at most once per program: drop the oldest pictures above the limit
	static int32 sPruned = 0;
	if (atomic_add(&sPruned, 1) != 0)
		return;

	BPath path;
	if (cache_directory(path, false) != B_OK)
		return;
	BDirectory directory(path.Path());
	if (directory.InitCheck() != B_OK)
		return;

	struct item {
		time_t	used;
		off_t	size;
		BEntry	entry;
	};
	std::vector<item> items;
	off_t total = 0;
	BEntry entry;
	while (directory.GetNextEntry(&entry) == B_OK) {
		struct stat st;
		if (entry.GetStat(&st) != B_OK || !S_ISREG(st.st_mode))
			continue;
		items.push_back(item{ st.st_mtime, st.st_size, entry });
		total += st.st_size;
	}
	if (total <= kCacheLimit)
		return;

	std::sort(items.begin(), items.end(),
		[](const item& a, const item& b) { return a.used < b.used; });
	for (size_t i = 0; i < items.size() && total > kCacheLimit * 3 / 4;
			i++) {
		if (items[i].entry.Remove() == B_OK)
			total -= items[i].size;
	}
}


BBitmap*
r5_file_thumbnail_bitmap(const char* path, float side)
{
	if (path == NULL || path[0] == '\0' || side < 1.0f)
		return NULL;

	BNode node(path);
	struct stat st;
	if (node.InitCheck() != B_OK || node.GetStat(&st) != B_OK)
		return NULL;

	BBitmap* stored = NULL;
	switch (place_for(st.st_dev)) {
		case THUMBNAIL_ATTRIBUTE:
			stored = read_attribute(node, st);
			break;
		case THUMBNAIL_CACHE:
			// a read-only disk with attributes may still carry one
			stored = read_attribute(node, st);
			if (stored == NULL)
				stored = read_cache(path, st);
			break;
		case THUMBNAIL_NONE:
			break;
	}

	if (stored != NULL) {
		BBitmap* rgba = to_rgba32(stored);
		delete stored;
		if (rgba != NULL && !r5_bitmap_has_visible_pixel(rgba)) {
			// a picture that draws as nothing is no thumbnail
			delete rgba;
			rgba = NULL;
		}
		if (rgba != NULL) {
			BBitmap* scaled = icon_from_rgba32(rgba, (int32)side);
			delete rgba;
			if (scaled != NULL)
				return scaled;
		}
	}

	return NULL;
}


status_t
r5_file_set_thumbnail(const char* path, const BBitmap* bitmap)
{
	if (path == NULL || path[0] == '\0' || bitmap == NULL
		|| bitmap->InitCheck() != B_OK)
		return B_BAD_VALUE;

	BNode node(path);
	struct stat st;
	status_t status = node.InitCheck();
	if (status == B_OK)
		status = node.GetStat(&st);
	if (status != B_OK)
		return status;

	thumbnail_place place = place_for(st.st_dev);
	if (place == THUMBNAIL_NONE)
		return B_NOT_SUPPORTED;

	BBitmap* rgba = to_rgba32(bitmap);
	if (rgba == NULL)
		return B_NO_MEMORY;
	int32 longer = std::max(rgba->Bounds().IntegerWidth(),
		rgba->Bounds().IntegerHeight()) + 1;
	BBitmap* small = scale_rgba32(rgba, std::min(longer, kStoredSide), false);
	delete rgba;
	if (small == NULL)
		return B_NO_MEMORY;

	BBitmapStream input(small);
	BMallocIO output;
	status = BTranslatorRoster::Default()->Translate(&input, NULL, NULL,
		&output, B_WEBP_FORMAT);
	BBitmap* detached = NULL;
	input.DetachBitmap(&detached);
	delete detached;
	if (status != B_OK)
		return status;

	if (place == THUMBNAIL_ATTRIBUTE) {
		ssize_t written = node.WriteAttr(kThumbnailAttribute, B_RAW_TYPE, 0,
			output.Buffer(), output.BufferLength());
		if (written == (ssize_t)output.BufferLength()) {
			// Readers need a time after the file's last change. Made in
			// the same second as that change, real_time_clock() equals
			// st_mtime, and Tracker would throw the thumbnail away.
			int64 created = std::max<int64>(real_time_clock(),
				(int64)st.st_mtime + 1);
			node.WriteAttr(kThumbnailTimeAttribute, B_TIME_TYPE, 0, &created,
				sizeof(created));
			return B_OK;
		}
		// the disk refused the attribute (a full or odd volume): cache it
	}

	BPath file;
	status = cache_file(path, st, file, true);
	if (status != B_OK)
		return status;
	BFile cached(file.Path(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status = cached.InitCheck();
	if (status != B_OK)
		return status;
	if (cached.Write(output.Buffer(), output.BufferLength())
			!= (ssize_t)output.BufferLength())
		return B_IO_ERROR;
	prune_cache();
	return B_OK;
}


bool
r5_bitmap_has_visible_pixel(const BBitmap* bitmap)
{
	if (bitmap == NULL || !bitmap->IsValid())
		return false;
	if (bitmap->ColorSpace() != B_RGBA32)
		return true;

	const uint8* row = (const uint8*)bitmap->Bits();
	int32 width = bitmap->Bounds().IntegerWidth() + 1;
	int32 height = bitmap->Bounds().IntegerHeight() + 1;
	for (int32 y = 0; y < height; y++, row += bitmap->BytesPerRow()) {
		for (int32 x = 0; x < width; x++) {
			if (row[x * 4 + 3] != 0)
				return true;
		}
	}
	return false;
}


// Added 7 Dec 2026.
BBitmap*
r5_bitmap_icon_scaled(const BBitmap* bitmap, float side)
{
	if (bitmap == NULL || side < 1.0f)
		return NULL;
	BBitmap* rgba = to_rgba32(bitmap);
	if (rgba == NULL)
		return NULL;
	BBitmap* scaled = icon_from_rgba32(rgba, (int32)side);
	delete rgba;
	return scaled;
}


status_t
r5_thumbnail_cache_directory(BPath& path, bool create)
{
	status_t status = find_directory(B_USER_CACHE_DIRECTORY, &path, create);
	if (status != B_OK)
		return status;
	status = path.Append("thumbnails");
	if (status != B_OK)
		return status;
	// thumbnails show what is in a person's files: theirs only
	if (create)
		create_directory(path.Path(), 0700);
	return B_OK;
}


status_t
r5_translator_write_bitmap(BBitmap* bitmap, BPositionIO* target)
{
	if (bitmap == NULL || !bitmap->IsValid() || target == NULL)
		return B_BAD_VALUE;

	BBitmapStream stream(bitmap);
	off_t size = stream.Size();
	stream.Seek(0, SEEK_SET);
	status_t status = B_OK;
	char buffer[16384];
	for (off_t done = 0; done < size && status == B_OK;) {
		ssize_t bytes = stream.Read(buffer, sizeof(buffer));
		if (bytes <= 0) {
			status = bytes < 0 ? (status_t)bytes : B_IO_ERROR;
			break;
		}
		if (target->Write(buffer, bytes) != bytes)
			status = B_IO_ERROR;
		done += bytes;
	}
	// the caller keeps the bitmap: take it back before the stream goes
	BBitmap* detached = NULL;
	stream.DetachBitmap(&detached);
	return status;
}


const char*
r5_media_length_string(bigtime_t length, char* buffer, size_t bufferSize)
{
	if (buffer == NULL || bufferSize == 0)
		return buffer;
	if (length < 0)
		length = 0;
	int64 seconds = (length + 500000) / 1000000;
	if (seconds >= 3600) {
		snprintf(buffer, bufferSize, "%" B_PRId64 ":%02d:%02d",
			seconds / 3600, (int)(seconds / 60 % 60), (int)(seconds % 60));
	} else {
		snprintf(buffer, bufferSize, "%d:%02d", (int)(seconds / 60),
			(int)(seconds % 60));
	}
	return buffer;
}
