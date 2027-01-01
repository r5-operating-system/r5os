/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * libr5admin.so: see R5Admin.h.
 */

#include <MessagePrivate.h>
#include <kernel/util/KMessage.h>

#include <R5Admin.h>

#include <InputServerTypes.h>
#include <R5AdminWire.h>
#include <SudoProtocol.h>
#include <r5_devfs_defs.h>
#include <r5_trusted_add_on.h>
#include <syscalls.h>

#include <Alert.h>
#include <Button.h>
#include <DataIO.h>
#include <Drivers.h>
#include <FindDirectory.h>
#include <InterfaceDefs.h>
#include <Invoker.h>
#include <MessageFilter.h>
#include <R5Security.h>
#include <StorageDefs.h>
#include <String.h>
#include <StringList.h>
#include <TypeConstants.h>
#include <fs_attr.h>
#include <View.h>
#include <Window.h>

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <limits.h>
#include <math.h>
#include <new>
#include <pthread.h>
#include <pwd.h>
#include <shadow.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <vector>


// The wire format is shared with libbe (_control_input_server_(), which
// cannot link this library): R5AdminWire.h, header-only.
static const int32 kRequestCode = kR5AdminRequestCode;
static const int32 kReplyCode = kR5AdminReplyCode;
static const char* kReplyPortField = kR5AdminReplyPortField;
static const ssize_t kMaxRequest = kR5AdminMaxRequest;


namespace {


// Every value of a request where the message keeps it: a request may hold
// a password or a derived key, and a BMessage frees its data without
// wiping it.
void
wipe_message(BMessage& message)
{
	// Each field is wiped and removed (libr5security), so the first field
	// is always the next one.
	char* name;
	type_code type;
	int32 count;
	while (message.GetInfo(B_ANY_TYPE, 0, &name, &type, &count) == B_OK) {
		BString field(name);
		BSecurityKit::BSecureBuffer::WipeMessageField(message,
			field.String());
	}
}


struct admin_port {
	port_id				port;
	thread_id			thread;
	r5_admin_handler	handler;
	void*				cookie;
	admin_port*			next;
};


admin_port* sPorts = NULL;
// Guards sPorts; start and stop are rare.
int32 sPortsLock = 0;


void
lock_ports()
{
	while (atomic_test_and_set(&sPortsLock, 1, 0) != 0)
		snooze(1000);
}


void
unlock_ports()
{
	atomic_set(&sPortsLock, 0);
}


void
answer(port_id replyPort, team_id senderTeam, BMessage& reply)
{
	// Only to a port of the team that sent the request: a request cannot
	// make the service write into someone else's port.
	port_info info;
	if (replyPort < 0 || get_port_info(replyPort, &info) != B_OK
		|| info.team != senderTeam)
		return;
	ssize_t size = reply.FlattenedSize();
	if (size <= 0)
		return;
	char* buffer = (char*)malloc(size);
	if (buffer == NULL)
		return;
	if (reply.Flatten(buffer, size) == B_OK) {
		write_port_etc(replyPort, kReplyCode, buffer, size,
			B_RELATIVE_TIMEOUT, 1000000);
	}
	// Accounts and privilege audit P21 (9 Dec 2026): an answer may carry a
	// secret (a key handed to Login); wiped before it is freed.
	BSecurityKit::BSecureBuffer::WipeMemory(buffer, size);
	free(buffer);
}


status_t
read_requests(void* data)
{
	admin_port* port = (admin_port*)data;
	while (true) {
		port_message_info info;
		status_t status = get_port_message_info_etc(port->port, &info, 0, 0);
		if (status == B_INTERRUPTED)
			continue;
		if (status != B_OK)
			break;

		int32 code;
		char* buffer = NULL;
		if (info.size > 0 && (ssize_t)info.size <= kMaxRequest)
			buffer = (char*)malloc(info.size);
		ssize_t read;
		if (buffer != NULL) {
			// Accounts audit P2: the sender comes from the message that is
			// read, in the same step (docs/KERNEL.md, "Ports"). A larger
			// message first now (B_BUFFER_OVERFLOW): look again.
			read = _kern_r5_read_port_with_info_etc(port->port, &code, buffer,
				info.size, &info, sizeof(info), B_RELATIVE_TIMEOUT, 0);
			if (read == B_BUFFER_OVERFLOW) {
				free(buffer);
				continue;
			}
		} else {
			// Read even what is refused, or it would stay first in the port.
			char dummy;
			read = read_port_etc(port->port, &code, &dummy, sizeof(dummy),
				B_RELATIVE_TIMEOUT, 0);
		}
		if (read == B_BAD_PORT_ID)
			break;
		if (buffer == NULL || read != (ssize_t)info.size
			|| code != kRequestCode) {
			if (buffer != NULL) {
				BSecurityKit::BSecureBuffer::WipeMemory(buffer, info.size);
				free(buffer);
			}
			continue;
		}

		BMessage request;
		status = request.Unflatten(buffer, info.size);
		// Requests may hold a password or derived key: wipe before freeing.
		BSecurityKit::BSecureBuffer::WipeMemory(buffer, info.size);
		free(buffer);
		if (status != B_OK)
			continue;

		port_id replyPort = request.GetInt32(kReplyPortField, -1);
		request.RemoveName(kReplyPortField);

		r5_admin_sender sender;
		sender.uid = info.sender;
		sender.gid = info.sender_group;
		sender.team = info.sender_team;

		BMessage reply(B_REPLY);
		port->handler(&request, sender, &reply, port->cookie);
		// What the handler left in the request is wiped before it goes.
		wipe_message(request);
		answer(replyPort, sender.team, reply);
	}
	return B_OK;
}


} // namespace


status_t
r5_admin_port_start(const char* name, r5_admin_handler handler, void* cookie,
	port_id* _port)
{
	if (handler == NULL || _port == NULL)
		return B_BAD_VALUE;

	admin_port* port = new(std::nothrow) admin_port;
	if (port == NULL)
		return B_NO_MEMORY;
	port->handler = handler;
	port->cookie = cookie;
	port->port = create_port(16, name != NULL ? name : "r5 admin");
	if (port->port < 0) {
		status_t error = port->port;
		delete port;
		return error;
	}
	port->thread = spawn_thread(read_requests, "r5 admin requests",
		B_NORMAL_PRIORITY, port);
	if (port->thread < 0) {
		status_t error = port->thread;
		delete_port(port->port);
		delete port;
		return error;
	}

	lock_ports();
	port->next = sPorts;
	sPorts = port;
	unlock_ports();

	resume_thread(port->thread);
	*_port = port->port;
	return B_OK;
}


void
r5_admin_port_stop(port_id portID)
{
	lock_ports();
	admin_port** link = &sPorts;
	admin_port* port = NULL;
	while (*link != NULL) {
		if ((*link)->port == portID) {
			port = *link;
			*link = port->next;
			break;
		}
		link = &(*link)->next;
	}
	unlock_ports();
	if (port == NULL)
		return;

	delete_port(port->port);
	status_t result;
	wait_for_thread(port->thread, &result);
	delete port;
}


bool
r5_admin_port_reply(BMessage* message, port_id port)
{
	if (message == NULL || message->what != R5_ADMIN_PORT_REQUEST)
		return false;
	BMessage reply(B_REPLY);
	reply.AddInt32("port", port);
	message->SendReply(&reply);
	return true;
}


status_t
r5_admin_send(const BMessenger& service, BMessage* request, BMessage* reply,
	bigtime_t timeout)
{
	if (request == NULL || reply == NULL)
		return B_BAD_VALUE;
	// The wire format and the client's checks (the port is the service
	// team's; a caller that is not uid 0 talks only to a uid 0 team,
	// installer audit M2) are in R5AdminWire.h, shared with libbe.
	port_id port;
	status_t status = r5_admin_wire_find_port(service, timeout, &port);
	if (status != B_OK)
		return status;
	return r5_admin_wire_call(port, service.Team(), request, reply, timeout,
		wipe_message);
}


static bool team_in_grant_file(team_id team);


bool
r5_admin_sender_allowed(const r5_admin_sender& sender)
{
	// The kernel named this sender (admin port): uid, team and the grant
	// are its own, not a reply address it chose.
	if (sender.uid == 0)
		return true;

	struct passwd entry;
	struct passwd* account = NULL;
	char buffer[1024];
	if (getpwuid_r(sender.uid, &entry, buffer, sizeof(buffer), &account) == 0
		&& account != NULL && r5_admin_in_admin_group(account->pw_name)) {
		return true;
	}

	// The grant file only when it is Login's (installer audit M2).
	return team_in_grant_file(sender.team);
}


bool
r5_admin_is_system_guest(uid_t uid)
{
	static const char* kGuestUidPath = "/boot/system/settings/r5-guest-uid";

	struct stat st;
	if (lstat(kGuestUidPath, &st) != 0 || !S_ISREG(st.st_mode)
		|| st.st_uid != 0 || (st.st_mode & (S_IWGRP | S_IWOTH)) != 0)
		return false;
	FILE* file = fopen(kGuestUidPath, "r");
	if (file == NULL)
		return false;
	long value = -1;
	bool ok = fscanf(file, "%ld", &value) == 1;
	fclose(file);
	if (!ok || value < 1000 || (uid_t)value != uid)
		return false;

	struct passwd entry;
	struct passwd* pwd = NULL;
	char buffer[1024];
	if (getpwuid_r(uid, &entry, buffer, sizeof(buffer), &pwd) != 0
		|| pwd == NULL || pwd->pw_name == NULL || pwd->pw_dir == NULL)
		return false;
	return strcmp(pwd->pw_name, "guest") == 0
		&& strcmp(pwd->pw_dir, "/boot/home/users/guest") == 0;
}


// #pragma mark - local messages (25 Nov 2026)


static const char* kLocalField = "r5:local";
static const size_t kLocalTokenSize = 16;
static uint8 sLocalToken[kLocalTokenSize];
static status_t sLocalTokenStatus = B_NO_INIT;
static pthread_once_t sLocalTokenOnce = PTHREAD_ONCE_INIT;


static void
make_local_token()
{
	int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
	if (fd < 0) {
		sLocalTokenStatus = errno;
		return;
	}
	size_t done = 0;
	while (done < kLocalTokenSize) {
		ssize_t bytes = read(fd, sLocalToken + done, kLocalTokenSize - done);
		if (bytes <= 0) {
			sLocalTokenStatus = bytes < 0 ? errno : B_IO_ERROR;
			close(fd);
			return;
		}
		done += bytes;
	}
	close(fd);
	sLocalTokenStatus = B_OK;
}


status_t
r5_admin_mark_local(BMessage* message)
{
	if (message == NULL)
		return B_BAD_VALUE;
	pthread_once(&sLocalTokenOnce, &make_local_token);
	if (sLocalTokenStatus != B_OK)
		return sLocalTokenStatus;
	message->RemoveName(kLocalField);
	return message->AddData(kLocalField, B_RAW_TYPE, sLocalToken,
		kLocalTokenSize);
}


bool
r5_admin_is_local(const BMessage* message)
{
	if (message == NULL)
		return false;
	pthread_once(&sLocalTokenOnce, &make_local_token);
	if (sLocalTokenStatus != B_OK)
		return false;
	const void* data = NULL;
	ssize_t size = 0;
	if (message->FindData(kLocalField, B_RAW_TYPE, &data, &size) != B_OK
		|| data == NULL || size != (ssize_t)kLocalTokenSize)
		return false;
	// The same time for every wrong token.
	uint8 difference = 0;
	for (size_t i = 0; i < kLocalTokenSize; i++)
		difference |= ((const uint8*)data)[i] ^ sLocalToken[i];
	return difference == 0;
}


// #pragma mark - files in a person's home (25 Nov 2026)


int
r5_admin_open_nofollow(const char* base, const char* relative, int flags,
	mode_t createMode, mode_t fileMode)
{
	if (base == NULL || base[0] == '\0') {
		errno = B_BAD_VALUE;
		return -1;
	}
	const int kAlways = O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC;
	bool hasRelative = relative != NULL && relative[0] != '\0';
	int fd = open(base, (hasRelative ? O_RDONLY | O_DIRECTORY : flags)
		| kAlways, fileMode);
	if (fd < 0 || !hasRelative)
		return fd;

	const char* cursor = relative;
	for (;;) {
		while (*cursor == '/')
			cursor++;
		if (*cursor == '\0')
			return fd;

		char part[B_FILE_NAME_LENGTH];
		const char* end = strchr(cursor, '/');
		size_t length = end != NULL ? (size_t)(end - cursor) : strlen(cursor);
		if (length >= sizeof(part)) {
			close(fd);
			errno = B_NAME_TOO_LONG;
			return -1;
		}
		memcpy(part, cursor, length);
		part[length] = '\0';
		if (strcmp(part, ".") == 0 || strcmp(part, "..") == 0) {
			close(fd);
			errno = B_BAD_VALUE;
			return -1;
		}
		cursor += length;
		while (*cursor == '/')
			cursor++;
		bool last = *cursor == '\0';

		int partFlags = last ? flags : O_RDONLY | O_DIRECTORY;
		int next = openat(fd, part, partFlags | kAlways, fileMode);
		if (next < 0 && errno == ENOENT && createMode != 0
			&& (partFlags & O_DIRECTORY) != 0) {
			if (mkdirat(fd, part, createMode) == 0 || errno == EEXIST)
				next = openat(fd, part, partFlags | kAlways, fileMode);
		}
		int error = errno;
		close(fd);
		if (next < 0) {
			errno = error;
			return -1;
		}
		fd = next;
		if (last)
			return fd;
	}
}


status_t
r5_admin_set_owner(int fd, uid_t uid, gid_t gid, mode_t mode)
{
	struct stat st;
	if (fstat(fd, &st) != 0)
		return errno;
	if (S_ISREG(st.st_mode) && st.st_nlink > 1)
		return B_NOT_ALLOWED;
	if (uid != (uid_t)-1 && (st.st_uid != uid || st.st_gid != gid)
		&& fchown(fd, uid, gid) != 0)
		return errno;
	if (mode != (mode_t)-1 && (st.st_mode & 07777) != (mode & 07777)
		&& fchmod(fd, mode) != 0)
		return errno;
	return B_OK;
}


// #pragma mark - the administrator prompt (2 Dec 2026)


// Sent to Login's admin port. The same values are in Login's
// AccountAdmin.h. A value that shipped does not change.
static const uint32 kMsgAdminElevate = 'r5ev';
static const uint32 kMsgAdminElevateStatus = 'r5es';
static const uint32 kMsgAdminWriteMachineFile = 'r5mw';
static const char* kGrantFile = "/boot/system/settings/r5-machine-unlock";
static const char* kLoginSignature = "application/x-vnd.Haiku-Login";
static const bigtime_t kElevatePoll = 250000;


static bool
team_in_grant_file(team_id team)
{
	FILE* grants = fopen(kGrantFile, "r");
	if (grants == NULL)
		return false;
	// The file is Login's (uid 0, mode 0644); nobody else writes it.
	struct stat st;
	if (fstat(fileno(grants), &st) != 0 || st.st_uid != 0
		|| (st.st_mode & (S_IWGRP | S_IWOTH)) != 0) {
		fclose(grants);
		return false;
	}
	bool granted = false;
	long grantTeam;
	long long until;
	time_t now = time(NULL);
	while (!granted
		&& fscanf(grants, " team %ld until %lld", &grantTeam, &until) == 2) {
		granted = grantTeam == (long)team && until > (long long)now;
	}
	fclose(grants);
	return granted;
}


bool
r5_admin_sender_elevated(const r5_admin_sender& sender)
{
	if (sender.uid == 0)
		return true;
	if (sender.team <= 0)
		return false;
	// A team id is not used again soon, but check that it is still the
	// sender's: Login drops the grant of a team that ended.
	team_info info;
	if (get_team_info(sender.team, &info) != B_OK || info.uid != sender.uid)
		return false;
	return team_in_grant_file(sender.team);
}


namespace BAdminKit {


BAdminRequest::BAdminRequest(const char* reason)
	:
	fReason(reason != NULL ? strdup(reason) : NULL)
{
}


BAdminRequest::~BAdminRequest()
{
	free(fReason);
}


const char*
BAdminRequest::Reason() const
{
	return fReason != NULL ? fReason : "";
}


status_t
BAdminRequest::Go(bigtime_t timeout)
{
	if (geteuid() == 0)
		return B_OK;

	BMessenger login(kLoginSignature);
	if (!login.IsValid())
		return B_NAME_NOT_FOUND;

	bigtime_t deadline = timeout == B_INFINITE_TIMEOUT
		? B_INFINITE_TIMEOUT : system_time() + timeout;

	BMessage request(kMsgAdminElevate);
	request.AddString("reason", Reason());
	BMessage reply;
	status_t status = r5_admin_send(login, &request, &reply);
	if (status != B_OK)
		return status;
	status = reply.GetInt32("error", B_ERROR);
	if (status != B_WOULD_BLOCK)
		return status;
	int32 ticket = reply.GetInt32("ticket", -1);
	if (ticket < 0)
		return B_ERROR;

	// The person answers on Sign in's screen; ask how it stands until then.
	// Login only gives the answer to the team that asked.
	while (true) {
		if (deadline != B_INFINITE_TIMEOUT && system_time() >= deadline)
			return B_TIMED_OUT;
		snooze(kElevatePoll);
		BMessage poll(kMsgAdminElevateStatus);
		poll.AddInt32("ticket", ticket);
		BMessage pollReply;
		status = r5_admin_send(login, &poll, &pollReply);
		if (status != B_OK)
			return status;
		status = pollReply.GetInt32("error", B_ERROR);
		if (status != B_WOULD_BLOCK)
			return status;
	}
}


struct admin_request_job {
	BAdminRequest*	request;
	BInvoker*		invoker;
};


static status_t
admin_request_thread(void* data)
{
	admin_request_job* job = (admin_request_job*)data;
	status_t status = job->request->Go();
	if (job->invoker != NULL) {
		BMessage answer(job->invoker->Message() != NULL
			? *job->invoker->Message() : BMessage((uint32)0));
		answer.RemoveName("status");
		answer.AddInt32("status", status);
		job->invoker->Invoke(&answer);
		delete job->invoker;
	}
	delete job->request;
	delete job;
	return B_OK;
}


status_t
BAdminRequest::Go(BInvoker* invoker)
{
	admin_request_job* job = new(std::nothrow) admin_request_job;
	if (job == NULL) {
		delete invoker;
		return B_NO_MEMORY;
	}
	job->request = new(std::nothrow) BAdminRequest(Reason());
	job->invoker = invoker;
	if (job->request == NULL) {
		delete invoker;
		delete job;
		return B_NO_MEMORY;
	}
	thread_id thread = spawn_thread(admin_request_thread, "admin request",
		B_NORMAL_PRIORITY, job);
	if (thread < 0) {
		delete invoker;
		delete job->request;
		delete job;
		return thread;
	}
	return resume_thread(thread);
}


}	// namespace BAdminKit


// #pragma mark - password verification and forged-input filter (2 Dec 2026)


static const bigtime_t kWrongPasswordDelay = 1000000LL;


static bool password_matches_hash(const char* password,
	const BString& required);


//! What the passwd or shadow file has as the password of \a userName.
static bool
stored_password(const char* userName, BString& required)
{
	if (userName == NULL || userName[0] == '\0')
		return false;

	struct passwd pwEntry;
	struct passwd* pwd = NULL;
	char pwBuf[2048];
	if (getpwnam_r(userName, &pwEntry, pwBuf, sizeof(pwBuf), &pwd) != 0
		|| pwd == NULL || pwd->pw_name == NULL) {
		return false;
	}

	required.Truncate(0);
	if (pwd->pw_passwd != NULL && strcmp(pwd->pw_passwd, "x") == 0) {
		struct spwd spEntry;
		struct spwd* sp = NULL;
		char spBuf[4096];
		if (getspnam_r(userName, &spEntry, spBuf, sizeof(spBuf), &sp) != 0
			|| sp == NULL) {
			return false;
		}
		if (sp->sp_pwdp != NULL)
			required.SetTo(sp->sp_pwdp);
	} else if (pwd->pw_passwd != NULL) {
		required.SetTo(pwd->pw_passwd);
	}
	return true;
}


static bool
verify_password_once(const char* userName, const char* password)
{
	if (password == NULL)
		password = "";
	BString required;
	if (!stored_password(userName, required))
		return false;

	// Owner's decision of 9 Dec 2026: an account without a stored password
	// is refused here, also on the live medium, so sudo, the administrator
	// prompt and the password unlock never let anybody in without one.
	// Sign in on Try R5 keeps its passwordless account; Login decides that
	// itself (LoginApp::ValidateLogin()).
	if (required.Length() == 0)
		return false;

	return password_matches_hash(password, required);
}


static bool
password_matches_hash(const char* password, const BString& required)
{
	// Locked account ('!' or '*').
	if (required.ByteAt(0) == '!' || required.ByteAt(0) == '*')
		return false;

	if (password[0] == '\0')
		return false;

	if (required.StartsWith("$argon2id$")) {
		bool matches = false;
		status_t status = BSecurityKit::BPasswordHash::Verify(password,
			required.String(), &matches);
		return status == B_OK && matches;
	}

	// Accounts and privilege audit P21 (9 Dec 2026): crypt() returns a
	// static buffer, and services call this from several threads (an admin
	// port thread, a looper). One at a time, and the result is compared
	// while the lock is held.
	static pthread_mutex_t sCryptLock = PTHREAD_MUTEX_INITIALIZER;
	pthread_mutex_lock(&sCryptLock);
	bool matches = false;
	const char* crypted = crypt(password, required.String());
	if (crypted != NULL) {
		size_t expectedLen = (size_t)required.Length();
		size_t actualLen = strlen(crypted);
		if (actualLen == expectedLen) {
			uint8 diff = 0;
			for (size_t i = 0; i < expectedLen; i++)
				diff |= (uint8)crypted[i] ^ (uint8)required.ByteAt(i);
			matches = diff == 0;
		}
	}
	pthread_mutex_unlock(&sCryptLock);
	return matches;
}


bool
r5_admin_verify_password(const char* userName, const char* password)
{
	if (verify_password_once(userName, password))
		return true;
	snooze(kWrongPasswordDelay);
	return false;
}


// Another program may write to a protected window's port, but it cannot
// press a real key or mouse button. A click is taken only while the real
// button is down over the view; Enter and Space (which activate buttons)
// only while that key is down on the focused view. Scripting is never taken.
//
// Accounts and privilege audit P4 (9 Dec 2026): the check looked only at
// "raw_char", while BButton::KeyDown() acts on "bytes", and Tab with Option
// moves the focus. A program sent "bytes" " " with "raw_char" 'a' and
// pressed Yes. Now a key that activates or moves the focus (Enter, Space,
// Tab, in "raw_char" or in "bytes"), a key with Command, Control or Option
// (a shortcut) and Print Screen are taken only when "bytes" and "raw_char"
// agree, the key gives that character in the keymap, and that key is down
// now. Plain typing (a password) is not held to it: a quick typist lets go
// before the window reads the key, and a typed letter does not answer.
//
// Review A follow-up (9 Dec 2026): "that key is down now" became "input_server
// sent this event" (r5_admin_event_is_real()), for those keys and for every
// click; a click's points must also be the real pointer, to 1 pixel.


static bool
admin_filter_activating(int32 character)
{
	return character == B_ENTER || character == B_SPACE || character == B_TAB;
}


//! True when \a key gives the single byte \a character in one of the maps
//! of the current keymap.
static bool
admin_filter_key_gives(int32 key, char character)
{
	if (key < 0 || key >= 128)
		return false;
	key_map* map = NULL;
	char* chars = NULL;
	get_key_map(&map, &chars);
	if (map == NULL || chars == NULL) {
		free(map);
		free(chars);
		return false;
	}
	const int32* tables[] = {
		map->normal_map, map->shift_map, map->caps_map,
		map->caps_shift_map, map->option_map, map->option_shift_map,
		map->option_caps_map, map->option_caps_shift_map, map->control_map
	};
	bool gives = false;
	for (size_t i = 0; !gives && i < sizeof(tables) / sizeof(tables[0]);
			i++) {
		int32 offset = tables[i][key];
		if (offset >= 0 && chars[offset] == 1 && chars[offset + 1] == character)
			gives = true;
	}
	free(map);
	free(chars);
	return gives;
}


//! True when \a a and \a b are at most a pixel apart on each axis.
static bool
admin_filter_near(BPoint a, BPoint b)
{
	return fabsf(a.x - b.x) <= 1.0f && fabsf(a.y - b.y) <= 1.0f;
}


static filter_result
r5_admin_input_filter(BMessage* message, BHandler** target,
	BMessageFilter* filter)
{
	if (message->HasSpecifiers())
		return B_SKIP_MESSAGE;

	switch (message->what) {
		case B_MOUSE_DOWN:
		{
			BView* view = target != NULL
				? dynamic_cast<BView*>(*target) : NULL;
			if (view == NULL || view->Window() == NULL)
				return B_SKIP_MESSAGE;
			BPoint where;
			uint32 buttons = 0;
			view->GetMouse(&where, &buttons, false);
			if (buttons == 0 || !view->Bounds().Contains(where))
				return B_SKIP_MESSAGE;
			// Review A follow-up (9 Dec 2026): the view acts on the first
			// "be:view_where" (and "where"), which a program could set to
			// any button while the real button was held elsewhere. Every
			// point the message gives must be the real pointer, to 1 pixel,
			// and the click must be one input_server sent.
			BPoint point;
			if (message->FindPoint("be:view_where", &point) != B_OK
				|| !admin_filter_near(point, where)
				|| (message->FindPoint("where", &point) == B_OK
					&& !admin_filter_near(point, where))
				|| (message->FindPoint("screen_where", &point) == B_OK
					&& !admin_filter_near(view->ConvertFromScreen(point),
						where))
				|| !r5_admin_event_is_real(message)) {
				return B_SKIP_MESSAGE;
			}
			// A real click goes to the deepest view under the pointer: the
			// target must be that view or hold it. A program can name any
			// view of the window as target while a real button is down.
			BWindow* window = view->Window();
			BView* hit = window->FindView(
				window->ConvertFromScreen(view->ConvertToScreen(where)));
			while (hit != NULL && hit != view)
				hit = hit->Parent();
			if (hit != view)
				return B_SKIP_MESSAGE;
			break;
		}
		case B_KEY_DOWN:
		case B_UNMAPPED_KEY_DOWN:
		{
			int32 rawChar = message->GetInt32("raw_char", 0);
			const char* bytes = NULL;
			int32 byte = 0;
			if (message->FindString("bytes", &bytes) == B_OK && bytes != NULL)
				byte = (uint8)bytes[0];
			int32 modifiers = message->GetInt32("modifiers", 0);
			bool activating = admin_filter_activating(rawChar)
				|| admin_filter_activating(byte);
			bool shortcut = (modifiers
				& (B_COMMAND_KEY | B_CONTROL_KEY | B_OPTION_KEY)) != 0;
			bool printKey = rawChar == B_FUNCTION_KEY || byte == B_FUNCTION_KEY;
			if (!activating && !shortcut && !printKey)
				break;
			int32 key = message->GetInt32("key", -1);
			// Review A follow-up (9 Dec 2026): the key input_server sent,
			// with these "key", "bytes", "byte", "raw_char" and modifiers,
			// also when it was let go before the window read it. Asking
			// whether "key" was down tied none of the characters to it.
			if (!r5_admin_event_is_real(message))
				return B_SKIP_MESSAGE;
			if (activating && (byte != rawChar
					|| !admin_filter_key_gives(key, (char)rawChar))) {
				return B_SKIP_MESSAGE;
			}
			// A real key goes to the focus view (or the window). A program
			// can see the key down and name an allow/yes button as target.
			BWindow* window = dynamic_cast<BWindow*>(filter->Looper());
			if (window == NULL || target == NULL
				|| (*target != window
					&& *target != window->CurrentFocus())) {
				return B_SKIP_MESSAGE;
			}
			break;
		}
		default:
			break;
	}
	return B_DISPATCH_MESSAGE;
}


BMessageFilter*
r5_admin_new_input_filter()
{
	return new(std::nothrow) BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE,
		r5_admin_input_filter);
}


// #pragma mark - signed-in sessions (7 Dec 2026)


static const char* const kActiveSessionPath
	= "/boot/system/settings/r5-desktop-session";
static const char* const kSessionsListPath
	= "/boot/system/settings/r5-desktop-sessions";
// One login name per line; a longer file is not Login's.
static const off_t kSessionFileLimit = 64 * 1024;


/*!	Reads a session file that Login (uid 0) wrote: a regular file owned by
	uid 0 that group and others cannot write, opened without following a
	link. B_ENTRY_NOT_FOUND when it is not there, B_NOT_ALLOWED when it is
	not safe to trust.
*/
static status_t
read_session_file(const char* path, BString& text)
{
	text = "";
	int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0)
		return errno == ENOENT ? B_ENTRY_NOT_FOUND : B_NOT_ALLOWED;
	struct stat st;
	if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != 0
		|| (st.st_mode & (S_IWGRP | S_IWOTH)) != 0
		|| st.st_size > kSessionFileLimit) {
		close(fd);
		return B_NOT_ALLOWED;
	}
	char buffer[1024];
	ssize_t bytes;
	while ((bytes = read(fd, buffer, sizeof(buffer))) > 0)
		text.Append(buffer, bytes);
	close(fd);
	return bytes < 0 ? B_IO_ERROR : B_OK;
}


static void
split_session_lines(const BString& text, BStringList& logins)
{
	BStringList lines;
	text.Split("\n", false, lines);
	for (int32 i = 0; i < lines.CountStrings(); i++) {
		BString line = lines.StringAt(i);
		int32 length = line.Length();
		while (length > 0 && (line[length - 1] == '\r'
				|| line[length - 1] == ' ' || line[length - 1] == '\t'))
			length--;
		line.Truncate(length);
		if (line.Length() > 0 && !logins.HasString(line))
			logins.Add(line);
	}
}


status_t
r5_admin_active_session(BString& login)
{
	login = "";
	BString text;
	status_t status = read_session_file(kActiveSessionPath, text);
	if (status != B_OK)
		return status;
	// only the first line counts, as Login writes it
	int32 end = text.FindFirst('\n');
	if (end >= 0)
		text.Truncate(end);
	BStringList first;
	split_session_lines(text, first);
	if (first.CountStrings() == 0)
		return B_ENTRY_NOT_FOUND;
	login = first.StringAt(0);
	return B_OK;
}


int32
r5_admin_signed_in_sessions(BStringList& logins)
{
	logins.MakeEmpty();
	BString text;
	if (read_session_file(kSessionsListPath, text) != B_OK)
		return 0;
	split_session_lines(text, logins);
	return logins.CountStrings();
}


// #pragma mark - replace a file (7 Dec 2026)


/*!	The type of a new file, when it has one. FAT, exFAT, NTFS and ext2 cannot
	store it; the file is worth more than its type, so that is no error.
*/
static void
set_file_type(int fd, const char* mimeType)
{
	if (mimeType != NULL) {
		fs_write_attr(fd, "BEOS:TYPE", B_MIME_STRING_TYPE, 0, mimeType,
			strlen(mimeType) + 1);
	}
}


/*!	r5_admin_set_owner() for the new file of r5_admin_replace_file(). NTFS
	refuses to change a mode. That is no error for a file that everyone may
	read and that belongs to the caller. A private file, or one for a named
	owner, is not written to a disk that cannot keep it so.
*/
static status_t
set_new_file_owner(int fd, uid_t uid, gid_t gid, mode_t mode)
{
	status_t status = r5_admin_set_owner(fd, uid, gid, mode);
	if (status != B_OK && uid == (uid_t)-1 && (mode & S_IROTH) != 0)
		return B_OK;
	return status;
}


status_t
r5_admin_replace_file(const char* path, const void* data, size_t size,
	mode_t mode, uid_t uid, gid_t gid, const char* mimeType)
{
	if (path == NULL || path[0] != '/' || (data == NULL && size != 0))
		return B_BAD_VALUE;

	BString temp(path);
	temp.Append(".tmp");
	if (temp.Length() >= B_PATH_NAME_LENGTH)
		return B_NAME_TOO_LONG;

	// A leftover from a crash goes first; O_EXCL then makes sure the file
	// written is a new one, never a link someone put there.
	unlink(temp.String());
	int fd = open(temp.String(),
		O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, mode & 0777);
	if (fd < 0)
		return errno;

	status_t status = B_OK;
	size_t written = 0;
	while (written < size) {
		ssize_t bytes = write(fd, static_cast<const uint8*>(data) + written,
			size - written);
		if (bytes < 0 && errno == EINTR)
			continue;
		if (bytes <= 0) {
			status = bytes < 0 ? errno : B_IO_ERROR;
			break;
		}
		written += bytes;
	}
	// owner and mode on the open file: the umask does not count
	if (status == B_OK)
		status = set_new_file_owner(fd, uid, gid, mode);
	// the type before the name: the file never shows up without it
	if (status == B_OK)
		set_file_type(fd, mimeType);
	if (status == B_OK && fsync(fd) != 0)
		status = errno;
	if (close(fd) != 0 && status == B_OK)
		status = errno;
	if (status == B_OK && rename(temp.String(), path) != 0)
		status = errno;
	if (status != B_OK)
		unlink(temp.String());
	return status;
}


// #pragma mark - group "admin" (7 Dec 2026)


bool
r5_admin_in_admin_group(const char* login)
{
	if (login == NULL || login[0] == '\0')
		return false;

	struct group entry;
	struct group* admin = NULL;
	char buffer[4096];
	if (getgrnam_r("admin", &entry, buffer, sizeof(buffer), &admin) != 0
		|| admin == NULL || admin->gr_mem == NULL) {
		return false;
	}
	for (int32 i = 0; admin->gr_mem[i] != NULL; i++) {
		if (strcmp(admin->gr_mem[i], login) == 0)
			return true;
	}
	return false;
}


// #pragma mark - Login names


bool
r5_admin_valid_login_name(const char* name)
{
	return r5_admin_check_login_name(name) == B_OK;
}


status_t
r5_admin_suggest_login_name(const char* realName, char* name, size_t size)
{
	if (name == NULL || size == 0)
		return B_BAD_VALUE;
	name[0] = '\0';
	if (realName == NULL)
		return B_BAD_VALUE;
	size_t length = 0;
	size_t limit = size - 1 < 24 ? size - 1 : 24;
	for (const char* c = realName; *c != '\0' && length < limit; c++) {
		unsigned char ch = (unsigned char)*c;
		if (isspace(ch)) {
			if (length > 0)
				break;
			continue;
		}
		if (ch >= 0x80)
			continue;
		if (isalpha(ch))
			name[length++] = (char)tolower(ch);
		else if (isdigit(ch) && length > 0)
			name[length++] = (char)ch;
	}
	name[length] = '\0';
	return length > 0 ? B_OK : B_BAD_VALUE;
}


bool
r5_admin_valid_real_name(const char* realName)
{
	if (realName == NULL || strlen(realName) > 80)
		return false;
	return strchr(realName, ':') == NULL && strchr(realName, '\n') == NULL
		&& strchr(realName, '\r') == NULL;
}


status_t
r5_admin_check_login_name(const char* name)
{
	if (name == NULL || name[0] == '\0' || strlen(name) > 31)
		return B_BAD_VALUE;
	// The shared folder is R5_ACCOUNT_HOMES_PATH/Shared, next to the homes
	// (10 Dec 2026): "Shared", "SHARED" and the like are reserved for it
	// before the format is looked at, so the reason shown is the right one.
	if (strcasecmp(name, "shared") == 0)
		return B_NAME_IN_USE;
	if (!islower((unsigned char)name[0]) && name[0] != '_')
		return B_BAD_VALUE;
	for (const char* c = name; *c != '\0'; c++) {
		unsigned char ch = (unsigned char)*c;
		if (!(ch < 0x80 && (islower(ch) || isdigit(ch))) && ch != '_'
			&& ch != '-')
			return B_BAD_VALUE;
	}
	// The union of the lists the installer, sudo_server, Settings and Sign in
	// had before (lead review, 7 Dec 2026): "admin" is the group of the
	// administrators and "user" the administrator of the image. Since 9 Dec
	// 2026 also the image's other groups (installer security audit L5): an
	// account named "wheel", "users" or "party" would share its name with a
	// group, and "wheel" counts as an administrators' group in app_server.
	static const char* const kReserved[] = { "root", "sshd", "ftp",
		"nobody", "guest", "shared", "admin", "user", "users", "wheel",
		"party" };
	for (size_t i = 0; i < sizeof(kReserved) / sizeof(kReserved[0]); i++) {
		if (strcmp(name, kReserved[i]) == 0)
			return B_NAME_IN_USE;
	}
	return B_OK;
}


// #pragma mark - firmware boot entry (7 Dec 2026)


static const bigtime_t kEfiTimeout = 60000000;
	// a write to the firmware's flash can be slow


static status_t
efi_request(BMessage& request, BMessage& reply)
{
	status_t status = r5_admin_send(BMessenger(kSudoServerSignature),
		&request, &reply, kEfiTimeout);
	if (status != B_OK)
		return status;
	return reply.GetInt32("status", B_ERROR);
}


status_t
r5_efi_add_boot_entry(const char* partitionPath, const char* loaderPath,
	uint16* _number)
{
	if (partitionPath == NULL || _number == NULL)
		return B_BAD_VALUE;
	if (loaderPath == NULL)
		loaderPath = "\\EFI\\BOOT\\BOOTX64.EFI";

	BMessage request(kMsgSudoEfiAddBootEntry);
	request.AddString("partition", partitionPath);
	request.AddString("loader", loaderPath);
	BMessage reply;
	status_t status = efi_request(request, reply);
	if (status != B_OK)
		return status;

	int32 number = reply.GetInt32("number", -1);
	if (number < 0 || number > 0xffff)
		return B_ERROR;
	*_number = (uint16)number;
	return B_OK;
}


status_t
r5_efi_set_boot_next(uint16 number)
{
	BMessage request(kMsgSudoEfiSetBootNext);
	request.AddInt32("number", number);
	BMessage reply;
	return efi_request(request, reply);
}


bool
r5_is_live_medium()
{
	// The image writes this file; the installer leaves it out
	// (WorkerThread's fIgnorePaths), so an installed R5 does not have it.
	struct stat st;
	return lstat("/boot/system/settings/r5-live-medium", &st) == 0
		&& S_ISREG(st.st_mode) && st.st_uid == 0
		&& (st.st_mode & (S_IWGRP | S_IWOTH)) == 0;
}


// #pragma mark - seat devices for the shown person (8 Dec 2026)


static int32
assign_optical_drives_in(const char* directory, uid_t uid, gid_t gid,
	int32 depth)
{
	if (depth > 8)
		return 0;

	DIR* dir = opendir(directory);
	if (dir == NULL)
		return 0;

	int32 count = 0;
	while (struct dirent* entry = readdir(dir)) {
		if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
			continue;

		BString path(directory);
		path << '/' << entry->d_name;

		struct stat st;
		if (lstat(path.String(), &st) != 0)
			continue;
		if (S_ISDIR(st.st_mode)) {
			count += assign_optical_drives_in(path.String(), uid, gid,
				depth + 1);
			continue;
		}
		if (!S_ISCHR(st.st_mode) || strcmp(entry->d_name, "raw") != 0)
			continue;

		int fd = open(path.String(), O_RDONLY | O_CLOEXEC);
		if (fd < 0)
			continue;

		device_geometry geometry;
		memset(&geometry, 0, sizeof(geometry));
		status_t status = ioctl(fd, B_GET_GEOMETRY, &geometry,
			sizeof(geometry));
		if (status == B_DEV_MEDIA_CHANGED) {
			status = ioctl(fd, B_GET_GEOMETRY, &geometry,
				sizeof(geometry));
		}
		if (status == B_OK && geometry.device_type == B_CD) {
			if (fchown(fd, uid, gid) == 0 && fchmod(fd, 0600) == 0)
				count++;
		}
		close(fd);
	}
	closedir(dir);
	return count;
}


int32
r5_admin_assign_seat_devices()
{
	if (geteuid() != 0)
		return B_PERMISSION_DENIED;

	uid_t uid = 0;
	gid_t gid = 0;
	BString login;
	if (r5_admin_active_session(login) == B_OK) {
		struct passwd entry;
		struct passwd* pwd = NULL;
		char buffer[2048];
		if (getpwnam_r(login.String(), &entry, buffer, sizeof(buffer), &pwd)
				== 0 && pwd != NULL && pwd->pw_uid != 0) {
			uid = pwd->pw_uid;
			gid = pwd->pw_gid;
		}
	}

	r5_devfs_seat_owner owner = { uid, gid };
	status_t status = _kern_generic_syscall(R5_DEVFS_SYSCALLS,
		R5_DEVFS_SET_SEAT_OWNER, &owner, sizeof(owner));
	if (status != B_OK)
		return status;

	return assign_optical_drives_in("/dev/disk", uid, gid, 0);
}


// #pragma mark - recovery (8 Dec 2026)


bool
r5_is_recovery_system()
{
	struct stat st;
	return lstat("/boot/system/settings/r5-recovery", &st) == 0
		&& S_ISREG(st.st_mode) && st.st_uid == 0
		&& (st.st_mode & (S_IWGRP | S_IWOTH)) == 0;
}


static const off_t kMaxAccountFileSize = 1024 * 1024;


// Reads <volumeRoot>/system/settings/etc/<name> without following a link,
// as long as it is a regular file of at most 1 MiB. The lines go to "lines".
static status_t
read_volume_account_file(const char* volumeRoot, const char* name,
	BStringList& lines)
{
	lines.MakeEmpty();
	if (volumeRoot == NULL || volumeRoot[0] != '/')
		return B_BAD_VALUE;

	BString relative("system/settings/etc/");
	relative << name;
	int fd = r5_admin_open_nofollow(volumeRoot, relative.String(), O_RDONLY);
	if (fd < 0)
		return errno != 0 ? errno : B_ERROR;

	struct stat st;
	if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)
		|| st.st_size > kMaxAccountFileSize) {
		close(fd);
		return B_NOT_ALLOWED;
	}

	BString text;
	char* buffer = text.LockBuffer(st.st_size + 1);
	ssize_t bytesRead = buffer != NULL ? read(fd, buffer, st.st_size) : -1;
	close(fd);
	if (bytesRead < 0) {
		text.UnlockBuffer(0);
		return B_IO_ERROR;
	}
	text.UnlockBuffer(bytesRead);

	text.Split("\n", true, lines);
	return B_OK;
}


// The fields of one line of a passwd, group or shadow file.
static void
split_account_line(const BString& line, BStringList& fields)
{
	fields.MakeEmpty();
	line.Split(":", false, fields);
}


// The members of group "admin" in the group file of that volume.
static status_t
volume_admin_members(const char* volumeRoot, BStringList& members)
{
	members.MakeEmpty();
	BStringList lines;
	status_t status = read_volume_account_file(volumeRoot, "group", lines);
	if (status != B_OK)
		return status;

	BStringList fields;
	for (int32 i = 0; i < lines.CountStrings(); i++) {
		split_account_line(lines.StringAt(i), fields);
		if (fields.CountStrings() < 4 || fields.StringAt(0) != "admin")
			continue;
		fields.StringAt(3).Split(",", true, members);
		return B_OK;
	}
	return B_OK;
}


int32
r5_admin_volume_administrators(const char* volumeRoot, BStringList& logins,
	BStringList& realNames)
{
	logins.MakeEmpty();
	realNames.MakeEmpty();

	BStringList members;
	if (volume_admin_members(volumeRoot, members) != B_OK
		|| members.IsEmpty()) {
		return 0;
	}

	BStringList lines;
	if (read_volume_account_file(volumeRoot, "passwd", lines) != B_OK)
		return 0;

	BStringList fields;
	for (int32 i = 0; i < lines.CountStrings(); i++) {
		split_account_line(lines.StringAt(i), fields);
		if (fields.CountStrings() < 7)
			continue;
		BString login = fields.StringAt(0);
		if (!members.HasString(login) || logins.HasString(login))
			continue;
		BString realName = fields.StringAt(4);
		if (realName.IsEmpty())
			realName = login;
		logins.Add(login);
		realNames.Add(realName);
	}
	return logins.CountStrings();
}


static bool
verify_volume_password_once(const char* volumeRoot, const char* login,
	const char* password)
{
	if (login == NULL || login[0] == '\0' || password == NULL
		|| password[0] == '\0') {
		return false;
	}

	BStringList members;
	if (volume_admin_members(volumeRoot, members) != B_OK
		|| !members.HasString(login)) {
		return false;
	}

	BStringList lines;
	BStringList fields;
	BString required;
	bool found = false;
	if (read_volume_account_file(volumeRoot, "passwd", lines) != B_OK)
		return false;
	for (int32 i = 0; i < lines.CountStrings() && !found; i++) {
		split_account_line(lines.StringAt(i), fields);
		if (fields.CountStrings() < 2 || fields.StringAt(0) != login)
			continue;
		found = true;
		required = fields.StringAt(1);
	}
	if (!found)
		return false;

	if (required == "x") {
		required.Truncate(0);
		if (read_volume_account_file(volumeRoot, "shadow", lines) != B_OK)
			return false;
		for (int32 i = 0; i < lines.CountStrings(); i++) {
			split_account_line(lines.StringAt(i), fields);
			if (fields.CountStrings() >= 2 && fields.StringAt(0) == login) {
				required = fields.StringAt(1);
				break;
			}
		}
	}

	// No password set: refused here, unlike the live medium.
	if (required.Length() == 0)
		return false;

	return password_matches_hash(password, required);
}


bool
r5_admin_verify_volume_password(const char* volumeRoot, const char* login,
	const char* password)
{
	if (verify_volume_password_once(volumeRoot, login, password))
		return true;
	snooze(kWrongPasswordDelay);
	return false;
}


// #pragma mark - extra firmware boot entry (8 Dec 2026)


status_t
r5_efi_add_extra_boot_entry(const char* partitionPath, const char* loaderPath,
	const char* description, uint16* _number)
{
	if (partitionPath == NULL || loaderPath == NULL || description == NULL
		|| _number == NULL) {
		return B_BAD_VALUE;
	}

	BMessage request(kMsgSudoEfiAddExtraBootEntry);
	request.AddString("partition", partitionPath);
	request.AddString("loader", loaderPath);
	request.AddString("description", description);
	BMessage reply;
	status_t status = efi_request(request, reply);
	if (status != B_OK)
		return status;

	int32 number = reply.GetInt32("number", -1);
	if (number < 0 || number > 0xffff)
		return B_ERROR;
	*_number = (uint16)number;
	return B_OK;
}


// #pragma mark - files in a person's home, for uid 0 (9 Dec 2026)


static const mode_t kHomeDirectoryMode = 0755;


// Opens the directory of "relative" under "home" without following a link,
// making missing directories for the owner of "home" when "create" is true.
// "name" gets the last part, "uid" and "gid" the owner of "home". Returns the
// directory's descriptor, or -1 with errno set.
static int
open_home_parent(const char* home, const char* relative, bool create,
	BString& name, uid_t& uid, gid_t& gid)
{
	char homePath[B_PATH_NAME_LENGTH];
	if (home == NULL) {
		status_t status = find_directory(B_USER_DIRECTORY, -1, false,
			homePath, sizeof(homePath));
		if (status != B_OK) {
			errno = status;
			return -1;
		}
		home = homePath;
	}
	if (home[0] != '/' || relative == NULL || relative[0] == '\0'
		|| relative[0] == '/') {
		errno = B_BAD_VALUE;
		return -1;
	}

	int fd = r5_admin_open_nofollow(home, NULL, O_RDONLY | O_DIRECTORY);
	if (fd < 0)
		return -1;
	struct stat st;
	if (fstat(fd, &st) != 0 || !S_ISDIR(st.st_mode)) {
		close(fd);
		errno = B_NOT_A_DIRECTORY;
		return -1;
	}
	uid = st.st_uid;
	gid = st.st_gid;

	const int kAlways = O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC;
	const char* cursor = relative;
	for (;;) {
		const char* end = strchr(cursor, '/');
		size_t length = end != NULL ? (size_t)(end - cursor) : strlen(cursor);
		if (length == 0 || length >= B_FILE_NAME_LENGTH) {
			close(fd);
			errno = length == 0 ? B_BAD_VALUE : B_NAME_TOO_LONG;
			return -1;
		}
		BString part(cursor, length);
		if (part == "." || part == "..") {
			close(fd);
			errno = B_BAD_VALUE;
			return -1;
		}
		if (end == NULL) {
			name = part;
			return fd;
		}
		cursor = end + 1;

		int next = openat(fd, part.String(), O_RDONLY | O_DIRECTORY | kAlways);
		if (next < 0 && errno == ENOENT && create) {
			bool made = mkdirat(fd, part.String(), kHomeDirectoryMode) == 0;
			if (made || errno == EEXIST) {
				next = openat(fd, part.String(),
					O_RDONLY | O_DIRECTORY | kAlways);
			}
			// only a directory made here changes owner
			if (made && next >= 0) {
				status_t status = r5_admin_set_owner(next, uid, gid,
					kHomeDirectoryMode);
				if (status != B_OK) {
					close(next);
					next = -1;
					errno = status;
				}
			}
		}
		int error = errno;
		close(fd);
		if (next < 0) {
			errno = error;
			return -1;
		}
		fd = next;
	}
}


status_t
r5_admin_replace_home_file(const char* home, const char* relative,
	const void* data, size_t size, mode_t mode, const char* mimeType)
{
	if (data == NULL && size != 0)
		return B_BAD_VALUE;

	BString name;
	uid_t uid;
	gid_t gid;
	int directory = open_home_parent(home, relative, true, name, uid, gid);
	if (directory < 0)
		return errno != 0 ? errno : B_ERROR;

	BString temp(name);
	temp.Append(".tmp");
	if (temp.Length() >= B_FILE_NAME_LENGTH) {
		close(directory);
		return B_NAME_TOO_LONG;
	}

	// A leftover (or a link someone put there) goes first; O_EXCL then makes
	// sure the file written is a new one.
	unlinkat(directory, temp.String(), 0);
	int fd = openat(directory, temp.String(),
		O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, mode & 0777);
	if (fd < 0) {
		status_t error = errno;
		close(directory);
		return error;
	}

	status_t status = B_OK;
	size_t written = 0;
	while (written < size) {
		ssize_t bytes = write(fd, static_cast<const uint8*>(data) + written,
			size - written);
		if (bytes < 0 && errno == EINTR)
			continue;
		if (bytes <= 0) {
			status = bytes < 0 ? errno : B_IO_ERROR;
			break;
		}
		written += bytes;
	}
	if (status == B_OK)
		status = r5_admin_set_owner(fd, uid, gid, mode & 0777);
	if (status == B_OK)
		set_file_type(fd, mimeType);
	if (status == B_OK && fsync(fd) != 0)
		status = errno;
	if (close(fd) != 0 && status == B_OK)
		status = errno;
	if (status == B_OK
		&& renameat(directory, temp.String(), directory, name.String()) != 0) {
		status = errno;
	}
	if (status != B_OK)
		unlinkat(directory, temp.String(), 0);
	close(directory);
	return status;
}


status_t
r5_admin_read_home_file(const char* home, const char* relative,
	BMallocIO& data, size_t maxSize)
{
	data.SetSize(0);
	data.Seek(0, SEEK_SET);

	BString name;
	uid_t uid;
	gid_t gid;
	int directory = open_home_parent(home, relative, false, name, uid, gid);
	if (directory < 0)
		return errno != 0 ? errno : B_ERROR;

	int fd = openat(directory, name.String(),
		O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
	status_t error = errno;
	close(directory);
	if (fd < 0)
		return error == ELOOP ? B_NOT_ALLOWED : error;

	struct stat st;
	status_t status = B_OK;
	if (fstat(fd, &st) != 0)
		status = errno;
	else if (!S_ISREG(st.st_mode) || st.st_nlink != 1
		|| (st.st_uid != uid && st.st_uid != 0)) {
		status = B_NOT_ALLOWED;
	} else if (st.st_size < 0 || (uint64)st.st_size > maxSize)
		status = B_BAD_DATA;

	// read to the end, but never past "maxSize" (the file may grow)
	size_t total = 0;
	while (status == B_OK) {
		char buffer[4096];
		ssize_t bytes = read(fd, buffer, sizeof(buffer));
		if (bytes < 0 && errno == EINTR)
			continue;
		if (bytes <= 0) {
			if (bytes < 0)
				status = errno;
			break;
		}
		total += bytes;
		if (total > maxSize)
			status = B_BAD_DATA;
		else {
			ssize_t stored = data.Write(buffer, bytes);
			if (stored != bytes)
				status = stored < 0 ? stored : B_NO_MEMORY;
		}
	}
	close(fd);
	if (status != B_OK)
		data.SetSize(0);
	data.Seek(0, SEEK_SET);
	return status;
}


// #pragma mark - give up uid 0 (9 Dec 2026)


status_t
r5_admin_become(uid_t uid)
{
	if (uid == 0)
		return B_BAD_VALUE;
	if (geteuid() != 0)
		return geteuid() == uid && getuid() == uid ? B_OK : B_NOT_ALLOWED;

	struct passwd entry;
	struct passwd* account = NULL;
	char buffer[4096];
	if (getpwuid_r(uid, &entry, buffer, sizeof(buffer), &account) != 0
		|| account == NULL) {
		return B_NAME_NOT_FOUND;
	}
	gid_t gid = account->pw_gid;
	gid_t groups[NGROUPS_MAX];
	int count = NGROUPS_MAX;
	if (getgrouplist(account->pw_name, gid, groups, &count) < 0) {
		groups[0] = gid;
		count = 1;
	}
	if (setgroups(count, groups) != 0 || setgid(gid) != 0
		|| setuid(uid) != 0) {
		return B_NOT_ALLOWED;
	}
	// no way back
	if (geteuid() != uid || getuid() != uid || getegid() != gid
		|| setuid(0) == 0) {
		return B_NOT_ALLOWED;
	}
	return B_OK;
}


// #pragma mark - alerts of a uid 0 service (9 Dec 2026)


// BAlert's buttons send this (Alert.cpp, kAlertButtonMsg).
static const uint32 kAlertButtonMessage = 'ALTB';


static filter_result
r5_admin_alert_filter(BMessage* message, BHandler** target,
	BMessageFilter* filter)
{
	if (message->what == kAlertButtonMessage && !r5_admin_is_local(message))
		return B_SKIP_MESSAGE;
	// Review A (9 Dec 2026): BAlert's own filter presses the button whose
	// shortcut is the int8 "byte" of a B_KEY_DOWN, and a button without a
	// shortcut has 0, so another program pressed one with {"byte": 0}. An
	// alert takes no typing: every key must be one input_server sent, with
	// the same "byte", "bytes" and "key" (r5_admin_event_is_real()).
	if (message->what == B_KEY_DOWN && !r5_admin_event_is_real(message))
		return B_SKIP_MESSAGE;
	return B_DISPATCH_MESSAGE;
}


status_t
r5_admin_guard_alert(BAlert* alert)
{
	if (alert == NULL)
		return B_BAD_VALUE;

	// All marked copies first: a button left with its old message could
	// not be pressed at all once the filter is there. Every button, also
	// a fourth one (the registrar's shut down window has four).
	int32 count = alert->CountButtons();
	std::vector<BMessage*> messages(count, (BMessage*)NULL);
	status_t status = B_OK;
	for (int32 i = 0; i < count && status == B_OK; i++) {
		BButton* button = alert->ButtonAt(i);
		if (button == NULL || button->Message() == NULL)
			continue;
		messages[i] = new(std::nothrow) BMessage(*button->Message());
		if (messages[i] == NULL)
			status = B_NO_MEMORY;
		else
			status = r5_admin_mark_local(messages[i]);
	}

	BMessageFilter* input = NULL;
	BMessageFilter* buttons = NULL;
	if (status == B_OK) {
		input = r5_admin_new_input_filter();
		buttons = new(std::nothrow) BMessageFilter(B_ANY_DELIVERY,
			B_ANY_SOURCE, r5_admin_alert_filter);
		if (input == NULL || buttons == NULL)
			status = B_NO_MEMORY;
	}

	if (status != B_OK) {
		for (int32 i = 0; i < count; i++)
			delete messages[i];
		delete input;
		delete buttons;
		return status;
	}

	for (int32 i = 0; i < count; i++) {
		if (messages[i] != NULL)
			alert->ButtonAt(i)->SetMessage(messages[i]);
	}
	alert->AddCommonFilter(input);
	alert->AddCommonFilter(buttons);
	// Before BAlert's own filter, which was added first and would press a
	// button before these filters saw the key (review A).
	BList* filters = alert->CommonFilterList();
	if (filters != NULL) {
		filters->RemoveItem(buttons);
		filters->AddItem(buttons, 0);
		filters->RemoveItem(input);
		filters->AddItem(input, 0);
	}
	return B_OK;
}

// #pragma mark - port proxy (9 Dec 2026)


static const char* kProxyUidField = "_r5_sender_uid";
static const char* kProxyGidField = "_r5_sender_gid";
static const char* kProxyTeamField = "_r5_sender_team";
static const char* kProxySecretField = "_r5_proxy_secret";
static const size_t kProxySecretSize = 32;
static const int32 kProxyMaxRoutes = 8;
// One thread forwards for every sender: a target whose port stays full, or
// a sender whose reply port does, must not stop it. Writing only waits
// when the port's queue is full; the message is then dropped and a waiting
// sender gets an error.
static const bigtime_t kProxySendTimeout = 2000000;
static const bigtime_t kProxyReplyTimeout = 100000;


struct r5_admin_proxy {
	port_id		publicPort;
	port_id		innerPort;
	team_id		team;
	thread_id	thread;
	uint8		secret[kProxySecretSize];
	pthread_mutex_t lock;
	int32		routeCount;
	int32		routeTokens[kProxyMaxRoutes];
	port_id		routePorts[kProxyMaxRoutes];
};


static bool
proxy_read_secret(uint8* secret)
{
	int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return false;
	size_t done = 0;
	while (done < kProxySecretSize) {
		ssize_t bytes = read(fd, secret + done, kProxySecretSize - done);
		if (bytes <= 0)
			break;
		done += bytes;
	}
	close(fd);
	return done == kProxySecretSize;
}


static port_id
proxy_route(r5_admin_proxy* proxy, int32 token)
{
	port_id port = proxy->innerPort;
	pthread_mutex_lock(&proxy->lock);
	for (int32 i = 0; i < proxy->routeCount; i++) {
		if (proxy->routeTokens[i] == token) {
			port = proxy->routePorts[i];
			break;
		}
	}
	pthread_mutex_unlock(&proxy->lock);
	return port;
}


static void
proxy_forward(r5_admin_proxy* proxy, BMessage& message,
	const port_message_info& info)
{
	// A stamp the sender wrote itself is removed first.
	message.RemoveName(kProxyUidField);
	message.RemoveName(kProxyGidField);
	message.RemoveName(kProxyTeamField);
	message.RemoveName(kProxySecretField);
	status_t status = message.AddInt32(kProxyUidField, (int32)info.sender);
	if (status == B_OK)
		status = message.AddInt32(kProxyGidField, (int32)info.sender_group);
	if (status == B_OK)
		status = message.AddInt32(kProxyTeamField, (int32)info.sender_team);
	if (status == B_OK) {
		status = message.AddData(kProxySecretField, B_RAW_TYPE, proxy->secret,
			kProxySecretSize);
	}

	if (status == B_OK) {
		// BMessage::Private::SendMessage() keeps the target token and the
		// reply address, and passes a large message by area.
		BMessage::Private messagePrivate(message);
		int32 token = messagePrivate.GetTarget();
		BMessenger replyTo;
		status = messagePrivate.SendMessage(proxy_route(proxy, token),
			proxy->team, token, kProxySendTimeout,
			message.IsSourceWaiting(), replyTo);
	}
	if (status != B_OK && message.IsSourceWaiting()) {
		BMessage reply(B_NO_REPLY);
		message.SendReply(&reply, (BHandler*)NULL, kProxyReplyTimeout);
	}
}


/*!	A KMessage (libroot's get_launch_data(), which getpwnam() and syslog()
	use) is forwarded as a KMessage, with the same stamps, its target token
	and its own reply port. Made a BMessage, it kept
	MESSAGE_FLAG_REPLY_AS_KMESSAGE, and BMessage::_SendMessage() then sent it
	on with KMessage::SendTo(port, token): without the reply port. The
	launch_daemon could not answer, and the sender waited for ever; at boot
	autologin never started the first session (w41).
*/
static void
proxy_forward_kmessage(r5_admin_proxy* proxy, const char* buffer,
	ssize_t size, const port_message_info& info)
{
	// The clone is an aligned buffer of its own, which can grow.
	KMessage message;
	if (message.SetTo(const_cast<char*>(buffer), size, 0,
			KMessage::KMESSAGE_INIT_FROM_BUFFER
				| KMessage::KMESSAGE_CLONE_BUFFER) != B_OK) {
		return;
	}

	// A KMessage field cannot be removed: one that already carries a stamp
	// was written by the sender itself, and is refused.
	status_t status = B_OK;
	KMessageField field;
	if (message.FindField(kProxyUidField, &field) == B_OK
		|| message.FindField(kProxyGidField, &field) == B_OK
		|| message.FindField(kProxyTeamField, &field) == B_OK
		|| message.FindField(kProxySecretField, &field) == B_OK) {
		status = B_NOT_ALLOWED;
	}

	if (status == B_OK)
		status = message.AddInt32(kProxyUidField, (int32)info.sender);
	if (status == B_OK)
		status = message.AddInt32(kProxyGidField, (int32)info.sender_group);
	if (status == B_OK)
		status = message.AddInt32(kProxyTeamField, (int32)info.sender_team);
	if (status == B_OK) {
		status = message.AddData(kProxySecretField, B_RAW_TYPE, proxy->secret,
			kProxySecretSize);
	}
	if (status == B_OK) {
		int32 token = message.TargetToken();
		status = message.SendTo(proxy_route(proxy, token), token,
			message.ReplyPort(), message.ReplyToken(), kProxySendTimeout,
			info.sender_team);
	}
	if (status != B_OK && message.ReplyPort() >= 0) {
		// The sender waits for an answer; libroot takes its what as the
		// result.
		KMessage reply(status);
		reply.SendTo(message.ReplyPort(), message.ReplyToken(), -1, -1,
			kProxyReplyTimeout);
	}
}


static status_t
proxy_thread(void* data)
{
	r5_admin_proxy* proxy = (r5_admin_proxy*)data;
	while (true) {
		port_message_info info;
		status_t status = get_port_message_info_etc(proxy->publicPort, &info,
			0, 0);
		if (status == B_INTERRUPTED)
			continue;
		if (status != B_OK)
			break;

		int32 code = 0;
		char* buffer = info.size > 0 ? (char*)malloc(info.size) : NULL;
		ssize_t bytesRead;
		if (buffer != NULL) {
			// The sender comes from the message that is read, in the same
			// step (docs/KERNEL.md, "Ports"). B_BUFFER_OVERFLOW: a larger
			// message is first now; look again.
			bytesRead = _kern_r5_read_port_with_info_etc(proxy->publicPort,
				&code, buffer, info.size, &info, sizeof(info),
				B_RELATIVE_TIMEOUT, 0);
			if (bytesRead == B_BUFFER_OVERFLOW) {
				free(buffer);
				continue;
			}
		} else {
			// An empty message, or no memory: read it, or it would stay
			// first in the port.
			char dummy;
			bytesRead = read_port_etc(proxy->publicPort, &code, &dummy,
				sizeof(dummy), B_RELATIVE_TIMEOUT, 0);
		}
		if (bytesRead == B_BAD_PORT_ID) {
			free(buffer);
			break;
		}
		if (buffer == NULL || bytesRead != (ssize_t)info.size) {
			free(buffer);
			continue;
		}

		if (code == 'KMSG') {
			proxy_forward_kmessage(proxy, buffer, bytesRead, info);
			free(buffer);
			continue;
		}

		BMessage message;
		status = message.Unflatten(buffer, bytesRead);
		free(buffer);
		if (status == B_OK)
			proxy_forward(proxy, message, info);
	}
	return B_OK;
}


status_t
r5_admin_proxy_start(port_id publicPort, port_id innerPort,
	r5_admin_proxy** _proxy)
{
	if (publicPort < 0 || innerPort < 0 || publicPort == innerPort
		|| _proxy == NULL) {
		return B_BAD_VALUE;
	}

	port_info portInfo;
	status_t status = get_port_info(innerPort, &portInfo);
	if (status != B_OK)
		return status;

	r5_admin_proxy* proxy = new(std::nothrow) r5_admin_proxy;
	if (proxy == NULL)
		return B_NO_MEMORY;
	proxy->publicPort = publicPort;
	proxy->innerPort = innerPort;
	proxy->team = portInfo.team;
	proxy->routeCount = 0;

	bool seeded = proxy_read_secret(proxy->secret);
	for (int32 attempt = 0; !seeded && attempt < 50; attempt++) {
		snooze(100000);
		seeded = proxy_read_secret(proxy->secret);
	}
	uint8 bits = 0;
	for (size_t i = 0; seeded && i < kProxySecretSize; i++)
		bits |= proxy->secret[i];
	if (!seeded || bits == 0) {
		delete proxy;
		return B_NOT_INITIALIZED;
	}

	if (pthread_mutex_init(&proxy->lock, NULL) != 0) {
		BSecurityKit::BSecureBuffer::WipeMemory(proxy->secret, kProxySecretSize);
		delete proxy;
		return B_NO_MEMORY;
	}

	proxy->thread = spawn_thread(proxy_thread, "r5 port proxy",
		B_NORMAL_PRIORITY + 1, proxy);
	if (proxy->thread < 0) {
		status = proxy->thread;
		pthread_mutex_destroy(&proxy->lock);
		BSecurityKit::BSecureBuffer::WipeMemory(proxy->secret, kProxySecretSize);
		delete proxy;
		return status;
	}
	resume_thread(proxy->thread);
	*_proxy = proxy;
	return B_OK;
}


status_t
r5_admin_proxy_add_route(r5_admin_proxy* proxy, int32 handlerToken,
	port_id port)
{
	if (proxy == NULL || port < 0)
		return B_BAD_VALUE;

	status_t status = B_OK;
	pthread_mutex_lock(&proxy->lock);
	if (proxy->routeCount >= kProxyMaxRoutes)
		status = B_NO_MEMORY;
	else {
		proxy->routeTokens[proxy->routeCount] = handlerToken;
		proxy->routePorts[proxy->routeCount] = port;
		proxy->routeCount++;
	}
	pthread_mutex_unlock(&proxy->lock);
	return status;
}


bool
r5_admin_proxy_sender(const r5_admin_proxy* proxy, const BMessage* message,
	r5_admin_sender* sender)
{
	if (proxy == NULL || message == NULL || sender == NULL)
		return false;

	const void* data = NULL;
	ssize_t size = 0;
	if (message->FindData(kProxySecretField, B_RAW_TYPE, &data, &size) != B_OK
		|| data == NULL || size != (ssize_t)kProxySecretSize) {
		return false;
	}
	// The same time for every wrong secret.
	uint8 difference = 0;
	for (size_t i = 0; i < kProxySecretSize; i++)
		difference |= ((const uint8*)data)[i] ^ proxy->secret[i];
	if (difference != 0)
		return false;

	int32 uid = -1;
	int32 gid = -1;
	int32 team = -1;
	if (message->FindInt32(kProxyUidField, &uid) != B_OK || uid < 0
		|| message->FindInt32(kProxyGidField, &gid) != B_OK || gid < 0
		|| message->FindInt32(kProxyTeamField, &team) != B_OK || team < 0) {
		return false;
	}
	sender->uid = (uid_t)uid;
	sender->gid = (gid_t)gid;
	sender->team = (team_id)team;
	return true;
}


void
r5_admin_proxy_stop(r5_admin_proxy* proxy)
{
	if (proxy == NULL)
		return;
	delete_port(proxy->publicPort);
	status_t result;
	wait_for_thread(proxy->thread, &result);
	pthread_mutex_destroy(&proxy->lock);
	BSecurityKit::BSecureBuffer::WipeMemory(proxy->secret, kProxySecretSize);
	delete proxy;
}


// #pragma mark - trusted add-ons (9 Dec 2026)


bool
r5_add_on_path_is_trusted(const char* path)
{
	return r5_check_trusted_code(path, -1, false) == B_OK;
}


// #pragma mark - real keys and clicks (9 Dec 2026)


static pthread_mutex_t sInputServerAdminLock = PTHREAD_MUTEX_INITIALIZER;
static port_id sInputServerAdminPort = -1;
static team_id sInputServerTeam = -1;


bool
r5_admin_event_is_real(const BMessage* message)
{
	if (message == NULL || (message->what != B_KEY_DOWN
			&& message->what != B_UNMAPPED_KEY_DOWN
			&& message->what != B_MOUSE_DOWN)
		|| !message->HasData(kRealEventField, B_RAW_TYPE)) {
		return false;
	}

	// Only the fields input_server compares, so the request stays small
	// whatever else a sent message holds.
	BMessage request(IS_R5_CHECK_INPUT_EVENT);
	BMessage event;
	r5_real_event_copy_fields(*message, event);
	if (request.AddMessage("event", &event) != B_OK)
		return false;

	// The admin port is looked up once (input_server's looper answers
	// that), and again when input_server was restarted.
	static const bigtime_t kTimeout = 2000000;
	pthread_mutex_lock(&sInputServerAdminLock);
	status_t status = B_ERROR;
	BMessage reply;
	for (int32 attempt = 0; attempt < 2; attempt++) {
		if (sInputServerAdminPort < 0) {
			BMessenger inputServer("application/x-vnd.Be-input_server");
			port_id port;
			status = r5_admin_wire_find_port(inputServer, kTimeout, &port);
			if (status != B_OK)
				break;
			sInputServerAdminPort = port;
			sInputServerTeam = inputServer.Team();
		}
		status = r5_admin_wire_call(sInputServerAdminPort, sInputServerTeam,
			&request, &reply, kTimeout, wipe_message);
		if (status != B_BAD_PORT_ID)
			break;
		sInputServerAdminPort = -1;
		sInputServerTeam = -1;
	}
	pthread_mutex_unlock(&sInputServerAdminLock);

	return status == B_OK && reply.GetInt32("status", B_ERROR) == B_OK;
}


// Added 10 Dec 2026 (issue #5196).
status_t
r5_admin_write_machine_file(const char* target, const void* data, size_t size,
	BString& error)
{
	error.Truncate(0);
	if (target == NULL || target[0] == '\0' || (data == NULL && size > 0))
		return B_BAD_VALUE;

	BMessenger login(kLoginSignature);
	if (!login.IsValid())
		return B_NAME_NOT_FOUND;

	BMessage request(kMsgAdminWriteMachineFile);
	request.AddString("target", target);
	request.AddData("data", B_RAW_TYPE, data, size);
	BMessage reply;
	status_t status = r5_admin_send(login, &request, &reply);
	if (status != B_OK)
		return status;
	status = reply.GetInt32("error", B_ERROR);
	if (status != B_OK) {
		const char* text = NULL;
		if (reply.FindString("text", &text) == B_OK && text != NULL)
			error = text;
	}
	return status;
}


// #pragma mark - account homes (10 Dec 2026)


bool
r5_admin_is_account_home(const char* home)
{
	if (home == NULL)
		return false;
	if (strcmp(home, "/boot/home") == 0)
		return true;

	static const char kPrefix[] = R5_ACCOUNT_HOMES_PATH "/";
	if (strncmp(home, kPrefix, sizeof(kPrefix) - 1) != 0)
		return false;
	const char* name = home + sizeof(kPrefix) - 1;
	// One path part, not hidden: a folder that Login sets aside while it
	// moves a home is ".<name>.r5-moving", and "." and ".." are no names.
	if (name[0] == '\0' || name[0] == '.' || strchr(name, '/') != NULL)
		return false;
	// The shared folder is no one's home. BFS names are case-sensitive,
	// and "Shared" in any capitalisation is refused, so that a folder
	// "shared" next to it is never taken for an account either.
	return strcasecmp(name, "Shared") != 0;
}


// #pragma mark - sessions of the last start (16 Dec 2026)


status_t
r5_admin_forget_sessions()
{
	if (geteuid() != 0)
		return B_PERMISSION_DENIED;
	status_t status = B_OK;
	const char* const paths[] = { kActiveSessionPath, kSessionsListPath };
	for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
		if (unlink(paths[i]) != 0 && errno != ENOENT)
			status = errno;
	}
	return status;
}


// #pragma mark - an account without a password (1 Jan 2027)


bool
r5_admin_has_no_password(const char* userName)
{
	BString required;
	return stored_password(userName, required) && required.IsEmpty();
}
