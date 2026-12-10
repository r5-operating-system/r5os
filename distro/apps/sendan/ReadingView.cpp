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


#include "ReadingView.h"

#include "HtmlToText.h"
#include "Outbox.h"
#include "Sendan.h"
#include "SendanPrefs.h"

#include <Bitmap.h>
#include <Button.h>
#include <Catalog.h>
#include <DataIO.h>
#include <DateTimeFormat.h>
#include <Directory.h>
#include <Entry.h>
#include <Font.h>
#include <MailComponent.h>
#include <Messenger.h>
#include <MimeType.h>
#include <Node.h>
#include <ObjectList.h>
#include <E-mail.h>
#include <File.h>
#include <FindDirectory.h>
#include <GroupLayout.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <MailAttachment.h>
#include <MailSettings.h>
#include <MailContainer.h>
#include <MailDaemon.h>
#include <MailMessage.h>
#include <Mime.h>
#include <NodeInfo.h>
#include <Path.h>
#include <PrintJob.h>
#include <Alert.h>
#include <R5Icons.h>
#include <Roster.h>
#include <ScrollView.h>
#include <SpaceLayoutItem.h>
#include <StringView.h>
#include <TextView.h>

#include <Note.h>

#include <StringForSize.h>

#include <algorithm>
#include <math.h>
#include <new>
#include <string.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "ReadingView"


static float
unit()
{
	return be_plain_font->Size() / 12.0f;
}


// The header block, with the line under it.
class HeaderView : public BView {
public:
	HeaderView()
		:
		BView("header", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE)
	{
		SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	}

	virtual void Draw(BRect updateRect)
	{
		(void)updateRect;
		BRect bounds = Bounds();
		SetHighColor(tint_color(ui_color(B_PANEL_BACKGROUND_COLOR),
			B_DARKEN_2_TINT));
		StrokeLine(bounds.LeftBottom(), bounds.RightBottom());
	}
};


struct ReadingView::Attachment {
	BString		name;
	BString		type;
	BMallocIO*	data;

	~Attachment()
	{
		delete data;
	}
};


static BStringView*
label_view(const char* text)
{
	BStringView* view = new BStringView(NULL, text);
	view->SetHighColor(mix_color(ui_color(B_PANEL_BACKGROUND_COLOR),
		ui_color(B_PANEL_TEXT_COLOR), 150));
	view->SetAlignment(B_ALIGN_RIGHT);
	return view;
}


ReadingView::ReadingView()
	:
	BView("reading", 0),
	fHasMessage(false),
	fAttachmentData(4)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	float u = unit();

	fSubject = new BStringView("subject", "");
	BFont subjectFont(be_bold_font);
	subjectFont.SetSize(be_plain_font->Size() * 15 / 12);
	fSubject->SetFont(&subjectFont);
	fSubject->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fFromName = new BStringView("fromName", "");
	fFromName->SetFont(be_bold_font);
	fFromAddress = new BStringView("fromAddress", "");
	fTo = new BStringView("to", "");
	fDate = new BStringView("date", "");

	fHeader = new HeaderView;
	BLayoutBuilder::Group<>(fHeader, B_VERTICAL, roundf(6 * u))
		.SetInsets(roundf(14 * u), roundf(10 * u), roundf(14 * u),
			roundf(8 * u))
		.Add(fSubject)
		.AddGrid(roundf(8 * u), roundf(2 * u))
			.Add(label_view(B_TRANSLATE("From:")), 0, 0)
			.AddGroup(B_HORIZONTAL, roundf(4 * u), 1, 0)
				.Add(fFromName)
				.Add(fFromAddress)
				.AddGlue()
			.End()
			.Add(label_view(B_TRANSLATE("To:")), 0, 1)
			.Add(fTo, 1, 1)
			.Add(label_view(B_TRANSLATE("Date:")), 0, 2)
			.Add(fDate, 1, 2)
			.SetColumnWeight(1, 1)
		.End();

	fNote = new BAppearanceKit::BNote(
		B_TRANSLATE("This message was written in HTML. It is shown as plain "
			"text."));

	fText = new BTextView("text");
	fText->MakeEditable(false);
	fText->SetStylable(true);
	fText->SetWordWrap(true);
	fText->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	fText->SetInsets(roundf(22 * u), roundf(16 * u), roundf(22 * u),
		roundf(16 * u));
	fSheet = new BScrollView("sheet", fText, 0, false, true, B_PLAIN_BORDER);

	fAttachments = new BView("attachments", 0);
	fAttachments->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fAttachmentRow = new BGroupLayout(B_HORIZONTAL, roundf(8 * u));
	fAttachments->SetLayout(fAttachmentRow);
	fAttachmentRow->SetInsets(roundf(14 * u), 0, roundf(14 * u),
		roundf(12 * u));

	// Each part is a view of its own, so a hidden part takes no room; an
	// empty group layout would still take its share of the height. Only
	// the sheet, or the empty state in its place, grows.
	fNoteBox = new BGroupView(B_VERTICAL, 0);
	fNoteBox->GroupLayout()->SetInsets(roundf(14 * u), roundf(8 * u),
		roundf(14 * u), 0);
	fNoteBox->AddChild(fNote);
	// A message that asks for a read receipt (decision 29).
	fReceiptNote = new BAppearanceKit::BNote("");
	fReceiptDecline = new BButton("decline", B_TRANSLATE("Don't send"),
		new BMessage(kMsgReceiptDecline));
	fReceiptSend = new BButton("send receipt", B_TRANSLATE("Send receipt"),
		new BMessage(kMsgReceiptSend));
	fReceiptBox = new BGroupView(B_HORIZONTAL, roundf(8 * u));
	fReceiptBox->GroupLayout()->SetInsets(roundf(14 * u), roundf(8 * u),
		roundf(14 * u), 0);
	fReceiptBox->AddChild(fReceiptNote);
	fReceiptBox->GroupLayout()->SetItemWeight(0, 1);
	fReceiptBox->AddChild(fReceiptDecline);
	fReceiptBox->AddChild(fReceiptSend);
	fSheetBox = new BGroupView(B_VERTICAL, 0);
	fSheetBox->GroupLayout()->SetInsets(roundf(14 * u), roundf(10 * u),
		roundf(14 * u), roundf(14 * u));
	fSheetBox->AddChild(fSheet);
	// No message: one panel surface with a gray line in the middle.
	fEmpty = new BStringView("empty", "");
	fEmpty->SetHighColor(mix_color(ui_color(B_PANEL_BACKGROUND_COLOR),
		ui_color(B_PANEL_TEXT_COLOR), 150));
	fEmpty->SetAlignment(B_ALIGN_CENTER);
	fEmpty->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fEmptyBox = new BGroupView(B_VERTICAL, 0);
	BLayoutBuilder::Group<>(fEmptyBox)
		.AddGlue()
		.Add(fEmpty)
		.AddGlue();

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(fHeader, 0)
		.Add(fNoteBox, 0)
		.Add(fReceiptBox, 0)
		.Add(fSheetBox, 1)
		.Add(fEmptyBox, 1)
		.Add(fAttachments, 0);

	ShowEmpty(B_TRANSLATE("No message selected"));
}


ReadingView::~ReadingView()
{
}


void
ReadingView::AttachedToWindow()
{
	BView::AttachedToWindow();
	fReceiptDecline->SetTarget(this);
	fReceiptSend->SetTarget(this);
}


void
ReadingView::ShowEmpty(const char* text)
{
	fHasMessage = false;
	fRef = entry_ref();
	_SetHeader("", "", "", 0);
	_SetVisible(fHeader, false);
	_SetVisible(fNoteBox, false);
	_SetVisible(fReceiptBox, false);
	_SetVisible(fSheetBox, false);
	_ClearAttachments();
	fText->SetText("");
	fEmpty->SetText(text);
	_SetVisible(fEmptyBox, true);
}


void
ReadingView::_SetVisible(BView* view, bool visible)
{
	// Show() and Hide() nest; only change what is not as wanted.
	if (visible && view->IsHidden(view))
		view->Show();
	else if (!visible && !view->IsHidden(view))
		view->Hide();
}


void
ReadingView::ShowMessage(const entry_ref& ref)
{
	fRef = ref;
	fHasMessage = true;
	_Load();
}


void
ReadingView::_Load()
{
	BNode node(&fRef);
	char type[B_MIME_TYPE_LENGTH] = "";
	BNodeInfo(&node).GetType(type);
	if (strcmp(type, B_MAIL_TYPE) != 0) {
		// Only the header is here: the mail daemon fetches the rest and
		// tells this view with B_MAIL_BODY_FETCHED.
		BString subject, from, to;
		node.ReadAttrString(B_MAIL_ATTR_SUBJECT, &subject);
		node.ReadAttrString(B_MAIL_ATTR_FROM, &from);
		node.ReadAttrString(B_MAIL_ATTR_TO, &to);
		time_t when = 0;
		node.ReadAttr(B_MAIL_ATTR_WHEN, B_TIME_TYPE, 0, &when, sizeof(when));
		_SetHeader(subject, from, to, when);
		_ClearAttachments();
		_SetVisible(fNoteBox, false);
		_SetVisible(fReceiptBox, false);
		_SetText(B_TRANSLATE("Downloading the message" B_UTF8_ELLIPSIS),
			false);
		BMessenger messenger(this);
		BMailDaemon().FetchBody(fRef, &messenger);
		return;
	}

	BEmailMessage mail(&fRef);
	if (mail.InitCheck() != B_OK) {
		ShowEmpty(B_TRANSLATE("This message could not be read."));
		return;
	}
	time_t when = 0;
	node.ReadAttr(B_MAIL_ATTR_WHEN, B_TIME_TYPE, 0, &when, sizeof(when));
	_SetHeader(mail.Subject(), mail.From(), mail.To(), when);
	_ShowReceipt(node, mail);

	bool html = false;
	BTextMailComponent* body = mail.Body();
	BMimeType bodyType;
	if (body != NULL && body->MIMEType(&bodyType) == B_OK
		&& bodyType == "text/html")
		html = true;
	const char* text = mail.BodyText();
	if (html) {
		BString plain = sendan_html_to_text(text);
		_SetText(plain.String(), true);
	} else
		_SetText(text != NULL ? text : "", false);

	// The attachments: every part that is not the text, also inside a
	// multipart part (Haiku Mail's TTextView::Reader::ParseMail() walks
	// the same tree).
	_ClearAttachments();
	BObjectList<BMailContainer> containers(4);
	containers.AddItem(&mail);
	while (BMailContainer* container = containers.RemoveItemAt(0)) {
		for (int32 index = 0; index < container->CountComponents();
				index++) {
			BMailComponent* component = container->GetComponent(index, true);
			if (component == NULL || component == body)
				continue;
			BMailContainer* inner = dynamic_cast<BMailContainer*>(component);
			if (inner != NULL) {
				containers.AddItem(inner);
				continue;
			}
			BMailAttachment* attachment
				= dynamic_cast<BMailAttachment*>(component);
			if (attachment == NULL)
				continue;
			char name[B_FILE_NAME_LENGTH] = "";
			if (attachment->FileName(name) != B_OK || name[0] == '\0')
				strlcpy(name, B_TRANSLATE("Attachment"), sizeof(name));
			BMallocIO* data = new(std::nothrow) BMallocIO;
			if (data == NULL)
				continue;
			if (attachment->GetDecodedData(data) != B_OK) {
				delete data;
				continue;
			}
			BMimeType partType;
			BString typeName;
			if (attachment->MIMEType(&partType) == B_OK)
				typeName = partType.Type();
			_AddAttachment(name, data, typeName.String());
		}
	}
}


// The address inside "Name <address>", or all of it, in lower case.
static BString
address_of(const char* text)
{
	BString address(text);
	int32 open = address.FindLast('<');
	int32 close = address.FindLast('>');
	if (open >= 0 && close > open)
		address.Truncate(close).Remove(0, open + 1);
	address.Trim();
	address.ToLower();
	return address;
}


void
ReadingView::_ShowReceipt(BNode& node, BEmailMessage& mail)
{
	// RFC 8098: a message that asks for a receipt says where in
	// Disposition-Notification-To. Sendan asks once a message
	// (MAIL:receipt), as the Reading settings say.
	_SetVisible(fReceiptBox, false);
	BString notifyTo(mail.HeaderField("Disposition-Notification-To"));
	notifyTo.Trim();
	if (notifyTo.IsEmpty())
		return;
	BString answered;
	if (node.ReadAttrString(SENDAN_ATTR_RECEIPT, &answered) == B_OK
		&& answered.Length() > 0)
		return;
	int32 mode = sendan_prefs().readReceipts;
	if (mode == kReceiptNever)
		return;
	// A message of one's own (in Sent) asks nothing of oneself.
	BString sender = address_of(mail.From());
	BMailAccounts accounts;
	for (int32 i = 0; i < accounts.CountAccounts(); i++) {
		if (address_of(accounts.AccountAt(i)->ReturnAddress()) == sender)
			return;
	}
	// "Always send" goes on its own only to the sender's own address;
	// a receipt to another address is asked first (RFC 8098, 2.1).
	if (mode == kReceiptAlways && address_of(notifyTo) == sender) {
		if (sendan_send_read_receipt(fRef, true) == B_OK) {
			BString sent("sent");
			node.WriteAttrString(SENDAN_ATTR_RECEIPT, &sent);
		}
		return;
	}
	BString name(fFromName->Text());
	if (name.IsEmpty())
		name = sender;
	BString text(B_TRANSLATE("%name% asks for a read receipt."));
	text.ReplaceFirst("%name%", name);
	fReceiptNote->SetText(text.String());
	_SetVisible(fReceiptBox, true);
}


void
ReadingView::_AnswerReceipt(bool send)
{
	if (!fHasMessage)
		return;
	if (send) {
		status_t status = sendan_send_read_receipt(fRef, false);
		if (status != B_OK) {
			BString text(B_TRANSLATE("The read receipt could not be sent: "
				"%error%"));
			text.ReplaceFirst("%error%", strerror(status));
			BAlert* alert = new BAlert(B_TRANSLATE("Read receipt"),
				text.String(), B_TRANSLATE("OK"), NULL, NULL,
				B_WIDTH_AS_USUAL, B_WARNING_ALERT);
			alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
			alert->Go(NULL);
			return;
		}
	}
	BNode node(&fRef);
	BString answer(send ? "sent" : "declined");
	node.WriteAttrString(SENDAN_ATTR_RECEIPT, &answer);
	_SetVisible(fReceiptBox, false);
}


void
ReadingView::_SetHeader(const char* subject, const char* from,
	const char* to, time_t when)
{
	_SetVisible(fHeader, true);
	_SetVisible(fEmptyBox, false);
	_SetVisible(fSheetBox, true);
	fSubject->SetText(subject != NULL && subject[0] != '\0' ? subject
		: B_TRANSLATE("(No subject)"));
	// "Name <address>": the name bold, the address after it.
	BString sender(from);
	BString name, address;
	int32 open = sender.FindLast('<');
	if (open > 0) {
		sender.CopyInto(name, 0, open);
		name.Trim();
		name.RemoveAll("\"");
		sender.CopyInto(address, open, sender.Length() - open);
	} else
		name = sender;
	fFromName->SetText(name);
	fFromAddress->SetText(address);
	fTo->SetText(to);
	BString date;
	if (when > 0) {
		BDateTimeFormat().Format(date, when, B_FULL_DATE_FORMAT,
			B_SHORT_TIME_FORMAT);
	}
	fDate->SetText(date);
}


void
ReadingView::_SetText(const char* text, bool html)
{
	_SetVisible(fNoteBox, html);
	fText->SetText(text);
	// Plain text in the fixed font at the plain size, as the mockup's
	// sheet; the text of an HTML message in the plain font. The font and
	// size of the settings, when chosen, for both.
	const SendanPrefs& prefs = sendan_prefs();
	BFont font(html ? be_plain_font : be_fixed_font);
	font.SetSize(be_plain_font->Size());
	if (prefs.readingFamily.Length() > 0)
		font.SetFamilyAndStyle(prefs.readingFamily.String(), NULL);
	if (prefs.readingSize > 0)
		font.SetSize(prefs.readingSize);
	rgb_color color = ui_color(B_DOCUMENT_TEXT_COLOR);
	fText->SetFontAndColor(0, fText->TextLength(), &font, B_FONT_ALL, &color);
	if (prefs.colorQuotes)
		_ColorQuotes();
	fText->ScrollToOffset(0);
}


void
ReadingView::_ColorQuotes()
{
	// A line that starts with '>' is a quote: the accent mixed into the
	// text colour, a step lighter for each level.
	rgb_color accent = ui_color(B_STATUS_BAR_COLOR);
	rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
	const char* all = fText->Text();
	int32 length = fText->TextLength();
	int32 start = 0;
	while (start < length) {
		const char* end = strchr(all + start, '\n');
		int32 stop = end != NULL ? end - all : length;
		int32 level = 0;
		for (int32 at = start; at < stop; at++) {
			if (all[at] == '>')
				level++;
			else if (all[at] != ' ')
				break;
		}
		if (level > 0) {
			rgb_color color = mix_color(text, accent,
				level % 2 == 1 ? 200 : 140);
			fText->SetFontAndColor(start, stop, NULL, 0, &color);
		}
		start = stop + 1;
	}
}


void
ReadingView::_ClearAttachments()
{
	while (BView* child = fAttachments->ChildAt(0)) {
		child->RemoveSelf();
		delete child;
	}
	fAttachmentData.MakeEmpty();
	if (!fAttachments->IsHidden(fAttachments))
		fAttachments->Hide();
}


void
ReadingView::_AddAttachment(const char* name, BMallocIO* data,
	const char* type)
{
	Attachment* attachment = new(std::nothrow) Attachment;
	if (attachment == NULL) {
		delete data;
		return;
	}
	attachment->name = name;
	attachment->type = type;
	attachment->data = data;
	if (!fAttachmentData.AddItem(attachment)) {
		delete attachment;
		return;
	}
	char size[64];
	string_for_size(data->BufferLength(), size, sizeof(size));
	BString label;
	label << name << " \xC2\xB7 " << size;
	BMessage* message = new BMessage(kMsgOpenAttachment);
	message->AddInt32("index", fAttachmentData.CountItems() - 1);
	BButton* button = new BButton(NULL, label.String(), message);
	button->SetTarget(this);
	float side = roundf(20 * unit());
	BBitmap* icon = r5_mime_icon_bitmap(type != NULL && type[0] != '\0'
		? type : "application/octet-stream", side);
	if (icon != NULL) {
		button->SetIcon(icon);
		delete icon;
	}
	fAttachmentRow->AddView(fAttachmentRow->CountItems(), button);
	if (fAttachments->IsHidden(fAttachments))
		fAttachments->Show();
}


void
ReadingView::_OpenAttachment(int32 index)
{
	Attachment* attachment = fAttachmentData.ItemAt(index);
	if (attachment == NULL)
		return;
	// A copy in the cache, opened by the program for its type. Nothing is
	// saved next to the message.
	BPath path;
	if (find_directory(B_USER_CACHE_DIRECTORY, &path) != B_OK
		|| path.Append("Sendan/attachments") != B_OK
		|| create_directory(path.Path(), 0700) != B_OK)
		return;
	BString name(attachment->name);
	name.ReplaceAll('/', '-');
	// A name the mail chose is never a path.
	if (name.IsEmpty() || name == "." || name == "..")
		name = B_TRANSLATE("Attachment");
	if (path.Append(name.String()) != B_OK)
		return;
	BFile file(path.Path(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	if (file.InitCheck() != B_OK)
		return;
	// Part of a message: only its owner reads it.
	file.SetPermissions(0600);
	file.Write(attachment->data->Buffer(), attachment->data->BufferLength());
	if (attachment->type.Length() > 0)
		BNodeInfo(&file).SetType(attachment->type.String());
	else
		update_mime_info(path.Path(), false, true, false);
	entry_ref ref;
	if (get_ref_for_path(path.Path(), &ref) == B_OK)
		be_roster->Launch(&ref);
}


status_t
ReadingView::Print()
{
	if (!fHasMessage)
		return B_ERROR;
	BPrintJob job(fSubject->Text());
	status_t status = job.ConfigJob();
	if (status != B_OK)
		return status;
	job.BeginJob();
	BRect page = job.PrintableRect();
	// The text page by page, at the width of the view (it is not wrapped
	// again for the paper).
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


void
ReadingView::PrefsChanged()
{
	if (!fHasMessage)
		return;
	entry_ref ref = fRef;
	ShowMessage(ref);
}


void
ReadingView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_MAIL_BODY_FETCHED:
		{
			entry_ref ref;
			if (message->FindRef("ref", &ref) != B_OK || ref != fRef)
				break;
			if (message->GetInt32("status", B_ERROR) != B_OK) {
				_SetText(B_TRANSLATE("The message could not be downloaded. "
					"Check the connection and try again."), false);
				break;
			}
			_Load();
			break;
		}
		case kMsgOpenAttachment:
			_OpenAttachment(message->GetInt32("index", -1));
			break;
		case kMsgReceiptSend:
		case kMsgReceiptDecline:
			_AnswerReceipt(message->what == kMsgReceiptSend);
			break;
		default:
			BView::MessageReceived(message);
			break;
	}
}
