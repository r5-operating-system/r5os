/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */


#include "ComposeWindow.h"
#include "MainWindow.h"
#include "MessageWindow.h"
#include "People.h"
#include "QueryList.h"
#include "Sendan.h"
#include "SendanPrefs.h"
#include "SendanSettingsWindow.h"

#include <AboutPanel.h>
#include <Application.h>
#include <Bitmap.h>
#include <Catalog.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <IconUtils.h>
#include <Messenger.h>
#include <MimeType.h>
#include <Node.h>
#include <NodeInfo.h>
#include <Path.h>
#include <Resources.h>
#include <Roster.h>
#include <Url.h>
#include <View.h>
#include <Volume.h>
#include <VolumeRoster.h>

#include <ToolButton.h>

#include <fs_index.h>

#include <math.h>
#include <new>
#include <string.h>
#include <strings.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SendanApp"


const char* kSendanSignature = "application/x-vnd.R5-Sendan";


BBitmap*
sendan_mail_icon(int32 id, float side)
{
	// Haiku Mail's TMailWindow::_RetrieveVectorIcon(), from this
	// program's own resources.
	BResources* resources = BApplication::AppResources();
	if (resources == NULL)
		return NULL;
	size_t size = 0;
	const void* data = resources->LoadResource(B_VECTOR_ICON_TYPE, id,
		&size);
	if (data == NULL)
		return NULL;
	int32 pixels = (int32)roundf(side);
	BBitmap* bitmap = new(std::nothrow) BBitmap(
		BRect(0, 0, pixels - 1, pixels - 1), B_RGBA32);
	if (bitmap == NULL || bitmap->InitCheck() != B_OK
		|| BIconUtils::GetVectorIcon(static_cast<const uint8*>(data), size,
			bitmap) != B_OK) {
		delete bitmap;
		return NULL;
	}
	return bitmap;
}


void
sendan_apply_toolbar(BView* toolBar)
{
	// Haiku Mail's "Show icons & labels", icons only, or no toolbar. A
	// button's name is its label (MainWindow::_AddToolButton(),
	// ComposeWindow::_AddToolButton()); without a label BToolButton draws
	// only the icon.
	if (toolBar == NULL)
		return;
	int32 mode = sendan_prefs().toolbar;
	for (int32 i = 0; BView* child = toolBar->ChildAt(i); i++) {
		BAppearanceKit::BToolButton* button
			= dynamic_cast<BAppearanceKit::BToolButton*>(child);
		// A glyph button (Send later's clock) has no label to show.
		if (button == NULL || button->Name() == NULL || button->Glyph() != 0)
			continue;
		const char* label = mode == kToolbarIconsOnly ? NULL : button->Name();
		if ((label == NULL) == (button->Label() == NULL))
			continue;
		button->SetLabel(label);
		button->InvalidateLayout();
	}
	bool hidden = toolBar->IsHidden(toolBar);
	if (mode == kToolbarHidden && !hidden)
		toolBar->Hide();
	else if (mode != kToolbarHidden && hidden)
		toolBar->Show();
}


// #pragma mark - mailto:


static void
append_address(BString& list, const BString& address)
{
	if (address.Length() == 0)
		return;
	if (list.Length() > 0)
		list << ", ";
	list << address;
}


// A header field from a link or the command line is one line: a line break
// or a NUL in it would start a header or an SMTP command of its own (code
// review S3, Dec 2026).
static BString
one_line(const BString& text)
{
	BString line;
	for (int32 i = 0; i < text.Length(); i++) {
		char c = text.ByteAt(i);
		line.Append(c == '\r' || c == '\n' || c == '\0' ? ' ' : c, 1);
	}
	return line;
}


struct MailtoFields {
	BString		to;
	BString		cc;
	BString		bcc;
	BString		subject;
	BString		body;
};


//! mailto:a@b,c@d?subject=..&cc=..&bcc=..&body=.. (RFC 6068). The %xx escapes
// are undone by BUrl::UrlDecode(), strict: a "+" stays a "+" (RFC 6068).
static void
parse_mailto(const char* url, MailtoFields& fields)
{
	const char* start = url + 7;
	const char* query = strchr(start, '?');
	int32 length = query != NULL ? query - start : (int32)strlen(start);
	append_address(fields.to,
		one_line(BUrl::UrlDecode(BString(start, length), true)));
	if (query == NULL)
		return;

	const char* part = query + 1;
	while (*part != '\0') {
		const char* end = strchr(part, '&');
		int32 partLength = end != NULL ? end - part : (int32)strlen(part);
		const char* equals = (const char*)memchr(part, '=', partLength);
		if (equals != NULL) {
			BString name(part, equals - part);
			BString value = BUrl::UrlDecode(BString(equals + 1,
				partLength - (equals + 1 - part)), true);
			if (name.ICompare("to") == 0)
				append_address(fields.to, one_line(value));
			else if (name.ICompare("cc") == 0)
				append_address(fields.cc, one_line(value));
			else if (name.ICompare("bcc") == 0)
				append_address(fields.bcc, one_line(value));
			else if (name.ICompare("subject") == 0)
				fields.subject = one_line(value);
			else if (name.ICompare("body") == 0) {
				value.ReplaceAll("\r\n", "\n");
				fields.body = value;
			}
		}
		if (end == NULL)
			break;
		part = end + 1;
	}
}


// #pragma mark - SendanApp


class SendanApp : public BApplication {
public:
	SendanApp()
		:
		BApplication(kSendanSignature),
		fWindow(NULL),
		fFocusSearch(NULL),
		fPeople(fPeopleQuery),
		fPeopleGroups(fPeopleQuery)
	{
		sendan_load_prefs();
	}

	virtual ~SendanApp()
	{
		// The copies of attachments that were opened (code review S2).
		sendan_clean_attachment_cache();
		delete fFocusSearch;
	}

	void _InstallTypes()
	{
		// Once: Sendan opens mail files, drafts and mailto: links (docs/
		// design/MAIL.md, decision 11), as WritanApp::_InstallTypes() does for
		// documents. Haiku Mail stays in "Open with"; a choice the person
		// makes later is kept.
		static const int32 kTypesVersion = 2;
		if (sendan_prefs().typesVersion >= kTypesVersion)
			return;
		// Each type is taken in the version it came with, so that a newer
		// version leaves the types from before as the person has them.
		static const struct {
			const char*	name;
			int32		since;
		} types[] = {
			{ "text/x-email", 1 },
			{ "text/x-partial-email", 1 },
			{ "application/x-vnd.Be.URL.mailto", 1 },
			{ "text/x-vnd.Be-MailDraft", 2 }
		};
		// Done only when every type took it; else the next start tries
		// again (code review W10, Dec 2026).
		bool done = true;
		for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); i++) {
			if (sendan_prefs().typesVersion >= types[i].since)
				continue;
			BMimeType mime(types[i].name);
			if (!mime.IsInstalled())
				mime.Install();
			// A program the person chose stays: only Haiku's default,
			// Haiku Mail, or none is replaced (lead review F7, 11 Dec
			// 2026).
			char preferred[B_MIME_TYPE_LENGTH] = "";
			if (mime.GetPreferredApp(preferred) == B_OK
				&& preferred[0] != '\0'
				&& strcasecmp(preferred, "application/x-vnd.Be-MAIL") != 0)
				continue;
			if (mime.SetPreferredApp(kSendanSignature) != B_OK)
				done = false;
		}
		if (!done)
			return;
		sendan_prefs().typesVersion = kTypesVersion;
		sendan_save_prefs();
	}

	virtual bool QuitRequested()
	{
		// The other windows are asked first, the main window last: Cancel
		// on a message with unsaved text keeps all of Sendan open (code
		// review W15).
		for (int32 i = CountWindows(); i-- > 0;) {
			BWindow* window = WindowAt(i);
			if (window == NULL || window == fWindow || !window->Lock())
				continue;
			if (window->QuitRequested())
				window->Quit();
			else {
				window->Unlock();
				return false;
			}
		}
		if (fWindow != NULL && fWindow->Lock()) {
			fWindow->AllowQuit();
			fWindow->Unlock();
		}
		return BApplication::QuitRequested();
	}

	virtual void ReadyToRun()
	{
		// The indexes Haiku Mail makes (TMailApp::ReadyToRun()), for the
		// address completion and the drafts.
		BVolume volume;
		BVolumeRoster().GetBootVolume(&volume);
		fs_create_index(volume.Device(), "META:group", B_STRING_TYPE, 0);
		fs_create_index(volume.Device(), "META:email", B_STRING_TYPE, 0);
		fs_create_index(volume.Device(), "MAIL:draft", B_INT32_TYPE, 0);
		fPeopleQuery.Init("META:email=**");
		_InstallTypes();

		BMessage settings;
		BPath path;
		if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) == B_OK
			&& path.Append("Sendan") == B_OK) {
			BFile file(path.Path(), B_READ_ONLY);
			if (file.InitCheck() == B_OK)
				settings.Unflatten(&file);
		}
		fWindow = new MainWindow(settings);
		fWindow->Show();
		if (fFocusSearch != NULL) {
			// Asked for before the window was made.
			fWindow->PostMessage(fFocusSearch);
			delete fFocusSearch;
			fFocusSearch = NULL;
		}
		// A message asked for on the command line stays in front, if it is
		// still open (code review C6, Dec 2026).
		BLooper* looper = NULL;
		if (fComposeFromArgs.LockTarget()) {
			fComposeFromArgs.Target(&looper);
			BWindow* window = dynamic_cast<BWindow*>(looper);
			if (window != NULL)
				window->Activate();
			looper->Unlock();
		}
		fComposeFromArgs = BMessenger();
	}

	virtual void ArgvReceived(int32 argc, char** argv)
	{
		// Haiku Mail's arguments (TMailApp::ArgvReceived()), with a full
		// mailto: URL.
		MailtoFields fields;
		BMessage enclosures(B_REFS_RECEIVED);
		bool compose = false;
		for (int32 i = 1; i < argc; i++) {
			const char* argument = argv[i];
			if (strncasecmp(argument, "mailto:", 7) == 0) {
				parse_mailto(argument, fields);
				compose = true;
			} else if (strncmp(argument, "ccto:", 5) == 0) {
				append_address(fields.cc, one_line(argument + 5));
				compose = true;
			} else if (strncmp(argument, "bccto:", 6) == 0) {
				append_address(fields.bcc, one_line(argument + 6));
				compose = true;
			} else if (strcmp(argument, "-subject") == 0 && i + 1 < argc) {
				fields.subject = one_line(argv[++i]);
				compose = true;
			} else if (strcmp(argument, "-body") == 0 && i + 1 < argc) {
				fields.body = argv[++i];
				compose = true;
			} else if (strncmp(argument, "enclosure:", 10) == 0) {
				BEntry entry(argument + 10, true);
				entry_ref ref;
				if (entry.Exists() && entry.GetRef(&ref) == B_OK)
					enclosures.AddRef("refs", &ref);
				compose = true;
			} else {
				BEntry entry(argument);
				entry_ref ref;
				if (entry.Exists() && entry.GetRef(&ref) == B_OK) {
					BMessage refs(B_REFS_RECEIVED);
					refs.AddRef("refs", &ref);
					RefsReceived(&refs);
				}
			}
		}
		if (!compose)
			return;

		ComposeWindow* window = new ComposeWindow();
		window->Lock();
		window->SetFields(fields.to.String(), fields.cc.String(),
			fields.bcc.String(), fields.subject.String(),
			fields.body.String());
		window->AddAttachments(&enclosures);
		window->Unlock();
		window->Show();
		if (fWindow == NULL)
			fComposeFromArgs = BMessenger(window);
	}

	virtual void RefsReceived(BMessage* message)
	{
		entry_ref ref;
		for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++) {
			if (_IsDraft(ref))
				(new ComposeWindow(ref))->Show();
			else
				(new MessageWindow(ref))->Show();
		}
	}

	virtual void MessageReceived(BMessage* message)
	{
		switch (message->what) {
			case kMsgNew:
				(new ComposeWindow())->Show();
				break;
			case kMsgReply:
			case kMsgReplyAll:
			case kMsgForward:
			{
				// From a window that shows a message: "ref" is that
				// message.
				entry_ref ref;
				if (message->FindRef("ref", &ref) == B_OK)
					(new ComposeWindow(ref, message->what))->Show();
				break;
			}
			case kMsgFocusSearch:
				// Sent to the application (hey Sendan 'Sfsr'): the search
				// field is the main window's. The window answers the sender.
				// A request that comes before ReadyToRun() made the window
				// waits for it; it was dropped before (lead review, 11 Dec).
				if (fWindow != NULL)
					fWindow->PostMessage(message);
				else {
					delete fFocusSearch;
					fFocusSearch = DetachCurrentMessage();
				}
				break;
			case kMsgSettings:
			{
				const char* page = message->GetString("page", NULL);
				if (fSettings.IsValid()) {
					BMessage select(kMsgSettings);
					if (page != NULL)
						select.AddString("page", page);
					fSettings.SendMessage(&select);
					break;
				}
				SendanSettingsWindow* window = new SendanSettingsWindow();
				if (page != NULL)
					window->SelectPage(page);
				fSettings = BMessenger(window);
				window->Show();
				break;
			}
			default:
				BApplication::MessageReceived(message);
				break;
		}
	}

	virtual void AboutRequested()
	{
		BAppearanceKit::BAboutPanel* about
			= new BAppearanceKit::BAboutPanel(
				B_TRANSLATE_SYSTEM_NAME("Sendan"), kSendanSignature);
		about->SetDescription(B_TRANSLATE("Mail for R5."));
		about->Show();
	}

	PersonList& People()
	{
		return fPeople;
	}

	GroupList& PeopleGroups()
	{
		return fPeopleGroups;
	}

	QueryList& PeopleQuery()
	{
		return fPeopleQuery;
	}

private:
	static bool _IsDraft(const entry_ref& ref)
	{
		BNode node(&ref);
		char type[B_MIME_TYPE_LENGTH];
		if (BNodeInfo(&node).GetType(type) == B_OK
			&& strcmp(type, "text/x-vnd.Be-MailDraft") == 0)
			return true;
		int32 draft = 0;
		return node.ReadAttr("MAIL:draft", B_INT32_TYPE, 0, &draft,
			sizeof(draft)) == sizeof(draft) && draft != 0;
	}

private:
	MainWindow*		fWindow;
	BMessage*		fFocusSearch;
	// Address completion, as in Haiku Mail.
	QueryList		fPeopleQuery;
	PersonList		fPeople;
	GroupList		fPeopleGroups;
	BMessenger		fComposeFromArgs;
	BMessenger		fSettings;
};


PersonList&
sendan_people()
{
	return static_cast<SendanApp*>(be_app)->People();
}


GroupList&
sendan_people_groups()
{
	return static_cast<SendanApp*>(be_app)->PeopleGroups();
}


QueryList&
sendan_people_query()
{
	return static_cast<SendanApp*>(be_app)->PeopleQuery();
}


int
main()
{
	SendanApp app;
	app.Run();
	return 0;
}
