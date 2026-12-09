/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

/*!	input_method_line: the bottom line of an input method, for one person.

	input_server runs as uid 0 and stays on its own desktop
	(docs/MULTIUSER.md), so the BottomlineWindow it opened for a view that
	cannot show the composition itself was never seen after Sign in. Login
	starts this program for each person, as that person, on their desktop.
	It registers with input_server over the admin port, where the kernel
	names its uid. input_server sends the input method events of the person
	on screen to their own line only, and types the confirmed text itself.
	This program only shows it, in Haiku's BottomlineWindow.
*/


#include <Application.h>
#include <Message.h>
#include <Messenger.h>
#include <Roster.h>

#include <R5Admin.h>

#include <new>
#include <string.h>
#include <strings.h>
#include <syslog.h>

#include "BottomlineWindow.h"
#include "InputServerTypes.h"


static const char* kSignature = "application/x-vnd.R5OS-input_method_line";
static const char* kInputServerSignature = "application/x-vnd.Be-input_server";


class InputMethodLineApp : public BApplication {
public:
								InputMethodLineApp();

	virtual	void				ReadyToRun();
	virtual	void				MessageReceived(BMessage* message);

private:
			void				_Register();
			void				_HandleInputMethodEvent(BMessage* event);

			BottomlineWindow*	fWindow;
};


InputMethodLineApp::InputMethodLineApp()
	:
	BApplication(kSignature),
	fWindow(NULL)
{
}


void
InputMethodLineApp::ReadyToRun()
{
	// input_server forgets the line when it restarts: register again.
	be_roster->StartWatching(be_app_messenger, B_REQUEST_LAUNCHED);
	_Register();
}


void
InputMethodLineApp::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_INPUT_METHOD_EVENT:
			_HandleInputMethodEvent(message);
			break;

		case B_SOME_APP_LAUNCHED:
		{
			const char* signature;
			if (message->FindString("be:signature", &signature) == B_OK
				&& strcasecmp(signature, kInputServerSignature) == 0) {
				_Register();
			}
			break;
		}

		default:
			BApplication::MessageReceived(message);
			break;
	}
}


void
InputMethodLineApp::_Register()
{
	BMessenger inputServer(kInputServerSignature);
	if (!inputServer.IsValid())
		return;

	BMessage request(IS_R5_REGISTER_INPUT_METHOD_LINE);
	request.AddMessenger("messenger", be_app_messenger);
	BMessage reply;
	status_t status = r5_admin_send(inputServer, &request, &reply, 2000000);
	if (status == B_OK)
		status = reply.GetInt32("status", B_ERROR);
	if (status != B_OK) {
		syslog(LOG_WARNING, "input_method_line: registering with "
			"input_server failed: %s\n", strerror(status));
	}
}


void
InputMethodLineApp::_HandleInputMethodEvent(BMessage* event)
{
	int32 opcode;
	if (event->FindInt32("be:opcode", &opcode) != B_OK)
		return;

	if (opcode == B_INPUT_METHOD_STOPPED) {
		if (fWindow != NULL) {
			fWindow->PostMessage(B_QUIT_REQUESTED);
			fWindow = NULL;
		}
		return;
	}

	if (fWindow == NULL && opcode == B_INPUT_METHOD_STARTED)
		fWindow = new(std::nothrow) BottomlineWindow();
	if (fWindow == NULL)
		return;

	// input_server types the confirmed text; the key presses made here are
	// not used.
	EventList keyEvents;
	fWindow->HandleInputMethodEvent(event, keyEvents);
	for (int32 i = 0; i < keyEvents.CountItems(); i++)
		delete keyEvents.ItemAt(i);
}


int
main()
{
	InputMethodLineApp app;
	app.Run();
	return 0;
}
