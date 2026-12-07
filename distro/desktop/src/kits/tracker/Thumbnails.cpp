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
#include <vector>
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
#include <String.h>

#include <fs_info.h>
#include <string.h>
#include <sys/stat.h>
#include <syslog.h>
// TEMPORARY (r5-thumb-debug): remove after one debug run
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
// Past this many, entries older than kAskAgainAfter are dropped.
static const size_t kPendingPruneAt = 4096;

// Requests wait here for the one sender thread, which sends them to the
// helper together and starts the helper once when it is not running
// (instead of a launch thread for every file).
static std::vector<BString> sRequests;
static thread_id sSender = -1;
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Haiku's ThumbBounds() and ScaleBitmap() are gone: they scaled through an
// offscreen BView and Sync(), a round trip to app_server for every icon.
// r5_bitmap_icon_scaled() scales on the CPU with the same centred shape.
// SPDX-SnippetEnd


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


// Sending and starting the helper wait for the roster, so they run on one
// thread of their own rather than under the icon cache lock. A folder that
// opens asks for many files at once: they go in one message.
static status_t
send_thumbnail_requests(void*)
{
	// let the rest of a burst of requests arrive
	snooze(20000);

	BMessenger helper;
	while (true) {
		BMessage request(kMakeThumbnails);
		{
			BAutolock lock(sPendingLock);
			if (sRequests.empty()) {
				sSender = -1;
				return B_OK;
			}
			for (size_t i = 0; i < sRequests.size(); i++)
				request.AddString("path", sRequests[i]);
			sRequests.clear();
		}

		if (!helper.IsValid())
			helper = BMessenger(kThumbnailerSignature);
		if (helper.IsValid() && helper.SendMessage(&request) == B_OK)
			continue;

		status_t status = be_roster->Launch(kThumbnailerSignature, &request);
		if (status == B_ALREADY_RUNNING) {
			helper = BMessenger(kThumbnailerSignature);
			helper.SendMessage(&request);
		} else if (status == B_OK)
			helper = BMessenger(kThumbnailerSignature);
	}
}


// Called with sPendingLock held.
static void
prune_pending(bigtime_t now)
{
	if (sPending.size() < kPendingPruneAt)
		return;
	std::map<node_ref, PendingThumbnail>::iterator it = sPending.begin();
	while (it != sPending.end()) {
		if (now - it->second.asked >= kAskAgainAfter)
			sPending.erase(it++);
		else
			++it;
	}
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
	prune_pending(now);
	PendingThumbnail pending = { st.st_mtime, now };
	sPending[*model->NodeRef()] = pending;
	pendingLock.Unlock();

	BPath path(model->EntryRef());
	if (path.InitCheck() != B_OK)
		return path.InitCheck();

	BAutolock requestLock(sPendingLock);
	sRequests.push_back(BString(path.Path()));
	if (sSender < 0) {
		sSender = spawn_thread(send_thumbnail_requests, "thumbnail requests",
			B_LOW_PRIORITY, NULL);
		if (sSender < B_OK) {
			status_t status = sSender;
			sSender = -1;
			sRequests.clear();
			return status;
		}
		resume_thread(sSender);
	}
	return B_BUSY;
}


// Whether thumbnails of files on this disk live in their attributes, as
// r5_file_set_thumbnail() decides. Then the R5 cache holds none of them.
static bool
keeps_thumbnail_attributes(dev_t device)
{
	fs_info info;
	return fs_stat_dev(device, &info) == 0
		&& (info.flags & B_FS_HAS_ATTR) != 0
		&& (info.flags & B_FS_IS_READONLY) == 0;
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

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// a folder has no thumbnail: no attribute reads for it
	if (model->IsDirectory())
		return B_NOT_SUPPORTED;
// SPDX-SnippetEnd

	// look for a thumbnail in an attribute
	time_t modtime;
	int64_t thumbnailCreated;
	if (node->GetModificationTime(&modtime) == B_OK
		&& node->ReadAttr(kAttrThumbnailCreationTime, B_TIME_TYPE, 0,
			&thumbnailCreated, sizeof(int64_t)) == sizeof(int64_t)) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		syslog(LOG_INFO, "r5-thumb-debug attr %s type=%s created=%lld mtime=%lld fresh=%d",
			model->Name(), model->MimeType(), (long long)thumbnailCreated,
			(long long)modtime, thumbnailCreated > modtime ? 1 : 0);
// SPDX-SnippetEnd
		if (thumbnailCreated > modtime) {
			// file has not changed, try to return an existing thumbnail
			attr_info attrInfo;
			if (node->GetAttrInfo(kAttrThumbnail, &attrInfo) == B_OK) {
				BMallocIO webpData;
				webpData.SetSize(attrInfo.size);
				if (node->ReadAttr(kAttrThumbnail, attrInfo.type, 0,
						(void*)webpData.Buffer(), attrInfo.size) == attrInfo.size) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
					// The decoded picture was copied and leaked here, and
					// a damaged attribute gave an empty bitmap that was
					// scaled anyway. Scale on the CPU to the icon's size,
					// the picture centred in its own shape.
					BBitmap* decoded = BTranslationUtils::GetBitmap(&webpData);
					// #4983's temporary debug line, for one debug run
					syslog(LOG_INFO, "r5-thumb-debug decode %s size=%lld attrtype=0x%lx "
						"init=0x%lx bounds=%gx%g cs=0x%x icon=%gx%g iconcs=0x%x",
						model->Name(), (long long)attrInfo.size,
						(unsigned long)attrInfo.type,
						(unsigned long)(decoded != NULL ? decoded->InitCheck() : B_ERROR),
						decoded != NULL ? decoded->Bounds().Width() + 1 : 0.0f,
						decoded != NULL ? decoded->Bounds().Height() + 1 : 0.0f,
						decoded != NULL ? (unsigned)decoded->ColorSpace() : 0u,
						icon->Bounds().Width() + 1, icon->Bounds().Height() + 1,
						(unsigned)icon->ColorSpace());
					BBitmap* scaled = NULL;
					if (decoded != NULL && decoded->IsValid()) {
						scaled = r5_bitmap_icon_scaled(decoded,
							icon->Bounds().IntegerWidth() + 1);
					}
					delete decoded;
					// A picture with nothing visible is not shown (#4983).
					// Checked on the B_RGBA32 copy: the icon may be another
					// color space, where the check cannot see alpha.
					if (scaled != NULL && !r5_bitmap_has_visible_pixel(scaled)) {
						delete scaled;
						scaled = NULL;
					}
					result = scaled != NULL ? icon->ImportBits(scaled)
						: B_BAD_DATA;
					delete scaled;
					syslog(LOG_INFO, "r5-thumb-debug import %s result=0x%lx", model->Name(),
						(unsigned long)result);
// SPDX-SnippetEnd
					// we found a thumbnail
					if (result == B_OK)
						return result;
				}
			}
			// else we did not find a thumbnail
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
	// The attribute was read above from the open node. Only a disk without
	// writable attributes keeps thumbnails in the R5 cache, and only there
	// is the cache read (a path lookup, a stat and the file).
	status_t r5CacheResult = B_NOT_SUPPORTED;
	if (!keeps_thumbnail_attributes(model->NodeRef()->device))
		r5CacheResult = GetThumbnailFromCache(model, icon);
	syslog(LOG_INFO, "r5-thumb-debug cache %s result=0x%lx", model->Name(),
		(unsigned long)r5CacheResult);
	if (r5CacheResult == B_OK)
		return B_OK;

	if (ShouldGenerateThumbnail(model->MimeType())) {
		status_t r5GenerateResult = GenerateThumbnail(model);
		syslog(LOG_INFO, "r5-thumb-debug generate %s result=0x%lx", model->Name(),
			(unsigned long)r5GenerateResult);
		return r5GenerateResult;
	}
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
