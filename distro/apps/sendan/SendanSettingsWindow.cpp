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
#include "SendanSettingsWindow.h"

#include "Sendan.h"

#include <Bitmap.h>
#include <Button.h>
#include <Catalog.h>
#include <CharacterSet.h>
#include <CharacterSetRoster.h>
#include <CheckBox.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <MailSettings.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <ObjectList.h>
#include <PopUpMenu.h>
#include <ScrollView.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>

#include <mail_encoding.h>

#include <math.h>
#include <string.h>
#include <strings.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SendanSettingsWindow"


using BPrivate::BCharacterSet;
using BPrivate::BCharacterSetRoster;


enum {
	kMsgFamily			= 'pFam',
	kMsgSize			= 'pSiz',
	kMsgPrefMarkRead		= 'pMrd',
	kMsgColorQuotes		= 'pCqt',
	kMsgPrefReceipts		= 'pRcp',
	kMsgPrefToolbar		= 'pTlb',
	kMsgSendFrom		= 'pSfr',
	kMsgReplyFrom		= 'pRfr',
	kMsgSignature		= 'pSig',
	kMsgReplyLine		= 'pRln',
	kMsgSpellCheck		= 'pSpl',
	kMsgEncoding		= 'pEnc',
	kMsgAttributes		= 'pAtt',
	kMsgSignatureChosen	= 'pScs',
	kMsgSignatureEdited	= 'pSed',
	kMsgAddSignature	= 'pSad',
	kMsgDeleteSignature	= 'pSdl'
};

static const float kSizes[] = { 9, 10, 11, 12, 13, 14, 16, 18, 20 };
static const int32 kSizeCount = sizeof(kSizes) / sizeof(kSizes[0]);


static float
field_width()
{
	return roundf(240 * be_plain_font->Size() / 12);
}


// A bold heading over a group of settings, like a box title (Writan's).
static BStringView*
group_heading(const char* label)
{
	BStringView* heading = new BStringView(NULL, label);
	heading->SetFont(be_bold_font);
	return heading;
}


static void
mark_item(BMenu* menu, const char* field, int32 value)
{
	for (int32 i = 0; BMenuItem* item = menu->ItemAt(i); i++) {
		if (item->Message() != NULL
			&& item->Message()->GetInt32(field, -12345) == value) {
			item->SetMarked(true);
			return;
		}
	}
}


static void
mark_item(BMenu* menu, const char* field, const char* value)
{
	for (int32 i = 0; BMenuItem* item = menu->ItemAt(i); i++) {
		if (item->Message() != NULL
			&& strcmp(item->Message()->GetString(field, ""), value) == 0) {
			item->SetMarked(true);
			return;
		}
	}
}


/*!	A signature in the list: its name, and the file it is kept in. */
class SignatureItem : public BStringItem {
public:
	SignatureItem(const SendanSignature& signature)
		:
		BStringItem(signature.name.String()),
		fRef(signature.ref)
	{
	}

	const entry_ref& Ref() const
	{
		return fRef;
	}

private:
	entry_ref	fRef;
};


SendanSettingsWindow::SendanSettingsWindow()
	:
	BSettingsWindow(B_TRANSLATE("Sendan settings"),
		B_TRANSLATE_SYSTEM_NAME("Sendan")),
	fOriginal(sendan_prefs()),
	fShowing(false)
{
	AddPage("reading", B_TRANSLATE("Reading"),
		B_TRANSLATE("How messages look and when they count as read"),
		_ReadingPage());
	AddPage("writing", B_TRANSLATE("Writing"),
		B_TRANSLATE("Accounts, replies and signatures for new messages"),
		_WritingPage());
	AddPage("signatures", B_TRANSLATE("Signatures"),
		B_TRANSLATE("The signatures you add to messages"),
		_SignaturesPage());
	_Show(sendan_prefs());
	_FillSignatures(NULL);
}


SendanSettingsWindow::~SendanSettingsWindow()
{
}


BView*
SendanSettingsWindow::_ReadingPage()
{
	BPopUpMenu* fontMenu = new BPopUpMenu("font");
	BMessage* message = new BMessage(kMsgFamily);
	message->AddString("family", "");
	fontMenu->AddItem(new BMenuItem(B_TRANSLATE("Standard"), message));
	fontMenu->AddSeparatorItem();
	int32 count = count_font_families();
	for (int32 i = 0; i < count; i++) {
		font_family family;
		uint32 flags;
		if (get_font_family(i, &family, &flags) != B_OK)
			continue;
		message = new BMessage(kMsgFamily);
		message->AddString("family", family);
		fontMenu->AddItem(new BMenuItem(family, message));
	}
	fFont = new BMenuField("font", B_TRANSLATE("Font:"), fontMenu);

	BPopUpMenu* sizeMenu = new BPopUpMenu("size");
	message = new BMessage(kMsgSize);
	message->AddFloat("size", 0);
	message->AddInt32("tenths", 0);
	sizeMenu->AddItem(new BMenuItem(B_TRANSLATE("Standard"), message));
	sizeMenu->AddSeparatorItem();
	for (int32 i = 0; i < kSizeCount; i++) {
		BString label;
		label << (int32)kSizes[i];
		message = new BMessage(kMsgSize);
		message->AddFloat("size", kSizes[i]);
		message->AddInt32("tenths", (int32)(kSizes[i] * 10));
		sizeMenu->AddItem(new BMenuItem(label.String(), message));
	}
	fSize = new BMenuField("size", B_TRANSLATE("Size:"), sizeMenu);

	BPopUpMenu* readMenu = new BPopUpMenu("mark read");
	const char* reads[] = { B_TRANSLATE("At once"),
		B_TRANSLATE("After 2 seconds"), B_TRANSLATE("Never") };
	for (int32 i = 0; i < 3; i++) {
		message = new BMessage(kMsgPrefMarkRead);
		message->AddInt32("mark read", i);
		readMenu->AddItem(new BMenuItem(reads[i], message));
	}
	fMarkRead = new BMenuField("mark read", B_TRANSLATE("Mark as read:"),
		readMenu);
	fColorQuotes = new BCheckBox("color quotes",
		B_TRANSLATE("Colour quoted text"), new BMessage(kMsgColorQuotes));

	// Read receipts and the toolbar (docs/design/MAIL.md, decisions of
	// 10 Dec 2026, mail-mockup/sendan-rest.html).
	BPopUpMenu* receiptMenu = new BPopUpMenu("read receipts");
	const char* receipts[] = { B_TRANSLATE("Ask me"),
		B_TRANSLATE("Always send"), B_TRANSLATE("Never send") };
	for (int32 i = 0; i < 3; i++) {
		message = new BMessage(kMsgPrefReceipts);
		message->AddInt32("read receipts", i);
		receiptMenu->AddItem(new BMenuItem(receipts[i], message));
	}
	fReceipts = new BMenuField("read receipts",
		B_TRANSLATE("When a sender asks:"), receiptMenu);

	BPopUpMenu* toolbarMenu = new BPopUpMenu("toolbar");
	const char* toolbars[] = { B_TRANSLATE("Show icons & labels"),
		B_TRANSLATE("Show icons only"), B_TRANSLATE("Hide the toolbar") };
	for (int32 i = 0; i < 3; i++) {
		message = new BMessage(kMsgPrefToolbar);
		message->AddInt32("toolbar", i);
		toolbarMenu->AddItem(new BMenuItem(toolbars[i], message));
	}
	fToolbar = new BMenuField("toolbar", B_TRANSLATE("Toolbar:"),
		toolbarMenu);

	BMenuField* fields[] = { fFont, fSize, fMarkRead, fReceipts, fToolbar };
	for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
		fields[i]->CreateMenuBarLayoutItem()->SetExplicitMaxSize(
			BSize(field_width(), B_SIZE_UNSET));
	}

	BView* page = new BView("reading", 0);
	BLayoutBuilder::Grid<>(page, B_USE_SMALL_SPACING, B_USE_SMALL_SPACING)
		.Add(group_heading(B_TRANSLATE("Messages")), 0, 0, 3)
		.AddMenuField(fFont, 0, 1, B_ALIGN_RIGHT)
		.AddMenuField(fSize, 0, 2, B_ALIGN_RIGHT)
		.AddMenuField(fMarkRead, 0, 3, B_ALIGN_RIGHT)
		.Add(fColorQuotes, 1, 4, 2)
		.Add(group_heading(B_TRANSLATE("Read receipts")), 0, 5, 3)
		.AddMenuField(fReceipts, 0, 6, B_ALIGN_RIGHT)
		.Add(group_heading(B_TRANSLATE("Window")), 0, 7, 3)
		.AddMenuField(fToolbar, 0, 8, B_ALIGN_RIGHT)
		.AddGlue(2, 0, 1, 9)
		.AddGlue(0, 9, 3);
	return page;
}


BView*
SendanSettingsWindow::_WritingPage()
{
	BPopUpMenu* fromMenu = new BPopUpMenu("send from");
	BMessage* message = new BMessage(kMsgSendFrom);
	message->AddInt32("account", -1);
	fromMenu->AddItem(new BMenuItem(B_TRANSLATE("The default account"),
		message));
	BMailAccounts accounts;
	for (int32 i = 0; i < accounts.CountAccounts(); i++) {
		BMailAccountSettings* account = accounts.AccountAt(i);
		if (account == NULL || !account->HasOutbound())
			continue;
		message = new BMessage(kMsgSendFrom);
		message->AddInt32("account", account->AccountID());
		fromMenu->AddItem(new BMenuItem(account->ReturnAddress(), message));
	}
	fSendFrom = new BMenuField("send from", B_TRANSLATE("Send from:"),
		fromMenu);

	BPopUpMenu* replyMenu = new BPopUpMenu("reply from");
	message = new BMessage(kMsgReplyFrom);
	message->AddInt32("from mail", 0);
	replyMenu->AddItem(new BMenuItem(B_TRANSLATE("The default account"),
		message));
	message = new BMessage(kMsgReplyFrom);
	message->AddInt32("from mail", 1);
	replyMenu->AddItem(new BMenuItem(
		B_TRANSLATE("The account the mail came to"), message));
	fReplyFrom = new BMenuField("reply from", B_TRANSLATE("Reply from:"),
		replyMenu);

	fSignature = new BMenuField("signature", B_TRANSLATE("Signature:"),
		new BPopUpMenu("signature"));

	fReplyLine = new BTextControl("reply line", B_TRANSLATE("Start with:"),
		"", new BMessage(kMsgReplyLine));
	fReplyLine->SetModificationMessage(new BMessage(kMsgReplyLine));
	fReplyLine->TextView()->SetExplicitMinSize(BSize(
		roundf(field_width() * 4 / 3), B_SIZE_UNSET));
	fReplyLine->SetToolTip(B_TRANSLATE("%n is the name of the sender, %e "
		"the address, %d the date."));
	fSpellCheck = new BCheckBox("spell check",
		B_TRANSLATE("Check spelling while I type"),
		new BMessage(kMsgSpellCheck));

	BPopUpMenu* encodingMenu = new BPopUpMenu("encoding");
	// Haiku Mail's list (Prefs.cpp, _BuildEncodingMenu()).
	BCharacterSetRoster roster;
	BCharacterSet charset;
	while (roster.GetNextCharacterSet(&charset) == B_OK) {
		BString name(charset.GetPrintName());
		const char* mime = charset.GetMIMEName();
		if (mime != NULL)
			name << " (" << mime << ")";
		uint32 conversion = mime == NULL || strcasecmp(mime, "UTF-8") != 0
			? charset.GetConversionID() : B_MAIL_UTF8_CONVERSION;
		message = new BMessage(kMsgEncoding);
		message->AddInt32("encoding", (int32)conversion);
		encodingMenu->AddItem(new BMenuItem(name.String(), message));
	}
	message = new BMessage(kMsgEncoding);
	message->AddInt32("encoding", (int32)B_MAIL_US_ASCII_CONVERSION);
	encodingMenu->AddItem(new BMenuItem("US-ASCII", message));
	fEncoding = new BMenuField("encoding", B_TRANSLATE("Encoding:"),
		encodingMenu);
	fAttributes = new BCheckBox("attributes",
		B_TRANSLATE("Include file attributes in attachments"),
		new BMessage(kMsgAttributes));

	BMenuField* fields[] = { fSendFrom, fReplyFrom, fSignature, fEncoding };
	for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
		fields[i]->CreateMenuBarLayoutItem()->SetExplicitMaxSize(
			BSize(field_width(), B_SIZE_UNSET));
	}

	BView* page = new BView("writing", 0);
	BLayoutBuilder::Grid<>(page, B_USE_SMALL_SPACING, B_USE_SMALL_SPACING)
		.Add(group_heading(B_TRANSLATE("New messages")), 0, 0, 3)
		.AddMenuField(fSendFrom, 0, 1, B_ALIGN_RIGHT)
		.AddMenuField(fReplyFrom, 0, 2, B_ALIGN_RIGHT)
		.AddMenuField(fSignature, 0, 3, B_ALIGN_RIGHT)
		.Add(group_heading(B_TRANSLATE("Replies")), 0, 4, 3)
		.AddTextControl(fReplyLine, 0, 5, B_ALIGN_RIGHT)
		.Add(fSpellCheck, 1, 6, 2)
		.Add(group_heading(B_TRANSLATE("Sending")), 0, 7, 3)
		.AddMenuField(fEncoding, 0, 8, B_ALIGN_RIGHT)
		.Add(fAttributes, 1, 9, 2)
		.AddGlue(2, 0, 1, 10)
		.AddGlue(0, 10, 3);
	return page;
}


BView*
SendanSettingsWindow::_SignaturesPage()
{
	fSignatureList = new BListView("signatures");
	fSignatureList->SetSelectionMessage(new BMessage(kMsgSignatureChosen));
	BScrollView* listScroll = new BScrollView("signatures scroll",
		fSignatureList, 0, false, true);
	listScroll->SetExplicitMinSize(BSize(roundf(field_width() * 2 / 3),
		B_SIZE_UNSET));

	fSignatureName = new BTextControl("name", B_TRANSLATE("Name:"), "",
		NULL);
	fSignatureName->SetModificationMessage(
		new BMessage(kMsgSignatureEdited));
	fSignatureText = new BTextView("text");
	fSignatureText->SetStylable(false);
	fSignatureText->SetWordWrap(true);
	BScrollView* textScroll = new BScrollView("text scroll", fSignatureText,
		0, false, true);
	fAddSignature = new BButton("add", B_TRANSLATE("Add"),
		new BMessage(kMsgAddSignature));
	fDeleteSignature = new BButton("delete", B_TRANSLATE("Delete"),
		new BMessage(kMsgDeleteSignature));

	BView* page = new BView("signatures", 0);
	BLayoutBuilder::Group<>(page, B_HORIZONTAL, B_USE_SMALL_SPACING)
		.AddGroup(B_VERTICAL, B_USE_SMALL_SPACING, 0)
			.Add(listScroll, 1)
			.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING)
				.Add(fAddSignature)
				.Add(fDeleteSignature)
				.AddGlue()
			.End()
		.End()
		.AddGroup(B_VERTICAL, B_USE_SMALL_SPACING, 2)
			.Add(fSignatureName)
			.Add(textScroll, 1)
		.End();
	return page;
}


void
SendanSettingsWindow::_Show(const SendanPrefs& prefs)
{
	fShowing = true;
	mark_item(fFont->Menu(), "family", prefs.readingFamily.String());
	mark_item(fSize->Menu(), "tenths", (int32)(prefs.readingSize * 10));
	mark_item(fMarkRead->Menu(), "mark read", prefs.markRead);
	fColorQuotes->SetValue(prefs.colorQuotes);
	mark_item(fReceipts->Menu(), "read receipts", prefs.readReceipts);
	mark_item(fToolbar->Menu(), "toolbar", prefs.toolbar);
	mark_item(fSendFrom->Menu(), "account", prefs.sendFrom);
	mark_item(fReplyFrom->Menu(), "from mail", prefs.replyFromMail ? 1 : 0);
	mark_item(fSignature->Menu(), "name", prefs.signature.String());
	if (strcmp(fReplyLine->Text(), prefs.replyLine.String()) != 0)
		fReplyLine->SetText(prefs.replyLine.String());
	fSpellCheck->SetValue(prefs.spellCheck);
	mark_item(fEncoding->Menu(), "encoding", (int32)prefs.encoding);
	fAttributes->SetValue(prefs.attachAttributes);
	fShowing = false;
}


void
SendanSettingsWindow::_FillSignatures(const entry_ref* select)
{
	BObjectList<SendanSignature, true> signatures(8);
	sendan_get_signatures(&signatures);

	fShowing = true;
	for (int32 i = fSignatureList->CountItems(); i-- > 0;)
		delete fSignatureList->RemoveItem(i);
	int32 selected = -1;
	for (int32 i = 0; i < signatures.CountItems(); i++) {
		fSignatureList->AddItem(new SignatureItem(*signatures.ItemAt(i)));
		if (select != NULL && signatures.ItemAt(i)->ref == *select)
			selected = i;
	}
	if (selected >= 0)
		fSignatureList->Select(selected);
	fShowing = false;
	_ShowSignature();
	_FillSignatureMenu(signatures);
}


void
SendanSettingsWindow::_FillSignatureMenu(
	const BObjectList<SendanSignature, true>& signatures)
{
	// The signature menu of the Writing page.
	BMenu* menu = fSignature->Menu();
	while (BMenuItem* item = menu->RemoveItem((int32)0))
		delete item;
	BMessage* message = new BMessage(kMsgSignature);
	message->AddString("name", "");
	menu->AddItem(new BMenuItem(B_TRANSLATE("None"), message));
	for (int32 i = 0; i < signatures.CountItems(); i++) {
		message = new BMessage(kMsgSignature);
		message->AddString("name", signatures.ItemAt(i)->name);
		menu->AddItem(new BMenuItem(signatures.ItemAt(i)->name.String(), message));
	}
	menu->SetTargetForItems(this);
	mark_item(menu, "name", sendan_prefs().signature.String());
}


void
SendanSettingsWindow::_ShowSignature()
{
	SignatureItem* item = dynamic_cast<SignatureItem*>(
		fSignatureList->ItemAt(fSignatureList->CurrentSelection()));
	fShowing = true;
	if (item != NULL) {
		SendanSignature signature;
		BObjectList<SendanSignature, true> signatures(8);
		sendan_get_signatures(&signatures);
		for (int32 i = 0; i < signatures.CountItems(); i++) {
			if (signatures.ItemAt(i)->ref == item->Ref()) {
				fSignatureName->SetText(signatures.ItemAt(i)->name.String());
				fSignatureText->SetText(signatures.ItemAt(i)->text.String());
				break;
			}
		}
	} else {
		fSignatureName->SetText("");
		fSignatureText->SetText("");
	}
	fSignatureName->SetEnabled(item != NULL);
	fSignatureText->MakeEditable(item != NULL);
	fDeleteSignature->SetEnabled(item != NULL);
	fSavedName = fSignatureName->Text();
	fSavedText = fSignatureText->Text();
	fShowing = false;
}


void
SendanSettingsWindow::_SaveSignature()
{
	SignatureItem* item = dynamic_cast<SignatureItem*>(
		fSignatureList->ItemAt(fSignatureList->CurrentSelection()));
	if (item == NULL)
		return;
	// An arrow key or a modifier changes nothing: the file is written only
	// when the text or the name did change (code review R5, Dec 2026).
	if (fSavedName == fSignatureName->Text()
		&& fSavedText == fSignatureText->Text())
		return;
	entry_ref ref = item->Ref();
	BString oldName(item->Text());
	if (sendan_save_signature(&ref, fSignatureName->Text(),
			fSignatureText->Text()) != B_OK) {
		return;
	}
	fSavedName = fSignatureName->Text();
	fSavedText = fSignatureText->Text();
	if (oldName != fSignatureName->Text()) {
		item->SetText(fSignatureName->Text());
		fSignatureList->InvalidateItem(fSignatureList->IndexOf(item));
		// A renamed signature stays the one new messages get.
		if (sendan_prefs().signature == oldName) {
			sendan_prefs().signature = fSignatureName->Text();
			sendan_save_prefs();
		}
		BObjectList<SendanSignature, true> signatures(8);
		sendan_get_signatures(&signatures);
		_FillSignatureMenu(signatures);
	}
}


void
SendanSettingsWindow::_Changed()
{
	SetRevertEnabled(true);
	sendan_save_prefs();
}


void
SendanSettingsWindow::MessageReceived(BMessage* message)
{
	SendanPrefs& prefs = sendan_prefs();
	switch (message->what) {
		case kMsgSettings:
		{
			// Asked for again: this window, at the page asked for.
			const char* page = message->GetString("page", NULL);
			if (page != NULL)
				SelectPage(page);
			Activate();
			break;
		}
		case kMsgFamily:
			prefs.readingFamily = message->GetString("family", "");
			_Changed();
			break;
		case kMsgSize:
			prefs.readingSize = message->GetFloat("size", 0);
			_Changed();
			break;
		case kMsgPrefMarkRead:
			prefs.markRead = message->GetInt32("mark read",
				kMarkReadAfterDelay);
			_Changed();
			break;
		case kMsgColorQuotes:
			prefs.colorQuotes = fColorQuotes->Value() == B_CONTROL_ON;
			_Changed();
			break;
		case kMsgPrefReceipts:
			prefs.readReceipts = message->GetInt32("read receipts",
				kReceiptAsk);
			_Changed();
			break;
		case kMsgPrefToolbar:
			prefs.toolbar = message->GetInt32("toolbar",
				kToolbarIconsAndLabels);
			_Changed();
			break;
		case kMsgSendFrom:
			prefs.sendFrom = message->GetInt32("account", -1);
			_Changed();
			break;
		case kMsgReplyFrom:
			prefs.replyFromMail = message->GetInt32("from mail", 1) != 0;
			_Changed();
			break;
		case kMsgSignature:
			prefs.signature = message->GetString("name", "");
			_Changed();
			break;
		case kMsgReplyLine:
			if (fShowing)
				break;
			prefs.replyLine = fReplyLine->Text();
			_Changed();
			break;
		case kMsgSpellCheck:
			prefs.spellCheck = fSpellCheck->Value() == B_CONTROL_ON;
			_Changed();
			break;
		case kMsgEncoding:
			prefs.encoding = (uint32)message->GetInt32("encoding",
				(int32)B_MAIL_UTF8_CONVERSION);
			_Changed();
			break;
		case kMsgAttributes:
			prefs.attachAttributes = fAttributes->Value() == B_CONTROL_ON;
			_Changed();
			break;

		case kMsgSignatureChosen:
			if (!fShowing)
				_ShowSignature();
			break;
		case kMsgSignatureEdited:
			if (!fShowing)
				_SaveSignature();
			break;
		case kMsgAddSignature:
		{
			entry_ref ref;
			if (sendan_save_signature(&ref, B_TRANSLATE("New signature"), "")
					== B_OK) {
				_FillSignatures(&ref);
				fSignatureName->MakeFocus(true);
				fSignatureName->TextView()->SelectAll();
			}
			break;
		}
		case kMsgDeleteSignature:
		{
			SignatureItem* item = dynamic_cast<SignatureItem*>(
				fSignatureList->ItemAt(fSignatureList->CurrentSelection()));
			if (item == NULL)
				break;
			if (prefs.signature == item->Text()) {
				prefs.signature = "";
				sendan_save_prefs();
			}
			sendan_remove_signature(item->Ref());
			_FillSignatures(NULL);
			break;
		}
		default:
			BSettingsWindow::MessageReceived(message);
			break;
	}
}


void
SendanSettingsWindow::DispatchMessage(BMessage* message, BHandler* handler)
{
	BSettingsWindow::DispatchMessage(message, handler);
	// The signature text has no modification message: typing, pasting,
	// cutting or undoing in it saves.
	if (handler == fSignatureText && !fShowing
		&& (message->what == B_KEY_DOWN || message->what == B_PASTE
			|| message->what == B_CUT || message->what == B_UNDO)) {
		_SaveSignature();
	}
}


void
SendanSettingsWindow::Revert()
{
	sendan_prefs() = fOriginal;
	_Show(fOriginal);
	sendan_save_prefs();
	SetRevertEnabled(false);
}


void
SendanSettingsWindow::Defaults()
{
	// Which file types are installed is not a setting: Defaults keeps it,
	// or the next start would install them again over the person's choice
	// (code review W10).
	int32 typesVersion = sendan_prefs().typesVersion;
	sendan_default_prefs(&sendan_prefs());
	sendan_prefs().typesVersion = typesVersion;
	_Show(sendan_prefs());
	_Changed();
}


void
SendanSettingsWindow::PageSelected(const char* id)
{
	// Revert and Defaults cover Reading and Writing; a signature is saved
	// as it is typed.
	bool prefsPage = strcmp(id, "signatures") != 0;
	SetDefaultsEnabled(prefsPage);
	BSettingsWindow::PageSelected(id);
}


BBitmap*
SendanSettingsWindow::PageIcon(const char* id, float side)
{
	// Haiku Mail's pictures, as on the toolbar: Read, New and Signature.
	int32 icon = strcmp(id, "writing") == 0 ? kIconNew
		: strcmp(id, "signatures") == 0 ? kIconSignature : kIconRead;
	return sendan_mail_icon(icon, side);
}
