/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "QuillWindow.h"

#include <Alert.h>
#include <Application.h>
#include <Catalog.h>
#include <Clipboard.h>
#include <ControlLook.h>
#include <DataIO.h>
#include <Directory.h>
#include <File.h>
#include <FilePanel.h>
#include <Language.h>
#include <LayoutBuilder.h>
#include <MenuBar.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <NodeInfo.h>
#include <NodeMonitor.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <PrintJob.h>
#include <Roster.h>
#include <ScrollView.h>
#include <TextView.h>
#include <TranslatorFormats.h>
#include <TranslatorRoster.h>

#include <R5Icons.h>
#include <SegmentedControl.h>
#include <ToolButton.h>
#include <WindowEffects.h>

#include <document/Paragraph.h>
#include <document/Section.h>

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <algorithm>

#include "Chrome.h"
#include "PageView.h"
#include "Preferences.h"
#include "QuillDefs.h"
#include "SidePanel.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "QuillWindow"


using BAppearanceKit::BSegmentedControl;
using BAppearanceKit::BToolButton;
using namespace BDocumentKit;


namespace Quill {


static const int32 kZoomSteps[] = { 25, 50, 75, 100, 125, 150, 200, 300, 400 };
static const int32 kZoomStepCount = sizeof(kZoomSteps) / sizeof(kZoomSteps[0]);
static const char* kPdfPrinter = "Save as PDF";
static const uint32 kMsgWindowClosed = 'qwcl';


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
		fLayout.DrawText(this, fPage, fLayout.PageAt(fPage).frame.LeftTop());
	}

private:
	const DocumentLayout&	fLayout;
	int32					fPage;
};


// #pragma mark - documents


BDocument*
new_document()
{
	QuillPreferences preferences = quill_preferences();
	page_setup setup;
	default_page_setup(&setup, preferences.letter);
	character_attributes text;
	default_character_attributes(&text);
	strlcpy(text.family, preferences.fontFamily.String(), sizeof(text.family));
	text.size = preferences.fontSize;
	return new BDocument(setup, text);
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
load_document(const entry_ref& ref, BDocument** _document, uint32* _format)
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
		if (status == B_OK) {
			file.Seek(0, SEEK_SET);
			status = roster->Translate(&file, &info, NULL, &output,
				R5_DOCUMENT_FORMAT);
		}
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
	*_document = document;
	return B_OK;
}


static const char*
mime_for_format(uint32 format)
{
	switch (format) {
		case QUILL_ODT_FORMAT:
			return QUILL_ODT_MIME;
		case QUILL_RTF_FORMAT:
			return "text/rtf";
		case B_TRANSLATOR_TEXT:
			return "text/plain";
		default:
			return R5_DOCUMENT_MIME_TYPE;
	}
}


// The format a name asks for by its extension; ODT for any other name,
// which then gets ".odt".
static uint32
format_for_name(BString& name)
{
	BString lower(name);
	lower.ToLower();
	if (lower.EndsWith(".odt"))
		return QUILL_ODT_FORMAT;
	if (lower.EndsWith(".rtf"))
		return QUILL_RTF_FORMAT;
	if (lower.EndsWith(".txt") || lower.EndsWith(".text"))
		return B_TRANSLATOR_TEXT;
	if (lower.EndsWith("." R5_DOCUMENT_EXTENSION))
		return R5_DOCUMENT_FORMAT;
	name << ".odt";
	return QUILL_ODT_FORMAT;
}


// #pragma mark - QuillWindow


QuillWindow::QuillWindow(BRect frame, const entry_ref* ref,
	BDocument* document, uint32 format, const char* recovery)
	:
	BWindow(frame, B_TRANSLATE_SYSTEM_NAME("Quill"), B_DOCUMENT_WINDOW,
		B_ASYNCHRONOUS_CONTROLS | B_AUTO_UPDATE_SIZE_LIMITS),
	fDocument(document != NULL ? document : new_document()),
	fHasRef(ref != NULL),
	fFormat(ref != NULL ? format : QUILL_ODT_FORMAT),
	fRecovered(recovery != NULL),
	fWatching(false),
	fQuitAfterSave(false),
	fWords(0),
	fPrintView(NULL),
	fSavePanel(NULL),
	fAutosaveRunner(NULL),
	fPrintSettings(NULL)
{
	if (ref != NULL)
		fRef = *ref;
	if (recovery != NULL)
		fRecovery = recovery;
	memset(&fSavedTime, 0, sizeof(fSavedTime));

	QuillPreferences preferences = quill_preferences();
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

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(fMenuBar)
		.Add(toolbar)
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
	if (fHasRef) {
		_Watch();
		be_roster->AddToRecentDocuments(&fRef, QUILL_SIGNATURE);
	}
}


QuillWindow::~QuillWindow()
{
	if (fWatching)
		watch_node(&fWatched, B_STOP_WATCHING, this);
	delete fAutosaveRunner;
	delete fSavePanel;
	delete fPrintSettings;
	// The views go with the window; the page view does not use the document
	// any more.
	delete fDocument;
	fDocument = NULL;
}


void
QuillWindow::Show()
{
	BWindow::Show();
	if (Lock()) {
		quill_update_glass();
		BAppearanceKit::set_view_glass(fMenuBar, true);
		BAppearanceKit::set_view_glass(fToolbar, true);
		BAppearanceKit::set_view_glass(fSidePanel, true);
		BAppearanceKit::set_view_glass(fStatusLine, true);
		quill_chrome_glass(fMenuBar);
		quill_chrome_glass(fToolbar);
		quill_chrome_glass(fSidePanel);
		quill_chrome_glass(fStatusLine);
		// The ruler moves with every scroll and zoom; it draws its own
		// background, so it is not glass.
		// Now the views have their frames: the ruler, the side panel and the
		// toolbar get the values of the caret.
		_UpdateControls(false);
		Unlock();
	}
}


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
QuillWindow::_BuildMenu()
{
	fMenuBar = new ChromeMenuBar("menu bar");

	BMenu* menu = new BMenu(B_TRANSLATE("File"));
	add_item(menu, B_TRANSLATE("New"), MSG_NEW, 'N');
	add_item(menu, B_TRANSLATE("Open" B_UTF8_ELLIPSIS), MSG_OPEN, 'O');
	menu->AddSeparatorItem();
	add_item(menu, B_TRANSLATE("Save"), MSG_SAVE, 'S');
	add_item(menu, B_TRANSLATE("Save as" B_UTF8_ELLIPSIS), MSG_SAVE_AS, 'S',
		B_SHIFT_KEY);
	add_item(menu, B_TRANSLATE("Save as PDF" B_UTF8_ELLIPSIS),
		MSG_SAVE_AS_PDF);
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
	// Tables, images and page breaks come with the next version.
	add_item(menu, B_TRANSLATE("Table" B_UTF8_ELLIPSIS), 0)->SetEnabled(false);
	add_item(menu, B_TRANSLATE("Image" B_UTF8_ELLIPSIS), 0)->SetEnabled(false);
	fMenuBar->AddItem(menu);

	menu = new BMenu(B_TRANSLATE("Format"));
	fFontMenu = new BMenu(B_TRANSLATE("Font"));
	fill_font_menu(fFontMenu, MSG_FONT_FAMILY, NULL);
	fFontMenu->SetRadioMode(true);
	menu->AddItem(fFontMenu);
	fSizeMenu = new BMenu(B_TRANSLATE("Size"));
	for (int32 i = 0; i < kFontSizeCount; i++) {
		char label[16];
		snprintf(label, sizeof(label), "%g", kFontSizes[i]);
		BMessage* message = new BMessage(MSG_FONT_SIZE);
		message->AddFloat("size", kFontSizes[i]);
		fSizeMenu->AddItem(new BMenuItem(label, message));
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
	fStrikeoutItem = add_item(menu, B_TRANSLATE("Strikeout"), MSG_STRIKEOUT,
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
	menu->AddSeparatorItem();

	BMenu* align = new BMenu(B_TRANSLATE("Alignment"));
	const char* alignLabels[] = {
		B_TRANSLATE("Left"), B_TRANSLATE("Center"), B_TRANSLATE("Right"),
		B_TRANSLATE("Justify")
	};
	const char alignKeys[] = { 'L', 'E', 'R', 'J' };
	for (int32 i = 0; i < 4; i++) {
		BMessage* message = new BMessage(MSG_ALIGN);
		message->AddInt32("align", i);
		align->AddItem(new BMenuItem(alignLabels[i], message, alignKeys[i],
			B_SHIFT_KEY));
	}
	menu->AddItem(align);
	BMenu* spacing = new BMenu(B_TRANSLATE("Line spacing"));
	const float spacings[] = { 1.0f, 1.15f, 1.5f, 2.0f };
	for (int32 i = 0; i < 4; i++) {
		char label[16];
		snprintf(label, sizeof(label), "%g", spacings[i]);
		BMessage* message = new BMessage(MSG_LINE_SPACING);
		message->AddFloat("spacing", spacings[i]);
		spacing->AddItem(new BMenuItem(label, message));
	}
	menu->AddItem(spacing);
	add_item(menu, B_TRANSLATE("Increase indent"), MSG_INDENT_MORE, ']');
	add_item(menu, B_TRANSLATE("Decrease indent"), MSG_INDENT_LESS, '[');
	menu->AddSeparatorItem();
	BMessage* paragraph = new BMessage(MSG_PANEL_TAB);
	paragraph->AddInt32("tab", SidePanel::kTextTab);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Paragraph" B_UTF8_ELLIPSIS),
		paragraph));
	BMessage* page = new BMessage(MSG_PANEL_TAB);
	page->AddInt32("tab", SidePanel::kPageTab);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Page" B_UTF8_ELLIPSIS), page));
	fMenuBar->AddItem(menu);

	// Tables come with the next version.
	menu = new BMenu(B_TRANSLATE("Table"));
	add_item(menu, B_TRANSLATE("Insert table" B_UTF8_ELLIPSIS), 0)
		->SetEnabled(false);
	fMenuBar->AddItem(menu);
	menu->SetEnabled(false);

	menu = new BMenu(B_TRANSLATE("Tools"));
	add_item(menu, B_TRANSLATE("Word count"), MSG_WORD_COUNT);
	menu->AddSeparatorItem();
	add_item(menu, B_TRANSLATE("Settings" B_UTF8_ELLIPSIS), MSG_SETTINGS,
		',');
	fMenuBar->AddItem(menu);

	menu = new BMenu(B_TRANSLATE("Help"));
	add_item(menu, B_TRANSLATE("About Quill"), MSG_ABOUT);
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
QuillWindow::_BuildToolbar()
{
	fToolbar = new ChromeView("toolbar", B_HORIZONTAL,
		roundf(6 * be_plain_font->Size() / 12), ChromeView::kEdgeBottom);

	fUndoButton = glyph_button("undo", R5_GLYPH_UNDO, MSG_UNDO,
		B_TRANSLATE("Undo"));
	fRedoButton = glyph_button("redo", R5_GLYPH_REDO, MSG_REDO,
		B_TRANSLATE("Redo"));

	// Paragraph styles come with the next version.
	BPopUpMenu* styleMenu = new BPopUpMenu(B_TRANSLATE("Body text"));
	BMenuField* styleField = new BMenuField("style", NULL, styleMenu);
	styleField->SetEnabled(false);

	BPopUpMenu* fontMenu = new BPopUpMenu(B_TRANSLATE("Font"));
	fill_font_menu(fontMenu, MSG_FONT_FAMILY, NULL);
	fFontField = new BMenuField("font", NULL, fontMenu);
	BPopUpMenu* sizeMenu = new BPopUpMenu("11");
	for (int32 i = 0; i < kFontSizeCount; i++) {
		char label[16];
		snprintf(label, sizeof(label), "%g", kFontSizes[i]);
		BMessage* message = new BMessage(MSG_FONT_SIZE);
		message->AddFloat("size", kFontSizes[i]);
		sizeMenu->AddItem(new BMenuItem(label, message));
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

	// Lists, tables, images and find come with the next version.
	BToolButton* bullets = glyph_button("bullets", R5_GLYPH_BULLETED_LIST, 0,
		B_TRANSLATE("Bulleted list"));
	BToolButton* numbers = glyph_button("numbers", R5_GLYPH_NUMBERED_LIST, 0,
		B_TRANSLATE("Numbered list"));
	BToolButton* table = glyph_button("table", R5_GLYPH_TABLE, 0,
		B_TRANSLATE("Insert table"));
	BToolButton* image = glyph_button("image", R5_GLYPH_IMAGE, 0,
		B_TRANSLATE("Insert image"));
	BToolButton* find = glyph_button("find", R5_GLYPH_SEARCH, 0,
		B_TRANSLATE("Find"));
	BToolButton* later[] = { bullets, numbers, table, image, find };
	for (size_t i = 0; i < sizeof(later) / sizeof(later[0]); i++)
		later[i]->SetEnabled(false);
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
		.Add(new ToolbarSeparator())
		.Add(styleField)
		.Add(fFontField)
		.Add(fSizeField)
		.Add(new ToolbarSeparator())
		.Add(fBoldButton)
		.Add(fItalicButton)
		.Add(fUnderlineButton)
		.Add(fColorButton)
		.Add(fHighlightButton)
		.Add(new ToolbarSeparator())
		.Add(fAlignment)
		.Add(bullets)
		.Add(numbers)
		.Add(new ToolbarSeparator())
		.Add(table)
		.Add(image)
		.AddGlue()
		.Add(find)
		.Add(fPanelButton);
	return fToolbar;
}


void
QuillWindow::_UpdateTitle()
{
	BString title;
	if (fHasRef)
		title = fRef.name;
	else
		title = B_TRANSLATE("Untitled");
	SetTitle(title);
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
QuillWindow::_UpdateControls(bool scrolledOnly)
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
	char size[16];
	snprintf(size, sizeof(size), "%g", character.size);
	BMenuItem* sizeItem = fSizeField->Menu()->FindItem(size);
	if (sizeItem != NULL)
		sizeItem->SetMarked(true);
	else {
		BMenuItem* marked = fSizeField->Menu()->FindMarked();
		if (marked != NULL)
			marked->SetMarked(false);
		fSizeField->MenuItem()->SetLabel(size);
	}

	fBoldButton->SetValue((character.face & B_BOLD_FACE) != 0);
	fItalicButton->SetValue((character.face & B_ITALIC_FACE) != 0);
	fUnderlineButton->SetValue((character.face & B_UNDERSCORE_FACE) != 0);
	fColorButton->SetColorBar(character.color);
	fHighlightButton->SetColorBar(character.highlight);
	fAlignment->SetValue(paragraph.alignment);
	fPanelButton->SetValue(!fSidePanel->IsHidden(fSidePanel));
	fUndoButton->SetEnabled(fHistory.CanUndo());
	fRedoButton->SetEnabled(fHistory.CanRedo());

	if (!fSidePanel->IsHidden(fSidePanel))
		fSidePanel->Update(character, paragraph, page, fUnits);

	BString language;
	const char* code = fDocument->Language();
	if (code != NULL && code[0] != '\0') {
		BLanguage languageInfo(code);
		if (languageInfo.GetName(language) != B_OK)
			language = code;
	}
	fStatusLine->Update(fPageView->CurrentPage(),
		fPageView->Layout().CountPages(), fWords, language.String(),
		fPageView->Zoom());
}


void
QuillWindow::MenusBeginning()
{
	BWindow::MenusBeginning();
	fUndoItem->SetEnabled(fHistory.CanUndo());
	fRedoItem->SetEnabled(fHistory.CanRedo());
	fCutItem->SetEnabled(fPageView->HasSelection());
	fCopyItem->SetEnabled(fPageView->HasSelection());
	fPanelItem->SetMarked(!fSidePanel->IsHidden());
	fRulerItem->SetMarked(!fRuler->IsHidden());

	character_attributes character = fPageView->CurrentAttributes();
	fBoldItem->SetMarked((character.face & B_BOLD_FACE) != 0);
	fItalicItem->SetMarked((character.face & B_ITALIC_FACE) != 0);
	fUnderlineItem->SetMarked((character.face & B_UNDERSCORE_FACE) != 0);
	fStrikeoutItem->SetMarked((character.face & B_STRIKEOUT_FACE) != 0);
	mark_family(fFontMenu, character.family);
	char size[16];
	snprintf(size, sizeof(size), "%g", character.size);
	BMenuItem* sizeItem = fSizeMenu->FindItem(size);
	if (sizeItem != NULL)
		sizeItem->SetMarked(true);
	else if (fSizeMenu->FindMarked() != NULL)
		fSizeMenu->FindMarked()->SetMarked(false);
}


void
QuillWindow::_ApplyPreferences()
{
	QuillPreferences preferences = quill_preferences();
	fUnits = preferences.units;
	fAutosave = preferences.autosave;
	_UpdateControls(false);
}


// #pragma mark - formatting


void
QuillWindow::_Face(uint16 face, uint32 mask, BMessage* message)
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
QuillWindow::_ColorMenu(bool highlight)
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
QuillWindow::_Zoom(int32 direction)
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
QuillWindow::IsDocument(const entry_ref& ref) const
{
	return fHasRef && fRef == ref;
}


bool
QuillWindow::IsUntouched() const
{
	return !fHasRef && !fRecovered && !fHistory.CanUndo();
}


bool
QuillWindow::_IsDirty() const
{
	return fRecovered || !fHistory.IsSaved();
}


bool
QuillWindow::_CanSaveInPlace() const
{
	if (!fHasRef)
		return false;
	switch (fFormat) {
		case QUILL_ODT_FORMAT:
		case QUILL_RTF_FORMAT:
		case B_TRANSLATOR_TEXT:
		case R5_DOCUMENT_FORMAT:
			return true;
		default:
			return false;
	}
}


status_t
QuillWindow::_Write(const entry_ref& ref, uint32 format)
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
		status = BTranslatorRoster::Default()->Translate(&source, NULL, NULL,
			&translated, format);
		if (status != B_OK)
			return status;
		output = &translated;
	}

	BFile file(&ref, B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status = file.InitCheck();
	if (status != B_OK)
		return status;
	const BMallocIO* buffer = (const BMallocIO*)output;
	ssize_t written = file.Write(buffer->Buffer(), buffer->BufferLength());
	if (written < 0)
		return written;
	if ((size_t)written != buffer->BufferLength())
		return B_IO_ERROR;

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

	struct stat info;
	if (file.GetStat(&info) == B_OK)
		fSavedTime = info.st_mtim;
	return B_OK;
}


status_t
QuillWindow::_Save()
{
	if (!_CanSaveInPlace()) {
		_SaveAs();
		return B_OK;
	}
	status_t status = _Write(fRef, fFormat);
	if (status != B_OK) {
		BString text(B_TRANSLATE("Quill could not save \"%name%\": %error%"));
		text.ReplaceFirst("%name%", fRef.name);
		text.ReplaceFirst("%error%", strerror(status));
		BAlert* alert = new BAlert(B_TRANSLATE("Save"), text,
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->Go(NULL);
		return status;
	}
	fHistory.MarkSaved();
	fRecovered = false;
	_RemoveRecovery();
	be_roster->AddToRecentDocuments(&fRef, QUILL_SIGNATURE);
	if (fQuitAfterSave)
		PostMessage(B_QUIT_REQUESTED);
	return B_OK;
}


void
QuillWindow::_SaveAs()
{
	if (fSavePanel == NULL) {
		BMessenger target(this);
		fSavePanel = new BFilePanel(B_SAVE_PANEL, &target, NULL, 0, false);
	}
	BString name;
	if (fHasRef)
		name = fRef.name;
	else
		name << B_TRANSLATE("Untitled") << ".odt";
	fSavePanel->SetSaveText(name);
	if (fHasRef) {
		BEntry entry(&fRef);
		BEntry parent;
		entry_ref directory;
		if (entry.GetParent(&parent) == B_OK
			&& parent.GetRef(&directory) == B_OK)
			fSavePanel->SetPanelDirectory(&directory);
	}
	fSavePanel->Show();
}


status_t
QuillWindow::_SaveTo(const entry_ref& directoryRef, const char* fileName)
{
	BString name(fileName);
	uint32 format = format_for_name(name);
	BDirectory directory(&directoryRef);
	BEntry entry(&directory, name);
	entry_ref ref;
	status_t status = entry.GetRef(&ref);
	if (status == B_OK)
		status = _Write(ref, format);
	if (status != B_OK) {
		BString text(B_TRANSLATE("Quill could not save \"%name%\": %error%"));
		text.ReplaceFirst("%name%", name);
		text.ReplaceFirst("%error%", strerror(status));
		BAlert* alert = new BAlert(B_TRANSLATE("Save"), text,
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->Go(NULL);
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
	be_roster->AddToRecentDocuments(&fRef, QUILL_SIGNATURE);
	if (fQuitAfterSave)
		PostMessage(B_QUIT_REQUESTED);
	return B_OK;
}


void
QuillWindow::_DocumentChanged()
{
	fWords = fDocument->CountWords();
	// Autosave and the recovery copy wait for 3 seconds without a change.
	delete fAutosaveRunner;
	BMessage autosave(MSG_AUTOSAVE);
	fAutosaveRunner = new BMessageRunner(BMessenger(this), &autosave,
		3000000, 1);
}


void
QuillWindow::_Autosave()
{
	delete fAutosaveRunner;
	fAutosaveRunner = NULL;
	if (!_IsDirty())
		return;
	if (fAutosave && _CanSaveInPlace()) {
		if (_Write(fRef, fFormat) == B_OK) {
			fHistory.MarkSaved();
			fRecovered = false;
			_RemoveRecovery();
		}
		return;
	}
	if (!fHasRef)
		_WriteRecovery();
}


void
QuillWindow::_WriteRecovery()
{
	if (fRecovery.Length() == 0) {
		BString directory;
		if (quill_settings_directory(&directory, QUILL_RECOVERY_DIR) != B_OK)
			return;
		char name[64];
		snprintf(name, sizeof(name), "%" B_PRIx64 "-%" B_PRId32 ".r5doc",
			(uint64)real_time_clock_usecs(), (int32)find_thread(NULL));
		fRecovery = BPath(directory.String(), name).Path();
	}
	BFile file(fRecovery.String(), B_WRITE_ONLY | B_CREATE_FILE
		| B_ERASE_FILE);
	if (file.InitCheck() == B_OK && fDocument->Flatten(&file) == B_OK)
		BNodeInfo(&file).SetType(R5_DOCUMENT_MIME_TYPE);
}


void
QuillWindow::_RemoveRecovery()
{
	if (fRecovery.Length() == 0)
		return;
	BEntry(fRecovery.String()).Remove();
	fRecovery = "";
}


void
QuillWindow::_Watch()
{
	BEntry entry(&fRef);
	if (entry.GetNodeRef(&fWatched) != B_OK)
		return;
	fWatching = watch_node(&fWatched, B_WATCH_STAT | B_WATCH_NAME, this)
		== B_OK;
	struct stat info;
	if (entry.GetStat(&info) == B_OK)
		fSavedTime = info.st_mtim;
}


void
QuillWindow::_NodeMonitor(BMessage* message)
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
			// The file is gone: the document stays open, untitled.
			fHasRef = false;
			fWatching = false;
			fRecovered = true;
			_UpdateTitle();
			break;
		case B_STAT_CHANGED:
		{
			int32 fields = message->GetInt32("fields", 0);
			if ((fields & B_STAT_MODIFICATION_TIME) == 0)
				break;
			struct stat info;
			if (BEntry(&fRef).GetStat(&info) != B_OK
				|| (info.st_mtim.tv_sec == fSavedTime.tv_sec
					&& info.st_mtim.tv_nsec == fSavedTime.tv_nsec))
				break;
			fSavedTime = info.st_mtim;
			BString text(B_TRANSLATE("\"%name%\" was changed by another "
				"program. Open that version?"));
			text.ReplaceFirst("%name%", fRef.name);
			BAlert* alert = new BAlert(B_TRANSLATE("File changed"), text,
				B_TRANSLATE("Keep mine"), B_TRANSLATE("Open theirs"), NULL,
				B_WIDTH_AS_USUAL, B_WARNING_ALERT);
			alert->SetShortcut(0, B_ESCAPE);
			if (alert->Go() == 1)
				_Reload();
			break;
		}
	}
}


void
QuillWindow::_Reload()
{
	BDocument* document = NULL;
	uint32 format;
	if (load_document(fRef, &document, &format) != B_OK)
		return;
	*fDocument = *document;
	delete document;
	fFormat = format;
	fHistory.Clear();
	fHistory.MarkSaved();
	fWords = fDocument->CountWords();
	fPageView->DocumentReplaced();
	_UpdateControls(false);
}


void
QuillWindow::_Print(bool pdf)
{
	// The job name becomes the PDF's name: "Report", not "Report.odt".
	BString title(Title());
	int32 dot = title.FindLast('.');
	if (dot > 0)
		title.Truncate(dot);
	BPrintJob job(title.String());
	if (pdf) {
		// The "Save as PDF" printer, whatever printer is the default.
		BMessage* settings = fPrintSettings != NULL
			? new BMessage(*fPrintSettings) : new BMessage;
		settings->RemoveName("current_printer");
		settings->AddString("current_printer", kPdfPrinter);
		job.SetSettings(settings);
	} else if (fPrintSettings != NULL)
		job.SetSettings(new BMessage(*fPrintSettings));

	if (job.ConfigJob() != B_OK)
		return;
	if (!pdf) {
		delete fPrintSettings;
		fPrintSettings = job.Settings();
	}

	const DocumentLayout& layout = fPageView->Layout();
	int32 first = std::max<int32>(1, job.FirstPage());
	int32 last = std::min<int32>(layout.CountPages(), job.LastPage());
	BRect printable = job.PrintableRect();
	job.BeginJob();
	for (int32 page = first; page <= last && job.CanContinue(); page++) {
		fPrintView->SetPage(page - 1);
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
QuillWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case MSG_NEW:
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
		case B_SAVE_REQUESTED:
		{
			entry_ref directory;
			const char* name;
			if (message->FindRef("directory", &directory) == B_OK
				&& message->FindString("name", &name) == B_OK)
				_SaveTo(directory, name);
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
			QuillPreferences preferences = quill_preferences();
			preferences.showPanel = !fSidePanel->IsHidden();
			preferences.showRuler = !fRuler->IsHidden();
			quill_set_preferences(preferences);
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
			float step = message->what == MSG_INDENT_MORE ? 36 : -36;
			attributes.left_indent = std::max(0.0f,
				attributes.left_indent + step);
			fPageView->SetParagraphAttributes(attributes,
				B_PARAGRAPH_LEFT_INDENT);
			break;
		}
		case MSG_TAB_STOPS:
		{
			tab_stop stops[64];
			int32 count = 0;
			float position;
			while (count < 64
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
			// At least an inch of text column and of text height.
			if (setup.width - setup.left_margin - setup.right_margin < 72
				|| setup.height - setup.top_margin - setup.bottom_margin < 72) {
				_UpdateControls(false);
				break;
			}
			fPageView->SetPageSetup(setup);
			break;
		}

		case MSG_WORD_COUNT:
		{
			document_range all;
			all.start = fDocument->Start();
			all.end = fDocument->End();
			BString text;
			fDocument->GetText(all, &text);
			BString report(B_TRANSLATE("Words: %words%\nCharacters: "
				"%characters%\nPages: %pages%"));
			BString number;
			number << fDocument->CountWords();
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

		case MSG_SELECTION_CHANGED:
			_UpdateControls(message->GetBool("scrolled", false));
			break;
		case MSG_DOCUMENT_CHANGED:
			_DocumentChanged();
			break;
		case MSG_AUTOSAVE:
			_Autosave();
			break;
		case MSG_SETTINGS_CHANGED:
			_ApplyPreferences();
			break;
		case B_NODE_MONITOR:
			_NodeMonitor(message);
			break;

		case BAppearanceKit::B_WINDOW_EFFECTS_CHANGED:
			quill_update_glass();
			fMenuBar->Invalidate();
			fToolbar->Invalidate();
			fSidePanel->Invalidate();
			fStatusLine->Invalidate();
			fRuler->Invalidate();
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
QuillWindow::QuitRequested()
{
	if (_IsDirty()) {
		if (fAutosave && _CanSaveInPlace() && _Write(fRef, fFormat) == B_OK) {
			fHistory.MarkSaved();
			fRecovered = false;
		} else {
			BString text(B_TRANSLATE("Save the changes to \"%name%\"?"));
			text.ReplaceFirst("%name%", Title());
			BAlert* alert = new BAlert(B_TRANSLATE("Close"), text,
				B_TRANSLATE("Cancel"), B_TRANSLATE("Don't save"),
				B_TRANSLATE("Save"), B_WIDTH_AS_USUAL, B_OFFSET_SPACING,
				B_WARNING_ALERT);
			alert->SetShortcut(0, B_ESCAPE);
			int32 choice = alert->Go();
			if (choice == 0)
				return false;
			if (choice == 2) {
				fQuitAfterSave = true;
				_Save();
				return false;
			}
		}
	}
	_RemoveRecovery();

	QuillPreferences preferences = quill_preferences();
	preferences.windowFrame = Frame();
	preferences.zoom = fPageView->Zoom();
	quill_set_preferences(preferences);
	be_app->PostMessage(kMsgWindowClosed);
	return true;
}


}	// namespace Quill
