/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Writan's Save as panel. The shape is Haiku's Icon-O-Matic SavePanel
	(src/apps/icon-o-matic/gui/SavePanel.cpp): a BFilePanel that is also a
	BHandler in its window, finds the panel's "text view" and "cancel
	button", moves the name up and puts a BMenuField with the formats on the
	button row. SendMessage() adds the chosen format to B_SAVE_REQUESTED.
*/


#include "SavePanel.h"

#include <Button.h>
#include <Catalog.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <TextControl.h>
#include <TranslatorFormats.h>
#include <TranslatorRoster.h>
#include <View.h>
#include <Window.h>

#include <document/DocumentDefs.h>

#include <math.h>

#include "WritanDefs.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SavePanel"


namespace Writan {


const char* kSaveFormatField = "writan:format";


static const uint32 kMsgFormat = 'qsfm';


struct save_format {
	uint32		format;
	const char*	extension;
	const char*	label;
};


// The order of the menu. ODT is Writan's default format (docs/WRITAN.md).
static const save_format kSaveFormats[] = {
	{ WRITAN_ODT_FORMAT, "odt",
		B_TRANSLATE_MARK("OpenDocument text (.odt)") },
	{ WRITAN_DOCX_FORMAT, "docx",
		B_TRANSLATE_MARK("Word document (.docx)") },
	{ WRITAN_RTF_FORMAT, "rtf", B_TRANSLATE_MARK("Rich text (.rtf)") },
	{ B_TRANSLATOR_TEXT, "txt", B_TRANSLATE_MARK("Plain text (.txt)") },
	{ BDocumentKit::R5_DOCUMENT_FORMAT, R5_DOCUMENT_EXTENSION,
		B_TRANSLATE_MARK("R5 document (.r5doc)") },
};
static const int32 kSaveFormatCount
	= sizeof(kSaveFormats) / sizeof(kSaveFormats[0]);


//! Whether a translator writes \a format; Writan writes its own format.
static bool
format_is_writable(uint32 format)
{
	if (format == BDocumentKit::R5_DOCUMENT_FORMAT)
		return true;

	BTranslatorRoster* roster = BTranslatorRoster::Default();
	translator_id* translators = NULL;
	int32 count = 0;
	if (roster->GetAllTranslators(&translators, &count) != B_OK)
		return false;

	bool found = false;
	for (int32 i = 0; i < count && !found; i++) {
		const translation_format* formats = NULL;
		int32 formatCount = 0;
		if (roster->GetOutputFormats(translators[i], &formats, &formatCount)
				!= B_OK)
			continue;
		for (int32 j = 0; j < formatCount; j++) {
			if (formats[j].type == format) {
				found = true;
				break;
			}
		}
	}
	delete[] translators;
	return found;
}


const char*
save_format_extension(uint32 format)
{
	for (int32 i = 0; i < kSaveFormatCount; i++) {
		if (kSaveFormats[i].format == format)
			return kSaveFormats[i].extension;
	}
	return NULL;
}


BString
name_for_save_format(const char* name, uint32 format)
{
	BString result(name);
	const char* extension = save_format_extension(format);
	if (extension == NULL)
		return result;

	// a known extension at the end goes, whatever the case
	BString lower(result);
	lower.ToLower();
	int32 dot = lower.FindLast('.');
	if (dot > 0) {
		BString old;
		lower.CopyInto(old, dot + 1, lower.Length() - dot - 1);
		bool known = old == "text";
		for (int32 i = 0; i < kSaveFormatCount && !known; i++)
			known = old == kSaveFormats[i].extension;
		if (known)
			result.Truncate(dot);
	}
	result << "." << extension;
	return result;
}


// #pragma mark - SavePanel


SavePanel::SavePanel(BMessenger* target)
	:
	BFilePanel(B_SAVE_PANEL, target, NULL, 0, false),
	BHandler("Writan save panel"),
	fFormatMenu(NULL),
	fFormatField(NULL)
{
	BWindow* window = Window();
	if (window == NULL || !window->Lock())
		return;

	window->AddHandler(this);
	_BuildMenu();

	BView* background = window->ChildAt(0);
	BButton* cancel = background != NULL
		? dynamic_cast<BButton*>(background->FindView("cancel button"))
		: NULL;
	BView* textView = background != NULL
		? background->FindView("text view") : NULL;
	if (cancel == NULL || textView == NULL) {
		// Not the panel this was written for: no menu, the name's
		// extension still picks the format.
		window->Unlock();
		return;
	}

	fFormatField = new BMenuField(textView->Frame(), "format",
		B_TRANSLATE("Format:"), fFormatMenu, true,
		B_FOLLOW_LEFT | B_FOLLOW_BOTTOM, B_WILL_DRAW | B_NAVIGABLE);
	fFormatField->SetDivider(be_plain_font->StringWidth(
		B_TRANSLATE("Format:")) + be_plain_font->Size() / 2);
	fFormatField->ResizeToPreferred();

	// the name and the files move up by the height of the menu's row
	float spacing = be_plain_font->Size() / 2;
	float height = fFormatField->Bounds().Height() + spacing;
	BView* poseView = background->FindView("PoseView");
	if (poseView != NULL)
		poseView->ResizeBy(0, -height);
	BView* countView = background->FindView("CountVw");
	if (countView != NULL)
		countView->MoveBy(0, -height);
	textView->MoveBy(0, -height);

	// the menu sits on the button row, centred on the buttons
	BRect cancelFrame = cancel->Frame();
	fFormatField->MoveTo(textView->Frame().left,
		floorf(cancelFrame.top + (cancelFrame.Height()
			- fFormatField->Bounds().Height()) / 2));
	background->AddChild(fFormatField);
	fFormatMenu->SetTargetForItems(this);

	window->Unlock();
}


SavePanel::~SavePanel()
{
	BWindow* window = Window();
	if (window != NULL && window->Lock()) {
		window->RemoveHandler(this);
		window->Unlock();
	}
}


void
SavePanel::SetFormat(uint32 format)
{
	BWindow* window = Window();
	if (window == NULL || !window->Lock())
		return;

	BMenuItem* marked = NULL;
	for (int32 i = 0; BMenuItem* item = fFormatMenu->ItemAt(i); i++) {
		if ((uint32)item->Message()->GetInt32("format", 0) == format) {
			marked = item;
			break;
		}
	}
	if (marked == NULL)
		marked = fFormatMenu->ItemAt(0);
	if (marked != NULL)
		marked->SetMarked(true);
	_AdjustExtension();

	window->Unlock();
}


uint32
SavePanel::Format() const
{
	BMenuItem* item = fFormatMenu != NULL ? fFormatMenu->FindMarked() : NULL;
	if (item == NULL)
		return 0;
	return (uint32)item->Message()->GetInt32("format", 0);
}


void
SavePanel::SendMessage(const BMessenger* target, BMessage* message)
{
	// only with the menu on screen: without it the name picks the format
	if (message != NULL && message->what == B_SAVE_REQUESTED
		&& fFormatField != NULL && Format() != 0)
		message->AddInt32(kSaveFormatField, (int32)Format());
	BFilePanel::SendMessage(target, message);
}


void
SavePanel::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgFormat:
			_AdjustExtension();
			break;
		default:
			BHandler::MessageReceived(message);
			break;
	}
}


void
SavePanel::_BuildMenu()
{
	fFormatMenu = new BPopUpMenu(B_TRANSLATE("Format"));
	for (int32 i = 0; i < kSaveFormatCount; i++) {
		if (!format_is_writable(kSaveFormats[i].format))
			continue;
		BMessage* message = new BMessage(kMsgFormat);
		message->AddInt32("format", (int32)kSaveFormats[i].format);
		fFormatMenu->AddItem(new BMenuItem(
			B_TRANSLATE_NOCOLLECT(kSaveFormats[i].label), message));
	}
	if (fFormatMenu->ItemAt(0) != NULL)
		fFormatMenu->ItemAt(0)->SetMarked(true);
}


//! The name gets the extension of the marked format. Under the lock.
void
SavePanel::_AdjustExtension()
{
	if (fFormatField == NULL)
		return;
	BView* background = Window()->ChildAt(0);
	BTextControl* textView = background != NULL
		? dynamic_cast<BTextControl*>(background->FindView("text view"))
		: NULL;
	if (textView == NULL)
		return;

	BString name = name_for_save_format(textView->Text(), Format());
	if (name != textView->Text())
		SetSaveText(name.String());
}


}	// namespace Writan
