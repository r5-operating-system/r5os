/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * One person: a card to read, or a form to change.
 */


#include "PersonPane.h"

#include <Bitmap.h>
#include <Button.h>
#include <Catalog.h>
#include <GridView.h>
#include <LayoutBuilder.h>
#include <ScrollBar.h>
#include <ScrollView.h>
#include <SpaceLayoutItem.h>
#include <StringView.h>
#include <TextView.h>
#include <Window.h>

#include <AccentButton.h>
#include <Card.h>
#include <R5Icons.h>
#include <R5UI.h>
#include <TextField.h>
#include <ToolButton.h>

#include <string.h>

#include <algorithm>

#include "MrPeeps.h"
#include "PersonPicture.h"


// The labels of the fields are in the catalog with the table that has them.
#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PersonFields"


static const char*
field_label(const char* label)
{
	return B_TRANSLATE_NOCOLLECT(label);
}


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PersonPane"


using namespace BAppearanceKit;


static const float kLabelWidth = 96;
static const float kFormWidth = 560;


static rgb_color
quiet(color_which background, color_which text)
{
	return mix_color(ui_color(background), ui_color(text), 150);
}


// The layout gives every part the height it needs, also below the lower edge.
// This says how far that goes, so that the scroll bar can show the rest.
class Sheet : public BGroupView {
public:
	Sheet()
		:
		BGroupView(B_VERTICAL, 0)
	{
		SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		SetFlags(Flags() | B_FRAME_EVENTS);
	}

	virtual BSize MinSize()
	{
		return BSize(px(200), px(80));
	}

	virtual void DoLayout()
	{
		BGroupView::DoLayout();
		BScrollBar* const bar = ScrollBar(B_VERTICAL);
		const int32 count = GroupLayout()->CountItems();
		if (bar == NULL || count == 0)
			return;
		const float height = GroupLayout()->ItemAt(count - 1)->Frame().bottom;
		const float shown = Bounds().Height();
		bar->SetRange(0, std::max(0.0f, height - shown));
		bar->SetProportion(height > 0 ? std::min(1.0f, shown / height) : 1);
		bar->SetSteps(px(20), std::max(px(20), shown - px(20)));
	}
};


// Text of a card: it goes on on the next line, and can be selected.
class ValueText : public BTextView {
public:
	ValueText(const char* text, const BFont* font)
		:
		BTextView("value", font, NULL, B_WILL_DRAW | B_NAVIGABLE)
	{
		MakeEditable(false);
		SetWordWrap(true);
		SetInsets(0, 0, 0, 0);
		// BTextView fills behind its text with the low color.
		SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		SetLowUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		const rgb_color ink = ui_color(B_DOCUMENT_TEXT_COLOR);
		SetFontAndColor(font, B_FONT_ALL, &ink);
		SetText(text);
		SetExplicitMinSize(BSize(px(60), B_SIZE_UNSET));
	}
};


class NotesText : public BTextView {
public:
	NotesText(const char* text)
		:
		BTextView("notes"),
		fReady(false)
	{
		SetText(text);
		fReady = true;
	}

protected:
	virtual void InsertText(const char* text, int32 length, int32 offset,
		const text_run_array* runs)
	{
		BTextView::InsertText(text, length, offset, runs);
		_Changed();
	}

	virtual void DeleteText(int32 start, int32 finish)
	{
		BTextView::DeleteText(start, finish);
		_Changed();
	}

private:
	void _Changed()
	{
		if (fReady && Window() != NULL)
			Window()->PostMessage(kMsgFormChanged);
	}

	bool fReady;
};


static BStringView*
label_view(const char* text, color_which background, color_which ink)
{
	BStringView* const label = new BStringView(NULL, text);
	label->SetHighColor(quiet(background, ink));
	label->SetAlignment(B_ALIGN_RIGHT);
	label->SetTruncation(B_TRUNCATE_END);
	label->SetExplicitMinSize(BSize(px(kLabelWidth), B_SIZE_UNSET));
	label->SetExplicitMaxSize(BSize(px(kLabelWidth), B_SIZE_UNSET));
	return label;
}


static BStringView*
title_view(const char* text)
{
	BStringView* const title = new BStringView(NULL, text);
	title->SetFont(be_bold_font);
	title->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	return title;
}


static BToolButton*
tool_button(const char* label, r5_glyph glyph, uint32 what)
{
	BToolButton* const button = new BToolButton(label, label,
		new BMessage(what));
	BBitmap* const symbol = r5_glyph_bitmap(glyph, px(16),
		ui_color(B_PANEL_TEXT_COLOR));
	button->SetIcon(symbol, B_CREATE_DISABLED_ICON_BITMAPS);
	delete symbol;
	return button;
}


PersonPane::PersonPane()
	:
	BGroupView(B_VERTICAL, 0),
	fNotes(NULL),
	fSheet(NULL)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	// The columns of the window stay where they are, whatever is shown here.
	SetExplicitMinSize(BSize(px(260), px(120)));
	SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
}


void
PersonPane::_Clear()
{
	fFields.assign(kPersonFieldCount, NULL);
	fNotes = NULL;
	fSheet = NULL;
	while (BView* const child = ChildAt(0)) {
		child->RemoveSelf();
		delete child;
	}
	// A space has no view.
	while (GroupLayout()->CountItems() > 0)
		delete GroupLayout()->RemoveItem((int32)0);
}


BGroupView*
PersonPane::_AddSheet()
{
	Sheet* const sheet = new Sheet;
	fSheet = sheet;
	GroupLayout()->AddView(new BScrollView("person scroll", sheet, 0, false,
		true, B_NO_BORDER));
	sheet->GroupLayout()->SetInsets(px(16));
	sheet->GroupLayout()->SetSpacing(px(12));
	return sheet;
}


void
PersonPane::ShowEmpty(const char* text, bool canAdd)
{
	_Clear();
	BStringView* const line = new BStringView("empty", text);
	line->SetHighColor(quiet(B_PANEL_BACKGROUND_COLOR, B_PANEL_TEXT_COLOR));
	line->SetAlignment(B_ALIGN_CENTER);
	line->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
	line->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	BLayoutBuilder::Group<> builder(this);
	builder.AddGlue().Add(line);
	if (canAdd) {
		builder.AddStrut(px(10)).AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(new BButton("new", B_TRANSLATE("New person"),
				new BMessage(kMsgNew)))
			.AddGlue();
	}
	builder.AddGlue();
}


// #pragma mark - the card


void
PersonPane::_AddRows(BGroupView* sheet, const char* title,
	const std::vector<PersonRow>& rows)
{
	if (rows.empty())
		return;
	BCard* const card = new BCard(title, B_CARD_DOCUMENT);
	BGridView* const grid = new BGridView(px(12), px(5));
	grid->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	for (size_t i = 0; i < rows.size(); i++) {
		int32 column = 0;
		if (!rows[i].label.empty()) {
			BStringView* const label = label_view(rows[i].label.c_str(),
				B_DOCUMENT_BACKGROUND_COLOR, B_DOCUMENT_TEXT_COLOR);
			label->SetAlignment(B_ALIGN_LEFT);
			label->SetExplicitAlignment(BAlignment(B_ALIGN_LEFT,
				B_ALIGN_TOP));
			grid->GridLayout()->AddView(label, 0, (int32)i);
			column = 1;
		}
		grid->GridLayout()->AddView(new ValueText(rows[i].value.c_str(),
			be_plain_font), column, (int32)i);
	}
	BLayoutBuilder::Group<>(card, B_VERTICAL, 0)
		.SetInsets(px(14), px(11), px(14), px(11))
		.Add(title_view(title))
		.AddStrut(px(6))
		.Add(grid);
	sheet->GroupLayout()->AddView(card, 0);
}


void
PersonPane::ShowCard(const PersonValues& values, BBitmap* picture)
{
	_Clear();
	fValues = values;
	BGroupView* const sheet = _AddSheet();

	std::string name = shown_name(values);
	PersonPicture* const round = new PersonPicture(name.c_str(), picture);
	if (name.empty())
		name = B_TRANSLATE("No name");
	BFont large(be_bold_font);
	large.SetSize(be_plain_font->Size() * 1.65f);
	ValueText* const title = new ValueText(name.c_str(), &large);
	title->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	title->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
	const rgb_color ink = ui_color(B_PANEL_TEXT_COLOR);
	title->SetFontAndColor(&large, B_FONT_ALL, &ink);

	std::string about = values[field_index("META:nickname")];
	const std::vector<std::string> groups = split_groups(
		values[field_index("META:group")]);
	for (size_t i = 0; i < groups.size(); i++)
		about += (about.empty() ? "" : ", ") + groups[i];
	BStringView* const below = new BStringView("about", about.c_str());
	below->SetHighColor(quiet(B_PANEL_BACKGROUND_COLOR, B_PANEL_TEXT_COLOR));
	below->SetTruncation(B_TRUNCATE_END);
	below->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
	below->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	BLayoutBuilder::Group<>(sheet)
		.AddGroup(B_HORIZONTAL, px(14), 0)
			.Add(round)
			.AddGroup(B_VERTICAL, 0)
				.AddGlue()
				.Add(title, 0)
				.Add(below)
				.AddGlue()
				.End()
			.End();

	bool canMail = false;
	bool canOpen = false;
	for (int i = 0; i < kPersonFieldCount; i++) {
		if (kPersonFields[i].kind == kMail)
			canMail = canMail || is_mail_address(values[i]);
		else if (kPersonFields[i].kind == kWeb)
			canOpen = canOpen || !web_page(values[i]).empty();
	}
	if (canMail || canOpen) {
		BGroupView* const buttons = new BGroupView(B_HORIZONTAL, px(4));
		if (canMail) {
			buttons->AddChild(tool_button(B_TRANSLATE("Mail"), R5_GLYPH_MAIL,
				kMsgMail));
		}
		if (canOpen) {
			buttons->AddChild(tool_button(B_TRANSLATE("Website"),
				R5_GLYPH_LINK, kMsgWeb));
		}
		buttons->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
		sheet->GroupLayout()->AddView(buttons, 0);
	}

	static const struct {
		field_section	section;
		const char*		title;
	} kSections[] = {
		{ kContactSection, B_TRANSLATE_MARK("Contact") },
		{ kPersonalSection, B_TRANSLATE_MARK("Personal") },
		{ kWorkSection, B_TRANSLATE_MARK("Work") },
		{ kChatSection, B_TRANSLATE_MARK("Chat") },
		{ kNotesSection, B_TRANSLATE_MARK("Notes") }
	};
	for (size_t i = 0; i < B_COUNT_OF(kSections); i++) {
		std::vector<PersonRow> rows = card_rows(values, kSections[i].section,
			"Address");
		for (size_t j = 0; j < rows.size(); j++) {
			rows[j].label = kSections[i].section == kNotesSection ? ""
				: field_label(rows[j].label.c_str());
		}
		_AddRows(sheet, B_TRANSLATE_NOCOLLECT(kSections[i].title), rows);
	}
	BLayoutBuilder::Group<>(sheet)
		.AddGroup(B_HORIZONTAL, 0, 0)
			.Add(new BButton("edit", B_TRANSLATE("Edit"),
				new BMessage(kMsgEdit)))
			.AddGlue()
			.End()
		.AddGlue();
}


// #pragma mark - the form


void
PersonPane::_AddField(BGroupView* sheet, int index)
{
	const PersonField& field = kPersonFields[index];
	if (field.kind == kOldChat && fValues[index].empty())
		return;
	BTextField* const text = new BTextField(field.attribute);
	text->SetCompact(true);
	text->SetText(fValues[index].c_str());
	text->SetModificationMessage(new BMessage(kMsgFormChanged));
	if (strcmp(field.attribute, "META:group") == 0)
		text->SetPlaceholder(B_TRANSLATE("For example: Family, Work"));
	fFields[index] = text;
	BLayoutBuilder::Group<>(sheet)
		.AddGroup(B_HORIZONTAL, px(10), 0)
			.Add(label_view(field_label(field.label),
				B_PANEL_BACKGROUND_COLOR, B_PANEL_TEXT_COLOR))
			.Add(text)
			.End();
}


void
PersonPane::ShowForm(const PersonValues& values, BBitmap* picture)
{
	_Clear();
	fValues = values;
	BGroupView* const sheet = _AddSheet();
	sheet->GroupLayout()->SetSpacing(px(6));
	BLayoutBuilder::Group<>(sheet)
		.AddGroup(B_HORIZONTAL, 0, 0)
			.AddStrut(px(kLabelWidth + 10))
			.Add(new PersonPicture(shown_name(values).c_str(), picture))
			.AddGlue()
			.End();

	static const char* const kTitles[] = { NULL, B_TRANSLATE_MARK("Contact"),
		B_TRANSLATE_MARK("Personal"), B_TRANSLATE_MARK("Work"),
		B_TRANSLATE_MARK("Chat") };
	int before = kNameSection;
	const int notes = field_index("META:notes");
	for (int i = 0; i < kPersonFieldCount; i++) {
		if (i == notes)
			continue;
		const int section = kPersonFields[i].section;
		if (section != before) {
			BLayoutBuilder::Group<>(sheet)
				.AddStrut(px(8))
				.Add(title_view(B_TRANSLATE_NOCOLLECT(kTitles[section])));
			before = section;
		}
		_AddField(sheet, i);
	}
	fNotes = new NotesText(values[notes].c_str());
	BScrollView* const scroll = new BScrollView("notes scroll", fNotes, 0,
		false, true);
	scroll->SetExplicitMinSize(BSize(px(120), px(90)));
	scroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, px(90)));
	BLayoutBuilder::Group<>(sheet)
		.AddStrut(px(8))
		.Add(title_view(B_TRANSLATE("Notes")))
		.Add(scroll)
		.AddGlue();
	sheet->SetExplicitMaxSize(BSize(px(kFormWidth), B_SIZE_UNSET));

	BGroupView* const bar = new BGroupView(B_HORIZONTAL, px(10));
	BLayoutBuilder::Group<>(bar)
		.SetInsets(px(16), px(8), px(16), px(8))
		.AddGlue()
		.Add(new BAccentButton("done", B_TRANSLATE("Done"),
			new BMessage(kMsgEditDone)));
	GroupLayout()->AddView(bar, 0);
	fFields[field_index("META:name")]->MakeFocus(true);
}


PersonValues
PersonPane::FormValues() const
{
	PersonValues values(fValues);
	for (size_t i = 0; i < fFields.size(); i++) {
		if (fFields[i] != NULL)
			values[i] = fFields[i]->Text();
	}
	if (fNotes != NULL)
		values[field_index("META:notes")] = fNotes->Text();
	return values;
}


void
PersonPane::ShowFocus()
{
	BView* const focus = Window() != NULL ? Window()->CurrentFocus() : NULL;
	if (fSheet == NULL || focus == NULL || focus == fSheet)
		return;
	bool inside = false;
	for (BView* view = focus; view != NULL && !inside; view = view->Parent())
		inside = view == fSheet;
	BScrollBar* const bar = fSheet->ScrollBar(B_VERTICAL);
	if (!inside || bar == NULL)
		return;
	const BRect frame = fSheet->ConvertFromScreen(
		focus->ConvertToScreen(focus->Bounds()));
	const BRect shown = fSheet->Bounds();
	if (frame.top < shown.top)
		bar->SetValue(frame.top - px(12));
	else if (frame.bottom > shown.bottom)
		bar->SetValue(frame.bottom - shown.Height() + px(12));
}
