/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	cast_server plays a file of the person who is signed in on a TV
	(docs/design/CHROMECAST.md). libr5media.so starts it when something has to
	play (BCastPlayer::Load()), and it quits by itself when the TV is done.

	It runs as that person, never as root, and only does what a program of the
	same person asks: the requests come in through a port where the kernel names
	the sender.
*/


#include <Application.h>
#include <Autolock.h>
#include <Bitmap.h>
#include <BitmapStream.h>
#include <CastKit.h>
#include <Catalog.h>
#include <DataIO.h>
#include <Entry.h>
#include <OS.h>
#include <Path.h>
#include <PowerRoster.h>
#include <Roster.h>
#include <TranslationDefs.h>
#include <TranslatorFormats.h>
#include <TranslatorRoster.h>
#include <View.h>

#include <R5Admin.h>
#include <R5CastProtocol.h>
#include <R5Pebble.h>

#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <new>

#include "CastSession.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "CastServer"


using namespace BCastKit;


// The largest picture that a device shows (Google, "Supported Media").
static const float kPictureWidth = 1280;
static const float kPictureHeight = 720;
static const float kPebbleSide = 280;
static const rgb_color kPictureColor = { 13, 19, 32, 255 };

static const bigtime_t kPulse = 1000000;
// After the end of a song or picture the next one may follow, and the TV need
// not start again for it.
static const bigtime_t kWaitForMore = 10000000;
static const int32 kMaxWatchers = 16;
// A paused film and a photo have no end. After this long the computer may
// sleep.
static const bigtime_t kStillLimit = 30 * 60 * 1000000LL;

static const uint32 kMsgQuitWhenIdle = 'csQi';


/*!	The pebble on a dark ground, without text (owner, 30 Dec 2026), as PNG.
	Empty when that fails: then the film starts without it.
*/
static std::string
make_picture()
{
	BBitmap* pebble = r5_pebble_bitmap(kPebbleSide);
	if (pebble == NULL)
		return "";
	const BRect frame(0, 0, kPictureWidth - 1, kPictureHeight - 1);
	BBitmap* picture = new(std::nothrow) BBitmap(frame, B_RGB32, true);
	BView* view = new(std::nothrow) BView(frame, "picture", 0, B_WILL_DRAW);
	if (picture == NULL || view == NULL || picture->InitCheck() != B_OK
		|| !picture->Lock()) {
		delete view;
		delete picture;
		delete pebble;
		return "";
	}
	picture->AddChild(view);
	view->SetHighColor(kPictureColor);
	view->FillRect(frame);
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	const BRect size = pebble->Bounds();
	view->DrawBitmap(pebble, BPoint(
		floorf((frame.Width() - size.Width()) / 2),
		floorf((frame.Height() - size.Height()) / 2)));
	view->Sync();
	picture->Unlock();
	delete pebble;

	// The stream owns the picture from here on.
	BBitmapStream stream(picture);
	BMallocIO data;
	BTranslatorRoster* roster = BTranslatorRoster::Default();
	if (roster == NULL || roster->Translate(&stream, NULL, NULL, &data,
			B_PNG_FORMAT) != B_OK) {
		return "";
	}
	return std::string((const char*)data.Buffer(), data.BufferLength());
}


class CastServer : public BApplication {
public:
								CastServer();
	virtual						~CastServer();

	virtual	void				ReadyToRun();
	virtual	bool				QuitRequested();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				Pulse();

private:
	static	void				_HandleRequest(BMessage* request,
									const r5_admin_sender& sender,
									BMessage* reply, void* self);
	static	status_t			_OpenFile(BMessage* request, CastFile*& _file);
			status_t			_Load(BMessage* request, CastFile* file,
									BMessage* reply);
			void				_Watch(BMessage* request, bool watch);
			void				_Tell();
			void				_LookAtSession();
			void				_DeleteOld(bool wait);
			bool				_IsIdle();

			port_id				fPort;

	// Guards the rest. Not the lock of the looper: the thread of the port waits
	// for this one, and the looper waits for that thread when it quits.
			BLocker				fLock;
			bool				fQuitting;
			CastSession*		fSession;
			BObjectList<CastSession> fOld;
			BObjectList<BMessenger, true> fWatchers;
			int32				fLastID;
			bigtime_t			fIdleSince;
			bigtime_t			fStillSince;
				// -1 while something plays
			std::string			fPicture;
			BPowerKit::BPowerHold* fHold;
};


CastServer::CastServer()
	:
	BApplication(kCastServerSignature),
	fPort(-1),
	fLock("cast server"),
	fQuitting(false),
	fSession(NULL),
	fOld(4),
	fWatchers(4),
	// Not from 0: a window may still know a number of the server before this one.
	fLastID((int32)(system_time() / 1000000)),
	fIdleSince(system_time()),
	fStillSince(-1),
	fHold(NULL)
{
}


CastServer::~CastServer()
{
	if (fSession != NULL) {
		fSession->Stop();
		fOld.AddItem(fSession);
	}
	_DeleteOld(true);
	delete fHold;
}


void
CastServer::ReadyToRun()
{
	fPicture = make_picture();
	const status_t status = r5_admin_port_start("cast requests",
		&_HandleRequest, this, &fPort);
	if (status != B_OK) {
		fprintf(stderr, "cast_server: no port: %s\n", strerror(status));
		Quit();
		return;
	}
	SetPulseRate(kPulse);
}


/*!	Log out ends it as well: the TV stops, and nothing of this person stays
	reachable.
*/
bool
CastServer::QuitRequested()
{
	fLock.Lock();
	fQuitting = true;
	if (fSession != NULL)
		fSession->Stop();
	fLock.Unlock();
	if (fPort >= 0) {
		r5_admin_port_stop(fPort);
		fPort = -1;
	}
	return true;
}


void
CastServer::MessageReceived(BMessage* message)
{
	if (message->what == R5_ADMIN_PORT_REQUEST && fPort < 0) {
		// Not ready yet, or on its way out. The caller tries again.
		message->SendReply(B_NO_REPLY);
		return;
	}
	if (r5_admin_port_reply(message, fPort))
		return;
	if (message->what == kMsgSessionChanged) {
		_LookAtSession();
		return;
	}
	if (message->what == kMsgQuitWhenIdle) {
		// A new film may have come in the meantime. From here on it is refused,
		// and the caller starts a new server.
		fLock.Lock();
		const bool quit = _IsIdle();
		fQuitting = fQuitting || quit;
		fLock.Unlock();
		if (quit)
			PostMessage(B_QUIT_REQUESTED);
		return;
	}
	BApplication::MessageReceived(message);
}


void
CastServer::Pulse()
{
	BAutolock _(fLock);
	_DeleteOld(false);
	if (fSession != NULL) {
		BMessage status;
		fSession->GetStatus(&status);
		if (BCastStatus(status).State() == B_CAST_PLAYING)
			_Tell();
	}
	if (_IsIdle())
		PostMessage(kMsgQuitWhenIdle);
}


/*!	With the lock held. Stopped, or lost: there is nothing to wait for. After
	the end of a file the next one may follow.
*/
bool
CastServer::_IsIdle()
{
	return (fSession != NULL && fSession->IsGone())
		|| (fIdleSince >= 0 && system_time() - fIdleSince > kWaitForMore);
}


/*!	In the thread of the port. Only for programs of the same person: another
	person, who may be signed in at the same time, could otherwise have a file
	sent that is not theirs.
*/
/*static*/ void
CastServer::_HandleRequest(BMessage* request, const r5_admin_sender& sender,
	BMessage* reply, void* _self)
{
	if (sender.uid != geteuid()) {
		reply->AddInt32("error", B_NOT_ALLOWED);
		return;
	}
	CastServer* self = (CastServer*)_self;
	// Without the lock: a disk that does not answer must not hold up the rest.
	CastFile* file = NULL;
	status_t status = B_OK;
	if (request->what == kMsgCastLoad)
		status = _OpenFile(request, file);
	BAutolock _(self->fLock);

	switch (request->what) {
		case kMsgCastLoad:
			if (status == B_OK)
				status = self->_Load(request, file, reply);
			break;
		case kMsgCastWatch:
		case kMsgCastUnwatch:
			self->_Watch(request, request->what == kMsgCastWatch);
			break;
		case kMsgCastGetStatus:
			if (self->fSession != NULL)
				self->fSession->GetStatus(reply);
			else
				status = B_NAME_NOT_FOUND;
			break;
		case kMsgCastStop:
			if (self->fSession != NULL)
				self->fSession->Stop();
			break;
		case kMsgCastPlay:
		case kMsgCastPause:
		case kMsgCastSeek:
		case kMsgCastVolume:
		case kMsgCastMute:
			if (self->fSession != NULL)
				self->fSession->Post(new(std::nothrow) BMessage(*request));
			break;
		default:
			status = B_BAD_VALUE;
			break;
	}
	reply->AddInt32("error", status);
}


/*static*/ status_t
CastServer::_OpenFile(BMessage* request, CastFile*& _file)
{
	entry_ref ref;
	const char* type;
	if (request->FindRef("refs", &ref) != B_OK
		|| request->FindString("type", &type) != B_OK) {
		return B_BAD_VALUE;
	}
	// The name of the type goes into a header of the file server.
	if (strpbrk(type, "\r\n") != NULL)
		return B_BAD_VALUE;
	BPath path;
	status_t status = BEntry(&ref, true).GetPath(&path);
	if (status != B_OK)
		return status;
	CastFile* file = new(std::nothrow) CastFile;
	if (file == NULL)
		return B_NO_MEMORY;
	file->file = open(path.Path(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
	if (file->file < 0) {
		status = errno;
		delete file;
		return status;
	}
	file->type = type;
	file->title = request->GetString("title", ref.name);
	file->position = request->GetInt64("position", 0);
	_file = file;
	return B_OK;
}


/*!	With the lock held. Takes the file. */
status_t
CastServer::_Load(BMessage* request, CastFile* file, BMessage* reply)
{
	BMessage archive;
	status_t status = fQuitting ? B_SHUTTING_DOWN
		: request->FindMessage("device", &archive);
	const BCastDevice device(archive);
	if (status == B_OK)
		status = device.InitCheck();
	if (status != B_OK) {
		delete file;
		return status;
	}
	file->session = ++fLastID;

	if (fSession != NULL && fSession->CanLoad()
		&& strcmp(fSession->Device().ID(), device.ID()) == 0
		&& strcmp(fSession->Device().Address(), device.Address()) == 0) {
		fSession->Load(file);
	} else {
		if (fSession != NULL) {
			// Ends by itself; Pulse() deletes it.
			fSession->Stop();
			fOld.AddItem(fSession);
			fSession = NULL;
		}
		fSession = new(std::nothrow) CastSession(device, fPicture,
			BMessenger(this));
		if (fSession == NULL) {
			delete file;
			return B_NO_MEMORY;
		}
		status = fSession->Start(file);
		if (status != B_OK) {
			delete fSession;
			fSession = NULL;
			fIdleSince = system_time();
			return status;
		}
	}
	reply->AddInt32("session", fLastID);
	fIdleSince = -1;
	PostMessage(kMsgSessionChanged);
	return B_OK;
}


void
CastServer::_Watch(BMessage* request, bool watch)
{
	BMessenger target;
	if (request->FindMessenger("target", &target) != B_OK)
		return;
	for (int32 i = fWatchers.CountItems() - 1; i >= 0; i--) {
		if (*fWatchers.ItemAt(i) == target)
			delete fWatchers.RemoveItemAt(i);
	}
	if (!watch || fWatchers.CountItems() >= kMaxWatchers)
		return;
	BMessenger* copy = new(std::nothrow) BMessenger(target);
	if (copy != NULL && !fWatchers.AddItem(copy))
		delete copy;
	_Tell();
}


void
CastServer::_Tell()
{
	if (fSession == NULL)
		return;
	BMessage status(B_CAST_STATUS_CHANGED);
	fSession->GetStatus(&status);
	for (int32 i = fWatchers.CountItems() - 1; i >= 0; i--) {
		// Never waits for a window that is busy.
		const status_t error = fWatchers.ItemAt(i)->SendMessage(&status,
			(BHandler*)NULL, 0);
		if (error != B_OK && error != B_WOULD_BLOCK && error != B_TIMED_OUT)
			delete fWatchers.RemoveItemAt(i);
	}
}


void
CastServer::_LookAtSession()
{
	BAutolock locker(fLock);
	_DeleteOld(false);
	if (fSession == NULL)
		return;
	_Tell();

	BMessage message;
	fSession->GetStatus(&message);
	const BCastStatus status(message);
	const bool active = status.IsActive() && !fSession->IsGone();
	const bool gone = fSession->IsGone();
	if (active)
		fIdleSince = -1;
	else if (!gone && fIdleSince < 0)
		fIdleSince = system_time();
	if (!active || (status.State() != B_CAST_PAUSED && !status.IsPicture()))
		fStillSince = -1;
	else if (fStillSince < 0)
		fStillSince = system_time();
	const bool still = fStillSince >= 0
		&& system_time() - fStillSince > kStillLimit;
	// The rest asks another server, and only this thread uses fHold.
	locker.Unlock();
	if (active && !still) {
		if (fHold == NULL) {
			// The screen may go off, but the TV needs this computer.
			fHold = new(std::nothrow) BPowerKit::BPowerHold(B_HOLD_SYSTEM_AWAKE,
				B_TRANSLATE("Playing on a TV"));
		}
		return;
	}
	// No hold, and a picture or a paused film stays on the TV as long as the
	// computer is on.
	delete fHold;
	fHold = NULL;
	if (gone) {
		// Who watches has the last status already.
		PostMessage(kMsgQuitWhenIdle);
	}
}


/*!	Deletes the sessions with other TVs that are done; with \a wait all of them.
	A session needs up to some seconds to say goodbye to a TV that is gone.
*/
void
CastServer::_DeleteOld(bool wait)
{
	for (int32 i = fOld.CountItems() - 1; i >= 0; i--) {
		if (wait || fOld.ItemAt(i)->IsGone())
			delete fOld.RemoveItemAt(i);
	}
}


int
main()
{
	// Login never starts it, and the system must not: a file server of root
	// could give any file.
	if (geteuid() == 0) {
		fprintf(stderr, "cast_server: runs only as a person who is signed "
			"in\n");
		return 1;
	}
	// A TV that is gone must not end the server: OpenSSL writes to its socket
	// without MSG_NOSIGNAL.
	signal(SIGPIPE, SIG_IGN);

	CastServer server;
	server.Run();
	return 0;
}
