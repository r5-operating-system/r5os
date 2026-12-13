/*
 * Copyright 2001-2015, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Ingo Weinhold, ingo_weinhold@gmx.de
 */

#include "Registrar.h"

#include <stdio.h>
#include <string.h>

#include <exception>

#include <Application.h>
#include <Clipboard.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <LaunchRoster.h>
#include <MessagePrivate.h>
#include <R5Admin.h>
#include <StringList.h>
#include <fcntl.h>
#include <pwd.h>
#include <stdlib.h>
#include <syslog.h>
#include <unistd.h>
#include <util/KMessage.h>
// SPDX-SnippetEnd
#include <Message.h>
#include <MessengerPrivate.h>
#include <OS.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <syscalls.h>
// SPDX-SnippetEnd
#include <RegistrarDefs.h>
#include <RosterPrivate.h>
#include <system_info.h>

#include "AuthenticationManager.h"
#include "ClipboardHandler.h"
#include "Debug.h"
#include "EventQueue.h"
#include "MessageDeliverer.h"
#include "MessageEvent.h"
#include "MessageRunnerManager.h"
#include "MessagingService.h"
#include "MIMEManager.h"
#include "PackageWatchingManager.h"
#include "ShutdownProcess.h"
#include "TRoster.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT


/*!	Passes a team the kernel closed for lack of memory on to the
	notification server, which tells the person in their language
	(docs/KERNEL.md, "Out of memory"). Runs on its own thread: finding the
	notification server asks the roster and the launch_daemon, and the
	registrar looper must not wait for that.
*/
static status_t
r5_forward_out_of_memory(void* data)
{
	BMessage* message = (BMessage*)data;
	BMessenger notificationServer(
		"application/x-vnd.Haiku-notification_server");
	status_t status = notificationServer.IsValid()
		? notificationServer.SendMessage(message, (BHandler*)NULL, 5000000)
		: B_NAME_NOT_FOUND;
	debug_printf("R5 out of memory notice: team %" B_PRId32
		" passed to the notification server: %s\n",
		message->GetInt32("team", -1), strerror(status));
	delete message;
	return B_OK;
}
// SPDX-SnippetEnd


/*!
	\class Registrar
	\brief The application class of the registrar.

	Glues the registrar services together and dispatches the roster messages.
*/

using std::nothrow;
using namespace BPrivate;

//! Name of the event queue.
static const char *kEventQueueName = "timer_thread";


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static port_id
create_inner_registrar_port()
{
	return create_port(B_LOOPER_PORT_DEFAULT_CAPACITY, "registrar_inner");
}
// SPDX-SnippetEnd


/*!	\brief Creates the registrar application class.
	\param error Passed to the BServer constructor for returning an
		   error code.
*/
Registrar::Registrar(status_t* _error)
	:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	BServer(B_REGISTRAR_SIGNATURE, "registrar_inner",
		create_inner_registrar_port(), false, _error),
// SPDX-SnippetEnd
	fRoster(NULL),
	fClipboardHandler(NULL),
	fMIMEManager(NULL),
	fEventQueue(NULL),
	fMessageRunnerManager(NULL),
	fShutdownProcess(NULL),
	fAuthenticationManager(NULL),
	fPackageWatchingManager(NULL),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fPublicPort(-1),
	fPortThread(-1),
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fMIMEPort(-1),
	fMIMEToken(B_NULL_TOKEN)
// SPDX-SnippetEnd
{
	FUNCTION_START();

	set_thread_priority(find_thread(NULL), B_NORMAL_PRIORITY + 1);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	{
		bool seeded = false;
		int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
		if (fd >= 0) {
			ssize_t got = read(fd, fProxySecret, sizeof(fProxySecret));
			close(fd);
			seeded = (got == (ssize_t)sizeof(fProxySecret));
		}
		for (int32 attempt = 0; !seeded && attempt < 50; attempt++) {
			// Accounts and privilege audit P22 (9 Dec 2026, R5 Operating
			// System Contributors): the fallback was the time and the
			// thread id, which can be guessed. /dev/urandom is asked
			// again for five seconds; without it the secret stays all
			// zero, which the check refuses (fail closed).
			snooze(100000);
			int retry = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
			if (retry >= 0) {
				seeded = read(retry, fProxySecret, sizeof(fProxySecret))
					== (ssize_t)sizeof(fProxySecret);
				close(retry);
			}
		}
		// TEMPORARY (#4984, lead run Y): remove before merge. debug_printf goes
		// to the serial port; the registrar's syslog() needs the launch_daemon.
		debug_printf("r5-ext-debug: registrar secret seeded=%d\n",
			(int)seeded);
		if (!seeded) {
			memset(fProxySecret, 0, sizeof(fProxySecret));
			syslog(LOG_CRIT, "registrar: no random numbers, verified senders refused");
		}
	}
	fPublicPort = BLaunchRoster().GetPort(B_REGISTRAR_SIGNATURE, NULL);
	if (fPublicPort < 0) {
		fPublicPort = create_port(B_LOOPER_PORT_DEFAULT_CAPACITY,
			B_REGISTRAR_PORT_NAME);
	}
	if (fPublicPort >= 0) {
		fPortThread = spawn_thread(&_PortProxyThread, "registrar port proxy",
			B_NORMAL_PRIORITY + 1, this);
		if (fPortThread >= 0)
			resume_thread(fPortThread);
	}
// SPDX-SnippetEnd
}


/*!	\brief Frees all resources associated with the registrar.

	All registrar services, that haven't been shut down earlier, are
	terminated.
*/
Registrar::~Registrar()
{
	FUNCTION_START();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (fPublicPort >= 0) {
		delete_port(fPublicPort);
		fPublicPort = -1;
	}
	if (fPortThread >= 0) {
		status_t threadStatus;
		wait_for_thread(fPortThread, &threadStatus);
		fPortThread = -1;
	}
// SPDX-SnippetEnd
	Lock();
	fEventQueue->Die();
	delete fAuthenticationManager;
	delete fPackageWatchingManager;
	delete fMessageRunnerManager;
	delete fEventQueue;
	fMIMEManager->Lock();
	fMIMEManager->Quit();
	RemoveHandler(fClipboardHandler);
	delete fClipboardHandler;
	delete fRoster;
	// Invalidate the global be_roster, so that the BApplication destructor
	// won't dead-lock when sending a message to itself.
	BRoster::Private().SetTo(BMessenger(), BMessenger());
	FUNCTION_END();
}


/*!	\brief Overrides the super class version to dispatch roster specific
		   messages.
	\param message The message to be handled
*/
void
Registrar::MessageReceived(BMessage *message)
{
	try {
		_MessageReceived(message);
	} catch (std::exception& exception) {
		char buffer[1024];
		snprintf(buffer, sizeof(buffer),
			"Registrar::MessageReceived() caught exception: %s",
			exception.what());
		debugger(buffer);
	} catch (...) {
		debugger("Registrar::MessageReceived() caught unknown exception");
	}
}


/*!	\brief Overrides the super class version to initialize the registrar
		   services.
*/
void
Registrar::ReadyToRun()
{
	FUNCTION_START();

	// create message deliverer
	status_t error = MessageDeliverer::CreateDefault();
	if (error != B_OK) {
		FATAL("Registrar::ReadyToRun(): Failed to create the message "
			"deliverer: %s\n", strerror(error));
	}

	// create event queue
	fEventQueue = new EventQueue(kEventQueueName);

	// create authentication manager
	fAuthenticationManager = new AuthenticationManager;
	fAuthenticationManager->Init();

	// create roster
	fRoster = new TRoster;
	fRoster->Init();

	// create clipboard handler
	fClipboardHandler = new ClipboardHandler;
	AddHandler(fClipboardHandler);

	// create MIME manager
	fMIMEManager = new MIMEManager;
	fMIMEManager->Run();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	{
		// The MIME manager as a handler, with its own token. Through
		// BMessenger(NULL, looper) the token is B_PREFERRED_TOKEN, the same
		// as the registrar's own messenger: once the port is the public
		// port, the proxy cannot tell them apart and every MIME request
		// went to the registrar's main looper (#4984, 13 Dec 2026).
		BMessenger mimeMessenger(static_cast<BHandler*>(fMIMEManager),
			fMIMEManager);
		BMessenger::Private mp(mimeMessenger);
		atomic_set(&fMIMEToken, mp.Token());
		atomic_set(&fMIMEPort, mp.Port());
		// TEMPORARY (#4984, lead run Y): remove before merge.
		debug_printf("r5-ext-debug: registrar mime port=%" B_PRId32
			" token=%" B_PRId32 " public port=%" B_PRId32 "\n", mp.Port(),
			mp.Token(), fPublicPort);
	}
// SPDX-SnippetEnd

	// create message runner manager
	fMessageRunnerManager = new MessageRunnerManager(fEventQueue);

	// init the global be_roster
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Route registrar's own internal be_roster calls through fPublicPort so
	// they receive a verified uid 0 stamp from the proxy thread.
	BMessenger rosterMessenger(be_app_messenger);
	if (fPublicPort >= 0) {
		BMessenger::Private mp(rosterMessenger);
		mp.SetTo(be_app->Team(), fPublicPort, mp.Token());
	}
	BRoster::Private().SetTo(rosterMessenger, BMessenger(NULL, fMIMEManager));
// SPDX-SnippetEnd

	// create the messaging service
	error = MessagingService::CreateDefault();
	if (error != B_OK) {
		ERROR("Registrar::ReadyToRun(): Failed to init messaging service "
			"(that's by design when running under R5): %s\n", strerror(error));
	}

	// create the package watching manager
	fPackageWatchingManager = new PackageWatchingManager;

	// Sanity check roster after team deletion
	BMessenger target(this);
	BMessenger::Private messengerPrivate(target);

	port_id port = messengerPrivate.Port();
	int32 token = messengerPrivate.Token();
	__start_watching_system(-1, B_WATCH_SYSTEM_TEAM_DELETION, port, token);
	fRoster->CheckSanity();
		// Clean up any teams that exited before we started watching

	FUNCTION_END();
}


/*!	\brief Overrides the super class version to avoid termination of the
		   registrar until the system shutdown.
*/
bool
Registrar::QuitRequested()
{
	FUNCTION_START();
	// The final registrar must not quit. At least not that easily. ;-)
	return BApplication::QuitRequested();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
/*static*/ bool
Registrar::VerifiedSenderUID(const BMessage* message, uid_t* _uid)
{
	Registrar* app = Registrar::App();
	if (app == NULL || message == NULL || _uid == NULL)
		return false;

	const void* secret = NULL;
	ssize_t secretSize = 0;
	if (message->FindData("_r5_proxy_secret", B_RAW_TYPE, &secret, &secretSize)
			!= B_OK
		|| secret == NULL
		|| secretSize != (ssize_t)sizeof(app->fProxySecret)) {
		return false;
	}
	const uint8* got = (const uint8*)secret;
	uint8 diff = 0;
	// Audit P22: a secret that was never seeded is all zero and proves nothing.
	uint8 seededBits = 0;
	for (size_t i = 0; i < sizeof(app->fProxySecret); i++)
		seededBits |= app->fProxySecret[i];
	if (seededBits == 0)
		return false;
	for (size_t i = 0; i < sizeof(app->fProxySecret); i++)
		diff |= got[i] ^ app->fProxySecret[i];
	if (diff != 0)
		return false;

	int32 uid = -1;
	if (message->FindInt32("_r5_sender_uid", &uid) != B_OK || uid < 0)
		return false;
	*_uid = (uid_t)uid;
	return true;
}


//! The uid and the team the kernel named for a message that came through
//! the public port (stamped by _PortProxyLoop()).
/*static*/ bool
Registrar::VerifiedSender(const BMessage* message, uid_t* _uid,
	team_id* _team)
{
	if (_team == NULL || !VerifiedSenderUID(message, _uid))
		return false;
	int32 team = -1;
	if (message->FindInt32("_r5_sender_team", &team) != B_OK || team < 0)
		return false;
	*_team = (team_id)team;
	return true;
}


/*!	Accounts and privilege audit P6 (9 Dec 2026). A message runner's
	messages are sent by the registrar, uid 0. A person's program may aim
	a runner only at a team of the same person, and may unregister, change
	or read only the runners its own team made (tokens are small numbers,
	easy to guess). uid 0 may do all of it. The owner of the target is the
	team that owns its port: the team in a BMessenger is the sender's word.
*/
static bool
runner_target_allowed(const BMessenger& target, uid_t senderUid)
{
	if (senderUid == 0)
		return true;
	// BMessenger::Private takes a non-const reference; work on a copy.
	BMessenger copy(target);
	port_info portInfo;
	team_info teamInfo;
	return get_port_info(BMessenger::Private(copy).Port(), &portInfo)
			== B_OK
		&& get_team_info(portInfo.team, &teamInfo) == B_OK
		&& teamInfo.uid == senderUid;
}


//! Audit P6, the same mistake elsewhere: the registrar's internal messages
//! (a team that ended, the end of a shut down, a package change, a debugger
//! alert) come from the kernel, the registrar itself or a uid 0 service. One
//! that came through the public port from a person's program is refused.
static bool
from_person(const BMessage* message)
{
	uid_t uid = 0;
	return Registrar::VerifiedSenderUID(message, &uid) && uid != 0;
}


/*!	Review A, finding 2 (9 Dec 2026): from_person() let a message without a
	stamp through, and every team may write to the registrar's inner port.
	A package change, a debugger alert and the end of a shut down are taken
	only from a uid 0 sender the proxy stamped (package_daemon and
	debug_server go through BRoster) or from the registrar itself
	(r5_admin_mark_local()). The kernel's notices are checked against the
	system instead (B_SYSTEM_OBJECT_UPDATE).
*/
static bool
from_system(const BMessage* message)
{
	uid_t uid = 0;
	return (Registrar::VerifiedSenderUID(message, &uid) && uid == 0)
		|| r5_admin_is_local(message);
}


static void
reply_runner_error(BMessage* request, status_t error)
{
	BMessage reply(B_REG_ERROR);
	reply.AddInt32("error", error);
	request->SendReply(&reply);
}


// One thread forwards for every sender: a target whose port stays full, or
// a sender whose reply port does, must not stop it. Writing only waits
// when the port's queue is full; the message is then dropped and a waiting
// sender gets an error.
static const bigtime_t kProxySendTimeout = 2000000;
static const bigtime_t kProxyReplyTimeout = 100000;


static void
proxy_reply_error(BMessage& message)
{
	BMessage reply(B_NO_REPLY);
	message.SendReply(&reply, (BHandler*)NULL, kProxyReplyTimeout);
}


/*!	A KMessage on the public port is forwarded as a KMessage, with the same
	stamps, its target token and its own reply port. Made a BMessage, it kept
	MESSAGE_FLAG_REPLY_AS_KMESSAGE; BMessage::_SendMessage() then sends it on
	with KMessage::SendTo(port, token), without the reply port, whenever the
	token has no direct target (B_PREFERRED_TOKEN), and the sender waits for
	ever. The same mistake hung the launch_daemon's proxy at boot (w41). A
	KMessage field cannot be removed: one that already carries a stamp was
	written by the sender, and is refused with an answer.
*/
static void
forward_kmessage(const char* buffer, ssize_t size,
	const port_message_info& info, const uint8* secret, size_t secretSize,
	port_id innerPort, port_id mimePort, int32 mimeToken)
{
	KMessage message;
	if (message.SetTo(const_cast<char*>(buffer), size, 0,
			KMessage::KMESSAGE_INIT_FROM_BUFFER
				| KMessage::KMESSAGE_CLONE_BUFFER) != B_OK) {
		return;
	}

	status_t status = B_OK;
	KMessageField field;
	if (message.FindField("_r5_sender_uid", &field) == B_OK
		|| message.FindField("_r5_sender_team", &field) == B_OK
		|| message.FindField("_r5_proxy_secret", &field) == B_OK) {
		status = B_NOT_ALLOWED;
	}
	if (status == B_OK)
		status = message.AddInt32("_r5_sender_uid", (int32)info.sender);
	if (status == B_OK)
		status = message.AddInt32("_r5_sender_team", (int32)info.sender_team);
	if (status == B_OK) {
		status = message.AddData("_r5_proxy_secret", B_RAW_TYPE, secret,
			secretSize);
	}
	if (status == B_OK) {
		// Root services audit R9: a message for the MIME manager goes to
		// the MIME manager's port.
		int32 token = message.TargetToken();
		port_id targetPort = innerPort;
		if (mimeToken != B_NULL_TOKEN && token == mimeToken)
			targetPort = mimePort;
		status = message.SendTo(targetPort, token, message.ReplyPort(),
			message.ReplyToken(), kProxySendTimeout, info.sender_team);
	}
	if (status != B_OK && message.ReplyPort() >= 0) {
		KMessage reply(status);
		reply.SendTo(message.ReplyPort(), message.ReplyToken(), -1, -1,
			kProxyReplyTimeout);
	}
}


/*static*/ status_t
Registrar::_PortProxyThread(void* data)
{
	((Registrar*)data)->_PortProxyLoop();
	return B_OK;
}


void
Registrar::_PortProxyLoop()
{
	port_id innerPort = BMessenger::Private(be_app_messenger).Port();
	team_id selfTeam = be_app->Team();
	while (true) {
		port_message_info info;
		status_t status;
		do {
			status = get_port_message_info_etc(fPublicPort, &info, 0, 0);
		} while (status == B_INTERRUPTED);
		if (status != B_OK)
			break;

		char* buffer = info.size > 0 ? (char*)malloc(info.size) : NULL;
		if (info.size > 0 && buffer == NULL) {
			// Drain the message so we do not spin on it, and unblock any
			// synchronous sender with B_NO_REPLY when possible.
			char discard[256];
			int32 dropCode = 0;
			ssize_t dropped = read_port_etc(fPublicPort, &dropCode, discard,
				sizeof(discard), B_RELATIVE_TIMEOUT, 0);
			if (dropped > 0 && dropped <= (ssize_t)sizeof(discard)) {
				BMessage droppedMsg;
				if (droppedMsg.Unflatten(discard, dropped) == B_OK
					&& droppedMsg.IsSourceWaiting()) {
					proxy_reply_error(droppedMsg);
				}
			}
			continue;
		}

		int32 code = 0;
		// Accounts audit P2: the sender stamped below comes from the message
		// that is read, in the same step (docs/KERNEL.md, "Ports").
		// B_BUFFER_OVERFLOW: a larger message is first now; look again.
		ssize_t bytesRead = _kern_r5_read_port_with_info_etc(fPublicPort,
			&code, buffer, info.size, &info, sizeof(info), B_RELATIVE_TIMEOUT,
			0);
		if (bytesRead < 0) {
			free(buffer);
			if (bytesRead == B_BAD_PORT_ID)
				break;
			continue;
		}

		if (bytesRead > 0 && buffer != NULL && code == 'KMSG') {
			forward_kmessage(buffer, bytesRead, info, fProxySecret,
				sizeof(fProxySecret), innerPort, atomic_get(&fMIMEPort),
				atomic_get(&fMIMEToken));
			free(buffer);
			continue;
		}

		if (bytesRead > 0 && buffer != NULL) {
			BMessage msg;
			if (msg.Unflatten(buffer, bytesRead) == B_OK) {
				free(buffer);
				buffer = NULL;

				msg.RemoveName("_r5_sender_uid");
				msg.RemoveName("_r5_sender_team");
				msg.RemoveName("_r5_proxy_secret");
				status_t stampErr = msg.AddInt32("_r5_sender_uid",
					(int32)info.sender);
				if (stampErr == B_OK) {
					stampErr = msg.AddInt32("_r5_sender_team",
						(int32)info.sender_team);
				}
				if (stampErr == B_OK) {
					stampErr = msg.AddData("_r5_proxy_secret", B_RAW_TYPE,
						fProxySecret, sizeof(fProxySecret));
				}

				if (stampErr == B_OK) {
					// Forward through BMessage::Private::SendMessage so large
					// messages (> 40 KB / > 256 KB) use direct enqueue or
					// MESSAGE_FLAG_PASS_BY_AREA and keep reply metadata intact.
					BMessage::Private msgPriv(msg);
					bool replyRequired = msg.IsSourceWaiting();
					BMessenger replyTo;
					// Root services audit R9: in this team the message goes straight into the
					// looper of the token; the port only wakes it. A message
					// for the MIME manager wakes the MIME manager.
					port_id targetPort = innerPort;
					int32 mimeToken = atomic_get(&fMIMEToken);
					if (mimeToken != B_NULL_TOKEN
						&& msgPriv.GetTarget() == mimeToken
						&& !msgPriv.UsePreferredTarget()) {
						targetPort = atomic_get(&fMIMEPort);
					}
					status_t sendErr = msgPriv.SendMessage(targetPort,
						selfTeam, msgPriv.GetTarget(), kProxySendTimeout,
						replyRequired, replyTo);
					// TEMPORARY (#4984, lead run Y): remove before merge.
					if (msg.what == B_REG_MIME_START_WATCHING
						|| msg.what == B_REG_MIME_SET_PARAM
						|| msg.what == B_REG_MIME_INSTALL) {
						debug_printf("r5-ext-debug: proxy what=0x%08" B_PRIx32
							" uid=%d target=%" B_PRId32 " mime=%d err=%s\n",
							msg.what, (int)info.sender, msgPriv.GetTarget(),
							(int)(targetPort == atomic_get(&fMIMEPort)),
							strerror(sendErr));
					}
					if (sendErr != B_OK && msg.IsSourceWaiting())
						proxy_reply_error(msg);
				} else if (msg.IsSourceWaiting()) {
					proxy_reply_error(msg);
				}
				continue;
			}
		}

		status_t writeErr;
		do {
			writeErr = write_port_etc(innerPort, code, buffer, bytesRead,
				B_RELATIVE_TIMEOUT, kProxySendTimeout);
		} while (writeErr == B_INTERRUPTED);
		(void)writeErr;
		free(buffer);
	}
}
// SPDX-SnippetEnd


/*!	\brief Returns the registrar's event queue.
	\return The registrar's event queue.
*/
EventQueue*
Registrar::GetEventQueue() const
{
	return fEventQueue;
}


/*!	\brief Returns the Registrar application object.
	\return The Registrar application object.
*/
Registrar*
Registrar::App()
{
	return dynamic_cast<Registrar*>(be_app);
}


void
Registrar::_MessageReceived(BMessage *message)
{
	switch (message->what) {
		// general requests
		case B_REG_GET_MIME_MESSENGER:
		{
			PRINT("B_REG_GET_MIME_MESSENGER\n");
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// The MIME manager by its own handler token, not the preferred
			// one: the proxy routes by token (see ReadyToRun()).
			BMessenger messenger(static_cast<BHandler*>(fMIMEManager),
				fMIMEManager);
			// Root services audit R9 (9 Dec 2026): through the public
			// port, so the MIME manager knows who asks (the kernel names
			// the sender). Its own port is writable by anyone, and an
			// unstamped request is refused there.
			if (fPublicPort >= 0) {
				BMessenger::Private mp(messenger);
				mp.SetTo(be_app->Team(), fPublicPort, mp.Token());
			}
// SPDX-SnippetEnd
			BMessage reply(B_REG_SUCCESS);
			reply.AddMessenger("messenger", messenger);
			message->SendReply(&reply);
			break;
		}

		case B_REG_GET_CLIPBOARD_MESSENGER:
		{
			PRINT("B_REG_GET_CLIPBOARD_MESSENGER\n");
			BMessenger messenger(fClipboardHandler);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			if (fPublicPort >= 0) {
				BMessenger::Private mp(messenger);
				mp.SetTo(be_app->Team(), fPublicPort, mp.Token());
			}
// SPDX-SnippetEnd
			BMessage reply(B_REG_SUCCESS);
			reply.AddMessenger("messenger", messenger);
			message->SendReply(&reply);
			break;
		}

		// shutdown process
		case B_REG_SHUT_DOWN:
		{
			PRINT("B_REG_SHUT_DOWN\n");

			_HandleShutDown(message);
			break;
		}
		case B_REG_IS_SHUT_DOWN_IN_PROGRESS:
		{
			PRINT("B_REG_IS_SHUT_DOWN_IN_PROGRESS\n");

			_HandleIsShutDownInProgress(message);
			break;
		}
		case B_REG_TEAM_DEBUGGER_ALERT:
		{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (!from_system(message))
				break;
			// The shut down process takes it only with the registrar's
			// own mark: its port is open to every team too.
			if (fShutdownProcess != NULL) {
				BMessage notice(*message);
				if (r5_admin_mark_local(&notice) == B_OK)
					fShutdownProcess->PostMessage(&notice);
			}
// SPDX-SnippetEnd
			break;
		}

		// roster requests
		case B_REG_ADD_APP:
			fRoster->HandleAddApplication(message);
			break;
		case B_REG_COMPLETE_REGISTRATION:
			fRoster->HandleCompleteRegistration(message);
			break;
		case B_REG_IS_APP_REGISTERED:
			fRoster->HandleIsAppRegistered(message);
			break;
		case B_REG_REMOVE_PRE_REGISTERED_APP:
			fRoster->HandleRemovePreRegApp(message);
			break;
		case B_REG_REMOVE_APP:
			fRoster->HandleRemoveApp(message);
			break;
		case B_REG_SET_THREAD_AND_TEAM:
			fRoster->HandleSetThreadAndTeam(message);
			break;
		case B_REG_SET_SIGNATURE:
			fRoster->HandleSetSignature(message);
			break;
		case B_REG_GET_APP_INFO:
			fRoster->HandleGetAppInfo(message);
			break;
		case B_REG_GET_APP_LIST:
			fRoster->HandleGetAppList(message);
			break;
		case B_REG_UPDATE_ACTIVE_APP:
			fRoster->HandleUpdateActiveApp(message);
			break;
		case B_REG_BROADCAST:
			fRoster->HandleBroadcast(message);
			break;
		case B_REG_START_WATCHING:
			fRoster->HandleStartWatching(message);
			break;
		case B_REG_STOP_WATCHING:
			fRoster->HandleStopWatching(message);
			break;
		case B_REG_GET_RECENT_DOCUMENTS:
			fRoster->HandleGetRecentDocuments(message);
			break;
		case B_REG_GET_RECENT_FOLDERS:
			fRoster->HandleGetRecentFolders(message);
			break;
		case B_REG_GET_RECENT_APPS:
			fRoster->HandleGetRecentApps(message);
			break;
		case B_REG_ADD_TO_RECENT_DOCUMENTS:
			fRoster->HandleAddToRecentDocuments(message);
			break;
		case B_REG_ADD_TO_RECENT_FOLDERS:
			fRoster->HandleAddToRecentFolders(message);
			break;
		case B_REG_ADD_TO_RECENT_APPS:
			fRoster->HandleAddToRecentApps(message);
			break;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// Root services audit R13: each account clears its own lists.
		case B_REG_CLEAR_RECENT_DOCUMENTS:
		case B_REG_CLEAR_RECENT_FOLDERS:
		case B_REG_CLEAR_RECENT_APPS:
			fRoster->HandleClearRecent(message);
			break;
// SPDX-SnippetEnd
		case B_REG_LOAD_RECENT_LISTS:
			fRoster->HandleLoadRecentLists(message);
			break;
		case B_REG_SAVE_RECENT_LISTS:
			fRoster->HandleSaveRecentLists(message);
			break;

		// message runner requests
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		case B_REG_REGISTER_MESSAGE_RUNNER:
		{
			uid_t senderUid = 0;
			team_id senderTeam = -1;
			if (!Registrar::VerifiedSender(message, &senderUid, &senderTeam)) {
				reply_runner_error(message, B_PERMISSION_DENIED);
				break;
			}
			BMessenger target;
			if (senderUid != 0
				&& message->FindMessenger("target", &target) == B_OK) {
				port_id targetPort = BMessenger::Private(target).Port();
				port_id innerPort = BMessenger::Private(be_app_messenger).Port();
				if (target.Team() == Team()
					|| targetPort == fPublicPort
					|| targetPort == innerPort
					|| !runner_target_allowed(target, senderUid)) {
					reply_runner_error(message, B_PERMISSION_DENIED);
					break;
				}
			}
			// Audit P6: the runner belongs to the team the kernel named.
			message->RemoveName("team");
			message->AddInt32("team", (int32)senderTeam);
			fMessageRunnerManager->HandleRegisterRunner(message);
			break;
		}
		case B_REG_UNREGISTER_MESSAGE_RUNNER:
		case B_REG_SET_MESSAGE_RUNNER_PARAMS:
		case B_REG_GET_MESSAGE_RUNNER_INFO:
		{
			uid_t senderUid = 0;
			team_id senderTeam = -1;
			int32 token = -1;
			if (!Registrar::VerifiedSender(message, &senderUid, &senderTeam)) {
				reply_runner_error(message, B_PERMISSION_DENIED);
				break;
			}
			// Another team's runner looks like no runner at all.
			if (senderUid != 0
				&& (message->FindInt32("token", &token) != B_OK
					|| fMessageRunnerManager->TeamForToken(token)
						!= senderTeam)) {
				reply_runner_error(message, B_BAD_VALUE);
				break;
			}
			if (message->what == B_REG_UNREGISTER_MESSAGE_RUNNER)
				fMessageRunnerManager->HandleUnregisterRunner(message);
			else if (message->what == B_REG_SET_MESSAGE_RUNNER_PARAMS)
				fMessageRunnerManager->HandleSetRunnerParams(message);
			else
				fMessageRunnerManager->HandleGetRunnerInfo(message);
			break;
		}
// SPDX-SnippetEnd

		// package watching requests
		case B_REG_PACKAGE_START_WATCHING:
		case B_REG_PACKAGE_STOP_WATCHING:
			fPackageWatchingManager->HandleStartStopWatching(message);
			break;
		case B_PACKAGE_UPDATE:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (!from_system(message))
				break;
// SPDX-SnippetEnd
			fPackageWatchingManager->NotifyWatchers(message);
			break;

		// internal messages
		case B_SYSTEM_OBJECT_UPDATE:
		{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (from_person(message))
				break;
// SPDX-SnippetEnd
			team_id team = (team_id)message->GetInt32("team", -1);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// The kernel's notice comes without a stamp, and so does one
			// that another program wrote to the inner port: act only when
			// the team is really gone (review A, finding 2), the check
			// HandleRemoveApp() also makes.
			team_info teamInfo;
			if (team < 0 || message->GetInt32("opcode", 0) != B_TEAM_DELETED
				|| get_team_info(team, &teamInfo) == B_OK)
				break;
			if (message->GetBool("r5:out_of_memory", false)) {
				// before HandleRemoveApp(), which forgets the application
				BMessage* notice = new(nothrow) BMessage(*message);
				entry_ref ref;
				if (notice != NULL && fRoster->R5AppRef(team, &ref))
					notice->AddRef("be:ref", &ref);
				thread_id thread = notice != NULL
					? spawn_thread(&r5_forward_out_of_memory,
						"r5 out of memory notice", B_NORMAL_PRIORITY, notice)
					: B_NO_MEMORY;
				if (thread >= 0)
					resume_thread(thread);
				else
					delete notice;
			}
// SPDX-SnippetEnd
			if (team >= 0 && message->GetInt32("opcode", 0) == B_TEAM_DELETED)
				fRoster->HandleRemoveApp(message);
			break;
		}
		case B_REG_SHUTDOWN_FINISHED:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// Only the shut down process sends it (ShutdownProcess.cpp,
			// MSG_DONE), with the registrar's own mark.
			if (!r5_admin_is_local(message))
				break;
// SPDX-SnippetEnd
			if (fShutdownProcess) {
				fShutdownProcess->PostMessage(B_QUIT_REQUESTED,
					fShutdownProcess);
				fShutdownProcess = NULL;
			}
			break;

		case kMsgAppServerStarted:
		{
			fRoster->HandleAppServerStarted(message);

			// Don't pass this message on to our BApplication, as that may deadlock.
			break;
		}

		default:
			BApplication::MessageReceived(message);
			break;
	}
}


/*!	\brief Handle a shut down request message.
	\param request The request to be handled.
*/
void
Registrar::_HandleShutDown(BMessage *request)
{
	status_t error = B_OK;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Fast user switching (5.7): when other people are signed in, only uid 0
	// (Login, after checking administrator privileges and showing the warning)
	// may shut down or restart.
	uid_t senderUid = 0;
	bool verified = VerifiedSenderUID(request, &senderUid);
	if (!verified || senderUid != 0) {
		// Login's list, checked to be root's own (libr5admin)
		BStringList signedIn;
		r5_admin_signed_in_sessions(signedIn);
		for (int32 i = 0; i < signedIn.CountStrings(); i++) {
			if (!verified) {
				error = B_PERMISSION_DENIED;
				break;
			}
			struct passwd* pwd = getpwnam(signedIn.StringAt(i).String());
			if (pwd != NULL && pwd->pw_uid != senderUid) {
				error = B_PERMISSION_DENIED;
				break;
			}
		}
	}
// SPDX-SnippetEnd

	// check, whether we're already shutting down
	if (error == B_OK && fShutdownProcess)
		error = B_SHUTTING_DOWN;

	bool needsReply = true;
	if (error == B_OK) {
		// create a ShutdownProcess
		fShutdownProcess = new(nothrow) ShutdownProcess(fRoster, fEventQueue);
		if (fShutdownProcess) {
			error = fShutdownProcess->Init(request);
			if (error == B_OK) {
				DetachCurrentMessage();
				fShutdownProcess->Run();
				needsReply = false;
			} else {
				delete fShutdownProcess;
				fShutdownProcess = NULL;
			}
		} else
			error = B_NO_MEMORY;
	}

	if (needsReply)
		ShutdownProcess::SendReply(request, error);
}


/*!	\brief Handle a is shut down in progress request message.
	\param request The request to be handled.
*/
void
Registrar::_HandleIsShutDownInProgress(BMessage *request)
{
	BMessage reply(B_REG_SUCCESS);
	reply.AddBool("in-progress", fShutdownProcess != NULL);
	request->SendReply(&reply);
}


//	#pragma mark -


/*!	\brief Creates and runs the registrar application.

	The main thread is renamed.

	\return 0.
*/
int
main()
{
	FUNCTION_START();

	// Create the global be_clipboard manually -- it will not work, since it
	// wants to talk to the registrar in its constructor, but it doesn't have
	// to and we would otherwise deadlock when initializing our GUI in the
	// app thread.
	be_clipboard = new BClipboard(NULL);

	// create and run the registrar application
	status_t error;
	Registrar *app = new Registrar(&error);
	if (error != B_OK) {
		fprintf(stderr, "REG: Failed to create the BApplication: %s\n",
			strerror(error));
		return 1;
	}

	// rename the main thread
	rename_thread(find_thread(NULL), "roster");

	PRINT("app->Run()...\n");

	try {
		app->Run();
	} catch (std::exception& exception) {
		char buffer[1024];
		snprintf(buffer, sizeof(buffer),
			"registrar main() caught exception: %s", exception.what());
		debugger(buffer);
	} catch (...) {
		debugger("registrar main() caught unknown exception");
	}

	PRINT("delete app...\n");
	delete app;

	FUNCTION_END();
	return 0;
}

