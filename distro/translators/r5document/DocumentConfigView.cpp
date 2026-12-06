/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "DocumentConfigView.h"

#include <Catalog.h>
#include <LayoutBuilder.h>
#include <String.h>
#include <StringView.h>
#include <TranslationDefs.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "DocumentConfigView"


DocumentConfigView::DocumentConfigView(const char* title, int32 version,
	const char* credits)
	:
	BView(title, B_WILL_DRAW)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);

	BStringView* titleView = new BStringView("title", title);
	titleView->SetFont(be_bold_font);

	BString versionText(B_TRANSLATE("Version %version%"));
	BString number;
	number.SetToFormat("%d.%d.%d",
		static_cast<int>(B_TRANSLATION_MAJOR_VERSION(version)),
		static_cast<int>(B_TRANSLATION_MINOR_VERSION(version)),
		static_cast<int>(B_TRANSLATION_REVISION_VERSION(version)));
	versionText.ReplaceFirst("%version%", number);
	BStringView* versionView = new BStringView("version", versionText);
	BStringView* copyrightView = new BStringView("copyright",
		B_UTF8_COPYRIGHT " 2026 R5 Operating System Contributors");
	BStringView* creditsView = new BStringView("credits", credits);

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(titleView)
		.Add(versionView)
		.Add(copyrightView)
		.AddStrut(B_USE_HALF_ITEM_SPACING)
		.Add(creditsView)
		.AddGlue();
}


DocumentConfigView::~DocumentConfigView()
{
}
