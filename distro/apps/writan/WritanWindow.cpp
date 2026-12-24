/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "WritanWindow.h"

#include <Alert.h>
#include <Application.h>
#include <Beep.h>
#include <Bitmap.h>
#include <BitmapStream.h>
#include <Button.h>
#include <CheckBox.h>
#include <Catalog.h>
#include <Clipboard.h>
#include <ControlLook.h>
#include <DataIO.h>
#include <Directory.h>
#include <File.h>
#include <FindDirectory.h>
#include <FilePanel.h>
#include <Language.h>
#include <LayoutBuilder.h>
#include <MenuBar.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <MimeType.h>
#include <Node.h>
#include <NodeInfo.h>
#include <fs_attr.h>

#include <R5UI.h>
#include <NodeMonitor.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <PrintJob.h>
#include <Roster.h>
#include <ScrollView.h>
#include <Spinner.h>
#include <StringView.h>
#include <TextView.h>
#include <TranslationUtils.h>
#include <TranslatorFormats.h>
#include <TranslatorRoster.h>
#include <UnicodeChar.h>

#include <Note.h>
#include <R5Icons.h>
#include <R5Spelling.h>
#include <R5Storage.h>
#include <SegmentedControl.h>
#include <ToolButton.h>
#include <WindowEffects.h>

#include <document/Block.h>
#include <document/ChartBlock.h>
#include <document/ContentsBlock.h>
#include <document/DocumentEdit.h>
#include <document/DocumentLimits.h>
#include <document/Flow.h>
#include <document/ImageBlock.h>
#include <document/Paragraph.h>
#include <document/Section.h>
#include <document/ShapeBlock.h>
#include <document/Style.h>
#include <document/Table.h>
#include <document/TextRun.h>

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <sys/stat.h>

#include <algorithm>
#include <new>

#include "ChartDataWindow.h"
#include "Chrome.h"
#include "FileFilters.h"
#include "PageView.h"
#include "Preferences.h"
#include "SavePanel.h"
#include "WritanDefs.h"
#include "SidePanel.h"
#include "CaseChange.h"
#include "Spelling.h"
#include "SymbolWindow.h"
#include "Templates.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "WritanWindow"


using BAppearanceKit::BSegmentedControl;
using BAppearanceKit::BToolButton;
using namespace BDocumentKit;


namespace Writan {


static const int32 kZoomSteps[] = { 25, 50, 75, 100, 125, 150, 200, 300, 400 };
static const int32 kZoomStepCount = sizeof(kZoomSteps) / sizeof(kZoomSteps[0]);
// The driver of the "Save as PDF" printer, and the attribute the print
// server keeps it in (PSRV_PRINTER_ATTR_DRV_NAME).
static const char* kPdfDriver = "PDF Writer";
static const char* kPrinterDriverAttribute = "Driver Name";
static const uint32 kMsgWindowClosed = 'qwcl';


/*!	Check of round 8, N13: `edit` with `next` joined after it, as one step
	of undo. A `next` that has nothing to change (B31, B_BAD_VALUE) is left
	out; when `next` could not be made (NULL, memory ran out) or failed
	otherwise, the result fails too, so PageView::Do() says why and nothing
	changes.
*/
static BDocumentEdit*
join_part(BDocumentEdit* edit, BDocumentEdit* next)
{
	if (next != NULL && next->InitCheck() == B_BAD_VALUE) {
		delete next;
		return edit;
	}
	if (edit == NULL) {
		delete next;
		return NULL;
	}
	return BDocumentEdit::Join(edit, next);
}


// The page numbers in a section's footer, as MSG_PAGE_NUMBERS counts them,
// and the paragraph that holds them (-1 for none).
static int32
footer_numbers(const BDocument* document, int32 section, int32* block)
{
	*block = -1;
	BFlow* flow = document->FlowAt(section, B_FOOTER_FLOW);
	if (flow == NULL)
		return 0;
	for (int32 b = 0; b < flow->CountBlocks(); b++) {
		if (flow->BlockAt(b)->Kind() != B_PARAGRAPH_BLOCK)
			continue;
		BParagraph* paragraph = static_cast<BParagraph*>(flow->BlockAt(b));
		bool number = false;
		bool count = false;
		bool words = false;
		for (int32 r = 0; r < paragraph->CountRuns(); r++) {
			const BTextRun* run = paragraph->RunAt(r);
			int32 field = run->Attributes().field;
			if (field == B_FIELD_PAGE_NUMBER)
				number = true;
			else if (field == B_FIELD_PAGE_COUNT)
				count = true;
			else {
				for (int32 i = 0; i < run->Length(); i++)
					words = words || !isspace((unsigned char)run->Text()[i]);
			}
		}
		if (number || count) {
			*block = b;
			return count ? 3 : words ? 2 : 1;
		}
	}
	return 0;
}


// #pragma mark - PrintView


// Draws one page at the origin, for BPrintJob. Hidden in the window.
class PrintView : public BView {
public:
	PrintView(const DocumentLayout& layout)
		:
		BView(BRect(0, 0, 10, 10), "print view", B_FOLLOW_NONE, B_WILL_DRAW),
		fLayout(layout),
		fPage(0)
	{
	}

	void SetPage(int32 page)
	{
		fPage = page;
	}

	virtual void Draw(BRect updateRect)
	{
		if (fPage < 0 || fPage >= fLayout.CountPages())
			return;
		BPoint offset = fLayout.PageAt(fPage).frame.LeftTop();
		fLayout.DrawWatermark(this, fPage, offset);
		fLayout.DrawText(this, fPage, offset);
	}

private:
	const DocumentLayout&	fLayout;
	int32					fPage;
};


// #pragma mark - preview


// Page 1 as Tracker's preview: a 128 by 128 WebP picture in Media:Thumbnail.
// Tracker (Thumbnails.cpp) shows it while Media:Thumbnail:CreationTime is
// later than the file's modification time, for any type of file.
static void
write_preview(BFile& file, const DocumentLayout& layout)
{
	if (layout.CountPages() == 0)
		return;
	const float kSize = 128;
		// Tracker's largest icon, the size it keeps a thumbnail at
	BRect page = layout.PageAt(0).frame;
	if (!page.IsValid() || page.Width() < 1 || page.Height() < 1)
		return;
	float scale = (kSize - 2) / std::max(page.Width(), page.Height());

	BBitmap bitmap(BRect(0, 0, kSize - 1, kSize - 1), B_RGBA32, true);
	if (bitmap.InitCheck() != B_OK)
		return;
	memset(bitmap.Bits(), 0, bitmap.BitsLength());
	BView* view = new(std::nothrow) BView(bitmap.Bounds(), "preview",
		B_FOLLOW_NONE, B_WILL_DRAW);
	if (view == NULL)
		return;
	if (!bitmap.Lock()) {
		delete view;
		return;
	}
	bitmap.AddChild(view);
	{
		float left = floorf((kSize - page.Width() * scale) / 2);
		float top = floorf((kSize - page.Height() * scale) / 2);
		view->SetOrigin(left - page.left * scale, top - page.top * scale);
		view->SetScale(scale);
		view->SetHighColor(255, 255, 255);
		view->FillRect(page);
		layout.DrawWatermark(view, 0);
		layout.DrawText(view, 0);
		view->SetScale(1);
		view->SetOrigin(0, 0);
		view->SetHighColor(160, 160, 160);
		view->StrokeRect(BRect(left, top, left + floorf(page.Width() * scale),
			top + floorf(page.Height() * scale)));
		view->Sync();
		bitmap.RemoveChild(view);
		bitmap.Unlock();
	}
	delete view;

	if (!r5_bitmap_has_visible_pixel(&bitmap)) {
		// the page drew as nothing: no preview, so Tracker shows the
		// document's icon instead of an empty spot
		file.RemoveAttr("Media:Thumbnail");
		file.RemoveAttr("Media:Thumbnail:CreationTime");
		return;
	}

	BBitmap* pointer = &bitmap;
	BBitmapStream stream(pointer);
	BMallocIO webp;
	status_t status = BTranslatorRoster::Default()->Translate(&stream, NULL,
		NULL, &webp, B_WEBP_FORMAT);
	stream.DetachBitmap(&pointer);
	if (status != B_OK)
		return;
	if (file.WriteAttr("Media:Thumbnail", B_RAW_TYPE, 0, webp.Buffer(),
			webp.BufferLength()) != (ssize_t)webp.BufferLength())
		return;
	// Tracker wants the creation time after the modification time, both in
	// seconds; writing attributes does not change the modification time.
	time_t modified;
	if (file.GetModificationTime(&modified) != B_OK)
		return;
	int64 created = (int64)modified + 1;
	file.WriteAttr("Media:Thumbnail:CreationTime", B_TIME_TYPE, 0, &created,
		sizeof(created));
}


// #pragma mark - documents


BDocument*
new_document()
{
	WritanPreferences preferences = writan_preferences();
	page_setup setup;
	default_page_setup(&setup, preferences.letter);
	character_attributes text;
	default_character_attributes(&text);
	strlcpy(text.family, preferences.fontFamily.String(), sizeof(text.family));
	text.size = preferences.fontSize;
	BDocument* document = new BDocument(setup, text);
	// A new document starts in Body text.
	document->AddStandardStyles();
	const BDocumentKit::BStyle* body = document->FindStyle("Body text",
		BDocumentKit::B_PARAGRAPH_STYLE_KIND);
	BParagraph* first = document->ParagraphAt(0, 0);
	if (body != NULL && first != NULL) {
		paragraph_attributes attributes = first->Attributes();
		attributes.style = body->ID();
		first->SetAttributes(attributes, BDocumentKit::B_PARAGRAPH_STYLE);
		document->ApplyStyles(first);
	}
	return document;
}


static bool
is_base_format(BPositionIO& stream)
{
	uint32 magic = 0;
	if (stream.ReadAt(0, &magic, sizeof(magic)) != sizeof(magic))
		return false;
	return B_BENDIAN_TO_HOST_INT32(magic) == R5_DOCUMENT_FORMAT;
}


status_t
load_document(const entry_ref& ref, BDocument** _document, uint32* _format,
	BMessage* lost)
{
	BFile file(&ref, B_READ_ONLY);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;

	BDocument* document = new_document();
	if (is_base_format(file)) {
		status = document->Unflatten(&file);
		*_format = R5_DOCUMENT_FORMAT;
	} else {
		BTranslatorRoster* roster = BTranslatorRoster::Default();
		translator_info info;
		status = roster->Identify(&file, NULL, &info, 0, NULL,
			R5_DOCUMENT_FORMAT);
		BMallocIO output;
		BMessage extension;
		if (status == B_OK) {
			file.Seek(0, SEEK_SET);
			status = roster->Translate(&file, &info, &extension, &output,
				R5_DOCUMENT_FORMAT);
		}
		const char* what;
		for (int32 i = 0; lost != NULL && extension.FindString(
				WRITAN_LOST_FIELD, i, &what) == B_OK; i++)
			lost->AddString(WRITAN_LOST_FIELD, what);
		if (status == B_OK) {
			output.Seek(0, SEEK_SET);
			status = document->Unflatten(&output);
			*_format = info.type;
		}
	}
	if (status != B_OK) {
		delete document;
		return status;
	}
	// A document from another program has no styles yet; the standard
	// ones are there to choose, the text keeps its look.
	document->AddStandardStyles();
	*_document = document;
	return B_OK;
}


static const char*
mime_for_format(uint32 format)
{
	switch (format) {
		case WRITAN_ODT_FORMAT:
			return WRITAN_ODT_MIME;
		case WRITAN_DOCX_FORMAT:
			return WRITAN_DOCX_MIME;
		case WRITAN_RTF_FORMAT:
			return "text/rtf";
		case B_TRANSLATOR_TEXT:
			return "text/plain";
		default:
			return R5_DOCUMENT_MIME_TYPE;
	}
}


// Attributes of a file bigger than this are not carried to the new file.
static const off_t kMaxKeptAttributeSize = 4 * 1024 * 1024;


//! Every attribute of `node`, as "name" plus "type" and "data" fields.
static void
read_attributes(BNode& node, BMessage* attributes)
{
	char name[B_ATTR_NAME_LENGTH];
	node.RewindAttrs();
	while (node.GetNextAttrName(name) == B_OK) {
		attr_info info;
		if (node.GetAttrInfo(name, &info) != B_OK || info.size < 0
			|| info.size > kMaxKeptAttributeSize)
			continue;
		std::vector<char> data(info.size + 1);
		if (node.ReadAttr(name, info.type, 0, &data[0], info.size)
				!= info.size)
			continue;
		attributes->AddString("name", name);
		attributes->AddInt32("type", info.type);
		attributes->AddData("data", B_RAW_TYPE, &data[0], info.size, false);
	}
}


static void
write_attributes(BNode& node, const BMessage& attributes)
{
	const char* name;
	for (int32 i = 0; attributes.FindString("name", i, &name) == B_OK; i++) {
		const void* data;
		ssize_t size;
		if (attributes.FindData("data", B_RAW_TYPE, i, &data, &size) != B_OK)
			continue;
		node.WriteAttr(name, attributes.GetInt32("type", i, B_RAW_TYPE), 0,
			data, size);
	}
}


// Autosave and the recovery copy wait this long without a change.
static const bigtime_t kAutosaveDelay = 3000000;
// Review 5.9: the word count waits for a pause in typing.
static const bigtime_t kRecountDelay = 300000;


/*!	A printer that writes PDF files, whatever its name: the first printer
	folder whose driver is the PDF writer. False when there is none.
*/
static bool
find_pdf_printer(BString* _name)
{
	BPath path;
	if (find_directory(B_USER_PRINTERS_DIRECTORY, &path) != B_OK)
		return false;
	BDirectory directory(path.Path());
	BEntry entry;
	while (directory.GetNextEntry(&entry) == B_OK) {
		BNode node(&entry);
		BString driver;
		if (node.InitCheck() != B_OK || !node.IsDirectory()
			|| node.ReadAttrString(kPrinterDriverAttribute, &driver) != B_OK
			|| driver != kPdfDriver)
			continue;
		char name[B_FILE_NAME_LENGTH];
		if (entry.GetName(name) != B_OK)
			continue;
		*_name = name;
		return true;
	}
	return false;
}


// The format a name asks for by its extension; ODT for any other name,
// which then gets ".odt".
static uint32
format_for_name(BString& name)
{
	BString lower(name);
	lower.ToLower();
	if (lower.EndsWith(".odt"))
		return WRITAN_ODT_FORMAT;
	if (lower.EndsWith(".docx"))
		return WRITAN_DOCX_FORMAT;
	if (lower.EndsWith(".rtf"))
		return WRITAN_RTF_FORMAT;
	if (lower.EndsWith(".txt") || lower.EndsWith(".text"))
		return B_TRANSLATOR_TEXT;
	if (lower.EndsWith("." R5_DOCUMENT_EXTENSION))
		return R5_DOCUMENT_FORMAT;
	name << ".odt";
	return WRITAN_ODT_FORMAT;
}


// #pragma mark - WritanWindow


WritanWindow::WritanWindow(BRect frame, const entry_ref* ref,
	BDocument* document, uint32 format, const char* recovery)
	:
	BWindow(frame, B_TRANSLATE_SYSTEM_NAME("Writan"), B_DOCUMENT_WINDOW,
		B_ASYNCHRONOUS_CONTROLS | B_AUTO_UPDATE_SIZE_LIMITS),
	fDocument(document != NULL ? document : new_document()),
	fHasRef(ref != NULL),
	fUntitledNumber(0),
	fFormat(ref != NULL ? format : WRITAN_ODT_FORMAT),
	fRecovered(recovery != NULL),
	fWatching(false),
	fQuitAfterSave(false),
	fHasLost(false),
	fLastChange(0),
	fWords(0),
	fPrintView(NULL),
	fSavePanel(NULL),
	fImagePanel(NULL),
	fLastObject(0),
	fTableMenu(NULL),
	fInsertTableItem(NULL),
	fInsertImageItem(NULL),
	fInsertMenu(NULL),
	fLayoutMenu(NULL),
	fColumnsMenu(NULL),
	fShapeMenu(NULL),
	fMergeItem(NULL),
	fAutosaveRunner(NULL),
	fRecountRunner(NULL),
	fRecountDue(0),
	fPrintSettings(NULL),
	fSpelling(new Spelling),
	fSkippedWord(false),
	fSpellingItem(NULL),
	fHyphenationItem(NULL),
	fLanguageMenu(NULL),
	fTrackItem(NULL),
	fShowCommentsItem(NULL)
{
	if (ref != NULL)
		fRef = *ref;
	if (recovery != NULL)
		fRecovery = recovery;
	memset(&fSavedTime, 0, sizeof(fSavedTime));

	WritanPreferences preferences = writan_preferences();
	fUnits = preferences.units;
	fAutosave = preferences.autosave;

	BAppearanceKit::set_window_glass(this, true);

	_BuildMenu();
	BView* toolbar = _BuildToolbar();
	fPageView = new PageView(fDocument, &fHistory);
	fPageView->SetZoom(preferences.zoom);
	BScrollView* scrollView = new BScrollView("scroll", fPageView, 0, true,
		true, B_NO_BORDER);
	fRuler = new Ruler();
	fSidePanel = new SidePanel();
	fStatusLine = new StatusLine();
	fFindBar = new FindBar();
	fHit = -1;

	fLostNote = new BAppearanceKit::BNote("");
	// No layout in the box: the note's height for width would give the
	// window's layout room to spare, which it then puts here.
	fLostBox = new BView("lost", 0);
	fLostBox->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fLostBox->AddChild(fLostNote);

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(fMenuBar)
		.Add(toolbar)
		.Add(fFindBar)
		.Add(fLostBox)
		.AddGroup(B_HORIZONTAL, 0)
			.AddGroup(B_VERTICAL, 0)
				.Add(fRuler)
				.Add(scrollView)
				.End()
			.Add(fSidePanel)
			.End()
		.Add(fStatusLine);

	fPrintView = new PrintView(fPageView->Layout());
	AddChild(fPrintView);
	fPrintView->Hide();
	fFindBar->Hide();
	fLostBox->Hide();

	if (!preferences.showPanel)
		fSidePanel->Hide();
	if (!preferences.showRuler)
		fRuler->Hide();
	fPanelItem->SetMarked(preferences.showPanel);
	fRulerItem->SetMarked(preferences.showRuler);

	fWords = fDocument->CountWords();
	fPageView->MakeFocus(true);
	_UpdateTitle();
	_UpdateControls(false);
	_CheckSpelling();
	if (fHasRef) {
		_Watch();
		be_roster->AddToRecentDocuments(&fRef, WRITAN_SIGNATURE);
	}
}


WritanWindow::~WritanWindow()
{
	if (fWatching)
		watch_node(&fWatched, B_STOP_WATCHING, this);
	delete fAutosaveRunner;
	delete fRecountRunner;
	delete fSavePanel;
	delete fImagePanel;
	delete fPrintSettings;
	delete fSpelling;
	if (fSymbols.IsValid())
		fSymbols.SendMessage(B_QUIT_REQUESTED);
	// The views go with the window; the page view does not use the document
	// any more.
	delete fDocument;
	fDocument = NULL;
}


/*!	A BStringView draws its text in B_OP_COPY, a box of the low colour around
	every letter on the glass; in B_OP_OVER only the letters are drawn.
*/
static void
draw_labels_over(BView* root)
{
	for (int32 i = 0; BView* child = root->ChildAt(i); i++) {
		if (dynamic_cast<BStringView*>(child) != NULL)
			child->SetDrawingMode(B_OP_OVER);
		draw_labels_over(child);
	}
}


void
WritanWindow::Show()
{
	BWindow::Show();
	if (Lock()) {
		BAppearanceKit::set_chrome_glass(fMenuBar, true);
		BAppearanceKit::set_chrome_glass(fToolbar, true);
		BAppearanceKit::set_chrome_glass(fSidePanel, true);
		BAppearanceKit::set_chrome_glass(fStatusLine, true);
		// Labels draw their text over the blur, as menu items do.
		draw_labels_over(fToolbar);
		draw_labels_over(fSidePanel);
		draw_labels_over(fStatusLine);
		// The ruler moves with every scroll and zoom; it draws its own
		// background, so it is not glass.
		// Now the views have their frames: the ruler, the side panel and the
		// toolbar get the values of the caret.
		_UpdateControls(false);
		Unlock();
	}
}


namespace {

// Insert > Table: the number of rows and columns, and a header row.
class InsertTableWindow : public BWindow {
public:
	InsertTableWindow(BWindow* parent)
		:
		BWindow(BRect(0, 0, 10, 10), B_TRANSLATE("Insert table"),
			B_TITLED_WINDOW_LOOK, B_MODAL_SUBSET_WINDOW_FEEL,
			B_NOT_RESIZABLE | B_NOT_ZOOMABLE | B_NOT_MINIMIZABLE
				| B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
		fParent(parent)
	{
		AddToSubset(parent);
		fRows = new BSpinner("rows", B_TRANSLATE("Rows:"), NULL);
		fRows->SetRange(1, BDocumentKit::kMaxTableRows);
		fRows->SetValue(3);
		fColumns = new BSpinner("columns", B_TRANSLATE("Columns:"), NULL);
		fColumns->SetRange(1, BDocumentKit::kMaxTableColumns);
		fColumns->SetValue(3);
		fHeader = new BCheckBox("header", B_TRANSLATE("Header row"), NULL);
		BButton* cancel = new BButton("cancel", B_TRANSLATE("Cancel"),
			new BMessage(B_QUIT_REQUESTED));
		BButton* insert = new BButton("insert", B_TRANSLATE("Insert"),
			new BMessage(MSG_INSERT_TABLE_SIZE));
		SetDefaultButton(insert);
		BLayoutBuilder::Group<>(this, B_VERTICAL)
			.SetInsets(B_USE_WINDOW_SPACING)
			.AddGrid()
				.Add(fRows->CreateLabelLayoutItem(), 0, 0)
				.Add(fRows->CreateTextViewLayoutItem(), 1, 0)
				.Add(fColumns->CreateLabelLayoutItem(), 0, 1)
				.Add(fColumns->CreateTextViewLayoutItem(), 1, 1)
				.Add(fHeader, 1, 2)
			.End()
			.AddGroup(B_HORIZONTAL)
				.AddGlue()
				.Add(cancel)
				.Add(insert)
			.End();
		CenterIn(parent->Frame());
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what != MSG_INSERT_TABLE_SIZE) {
			BWindow::MessageReceived(message);
			return;
		}
		BMessage size(MSG_INSERT_TABLE_SIZE);
		// Typed text the spinner has not taken yet counts too.
		fRows->SetValueFromText();
		fColumns->SetValueFromText();
		size.AddInt32("rows", fRows->Value());
		size.AddInt32("columns", fColumns->Value());
		size.AddBool("header", fHeader->Value() != 0);
		fParent.SendMessage(&size);
		Quit();
	}

private:
	BMessenger	fParent;
	BSpinner*	fRows;
	BSpinner*	fColumns;
	BCheckBox*	fHeader;
};


// Insert > Link and Insert > Bookmark: one line of text. The window gets
// `what` with the text as `field`; a link that is there can go.
class AskTextWindow : public BWindow {
public:
	AskTextWindow(BWindow* parent, const char* title, const char* label,
		const char* text, uint32 what, const char* field, bool remove)
		:
		BWindow(BRect(0, 0, 10, 10), title, B_TITLED_WINDOW_LOOK,
			B_MODAL_SUBSET_WINDOW_FEEL,
			B_NOT_RESIZABLE | B_NOT_ZOOMABLE | B_NOT_MINIMIZABLE
				| B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
		fParent(parent),
		fWhat(what),
		fField(field)
	{
		AddToSubset(parent);
		fText = new BTextControl("text", label, text, NULL);
		fText->TextView()->SetExplicitMinSize(BSize(
			be_plain_font->StringWidth("m") * 28, B_SIZE_UNSET));
		BButton* cancel = new BButton("cancel", B_TRANSLATE("Cancel"),
			new BMessage(B_QUIT_REQUESTED));
		BButton* ok = new BButton("ok", B_TRANSLATE("OK"),
			new BMessage(kMsgOK));
		BButton* removeButton = new BButton("remove",
			B_TRANSLATE("Remove link"), new BMessage(kMsgRemove));
		SetDefaultButton(ok);
		BLayoutBuilder::Group<>(this, B_VERTICAL)
			.SetInsets(B_USE_WINDOW_SPACING)
			.AddGrid()
				.Add(fText->CreateLabelLayoutItem(), 0, 0)
				.Add(fText->CreateTextViewLayoutItem(), 1, 0)
			.End()
			.AddGroup(B_HORIZONTAL)
				.Add(removeButton)
				.AddGlue()
				.Add(cancel)
				.Add(ok)
			.End();
		if (!remove)
			removeButton->Hide();
		fText->MakeFocus(true);
		CenterIn(parent->Frame());
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what != kMsgOK && message->what != kMsgRemove) {
			BWindow::MessageReceived(message);
			return;
		}
		BString text = message->what == kMsgOK ? fText->Text() : "";
		text.Trim();
		if (message->what == kMsgOK && text.IsEmpty())
			return;
		BMessage answer(fWhat);
		answer.AddString(fField, text);
		fParent.SendMessage(&answer);
		Quit();
	}

private:
	enum {
		kMsgOK		= 'aok ',
		kMsgRemove	= 'arem'
	};

	BMessenger	fParent;
	uint32		fWhat;
	const char*	fField;
	BTextControl*	fText;
};


// Insert > Cross-reference: a bookmark, and what to show of it.
class ReferenceWindow : public BWindow {
public:
	ReferenceWindow(BWindow* parent, const BDocument* document)
		:
		BWindow(BRect(0, 0, 10, 10), B_TRANSLATE("Insert cross-reference"),
			B_TITLED_WINDOW_LOOK, B_MODAL_SUBSET_WINDOW_FEEL,
			B_NOT_RESIZABLE | B_NOT_ZOOMABLE | B_NOT_MINIMIZABLE
				| B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
		fParent(parent)
	{
		AddToSubset(parent);
		BPopUpMenu* bookmarks = new BPopUpMenu(B_TRANSLATE("None"));
		for (int32 i = 0; i < document->CountBookmarks(); i++) {
			int32 id = document->BookmarkIDAt(i);
			document_location place;
			if (document->GetBookmarkLocation(id, &place) != B_OK)
				continue;
			BMessage* message = new BMessage('rbkm');
			message->AddInt32("bookmark", id);
			bookmarks->AddItem(new BMenuItem(document->BookmarkName(id),
				message));
		}
		if (bookmarks->CountItems() > 0)
			bookmarks->ItemAt(0)->SetMarked(true);
		fBookmarks = new BMenuField("bookmark", B_TRANSLATE("Bookmark:"),
			bookmarks);
		BPopUpMenu* forms = new BPopUpMenu("form");
		const char* kForms[] = { B_TRANSLATE("Page number"),
			B_TRANSLATE("Text"), B_TRANSLATE("Above or below") };
		for (int32 i = 0; i < 3; i++)
			forms->AddItem(new BMenuItem(kForms[i], NULL));
		forms->ItemAt(0)->SetMarked(true);
		fForm = new BMenuField("form", B_TRANSLATE("Show:"), forms);
		BButton* cancel = new BButton("cancel", B_TRANSLATE("Cancel"),
			new BMessage(B_QUIT_REQUESTED));
		BButton* insert = new BButton("insert", B_TRANSLATE("Insert"),
			new BMessage(MSG_REFERENCE));
		insert->SetEnabled(bookmarks->CountItems() > 0);
		SetDefaultButton(insert);
		BLayoutBuilder::Group<>(this, B_VERTICAL)
			.SetInsets(B_USE_WINDOW_SPACING)
			.AddGrid()
				.Add(fBookmarks->CreateLabelLayoutItem(), 0, 0)
				.Add(fBookmarks->CreateMenuBarLayoutItem(), 1, 0)
				.Add(fForm->CreateLabelLayoutItem(), 0, 1)
				.Add(fForm->CreateMenuBarLayoutItem(), 1, 1)
			.End()
			.AddGroup(B_HORIZONTAL)
				.AddGlue()
				.Add(cancel)
				.Add(insert)
			.End();
		CenterIn(parent->Frame());
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what != MSG_REFERENCE) {
			BWindow::MessageReceived(message);
			return;
		}
		BMenuItem* bookmark = fBookmarks->Menu()->FindMarked();
		BMenuItem* form = fForm->Menu()->FindMarked();
		if (bookmark == NULL || bookmark->Message() == NULL)
			return;
		BMessage reference(MSG_REFERENCE);
		reference.AddInt32("bookmark",
			bookmark->Message()->GetInt32("bookmark", 0));
		reference.AddInt32("form",
			form != NULL ? fForm->Menu()->IndexOf(form) : 0);
		fParent.SendMessage(&reference);
		Quit();
	}

private:
	BMessenger	fParent;
	BMenuField*	fBookmarks;
	BMenuField*	fForm;
};

}	// namespace


static BMenuItem*
add_item(BMenu* menu, const char* label, uint32 what, char shortcut = 0,
	uint32 modifiers = 0)
{
	BMenuItem* item = new BMenuItem(label, new BMessage(what), shortcut,
		modifiers);
	menu->AddItem(item);
	return item;
}


void
WritanWindow::_BuildMenu()
{
	fMenuBar = new BAppearanceKit::BChromeMenuBar("menu bar");

	BMenu* menu = new BMenu(B_TRANSLATE("File"));
	add_item(menu, B_TRANSLATE("New"), MSG_NEW, 'N');
	add_item(menu, B_TRANSLATE("New from template" B_UTF8_ELLIPSIS),
		MSG_NEW_FROM_TEMPLATE, 'N', B_SHIFT_KEY);
	add_item(menu, B_TRANSLATE("Open" B_UTF8_ELLIPSIS), MSG_OPEN, 'O');
	menu->AddSeparatorItem();
	add_item(menu, B_TRANSLATE("Save"), MSG_SAVE, 'S');
	add_item(menu, B_TRANSLATE("Save as" B_UTF8_ELLIPSIS), MSG_SAVE_AS, 'S',
		B_SHIFT_KEY);
	add_item(menu, B_TRANSLATE("Save as PDF" B_UTF8_ELLIPSIS),
		MSG_SAVE_AS_PDF);
	add_item(menu, B_TRANSLATE("Save as template" B_UTF8_ELLIPSIS),
		MSG_SAVE_AS_TEMPLATE);
	menu->AddSeparatorItem();
	add_item(menu, B_TRANSLATE("Page setup" B_UTF8_ELLIPSIS), MSG_PAGE_SETUP);
	add_item(menu, B_TRANSLATE("Print" B_UTF8_ELLIPSIS), MSG_PRINT, 'P');
	menu->AddSeparatorItem();
	add_item(menu, B_TRANSLATE("Close"), MSG_CLOSE, 'W');
	add_item(menu, B_TRANSLATE("Quit"), B_QUIT_REQUESTED, 'Q')
		->SetTarget(be_app);
	fMenuBar->AddItem(menu);

	menu = new BMenu(B_TRANSLATE("Edit"));
	fUndoItem = add_item(menu, B_TRANSLATE("Undo"), MSG_UNDO, 'Z');
	fRedoItem = add_item(menu, B_TRANSLATE("Redo"), MSG_REDO, 'Z',
		B_SHIFT_KEY);
	menu->AddSeparatorItem();
	fCutItem = add_item(menu, B_TRANSLATE("Cut"), B_CUT, 'X');
	fCopyItem = add_item(menu, B_TRANSLATE("Copy"), B_COPY, 'C');
	add_item(menu, B_TRANSLATE("Paste"), B_PASTE, 'V');
	menu->AddSeparatorItem();
	add_item(menu, B_TRANSLATE("Select all"), B_SELECT_ALL, 'A');
	menu->AddSeparatorItem();
	add_item(menu, B_TRANSLATE("Find and replace" B_UTF8_ELLIPSIS), MSG_FIND,
		'F');
	add_item(menu, B_TRANSLATE("Find next"), MSG_FIND_NEXT, 'G');
	add_item(menu, B_TRANSLATE("Find previous"), MSG_FIND_PREVIOUS, 'G',
		B_SHIFT_KEY);
	fMenuBar->AddItem(menu);

	menu = new BMenu(B_TRANSLATE("View"));
	fPanelItem = add_item(menu, B_TRANSLATE("Side panel"), MSG_TOGGLE_PANEL,
		'P', B_SHIFT_KEY);
	fRulerItem = add_item(menu, B_TRANSLATE("Ruler"), MSG_TOGGLE_RULER, 'R',
		B_SHIFT_KEY);
	menu->AddSeparatorItem();
	add_item(menu, B_TRANSLATE("Zoom in"), MSG_ZOOM_IN, '+');
	// Shortcuts match the typed character; on most keyboards '+' needs
	// Shift, which is "Bigger". Command and '=' zooms in as well.
	AddShortcut('=', 0, new BMessage(MSG_ZOOM_IN));
	add_item(menu, B_TRANSLATE("Zoom out"), MSG_ZOOM_OUT, '-');
	add_item(menu, B_TRANSLATE("Actual size"), MSG_ZOOM_ACTUAL, '0');
	fMenuBar->AddItem(menu);

	menu = new BMenu(B_TRANSLATE("Insert"));
	add_item(menu, B_TRANSLATE("Line break"), MSG_LINE_BREAK, B_ENTER,
		B_SHIFT_KEY);
	fInsertTableItem = add_item(menu, B_TRANSLATE("Table" B_UTF8_ELLIPSIS),
		MSG_INSERT_TABLE);
	fInsertImageItem = add_item(menu, B_TRANSLATE("Image" B_UTF8_ELLIPSIS),
		MSG_INSERT_IMAGE);
	add_item(menu, B_TRANSLATE("Text box"), MSG_INSERT_TEXT_BOX);
	fShapeMenu = new BMenu(B_TRANSLATE("Shape"));
	const char* kShapes[] = {
		B_TRANSLATE("Rectangle"), B_TRANSLATE("Ellipse"), B_TRANSLATE("Line"),
		B_TRANSLATE("Arrow")
	};
	for (int32 i = 0; i < 4; i++) {
		BMessage* shape = new BMessage(MSG_INSERT_SHAPE);
		shape->AddInt32("shape", i);
		fShapeMenu->AddItem(new BMenuItem(kShapes[i], shape));
	}
	menu->AddItem(fShapeMenu);
	add_item(menu, B_TRANSLATE("Chart"), MSG_INSERT_CHART);
	// Round 8: Option-Command-=, as Alt+= in Word.
	add_item(menu, B_TRANSLATE("Equation"), MSG_INSERT_EQUATION, '=',
		B_OPTION_KEY);
	menu->AddSeparatorItem();
	add_item(menu, B_TRANSLATE("Link" B_UTF8_ELLIPSIS), MSG_INSERT_LINK,
		'K');
	add_item(menu, B_TRANSLATE("Bookmark" B_UTF8_ELLIPSIS),
		MSG_INSERT_BOOKMARK);
	add_item(menu, B_TRANSLATE("Cross-reference" B_UTF8_ELLIPSIS),
		MSG_INSERT_REFERENCE);
	add_item(menu, B_TRANSLATE("Table of contents"), MSG_INSERT_CONTENTS);
	menu->AddSeparatorItem();
	add_item(menu, B_TRANSLATE("Footnote"), MSG_INSERT_FOOTNOTE);
	add_item(menu, B_TRANSLATE("Endnote"), MSG_INSERT_ENDNOTE);
	menu->AddSeparatorItem();
	add_item(menu, B_TRANSLATE("Symbol" B_UTF8_ELLIPSIS), MSG_INSERT_SYMBOL);
	fInsertMenu = menu;
	fMenuBar->AddItem(menu);

	menu = new BMenu(B_TRANSLATE("Format"));
	fFontMenu = new BMenu(B_TRANSLATE("Font"));
	fill_font_menu(fFontMenu, MSG_FONT_FAMILY, NULL);
	fFontMenu->SetRadioMode(true);
	menu->AddItem(fFontMenu);
	fSizeMenu = new BMenu(B_TRANSLATE("Size"));
	for (int32 i = 0; i < kFontSizeCount; i++) {
		// Review 6.8: in the locale's numbers.
		BString label = writan_format_point_size(kFontSizes[i], false);
		BMessage* message = new BMessage(MSG_FONT_SIZE);
		message->AddFloat("size", kFontSizes[i]);
		fSizeMenu->AddItem(new BMenuItem(label.String(), message));
	}
	fSizeMenu->SetRadioMode(true);
	menu->AddItem(fSizeMenu);
	add_item(menu, B_TRANSLATE("Bigger"), MSG_BIGGER, '+', B_SHIFT_KEY);
	add_item(menu, B_TRANSLATE("Smaller"), MSG_SMALLER, '-', B_SHIFT_KEY);
	menu->AddSeparatorItem();
	fBoldItem = add_item(menu, B_TRANSLATE("Bold"), MSG_BOLD, 'B');
	fItalicItem = add_item(menu, B_TRANSLATE("Italic"), MSG_ITALIC, 'I');
	fUnderlineItem = add_item(menu, B_TRANSLATE("Underline"), MSG_UNDERLINE,
		'U');
	fStrikeoutItem = add_item(menu, B_TRANSLATE("Strikethrough"), MSG_STRIKEOUT,
		'K', B_SHIFT_KEY);

	BMenu* colors = new BMenu(B_TRANSLATE("Text color"));
	for (int32 i = 0; i < kTextColorCount; i++) {
		BMessage* message = new BMessage(MSG_TEXT_COLOR);
		message->AddColor("color", kTextColors[i]);
		colors->AddItem(new BMenuItem(B_TRANSLATE_NOCOLLECT_ALL(
			kTextColorNames[i], "SidePanel", NULL), message));
	}
	menu->AddItem(colors);
	BMenu* highlights = new BMenu(B_TRANSLATE("Highlight"));
	for (int32 i = 0; i < kHighlightColorCount; i++) {
		BMessage* message = new BMessage(MSG_HIGHLIGHT);
		message->AddColor("color", kHighlightColors[i]);
		highlights->AddItem(new BMenuItem(B_TRANSLATE_NOCOLLECT_ALL(
			kHighlightColorNames[i], "SidePanel", NULL), message));
	}
	menu->AddItem(highlights);
	BMenu* changeCase = new BMenu(B_TRANSLATE("Change case"));
	const char* kCases[] = {
		B_TRANSLATE("Sentence case."), B_TRANSLATE("lowercase"),
		B_TRANSLATE("UPPERCASE"), B_TRANSLATE("Capitalize Each Word"),
		B_TRANSLATE("tOGGLE cASE")
	};
	for (int32 i = 0; i < 5; i++) {
		BMessage* message = new BMessage(MSG_CHANGE_CASE);
		message->AddInt32("case", i);
		changeCase->AddItem(new BMenuItem(kCases[i], message));
	}
	menu->AddItem(changeCase);
	menu->AddSeparatorItem();

	BMenu* align = new BMenu(B_TRANSLATE("Alignment"));
	const char* alignLabels[] = {
		B_TRANSLATE("Left"), B_TRANSLATE("Center"), B_TRANSLATE("Right"),
		B_TRANSLATE("Justify")
	};
	// Word's keys: Cmd+L, E, R, J. Shift+Cmd+E is Track changes and
	// Shift+Cmd+R the ruler.
	const char alignKeys[] = { 'L', 'E', 'R', 'J' };
	for (int32 i = 0; i < 4; i++) {
		BMessage* message = new BMessage(MSG_ALIGN);
		message->AddInt32("align", i);
		align->AddItem(new BMenuItem(alignLabels[i], message, alignKeys[i]));
	}
	menu->AddItem(align);
	BMenu* spacing = new BMenu(B_TRANSLATE("Line spacing"));
	const float spacings[] = { 1.0f, 1.15f, 1.5f, 2.0f };
	for (int32 i = 0; i < 4; i++) {
		BString label = writan_format_point_size(spacings[i], false);
		BMessage* message = new BMessage(MSG_LINE_SPACING);
		message->AddFloat("spacing", spacings[i]);
		spacing->AddItem(new BMenuItem(label.String(), message));
	}
	menu->AddItem(spacing);
	add_item(menu, B_TRANSLATE("Increase indent"), MSG_INDENT_MORE, ']');
	add_item(menu, B_TRANSLATE("Decrease indent"), MSG_INDENT_LESS, '[');
	menu->AddSeparatorItem();
	fBulletsItem = add_item(menu, B_TRANSLATE("Bulleted list"), MSG_BULLETS,
		'L', B_OPTION_KEY);
	fNumbersItem = add_item(menu, B_TRANSLATE("Numbered list"), MSG_NUMBERS,
		'N', B_OPTION_KEY);
	BMessage* styles = new BMessage(MSG_PANEL_TAB);
	styles->AddInt32("tab", SidePanel::kStylesTab);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Styles" B_UTF8_ELLIPSIS),
		styles));
	BMessage* paragraph = new BMessage(MSG_PANEL_TAB);
	paragraph->AddInt32("tab", SidePanel::kTextTab);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Paragraph" B_UTF8_ELLIPSIS),
		paragraph));
	fMenuBar->AddItem(menu);

	// Round 7: Layout, as in Word: columns, breaks and the page.
	menu = new BMenu(B_TRANSLATE("Layout"));
	BMenu* columns = new BMenu(B_TRANSLATE("Columns"));
	const char* kColumns[] = {
		B_TRANSLATE("One"), B_TRANSLATE("Two"), B_TRANSLATE("Three")
	};
	for (int32 i = 0; i < 3; i++) {
		BMessage* message = new BMessage(MSG_COLUMNS);
		message->AddInt32("columns", i + 1);
		columns->AddItem(new BMenuItem(kColumns[i], message));
	}
	columns->AddSeparatorItem();
	BMessage* moreColumns = new BMessage(MSG_PANEL_TAB);
	moreColumns->AddInt32("tab", SidePanel::kPageTab);
	columns->AddItem(new BMenuItem(B_TRANSLATE("More columns" B_UTF8_ELLIPSIS),
		moreColumns));
	fColumnsMenu = columns;
	menu->AddItem(columns);
	menu->AddSeparatorItem();
	add_item(menu, B_TRANSLATE("Section break"), MSG_SECTION_BREAK);
	add_item(menu, B_TRANSLATE("Column break"), MSG_COLUMN_BREAK);
	menu->AddSeparatorItem();
	BMessage* page = new BMessage(MSG_PANEL_TAB);
	page->AddInt32("tab", SidePanel::kPageTab);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Page" B_UTF8_ELLIPSIS), page));
	fLayoutMenu = menu;
	fMenuBar->AddItem(menu);

	// The table the caret is in.
	menu = new BMenu(B_TRANSLATE("Table"));
	add_item(menu, B_TRANSLATE("Insert table" B_UTF8_ELLIPSIS),
		MSG_INSERT_TABLE);
	menu->AddSeparatorItem();
	BMenuItem* item = add_item(menu, B_TRANSLATE("Insert row above"),
		MSG_TABLE_ROW);
	item->Message()->AddInt32("where", 0);
	item = add_item(menu, B_TRANSLATE("Insert row below"), MSG_TABLE_ROW);
	item->Message()->AddInt32("where", 1);
	item = add_item(menu, B_TRANSLATE("Insert column left"),
		MSG_TABLE_COLUMN);
	item->Message()->AddInt32("where", 0);
	item = add_item(menu, B_TRANSLATE("Insert column right"),
		MSG_TABLE_COLUMN);
	item->Message()->AddInt32("where", 1);
	menu->AddSeparatorItem();
	add_item(menu, B_TRANSLATE("Delete row"), MSG_TABLE_DELETE_ROW);
	add_item(menu, B_TRANSLATE("Delete column"), MSG_TABLE_DELETE_COLUMN);
	add_item(menu, B_TRANSLATE("Delete table"), MSG_TABLE_DELETE);
	menu->AddSeparatorItem();
	fMergeItem = add_item(menu, B_TRANSLATE("Merge cells"), MSG_TABLE_MERGE);
	add_item(menu, B_TRANSLATE("Split cell"), MSG_TABLE_SPLIT);
	fTableMenu = menu;
	fMenuBar->AddItem(menu);

	// Round 6: tracked changes and comments.
	menu = new BMenu(B_TRANSLATE("Review"));
	fTrackItem = add_item(menu, B_TRANSLATE("Track changes"),
		MSG_TRACK_CHANGES, 'E', B_SHIFT_KEY);
	menu->AddSeparatorItem();
	add_item(menu, B_TRANSLATE("Accept change"), MSG_ACCEPT_CHANGE);
	add_item(menu, B_TRANSLATE("Reject change"), MSG_REJECT_CHANGE);
	add_item(menu, B_TRANSLATE("Accept all changes"), MSG_ACCEPT_ALL);
	add_item(menu, B_TRANSLATE("Reject all changes"), MSG_REJECT_ALL);
	add_item(menu, B_TRANSLATE("Previous change"), MSG_PREVIOUS_CHANGE);
	add_item(menu, B_TRANSLATE("Next change"), MSG_NEXT_CHANGE);
	menu->AddSeparatorItem();
	add_item(menu, B_TRANSLATE("New comment"), MSG_NEW_COMMENT, 'M',
		B_SHIFT_KEY);
	add_item(menu, B_TRANSLATE("Delete comment"), MSG_DELETE_COMMENT);
	add_item(menu, B_TRANSLATE("Previous comment"), MSG_PREVIOUS_COMMENT);
	add_item(menu, B_TRANSLATE("Next comment"), MSG_NEXT_COMMENT);
	fShowCommentsItem = add_item(menu, B_TRANSLATE("Show comments"),
		MSG_SHOW_COMMENTS);
	fMenuBar->AddItem(menu);

	menu = new BMenu(B_TRANSLATE("Tools"));
	fSpellingItem = add_item(menu,
		B_TRANSLATE("Check spelling as you type"), MSG_CHECK_SPELLING);
	add_item(menu, B_TRANSLATE("Next misspelling"), MSG_NEXT_MISSPELLING,
		';');
	fLanguageMenu = new BMenu(B_TRANSLATE("Language"));
	menu->AddItem(fLanguageMenu);
	fHyphenationItem = add_item(menu, B_TRANSLATE("Hyphenation"),
		MSG_HYPHENATION);
	menu->AddSeparatorItem();
	BMenuItem* autoCorrect = add_item(menu,
		B_TRANSLATE("AutoCorrect options" B_UTF8_ELLIPSIS), MSG_SETTINGS);
	autoCorrect->Message()->AddString("page", "autocorrect");
	add_item(menu, B_TRANSLATE("Word count"), MSG_WORD_COUNT);
	menu->AddSeparatorItem();
	add_item(menu, B_TRANSLATE("Settings" B_UTF8_ELLIPSIS), MSG_SETTINGS,
		',');
	fMenuBar->AddItem(menu);

	menu = new BMenu(B_TRANSLATE("Help"));
	add_item(menu, B_TRANSLATE("About Writan"), MSG_ABOUT);
	fMenuBar->AddItem(menu);
}


// Toolbar buttons: flat, glass-friendly (BAppearanceKit::BToolButton, the
// mockup in PR #4802), not BButton faces with a frame.
static BToolButton*
glyph_button(const char* name, r5_glyph glyph, uint32 what, const char* tip)
{
	BToolButton* button = new BToolButton(name, (int32)glyph,
		what != 0 ? new BMessage(what) : NULL);
	button->SetToolTip(tip);
	return button;
}


static BToolButton*
letter_button(const char* name, const char* letter, uint16 face,
	uint32 what, const char* tip)
{
	BToolButton* button = new BToolButton(name, letter, new BMessage(what));
	// The mockup's letters: a serif at 15 at font size 12, in their own
	// face (B bold, I italic, U underlined).
	BFont font(be_plain_font);
	if (font.SetFamilyAndFace("Noto Serif", face) != B_OK)
		font.SetFace(face);
	font.SetSize(roundf(be_plain_font->Size() * 15 / 12));
	button->SetFont(&font);
	button->SetToggle(true);
	button->SetToolTip(tip);
	return button;
}


BView*
WritanWindow::_BuildToolbar()
{
	fToolbar = new BAppearanceKit::BChromeView("toolbar", B_HORIZONTAL,
		roundf(6 * be_plain_font->Size() / 12),
		BAppearanceKit::B_CHROME_EDGE_BOTTOM);

	fUndoButton = glyph_button("undo", R5_GLYPH_UNDO, MSG_UNDO,
		B_TRANSLATE("Undo"));
	fRedoButton = glyph_button("redo", R5_GLYPH_REDO, MSG_REDO,
		B_TRANSLATE("Redo"));

	BPopUpMenu* styleMenu = new BPopUpMenu(B_TRANSLATE("Body text"));
	fStyleField = new BMenuField("style", NULL, styleMenu);
	BMenuField* styleField = fStyleField;

	BPopUpMenu* fontMenu = new BPopUpMenu(B_TRANSLATE("Font"));
	fill_font_menu(fontMenu, MSG_FONT_FAMILY, NULL);
	fFontField = new BMenuField("font", NULL, fontMenu);
	BPopUpMenu* sizeMenu = new BPopUpMenu("11");
	for (int32 i = 0; i < kFontSizeCount; i++) {
		// Review 6.8: in the locale's numbers.
		BString label = writan_format_point_size(kFontSizes[i], false);
		BMessage* message = new BMessage(MSG_FONT_SIZE);
		message->AddFloat("size", kFontSizes[i]);
		sizeMenu->AddItem(new BMenuItem(label.String(), message));
	}
	fSizeField = new BMenuField("size", NULL, sizeMenu);

	fBoldButton = letter_button("bold", "B", B_BOLD_FACE, MSG_BOLD,
		B_TRANSLATE("Bold"));
	fItalicButton = letter_button("italic", "I", B_ITALIC_FACE, MSG_ITALIC,
		B_TRANSLATE("Italic"));
	fUnderlineButton = letter_button("underline", "U", B_UNDERSCORE_FACE,
		MSG_UNDERLINE, B_TRANSLATE("Underline"));
	fColorButton = letter_button("color", "A", B_REGULAR_FACE,
		MSG_TEXT_COLOR, B_TRANSLATE("Text color"));
	fColorButton->SetToggle(false);
	fColorButton->SetColorBar(make_color(0, 0, 0, 255));
	fHighlightButton = glyph_button("highlight", R5_GLYPH_HIGHLIGHT,
		MSG_HIGHLIGHT, B_TRANSLATE("Highlight"));
	fHighlightButton->SetColorBar(make_color(0, 0, 0, 0));

	fAlignment = new BSegmentedControl("alignment", new BMessage(MSG_ALIGN));
	fAlignment->AddSegment(NULL, R5_GLYPH_ALIGN_LEFT);
	fAlignment->AddSegment(NULL, R5_GLYPH_ALIGN_CENTER);
	fAlignment->AddSegment(NULL, R5_GLYPH_ALIGN_RIGHT);
	fAlignment->AddSegment(NULL, R5_GLYPH_ALIGN_JUSTIFY);
	fAlignment->SetFlags(fAlignment->Flags() & ~B_NAVIGABLE);
	fAlignment->SetAccentChosen(true);

	fBulletsButton = glyph_button("bullets", R5_GLYPH_BULLETED_LIST,
		MSG_BULLETS, B_TRANSLATE("Bulleted list"));
	fNumbersButton = glyph_button("numbers", R5_GLYPH_NUMBERED_LIST,
		MSG_NUMBERS, B_TRANSLATE("Numbered list"));
	BToolButton* bullets = fBulletsButton;
	BToolButton* numbers = fNumbersButton;
	BToolButton* table = glyph_button("table", R5_GLYPH_TABLE,
		MSG_INSERT_TABLE, B_TRANSLATE("Insert table"));
	BToolButton* image = glyph_button("image", R5_GLYPH_IMAGE,
		MSG_INSERT_IMAGE, B_TRANSLATE("Insert image"));
	fFindButton = glyph_button("find", R5_GLYPH_SEARCH, MSG_FIND,
		B_TRANSLATE("Find and replace"));
	BToolButton* find = fFindButton;
	fPanelButton = glyph_button("panel", R5_GLYPH_PANEL, MSG_TOGGLE_PANEL,
		B_TRANSLATE("Side panel"));

	// The widths of the mockup at font size 12: style 132, font 150,
	// size 58.
	float scale = be_plain_font->Size() / 12;
	BMenuField* fields[] = { styleField, fFontField, fSizeField };
	float widths[] = { 132, 150, 58 };
	for (int32 i = 0; i < 3; i++) {
		BSize size(roundf(widths[i] * scale), B_SIZE_UNSET);
		fields[i]->SetExplicitMinSize(size);
		fields[i]->SetExplicitMaxSize(size);
	}

	// One row 44 high at font size 12, groups divided by a thin line.
	BLayoutBuilder::Group<>(fToolbar)
		.SetInsets(roundf(10 * scale), roundf(8 * scale))
		.Add(fUndoButton)
		.Add(fRedoButton)
		.Add(writan_tool_separator())
		.Add(styleField)
		.Add(fFontField)
		.Add(fSizeField)
		.Add(writan_tool_separator())
		.Add(fBoldButton)
		.Add(fItalicButton)
		.Add(fUnderlineButton)
		.Add(fColorButton)
		.Add(fHighlightButton)
		.Add(writan_tool_separator())
		.Add(fAlignment)
		.Add(bullets)
		.Add(numbers)
		.Add(writan_tool_separator())
		.Add(table)
		.Add(image)
		.AddGlue()
		.Add(find)
		.Add(fPanelButton);
	return fToolbar;
}


//! New documents of this session, for "Document 2" and on, as in Word.
static int32 sUntitledCount = 0;


/*!	The file's name, or "Document" for a document not saved yet. A second
	unsaved document is "Document 2", and so on; a number is not used again.
*/
BString
WritanWindow::_DocumentName()
{
	if (fHasRef)
		return BString(fRef.name);
	if (fUntitledNumber == 0)
		fUntitledNumber = atomic_add(&sUntitledCount, 1) + 1;
	if (fUntitledNumber == 1)
		return BString(B_TRANSLATE("Document"));
	BString name(B_TRANSLATE("Document %number%"));
	BString number;
	number << fUntitledNumber;
	name.ReplaceFirst("%number%", number);
	return name;
}


void
WritanWindow::_UpdateTitle()
{
	BString name = _DocumentName();
	BString title(B_TRANSLATE("Writan - %document%"));
	title.ReplaceFirst("%document%", name);
	SetTitle(title);
	fPageView->SetFileName(name);
}


static void
mark_family(BMenu* menu, const char* family)
{
	BMenuItem* item = menu->FindItem(family);
	if (item != NULL) {
		if (!item->IsMarked())
			item->SetMarked(true);
	} else {
		BMenuItem* marked = menu->FindMarked();
		if (marked != NULL)
			marked->SetMarked(false);
	}
}


void
WritanWindow::_UpdateControls(bool scrolledOnly)
{
	// IsHidden(self): a view of a window that is not shown yet counts as
	// hidden otherwise.
	if (!fRuler->IsHidden(fRuler))
		fRuler->Update(fPageView, fUnits);
	if (scrolledOnly)
		return;

	character_attributes character = fPageView->CurrentAttributes();
	const paragraph_attributes& paragraph = fPageView->CurrentParagraph();
	BSection* section = fDocument->SectionAt(fPageView->CurrentSection());
	page_setup page;
	if (section != NULL)
		page = section->PageSetup();
	else
		default_page_setup(&page, false);

	mark_family(fFontField->Menu(), character.family);
	if (fFontField->Menu()->FindMarked() == NULL)
		fFontField->MenuItem()->SetLabel(character.family);
	BString size = writan_format_point_size(character.size, false);
	BMenuItem* sizeItem = fSizeField->Menu()->FindItem(size.String());
	if (sizeItem != NULL)
		sizeItem->SetMarked(true);
	else {
		BMenuItem* marked = fSizeField->Menu()->FindMarked();
		if (marked != NULL)
			marked->SetMarked(false);
		fSizeField->MenuItem()->SetLabel(size.String());
	}

	fBoldButton->SetValue((character.face & B_BOLD_FACE) != 0);
	fItalicButton->SetValue((character.face & B_ITALIC_FACE) != 0);
	fUnderlineButton->SetValue((character.face & B_UNDERSCORE_FACE) != 0);
	fColorButton->SetColorBar(character.color);
	fHighlightButton->SetColorBar(character.highlight);
	fAlignment->SetValue(paragraph.alignment);
	fPanelButton->SetValue(!fSidePanel->IsHidden(fSidePanel));
	_UpdateStyleMenu(paragraph.style);
	int32 listKind = _ListKind(paragraph);
	fBulletsButton->SetValue(listKind == BDocumentKit::B_BULLET_LIST);
	fNumbersButton->SetValue(listKind == BDocumentKit::B_NUMBERED_LIST);
	fFindButton->SetValue(!fFindBar->IsHidden(fFindBar));
	fUndoButton->SetEnabled(fHistory.CanUndo());
	fRedoButton->SetEnabled(fHistory.CanRedo());

	_UpdateObject();
	if (!fSidePanel->IsHidden(fSidePanel)) {
		fSidePanel->Update(character, paragraph, page, fUnits);
		fSidePanel->UpdateStyles(*fDocument, paragraph, character);
		int32 block;
		fSidePanel->SetPageNumbers(footer_numbers(fDocument,
			fPageView->CurrentSection(), &block));
	}

	// The language of the text at the caret; a click on it opens the list.
	BString language = Spelling::LanguageName(_CaretLanguage().String());
	fStatusLine->Update(fPageView->CurrentPage(),
		fPageView->Layout().CountPages(), fWords, language.String(),
		fPageView->Zoom());
}


void
WritanWindow::MenusBeginning()
{
	BWindow::MenusBeginning();
	fUndoItem->SetEnabled(fHistory.CanUndo());
	fRedoItem->SetEnabled(fHistory.CanRedo());
	fCutItem->SetEnabled(fPageView->HasSelection());
	fCopyItem->SetEnabled(fPageView->HasSelection());
	fPanelItem->SetMarked(!fSidePanel->IsHidden());
	fRulerItem->SetMarked(!fRuler->IsHidden());
	fSpellingItem->SetMarked(writan_preferences().checkSpelling);
	fHyphenationItem->SetMarked(fDocument->Hyphenation());
	fTrackItem->SetMarked(fDocument->TrackChanges());
	fShowCommentsItem->SetMarked(fPageView->ShowComments());
	fLanguageMenu->RemoveItems(0, fLanguageMenu->CountItems(), true);
	Spelling::AddLanguageItems(fLanguageMenu, _CaretLanguage().String(),
		this);

	// The Table menu works in a table; tables, images, shapes and charts
	// go outside a table cell or a text box. A chart in a table is made
	// from its numbers and goes after it.
	bool inCell = fPageView->Caret().cell != 0;
	document_location tableAt;
	BTable* currentTable;
	int32 tableRow;
	int32 tableColumn;
	bool inTable = _CurrentTable(&tableAt, &currentTable, &tableRow,
		&tableColumn);
	for (int32 i = 0; i < fTableMenu->CountItems(); i++) {
		BMenuItem* item = fTableMenu->ItemAt(i);
		if (item->Message() == NULL)
			continue;
		item->SetEnabled(item->Message()->what == MSG_INSERT_TABLE
			? !inCell : inTable);
	}
	document_location caret = fPageView->Caret();
	bool inBody = caret.flow == B_BODY_FLOW;
	bool inNote = caret.flow == B_NOTE_FLOW;
	fInsertTableItem->SetEnabled(!inCell && !inNote);
	fInsertImageItem->SetEnabled(!inCell && !inNote);
	fShapeMenu->SetEnabled(!inCell && !inNote);
	BMenu* menus[] = { fInsertMenu, fLayoutMenu };
	for (int32 i = 0; i < fInsertMenu->CountItems()
			+ fLayoutMenu->CountItems(); i++) {
		BMenuItem* item = i < fInsertMenu->CountItems()
			? menus[0]->ItemAt(i)
			: menus[1]->ItemAt(i - fInsertMenu->CountItems());
		if (item->Message() == NULL)
			continue;
		switch (item->Message()->what) {
			case MSG_INSERT_CONTENTS:
			case MSG_SECTION_BREAK:
			case MSG_COLUMN_BREAK:
				item->SetEnabled(inBody && !inCell);
				break;
			case MSG_INSERT_TEXT_BOX:
				item->SetEnabled(!inCell && !inNote);
				break;
			case MSG_INSERT_CHART:
				item->SetEnabled((!inCell || inTable) && !inNote);
				break;
			case MSG_INSERT_FOOTNOTE:
			case MSG_INSERT_ENDNOTE:
				item->SetEnabled(!inNote);
				break;
		}
	}
	document_location cells;
	int32 a, b, d, e;
	fMergeItem->SetEnabled(fPageView->CellSelection(&cells, &a, &b, &d, &e));
	// The columns of the section at the caret.
	int32 currentSection = fPageView->CurrentSection();
	if (currentSection >= 0 && currentSection < fDocument->CountSections()) {
		int32 count = fDocument->SectionAt(currentSection)->PageSetup().columns;
		for (int32 i = 0; i < 3; i++)
			fColumnsMenu->ItemAt(i)->SetMarked(i + 1 == std::max<int32>(1, count));
	}

	int32 listKind = _ListKind(fPageView->CurrentParagraph());
	fBulletsItem->SetMarked(listKind == BDocumentKit::B_BULLET_LIST);
	fNumbersItem->SetMarked(listKind == BDocumentKit::B_NUMBERED_LIST);

	character_attributes character = fPageView->CurrentAttributes();
	fBoldItem->SetMarked((character.face & B_BOLD_FACE) != 0);
	fItalicItem->SetMarked((character.face & B_ITALIC_FACE) != 0);
	fUnderlineItem->SetMarked((character.face & B_UNDERSCORE_FACE) != 0);
	fStrikeoutItem->SetMarked((character.face & B_STRIKEOUT_FACE) != 0);
	mark_family(fFontMenu, character.family);
	BString size = writan_format_point_size(character.size, false);
	BMenuItem* sizeItem = fSizeMenu->FindItem(size.String());
	if (sizeItem != NULL)
		sizeItem->SetMarked(true);
	else if (fSizeMenu->FindMarked() != NULL)
		fSizeMenu->FindMarked()->SetMarked(false);
}


void
WritanWindow::_ApplyPreferences()
{
	WritanPreferences preferences = writan_preferences();
	fUnits = preferences.units;
	fAutosave = preferences.autosave;
	_UpdateControls(false);
	_CheckSpelling();
}


// #pragma mark - formatting


void
WritanWindow::_Face(uint16 face, uint32 mask, BMessage* message)
{
	character_attributes attributes = fPageView->CurrentAttributes();
	bool on;
	if (message->FindBool("on", &on) != B_OK)
		on = (attributes.face & face) == 0;
	if (on)
		attributes.face |= face;
	else
		attributes.face &= ~face;
	// The side panel's style menu sets bold and italic in one step.
	bool italic;
	if (face == B_BOLD_FACE && message->FindBool("italic", &italic) == B_OK) {
		if (italic)
			attributes.face |= B_ITALIC_FACE;
		else
			attributes.face &= ~B_ITALIC_FACE;
		mask |= B_CHARACTER_ITALIC;
	}
	fPageView->SetCharacterAttributes(attributes, mask);
}


void
WritanWindow::_ColorMenu(bool highlight)
{
	BPopUpMenu* menu = new BPopUpMenu("colors", false, false);
	int32 count = highlight ? kHighlightColorCount : kTextColorCount;
	for (int32 i = 0; i < count; i++) {
		BMessage* message = new BMessage(highlight
			? MSG_HIGHLIGHT : MSG_TEXT_COLOR);
		message->AddColor("color", highlight
			? kHighlightColors[i] : kTextColors[i]);
		menu->AddItem(new BMenuItem(B_TRANSLATE_NOCOLLECT_ALL(highlight
			? kHighlightColorNames[i] : kTextColorNames[i], "SidePanel", NULL),
			message));
	}
	menu->SetTargetForItems(this);
	menu->SetAsyncAutoDestruct(true);
	BToolButton* button = highlight ? fHighlightButton : fColorButton;
	BPoint where = button->ConvertToScreen(button->Bounds().LeftBottom());
	menu->Go(where, true, false, true);
}


void
WritanWindow::_Zoom(int32 direction)
{
	int32 zoom = fPageView->Zoom();
	if (direction == 0)
		zoom = 100;
	else if (direction > 0) {
		for (int32 i = 0; i < kZoomStepCount; i++) {
			if (kZoomSteps[i] > zoom) {
				zoom = kZoomSteps[i];
				break;
			}
		}
	} else {
		for (int32 i = kZoomStepCount - 1; i >= 0; i--) {
			if (kZoomSteps[i] < zoom) {
				zoom = kZoomSteps[i];
				break;
			}
		}
	}
	fPageView->SetZoom(zoom);
}


// #pragma mark - files


bool
WritanWindow::IsDocument(const entry_ref& ref) const
{
	return fHasRef && fRef == ref;
}


bool
WritanWindow::IsUntouched() const
{
	return !fHasRef && !fRecovered && !fHistory.CanUndo();
}


bool
WritanWindow::_IsDirty() const
{
	return fRecovered || !fHistory.IsSaved();
}


bool
WritanWindow::_CanSaveInPlace() const
{
	if (!fHasRef)
		return false;
	// The name, the type and the contents agree: a name whose extension
	// stands for another format ("Document.txt" holding a Word document)
	// is not written over; Save opens Save as, whose Format menu puts the
	// right extension on the name, as Icon-O-Matic does.
	BString name(fRef.name);
	uint32 byName = format_for_name(name);
	if (name == fRef.name && byName != fFormat)
		return false;
	switch (fFormat) {
		case WRITAN_ODT_FORMAT:
		case WRITAN_DOCX_FORMAT:
		case WRITAN_RTF_FORMAT:
		case B_TRANSLATOR_TEXT:
		case R5_DOCUMENT_FORMAT:
			return true;
		default:
			return false;
	}
}


/*!	Writes the document to \a ref in \a format, with its attributes, and
	nothing else: the window's state stays as it is. The bytes go through
	r5_replace_file(), so a crash or a full disk leaves the old file whole.
*/
status_t
WritanWindow::_WriteFile(const entry_ref& ref, uint32 format)
{
	BMallocIO source;
	status_t status = fDocument->Flatten(&source);
	if (status != B_OK)
		return status;

	// Translated in memory first, so a failure leaves the file as it was.
	BMallocIO translated;
	BPositionIO* output = &source;
	if (format != R5_DOCUMENT_FORMAT) {
		source.Seek(0, SEEK_SET);
		// The pages of the headings and bookmarks, so a table of contents
		// and a page cross-reference are saved with their numbers (#4834).
		BMessage extension;
		fPageView->Layout().AddPageNumbers(&extension);
		status = BTranslatorRoster::Default()->Translate(&source, NULL,
			&extension, &translated, format);
		if (status != B_OK)
			return status;
		output = &translated;
	}

	// A link is followed: the file it points at is replaced, not the link.
	BEntry target(&ref, true);
	BPath path;
	status = target.GetPath(&path);
	if (status != B_OK)
		return status;
	// The replaced file is a new node: what the old one had beside the
	// text (the person's own attributes, its permissions) is read first
	// and put back.
	BMessage kept;
	mode_t permissions = 0;
	bool existed = false;
	{
		BNode old(path.Path());
		if (old.InitCheck() == B_OK) {
			existed = old.GetPermissions(&permissions) == B_OK;
			read_attributes(old, &kept);
		}
	}

	const BMallocIO* buffer = static_cast<const BMallocIO*>(output);
	// the type is on the file before it has its name, so Tracker never
	// sees it without one (a .docx drew with the generic icon)
	status = r5_replace_file_typed(path.Path(), buffer->Buffer(),
		buffer->BufferLength(), mime_for_format(format));
	if (status != B_OK)
		return status;

	BFile file(path.Path(), B_READ_WRITE);
	status = file.InitCheck();
	if (status != B_OK)
		return status;
	if (existed)
		file.SetPermissions(permissions);
	write_attributes(file, kept);

	BNodeInfo(&file).SetType(mime_for_format(format));

	// The document's facts as attributes, for Tracker's columns and
	// queries.
	BString title(fDocument->Title());
	file.WriteAttrString(R5_DOCUMENT_ATTR_TITLE, &title);
	BString author(fDocument->Author());
	file.WriteAttrString(R5_DOCUMENT_ATTR_AUTHOR, &author);
	int32 pages = fPageView->Layout().CountPages();
	file.WriteAttr(R5_DOCUMENT_ATTR_PAGES, B_INT32_TYPE, 0, &pages,
		sizeof(pages));
	int32 words = fDocument->CountWords();
	file.WriteAttr(R5_DOCUMENT_ATTR_WORDS, B_INT32_TYPE, 0, &words,
		sizeof(words));
	BString language(fDocument->Language());
	file.WriteAttrString(R5_DOCUMENT_ATTR_LANGUAGE, &language);
	BString documentStatus(fDocument->Status());
	file.WriteAttrString(R5_DOCUMENT_ATTR_STATUS, &documentStatus);
	file.Sync();
	write_preview(file, fPageView->Layout());
	return B_OK;
}


/*!	Writes the document to \a ref, the file this window shows or is about
	to show. The replaced file is a new node, so the node monitor moves
	with it.
*/
status_t
WritanWindow::_Write(const entry_ref& ref, uint32 format)
{
	bool watched = fWatching && ref == fRef;
	if (watched) {
		watch_node(&fWatched, B_STOP_WATCHING, this);
		fWatching = false;
	}
	status_t status = _WriteFile(ref, format);
	if (watched)
		_Watch();
	if (status != B_OK)
		return status;

	struct stat info;
	if (BEntry(&ref, true).GetStat(&info) == B_OK)
		fSavedTime = info.st_mtim;
	// What the file had and Writan could not keep is gone from it now.
	_ShowLost(NULL);
	return B_OK;
}


/*!	Whether autosave may write over the file itself: only when that loses
	nothing. The R5 document format keeps everything. ODT and DOCX keep
	what Writan has, unless the file had something Writan can't keep (the
	note above the page). RTF and plain text can't hold all of a document,
	so they get a recovery copy and are only written when the person saves.
*/
bool
WritanWindow::_CanAutosaveInPlace() const
{
	if (!_CanSaveInPlace())
		return false;
	switch (fFormat) {
		case R5_DOCUMENT_FORMAT:
			return true;
		case WRITAN_ODT_FORMAT:
		case WRITAN_DOCX_FORMAT:
			return !fHasLost;
		default:
			return false;
	}
}


status_t
WritanWindow::_Save()
{
	if (!_CanSaveInPlace()) {
		_SaveAs();
		return B_OK;
	}
	status_t status = _Write(fRef, fFormat);
	if (status != B_OK) {
		BString text(B_TRANSLATE("Couldn't save \"%name%\": %error%"));
		text.ReplaceFirst("%name%", fRef.name);
		text.ReplaceFirst("%error%", strerror(status));
		BAlert* alert = new BAlert(B_TRANSLATE("Save"), text,
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->Go(NULL);
		fQuitAfterSave = false;
		return status;
	}
	fHistory.MarkSaved();
	fRecovered = false;
	_RemoveRecovery();
	be_roster->AddToRecentDocuments(&fRef, WRITAN_SIGNATURE);
	if (fQuitAfterSave)
		PostMessage(B_QUIT_REQUESTED);
	return B_OK;
}


void
WritanWindow::_SaveAs()
{
	if (fSavePanel == NULL) {
		BMessenger target(this);
		fSavePanel = new Writan::SavePanel(&target);
	}
	fSavePanel->SetSaveText(_DocumentName());
	// The Format menu starts at the file's own format, else at the format
	// chosen last; it puts that format's extension on the name.
	fSavePanel->SetFormat(fHasRef ? fFormat
		: (uint32)writan_preferences().saveFormat);
	if (fHasRef) {
		BEntry entry(&fRef);
		BEntry parent;
		entry_ref directory;
		if (entry.GetParent(&parent) == B_OK
			&& parent.GetRef(&directory) == B_OK)
			fSavePanel->SetPanelDirectory(&directory);
	} else {
		// A new document starts in the person's Documents folder.
		BPath documents;
		if (r5_find_documents_directory(&documents, true) == B_OK)
			fSavePanel->SetPanelDirectory(documents.Path());
	}
	fSavePanel->Show();
}


status_t
WritanWindow::_SaveTo(const entry_ref& directoryRef, const char* fileName,
	uint32 chosenFormat)
{
	// The format chosen in the save panel's menu wins, and the name gets its
	// extension; without a choice the extension picks the format.
	BString name(fileName);
	uint32 format;
	if (chosenFormat != 0
		&& Writan::save_format_extension(chosenFormat) != NULL) {
		format = chosenFormat;
		name = Writan::name_for_save_format(fileName, format);
	} else
		format = format_for_name(name);
	BDirectory directory(&directoryRef);
	BEntry entry(&directory, name);
	if (name != fileName && entry.Exists()) {
		// The save panel asked about the typed name only; the extension
		// Writan added makes it another file.
		BString text(B_TRANSLATE("A file called \"%name%\" already exists. "
			"Replace it?"));
		text.ReplaceFirst("%name%", name);
		BAlert* alert = new BAlert(B_TRANSLATE("Save"), text,
			B_TRANSLATE("Cancel"), B_TRANSLATE("Replace"), NULL,
			B_WIDTH_AS_USUAL, B_WARNING_ALERT);
		alert->SetShortcut(0, B_ESCAPE);
		if (alert->Go() != 1) {
			fQuitAfterSave = false;
			return B_CANCELED;
		}
	}
	entry_ref ref;
	status_t status = entry.GetRef(&ref);
	if (status == B_OK)
		status = _Write(ref, format);
	if (status != B_OK) {
		BString text(B_TRANSLATE("Couldn't save \"%name%\": %error%"));
		text.ReplaceFirst("%name%", name);
		text.ReplaceFirst("%error%", strerror(status));
		BAlert* alert = new BAlert(B_TRANSLATE("Save"), text,
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->Go(NULL);
		fQuitAfterSave = false;
		return status;
	}
	if (fWatching) {
		watch_node(&fWatched, B_STOP_WATCHING, this);
		fWatching = false;
	}
	fRef = ref;
	fHasRef = true;
	fFormat = format;
	fHistory.MarkSaved();
	fRecovered = false;
	_RemoveRecovery();
	_UpdateTitle();
	_Watch();
	be_roster->AddToRecentDocuments(&fRef, WRITAN_SIGNATURE);
	if (fQuitAfterSave)
		PostMessage(B_QUIT_REQUESTED);
	return B_OK;
}


void
WritanWindow::_DocumentChanged()
{
	// Review 5.9: the words of the whole document are counted once typing
	// pauses, not on every key. The spelling stays at once: it reads its
	// cache, and waiting would make the marks blink while typing.
	fRecountDue = system_time() + kRecountDelay;
	if (fRecountRunner == NULL) {
		BMessage recount(MSG_RECOUNT);
		fRecountRunner = new BMessageRunner(BMessenger(this), &recount,
			kRecountDelay, 1);
	}
	if (!fFindBar->IsHidden(fFindBar))
		_FindAll();
	_CheckSpelling();
	// Autosave and the recovery copy wait for 3 seconds without a change.
	// One runner at a time: a keystroke only moves the time it waits for.
	fLastChange = system_time();
	if (fAutosaveRunner == NULL) {
		BMessage autosave(MSG_AUTOSAVE);
		fAutosaveRunner = new BMessageRunner(BMessenger(this), &autosave,
			kAutosaveDelay, 1);
	}
}


void
WritanWindow::_Recount()
{
	delete fRecountRunner;
	fRecountRunner = NULL;
	bigtime_t now = system_time();
	if (now < fRecountDue) {
		BMessage recount(MSG_RECOUNT);
		fRecountRunner = new BMessageRunner(BMessenger(this), &recount,
			fRecountDue - now, 1);
		return;
	}
	int32 words = fDocument->CountWords();
	if (words == fWords)
		return;
	fWords = words;
	fStatusLine->Update(fPageView->CurrentPage(),
		fPageView->Layout().CountPages(), fWords,
		Spelling::LanguageName(_CaretLanguage().String()).String(),
		fPageView->Zoom());
}


void
WritanWindow::_Autosave()
{
	delete fAutosaveRunner;
	fAutosaveRunner = NULL;
	bigtime_t waited = system_time() - fLastChange;
	if (waited < kAutosaveDelay) {
		BMessage autosave(MSG_AUTOSAVE);
		fAutosaveRunner = new BMessageRunner(BMessenger(this), &autosave,
			kAutosaveDelay - waited, 1);
		return;
	}
	if (!_IsDirty())
		return;
	if (fAutosave && _CanAutosaveInPlace()) {
		if (_Write(fRef, fFormat) == B_OK) {
			fHistory.MarkSaved();
			fRecovered = false;
			_RemoveRecovery();
			return;
		}
	}
	// Not written in place: a recovery copy, so a crash loses nothing.
	_WriteRecovery();
}


void
WritanWindow::_WriteRecovery()
{
	if (fRecovery.Length() == 0) {
		BString directory;
		if (writan_settings_directory(&directory, WRITAN_RECOVERY_DIR) != B_OK)
			return;
		char name[64];
		snprintf(name, sizeof(name), "%" B_PRIx64 "-%" B_PRId32 ".r5doc",
			(uint64)real_time_clock_usecs(), (int32)find_thread(NULL));
		fRecovery = BPath(directory.String(), name).Path();
	}
	BMallocIO buffer;
	if (fDocument->Flatten(&buffer) != B_OK)
		return;
	if (r5_replace_file(fRecovery.String(), buffer.Buffer(),
			buffer.BufferLength()) != B_OK)
		return;
	BNode node(fRecovery.String());
	if (node.InitCheck() == B_OK)
		BNodeInfo(&node).SetType(R5_DOCUMENT_MIME_TYPE);
}


void
WritanWindow::_RemoveRecovery()
{
	if (fRecovery.Length() == 0)
		return;
	BEntry(fRecovery.String()).Remove();
	fRecovery = "";
}


void
WritanWindow::_Watch()
{
	// Review 4.15: through a link, the file it points to.
	BEntry entry(&fRef, true);
	if (entry.GetNodeRef(&fWatched) != B_OK)
		return;
	fWatching = watch_node(&fWatched, B_WATCH_STAT | B_WATCH_NAME, this)
		== B_OK;
	struct stat info;
	if (entry.GetStat(&info) == B_OK)
		fSavedTime = info.st_mtim;
}


void
WritanWindow::_NodeMonitor(BMessage* message)
{
	int32 opcode = message->GetInt32("opcode", 0);
	switch (opcode) {
		case B_ENTRY_MOVED:
		{
			// Renamed or moved: the window follows the file.
			entry_ref ref;
			const char* name;
			if (message->FindInt32("device", &ref.device) == B_OK
				&& message->FindInt64("to directory", &ref.directory) == B_OK
				&& message->FindString("name", &name) == B_OK) {
				ref.set_name(name);
				fRef = ref;
				_UpdateTitle();
			}
			break;
		}
		case B_ENTRY_REMOVED:
		{
			// Review 4.15: the old file is no longer watched. A program
			// that saves beside the file and renames over it leaves a new
			// file in its place: that one is watched and offered.
			if (fWatching) {
				watch_node(&fWatched, B_STOP_WATCHING, this);
				fWatching = false;
			}
			if (BEntry(&fRef, true).Exists()) {
				_Watch();
				_OfferReload();
				break;
			}
			// The file is gone: the document stays open, untitled.
			fHasRef = false;
			fRecovered = true;
			_UpdateTitle();
			break;
		}
		case B_STAT_CHANGED:
		{
			int32 fields = message->GetInt32("fields", 0);
			if ((fields & B_STAT_MODIFICATION_TIME) == 0)
				break;
			struct stat info;
			if (BEntry(&fRef, true).GetStat(&info) != B_OK
				|| (info.st_mtim.tv_sec == fSavedTime.tv_sec
					&& info.st_mtim.tv_nsec == fSavedTime.tv_nsec))
				break;
			fSavedTime = info.st_mtim;
			_OfferReload();
			break;
		}
	}
}


void
WritanWindow::_OfferReload()
{
	BString text(B_TRANSLATE("\"%name%\" was changed in another "
		"program. Reload it? Your changes here will be lost."));
	text.ReplaceFirst("%name%", fRef.name);
	BAlert* alert = new BAlert(B_TRANSLATE("File changed"), text,
		B_TRANSLATE("Keep mine"), B_TRANSLATE("Reload"), NULL,
		B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetShortcut(0, B_ESCAPE);
	if (alert->Go() == 1)
		_Reload();
}


void
WritanWindow::SetLost(const BMessage& lost)
{
	_ShowLost(&lost);
}


/*!	The note above the page: what the file had that Writan cannot keep, so
	saving it loses them. Hidden when there is nothing.
*/
void
WritanWindow::_ShowLost(const BMessage* lost)
{
	static const struct {
		const char*	code;
		const char*	text;
	} kKinds[] = {
		{ "tracked changes", B_TRANSLATE_MARK("tracked changes") },
		{ "comments", B_TRANSLATE_MARK("comments") },
		{ "fields", B_TRANSLATE_MARK("fields") },
		{ "equations", B_TRANSLATE_MARK("equations") },
		{ "SmartArt", B_TRANSLATE_MARK("SmartArt") },
		{ "shapes", B_TRANSLATE_MARK("shapes") },
		{ "drawings", B_TRANSLATE_MARK("grouped drawings") },
		{ "charts", B_TRANSLATE_MARK("charts") },
		{ "objects", B_TRANSLATE_MARK("embedded objects") },
		{ "page headers", B_TRANSLATE_MARK("first-page and even-page "
			"headers and footers") },
		{ "pictures", B_TRANSLATE_MARK("pictures") },
		// Review 1.14: codes the readers sent that had no text here.
		{ "pictures in notes", B_TRANSLATE_MARK("pictures in footnotes and "
			"endnotes") },
		{ "sections", B_TRANSLATE_MARK("sections past the limit") },
		{ "picture positions", B_TRANSLATE_MARK("pictures centered or at the "
			"bottom of the page") },
		{ "table rows", B_TRANSLATE_MARK("table rows over the limit") },
		{ "parts", B_TRANSLATE_MARK("parts too large to open") },
		// Check of round 8, N11.
		{ "equation parts", B_TRANSLATE_MARK("equation rows, columns or "
			"nesting over the limit") }
	};
	std::vector<BString> items;
	for (size_t k = 0; k < sizeof(kKinds) / sizeof(kKinds[0]); k++) {
		const char* code;
		for (int32 i = 0; lost != NULL && lost->FindString(WRITAN_LOST_FIELD,
				i, &code) == B_OK; i++) {
			if (strcmp(code, kKinds[k].code) == 0) {
				items.push_back(B_TRANSLATE_NOCOLLECT(kKinds[k].text));
				break;
			}
		}
	}
	fHasLost = !items.empty();
	if (items.empty()) {
		if (!fLostBox->IsHidden(fLostBox))
			fLostBox->Hide();
		return;
	}
	BString list = items[0];
	for (size_t i = 1; i < items.size(); i++) {
		BString joined(i + 1 == items.size()
			? B_TRANSLATE("%list% and %item%") : B_TRANSLATE("%list%, %item%"));
		joined.ReplaceFirst("%list%", list);
		joined.ReplaceFirst("%item%", items[i]);
		list = joined;
	}
	BString text(B_TRANSLATE("Writan can't keep %list%. They will be removed "
		"when you save."));
	text.ReplaceFirst("%list%", list);
	fLostNote->SetText(text);
	if (fLostBox->IsHidden(fLostBox))
		fLostBox->Show();
	_SizeLost();
}


void
WritanWindow::FrameResized(float width, float height)
{
	BWindow::FrameResized(width, height);
	_SizeLost();
}


//! The note is only as high as its text at the window's width; its own
//! minimum is for a narrow column and leaves a gap here.
void
WritanWindow::_SizeLost()
{
	if (fLostBox->IsHidden(fLostBox))
		return;
	float inset = BControlLook::ComposeSpacing(B_USE_SMALL_SPACING);
	float width = Bounds().Width() - 2 * inset;
	float height;
	fLostNote->GetHeightForWidth(width, NULL, NULL, &height);
	fLostNote->MoveTo(inset, inset);
	fLostNote->ResizeTo(width, height);
	float boxHeight = height + 2 * inset;
	if (fLostBox->ExplicitMinSize().height != boxHeight) {
		fLostBox->SetExplicitMinSize(BSize(0, boxHeight));
		fLostBox->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, boxHeight));
	}
}


void
WritanWindow::_Reload()
{
	BDocument* document = NULL;
	uint32 format;
	BMessage lost;
	status_t status = load_document(fRef, &document, &format, &lost);
	if (status != B_OK) {
		// Review 4.15: the document here stays as it is, and says why.
		BString text(B_TRANSLATE("Couldn't open \"%name%\": %error%"));
		text.ReplaceFirst("%name%", fRef.name);
		text.ReplaceFirst("%error%", status == B_NO_TRANSLATOR
			? B_TRANSLATE("unsupported file type") : strerror(status));
		BAlert* alert = new BAlert(B_TRANSLATE("File changed"), text,
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->Go(NULL);
		return;
	}
	_ShowLost(&lost);
	*fDocument = *document;
	delete document;
	fFormat = format;
	fHistory.Clear();
	fHistory.MarkSaved();
	fWords = fDocument->CountWords();
	fPageView->DocumentReplaced();
	// Review 4.15: the file on disk is the document now: no recovery copy
	// of the old one, and the found places are found again.
	fRecovered = false;
	_RemoveRecovery();
	if (!fFindBar->IsHidden(fFindBar))
		_FindAll();
	_UpdateTitle();
	_UpdateControls(false);
	_CheckSpelling();
}


// The paper of a page of the layout, in points, as it lies.
BRect
WritanWindow::_PaperOf(int32 page) const
{
	const page_setup& setup = fPageView->Layout().PageAt(page).setup;
	return BRect(0, 0, setup.width, setup.height);
}


void
WritanWindow::_Print(bool pdf)
{
	// The job name becomes the PDF's name: "Report", not "Report.odt".
	BString title = _DocumentName();
	int32 dot = title.FindLast('.');
	if (dot > 0)
		title.Truncate(dot);
	BPrintJob job(title.String());
	BString printer;
	if (pdf) {
		// The "Save as PDF" printer, whatever printer is the default.
		if (!find_pdf_printer(&printer)) {
			BAlert* alert = new BAlert(B_TRANSLATE("Save as PDF"),
				B_TRANSLATE("There is no printer that saves PDF files. Add "
					"one with the \"Save as PDF\" type in Printers."),
				B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL,
				B_INFO_ALERT);
			alert->Go(NULL);
			return;
		}
		BMessage* settings = fPrintSettings != NULL
			? new BMessage(*fPrintSettings) : new BMessage;
		settings->RemoveName("current_printer");
		settings->AddString("current_printer", printer);
		// The print window says so in place of the printer's own paper.
		settings->SetString("r5:document_paper", printer);
		job.SetSettings(settings);
	} else if (fPrintSettings != NULL)
		job.SetSettings(new BMessage(*fPrintSettings));

	if (job.ConfigJob() != B_OK)
		return;
	if (pdf) {
		// Another printer can be chosen in the window. That prints on paper.
		BMessage* settings = job.Settings();
		pdf = printer == settings->GetString("current_printer", "");
		delete settings;
	}
	if (!pdf) {
		delete fPrintSettings;
		fPrintSettings = job.Settings();
	}

	const DocumentLayout& layout = fPageView->Layout();
	int32 first = std::max<int32>(1, job.FirstPage());
	int32 last = std::min<int32>(layout.CountPages(), job.LastPage());
	if (pdf && first <= last) {
		// A PDF has the pages of the document (owner, 24 Dec 2026): no paper
		// waits in a tray. One rectangle for each page, as sections can
		// differ. It lies as the page does, so nothing is left to turn.
		BMessage* settings = job.Settings();
		settings->RemoveName("paper_rect");
		settings->RemoveName("printable_rect");
		for (int32 page = first; page <= last; page++) {
			BRect paper = _PaperOf(page - 1);
			settings->AddRect("paper_rect", paper);
			settings->AddRect("printable_rect", paper);
		}
		settings->SetInt32("orientation", 0);
		job.SetSettings(settings);
	}
	BRect printable = job.PrintableRect();
	job.BeginJob();
	for (int32 page = first; page <= last && job.CanContinue(); page++) {
		fPrintView->SetPage(page - 1);
		if (pdf)
			printable = _PaperOf(page - 1);
		// The view's coordinates are those of the paper; the printable
		// area of the paper goes to the printable area of the page.
		job.DrawView(fPrintView, printable, B_ORIGIN);
		job.SpoolPage();
	}
	if (job.CanContinue())
		job.CommitJob();
}


// #pragma mark - messages


void
WritanWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case MSG_NEW:
		case MSG_NEW_FROM_TEMPLATE:
		case MSG_OPEN:
		case MSG_SETTINGS:
		case MSG_ABOUT:
			be_app->PostMessage(message);
			break;

		case MSG_SAVE:
			_Save();
			break;
		case MSG_SAVE_AS:
			_SaveAs();
			break;
		case MSG_SAVE_AS_TEMPLATE:
			(new AskTextWindow(this, B_TRANSLATE("Save as template"),
				B_TRANSLATE("Name:"), fDocument->Title(), MSG_TEMPLATE_NAME,
				"name", false))->Show();
			break;
		case MSG_TEMPLATE_NAME:
			_SaveAsTemplate(message->GetString("name", ""));
			break;
		case B_SAVE_REQUESTED:
		{
			entry_ref directory;
			const char* name;
			if (message->FindRef("directory", &directory) == B_OK
				&& message->FindString("name", &name) == B_OK) {
				uint32 format = (uint32)message->GetInt32(
					Writan::kSaveFormatField, 0);
				if (_SaveTo(directory, name, format) == B_OK && format != 0) {
					writan_change_preferences(
						[=](WritanPreferences& preferences) {
							preferences.saveFormat = (int32)format;
						});
				}
			}
			break;
		}
		case B_CANCEL:
			fQuitAfterSave = false;
			break;
		case MSG_SAVE_AS_PDF:
			_Print(true);
			break;
		case MSG_PRINT:
			_Print(false);
			break;
		case MSG_PAGE_SETUP:
			if (fSidePanel->IsHidden())
				fSidePanel->Show();
			fSidePanel->ShowTab(SidePanel::kPageTab);
			_UpdateControls(false);
			break;
		case MSG_CLOSE:
			PostMessage(B_QUIT_REQUESTED);
			break;

		case MSG_UNDO:
			fPageView->Undo();
			break;
		case MSG_REDO:
			fPageView->Redo();
			break;
		case B_CUT:
		case B_COPY:
		case B_PASTE:
		case B_SELECT_ALL:
		{
			// A field of the side panel keeps its own clipboard commands.
			BView* focus = CurrentFocus();
			if (focus != NULL && focus != fPageView
				&& dynamic_cast<BTextView*>(focus) != NULL) {
				focus->MessageReceived(message);
				break;
			}
			if (message->what == B_CUT)
				fPageView->Cut();
			else if (message->what == B_COPY)
				fPageView->Copy();
			else if (message->what == B_PASTE)
				fPageView->Paste();
			else
				fPageView->SelectAll();
			break;
		}

		case MSG_TOGGLE_PANEL:
		case MSG_TOGGLE_RULER:
		{
			BView* view = message->what == MSG_TOGGLE_PANEL
				? (BView*)fSidePanel : (BView*)fRuler;
			if (view->IsHidden())
				view->Show();
			else
				view->Hide();
			bool showPanel = !fSidePanel->IsHidden();
			bool showRuler = !fRuler->IsHidden();
			writan_change_preferences([=](WritanPreferences& preferences) {
				preferences.showPanel = showPanel;
				preferences.showRuler = showRuler;
			});
			_UpdateControls(false);
			break;
		}
		case MSG_PANEL_TAB:
			if (fSidePanel->IsHidden())
				fSidePanel->Show();
			fSidePanel->ShowTab(message->GetInt32("tab", SidePanel::kTextTab));
			_UpdateControls(false);
			break;
		case MSG_ZOOM_IN:
			_Zoom(1);
			break;
		case MSG_ZOOM_OUT:
			_Zoom(-1);
			break;
		case MSG_ZOOM_ACTUAL:
			_Zoom(0);
			break;
		case MSG_ZOOM_SET:
		{
			int32 zoom = message->GetInt32("be:value",
				message->GetInt32("zoom", 100));
			fPageView->SetZoom(zoom);
			break;
		}

		case MSG_LINE_BREAK:
			fPageView->InsertLineBreak();
			break;

		case MSG_BOLD:
			_Face(B_BOLD_FACE, B_CHARACTER_BOLD, message);
			break;
		case MSG_ITALIC:
			_Face(B_ITALIC_FACE, B_CHARACTER_ITALIC, message);
			break;
		case MSG_UNDERLINE:
			_Face(B_UNDERSCORE_FACE, B_CHARACTER_UNDERLINE, message);
			break;
		case MSG_STRIKEOUT:
			_Face(B_STRIKEOUT_FACE, B_CHARACTER_STRIKEOUT, message);
			break;
		case MSG_FONT_FAMILY:
		{
			const char* family;
			if (message->FindString("family", &family) != B_OK)
				break;
			character_attributes attributes;
			default_character_attributes(&attributes);
			strlcpy(attributes.family, family, sizeof(attributes.family));
			fPageView->SetCharacterAttributes(attributes, B_CHARACTER_FAMILY);
			fPageView->MakeFocus(true);
			break;
		}
		case MSG_FONT_SIZE:
		case MSG_BIGGER:
		case MSG_SMALLER:
		{
			float size = fPageView->CurrentAttributes().size;
			if (message->what == MSG_FONT_SIZE)
				size = message->GetFloat("size", size);
			else if (message->what == MSG_BIGGER) {
				for (int32 i = 0; i < kFontSizeCount; i++) {
					if (kFontSizes[i] > size) {
						size = kFontSizes[i];
						break;
					}
				}
			} else {
				for (int32 i = kFontSizeCount - 1; i >= 0; i--) {
					if (kFontSizes[i] < size) {
						size = kFontSizes[i];
						break;
					}
				}
			}
			character_attributes attributes;
			default_character_attributes(&attributes);
			attributes.size = size;
			fPageView->SetCharacterAttributes(attributes, B_CHARACTER_SIZE);
			if (message->what == MSG_FONT_SIZE)
				fPageView->MakeFocus(true);
			break;
		}
		case MSG_TEXT_COLOR:
		case MSG_HIGHLIGHT:
		{
			bool highlight = message->what == MSG_HIGHLIGHT;
			rgb_color color;
			if (message->FindColor("color", &color) != B_OK) {
				// The toolbar button: choose a colour first.
				_ColorMenu(highlight);
				break;
			}
			character_attributes attributes;
			default_character_attributes(&attributes);
			if (highlight)
				attributes.highlight = color;
			else
				attributes.color = color;
			fPageView->SetCharacterAttributes(attributes,
				highlight ? B_CHARACTER_HIGHLIGHT : B_CHARACTER_COLOR);
			break;
		}

		case MSG_ALIGN:
		{
			paragraph_attributes attributes = fPageView->CurrentParagraph();
			attributes.alignment = message->GetInt32("align",
				message->GetInt32("be:value", 0));
			fPageView->SetParagraphAttributes(attributes,
				B_PARAGRAPH_ALIGNMENT);
			fPageView->MakeFocus(true);
			break;
		}
		case MSG_LINE_SPACING:
		{
			paragraph_attributes attributes = fPageView->CurrentParagraph();
			attributes.line_spacing = message->GetFloat("spacing", 1);
			fPageView->SetParagraphAttributes(attributes,
				B_PARAGRAPH_LINE_SPACING);
			break;
		}
		case MSG_PARAGRAPH:
		{
			bool hyphenate;
			if (message->FindBool("hyphenate", &hyphenate) == B_OK) {
				_HyphenateParagraphs(hyphenate);
				break;
			}
			paragraph_attributes attributes = fPageView->CurrentParagraph();
			attributes.space_before = message->GetFloat("space_before",
				attributes.space_before);
			attributes.space_after = message->GetFloat("space_after",
				attributes.space_after);
			attributes.left_indent = message->GetFloat("left_indent",
				attributes.left_indent);
			attributes.right_indent = message->GetFloat("right_indent",
				attributes.right_indent);
			attributes.first_line_indent = message->GetFloat(
				"first_line_indent", attributes.first_line_indent);
			fPageView->SetParagraphAttributes(attributes,
				message->GetInt32("mask", B_PARAGRAPH_ALL));
			break;
		}
		case MSG_INDENT_MORE:
		case MSG_INDENT_LESS:
		{
			paragraph_attributes attributes = fPageView->CurrentParagraph();
			// In a list, the level changes.
			if (attributes.list != 0) {
				_ListLevel(message->what == MSG_INDENT_MORE ? 1 : -1);
				break;
			}
			float step = message->what == MSG_INDENT_MORE ? 36 : -36;
			attributes.left_indent = std::max(0.0f,
				attributes.left_indent + step);
			fPageView->SetParagraphAttributes(attributes,
				B_PARAGRAPH_LEFT_INDENT);
			break;
		}
		case MSG_PARAGRAPH_STYLE:
		{
			BDocumentEdit* edit = BDocumentEdit::SetParagraphStyle(fDocument,
				fPageView->Selection(), message->GetInt32("style", 0));
			if (edit != NULL)
				fPageView->Do(edit);
			fPageView->MakeFocus(true);
			break;
		}
		case MSG_CHARACTER_STYLE:
		{
			if (!fPageView->HasSelection())
				break;
			BDocumentEdit* edit = BDocumentEdit::SetCharacterStyle(fDocument,
				fPageView->Selection(), message->GetInt32("style", 0));
			if (edit != NULL)
				fPageView->Do(edit);
			fPageView->MakeFocus(true);
			break;
		}
		case MSG_NEW_STYLE:
			_NewStyle();
			break;
		case MSG_MATCH_STYLE:
			_MatchStyle(message->GetInt32("style",
				fPageView->CurrentParagraph().style));
			break;
		case MSG_BULLETS:
			_SetList(_ListKind(fPageView->CurrentParagraph())
				== BDocumentKit::B_BULLET_LIST ? -1
					: BDocumentKit::B_BULLET_LIST,
				BDocumentKit::B_NUMBER_DECIMAL);
			break;
		case MSG_NUMBERS:
			_SetList(_ListKind(fPageView->CurrentParagraph())
				== BDocumentKit::B_NUMBERED_LIST ? -1
					: BDocumentKit::B_NUMBERED_LIST,
				BDocumentKit::B_NUMBER_DECIMAL);
			break;
		case MSG_LIST_FORMAT:
			_SetList(message->GetInt32("kind", -1),
				message->GetInt32("number", BDocumentKit::B_NUMBER_DECIMAL));
			break;
		case MSG_LIST_LEVEL:
			_ListLevel(message->GetInt32("delta", 1));
			break;

		case MSG_FIND:
			if (fFindBar->IsHidden(fFindBar))
				fFindBar->Show();
			fFindBar->Activate();
			_FindAll();
			_UpdateControls(false);
			break;
		case MSG_FIND_CHANGED:
			_FindAll();
			break;
		case MSG_FIND_NEXT:
		case MSG_FIND_PREVIOUS:
			if (fFindBar->IsHidden(fFindBar)) {
				PostMessage(MSG_FIND);
				break;
			}
			_FindStep(message->what == MSG_FIND_NEXT);
			break;
		case MSG_REPLACE:
		case MSG_REPLACE_ALL:
			_Replace(message->what == MSG_REPLACE_ALL);
			break;
		case MSG_FIND_CLOSE:
			if (!fFindBar->IsHidden(fFindBar))
				fFindBar->Hide();
			fHits.clear();
			fHit = -1;
			fPageView->SetHits(fHits, fHit);
			fPageView->MakeFocus(true);
			_UpdateControls(false);
			break;

		case MSG_TAB_STOPS:
		{
			tab_stop stops[BDocumentKit::kMaxTabStops];
			int32 count = 0;
			float position;
			while (count < BDocumentKit::kMaxTabStops
				&& message->FindFloat("tab", count, &position) == B_OK) {
				stops[count].position = position;
				stops[count].kind = B_TAB_STOP_LEFT;
				count++;
			}
			fPageView->SetTabStops(stops, count);
			break;
		}
		case MSG_PAGE:
		{
			BSection* section = fDocument->SectionAt(
				fPageView->CurrentSection());
			if (section == NULL)
				break;
			page_setup setup = section->PageSetup();
			setup.width = message->GetFloat("width", setup.width);
			setup.height = message->GetFloat("height", setup.height);
			setup.orientation = message->GetInt32("orientation",
				setup.orientation);
			setup.top_margin = message->GetFloat("top_margin",
				setup.top_margin);
			setup.bottom_margin = message->GetFloat("bottom_margin",
				setup.bottom_margin);
			setup.left_margin = message->GetFloat("left_margin",
				setup.left_margin);
			setup.right_margin = message->GetFloat("right_margin",
				setup.right_margin);
			uint32 oldFlags = setup.flags;
			if (message->HasBool("header")) {
				setup.flags = message->GetBool("header")
					? setup.flags | B_PAGE_HEADER
					: setup.flags & ~B_PAGE_HEADER;
			}
			if (message->HasBool("footer")) {
				setup.flags = message->GetBool("footer")
					? setup.flags | B_PAGE_FOOTER
					: setup.flags & ~B_PAGE_FOOTER;
			}
			setup.first_page_number = message->GetInt32("first number",
				setup.first_page_number);
			setup.columns = std::max<int32>(1, std::min<int32>(4,
				message->GetInt32("columns", setup.columns)));
			// Review 4.2; SetPageSetup() keeps it within 0 and 2 inches.
			setup.column_spacing = message->GetFloat("column_spacing",
				setup.column_spacing);
			// At least an inch of text column and of text height.
			if (setup.width - setup.left_margin - setup.right_margin < 72
				|| setup.height - setup.top_margin - setup.bottom_margin < 72) {
				_UpdateControls(false);
				break;
			}
			fPageView->SetPageSetup(setup);

			// A header or footer just turned on gets the caret; one turned
			// off gives it back to the text.
			document_location caret = fPageView->Caret();
			document_extent move = {};
			move.start.section = move.end.section = caret.section;
			bool moved = false;
			static const struct {
				uint32	flag;
				int32	flow;
			} kParts[] = {
				{ B_PAGE_HEADER, B_HEADER_FLOW },
				{ B_PAGE_FOOTER, B_FOOTER_FLOW }
			};
			for (int32 i = 0; i < 2 && !moved; i++) {
				bool on = (setup.flags & kParts[i].flag) != 0;
				bool was = (oldFlags & kParts[i].flag) != 0;
				if (on && !was) {
					move.start.flow = move.end.flow = kParts[i].flow;
					moved = true;
				} else if (!on && was && caret.flow == kParts[i].flow)
					moved = true;
			}
			if (moved) {
				fPageView->Select(move);
				fPageView->ScrollToCaret();
			}
			break;
		}
		case MSG_PAGE_NUMBERS:
			_SetPageNumbers(message->GetInt32("kind", 0));
			break;

		case MSG_CHECK_SPELLING:
		{
			writan_change_preferences([](WritanPreferences& preferences) {
				preferences.checkSpelling = !preferences.checkSpelling;
			});
			// Every window follows (MSG_SETTINGS_CHANGED).
			be_app->PostMessage(MSG_SETTINGS_CHANGED);
			break;
		}
		case MSG_NEXT_MISSPELLING:
			_NextMisspelling();
			break;
		case MSG_SET_LANGUAGE:
			_SetLanguage(message->GetString("language", ""));
			break;
		case MSG_LANGUAGE_MENU:
			_LanguageMenu(message->GetPoint("where", B_ORIGIN));
			break;
		case MSG_CONTEXT_MENU:
			_ContextMenu(message->GetPoint("where", B_ORIGIN));
			break;
		case MSG_SPELL_REPLACE:
		{
			const char* text;
			if (message->FindString("text", &text) == B_OK) {
				fPageView->Select(fContextWord);
				fPageView->InsertText(text);
			}
			break;
		}
		case BSpellingKit::B_SPELL_ADD_WORD:
		case BSpellingKit::B_SPELL_IGNORE_WORD:
		{
			const char* word;
			if (message->FindString("word", &word) != B_OK)
				break;
			if (message->what == BSpellingKit::B_SPELL_ADD_WORD)
				r5_spell_add_word(word);
			else {
				BSpellingKit::BSpellChecker* checker
					= fSpelling->CheckerFor(fContextLanguage.String());
				if (checker != NULL)
					checker->Ignore(word);
			}
			fSpelling->Forget();
			_CheckSpelling();
			break;
		}
		case MSG_HYPHENATION:
			_SetHyphenation(!fDocument->Hyphenation());
			break;

		case MSG_TRACK_CHANGES:
			fPageView->SetTrackChanges(!fDocument->TrackChanges());
			break;
		case MSG_ACCEPT_CHANGE:
		case MSG_REJECT_CHANGE:
			fPageView->ReviewChange(message->what == MSG_ACCEPT_CHANGE);
			break;
		case MSG_ACCEPT_ALL:
		case MSG_REJECT_ALL:
			fPageView->ReviewAllChanges(message->what == MSG_ACCEPT_ALL);
			break;
		case MSG_NEXT_CHANGE:
		case MSG_PREVIOUS_CHANGE:
			if (!fPageView->NextChange(message->what == MSG_NEXT_CHANGE))
				beep();
			break;
		case MSG_NEW_COMMENT:
			fPageView->NewComment();
			break;
		case MSG_DELETE_COMMENT:
			fPageView->DeleteComment(message->GetInt32("id", 0));
			break;
		case MSG_NEXT_COMMENT:
		case MSG_PREVIOUS_COMMENT:
			if (!fPageView->NextComment(message->what == MSG_NEXT_COMMENT))
				beep();
			break;
		case MSG_SHOW_COMMENTS:
		{
			bool show = !fPageView->ShowComments();
			fPageView->SetShowComments(show);
			// Review 6.9: one locked change.
			writan_change_preferences([=](WritanPreferences& preferences) {
				preferences.showComments = show;
			});
			break;
		}

		case MSG_WORD_COUNT:
		{
			// The text as it is with every tracked change accepted: deleted
			// text does not count.
			BDocument counted(*fDocument);
			document_extent all;
			all.start = counted.StartLocation();
			all.end = all.start;
			BDocumentEdit* accepted = BDocumentEdit::AcceptAllChanges(
				&counted, all);
			if (accepted != NULL)
				accepted->Do(&counted);
			delete accepted;
			all.start = counted.StartLocation();
			all.end = counted.EndLocation();
			BString text;
			counted.GetText(all, &text);
			BString report(B_TRANSLATE("Words: %words%\nCharacters: "
				"%characters%\nPages: %pages%"));
			BString number;
			number << counted.CountWords();
			report.ReplaceFirst("%words%", number);
			number = "";
			number << text.CountChars();
			report.ReplaceFirst("%characters%", number);
			number = "";
			number << fPageView->Layout().CountPages();
			report.ReplaceFirst("%pages%", number);
			BAlert* alert = new BAlert(B_TRANSLATE("Word count"), report,
				B_TRANSLATE("OK"));
			alert->Go(NULL);
			break;
		}

		case MSG_INSERT_TABLE:
			if (fPageView->Caret().cell == 0)
				(new InsertTableWindow(this))->Show();
			break;
		case MSG_INSERT_TABLE_SIZE:
			_InsertTable(message->GetInt32("rows", 3),
				message->GetInt32("columns", 3),
				message->GetBool("header", false));
			break;
		case MSG_INSERT_IMAGE:
		{
			if (fPageView->Caret().cell != 0)
				break;
			if (fImagePanel == NULL) {
				BMessenger target(this);
				fImagePanel = new BFilePanel(B_OPEN_PANEL, &target, NULL,
					B_FILE_NODE, false, new BMessage(MSG_IMAGE_FILE),
					image_ref_filter());
			}
			BMessage open(MSG_IMAGE_FILE);
			fImagePanel->SetMessage(&open);
			fImagePanel->Show();
			break;
		}
		case MSG_IMAGE_FILE:
		{
			entry_ref ref;
			if (message->FindRef("refs", &ref) == B_OK)
				_InsertImage(ref, message->GetBool("replace", false));
			break;
		}

		case MSG_INSERT_LINK:
		{
			// The link under the caret, to change or remove.
			document_extent range;
			int32 link = fPageView->LinkAt(fPageView->Caret(), &range);
			const char* url = link != 0 ? fDocument->LinkAt(link) : NULL;
			if (link == 0 && !fPageView->HasSelection())
				break;
			(new AskTextWindow(this, B_TRANSLATE("Link"),
				B_TRANSLATE("Address:"), url != NULL ? url : "https://",
				MSG_SET_LINK, "url", link != 0))->Show();
			break;
		}
		case MSG_SET_LINK:
			_SetLink(message->GetString("url", ""));
			break;
		case MSG_INSERT_BOOKMARK:
			(new AskTextWindow(this, B_TRANSLATE("Bookmark"),
				B_TRANSLATE("Name:"), "", MSG_BOOKMARK_NAME, "name",
				false))->Show();
			break;
		case MSG_BOOKMARK_NAME:
		{
			const char* name = message->GetString("name", "");
			BDocumentEdit* edit = BDocumentEdit::InsertBookmark(fDocument,
				fPageView->Selection(), name, fPageView->CurrentAttributes());
			if (edit == NULL) {
				BAlert* alert = new BAlert(B_TRANSLATE("Bookmark"),
					B_TRANSLATE("A bookmark with this name already exists."),
					B_TRANSLATE("OK"));
				alert->Go(NULL);
				break;
			}
			fPageView->Do(edit);
			break;
		}
		case MSG_INSERT_REFERENCE:
			(new ReferenceWindow(this, fDocument))->Show();
			break;
		case MSG_REFERENCE:
		{
			character_attributes look = fPageView->CurrentAttributes();
			look.field = B_FIELD_REFERENCE;
			look.field_target = message->GetInt32("bookmark", 0);
			look.field_form = message->GetInt32("form", B_REFERENCE_PAGE);
			look.link = 0;
			fPageView->Do(BDocumentEdit::InsertText(fDocument,
				fPageView->Selection(), "\xEF\xBF\xBC", look,
				B_EDIT_INSERT));
			break;
		}
		case MSG_INSERT_CONTENTS:
			_InsertContents();
			break;
		case MSG_COLUMNS:
		{
			int32 section = fPageView->CurrentSection();
			if (section < 0 || section >= fDocument->CountSections())
				break;
			BDocumentKit::page_setup setup
				= fDocument->SectionAt(section)->PageSetup();
			setup.columns = message->GetInt32("columns", 1);
			if (setup.columns > 1 && setup.column_spacing <= 0)
				setup.column_spacing = 36;
					// Word's 1.27 cm
			fPageView->SetPageSetup(setup);
			break;
		}
		case MSG_CHANGE_CASE:
			fPageView->ChangeCase(message->GetInt32("case",
				WRITAN_CASE_SENTENCE));
			break;
		case MSG_INSERT_SYMBOL:
			if (message->GetBool("closed", false)) {
				fSymbols = BMessenger();
				break;
			}
			if (fSymbols.IsValid()) {
				// Review 3.2: the window may be closing on its own thread;
				// LockTarget() locks it only while it is there.
				if (fSymbols.LockTarget()) {
					BLooper* looper = NULL;
					fSymbols.Target(&looper);
					if (BWindow* symbols = dynamic_cast<BWindow*>(looper))
						symbols->Activate();
					if (looper != NULL)
						looper->Unlock();
				}
			} else {
				BString family(fPageView->CurrentAttributes().family);
				if (family.IsEmpty())
					family = fDocument->DefaultAttributes().family;
				SymbolWindow* symbols = new SymbolWindow(this,
					family.String());
				fSymbols = BMessenger(symbols);
				symbols->Show();
			}
			break;
		case MSG_SYMBOL:
		{
			const char* text;
			if (message->FindString("text", &text) == B_OK) {
				fPageView->InsertText(text, false);
				fPageView->ScrollToCaret();
			}
			break;
		}
		case MSG_INSERT_FOOTNOTE:
		case MSG_INSERT_ENDNOTE:
			_InsertNote(message->what == MSG_INSERT_ENDNOTE);
			break;
		// Round 8: equations.
		case MSG_INSERT_EQUATION:
			fPageView->InsertEquation(message->GetString("linear", NULL));
			fPageView->ScrollToCaret();
			fPageView->MakeFocus(true);
			break;
		case MSG_EQUATION_STRUCTURE:
			fPageView->InsertEquationStructure(
				message->GetString("id", NULL));
			fPageView->ScrollToCaret();
			fPageView->MakeFocus(true);
			break;
		case MSG_EQUATION_ACTION:
			fPageView->ApplyEquationAction(message->GetInt32("level", -1),
				message->GetString("action", NULL));
			fPageView->MakeFocus(true);
			break;
		case MSG_EQUATION_FORM:
			fPageView->SetEquationLinear(message->GetBool("linear", false));
			fPageView->MakeFocus(true);
			break;
		case MSG_EQUATION_NORMAL:
			fPageView->SetEquationNormalText(
				message->GetBool("normal", false));
			fPageView->MakeFocus(true);
			break;
		case MSG_SECTION_BREAK:
			fPageView->Do(BDocumentEdit::InsertSection(fDocument,
				fPageView->Selection().start));
			fPageView->ScrollToCaret();
			break;
		case MSG_COLUMN_BREAK:
			_InsertColumnBreak();
			break;
		case MSG_TABLE_ROW:
		case MSG_TABLE_COLUMN:
		case MSG_TABLE_DELETE_ROW:
		case MSG_TABLE_DELETE_COLUMN:
		case MSG_TABLE_DELETE:
		case MSG_TABLE_MERGE:
		case MSG_TABLE_SPLIT:
		case MSG_TABLE_FORMAT:
		case MSG_CELL_ALIGN:
			_TableMessage(message);
			break;
		case MSG_IMAGE_FORMAT:
		case MSG_IMAGE_RESET_SIZE:
		case MSG_IMAGE_REPLACE:
			_ImageMessage(message);
			break;
		case MSG_INSERT_TEXT_BOX:
			_InsertShape(B_SHAPE_TEXT_BOX);
			break;
		case MSG_INSERT_SHAPE:
			_InsertShape(message->GetInt32("shape", B_SHAPE_RECTANGLE));
			break;
		case MSG_INSERT_CHART:
			_InsertChart();
			break;
		case MSG_SHAPE_FORMAT:
			_ShapeMessage(message);
			break;
		case MSG_CHART_FORMAT:
		case MSG_CHART_DATA:
		case MSG_CHART_DATA_SET:
			_ChartMessage(message);
			break;

		case MSG_SELECTION_CHANGED:
			_UpdateControls(message->GetBool("scrolled", false));
			// The word that was being typed is checked once the caret
			// leaves it.
			if (fSkippedWord)
				_CheckSpelling();
			break;
		case MSG_DOCUMENT_CHANGED:
			_DocumentChanged();
			break;
		case MSG_AUTOSAVE:
			_Autosave();
			break;
		case MSG_RECOUNT:
			_Recount();
			break;
		case MSG_SETTINGS_CHANGED:
			_ApplyPreferences();
			break;
		case B_NODE_MONITOR:
			_NodeMonitor(message);
			break;

		case BAppearanceKit::B_WINDOW_EFFECTS_CHANGED:
			// Each view follows the effects itself: the menu bar keeps
			// whether it is on glass, the others redraw.
			PostMessage(message, fMenuBar);
			PostMessage(message, fToolbar);
			PostMessage(message, fSidePanel);
			PostMessage(message, fStatusLine);
			PostMessage(message, fRuler);
			break;
		case B_COLORS_UPDATED:
			// The chrome has a transparent view colour, so Haiku does not
			// redraw it when the theme changes (light to dark): it would keep
			// the old panel colour behind the new controls.
			BWindow::MessageReceived(message);
			fStatusLine->UpdateColors();
			fMenuBar->Invalidate();
			fToolbar->Invalidate();
			fSidePanel->Invalidate();
			fStatusLine->Invalidate();
			fRuler->Invalidate();
			break;

		default:
			BWindow::MessageReceived(message);
			break;
	}
}


bool
WritanWindow::QuitRequested()
{
	if (_IsDirty()) {
		if (fAutosave && _CanAutosaveInPlace()
			&& _Write(fRef, fFormat) == B_OK) {
			fHistory.MarkSaved();
			fRecovered = false;
		} else {
			BString text(B_TRANSLATE(
				"Do you want to save changes to \"%name%\"?"));
			text.ReplaceFirst("%name%", _DocumentName());
			BAlert* alert = new BAlert(B_TRANSLATE("Close"), text,
				B_TRANSLATE("Don't save"), B_TRANSLATE("Cancel"),
				B_TRANSLATE("Save"), B_WIDTH_AS_USUAL, B_OFFSET_SPACING,
				B_WARNING_ALERT);
			alert->SetShortcut(1, B_ESCAPE);
			int32 choice = alert->Go();
			if (choice == 1)
				return false;
			if (choice == 2) {
				fQuitAfterSave = true;
				_Save();
				return false;
			}
		}
	}
	_RemoveRecovery();

	BRect frame = Frame();
	int32 zoom = fPageView->PreferredZoom();
	writan_change_preferences([=](WritanPreferences& preferences) {
		preferences.windowFrame = frame;
		preferences.zoom = zoom;
	});
	be_app->PostMessage(kMsgWindowClosed);
	return true;
}



// #pragma mark - styles and lists


void
WritanWindow::_UpdateStyleMenu(int32 style)
{
	BMenu* menu = fStyleField->Menu();
	BString signature;
	for (int32 i = 0; i < fDocument->CountStyles(); i++) {
		const BStyle* item = fDocument->StyleAt(i);
		if (item->Kind() == B_PARAGRAPH_STYLE_KIND)
			signature << item->ID() << ':' << item->Name() << ';';
	}
	if (signature != fStyleSignature) {
		fStyleSignature = signature;
		while (menu->CountItems() > 0)
			delete menu->RemoveItem((int32)0);
		for (int32 i = 0; i < fDocument->CountStyles(); i++) {
			const BStyle* item = fDocument->StyleAt(i);
			if (item->Kind() != B_PARAGRAPH_STYLE_KIND)
				continue;
			BMessage* message = new BMessage(MSG_PARAGRAPH_STYLE);
			message->AddInt32("style", item->ID());
			menu->AddItem(new BMenuItem(item->Name(), message));
		}
		menu->SetTargetForItems(this);
	}
	for (int32 i = 0; i < menu->CountItems(); i++) {
		BMenuItem* item = menu->ItemAt(i);
		if (item->Message()->GetInt32("style", 0) == style) {
			item->SetMarked(true);
			return;
		}
	}
	BMenuItem* marked = menu->FindMarked();
	if (marked != NULL)
		marked->SetMarked(false);
	fStyleField->MenuItem()->SetLabel(B_TRANSLATE("No style"));
}


int32
WritanWindow::_ListKind(const paragraph_attributes& paragraph) const
{
	list_format levels[B_LIST_LEVELS];
	if (paragraph.list == 0
		|| fDocument->GetList(paragraph.list, levels) != B_OK)
		return -1;
	return levels[paragraph.list_level].kind;
}


void
WritanWindow::_SetList(int32 kind, int32 number)
{
	document_extent range = fPageView->Selection();
	BDocumentEdit* edit = NULL;
	if (kind < 0)
		edit = BDocumentEdit::StartList(fDocument, range, NULL, 0);
	else {
		// Right after a list of the same kind, the paragraphs join it.
		document_location before = range.start;
		if (compare_positions(range.end, range.start) < 0)
			before = range.end;
		before.offset = 0;
		before.block--;
		BParagraph* previous = before.block >= 0
			? fDocument->ParagraphAt(before) : NULL;
		list_format levels[B_LIST_LEVELS];
		if (previous != NULL && previous->Attributes().list != 0
			&& fDocument->GetList(previous->Attributes().list, levels)
				== B_OK
			&& levels[0].kind == kind
			&& (kind == B_BULLET_LIST || levels[0].number_style == number)) {
			edit = BDocumentEdit::SetList(fDocument, range,
				previous->Attributes().list, 0);
		} else {
			default_list_format(levels, (list_kind)kind);
			if (kind == B_NUMBERED_LIST)
				levels[0].number_style = number;
			edit = BDocumentEdit::StartList(fDocument, range, levels,
				B_LIST_LEVELS);
		}
	}
	if (edit != NULL)
		fPageView->Do(edit);
	fPageView->MakeFocus(true);
}


void
WritanWindow::_ListLevel(int32 delta)
{
	const paragraph_attributes& paragraph = fPageView->CurrentParagraph();
	if (paragraph.list == 0)
		return;
	int32 level = std::max((int32)0, std::min(paragraph.list_level + delta,
		(int32)B_LIST_LEVELS - 1));
	if (level == paragraph.list_level)
		return;
	BDocumentEdit* edit = BDocumentEdit::SetList(fDocument,
		fPageView->Selection(), paragraph.list, level);
	if (edit != NULL)
		fPageView->Do(edit);
}


static void
style_from_text(BStyle& style, const character_attributes& character,
	const paragraph_attributes& paragraph)
{
	style.SetCharacterAttributes(character, B_CHARACTER_FAMILY
		| B_CHARACTER_BOLD | B_CHARACTER_ITALIC | B_CHARACTER_UNDERLINE
		| B_CHARACTER_STRIKEOUT | B_CHARACTER_SIZE | B_CHARACTER_COLOR);
	style.SetParagraphAttributes(paragraph, B_PARAGRAPH_ALL);
}


void
WritanWindow::_NewStyle()
{
	// A paragraph style with the look of the text at the cursor, named
	// "Style 1", "Style 2", ...; the paragraph takes it.
	BString name;
	for (int32 i = 1; i < 1000; i++) {
		name = B_TRANSLATE("Style %number%");
		BString number;
		number << i;
		name.ReplaceFirst("%number%", number.String());
		if (fDocument->FindStyle(name.String(), B_PARAGRAPH_STYLE_KIND)
				== NULL)
			break;
	}
	BStyle style(B_PARAGRAPH_STYLE_KIND, name.String());
	style_from_text(style, fPageView->CurrentAttributes(),
		fPageView->CurrentParagraph());
	BDocumentEdit* edit = BDocumentEdit::SetStyle(fDocument, style,
		fPageView->Selection());
	if (edit == NULL || fPageView->Do(edit) != B_OK)
		return;
	const BStyle* added = fDocument->FindStyle(name.String(),
		B_PARAGRAPH_STYLE_KIND);
	if (added != NULL) {
		edit = BDocumentEdit::SetParagraphStyle(fDocument,
			fPageView->Selection(), added->ID());
		if (edit != NULL)
			fPageView->Do(edit);
	}
	fSidePanel->ShowTab(SidePanel::kStylesTab);
	if (fSidePanel->IsHidden(fSidePanel))
		PostMessage(MSG_TOGGLE_PANEL);
}


void
WritanWindow::_MatchStyle(int32 id)
{
	// The chosen style in the Styles tab, else the style of the paragraph.
	int32 chosen = fSidePanel->SelectedStyle();
	if (chosen != 0)
		id = chosen;
	const BStyle* found = fDocument->FindStyle(id);
	if (found == NULL || found->Kind() != B_PARAGRAPH_STYLE_KIND)
		return;
	BStyle style(*found);
	style_from_text(style, fPageView->CurrentAttributes(),
		fPageView->CurrentParagraph());
	BDocumentEdit* edit = BDocumentEdit::SetStyle(fDocument, style,
		fPageView->Selection());
	if (edit != NULL)
		fPageView->Do(edit);
}


// #pragma mark - find and replace


static const uint32 kObjectCharacter = 0xfffc;	// a field


static bool
is_word_character(uint32 c)
{
	return c == '_' || BUnicodeChar::IsAlpha(c) || BUnicodeChar::IsDigit(c);
}


// The character that starts at `offset` or ends there.
static uint32
character_after(const char* text, int32 length, int32 offset)
{
	if (offset >= length)
		return 0;
	const char* c = text + offset;
	return BUnicodeChar::FromUTF8(&c);
}


static uint32
character_before(const char* text, int32 offset)
{
	if (offset <= 0)
		return 0;
	int32 start = offset - 1;
	while (start > 0 && ((unsigned char)text[start] & 0xc0) == 0x80)
		start--;
	const char* c = text + start;
	return BUnicodeChar::FromUTF8(&c);
}


// `needle` at `offset`, character by character: the end of the hit, or -1.
// A field is not text, so no hit goes into one.
static int32
match_at(const char* text, int32 length, int32 offset, const char* needle,
	bool matchCase)
{
	const char* t = text + offset;
	const char* end = text + length;
	const char* n = needle;
	while (*n != '\0') {
		if (t >= end)
			return -1;
		uint32 a = BUnicodeChar::FromUTF8(&t);
		uint32 b = BUnicodeChar::FromUTF8(&n);
		if (t > end || a == kObjectCharacter)
			return -1;
		if (a != b && (matchCase
				|| BUnicodeChar::ToLower(a) != BUnicodeChar::ToLower(b)))
			return -1;
	}
	return (int32)(t - text);
}


// #pragma mark - tables and images




// The cell that shows (row, column): itself, or the spanning cell that
// covers it, as the layout counts them.
static void
owner_cell(const BTable* table, int32* row, int32* column)
{
	int32 rows = table->CountRows();
	int32 columns = table->CountColumns();
	*row = std::max<int32>(0, std::min(*row, rows - 1));
	*column = std::max<int32>(0, std::min(*column, columns - 1));
	std::vector<int32> owner(rows * columns, -1);
	for (int32 r = 0; r < rows; r++) {
		for (int32 c = 0; c < columns; c++) {
			int32 index = r * columns + c;
			if (owner[index] >= 0)
				continue;
			const table_cell_format& format = table->CellFormat(r, c);
			int32 down = std::max<int32>(1,
				std::min(format.row_span, rows - r));
			int32 across = std::max<int32>(1,
				std::min(format.column_span, columns - c));
			for (int32 rr = r; rr < r + down; rr++) {
				for (int32 cc = c; cc < c + across; cc++) {
					if (owner[rr * columns + cc] < 0)
						owner[rr * columns + cc] = index;
				}
			}
		}
	}
	int32 index = owner[*row * columns + *column];
	*row = index / columns;
	*column = index % columns;
}


// The width of the text column of a section.
static float
column_width(const BDocument* document, int32 section)
{
	BSection* at = document->SectionAt(section);
	page_setup setup;
	if (at != NULL)
		setup = at->PageSetup();
	else
		default_page_setup(&setup, false);
	float width = std::max(36.0f,
		setup.width - setup.left_margin - setup.right_margin);
	// One column of the text.
	int32 columns = std::max<int32>(1, std::min<int32>(4, setup.columns));
	if (columns > 1) {
		width = std::max(36.0f, (width - std::max(0.0f, setup.column_spacing)
			* (columns - 1)) / columns);
	}
	return width;
}


// Columns wider together than the text column shrink to fit it.
static void
fit_columns(BTable* table, float width)
{
	float total = table->Width();
	if (total <= width || total <= 0)
		return;
	for (int32 c = 0; c < table->CountColumns(); c++)
		table->SetColumnWidth(c, table->ColumnWidth(c) * width / total);
}


bool
WritanWindow::_CurrentTable(document_location* where, BTable** table,
	int32* row, int32* column) const
{
	document_location caret = fPageView->Caret();
	if (caret.cell == 0)
		return false;
	document_location at = caret;
	at.cell = 0;
	at.cell_block = 0;
	at.offset = 0;
	BFlow* flow = fDocument->FlowAt(at);
	BBlock* block = flow != NULL ? flow->BlockAt(at.block) : NULL;
	if (block == NULL || block->Kind() != B_TABLE_BLOCK)
		return false;
	*where = at;
	*table = static_cast<BTable*>(block);
	int32 columns = (*table)->CountColumns();
	*row = (caret.cell - 1) / columns;
	*column = (caret.cell - 1) % columns;
	return true;
}


bool
WritanWindow::_SelectedImage(document_location* where,
	BImageBlock** image) const
{
	if (!fPageView->SelectedImage(where))
		return false;
	BFlow* flow = fDocument->FlowAt(*where);
	BBlock* block = flow != NULL ? flow->BlockAt(where->block) : NULL;
	if (block == NULL || block->Kind() != B_IMAGE_BLOCK)
		return false;
	*image = static_cast<BImageBlock*>(block);
	return true;
}


void
WritanWindow::_ReplaceTable(const document_location& where, BTable* copy,
	int32 row, int32 column)
{
	owner_cell(copy, &row, &column);
	document_extent before;
	before.start = before.end = fPageView->Caret();
	document_extent after;
	after.start = where;
	after.start.cell = row * copy->CountColumns() + column + 1;
	after.start.cell_block = 0;
	after.start.offset = 0;
	after.end = after.start;
	BDocumentEdit* edit = BDocumentEdit::ReplaceBlock(fDocument, where, copy,
		before, after);
	delete copy;
	if (edit != NULL)
		fPageView->Do(edit);
}


void
WritanWindow::_InsertNote(bool endnote)
{
	if (fPageView->Caret().flow == B_NOTE_FLOW)
		return;
	character_attributes look = fPageView->CurrentAttributes();
	look.link = 0;
	if (fPageView->Do(BDocumentEdit::InsertNote(fDocument,
			fPageView->Selection(), endnote ? B_ENDNOTE : B_FOOTNOTE,
			look)) == B_OK)
		fPageView->ScrollToCaret();
}


void
WritanWindow::_InsertColumnBreak()
{
	// A new paragraph at the caret that starts the next column.
	document_extent range = fPageView->Selection();
	if (range.start.flow != B_BODY_FLOW || range.start.cell != 0)
		return;
	BDocumentEdit* split = BDocumentEdit::InsertText(fDocument, range, "\n",
		fPageView->CurrentAttributes(), B_EDIT_INSERT);
	if (split == NULL)
		return;
	BDocument after(*fDocument);
	if (split->Do(&after) != B_OK) {
		delete split;
		return;
	}
	paragraph_attributes attributes;
	attributes.flags = B_COLUMN_BREAK_BEFORE;
	BParagraph* paragraph = after.ParagraphAt(split->ExtentAfter().start);
	if (paragraph != NULL)
		attributes.flags |= paragraph->Attributes().flags;
	BDocumentEdit* mark = BDocumentEdit::SetParagraphAttributes(&after,
		split->ExtentAfter(), attributes, B_PARAGRAPH_FLAGS);
	fPageView->Do(join_part(split, mark));
}


void
WritanWindow::_InsertContents()
{
	document_extent range = fPageView->Selection();
	if (range.start.flow != B_BODY_FLOW || range.start.cell != 0)
		return;
	BContentsBlock contents;
	contents.SetTitle(B_TRANSLATE("Contents"));
	fPageView->Do(BDocumentEdit::InsertBlock(fDocument, range, &contents));
}


void
WritanWindow::_SetLink(const char* url)
{
	// No selection: the whole link under the caret.
	document_extent range = fPageView->Selection();
	if (!fPageView->HasSelection()
		&& fPageView->LinkAt(fPageView->Caret(), &range) == 0)
		return;
	fPageView->Do(BDocumentEdit::SetLink(fDocument, range, url));
}


void
WritanWindow::_InsertTable(int32 rows, int32 columns, bool header)
{
	if (fPageView->Caret().cell != 0)
		return;
	float width = column_width(fDocument, fPageView->CurrentSection());
	// The columns share the width of the text column.
	BTable table(rows, columns, width, fPageView->CurrentAttributes());
	if (table.InitCheck() != B_OK)
		return;
	if (header) {
		table_format format = table.Format();
		format.header_rows = 1;
		table.SetFormat(format);
	}
	BDocumentEdit* edit = BDocumentEdit::InsertBlock(fDocument,
		fPageView->Selection(), &table);
	if (edit == NULL || fPageView->Do(edit) != B_OK)
		return;
	// The caret goes into the first cell.
	document_extent first;
	first.start = fPageView->Caret();
	first.start.block--;
	first.start.cell = 1;
	first.start.cell_block = 0;
	first.start.offset = 0;
	first.end = first.start;
	fPageView->Select(first);
	if (fSidePanel->IsHidden(fSidePanel))
		PostMessage(MSG_TOGGLE_PANEL);
	fSidePanel->SetObject(B_TABLE_BLOCK);
	fSidePanel->ShowTab(SidePanel::kObjectTab);
}


// The offsets of a floating picture with its frame at `frame` (round 7),
// from what `format` says they are relative to.
static void
image_offsets(const image_format& format, const BRect& page,
	const BRect& frame, BPoint anchor, const page_setup& setup, float* x,
	float* y)
{
	*x = frame.left - page.left;
	*y = frame.top - page.top;
	if (format.horizontal == B_IMAGE_RELATIVE_MARGIN)
		*x -= setup.left_margin;
	else if (format.horizontal == B_IMAGE_RELATIVE_PARAGRAPH)
		*x -= anchor.x;
	if (format.vertical == B_IMAGE_RELATIVE_MARGIN)
		*y -= setup.top_margin;
	else if (format.vertical == B_IMAGE_RELATIVE_PARAGRAPH)
		*y -= anchor.y;
}


// The size of a picture on the page: 96 pixels to the inch, no wider than
// the text column.
static bool
natural_size(BBitmap* bitmap, float column, float* width, float* height)
{
	if (bitmap == NULL)
		return false;
	BRect bounds = bitmap->Bounds();
	*width = (bounds.Width() + 1) * 0.75f;
	*height = (bounds.Height() + 1) * 0.75f;
	if (*width > column) {
		*height *= column / *width;
		*width = column;
	}
	return *width > 0 && *height > 0;
}


void
WritanWindow::_InsertImage(const entry_ref& ref, bool replace)
{
	BFile file(&ref, B_READ_ONLY);
	off_t size = 0;
	if (file.InitCheck() != B_OK || file.GetSize(&size) != B_OK || size <= 0
		|| size > 64 * 1024 * 1024)
		return;
	char* data = (char*)malloc(size);
	if (data == NULL)
		return;
	if (file.ReadAt(0, data, size) != size) {
		free(data);
		return;
	}
	char type[B_MIME_TYPE_LENGTH] = "";
	BNodeInfo nodeInfo(&file);
	if (nodeInfo.GetType(type) != B_OK || type[0] == '\0') {
		BMimeType guess;
		if (BMimeType::GuessMimeType(&ref, &guess) == B_OK)
			strlcpy(type, guess.Type(), sizeof(type));
	}

	float column = column_width(fDocument, fPageView->CurrentSection());
	BMemoryIO stream(data, size);
	BBitmap* bitmap = BTranslationUtils::GetBitmap(&stream);
	float width;
	float height;
	bool readable = natural_size(bitmap, column, &width, &height);
	delete bitmap;
	if (!readable) {
		free(data);
		BAlert* alert = new BAlert(B_TRANSLATE("Insert image"),
			B_TRANSLATE("Writan can't read this picture."),
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->Go(NULL);
		return;
	}

	document_location where;
	BImageBlock* old;
	if (replace && _SelectedImage(&where, &old)) {
		// The new picture at the old width.
		BImageBlock* copy = static_cast<BImageBlock*>(old->Clone());
		if (copy == NULL || copy->SetData(data, size, type) != B_OK) {
			delete copy;
			free(data);
			return;
		}
		image_format format = copy->Format();
		format.height = format.width * height / width;
		copy->SetFormat(format);
		document_extent caret;
		caret.start = caret.end = fPageView->Caret();
		BDocumentEdit* edit = BDocumentEdit::ReplaceBlock(fDocument, where,
			copy, caret, caret);
		delete copy;
		free(data);
		if (edit != NULL && fPageView->Do(edit) == B_OK)
			fPageView->SelectImage(where);
		return;
	}

	if (fPageView->Caret().cell != 0) {
		free(data);
		return;
	}
	BImageBlock image;
	status_t status = image.SetData(data, size, type);
	free(data);
	if (status != B_OK)
		return;
	image_format format = image.Format();
	format.width = width;
	format.height = height;
	image.SetFormat(format);
	BDocumentEdit* edit = BDocumentEdit::InsertBlock(fDocument,
		fPageView->Selection(), &image);
	if (edit == NULL || fPageView->Do(edit) != B_OK)
		return;
	where = fPageView->Caret();
	where.block--;
	where.offset = 0;
	fPageView->SelectImage(where);
}


void
WritanWindow::_TableMessage(BMessage* message)
{
	document_location where;
	BTable* table;
	int32 row;
	int32 column;
	if (!_CurrentTable(&where, &table, &row, &column))
		return;
	character_attributes text = fPageView->CurrentAttributes();
	float width = column_width(fDocument, where.section);

	// The cells it applies to: the chosen ones, or the caret's.
	document_location selected;
	int32 firstRow = row;
	int32 firstColumn = column;
	int32 lastRow = row;
	int32 lastColumn = column;
	bool cells = fPageView->CellSelection(&selected, &firstRow, &firstColumn,
		&lastRow, &lastColumn);

	BTable* copy = static_cast<BTable*>(table->Clone());
	if (copy == NULL)
		return;
	switch (message->what) {
		case MSG_TABLE_ROW:
		{
			int32 below = message->GetInt32("where", 1);
			const table_cell_format& format = copy->CellFormat(row, column);
			int32 index = below != 0
				? row + std::max<int32>(1, format.row_span) : row;
			if (copy->InsertRow(index, text) != B_OK)
				break;
			if (message->GetBool("tab", false)) {
				row = index;
				column = 0;
			} else if (below == 0)
				row++;
			_ReplaceTable(where, copy, row, column);
			return;
		}
		case MSG_TABLE_COLUMN:
		{
			int32 right = message->GetInt32("where", 1);
			int32 index = right != 0 ? column + 1 : column;
			if (copy->InsertColumn(index, copy->ColumnWidth(column), text)
					!= B_OK)
				break;
			fit_columns(copy, width);
			if (right == 0)
				column++;
			_ReplaceTable(where, copy, row, column);
			return;
		}
		case MSG_TABLE_DELETE_ROW:
		case MSG_TABLE_DELETE_COLUMN:
		{
			bool rows = message->what == MSG_TABLE_DELETE_ROW;
			int32 first = rows ? firstRow : firstColumn;
			int32 last = rows ? lastRow : lastColumn;
			int32 count = rows ? copy->CountRows() : copy->CountColumns();
			if (last - first + 1 >= count) {
				// All of them: the table goes.
				delete copy;
				PostMessage(MSG_TABLE_DELETE);
				return;
			}
			for (int32 i = last; i >= first; i--) {
				if (rows)
					copy->RemoveRow(i);
				else
					copy->RemoveColumn(i);
			}
			if (rows)
				row = std::min(first, copy->CountRows() - 1);
			else
				column = std::min(first, copy->CountColumns() - 1);
			_ReplaceTable(where, copy, row, column);
			return;
		}
		case MSG_TABLE_DELETE:
		{
			delete copy;
			document_extent before;
			before.start = before.end = fPageView->Caret();
			document_extent after;
			after.start = where;
			after.end = where;
			BDocumentEdit* edit = BDocumentEdit::ReplaceBlock(fDocument,
				where, NULL, before, after);
			if (edit != NULL)
				fPageView->Do(edit);
			return;
		}
		case MSG_TABLE_MERGE:
		{
			if (!cells)
				break;
			// The text of the other cells goes into the first.
			BFlow* into = copy->CellAt(firstRow, firstColumn);
			for (int32 r = firstRow; r <= lastRow; r++) {
				for (int32 c = firstColumn; c <= lastColumn; c++) {
					table_cell_format format = copy->CellFormat(r, c);
					format.column_span = 1;
					format.row_span = 1;
					copy->SetCellFormat(r, c, format);
					if (r == firstRow && c == firstColumn)
						continue;
					BFlow* flow = copy->CellAt(r, c);
					if (flow == NULL || flow->IsEmpty())
						continue;
					if (into->IsEmpty())
						into->MakeEmpty();
					for (int32 b = 0; b < flow->CountBlocks(); b++) {
						BBlock* block = flow->BlockAt(b)->Clone();
						if (block != NULL && into->AddBlock(block) != B_OK)
							delete block;
					}
					flow->MakeEmpty();
					flow->AddBlock(new(std::nothrow) BParagraph(text));
				}
			}
			table_cell_format format = copy->CellFormat(firstRow,
				firstColumn);
			format.column_span = lastColumn - firstColumn + 1;
			format.row_span = lastRow - firstRow + 1;
			copy->SetCellFormat(firstRow, firstColumn, format);
			_ReplaceTable(where, copy, firstRow, firstColumn);
			return;
		}
		case MSG_TABLE_SPLIT:
		{
			table_cell_format format = copy->CellFormat(row, column);
			if (format.column_span <= 1 && format.row_span <= 1)
				break;
			format.column_span = 1;
			format.row_span = 1;
			copy->SetCellFormat(row, column, format);
			_ReplaceTable(where, copy, row, column);
			return;
		}
		case MSG_TABLE_FORMAT:
		{
			int32 rows;
			int32 columns;
			if (message->FindInt32("rows", &rows) == B_OK
				&& message->FindInt32("columns", &columns) == B_OK) {
				while (copy->CountRows() < rows
					&& copy->InsertRow(copy->CountRows(), text) == B_OK) {
				}
				while (copy->CountRows() > rows
					&& copy->RemoveRow(copy->CountRows() - 1) == B_OK) {
				}
				while (copy->CountColumns() < columns
					&& copy->InsertColumn(copy->CountColumns(),
						copy->ColumnWidth(copy->CountColumns() - 1), text)
						== B_OK) {
				}
				while (copy->CountColumns() > columns
					&& copy->RemoveColumn(copy->CountColumns() - 1) == B_OK) {
				}
				fit_columns(copy, width);
			}
			table_format format = copy->Format();
			bool on;
			if (message->FindBool("header", &on) == B_OK)
				format.header_rows = on ? std::max<int32>(1,
					format.header_rows) : 0;
			if (message->FindBool("banded", &on) == B_OK) {
				if (on)
					format.flags |= B_TABLE_BANDED;
				else
					format.flags &= ~B_TABLE_BANDED;
			}
			int32 borders;
			if (message->FindInt32("borders", &borders) == B_OK
				&& borders >= B_TABLE_NO_BORDERS
				&& borders <= B_TABLE_ALL_BORDERS)
				format.borders = borders;
			copy->SetFormat(format);
			rgb_color shading;
			if (message->FindColor("shading", &shading) == B_OK) {
				for (int32 r = firstRow; r <= lastRow; r++) {
					for (int32 c = firstColumn; c <= lastColumn; c++) {
						table_cell_format cell = copy->CellFormat(r, c);
						if (shading.alpha == 0)
							cell.flags &= ~B_CELL_SHADED;
						else {
							cell.flags |= B_CELL_SHADED;
							cell.shading = shading;
						}
						copy->SetCellFormat(r, c, cell);
					}
				}
			}
			_ReplaceTable(where, copy, row, column);
			return;
		}
		case MSG_CELL_ALIGN:
		{
			int32 align = message->GetInt32("align", 0);
			int32 vertical = message->GetInt32("vertical", 0);
			for (int32 r = firstRow; r <= lastRow; r++) {
				for (int32 c = firstColumn; c <= lastColumn; c++) {
					table_cell_format cell = copy->CellFormat(r, c);
					cell.vertical_alignment = vertical;
					copy->SetCellFormat(r, c, cell);
					BFlow* flow = copy->CellAt(r, c);
					for (int32 b = 0; flow != NULL
							&& b < flow->CountBlocks(); b++) {
						if (flow->BlockAt(b)->Kind() != B_PARAGRAPH_BLOCK)
							continue;
						BParagraph* paragraph
							= static_cast<BParagraph*>(flow->BlockAt(b));
						paragraph_attributes attributes
							= paragraph->Attributes();
						attributes.alignment = align;
						paragraph->SetAttributes(attributes,
							B_PARAGRAPH_ALIGNMENT);
					}
				}
			}
			_ReplaceTable(where, copy, row, column);
			return;
		}
	}
	delete copy;
}


void
WritanWindow::_ImageMessage(BMessage* message)
{
	document_location where;
	BImageBlock* image;
	if (!_SelectedImage(&where, &image))
		return;
	if (message->what == MSG_IMAGE_REPLACE) {
		if (fImagePanel == NULL) {
			BMessenger target(this);
			fImagePanel = new BFilePanel(B_OPEN_PANEL, &target, NULL,
				B_FILE_NODE, false, new BMessage(MSG_IMAGE_FILE),
				image_ref_filter());
		}
		BMessage open(MSG_IMAGE_FILE);
		open.AddBool("replace", true);
		fImagePanel->SetMessage(&open);
		fImagePanel->Show();
		return;
	}

	BImageBlock* copy = static_cast<BImageBlock*>(image->Clone());
	if (copy == NULL)
		return;
	image_format format = copy->Format();
	if (message->what == MSG_IMAGE_RESET_SIZE) {
		BMemoryIO stream(copy->Data(), copy->DataSize());
		BBitmap* bitmap = BTranslationUtils::GetBitmap(&stream);
		natural_size(bitmap, column_width(fDocument, where.section),
			&format.width, &format.height);
		delete bitmap;
	} else {
		float value;
		if (message->FindFloat("width", &value) == B_OK && value >= 4)
			format.width = value;
		if (message->FindFloat("height", &value) == B_OK && value >= 4)
			format.height = value;
		bool keep;
		if (message->FindBool("keep", &keep) == B_OK) {
			if (keep)
				format.flags |= B_IMAGE_KEEP_PROPORTIONS;
			else
				format.flags &= ~B_IMAGE_KEEP_PROPORTIONS;
		}
		int32 wrap;
		bool hasWrap = message->FindInt32("wrap", &wrap) == B_OK
			&& wrap >= B_IMAGE_WRAP_INLINE && wrap <= B_IMAGE_WRAP_IN_FRONT;
		int32 side;
		bool hasSide = message->FindInt32("side", &side) == B_OK
			&& side >= B_IMAGE_SIDE_BOTH && side <= B_IMAGE_SIDE_LARGEST;
		// The old square left and square right become Square, with the
		// text on the other side, when the wrap is chosen again.
		if ((hasWrap || hasSide)
			&& (format.wrap == B_IMAGE_WRAP_SQUARE_LEFT
				|| format.wrap == B_IMAGE_WRAP_SQUARE_RIGHT)) {
			bool atLeft = format.wrap == B_IMAGE_WRAP_SQUARE_LEFT;
			format.side = atLeft ? B_IMAGE_SIDE_RIGHT : B_IMAGE_SIDE_LEFT;
			format.alignment = atLeft ? B_PARAGRAPH_ALIGN_LEFT
				: B_PARAGRAPH_ALIGN_RIGHT;
			format.wrap = B_IMAGE_WRAP_SQUARE;
		}
		if (hasWrap)
			format.wrap = wrap;
		if (hasSide)
			format.side = side;

		// Where a floating picture is (round 7). A drag, another Relative
		// to, or Fix position on page keep it where it is on the page and
		// work out the offsets from that; an offset typed in is taken as
		// it is.
		BRect page;
		BRect frame;
		BPoint anchor;
		page_setup setup;
		bool placed = fPageView->Layout().ImagePlace(where, &page, &frame,
			&anchor, &setup);
		bool keepPlace = false;
		BRect moved;
		if (message->FindRect("frame", &moved) == B_OK) {
			frame = moved;
			keepPlace = true;
		}
		int32 relative;
		if (message->FindInt32("horizontal", &relative) == B_OK
			&& relative >= B_IMAGE_RELATIVE_PARAGRAPH
			&& relative <= B_IMAGE_RELATIVE_PAGE) {
			format.horizontal = relative;
			keepPlace = true;
		}
		if (message->FindInt32("vertical", &relative) == B_OK
			&& relative >= B_IMAGE_RELATIVE_PARAGRAPH
			&& relative <= B_IMAGE_RELATIVE_PAGE) {
			format.vertical = relative;
			keepPlace = true;
		}
		bool fixed;
		if (message->FindBool("fixed", &fixed) == B_OK) {
			format.vertical = fixed ? B_IMAGE_RELATIVE_PAGE
				: B_IMAGE_RELATIVE_PARAGRAPH;
			if (fixed)
				format.flags &= ~B_IMAGE_MOVES_WITH_TEXT;
			else
				format.flags |= B_IMAGE_MOVES_WITH_TEXT;
			keepPlace = true;
		}
		if (keepPlace && placed) {
			image_offsets(format, page, frame, anchor, setup, &format.x,
				&format.y);
			format.flags |= B_IMAGE_POSITIONED;
			format.flags &= ~B_IMAGE_ALIGNED;
		}
		float offset;
		if (message->FindFloat("x", &offset) == B_OK) {
			format.x = offset;
			format.flags |= B_IMAGE_POSITIONED;
			format.flags &= ~B_IMAGE_ALIGNED;
		}
		if (message->FindFloat("y", &offset) == B_OK) {
			format.y = offset;
			format.flags |= B_IMAGE_POSITIONED;
		}
		const char* text;
		if (message->FindString("caption", &text) == B_OK)
			copy->SetCaption(text);
		if (message->FindString("alt", &text) == B_OK)
			copy->SetAltText(text);
	}
	copy->SetFormat(format);
	document_extent caret;
	caret.start = caret.end = fPageView->Caret();
	BDocumentEdit* edit = BDocumentEdit::ReplaceBlock(fDocument, where, copy,
		caret, caret);
	delete copy;
	if (edit != NULL && fPageView->Do(edit) == B_OK)
		fPageView->SelectImage(where);
}


void
WritanWindow::_UpdateObject()
{
	document_location where;
	BImageBlock* image = NULL;
	BChartBlock* chart = NULL;
	BShapeBlock* shape = NULL;
	BTable* table = NULL;
	bool inside = false;
	int32 row = 0;
	int32 column = 0;
	int32 object = 0;
	if (fPageView->EditedEquation() != 0)
		object = SidePanel::kEquationObject;
	else if (_SelectedImage(&where, &image))
		object = B_IMAGE_BLOCK;
	else if ((chart = static_cast<BChartBlock*>(
			_SelectedBlock(&where, B_CHART_BLOCK))) != NULL)
		object = B_CHART_BLOCK;
	else if ((shape = _CurrentShape(&where, &inside)) != NULL)
		object = B_SHAPE_BLOCK;
	else if (_CurrentTable(&where, &table, &row, &column))
		object = B_TABLE_BLOCK;
	fSidePanel->SetObject(object);
	// A chosen image, shape or chart shows its tab; when it goes, Text is
	// back. Typing in a text box keeps the tab that is showing.
	int32 chosen = object != B_TABLE_BLOCK && !inside ? object : 0;
	if (chosen != 0 && fLastObject != chosen
		&& !fSidePanel->IsHidden(fSidePanel))
		fSidePanel->ShowTab(SidePanel::kObjectTab);
	fLastObject = chosen;
	if (fSidePanel->IsHidden(fSidePanel))
		return;
	if (image != NULL) {
		// Where it is, from what Horizontal and Vertical are relative to.
		const image_format& format = image->Format();
		float x = format.x;
		float y = format.y;
		BRect page;
		BRect frame;
		BPoint anchor;
		page_setup setup;
		if ((format.flags & B_IMAGE_POSITIONED) == 0
			&& fPageView->Layout().ImagePlace(where, &page, &frame, &anchor,
				&setup))
			image_offsets(format, page, frame, anchor, setup, &x, &y);
		fSidePanel->UpdateImage(*image, x, y);
	} else if (chart != NULL)
		fSidePanel->UpdateChart(*chart);
	else if (shape != NULL)
		fSidePanel->UpdateShape(*shape);
	else if (table != NULL)
		fSidePanel->UpdateTable(*table, row, column);
	else if (object == SidePanel::kEquationObject) {
		fSidePanel->UpdateEquation(fPageView->EquationIsLinear(),
			fPageView->EquationNormalText());
	}
}


BBlock*
WritanWindow::_SelectedBlock(document_location* where, int32 kind) const
{
	if (!fPageView->SelectedImage(where))
		return NULL;
	BFlow* flow = fDocument->FlowAt(*where);
	BBlock* block = flow != NULL ? flow->BlockAt(where->block) : NULL;
	return block != NULL && block->Kind() == kind ? block : NULL;
}


//! The chosen shape, or the text box the caret is in (`inside`).
BShapeBlock*
WritanWindow::_CurrentShape(document_location* where, bool* inside) const
{
	*inside = false;
	BBlock* block = _SelectedBlock(where, B_SHAPE_BLOCK);
	if (block != NULL)
		return static_cast<BShapeBlock*>(block);
	document_location at = fPageView->Caret();
	if (at.cell == 0)
		return NULL;
	at.cell = 0;
	at.cell_block = 0;
	at.offset = 0;
	BFlow* flow = fDocument->FlowAt(at);
	block = flow != NULL ? flow->BlockAt(at.block) : NULL;
	if (block == NULL || block->Kind() != B_SHAPE_BLOCK)
		return NULL;
	*where = at;
	*inside = true;
	return static_cast<BShapeBlock*>(block);
}


void
WritanWindow::_InsertShape(int32 kind)
{
	document_extent range = fPageView->Selection();
	if (range.start.cell != 0 || range.start.flow == B_NOTE_FLOW
		|| kind < B_SHAPE_RECTANGLE || kind > B_SHAPE_TEXT_BOX)
		return;
	character_attributes look = fPageView->CurrentAttributes();
	look.link = 0;
	BShapeBlock shape((shape_kind)kind, look);
	if (shape.InitCheck() != B_OK)
		return;
	shape_format format = shape.Format();
	float column = column_width(fDocument, range.start.section);
	if (format.width > column) {
		if (kind != B_SHAPE_TEXT_BOX)
			format.height *= column / format.width;
		format.width = column;
	}
	shape.SetFormat(format);
	BDocumentEdit* edit = BDocumentEdit::InsertBlock(fDocument, range, &shape);
	if (edit == NULL || fPageView->Do(edit) != B_OK)
		return;
	document_location where = fPageView->Caret();
	where.block--;
	where.offset = 0;
	if (kind == B_SHAPE_TEXT_BOX) {
		// The caret goes into the box.
		document_extent inside;
		inside.start = where;
		inside.start.cell = 1;
		inside.start.cell_block = 0;
		inside.end = inside.start;
		fPageView->Select(inside);
	} else
		fPageView->SelectImage(where);
	if (fSidePanel->IsHidden(fSidePanel))
		PostMessage(MSG_TOGGLE_PANEL);
	fSidePanel->SetObject(B_SHAPE_BLOCK);
	fSidePanel->ShowTab(SidePanel::kObjectTab);
}


//! The text of a table cell, its paragraphs joined by spaces.
static BString
cell_text(const BTable& table, int32 row, int32 column)
{
	BString text;
	BFlow* flow = table.CellAt(row, column);
	for (int32 b = 0; flow != NULL && b < flow->CountBlocks(); b++) {
		if (flow->BlockAt(b)->Kind() != B_PARAGRAPH_BLOCK)
			continue;
		if (!text.IsEmpty())
			text << ' ';
		text << static_cast<BParagraph*>(flow->BlockAt(b))->Text();
	}
	text.RemoveAll("\xef\xbf\xbc");
	text.Trim();
	return text;
}


//! A number as typed in a cell: "1 250,5", "12%", "-3.2"; false for text.
static bool
cell_number(const BString& text, double* value)
{
	BString clean(text);
	clean.RemoveAll(" ");
	clean.RemoveAll("%");
	clean.ReplaceAll(',', '.');
	if (clean.IsEmpty())
		return false;
	char* end = NULL;
	*value = strtod(clean.String(), &end);
	return end != NULL && *end == '\0' && isfinite(*value);
}


/*!	The numbers of a table as a chart: a first row of text names the
	series, a first column of text names the rows. False when the table has
	no numbers.
*/
static bool
chart_from_table(const BTable& table, BChartBlock* chart)
{
	int32 rows = table.CountRows();
	int32 columns = table.CountColumns();
	double value;
	bool header = rows > 1 && table.Format().header_rows > 0;
	if (rows > 1 && !header) {
		header = true;
		for (int32 c = columns > 1 ? 1 : 0; c < columns; c++) {
			if (cell_number(cell_text(table, 0, c), &value))
				header = false;
		}
	}
	int32 firstRow = header ? 1 : 0;
	bool labels = columns > 1;
	for (int32 r = firstRow; labels && r < rows; r++) {
		if (cell_number(cell_text(table, r, 0), &value))
			labels = false;
	}
	int32 firstColumn = labels ? 1 : 0;
	int32 count = std::min(rows - firstRow, BChartBlock::kMaxRows);
	int32 series = std::min(columns - firstColumn, BChartBlock::kMaxSeries);
	if (count < 1 || series < 1 || chart->SetSize(count, series) != B_OK)
		return false;
	bool numbers = false;
	for (int32 r = 0; r < count; r++) {
		for (int32 s = 0; s < series; s++) {
			if (cell_number(cell_text(table, firstRow + r, firstColumn + s),
					&value)) {
				chart->SetValue(r, s, value);
				numbers = true;
			} else
				chart->SetValue(r, s, 0);
		}
	}
	for (int32 s = 0; header && s < series; s++)
		chart->SetSeriesName(s, cell_text(table, 0, firstColumn + s));
	for (int32 r = 0; r < count; r++) {
		BString name = labels ? cell_text(table, firstRow + r, 0)
			: BString() << r + 1;
		chart->SetRowLabel(r, name);
	}
	if (header && labels)
		chart->SetTitle(cell_text(table, 0, 0));
	return numbers;
}


void
WritanWindow::_InsertChart()
{
	BChartBlock chart;
	if (chart.InitCheck() != B_OK)
		return;
	document_extent range = fPageView->Selection();
	document_location tableAt;
	BTable* table;
	int32 row;
	int32 column;
	bool fromTable = _CurrentTable(&tableAt, &table, &row, &column);
	if (fromTable) {
		if (!chart_from_table(*table, &chart)) {
			BAlert* alert = new BAlert(B_TRANSLATE("Chart"),
				B_TRANSLATE("Put numbers in the table to make a chart."),
				B_TRANSLATE("OK"));
			alert->Go(NULL);
			return;
		}
		// The chart goes after the table.
		range.start = tableAt;
		range.start.block++;
		range.end = range.start;
		range.start.offset = range.end.offset = 0;
	} else if (range.start.cell != 0 || range.start.flow == B_NOTE_FLOW)
		return;
	chart_format format = chart.Format();
	float width = column_width(fDocument, range.start.section);
	if (format.width > width && format.width > 0) {
		format.height *= width / format.width;
		format.width = width;
	}
	chart.SetFormat(format);
	BDocumentEdit* edit = fDocument->ParagraphAt(range.start) != NULL
		? BDocumentEdit::InsertBlock(fDocument, range, &chart)
		: BDocumentEdit::InsertObject(fDocument, range.start, &chart);
	if (edit == NULL || fPageView->Do(edit) != B_OK)
		return;
	document_location where = fPageView->Caret();
	if (fDocument->ParagraphAt(where) != NULL) {
		where.block--;
		where.offset = 0;
	}
	fPageView->SelectImage(where);
	if (fSidePanel->IsHidden(fSidePanel))
		PostMessage(MSG_TOGGLE_PANEL);
	fSidePanel->SetObject(B_CHART_BLOCK);
	fSidePanel->ShowTab(SidePanel::kObjectTab);
	// A chart of sample numbers asks for the real ones.
	if (!fromTable)
		PostMessage(MSG_CHART_DATA);
}


void
WritanWindow::_ShapeMessage(BMessage* message)
{
	document_location where;
	bool inside;
	BShapeBlock* shape = _CurrentShape(&where, &inside);
	if (shape == NULL)
		return;
	BShapeBlock* copy = static_cast<BShapeBlock*>(shape->Clone());
	if (copy == NULL)
		return;
	shape_format format = copy->Format();
	float value;
	if (message->FindFloat("width", &value) == B_OK && value >= 4)
		format.width = value;
	if (message->FindFloat("height", &value) == B_OK && value >= 4)
		format.height = value;
	if (message->FindFloat("line width", &value) == B_OK && value >= 0)
		format.line_width = value;
	rgb_color color;
	if (message->FindColor("line", &color) == B_OK)
		format.line_color = color;
	if (message->FindColor("fill", &color) == B_OK)
		format.fill_color = color;
	// Review 4.4: a thickness picked after "No line" shows the line again.
	if (message->FindFloat("line width", &value) == B_OK && value > 0
		&& !message->HasColor("line") && format.line_color.alpha == 0)
		format.line_color.alpha = 255;
	int32 number;
	if (message->FindInt32("align", &number) == B_OK)
		format.alignment = number;
	bool flip;
	if (message->FindBool("flip", &flip) == B_OK) {
		if (flip)
			format.flags |= B_SHAPE_FLIP_LINE;
		else
			format.flags &= ~B_SHAPE_FLIP_LINE;
	}
	// A text box keeps its kind, so its text stays.
	if (message->FindInt32("shape", &number) == B_OK
		&& copy->ShapeKind() != B_SHAPE_TEXT_BOX
		&& number >= B_SHAPE_RECTANGLE && number <= B_SHAPE_ARROW)
		copy->SetShapeKind((shape_kind)number);
	const char* text;
	if (message->FindString("alt", &text) == B_OK)
		copy->SetAltText(text);
	copy->SetFormat(format);
	document_extent selection = fPageView->Selection();
	if (!inside)
		selection.start = selection.end = fPageView->Caret();
	BDocumentEdit* edit = BDocumentEdit::ReplaceBlock(fDocument, where, copy,
		selection, selection);
	delete copy;
	if (edit != NULL && fPageView->Do(edit) == B_OK && !inside)
		fPageView->SelectImage(where);
}


void
WritanWindow::_ChartMessage(BMessage* message)
{
	document_location where;
	BChartBlock* chart = static_cast<BChartBlock*>(
		_SelectedBlock(&where, B_CHART_BLOCK));
	if (chart == NULL)
		return;
	if (message->what == MSG_CHART_DATA) {
		(new ChartDataWindow(this, *chart))->Show();
		return;
	}
	BChartBlock* copy = static_cast<BChartBlock*>(chart->Clone());
	if (copy == NULL)
		return;
	if (message->what == MSG_CHART_DATA_SET) {
		// Only the numbers and their names; the look stays.
		BMessage archive;
		BChartBlock data;
		if (message->FindMessage("chart", &archive) != B_OK
			|| data.InitCheck() != B_OK || data.SetTo(&archive) != B_OK
			|| copy->SetSize(data.CountRows(), data.CountSeries()) != B_OK) {
			delete copy;
			return;
		}
		for (int32 s = 0; s < data.CountSeries(); s++)
			copy->SetSeriesName(s, data.SeriesName(s));
		for (int32 r = 0; r < data.CountRows(); r++) {
			copy->SetRowLabel(r, data.RowLabel(r));
			for (int32 s = 0; s < data.CountSeries(); s++)
				copy->SetValue(r, s, data.Value(r, s));
		}
	} else {
		chart_format format = copy->Format();
		float value;
		if (message->FindFloat("width", &value) == B_OK && value >= 36)
			format.width = value;
		if (message->FindFloat("height", &value) == B_OK && value >= 36)
			format.height = value;
		int32 number;
		if (message->FindInt32("kind", &number) == B_OK)
			format.kind = number;
		if (message->FindInt32("align", &number) == B_OK)
			format.alignment = number;
		bool on;
		if (message->FindBool("legend", &on) == B_OK) {
			if (on)
				format.flags |= B_CHART_LEGEND;
			else
				format.flags &= ~B_CHART_LEGEND;
		}
		if (message->FindBool("values", &on) == B_OK) {
			if (on)
				format.flags |= B_CHART_VALUES;
			else
				format.flags &= ~B_CHART_VALUES;
		}
		const char* text;
		if (message->FindString("title", &text) == B_OK)
			copy->SetTitle(text);
		if (message->FindString("alt", &text) == B_OK)
			copy->SetAltText(text);
		copy->SetFormat(format);
	}
	document_extent caret;
	caret.start = caret.end = fPageView->Caret();
	BDocumentEdit* edit = BDocumentEdit::ReplaceBlock(fDocument, where, copy,
		caret, caret);
	delete copy;
	if (edit != NULL && fPageView->Do(edit) == B_OK)
		fPageView->SelectImage(where);
}


void
WritanWindow::_SaveAsTemplate(const char* name)
{
	BString file(name);
	file.Trim();
	if (file.IsEmpty())
		return;
	file.ReplaceAll('/', '-');
	if (!file.IEndsWith(".odt"))
		file << ".odt";
	entry_ref folder;
	status_t status = templates_directory(&folder, true);
	BDirectory directory(&folder);
	BEntry entry(&directory, file);
	if (status == B_OK && entry.Exists()) {
		BString text(B_TRANSLATE("There's already a template called "
			"\"%name%\". Replace it?"));
		text.ReplaceFirst("%name%", name);
		BAlert* alert = new BAlert(B_TRANSLATE("Save as template"), text,
			B_TRANSLATE("Cancel"), B_TRANSLATE("Replace"), NULL,
			B_WIDTH_AS_USUAL, B_WARNING_ALERT);
		alert->SetShortcut(0, B_ESCAPE);
		if (alert->Go() != 1)
			return;
	}
	entry_ref ref;
	if (status == B_OK)
		status = entry.GetRef(&ref);
	if (status == B_OK)
		status = _WriteFile(ref, WRITAN_ODT_FORMAT);
	if (status != B_OK) {
		BString text(B_TRANSLATE("Couldn't save the template: %error%"));
		text.ReplaceFirst("%error%", strerror(status));
		BAlert* alert = new BAlert(B_TRANSLATE("Save as template"), text,
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->Go(NULL);
	}
}


void
WritanWindow::_FindAll()
{
	fHits.clear();
	const char* needle = fFindBar->FindText();
	int32 length = strlen(needle);
	bool matchCase = fFindBar->MatchCase();
	bool wholeWords = fFindBar->WholeWords();
	document_location caret = fPageView->Selection().start;
	fHit = -1;
	auto search = [&](BParagraph* paragraph, const document_location& at) {
			const char* text = paragraph->Text();
			int32 textLength = paragraph->Length();
			for (int32 i = 0; i < textLength; i++) {
				// Only at the start of a character.
				if (((unsigned char)text[i] & 0xc0) == 0x80)
					continue;
				int32 end = match_at(text, textLength, i, needle, matchCase);
				if (end < 0)
					continue;
				if (wholeWords && (is_word_character(character_before(text, i))
					|| is_word_character(character_after(text, textLength,
						end))))
					continue;
				document_extent hit;
				hit.start = hit.end = at;
				hit.start.offset = i;
				hit.end.offset = end;
				if (fHit < 0 && compare_positions(hit.start, caret) >= 0)
					fHit = (int32)fHits.size();
				fHits.push_back(hit);
				i = end - 1;
			}
	};
	for (int32 s = 0; length > 0 && s < fDocument->CountSections(); s++) {
		BSection* section = fDocument->SectionAt(s);
		for (int32 b = 0; b < section->CountBlocks(); b++) {
			document_location at = {};
			at.section = s;
			at.block = b;
			BBlock* block = section->BlockAt(b);
			if (block->Kind() == B_PARAGRAPH_BLOCK) {
				search(static_cast<BParagraph*>(block), at);
				continue;
			}
			// The cells one after the other, and (review 4.17) the text of
			// a text box.
			for (int32 cell = 0; cell < count_block_flows(block); cell++) {
				BFlow* flow = block_flow_at(block, cell);
				for (int32 p = 0; flow != NULL && p < flow->CountBlocks();
						p++) {
					if (flow->BlockAt(p)->Kind() != B_PARAGRAPH_BLOCK)
						continue;
					at.cell = cell + 1;
					at.cell_block = p;
					search(static_cast<BParagraph*>(flow->BlockAt(p)), at);
				}
			}
		}
	}
	if (fHit < 0 && !fHits.empty())
		fHit = 0;
	fFindBar->SetCount(fHit, (int32)fHits.size());
	fPageView->SetHits(fHits, fHit);
}


void
WritanWindow::_FindStep(bool forward)
{
	if (fHits.empty()) {
		_FindAll();
		if (fHits.empty())
			return;
	}
	int32 count = (int32)fHits.size();
	// The first step goes to the hit the count shows.
	document_extent selection = fPageView->Selection();
	bool onHit = fHit >= 0 && compare_positions(selection.start,
		fHits[fHit].start) == 0 && compare_positions(selection.end,
		fHits[fHit].end) == 0;
	if (onHit || fHit < 0)
		fHit = ((fHit < 0 ? 0 : fHit) + (forward ? 1 : count - 1)) % count;
	fPageView->Select(fHits[fHit]);
	fPageView->ScrollToCaret();
	fFindBar->SetCount(fHit, count);
	fPageView->SetHits(fHits, fHit);
}


void
WritanWindow::_Replace(bool all)
{
	if (fHits.empty())
		return;
	BString with = fFindBar->ReplaceText();
	if (!all) {
		document_extent selection = fPageView->Selection();
		if (fHit < 0 || compare_positions(selection.start,
				fHits[fHit].start) != 0
			|| compare_positions(selection.end, fHits[fHit].end) != 0) {
			_FindStep(true);
			return;
		}
		fPageView->InsertText(with.String(), false);
		_FindAll();
		if (!fHits.empty())
			_FindStep(true);
		return;
	}
	// Every hit in one step of undo (review 1.4): one edit per hit, from
	// the last to the first so the earlier places stay right, joined. Only
	// the found text changes: comments and tracked changes around it stay,
	// and with Track changes on the replacements are tracked.
	bool tracked = fDocument->TrackChanges();
	BString author = writan_author();
	time_t when = time(NULL);
	BDocument work(*fDocument);
	BDocumentEdit* joined = NULL;
	for (int32 h = (int32)fHits.size() - 1; h >= 0; h--) {
		BParagraph* paragraph = work.ParagraphAt(fHits[h].start);
		if (paragraph == NULL)
			continue;
		character_attributes look = paragraph->AttributesAt(
			fHits[h].start.offset + 1);
		BDocumentEdit* edit = tracked
			? BDocumentEdit::TrackedInsertText(&work, fHits[h], with.String(),
				look, author.String(), when, BDocumentKit::B_EDIT_INSERT)
			: BDocumentEdit::InsertText(&work, fHits[h], with.String(), look,
				BDocumentKit::B_EDIT_INSERT);
		if (edit == NULL || edit->InitCheck() != B_OK) {
			// B31: Do() below shows why, and changes nothing.
			delete joined;
			joined = edit;
			break;
		}
		if (edit->Do(&work) != B_OK) {
			delete edit;
			delete joined;
			joined = NULL;
			break;
		}
		joined = joined == NULL ? edit : BDocumentEdit::Join(joined, edit);
		// Check of round 8, N15: when the join fails (memory ran out) no
		// hit is replaced, not only the ones before; Do() says why.
		if (joined == NULL || joined->InitCheck() != B_OK) {
			fPageView->Do(joined);
			joined = NULL;
			break;
		}
	}
	if (joined != NULL)
		fPageView->Do(joined);
	_FindAll();
}


void
WritanWindow::_SetPageNumbers(int32 kind)
{
	int32 s = fPageView->CurrentSection();
	BSection* section = fDocument->SectionAt(s);
	if (section == NULL || kind < 0 || kind > 3)
		return;
	int32 block;
	int32 current = footer_numbers(fDocument, s, &block);
	if (kind == current)
		return;

	// Up to three edits, made on a copy one after the other and done as
	// one: one undo step.
	BDocument work(*fDocument);
	BDocumentEdit* edit = NULL;
	if (kind != 0 && (section->PageSetup().flags & B_PAGE_FOOTER) == 0) {
		page_setup setup = section->PageSetup();
		setup.flags |= B_PAGE_FOOTER;
		edit = BDocumentEdit::SetPageSetup(&work, s, setup);
		if (edit == NULL || edit->Do(&work) != B_OK) {
			delete edit;
			return;
		}
	}

	// The paragraph with the numbers, an empty footer, or after the text
	// in the footer.
	BFlow* flow = work.FlowAt(s, B_FOOTER_FLOW);
	if (flow == NULL) {
		delete edit;
		return;
	}
	document_extent range = {};
	range.start.section = range.end.section = s;
	range.start.flow = range.end.flow = B_FOOTER_FLOW;
	bool append = false;
	int32 last = flow->CountBlocks() - 1;
	BBlock* lastBlock = flow->BlockAt(last);
	BParagraph* lastParagraph = lastBlock != NULL
		&& lastBlock->Kind() == B_PARAGRAPH_BLOCK
		? static_cast<BParagraph*>(lastBlock) : NULL;
	if (block >= 0) {
		range.start.block = range.end.block = block;
		range.end.offset = static_cast<BParagraph*>(flow->BlockAt(block))
			->Length();
	} else if (flow->IsEmpty()) {
		range.end.block = last;
		range.end.offset = lastParagraph != NULL ? lastParagraph->Length() : 0;
	} else {
		range.start.block = range.end.block = last;
		range.start.offset = range.end.offset = lastParagraph != NULL
			? lastParagraph->Length() : 0;
		append = true;
	}

	BDocument fragment(section->PageSetup(), fDocument->DefaultAttributes());
	BParagraph* paragraph = fragment.ParagraphAt(0, 0);
	if (paragraph == NULL) {
		delete edit;
		return;
	}
	character_attributes look = fDocument->DefaultAttributes();
	look.field = B_FIELD_NONE;
	BString form;
	if (kind == 1)
		form = "{page}";
	else if (kind == 2)
		form = B_TRANSLATE("Page {page}");
	else if (kind == 3)
		form = B_TRANSLATE("Page {page} of {count}");
	// The text, with a field for each placeholder.
	int32 start = 0;
	while (start < form.Length()) {
		int32 next = form.FindFirst("{page}", start);
		int32 field = B_FIELD_PAGE_NUMBER;
		int32 length = 6;
		int32 count = form.FindFirst("{count}", start);
		if (count >= 0 && (next < 0 || count < next)) {
			next = count;
			field = B_FIELD_PAGE_COUNT;
			length = 7;
		}
		if (next < 0)
			next = form.Length();
		if (next > start) {
			paragraph->InsertText(paragraph->Length(), form.String() + start,
				next - start, look);
		}
		if (next >= form.Length())
			break;
		character_attributes value = look;
		value.field = field;
		paragraph->InsertText(paragraph->Length(), "\xef\xbf\xbc", 3, value);
		start = next + length;
	}
	if (append) {
		BParagraph* before = new(std::nothrow) BParagraph(look);
		if (before == NULL
			|| fragment.SectionAt(0)->AddBlock(before, 0) != B_OK) {
			delete before;
			delete edit;
			return;
		}
	}

	BDocumentEdit* text = kind == 0
		? BDocumentEdit::DeleteRange(&work, range)
		: BDocumentEdit::ReplaceRange(&work, range, &fragment, B_EDIT_INSERT);
	if (text == NULL || text->Do(&work) != B_OK) {
		delete text;
		delete edit;
		return;
	}
	edit = edit != NULL ? BDocumentEdit::Join(edit, text) : text;
	if (edit == NULL || edit->InitCheck() != B_OK) {
		// Check of round 8, N13: Do() says why.
		fPageView->Do(edit);
		return;
	}
	if (kind == 0) {
		fPageView->Do(edit);
		return;
	}

	// Centred under the text.
	document_extent line = {};
	line.start.section = line.end.section = s;
	line.start.flow = line.end.flow = B_FOOTER_FLOW;
	line.start.block = line.end.block = append ? last + 1 : range.start.block;
	paragraph_attributes centred;
	default_paragraph_attributes(&centred);
	centred.alignment = B_PARAGRAPH_ALIGN_CENTER;
	BDocumentEdit* centre = BDocumentEdit::SetParagraphAttributes(&work, line,
		centred, B_PARAGRAPH_ALIGNMENT);
	// Check of round 8, N13: a failed centring (B31) fails the whole
	// change with its reason, rather than taking the place of it.
	fPageView->Do(join_part(edit, centre));
}


// #pragma mark - spelling


void
WritanWindow::_CheckSpelling()
{
	fSkippedWord = false;
	if (!writan_preferences().checkSpelling) {
		if (!fMisspellings.empty()) {
			fMisspellings.clear();
			fPageView->SetMisspellings(fMisspellings);
		}
		return;
	}
	document_location caret = fPageView->Caret();
	fSkippedWord = fSpelling->Check(*fDocument,
		fPageView->HasSelection() ? NULL : &caret, fMisspellings);
	fPageView->SetMisspellings(fMisspellings);
}


void
WritanWindow::_NextMisspelling()
{
	std::vector<document_extent> words;
	fSpelling->Check(*fDocument, NULL, words);
	if (words.empty()) {
		BAlert* alert = new BAlert(B_TRANSLATE("Spelling"),
			B_TRANSLATE("The spelling check is complete."), B_TRANSLATE("OK"));
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go(NULL);
		return;
	}
	// The first one after the selection, else the first of the document.
	document_location after = fPageView->Selection().end;
	size_t next = 0;
	for (size_t i = 0; i < words.size(); i++) {
		if (compare_positions(words[i].start, after) >= 0) {
			next = i;
			break;
		}
	}
	fPageView->Select(words[next]);
	fPageView->ScrollToCaret();
}


BString
WritanWindow::_CaretLanguage() const
{
	return Spelling::LanguageOf(*fDocument,
		fPageView->CurrentAttributes().language);
}


void
WritanWindow::_ContextMenu(BPoint where)
{
	BPopUpMenu* menu = new BPopUpMenu("context", false, false);
	if (fPageView->EditedEquation() != 0) {
		// Round 8: what the structures around the caret offer, and the
		// form of the equation.
		BMessage actions;
		fPageView->GetEquationActions(&actions);
		BMessage action;
		for (int32 i = 0; actions.FindMessage("actions", i, &action) == B_OK;
				i++) {
			BMessage* message = new BMessage(MSG_EQUATION_ACTION);
			message->AddInt32("level", action.GetInt32("level", 0));
			message->AddString("action", action.GetString("action", ""));
			BMenuItem* item = new BMenuItem(action.GetString("label", ""),
				message);
			item->SetTarget(this);
			menu->AddItem(item);
		}
		if (menu->CountItems() > 0)
			menu->AddSeparatorItem();
		bool linear = fPageView->EquationIsLinear();
		BMessage* professional = new BMessage(MSG_EQUATION_FORM);
		professional->AddBool("linear", false);
		BMenuItem* item = new BMenuItem(B_TRANSLATE("Professional"),
			professional);
		item->SetMarked(!linear);
		item->SetTarget(this);
		menu->AddItem(item);
		BMessage* linearForm = new BMessage(MSG_EQUATION_FORM);
		linearForm->AddBool("linear", true);
		item = new BMenuItem(B_TRANSLATE("Linear"), linearForm);
		item->SetMarked(linear);
		item->SetTarget(this);
		menu->AddItem(item);
		menu->AddSeparatorItem();
	}
	BString word;
	if (!fPageView->HasSelection()
		&& fSpelling->WordAt(*fDocument, fPageView->Caret(), &fContextWord,
			&word, &fContextLanguage)) {
		BSpellingKit::BSpellChecker* checker
			= fSpelling->CheckerFor(fContextLanguage.String());
		if (checker != NULL) {
			checker->AddMenuItems(menu, word.String(),
				BMessage(MSG_SPELL_REPLACE), this);
			menu->AddSeparatorItem();
		}
	}
	BMenu* languages = new BMenu(B_TRANSLATE("Language"));
	Spelling::AddLanguageItems(languages, _CaretLanguage().String(), this);
	menu->AddItem(languages);
	menu->AddSeparatorItem();
	BMenuItem* item = add_item(menu, B_TRANSLATE("Cut"), B_CUT);
	item->SetTarget(this);
	item->SetEnabled(fPageView->HasSelection());
	item = add_item(menu, B_TRANSLATE("Copy"), B_COPY);
	item->SetTarget(this);
	item->SetEnabled(fPageView->HasSelection());
	item = add_item(menu, B_TRANSLATE("Paste"), B_PASTE);
	item->SetTarget(this);
	// Round 6: review what is here.
	menu->AddSeparatorItem();
	add_item(menu, B_TRANSLATE("New comment"), MSG_NEW_COMMENT)
		->SetTarget(this);
	if (fPageView->CurrentComment() != 0) {
		add_item(menu, B_TRANSLATE("Delete comment"), MSG_DELETE_COMMENT)
			->SetTarget(this);
	}
	if (_ChangeHere()) {
		add_item(menu, B_TRANSLATE("Accept change"), MSG_ACCEPT_CHANGE)
			->SetTarget(this);
		add_item(menu, B_TRANSLATE("Reject change"), MSG_REJECT_CHANGE)
			->SetTarget(this);
	}
	menu->SetAsyncAutoDestruct(true);
	menu->Go(where, true, false, true);
}


bool
WritanWindow::_ChangeHere() const
{
	// A tracked change in the selection, or at the caret.
	document_extent range = fPageView->Selection();
	BParagraph* paragraph = fDocument->ParagraphAt(range.start);
	if (paragraph == NULL)
		return false;
	if (BDocumentKit::compare_positions(range.start, range.end) != 0) {
		// Review 4.17: a change in the selection, not any selection. Over
		// cells or flows: as before, the menu offers it.
		if (range.start.flow != range.end.flow
			|| range.start.note != range.end.note
			|| range.start.cell != range.end.cell
			|| (range.start.cell != 0
				&& range.start.block != range.end.block))
			return true;
		document_location at = range.start;
		bool inCell = at.cell != 0;
		for (int32 steps = 0; steps < 1000000; steps++) {
			bool last = at.section == range.end.section
				&& (inCell ? at.cell_block == range.end.cell_block
					: at.block == range.end.block);
			BParagraph* inside = fDocument->ParagraphAt(at);
			if (inside != NULL) {
				bool first = steps == 0;
				int32 from = first ? range.start.offset : 0;
				int32 to = last ? range.end.offset : inside->Length();
				int32 start = 0;
				for (int32 r = 0; r < inside->CountRuns(); r++) {
					const BDocumentKit::BTextRun* run = inside->RunAt(r);
					int32 end = start + run->Length();
					if (end > from && start < to
						&& run->Attributes().change != 0)
						return true;
					start = end;
				}
				// Its end (the paragraph mark) is selected.
				if (!last && inside->Attributes().change != 0)
					return true;
			}
			if (last)
				break;
			at.offset = 0;
			if (inCell)
				at.cell_block++;
			else
				at.block++;
			BSection* section = fDocument->SectionAt(at.section);
			if (section == NULL)
				break;
			if (!inCell && at.flow == BDocumentKit::B_BODY_FLOW) {
				// The body goes on in the next section.
				if (at.block >= section->CountBlocks()) {
					at.section++;
					at.block = 0;
					if (at.section > range.end.section)
						break;
				}
				continue;
			}
			BFlow* flow = fDocument->FlowAt(at);
			int32 index = inCell ? at.cell_block : at.block;
			if (flow == NULL || index >= flow->CountBlocks())
				break;
		}
		return false;
	}
	int32 offset = range.start.offset;
	if (offset < paragraph->Length()
		&& paragraph->AttributesAt(offset + 1).change != 0)
		return true;
	if (offset > 0 && paragraph->AttributesAt(offset).change != 0)
		return true;
	return offset == paragraph->Length()
		&& paragraph->Attributes().change != 0;
}


void
WritanWindow::_LanguageMenu(BPoint where)
{
	BPopUpMenu* menu = new BPopUpMenu("language", false, false);
	Spelling::AddLanguageItems(menu, _CaretLanguage().String(), this);
	menu->SetAsyncAutoDestruct(true);
	menu->Go(where, true, false, true);
}


void
WritanWindow::_SetLanguage(const char* language)
{
	character_attributes attributes = fPageView->CurrentAttributes();
	if (fPageView->HasSelection()) {
		// The selection: its own language.
		strlcpy(attributes.language, language, sizeof(attributes.language));
		fPageView->SetCharacterAttributes(attributes, B_CHARACTER_LANGUAGE);
	} else {
		// No selection: the language of the document, and all its text
		// follows it. One edit, so that one Undo puts both back.
		document_extent selection = fPageView->Selection();
		BDocumentEdit* edit = BDocumentEdit::SetDocumentLanguage(fDocument,
			language, selection);
		BDocument work(*fDocument);
		if (edit == NULL || edit->Do(&work) != B_OK) {
			delete edit;
			return;
		}
		attributes.language[0] = '\0';
		document_extent all;
		all.start = work.StartLocation();
		all.end = work.EndLocation();
		BDocumentEdit* runs = BDocumentEdit::SetCharacterAttributes(&work,
			all, attributes, B_CHARACTER_LANGUAGE);
		// Check of round 8, N13: a document without text has no runs to
		// change (B_BAD_VALUE), and the language alone changes; any other
		// failure fails the whole change with its reason.
		fPageView->Do(join_part(edit, runs));
		// The caret stays where it was.
		fPageView->Select(selection);
	}
	_CheckSpelling();
	_UpdateControls(false);
}


void
WritanWindow::_SetHyphenation(bool hyphenate)
{
	fPageView->Do(BDocumentEdit::SetHyphenation(fDocument, hyphenate,
		fPageView->Selection()));
}


// The paragraphs of the selection, each keeping its other flags (a page
// break before one is not copied to the others).
void
WritanWindow::_HyphenateParagraphs(bool hyphenate)
{
	document_extent selection = fPageView->Selection();
	std::vector<document_location> paragraphs;
	if (selection.start.cell != 0 || selection.start.flow != 0
		|| selection.start.note != 0) {
		paragraphs.push_back(selection.start);
	} else {
		for (int32 s = selection.start.section; s <= selection.end.section
				&& s < fDocument->CountSections(); s++) {
			int32 first = s == selection.start.section
				? selection.start.block : 0;
			int32 last = s == selection.end.section ? selection.end.block
				: fDocument->SectionAt(s)->CountBlocks() - 1;
			for (int32 b = first; b <= last; b++) {
				document_location at = {};
				at.section = s;
				at.block = b;
				paragraphs.push_back(at);
			}
		}
	}
	// Each edit is made for the document as the one before leaves it.
	BDocument work(*fDocument);
	BDocumentEdit* edit = NULL;
	for (size_t i = 0; i < paragraphs.size(); i++) {
		BParagraph* paragraph = work.ParagraphAt(paragraphs[i]);
		if (paragraph == NULL)
			continue;
		paragraph_attributes attributes = paragraph->Attributes();
		if (hyphenate)
			attributes.flags &= ~B_DONT_HYPHENATE;
		else
			attributes.flags |= B_DONT_HYPHENATE;
		document_extent range;
		range.start = range.end = paragraphs[i];
		BDocumentEdit* one = BDocumentEdit::SetParagraphAttributes(&work,
			range, attributes, B_PARAGRAPH_FLAGS);
		// Check of round 8, N13: only a paragraph that needs no change
		// (B_BAD_VALUE) is left out; memory running out fails the whole
		// change with its reason.
		if (one != NULL && one->InitCheck() == B_BAD_VALUE) {
			delete one;
			continue;
		}
		if (one == NULL || one->InitCheck() != B_OK) {
			delete edit;
			fPageView->Do(one);
			return;
		}
		if (one->Do(&work) != B_OK) {
			delete one;
			continue;
		}
		edit = edit == NULL ? one : BDocumentEdit::Join(edit, one);
		if (edit == NULL) {
			fPageView->Do(NULL);
			return;
		}
	}
	if (edit != NULL)
		fPageView->Do(edit);
}


}	// namespace Writan
