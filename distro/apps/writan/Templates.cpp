/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "Templates.h"

#include <Bitmap.h>
#include <Button.h>
#include <Catalog.h>
#include <DateFormat.h>
#include <Directory.h>
#include <FindDirectory.h>
#include <LayoutBuilder.h>
#include <NodeInfo.h>
#include <Path.h>
#include <View.h>

#include <CardStrip.h>
#include <CardStripItem.h>

#include <document/ChartBlock.h>
#include <document/ContentsBlock.h>
#include <document/Document.h>
#include <document/DocumentEdit.h>
#include <document/Flow.h>
#include <document/Paragraph.h>
#include <document/Style.h>

#include <algorithm>
#include <new>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "FileFilters.h"
#include "WritanDefs.h"
#include "WritanWindow.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Templates"


using namespace BDocumentKit;


namespace Writan {


static const uint32 kMsgPick = 'tpck';
static const uint32 kMsgCreate = 'tcre';


// Fills a new document from the top, one paragraph or block at a time,
// through the same edits as typing.
class TemplateBuilder {
public:
	TemplateBuilder(BDocument* document)
		:
		fDocument(document),
		fFresh(true)
	{
	}

	void Paragraph(const char* text, const char* style = "Body text",
		int32 align = -1, uint16 face = 0)
	{
		BFlow* body = fDocument->FlowAt(0, B_BODY_FLOW);
		if (body == NULL)
			return;
		document_extent end = _End(body);
		BParagraph* last = fDocument->ParagraphAt(end.start);
		if (last == NULL)
			return;
		character_attributes look = last->AttributesAt(0);
		BString insert;
		if (!fFresh || last->Length() > 0)
			insert << '\n';
		insert << text;
		fFresh = false;
		_Do(BDocumentEdit::InsertText(fDocument, end, insert, look,
			B_EDIT_INSERT));

		document_extent paragraph = _End(body);
		paragraph.start.offset = 0;
		const BStyle* found = fDocument->FindStyle(style,
			B_PARAGRAPH_STYLE_KIND);
		if (found != NULL) {
			_Do(BDocumentEdit::SetParagraphStyle(fDocument, paragraph,
				found->ID()));
		}
		if (align >= 0) {
			paragraph_attributes attributes;
			attributes.alignment = align;
			_Do(BDocumentEdit::SetParagraphAttributes(fDocument, paragraph,
				attributes, B_PARAGRAPH_ALIGNMENT));
		}
		if (face != 0 && paragraph.end.offset > 0) {
			character_attributes bold = look;
			bold.face = face;
			_Do(BDocumentEdit::SetCharacterAttributes(fDocument, paragraph,
				bold, B_CHARACTER_BOLD | B_CHARACTER_ITALIC));
		}
	}

	void Block(const BBlock& block)
	{
		BFlow* body = fDocument->FlowAt(0, B_BODY_FLOW);
		if (body == NULL)
			return;
		_Do(BDocumentEdit::InsertBlock(fDocument, _End(body), &block));
		fFresh = true;
	}

private:
	document_extent _End(BFlow* body)
	{
		document_extent end;
		memset(&end, 0, sizeof(end));
		end.start.section = 0;
		end.start.flow = B_BODY_FLOW;
		end.start.block = body->CountBlocks() - 1;
		BParagraph* last = fDocument->ParagraphAt(end.start);
		end.start.offset = last != NULL ? last->Length() : 0;
		end.end = end.start;
		return end;
	}

	void _Do(BDocumentEdit* edit)
	{
		if (edit != NULL)
			edit->Do(fDocument);
		delete edit;
	}

	BDocument*	fDocument;
	bool		fFresh;
};


static void
make_letter(TemplateBuilder& b)
{
	BString date;
	BDateFormat().Format(date, time(NULL), B_LONG_DATE_FORMAT);
	b.Paragraph(B_TRANSLATE("[Your name]"), "Body text",
		B_PARAGRAPH_ALIGN_RIGHT, B_BOLD_FACE);
	b.Paragraph(B_TRANSLATE("[Street address]"), "Body text",
		B_PARAGRAPH_ALIGN_RIGHT);
	b.Paragraph(B_TRANSLATE("[Postcode and town]"), "Body text",
		B_PARAGRAPH_ALIGN_RIGHT);
	b.Paragraph("");
	b.Paragraph(B_TRANSLATE("[Recipient name]"));
	b.Paragraph(B_TRANSLATE("[Street address]"));
	b.Paragraph(B_TRANSLATE("[Postcode and town]"));
	b.Paragraph("");
	b.Paragraph(date.String(), "Body text", B_PARAGRAPH_ALIGN_RIGHT);
	b.Paragraph("");
	b.Paragraph(B_TRANSLATE("[Subject]"), "Body text", -1,
		B_BOLD_FACE);
	b.Paragraph("");
	b.Paragraph(B_TRANSLATE("Dear [Recipient],"));
	b.Paragraph("");
	b.Paragraph(B_TRANSLATE("[Type your letter here]"));
	b.Paragraph("");
	b.Paragraph(B_TRANSLATE("Kind regards,"));
	b.Paragraph("");
	b.Paragraph("");
	b.Paragraph(B_TRANSLATE("[Your name]"));
}


static void
make_cv(TemplateBuilder& b)
{
	b.Paragraph(B_TRANSLATE("[Your name]"), "Title");
	b.Paragraph(B_TRANSLATE("[Email] · [Phone] · [Town]"));
	b.Paragraph(B_TRANSLATE("Profile"), "Heading 1");
	b.Paragraph(B_TRANSLATE("[Type a few lines about who you are and the work "
		"you're looking for]"));
	b.Paragraph(B_TRANSLATE("Experience"), "Heading 1");
	b.Paragraph(B_TRANSLATE("[Job title], [Employer]"), "Heading 2");
	b.Paragraph(B_TRANSLATE("[Dates]. [Type what you did and what you achieved]"));
	b.Paragraph(B_TRANSLATE("[Job title], [Employer]"), "Heading 2");
	b.Paragraph(B_TRANSLATE("[Dates]. [Type what you did and what you achieved]"));
	b.Paragraph(B_TRANSLATE("Education"), "Heading 1");
	b.Paragraph(B_TRANSLATE("[Course], [School]"), "Heading 2");
	b.Paragraph(B_TRANSLATE("[Dates]"));
	b.Paragraph(B_TRANSLATE("Skills"), "Heading 1");
	b.Paragraph(B_TRANSLATE("[Type your skills and languages]"));
}


static void
make_report(TemplateBuilder& b)
{
	BString date;
	BDateFormat().Format(date, time(NULL), B_LONG_DATE_FORMAT);
	BString byline(B_TRANSLATE_COMMENT("%name% · %date%",
		"The line under a report's title"));
	byline.ReplaceFirst("%name%", B_TRANSLATE("[Your name]"));
	byline.ReplaceFirst("%date%", date);
	b.Paragraph(B_TRANSLATE("[Report title]"), "Title");
	b.Paragraph(byline.String());
	BContentsBlock contents;
	contents.SetTitle(B_TRANSLATE("Contents"));
	b.Block(contents);
	b.Paragraph(B_TRANSLATE("Summary"), "Heading 1");
	b.Paragraph(B_TRANSLATE("[Type your summary here]"));
	b.Paragraph(B_TRANSLATE("Introduction"), "Heading 1");
	b.Paragraph(B_TRANSLATE("[Type your introduction here]"));
	b.Paragraph(B_TRANSLATE("Results"), "Heading 1");
	b.Paragraph(B_TRANSLATE("[Type your findings here. To use your own numbers, "
		"click the chart, then Edit data in the side panel.]"));
	BChartBlock chart;
	if (chart.InitCheck() == B_OK) {
		chart.SetTitle(B_TRANSLATE("Results"));
		b.Block(chart);
	}
	b.Paragraph(B_TRANSLATE("Conclusion"), "Heading 1");
	b.Paragraph(B_TRANSLATE("[Type your conclusion here]"));
}


BDocument*
make_template(int32 kind)
{
	BDocument* document = new_document();
	if (document == NULL || kind <= kTemplateBlank || kind >= kTemplateCount)
		return document;
	TemplateBuilder builder(document);
	switch (kind) {
		case kTemplateLetter:
			make_letter(builder);
			break;
		case kTemplateCV:
			make_cv(builder);
			break;
		case kTemplateReport:
			make_report(builder);
			break;
	}
	return document;
}


status_t
templates_directory(entry_ref* ref, bool create)
{
	BPath path;
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path,
		create);
	if (status == B_OK)
		status = path.Append(WRITAN_SETTINGS_DIR "/Templates");
	if (status == B_OK && create)
		status = create_directory(path.Path(), 0755);
	if (status == B_OK)
		status = get_ref_for_path(path.Path(), ref);
	if (status == B_OK && !BEntry(ref).IsDirectory())
		status = B_ENTRY_NOT_FOUND;
	return status;
}


// #pragma mark - pictures


// A page in miniature: grey bars for text, darker ones for headings.
static BBitmap*
template_picture(int32 kind, BSize size)
{
	BRect bounds(0, 0, std::max(16.0f, size.Width()) - 1,
		std::max(16.0f, size.Height()) - 1);
	BBitmap* bitmap = new(std::nothrow) BBitmap(bounds, B_RGBA32, true);
	if (bitmap == NULL || bitmap->InitCheck() != B_OK) {
		delete bitmap;
		return NULL;
	}
	BView* view = new BView(bounds, "picture", B_FOLLOW_NONE, 0);
	bitmap->AddChild(view);
	bitmap->Lock();
	view->SetHighColor(0, 0, 0, 0);
	view->SetDrawingMode(B_OP_COPY);
	view->FillRect(bounds);

	float pageHeight = bounds.Height() - 4;
	float pageWidth = roundf(pageHeight / 1.414f);
	BRect page(roundf((bounds.Width() - pageWidth) / 2), 2, 0, 0);
	page.right = page.left + pageWidth;
	page.bottom = page.top + pageHeight;
	view->SetHighColor(255, 255, 255);
	view->FillRect(page);
	view->SetHighColor(tint_color(ui_color(B_PANEL_BACKGROUND_COLOR),
		B_DARKEN_2_TINT));
	view->StrokeRect(page);

	float unit = pageWidth / 20;
	float left = page.left + unit * 2;
	float right = page.right - unit * 2;
	float y = page.top + unit * 2;
	rgb_color text = { 205, 209, 215, 255 };
	rgb_color dark = { 90, 96, 106, 255 };
	rgb_color accent = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
	auto bar = [&](float from, float to, float height, rgb_color color) {
		view->SetHighColor(color);
		view->FillRect(BRect(from, y, to, y + height - 1));
		y += height + unit * 0.8f;
	};
	auto lines = [&](int32 count) {
		for (int32 i = 0; i < count && y < page.bottom - unit * 2; i++)
			bar(left, i == count - 1 ? left + (right - left) * 0.6f : right,
				unit * 0.6f, text);
	};

	switch (kind) {
		case kTemplateLetter:
			bar(right - unit * 6, right, unit * 0.7f, dark);
			bar(right - unit * 6, right, unit * 0.6f, text);
			bar(right - unit * 6, right, unit * 0.6f, text);
			y += unit;
			bar(left, left + unit * 6, unit * 0.6f, text);
			bar(left, left + unit * 6, unit * 0.6f, text);
			y += unit;
			bar(left, left + unit * 8, unit * 0.7f, dark);
			y += unit * 0.5f;
			lines(8);
			break;
		case kTemplateCV:
			bar(left, left + unit * 10, unit * 1.4f, dark);
			bar(left, left + unit * 12, unit * 0.6f, text);
			for (int32 i = 0; i < 3 && y < page.bottom - unit * 4; i++) {
				y += unit * 0.5f;
				bar(left, left + unit * 6, unit * 0.8f, accent);
				lines(3);
			}
			break;
		case kTemplateReport:
		{
			bar(left, left + unit * 12, unit * 1.4f, dark);
			bar(left, left + unit * 8, unit * 0.6f, text);
			y += unit * 0.5f;
			bar(left, left + unit * 9, unit * 0.8f, accent);
			lines(3);
			// A small bar chart.
			float base = y + unit * 4;
			float x = left + unit;
			const float heights[] = { 2.5f, 3.5f, 1.8f, 3 };
			for (int32 i = 0; i < 4; i++) {
				view->SetHighColor(i % 2 == 0 ? accent
					: rgb_color{ 0xf0, 0x8c, 0x1a, 255 });
				view->FillRect(BRect(x, base - unit * heights[i], x + unit * 1.4f,
					base));
				x += unit * 2.6f;
			}
			y = base + unit;
			lines(3);
			break;
		}
		default:
			if (kind != kTemplateBlank) {
				bar(left, left + unit * 9, unit * 1.0f, dark);
				lines(10);
			}
			break;
	}
	view->Sync();
	bitmap->Unlock();
	bitmap->RemoveChild(view);
	delete view;
	return bitmap;
}


// #pragma mark - TemplateWindow


TemplateWindow::TemplateWindow(BMessenger target)
	:
	BWindow(BRect(0, 0, 10, 10), B_TRANSLATE("New from template"),
		B_TITLED_WINDOW_LOOK, B_NORMAL_WINDOW_FEEL,
		B_NOT_ZOOMABLE | B_NOT_MINIMIZABLE | B_AUTO_UPDATE_SIZE_LIMITS
			| B_CLOSE_ON_ESCAPE),
	fTarget(target)
{
	fStrip = new BAppearanceKit::BCardStrip("templates",
		new BMessage(kMsgPick));
	BSize size = fStrip->PictureSize();
	struct { const char* title; const char* subtitle; } kCards[] = {
		{ B_TRANSLATE("Blank"), B_TRANSLATE("An empty page") },
		{ B_TRANSLATE("Letter"), B_TRANSLATE("Addresses, date, greeting") },
		{ B_TRANSLATE("CV"), B_TRANSLATE("Profile, experience, skills") },
		{ B_TRANSLATE("Report"), B_TRANSLATE("Contents, headings, a chart") }
	};
	for (int32 i = 0; i < kTemplateCount; i++) {
		BBitmap* picture = template_picture(i, size);
		fStrip->AddItem(new BAppearanceKit::BCardStripItem(kCards[i].title,
			kCards[i].subtitle, picture));
		delete picture;
	}

	// The person's own templates, after the ones Writan brings.
	entry_ref folder;
	if (templates_directory(&folder, false) == B_OK) {
		BDirectory directory(&folder);
		entry_ref ref;
		std::vector<entry_ref> refs;
		while (directory.GetNextRef(&ref) == B_OK) {
			// Only documents Writan can open: no folders, no other files.
			BEntry entry(&ref, true);
			BNode node(&entry);
			char type[B_MIME_TYPE_LENGTH] = "";
			BNodeInfo(&node).GetType(type);
			if (entry.IsFile()
				&& document_ref_filter()->Filter(&ref, &node, NULL, type))
				refs.push_back(ref);
		}
		std::sort(refs.begin(), refs.end(),
			[](const entry_ref& a, const entry_ref& b) {
				return strcasecmp(a.name, b.name) < 0;
			});
		BBitmap* picture = template_picture(-1, size);
		for (size_t i = 0; i < refs.size(); i++) {
			BString name(refs[i].name);
			int32 dot = name.FindLast('.');
			if (dot > 0)
				name.Truncate(dot);
			fStrip->AddItem(new BAppearanceKit::BCardStripItem(name,
				B_TRANSLATE("Your template"), picture));
			fRefs.push_back(refs[i]);
		}
		delete picture;
	}
	fStrip->Select(0);
	float scale = be_plain_font->Size() / 12;
	// The four built-in cards side by side.
	fStrip->SetExplicitMinSize(BSize(roundf(730 * scale), B_SIZE_UNSET));

	BButton* cancel = new BButton("cancel", B_TRANSLATE("Cancel"),
		new BMessage(B_QUIT_REQUESTED));
	fCreate = new BButton("create", B_TRANSLATE("Create"),
		new BMessage(kMsgCreate));
	SetDefaultButton(fCreate);
	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(fStrip)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(cancel)
			.Add(fCreate)
		.End();
	CenterOnScreen();
	fStrip->MakeFocus(true);
}


void
TemplateWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgPick:
			fCreate->SetEnabled(fStrip->CurrentSelection() >= 0);
			break;
		case kMsgCreate:
			_Choose();
			break;
		default:
			BWindow::MessageReceived(message);
			break;
	}
}


void
TemplateWindow::_Choose()
{
	int32 index = fStrip->CurrentSelection();
	if (index < 0)
		return;
	BMessage chosen(MSG_TEMPLATE_CHOSEN);
	if (index < kTemplateCount)
		chosen.AddInt32("template", index);
	else if (index - kTemplateCount < (int32)fRefs.size())
		chosen.AddRef("refs", &fRefs[index - kTemplateCount]);
	else
		return;
	fTarget.SendMessage(&chosen);
	Quit();
}


}	// namespace Writan
