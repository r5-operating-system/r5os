/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Reads and copies in its own thread, so that the window goes on.
 */


#include "CameraWorker.h"

#include <Bitmap.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <Mime.h>
#include <Path.h>
#include <View.h>

#include <R5Storage.h>

#include <errno.h>
#include <sys/stat.h>

#include <algorithm>


static const uint32 kMsgList = 'cwli';
static const uint32 kMsgNextThumbnail = 'cwnt';

static const bigtime_t kSendTimeout = 500000;
static const size_t kBatch = 40;
static const int kMostNumbers = 1000;
static const mode_t kFolderMode = 0755;


CameraWorker::CameraWorker(int32 number, const CameraSource& source,
	const BMessenger& window, const BSize& thumbnail)
	:
	BLooper("camera"),
	fNumber(number),
	fWindow(window),
	fThumbnailSize(thumbnail),
	fStop(false),
	fGiveUp(false),
	fCamera(new_camera(source, fGiveUp))
{
	PostMessage(kMsgList);
}


CameraWorker::~CameraWorker()
{
}


void
CameraWorker::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgList:
			_List();
			break;
		case kMsgNextThumbnail:
			_NextThumbnail();
			break;
		case kMsgCopyPhotos:
			_Copy(*message);
			break;
		case kMsgDeletePhotos:
			_Delete(*message);
			break;
		default:
			BLooper::MessageReceived(message);
			break;
	}
}


/*!	The window can be busy with a question. Only when it waits for this thread
	to end there is no use in waiting for it.
*/
status_t
CameraWorker::_Send(BMessage& message)
{
	message.AddInt32("worker", fNumber);
	status_t status;
	do {
		status = fWindow.SendMessage(&message, (BHandler*)NULL, kSendTimeout);
	} while ((status == B_TIMED_OUT || status == B_WOULD_BLOCK) && !fGiveUp);
	return status;
}


void
CameraWorker::_SendPhotos(std::vector<Photo>* photos)
{
	if (photos->empty())
		return;
	std::vector<Photo>* const batch = new std::vector<Photo>(*photos);
	photos->clear();
	BMessage found(kMsgPhotosFound);
	found.AddPointer("photos", batch);
	if (_Send(found) != B_OK)
		delete batch;
}


void
CameraWorker::_List()
{
	status_t status = fCamera->Open();
	std::vector<Photo> batch;
	const int32 count = status == B_OK ? fCamera->CountFiles() : 0;
	for (int32 i = 0; i < count && !fGiveUp; i++) {
		Photo photo;
		const status_t found = fCamera->FileAt(i, &photo);
		if (found == B_ENTRY_NOT_FOUND)
			continue;
		if (found != B_OK) {
			status = found;
			break;
		}
		fPhotos.push_back(photo);
		batch.push_back(photo);
		if (batch.size() == kBatch)
			_SendPhotos(&batch);
	}
	_SendPhotos(&batch);

	BMessage listed(kMsgListed);
	listed.AddInt32("status", status);
	listed.AddBool("removable", status == B_OK && fCamera->CanRemove());
	_Send(listed);

	// The newest first: those are at the top.
	for (size_t i = 0; i < fPhotos.size(); i++)
		fThumbnails.push_back((int32)i);
	std::stable_sort(fThumbnails.begin(), fThumbnails.end(),
		[this](int32 one, int32 other) {
			return fPhotos[one].taken > fPhotos[other].taken;
		});
	if (status == B_OK)
		PostMessage(kMsgNextThumbnail);
}


// The middle of the picture, as large as it is shown.
static BBitmap*
cut_out(const BBitmap* picture, const BSize& size)
{
	const BRect all = picture->Bounds();
	if (!all.IsValid())
		return NULL;
	const BRect frame(0, 0, size.width, size.height);
	BBitmap* const small = new BBitmap(frame, B_RGB32, true);
	if (small->InitCheck() != B_OK) {
		delete small;
		return NULL;
	}
	const float scale = std::max((size.width + 1) / (all.Width() + 1),
		(size.height + 1) / (all.Height() + 1));
	const float width = (size.width + 1) / scale;
	const float height = (size.height + 1) / scale;
	BRect part(0, 0, width - 1, height - 1);
	part.OffsetTo(all.left + (all.Width() + 1 - width) / 2,
		all.top + (all.Height() + 1 - height) / 2);
	BView* const view = new BView(frame, "", B_FOLLOW_NONE, 0);
	small->AddChild(view);
	if (small->Lock()) {
		view->DrawBitmap(picture, part, frame, B_FILTER_BITMAP_BILINEAR);
		view->Sync();
		small->Unlock();
	}
	return small;
}


void
CameraWorker::_NextThumbnail()
{
	if (fThumbnails.empty() || fGiveUp)
		return;
	const int32 index = fThumbnails.front();
	fThumbnails.pop_front();
	const std::unique_ptr<BBitmap> picture(
		fCamera->Thumbnail(fPhotos[index]));
	if (picture != NULL && picture->InitCheck() == B_OK) {
		BBitmap* const small = cut_out(picture.get(), fThumbnailSize);
		BMessage thumbnail(kMsgThumbnail);
		thumbnail.AddInt32("index", index);
		thumbnail.AddPointer("bitmap", small);
		if (small != NULL && _Send(thumbnail) != B_OK)
			delete small;
	}
	// A message and not a loop, so that copying does not have to wait.
	PostMessage(kMsgNextThumbnail);
}


/*!	A photo has its own name only when all of it is there. A file with that
	name that is already there stays; the photo gets a number.
*/
status_t
CameraWorker::_CopyOne(const Photo& photo)
{
	BPath folder;
	status_t status = r5_find_user_folder(R5_USER_PICTURES_FOLDER, &folder,
		true);
	const std::string day = day_folder(photo.taken);
	if (status == B_OK && !day.empty()) {
		status = folder.Append(day.c_str());
		if (status == B_OK)
			status = create_directory(folder.Path(), kFolderMode);
	}
	if (status != B_OK)
		return status;

	const std::string name = safe_file_name(photo.name);
	const BPath whole(folder.Path(), name.c_str());
	struct stat info;
	if (lstat(whole.Path(), &info) == 0 && S_ISREG(info.st_mode)
		&& (uint64_t)info.st_size == photo.size
		&& info.st_mtime == photo.taken) {
		// copied before
		return B_OK;
	}

	const BPath part(folder.Path(), ("." + name + ".part").c_str());
	BFile file(part.Path(), B_READ_WRITE | B_CREATE_FILE | B_ERASE_FILE);
	status = file.InitCheck();
	if (status != B_OK)
		return status;
	status = fCamera->Copy(photo, file);
	off_t size = 0;
	if (status == B_OK)
		status = file.GetSize(&size);
	if (status == B_OK && photo.size != kUnknownSize
		&& (uint64_t)size != photo.size) {
		status = B_IO_ERROR;
	}
	// Somebody can delete it from the camera after this.
	if (status == B_OK)
		status = file.Sync();
	if (status == B_OK && photo.taken != 0)
		file.SetModificationTime(photo.taken);
	file.Unset();

	BEntry entry(part.Path());
	for (int i = 1; status == B_OK; i++) {
		status = entry.Rename(numbered_name(name, i).c_str(), false);
		if (status != B_FILE_EXISTS || i == kMostNumbers)
			break;
		status = B_OK;
	}
	if (status != B_OK) {
		entry.Remove();
		return status;
	}
	BPath copied;
	if (entry.GetPath(&copied) == B_OK) {
		update_mime_info(copied.Path(), false, false,
			B_UPDATE_MIME_INFO_NO_FORCE);
	}
	return B_OK;
}


void
CameraWorker::_Copy(const BMessage& message)
{
	fStop = fGiveUp.load();
	int32 index;
	for (int32 i = 0; !fStop && message.FindInt32("index", i, &index) == B_OK;
			i++) {
		if (index < 0 || index >= (int32)fPhotos.size())
			continue;
		const status_t status = _CopyOne(fPhotos[index]);
		BMessage copied(kMsgPhotoCopied);
		copied.AddInt32("index", index);
		copied.AddInt32("status", status);
		_Send(copied);
		// The next one has no room either.
		if (status == B_DEVICE_FULL)
			break;
	}
	BMessage done(kMsgWorkDone);
	_Send(done);
}


void
CameraWorker::_Delete(const BMessage& message)
{
	fStop = fGiveUp.load();
	int32 index;
	for (int32 i = 0; !fStop && message.FindInt32("index", i, &index) == B_OK;
			i++) {
		if (index < 0 || index >= (int32)fPhotos.size())
			continue;
		const status_t status = fCamera->Remove(fPhotos[index]);
		if (status == B_OK) {
			fThumbnails.erase(std::remove(fThumbnails.begin(),
				fThumbnails.end(), index), fThumbnails.end());
		}
		BMessage deleted(kMsgPhotoDeleted);
		deleted.AddInt32("index", index);
		deleted.AddInt32("status", status);
		_Send(deleted);
	}
	BMessage done(kMsgWorkDone);
	_Send(done);
}
