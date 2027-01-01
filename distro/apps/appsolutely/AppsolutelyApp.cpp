/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */


#include "AppsolutelyApp.h"

#include <Alert.h>
#include <AppDefs.h>
#include <Catalog.h>
#include <Invoker.h>
#include <Message.h>
#include <Messenger.h>
#include <Path.h>
#include <String.h>

#include <OS.h>
#include <stdlib.h>
#include <time.h>

#include "AppUtils.h"
#include "HaikuDepotConstants.h"
#include "Logger.h"
#include "ReviewServer.h"
#include "ServerHelper.h"
#include "ServerSettings.h"
#include "SharedIcons.h"
#include "SimpleAlert.h"
#include "StorageUtils.h"
#include "StoreWindow.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Appsolutely"


static const char* const kSignature = "application/x-vnd.R5-Appsolutely";
static const char* const kTestFileName = "testfile.txt";

enum {
	MSG_TRANSPORT_ERROR_ANSWER	= 'tean',
	MSG_DECISION_ANSWER			= 'dcan'
};


AppsolutelyApp::AppsolutelyApp()
	:
	BApplication(kSignature),
	fWindow(NULL),
	fRefs(B_REFS_RECEIVED)
{
	srand(static_cast<unsigned int>(time(NULL)));
	AppUtils::SetReportTarget(BMessenger(this));
}


AppsolutelyApp::~AppsolutelyApp()
{
	AppUtils::SetReportTarget(BMessenger());
	// The shared icons are statics: let them go while the app_server
	// connection is still there, as HaikuDepot's App does; otherwise
	// exit() deletes their bitmaps after it and the program stops in
	// BBitmap::_CleanUp() on every quit (lead, 21 Dec 2026).
	SharedIcons::UnsetAllIcons();
	// a last call, such as signing out, ends before exit() takes the statics
	ReviewServer::WaitForCalls(5000000);
}


void
AppsolutelyApp::ReadyToRun()
{
	if (fWindow != NULL)
		return;

	bool firstRun = _IsFirstRun();

	if (!_CheckWorkingFiles()) {
		Quit();
		return;
	}

	fWindow = new StoreWindow(firstRun);
	fWindow->MoveOnScreen(B_MOVE_IF_PARTIALLY_OFFSCREEN);
		// smaller on a small or a scaled screen
	fWindow->Show();
	if (fRefs.HasRef("refs"))
		fWindow->PostMessage(&fRefs);
}


/*!	Package files (.hpkg) from Tracker. They come before ReadyToRun() when
	they started the store.
*/
void
AppsolutelyApp::RefsReceived(BMessage* message)
{
	if (fWindow == NULL) {
		entry_ref ref;
		for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++)
			fRefs.AddRef("refs", &ref);
		return;
	}
	fWindow->PostMessage(message);
}


void
AppsolutelyApp::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case MSG_ALERT_SIMPLE_ERROR:
		case MSG_ALERT_SIMPLE_INFO:
			_ShowAlert(message);
			break;

		case MSG_SERVER_ERROR:
		{
			SimpleAlert alert = ServerHelper::ServerJsonRpcErrorAlert(message);
			BMessage alertMessage(MSG_ALERT_SIMPLE_ERROR);
			if (alert.Archive(&alertMessage) == B_OK)
				_ShowAlert(&alertMessage);
			break;
		}

		case MSG_CLIENT_TOO_OLD:
		{
			SimpleAlert alert = ServerHelper::ClientTooOldAlert(message);
			BMessage alertMessage(MSG_ALERT_SIMPLE_ERROR);
			if (alert.Archive(&alertMessage) == B_OK)
				_ShowAlert(&alertMessage);
			break;
		}

		case MSG_NETWORK_TRANSPORT_ERROR:
			_ShowTransportError(message);
			break;

		case MSG_TRANSPORT_ERROR_ANSWER:
		{
			int32 which;
			if (message->FindInt32("which", &which) == B_OK && which == 0) {
				HDINFO("the person chose to stop network use");
				ServerSettings::SetForceNoNetwork(true);
			}
			break;
		}

		case MSG_DECISION_REQUEST:
			_AskDecision();
			break;

		case MSG_DECISION_ANSWER:
			_AnswerDecision(message);
			break;

		case MSG_MAIN_WINDOW_CLOSED:
			fWindow = NULL;
			Quit();
			break;

		default:
			BApplication::MessageReceived(message);
			break;
	}
}


/*!	A working file must be writable, as in HaikuDepot. Without one the
	person may quit or go on with less.
*/
bool
AppsolutelyApp::_CheckWorkingFiles()
{
	BPath testFilePath;
	BString pathDescription = "?";
	status_t result = StorageUtils::LocalWorkingFilesPath(kTestFileName, testFilePath, false);

	if (result == B_OK) {
		pathDescription = testFilePath.Path();
		result = StorageUtils::CheckCanWriteTo(testFilePath);
	}

	if (result == B_OK)
		return true;

	StorageUtils::SetWorkingFilesUnavailable();

	BString text(B_TRANSLATE("Appsolutely keeps some working files on this "
		"computer, but it cannot write a test file at %Path%. Check the disk and "
		"its permissions. You can go on, but some parts of the store will not "
		"work."));
	text.ReplaceAll("%Path%", pathDescription);

	BAlert* alert = new BAlert(B_TRANSLATE("Problem with working files"), text,
		B_TRANSLATE("Quit"), B_TRANSLATE("Continue"), NULL, B_WIDTH_AS_USUAL,
		B_WARNING_ALERT);
	return alert->Go() != 0;
}


/*static*/ bool
AppsolutelyApp::_IsFirstRun()
{
	BPath testFilePath;
	bool exists = false;
	if (StorageUtils::LocalWorkingFilesPath(kTestFileName, testFilePath, false) != B_OK)
		return true;
	if (StorageUtils::ExistsObject(testFilePath, &exists, NULL, NULL) != B_OK)
		return true;
	return !exists;
}


void
AppsolutelyApp::_ShowAlert(BMessage* message)
{
	SimpleAlert simpleAlert(message);
	BAlert* alert = new BAlert(simpleAlert.Title(), simpleAlert.Text(), B_TRANSLATE("OK"),
		NULL, NULL, B_WIDTH_AS_USUAL, simpleAlert.Type());
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	alert->Go(NULL);
}


void
AppsolutelyApp::_ShowTransportError(BMessage* message)
{
	if (ServerSettings::ForceNoNetwork())
		return;

	SimpleAlert simpleAlert = ServerHelper::TransportErrorAlert(message);
	BAlert* alert = new BAlert(simpleAlert.Title(), simpleAlert.Text(),
		B_TRANSLATE("Stop network use"), B_TRANSLATE("OK"), NULL, B_WIDTH_AS_USUAL,
		simpleAlert.Type());
	alert->SetShortcut(1, B_ESCAPE);
	alert->Go(new BInvoker(new BMessage(MSG_TRANSPORT_ERROR_ANSWER), this));
}


/*!	A question from the Package Kit (DecisionProvider). The asking thread
	waits for the reply, so the request is kept until the person answers.
*/
void
AppsolutelyApp::_AskDecision()
{
	BMessage* request = DetachCurrentMessage();
	if (request == NULL)
		return;

	BString description;
	BString question;
	BString yes;
	BString no;
	BString defaultChoice;
	request->FindString("description", &description);
	request->FindString("question", &question);
	request->FindString("yes", &yes);
	request->FindString("no", &no);
	request->FindString("default", &defaultChoice);

	if (yes.IsEmpty())
		yes = B_TRANSLATE("Yes");
	if (no.IsEmpty())
		no = B_TRANSLATE("No");

	BString text(description);
	if (!question.IsEmpty()) {
		if (!text.IsEmpty())
			text << "\n\n";
		text << question;
	}

	BAlert* alert = new BAlert(B_TRANSLATE("Question"), text, no, yes, NULL,
		B_WIDTH_AS_USUAL, B_IDEA_ALERT);
	alert->SetShortcut(0, B_ESCAPE);
	if (defaultChoice == yes)
		alert->SetDefaultButton(alert->ButtonAt(1));

	BMessage* answer = new BMessage(MSG_DECISION_ANSWER);
	answer->AddPointer("request", request);
	alert->Go(new BInvoker(answer, this));
}


void
AppsolutelyApp::_AnswerDecision(BMessage* message)
{
	BMessage* request = NULL;
	if (message->FindPointer("request", reinterpret_cast<void**>(&request)) != B_OK
		|| request == NULL) {
		return;
	}

	int32 which = 0;
	message->FindInt32("which", &which);

	BMessage reply(B_REPLY);
	reply.AddBool("yes", which == 1);
	request->SendReply(&reply);
	delete request;
}


int
main(int argc, const char* argv[])
{
	AppsolutelyApp app;
	app.Run();
	return 0;
}
