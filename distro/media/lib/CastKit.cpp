/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The devices, and the program's side of cast_server.
 */


#include <CastKit.h>

#include <Autolock.h>
#include <FindDirectory.h>
#include <Message.h>
#include <Mime.h>
#include <Node.h>
#include <NodeInfo.h>
#include <OS.h>
#include <Path.h>
#include <Roster.h>

#include <NaturalCompare.h>
#include <R5AdminWire.h>
#include <R5CastProtocol.h>
#include <r5_mdns.h>

#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include <algorithm>
#include <new>


using namespace BCastKit;


static const char* const kServiceType = "_googlecast._tcp.local";
static const int32 kMaxDevices = 32;
static const bigtime_t kRequestTimeout = 3000000;
static const bigtime_t kStartTimeout = 5000000;


// What R5 calls a file, and what a TV calls it. The TV's names are those of
// "Supported Media" on Google's Cast pages. Matroska, AVI and QuickTime are not
// on that page.
static const struct {
	const char*	type;
	const char*	castType;
} kTypes[] = {
	{ "video/mp4", "video/mp4" },
	{ "video/x-m4v", "video/mp4" },
	{ "video/webm", "video/webm" },
	{ "video/mp2t", "video/mp2t" },
	{ "video/ogg", "video/ogg" },
	{ "audio/mpeg", "audio/mpeg" },
	{ "audio/x-mpeg", "audio/mpeg" },
	{ "audio/mp3", "audio/mpeg" },
	{ "audio/mp4", "audio/mp4" },
	{ "audio/webm", "audio/webm" },
	{ "audio/ogg", "audio/ogg" },
	{ "audio/x-vorbis", "audio/ogg" },
	{ "audio/wav", "audio/wav" },
	{ "audio/x-wav", "audio/wav" },
	{ "audio/flac", "audio/flac" },
	{ "audio/x-flac", "audio/flac" },
	{ "image/jpeg", "image/jpeg" },
	{ "image/png", "image/png" },
	{ "image/gif", "image/gif" },
	{ "image/bmp", "image/bmp" },
	{ "image/x-bmp", "image/bmp" },
	{ "image/webp", "image/webp" }
};


static const char*
cast_type_for(const char* type)
{
	for (size_t i = 0; i < B_COUNT_OF(kTypes); i++) {
		if (strcasecmp(kTypes[i].type, type) == 0)
			return kTypes[i].castType;
	}
	return NULL;
}


status_t
r5_cast_get_type(const entry_ref& ref, BString* type)
{
	if (type == NULL)
		return B_BAD_VALUE;

	BNode node(&ref);
	status_t status = node.InitCheck();
	if (status != B_OK)
		return status;
	if (!node.IsFile())
		return B_NOT_SUPPORTED;

	char stored[B_MIME_TYPE_LENGTH];
	const char* castType = NULL;
	if (BNodeInfo(&node).GetType(stored) == B_OK)
		castType = cast_type_for(stored);
	if (castType == NULL) {
		// No type yet, or a general one: look at the file.
		BMimeType guessed;
		if (BMimeType::GuessMimeType(&ref, &guessed) == B_OK
			&& guessed.Type() != NULL) {
			castType = cast_type_for(guessed.Type());
		}
	}
	if (castType == NULL)
		return B_NOT_SUPPORTED;
	*type = castType;
	return B_OK;
}


// #pragma mark - BCastDevice


BCastDevice::BCastDevice()
	:
	fPort(0),
	fHasDisplay(true),
	_reserved()
{
}


BCastDevice::BCastDevice(const BMessage& archive)
	:
	fID(archive.GetString("id", "")),
	fName(archive.GetString("name", "")),
	fModel(archive.GetString("model", "")),
	fAddress(archive.GetString("address", "")),
	fPort(archive.GetUInt16("port", 0)),
	fHasDisplay(archive.GetBool("display", true)),
	_reserved()
{
}


BCastDevice::~BCastDevice()
{
}


status_t
BCastDevice::InitCheck() const
{
	struct in_addr address;
	if (fID.IsEmpty() || fPort == 0
		|| inet_pton(AF_INET, fAddress.String(), &address) != 1) {
		return B_NO_INIT;
	}
	return B_OK;
}


status_t
BCastDevice::Archive(BMessage* archive) const
{
	if (archive == NULL)
		return B_BAD_VALUE;
	status_t status = archive->AddString("id", fID);
	if (status == B_OK)
		status = archive->AddString("name", fName);
	if (status == B_OK)
		status = archive->AddString("model", fModel);
	if (status == B_OK)
		status = archive->AddString("address", fAddress);
	if (status == B_OK)
		status = archive->AddUInt16("port", fPort);
	if (status == B_OK)
		status = archive->AddBool("display", fHasDisplay);
	return status;
}


const char*
BCastDevice::ID() const
{
	return fID.String();
}


const char*
BCastDevice::Name() const
{
	return fName.String();
}


const char*
BCastDevice::Model() const
{
	return fModel.String();
}


const char*
BCastDevice::Address() const
{
	return fAddress.String();
}


uint16
BCastDevice::Port() const
{
	return fPort;
}


bool
BCastDevice::HasDisplay() const
{
	return fHasDisplay;
}


void
BCastDevice::SetTo(const char* id, const char* name, const char* model,
	const char* address, uint16 port, bool hasDisplay)
{
	fID = id;
	fName = name;
	fModel = model;
	fAddress = address;
	fPort = port;
	fHasDisplay = hasDisplay;
}


void BCastDevice::_ReservedCastDevice1() {}
void BCastDevice::_ReservedCastDevice2() {}


// #pragma mark - BCastRoster


BCastRoster::BCastRoster()
	:
	fDevices(8),
	_reserved()
{
}


BCastRoster::~BCastRoster()
{
}


/*!	A device that the network does not show: a line "address port name" in
	~/config/settings/r5_cast_devices. For a test against
	scripts/cast-test-receiver.py, and for a network that keeps mDNS out.
*/
static void
add_written_devices(BObjectList<BCastDevice, true>& devices)
{
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK
		|| path.Append("r5_cast_devices") != B_OK) {
		return;
	}
	FILE* file = fopen(path.Path(), "r");
	if (file == NULL)
		return;
	char line[256];
	while (devices.CountItems() < kMaxDevices
		&& fgets(line, sizeof(line), file) != NULL) {
		char address[INET_ADDRSTRLEN];
		unsigned port;
		char name[128];
		if (sscanf(line, "%15s %u %127[^\r\n]", address, &port, name) != 3
			|| port == 0 || port > 65535) {
			continue;
		}
		BString id;
		id.SetToFormat("%s:%u", address, port);
		BCastDevice* device = new(std::nothrow) BCastDevice;
		if (device == NULL)
			break;
		device->SetTo(id.String(), name, "", address, (uint16)port, true);
		if (device->InitCheck() != B_OK || !devices.AddItem(device))
			delete device;
	}
	fclose(file);
}


status_t
BCastRoster::Update(bigtime_t timeout)
{
	BObjectList<BCastDevice, true> written(4);
	add_written_devices(written);
	for (int32 i = 0; i < written.CountItems(); i++)
		_Add(*written.ItemAt(i));

	r5_mdns_service* services = (r5_mdns_service*)calloc(kMaxDevices,
		sizeof(r5_mdns_service));
	if (services == NULL)
		return B_NO_MEMORY;
	const int32 count = r5_mdns_browse(kServiceType, services, kMaxDevices,
		(int)(timeout / 1000));
	for (int32 i = 0; i < count; i++) {
		const r5_mdns_service& service = services[i];
		if (service.port == 0 || service.addr.s_addr == 0)
			continue;

		char model[128];
		r5_mdns_txt_value(&service, "md", model, sizeof(model));
		// A group of speakers is left out: each of them may fetch the file, and
		// cast_server gives it to one address.
		if (strcmp(model, "Google Cast Group") == 0)
			continue;
		char id[128];
		char name[128];
		char abilities[16];
		r5_mdns_txt_value(&service, "id", id, sizeof(id));
		r5_mdns_txt_value(&service, "fn", name, sizeof(name));
		r5_mdns_txt_value(&service, "ca", abilities, sizeof(abilities));
		char address[INET_ADDRSTRLEN];
		if (inet_ntop(AF_INET, &service.addr, address, sizeof(address)) == NULL)
			continue;

		BCastDevice device;
		device.SetTo(id[0] != '\0' ? id : service.name,
			name[0] != '\0' ? name : service.name, model, address, service.port,
			// Bit 0: it shows a picture.
			abilities[0] == '\0' || (strtoul(abilities, NULL, 10) & 1) != 0);
		_Add(device);
	}
	free(services);
	return B_OK;
}


int32
BCastRoster::CountDevices() const
{
	return fDevices.CountItems();
}


const BCastDevice*
BCastRoster::DeviceAt(int32 index) const
{
	return fDevices.ItemAt(index);
}


void
BCastRoster::_Add(const BCastDevice& device)
{
	for (int32 i = 0; i < fDevices.CountItems(); i++) {
		if (strcmp(fDevices.ItemAt(i)->ID(), device.ID()) == 0) {
			delete fDevices.RemoveItemAt(i);
			break;
		}
	}
	if (fDevices.CountItems() >= kMaxDevices)
		return;

	int32 index = 0;
	while (index < fDevices.CountItems()
		&& BPrivate::NaturalCompare(fDevices.ItemAt(index)->Name(),
			device.Name()) <= 0) {
		index++;
	}
	BCastDevice* copy = new(std::nothrow) BCastDevice(device);
	if (copy != NULL && !fDevices.AddItem(copy, index))
		delete copy;
}


void BCastRoster::_ReservedCastRoster1() {}
void BCastRoster::_ReservedCastRoster2() {}


// #pragma mark - BCastStatus


BCastStatus::BCastStatus()
	:
	fSession(-1),
	fState(B_CAST_STOPPED),
	fFailure(B_CAST_NO_FAILURE),
	fPosition(0),
	fDuration(0),
	fVolume(0),
	fMuted(false),
	fIsPicture(false),
	fHasVolume(false),
	_reserved()
{
}


BCastStatus::BCastStatus(const BMessage& message)
	:
	fSession(message.GetInt32("session", -1)),
	fState((cast_state)message.GetInt32("state", B_CAST_STOPPED)),
	fFailure((cast_failure)message.GetInt32("failure", B_CAST_NO_FAILURE)),
	fPosition(message.GetInt64("position", 0)),
	fDuration(message.GetInt64("duration", 0)),
	fVolume(message.GetFloat("volume", 0)),
	fMuted(message.GetBool("muted", false)),
	fDeviceName(message.GetString("device name", "")),
	fTitle(message.GetString("title", "")),
	fIsPicture(message.GetBool("picture", false)),
	fHasVolume(message.HasFloat("volume")),
	_reserved()
{
}


BCastStatus::~BCastStatus()
{
}


int32
BCastStatus::Session() const
{
	return fSession;
}


cast_state
BCastStatus::State() const
{
	return fState;
}


cast_failure
BCastStatus::Failure() const
{
	return fFailure;
}


bool
BCastStatus::IsActive() const
{
	return fState == B_CAST_CONNECTING || fState == B_CAST_LOADING
		|| fState == B_CAST_PLAYING || fState == B_CAST_PAUSED;
}


bigtime_t
BCastStatus::Position() const
{
	return fPosition;
}


bigtime_t
BCastStatus::Duration() const
{
	return fDuration;
}


float
BCastStatus::Volume() const
{
	return fVolume;
}


bool
BCastStatus::IsMuted() const
{
	return fMuted;
}


const char*
BCastStatus::DeviceName() const
{
	return fDeviceName.String();
}


const char*
BCastStatus::Title() const
{
	return fTitle.String();
}


bool
BCastStatus::HasVolume() const
{
	return fHasVolume;
}


bool
BCastStatus::IsPicture() const
{
	return fIsPicture;
}


void BCastStatus::_ReservedCastStatus1() {}
void BCastStatus::_ReservedCastStatus2() {}


// #pragma mark - BCastPlayer


/*!	The port of this person's cast_server. The registrar only names a program of
	this person or of the system, and a program of the system is not it: a file
	is never handed to somebody else's server.
*/
static status_t
find_server(BMessenger& _server, port_id& _port,
	bigtime_t timeout = kRequestTimeout)
{
	const team_id team = be_roster->TeamFor(kCastServerSignature);
	if (team < 0)
		return B_NAME_NOT_FOUND;
	team_info info;
	if (get_team_info(team, &info) != B_OK || info.uid != geteuid())
		return B_NAME_NOT_FOUND;

	_server = BMessenger(kCastServerSignature, team);
	if (!_server.IsValid())
		return B_NAME_NOT_FOUND;
	BMessage request(kR5AdminPortRequest);
	BMessage reply;
	status_t status = _server.SendMessage(&request, &reply, timeout, timeout);
	if (status != B_OK)
		return status;
	_port = reply.GetInt32("port", -1);
	port_info port;
	if (_port < 0 || get_port_info(_port, &port) != B_OK || port.team != team)
		return B_BAD_PORT_ID;
	return B_OK;
}


static status_t
launch_server()
{
	BPath path;
	status_t status = find_directory(B_SYSTEM_SERVERS_DIRECTORY, &path);
	if (status == B_OK)
		status = path.Append(kCastServerName);
	entry_ref ref;
	if (status == B_OK)
		status = get_ref_for_path(path.Path(), &ref);
	if (status == B_OK)
		status = be_roster->Launch(&ref);
	return status == B_ALREADY_RUNNING ? B_OK : status;
}


BCastPlayer::BCastPlayer()
	:
	_reserved()
{
}


BCastPlayer::~BCastPlayer()
{
}


status_t
BCastPlayer::Load(const BCastDevice& device, const entry_ref& ref,
	bigtime_t position, int32* _session)
{
	status_t status = device.InitCheck();
	if (status != B_OK)
		return status;
	BString type;
	status = r5_cast_get_type(ref, &type);
	if (status != B_OK)
		return status;

	BMessage archive;
	status = device.Archive(&archive);
	if (status != B_OK)
		return status;
	BMessage request(kMsgCastLoad);
	request.AddMessage("device", &archive);
	request.AddRef("refs", &ref);
	request.AddString("type", type);
	request.AddString("title", ref.name);
	request.AddInt64("position", std::max(position, (bigtime_t)0));

	// The server may just be starting, or on its way out after the last film.
	const bigtime_t end = system_time() + kStartTimeout;
	BMessage reply;
	do {
		status = _Call(request, reply, kRequestTimeout);
		if (status == B_OK)
			status = reply.GetInt32("error", B_ERROR);
		else if (status != B_TIMED_OUT && status != B_NO_MEMORY)
			status = B_SHUTTING_DOWN;
		if (status != B_SHUTTING_DOWN)
			break;
		const status_t launched = launch_server();
		if (launched != B_OK)
			return launched;
		snooze(50000);
	} while (system_time() < end);
	if (status == B_TIMED_OUT) {
		// The disk of the file does not answer. The server may still get to it:
		// then the TV must not play what the caller gave up on.
		Stop();
	}
	if (status == B_OK && _session != NULL)
		*_session = reply.GetInt32("session", -1);
	return status;
}


status_t
BCastPlayer::Play()
{
	BMessage request(kMsgCastPlay);
	return _Post(request);
}


status_t
BCastPlayer::Pause()
{
	BMessage request(kMsgCastPause);
	return _Post(request);
}


status_t
BCastPlayer::SeekTo(bigtime_t position)
{
	BMessage request(kMsgCastSeek);
	request.AddInt64("position", std::max(position, (bigtime_t)0));
	return _Post(request);
}


status_t
BCastPlayer::SetVolume(float volume)
{
	BMessage request(kMsgCastVolume);
	request.AddFloat("volume", std::max(0.0f, std::min(volume, 1.0f)));
	return _Post(request);
}


status_t
BCastPlayer::SetMuted(bool muted)
{
	BMessage request(kMsgCastMute);
	request.AddBool("muted", muted);
	return _Post(request);
}


status_t
BCastPlayer::Stop()
{
	BMessage request(kMsgCastStop);
	return _Post(request);
}


status_t
BCastPlayer::GetStatus(BCastStatus* status, bigtime_t timeout)
{
	if (status == NULL)
		return B_BAD_VALUE;
	BMessage request(kMsgCastGetStatus);
	BMessage reply;
	status_t result = _Call(request, reply, timeout);
	if (result == B_OK)
		result = reply.GetInt32("error", B_ERROR);
	if (result == B_OK)
		*status = BCastStatus(reply);
	return result;
}


status_t
BCastPlayer::StartWatching(const BMessenger& target)
{
	BMessage request(kMsgCastWatch);
	request.AddMessenger("target", target);
	return _Post(request);
}


status_t
BCastPlayer::StopWatching(const BMessenger& target)
{
	BMessage request(kMsgCastUnwatch);
	request.AddMessenger("target", target);
	return _Post(request);
}


status_t
BCastPlayer::_Post(BMessage& request)
{
	BMessenger server;
	port_id port;
	status_t status = find_server(server, port);
	if (status != B_OK)
		return status;
	return r5_admin_wire_post(port, server.Team(), &request, kRequestTimeout);
}


status_t
BCastPlayer::_Call(BMessage& request, BMessage& reply, bigtime_t timeout)
{
	BMessenger server;
	port_id port;
	status_t status = find_server(server, port, timeout);
	if (status != B_OK)
		return status;
	return r5_admin_wire_call(port, server.Team(), &request, &reply,
		timeout, NULL);
}


void BCastPlayer::_ReservedCastPlayer1() {}
void BCastPlayer::_ReservedCastPlayer2() {}
