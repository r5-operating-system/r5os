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

#include "AddressTextControl.h"
#include "HtmlToText.h"
#include "Outbox.h"
#include "SendLaterWindow.h"
#include "Sendan.h"
#include "SendanPrefs.h"

#include <Alert.h>
#include <Application.h>
#include <Autolock.h>
#include <Beep.h>
#include <Bitmap.h>
#include <BitmapStream.h>
#include <Button.h>
#include <CardStrip.h>
#include <CardStripItem.h>
#include <Catalog.h>
#include <ChromeView.h>
#include <ControlLook.h>
#include <DataIO.h>
#include <DateFormat.h>
#include <DateTimeFormat.h>
#include <Directory.h>
#include <Entry.h>
#include <fs_attr.h>
#include <GroupView.h>
#include <MailComponent.h>
#include <Messenger.h>
#include <ObjectList.h>
#include <Path.h>
#include <E-mail.h>
#include <File.h>
#include <FilePanel.h>
#include <FindDirectory.h>
#include <FormatBar.h>
#include <LayoutBuilder.h>
#include <Locker.h>
#include <MailAttachment.h>
#include <MailContainer.h>
#include <MailDaemon.h>
#include <MailMessage.h>
#include <MailSettings.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageFilter.h>
#include <MessageRunner.h>
#include <MimeType.h>
#include <Node.h>
#include <NodeInfo.h>
#include <Note.h>
#include <PopUpMenu.h>
#include <PrintJob.h>
#include <R5Icons.h>
#include <RichTextView.h>
#include <ScrollView.h>
#include <SpaceLayoutItem.h>
#include <StringList.h>
#include <StringView.h>
#include <TextControl.h>
#include <TimeFormat.h>
#include <ToolButton.h>
#include <TranslationUtils.h>
#include <TranslatorFormats.h>
#include <TranslatorRoster.h>

#include <MailPrivate.h>
#include <StringForSize.h>

#include <algorithm>
#include <math.h>
#include <map>
#include <new>
#include <time.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <vector>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "ComposeWindow"


using BAppearanceKit::BCardStrip;
using BAppearanceKit::BCardStripItem;
using BAppearanceKit::BChromeView;
using BAppearanceKit::BFormatBar;
using BAppearanceKit::BNote;
using BAppearanceKit::BRichTextView;
using BAppearanceKit::BToolButton;


// Haiku Mail's drafts (MailSupport.cpp), so either program opens them.
static const char* kDraftPath = "mail/draft";
static const char* kDraftType = "text/x-vnd.Be-MailDraft";
// The formatted text of a draft, which Haiku Mail leaves alone.
static const char* kContentAttribute = "SENDAN:content";
// The files of the pictures in a draft's text.
static const char* kInlineAttribute = "SENDAN:inline";
// The attachments of a draft: a flattened BMessage with a "path" each. A
// path may hold a ':', which breaks Haiku Mail's MAIL:attachments, which
// is still written for Haiku Mail (code review L9, Dec 2026).
static const char* kAttachmentsAttribute = "SENDAN:attachments";
// The largest draft text that is opened (code review S12, Dec 2026).
static const off_t kMaxDraftSize = 32 * 1024 * 1024;

// How long Undo is offered after Send.
static const bigtime_t kUndoTime = 5000000;

enum {
	kMsgFieldChanged		= 'Cfch',
	kMsgLoadDone			= 'Cldd',
	kMsgAccountChosen		= 'Cacc',
	kMsgAttachmentSelected	= 'Cats',
	kMsgImagesChosen		= 'Cimg'
};


// Only pictures (and folders to find them) in the picture panel.
class ImageFilter : public BRefFilter {
public:
	virtual bool Filter(const entry_ref* ref, BNode* node,
		struct stat_beos* stat, const char* mimeType)
	{
		if (node->IsDirectory())
			return true;
		if (node->IsSymLink()) {
			BEntry entry(ref, true);
			if (entry.IsDirectory())
				return true;
			BNode target(&entry);
			char type[B_MIME_TYPE_LENGTH];
			return BNodeInfo(&target).GetType(type) == B_OK
				&& strncmp(type, "image/", 6) == 0;
		}
		return mimeType != NULL && strncmp(mimeType, "image/", 6) == 0;
	}
};


//! A picture file that Sendan can show in the text.
static bool
is_picture(const entry_ref& ref)
{
	BEntry entry(&ref, true);
	if (!entry.IsFile())
		return false;
	BFile file(&entry, B_READ_ONLY);
	char type[B_MIME_TYPE_LENGTH];
	if (BNodeInfo(&file).GetType(type) != B_OK
		|| strncmp(type, "image/", 6) != 0) {
		return false;
	}
	translator_info info;
	return BTranslatorRoster::Default()->Identify(&file, NULL, &info, 0, NULL,
		B_TRANSLATOR_BITMAP) == B_OK;
}


static float
unit()
{
	return be_plain_font->Size() / 12.0f;
}


static const char*
safe(const char* text)
{
	return text != NULL ? text : "";
}


//! Takes out CR, LF and NUL, so a value stays one header line.
static void
header_value(BString& value)
{
	value.RemoveAll("\r");
	value.RemoveAll("\n");
	// A BString may hold a NUL; the header ends there.
	value.Truncate(strlen(value.String()));
}


// Every picture a compose window put in its text while Sendan runs, as
// "cid" and "path": a picture copied or dragged to another window keeps
// its Content-ID, and that window finds its file here.
static BLocker sInlineLock("Sendan pictures");
static BMessage sInlineFiles;


static void
remember_inline(const char* cid, const char* path)
{
	BAutolock locker(sInlineLock);
	const char* found;
	for (int32 i = 0; sInlineFiles.FindString("cid", i, &found) == B_OK; i++) {
		if (strcmp(found, cid) == 0)
			return;
	}
	sInlineFiles.AddString("cid", cid);
	sInlineFiles.AddString("path", path);
}


//! The path in \a list ("cid" and "path") of the picture \a cid.
static const char*
inline_path(const BMessage& list, const char* cid)
{
	const char* found;
	for (int32 i = 0; list.FindString("cid", i, &found) == B_OK; i++) {
		if (strcmp(found, cid) == 0)
			return list.GetString("path", i, NULL);
	}
	return NULL;
}


/*!	Whether \a part is the part of the message that "cid:" and \a cid name
	(RFC 2392): its Content-ID is the same between "<" and ">".
*/
static bool
is_part(BMailAttachment* part, const BString& cid)
{
	BString id(part->HeaderField("Content-Id"));
	id.Trim();
	if (id.StartsWith("<") && id.EndsWith(">")) {
		id.Truncate(id.Length() - 1);
		id.Remove(0, 1);
	}
	return !id.IsEmpty() && id == cid;
}


//! Delete and Backspace on a card remove that attachment.
static filter_result
attachment_key_filter(BMessage* message, BHandler** target,
	BMessageFilter* filter)
{
	const char* bytes;
	if (message->FindString("bytes", &bytes) == B_OK
		&& (bytes[0] == B_DELETE || bytes[0] == B_BACKSPACE)) {
		BLooper* looper = filter->Looper();
		if (looper != NULL)
			looper->PostMessage(kMsgRemoveAttachment);
		return B_SKIP_MESSAGE;
	}
	(void)target;
	return B_DISPATCH_MESSAGE;
}


void
sendan_say_no_account(const char* title)
{
	BAlert* alert = new BAlert(title,
		B_TRANSLATE("There is no mail account to send from yet. Add one "
			"in Accounts" B_UTF8_ELLIPSIS),
		B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	alert->Go(NULL);
}


ComposeWindow::ComposeWindow()
	:
	BWindow(BRect(0, 0, 769, 559), B_TRANSLATE("New message"),
		B_DOCUMENT_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS
			| B_ASYNCHRONOUS_CONTROLS),
	fAttachmentRefs(4),
	fAccount(-1),
	fHasDraft(false),
	fOriginalWhat(0),
	fChanged(false),
	fSent(false)
{
	_Init();
	BString signature;
	const BString& name = sendan_prefs().signature;
	if (!name.IsEmpty()
		&& sendan_find_signature(name.String(), &signature) == B_OK) {
		BString text;
		text << "\n\n-- \n" << signature;
		fText->SetText(text.String());
		fText->Select(0, 0);
	}
	fTo->MakeFocus(true);
	// After the notices of filling the window.
	PostMessage(kMsgLoadDone);
}


ComposeWindow::ComposeWindow(const entry_ref& draft)
	:
	BWindow(BRect(0, 0, 769, 559), B_TRANSLATE("New message"),
		B_DOCUMENT_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS
			| B_ASYNCHRONOUS_CONTROLS),
	fAttachmentRefs(4),
	fAccount(-1),
	fHasDraft(false),
	fOriginalWhat(0),
	fChanged(false),
	fSent(false)
{
	_Init();
	_LoadDraft(draft);
	fText->MakeFocus(true);
	PostMessage(kMsgLoadDone);
}


ComposeWindow::ComposeWindow(const entry_ref& original, uint32 what)
	:
	BWindow(BRect(0, 0, 769, 559), B_TRANSLATE("New message"),
		B_DOCUMENT_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS
			| B_ASYNCHRONOUS_CONTROLS),
	fAttachmentRefs(4),
	fAccount(-1),
	fHasDraft(false),
	fOriginalWhat(0),
	fChanged(false),
	fSent(false)
{
	_Init();
	_LoadOriginal(original, what);
	if (what == kMsgForward)
		fTo->MakeFocus(true);
	else
		fText->MakeFocus(true);
	PostMessage(kMsgLoadDone);
}


ComposeWindow::~ComposeWindow()
{
	delete fSendRunner;
	delete fPending;
	delete fFilePanel;
	if (fImagePanel != NULL) {
		delete fImagePanel->RefFilter();
		delete fImagePanel;
	}
}


void
ComposeWindow::_Init()
{
	fSendRunner = NULL;
	fPending = NULL;
	fSendAt = 0;
	fQueued = false;
	fQueuedAccount = -1;
	fSendLaterMenu = NULL;
	fFilePanel = NULL;
	fImagePanel = NULL;
	fSaveItem = NULL;
	fReadReceiptItem = NULL;
	fRemoveAttachmentItem = NULL;
	float u = unit();

	fText = new BRichTextView("text");
	fText->SetInsets(roundf(16 * u), roundf(12 * u), roundf(16 * u),
		roundf(12 * u));
	rgb_color textColor = ui_color(B_DOCUMENT_TEXT_COLOR);
	fText->SetFontAndColor(be_plain_font, B_FONT_ALL, &textColor);
	BScrollView* scroll = new BScrollView("scroll", fText, 0, false, true,
		B_NO_BORDER);

	fFormatBar = new BFormatBar("format", fText);
	// Off until the program says that it can put a picture in the text.
	fFormatBar->SetItemEnabled(BAppearanceKit::B_FORMAT_IMAGE, true);
	BChromeView* formatting = new BChromeView("formatting", B_HORIZONTAL,
		0, BAppearanceKit::B_CHROME_EDGE_BOTTOM);
	formatting->AddChild(fFormatBar);

	fAttachments = new BCardStrip("attachments",
		new BMessage(kMsgAttachmentSelected));
	fAttachments->SetEndAction(B_TRANSLATE("Add attachment" B_UTF8_ELLIPSIS),
		new BMessage(kMsgAddAttachment));
	fAttachments->SetTarget(this);
	fAttachments->AddFilter(new BMessageFilter(B_KEY_DOWN,
		attachment_key_filter));

	// Shown while the message waits to be sent.
	fUndoNote = new BNote(B_TRANSLATE(
		"Your message is sent in a few seconds."));
	BButton* undo = new BButton("undo", B_TRANSLATE("Undo"),
		new BMessage(kMsgUndoSend));
	fUndoBar = new BGroupView("undo bar", B_HORIZONTAL, roundf(8 * u));
	BLayoutBuilder::Group<>(fUndoBar)
		.SetInsets(roundf(14 * u), roundf(8 * u))
		.Add(fUndoNote, 1)
		.Add(undo);
	fUndoBar->Hide();

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(_BuildMenu())
		.Add(_BuildToolBar())
		.Add(_BuildHeader())
		.Add(fUndoBar)
		.Add(formatting)
		.Add(scroll, 1)
		.Add(fAttachments);

	fText->StartWatching(this, BAppearanceKit::B_RICH_TEXT_CHANGED);
	_FillAccounts();
	_ApplyPrefs();
	_SetMoreFields(false);

	ResizeTo(roundf(770 * u) - 1, roundf(560 * u) - 1);
	CenterOnScreen();
	_UpdateActions();
}


BView*
ComposeWindow::_BuildMenu()
{
	// Haiku Mail's menus for a new message (MailWindow.cpp).
	BMenuBar* menuBar = new BAppearanceKit::BChromeMenuBar("menu");
	BMenuItem* item;

	BMenu* menu = new BMenu(B_TRANSLATE("File"));
	menu->AddItem(new BMenuItem(B_TRANSLATE("New message"),
		new BMessage(kMsgNew), 'N'));
	menu->AddSeparatorItem();
	menu->AddItem(fSaveItem = new BMenuItem(B_TRANSLATE("Save as draft"),
		new BMessage(kMsgSaveDraft), 'S'));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Print" B_UTF8_ELLIPSIS),
		new BMessage(kMsgPrint), 'P'));
	menu->AddSeparatorItem();
	menu->AddItem(item = new BMenuItem(B_TRANSLATE("Settings" B_UTF8_ELLIPSIS),
		new BMessage(kMsgSettings), ','));
	item->SetTarget(be_app);
	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem(B_TRANSLATE("Close"),
		new BMessage(B_QUIT_REQUESTED), 'W'));
	menuBar->AddItem(menu);

	menu = new BMenu(B_TRANSLATE("Edit"));
	struct {
		const char*	label;
		uint32		what;
		char		shortcut;
	} edits[] = {
		{ B_TRANSLATE("Undo"), B_UNDO, 'Z' },
		{ NULL, 0, 0 },
		{ B_TRANSLATE("Cut"), B_CUT, 'X' },
		{ B_TRANSLATE("Copy"), B_COPY, 'C' },
		{ B_TRANSLATE("Paste"), B_PASTE, 'V' },
		{ NULL, 0, 0 },
		{ B_TRANSLATE("Select all"), B_SELECT_ALL, 'A' }
	};
	for (size_t i = 0; i < sizeof(edits) / sizeof(edits[0]); i++) {
		if (edits[i].label == NULL) {
			menu->AddSeparatorItem();
			continue;
		}
		menu->AddItem(item = new BMenuItem(edits[i].label,
			new BMessage(edits[i].what), edits[i].shortcut));
		item->SetTarget(NULL, this);
	}
	menuBar->AddItem(menu);

	menu = new BMenu(B_TRANSLATE("Message"));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Send now"),
		new BMessage(kMsgSend), 'M'));
	// Send later (docs/design/MAIL.md, decision 28).
	fSendLaterMenu = new BMenu(B_TRANSLATE("Send later"));
	_AddSendLaterItems(fSendLaterMenu);
	menu->AddItem(fSendLaterMenu);
	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem(B_TRANSLATE("Add attachment" B_UTF8_ELLIPSIS),
		new BMessage(kMsgAddAttachment), 'E'));
	menu->AddItem(fRemoveAttachmentItem = new BMenuItem(
		B_TRANSLATE("Remove attachment"), new BMessage(kMsgRemoveAttachment)));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Insert signature" B_UTF8_ELLIPSIS),
		new BMessage(kMsgSignatureMenu)));
	menu->AddSeparatorItem();
	menu->AddItem(fReadReceiptItem = new BMenuItem(
		B_TRANSLATE("Ask for a read receipt"), new BMessage(kMsgReadReceipt)));
	menuBar->AddItem(menu);
	return menuBar;
}


BView*
ComposeWindow::_BuildToolBar()
{
	// Haiku Mail's toolbar for a new message (TMailWindow::BuildToolBar()),
	// its icons and its labels, from libr5ui's chrome as in the main
	// window.
	float u = unit();
	float side = be_control_look->ComposeIconSize(22).Width() + 1;
	fToolBar = new BChromeView("toolbar", B_HORIZONTAL, roundf(2 * u),
		BAppearanceKit::B_CHROME_EDGE_BOTTOM);
	fToolBar->GroupLayout()->SetInsets(roundf(6 * u), roundf(3 * u),
		roundf(6 * u), roundf(3 * u));
	_AddToolButton(kMsgNew, kIconNew, B_TRANSLATE("New"),
		B_TRANSLATE("Write a new message"), side);
	fToolBar->AddChild(new BAppearanceKit::BToolSeparator);
	_AddToolButton(kMsgSend, kIconSend, B_TRANSLATE("Send"),
		B_TRANSLATE("Send the message"), side);
	// The menu beside Send: Send now, or later (decision 28).
	BToolButton* later = new BToolButton("send later", R5_GLYPH_CLOCK,
		new BMessage(kMsgSendLaterMenu));
	later->SetToolTip(B_TRANSLATE("Send later"));
	fToolBar->AddChild(later);
	fToolButtons[kMsgSendLaterMenu] = later;
	_AddToolButton(kMsgSignatureMenu, kIconSignature, B_TRANSLATE("Signature"),
		B_TRANSLATE("Insert a signature"), side);
	_AddToolButton(kMsgSaveDraft, kIconSave, B_TRANSLATE("Save"),
		B_TRANSLATE("Save as a draft"), side);
	_AddToolButton(kMsgPrint, kIconPrint, B_TRANSLATE("Print"),
		B_TRANSLATE("Print the message"), side);
	_AddToolButton(kMsgDiscard, kIconTrash, B_TRANSLATE("Trash"),
		B_TRANSLATE("Throw the message away"), side);
	fToolBar->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
	return fToolBar;
}


void
ComposeWindow::_AddToolButton(uint32 command, int32 iconId, const char* label,
	const char* tip, float side)
{
	BToolButton* button = new BToolButton(label, label,
		new BMessage(command));
	BBitmap* icon = sendan_mail_icon(iconId, side);
	button->SetIcon(icon, B_CREATE_DISABLED_ICON_BITMAPS);
	delete icon;
	button->SetToolTip(tip);
	fToolBar->AddChild(button);
	fToolButtons[command] = button;
}


BView*
ComposeWindow::_BuildHeader()
{
	// To and Subject; From, Cc and Bcc behind "Cc, Bcc" (owner, 9 Dec).
	// The labels are right-aligned before their fields (docs/STYLE.md).
	float u = unit();
	const char* labels[] = { B_TRANSLATE("From:"), B_TRANSLATE("To:"),
		B_TRANSLATE("Cc:"), B_TRANSLATE("Bcc:"), B_TRANSLATE("Subject:") };
	fLabelWidth = 0;
	for (size_t i = 0; i < sizeof(labels) / sizeof(labels[0]); i++)
		fLabelWidth = std::max(fLabelWidth, be_plain_font->StringWidth(
			labels[i]));
	fLabelWidth = ceilf(fLabelWidth) + 2;

	fFrom = new BMenuField("from", NULL, new BPopUpMenu(
		B_TRANSLATE("Default account")));
	fTo = new AddressTextControl("to", NULL);
	fCc = new AddressTextControl("cc", NULL);
	fBcc = new AddressTextControl("bcc", NULL);
	fTo->SetModificationMessage(new BMessage(kMsgFieldChanged));
	fCc->SetModificationMessage(new BMessage(kMsgFieldChanged));
	fBcc->SetModificationMessage(new BMessage(kMsgFieldChanged));
	fSubject = new BTextControl("subject", NULL, "", NULL);
	fSubject->SetModificationMessage(new BMessage(kMsgFieldChanged));
	fMoreButton = new BToolButton("more", B_TRANSLATE("Cc, Bcc"),
		new BMessage(kMsgShowMoreFields));
	fMoreButton->SetToggle(true);
	fMoreButton->SetToolTip(B_TRANSLATE("From, Cc and Bcc"));

	fFromRow = _FieldRow(labels[0], fFrom);
	BView* toRow = _FieldRow(labels[1], fTo, fMoreButton);
	fCcRow = _FieldRow(labels[2], fCc);
	fBccRow = _FieldRow(labels[3], fBcc);
	BView* subjectRow = _FieldRow(labels[4], fSubject);

	BChromeView* header = new BChromeView("header", B_VERTICAL,
		roundf(6 * u), BAppearanceKit::B_CHROME_EDGE_BOTTOM);
	BLayoutBuilder::Group<>(header)
		.SetInsets(roundf(14 * u), roundf(10 * u), roundf(14 * u),
			roundf(8 * u))
		.Add(fFromRow)
		.Add(toRow)
		.Add(fCcRow)
		.Add(fBccRow)
		.Add(subjectRow);
	return header;
}


BView*
ComposeWindow::_FieldRow(const char* label, BView* field, BView* extra)
{
	BStringView* text = new BStringView(NULL, label);
	text->SetAlignment(B_ALIGN_RIGHT);
	text->SetExplicitMinSize(BSize(fLabelWidth, B_SIZE_UNSET));
	text->SetExplicitMaxSize(BSize(fLabelWidth, B_SIZE_UNSET));
	BGroupView* row = new BGroupView(B_HORIZONTAL, roundf(8 * unit()));
	row->GroupLayout()->AddView(text);
	row->GroupLayout()->AddView(field, 1);
	if (extra != NULL)
		row->GroupLayout()->AddView(extra);
	return row;
}


void
ComposeWindow::_FillAccounts()
{
	BMenu* menu = fFrom->Menu();
	while (BMenuItem* item = menu->RemoveItem((int32)0))
		delete item;

	BMailAccounts accounts;
	for (int32 i = 0; i < accounts.CountAccounts(); i++) {
		BMailAccountSettings* account = accounts.AccountAt(i);
		if (!sendan_can_send(account))
			continue;
		BString label;
		label << account->Name() << "  \xC2\xB7  " << account->ReturnAddress();
		BMessage* message = new BMessage(kMsgAccountChosen);
		message->AddInt32("id", account->AccountID());
		BMenuItem* item = new BMenuItem(label.String(), message);
		item->SetTarget(this);
		menu->AddItem(item);
	}
	// The account chosen in this window, the one of Settings, or the
	// default: one of them is always marked, and is the one that sends.
	const int32 wanted[] = { fAccount, sendan_prefs().sendFrom,
		BMailSettings().DefaultOutboundAccount() };
	fAccount = -1;
	for (size_t i = 0; i < B_COUNT_OF(wanted) && fAccount < 0; i++) {
		if (wanted[i] >= 0)
			_SelectAccount(wanted[i]);
	}
}


void
ComposeWindow::_SelectAccount(int32 id)
{
	BMenu* menu = fFrom->Menu();
	for (int32 i = 0; BMenuItem* item = menu->ItemAt(i); i++) {
		if (item->Message() != NULL
			&& item->Message()->GetInt32("id", -2) == id) {
			item->SetMarked(true);
			fAccount = id;
			return;
		}
	}
}


void
ComposeWindow::_SetMoreFields(bool visible)
{
	BView* rows[] = { fFromRow, fCcRow, fBccRow };
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		if (visible && rows[i]->IsHidden(rows[i]))
			rows[i]->Show();
		else if (!visible && !rows[i]->IsHidden(rows[i]))
			rows[i]->Hide();
	}
	fMoreButton->SetValue(visible ? B_CONTROL_ON : B_CONTROL_OFF);
}


void
ComposeWindow::_ApplyPrefs()
{
	fText->SetSpellChecking(sendan_prefs().spellCheck);
	sendan_apply_toolbar(fToolBar);
}


void
ComposeWindow::_UpdateTitle()
{
	const char* subject = fSubject->Text();
	SetTitle(subject != NULL && subject[0] != '\0' ? subject
		: B_TRANSLATE("New message"));
}


void
ComposeWindow::_UpdateActions()
{
	bool waiting = fPending != NULL;
	std::map<uint32, BToolButton*>::iterator found;
	for (found = fToolButtons.begin(); found != fToolButtons.end(); found++) {
		bool enabled = !waiting;
		if (found->first == kMsgSaveDraft)
			enabled = !waiting && fChanged;
		found->second->SetEnabled(enabled);
	}
	bool selected = fAttachments->CurrentSelection() >= 0;
	if (fRemoveAttachmentItem != NULL)
		fRemoveAttachmentItem->SetEnabled(selected && !waiting);
	if (fSaveItem != NULL)
		fSaveItem->SetEnabled(fChanged && !waiting);
}


void
ComposeWindow::_SetChanged(bool changed)
{
	if (fChanged == changed)
		return;
	fChanged = changed;
	_UpdateActions();
}


// #pragma mark - Loading


void
ComposeWindow::_LoadDraft(const entry_ref& ref)
{
	BFile file(&ref, B_READ_ONLY);
	if (file.InitCheck() != B_OK)
		return;
	// A file too large for a draft is not opened as one: saving would
	// replace it with a part of it.
	off_t size = 0;
	if (file.GetSize(&size) != B_OK || size > kMaxDraftSize) {
		BAlert* alert = new BAlert(B_TRANSLATE("Open draft"),
			B_TRANSLATE("This draft is too large to open."),
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go(NULL);
		return;
	}
	fDraftRef = ref;
	fHasDraft = true;

	BString string;
	if (file.ReadAttrString(B_MAIL_ATTR_TO, &string) == B_OK)
		fTo->SetText(string.String());
	if (file.ReadAttrString(B_MAIL_ATTR_SUBJECT, &string) == B_OK)
		fSubject->SetText(string.String());
	bool more = false;
	if (file.ReadAttrString(B_MAIL_ATTR_CC, &string) == B_OK) {
		fCc->SetText(string.String());
		more = more || string.Length() > 0;
	}
	if (file.ReadAttrString(B_MAIL_ATTR_BCC, &string) == B_OK) {
		fBcc->SetText(string.String());
		more = more || string.Length() > 0;
	}
	if (file.ReadAttrString(B_MAIL_ATTR_ACCOUNT, &string) == B_OK) {
		BMailAccounts accounts;
		BMailAccountSettings* account = accounts.AccountByName(string.String());
		if (account != NULL)
			_SelectAccount(account->AccountID());
	}
	_SetMoreFields(more);

	// The formatted text when Sendan saved it and Haiku Mail has not
	// changed the draft since; otherwise the text of the file, as Haiku
	// Mail keeps it.
	BString plain;
	if (size > 0) {
		char* text = plain.LockBuffer(size);
		ssize_t read = text != NULL ? file.ReadAt(0, text, size) : -1;
		plain.UnlockBuffer(read > 0 ? read : 0);
	}
	attr_info info;
	bool loaded = false;
	if (file.GetAttrInfo(kContentAttribute, &info) == B_OK
		&& info.size > 0 && info.size < 64 * 1024 * 1024) {
		char* buffer = new(std::nothrow) char[info.size];
		BMessage content;
		BString saved;
		if (buffer != NULL
			&& file.ReadAttr(kContentAttribute, B_MESSAGE_TYPE, 0, buffer,
				info.size) == info.size
			&& content.Unflatten(buffer, info.size) == B_OK
			&& fText->SetContent(&content) == B_OK
			&& fText->GetPlainText(&saved) == B_OK && saved == plain) {
			loaded = true;
		}
		delete[] buffer;
	}
	if (!loaded)
		fText->SetText(plain.String(), plain.Length());
	else if (file.GetAttrInfo(kInlineAttribute, &info) == B_OK
		&& info.size > 0 && info.size < 1024 * 1024) {
		char* buffer = new(std::nothrow) char[info.size];
		if (buffer != NULL
			&& file.ReadAttr(kInlineAttribute, B_MESSAGE_TYPE, 0, buffer,
				info.size) == info.size
			&& fInline.Unflatten(buffer, info.size) == B_OK) {
			const char* cid;
			for (int32 i = 0; fInline.FindString("cid", i, &cid) == B_OK;
					i++) {
				remember_inline(cid, fInline.GetString("path", i, ""));
			}
		}
		delete[] buffer;
	}

	BStringList paths;
	BMessage attachments;
	if (file.GetAttrInfo(kAttachmentsAttribute, &info) == B_OK
		&& info.size > 0 && info.size < 1024 * 1024) {
		char* buffer = new(std::nothrow) char[info.size];
		if (buffer != NULL
			&& file.ReadAttr(kAttachmentsAttribute, B_MESSAGE_TYPE, 0, buffer,
				info.size) == info.size
			&& attachments.Unflatten(buffer, info.size) == B_OK) {
			const char* path;
			for (int32 i = 0; attachments.FindString("path", i, &path) == B_OK;
					i++) {
				paths.Add(path);
			}
		}
		delete[] buffer;
	} else if (file.ReadAttrString("MAIL:attachments", &string) == B_OK)
		string.Split(":", false, paths);
	for (int32 i = 0; i < paths.CountStrings(); i++) {
		BEntry entry(paths.StringAt(i).String(), true);
		entry_ref attachment;
		if (entry.Exists() && entry.GetRef(&attachment) == B_OK)
			_AddAttachment(attachment);
	}
	fText->Select(0, 0);
	_UpdateTitle();
}


void
ComposeWindow::_LoadOriginal(const entry_ref& ref, uint32 what)
{
	BEmailMessage original(&ref);
	if (original.InitCheck() != B_OK)
		return;
	fOriginalRef = ref;
	fOriginalWhat = what;
	const SendanPrefs& prefs = sendan_prefs();

	// The text of the original, an HTML message as its text.
	BString text;
	BTextMailComponent* body = original.Body();
	BMimeType bodyType;
	const char* bodyText = safe(original.BodyText());
	if (body != NULL && body->MIMEType(&bodyType) == B_OK
		&& bodyType == "text/html")
		text = sendan_html_to_text(bodyText);
	else
		text = bodyText;

	// The pictures in the text of the original, which only its HTML has a
	// place for. An original without them keeps its plain text.
	BObjectList<BMailAttachment> parts(8);
	BTextMailComponent* html = NULL;
	sendan_get_attachments(original, parts, &html);
	BStringList pictures;
	if (html != NULL) {
		BString marked = sendan_html_to_text(html->Text(), &pictures);
		bool found = false;
		for (int32 i = 0; !found && i < pictures.CountStrings(); i++) {
			for (int32 j = 0; !found && j < parts.CountItems(); j++)
				found = is_part(parts.ItemAt(j), pictures.StringAt(i));
		}
		if (found)
			text = marked;
		else
			pictures.MakeEmpty();
	}
	// Where the text of the original starts in this one.
	int32 originalStart = 0;

	BString signature;
	if (!prefs.signature.IsEmpty()
		&& sendan_find_signature(prefs.signature.String(), &signature) == B_OK) {
		signature.Prepend("\n\n-- \n");
	}

	BString content;
	if (what == kMsgForward) {
		BEmailMessage* forward = original.ForwardMessage(prefs.replyFromMail,
			false);
		if (forward != NULL) {
			fSubject->SetText(safe(forward->Subject()));
			if (prefs.replyFromMail && forward->Account() >= 0)
				_SelectAccount(forward->Account());
			delete forward;
		}
		content << "\n" << signature << "\n\n"
			<< B_TRANSLATE("Forwarded message") << "\n"
			<< B_TRANSLATE("From:") << " " << safe(original.From()) << "\n";
		BString date(safe(original.HeaderField("Date")));
		if (date.Length() > 0)
			content << B_TRANSLATE("Date:") << " " << date << "\n";
		content << B_TRANSLATE("Subject:") << " " << safe(original.Subject())
			<< "\n" << B_TRANSLATE("To:") << " " << safe(original.To())
			<< "\n\n";
		originalStart = content.Length();
		content << text;
	} else {
		BEmailMessage* reply = original.ReplyMessage(what == kMsgReplyAll
			? B_MAIL_REPLY_TO_ALL : B_MAIL_REPLY_TO, prefs.replyFromMail,
			NULL);
		if (reply != NULL) {
			fTo->SetText(safe(reply->To()));
			if (reply->CC() != NULL && reply->CC()[0] != '\0') {
				fCc->SetText(reply->CC());
				_SetMoreFields(true);
			}
			fSubject->SetText(safe(reply->Subject()));
			if (prefs.replyFromMail && reply->Account() >= 0)
				_SelectAccount(reply->Account());
			delete reply;
		}

		// Threading: the original's ID, after its own references.
		BString messageID(safe(original.HeaderField("Message-Id")));
		if (messageID.Length() > 0) {
			fInReplyTo = messageID;
			fReferences = safe(original.HeaderField("References"));
			if (fReferences.Length() > 0)
				fReferences << ' ';
			fReferences << messageID;
		}

		// The reply line, with Haiku Mail's codes, filled in one pass: a
		// name with "%d" or "\n" in it stays as it is (code review W7).
		BString name;
		if (original.GetName(&name) != B_OK || name.Length() == 0)
			name = safe(original.From());
		BString date(safe(original.HeaderField("Date")));
		const char* codes[] = { "%n", "%e", "%d", "\\n" };
		const char* values[] = { name.String(), safe(original.From()),
			date.String(), "\n" };
		BString line = sendan_fill_codes(prefs.replyLine.String(), 4, codes,
			values);

		content << "\n" << signature << "\n\n" << line << "\n";
		originalStart = content.Length();
		int32 start = 0;
		while (start < text.Length()) {
			int32 end = text.FindFirst('\n', start);
			if (end < 0)
				end = text.Length();
			BString quoted(text.String() + start, end - start);
			content << (quoted.StartsWith(">") ? ">" : "> ") << quoted
				<< "\n";
			start = end + 1;
		}
	}
	fText->SetText(content.String());
	_InsertOriginalPictures(originalStart, pictures, parts);
	if (what == kMsgForward) {
		// The other attachments of the original go with it, as files of
		// their own so each can be removed. One part is decoded at a time,
		// and the walk had a depth and a number of parts (code review S10).
		for (int32 index = 0; index < parts.CountItems(); index++) {
			entry_ref kept;
			if (_KeepPart(parts.ItemAt(index), &kept) == B_OK)
				_AddAttachment(kept);
		}
	}
	fText->Select(0, 0);
	fText->ScrollToOffset(0);
	_UpdateTitle();
}


/*!	Puts the pictures of the original where its text has a mark for them,
	from \a from on, in the order of \a pictures (their Content-IDs). They are
	pictures in the text like those of the picture button, but get no card: a
	reply does not send a picture that is no longer in its text. A part that
	is now in the text leaves \a parts.
*/
void
ComposeWindow::_InsertOriginalPictures(int32 from,
	const BStringList& pictures, BObjectList<BMailAttachment>& parts)
{
	if (pictures.IsEmpty())
		return;
	struct Picture {
		BBitmap*	bitmap;
		BString		source;
		BString		name;
	};
	std::map<BString, Picture> known;
	BString text(fText->Text());
	const int32 markLength = strlen(SENDAN_PICTURE_MARK);
	std::vector<int32> marks;
	for (int32 at = from; (at = text.FindFirst(SENDAN_PICTURE_MARK, at)) >= 0;
			at += markLength) {
		marks.push_back(at);
	}

	// From the last one back, so the marks before it stay where they are.
	for (int32 i = (int32)marks.size() - 1; i >= 0; i--) {
		BString cid = pictures.StringAt(i);
		if (known.count(cid) == 0) {
			Picture picture;
			picture.bitmap = NULL;
			for (int32 j = 0; j < parts.CountItems(); j++) {
				BMailAttachment* part = parts.ItemAt(j);
				entry_ref ref;
				if (!is_part(part, cid))
					continue;
				if (_KeepPart(part, &ref) != B_OK)
					break;
				BPath path(&ref);
				picture.bitmap = BTranslationUtils::GetBitmap(&ref);
				if (picture.bitmap == NULL) {
					// Not a picture R5 can show: it stays an attachment.
					BEntry(&ref).Remove();
					break;
				}
				// Some mail programs send every part as plain data; a reader
				// shows a picture in the text only as image/...
				char type[B_MIME_TYPE_LENGTH] = "";
				BNode node(&ref);
				BMimeType guessed;
				if ((BNodeInfo(&node).GetType(type) != B_OK
						|| strncmp(type, "image/", 6) != 0)
					&& BMimeType::GuessMimeType(&ref, &guessed) == B_OK) {
					BNodeInfo(&node).SetType(guessed.Type());
				}
				picture.source << "cid:" << _InlineID(path.Path());
				picture.name = ref.name;
				parts.RemoveItemAt(j);
				break;
			}
			known[cid] = picture;
		}
		const Picture& picture = known[cid];
		fText->Select(marks[i], marks[i] + markLength);
		if (picture.bitmap == NULL || fText->InsertImage(picture.bitmap,
				picture.source.String(), picture.name.String()) != B_OK) {
			fText->Delete(marks[i], marks[i] + markLength);
		}
	}
	std::map<BString, Picture>::iterator it;
	for (it = known.begin(); it != known.end(); it++)
		delete it->second.bitmap;
}


//! The decoded \a part of the original as a file of this window's own.
status_t
ComposeWindow::_KeepPart(BMailAttachment* part, entry_ref* ref)
{
	char name[B_FILE_NAME_LENGTH] = "";
	if (part->FileName(name) != B_OK || name[0] == '\0')
		strlcpy(name, B_TRANSLATE("Attachment"), sizeof(name));
	BMallocIO data;
	status_t status = part->GetDecodedData(&data);
	if (status == B_OK)
		status = _KeepAttachment(name, &data, ref);
	if (status != B_OK)
		return status;
	BMimeType type;
	if (part->MIMEType(&type) == B_OK) {
		BNode node(ref);
		BNodeInfo(&node).SetType(type.Type());
	}
	return B_OK;
}


status_t
ComposeWindow::_KeepAttachment(const char* name, BPositionIO* data,
	entry_ref* ref)
{
	// A folder of this window's own in the cache, gone when the window
	// closes, unless a draft refers to it.
	if (fTemporaryFolder.InitCheck() != B_OK) {
		static int32 sCount = 0;
		BPath path;
		status_t status = find_directory(B_USER_CACHE_DIRECTORY, &path,
			true);
		if (status != B_OK)
			return status;
		BString folder;
		folder << "Sendan/attachments-" << (int32)getpid() << "-"
			<< atomic_add(&sCount, 1);
		path.Append(folder.String());
		status = create_directory(path.Path(), 0700);
		if (status != B_OK)
			return status;
		fTemporaryFolder = path;
	}
	// Every part keeps its own file: two parts with the same name, or
	// several without one, got the same file before and only the last
	// one was sent. A name the mail chose is never a path.
	BString baseName(name);
	baseName.ReplaceAll('/', '-');
	baseName.Truncate(B_FILE_NAME_LENGTH - 16);
	if (baseName.IsEmpty() || baseName == "." || baseName == "..")
		baseName = B_TRANSLATE("Attachment");

	BDirectory folder(fTemporaryFolder.Path());
	status_t status = folder.InitCheck();
	if (status != B_OK)
		return status;
	BFile file;
	BString fileName(baseName);
	for (int32 i = 2; ; i++) {
		status = sendan_create_private_file(folder, fileName.String(), &file);
		if (status != B_FILE_EXISTS)
			break;
		fileName = baseName;
		fileName << ' ' << i;
	}
	if (status != B_OK)
		return status;

	BEntry entry(&folder, fileName.String());
	data->Seek(0, SEEK_SET);
	char buffer[16384];
	ssize_t read;
	while ((read = data->Read(buffer, sizeof(buffer))) > 0) {
		if (file.Write(buffer, read) != read) {
			entry.Remove();
			return B_IO_ERROR;
		}
	}
	return entry.GetRef(ref);
}


void
ComposeWindow::_RemoveTemporaryFiles()
{
	if (fTemporaryFolder.InitCheck() != B_OK)
		return;
	BDirectory folder(fTemporaryFolder.Path());
	BEntry entry;
	while (folder.GetNextEntry(&entry) == B_OK)
		entry.Remove();
	BEntry(fTemporaryFolder.Path()).Remove();
	fTemporaryFolder.Unset();
}


// #pragma mark - Fields from outside


void
ComposeWindow::SetFields(const char* to, const char* cc, const char* bcc,
	const char* subject, const char* body)
{
	if (to != NULL)
		fTo->SetText(to);
	if (cc != NULL)
		fCc->SetText(cc);
	if (bcc != NULL)
		fBcc->SetText(bcc);
	if ((cc != NULL && cc[0] != '\0') || (bcc != NULL && bcc[0] != '\0'))
		_SetMoreFields(true);
	if (subject != NULL)
		fSubject->SetText(subject);
	if (body != NULL && body[0] != '\0') {
		fText->Insert(0, body, strlen(body));
		fText->Select(0, 0);
	}
	_UpdateTitle();
	if (to != NULL && to[0] != '\0')
		fText->MakeFocus(true);
}


void
ComposeWindow::AddAttachments(const BMessage* message)
{
	entry_ref ref;
	for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++)
		_AddAttachment(ref);
}


// #pragma mark - Attachments


/*!	Files dropped on the window. A picture dropped on the text goes into the
	text at that place, like one of the picture button; every other file, and
	a picture dropped next to the text, is an attachment.
*/
void
ComposeWindow::_FilesDropped(const BMessage* message)
{
	BPoint where = fText->ConvertFromScreen(message->DropPoint());
	if (!fText->Bounds().Contains(where)) {
		AddAttachments(message);
		return;
	}
	BMessage pictures;
	BMessage others;
	entry_ref ref;
	for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++)
		(is_picture(ref) ? pictures : others).AddRef("refs", &ref);
	if (!pictures.IsEmpty()) {
		int32 offset = fText->OffsetAt(where);
		fText->Select(offset, offset);
		_InsertImages(&pictures);
	}
	AddAttachments(&others);
}


void
ComposeWindow::_AddAttachment(const entry_ref& ref)
{
	BEntry entry(&ref, true);
	entry_ref resolved;
	if (!entry.IsFile() || entry.GetRef(&resolved) != B_OK)
		return;
	for (int32 i = 0; i < fAttachmentRefs.CountItems(); i++) {
		if (*fAttachmentRefs.ItemAt(i) == resolved)
			return;
	}

	off_t size = 0;
	entry.GetSize(&size);
	char sizeText[64];
	string_for_size(size, sizeText, sizeof(sizeText));
	BPath path;
	entry.GetPath(&path);
	float side = fAttachments->PictureSize().Width();
	BBitmap* picture = r5_file_thumbnail_bitmap(path.Path(), side);
	if (picture == NULL)
		picture = r5_file_icon_bitmap(path.Path(), side);
	BCardStripItem* item = new BCardStripItem(resolved.name, sizeText,
		picture);
	delete picture;
	fAttachments->AddItem(item);
	fAttachmentRefs.AddItem(new entry_ref(resolved));
	_SetChanged(true);
}


void
ComposeWindow::_RemoveAttachment(int32 index)
{
	if (index < 0 || index >= fAttachmentRefs.CountItems())
		return;
	delete fAttachments->RemoveItem(index);
	delete fAttachmentRefs.RemoveItemAt(index);
	_SetChanged(true);
	_UpdateActions();
}


void
ComposeWindow::_ShowAttachmentPanel()
{
	if (fFilePanel == NULL) {
		BMessenger target(this);
		fFilePanel = new BFilePanel(B_OPEN_PANEL, &target, NULL,
			B_FILE_NODE, true, new BMessage(kMsgAttachmentsChosen));
		// The panel's window is a looper of its own (code review C5).
		BAutolock lock(fFilePanel->Window());
		fFilePanel->Window()->SetTitle(B_TRANSLATE("Add attachment"));
		fFilePanel->SetButtonLabel(B_DEFAULT_BUTTON, B_TRANSLATE("Add"));
	}
	fFilePanel->Show();
}


void
ComposeWindow::_ShowImagePanel()
{
	if (fImagePanel == NULL) {
		BMessenger target(this);
		fImagePanel = new BFilePanel(B_OPEN_PANEL, &target, NULL,
			B_FILE_NODE, true, new BMessage(kMsgImagesChosen), NULL, false,
			true);
		fImagePanel->SetRefFilter(new ImageFilter);
		BAutolock lock(fImagePanel->Window());
		fImagePanel->Window()->SetTitle(B_TRANSLATE("Insert image"));
		fImagePanel->SetButtonLabel(B_DEFAULT_BUTTON, B_TRANSLATE("Insert"));
	}
	fImagePanel->Show();
}


void
ComposeWindow::_InsertImages(const BMessage* message)
{
	// Each picture in the text at the caret, as Gmail, Outlook and Apple
	// Mail do: in the mail it is an inline part the HTML names by its
	// Content-ID, and it is an attachment card too.
	entry_ref ref;
	for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++) {
		BEntry entry(&ref, true);
		BPath path;
		entry_ref resolved;
		if (entry.GetRef(&resolved) != B_OK || entry.GetPath(&path) != B_OK)
			continue;
		BBitmap* picture = BTranslationUtils::GetBitmap(&resolved);
		if (picture == NULL) {
			beep();
			continue;
		}
		BString source("cid:");
		source << _InlineID(path.Path());
		status_t status = fText->InsertImage(picture, source.String(),
			resolved.name);
		delete picture;
		if (status != B_OK) {
			beep();
			continue;
		}
		_AddAttachment(resolved);
	}
	fText->MakeFocus(true);
	_SetChanged(true);
}


/*!	The Content-ID of the picture file at \a path. The same file twice is one
	part of the mail, with one Content-ID.
*/
BString
ComposeWindow::_InlineID(const char* path)
{
	static int32 sCount = 0;
	const char* found;
	for (int32 i = 0; fInline.FindString("path", i, &found) == B_OK; i++) {
		if (strcmp(found, path) == 0)
			return fInline.GetString("cid", i, "");
	}
	BString cid;
	cid << atomic_add(&sCount, 1) + 1 << '.' << system_time() << "@sendan.r5";
	fInline.AddString("cid", cid);
	fInline.AddString("path", path);
	remember_inline(cid.String(), path);
	return cid;
}


// #pragma mark - Signatures


void
ComposeWindow::_ShowSignatureMenu()
{
	BPopUpMenu* menu = new BPopUpMenu("signatures", false, false);
	BObjectList<SendanSignature, true> signatures(8);
	sendan_get_signatures(&signatures);
	for (int32 i = 0; i < signatures.CountItems(); i++) {
		BMessage* message = new BMessage(kMsgInsertSignature);
		message->AddString("text", signatures.ItemAt(i)->text);
		menu->AddItem(new BMenuItem(signatures.ItemAt(i)->name.String(), message));
	}
	if (signatures.IsEmpty()) {
		BMenuItem* none = new BMenuItem(B_TRANSLATE("No signatures"), NULL);
		none->SetEnabled(false);
		menu->AddItem(none);
	}
	menu->AddSeparatorItem();
	BMenuItem* edit = new BMenuItem(B_TRANSLATE("Edit signatures" B_UTF8_ELLIPSIS),
		new BMessage(kMsgSettings));
	edit->Message()->AddString("page", "signatures");
	edit->SetTarget(be_app);
	menu->AddItem(edit);
	menu->SetTargetForItems(this);
	edit->SetTarget(be_app);
	menu->SetAsyncAutoDestruct(true);

	BPoint where;
	std::map<uint32, BToolButton*>::iterator found
		= fToolButtons.find(kMsgSignatureMenu);
	if (found != fToolButtons.end()) {
		BView* button = found->second;
		where = button->ConvertToScreen(button->Bounds().LeftBottom());
	} else
		where = ConvertToScreen(Bounds().LeftTop());
	menu->Go(where, true, false, true);
}


void
ComposeWindow::_InsertSignature(const char* text)
{
	BString signature;
	signature << "-- \n" << text;
	int32 start;
	int32 end;
	fText->GetSelection(&start, &end);
	if (start > 0 && fText->ByteAt(start - 1) != '\n')
		signature.Prepend("\n");
	fText->Insert(start, signature.String(), signature.Length());
	fText->Select(start + signature.Length(), start + signature.Length());
	fText->MakeFocus(true);
}


// #pragma mark - Sending


bool
ComposeWindow::_IsEmpty() const
{
	return fTo->TextLength() == 0 && fCc->TextLength() == 0
		&& fBcc->TextLength() == 0 && fSubject->TextView()->TextLength() == 0
		&& fText->TextLength() == 0 && fAttachmentRefs.IsEmpty();
}


status_t
ComposeWindow::_BuildMail(BEmailMessage* mail)
{
	const SendanPrefs& prefs = sendan_prefs();
	uint32 charset = prefs.encoding;
	// Each field is one header line: a line break pasted or brought by a
	// mailto: link would start a header of its own (code review S3).
	BString to(fTo->Text());
	BString cc(fCc->Text());
	BString bcc(fBcc->Text());
	BString subject(fSubject->Text());
	header_value(to);
	header_value(cc);
	header_value(bcc);
	header_value(subject);
	mail->SetTo(to.String(), charset, quoted_printable);
	mail->SetCC(cc.String(), charset, quoted_printable);
	mail->SetBCC(bcc.String());
	mail->SetSubject(subject.String(), charset, quoted_printable);
	if (fAccount >= 0)
		mail->SendViaAccount(fAccount);
	if (fInReplyTo.Length() > 0) {
		// Both come from the original's decoded headers or from a draft:
		// a line break there would start a header of the sender's choice.
		BString inReplyTo(fInReplyTo);
		BString references(fReferences);
		header_value(inReplyTo);
		header_value(references);
		mail->SetHeaderField("In-Reply-To", inReplyTo.String());
		mail->SetHeaderField("References", references.String());
	}
	mail->SetHeaderField("X-Mailer", "Sendan (R5)");

	if (fReadReceiptItem->IsMarked()) {
		// RFC 8098: where the reader's program sends the receipt.
		BMailAccounts accounts;
		BMailAccountSettings* account
			= sendan_outbound_account(accounts, fAccount);
		if (account != NULL && account->ReturnAddress() != NULL
			&& account->ReturnAddress()[0] != '\0') {
			BString address;
			address << '<' << account->ReturnAddress() << '>';
			mail->SetHeaderField("Disposition-Notification-To",
				address.String());
		}
	}

	// The text twice: plain for every reader, HTML for the look.
	BString plain;
	BString html;
	fText->GetPlainText(&plain);
	fText->GetHTML(&html);
	BMIMEMultipartMailContainer* alternative
		= new(std::nothrow) BMIMEMultipartMailContainer(NULL, NULL, charset);
	BTextMailComponent* plainPart
		= new(std::nothrow) BTextMailComponent(plain.String(), charset);
	BTextMailComponent* htmlPart
		= new(std::nothrow) BTextMailComponent(html.String(), charset);
	if (alternative == NULL || plainPart == NULL || htmlPart == NULL) {
		delete alternative;
		delete plainPart;
		delete htmlPart;
		return B_NO_MEMORY;
	}
	alternative->SetHeaderField("Content-Type", "multipart/alternative");
	BString boundary;
	boundary << "Sendan-" << system_time() << "-" << (int32)find_thread(NULL);
	alternative->SetBoundary(boundary.String());
	plainPart->SetEncoding(quoted_printable, charset);
	htmlPart->SetHeaderField("Content-Type", "text/html");
	htmlPart->SetEncoding(quoted_printable, charset);
	alternative->AddComponent(plainPart);

	// The pictures in the text: multipart/related, the HTML first, then
	// each Content-ID once (RFC 2387, RFC 2392). A picture copied from
	// another window is found in the list of this run; one whose file is
	// not known goes as the picture in the text, in PNG.
	BStringList inlinePaths;
	BStringList cids;
	BMIMEMultipartMailContainer* related = NULL;
	BString source;
	BString name;
	for (int32 i = 0; fText->GetImageAt(i, &source, &name) == B_OK; i++) {
		if (!source.StartsWith("cid:"))
			continue;
		BString cid(source.String() + 4);
		if (cids.HasString(cid))
			continue;
		BString path = _InlinePath(cid.String());
		BSimpleMailAttachment* picture = NULL;
		entry_ref ref;
		if (!path.IsEmpty() && get_ref_for_path(path.String(), &ref) == B_OK
			&& BEntry(&ref).Exists()) {
			picture = new(std::nothrow) BSimpleMailAttachment(&ref);
			name = ref.name;
		} else
			picture = _PictureAttachment(i, &name);
		if (picture == NULL || picture->InitCheck() != B_OK) {
			delete picture;
			continue;
		}
		BString id;
		id << '<' << cid << '>';
		picture->SetHeaderField("Content-ID", id.String());
		BMessage disposition;
		disposition.AddString("unlabeled", "inline");
		disposition.AddString("filename", name.String());
		picture->SetHeaderField("Content-Disposition", &disposition);
		if (related == NULL) {
			related = new(std::nothrow) BMIMEMultipartMailContainer(NULL, NULL,
				charset);
			if (related == NULL) {
				delete picture;
				break;
			}
			related->SetHeaderField("Content-Type", "multipart/related");
			BString relatedBoundary(boundary);
			relatedBoundary << "-related";
			related->SetBoundary(relatedBoundary.String());
			// RFC 2387: the type of the first part, the HTML.
			BMessage type;
			related->HeaderField("Content-Type", &type);
			type.AddString("type", "text/html");
			related->SetHeaderField("Content-Type", &type);
			related->AddComponent(htmlPart);
		}
		related->AddComponent(picture);
		cids.Add(cid);
		if (!path.IsEmpty())
			inlinePaths.Add(path);
	}
	if (related != NULL)
		alternative->AddComponent(related);
	else
		alternative->AddComponent(htmlPart);
	status_t status = mail->AddComponent(alternative);
	if (status != B_OK) {
		delete alternative;
		return status;
	}

	// The attachments; a picture that is in the text already went with it.
	for (int32 i = 0; i < fAttachmentRefs.CountItems(); i++) {
		entry_ref ref = *fAttachmentRefs.ItemAt(i);
		BPath path(&ref);
		if (path.InitCheck() == B_OK && inlinePaths.HasString(path.Path()))
			continue;
		if (BEntry(&ref).Exists())
			mail->Attach(&ref, prefs.attachAttributes);
	}
	return B_OK;
}


/*!	The file of the picture \a cid: from this window's list, or from the
	list of this run for a picture copied from another window, which then
	joins this window's list.
*/
BString
ComposeWindow::_InlinePath(const char* cid)
{
	BString path(inline_path(fInline, cid));
	if (path.IsEmpty()) {
		BAutolock locker(sInlineLock);
		path = inline_path(sInlineFiles, cid);
		if (!path.IsEmpty()) {
			fInline.AddString("cid", cid);
			fInline.AddString("path", path);
		}
	}
	return path;
}


/*!	The picture \a index of the text as a PNG part, for a picture whose
	file this window does not know. \a name gets its file name.
*/
BSimpleMailAttachment*
ComposeWindow::_PictureAttachment(int32 index, BString* name)
{
	BBitmap* bitmap = NULL;
	BString source;
	if (fText->GetImageAt(index, &source, name, &bitmap) != B_OK)
		return NULL;
	BBitmapStream stream(bitmap);
	BMallocIO* png = new(std::nothrow) BMallocIO;
	if (png == NULL
		|| BTranslatorRoster::Default()->Translate(&stream, NULL, NULL, png,
			B_PNG_FORMAT) != B_OK) {
		delete png;
		return NULL;
	}
	// The stream deletes the bitmap.
	png->Seek(0, SEEK_SET);
	// This constructor makes the part ready; then it owns the PNG.
	BSimpleMailAttachment* picture
		= new(std::nothrow) BSimpleMailAttachment(png);
	if (picture == NULL) {
		delete png;
		return NULL;
	}
	picture->SetDecodedDataAndDeleteWhenDone(png);
	picture->SetHeaderField("Content-Type", "image/png");
	if (name->IsEmpty())
		*name = "image";
	if (!name->IEndsWith(".png"))
		*name << ".png";
	picture->SetFileName(name->String());
	return picture;
}


void
ComposeWindow::_ShowSendMenu()
{
	BToolButton* button = fToolButtons[kMsgSendLaterMenu];
	BPopUpMenu* menu = new BPopUpMenu("send", false, false);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Send now"),
		new BMessage(kMsgSend), 'M'));
	menu->AddSeparatorItem();
	BMenuItem* heading = new BMenuItem(B_TRANSLATE("Send later"), NULL);
	heading->SetEnabled(false);
	menu->AddItem(heading);
	_AddSendLaterItems(menu);
	menu->SetTargetForItems(this);
	menu->SetAsyncAutoDestruct(true);
	BPoint where = button->ConvertToScreen(button->Bounds().LeftBottom());
	menu->Go(where + BPoint(0, 1), true, false, true);
}


void
ComposeWindow::_AddSendLaterItems(BMenu* menu)
{
	// Tomorrow morning and afternoon, Monday morning, and a time of your
	// own (mail-mockup/sendan-rest.html, scene 3).
	time_t now = time(NULL);
	struct tm today;
	localtime_r(&now, &today);
	int daysToMonday = (8 - today.tm_wday) % 7;
	if (daysToMonday == 0)
		daysToMonday = 7;
	struct {
		const char*	label;
		int			days;
		int			hour;
	} times[] = {
		{ B_TRANSLATE("Tomorrow morning"), 1, 8 },
		{ B_TRANSLATE("Tomorrow afternoon"), 1, 13 },
		{ B_TRANSLATE("Monday morning"), daysToMonday, 8 }
	};
	BDateFormat dayFormat;
	dayFormat.SetDateFormat(B_SHORT_DATE_FORMAT, "EEE");
	for (size_t i = 0; i < sizeof(times) / sizeof(times[0]); i++) {
		struct tm then = today;
		then.tm_mday += times[i].days;
		then.tm_hour = times[i].hour;
		then.tm_min = then.tm_sec = 0;
		then.tm_isdst = -1;
		time_t when = mktime(&then);
		BString day, clock;
		dayFormat.Format(day, when, B_SHORT_DATE_FORMAT);
		BTimeFormat().Format(clock, when, B_SHORT_TIME_FORMAT);
		BString label(times[i].label);
		label << "  (" << day << " " << clock << ")";
		BMessage* message = new BMessage(kMsgSendLater);
		message->AddInt64("when", (int64)when);
		menu->AddItem(new BMenuItem(label.String(), message));
	}
	menu->AddItem(new BMenuItem(B_TRANSLATE("Choose a time" B_UTF8_ELLIPSIS),
		new BMessage(kMsgChooseSendTime)));
}


status_t
ComposeWindow::_Queue(time_t sendAt)
{
	// As BEmailMessage::Send(false), into the account's outbox, at once,
	// with MAIL:send_at: the mail daemon leaves the message until then,
	// Undo takes it out again, and a crash or a power cut during Undo does
	// not lose it (code review L8, Dec 2026). The time is written before
	// the message: the mail daemon finds a pending message as soon as its
	// flags are there, and must see the time with them
	// (MailDaemonApplication::SendPendingMessages()).
	BMailAccounts accounts;
	BMailAccountSettings* account
		= sendan_outbound_account(accounts, fPending->Account());
	if (account == NULL)
		return B_ERROR;
	if (account->AccountID() != fPending->Account())
		fPending->SendViaAccount(account->AccountID());
	BDirectory directory;
	status_t status = sendan_outbox_directory(account, &directory);
	if (status != B_OK)
		return status;

	BString base(fPending->Subject());
	base.ReplaceAll('/', '-');
	base.Trim();
	if (base.IsEmpty())
		base = "Mail";
	base.Truncate(200);
	BFile file;
	BEntry entry;
	for (int32 number = 1; number < 1000; number++) {
		BString name(base);
		if (number > 1)
			name << " " << number;
		status = sendan_create_private_file(directory, name.String(), &file);
		if (status == B_OK) {
			directory.FindEntry(name.String(), &entry);
			break;
		}
		if (status != B_FILE_EXISTS)
			return status;
	}
	if (status != B_OK)
		return status;
	if (file.WriteAttr(SENDAN_ATTR_SEND_AT, B_TIME_TYPE, 0, &sendAt,
			sizeof(sendAt)) != (ssize_t)sizeof(sendAt)) {
		entry.Remove();
		return B_ERROR;
	}
	status = fPending->RenderToRFC822(&file);
	if (status == B_OK)
		status = file.Sync();
	if (status != B_OK) {
		entry.Remove();
		return status;
	}
	file.Unset();
	entry.GetRef(&fQueuedRef);
	fQueued = true;
	fQueuedAccount = account->AccountID();

	// The mail daemon looks again, and keeps a wake-up for the earliest
	// message that waits. Without it running, it finds the message when it
	// starts.
	BMessenger daemon(B_MAIL_DAEMON_SIGNATURE);
	if (daemon.IsValid()) {
		BMessage look(BPrivate::kMsgSendMessages);
		look.AddBool("send later only", true);
		daemon.SendMessage(&look);
	}
	return B_OK;
}


//! Whether the queued message still waits in the outbox, not sent yet.
bool
ComposeWindow::_QueuedIsWaiting() const
{
	if (!fQueued)
		return false;
	BNode node(&fQueuedRef);
	int32 flags = 0;
	return node.InitCheck() == B_OK
		&& node.ReadAttr(B_MAIL_ATTR_FLAGS, B_INT32_TYPE, 0, &flags,
			sizeof(flags)) == (ssize_t)sizeof(flags)
		&& (flags & B_MAIL_PENDING) != 0;
}


void
ComposeWindow::_Send(time_t sendAt)
{
	if (fPending != NULL)
		return;
	fSendAt = sendAt;
	if (fTo->TextLength() == 0 && fCc->TextLength() == 0
		&& fBcc->TextLength() == 0) {
		BAlert* alert = new BAlert(B_TRANSLATE("Send"),
			B_TRANSLATE("Add at least one address to send the message to."),
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL,
			B_WARNING_ALERT);
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go(NULL);
		fTo->MakeFocus(true);
		return;
	}
	BMailAccounts accounts;
	BMailAccountSettings* account = sendan_outbound_account(accounts,
		fAccount);
	if (account == NULL) {
		sendan_say_no_account(B_TRANSLATE("Send"));
		return;
	}
	// The accounts changed while this window was open.
	if (account->AccountID() != fAccount)
		_FillAccounts();

	// The message goes to the outbox at once, with the time the mail
	// daemon may send it: the end of Undo, or the time chosen.
	fPending = new(std::nothrow) BEmailMessage;
	if (fPending == NULL || _BuildMail(fPending) != B_OK) {
		delete fPending;
		fPending = NULL;
		beep();
		return;
	}
	time_t queueAt = fSendAt > 0 ? fSendAt
		: time(NULL) + kUndoTime / 1000000 + 2;
	status_t status = _Queue(queueAt);
	if (status != B_OK) {
		delete fPending;
		fPending = NULL;
		BString text(B_TRANSLATE("The message could not be sent: %error%"));
		text.ReplaceFirst("%error%", strerror(status));
		BAlert* alert = new BAlert(B_TRANSLATE("Send"), text.String(),
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go(NULL);
		return;
	}
	_SetEditable(false);
	if (fSendAt > 0) {
		BString text(B_TRANSLATE("Your message is sent on %date%."));
		BString date;
		BDateTimeFormat().Format(date, fSendAt, B_LONG_DATE_FORMAT,
			B_SHORT_TIME_FORMAT);
		text.ReplaceFirst("%date%", date);
		fUndoNote->SetText(text.String());
	} else {
		fUndoNote->SetText(B_TRANSLATE(
			"Your message is sent in a few seconds."));
	}
	fUndoBar->Show();
	BMessage sendNow(kMsgSendNow);
	fSendRunner = new BMessageRunner(BMessenger(this), &sendNow, kUndoTime,
		1);
	_UpdateActions();
	// Without the timer, Undo would never end: send at once (code review
	// L8).
	if (fSendRunner->InitCheck() != B_OK)
		_SendNow();
}


void
ComposeWindow::_UndoSend()
{
	delete fSendRunner;
	fSendRunner = NULL;
	if (fQueued) {
		// Taken out of the outbox, unless the mail daemon has sent it.
		if (!_QueuedIsWaiting() || BEntry(&fQueuedRef).Remove() != B_OK) {
			BAlert* alert = new BAlert(B_TRANSLATE("Undo"),
				B_TRANSLATE("The message was sent already."),
				B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL,
				B_INFO_ALERT);
			alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
			alert->Go(NULL);
			_SendNow();
			return;
		}
		fQueued = false;
	}
	delete fPending;
	fPending = NULL;
	if (!fUndoBar->IsHidden(fUndoBar))
		fUndoBar->Hide();
	_SetEditable(true);
	_UpdateActions();
	fText->MakeFocus(true);
}


status_t
ComposeWindow::_SendNow(bool quit)
{
	if (fPending == NULL)
		return B_OK;
	delete fSendRunner;
	fSendRunner = NULL;

	// The message is in the outbox already (_Queue()). Now: it may go at
	// once, unless it waits for a time chosen.
	BMessenger daemon(B_MAIL_DAEMON_SIGNATURE);
	if (fSendAt == 0 && fQueued) {
		BNode node(&fQueuedRef);
		node.RemoveAttr(SENDAN_ATTR_SEND_AT);
		if (daemon.IsValid()) {
			BPath path(&fQueuedRef);
			BMessage send(BPrivate::kMsgSendMessages);
			send.AddInt32("account", fQueuedAccount);
			send.AddString("message_path", path.Path());
			daemon.SendMessage(&send);
		}
	}
	if (!daemon.IsValid()) {
		// Also for a time chosen: without the mail daemon the message is
		// not sent then (code review W15).
		BAlert* alert = new BAlert(B_TRANSLATE("Send"),
			B_TRANSLATE("The mail daemon is not running. The message waits "
				"in the outbox and is sent when the mail daemon starts."),
			B_TRANSLATE("Start now"), B_TRANSLATE("OK"));
		alert->SetShortcut(1, B_ESCAPE);
		if (alert->Go() == 0) {
			BMailDaemon mailDaemon;
			if (mailDaemon.Launch() == B_OK)
				mailDaemon.SendQueuedMail();
		}
	}

	// The original says it was answered, as Haiku Mail marks it; a flag
	// stays (docs/design/MAIL.md, code review L10).
	if (fOriginalWhat != 0) {
		BNode node(&fOriginalRef);
		BString status;
		if (node.InitCheck() == B_OK
			&& (node.ReadAttrString(B_MAIL_ATTR_STATUS, &status) != B_OK
				|| status != "Starred")) {
			BString answered(fOriginalWhat == kMsgForward ? "Forwarded"
				: "Replied");
			node.WriteAttrString(B_MAIL_ATTR_STATUS, &answered);
		}
	}
	fQueued = false;
	if (fHasDraft) {
		BEntry(&fDraftRef).Remove();
		fHasDraft = false;
	}
	fSent = true;
	delete fPending;
	fPending = NULL;
	if (quit)
		PostMessage(B_QUIT_REQUESTED);
	return B_OK;
}


void
ComposeWindow::_SetEditable(bool editable)
{
	fText->MakeEditable(editable);
	fFrom->SetEnabled(editable);
	fTo->SetEnabled(editable);
	fCc->SetEnabled(editable);
	fBcc->SetEnabled(editable);
	fSubject->SetEnabled(editable);
	fMoreButton->SetEnabled(editable);
	fAttachments->SetEndActionEnabled(editable);
	BAppearanceKit::format_bar_item items[] = {
		BAppearanceKit::B_FORMAT_FONT, BAppearanceKit::B_FORMAT_SIZE,
		BAppearanceKit::B_FORMAT_BOLD, BAppearanceKit::B_FORMAT_ITALIC,
		BAppearanceKit::B_FORMAT_UNDERLINE, BAppearanceKit::B_FORMAT_COLOR,
		BAppearanceKit::B_FORMAT_HIGHLIGHT, BAppearanceKit::B_FORMAT_ALIGNMENT,
		BAppearanceKit::B_FORMAT_BULLETS, BAppearanceKit::B_FORMAT_NUMBERS,
		BAppearanceKit::B_FORMAT_LINK, BAppearanceKit::B_FORMAT_UNDO,
		BAppearanceKit::B_FORMAT_REDO, BAppearanceKit::B_FORMAT_IMAGE };
	for (size_t i = 0; i < sizeof(items) / sizeof(items[0]); i++)
		fFormatBar->SetItemEnabled(items[i], editable);
}


// #pragma mark - Drafts and printing


status_t
ComposeWindow::_SaveDraft()
{
	// The draft is written to a new file beside it, synced, and renamed
	// over it: a full disk or a crash leaves the old draft as it was, and
	// a failed save keeps the window changed (code review L3, Dec 2026).
	BDirectory folder;
	BString fileName;
	bool placeholder = false;
	status_t status;
	if (fHasDraft) {
		node_ref folderRef;
		folderRef.device = fDraftRef.device;
		folderRef.node = fDraftRef.directory;
		status = folder.SetTo(&folderRef);
		if (status != B_OK)
			return status;
		fileName = fDraftRef.name;
	} else {
		BPath path;
		status = find_directory(B_USER_DIRECTORY, &path);
		if (status == B_OK)
			status = path.Append(kDraftPath);
		if (status == B_OK)
			status = create_directory(path.Path(), 0700);
		if (status == B_OK)
			status = folder.SetTo(path.Path());
		if (status != B_OK)
			return status;

		// Named after the subject, as Haiku Mail names them. The name is
		// taken with an empty file, which the new draft replaces.
		BString name(fSubject->Text());
		if (name.Length() == 0)
			name = B_TRANSLATE("Untitled");
		name.ReplaceAll('/', '-');
		name.ReplaceAll('\\', '-');
		name.ReplaceAll(':', '-');
		name.Truncate(B_FILE_NAME_LENGTH - 16);
		if (name.StartsWith("."))
			name.Prepend("_");
		fileName = name;
		BFile reserved;
		for (int32 i = 1; ; i++) {
			status = sendan_create_private_file(folder, fileName.String(),
				&reserved);
			if (status != B_FILE_EXISTS)
				break;
			fileName = name;
			fileName << ' ' << i;
		}
		if (status != B_OK)
			return status;
		placeholder = true;
	}

	BString temporaryName;
	temporaryName << ".sendan-draft-" << (int32)getpid() << "-"
		<< system_time();
	BFile draft;
	status = sendan_create_private_file(folder, temporaryName.String(),
		&draft);
	if (status == B_OK)
		status = _WriteDraft(draft);
	if (status == B_OK)
		status = draft.Sync();
	draft.Unset();
	BEntry entry(&folder, temporaryName.String());
	if (status == B_OK)
		status = entry.Rename(fileName.String(), true);
	if (status != B_OK) {
		entry.Remove();
		if (placeholder)
			BEntry(&folder, fileName.String()).Remove();
		return status;
	}
	entry.GetRef(&fDraftRef);
	fHasDraft = true;

	// A draft keeps the forwarded attachments it refers to.
	fTemporaryFolder.Unset();
	_SetChanged(false);
	return B_OK;
}


//! The draft into \a draft, every write checked.
status_t
ComposeWindow::_WriteDraft(BFile& draft)
{
	// The plain text, which Haiku Mail opens, and Sendan's formatted text
	// in an attribute.
	BString plain;
	fText->GetPlainText(&plain);
	if (draft.Write(plain.String(), plain.Length()) != plain.Length())
		return B_IO_ERROR;
	BMessage content;
	if (fText->GetContent(&content) == B_OK) {
		BMallocIO flat;
		status_t status = content.Flatten(&flat);
		if (status != B_OK)
			return status;
		if (draft.WriteAttr(kContentAttribute, B_MESSAGE_TYPE, 0,
				flat.Buffer(), flat.BufferLength())
				!= (ssize_t)flat.BufferLength())
			return B_IO_ERROR;
	}
	// A picture copied from another window: its file, for this draft.
	BString image;
	for (int32 i = 0; fText->GetImageAt(i, &image) == B_OK; i++) {
		if (image.StartsWith("cid:"))
			_InlinePath(image.String() + 4);
	}
	BMallocIO inlineFlat;
	if (!fInline.IsEmpty()) {
		status_t status = fInline.Flatten(&inlineFlat);
		if (status != B_OK)
			return status;
		if (draft.WriteAttr(kInlineAttribute, B_MESSAGE_TYPE, 0,
				inlineFlat.Buffer(), inlineFlat.BufferLength())
				!= (ssize_t)inlineFlat.BufferLength())
			return B_IO_ERROR;
	}

	BString to(fTo->Text());
	BString subject(fSubject->Text());
	BString cc(fCc->Text());
	BString bcc(fBcc->Text());
	if (draft.WriteAttrString(B_MAIL_ATTR_NAME, &to) != B_OK
		|| draft.WriteAttrString(B_MAIL_ATTR_TO, &to) != B_OK
		|| draft.WriteAttrString(B_MAIL_ATTR_SUBJECT, &subject) != B_OK
		|| draft.WriteAttrString(B_MAIL_ATTR_CC, &cc) != B_OK
		|| draft.WriteAttrString(B_MAIL_ATTR_BCC, &bcc) != B_OK)
		return B_IO_ERROR;
	if (fAccount >= 0) {
		BMailAccounts accounts;
		BMailAccountSettings* account = accounts.AccountByID(fAccount);
		if (account != NULL) {
			BString name(account->Name());
			if (draft.WriteAttrString(B_MAIL_ATTR_ACCOUNT, &name) != B_OK)
				return B_IO_ERROR;
		}
	}
	BString paths;
	BMessage attachments;
	for (int32 i = 0; i < fAttachmentRefs.CountItems(); i++) {
		BPath path(fAttachmentRefs.ItemAt(i));
		if (path.InitCheck() != B_OK)
			continue;
		attachments.AddString("path", path.Path());
		if (paths.Length() > 0)
			paths << ':';
		paths << path.Path();
	}
	if (!attachments.IsEmpty()) {
		BMallocIO flat;
		status_t status = attachments.Flatten(&flat);
		if (status != B_OK)
			return status;
		if (draft.WriteAttr(kAttachmentsAttribute, B_MESSAGE_TYPE, 0,
				flat.Buffer(), flat.BufferLength())
				!= (ssize_t)flat.BufferLength()
			|| draft.WriteAttrString("MAIL:attachments", &paths) != B_OK)
			return B_IO_ERROR;
	}
	int32 isDraft = 1;
	if (draft.WriteAttr("MAIL:draft", B_INT32_TYPE, 0, &isDraft,
			sizeof(isDraft)) != (ssize_t)sizeof(isDraft))
		return B_IO_ERROR;
	return BNodeInfo(&draft).SetType(kDraftType);
}


void
ComposeWindow::_Discard()
{
	if (!_IsEmpty()) {
		BAlert* alert = new BAlert(B_TRANSLATE("Trash"),
			B_TRANSLATE("Throw this message away?"),
			B_TRANSLATE("Cancel"), B_TRANSLATE("Throw away"), NULL,
			B_WIDTH_AS_USUAL, B_WARNING_ALERT);
		alert->SetShortcut(0, B_ESCAPE);
		if (alert->Go() != 1)
			return;
	}
	if (fHasDraft) {
		BEntry(&fDraftRef).Remove();
		fHasDraft = false;
	}
	fSent = true;
	PostMessage(B_QUIT_REQUESTED);
}


status_t
ComposeWindow::_Print()
{
	BPrintJob job(Title());
	status_t status = job.ConfigJob();
	if (status != B_OK)
		return status;
	job.BeginJob();
	BRect page = job.PrintableRect();
	// The text page by page at the width of the view, as the reading pane
	// prints.
	float height = fText->TextHeight(0, fText->CountLines())
		+ fText->TextRect().top * 2;
	float pageHeight = page.Height();
	for (float top = 0; top < height && job.CanContinue();
			top += pageHeight) {
		BRect area(0, top, std::min(fText->Bounds().Width(), page.Width()),
			top + pageHeight - 1);
		job.DrawView(fText, area, BPoint(0, 0));
		job.SpoolPage();
	}
	if (!job.CanContinue())
		return B_CANCELED;
	job.CommitJob();
	return B_OK;
}


// #pragma mark - Hooks


void
ComposeWindow::MenusBeginning()
{
	_UpdateActions();
	// The times of Send later count from now.
	if (fSendLaterMenu != NULL) {
		while (BMenuItem* item = fSendLaterMenu->RemoveItem((int32)0))
			delete item;
		_AddSendLaterItems(fSendLaterMenu);
		fSendLaterMenu->SetEnabled(fPending == NULL);
	}
	BWindow::MenusBeginning();
}


void
ComposeWindow::MessageReceived(BMessage* message)
{
	if (message->WasDropped() && message->HasRef("refs")) {
		if (fPending == NULL)
			_FilesDropped(message);
		return;
	}

	switch (message->what) {
		case kMsgNew:
			(new ComposeWindow())->Show();
			break;
		case kMsgSend:
			_Send();
			break;
		case kMsgSendLater:
		{
			int64 when = message->GetInt64("when", 0);
			if (when > time(NULL))
				_Send((time_t)when);
			break;
		}
		case kMsgSendLaterMenu:
			if (fPending == NULL)
				_ShowSendMenu();
			break;
		case kMsgChooseSendTime:
			if (fPending == NULL)
				(new SendLaterWindow(this, BMessenger(this)))->Show();
			break;
		case kMsgSendNow:
			_SendNow();
			break;
		case kMsgUndoSend:
			_UndoSend();
			break;
		case kMsgSaveDraft:
			if (_SaveDraft() != B_OK) {
				BAlert* alert = new BAlert(B_TRANSLATE("Save as draft"),
					B_TRANSLATE("The draft could not be saved."),
					B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL,
					B_STOP_ALERT);
				alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
				alert->Go(NULL);
			}
			break;
		case kMsgDiscard:
			_Discard();
			break;
		case kMsgPrint:
			_Print();
			break;
		case kMsgSignatureMenu:
			_ShowSignatureMenu();
			break;
		case kMsgInsertSignature:
		{
			const char* text;
			if (message->FindString("text", &text) == B_OK)
				_InsertSignature(text);
			break;
		}
		case kMsgAddAttachment:
			_ShowAttachmentPanel();
			break;
		case kMsgAttachmentsChosen:
			AddAttachments(message);
			break;
		case BAppearanceKit::B_FORMAT_INSERT_IMAGE:
			if (fPending == NULL)
				_ShowImagePanel();
			break;
		case kMsgImagesChosen:
			if (fPending == NULL)
				_InsertImages(message);
			break;
		case kMsgRemoveAttachment:
			if (fPending == NULL)
				_RemoveAttachment(fAttachments->CurrentSelection());
			break;
		case kMsgAttachmentSelected:
			_UpdateActions();
			break;
		case kMsgShowMoreFields:
			_SetMoreFields(fFromRow->IsHidden(fFromRow));
			break;
		case kMsgReadReceipt:
			fReadReceiptItem->SetMarked(!fReadReceiptItem->IsMarked());
			break;
		case kMsgAccountChosen:
			fAccount = message->GetInt32("id", -1);
			_SetChanged(true);
			break;
		case kMsgFieldChanged:
			_UpdateTitle();
			_SetChanged(true);
			break;
		case kMsgLoadDone:
			// Posted after filling the window, so its own changes do not
			// count.
			_SetChanged(false);
			break;
		case B_OBSERVER_NOTICE_CHANGE:
			if (message->GetBool("modified", false))
				_SetChanged(true);
			break;
		case kMsgPrefsChanged:
			_ApplyPrefs();
			break;
		default:
			BWindow::MessageReceived(message);
			break;
	}
}


bool
ComposeWindow::QuitRequested()
{
	if (fPending != NULL) {
		// Closing does not hold the message back: it goes now.
		if (_SendNow(false) != B_OK)
			return false;
	}
	if (!fSent && fChanged && !_IsEmpty()) {
		BAlert* alert = new BAlert(B_TRANSLATE("Close"),
			B_TRANSLATE("Save this message as a draft before closing?"),
			B_TRANSLATE("Don't save"), B_TRANSLATE("Cancel"),
			B_TRANSLATE("Save"), B_WIDTH_AS_USUAL, B_OFFSET_SPACING,
			B_WARNING_ALERT);
		alert->SetShortcut(1, B_ESCAPE);
		int32 choice = alert->Go();
		if (choice == 1)
			return false;
		if (choice == 2 && _SaveDraft() != B_OK) {
			beep();
			return false;
		}
	}
	_RemoveTemporaryFiles();
	return true;
}
