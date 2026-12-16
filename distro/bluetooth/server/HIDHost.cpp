/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * Bluetooth Classic HID host, HID profile 1.1.1 over BR/EDR L2CAP. Only a
 * device that is paired and encrypted gets a report descriptor
 * (DeviceReady() comes from SDPClient after Encryption Change), and only
 * then are its reports passed on. The descriptor goes when that link goes
 * (LinkDown()), and a device that is not paired cannot open a channel.
 * Reports are not logged.
 */


#include "HIDHost.h"

#include <errno.h>
#include <fcntl.h>
#include <new>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <syslog.h>
#include <unistd.h>

#include <Autolock.h>

#include <bluetooth/bdaddrUtils.h>
#include <bluetooth/l2cap.h>
#include <bluetooth/L2CAP/btL2CAP.h>
#include <R5BluetoothHID.h>

#include "Debug.h"


// HID profile 1.1.1, 5.2 and 7.4: the PSMs and the transaction headers.
static const uint16 kPSMControl = 0x0011;
static const uint16 kPSMInterrupt = 0x0013;
static const uint8 kDataInput = 0xA1;		// DATA | Input
static const uint8 kDataOutput = 0xA2;		// DATA | Output
static const uint8 kVirtualCableUnplug = 0x15;	// HID_CONTROL | unplug

// The other side often opens the channels itself right after the link
// comes up; wait this long before opening them from here.
static const bigtime_t kConnectDelay = 1500000;

// A device that paged us and reconnects by itself (HIDReconnectInitiate)
// opens both channels; BlueZ never opens them for it (RECONNECT_DEVICE in
// hid_reconnection_mode(), profiles/input/device.c). Opening the control
// channel from here at the same time went unanswered by a DualSense on a
// reconnect (stick 5 of #5550), so the host waits this long first and only
// then opens them itself, for a device that does not.
static const bigtime_t kDeviceOpenWait = 10000000;
static const bigtime_t kDeviceOpenPoll = 100000;


struct HIDHost::Session {
	bdaddr_t	address;
	int			channel[2];		// control, interrupt
	bool		reading[2];
	uint8*		descriptor;
	size_t		descriptorLength;
	int32		kernelID;
	bool		connecting;
	bool		deviceOpens;		// wait for the device's own channels
	r5_bthid_info info;			// id unused here; vendor 0: none known

	Session(const bdaddr_t& _address)
		:
		address(_address),
		descriptor(NULL),
		descriptorLength(0),
		kernelID(-1),
		connecting(false),
		deviceOpens(false)
	{
		memset(&info, 0, sizeof(info));
		for (int i = 0; i < 2; i++) {
			channel[i] = -1;
			reading[i] = false;
		}
	}

	~Session()
	{
		free(descriptor);
	}
};


struct HIDHost::ActiveReader {
	thread_id	thread;
	int			fd;
};


struct reader_args {
	HIDHost*			host;
	void*				session;
	bool				interrupt;
	int					fd;
};


struct listen_args {
	HIDHost*	host;
	uint16		psm;
};


HIDHost::HIDHost()
	:
	fLock("bluetooth hid host"),
	fControlNode(-1),
	fOutputThread(-1),
	fQuitting(false),
	fLEOutputHook(NULL),
	fLEOutputCookie(NULL),
	fPairedCheck(NULL),
	fPairedCookie(NULL)
{
	for (int i = 0; i < 2; i++) {
		fListenSockets[i] = -1;
		fListenThreads[i] = -1;
	}
}


HIDHost::~HIDHost()
{
	Stop();
}


status_t
HIDHost::Start()
{
	fControlNode = open("/dev/" R5_BTHID_CONTROL_NAME, O_RDWR | O_CLOEXEC);
	if (fControlNode < 0) {
		syslog(LOG_WARNING, "bluetooth_hid: no driver (%s), HID off",
			strerror(errno));
		return errno;
	}

	static const uint16 psms[2] = { kPSMControl, kPSMInterrupt };
	for (int i = 0; i < 2; i++) {
		int fd = socket(PF_BLUETOOTH, SOCK_SEQPACKET, BLUETOOTH_PROTO_L2CAP);
		if (fd < 0)
			continue;
		struct sockaddr_l2cap address;
		memset(&address, 0, sizeof(address));
		address.l2cap_len = sizeof(address);
		address.l2cap_family = AF_BLUETOOTH;
		address.l2cap_bdaddr = BDADDR_ANY;
		address.l2cap_psm = B_HOST_TO_LENDIAN_INT16(psms[i]);
		if (bind(fd, (struct sockaddr*)&address, sizeof(address)) < 0
			|| listen(fd, 4) < 0) {
			syslog(LOG_WARNING, "bluetooth_hid: cannot listen on PSM %#x: %s",
				psms[i], strerror(errno));
			close(fd);
			continue;
		}
		fListenSockets[i] = fd;

		listen_args* args = new(std::nothrow) listen_args;
		if (args == NULL)
			continue;
		args->host = this;
		args->psm = psms[i];
		fListenThreads[i] = spawn_thread(_ListenThread, "bt hid listen",
			B_NORMAL_PRIORITY, args);
		if (fListenThreads[i] < 0)
			delete args;
		else
			resume_thread(fListenThreads[i]);
	}

	fOutputThread = spawn_thread(_OutputThread, "bt hid output",
		B_NORMAL_PRIORITY, this);
	if (fOutputThread >= 0)
		resume_thread(fOutputThread);

	TRACE_BT("HIDHost: started\n");
	return B_OK;
}


void
HIDHost::Stop()
{
	if (fControlNode < 0)
		return;
	fQuitting = true;

	for (int i = 0; i < 2; i++) {
		if (fListenSockets[i] >= 0) {
			shutdown(fListenSockets[i], SHUT_RDWR);
			close(fListenSockets[i]);
			fListenSockets[i] = -1;
		}
	}

	{
		BAutolock locker(fLock);
		for (int32 i = 0; i < fSessions.CountItems(); i++)
			_CloseLocked(fSessions.ItemAt(i));
		// Also wake any reader already detached by an earlier _CloseLocked().
		for (int32 i = 0; i < fActiveReaders.CountItems(); i++)
			shutdown(fActiveReaders.ItemAt(i)->fd, SHUT_RDWR);
	}

	status_t result;
	for (int i = 0; i < 2; i++) {
		if (fListenThreads[i] >= 0)
			wait_for_thread(fListenThreads[i], &result);
	}
	if (fOutputThread >= 0)
		wait_for_thread(fOutputThread, &result);

	// Wait for every running reader, including detached ones from earlier
	// links, so none can touch fLock or a session after Stop() returns.
	while (true) {
		thread_id reader = -1;
		{
			BAutolock locker(fLock);
			if (fActiveReaders.CountItems() == 0)
				break;
			reader = fActiveReaders.ItemAt(0)->thread;
		}
		wait_for_thread(reader, &result);
	}

	close(fControlNode);
	fControlNode = -1;
}


void
HIDHost::SetDeviceInfo(const bdaddr_t& address, uint16 vendorID,
	uint16 productID, uint16 version, const char* name)
{
	if (fControlNode < 0)
		return;

	BAutolock locker(fLock);
	Session* session = _FindOrAddLocked(address);
	if (session == NULL)
		return;
	session->info.vendor_id = vendorID;
	session->info.product_id = productID;
	session->info.version = version;
	strlcpy(session->info.name, name != NULL ? name : "",
		sizeof(session->info.name));
}


void
HIDHost::DeviceReady(const bdaddr_t& address, const uint8* descriptor,
	size_t length, bool deviceOpens)
{
	if (fControlNode < 0 || length == 0 || length > R5_BTHID_MAX_DESCRIPTOR)
		return;

	BAutolock locker(fLock);
	Session* session = _FindOrAddLocked(address);
	if (session == NULL)
		return;

	uint8* copy = (uint8*)malloc(length);
	if (copy == NULL)
		return;
	memcpy(copy, descriptor, length);
	free(session->descriptor);
	session->descriptor = copy;
	session->descriptorLength = length;
	session->deviceOpens = deviceOpens;

	if (session->channel[0] >= 0 && session->channel[1] >= 0) {
		_TryStartLocked(session);
		return;
	}

	if (session->connecting)
		return;
	session->connecting = true;
	reader_args* args = new(std::nothrow) reader_args;
	if (args == NULL) {
		session->connecting = false;
		return;
	}
	args->host = this;
	args->session = session;
	args->interrupt = false;
	args->fd = -1;
	thread_id thread = spawn_thread(_ConnectThread, "bt hid connect",
		B_NORMAL_PRIORITY, args);
	if (thread < 0) {
		delete args;
		session->connecting = false;
		return;
	}
	resume_thread(thread);
}


void
HIDHost::SetPairedCheck(PairedCheck check, void* cookie)
{
	BAutolock locker(fLock);
	fPairedCheck = check;
	fPairedCookie = cookie;
}


void
HIDHost::LinkDown(const bdaddr_t& address)
{
	if (fControlNode < 0)
		return;

	BAutolock locker(fLock);
	Session* session = _FindLocked(address);
	if (session == NULL)
		return;

	// The descriptor belonged to that encrypted link only.
	free(session->descriptor);
	session->descriptor = NULL;
	session->descriptorLength = 0;
	_CloseLocked(session);
}


/*static*/ bool
HIDHost::FindReportDescriptor(const uint8* list, size_t listLength,
	const uint8** _start, size_t* _length)
{
	// Data elements (Core 6.0, Vol 3, Part B, 3): a header byte with the
	// type in bits 7-3 and the size index in bits 2-0, then for size index
	// 5, 6 and 7 a length of 1, 2 or 4 bytes. Wanted: the first sequence
	// (type 6), in it an unsigned 8-bit 0x22 (Report), then a text string
	// or a byte sequence (type 4) with the descriptor.
	struct Reader {
		const uint8*	data;
		size_t			length;
		size_t			position;

		bool Next(uint8* type, const uint8** body, size_t* bodyLength)
		{
			if (position >= length)
				return false;
			uint8 header = data[position++];
			*type = header >> 3;
			uint8 sizeIndex = header & 0x7;
			size_t size;
			if (*type == 0)
				size = 0;
			else if (sizeIndex <= 4)
				size = (size_t)1 << sizeIndex;
			else {
				size_t lengthBytes = (size_t)1 << (sizeIndex - 5);
				if (length - position < lengthBytes)
					return false;
				size = 0;
				for (size_t i = 0; i < lengthBytes; i++)
					size = (size << 8) | data[position++];
			}
			if (length - position < size)
				return false;
			*body = data + position;
			*bodyLength = size;
			position += size;
			return true;
		}
	};

	if (list == NULL)
		return false;

	Reader outer = { list, listLength, 0 };
	uint8 type;
	const uint8* body;
	size_t bodyLength;
	while (outer.Next(&type, &body, &bodyLength)) {
		if (type != 6)
			continue;

		Reader inner = { body, bodyLength, 0 };
		if (!inner.Next(&type, &body, &bodyLength) || type != 1
			|| bodyLength != 1 || body[0] != 0x22)
			continue;
		if (!inner.Next(&type, &body, &bodyLength) || type != 4
			|| bodyLength == 0)
			continue;

		*_start = body;
		*_length = bodyLength;
		return true;
	}
	return false;
}


// #pragma mark - threads


/*static*/ int32
HIDHost::_ListenThread(void* data)
{
	listen_args* args = (listen_args*)data;
	HIDHost* host = args->host;
	uint16 psm = args->psm;
	delete args;
	host->_Listen(psm);
	return 0;
}


/*static*/ int32
HIDHost::_ConnectThread(void* data)
{
	reader_args* args = (reader_args*)data;
	HIDHost* host = args->host;
	Session* session = (Session*)args->session;
	delete args;
	host->_Connect(session);
	return 0;
}


/*static*/ int32
HIDHost::_ReadThread(void* data)
{
	reader_args* args = (reader_args*)data;
	HIDHost* host = args->host;
	Session* session = (Session*)args->session;
	bool interrupt = args->interrupt;
	int fd = args->fd;
	delete args;
	host->_Read(session, interrupt, fd);
	return 0;
}


/*static*/ int32
HIDHost::_OutputThread(void* data)
{
	((HIDHost*)data)->_Output();
	return 0;
}


void
HIDHost::_Listen(uint16 psm)
{
	int index = psm == kPSMControl ? 0 : 1;
	while (!fQuitting) {
		struct sockaddr_l2cap peer;
		memset(&peer, 0, sizeof(peer));
		socklen_t length = sizeof(peer);
		int fd = accept(fListenSockets[index], (struct sockaddr*)&peer,
			&length);
		if (fd < 0) {
			if (fQuitting)
				break;
			snooze(100000);
			continue;
		}

		// A channel that came without the device's address cannot be
		// checked; said apart from "not paired", which the L2CAP module
		// once caused for every channel a device opened itself (G4 of
		// #5516).
		static const bdaddr_t kNoAddress = {{0, 0, 0, 0, 0, 0}};
		if (length < (socklen_t)sizeof(peer)
			|| peer.l2cap_family != AF_BLUETOOTH
			|| bdaddrUtils::Compare(peer.l2cap_bdaddr, kNoAddress)) {
			syslog(LOG_NOTICE, "bluetooth_hid: PSM %#x refused, the channel "
				"came without the device's address", psm);
			close(fd);
			continue;
		}

		// Only a paired device may open a HID channel. Others were kept
		// without a reader or timeout and filled all 64 sessions. The check
		// takes the server's device lock, so not under fLock. A paired
		// address alone starts nothing: the report descriptor comes only
		// with DeviceReady() after Encryption Change, and LinkDown() takes
		// it away again (N4 of the network audit, Dec 2026).
		PairedCheck check;
		void* cookie;
		{
			BAutolock locker(fLock);
			check = fPairedCheck;
			cookie = fPairedCookie;
		}
		if (check == NULL || !check(peer.l2cap_bdaddr, cookie)) {
			syslog(LOG_NOTICE, "bluetooth_hid: PSM %#x refused, the device "
				"is not paired", psm);
			close(fd);
			continue;
		}

		BAutolock locker(fLock);
		Session* session = _FindOrAddLocked(peer.l2cap_bdaddr);
		if (session == NULL || session->channel[index] >= 0 || fQuitting) {
			if (!fQuitting) {
				syslog(LOG_NOTICE, "bluetooth_hid: device opened PSM %#x, "
					"ignored (%s)", psm, session == NULL
						? "session table full" : "channel already open");
			}
			close(fd);
			continue;
		}
		session->channel[index] = fd;
		syslog(LOG_INFO, "bluetooth_hid: device opened PSM %#x", psm);
		TRACE_BT("HIDHost: %s opened PSM %#x\n",
			bdaddrUtils::ToString(peer.l2cap_bdaddr).String(), psm);
		_TryStartLocked(session);
	}
}


void
HIDHost::_Connect(Session* session)
{
	snooze(kConnectDelay);

	bool waitForDevice;
	{
		BAutolock locker(fLock);
		waitForDevice = session->deviceOpens;
	}
	if (waitForDevice) {
		syslog(LOG_INFO, "bluetooth_hid: the device started the link and "
			"reconnects by itself; waiting for its HID channels");
		bigtime_t deadline = system_time() + kDeviceOpenWait;
		bool done = false;
		while (!fQuitting && system_time() < deadline) {
			{
				BAutolock locker(fLock);
				if (session->descriptor == NULL
					|| (session->channel[0] >= 0
						&& session->channel[1] >= 0)) {
					done = true;
					break;
				}
			}
			snooze(kDeviceOpenPoll);
		}
		if (!done && !fQuitting) {
			BAutolock locker(fLock);
			if (session->descriptor != NULL) {
				syslog(LOG_NOTICE, "bluetooth_hid: the device opened no "
					"HID channel in %d s (control %s, interrupt %s); "
					"opening them from here",
					(int)(kDeviceOpenWait / 1000000),
					session->channel[0] >= 0 ? "open" : "closed",
					session->channel[1] >= 0 ? "open" : "closed");
			}
		}
	}

	static const uint16 psms[2] = { kPSMControl, kPSMInterrupt };
	for (int i = 0; i < 2 && !fQuitting; i++) {
		bdaddr_t address;
		{
			BAutolock locker(fLock);
			if (session->descriptor == NULL)
				break;
			if (session->channel[i] >= 0)
				continue;
			address = session->address;
		}

		// The control channel first (HID profile 1.1.1, 5.2.2).
		int fd = socket(PF_BLUETOOTH, SOCK_SEQPACKET, BLUETOOTH_PROTO_L2CAP);
		if (fd < 0)
			break;
		// Do not block forever if the device ignores a duplicate open while
		// opening the same PSM itself.
		struct timeval timeout;
		timeout.tv_sec = 5;
		timeout.tv_usec = 0;
		if (setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout,
				sizeof(timeout)) < 0) {
			syslog(LOG_WARNING, "bluetooth_hid: cannot set connect timeout "
				"on PSM %#x: %s", psms[i], strerror(errno));
		}
		struct sockaddr_l2cap remote;
		memset(&remote, 0, sizeof(remote));
		remote.l2cap_len = sizeof(remote);
		remote.l2cap_family = AF_BLUETOOTH;
		remote.l2cap_bdaddr = address;
		remote.l2cap_psm = B_HOST_TO_LENDIAN_INT16(psms[i]);
		syslog(LOG_INFO, "bluetooth_hid: opening PSM %#x", psms[i]);
		if (connect(fd, (struct sockaddr*)&remote, sizeof(remote)) < 0) {
			syslog(LOG_NOTICE, "bluetooth_hid: cannot open PSM %#x: %s",
				psms[i], strerror(errno));
			close(fd);
			break;
		}
		// Clear the connect-only timeout so later send() calls wait normally.
		timeout.tv_sec = 0;
		timeout.tv_usec = 0;
		if (setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout,
				sizeof(timeout)) < 0) {
			syslog(LOG_WARNING, "bluetooth_hid: cannot clear connect timeout "
				"on PSM %#x: %s", psms[i], strerror(errno));
		}

		BAutolock locker(fLock);
		if (fQuitting || session->descriptor == NULL
			|| session->channel[i] >= 0) {
			// The link went down or the device opened it meanwhile.
			close(fd);
			if (fQuitting || session->descriptor == NULL)
				break;
			continue;
		}
		session->channel[i] = fd;
		syslog(LOG_INFO, "bluetooth_hid: host opened PSM %#x", psms[i]);
	}

	BAutolock locker(fLock);
	session->connecting = false;
	_TryStartLocked(session);
	if (!fQuitting && session->kernelID < 0 && session->descriptor != NULL) {
		syslog(LOG_NOTICE, "bluetooth_hid: not published (control %s, "
			"interrupt %s, readers %d/%d)",
			session->channel[0] >= 0 ? "open" : "closed",
			session->channel[1] >= 0 ? "open" : "closed",
			session->reading[0] ? 1 : 0, session->reading[1] ? 1 : 0);
	}
}


void
HIDHost::_Read(Session* session, bool interrupt, int fd)
{
	int index = interrupt ? 1 : 0;

	uint8 buffer[R5_BTHID_MAX_REPORT + 1];
	while (true) {
		ssize_t received = recv(fd, buffer, sizeof(buffer), 0);
		if (received <= 0)
			break;

		if (!interrupt) {
			// The device leaves for good (HID profile 1.1.1, 7.4.2).
			if (buffer[0] == kVirtualCableUnplug)
				break;
			continue;
		}

		if (received < 2 || buffer[0] != kDataInput)
			continue;

		int32 id;
		{
			BAutolock locker(fLock);
			id = session->channel[index] == fd ? session->kernelID : -1;
		}
		if (id < 0)
			break;

		r5_bthid_input input;
		input.id = id;
		input.length = received - 1;
		input.data = buffer + 1;
		ioctl(fControlNode, R5_BTHID_INPUT, &input, sizeof(input));
	}

	// This reader owns its descriptor: only it closes it, so the number
	// cannot be reused while it still reads. If _CloseLocked() already
	// detached this descriptor for a reconnect, leave the new channels alone.
	BAutolock locker(fLock);
	close(fd);
	if (session->channel[index] == fd) {
		session->channel[index] = -1;
		session->reading[index] = false;
		_CloseLocked(session);
	}
	thread_id self = find_thread(NULL);
	for (int32 i = 0; i < fActiveReaders.CountItems(); i++) {
		if (fActiveReaders.ItemAt(i)->thread == self) {
			delete fActiveReaders.RemoveItemAt(i);
			break;
		}
	}
}


void
HIDHost::_Output()
{
	uint8 buffer[R5_BTHID_MAX_REPORT + 1];
	while (!fQuitting) {
		r5_bthid_output output;
		memset(&output, 0, sizeof(output));
		output.timeout = 500000;
		output.data = buffer + 1;
		output.capacity = R5_BTHID_MAX_REPORT;
		if (ioctl(fControlNode, R5_BTHID_GET_OUTPUT, &output,
				sizeof(output)) != 0)
			continue;
		if (output.length == 0 || output.length > R5_BTHID_MAX_REPORT)
			continue;

		BAutolock locker(fLock);
		Session* session = _FindByKernelIDLocked(output.id);
		if (session == NULL) {
			// Not a Classic device: an LE one (step 6), outside the lock.
			LEOutputHook hook = fLEOutputHook;
			void* cookie = fLEOutputCookie;
			locker.Unlock();
			if (hook != NULL)
				hook(output.id, buffer + 1, output.length, cookie);
			continue;
		}
		if (session->channel[1] < 0)
			continue;
		buffer[0] = kDataOutput;
		send(session->channel[1], buffer, output.length + 1, 0);
	}
}


// #pragma mark - sessions (fLock held)


HIDHost::Session*
HIDHost::_FindLocked(const bdaddr_t& address)
{
	for (int32 i = 0; i < fSessions.CountItems(); i++) {
		Session* session = fSessions.ItemAt(i);
		if (bdaddrUtils::Compare(session->address, address))
			return session;
	}
	return NULL;
}


HIDHost::Session*
HIDHost::_FindByKernelIDLocked(int32 id)
{
	for (int32 i = 0; i < fSessions.CountItems(); i++) {
		Session* session = fSessions.ItemAt(i);
		if (session->kernelID == id)
			return session;
	}
	return NULL;
}


HIDHost::Session*
HIDHost::_FindOrAddLocked(const bdaddr_t& address)
{
	// Sessions stay until the server quits (one per device that ever
	// connected), so threads never hold a deleted one.
	Session* session = _FindLocked(address);
	if (session != NULL)
		return session;

	if (fSessions.CountItems() >= 64) {
		// Full: a session that no thread uses any more (no channel, no
		// reader, no connect, no device) takes the new address. Devices
		// that come and go (or change their address) filled all 64, and
		// real keyboards and mice were refused until the server restarted.
		for (int32 i = 0; i < fSessions.CountItems(); i++) {
			Session* idle = fSessions.ItemAt(i);
			if (idle->connecting || idle->kernelID >= 0
				|| idle->channel[0] >= 0 || idle->channel[1] >= 0
				|| idle->reading[0] || idle->reading[1])
				continue;
			// Its report descriptor was the old device's.
			free(idle->descriptor);
			idle->descriptor = NULL;
			idle->descriptorLength = 0;
			memset(&idle->info, 0, sizeof(idle->info));
			idle->address = address;
			return idle;
		}
		return NULL;
	}
	session = new(std::nothrow) Session(address);
	if (session == NULL || !fSessions.AddItem(session)) {
		delete session;
		return NULL;
	}
	return session;
}


void
HIDHost::_TryStartLocked(Session* session)
{
	if (fQuitting || session->kernelID >= 0
		|| session->channel[0] < 0 || session->channel[1] < 0)
		return;
	if (session->descriptor == NULL) {
		syslog(LOG_INFO, "bluetooth_hid: channels open, waiting for report "
			"descriptor");
		return;
	}
	if (session->reading[0] || session->reading[1]) {
		syslog(LOG_NOTICE, "bluetooth_hid: not published (previous readers "
			"still active %d/%d)", session->reading[0] ? 1 : 0,
			session->reading[1] ? 1 : 0);
		return;
	}

	r5_bthid_create create;
	memset(&create, 0, sizeof(create));
	create.descriptor = session->descriptor;
	create.descriptor_length = session->descriptorLength;
	if (ioctl(fControlNode, R5_BTHID_CREATE, &create, sizeof(create)) != 0) {
		syslog(LOG_WARNING, "bluetooth_hid: device not supported (%s)",
			strerror(errno));
		_CloseLocked(session);
		return;
	}
	session->kernelID = create.id;
	if (session->info.vendor_id != 0 || session->info.name[0] != '\0') {
		r5_bthid_info info = session->info;
		info.id = create.id;
		ioctl(fControlNode, R5_BTHID_SET_INFO, &info, sizeof(info));
	}

	for (int i = 0; i < 2; i++) {
		reader_args* args = new(std::nothrow) reader_args;
		ActiveReader* entry = new(std::nothrow) ActiveReader;
		if (args == NULL || entry == NULL) {
			delete args;
			delete entry;
			break;
		}
		args->host = this;
		args->session = session;
		args->interrupt = i == 1;
		args->fd = session->channel[i];
		thread_id thread = spawn_thread(_ReadThread,
			i == 0 ? "bt hid control" : "bt hid interrupt",
			B_URGENT_DISPLAY_PRIORITY, args);
		if (thread < 0) {
			delete args;
			delete entry;
			break;
		}
		entry->thread = thread;
		entry->fd = session->channel[i];
		if (!fActiveReaders.AddItem(entry)) {
			kill_thread(thread);
			delete args;
			delete entry;
			break;
		}
		session->reading[i] = true;
		resume_thread(thread);
	}
	if (!session->reading[0] || !session->reading[1]) {
		syslog(LOG_WARNING, "bluetooth_hid: not published (reader thread "
			"failed)");
		_CloseLocked(session);
		return;
	}

	syslog(LOG_INFO, "bluetooth_hid: br-edr hid ready (%" B_PRIu32
		" input device%s)", create.handlers, create.handlers == 1 ? "" : "s");
}


void
HIDHost::_CloseLocked(Session* session)
{
	if (session->kernelID >= 0) {
		int32 id = session->kernelID;
		ioctl(fControlNode, R5_BTHID_DESTROY, &id, sizeof(id));
		session->kernelID = -1;
		syslog(LOG_INFO, "bluetooth_hid: device gone");
	}

	for (int i = 0; i < 2; i++) {
		if (session->channel[i] < 0)
			continue;
		int fd = session->channel[i];
		session->channel[i] = -1;
		if (session->reading[i]) {
			// Detach from the session so a quick reconnect is not dropped,
			// and wake the reader, which closes the descriptor itself.
			session->reading[i] = false;
			shutdown(fd, SHUT_RDWR);
		} else {
			close(fd);
		}
	}
}


int32
HIDHost::Battery(const bdaddr_t& address)
{
	int32 id;
	{
		BAutolock locker(fLock);
		Session* session = _FindLocked(address);
		id = session != NULL ? session->kernelID : -1;
	}
	if (fControlNode < 0 || id < 0)
		return -1;

	// Only the driver lock: no wait for the device.
	r5_bthid_battery battery;
	battery.id = id;
	battery.battery = -1;
	if (ioctl(fControlNode, R5_BTHID_GET_BATTERY, &battery,
			sizeof(battery)) != 0
		|| battery.battery < 0 || battery.battery > 100)
		return -1;
	return battery.battery;
}


// #pragma mark - BLE HID over GATT (step 6)


int32
HIDHost::CreateLEDevice(const uint8* descriptor, size_t length,
	uint32* _handlers)
{
	if (fControlNode < 0 || descriptor == NULL || length == 0
		|| length > R5_BTHID_MAX_DESCRIPTOR)
		return -1;

	r5_bthid_create create;
	memset(&create, 0, sizeof(create));
	create.descriptor = descriptor;
	create.descriptor_length = length;
	if (ioctl(fControlNode, R5_BTHID_CREATE, &create, sizeof(create)) != 0)
		return -1;
	if (_handlers != NULL)
		*_handlers = create.handlers;
	return create.id;
}


void
HIDHost::LEInput(int32 id, const uint8* data, size_t length)
{
	if (fControlNode < 0 || id < 0 || length == 0
		|| length > R5_BTHID_MAX_REPORT)
		return;
	r5_bthid_input input;
	input.id = id;
	input.length = length;
	input.data = data;
	ioctl(fControlNode, R5_BTHID_INPUT, &input, sizeof(input));
}


void
HIDHost::DestroyLEDevice(int32 id)
{
	if (fControlNode < 0 || id < 0)
		return;
	ioctl(fControlNode, R5_BTHID_DESTROY, &id, sizeof(id));
	syslog(LOG_INFO, "bluetooth_hid: ble device gone");
}


void
HIDHost::SetLEDeviceInfo(int32 id, uint16 vendorID, uint16 productID,
	uint16 version, const char* name)
{
	if (fControlNode < 0 || id < 0)
		return;
	r5_bthid_info info;
	memset(&info, 0, sizeof(info));
	info.id = id;
	info.vendor_id = vendorID;
	info.product_id = productID;
	info.version = version;
	strlcpy(info.name, name != NULL ? name : "", sizeof(info.name));
	ioctl(fControlNode, R5_BTHID_SET_INFO, &info, sizeof(info));
}


void
HIDHost::SetLEOutputHook(LEOutputHook hook, void* cookie)
{
	BAutolock locker(fLock);
	fLEOutputHook = hook;
	fLEOutputCookie = cookie;
}
