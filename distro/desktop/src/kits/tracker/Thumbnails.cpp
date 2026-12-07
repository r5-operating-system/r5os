/*
 * Copyright 2021-2022, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Augustin Cavalier <waddlesplash>
 *		John Scipione <jscipione@gmail.com>
 */
#include "Thumbnails.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <map>
#include <set>
// SPDX-SnippetEnd
#include <fs_attr.h>

#include <Application.h>
#include <Autolock.h>
#include <BitmapStream.h>
#include <Mime.h>
#include <Node.h>
#include <NodeInfo.h>
#include <TranslatorFormats.h>
#include <TranslatorRoster.h>
#include <TranslationUtils.h>
#include <TypeConstants.h>
#include <View.h>
#include <Volume.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Locker.h>
#include <Messenger.h>
#include <Path.h>
#include <R5Icons.h>
#include <Roster.h>

#include <fs_info.h>
#include <string.h>
#include <sys/stat.h>
// SPDX-SnippetEnd

#include "Attributes.h"
#include "Commands.h"
#include "FSUtils.h"
#include "TrackerSettings.h"


#ifdef B_XXL_ICON
#	undef B_XXL_ICON
#endif
#define B_XXL_ICON 128


namespace BPrivate {


//	#pragma mark - thumbnail generation


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// R5: thumbnails are made by the helper r5_thumbnailer, not by worker
// threads in Tracker, so a broken file cannot take Tracker down
// (docs/design/TRACKER-2027.md, section 4). The job queue is gone.
static const char* kThumbnailerSignature = "application/x-vnd.R5-Thumbnailer";
static const uint32 kMakeThumbnails = 'R5th';
// Ask again after this long: the helper may have quit or crashed.
static const bigtime_t kAskAgainAfter = 120000000LL;

struct PendingThumbnail {
	time_t		modified;
	bigtime_t	asked;
};
static std::map<node_ref, PendingThumbnail> sPending;
static BLocker sPendingLock("thumbnail requests");
// A stored thumbnail that could not be read, by its creation time: it is not
// read again on every draw until a new one is written.
static std::map<node_ref, int64> sUnreadable;
// SPDX-SnippetEnd


static BRect
ThumbBounds(BBitmap* icon, float aspectRatio)
{
	BRect thumbBounds;

	if ((icon->Bounds().Width() / icon->Bounds().Height()) == aspectRatio)
		return icon->Bounds();

	if (aspectRatio > 1) {
		// wide
		thumbBounds = BRect(0, 0, icon->Bounds().IntegerWidth() - 1,
			floorf((icon->Bounds().IntegerHeight() - 1) / aspectRatio));
		thumbBounds.OffsetBySelf(0, floorf((icon->Bounds().IntegerHeight()
			- thumbBounds.IntegerHeight()) / 2.0f));
	} else if (aspectRatio < 1) {
		// tall
		thumbBounds = BRect(0, 0, floorf((icon->Bounds().IntegerWidth() - 1)
			* aspectRatio), icon->Bounds().IntegerHeight() - 1);
		thumbBounds.OffsetBySelf(floorf((icon->Bounds().IntegerWidth()
			- thumbBounds.IntegerWidth()) / 2.0f), 0);
	} else {
		// square
		thumbBounds = icon->Bounds();
	}

	return thumbBounds;
}


static status_t
ScaleBitmap(BBitmap* source, BBitmap& dest, BRect bounds, color_space colorSpace)
{
	dest = BBitmap(bounds, colorSpace, true);
	BView view(dest.Bounds(), "", B_FOLLOW_NONE, B_WILL_DRAW);
	dest.AddChild(&view);
	if (view.LockLooper()) {
		// fill with transparent
		view.SetLowColor(B_TRANSPARENT_COLOR);
		view.FillRect(view.Bounds(), B_SOLID_LOW);
		// draw bitmap
		view.SetDrawingMode(B_OP_ALPHA);
		view.SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
		view.DrawBitmap(source, source->Bounds(),
			ThumbBounds(&dest, source->Bounds().Width()
				/ source->Bounds().Height()),
			B_FILTER_BITMAP_BILINEAR);
		view.Sync();
		view.UnlockLooper();
	}
	dest.RemoveChild(&view);
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// A network share gets no thumbnails, so folders there open fast.
static bool
is_remote_volume(dev_t device)
{
	fs_info info;
	if (fs_stat_dev(device, &info) != 0)
		return true;

	static const char* kRemote[] = {
		"smbfs", "nfs", "nfs4", "netfs", "cifs", "websearchfs", NULL
	};
	for (int32 i = 0; kRemote[i] != NULL; i++) {
		if (strcmp(info.fsh_name, kRemote[i]) == 0)
			return true;
	}
	return false;
}


// Starting the helper waits for the roster, so it runs on its own thread
// rather than under the icon cache lock.
static status_t
launch_thumbnailer(void* data)
{
	BMessage* request = (BMessage*)data;
	status_t status = be_roster->Launch(kThumbnailerSignature, request);
	if (status == B_ALREADY_RUNNING)
		BMessenger(kThumbnailerSignature).SendMessage(request);
	delete request;
	return B_OK;
}


static status_t
GenerateThumbnail(Model* model)
{
	if (is_remote_volume(model->NodeRef()->device))
		return B_NOT_SUPPORTED;

	struct stat st;
	BNode* node = model->Node();
	if (node == NULL || node->GetStat(&st) != B_OK)
		return B_NOT_SUPPORTED;

	BAutolock pendingLock(sPendingLock);
	std::map<node_ref, PendingThumbnail>::iterator found
		= sPending.find(*model->NodeRef());
	bigtime_t now = system_time();
	if (found != sPending.end() && found->second.modified == st.st_mtime
		&& now - found->second.asked < kAskAgainAfter) {
		return B_BUSY;
	}
	PendingThumbnail pending = { st.st_mtime, now };
	sPending[*model->NodeRef()] = pending;
	pendingLock.Unlock();

	BPath path(model->EntryRef());
	if (path.InitCheck() != B_OK)
		return path.InitCheck();
	BMessage request(kMakeThumbnails);
	request.AddString("path", path.Path());

	BMessenger helper(kThumbnailerSignature);
	if (helper.IsValid() && helper.SendMessage(&request) == B_OK)
		return B_BUSY;

	BMessage* copy = new(std::nothrow) BMessage(request);
	if (copy == NULL)
		return B_NO_MEMORY;
	thread_id thread = spawn_thread(launch_thumbnailer, "start thumbnailer",
		B_LOW_PRIORITY, copy);
	if (thread < B_OK) {
		delete copy;
		return thread;
	}
	resume_thread(thread);
	return B_BUSY;
}


// A thumbnail in the R5 cache, for a disk without attributes.
static status_t
GetThumbnailFromCache(Model* model, BBitmap* icon)
{
	BPath path(model->EntryRef());
	if (path.InitCheck() != B_OK)
		return path.InitCheck();
	BBitmap* cached = r5_file_thumbnail_bitmap(path.Path(),
		icon->Bounds().Width() + 1);
	if (cached == NULL)
		return B_ENTRY_NOT_FOUND;
	status_t result = icon->ImportBits(cached);
	delete cached;
	if (result == B_OK && !r5_bitmap_has_visible_pixel(icon))
		result = B_BAD_DATA;
	return result;
}


// Every type a translator can turn into a picture, not only image/*.
static bool
translator_makes_bitmap(const char* type)
{
	static BLocker sLock("thumbnail types");
	static std::set<BString>* sTypes = NULL;

	BAutolock lock(sLock);
	if (sTypes == NULL) {
		sTypes = new(std::nothrow) std::set<BString>;
		if (sTypes == NULL)
			return false;
		BTranslatorRoster* roster = BTranslatorRoster::Default();
		translator_id* translators = NULL;
		int32 count = 0;
		if (roster != NULL
			&& roster->GetAllTranslators(&translators, &count) == B_OK) {
			for (int32 i = 0; i < count; i++) {
				const translation_format* formats;
				int32 formatCount;
				bool makesBitmap = false;
				if (roster->GetOutputFormats(translators[i], &formats,
						&formatCount) == B_OK) {
					for (int32 j = 0; j < formatCount; j++) {
						if (formats[j].type == B_TRANSLATOR_BITMAP)
							makesBitmap = true;
					}
				}
				if (!makesBitmap || roster->GetInputFormats(translators[i],
						&formats, &formatCount) != B_OK) {
					continue;
				}
				for (int32 j = 0; j < formatCount; j++) {
					BString mime(formats[j].MIME);
					if (formats[j].type != B_TRANSLATOR_BITMAP
						&& !mime.IsEmpty()) {
						sTypes->insert(mime.ToLower());
					}
				}
			}
			delete[] translators;
		}
	}

	BString lower(type);
	return sTypes->find(lower.ToLower()) != sTypes->end();
}
// SPDX-SnippetEnd


//	#pragma mark - thumbnail fetching


status_t
GetThumbnailFromAttr(Model* model, BBitmap* icon, BSize size)
{
	if (model == NULL || icon == NULL)
		return B_BAD_VALUE;

	status_t result = model->InitCheck();
	if (result != B_OK)
		return result;

	result = icon->InitCheck();
	if (result != B_OK)
		return result;

	BNode* node = model->Node();
	if (node == NULL)
		return B_BAD_VALUE;

	// look for a thumbnail in an attribute
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	bool unreadable = false;
// SPDX-SnippetEnd
	time_t modtime;
	int64_t thumbnailCreated;
	if (node->GetModificationTime(&modtime) == B_OK
		&& node->ReadAttr(kAttrThumbnailCreationTime, B_TIME_TYPE, 0,
			&thumbnailCreated, sizeof(int64_t)) == sizeof(int64_t)) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		{
			BAutolock unreadableLock(sPendingLock);
			std::map<node_ref, int64>::iterator found
				= sUnreadable.find(*model->NodeRef());
			if (found != sUnreadable.end()) {
				if (found->second == thumbnailCreated)
					unreadable = true;
				else
					sUnreadable.erase(found);
			}
		}
		BBitmap* decoded = NULL;
		if (thumbnailCreated > modtime && !unreadable) {
// SPDX-SnippetEnd
			// file has not changed, try to return an existing thumbnail
			attr_info attrInfo;
			if (node->GetAttrInfo(kAttrThumbnail, &attrInfo) == B_OK) {
				BMallocIO webpData;
				webpData.SetSize(attrInfo.size);
				if (node->ReadAttr(kAttrThumbnail, attrInfo.type, 0,
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
						(void*)webpData.Buffer(), attrInfo.size) == attrInfo.size
					&& (decoded = BTranslationUtils::GetBitmap(&webpData)) != NULL) {
					// GetBitmap() hands over the bitmap: the copy below was
					// all that was kept, and the original leaked
					BBitmap thumb(decoded);
					delete decoded;
// SPDX-SnippetEnd

					// convert thumb to icon size
					if ((size.IntegerWidth() + 1) == B_XXL_ICON) {
						// import icon data from attribute without resizing
						result = icon->ImportBits(&thumb);
					} else {
						// down-scale thumb to icon size
						// TODO don't make a copy, allow icon to accept views?
						BBitmap tmp(NULL, false);
						ScaleBitmap(&thumb, tmp, icon->Bounds(), icon->ColorSpace());

						// copy tmp bitmap into icon
						result = icon->ImportBits(&tmp);
					}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
					if (result == B_OK && !r5_bitmap_has_visible_pixel(icon))
						result = B_BAD_DATA;
// SPDX-SnippetEnd
					// we found a thumbnail
					if (result == B_OK)
						return result;
				}
			}
			// else we did not find a thumbnail
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// Only a thumbnail that cannot be read or decoded at all; a size
			// that failed to convert says nothing about the others.
			attr_info stored;
			if (decoded == NULL
				&& node->GetAttrInfo(kAttrThumbnail, &stored) == B_OK) {
				BAutolock unreadableLock(sPendingLock);
				sUnreadable[*model->NodeRef()] = thumbnailCreated;
				unreadable = true;
			}
		} else if (thumbnailCreated > modtime) {
			// known unreadable: go on to the cache and the helper
// SPDX-SnippetEnd
		} else {
			// file changed, remove all thumb attrs
			char attrName[B_ATTR_NAME_LENGTH];
			while (node->GetNextAttrName(attrName) == B_OK) {
				if (BString(attrName).StartsWith(kAttrThumbnail))
					node->RemoveAttr(attrName);
			}
		}
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The cache step reads the same attribute again on a writable disk; a
	// read-only disk keeps its thumbnails in the cache, so it still looks.
	fs_info volume;
	bool readOnly = fs_stat_dev(model->NodeRef()->device, &volume) == 0
		&& (volume.flags & B_FS_IS_READONLY) != 0;
	if ((!unreadable || readOnly) && GetThumbnailFromCache(model, icon) == B_OK)
		return B_OK;

	if (ShouldGenerateThumbnail(model->MimeType()))
		return GenerateThumbnail(model);
// SPDX-SnippetEnd

	return B_NOT_SUPPORTED;
}


bool
ShouldGenerateThumbnail(const char* type)
{
	// check generate thumbnail setting,
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// any type a translator turns into a picture: images, and through the
	// R5 translators PDF, documents and video
	return TrackerSettings().GenerateImageThumbnails() && type != NULL
		&& (BString(type).IStartsWith("image")
			|| translator_makes_bitmap(type));
// SPDX-SnippetEnd
}


} // namespace BPrivate
