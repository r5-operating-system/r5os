/*
 * Copyright 2002-2010, Haiku, Inc.
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Data translations page (issue #5651): lists the installed translators from
 * BTranslatorRoster::Default(), shows the chosen translator's own options view
 * from MakeConfigurationView(), lets the user install a translator via file
 * panel or drag-and-drop into B_USER_NONPACKAGED_ADDONS_DIRECTORY/Translators,
 * and lets the user move a user-installed translator to the Trash.
 *
 * The translator install flow and its error/overwrite alert strings
 * (_ShowInstallError, _ShowNoTranslatorError, _InstallRefs) are adapted from
 * Haiku's src/preferences/datatranslations/DataTranslations.cpp.
 */


#include "SettingsFont.h"
#include "SettingsMessages.h"
#include "SettingsModule.h"

#include <Alert.h>
#include <Alignment.h>
#include <Bitmap.h>
#include <Box.h>
#include <Button.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <Directory.h>
#include <Entry.h>
#include <FilePanel.h>
#include <FindDirectory.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <ListItem.h>
#include <ListView.h>
#include <MessageFilter.h>
#include <Messenger.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <OverlayScrollView.h>
// SPDX-SnippetEnd
#include <Path.h>
#include <ScrollView.h>
#include <String.h>
#include <StringView.h>
#include <TranslationDefs.h>
#include <TranslatorRoster.h>
#include <Window.h>

#include <R5Icons.h>
#include <R5Storage.h>
#include <R5UI.h>

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Data translations"


static const uint32 kMsgSelectTranslator = 'dtSl';
static const uint32 kMsgAddTranslator = 'dtAd';
static const uint32 kMsgRemoveTranslator = 'dtRm';
static const uint32 kMsgInstallRefs = 'dtIn';
static const uint32 kTrackerMoveToTrash = 'Ttrs';


static status_t
user_translators_dir(BPath& outPath, bool create)
{
	BPath path;
	status_t status = find_directory(B_USER_NONPACKAGED_ADDONS_DIRECTORY,
		&path, create);
	if (status != B_OK)
		return status;

	status = path.Append("Translators");
	if (status != B_OK)
		return status;

	if (create) {
		BDirectory parent;
		status = find_directory(B_USER_NONPACKAGED_ADDONS_DIRECTORY, &path,
			true);
		if (status != B_OK)
			return status;
		status = parent.SetTo(path.Path());
		if (status != B_OK)
			return status;
		if (!parent.Contains("Translators")) {
			BDirectory created;
			status = parent.CreateDirectory("Translators", &created);
			if (status != B_OK && status != B_FILE_EXISTS)
				return status;
		}
		status = path.Append("Translators");
		if (status != B_OK)
			return status;
	}

	outPath = path;
	return B_OK;
}


static bool
is_user_translator(const BPath& translatorPath)
{
	if (translatorPath.InitCheck() != B_OK)
		return false;

	BPath userDir;
	if (user_translators_dir(userDir, false) != B_OK)
		return false;

	BPath parent;
	if (translatorPath.GetParent(&parent) != B_OK)
		return false;

	return strcmp(parent.Path(), userDir.Path()) == 0;
}


static status_t
move_entry_to_trash(const BPath& path)
{
	BEntry entry(path.Path());
	status_t status = entry.InitCheck();
	if (status != B_OK)
		return status;

	entry_ref ref;
	status = entry.GetRef(&ref);
	if (status != B_OK)
		return status;

	// Ask Tracker first so Restore from Trash remembers the original path.
	BMessenger tracker("application/x-vnd.Be-TRAK");
	if (tracker.IsValid()) {
		BMessage message(kTrackerMoveToTrash);
		message.AddRef("refs", &ref);
		return tracker.SendMessage(&message);
	}

	// Fallback if Tracker is not running: move into the user's Trash folder.
	BPath trashPath;
	status = find_directory(B_TRASH_DIRECTORY, &trashPath, true);
	if (status != B_OK)
		return status;

	BDirectory trashDir(trashPath.Path());
	status = trashDir.InitCheck();
	if (status != B_OK)
		return status;

	BString targetName(ref.name);
	if (trashDir.Contains(targetName.String())) {
		for (int32 suffix = 2; suffix < 1000; suffix++) {
			targetName.SetToFormat("%s %" B_PRId32, ref.name, suffix);
			if (!trashDir.Contains(targetName.String()))
				break;
		}
	}

	return entry.MoveTo(&trashDir, targetName.String(), false);
}


class TranslatorItem : public BListItem {
public:
								TranslatorItem(translator_id id,
									const char* name, const BPath& path);
	virtual						~TranslatorItem();

	virtual	void				DrawItem(BView* owner, BRect frame,
									bool complete = false);
	virtual	void				Update(BView* owner, const BFont* font);

			translator_id		ID() const { return fID; }
			const char*			Name() const { return fName.String(); }
			const BPath&		Path() const { return fPath; }

private:
			void				_LoadIcon(float side);

			translator_id		fID;
			BString				fName;
			BPath				fPath;
			BBitmap*			fIcon;
			float				fIconSide;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			float				fIconScale;
// SPDX-SnippetEnd
			float				fBaselineOffset;
};


TranslatorItem::TranslatorItem(translator_id id, const char* name,
	const BPath& path)
	:
	BListItem(),
	fID(id),
	fName(name != NULL ? name : ""),
	fPath(path),
	fIcon(NULL),
	fIconSide(0.0f),
	fBaselineOffset(0.0f)
{
}


TranslatorItem::~TranslatorItem()
{
	delete fIcon;
}


void
TranslatorItem::_LoadIcon(float side)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fIcon != NULL && fabsf(fIconSide - side) < 0.5f
		&& fIconScale == r5_sharp_scale())
		return;
// SPDX-SnippetEnd

	delete fIcon;
	fIcon = NULL;
	fIconSide = side;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fIconScale = r5_sharp_scale();
// SPDX-SnippetEnd

	if (fPath.InitCheck() == B_OK)
		fIcon = r5_file_icon_bitmap(fPath.Path(), side);
	if (fIcon == NULL) {
		fIcon = r5_mime_icon_bitmap(
			"application/x-vnd.Haiku-DataTranslations", side);
	}
}


void
TranslatorItem::Update(BView* owner, const BFont* font)
{
	BListItem::Update(owner, font);

	float u = font->Size() / 13.0f;
	float iconSide = roundf(u * 16.0f);
	if (iconSide < 12.0f)
		iconSide = 12.0f;
	_LoadIcon(iconSide);

	font_height metrics;
	font->GetHeight(&metrics);
	float textHeight = ceilf(metrics.ascent + metrics.descent
		+ metrics.leading);
	float height = textHeight + ceilf(u * 8.0f);
	if (height < iconSide + ceilf(u * 6.0f))
		height = iconSide + ceilf(u * 6.0f);

	SetHeight(height);
	fBaselineOffset = floorf((height - textHeight) / 2.0f + metrics.ascent);
}


void
TranslatorItem::DrawItem(BView* owner, BRect frame, bool complete)
{
	rgb_color bgColor;
	rgb_color textColor;
	if (IsSelected()) {
		bgColor = ui_color(B_LIST_SELECTED_BACKGROUND_COLOR);
		textColor = ui_color(B_LIST_SELECTED_ITEM_TEXT_COLOR);
	} else {
		bgColor = ui_color(B_LIST_BACKGROUND_COLOR);
		textColor = ui_color(B_LIST_ITEM_TEXT_COLOR);
	}

	if (IsSelected() || complete) {
		owner->SetHighColor(bgColor);
		owner->FillRect(frame);
	}

	BFont font;
	owner->GetFont(&font);
	float u = font.Size() / 13.0f;
	float pad = roundf(u * 8.0f);
	float gap = roundf(u * 8.0f);
	float iconSide = fIconSide > 0.0f ? fIconSide : roundf(u * 16.0f);

	if (fIcon != NULL) {
		BRect iconRect(frame.left + pad, frame.top,
			frame.left + pad + iconSide - 1.0f, frame.bottom);
		r5_draw_bitmap_1to1(owner, fIcon, iconRect);
	}

	float textLeft = frame.left + pad + iconSide + gap;
	float availableWidth = frame.right - pad - textLeft;
	BString label(fName);
	if (availableWidth > 0.0f)
		font.TruncateString(&label, B_TRUNCATE_END, availableWidth);

	owner->SetHighColor(textColor);
	owner->SetLowColor(bgColor);
	owner->DrawString(label.String(),
		BPoint(textLeft, frame.top + fBaselineOffset));
}


static int
compare_translator_items(const void* a, const void* b)
{
	const TranslatorItem* itemA = *static_cast<const TranslatorItem* const*>(a);
	const TranslatorItem* itemB = *static_cast<const TranslatorItem* const*>(b);
	return strcasecmp(itemA->Name(), itemB->Name());
}


class TranslatorListView : public BListView {
public:
								TranslatorListView(const char* name,
									BHandler* dropTarget);

	virtual	void				MessageReceived(BMessage* message);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				Draw(BRect updateRect);

			TranslatorItem*		TranslatorAt(int32 index) const;
			void				SortByName();

private:
			BHandler*			fDropTarget;
			bool				fDragHover;
};


TranslatorListView::TranslatorListView(const char* name, BHandler* dropTarget)
	:
	BListView(name, B_SINGLE_SELECTION_LIST),
	fDropTarget(dropTarget),
	fDragHover(false)
{
}


void
TranslatorListView::MessageReceived(BMessage* message)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (message->what == B_SCREEN_CHANGED) {
		// the items make their icons for the scale of the desktop
		BFont font;
		GetFont(&font);
		for (int32 i = 0; i < CountItems(); i++)
			ItemAt(i)->Update(this, &font);
		Invalidate();
	}
// SPDX-SnippetEnd
	if (message->what == B_SIMPLE_DATA) {
		fDragHover = false;
		Invalidate();
		uint32 type = 0;
		int32 count = 0;
		if (message->GetInfo("refs", &type, &count) == B_OK && count > 0
			&& type == B_REF_TYPE && fDropTarget != NULL) {
			BMessage forward(*message);
			forward.what = kMsgInstallRefs;
			BMessenger(fDropTarget).SendMessage(&forward);
			return;
		}
	}
	BListView::MessageReceived(message);
}


void
TranslatorListView::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	if (dragMessage != NULL && transit == B_ENTERED_VIEW) {
		fDragHover = true;
		Invalidate();
	} else if (fDragHover && (dragMessage == NULL || transit == B_EXITED_VIEW)) {
		fDragHover = false;
		Invalidate();
	}
	BListView::MouseMoved(where, transit, dragMessage);
}


void
TranslatorListView::Draw(BRect updateRect)
{
	BListView::Draw(updateRect);
	if (fDragHover) {
		PushState();
		SetHighColor(ui_color(B_CONTROL_HIGHLIGHT_COLOR));
		SetPenSize(2.0f);
		StrokeRect(Bounds().InsetByCopy(1.0f, 1.0f));
		PopState();
	}
}


TranslatorItem*
TranslatorListView::TranslatorAt(int32 index) const
{
	return dynamic_cast<TranslatorItem*>(ItemAt(index));
}


void
TranslatorListView::SortByName()
{
	BListView::SortItems(&compare_translator_items);
}


class DataTranslationsModule;


// Redirects file drops (B_SIMPLE_DATA with "refs") over any view inside the
// Data translations page—including the options box and the translator's own
// configuration view—to the page handler.
class PageDropFilter : public BMessageFilter {
public:
								PageDropFilter(BView* page)
									:
									BMessageFilter(B_SIMPLE_DATA),
									fPage(page)
								{
								}

	virtual	filter_result		Filter(BMessage* message, BHandler** target)
								{
									if (fPage == NULL || fPage->IsHidden()
										|| target == NULL)
										return B_DISPATCH_MESSAGE;

									BView* view = dynamic_cast<BView*>(*target);
									if (view == NULL)
										return B_DISPATCH_MESSAGE;

									bool inside = false;
									for (BView* cur = view; cur != NULL;
											cur = cur->Parent()) {
										if (cur == fPage) {
											inside = true;
											break;
										}
									}
									if (!inside)
										return B_DISPATCH_MESSAGE;

									uint32 type = 0;
									int32 count = 0;
									if (message->GetInfo("refs", &type, &count)
											== B_OK
										&& count > 0 && type == B_REF_TYPE) {
										*target = fPage;
									}
									return B_DISPATCH_MESSAGE;
								}

private:
			BView*				fPage;
};


class DataTranslationsView : public BGroupView {
public:
								DataTranslationsView(
									DataTranslationsModule* module);
	virtual						~DataTranslationsView();

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				MessageReceived(BMessage* message);

			void				SelectByName(const char* name);
			const char*			SelectedName() const;

private:
			void				_PopulateList();
			void				_ClearConfigView();
			void				_ShowSelected();
			void				_ShowPlaceholder(const char* text);
			void				_InstallRefs(const BMessage* message);
			void				_RemoveSelected();
			void				_UpdateHintColor();
			void				_SelectByPath(const char* path);
			int32				_IndexForID(translator_id id) const;
			int32				_IndexForName(const char* name) const;
			int32				_IndexForPath(const char* path) const;
			void				_ShowInstallError(const char* name,
									status_t status);
			void				_ShowNoTranslatorError(const char* name);

			DataTranslationsModule*	fModule;
			TranslatorListView*		fListView;
			BScrollView*			fListScroll;
			BBox*					fOptionsBox;
			BStringView*			fBoxTitle;
			BView*					fConfigView;
			BStringView*			fMetaLine;
			BButton*				fAddButton;
			BButton*				fRemoveButton;
			BStringView*			fDropHint;
			BFilePanel*				fFilePanel;
			BTranslatorReleaseDelegate*	fRelease;
			PageDropFilter*			fDropFilter;
			BString					fPendingSelectPath;
			bool					fUpdating;
			bool					fWatching;
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
class DataTranslationsModule : public SettingsModule,
	public SettingsRemadePage {
public:
								DataTranslationsModule();

	virtual	const char*			Identifier() const
									{ return "datatranslations"; }
	virtual	const char*			Name() const
									{ return B_TRANSLATE("Data translations"); }
	virtual	const char*			Category() const { return "system"; }
	virtual	const char*			Description() const;
	virtual	const char*			Keywords() const;
	virtual	BView*				CreateView(SettingsContext* context,
									BRect frame);
	virtual	status_t			LoadSettings(SettingsContext* context);
	virtual	status_t			SaveSettings(SettingsContext* context);
	virtual	status_t			RevertSettings(SettingsContext* context);
	virtual	bool				IsModified() const;
	virtual	bool				CanApplyDefaults() const { return false; }

			const BString&		SelectedName() const { return fSelectedName; }
			void				ClearView(DataTranslationsView* view);
			void				SelectionChanged(const char* name,
									bool userAction);

private:
			DataTranslationsView*	fView;
			SettingsContext*		fContext;
			BString					fSelectedName;
			BString					fOpenedName;
};
// SPDX-SnippetEnd


DataTranslationsView::DataTranslationsView(DataTranslationsModule* module)
	:
	BGroupView(B_HORIZONTAL, B_USE_DEFAULT_SPACING),
	fModule(module),
	fListView(NULL),
	fListScroll(NULL),
	fOptionsBox(NULL),
	fBoxTitle(NULL),
	fConfigView(NULL),
	fMetaLine(NULL),
	fAddButton(NULL),
	fRemoveButton(NULL),
	fDropHint(NULL),
	fFilePanel(NULL),
	fRelease(NULL),
	fDropFilter(NULL),
	fUpdating(false),
	fWatching(false)
{
	float u = be_plain_font->Size() / 13.0f;
	float listWidth = roundf(u * 220.0f);

	fListView = new TranslatorListView("translators", this);
	fListView->SetSelectionMessage(new BMessage(kMsgSelectTranslator));

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fListScroll = new BAppearanceKit::BOverlayScrollView("translators scroll",
		fListView);
// SPDX-SnippetEnd
	fListScroll->SetExplicitMinSize(BSize(listWidth, 160));
	fListScroll->SetExplicitMaxSize(BSize(listWidth, B_SIZE_UNLIMITED));
	// The list sits at the left edge; the box beside it takes the rest.
	fListScroll->SetExplicitAlignment(
		BAlignment(B_ALIGN_LEFT, B_ALIGN_USE_FULL_HEIGHT));

	fOptionsBox = new BBox("options box");
	fBoxTitle = r5_settings_box_title("");
	fOptionsBox->SetLabel(fBoxTitle);
	fOptionsBox->SetExplicitAlignment(
		BAlignment(B_ALIGN_USE_FULL_WIDTH, B_ALIGN_USE_FULL_HEIGHT));
	// A translator's own view is not a layout view, so the box would take
	// its size as the largest; let the box grow to fill the page.
	fOptionsBox->SetExplicitMaxSize(
		BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));

	fMetaLine = new BStringView("meta line", "");
	fMetaLine->SetTruncation(B_TRUNCATE_MIDDLE);
	fMetaLine->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
	fMetaLine->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	fAddButton = new BButton("add translator",
		B_TRANSLATE("Add translator…"), new BMessage(kMsgAddTranslator));
	fRemoveButton = new BButton("remove translator",
		B_TRANSLATE("Remove"), new BMessage(kMsgRemoveTranslator));
	fRemoveButton->SetEnabled(false);

	fDropHint = new BStringView("drop hint",
		B_TRANSLATE("or drop a translator file here"));
	_UpdateHintColor();

	BLayoutBuilder::Group<>(this)
		.Add(fListScroll, 0)
		.AddGroup(B_VERTICAL, B_USE_SMALL_SPACING, 1)
			.Add(fOptionsBox, 1)
			.Add(fMetaLine, 0)
			.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING, 0)
				.Add(fAddButton)
				.Add(fRemoveButton)
				.Add(fDropHint)
				.AddGlue()
				.End()
			.End();

	_PopulateList();

	const char* initial = fModule != NULL
		? fModule->SelectedName().String() : "";
	SelectByName(initial);
}


DataTranslationsView::~DataTranslationsView()
{
	if (fDropFilter != NULL) {
		if (Window() != NULL)
			Window()->RemoveCommonFilter(fDropFilter);
		delete fDropFilter;
		fDropFilter = NULL;
	}
	if (fWatching) {
		BTranslatorRoster* roster = BTranslatorRoster::Default();
		if (roster != NULL)
			roster->StopWatching(BMessenger(this));
		fWatching = false;
	}
	delete fFilePanel;
	_ClearConfigView();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The list does not delete its items (and their icons): take them all
	// out without a selection message, then delete them.
	BList items;
	for (int32 i = 0; i < fListView->CountItems(); i++)
		items.AddItem(fListView->ItemAt(i));
	fListView->MakeEmpty();
	for (int32 i = 0; i < items.CountItems(); i++)
		delete static_cast<BListItem*>(items.ItemAt(i));
// SPDX-SnippetEnd
	if (fModule != NULL)
		fModule->ClearView(this);
}


void
DataTranslationsView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fListView->SetTarget(this);
	fAddButton->SetTarget(this);
	fRemoveButton->SetTarget(this);
	_UpdateHintColor();

	if (!fWatching) {
		BTranslatorRoster* roster = BTranslatorRoster::Default();
		if (roster != NULL && roster->StartWatching(BMessenger(this)) == B_OK)
			fWatching = true;
	}
	if (fDropFilter == NULL && Window() != NULL) {
		fDropFilter = new PageDropFilter(this);
		Window()->AddCommonFilter(fDropFilter);
	}
}


void
DataTranslationsView::DetachedFromWindow()
{
	if (fDropFilter != NULL) {
		if (Window() != NULL)
			Window()->RemoveCommonFilter(fDropFilter);
		delete fDropFilter;
		fDropFilter = NULL;
	}
	if (fWatching) {
		BTranslatorRoster* roster = BTranslatorRoster::Default();
		if (roster != NULL)
			roster->StopWatching(BMessenger(this));
		fWatching = false;
	}
	BGroupView::DetachedFromWindow();
}


void
DataTranslationsView::_UpdateHintColor()
{
	if (fDropHint == NULL)
		return;
	fDropHint->SetHighColor(mix_color(ui_color(B_PANEL_BACKGROUND_COLOR),
		ui_color(B_PANEL_TEXT_COLOR), 140));
	fDropHint->Invalidate();
}


void
DataTranslationsView::_PopulateList()
{
	fUpdating = true;
	while (!fListView->IsEmpty())
		delete fListView->RemoveItem((int32)0);

	BTranslatorRoster* roster = BTranslatorRoster::Default();
	if (roster == NULL) {
		fUpdating = false;
		return;
	}

	translator_id* translators = NULL;
	int32 count = 0;
	if (roster->GetAllTranslators(&translators, &count) == B_OK) {
		for (int32 i = 0; i < count; i++) {
			const char* name = NULL;
			const char* info = NULL;
			int32 version = 0;
			if (roster->GetTranslatorInfo(translators[i], &name, &info,
					&version) != B_OK)
				continue;

			BPath path;
			entry_ref ref;
			if (roster->GetRefFor(translators[i], &ref) == B_OK) {
				BEntry entry(&ref);
				if (!entry.Exists())
					continue;
				path.SetTo(&entry);
			}
			fListView->AddItem(new TranslatorItem(translators[i], name, path));
		}
		delete[] translators;
	}

	fListView->SortByName();
	fUpdating = false;
}


void
DataTranslationsView::_ClearConfigView()
{
	if (fConfigView != NULL) {
		fOptionsBox->RemoveChild(fConfigView);
		delete fConfigView;
		fConfigView = NULL;
	}
	if (fRelease != NULL) {
		fRelease->Release();
		fRelease = NULL;
	}
}


void
DataTranslationsView::_ShowPlaceholder(const char* text)
{
	_ClearConfigView();

	BStringView* label = new BStringView("no options", text);
	label->SetHighColor(mix_color(ui_color(B_PANEL_BACKGROUND_COLOR),
		ui_color(B_PANEL_TEXT_COLOR), 140));

	BGroupView* group = new BGroupView(B_VERTICAL);
	group->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	BLayoutBuilder::Group<>(group, B_VERTICAL)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(label)
		.AddGlue();

	fOptionsBox->AddChild(group);
	fConfigView = group;
}


void
DataTranslationsView::_ShowSelected()
{
	int32 index = fListView->CurrentSelection(0);
	TranslatorItem* item = index >= 0 ? fListView->TranslatorAt(index) : NULL;
	if (item == NULL) {
		fBoxTitle->SetText("");
		fBoxTitle->ResizeToPreferred();
		fMetaLine->SetText("");
		fRemoveButton->SetEnabled(false);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		_ShowPlaceholder(B_TRANSLATE("Select a translator to see its options."));
// SPDX-SnippetEnd
		return;
	}

	BTranslatorRoster* roster = BTranslatorRoster::Default();
	const char* name = item->Name();
	const char* info = NULL;
	int32 version = 0;
	if (roster != NULL)
		roster->GetTranslatorInfo(item->ID(), &name, &info, &version);

	fBoxTitle->SetText(name != NULL ? name : "");
	fBoxTitle->ResizeToPreferred();
	fOptionsBox->InvalidateLayout();
	fOptionsBox->Invalidate();

	BString versionText;
	versionText.SetToFormat("%" B_PRId32 ".%" B_PRId32 ".%" B_PRId32,
		B_TRANSLATION_MAJOR_VERSION(version),
		B_TRANSLATION_MINOR_VERSION(version),
		B_TRANSLATION_REVISION_VERSION(version));

	BString meta;
	if (item->Path().InitCheck() == B_OK) {
		meta = B_TRANSLATE("Version %version% · %path%");
		meta.ReplaceFirst("%version%", versionText.String());
		meta.ReplaceFirst("%path%", item->Path().Path());
	} else {
		meta = B_TRANSLATE("Version %version%");
		meta.ReplaceFirst("%version%", versionText.String());
	}
	fMetaLine->SetText(meta.String());
	fRemoveButton->SetEnabled(is_user_translator(item->Path()));

	_ClearConfigView();

	BMessage emptyMessage;
	BRect rect(0.0f, 0.0f, 200.0f, 200.0f);
	BView* configView = NULL;
	status_t status = roster != NULL
		? roster->MakeConfigurationView(item->ID(), &emptyMessage,
			&configView, &rect)
		: B_ERROR;
	if (status != B_OK || configView == NULL) {
		delete configView;
		_ShowPlaceholder(B_TRANSLATE("This translator has no options."));
		return;
	}

	configView->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fOptionsBox->AddChild(configView);
	fConfigView = configView;
	// Acquiring the translator after MakeConfigurationView() follows Haiku's
	// DataTranslationsWindow::_ShowConfigView() order so the add-on image
	// stays loaded while fConfigView is alive.
	fRelease = roster->AcquireTranslator(item->ID());
}


int32
DataTranslationsView::_IndexForID(translator_id id) const
{
	for (int32 i = 0; i < fListView->CountItems(); i++) {
		TranslatorItem* item = fListView->TranslatorAt(i);
		if (item != NULL && item->ID() == id)
			return i;
	}
	return -1;
}


int32
DataTranslationsView::_IndexForName(const char* name) const
{
	if (name == NULL || name[0] == '\0')
		return -1;
	for (int32 i = 0; i < fListView->CountItems(); i++) {
		TranslatorItem* item = fListView->TranslatorAt(i);
		if (item != NULL && strcmp(item->Name(), name) == 0)
			return i;
	}
	return -1;
}


int32
DataTranslationsView::_IndexForPath(const char* path) const
{
	if (path == NULL || path[0] == '\0')
		return -1;
	for (int32 i = 0; i < fListView->CountItems(); i++) {
		TranslatorItem* item = fListView->TranslatorAt(i);
		if (item != NULL && item->Path().InitCheck() == B_OK
			&& strcmp(item->Path().Path(), path) == 0)
			return i;
	}
	return -1;
}


void
DataTranslationsView::SelectByName(const char* name)
{
	int32 index = _IndexForName(name);
	if (index < 0 && fListView->CountItems() > 0)
		index = 0;

	fUpdating = true;
	if (index >= 0) {
		fListView->Select(index);
		fListView->ScrollToSelection();
	} else
		fListView->DeselectAll();
	fUpdating = false;

	_ShowSelected();
	if (fModule != NULL)
		fModule->SelectionChanged(SelectedName(), false);
}


void
DataTranslationsView::_SelectByPath(const char* path)
{
	int32 index = _IndexForPath(path);
	if (index < 0)
		return;

	fUpdating = true;
	fListView->Select(index);
	fListView->ScrollToSelection();
	fUpdating = false;

	_ShowSelected();
	if (fModule != NULL)
		fModule->SelectionChanged(SelectedName(), true);
}


const char*
DataTranslationsView::SelectedName() const
{
	int32 index = fListView->CurrentSelection(0);
	TranslatorItem* item = index >= 0 ? fListView->TranslatorAt(index) : NULL;
	return item != NULL ? item->Name() : "";
}


// Adapted from Haiku's src/preferences/datatranslations/DataTranslations.cpp
// (_InstallError, _NoTranslatorError, RefsReceived).
void
DataTranslationsView::_ShowInstallError(const char* name, status_t status)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	BString text(B_TRANSLATE("Couldn't install %name%:\n%error%"));
// SPDX-SnippetEnd
	text.ReplaceFirst("%name%", name);
	text.ReplaceFirst("%error%", strerror(status));
	BAlert* alert = new BAlert(B_TRANSLATE("Data translations"),
		text.String(), B_TRANSLATE("OK"));
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	alert->Go();
}


void
DataTranslationsView::_ShowNoTranslatorError(const char* name)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	BString text(B_TRANSLATE("%name% isn't a translator, so it wasn't "
		"installed."));
	text.ReplaceAll("%name%", name);
// SPDX-SnippetEnd
	BAlert* alert = new BAlert(B_TRANSLATE("Data translations"),
		text.String(), B_TRANSLATE("OK"));
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	alert->Go();
}


void
DataTranslationsView::_InstallRefs(const BMessage* message)
{
	BTranslatorRoster* roster = BTranslatorRoster::Default();
	if (roster == NULL)
		return;

	BPath targetPath;
	status_t status = user_translators_dir(targetPath, true);
	if (status != B_OK) {
		_ShowInstallError("translator", status);
		return;
	}

	BDirectory target(targetPath.Path());
	status = target.InitCheck();
	if (status != B_OK) {
		_ShowInstallError("translator", status);
		return;
	}

	BPath lastInstalled;
	int32 i = 0;
	entry_ref ref;
	while (message->FindRef("refs", i++, &ref) == B_OK) {
		if (!roster->IsTranslator(&ref)) {
			_ShowNoTranslatorError(ref.name);
			continue;
		}

		BEntry entry(&ref, true);
		status = entry.InitCheck();
		if (status != B_OK) {
			_ShowInstallError(ref.name, status);
			continue;
		}

		BPath sourcePath;
		status = entry.GetPath(&sourcePath);
		if (status != B_OK) {
			_ShowInstallError(ref.name, status);
			continue;
		}

		BPath destPath(targetPath);
		status = destPath.Append(ref.name);
		if (status != B_OK) {
			_ShowInstallError(ref.name, status);
			continue;
		}
		if (strcmp(sourcePath.Path(), destPath.Path()) == 0) {
			lastInstalled = destPath;
			continue;
		}

		if (target.Contains(ref.name)) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			BString prompt(B_TRANSLATE("A translator named %name% is already "
				"installed. Replace it?"));
			prompt.ReplaceAll("%name%", ref.name);

			BAlert* alert = new BAlert(B_TRANSLATE("Data translations"),
				prompt.String(), B_TRANSLATE("Cancel"),
				B_TRANSLATE("Replace"));
// SPDX-SnippetEnd
			alert->SetShortcut(0, B_ESCAPE);
			if (alert->Go() != 1)
				continue;
		}

		status = r5_install_file(sourcePath.Path(), targetPath.Path(),
			ref.name);
		if (status != B_OK) {
			_ShowInstallError(ref.name, status);
			continue;
		}

		lastInstalled = destPath;
	}

	if (lastInstalled.InitCheck() == B_OK) {
		fPendingSelectPath = lastInstalled.Path();
		// Load any newly added translator even if BTranslatorRoster::Default()
		// was created before ReadyToRun() and is not node-monitoring.
		roster->AddTranslators(targetPath.Path());
		_PopulateList();
		if (_IndexForPath(fPendingSelectPath.String()) >= 0) {
			_SelectByPath(fPendingSelectPath.String());
			fPendingSelectPath = "";
		} else {
			SelectByName(fModule != NULL
				? fModule->SelectedName().String() : "");
		}
	}
}


void
DataTranslationsView::_RemoveSelected()
{
	int32 index = fListView->CurrentSelection(0);
	TranslatorItem* item = index >= 0 ? fListView->TranslatorAt(index) : NULL;
	if (item == NULL || !is_user_translator(item->Path()))
		return;

	BPath path(item->Path());
	BString name(item->Name());
	_ClearConfigView();

	status_t status = move_entry_to_trash(path);
	if (status != B_OK) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		BString text(B_TRANSLATE("Couldn't move %name% to the Trash:\n%error%"));
// SPDX-SnippetEnd
		text.ReplaceFirst("%name%", name.String());
		text.ReplaceFirst("%error%", strerror(status));
		BAlert* alert = new BAlert(B_TRANSLATE("Data translations"),
			text.String(), B_TRANSLATE("OK"));
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go();
		_ShowSelected();
		return;
	}

	// Update the list immediately from our own state without waiting for
	// B_TRANSLATOR_REMOVED (which never arrives if BTranslatorRoster::Default()
	// was created before ReadyToRun() and is not node-monitoring).
	delete fListView->RemoveItem(index);
	int32 count = fListView->CountItems();
	if (count > 0) {
		int32 next = index >= count ? count - 1 : index;
		fUpdating = true;
		fListView->Select(next);
		fListView->ScrollToSelection();
		fUpdating = false;
	}
	_ShowSelected();
	if (fModule != NULL)
		fModule->SelectionChanged(SelectedName(), false);
}


void
DataTranslationsView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgRefreshPage:
			if (fModule != NULL)
				SelectByName(fModule->SelectedName().String());
			break;

		case kMsgSelectTranslator:
			if (!fUpdating) {
				_ShowSelected();
				if (fModule != NULL)
					fModule->SelectionChanged(SelectedName(), true);
			}
			break;

		case kMsgAddTranslator:
		{
			if (fFilePanel == NULL) {
				BMessenger target(this);
				fFilePanel = new BFilePanel(B_OPEN_PANEL, &target, NULL,
					B_FILE_NODE, true, new BMessage(kMsgInstallRefs));
			}
			fFilePanel->Show();
			break;
		}

		case kMsgRemoveTranslator:
			_RemoveSelected();
			break;

		case kMsgInstallRefs:
			_InstallRefs(message);
			break;

		case B_SIMPLE_DATA:
		{
			uint32 type = 0;
			int32 count = 0;
			if (message->GetInfo("refs", &type, &count) == B_OK && count > 0
				&& type == B_REF_TYPE) {
				_InstallRefs(message);
			}
			break;
		}

		case B_TRANSLATOR_ADDED:
		{
			BTranslatorRoster* roster = BTranslatorRoster::Default();
			if (roster == NULL)
				break;

			bool added = false;
			int32 index = 0;
			int32 id = 0;
			while (message->FindInt32("translator_id", index++, &id) == B_OK) {
				if (_IndexForID(id) >= 0)
					continue;
				const char* name = NULL;
				const char* info = NULL;
				int32 version = 0;
				if (roster->GetTranslatorInfo(id, &name, &info, &version)
						!= B_OK)
					continue;
				BPath path;
				entry_ref ref;
				if (roster->GetRefFor(id, &ref) == B_OK) {
					BEntry entry(&ref);
					path.SetTo(&entry);
				}
				fListView->AddItem(new TranslatorItem(id, name, path));
				added = true;
			}
			if (added) {
				fListView->SortByName();
				if (fPendingSelectPath.Length() > 0
					&& _IndexForPath(fPendingSelectPath.String()) >= 0) {
					_SelectByPath(fPendingSelectPath.String());
					fPendingSelectPath = "";
				} else if (fListView->CurrentSelection(0) < 0
					&& fListView->CountItems() > 0) {
					SelectByName("");
				}
			}
			break;
		}

		case B_TRANSLATOR_REMOVED:
		{
			bool removedSelected = false;
			int32 selected = fListView->CurrentSelection(0);
			int32 index = 0;
			int32 id = 0;
			while (message->FindInt32("translator_id", index++, &id) == B_OK) {
				int32 itemIndex = _IndexForID(id);
				if (itemIndex < 0)
					continue;
				if (itemIndex == selected) {
					_ClearConfigView();
					removedSelected = true;
				} else if (itemIndex < selected)
					selected--;
				delete fListView->RemoveItem(itemIndex);
			}
			if (removedSelected) {
				int32 count = fListView->CountItems();
				if (count > 0) {
					if (selected >= count)
						selected = count - 1;
					fUpdating = true;
					fListView->Select(selected);
					fListView->ScrollToSelection();
					fUpdating = false;
				}
				_ShowSelected();
				if (fModule != NULL)
					fModule->SelectionChanged(SelectedName(), false);
			}
			break;
		}

		case B_COLORS_UPDATED:
			_UpdateHintColor();
			BGroupView::MessageReceived(message);
			break;

		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


DataTranslationsModule::DataTranslationsModule()
	:
	fView(NULL),
	fContext(NULL)
{
}


const char*
DataTranslationsModule::Description() const
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	return B_TRANSLATE_COMMENT(
		"File formats that apps read and write",
		"Fixed text (owner, 19 Dec 2026): translate the meaning, keep it short");
// SPDX-SnippetEnd
}


const char*
DataTranslationsModule::Keywords() const
{
	return B_TRANSLATE_COMMENT(
		"translator file format image format PNG JPEG GIF TIFF WebP RTF",
		"Search words, separated by spaces. Keep the English words and add "
		"words in your language.");
}


BView*
DataTranslationsModule::CreateView(SettingsContext* context, BRect frame)
{
	(void)frame;
	fContext = context;
	fView = new DataTranslationsView(this);
	return fView;
}


void
DataTranslationsModule::ClearView(DataTranslationsView* view)
{
	if (fView == view)
		fView = NULL;
}


void
DataTranslationsModule::SelectionChanged(const char* name, bool userAction)
{
	BString next(name != NULL ? name : "");
	if (!userAction) {
		// Initial load, fallback when a saved translator is no longer
		// installed, Revert, or post-Remove neighbour selection: keep
		// fOpenedName aligned so Revert is disabled until the user changes
		// selection.
		fOpenedName = next;
		fSelectedName = next;
		return;
	}
	if (fSelectedName == next)
		return;
	fSelectedName = next;
	if (fContext != NULL)
		fContext->NotifyChanged(Identifier());
}


status_t
DataTranslationsModule::LoadSettings(SettingsContext* context)
{
	fContext = context;
	BMessage settings;
	if (context != NULL
		&& context->ReadSettings(Identifier(), settings) == B_OK) {
		fSelectedName = settings.GetString("selected", "");
	} else
		fSelectedName = "";
	fOpenedName = fSelectedName;
	if (fView != NULL)
		fView->SelectByName(fSelectedName.String());
	return B_OK;
}


status_t
DataTranslationsModule::SaveSettings(SettingsContext* context)
{
	fContext = context;
	if (context == NULL)
		return B_NO_INIT;
	BMessage settings;
	if (fSelectedName.Length() > 0)
		settings.AddString("selected", fSelectedName.String());
	return context->WriteSettings(Identifier(), settings);
}


status_t
DataTranslationsModule::RevertSettings(SettingsContext* context)
{
	fSelectedName = fOpenedName;
	if (fView != NULL)
		fView->SelectByName(fSelectedName.String());
	return SaveSettings(context);
}


bool
DataTranslationsModule::IsModified() const
{
	return fSelectedName != fOpenedName;
}


extern "C" {


_EXPORT int32
settings_api_version()
{
	return kSettingsApiVersion;
}


_EXPORT SettingsModule*
instantiate_settings_module()
{
	return new DataTranslationsModule();
}


}
