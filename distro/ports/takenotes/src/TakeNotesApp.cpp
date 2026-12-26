/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * TakeNotes for R5.
 */


#include <Alert.h>
#include <Application.h>
#include <Beep.h>
#include <Catalog.h>
#include <Entry.h>
#include <FilePanel.h>
#include <MimeType.h>
#include <Node.h>
#include <NodeInfo.h>
#include <Notification.h>
#include <Path.h>

#include <AboutPanel.h>

#include <math.h>
#include <string.h>
#include <time.h>

#include <algorithm>
#include <vector>

#include "DeskbarItem.h"
#include "NoteIndex.h"
#include "NoteWindow.h"
#include "TakeNotes.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "TakeNotesApp"


const char* const kSignature = "application/x-vnd.ccc-TakeNotes";
const char* const kNoteType = "application/takenotes";

const rgb_color kPaperColors[] = {
	{ 255, 240, 113, 255 },
	{ 255, 201, 163, 255 },
	{ 255, 196, 214, 255 },
	{ 201, 236, 184, 255 },
	{ 191, 224, 255, 255 },
	{ 255, 255, 255, 255 }
};
const int32 kPaperColorCount = sizeof(kPaperColors) / sizeof(kPaperColors[0]);

static const rgb_color kDarkInk = { 42, 36, 16, 255 };
static const rgb_color kLightInk = { 255, 255, 255, 255 };


rgb_color
ink_for(rgb_color paper)
{
	return paper.IsDark() ? kLightInk : kDarkInk;
}


rgb_color
shade(rgb_color paper, float amount)
{
	const rgb_color ink = ink_for(paper);
	return mix_color(paper, ink, (uint8)(amount * 255));
}


bool
same_color(rgb_color a, rgb_color b)
{
	return a.red == b.red && a.green == b.green && a.blue == b.blue;
}


float
px(float value)
{
	return roundf(value * be_plain_font->Size() / 12);
}


// #pragma mark - the file type


static void
register_type()
{
	BMimeType type(kNoteType);
	if (type.InitCheck() != B_OK || type.IsInstalled())
		return;
	type.Install();
	type.SetShortDescription("TakeNotes note");
	type.SetLongDescription("Sticky note of TakeNotes");
	type.SetPreferredApp(kSignature);
	BMessage extensions;
	extensions.AddString("extensions", "tkn");
	type.SetFileExtensions(&extensions);
	// The tags as columns in Tracker, and in its search window.
	static const char* const kTags[][2] = { { "TAKENOTES:tagone", "Tag 1" },
		{ "TAKENOTES:tagtwo", "Tag 2" }, { "TAKENOTES:tagthree", "Tag 3" } };
	BMessage attributes;
	for (size_t i = 0; i < sizeof(kTags) / sizeof(kTags[0]); i++) {
		attributes.AddString("attr:name", kTags[i][0]);
		attributes.AddString("attr:public_name", kTags[i][1]);
		attributes.AddInt32("attr:type", B_STRING_TYPE);
		attributes.AddInt32("attr:width", 60);
		attributes.AddInt32("attr:alignment", B_ALIGN_LEFT);
		attributes.AddBool("attr:viewable", true);
		attributes.AddBool("attr:editable", true);
		attributes.AddBool("attr:extra", false);
	}
	type.SetAttrInfo(&attributes);
}


// Folders and notes in the open panel.
class NoteFilter : public BRefFilter {
public:
	virtual bool Filter(const entry_ref* ref, BNode* node, stat_beos* info,
		const char* type)
	{
		BEntry entry(ref, true);
		if (entry.IsDirectory())
			return true;
		BNode target(&entry);
		char targetType[B_MIME_TYPE_LENGTH];
		return target.InitCheck() == B_OK
			&& BNodeInfo(&target).GetType(targetType) == B_OK
			&& strcmp(targetType, kNoteType) == 0;
	}
};


// #pragma mark - TakeNotesApp


class TakeNotesApp : public BApplication {
public:
								TakeNotesApp();
	virtual						~TakeNotesApp();

	virtual	void				ArgvReceived(int32 count, char** arguments);
	virtual	void				RefsReceived(BMessage* message);
	virtual	void				ReadyToRun();
	virtual	void				Pulse();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				AboutRequested();

private:
			NoteWindow*			_Open(const char* path, bool front = true);
			void				_Ring(const BMessage& message);
			void				_ShowInDeskbar();

			std::vector<NoteWindow*> fWindows;
				// each stays until it says that it closes
			BFilePanel*			fPanel;
			NoteFilter			fFilter;
			int32				fPlace;
			bool				fHadMessage;
};


TakeNotesApp::TakeNotesApp()
	:
	BApplication(kSignature),
	fPanel(NULL),
	fPlace(0),
	fHadMessage(false)
{
	register_type();
	SetPulseRate(2000000);
	NoteIndex::Default().Load();
}


TakeNotesApp::~TakeNotesApp()
{
	delete fPanel;
}


void
TakeNotesApp::ArgvReceived(int32 count, char** arguments)
{
	const char* folder = NULL;
	if (CurrentMessage() != NULL)
		folder = CurrentMessage()->GetString("cwd", NULL);
	for (int32 i = 1; i < count; i++) {
		BPath path;
		if (arguments[i][0] == '/' || folder == NULL)
			path.SetTo(arguments[i]);
		else
			path.SetTo(folder, arguments[i]);
		if (path.InitCheck() == B_OK)
			_Open(path.Path());
	}
	fHadMessage = fHadMessage || count > 1;
}


void
TakeNotesApp::RefsReceived(BMessage* message)
{
	entry_ref ref;
	for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++) {
		const BPath path(&ref);
		if (path.InitCheck() == B_OK)
			_Open(path.Path());
	}
	fHadMessage = true;
}


void
TakeNotesApp::ReadyToRun()
{
	// Somebody can have taken the item away, or this is a new computer with
	// old notes.
	if (NoteIndex::Default().HasAlarms())
		put_in_deskbar();
	if (!fWindows.empty())
		return;
	if (fHadMessage)
		return;
	if (NoteIndex::Default().OpensLastNote()) {
		const BString last = NoteIndex::Default().LastNote();
		if (BEntry(last).Exists() && _Open(last) != NULL)
			return;
	}
	_Open(NULL);
}


void
TakeNotesApp::Pulse()
{
	// TakeNotes is done when nothing of it is on the screen: no note, no
	// panel, no About and no message.
	if (IsLaunching() || !fWindows.empty())
		return;
	for (int32 i = 0; i < CountWindows(); i++) {
		BWindow* window = WindowAt(i);
		if (window == NULL || window->LockWithTimeout(1000000) != B_OK)
			return;
		const bool shows = !window->IsHidden();
		window->Unlock();
		if (shows)
			return;
	}
	PostMessage(B_QUIT_REQUESTED);
}


void
TakeNotesApp::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgNewNote:
		case B_SILENT_RELAUNCH:
			fHadMessage = true;
			_Open(NULL);
			break;
		case kMsgOpenPath:
			fHadMessage = true;
			_Open(message->GetString("path", ""));
			break;
		case kMsgOpenPanel:
			fHadMessage = true;
			if (fPanel == NULL) {
				fPanel = new BFilePanel(B_OPEN_PANEL, NULL, NULL,
					B_FILE_NODE, true, NULL, &fFilter);
				BPath folder;
				if (notes_folder(&folder, false) == B_OK
					&& BEntry(folder.Path()).Exists()) {
					fPanel->SetPanelDirectory(folder.Path());
				}
			}
			fPanel->Show();
			break;
		case kMsgRing:
			fHadMessage = true;
			_Ring(*message);
			break;
		case kMsgShowInDeskbar:
			_ShowInDeskbar();
			break;
		case kMsgAbout:
			fHadMessage = true;
			AboutRequested();
			break;
		case kMsgNoteClosed:
		{
			void* window;
			if (message->FindPointer("window", &window) != B_OK)
				break;
			fWindows.erase(std::remove(fWindows.begin(), fWindows.end(),
				window), fWindows.end());
			break;
		}
		default:
			BApplication::MessageReceived(message);
			break;
	}
}


/*!	Shows the note, in the window it has or in a new one. path NULL is a new
	note. Without front it does not take the keyboard away from what
	somebody is typing in.
*/
NoteWindow*
TakeNotesApp::_Open(const char* path, bool front)
{
	BString file;
	if (path != NULL) {
		// what a link points to, or saving would replace the link
		BEntry entry(path, true);
		BPath target;
		if (entry.InitCheck() == B_OK && entry.GetPath(&target) == B_OK)
			file = target.Path();
		else
			file = path;
		for (size_t i = 0; i < fWindows.size(); i++) {
			NoteWindow* window = fWindows[i];
			// A window that is closing right now does not answer in time.
			if (window->LockWithTimeout(1000000) != B_OK)
				continue;
			const bool same = window->Path() == file;
			if (same && front)
				window->Activate();
			window->Unlock();
			if (same)
				return window;
		}
	}
	const float step = px(24) * (fPlace++ % 8);
	status_t status;
	NoteWindow* window = new NoteWindow(path != NULL ? file.String() : NULL,
		BPoint(px(120) + step, px(100) + step), &status);
	if (status != B_OK) {
		if (window->Lock())
			window->Quit();
		BString text(B_TRANSLATE("\"%name%\" cannot be opened."));
		text.ReplaceFirst("%name%", BPath(file).Leaf());
		text << "\n\n" << (status == B_BAD_TYPE
			? B_TRANSLATE("It is not a note of TakeNotes.")
			: strerror(status));
		BAlert* alert = new BAlert("TakeNotes", text, B_TRANSLATE("OK"),
			NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go(NULL);
		return NULL;
	}
	fWindows.push_back(window);
	if (!front) {
		window->SetFlags(window->Flags() | B_AVOID_FOCUS);
		window->Show();
		if (window->Lock()) {
			window->SetFlags(window->Flags() & ~B_AVOID_FOCUS);
			window->Unlock();
		}
	} else
		window->Show();
	return window;
}


void
TakeNotesApp::_Ring(const BMessage& message)
{
	const BString path(message.GetString("path", ""));
	const int64 alarm = message.GetInt64("alarm", 0);
	NoteIndex& index = NoteIndex::Default();
	const std::vector<IndexedNote> notes = index.Notes();
	bool waits = false;
	for (size_t i = 0; i < notes.size(); i++) {
		waits = waits || (notes[i].path == path && notes[i].alarm == alarm
			&& alarm <= (int64)time(NULL));
	}
	if (waits) {
		index.SetAlarm(path, message.GetString("title", ""), 0);
		BNotification notification(B_IMPORTANT_NOTIFICATION);
		notification.SetGroup("TakeNotes");
		notification.SetTitle(message.GetString("title", "TakeNotes"));
		notification.SetContent(BEntry(path).Exists()
			? B_TRANSLATE("The alarm of this note.")
			: B_TRANSLATE("The alarm of a note that is gone or was moved."));
		entry_ref ref;
		if (get_ref_for_path(path, &ref) == B_OK) {
			notification.SetOnClickApp(kSignature);
			notification.AddOnClickRef(&ref);
		}
		if (notification.Send() != B_OK)
			beep();
		if (BEntry(path).Exists()) {
			NoteWindow* window = _Open(path, false);
			if (window != NULL) {
				BMessage rang(kMsgRang);
				rang.AddInt64("alarm", alarm);
				window->PostMessage(&rang);
			}
		}
	}
}


void
TakeNotesApp::_ShowInDeskbar()
{
	status_t status = B_OK;
	if (is_in_deskbar()) {
		if (NoteIndex::Default().HasAlarms()) {
			BAlert* alert = new BAlert("TakeNotes",
				B_TRANSLATE("You still have alarms, and they ring from the "
					"Deskbar. Remove the alarms first."),
				B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL,
				B_WARNING_ALERT);
			alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
			alert->Go(NULL);
			return;
		}
		status = take_out_of_deskbar();
	} else
		status = put_in_deskbar();
	if (status != B_OK)
		beep();
}


void
TakeNotesApp::AboutRequested()
{
	BAppearanceKit::BAboutPanel* about = new BAppearanceKit::BAboutPanel(
		"TakeNotes", kSignature);
	about->SetVersionNote(B_TRANSLATE("Enhanced for R5 Operating System"),
		TAKENOTES_VERSION);
	about->SetDescription(B_TRANSLATE("Sticky notes for your desktop."));
	about->AddInfo("TakeNotes", "Ilio Catallo, Stefano Celentano, "
		"Eleonora Ciceri, Florian Thaler");
	about->AddInfo(B_TRANSLATE("Icons"), "Meanwhile");
	about->AddInfo(B_TRANSLATE("The version for R5"),
		"R5 Operating System Contributors");
	about->AddInfo(B_TRANSLATE("License"),
		B_TRANSLATE("GPL version 2, and MIT for R5's parts."));
	about->Show();
}


int
main()
{
	TakeNotesApp app;
	app.Run();
	return 0;
}
