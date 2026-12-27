/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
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
 *
 * The About window of Device Manager (distro/apps/devicemanager,
 * AboutWindow.cpp, Nov 2026), in the look of About R5, moved here when
 * Writan became its second user (docs/design/WRITAN.md, round 1 decisions).
 */


#include "AboutPanel.h"

#include <AppFileInfo.h>
#include <Application.h>
#include <Bitmap.h>
#include <Catalog.h>
#include <File.h>
#include <GridLayout.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <List.h>
#include <Roster.h>
#include <String.h>
#include <StringView.h>

#include <Card.h>
#include <R5IconView.h>
#include <R5Icons.h>
#include <WindowEffects.h>

#include <new>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "libr5ui: About panel"


namespace BAppearanceKit {


static void
make_transparent(BView* view)
{
	view->SetViewColor(B_TRANSPARENT_COLOR);
	view->SetFlags(view->Flags() | B_TRANSPARENT_BACKGROUND);
}


static BString
app_version(const char* signature)
{
	entry_ref ref;
	version_info version;
	if (be_roster->FindApp(signature, &ref) == B_OK) {
		BFile file(&ref, B_READ_ONLY);
		BAppFileInfo appInfo(&file);
		if (appInfo.GetVersionInfo(&version, B_APP_VERSION_KIND) == B_OK) {
			BString text;
			text.SetToFormat("%" B_PRIu32 ".%" B_PRIu32, version.major,
				version.middle);
			return text;
		}
	}
	return BString("1.0");
}


// The header card: icon, the name at twice the body size (first word bold,
// the rest plain), a muted version line and the description.
class AboutHeader : public BCard {
public:
	AboutHeader(const char* appName, const char* signature)
		:
		BCard("about-header", B_CARD_DOCUMENT, B_VERTICAL),
		fSignature(signature),
		fIcon(NULL),
		fDescription(NULL)
	{
		fIcon = new BIconView("about-icon");
		_SetIcon();

		BString name(appName);
		BString first(name);
		BString rest;
		int32 space = name.FindFirst(' ');
		if (space > 0) {
			name.CopyInto(first, 0, space);
			name.CopyInto(rest, space + 1, name.Length() - space - 1);
		}
		fFirst = new BStringView("about-title", first);
		fSecond = new BStringView("about-title-2", rest);
		BString line;
		line.SetToFormat(
			B_TRANSLATE("Version %s \xE2\x80\xA2 Part of R5 Operating System"),
			app_version(signature).String());
		fLine = new BStringView("about-version", line);
		fDescription = new BStringView("about-description", "");
		make_transparent(fFirst);
		make_transparent(fSecond);
		make_transparent(fLine);
		make_transparent(fDescription);
		if (rest.IsEmpty())
			fSecond->Hide();
		fDescription->Hide();

		BGroupView* title = new BGroupView(B_HORIZONTAL, B_USE_SMALL_SPACING);
		make_transparent(title);
		BLayoutBuilder::Group<>(title)
			.Add(fFirst, 0.0f)
			.Add(fSecond, 0.0f)
			.AddGlue();

		BGroupView* text = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
		make_transparent(text);
		BLayoutBuilder::Group<>(text)
			.Add(title)
			.Add(fLine);

		BGroupView* top = new BGroupView(B_HORIZONTAL, B_USE_DEFAULT_SPACING);
		make_transparent(top);
		BLayoutBuilder::Group<>(top)
			.Add(fIcon, 0.0f)
			.Add(text);

		BLayoutBuilder::Group<>((BGroupLayout*)GetLayout())
			.Add(top)
			.Add(fDescription);
		_Apply();
	}

	void SetVersionNote(const char* note, const char* version)
	{
		BString number(version);
		if (number.IsEmpty())
			number = app_version(fSignature.String());
		BString line;
		line.SetToFormat(B_TRANSLATE("Version %s"), number.String());
		if (note != NULL && note[0] != '\0')
			line << " \xE2\x80\xA2 " << note;
		fLine->SetText(line);
	}

	void SetDescription(const char* description)
	{
		fDescription->SetText(description);
		if (description != NULL && description[0] != '\0') {
			if (fDescription->IsHidden(fDescription))
				fDescription->Show();
		} else if (!fDescription->IsHidden(fDescription))
			fDescription->Hide();
	}

	virtual void AttachedToWindow()
	{
		BCard::AttachedToWindow();
		_Apply();
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what == B_FONTS_UPDATED
			|| message->what == B_COLORS_UPDATED)
			_Apply();
		else if (message->what == B_SCREEN_CHANGED)
			_SetIcon();
		BCard::MessageReceived(message);
	}

private:
	//! Made for the scale of the desktop, again when that changes.
	void _SetIcon()
	{
		BBitmap* bitmap = r5_mime_icon_bitmap(fSignature.String(),
			be_plain_font->Size() * 4.0f);
		fIcon->SetIcon(bitmap);
		delete bitmap;
	}

	void _Apply()
	{
		float size = be_plain_font->Size();
		BFont bold(be_bold_font);
		bold.SetSize(size * 2.0f);
		fFirst->SetFont(&bold, B_FONT_FAMILY_AND_STYLE | B_FONT_SIZE);
		BFont plain(be_plain_font);
		plain.SetSize(size * 2.0f);
		fSecond->SetFont(&plain, B_FONT_FAMILY_AND_STYLE | B_FONT_SIZE);
		fLine->SetFont(be_plain_font, B_FONT_FAMILY_AND_STYLE);
		fDescription->SetFont(be_plain_font, B_FONT_FAMILY_AND_STYLE);
		rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
		fFirst->SetHighColor(text);
		fSecond->SetHighColor(text);
		fLine->SetHighColor(tint_color(text, B_DARKEN_2_TINT));
		fDescription->SetHighColor(text);
	}

	BString			fSignature;
	BIconView*		fIcon;
	BStringView*	fFirst;
	BStringView*	fSecond;
	BStringView*	fLine;
	BStringView*	fDescription;
};


// The information card: a label in the text colour over a muted value,
// two cells per row, as the system information card of About R5.
class AboutInfo : public BCard {
public:
	AboutInfo()
		:
		BCard("about-info", B_CARD_DOCUMENT, B_VERTICAL),
		fGrid(NULL)
	{
		BLayoutBuilder::Group<>((BGroupLayout*)GetLayout())
			.AddGrid(B_USE_BIG_SPACING, B_USE_DEFAULT_SPACING)
				.GetLayout(&fGrid)
			.End();
		_Apply();
	}

	int32 CountCells() const
	{
		return fLabels.CountItems();
	}

	void AddCell(const char* label, const char* value)
	{
		int32 index = fLabels.CountItems();
		BStringView* labelView = new BStringView("about-label", label);
		BStringView* valueView = new BStringView("about-value", value);
		make_transparent(labelView);
		make_transparent(valueView);
		BGroupView* cell = new BGroupView(B_VERTICAL, 0);
		make_transparent(cell);
		BLayoutBuilder::Group<>(cell)
			.Add(labelView)
			.Add(valueView)
			.AddGlue();
		fGrid->AddView(cell, index % 2, index / 2);
		fLabels.AddItem(labelView);
		fValues.AddItem(valueView);
		_Apply();
	}

	virtual void AttachedToWindow()
	{
		BCard::AttachedToWindow();
		_Apply();
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what == B_COLORS_UPDATED)
			_Apply();
		BCard::MessageReceived(message);
	}

private:
	void _Apply()
	{
		rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
		rgb_color muted = tint_color(text, B_DARKEN_2_TINT);
		for (int32 i = 0; i < fLabels.CountItems(); i++)
			((BStringView*)fLabels.ItemAt(i))->SetHighColor(text);
		for (int32 i = 0; i < fValues.CountItems(); i++)
			((BStringView*)fValues.ItemAt(i))->SetHighColor(muted);
	}

	BGridLayout*	fGrid;
	BList			fLabels;
	BList			fValues;
};


struct BAboutPanel::Data {
	AboutHeader*	header;
	AboutInfo*		info;
	bool			placed;
};


static BString
about_title(const char* appName)
{
	BString title;
	title.SetToFormat(B_TRANSLATE("About %s"), appName);
	return title;
}


BAboutPanel::BAboutPanel(const char* appName, const char* signature)
	:
	BWindow(BRect(0, 0, 399, 199), about_title(appName), B_TITLED_WINDOW,
		B_NOT_RESIZABLE | B_NOT_ZOOMABLE | B_AUTO_UPDATE_SIZE_LIMITS
			| B_CLOSE_ON_ESCAPE),
	fData(new(std::nothrow) Data)
{
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
	if (fData == NULL)
		return;
	fData->placed = false;
	fData->header = new AboutHeader(appName, signature);
	fData->info = new AboutInfo();
	// The info card shows once it has a cell (Show()).
	fData->info->Hide();
	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_BIG_SPACING)
		.SetInsets(B_USE_BIG_SPACING)
		.Add(fData->header)
		.Add(fData->info);
	set_window_glass(this, true);
}


BAboutPanel::~BAboutPanel()
{
	delete fData;
}


void
BAboutPanel::SetDescription(const char* description)
{
	if (fData != NULL)
		fData->header->SetDescription(description);
}


void
BAboutPanel::AddInfo(const char* label, const char* value)
{
	if (fData != NULL && label != NULL && value != NULL)
		fData->info->AddCell(label, value);
}


void
BAboutPanel::SetVersionNote(const char* note, const char* version)
{
	if (fData != NULL)
		fData->header->SetVersionNote(note, version);
}


void
BAboutPanel::Show()
{
	// The first time: show the info card when it has cells, and centre the
	// window at the size the cards gave it.
	if (fData != NULL && !fData->placed) {
		fData->placed = true;
		if (fData->info->CountCells() > 0)
			fData->info->Show();
		CenterOnScreen();
	}
	BWindow::Show();
}


void BAboutPanel::_ReservedAboutPanel1() {}
void BAboutPanel::_ReservedAboutPanel2() {}
void BAboutPanel::_ReservedAboutPanel3() {}
void BAboutPanel::_ReservedAboutPanel4() {}


}	// namespace BAppearanceKit
