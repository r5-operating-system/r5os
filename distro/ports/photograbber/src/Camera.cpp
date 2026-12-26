/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Where photos come from: a camera on USB, or a memory card.
 */


#include "Camera.h"

#include <Bitmap.h>
#include <DataIO.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <Path.h>
#include <TranslationUtils.h>
#include <USBKit.h>
#include <Volume.h>

#include <sys/stat.h>

#include <memory>
#include <vector>

#include "Ptp.h"


static const uint8 kImageClass = 6;
static const uint8 kStillSubclass = 1;
static const uint8 kPtpProtocol = 1;

static const bigtime_t kUsbTimeout = 15000000;
	// a camera can have to start its card first

static const char* const kCardFolder = "DCIM";
	// the name every camera uses (DCF)
static const int32 kDeepestFolder = 6;
static const size_t kExifRoom = 128 * 1024;
	// the segment with the small picture is within the first two
static const size_t kCopySize = 256 * 1024;


// #pragma mark - UsbCamera


class UsbCamera : public Camera, private Ptp::Transport {
public:
								UsbCamera(const char* path,
									const std::atomic<bool>& giveUp);
	virtual						~UsbCamera();

	virtual	status_t			Open();
	virtual	int32				CountFiles() const;
	virtual	status_t			FileAt(int32 index, Photo* photo);
	virtual	BBitmap*			Thumbnail(const Photo& photo);
	virtual	status_t			Copy(const Photo& photo, BPositionIO& target);
	virtual	bool				CanRemove() const;
	virtual	status_t			Remove(const Photo& photo);

private:
	virtual	bool				Write(const void* data, size_t size);
	virtual	long				Read(void* data, size_t size);

			bool				_FindInterface();
			status_t			_Status(Ptp::result result) const;

			const std::atomic<bool>& fGiveUp;
			BUSBDevice			fDevice;
			const BUSBEndpoint*	fIn;
			const BUSBEndpoint*	fOut;
			Ptp::Session		fSession;
			bool				fOpen;
			status_t			fUsbStatus;
			std::vector<uint32_t> fHandles;
};


UsbCamera::UsbCamera(const char* path, const std::atomic<bool>& giveUp)
	:
	fGiveUp(giveUp),
	fDevice(path),
	fIn(NULL),
	fOut(NULL),
	fSession(this),
	fOpen(false),
	fUsbStatus(B_OK)
{
}


UsbCamera::~UsbCamera()
{
	if (fOpen && !fGiveUp && fUsbStatus == B_OK)
		fSession.Close();
}


bool
UsbCamera::_FindInterface()
{
	const BUSBConfiguration* const configuration
		= fDevice.ActiveConfiguration();
	if (configuration == NULL)
		return false;
	for (uint32 i = 0; i < configuration->CountInterfaces(); i++) {
		const BUSBInterface* const interface = configuration->InterfaceAt(i);
		if (interface == NULL || interface->Class() != kImageClass
			|| interface->Subclass() != kStillSubclass
			|| interface->Protocol() != kPtpProtocol) {
			continue;
		}
		fIn = NULL;
		fOut = NULL;
		for (uint32 j = 0; j < interface->CountEndpoints(); j++) {
			const BUSBEndpoint* const endpoint = interface->EndpointAt(j);
			if (endpoint == NULL || !endpoint->IsBulk())
				continue;
			if (endpoint->IsInput() && fIn == NULL)
				fIn = endpoint;
			else if (endpoint->IsOutput() && fOut == NULL)
				fOut = endpoint;
		}
		if (fIn != NULL && fOut != NULL)
			return true;
	}
	return false;
}


status_t
UsbCamera::_Status(Ptp::result result) const
{
	switch (result) {
		case Ptp::kOK:
			return B_OK;
		case Ptp::kNoConnection:
			return fUsbStatus != B_OK ? fUsbStatus : B_IO_ERROR;
		case Ptp::kRefused:
			if (fSession.Response() == Ptp::kWriteProtected)
				return B_READ_ONLY_DEVICE;
			return fSession.Response() == Ptp::kAccessDenied
				? B_PERMISSION_DENIED : B_ERROR;
		case Ptp::kStopped:
			return B_CANCELED;
		default:
			return B_BAD_DATA;
	}
}


status_t
UsbCamera::Open()
{
	if (fDevice.InitCheck() != B_OK || !_FindInterface())
		return B_DEV_NOT_READY;
	std::string model;
	Ptp::result result = fSession.Open(&model);
	if (result == Ptp::kOK) {
		fOpen = true;
		result = fSession.GetHandles(&fHandles);
	}
	return _Status(result);
}


int32
UsbCamera::CountFiles() const
{
	return (int32)fHandles.size();
}


status_t
UsbCamera::FileAt(int32 index, Photo* photo)
{
	Ptp::ObjectInfo info;
	const Ptp::result result = fSession.GetInfo(fHandles[index], &info);
	if (result == Ptp::kRefused || result == Ptp::kBadAnswer) {
		// Only this one: the others can be good.
		return B_ENTRY_NOT_FOUND;
	}
	if (result != Ptp::kOK)
		return _Status(result);
	const photo_kind kind = kind_of_name(info.name);
	if (kind == kOtherFile)
		return B_ENTRY_NOT_FOUND;
	photo->name = info.name;
	photo->size = info.size == UINT32_MAX ? kUnknownSize : info.size;
	photo->taken = info.taken;
	photo->isFilm = kind == kFilm;
	photo->handle = fHandles[index];
	return B_OK;
}


BBitmap*
UsbCamera::Thumbnail(const Photo& photo)
{
	std::vector<uint8_t> data;
	if (fSession.GetThumbnail(photo.handle, &data) != Ptp::kOK
		|| data.empty()) {
		return NULL;
	}
	BMemoryIO stream((const void*)data.data(), data.size());
	return BTranslationUtils::GetBitmap(&stream);
}


status_t
UsbCamera::Copy(const Photo& photo, BPositionIO& target)
{
	status_t written = B_OK;
	const Ptp::result result = fSession.GetObject(photo.handle,
		[&target, &written](const uint8_t* data, size_t size) {
			written = target.WriteExactly(data, size);
			return written == B_OK;
		});
	return written != B_OK ? written : _Status(result);
}


bool
UsbCamera::CanRemove() const
{
	return fSession.CanDelete();
}


status_t
UsbCamera::Remove(const Photo& photo)
{
	return _Status(fSession.Delete(photo.handle));
}


bool
UsbCamera::Write(const void* data, size_t size)
{
	if (fGiveUp || fUsbStatus != B_OK)
		return false;
	const ssize_t written = fOut->BulkTransfer(const_cast<void*>(data), size,
		kUsbTimeout);
	if (written == (ssize_t)size)
		return true;
	fUsbStatus = written < 0 ? (status_t)written : B_IO_ERROR;
	return false;
}


long
UsbCamera::Read(void* data, size_t size)
{
	if (fGiveUp || fUsbStatus != B_OK)
		return -1;
	const ssize_t read = fIn->BulkTransfer(data, size, kUsbTimeout);
	if (read < 0)
		fUsbStatus = (status_t)read;
	return read;
}


// #pragma mark - CardCamera


class CardCamera : public Camera {
public:
								CardCamera(const char* path,
									const std::atomic<bool>& giveUp);

	virtual	status_t			Open();
	virtual	int32				CountFiles() const;
	virtual	status_t			FileAt(int32 index, Photo* photo);
	virtual	BBitmap*			Thumbnail(const Photo& photo);
	virtual	status_t			Copy(const Photo& photo, BPositionIO& target);
	virtual	bool				CanRemove() const;
	virtual	status_t			Remove(const Photo& photo);

private:
			void				_Collect(BDirectory& folder, int32 depth);

			const std::atomic<bool>& fGiveUp;
			BString				fPath;
			bool				fReadOnly;
			std::vector<std::string> fFiles;
};


CardCamera::CardCamera(const char* path, const std::atomic<bool>& giveUp)
	:
	fGiveUp(giveUp),
	fPath(path),
	fReadOnly(true)
{
}


void
CardCamera::_Collect(BDirectory& folder, int32 depth)
{
	BEntry entry;
	while (!fGiveUp && folder.GetNextEntry(&entry) == B_OK) {
		// A link is neither, so nothing outside the card is found.
		if (entry.IsDirectory()) {
			BDirectory inside(&entry);
			if (depth < kDeepestFolder && inside.InitCheck() == B_OK)
				_Collect(inside, depth + 1);
		} else if (entry.IsFile()) {
			BPath path;
			if (entry.GetPath(&path) == B_OK
				&& kind_of_name(path.Leaf()) != kOtherFile) {
				fFiles.push_back(path.Path());
			}
		}
	}
}


status_t
CardCamera::Open()
{
	BPath path(fPath, kCardFolder);
	BDirectory folder(path.Path());
	const status_t status = folder.InitCheck();
	if (status != B_OK)
		return status;
	struct stat info;
	if (folder.GetStat(&info) == B_OK)
		fReadOnly = BVolume(info.st_dev).IsReadOnly();
	_Collect(folder, 0);
	return B_OK;
}


int32
CardCamera::CountFiles() const
{
	return (int32)fFiles.size();
}


status_t
CardCamera::FileAt(int32 index, Photo* photo)
{
	struct stat info;
	if (lstat(fFiles[index].c_str(), &info) != 0)
		return B_ENTRY_NOT_FOUND;
	photo->path = fFiles[index];
	photo->name = BPath(photo->path.c_str()).Leaf();
	photo->size = (uint64_t)info.st_size;
	photo->taken = info.st_mtime;
	photo->isFilm = kind_of_name(photo->name) == kFilm;
	return B_OK;
}


BBitmap*
CardCamera::Thumbnail(const Photo& photo)
{
	if (photo.isFilm)
		return NULL;
	BFile file(photo.path.c_str(), B_READ_ONLY);
	if (file.InitCheck() != B_OK)
		return NULL;
	std::vector<uint8_t> start(kExifRoom);
	const ssize_t size = file.ReadAt(0, start.data(), start.size());
	size_t offset;
	size_t length;
	if (size > 0 && find_exif_thumbnail(start.data(), (size_t)size, &offset,
			&length)) {
		BMemoryIO stream((const void*)&start[offset], length);
		if (BBitmap* const small = BTranslationUtils::GetBitmap(&stream))
			return small;
	}
	return BTranslationUtils::GetBitmap(&file);
}


status_t
CardCamera::Copy(const Photo& photo, BPositionIO& target)
{
	BFile file(photo.path.c_str(), B_READ_ONLY);
	status_t status = file.InitCheck();
	std::vector<uint8_t> data(kCopySize);
	while (status == B_OK) {
		if (fGiveUp)
			return B_CANCELED;
		const ssize_t size = file.Read(data.data(), data.size());
		if (size == 0)
			break;
		status = size < 0 ? (status_t)size
			: target.WriteExactly(data.data(), (size_t)size);
	}
	return status;
}


bool
CardCamera::CanRemove() const
{
	return !fReadOnly;
}


status_t
CardCamera::Remove(const Photo& photo)
{
	return BEntry(photo.path.c_str()).Remove();
}


Camera*
new_camera(const CameraSource& source, const std::atomic<bool>& giveUp)
{
	if (source.isCard)
		return new CardCamera(source.path, giveUp);
	return new UsbCamera(source.path, giveUp);
}
