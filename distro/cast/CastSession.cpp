/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "CastSession.h"

#include <Autolock.h>
#include <DataIO.h>
#include <OS.h>
#include <SecureSocket.h>

#include <Json.h>
#include <JsonTextWriter.h>
#include <R5CastProtocol.h>
#include <R5Security.h>

#include <arpa/inet.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <syslog.h>
#include <unistd.h>

#include <algorithm>
#include <new>

#include "CastMessage.h"


using namespace BCastKit;


#define CAST_SPACE "urn:x-cast:com.google.cast."
static const char* const kConnectionSpace = CAST_SPACE "tp.connection";
static const char* const kHeartbeatSpace = CAST_SPACE "tp.heartbeat";
static const char* const kReceiverSpace = CAST_SPACE "receiver";
static const char* const kMediaSpace = CAST_SPACE "media";

static const char* const kSender = "sender-0";
static const char* const kReceiver = "receiver-0";
// Google's Default Media Receiver, the player that needs no account.
static const char* const kPlayerID = "CC1AD845";

static const bigtime_t kConnectTimeout = 8000000;
static const bigtime_t kSocketTimeout = 1000000;
static const bigtime_t kLaunchTimeout = 20000000;
static const bigtime_t kPictureTimeout = 6000000;
static const bigtime_t kPictureTime = 2000000;
	// how long the pebble stays (owner, 30 Dec 2026)
static const bigtime_t kLoadTimeout = 30000000;
static const bigtime_t kPingInterval = 5000000;
// Three pings without a word: the TV is gone.
static const bigtime_t kSilenceTimeout = 15000000;
static const bigtime_t kWriteTimeout = 5000000;
static const bigtime_t kLookAgain = 100000;
static const int32 kMaxRequests = 64;
// How long the TV may take to answer a new volume.
static const bigtime_t kVolumeTimeout = 3000000;


/*!	The certificate of a device is its own, so there is nothing to check it
	with (docs/design/CHROMECAST.md, "Safety"): the person chose the device by
	name. IppTls.cpp does the same for a printer.
*/
class CastSocket : public BSecureSocket {
public:
	virtual bool CertificateVerificationFailed(BCertificate&, const char*)
	{
		return true;
	}

	// From another thread, to end a call that waits.
	void Break()
	{
		const int socket = Socket();
		if (socket >= 0)
			shutdown(socket, SHUT_RDWR);
	}
};


/*!	One JSON object, written with BJsonTextWriter. */
class JsonObject {
public:
	JsonObject()
		:
		fWriter(&fData)
	{
		fWriter.WriteObjectStart();
	}

	void Add(const char* name, const char* value)
	{
		fWriter.WriteObjectName(name);
		fWriter.WriteString(value);
	}

	void AddInt(const char* name, int64 value)
	{
		fWriter.WriteObjectName(name);
		fWriter.WriteInteger(value);
	}

	void AddDouble(const char* name, double value)
	{
		fWriter.WriteObjectName(name);
		fWriter.WriteDouble(value);
	}

	void AddBool(const char* name, bool value)
	{
		fWriter.WriteObjectName(name);
		fWriter.WriteBoolean(value);
	}

	void Open(const char* name)
	{
		fWriter.WriteObjectName(name);
		fWriter.WriteObjectStart();
	}

	void Close()
	{
		fWriter.WriteObjectEnd();
	}

	BString Text()
	{
		fWriter.WriteObjectEnd();
		fWriter.Complete();
		return BString((const char*)fData.Buffer(),
			(int32)fData.BufferLength());
	}

private:
			BMallocIO			fData;
			BJsonTextWriter		fWriter;
};


/*!	A time of the TV, in seconds, as microseconds. A device can send any number,
	also one that is not a time.
*/
static bigtime_t
to_microseconds(double seconds)
{
	if (!isfinite(seconds) || seconds <= 0)
		return 0;
	return (bigtime_t)(std::min(seconds, 1000.0 * 3600) * 1000000);
}


static int32
to_int(const BMessage& message, const char* name, int32 fallback)
{
	const double value = message.GetDouble(name, fallback);
	if (!isfinite(value) || value < -2147483647.0 || value > 2147483647.0)
		return fallback;
	return (int32)value;
}


/*!	The volume that a request asks for, from 0 to 1. */
static float
level_of(const BMessage& request)
{
	const float level = request.GetFloat("volume", 0);
	return isfinite(level) ? std::max(0.0f, std::min(level, 1.0f)) : 0;
}


/*!	128 random bits, as 32 digits. Empty when there are none. */
static std::string
make_secret()
{
	uint8 bytes[16];
	if (BSecurityKit::BRandom::Fill(bytes, sizeof(bytes)) != B_OK)
		return "";
	char text[2 * sizeof(bytes) + 1];
	for (size_t i = 0; i < sizeof(bytes); i++)
		snprintf(text + 2 * i, 3, "%02x", bytes[i]);
	return text;
}


/*!	Never waits: when the owner's port is full, it will look anyway. */
static void
tell(const BMessenger& owner)
{
	BMessage message(kMsgSessionChanged);
	owner.SendMessage(&message, (BHandler*)NULL, 0);
}


// #pragma mark - CastFile


CastFile::CastFile()
	:
	file(-1),
	position(0),
	session(-1)
{
}


CastFile::~CastFile()
{
	if (file >= 0)
		close(file);
}


// #pragma mark - CastSession


CastSession::CastSession(const BCastDevice& device, const std::string& picture,
	const BMessenger& owner)
	:
	fDevice(device),
	fPicture(picture),
	fOwner(owner),
	fThread(-1),
	fStopping(0),
	fGone(0),
	fSocket(NULL),
	fFile(NULL),
	fStep(kStepLaunch),
	fStepEnd(0),
	fLastHeard(0),
	fLastPing(0),
	fRequestID(0),
	fLoadRequest(-1),
	fVolumeRequest(0),
	fVolumeEnd(0),
	fPictureShown(false),
	fPictureMedia(-1),
	fMedia(-1),
	fLost(false),
	fLock("cast session"),
	fRequests(8),
	fNextFile(NULL),
	fSessionID(-1),
	fIsPicture(false),
	fState(B_CAST_CONNECTING),
	fFailure(B_CAST_NO_FAILURE),
	fPosition(0),
	fPositionAt(0),
	fDuration(0),
	fVolume(0),
	fMuted(false),
	fVolumeKnown(false)
{
}


CastSession::~CastSession()
{
	Stop();
	if (fThread >= 0) {
		status_t result;
		wait_for_thread(fThread, &result);
	}
	delete fSocket;
	delete fFile;
	delete fNextFile;
}


status_t
CastSession::Start(CastFile* file)
{
	fSocket = new(std::nothrow) CastSocket;
	if (fSocket == NULL || fSocket->InitCheck() != B_OK) {
		delete file;
		return B_NO_MEMORY;
	}
	Load(file);
	fThread = spawn_thread(&_ThreadEntry, "cast session", B_NORMAL_PRIORITY,
		this);
	if (fThread < 0)
		return fThread;
	const status_t status = resume_thread(fThread);
	if (status != B_OK) {
		kill_thread(fThread);
		fThread = -1;
	}
	return status;
}


const BCastDevice&
CastSession::Device() const
{
	return fDevice;
}


void
CastSession::Load(CastFile* file)
{
	BAutolock _(fLock);
	delete fNextFile;
	fNextFile = file;
	// What was asked for the last file is not for this one.
	fRequests.MakeEmpty();
	fSessionID = file->session;
	fTitle = file->title;
	fIsPicture = file->type.StartsWith("image/");
	fState = fPictureShown ? B_CAST_LOADING : B_CAST_CONNECTING;
	fFailure = B_CAST_NO_FAILURE;
	fPosition = file->position;
	fDuration = 0;
}


void
CastSession::Post(uint32 what)
{
	Post(new(std::nothrow) BMessage(what));
}


void
CastSession::Post(BMessage* request)
{
	if (request == NULL)
		return;
	BAutolock _(fLock);
	// A slider sends many: only the last place or volume counts.
	const BMessage* last = fRequests.LastItem();
	if (last != NULL && last->what == request->what)
		delete fRequests.RemoveItemAt(fRequests.CountItems() - 1);
	if (fRequests.CountItems() >= kMaxRequests || !fRequests.AddItem(request))
		delete request;
}


void
CastSession::Stop()
{
	atomic_set(&fStopping, 1);
}


bool
CastSession::IsGone()
{
	return atomic_get(&fGone) != 0;
}


bool
CastSession::CanLoad()
{
	return !IsGone() && atomic_get(&fStopping) == 0;
}


void
CastSession::GetStatus(BMessage* status)
{
	BAutolock _(fLock);
	status->AddInt32("session", fSessionID);
	status->AddInt32("state", fState);
	status->AddInt32("failure", fFailure);
	status->AddInt64("position", _Position());
	status->AddInt64("duration", fDuration);
	if (fVolumeKnown) {
		// What was asked, but is not sent yet, comes before what the TV has.
		float volume = fVolume;
		bool muted = fMuted;
		for (int32 i = 0; i < fRequests.CountItems(); i++) {
			const BMessage* request = fRequests.ItemAt(i);
			if (request->what == kMsgCastVolume)
				volume = level_of(*request);
			else if (request->what == kMsgCastMute)
				muted = request->GetBool("muted", false);
		}
		status->AddFloat("volume", volume);
		status->AddBool("muted", muted);
	}
	status->AddString("device name", fDevice.Name());
	status->AddString("title", fTitle);
	status->AddBool("picture", fIsPicture);
}


// #pragma mark - the thread


/*static*/ status_t
CastSession::_ThreadEntry(void* self)
{
	CastSession* session = (CastSession*)self;
	session->_Run();
	// The owner may delete the session as soon as it sees this.
	const BMessenger owner(session->fOwner);
	atomic_set(&session->fGone, 1);
	tell(owner);
	return B_OK;
}


void
CastSession::_Run()
{
	const status_t status = _Connect();
	if (atomic_get(&fStopping) != 0) {
		_SetState(B_CAST_STOPPED);
	} else if (status != B_OK) {
		syslog(LOG_INFO, "cast: no connection: %s\n", strerror(status));
		_SetState(B_CAST_FAILED, B_CAST_UNREACHABLE);
	} else
		_Talk();

	fFiles.Stop();
	fSocket->Disconnect();
}


/*!	Watches a connection that is being made: BSecureSocket goes on for as long
	as the other side says nothing.
*/
struct ConnectWatch {
	CastSocket*	socket;
	int32*		stopping;
	sem_id		done;

	static status_t Entry(void* data)
	{
		ConnectWatch* watch = (ConnectWatch*)data;
		const bigtime_t end = system_time() + kConnectTimeout;
		for (;;) {
			const status_t status = acquire_sem_etc(watch->done, 1,
				B_RELATIVE_TIMEOUT, kLookAgain);
			if (status == B_INTERRUPTED)
				continue;
			if (status != B_TIMED_OUT)
				return B_OK;
			// Again each time: the socket may not have been there yet.
			if (system_time() > end || atomic_get(watch->stopping) != 0)
				watch->socket->Break();
		}
	}
};


status_t
CastSession::_Connect()
{
	const BNetworkAddress address(fDevice.Address(), fDevice.Port());
	status_t status = address.InitCheck();
	if (status != B_OK)
		return status;

	ConnectWatch watch = { fSocket, &fStopping,
		create_sem(0, "cast connected") };
	if (watch.done < 0)
		return watch.done;
	const thread_id thread = spawn_thread(&ConnectWatch::Entry,
		"cast connect watch", B_NORMAL_PRIORITY, &watch);
	if (thread < 0) {
		delete_sem(watch.done);
		return thread;
	}
	status = resume_thread(thread);
	if (status == B_OK) {
		status = fSocket->Connect(address, kConnectTimeout);
		release_sem(watch.done);
		status_t result;
		wait_for_thread(thread, &result);
	} else
		kill_thread(thread);
	delete_sem(watch.done);
	if (status != B_OK)
		return status;
	fSocket->SetTimeout(kSocketTimeout);

	// The TV gets the film from the address that reaches it, and nobody else
	// gets it at all.
	struct in_addr peer;
	if (inet_pton(AF_INET, fDevice.Address(), &peer) != 1)
		return B_BAD_VALUE;
	const BNetworkAddress& local = fSocket->Local();
	if (local.Family() != AF_INET)
		return B_BAD_VALUE;
	const sockaddr_in& own = (const sockaddr_in&)(const sockaddr&)local;
	const int error = fFiles.Start(own.sin_addr.s_addr, peer.s_addr);
	if (error != 0)
		return error;

	fLastHeard = system_time();
	fLastPing = fLastHeard;
	_SendSimple(kReceiver, kConnectionSpace, "CONNECT");
	JsonObject launch;
	launch.Add("type", "LAUNCH");
	launch.AddInt("requestId", ++fRequestID);
	launch.Add("appId", kPlayerID);
	_Send(kReceiver, kReceiverSpace, launch.Text());
	fStep = kStepLaunch;
	fStepEnd = system_time() + kLaunchTimeout;
	return B_OK;
}


void
CastSession::_Talk()
{
	while (!fLost && atomic_get(&fStopping) == 0) {
		_HandleRequests();
		_CheckTime();
		if (fLost)
			break;
		const status_t status = fSocket->WaitForReadable(kLookAgain);
		if (status == B_OK) {
			if (!_Receive())
				fLost = true;
		} else if (status != B_TIMED_OUT && status != B_WOULD_BLOCK
			&& status != B_INTERRUPTED) {
			fLost = true;
		}
	}

	if (atomic_get(&fStopping) != 0) {
		_Hang();
		fLock.Lock();
		const bool active = fState != B_CAST_FINISHED
			&& fState != B_CAST_FAILED;
		fLock.Unlock();
		if (active)
			_SetState(B_CAST_STOPPED);
		return;
	}

	// Over from the other side. A failure that is known already stays.
	fLock.Lock();
	const bool active = fState == B_CAST_CONNECTING || fState == B_CAST_LOADING
		|| fState == B_CAST_PLAYING || fState == B_CAST_PAUSED;
	fLock.Unlock();
	if (active)
		_SetState(B_CAST_FAILED, B_CAST_UNREACHABLE);
}


/*!	Stops the player on the TV, if it is still ours, and says goodbye. */
void
CastSession::_Hang()
{
	if (!fReceiverSession.IsEmpty()) {
		JsonObject stop;
		stop.Add("type", "STOP");
		stop.AddInt("requestId", ++fRequestID);
		stop.Add("sessionId", fReceiverSession.String());
		_Send(kReceiver, kReceiverSpace, stop.Text());
		_SendSimple(fTransport.String(), kConnectionSpace, "CLOSE");
	}
	_SendSimple(kReceiver, kConnectionSpace, "CLOSE");
}


void
CastSession::_CheckTime()
{
	const bigtime_t now = system_time();
	if (now - fLastHeard > kSilenceTimeout) {
		syslog(LOG_INFO, "cast: the device is silent\n");
		fLost = true;
		return;
	}
	if (now - fLastPing > kPingInterval) {
		fLastPing = now;
		_SendSimple(kReceiver, kHeartbeatSpace, "PING");
	}

	if (now < fStepEnd)
		return;
	switch (fStep) {
		case kStepLaunch:
			syslog(LOG_INFO, "cast: the player on the device did not start\n");
			_SetState(B_CAST_FAILED, B_CAST_UNREACHABLE);
			fLost = true;
			break;
		case kStepPicture:
			// Then without the pebble.
			syslog(LOG_INFO, "cast: the picture did not come up\n");
			_SendFile();
			break;
		case kStepShow:
			_SendFile();
			break;
		case kStepLoad:
			// When it took nothing, it could not reach this computer: a guest
			// network, or a firewall. Otherwise it does not know what to do
			// with the file.
			syslog(LOG_INFO, "cast: no answer to the file\n");
			_SetState(B_CAST_FAILED, fFiles.BytesSent() == 0
				? B_CAST_UNREACHABLE : B_CAST_NOT_PLAYABLE);
			fStep = kStepDone;
			fStepEnd = B_INFINITE_TIMEOUT;
			break;
		case kStepFilm:
		case kStepDone:
			break;
	}
}


// #pragma mark - what the person asks


void
CastSession::_HandleRequests()
{
	fLock.Lock();
	CastFile* next = fNextFile;
	fNextFile = NULL;
	fLock.Unlock();
	if (next != NULL) {
		delete fFile;
		fFile = next;
		// Else the file follows after the launch and the pebble.
		if (fStep == kStepLoad || fStep == kStepFilm || fStep == kStepDone)
			_SendFile();
	}

	for (;;) {
		// While the film is on its way there is nothing to control. The
		// requests wait.
		if (fStep != kStepFilm && fStep != kStepDone)
			return;
		fLock.Lock();
		BMessage* request = fRequests.CountItems() > 0
			? fRequests.RemoveItemAt(0) : NULL;
		if (request != NULL && request->what == kMsgCastVolume)
			fVolume = level_of(*request);
		else if (request != NULL && request->what == kMsgCastMute)
			fMuted = request->GetBool("muted", false);
		fLock.Unlock();
		if (request == NULL)
			return;
		_HandleRequest(request);
		delete request;
	}
}


void
CastSession::_HandleRequest(BMessage* request)
{
	switch (request->what) {
		case kMsgCastPlay:
			_SendMediaCommand("PLAY");
			break;
		case kMsgCastPause:
			_SendMediaCommand("PAUSE");
			break;
		case kMsgCastSeek:
		{
			const bigtime_t position = request->GetInt64("position", 0);
			if (fStep == kStepFilm) {
				_SetPosition(position);
				_SendMediaCommand("SEEK", position);
			}
			break;
		}
		case kMsgCastVolume:
		case kMsgCastMute:
		{
			JsonObject volume;
			volume.Add("type", "SET_VOLUME");
			fVolumeRequest = ++fRequestID;
			fVolumeEnd = system_time() + kVolumeTimeout;
			volume.AddInt("requestId", fVolumeRequest);
			volume.Open("volume");
			if (request->what == kMsgCastVolume)
				volume.AddDouble("level", level_of(*request));
			else
				volume.AddBool("muted", request->GetBool("muted", false));
			volume.Close();
			_Send(kReceiver, kReceiverSpace, volume.Text());
			break;
		}
	}
}


// #pragma mark - what the TV says


/*!	Reads what there is, and handles each message that is complete. False when
	the connection is over, or when it says something that is no message.
*/
bool
CastSession::_Receive()
{
	char buffer[4096];
	const ssize_t got = fSocket->Read(buffer, sizeof(buffer));
	if (got == B_WOULD_BLOCK || got == B_INTERRUPTED || got == B_TIMED_OUT)
		return true;
	if (got <= 0)
		return false;
	fReceived.append(buffer, (size_t)got);

	size_t at = 0;
	while (!fLost && fReceived.size() - at >= kCastHeaderSize) {
		const uint8* data = (const uint8*)fReceived.data() + at;
		const int32 length = cast_message_length(data);
		if (length < 0)
			return false;
		if (fReceived.size() - at - kCastHeaderSize < (size_t)length)
			break;
		CastMessage message;
		if (!cast_message_read(data + kCastHeaderSize, (size_t)length, message))
			return false;
		at += kCastHeaderSize + (size_t)length;
		fLastHeard = system_time();
		if (message.destination == kSender || message.destination == "*") {
			_HandleMessage(message.source.c_str(), message.space.c_str(),
				message.text.c_str());
		}
	}
	fReceived.erase(0, at);
	return true;
}


void
CastSession::_HandleMessage(const char* source, const char* space,
	const char* text)
{
	BMessage message;
	if (text[0] == '\0' || BJson::Parse(text, message) != B_OK)
		return;
	const char* type = message.GetString("type", "");

	if (strcmp(space, kHeartbeatSpace) == 0) {
		if (strcmp(type, "PING") == 0)
			_SendSimple(source, kHeartbeatSpace, "PONG");
	} else if (strcmp(space, kConnectionSpace) == 0) {
		if (strcmp(type, "CLOSE") != 0)
			return;
		if (strcmp(source, kReceiver) == 0)
			fLost = true;
		else if (fTransport == source) {
			// The player on the TV is closed. Its status says whether something
			// else took its place.
			_SendSimple(kReceiver, kReceiverSpace, "GET_STATUS", ++fRequestID);
		}
	} else if (strcmp(space, kReceiverSpace) == 0
		&& strcmp(source, kReceiver) == 0) {
		if (strcmp(type, "RECEIVER_STATUS") == 0)
			_HandleReceiverStatus(message);
		else if (strcmp(type, "LAUNCH_ERROR") == 0) {
			syslog(LOG_INFO, "cast: launch error\n");
			_SetState(B_CAST_FAILED, B_CAST_UNREACHABLE);
			fLost = true;
		}
	} else if (strcmp(space, kMediaSpace) == 0 && fTransport == source) {
		if (strcmp(type, "MEDIA_STATUS") == 0)
			_HandleMediaStatus(message);
		else if (strcmp(type, "LOAD_FAILED") == 0
			|| strcmp(type, "LOAD_CANCELLED") == 0
			|| strcmp(type, "INVALID_REQUEST") == 0) {
			_HandleLoadFailed(to_int(message, "requestId", -1),
				strcmp(type, "LOAD_CANCELLED") == 0);
		}
	}
}


void
CastSession::_HandleReceiverStatus(const BMessage& message)
{
	BMessage status;
	if (message.FindMessage("status", &status) != B_OK)
		return;

	// Until the TV has answered the last volume we asked for, it may still
	// name the one before it.
	if (to_int(message, "requestId", 0) >= fVolumeRequest)
		fVolumeEnd = 0;
	const bool current = system_time() > fVolumeEnd;
	BMessage volume;
	if (current && status.FindMessage("volume", &volume) == B_OK) {
		fLock.Lock();
		double level;
		if (volume.FindDouble("level", &level) == B_OK && isfinite(level)) {
			fVolume = (float)std::max(0.0, std::min(level, 1.0));
			fVolumeKnown = true;
		}
		fMuted = volume.GetBool("muted", fMuted);
		fLock.Unlock();
		_Changed();
	}

	// A list is a message with the names "0", "1", ...
	BMessage applications;
	status.FindMessage("applications", &applications);
	BMessage application;
	bool other = false;
	for (int32 i = 0; i < 16; i++) {
		BString name;
		name << i;
		application.MakeEmpty();
		if (applications.FindMessage(name.String(), &application) != B_OK)
			break;
		const char* id = application.GetString("sessionId", "");
		if (!fReceiverSession.IsEmpty()) {
			if (fReceiverSession == id)
				return;
		} else if (strcmp(application.GetString("appId", ""), kPlayerID) == 0
			&& id[0] != '\0'
			&& application.GetString("transportId", "")[0] != '\0') {
			fReceiverSession = id;
			fTransport = application.GetString("transportId", "");
			_SendSimple(fTransport.String(), kConnectionSpace, "CONNECT");
			_SendPicture();
			return;
		}
		// The screen that the TV shows when it does nothing.
		if (!application.GetBool("isIdleScreen", false))
			other = true;
	}
	if (fReceiverSession.IsEmpty())
		return;

	// Our player is not on the TV any more.
	fReceiverSession = "";
	fTransport = "";
	fLock.Lock();
	const bool over = fState == B_CAST_FINISHED || fState == B_CAST_FAILED;
	fLock.Unlock();
	if (!over) {
		if (other)
			_SetState(B_CAST_FAILED, B_CAST_TAKEN);
		else
			_SetState(B_CAST_STOPPED);
	}
	fLost = true;
}


void
CastSession::_HandleMediaStatus(const BMessage& message)
{
	BMessage list;
	if (message.FindMessage("status", &list) != B_OK)
		return;
	const int32 requestID = to_int(message, "requestId", 0);
	for (int32 i = 0; i < 4; i++) {
		BString name;
		name << i;
		BMessage entry;
		if (list.FindMessage(name.String(), &entry) != B_OK)
			break;
		_HandleMediaEntry(entry, requestID);
	}
}


void
CastSession::_HandleMediaEntry(const BMessage& entry, int32 requestID)
{
	const int32 media = to_int(entry, "mediaSessionId", -1);
	if (media < 0)
		return;
	const BString state(entry.GetString("playerState", ""));
	const BString reason(entry.GetString("idleReason", ""));
	const bool idle = state == "IDLE";

	if (fStep == kStepPicture) {
		if (requestID == fLoadRequest)
			fPictureMedia = media;
		if (media != fPictureMedia)
			return;
		if (idle && reason == "ERROR") {
			_SendFile();
		} else if (state == "PLAYING" || state == "PAUSED") {
			fStep = kStepShow;
			fStepEnd = system_time() + kPictureTime;
		}
		return;
	}
	if (fStep != kStepLoad && fStep != kStepFilm)
		return;
	if (media == fPictureMedia)
		return;

	if (fStep == kStepLoad) {
		// The answer to our LOAD names the film. Until then this can still be
		// about the film before it.
		if (requestID != fLoadRequest && (fMedia < 0 || media != fMedia))
			return;
		if (requestID == fLoadRequest)
			fMedia = media;
		if (idle && reason != "ERROR")
			return;
		if (!idle) {
			fStep = kStepFilm;
			fStepEnd = B_INFINITE_TIMEOUT;
		}
	} else if (media != fMedia) {
		// Another program loaded something in our player.
		if (!idle) {
			fReceiverSession = "";
			_SetState(B_CAST_FAILED, B_CAST_TAKEN);
			fLost = true;
		}
		return;
	}

	BMessage information;
	if (entry.FindMessage("media", &information) == B_OK) {
		const double duration = information.GetDouble("duration", 0);
		fLock.Lock();
		fDuration = to_microseconds(duration);
		fLock.Unlock();
	}
	if (idle) {
		fStep = kStepDone;
		fStepEnd = B_INFINITE_TIMEOUT;
		if (reason == "FINISHED") {
			fLock.Lock();
			fPosition = fDuration;
			fLock.Unlock();
			_SetState(B_CAST_FINISHED);
		} else if (reason == "ERROR") {
			syslog(LOG_INFO, "cast: the device can't play this file\n");
			_SetState(B_CAST_FAILED, B_CAST_NOT_PLAYABLE);
		} else if (reason == "INTERRUPTED") {
			fReceiverSession = "";
			_SetState(B_CAST_FAILED, B_CAST_TAKEN);
			fLost = true;
		} else {
			// With the remote, or from a phone.
			_SetState(B_CAST_STOPPED);
			atomic_set(&fStopping, 1);
		}
		return;
	}

	double position;
	if (entry.FindDouble("currentTime", &position) == B_OK)
		_SetPosition(to_microseconds(position));
	if (state == "PLAYING")
		_SetState(B_CAST_PLAYING);
	else if (state == "PAUSED")
		_SetState(B_CAST_PAUSED);
	else
		_SetState(B_CAST_LOADING);
}


void
CastSession::_HandleLoadFailed(int32 requestID, bool cancelled)
{
	if (requestID != fLoadRequest)
		return;
	if (fStep == kStepPicture) {
		_SendFile();
	} else if (fStep == kStepLoad || (fStep == kStepFilm && !cancelled)) {
		// Also after it began to load. Cancelled, by another program, it says
		// with a status what it plays now.
		syslog(LOG_INFO, "cast: the device can't play this file\n");
		fStep = kStepDone;
		fStepEnd = B_INFINITE_TIMEOUT;
		_SetState(B_CAST_FAILED, B_CAST_NOT_PLAYABLE);
	}
}


// #pragma mark - what we say


/*!	The pebble, once for each connection. A device without a picture gets the
	song at once.
*/
void
CastSession::_SendPicture()
{
	const std::string secret = make_secret();
	if (fPictureShown || fPicture.empty() || secret.empty()
		|| !fDevice.HasDisplay()) {
		_SendFile();
		return;
	}
	fPictureShown = true;
	fFiles.SetPicture(fPicture, "image/png", secret);

	JsonObject load;
	load.Add("type", "LOAD");
	fLoadRequest = ++fRequestID;
	load.AddInt("requestId", fLoadRequest);
	load.Add("sessionId", fReceiverSession.String());
	load.Open("media");
	load.Add("contentId", fFiles.PictureURL().c_str());
	load.Add("contentType", "image/png");
	load.Add("streamType", "NONE");
	load.Close();
	load.AddBool("autoplay", true);
	_Send(fTransport.String(), kMediaSpace, load.Text());
	fStep = kStepPicture;
	fStepEnd = system_time() + kPictureTimeout;
}


void
CastSession::_SendFile()
{
	fMedia = -1;
	const std::string secret = make_secret();
	const int file = fFile != NULL ? fFile->file : -1;
	if (fFile != NULL)
		fFile->file = -1;
	if (file < 0 || secret.empty()
		|| fFiles.SetFile(file, fFile->type.String(), secret) != 0) {
		if (secret.empty() && file >= 0)
			close(file);
		fStep = kStepDone;
		fStepEnd = B_INFINITE_TIMEOUT;
		_SetState(B_CAST_FAILED, B_CAST_NOT_PLAYABLE);
		return;
	}
	const bool image = fFile->type.StartsWith("image/");

	JsonObject load;
	load.Add("type", "LOAD");
	fLoadRequest = ++fRequestID;
	load.AddInt("requestId", fLoadRequest);
	load.Add("sessionId", fReceiverSession.String());
	load.Open("media");
	load.Add("contentId", fFiles.FileURL().c_str());
	load.Add("contentType", fFile->type.String());
	load.Add("streamType", image ? "NONE" : "BUFFERED");
	load.Open("metadata");
	load.AddInt("metadataType", 0);
	load.Add("title", fFile->title.String());
	load.Close();
	load.Close();
	load.AddBool("autoplay", true);
	if (!image)
		load.AddDouble("currentTime", fFile->position / 1000000.0);
	_Send(fTransport.String(), kMediaSpace, load.Text());
	fStep = kStepLoad;
	fStepEnd = system_time() + kLoadTimeout;
	_SetState(B_CAST_LOADING);
}


void
CastSession::_SendMediaCommand(const char* type, bigtime_t position)
{
	if (fStep != kStepFilm || fMedia < 0)
		return;
	JsonObject command;
	command.Add("type", type);
	command.AddInt("requestId", ++fRequestID);
	command.AddInt("mediaSessionId", fMedia);
	// Without "resumeState" the TV stays as it is, playing or paused.
	if (position >= 0)
		command.AddDouble("currentTime", position / 1000000.0);
	_Send(fTransport.String(), kMediaSpace, command.Text());
}


void
CastSession::_SendSimple(const char* destination, const char* space,
	const char* type, int32 requestID)
{
	JsonObject message;
	message.Add("type", type);
	if (requestID > 0)
		message.AddInt("requestId", requestID);
	if (strcmp(type, "CONNECT") == 0) {
		message.Open("origin");
		message.Close();
		message.Add("userAgent", "R5");
	}
	_Send(destination, space, message.Text());
}


void
CastSession::_Send(const char* destination, const char* space,
	const BString& text)
{
	CastMessage message;
	message.source = kSender;
	message.destination = destination;
	message.space = space;
	message.text = text.String();
	std::string data;
	if (!cast_message_write(message, data)) {
		fLost = true;
		return;
	}

	const bigtime_t end = system_time() + kWriteTimeout;
	size_t sent = 0;
	while (sent < data.size()) {
		const ssize_t bytes = fSocket->Write(data.data() + sent,
			data.size() - sent);
		if (bytes > 0) {
			sent += (size_t)bytes;
			continue;
		}
		if ((bytes != B_WOULD_BLOCK && bytes != B_INTERRUPTED)
			|| system_time() > end) {
			fLost = true;
			return;
		}
		snooze(10000);
	}
}


// #pragma mark - the status


void
CastSession::_SetState(cast_state state, cast_failure failure)
{
	fLock.Lock();
	// A new file was given while the TV still talked about the last one.
	if (fNextFile != NULL && atomic_get(&fStopping) == 0
		&& failure != B_CAST_UNREACHABLE && failure != B_CAST_TAKEN) {
		fLock.Unlock();
		return;
	}
	if (fState == B_CAST_PLAYING && state != B_CAST_PLAYING
		&& state != B_CAST_FINISHED) {
		fPosition = _Position();
	}
	if (state == B_CAST_PLAYING && fState != B_CAST_PLAYING)
		fPositionAt = system_time();
	fState = state;
	fFailure = failure;
	fLock.Unlock();
	_Changed();
}


void
CastSession::_SetPosition(bigtime_t position)
{
	BAutolock _(fLock);
	fPosition = position;
	fPositionAt = system_time();
}


void
CastSession::_Changed()
{
	tell(fOwner);
}


/*!	With the lock held. The TV only names the place now and then. */
bigtime_t
CastSession::_Position() const
{
	bigtime_t position = fPosition;
	if (fState == B_CAST_PLAYING)
		position += system_time() - fPositionAt;
	return fDuration > 0 ? std::min(position, fDuration) : position;
}
