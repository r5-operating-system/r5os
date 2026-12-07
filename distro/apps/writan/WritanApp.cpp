/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


// Writan, the R5 word processor (docs/WRITAN.md). One application, one
// window for each document.

#include <Alert.h>
#include <Application.h>
#include <Catalog.h>
#include <Directory.h>
#include <Entry.h>
#include <FilePanel.h>
#include <Messenger.h>
#include <MimeType.h>
#include <Path.h>
#include <Screen.h>

#include <string.h>

#include <AboutPanel.h>
#include <R5Storage.h>

#include <document/Document.h>

#include "FileFilters.h"
#include "Preferences.h"
#include "WritanDefs.h"
#include "WritanSettingsWindow.h"
#include "WritanWindow.h"
#include "Templates.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "WritanApp"


using namespace Writan;
using BDocumentKit::BDocument;


static const uint32 kMsgWindowClosed = 'qwcl';
// 2: .docx too (round 4).
static const int32 kTypesVersion = 2;


class WritanApp : public BApplication {
public:
								WritanApp();
	virtual						~WritanApp();

	virtual	void				ArgvReceived(int32 argc, char** argv);
	virtual	void				RefsReceived(BMessage* message);
	virtual	void				ReadyToRun();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				AboutRequested();

private:
			void				_NewWindow(const entry_ref* ref,
									BDocument* document, uint32 format,
									const char* recovery = NULL,
									const BMessage* lost = NULL);
			void				_InstallTypes();
			void				_OfferRecovery();

			BFilePanel*			fOpenPanel;
			BMessenger			fSettings;
			int32				fWindows;
};


WritanApp::WritanApp()
	:
	BApplication(WRITAN_SIGNATURE),
	fOpenPanel(NULL),
	fWindows(0)
{
}


WritanApp::~WritanApp()
{
	delete fOpenPanel;
}


void
WritanApp::_NewWindow(const entry_ref* ref, BDocument* document,
	uint32 format, const char* recovery, const BMessage* lost)
{
	WritanPreferences preferences = writan_preferences();
	BRect frame = preferences.windowFrame;
	// Each new window a step down and to the right, inside the screen.
	float step = (fWindows % 8) * 24;
	frame.OffsetBy(step, step);
	BRect screen = BScreen().Frame();
	if (!screen.Contains(frame.LeftTop() + BPoint(40, 40)))
		frame.OffsetTo(80, 60);
	// The whole window fits on the screen: smaller where needed, then
	// moved in (the tab and the border stay visible).
	BRect usable = screen.InsetByCopy(8, 8);
	usable.top += 24;
	if (frame.Width() > usable.Width())
		frame.right = frame.left + usable.Width();
	if (frame.Height() > usable.Height())
		frame.bottom = frame.top + usable.Height();
	if (frame.right > usable.right)
		frame.OffsetBy(usable.right - frame.right, 0);
	if (frame.bottom > usable.bottom)
		frame.OffsetBy(0, usable.bottom - frame.bottom);
	if (frame.left < usable.left)
		frame.OffsetBy(usable.left - frame.left, 0);
	if (frame.top < usable.top)
		frame.OffsetBy(0, usable.top - frame.top);
	WritanWindow* window = new WritanWindow(frame, ref, document, format,
		recovery);
	fWindows++;
	if (lost != NULL)
		window->SetLost(*lost);
	window->Show();
}


void
WritanApp::ArgvReceived(int32 argc, char** argv)
{
	// A relative path is from the folder the command ran in, as in
	// StyledEdit.
	const char* cwd = NULL;
	BMessage* message = CurrentMessage();
	if (message != NULL)
		message->FindString("cwd", &cwd);
	BMessage refs(B_REFS_RECEIVED);
	for (int32 i = 1; i < argc; i++) {
		BPath path;
		if (argv[i][0] != '/' && cwd != NULL && cwd[0] != '\0')
			path.SetTo(cwd, argv[i]);
		else
			path.SetTo(argv[i]);
		entry_ref ref;
		if (path.InitCheck() == B_OK
			&& get_ref_for_path(path.Path(), &ref) == B_OK)
			refs.AddRef("refs", &ref);
	}
	RefsReceived(&refs);
}


void
WritanApp::RefsReceived(BMessage* message)
{
	entry_ref ref;
	for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++) {
		// A document that is open already comes to the front.
		bool found = false;
		for (int32 w = 0; BWindow* window = WindowAt(w); w++) {
			WritanWindow* writan = dynamic_cast<WritanWindow*>(window);
			if (writan == NULL || !writan->Lock())
				continue;
			found = writan->IsDocument(ref);
			if (found)
				writan->Activate();
			writan->Unlock();
			if (found)
				break;
		}
		if (found)
			continue;

		BDocument* document = NULL;
		uint32 format = 0;
		BMessage lost;
		status_t status = load_document(ref, &document, &format, &lost);
		if (status != B_OK) {
			BString text(B_TRANSLATE("Couldn't open \"%name%\": %error%"));
			text.ReplaceFirst("%name%", ref.name);
			text.ReplaceFirst("%error%", status == B_NO_TRANSLATOR
				? B_TRANSLATE("unsupported file type")
				: strerror(status));
			BAlert* alert = new BAlert(B_TRANSLATE("Open"), text,
				B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL,
				B_STOP_ALERT);
			alert->Go(NULL);
			continue;
		}
		_NewWindow(&ref, document, format, NULL, &lost);
	}
}


void
WritanApp::ReadyToRun()
{
	_InstallTypes();
	_OfferRecovery();
	if (fWindows == 0)
		_NewWindow(NULL, NULL, 0);
}


void
WritanApp::_OfferRecovery()
{
	BString path;
	if (writan_settings_directory(&path, WRITAN_RECOVERY_DIR) != B_OK)
		return;
	BDirectory directory(path.String());
	BEntry entry;
	BMessage copies;
	while (directory.GetNextEntry(&entry) == B_OK) {
		// Review 4.16: only the copies Writan writes; a file left half
		// written by a crash, or anything else, is not one.
		char name[B_FILE_NAME_LENGTH];
		if (!entry.IsFile() || entry.GetName(name) != B_OK)
			continue;
		size_t length = strlen(name);
		if (length <= 6 || strcmp(name + length - 6, ".r5doc") != 0)
			continue;
		BPath file;
		if (entry.GetPath(&file) == B_OK)
			copies.AddString("path", file.Path());
	}
	int32 count = 0;
	type_code type;
	copies.GetInfo("path", &type, &count);
	if (count == 0)
		return;

	BString text(B_TRANSLATE("Writan closed unexpectedly. Recover %count% "
		"unsaved documents?"));
	if (count == 1) {
		text = B_TRANSLATE("Writan closed unexpectedly. Recover the unsaved "
			"document?");
	}
	BString number;
	number << count;
	text.ReplaceFirst("%count%", number);
	BAlert* alert = new BAlert(B_TRANSLATE("Writan"), text,
		B_TRANSLATE("Discard"), B_TRANSLATE("Recover"), NULL, B_WIDTH_AS_USUAL,
		B_WARNING_ALERT);
	bool open = alert->Go() == 1;

	for (int32 i = 0; i < count; i++) {
		const char* file = copies.GetString("path", i, NULL);
		if (file == NULL)
			continue;
		if (!open) {
			BEntry(file).Remove();
			continue;
		}
		entry_ref ref;
		BDocument* document = NULL;
		uint32 format;
		status_t status = get_ref_for_path(file, &ref);
		if (status == B_OK)
			status = load_document(ref, &document, &format);
		if (status == B_OK) {
			_NewWindow(NULL, document, 0, file);
			continue;
		}
		// The copy stays where it is, for another try or by hand.
		BString text(B_TRANSLATE("Couldn't recover a document: %error%. "
			"The copy is kept in \"%path%\"."));
		text.ReplaceFirst("%error%", strerror(status));
		text.ReplaceFirst("%path%", file);
		BAlert* failed = new BAlert(B_TRANSLATE("Writan"), text,
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
		failed->Go();
	}
}


static void
add_attribute(BMessage& info, const char* name, const char* label,
	type_code type, bool editable, int32 width)
{
	info.AddString("attr:name", name);
	info.AddString("attr:public_name", label);
	info.AddInt32("attr:type", type);
	info.AddBool("attr:viewable", true);
	info.AddBool("attr:editable", editable);
	info.AddInt32("attr:width", width);
	info.AddInt32("attr:alignment", type == B_INT32_TYPE
		? B_ALIGN_RIGHT : B_ALIGN_LEFT);
	info.AddBool("attr:extra", false);
}


static void
document_attributes(BMessage& info)
{
	add_attribute(info, R5_DOCUMENT_ATTR_TITLE, B_TRANSLATE("Title"),
		B_STRING_TYPE, true, 200);
	add_attribute(info, R5_DOCUMENT_ATTR_AUTHOR, B_TRANSLATE("Author"),
		B_STRING_TYPE, true, 140);
	add_attribute(info, R5_DOCUMENT_ATTR_PAGES, B_TRANSLATE("Pages"),
		B_INT32_TYPE, false, 60);
	add_attribute(info, R5_DOCUMENT_ATTR_WORDS, B_TRANSLATE("Words"),
		B_INT32_TYPE, false, 70);
	add_attribute(info, R5_DOCUMENT_ATTR_LANGUAGE, B_TRANSLATE("Language"),
		B_STRING_TYPE, true, 80);
	add_attribute(info, R5_DOCUMENT_ATTR_STATUS, B_TRANSLATE("Status"),
		B_STRING_TYPE, true, 100);
}


static void
install_type(const char* type, const char* description,
	const char* extension, const char* sniffer, bool preferred)
{
	BMimeType mime(type);
	if (!mime.IsInstalled())
		mime.Install();
	char current[B_MIME_TYPE_LENGTH];
	if (mime.GetShortDescription(current) != B_OK)
		mime.SetShortDescription(description);
	BMessage extensions;
	if (mime.GetFileExtensions(&extensions) != B_OK
		|| !extensions.HasString("extensions")) {
		extensions.MakeEmpty();
		extensions.AddString("extensions", extension);
		mime.SetFileExtensions(&extensions);
	}
	if (sniffer != NULL) {
		BString rule;
		if (mime.GetSnifferRule(&rule) != B_OK || rule.Length() == 0)
			mime.SetSnifferRule(sniffer);
	}
	BMessage info;
	document_attributes(info);
	mime.SetAttrInfo(&info);
	if (preferred)
		mime.SetPreferredApp(WRITAN_SIGNATURE);
}


void
WritanApp::_InstallTypes()
{
	// Once: Writan's own types, and .rtf and .docx open in Writan. Plain text stays
	// with StyledEdit. A choice the person made later is kept.
	WritanPreferences preferences = writan_preferences();
	if (preferences.typesVersion >= kTypesVersion)
		return;
	install_type(R5_DOCUMENT_MIME_TYPE, B_TRANSLATE("R5 document"),
		R5_DOCUMENT_EXTENSION, "0.80 ('R5DC')", true);
	install_type(WRITAN_ODT_MIME, B_TRANSLATE("OpenDocument text"), "odt",
		"0.70 (\"PK\\003\\004\") [30] "
		"(\"mimetypeapplication/vnd.oasis.opendocument.text\")", true);
	install_type("text/rtf", B_TRANSLATE("Rich text"), "rtf", NULL, true);
	install_type(WRITAN_DOCX_MIME, B_TRANSLATE("Word document"), "docx",
		"0.50 (\"PK\\003\\004\") [0:8192] (\"word/document.xml\" | \"word/\")",
		true);
	writan_change_preferences([](WritanPreferences& preferences) {
		preferences.typesVersion = kTypesVersion;
	});
}


void
WritanApp::AboutRequested()
{
	BAppearanceKit::BAboutPanel* panel = new BAppearanceKit::BAboutPanel(
		B_TRANSLATE_SYSTEM_NAME("Writan"), WRITAN_SIGNATURE);
	panel->SetDescription(B_TRANSLATE("A native word processor."));
	panel->AddInfo(B_TRANSLATE("License"), "MIT");
	panel->AddInfo(B_TRANSLATE("Copyright"),
		"\xc2\xa9 2026 R5 Operating System Contributors");
	panel->AddInfo(B_TRANSLATE("Text shaping"), "HarfBuzz (MIT)");
	panel->AddInfo(B_TRANSLATE("Unicode text"), "ICU (Unicode License)");
	panel->AddInfo(B_TRANSLATE("OpenDocument and Word"),
		"pugixml, miniz (MIT)");
	panel->AddInfo(B_TRANSLATE("Dictionaries"),
		"SCOWL, OpenTaal, Grammalecte (MPL 2.0), hyph-utf8");
	panel->Show();
}


void
WritanApp::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case MSG_NEW:
			_NewWindow(NULL, NULL, 0);
			break;
		case MSG_NEW_FROM_TEMPLATE:
			(new TemplateWindow(BMessenger(this)))->Show();
			break;
		case MSG_TEMPLATE_CHOSEN:
		{
			// A new untitled document with the template's content.
			BDocument* document = NULL;
			entry_ref ref;
			uint32 format;
			if (message->FindRef("refs", &ref) == B_OK) {
				if (load_document(ref, &document, &format) != B_OK) {
					BAlert* alert = new BAlert(B_TRANSLATE("New from template"),
						B_TRANSLATE("Writan can't read this template."),
						B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL,
						B_STOP_ALERT);
					alert->Go(NULL);
					break;
				}
			} else
				document = make_template(message->GetInt32("template", 0));
			_NewWindow(NULL, document, 0);
			break;
		}
		case MSG_OPEN:
			if (fOpenPanel == NULL) {
				fOpenPanel = new BFilePanel(B_OPEN_PANEL, NULL, NULL, 0,
					true, NULL, document_ref_filter());
				// The first time in the person's Documents folder; after
				// that the panel keeps the folder it was in.
				BPath documents;
				if (r5_find_documents_directory(&documents) == B_OK)
					fOpenPanel->SetPanelDirectory(documents.Path());
			}
			fOpenPanel->Show();
			break;
		case MSG_SETTINGS:
			if (fSettings.LockTarget()) {
				// Locked: the window can't quit between finding it and
				// bringing it to the front.
				BLooper* looper = NULL;
				fSettings.Target(&looper);
				BWindow* window = dynamic_cast<BWindow*>(looper);
				BAppearanceKit::BSettingsWindow* settings
					= dynamic_cast<BAppearanceKit::BSettingsWindow*>(looper);
				if (settings != NULL && message->HasString("page"))
					settings->SelectPage(message->GetString("page", ""));
				if (window != NULL)
					window->Activate();
				if (looper != NULL)
					looper->Unlock();
			} else {
				WritanSettingsWindow* window = new WritanSettingsWindow();
				if (message->HasString("page"))
					window->SelectPage(message->GetString("page", ""));
				fSettings = BMessenger(window);
				window->Show();
			}
			break;
		case MSG_ABOUT:
			AboutRequested();
			break;
		case MSG_SETTINGS_CHANGED:
			for (int32 i = 0; BWindow* window = WindowAt(i); i++) {
				if (dynamic_cast<WritanWindow*>(window) != NULL)
					window->PostMessage(MSG_SETTINGS_CHANGED);
			}
			break;
		case kMsgWindowClosed:
			if (--fWindows <= 0)
				PostMessage(B_QUIT_REQUESTED);
			break;
		default:
			BApplication::MessageReceived(message);
			break;
	}
}


int
main()
{
	WritanApp app;
	app.Run();
	return 0;
}
